#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "gacui_owned_io.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/secondary_subtitle_loader.h"
#include "ui_services.h"

#include <libaegisub/exception.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace aegisub::gacui;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

void Require(bool condition, char const *message) {
	if (!condition)
		throw std::runtime_error(message);
}

class Choice final : public agi::SingleChoiceInteractionSink {
	public:
	std::optional<int> answer;
	std::function<void()> before_reply;
	int calls = 0;
	explicit Choice(std::optional<int> answer = {}) : answer(answer) {}
	std::optional<int> RequestSingleChoice(agi::SingleChoiceInteractionRequest const&) override {
		++calls;
		if (before_reply)
			before_reply();
		return answer;
	}
};

SecondarySubtitleLoadResult Load(MainQueue& queue, Clock::time_point deadline, fs::path path, std::shared_ptr<Choice> choice, SecondarySubtitleSelection selection = {}) {
	SecondarySubtitleLoader loader;
	std::optional<SecondarySubtitleLoadResult> result;
	loader.Start(std::move(path), [&](auto value) { result = std::move(value); }, {}, [choice = std::move(choice)](auto const&) { return choice; }, {}, std::move(selection));
	auto const limit = std::min(deadline, Clock::now() + std::chrono::seconds(15));
	while (!result) {
		Require(Clock::now() < limit, "Identity producer exceeded its immutable publication deadline");
		queue.Flush();
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	Require(!loader.IsLoading(), "The completed identity request retained its busy owner");
	return std::move(*result);
}

void RequireText(SecondarySubtitleLoadResult const& result, char const *expected) {
	if (result.error)
		std::rethrow_exception(result.error);
	Require(!result.cancelled && result.document && !result.bitmap && result.track_number == 2, "Identity selection did not publish the exact owned text track");
	auto const snapshot = result.document->CreateSaveSnapshot();
	Require(snapshot->Events.size() == 4 && snapshot->Events.front().Text.get() == expected, "The identity fixture did not preserve the authored packet content");
}

void ReplaceOwnedPacket(fs::path const& path) {
	auto const timestamp = fs::last_write_time(path);
	auto const size = fs::file_size(path);
	std::ifstream input(path, std::ios::binary);
	Require(input.is_open(), "Cannot open the owned identity fixture");
	std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
	input.close();
	auto const found = bytes.find("UTF8 first ");
	Require(found != std::string::npos && bytes.find("UTF8 first ", found + 1) == std::string::npos, "The authored identity fixture lacks its unique mutable packet");
	bytes.replace(found + 5, 5, "other");
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
	output.close();
	Require(static_cast<bool>(output), "The owned packet replacement was incomplete");
	fs::last_write_time(path, timestamp);
	Require(fs::file_size(path) == size && fs::last_write_time(path) == timestamp, "Identity replacement did not retain path, size and timestamp");
}

void Run() {
	aegisub::gacui::smoke::RequireIsolatedKeyDesktop();
	auto const deadline = Clock::now() + std::chrono::seconds(60);
	std::ofstream report("secondary-identity-result.txt", std::ios::trunc);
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
	auto const profile = fs::current_path() / "secondary-identity-profile";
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

	fs::copy_file("fixtures/multi-ass-utf8.mkv", "selected.mkv");
	auto choice = std::make_shared<Choice>();
	auto original = Load(queue, deadline, "selected.mkv", choice, {.track_number = 2});
	RequireText(original, "UTF8 first Ω\\N日本語 😀");
	Require(original.codec_id == "S_TEXT/UTF8" && original.file_identity.starts_with("v1:") && choice->calls == 0,
			"The selected track did not publish its actual codec and stable source identity");
	SecondarySubtitleSelection saved{.track_number = 2, .expected_file_identity = original.file_identity, .expected_codec_id = original.codec_id};
	auto replay = Load(queue, deadline, "selected.mkv", choice, saved);
	RequireText(replay, "UTF8 first Ω\\N日本語 😀");
	Require(replay.file_identity == original.file_identity && replay.codec_id == original.codec_id && choice->calls == 0,
			"The matching persisted identity did not replay the exact track without a new choice");
	report << "PASS SecondaryIdentityCapturesCodecAndReplaysExactSelection\n"
		   << std::flush;

	ReplaceOwnedPacket("selected.mkv");
	auto stale = Load(queue, deadline, "selected.mkv", choice, saved);
	Require(stale.error && !stale.cancelled && !stale.document && !stale.bitmap && choice->calls == 0,
			"A replaced media file silently reused its saved path and track or published a partial source");
	RequireText(original, "UTF8 first Ω\\N日本語 😀");
	auto selected = Load(queue, deadline, "selected.mkv", choice, {.track_number = 2});
	RequireText(selected, "UTF8 other Ω\\N日本語 😀");
	Require(!selected.file_identity.empty() && selected.file_identity != original.file_identity,
			"Explicit selection of changed media reused its old content identity");
	report << "PASS SecondaryIdentityRejectsReplacedMediaAndPreservesPreviousResult\n"
		   << std::flush;

	auto wrong_codec = Load(queue, deadline, "selected.mkv", choice,
							{.track_number = 2, .expected_file_identity = selected.file_identity, .expected_codec_id = "S_TEXT/ASS"});
	Require(wrong_codec.error && !wrong_codec.document && !wrong_codec.bitmap && !wrong_codec.cancelled && choice->calls == 0,
			"A saved codec mismatch silently selected a different track type");
	auto missing = Load(queue, deadline, "missing-source.mkv", choice, saved);
	Require(missing.error && !missing.document && !missing.bitmap && !missing.cancelled, "Missing persisted media did not reject the request without a source");
	RequireText(original, "UTF8 first Ω\\N日本語 😀");
	report << "PASS SecondaryIdentityRejectsCodecMismatchAndMissingSource\n"
		   << std::flush;

	fs::copy_file("fixtures/multi-ass-utf8.mkv", "changed-during-read.mkv");
	auto mutate = std::make_shared<Choice>(1);
	mutate->before_reply = [] { ReplaceOwnedPacket("changed-during-read.mkv"); };
	auto changed = Load(queue, deadline, "changed-during-read.mkv", mutate);
	Require(mutate->calls == 1 && changed.error && !changed.document && !changed.bitmap && !changed.cancelled,
			"A source changed between scan and read was published with a mismatched identity");
	RequireText(original, "UTF8 first Ω\\N日本語 😀");
	report << "PASS SecondaryIdentityRejectsSourceChangedDuringRead\n";
	queue.Flush();
	Require(errors.empty() && Clock::now() < deadline && static_cast<bool>(report), "The source identity scene failed its runtime or deadline boundary");
	report << "STATUS passed\n";
}
}

void GuiMain() {
	try {
		Run();
	}
	catch (agi::Exception const& error) {
		std::ofstream("secondary-identity-result.txt", std::ios::app) << "STATUS failed\n"
																	  << error.GetMessage() << '\n';
	}
	catch (std::exception const& error) {
		std::ofstream("secondary-identity-result.txt", std::ios::app) << "STATUS failed\n"
																	  << error.what() << '\n';
	}
}
