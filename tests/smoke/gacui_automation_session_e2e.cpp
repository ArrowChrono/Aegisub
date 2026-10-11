#include "../../src/app_runtime.h"
#include "../../src/ass_attachment.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_info.h"
#include "../../src/ass_io_core.h"
#include "../../src/ass_style.h"
#include "../../src/auto4_lua_factory.h"
#include "../../src/automation/engine/automation_engine_registry.h"
#include "../../src/ui/gacui/automation_session.h"
#include "../../src/ui/gacui/export_dialog.h"
#include "../../src/ui/gacui/row_clipboard.h"
#include "../../src/ui/gacui/subtitle_document.h"

#include <libaegisub/cajun/elements.h>
#include <libaegisub/cajun/writer.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <process.h>

namespace {
namespace fs = std::filesystem;
using namespace aegisub::gacui;
using namespace Automation4;

void Require(bool value, std::string const& message) {
	if (!value)
		throw std::runtime_error(message);
}

class Evidence {
	json::Array checks;
	json::Array errors;
	json::Array snapshots;

	public:
	void Check(std::string const& name, bool value) {
		json::Object check;
		check["id"] = name;
		check["passed"] = value;
		checks.emplace_back(std::move(check));
		Require(value, name);
	}
	void Error(std::string const& operation, std::function<void()> const& action, std::string const& expected) {
		std::string actual;
		try {
			action();
		}
		catch (std::exception const& error) {
			actual = error.what();
		}
		json::Object error;
		error["operation"] = operation;
		error["message"] = actual;
		errors.emplace_back(std::move(error));
		Check(operation, actual == expected);
	}
	void Snapshot(std::string const& stage, SubtitleDocument const& document) {
		json::Object snapshot;
		snapshot["stage"] = stage;
		snapshot["revision"] = static_cast<json::Integer>(document.Revision());
		snapshot["active_row"] = document.ActiveRow();
		snapshot["modified"] = document.IsModified();
		snapshot["can_undo"] = document.CanUndo();
		snapshot["can_redo"] = document.CanRedo();
		json::Array selected, lines;
		for (int row : document.SelectedRows())
			selected.emplace_back(row);
		for (auto const& line : document.ReadOnlyFile()->Events) {
			json::Object value;
			value["id"] = line.Id;
			value["ass"] = line.GetEntryData();
			lines.emplace_back(std::move(value));
		}
		snapshot["selected_rows"] = std::move(selected);
		snapshot["lines"] = std::move(lines);
		snapshots.emplace_back(std::move(snapshot));
	}
	void Write(fs::path const& output, bool success, std::string const& failure) {
		json::Object report;
		report["schema"] = "gacui-automation-session-process-v1";
		report["success"] = success;
		report["failure"] = failure;
		report["checks"] = std::move(checks);
		report["expected_errors"] = std::move(errors);
		report["document_snapshots"] = std::move(snapshots);
		report["scope"] = "Real Gac session, document, history and Lua export lease; inline single-thread services";
		report["ui_or_gpu_acceptance"] = false;
		report["native_export_dialog_or_writer_acceptance"] = false;
		json::Array files;
		for (auto const *file : {"baseline.ass", "configured-export.ass", "refreshed-document.ass"})
			files.emplace_back(file);
		report["artifacts"] = std::move(files);
		std::ofstream stream(output / "result.json", std::ios::binary | std::ios::trunc);
		Require(stream.is_open(), "Cannot create result.json");
		agi::JsonWriter::Write(report, stream);
		stream << '\n';
		stream.close();
		Require(!stream.fail(), "Cannot write result.json");
	}
};

class NoUiFiles final : public agi::FileDialogService {
	public:
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { throw std::runtime_error("Unexpected UI file dialog"); }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected UI file dialog"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected UI file dialog"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected UI directory dialog"); }
};

class NoUiNotifications final : public agi::NotificationSink {
	public:
	void ShowInfo(std::string const&, std::string const&) override { throw std::runtime_error("Unexpected UI info notification"); }
	void ShowWarning(std::string const&, std::string const&) override { throw std::runtime_error("Unexpected UI warning notification"); }
	void ShowError(std::string const&, std::string const&) override { throw std::runtime_error("Unexpected UI error notification"); }
};

class NoClipboard final : public RowClipboard {
	public:
	aegisub::subtitle_clipboard::Data Read() override { throw std::runtime_error("Unexpected clipboard access"); }
	void Write(aegisub::subtitle_clipboard::Data const&) override { throw std::runtime_error("Unexpected clipboard access"); }
};

std::string Read(fs::path const& path) {
	std::ifstream input(path, std::ios::binary);
	Require(input.is_open(), "Cannot read fixture");
	return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void Write(fs::path const& path, std::string const& text) {
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	Require(output.is_open(), "Cannot create fixture");
	output << text;
	output.close();
	Require(!output.fail(), "Cannot write fixture");
}

std::vector<std::string> Entries(AssFile const& file) {
	std::vector<std::string> entries;
	for (auto const& line : file.Events)
		entries.push_back(line.GetEntryData());
	return entries;
}

std::vector<int> Ids(SubtitleDocument const& document) {
	std::vector<int> ids;
	for (auto const& line : document.ReadOnlyFile()->Events)
		ids.push_back(line.Id);
	return ids;
}

std::vector<std::string> Expected(std::string const& suffix, bool timing = false, std::string const& export_suffix = {}) {
	return {
		"Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,{\\i1}A b, 😀—z!" + suffix + export_suffix,
		std::string("Comment: 0,") + (timing ? "0:00:02.50,0:00:06.50" : "0:00:02.00,0:00:05.00") +
			",Default,Note,0,0,0,,Preserve comment, punctuation & tags" + suffix + export_suffix,
		"Dialogue: 1,0:00:04.00,0:00:09.00,Default,Other,12,23,34,banner,Second line\\Nwith words and punctuation." + export_suffix};
}

AutomationDialogControl& Control(AutomationDialog& model, std::string const& name) {
	auto found = std::ranges::find(model.controls, name, &AutomationDialogControl::name);
	Require(found != model.controls.end(), "Missing named export control");
	return *found;
}

void Save(AssFile const& file, fs::path const& path, std::vector<std::string> const& expected, Evidence& evidence, std::string const& name) {
	WriteAssFileForCore(&file, path, agi::vfr::Framerate(25), "UTF-8", {.write_generator = false, .generator_header = {}, .write_project_garbage = true, .write_ui_state = false, .write_extradata = true});
	auto reopened = ReadAssFileForCore(path, "UTF-8");
	evidence.Check(name, Entries(reopened) == expected && reopened.GetStyles() == std::vector<std::string>{"Default"} &&
							 reopened.GetScriptInfo("PlayResX") == "1280" && reopened.GetScriptInfo("PlayResY") == "720");
}

void Run(fs::path const& artifacts, Evidence& evidence) {
	auto const source = artifacts / "lease-source";
	fs::create_directories(source);
	fs::create_directories(artifacts / "profile/user");
	fs::create_directories(artifacts / "profile/local");
	Write(source / "session.ass", Read("tests/smoke/fixtures/gacui/automation-ass.ass.in"));
	auto script = Read("tests/smoke/fixtures/gacui/automation-native.lua.in");
	Write(source / "lease-native.lua", script);
	auto const owner_thread = std::this_thread::get_id();
	AppRuntime runtime;
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Headless;
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(artifacts / "profile/user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(artifacts / "profile/local");
	options.path_overrides.allow_portable_config = false;
	options.main_queue_hooks.invoke_main = [owner_thread](agi::dispatch::Thunk const& task) {
		Require(std::this_thread::get_id() == owner_thread, "Unexpected cross-thread UI dispatch");
		task();
	};
	options.main_queue_hooks.is_main_thread = [owner_thread] { return std::this_thread::get_id() == owner_thread; };
	options.main_queue_hooks.flush_main_jobs = [] { return std::size_t{0}; };
	options.initialize_commands = options.initialize_ui_locale = options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = options.register_export_filters = options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), "Headless AppRuntime initialization failed");
	AutomationEngineRegistry::Register(std::make_unique<LuaAutomationEngine>());
	SubtitleDocument document;
	document.Load(source / "session.ass");
	document.ApplyAutomationSelection({0, 1}, 1);
	auto const identities = Ids(document);
	AutomationSessionSettings settings;
	settings.files = std::make_shared<NoUiFiles>();
	settings.notifications = std::make_shared<NoUiNotifications>();
	settings.background_runners = std::make_shared<agi::InlineBackgroundRunnerFactory>();
	settings.clipboard = std::make_shared<NoClipboard>();
	settings.automation_directory = source;
	settings.ready = [] { return true; };
	auto session = std::make_unique<AutomationSession>(document, std::move(settings));
	session->AddLocalScript(source / "lease-native.lua");
	auto rows = session->Snapshot().rows;
	evidence.Check("real_local_script_metadata", rows.size() == 1 && rows[0].loaded && rows[0].name == "Native automation Ω" && rows[0].version == "1.0" && rows[0].engine == "Lua");
	auto const script_id = rows[0].id;
	std::string const macro_id = "automation/lua/lease-native/Native success";
	evidence.Check("real_macro_with_three_commits", session->RunMacro(macro_id) == AutomationInvocationOutcome::Completed &&
														Entries(*document.ReadOnlyFile()) == Expected("|one|two|final") && Ids(document) == identities &&
														document.SelectedRows() == std::vector<int>{1} && document.ActiveRow() == 1 && document.IsModified());
	evidence.Snapshot("macro_completed", document);
	for (auto const& suffix : {std::string("|one|two"), std::string("|one"), std::string()}) {
		evidence.Check("undo_checkpoint_" + std::to_string(suffix.size()), document.Undo() && Entries(*document.ReadOnlyFile()) == Expected(suffix) &&
																			   Ids(document) == identities && document.SelectedRows() == std::vector<int>({0, 1}) && document.ActiveRow() == 1);
	}
	evidence.Check("history_returns_to_saved_baseline", !document.CanUndo() && document.CanRedo() && !document.IsModified());
	evidence.Snapshot("all_three_commits_undone", document);
	for (auto const& suffix : {std::string("|one"), std::string("|one|two"), std::string("|one|two|final")})
		evidence.Check("redo_checkpoint_" + std::to_string(suffix.size()), document.Redo() && Entries(*document.ReadOnlyFile()) == Expected(suffix) && Ids(document) == identities);
	evidence.Check("redo_final_selection", document.SelectedRows() == std::vector<int>{1} && document.ActiveRow() == 1 && !document.CanRedo());
	session->SaveAs(source / "session.ass");
	Save(*document.ReadOnlyFile(), artifacts / "baseline.ass", Expected("|one|two|final"), evidence, "baseline_ass_literal_roundtrip");

	auto lease = session->ExportContext();
	auto const revision = document.Revision();
	auto configuration = lease.configuration_snapshot();
	evidence.Check("readonly_configuration_snapshot", Entries(*configuration) == Expected("|one|two|final") &&
														  document.Revision() == revision && !document.IsModified() && document.CanUndo() && !document.CanRedo() &&
														  document.SelectedRows() == std::vector<int>{1} && Ids(document) == identities && lease.context.is_current());
	evidence.Snapshot("readonly_configuration", document);
	evidence.Error("lease_blocks_reload", [&] { session->ReloadScript(script_id); }, "Automation is busy.");
	evidence.Error("lease_blocks_remove", [&] { session->RemoveScript(script_id); }, "Automation is busy.");
	evidence.Error("lease_blocks_save_as", [&] { session->SaveAs(artifacts / "blocked.ass"); }, "Automation is busy.");
	evidence.Check("blocked_operations_preserve_document_and_registry", !fs::exists(artifacts / "blocked.ass") &&
																			Entries(*document.ReadOnlyFile()) == Expected("|one|two|final") && document.Revision() == revision && !document.IsModified() &&
																			session->Snapshot().rows[0].version == "1.0" && lease.filters.size() == 1 && lease.filters[0]->Name() == "Native export");
	auto config_context = lease.context;
	config_context.ass = configuration.get();
	auto model = lease.filters[0]->GenerateConfigDialog(config_context);
	Require(static_cast<bool>(model), "Real export configuration failed");
	std::get<AutomationDialogEdit>(Control(*model, "exportText").value).value = "process|% Ω";
	std::get<AutomationDialogFloatEdit>(Control(*model, "exportDecimal").value).value = 2.5;
	lease.filters[0]->SaveSettings(*configuration, *model);
	document.SetAutomationSettings(configuration->Properties.automation_settings);
	evidence.Check("configuration_property_is_not_history", !document.IsModified() && document.Revision() == revision &&
																document.AutomationSettings().size() == 1 && document.SelectedRows() == std::vector<int>{1});
	model.reset();
	Require(document.ApplyTiming(2500, 6500), "Timing transaction did not change the selected comment");
	evidence.Check("old_context_rejects_new_revision", !lease.context.is_current() && Entries(*configuration) == Expected("|one|two|final") &&
														   Entries(*document.ReadOnlyFile()) == Expected("|one|two|final", true) && Ids(document) == identities);
	lease.context = lease.refresh_context();
	evidence.Check("refresh_recaptures_revision_selection_and_real_host", lease.context.is_current() && lease.context.document_generation == document.Revision() &&
																			  lease.context.ass == document.ReadOnlyFile() && lease.context.selection->GetActiveLine()->Id == identities[1] &&
																			  lease.context.selection->GetSelectedSet().size() == 1 && lease.context.host->CaptureProjectSnapshot().active_row == 1 &&
																			  lease.context.host->CaptureProjectSnapshot().event_count == 3);
	auto exported = lease.configuration_snapshot();
	lease.filters[0]->ProcessSubs(exported.get(), lease.context.host);
	std::string const exported_suffix = "|export:process|% Ω:2.5:lease-source";
	evidence.Check("retained_lua_model_exports_refreshed_clone_only", Entries(*exported) == Expected("|one|two|final", true, exported_suffix) &&
																		  Entries(*document.ReadOnlyFile()) == Expected("|one|two|final", true) && Ids(document) == identities && document.SelectedRows() == std::vector<int>{1});
	Save(*exported, artifacts / "configured-export.ass", Expected("|one|two|final", true, exported_suffix), evidence, "export_ass_literal_roundtrip");
	evidence.Check("timing_undo_has_no_configuration_undo_entry", document.Undo() && Entries(*document.ReadOnlyFile()) == Expected("|one|two|final") &&
																	  !document.IsModified() && document.AutomationSettings() == configuration->Properties.automation_settings);
	evidence.Check("timing_redo_restores_exact_selected_line", document.Redo() && Entries(*document.ReadOnlyFile()) == Expected("|one|two|final", true) &&
																   document.IsModified() && document.SelectedRows() == std::vector<int>{1} && Ids(document) == identities);
	evidence.Snapshot("timing_redone_after_export", document);
	lease = {};
	evidence.Check("entire_export_record_releases_busy_lease", !session->Busy());

	auto const version = script.find("script_version = '1.0'");
	Require(version != std::string::npos, "Fixture version declaration changed");
	script.replace(version, std::string("script_version = '1.0'").size(), "script_version = '2.0'");
	Write(source / "lease-native.lua", script);
	session->ReloadScript(script_id);
	evidence.Check("reload_after_release_publishes_new_version", session->Snapshot().rows.size() == 1 && session->Snapshot().rows[0].loaded &&
																	 session->Snapshot().rows[0].version == "2.0" && session->Filters().size() == 1 && session->Filters()[0]->Name() == "Native export");
	auto retirement = session->ExportContext();
	auto replacement_configuration = retirement.configuration_snapshot();
	auto replacement_context = retirement.context;
	replacement_context.ass = replacement_configuration.get();
	auto replacement_model = retirement.filters[0]->GenerateConfigDialog(replacement_context);
	Require(static_cast<bool>(replacement_model), "Reloaded export configuration failed");
	evidence.Check("reload_retires_previous_configuration_model", std::get<AutomationDialogEdit>(Control(*replacement_model, "exportText").value).value == "export Ω");
	retirement.filters[0]->LoadSettings(*replacement_configuration, *replacement_model);
	evidence.Check("persisted_configuration_survives_runtime_reload", std::get<AutomationDialogEdit>(Control(*replacement_model, "exportText").value).value == "process|% Ω" &&
																		  std::get<AutomationDialogFloatEdit>(Control(*replacement_model, "exportDecimal").value).value == 2.5);
	replacement_model.reset();
	Save(*document.ReadOnlyFile(), artifacts / "refreshed-document.ass", Expected("|one|two|final", true), evidence, "live_document_ass_literal_roundtrip");
	std::weak_ptr<AutomationRuntimeServices> services = session->RuntimeServices();
	session.reset();
	evidence.Check("lease_pins_script_ownership_but_invalidates_session_authority", !services.expired() && !retirement.context.is_current() &&
																						retirement.filters[0]->Name() == "Native export" && Entries(*document.ReadOnlyFile()) == Expected("|one|two|final", true));
	evidence.Error("retired_configuration_callback_rejected", [&] { static_cast<void>(retirement.configuration_snapshot()); }, "The Automation host has closed.");
	evidence.Error("retired_refresh_callback_rejected", [&] { static_cast<void>(retirement.refresh_context()); }, "The Automation host has closed.");
	retirement = {};
	evidence.Check("last_lease_releases_per_load_runtime_services", services.expired());
	Require(std::this_thread::get_id() == owner_thread, "Process scenario left its owner thread");
}
}

int main(int argc, char **argv) {
	if (argc != 2) {
		std::cerr << "Usage: gacui-automation-session-e2e <artifact-root>\n";
		return 2;
	}
	fs::path artifacts;
	try {
		auto const root = fs::absolute(argv[1]);
		fs::create_directories(root);
		auto const timestamp = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		auto const run = "run-" + std::to_string(timestamp) + "-" + std::to_string(_getpid());
		artifacts = root / run;
		Require(fs::create_directory(artifacts), "Artifact run directory already exists");
		json::Object latest;
		latest["run"] = run;
		latest["result"] = run + "/result.json";
		std::ofstream pointer(root / "latest-run.json", std::ios::binary | std::ios::trunc);
		Require(pointer.is_open(), "Cannot create latest-run.json");
		agi::JsonWriter::Write(latest, pointer);
		pointer << '\n';
		pointer.close();
		Require(!pointer.fail(), "Cannot write latest-run.json");
		std::cout << "Artifact run: " << agi::fs::PathToString(artifacts) << '\n'
				  << std::flush;
	}
	catch (std::exception const&) {
		std::cerr << "Cannot initialize unique artifact run\n";
		return 2;
	}
	Evidence evidence;
	auto fail = [&](std::string failure) {
		for (auto const& path : {agi::fs::PathToString(artifacts), agi::fs::PathToGenericString(artifacts),
								 agi::fs::PathToString(fs::current_path()), agi::fs::PathToGenericString(fs::current_path())}) {
			for (auto found = failure.find(path); found != std::string::npos; found = failure.find(path))
				failure.replace(found, path.size(), "<workspace>");
		}
		evidence.Write(artifacts, false, failure);
		std::cerr << failure << '\n';
		return 1;
	};
	try {
		Run(artifacts, evidence);
		evidence.Write(artifacts, true, {});
		return 0;
	}
	catch (agi::Exception const& error) {
		return fail(error.GetMessage());
	}
	catch (std::exception const& error) {
		return fail(error.what());
	}
}

void GuiMain() {
	throw std::logic_error("Unexpected graphical bootstrap in headless E2E");
}