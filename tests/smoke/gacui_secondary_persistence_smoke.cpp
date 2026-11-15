#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_io_core.h"
#include "gacui_owned_io.h"
#include "options.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/subtitle_document.h"

#include <libaegisub/exception.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/vfr.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace aegisub::gacui;
namespace fs = std::filesystem;

void Require(bool condition, char const *message) {
	if (!condition)
		throw std::runtime_error(message);
}

std::string ReadBytes(fs::path const& path) {
	std::ifstream input(path, std::ios::binary);
	Require(input.is_open(), "Could not read the persistence artifact");
	return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void WriteFixture(fs::path const& path, AssFile const& file) {
	if (!path.parent_path().empty())
		fs::create_directories(path.parent_path());
	AssWriteOptions options;
	options.write_project_garbage = true;
	options.write_ui_state = true;
	WriteAssFileForCore(&file, path, agi::vfr::Framerate(), "UTF-8", options);
}

SecondarySubtitleAssociation External() {
	return {.kind = SecondarySubtitleAssociation::Kind::External,
			.path = fs::absolute("external/captions.ass").lexically_normal()};
}

void MetadataPreservesPrimary(std::ofstream& report) {
	SubtitleDocument document;
	document.Load("project-a/primary.ass");
	Require(document.ApplyText("Edited primary Ω"), "Persistence fixture did not create real primary history");
	document.SetTextSelection({.insertion_point = 5, .selection_start = 2, .selection_end = 7});
	auto const revision = document.Revision(), committed = document.CommittedRevision();
	auto const text = document.ActiveText();
	auto const selected = document.SelectedRows();
	auto const bookmark = document.TextSelection();
	auto const undo = document.CanUndo(), redo = document.CanRedo(), modified = document.IsModified();
	document.SetSecondarySubtitleAssociation(External());
	auto const association = document.GetSecondarySubtitleAssociation();
	Require(association.kind == SecondarySubtitleAssociation::Kind::External && association.path == External().path,
			"The external association was not retained as the selected absolute source");
	Require(document.ReadOnlyFile()->Properties.secondary_subtitles_file == "../external/captions.ass",
			"The current script did not store its relative secondary reference");
	auto const after = document.TextSelection();
	Require(document.Revision() == revision && document.CommittedRevision() == committed && document.ActiveText() == text &&
				document.SelectedRows() == selected && document.CanUndo() == undo && document.CanRedo() == redo && document.IsModified() == modified &&
				after.insertion_point == bookmark.insertion_point && after.selection_start == bookmark.selection_start && after.selection_end == bookmark.selection_end,
			"Secondary metadata changed the primary body, bookmark, history, dirty state or revisions");
	report << "PASS SecondaryAssociationMetadataPreservesPrimary\n";
}

void SaveAsRebasesAndRollsBack(std::ofstream& report) {
	SubtitleDocument document;
	document.Load("project-a/primary.ass");
	document.SetSecondarySubtitleAssociation(External());
	Require(document.ApplyText("Rebased primary Ω"), "Save As fixture did not create real primary history");
	fs::create_directories("project-b/nested dir");
	auto const before_save = document.Revision();
	document.SaveAs("project-b/nested dir/saved.ass");
	Require(document.Revision() == before_save + 1 && !document.IsModified() && document.CanUndo(),
			"Save As did not establish exactly its normal save checkpoint");
	Require(document.ReadOnlyFile()->Properties.secondary_subtitles_file == "../../external/captions.ass" && document.GetSecondarySubtitleAssociation().path == External().path,
			"Save As changed the referenced subtitle instead of rebasing its relative path");
	AssFile reopened;
	ReadAssFileForCore(&reopened, "project-b/nested dir/saved.ass", "UTF-8");
	Require(reopened.Properties.secondary_subtitles_file == "../../external/captions.ass" && reopened.Events.front().Text.get() == "Rebased primary Ω",
			"The saved file did not contain the exact rebased reference and primary body");
	auto const path = document.Path();
	auto const relative = document.ReadOnlyFile()->Properties.secondary_subtitles_file;
	auto const revision = document.Revision(), committed = document.CommittedRevision();
	fs::create_directory("write-failure.ass");
	bool failed = false;
	try {
		document.SaveAs("write-failure.ass");
	}
	catch (agi::Exception const&) {
		failed = true;
	}
	Require(failed && document.Path() == path && document.ReadOnlyFile()->Properties.secondary_subtitles_file == relative &&
				document.GetSecondarySubtitleAssociation().path == External().path && document.Revision() == revision && document.CommittedRevision() == committed,
			"A failed Save As changed the primary owner or kept a partially rebased association");
	report << "PASS SecondaryAssociationSaveAsRebasesAndRollsBack\n";
}

void UiOffOmitsReferences(std::ofstream& report) {
	SubtitleDocument document;
	document.Load("project-a/primary.ass");
	document.SetSecondarySubtitleAssociation(External());
	auto const old = OPT_GET("App/Save UI State")->GetBool();
	auto restore = agi::make_scope_exit([&] { OPT_SET("App/Save UI State")->SetBool(old); });
	OPT_SET("App/Save UI State")->SetBool(false);
	document.SaveAs("ui-state-off.ass");
	auto const bytes = ReadBytes("ui-state-off.ass");
	Require(bytes.find("Secondary Subtitles ") == std::string::npos && document.GetSecondarySubtitleAssociation().path == External().path,
			"UI-state-off wrote a secondary association or discarded the live selection");
	report << "PASS SecondaryAssociationUiOffOmitsReferences\n";
}

void EmbeddedAndLegacySelection(std::ofstream& report) {
	SubtitleDocument document;
	document.Load("project-a/primary.ass");
	document.SetMediaFileReferences({.video = fs::absolute("media/video.mkv").lexically_normal()});
	document.SetSecondarySubtitleAssociation({.kind = SecondarySubtitleAssociation::Kind::Embedded,
											  .track_number = 2,
											  .codec_id = "S_TEXT/ASS",
											  .file_identity = "v1:1024:123456:0123456789abcdef"});
	document.SaveAs("embedded-selection.ass");
	SubtitleDocument reopened;
	reopened.Load("embedded-selection.ass");
	auto const embedded = reopened.GetSecondarySubtitleAssociation();
	Require(embedded.kind == SecondarySubtitleAssociation::Kind::Embedded && embedded.track_number == 2 && embedded.codec_id == "S_TEXT/ASS" &&
				embedded.file_identity == "v1:1024:123456:0123456789abcdef" && reopened.ReadOnlyFile()->Properties.secondary_subtitles_file.empty(),
			"The embedded selection did not round-trip as optional UI metadata");

	AssFile invalid;
	invalid.LoadDefault();
	invalid.Properties.video_file = "media/video.mkv";
	invalid.Properties.secondary_subtitles_source = "embedded";
	invalid.Properties.secondary_subtitles_codec = "S_TEXT/ASS";
	invalid.Properties.secondary_subtitles_file_identity = "v1:1024:123456:0123456789abcdef";
	for (auto const *track : {"0", "-1", "2junk", "18446744073709551616"}) {
		invalid.Properties.secondary_subtitles_track = track;
		WriteFixture("invalid-selection.ass", invalid);
		SubtitleDocument malformed;
		malformed.Load("invalid-selection.ass");
		bool rejected = false;
		try {
			(void)malformed.GetSecondarySubtitleAssociation();
		}
		catch (agi::InvalidInputException const&) {
			rejected = true;
		}
		Require(rejected, "Malformed persisted track metadata was silently accepted or defaulted");
	}
	AssFile legacy;
	legacy.LoadDefault();
	legacy.Properties.secondary_subtitles_file = "external/captions.ass";
	WriteFixture("legacy-reference.ass", legacy);
	SubtitleDocument old;
	old.Load("legacy-reference.ass");
	auto const reference = old.GetSecondarySubtitleAssociation();
	Require(reference.kind == SecondarySubtitleAssociation::Kind::External && reference.path == External().path && !reference.track_number,
			"A legacy file-only reference did not retain its original external-source interpretation");
	report << "PASS SecondaryAssociationEmbeddedAndLegacySelection\n";
}

void Run() {
	aegisub::gacui::smoke::RequireIsolatedKeyDesktop();
	auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
	std::ofstream report("secondary-persistence-result.txt", std::ios::trunc);
	std::vector<std::exception_ptr> errors;
	auto on_error = [&](std::exception_ptr error) { errors.push_back(std::move(error)); };
	MainQueue queue(on_error);
	auto timers = CreateUiTimerHost(on_error);
	AppRuntime runtime;
	auto cleanup = agi::make_scope_exit([&] {
		queue.Flush();
		runtime.Shutdown();
		queue.Close();
	});
	auto const profile = fs::current_path() / "secondary-persistence-profile";
	fs::create_directories(profile / "user");
	fs::create_directories(profile / "local");
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.main_queue_hooks = queue.Hooks();
	options.ui_timer_host = timers;
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), error.c_str());
	OPT_SET("App/Save UI State")->SetBool(true);
	AssFile primary;
	primary.LoadDefault();
	primary.Events.front().Text = "Primary invariant Ω";
	WriteFixture("project-a/primary.ass", primary);
	WriteFixture("external/captions.ass", primary);
	for (auto test : {MetadataPreservesPrimary, SaveAsRebasesAndRollsBack, UiOffOmitsReferences, EmbeddedAndLegacySelection}) {
		Require(std::chrono::steady_clock::now() < deadline, "The model persistence scene exceeded its immutable deadline");
		test(report);
		queue.Flush();
		Require(errors.empty(), "An asynchronous runtime exception escaped the model persistence checks");
		report.flush();
	}
	Require(std::chrono::steady_clock::now() < deadline && static_cast<bool>(report), "The model persistence report was incomplete or late");
	report << "STATUS passed\n";
}
}

void GuiMain() {
	try {
		Run();
	}
	catch (agi::Exception const& error) {
		std::ofstream("secondary-persistence-result.txt", std::ios::app) << "STATUS failed\n"
																		 << error.GetMessage() << '\n';
	}
	catch (std::exception const& error) {
		std::ofstream("secondary-persistence-result.txt", std::ios::app) << "STATUS failed\n"
																		 << error.what() << '\n';
	}
}
