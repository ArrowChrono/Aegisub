#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_info.h"
#include "../../src/ass_io_core.h"
#include "../../src/ass_style.h"
#include "../../src/auto4_lua_factory.h"
#include "../../src/automation/automation_debug_session.h"
#include "../../src/automation/automation_error.h"
#include "../../src/automation/automation_features.h"
#include "../../src/automation/automation_invocation_observer.h"
#include "../../src/automation/automation_mutation_journal.h"
#include "../../src/automation/automation_runtime_services.h"
#include "../../src/automation/automation_script_collection.h"
#ifdef _WIN32
#include "../../src/automation/automation_text_extents.h"
#endif
#include "../../src/automation/engine/automation_engine_registry.h"
#include "../../src/automation/engine/automation_script_instance.h"
#include "../../src/automation/lua_workspace_run.h"
#include "../../src/options.h"
#include "../../src/selection_controller.h"
#include "../../src/subtitle_format.h"
#include "../../src/subtitle_history.h"
#include "../../src/subtitle_grid_folding.h"

#include <libaegisub/cajun/elements.h>
#include <libaegisub/cajun/writer.h>
#include <libaegisub/charset.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/log.h>
#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/scoped_ptr.h>
#include <libaegisub/vfr.h>

#include <lua.hpp>
#ifdef WITH_UCHARDET
#include <uchardet/uchardet.h>
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <clocale>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
namespace fs = std::filesystem;
using namespace Automation4;

void Require(bool condition, std::string const& message) {
	if (!condition) throw std::runtime_error(message);
}

std::vector<std::string> DialogueData(AssFile const& ass) {
	std::vector<std::string> result;
	for (auto const& line : ass.Events) result.push_back(line.GetEntryData());
	return result;
}

AssDialogue& Line(AssFile& ass, int row) {
	Require(row >= 0 && static_cast<size_t>(row) < ass.Events.size(), "Missing expected subtitle row");
	auto found = ass.Events.begin();
	std::advance(found, row);
	Require(found != ass.Events.end(), "Missing expected subtitle row");
	return *found;
}

class Results final {
	json::Object report;
	json::Array cases;
	json::Array checks;
	std::string active_case;
	int passed = 0;

	public:
	void Begin(std::string id) {
		Finish();
		active_case = std::move(id);
	}
	void Check(std::string const& id, bool condition) {
		json::Object check;
		check["id"] = id;
		check["passed"] = condition;
		checks.emplace_back(std::move(check));
		Require(condition, active_case + "/" + id);
		++passed;
	}
	void Finish() {
		if (active_case.empty()) return;
		json::Object value;
		value["id"] = active_case;
		value["checks"] = std::move(checks);
		cases.emplace_back(std::move(value));
		checks.clear();
		active_case.clear();
	}
	void Skip(std::string const& id, std::string const& reason) {
		Finish();
		json::Object value;
		value["id"] = id;
		value["skipped"] = reason;
		cases.emplace_back(std::move(value));
	}
	void Write(fs::path const& directory, bool success, std::string const& failure,
			   json::Object evidence) {
		Finish();
		report["schema"] = "automation-neutral-runtime-e2e-v1";
		report["success"] = success;
		report["failure"] = failure;
		report["runtime_log"] = "runtime.log";
		report["passed_checks"] = static_cast<json::Integer>(passed);
		report["cases"] = std::move(cases);
		report["evidence"] = std::move(evidence);
		std::ofstream output(directory / "result.json", std::ios::binary | std::ios::trunc);
		Require(output.is_open(), "Cannot open result.json");
		agi::JsonWriter::Write(report, output);
		output << '\n';
		output.close();
		Require(!output.fail(), "Cannot write result.json");
	}
};

class Selection final : public AutomationSelection {
	std::set<AssDialogue *> selected;
	AssDialogue *active = nullptr;

	public:
	[[nodiscard]] std::set<AssDialogue *> const& GetSelectedSet() const override { return selected; }
	[[nodiscard]] AssDialogue *GetActiveLine() const override { return active; }
	[[nodiscard]] std::unique_ptr<PreparedUpdate> PrepareSelectionAndActive(
		std::set<AssDialogue *> value, AssDialogue *line, bool) override {
		struct Update final : PreparedUpdate {
			Selection& owner;
			std::set<AssDialogue *> selected;
			AssDialogue *active;
			Update(Selection& owner, std::set<AssDialogue *> selected, AssDialogue *active)
				: owner(owner), selected(std::move(selected)), active(active) {}
			void Install() noexcept override {
				owner.selected.swap(selected);
				owner.active = active;
			}
			void Publish() override {}
		};
		return std::make_unique<Update>(*this, std::move(value), line);
	}
	void Select(AssFile& ass, std::initializer_list<int> rows, int active_row) {
		selected.clear();
		for (int row : rows) selected.insert(&Line(ass, row));
		active = &Line(ass, active_row);
	}
	[[nodiscard]] std::vector<int> Rows() const {
		std::vector<int> rows;
		rows.reserve(selected.size());
		for (auto const *line : selected) rows.push_back(line->Row);
		std::ranges::sort(rows);
		return rows;
	}
};

class RuntimeServices final : public AutomationRuntimeServices {
	std::string translation_prefix;
	std::string module_identity;
	mutable std::string clipboard;

	static int OpenHostModule(lua_State *state) {
		lua_newtable(state);
		lua_pushvalue(state, lua_upvalueindex(1));
		lua_setfield(state, -2, "identity");
#ifdef _WIN32
		lua_pushboolean(state, true);
#else
		lua_pushboolean(state, false);
#endif
		lua_setfield(state, -2, "has_text_extents");
		return 1;
	}

	public:
	mutable std::vector<std::string> warnings;
	mutable std::vector<std::string> errors;
	mutable int text_extent_calls = 0;
	explicit RuntimeServices(std::string translation_prefix = "translated:", std::string module_identity = "neutral-host-module", std::string clipboard = {})
		: translation_prefix(std::move(translation_prefix)), module_identity(std::move(module_identity)), clipboard(std::move(clipboard)) {}
	std::string Translate(std::string const& text) const override { return translation_prefix + text; }
	std::string GetClipboard() const override { return clipboard; }
	bool SetClipboard(std::string const& text) const override {
		if (text == "reject clipboard write") return false;
		if (text == "throw clipboard error") throw AutomationError("clipboard service failure");
		clipboard = text;
		return true;
	}
	bool CalculateTextExtents(AutomationTextExtentsContext& context, AssStyle const& style, std::string const& text,
							  double& width, double& height, double& descent, double& external_leading) const override {
#ifdef _WIN32
		++text_extent_calls;
		if (text == "unmeasurable") {
			return false;
		}
		return context.Calculate(style, text, width, height, descent, external_leading);
#else
		(void)context;
		(void)style;
		(void)text;
		(void)width;
		(void)height;
		(void)descent;
		(void)external_leading;
		return false;
#endif
	}
	void InstallLuaModules(lua_State *state) const override {
		lua_getglobal(state, "package");
		lua_getfield(state, -1, "preload");
		lua_pushlstring(state, module_identity.data(), module_identity.size());
		lua_pushcclosure(state, OpenHostModule, 1);
		lua_setfield(state, -2, "neutral_host");
		lua_pop(state, 2);
	}
	void LogWarning(std::string const& message) const override { warnings.push_back(message); }
	void LogError(std::string const& message) const override { errors.push_back(message); }
};

class FeatureRegistry final : public AutomationFeatureRegistry {
	public:
	std::map<std::string, AutomationMacro *> macros;
	std::map<std::string, AutomationExportFilter *> filters;
	int macro_activations = 0;
	int macro_deactivations = 0;
	int filter_activations = 0;
	int filter_deactivations = 0;
	bool ActivateMacro(AutomationMacro& macro) override {
		if (!macros.emplace(macro.Name(), &macro).second) return false;
		++macro_activations;
		return true;
	}
	void DeactivateMacro(AutomationMacro& macro) override {
		auto it = macros.find(macro.Name());
		Require(it != macros.end() && it->second == &macro, "Deactivated unknown macro");
		macros.erase(it);
		++macro_deactivations;
	}
	void ActivateFilter(AutomationExportFilter& filter) override {
		auto original = filter.Name();
		int suffix = 2;
		while (filters.contains(filter.Name())) filter.SetName(original + " (" + std::to_string(suffix++) + ")");
		filters.emplace(filter.Name(), &filter);
		++filter_activations;
	}
	void DeactivateFilter(AutomationExportFilter& filter) override {
		auto it = filters.find(filter.Name());
		Require(it != filters.end() && it->second == &filter, "Deactivated unknown filter");
		filters.erase(it);
		++filter_deactivations;
	}
	[[nodiscard]] AutomationMacro& Find(std::string_view display) const {
		for (auto const& [name, macro] : macros)
			if (macro->Display() == display) return *macro;
		throw std::runtime_error("Macro unavailable: " + std::string(display));
	}
};

class Observation final : public AutomationInvocationObserver {
	public:
	std::vector<AutomationInvocationOutcome> outcomes;
	std::vector<AutomationRuntimeStateSnapshot> snapshots;
	void OnRuntimeStateSnapshot(AutomationRuntimeStateSnapshot const& value) override { snapshots.push_back(value); }
	void OnInvocationFinished(AutomationInvocationOutcome outcome) override { outcomes.push_back(outcome); }
};

AutomationDialogControl& Control(AutomationDialog& dialog, std::string_view name) {
	for (auto& control : dialog.controls)
		if (control.name == name) return control;
	throw std::runtime_error("Missing dialog control " + std::string(name));
}

void SetDialogValues(AutomationDialog& dialog, bool for_export) {
	std::get<AutomationDialogEdit>(Control(dialog, "prefix").value).value = for_export ? "export:|%" : "accepted:|%";
	std::get<AutomationDialogEdit>(Control(dialog, "notes").value).value = for_export ? "export\nnotes" : "two\nlines";
	std::get<AutomationDialogIntEdit>(Control(dialog, "offset").value).value = for_export ? -125 : 250;
	std::get<AutomationDialogFloatEdit>(Control(dialog, "factor").value).value = 1.5;
	std::get<AutomationDialogDropdown>(Control(dialog, "style").value).value = "Emphasis";
	std::get<AutomationDialogCheckbox>(Control(dialog, "enabled").value).value = true;
	std::get<AutomationDialogColor>(Control(dialog, "rgb").value).value = agi::Color("#336699");
	std::get<AutomationDialogColor>(Control(dialog, "rgba").value).value = agi::Color(0x12, 0x34, 0x56, 0x78);
	std::get<AutomationDialogEdit>(Control(dialog, "alpha").value).value = "&H80&";
}

struct UiState {
	bool cancel_dialog = false;
	int cancel_at_percent = 0;
	int dialog_count = 0;
	int open_count = 0;
	int save_count = 0;
	int progress_updates = 0;
	std::string title;
	std::string message;
	std::string log;
	std::ofstream runtime_log;
	std::function<void()> during_dialog;
	std::shared_ptr<Observation> observation = std::make_shared<Observation>();
	std::shared_ptr<LuaWorkspaceRunRequest const> workspace;
};

class Progress final : public AutomationProgress {
	UiState& state;
	int percent = 0;

	public:
	explicit Progress(UiState& state) : state(state) {}
	void SetIndeterminate() override {}
	void SetTitle(std::string const& value) override { state.title = value; }
	void SetMessage(std::string const& value) override { state.message = value; }
	void SetProgress(int64_t current, int64_t maximum) override {
		Require(maximum > 0, "Invalid progress maximum");
		percent = static_cast<int>(current * 100 / maximum);
		++state.progress_updates;
	}
	void Log(std::string const& value) override {
		state.log += value;
		state.runtime_log << value;
		state.runtime_log.flush();
		std::cerr << value;
	}
	bool IsCancelled() override { return state.cancel_at_percent > 0 && percent >= state.cancel_at_percent; }
	[[nodiscard]] int GetTraceLevel() const override { return 5; }
	void ShowDialog(AutomationDialog& dialog) override {
		++state.dialog_count;
		Require(dialog.controls.size() == 10, "Dialog did not preserve all supported control kinds");
		Require(dialog.buttons.size() == 2 && dialog.buttons[0].role == AutomationDialogButtonRole::Ok &&
					dialog.buttons[1].role == AutomationDialogButtonRole::Cancel,
				"Dialog did not preserve button roles");
		Require(std::get<AutomationDialogLabel>(Control(dialog, "heading").value).label == "Subtitle values", "Label text changed");
		Require(Control(dialog, "prefix").hint == "Prefix" && Control(dialog, "notes").height == 2, "Dialog layout or hint changed");
		Require(std::get<AutomationDialogEdit>(Control(dialog, "notes").value).multiline, "Textbox lost multiline semantics");
		auto const& offset = std::get<AutomationDialogIntEdit>(Control(dialog, "offset").value);
		auto const& factor = std::get<AutomationDialogFloatEdit>(Control(dialog, "factor").value);
		Require(offset.min == -500 && offset.max == 500 && factor.step == 0.25, "Numeric dialog constraints changed");
		Require(std::get<AutomationDialogDropdown>(Control(dialog, "style").value).items == std::vector<std::string>{"Default", "Emphasis"}, "Dropdown choices changed");
		Require(std::get<AutomationDialogColor>(Control(dialog, "rgba").value).alpha, "Coloralpha lost alpha");
		if (state.during_dialog) state.during_dialog();
		SetDialogValues(dialog, false);
		dialog.button_pushed = state.cancel_dialog ? 1 : 0;
	}
	std::vector<agi::fs::path> RequestOpenFiles(AutomationOpenFileDialogRequest const& request) override {
		++state.open_count;
		Require(request.multiple && request.must_exist && request.message == "Choose input", "Open dialog request changed");
		return {"input-one.ass", "input-two.ass"};
	}
	agi::fs::path RequestSaveFile(AutomationSaveFileDialogRequest const& request) override {
		++state.save_count;
		Require(request.message == "Choose output" && request.file == "output.ass", "Save dialog request changed");
		return "chosen-output.ass";
	}
};

class Runner final : public AutomationRunner {
	UiState& state;

	public:
	explicit Runner(UiState& state) : state(state) {}
	void Run(std::function<void(AutomationProgress *)> task) override {
		Progress progress(state);
		task(&progress);
	}
};

class Ui final : public AutomationUiProxy {
	public:
	mutable UiState state;
	std::shared_ptr<AutomationInvocationObserver> BeginInvocationObservation(AutomationInvocation const&) const override { return state.observation; }
	std::shared_ptr<LuaWorkspaceRunRequest const> GetWorkspaceRunRequest(AutomationInvocation const&) const override { return state.workspace; }
	std::unique_ptr<AutomationRunner> CreateWorkspaceBackgroundScriptRunner(std::shared_ptr<LuaWorkspaceRunRequest const> const&, std::string const&) const override {
		return std::make_unique<Runner>(state);
	}
	void ShowStatus(std::string const& value, int) override { state.message = value; }
	bool SupportsInteractiveDialogs() const override { return true; }
	std::unique_ptr<AutomationRunner> CreateBackgroundScriptRunner(std::string const&, AutomationUiAnchor) const override {
		return std::make_unique<Runner>(state);
	}
	void ShowDialog(AutomationProgress& sink, AutomationDialog& dialog) override { sink.ShowDialog(dialog); }
	std::vector<agi::fs::path> RequestOpenFiles(AutomationProgress& sink, AutomationOpenFileDialogRequest const& request) override { return sink.RequestOpenFiles(request); }
	agi::fs::path RequestSaveFile(AutomationProgress& sink, AutomationSaveFileDialogRequest const& request) override { return sink.RequestSaveFile(request); }
	std::shared_ptr<agi::FileDialogService> GetFileDialogService() const override { return {}; }
	bool CanFocusSubtitleEditBox() const override { return false; }
	std::optional<AutomationSubtitleEditBoxCursor> TryGetSubtitleEditBoxCursor() const override { return std::nullopt; }
	std::optional<AutomationVisualGuideSnapshot> TryGetVisualGuides() const override { return std::nullopt; }
	bool ScrollAudioToTime(int) override { return false; }
	bool FocusSubtitleEditBox() override { return false; }
	bool SetSubtitleEditBoxCursor(int, bool) override { return false; }
	bool SetSubtitleEditBoxSelection(int, int) override { return false; }
};

class Media final : public AutomationMediaState {
	int width;
	int height;
	int frame_duration;

	public:
	Media(int width, int height, int frame_duration) : width(width), height(height), frame_duration(frame_duration) {}
	[[nodiscard]] AutomationMediaSnapshot CaptureSnapshot() const override {
		return {.has_video = true, .video_width = width, .video_height = height, .has_timecodes = true};
	}
	[[nodiscard]] std::optional<int> FrameFromMs(int ms) const override { return ms / frame_duration; }
	[[nodiscard]] std::optional<int> MsFromFrame(int frame) const override { return frame * frame_duration; }
	[[nodiscard]] std::optional<AutomationVideoInfo> TryGetVideoInfo() const override { return AutomationVideoInfo{.width = width, .height = height, .aspect_ratio = static_cast<double>(width) / height, .aspect_ratio_type = 0}; }
	[[nodiscard]] std::vector<int> GetKeyframes() const override { return {0, 25, 80}; }
	[[nodiscard]] std::optional<AutomationAudioSelection> TryGetAudioSelection() const override { return std::nullopt; }
};

struct HostValues {
	std::string filename = "session.ass";
	std::string script_directory;
	std::string style_storage;
	int video_width = 1280;
	int video_height = 720;
	int frame_duration = 40;
};

class Host final : public AutomationHost {
	AssFile& ass;
	HostValues const values;
	::Media media;

	public:
	::Ui ui;
	std::shared_ptr<AutomationMutationJournal> journal = std::make_shared<AutomationMutationJournal>();
	explicit Host(AssFile& ass, HostValues values = {})
		: ass(ass), values(std::move(values)), media(this->values.video_width, this->values.video_height, this->values.frame_duration) {}
	bool HasProjectContext() const override { return true; }
	void const *ProjectContextIdentity() const override { return &ass; }
	AutomationProjectSnapshot CaptureProjectSnapshot() const override {
		AutomationProjectSnapshot result;
		result.subtitle_file = values.filename;
		result.script_filename = values.filename;
		result.style_storage = values.style_storage;
		result.info_count = static_cast<int>(ass.Info.size());
		result.style_count = static_cast<int>(ass.Styles.size());
		for (auto const& line : ass.Events) {
			++result.event_count;
			if (line.Comment)
				++result.comment_count;
			else
				++result.dialogue_count;
		}
		ass.GetResolution(result.play_res_x, result.play_res_y);
		return result;
	}
	AutomationMediaState const& Media() const override { return media; }
	AutomationUiProxy& Ui() override { return ui; }
	AutomationUiProxy const& Ui() const override { return ui; }
	std::optional<agi::fs::path> TryGetFileName() const override { return values.filename; }
	agi::fs::path DecodePath(std::string const& path) const override {
		return path == "?script" && !values.script_directory.empty() ? values.script_directory : path;
	}
	std::optional<AutomationProjectPropertiesView> TryGetProjectProperties() const override {
		return AutomationProjectPropertiesView{.style_storage = values.style_storage};
	}
	std::shared_ptr<AutomationMutationJournal> GetMutationJournal() const override { return journal; }
};

class History final {
	AssFile& ass;
	agi::signal::Connection connection;

	public:
	std::vector<std::unique_ptr<AssFile>> states;
	std::vector<std::string> messages;
	explicit History(AssFile& ass) : ass(ass) {
		states.push_back(std::make_unique<AssFile>(ass));
		connection = ass.AddUndoManager([this](AssFileCommit commit) {
			messages.push_back(commit.message);
			states.push_back(std::make_unique<AssFile>(this->ass));
			*commit.commit_id = static_cast<int>(states.size() - 1);
		});
	}
	void Restore(size_t index) { ass = *states.at(index); }
};

bool Rejects(std::function<void()> const& action, std::string_view expected) {
	try {
		action();
	}
	catch (AutomationError const& error) {
		return error.GetMessage().find(expected) != std::string::npos;
	}
	return false;
}

void SaveAndCompare(AssFile& ass, fs::path const& path, Results& results) {
	WriteAssFileForCore(&ass, path, agi::vfr::Framerate(25.0), "utf-8", {.write_extradata = true});
	auto reopened = ReadAssFileForCore(path, "utf-8");
	results.Check("saved_ass_dialogue_roundtrip", DialogueData(reopened) == DialogueData(ass));
	results.Check("saved_ass_styles_roundtrip", reopened.GetStyles() == ass.GetStyles());
	results.Check("saved_ass_resolution_roundtrip", reopened.GetScriptInfo("PlayResX") == "1280" && reopened.GetScriptInfo("PlayResY") == "720");
}

json::Object ExerciseCollections(fs::path const& fixtures, fs::path const& artifacts,
								 std::shared_ptr<RuntimeServices> const& services,
								 std::shared_ptr<Host> const& host, AutomationMacroContext const& context,
								 Results& results) {
	auto source_directory = artifacts / "collection-source";
	fs::create_directories(source_directory);
	fs::copy_file(fixtures / "collection.lua", source_directory / "collection.lua", fs::copy_options::overwrite_existing);
	fs::copy_file(fixtures / "failed-load.lua", source_directory / "failed-load.lua", fs::copy_options::overwrite_existing);
	auto registry = std::make_shared<FeatureRegistry>();
	auto session = std::make_shared<AutomationDebugSession>(AutomationDebugLaunchRequest{.enabled = true, .nonblocking = true});
	int collection_changes = 0;
	AutomationScriptCollection global([&](AutomationScriptMutation, std::shared_ptr<AutomationDebugSession> const& owner) {
		if (session->GetStateSnapshot().invocation_active && owner != session)
			throw AutomationError("Workspace collection guard"); }, [&] { ++collection_changes; });
	AutomationScriptCollection local;
	auto attach = [&](AutomationScriptInstance& script) {
		script.SetAutomationHost(host);
		script.SetFeatureRegistry(registry);
	};
	auto candidate = [&](fs::path const& path) {
		auto attempt = LoadAutomationScript(path, false, services);
		Require(attempt.script != nullptr, "Missing collection candidate");
		attach(*attempt.script);
		return std::move(attempt.script);
	};

	results.Begin("collection_scopes_and_load_failures");
	std::vector<agi::fs::path> directories{source_directory, source_directory / "."};
	auto loaded = LoadAutoloadScripts(directories, services);
	results.Check("same_scope_autoload_alias_is_deduplicated", loaded.scripts.size() == 2 && loaded.error_count == 1 && loaded.diagnostics.size() == 1);
	for (auto const& script : loaded.scripts) attach(*script);
	global.ReplaceAll(std::move(loaded.scripts));
	auto snapshots = global.GetSnapshot(AutomationScriptScope::Global);
	results.Check("failed_script_remains_visible_without_features", snapshots.size() == 2 && std::ranges::count_if(snapshots, [](auto const& value) { return value.loaded; }) == 1 && registry->macros.size() == 1 && registry->filters.size() == 1);
	auto id = AutomationScriptId(source_directory / "collection.lua");
	auto *current = global.FindById(id);
	results.Check("stable_lookup_identifies_loaded_script", current && current->GetVersion() == "1");
	auto const loaded_filename = current->GetFilename();
	results.Check("shared_loaded_lookup_finds_global_script", IsAutomationScriptLoaded(loaded_filename, global.GetScripts(), local.GetScripts()));
	auto failed_entry = std::ranges::find_if(global.GetScripts(), [](auto const& entry) { return !entry->GetLoadedState(); });
	results.Check("shared_loaded_lookup_includes_failed_placeholder", failed_entry != global.GetScripts().end() && IsAutomationScriptLoaded((*failed_entry)->GetFilename(), global.GetScripts(), local.GetScripts()));
	auto local_loaded = LoadAutomationScript(loaded_filename, false, services);
	results.Check("explicit_local_load_succeeds", local_loaded.recognised && local_loaded.script && local_loaded.script->GetLoadedState());
	auto warning_count = services->warnings.size();
	attach(*local_loaded.script);
	local.Add(std::move(local_loaded.script));
	auto local_snapshots = local.GetSnapshot(AutomationScriptScope::Local);
	results.Check("shared_loaded_lookup_finds_local_script_and_rejects_absent_file", IsAutomationScriptLoaded(local.GetScripts().front()->GetFilename(), global.GetScripts(), local.GetScripts()) && !IsAutomationScriptLoaded(source_directory / "missing.lua", global.GetScripts(), local.GetScripts()));
	results.Check("same_file_can_exist_in_two_scopes", local_snapshots.size() == 1 && local_snapshots.front().id == id && local_snapshots.front().scope == AutomationScriptScope::Local && global.GetScripts().size() == 2);
	results.Check("duplicate_macro_does_not_replace_published_owner", registry->macros.size() == 1 && registry->filters.size() == 2 && current->GetRuntimeMacros().size() == 1 && local.GetScripts().front()->GetRuntimeMacros().empty() && services->warnings.size() == warning_count + 1);
	local.RemoveAll();
	results.Check("removing_duplicate_scope_preserves_original_features", registry->macros.size() == 1 && registry->filters.size() == 1 && global.FindById(id) == current);

	results.Begin("collection_workspace_replacement_guard");
	session->BeginInvocation(MakeMacroRunInvocation(registry->Find("Collection/Edit").Name()));
	results.Check("active_workspace_blocks_collection_reload", Rejects([&] { global.Reload(current); }, "Workspace collection guard"));
	results.Check("active_workspace_blocks_collection_remove", Rejects([&] { global.Remove(current); }, "Workspace collection guard"));
	results.Check("active_workspace_blocks_unowned_candidate_replacement", Rejects([&] { global.Replace(current, candidate(current->GetFilename())); }, "Workspace collection guard"));
	results.Check("guard_keeps_published_owner_and_metadata", global.FindById(id) == current && current->GetVersion() == "1" && registry->macros.size() == 1);
	session->EndInvocation();
	fs::copy_file(fixtures / "failed-load.lua", source_directory / "collection.lua", fs::copy_options::overwrite_existing);
	results.Check("failed_replacement_keeps_working_script", Rejects([&] { global.Replace(current, candidate(current->GetFilename())); }, "unloaded Workspace candidate") && global.FindById(id) == current && current->GetVersion() == "1");
	fs::copy_file(fixtures / "collection-v2.lua", source_directory / "collection.lua", fs::copy_options::overwrite_existing);
	session->BeginInvocation(MakeMacroRunInvocation(registry->Find("Collection/Edit").Name()));
	current = global.Replace(current, candidate(current->GetFilename()), session);
	session->EndInvocation();
	results.Check("owning_workspace_atomically_replaces_features", current == global.FindById(id) && current->GetVersion() == "2" && registry->macros.size() == 1 && registry->filters.size() == 1 && services->warnings.size() == warning_count + 1);
	auto outcome = registry->Find("Collection/Edit").Run(context);
	results.Check("published_replacement_executes_new_lua", outcome == AutomationInvocationOutcome::Completed && context.selection->GetActiveLine()->Text.get() == "collection-v2");
	global.Reload(current);
	results.Check("managed_reload_keeps_one_feature_owner", global.FindById(id) == current && current->GetVersion() == "2" && registry->macros.size() == 1 && registry->filters.size() == 1);

	results.Begin("autoload_generation_and_lifetime");
	AutomationScriptReloadGate gate;
	auto earlier = gate.Begin();
	auto earlier_result = LoadAutoloadScripts(directories, services);
	auto latest = gate.Begin();
	auto latest_result = LoadAutoloadScripts(directories, services);
	results.Check("later_generation_invalidates_earlier_loaded_candidates", earlier.IsAlive() && !earlier.IsCurrent() && latest.IsCurrent() && latest.Id() > earlier.Id());
	for (auto const& script : latest_result.scripts) attach(*script);
	if (latest.IsCurrent()) global.ReplaceAll(std::move(latest_result.scripts));
	bool stale_published = false;
	if (earlier.IsCurrent()) {
		stale_published = true;
		global.ReplaceAll(std::move(earlier_result.scripts));
	}
	results.Check("late_result_cannot_replace_published_generation", !stale_published && registry->macros.size() == 1 && registry->filters.size() == 1 && global.FindById(id)->GetVersion() == "2");
	auto lifetime_gate = std::make_unique<AutomationScriptReloadGate>();
	auto expired = lifetime_gate->Begin();
	auto expired_result = LoadAutoloadScripts(directories, services);
	lifetime_gate.reset();
	results.Check("destroyed_host_invalidates_loaded_result_ticket", !expired.IsAlive() && !expired.IsCurrent() && expired_result.scripts.size() == 2);
	global.RemoveAll();
	results.Check("shared_loaded_lookup_clears_removed_scopes", !IsAutomationScriptLoaded(loaded_filename, global.GetScripts(), local.GetScripts()));
	results.Check("collection_cleanup_deactivates_published_features", registry->macros.empty() && registry->filters.empty() && registry->macro_activations == registry->macro_deactivations && registry->filter_activations == registry->filter_deactivations);
	results.Begin("local_reference_parent_traversal_beyond_windows_path_limit");
	auto reference_source = fs::absolute(artifacts / "reference-source");
	fs::create_directories(reference_source);
	auto script_filename = fs::path(u8"local \u03a9.lua");
	fs::copy_file(fixtures / "collection.lua", reference_source / script_filename, fs::copy_options::overwrite_existing);
	auto recovery_directory = reference_source;
	std::string parent_reference;
	while (recovery_directory.native().size() < 238) {
		recovery_directory /= "recovery";
		parent_reference += "../";
	}
	fs::create_directories(recovery_directory);
	auto reference = parent_reference + agi::fs::PathToGenericString(script_filename);
	auto query = recovery_directory / agi::fs::PathFromString(reference);
	results.Check("existing_script_has_over_limit_query_and_short_target", query.native().size() >= 260 && query.lexically_normal().native().size() < 260 && fs::is_regular_file(reference_source / script_filename));
	results.Check("over_limit_query_finds_existing_script", agi::fs::FileExists(query));
	auto recovered = LoadAutomationScript(query.lexically_normal(), false, services);
	results.Check("explicit_recovery_loads_existing_lua", recovered.recognised && recovered.script && recovered.script->GetLoadedState());
	attach(*recovered.script);
	local.Add(std::move(recovered.script));
	auto recovered_outcome = registry->Find("Collection/Edit").Run(context);
	results.Check("recovered_lua_macro_changes_subtitle", recovered_outcome == AutomationInvocationOutcome::Completed && context.selection->GetActiveLine()->Text.get() == "collection-v1");
	local.RemoveAll();
	json::Object evidence;
	evidence["reference_query_chars"] = static_cast<json::Integer>(query.native().size());
	evidence["reference_target_chars"] = static_cast<json::Integer>(query.lexically_normal().native().size());
	evidence["change_notifications"] = collection_changes;
	evidence["macro_activations"] = registry->macro_activations;
	evidence["macro_deactivations"] = registry->macro_deactivations;
	evidence["filter_activations"] = registry->filter_activations;
	evidence["filter_deactivations"] = registry->filter_deactivations;
	evidence["expected_duplicate_macro_diagnostics"] = static_cast<json::Integer>(services->warnings.size() - warning_count);
	return evidence;
}

void ExerciseStripTags(fs::path const& fixtures, std::shared_ptr<RuntimeServices> const& services, Results& results) {
	results.Begin("strip_tags_source_blocks");
	AssFile ass = ReadAssFileForCore(fixtures / "session.ass", "utf-8");
	Line(ass, 0).Text = R"(甲\{literal\}{\i1}B{note}{}C{\p1}m 0 0{\p0}D{bad{nested}E{unfinished)";
	Line(ass, 1).Text = R"({\bord3}unselected)";
	ass.Commit("Initialize tags", AssFile::COMMIT_NEW);
	Selection selection;
	selection.Select(ass, {0}, 0);
	auto host = std::make_shared<Host>(ass);
	AutomationMacroContext context{.ass = &ass, .selection = &selection, .host = host, .document_generation = 23};
	auto registry = std::make_shared<FeatureRegistry>();
	auto script = AutomationEngineRegistry::CreateForEngine("Lua", "automation/autoload/strip-tags.lua", services);
	Require(script && script->GetLoadedState(), "Cannot load the bundled Strip tags macro");
	script->SetAutomationHost(host);
	script->SetFeatureRegistry(registry);
	script->CommitPendingFeatures();
	History history(ass);
	auto outcome = registry->Find(services->Translate("Strip tags")).Run(context);
	results.Check("strip_tags_single_commit", outcome == AutomationInvocationOutcome::Completed && history.messages.size() == 1);
	results.Check("strip_tags_keeps_literal_braces_and_drawings", Line(ass, 0).Text.get() == R"(甲\{literal\}B{}Cm 0 0D{bad{nested}E{unfinished)");
	results.Check("strip_tags_keeps_unselected_rows", Line(ass, 1).Text.get() == R"({\bord3}unselected)");
}

void ExerciseCleanTags(fs::path const& fixtures, std::shared_ptr<RuntimeServices> const& services, Results& results) {
	results.Begin("clean_tags_source_blocks");
	AssFile ass = ReadAssFileForCore(fixtures / "session.ass", "utf-8");
	Line(ass, 0).Text = R"(甲\{literal\}{\i1}{\b1}B\pos(9,8){\pos(10,20)\t(0,500,\pos(3,4))}C)";
	Line(ass, 1).Text = R"({\k10}{\k20}B{\an7\bord2}{\i1}C)";
	ass.Commit("Initialize tags", AssFile::COMMIT_NEW);
	Selection selection;
	selection.Select(ass, {0}, 0);
	auto host = std::make_shared<Host>(ass);
	AutomationMacroContext context{.ass = &ass, .selection = &selection, .host = host, .document_generation = 23};
	auto registry = std::make_shared<FeatureRegistry>();
	auto script = AutomationEngineRegistry::CreateForEngine("Lua", "automation/autoload/cleantags-autoload.lua", services);
	Require(script && script->GetLoadedState(), "Cannot load the bundled Clean Tags macro");
	script->SetAutomationHost(host);
	script->SetFeatureRegistry(registry);
	script->CommitPendingFeatures();
	History history(ass);
	auto outcome = registry->Find(services->Translate("Clean Tags")).Run(context);
	results.Check("clean_tags_single_commit", outcome == AutomationInvocationOutcome::Completed && history.messages.size() == 1);
	results.Check("clean_tags_preserves_text_and_nested_commands", Line(ass, 0).Text.get() == R"({\pos(10,20)}甲\{literal\}{\i1\b1}B\pos(9,8){\t(0,500,\pos(3,4))}C)");
	results.Check("clean_tags_separates_syllables", Line(ass, 1).Text.get() == R"({\an7\k10}{\k20}B{\bord2\i1}C)");
	Line(ass, 0).Text = R"(A{\pos(80,,100)\pos(320,100)}BC)";
	Line(ass, 1).Text = R"({\move(80, 80, 160, 100, 0, 1000)}A{\pos(301,81)}BC)";
	ass.Commit("Seed placement conflicts", AssFile::COMMIT_DIAG_TEXT);
	auto& macro = registry->Find(services->Translate("Clean Tags"));
	results.Check("clean_tags_position_conflicts", macro.Run(context) == AutomationInvocationOutcome::Completed &&
		Line(ass, 0).Text.get() == R"(A{\pos(80,,100)\pos(320,100)}BC)" &&
		Line(ass, 1).Text.get() == R"({\move(80,80,160,100,0,1000)}ABC)");
	Line(ass, 0).Text = R"({\i1}{\b1}A{\clip(2, m 0 0 l 20 20)}B)";
	Line(ass, 1).Text = R"(A{\t(0,500,\pos(3,4))}B{\pos(100,80)}C)";
	ass.Commit("Seed nested placement", AssFile::COMMIT_DIAG_TEXT);
	auto before = DialogueData(ass);
	auto commits = history.messages.size();
	host->ui.state.cancel_at_percent = 85;
	auto cancelled = macro.Run(context);
	results.Check("clean_tags_cancellation", cancelled == AutomationInvocationOutcome::Cancelled && history.messages.size() == commits && DialogueData(ass) == before);
	host->ui.state.cancel_at_percent = 0;
	results.Check("clean_tags_preserves_earlier_transform", macro.Run(context) == AutomationInvocationOutcome::Completed &&
		Line(ass, 0).Text.get() == R"({\i1\b1}A{\clip(2,m 0 0 l 20 20)}B)" &&
		Line(ass, 1).Text.get() == R"(A{\t(0,500,\pos(3,4))}B{\pos(100,80)}C)");
}

void ExerciseResetEdit(fs::path const& fixtures, fs::path const& artifacts, std::shared_ptr<RuntimeServices> const& services, Results& results) {
	results.Begin("language_reset_edit");
	auto ass = ReadAssFileForCore("tests/fixtures/ass-language/restore.ass", "utf-8");
	auto const original = DialogueData(ass);
	SubtitleHistory history;
	agi::signal::Connection connection = ass.AddUndoManager([&](AssFileCommit commit) { history.Record(ass, commit, {}, 10); });
	ass.Commit("Initialize restore", AssFile::COMMIT_NEW);
	{
		Selection selection;
		selection.Select(ass, {0}, 0);
		auto host = std::make_shared<Host>(ass);
		AutomationMacroContext context{.ass = &ass, .selection = &selection, .host = host, .document_generation = 24};
		auto registry = std::make_shared<FeatureRegistry>();
		auto script = AutomationEngineRegistry::CreateForEngine("Lua", fixtures / "ass-cycles.lua", services);
		script->SetAutomationHost(host);
		script->SetFeatureRegistry(registry);
		script->CommitPendingFeatures();
		results.Check("reset_macro_completed", registry->Find("Cycles/Restore").Run(context) == AutomationInvocationOutcome::Completed);
	}
	auto const path = artifacts / "reset.ass";
	WriteAssFileForCore(&ass, path, {}, "utf-8", {});
	auto reopened = ReadAssFileForCore(path, "utf-8");
	results.Check("reset_saved_and_reopened", DialogueData(reopened) == DialogueData(ass) && reopened.Events.size() == 3 &&
		Line(reopened, 0).Text.get() == R"({\rAlt\bord9\bord}A{\bord8}B{\bord}C)" &&
		Line(reopened, 1).Text.get() == "ABC" && Line(reopened, 2).Text.get() == R"({\rAlt2}XYZ)");
	results.Check("reset_one_undo", history.Undo(ass, [](SubtitleHistoryBookmark const&) {}) && !history.CanUndo() && DialogueData(ass) == original);
}

void ExerciseMotionEdit(fs::path const& fixtures, fs::path const& artifacts, std::shared_ptr<RuntimeServices> const& services, Results& results) {
	results.Begin("motion_edit");
	auto ass = ReadAssFileForCore(fixtures / "session.ass", "utf-8");
	Line(ass, 0).Text = R"({\move(1, 2.0,3,4,0,800)}A)";
	Line(ass, 2).Text = R"({\move(-4,5,6,7,10,900)\t(2,\blur4)}B)";
	results.Check("create_fold", ass.Folding().Create(ass, 0, 2));
	auto const original = DialogueData(ass);
	SubtitleHistory history;
	agi::signal::Connection connection = ass.AddUndoManager([&](AssFileCommit commit) { history.Record(ass, commit, {}, 10); });
	ass.Commit("Initialize motion", AssFile::COMMIT_NEW);
	{
		Selection selection;
		selection.Select(ass, {0, 2}, 0);
		auto host = std::make_shared<Host>(ass);
		AutomationMacroContext context{.ass = &ass, .selection = &selection, .host = host};
		auto registry = std::make_shared<FeatureRegistry>();
		auto script = AutomationEngineRegistry::CreateForEngine("Lua", fixtures / "ass-cycles.lua", services);
		script->SetAutomationHost(host);
		script->SetFeatureRegistry(registry);
		script->CommitPendingFeatures();
		using enum AutomationInvocationOutcome;
		results.Check("cancel", registry->Find("Motion/Cancel").Run(context) == Cancelled && DialogueData(ass) == original && !history.CanUndo());
		results.Check("late_failure", registry->Find("Motion/Invalid").Run(context) == Failed && DialogueData(ass) == original && !history.CanUndo());
		auto& last = Line(ass, 2);
		auto const valid = last.Text.get();
		last.Text = R"({\move(-4,5,6,7,10,900)\t(0,100,\clip(1,,3,4))}B)";
		auto const malformed = DialogueData(ass);
		results.Check("late_child_failure", registry->Find("Motion/Child").Run(context) == Failed &&
			DialogueData(ass) == malformed && !history.CanUndo());
		Line(ass, 2).Text = valid;
		results.Check("shift", registry->Find("Motion/Shift").Run(context) == Completed &&
			Line(ass, 0).Text.get() == R"({\move(6, 2.0,8,4,0,800)}A)" && Line(ass, 1).Text.get() == "Second line" &&
			Line(ass, 2).Text.get() == R"({\move(1,5,11,7,10,900)\t(2,\blur4)}B)");
		results.Check("selection_and_fold", selection.Rows() == std::vector<int>{0, 2} && selection.GetActiveLine() == &Line(ass, 0) &&
			ass.Folding().Groups().size() == 1 && ass.Folding().SourceToDisplay(2) == -1);
	}
	auto const edited = DialogueData(ass);
	auto restore = [](SubtitleHistoryBookmark const&) {};
	results.Check("one_undo", history.Undo(ass, restore) && !history.CanUndo() && DialogueData(ass) == original);
	results.Check("redo", history.Redo(ass, restore) && DialogueData(ass) == edited);
	auto const path = artifacts / "motion.ass";
	WriteAssFileForCore(&ass, path, {}, "utf-8", {.write_extradata = true});
	auto reopened = ReadAssFileForCore(path, "utf-8");
	results.Check("reopen", DialogueData(reopened) == edited && reopened.Folding().Groups().size() == 1);
}

void ExerciseFullwidth(fs::path const& fixtures, std::shared_ptr<RuntimeServices> const& services, Results& results) {
	results.Begin("unicode_fullwidth");
	AssFile ass = ReadAssFileForCore(fixtures / "session.ass", "utf-8");
	Line(ass, 0).Text = R"({\i1}Az字😀)";
	ass.Commit("Initialize fullwidth", AssFile::COMMIT_NEW);
	Selection selection;
	selection.Select(ass, {0}, 0);
	auto host = std::make_shared<Host>(ass);
	AutomationMacroContext context{.ass = &ass, .selection = &selection, .host = host, .document_generation = 23};
	auto registry = std::make_shared<FeatureRegistry>();
	auto script = AutomationEngineRegistry::CreateForEngine("Lua", "automation/autoload/macro-2-mkfullwitdh.lua", services);
	Require(script && script->GetLoadedState(), "Cannot load the bundled fullwidth macro");
	script->SetAutomationHost(host);
	script->SetFeatureRegistry(registry);
	script->CommitPendingFeatures();
	History history(ass);
	auto outcome = registry->Find(services->Translate("Make fullwidth")).Run(context);
	results.Check("fullwidth_preserves_tags_and_multibyte_text", outcome == AutomationInvocationOutcome::Completed && Line(ass, 0).Text.get() == R"({\i1}Ａｚ字😀)");
	results.Check("fullwidth_single_undo", history.messages.size() == 1);
	history.Restore(0);
	results.Check("fullwidth_undo_restores_input", Line(ass, 0).Text.get() == R"({\i1}Az字😀)");
}

void ExerciseScalarCycles(fs::path const& fixtures, std::shared_ptr<RuntimeServices> const& services, Results& results) {
	results.Begin("ass_scalar_cycles");
	AssFile ass = ReadAssFileForCore(fixtures / "session.ass", "utf-8");
	Line(ass, 0).Text = R"({\blur1\t(0,500,\blur6)\bord2.000\vendor42}甲{备注}{\blur3}乙|)";
	Line(ass, 1).Text = R"(乙{\blur2})";
	ass.SetScriptInfo("ScaledBorderAndShadow", "yes");
	ass.Styles.back().outline_w = 5;
	ass.Styles.back().UpdateData();
	ass.Commit("Initialize cycles", AssFile::COMMIT_NEW);
	auto original = DialogueData(ass);
	Selection selection;
	selection.Select(ass, {0, 1}, 0);
	auto host = std::make_shared<Host>(ass);
	AutomationMacroContext context{.ass = &ass, .selection = &selection, .host = host, .document_generation = 23};
	auto registry = std::make_shared<FeatureRegistry>();
	auto script = AutomationEngineRegistry::CreateForEngine("Lua", fixtures / "ass-cycles.lua", services);
	results.Check("cycles_module_registered_during_script_load", script && script->GetLoadedState());
	script->SetAutomationHost(host);
	script->SetFeatureRegistry(registry);
	script->CommitPendingFeatures();
	History history(ass);
	auto outcome = registry->Find("Cycles/Cancel").Run(context);
	results.Check("cycles_cancel_discards_staged_rows", outcome == AutomationInvocationOutcome::Cancelled && DialogueData(ass) == original && history.messages.empty());
	outcome = registry->Find("Cycles/Reject").Run(context);
	results.Check("cycles_invalid_alpha_rejects_batch", outcome == AutomationInvocationOutcome::Failed && host->ui.state.log.find("invalid_value") != std::string::npos && DialogueData(ass) == original && history.messages.empty());
	outcome = registry->Find("Cycles/Blur").Run(context);
	results.Check("cycles_exact_write_once", outcome == AutomationInvocationOutcome::Completed && history.messages.size() == 1 &&
												 Line(ass, 0).Text.get() == R"({\blur1.2\t(0,500,\blur6)\bord2.000\vendor42}甲{备注}{\blur3}乙|)" && Line(ass, 1).Text.get() == R"({\blur0.6}乙{\blur2})");
	Line(ass, 0).Text = R"({\bord3.5\alpha&H80&\1a&H12&}A)";
	Line(ass, 1).Text = R"({\bord4\alpha&H28&}B)";
	ass.Commit("Seed non-sequence values", AssFile::COMMIT_DIAG_TEXT);
	auto before = history.messages.size();
	for (auto name : {"Cycles/Border", "Cycles/Alpha"}) {
		auto result = registry->Find(name).Run(context);
		++before;
		results.Check(name, result == AutomationInvocationOutcome::Completed && history.messages.size() == before);
	}
	results.Check("cycles_border_alpha_nonsequence", Line(ass, 0).Text.get() == R"({\bord1\alpha&HFF&\1a&H12&}A)" && Line(ass, 1).Text.get() == R"({\bord1\alpha&H00&}B)");
	Line(ass, 0).Text = R"({\fad(1000,0)}A)";
	Line(ass, 1).Text = "ABC";
	ass.Commit("Seed language service input", AssFile::COMMIT_DIAG_TEXT);
	before = history.messages.size();
	outcome = registry->Find("Cycles/Semantic").Run(context);
	results.Check("language_preview_uses_staged_row_and_one_commit", outcome == AutomationInvocationOutcome::Completed && history.messages.size() == before + 1 &&
																		 Line(ass, 0).Text.get() == R"({\fad(1000,0)}A)" && Line(ass, 1).Text.get() == R"(A{\blur3}B{\blur0}C)");
}

void ExerciseMacroSelection(fs::path const& fixtures, std::shared_ptr<RuntimeServices> const& services, Results& results) {
	results.Begin("macro_selection_after_line_replacement");
	struct ControllerSelection final : public AutomationSelection {
		SelectionController controller;
		AssDialogue *borrowed_line = nullptr;
		bool borrows_ready = false;
		int retire_count = 0;
		agi::signal::Connection active_conn;

		struct Prepared final : public PreparedUpdate {
			SelectionController *controller;
			SelectionController::PreparedSelection prepared;
			Prepared(SelectionController *controller, SelectionController::PreparedSelection prepared)
				: controller(controller), prepared(std::move(prepared)) {}
			void Install() noexcept override { controller->InstallSelection(prepared); }
			void Publish() override { controller->PublishSelection(prepared); }
		};

		explicit ControllerSelection(AssFile& ass)
			: controller(&ass)
			, active_conn(controller.AddActiveLineListener([this](AssDialogue *line) {
				borrowed_line = line;
				borrows_ready = line != nullptr;
			})) {}
		[[nodiscard]] std::set<AssDialogue *> const& GetSelectedSet() const override { return controller.GetSelectedSet(); }
		[[nodiscard]] AssDialogue *GetActiveLine() const override { return controller.GetActiveLine(); }
		void RetireSubtitleRowBorrows(bool keep_active_line) noexcept override {
			++retire_count;
			if (keep_active_line) {
				return;
			}
			borrowed_line = nullptr;
			borrows_ready = false;
		}
		[[nodiscard]] std::unique_ptr<PreparedUpdate> PrepareSelectionAndActive(
			std::set<AssDialogue *> value, AssDialogue *line, bool force_active_announce) override {
			auto prepared = controller.PrepareSelectionAndActive(std::move(value), line);
			if (force_active_announce)
				prepared.active_changed = true;
			return std::make_unique<Prepared>(&controller, std::move(prepared));
		}
		void Select(AssFile& ass, std::initializer_list<int> rows, int active_row) {
			std::set<AssDialogue *> selected;
			for (int row : rows) selected.insert(&Line(ass, row));
			controller.SetSelectionAndActive(std::move(selected), &Line(ass, active_row));
		}
	};

	AssFile ass = ReadAssFileForCore(fixtures / "session.ass", "utf-8");
	ass.Commit("Initialize selection", AssFile::COMMIT_NEW);
	ControllerSelection selection(ass);
	auto host = std::make_shared<Host>(ass);
	AutomationMacroContext context{.ass = &ass, .selection = &selection, .host = host};
	auto registry = std::make_shared<FeatureRegistry>();
	auto script = AutomationEngineRegistry::CreateFromFile(fixtures / "selection.lua", services);
	results.Check("selection_script_loaded", script && script->GetLoadedState());
	script->SetAutomationHost(host);
	script->SetFeatureRegistry(registry);
	script->CommitPendingFeatures();

	// Establish navigation history before replacing the active line and observe
	// that the new selection is live at commit time while displaced lines survive signals.
	selection.Select(ass, {0}, 0);
	selection.Select(ass, {0, 1}, 1);
	AssDialogue *previous_active = selection.GetActiveLine();
	int const previous_active_id = previous_active->Id;
	bool commit_observed_live_selection = false;
	agi::signal::Connection commit_conn = ass.AddCommitListener([&](int, AssDialogue const *) {
		commit_observed_live_selection =
			selection.GetActiveLine() == &Line(ass, 1) &&
			selection.GetActiveLine() != previous_active &&
			selection.borrowed_line == nullptr && !selection.borrows_ready;
	});
	bool old_line_readable_during_selection_signal = false;
	agi::signal::Connection signal_conn = selection.controller.AddSelectionListener([&] {
		if (previous_active)
			old_line_readable_during_selection_signal = previous_active->Id == previous_active_id;
	});
	auto outcome = registry->Find("Selection/Replace").Run(context);
	commit_conn.Disconnect();
	signal_conn.Disconnect();
	results.Check("commit_observes_live_selection_with_retired_borrows", commit_observed_live_selection);
	results.Check("replaced_line_stays_alive_during_selection_signal", old_line_readable_during_selection_signal);
	results.Check("implicit_selection_uses_committed_lines", outcome == AutomationInvocationOutcome::Completed &&
		Line(ass, 1).Text.get() == "replacement" && selection.GetActiveLine() == &Line(ass, 1) &&
		selection.GetSelectedSet() == std::set{&Line(ass, 0), &Line(ass, 1)} &&
		selection.borrowed_line == &Line(ass, 1) && selection.borrows_ready);
	results.Check("navigation_history_not_polluted_by_line_replacement",
		selection.controller.CanNavigateSelectionBack() && selection.controller.NavigateSelectionBack() &&
		selection.GetActiveLine() == &Line(ass, 0));

	// Verify selection-listener failure leaves retired UI borrows cleared and selection live.
	selection.Select(ass, {0, 1}, 1);
	AssDialogue *before_sel_fault = selection.GetActiveLine();
	struct SelectionFault {};
	agi::signal::Connection sel_fault = selection.controller.AddSelectionListener([] { throw SelectionFault{}; });
	bool sel_fault_caught = false;
	try {
		(void)registry->Find("Selection/Replace").Run(context);
	}
	catch (SelectionFault const&) {
		sel_fault_caught = true;
	}
	sel_fault.Disconnect();
	results.Check("selection_fault_retires_borrows_and_keeps_live_selection",
		sel_fault_caught && selection.GetActiveLine() == &Line(ass, 1) &&
		selection.GetActiveLine() != before_sel_fault &&
		selection.GetSelectedSet() == std::set{&Line(ass, 0), &Line(ass, 1)} &&
		selection.borrowed_line == nullptr && !selection.borrows_ready);

	// Verify commit-listener failure also leaves borrows retired and selection live.
	selection.Select(ass, {0, 1}, 1);
	AssDialogue *before_commit_fault = selection.GetActiveLine();
	struct CommitFault {};
	agi::signal::Connection commit_fault = ass.AddCommitListener([](int, AssDialogue const *) { throw CommitFault{}; });
	bool commit_fault_caught = false;
	try {
		(void)registry->Find("Selection/Replace").Run(context);
	}
	catch (CommitFault const&) {
		commit_fault_caught = true;
	}
	commit_fault.Disconnect();
	results.Check("commit_fault_retires_borrows_and_keeps_live_selection",
		commit_fault_caught && selection.GetActiveLine() == &Line(ass, 1) &&
		selection.GetActiveLine() != before_commit_fault &&
		selection.borrowed_line == nullptr && !selection.borrows_ready);

	// Explicit selection table + active row (fast path without full scan).
	selection.Select(ass, {0, 2}, 2);
	outcome = registry->Find("Selection/ExplicitActive").Run(context);
	results.Check("explicit_selection_table_selects_requested_active_line",
		outcome == AutomationInvocationOutcome::Completed &&
		Line(ass, 2).Text.get() == "explicit active replacement" &&
		selection.GetActiveLine() == &Line(ass, 2) &&
		selection.GetSelectedSet() == std::set{&Line(ass, 0), &Line(ass, 2)} &&
		selection.borrowed_line == &Line(ass, 2) && selection.borrows_ready);

	// Retire stale secondary rows without notifying active-line consumers.
	selection.Select(ass, {0}, 0);
	AssDialogue *unchanged_active = selection.GetActiveLine();
	int const retires_before = selection.retire_count;
	int active_events = 0;
	agi::signal::Connection active_observer = selection.controller.AddActiveLineListener([&] { ++active_events; });
	outcome = registry->Find("Selection/DeleteOther").Run(context);
	active_observer.Disconnect();
	results.Check("non_active_delete_does_not_seek", active_events == 0);
	results.Check("deleting_non_active_line_rebinds_retired_borrows",
		outcome == AutomationInvocationOutcome::Completed &&
		ass.Events.size() == 2 && selection.retire_count > retires_before &&
		selection.GetActiveLine() == unchanged_active &&
		selection.borrowed_line == unchanged_active && selection.borrows_ready);

	// Reload fresh 3-line fixture for shift / invalid-row / delete-to-empty checks.
	ass = ReadAssFileForCore(fixtures / "session.ass", "utf-8");
	ass.Commit("Reset selection fixture", AssFile::COMMIT_NEW);
	selection.Select(ass, {0, 2}, 2);
	outcome = registry->Find("Selection/Shift").Run(context);
	results.Check("empty_selection_follows_replaced_active_line", outcome == AutomationInvocationOutcome::Completed &&
		ass.Events.size() == 2 && Line(ass, 1).Text.get() == "shifted replacement" &&
		selection.GetActiveLine() == &Line(ass, 1) && selection.GetSelectedSet() == std::set{&Line(ass, 1)} &&
		selection.borrowed_line == &Line(ass, 1) && selection.borrows_ready);

	{
		auto invalid_services = std::make_shared<RuntimeServices>();
		auto invalid_registry = std::make_shared<FeatureRegistry>();
		auto invalid_script = AutomationEngineRegistry::CreateFromFile(fixtures / "selection.lua", invalid_services);
		invalid_script->SetAutomationHost(host);
		invalid_script->SetFeatureRegistry(invalid_registry);
		invalid_script->CommitPendingFeatures();
		outcome = invalid_registry->Find("Selection/InvalidRow").Run(context);
		results.Check("non_dialogue_selection_row_logs_error_and_keeps_live_active_line",
			outcome == AutomationInvocationOutcome::Completed && !invalid_services->errors.empty() &&
			Line(ass, 1).Text.get() == "invalid row replacement" &&
			selection.GetActiveLine() == &Line(ass, 1) && selection.GetSelectedSet() == std::set{&Line(ass, 1)});
	}

	auto& remove = registry->Find("Selection/Delete");
	outcome = remove.Run(context);
	results.Check("deleted_active_line_selects_survivor", outcome == AutomationInvocationOutcome::Completed &&
		ass.Events.size() == 1 && selection.GetActiveLine() == &Line(ass, 0) && selection.GetSelectedSet() == std::set{&Line(ass, 0)});
	outcome = remove.Run(context);
	results.Check("no_dialogue_clears_selection", outcome == AutomationInvocationOutcome::Completed &&
		ass.Events.empty() && !selection.GetActiveLine() && selection.GetSelectedSet().empty());

	// A host without selection listeners still needs a live selection when publication fails.
	ass = ReadAssFileForCore(fixtures / "session.ass", "utf-8");
	ass.Commit("Initialize direct host", AssFile::COMMIT_NEW);
	Selection direct;
	direct.Select(ass, {0}, 0);
	context.selection = &direct;
	agi::signal::Connection direct_fault = ass.AddCommitListener([] { throw CommitFault{}; });
	bool caught = false;
	try {
		(void)registry->Find("Selection/Replace").Run(context);
	}
	catch (CommitFault const&) {
		caught = true;
	}
	results.Check("direct_host_commit_fault_replaced_target", caught && Line(ass, 0).Text.get() == "replacement");
	results.Check("direct_host_commit_fault_preserves_selection",
		direct.GetActiveLine() == &Line(ass, 0) && direct.GetSelectedSet() == std::set{&Line(ass, 0)});
}

json::Object ExerciseFreshHosts(fs::path const& fixtures, fs::path const& artifacts,
								std::shared_ptr<RuntimeServices> const& services, Results& results) {
	results.Begin("fresh_hosts_with_same_project_identity");
	AssFile ass = ReadAssFileForCore(fixtures / "session.ass", "utf-8");
	ass.Commit("Initialize snapshot host", AssFile::COMMIT_NEW);
	Selection selection;
	selection.Select(ass, {0}, 0);
	auto first = std::make_shared<Host>(ass, HostValues{.filename = "snapshot-first.ass", .script_directory = "snapshot-first", .style_storage = "First storage", .video_width = 1280, .video_height = 720, .frame_duration = 40});
	auto second = std::make_shared<Host>(ass, HostValues{.filename = "snapshot-second.ass", .script_directory = "snapshot-second", .style_storage = "Second storage", .video_width = 640, .video_height = 360, .frame_duration = 50});
	auto third = std::make_shared<Host>(ass, HostValues{.filename = "snapshot-third.ass", .script_directory = "snapshot-third", .style_storage = "Third storage", .video_width = 800, .video_height = 450, .frame_duration = 25});
	auto fourth = std::make_shared<Host>(ass, HostValues{.filename = "snapshot-fourth.ass", .script_directory = "snapshot-fourth", .style_storage = "Fourth storage", .video_width = 1920, .video_height = 1080, .frame_duration = 20});
	for (auto const& host : {first, second, third, fourth}) {
		host->ui.state.runtime_log.open(artifacts / "runtime.log", std::ios::binary | std::ios::app);
		Require(host->ui.state.runtime_log.is_open(), "Cannot append snapshot runtime log");
	}
	results.Check("immutable_host_values_share_document_identity", first->ProjectContextIdentity() == second->ProjectContextIdentity() && second->ProjectContextIdentity() == third->ProjectContextIdentity() && third->ProjectContextIdentity() == fourth->ProjectContextIdentity());
	auto registry = std::make_shared<FeatureRegistry>();
	auto script = AutomationEngineRegistry::CreateFromFile(fixtures / "host-snapshot.lua", services);
	results.Check("snapshot_script_loaded", script && script->GetLoadedState());
	script->SetAutomationHost(first);
	script->SetFeatureRegistry(registry);
	script->CommitPendingFeatures();
	auto& macro = registry->Find("Snapshots/Read host");
	AutomationMacroContext context{.ass = &ass, .selection = &selection, .host = first, .document_generation = 42, .workspace_invocation_active = false};
	results.Check("validation_reads_initial_host_snapshot", macro.Validate(context) && macro.Help() == "snapshot-first.ass|snapshot-first|1280|720|25|400|First storage");
	context.host = second;
	results.Check("validation_adopts_fresh_host_without_identity_change", macro.Validate(context) && macro.Help() == "snapshot-second.ass|snapshot-second|640|360|20|500|Second storage");
	context.host = third;
	auto outcome = macro.Run(context);
	results.Check("macro_run_adopts_fresh_host_without_prior_validation", outcome == AutomationInvocationOutcome::Completed && Line(ass, 0).Text.get() == "snapshot-third.ass|snapshot-third|800|450|40|250|Third storage");
	AssFile exported(ass);
	script->GetRuntimeFilters().front()->ProcessSubs(&exported, fourth);
	results.Check("export_prefers_explicit_fresh_host", Line(exported, 0).Text.get() == "snapshot-fourth.ass|snapshot-fourth|1920|1080|50|200|Fourth storage" && Line(ass, 0).Text.get() == "snapshot-third.ass|snapshot-third|800|450|40|250|Third storage");
	auto snapshot = script->TryGetRuntimeStateSnapshot();
	results.Check("runtime_observation_matches_latest_export_host", snapshot && snapshot->context_snapshot.project.subtitle_file == "snapshot-fourth.ass" && snapshot->context_snapshot.media.video_width == 1920);
	AssFile rebound(ass);
	script->GetRuntimeFilters().front()->ProcessSubs(&rebound, {});
	results.Check("export_restores_previous_script_host", Line(rebound, 0).Text.get() == "snapshot-third.ass|snapshot-third|800|450|40|250|Third storage");
	SaveAndCompare(exported, artifacts / "host-snapshot.ass", results);
	json::Object evidence;
	evidence["macro_document_text"] = Line(ass, 0).Text.get();
	evidence["export_document_text"] = Line(exported, 0).Text.get();
	return evidence;
}

json::Object ExerciseServiceScopes(fs::path const& fixtures, fs::path const& artifacts, Results& results) {
	results.Begin("per_window_services_share_one_registry");
	auto root = fs::temp_directory_path() / agi::fs::UniquePath("aegisub-automation-%%%%%%%%");
	Require(fs::create_directory(root), "Cannot create isolated Automation directory");
	auto data = root / agi::fs::PathFromString("資料");
	auto user = root / "user";
	fs::create_directories(user);
	agi::Path isolated;
	isolated.SetToken("?data", data);
	isolated.SetToken("?user", user);
	auto previous = config::path;
	config::path = &isolated;
	auto cleanup = agi::make_scope_exit([&] {
		config::path = previous;
		std::error_code ec;
		fs::remove_all(root, ec);
		if (ec) std::cerr << "Cannot clean up isolated Automation directory: " << ec.message() << '\n';
	});
	auto filename = root / "service-scope.lua";
	fs::copy_file(fixtures / filename.filename(), filename);
	results.Check("unbound_factory_requires_explicit_services", Rejects([&] { AutomationEngineRegistry::CreateFromFile(filename); }, "Lua runtime services are unavailable"));
	AssFile ass_a = ReadAssFileForCore(fixtures / "session.ass", "utf-8");
	AssFile ass_b(ass_a);
	ass_a.Commit("Initialize window A", AssFile::COMMIT_NEW);
	ass_b.Commit("Initialize window B", AssFile::COMMIT_NEW);
	Selection selection_a;
	Selection selection_b;
	selection_a.Select(ass_a, {0}, 0);
	selection_b.Select(ass_b, {0}, 0);
	auto host_a = std::make_shared<Host>(ass_a);
	auto host_b = std::make_shared<Host>(ass_b);
	for (auto const& host : {host_a, host_b}) {
		host->ui.state.runtime_log.open(artifacts / "runtime.log", std::ios::binary | std::ios::app);
		Require(host->ui.state.runtime_log.is_open(), "Cannot append services runtime log");
	}
	auto services_a = std::make_shared<RuntimeServices>("window-a:", "module-a", "seed-a");
	auto services_b = std::make_shared<RuntimeServices>("window-b:", "module-b", "seed-b");
	std::weak_ptr<RuntimeServices> lifetime_a = services_a;
	std::weak_ptr<RuntimeServices> lifetime_b = services_b;
	auto script_a = AutomationEngineRegistry::CreateFromFile(filename, services_a);
	fs::create_directories(data / "automation/include");
	auto script_b = AutomationEngineRegistry::CreateForEngine("Lua", filename, services_b);
	Require(script_a && script_a->GetLoadedState(), script_a ? script_a->GetDescription() : "Cannot load service scope fixture");
	script_a->Reload();
	results.Check("both_registry_load_paths_select_window_services", script_a && script_b && script_a->GetLoadedState() && script_b->GetLoadedState() && script_a->GetName() == "window-a:scope" && script_b->GetName() == "window-b:scope");
	auto registry_a = std::make_shared<FeatureRegistry>();
	auto registry_b = std::make_shared<FeatureRegistry>();
	script_a->SetAutomationHost(host_a);
	script_a->SetFeatureRegistry(registry_a);
	script_a->CommitPendingFeatures();
	script_b->SetAutomationHost(host_b);
	script_b->SetFeatureRegistry(registry_b);
	script_b->CommitPendingFeatures();
	AutomationMacroContext context_a{.ass = &ass_a, .selection = &selection_a, .host = host_a, .document_generation = 51, .workspace_invocation_active = false};
	AutomationMacroContext context_b{.ass = &ass_b, .selection = &selection_b, .host = host_b, .document_generation = 52, .workspace_invocation_active = false};
	services_a.reset();
	results.Check("live_script_retains_its_window_services", !lifetime_a.expired());
	auto outcome_a = registry_a->Find("Services/Read own scope").Run(context_a);
	auto outcome_b = registry_b->Find("Services/Read own scope").Run(context_b);
	results.Check("window_a_executes_own_translation_clipboard_and_module", outcome_a == AutomationInvocationOutcome::Completed && Line(ass_a, 0).Text.get() == "window-a:scope|module-a|seed-a|window-a:run|module-a:window-a:run");
	results.Check("window_b_does_not_share_window_a_services", outcome_b == AutomationInvocationOutcome::Completed && Line(ass_b, 0).Text.get() == "window-b:scope|module-b|seed-b|window-b:run|module-b:window-b:run" && services_b->GetClipboard() == "module-b:window-b:run");
	script_a.reset();
	context_a.host.reset();
	host_a.reset();
	results.Check("closing_window_a_releases_services_without_registry_leak", lifetime_a.expired() && registry_a->macros.empty() && AutomationEngineRegistry::FindEngine("Lua") != nullptr);
	services_b.reset();
	outcome_b = registry_b->Find("Services/Read own scope").Run(context_b);
	results.Check("window_b_still_runs_after_window_a_closes", outcome_b == AutomationInvocationOutcome::Completed && Line(ass_b, 0).Text.get() == "window-b:scope|module-b|module-b:window-b:run|window-b:run|module-b:window-b:run" && !lifetime_b.expired());
	script_b.reset();
	results.Check("closing_last_script_releases_last_window_services", lifetime_b.expired() && registry_b->macros.empty());
	SaveAndCompare(ass_b, artifacts / "service-scope.ass", results);

	results.Begin("standard_module_precedence");
	auto *paths = config::opt->Get("Path/Automation/Include");
	auto original = paths->GetString();
	auto restore_paths = agi::make_scope_exit([&] { paths->SetString(original); });
	auto probe = [&](fs::path const& script, std::string const& expected) {
		auto loaded = AutomationEngineRegistry::CreateFromFile(script, std::make_shared<RuntimeServices>());
		Require(loaded && loaded->GetLoadedState(), loaded ? loaded->GetDescription() : "Cannot load path probe");
		results.Check(expected, loaded->GetName() == expected);
	};
	auto test = root / "paths.lua";
	std::ofstream(test) << R"lua(
package.cpath = ''
local ok, module = pcall(require, 'aegisub.unicode')
script_name = ok and (module.source or 'builtin') or 'missing'
)lua";
	auto overrides = user / "automation/include";
	fs::create_directories(overrides / "aegisub");
	std::ofstream(overrides / "aegisub/unicode.lua") << "return {source='user'}";
	paths->SetString("?user/automation/include/|?data/automation/include/");
	probe(test, "user");
	paths->SetString("?data/automation/include/|?user/automation/include/");
	probe(test, "builtin");
	paths->SetString("");
	probe(test, "missing");
	paths->SetString("?user/automation/include/|?data/automation/include/");
	fs::copy_file(test, data / "automation/nearby.lua");
	probe(data / "automation/nearby.lua", "builtin");
	fs::create_directories(root / "include/aegisub");
	std::ofstream(root / "include/aegisub/unicode.lua") << "return {source='nearby'}";
	probe(test, "nearby");
	std::ofstream(root / "include/returns.lua") << "return 'first', nil, 'last'";
	std::ofstream(test) << R"lua(
local first, middle, last = include('returns.lua')
assert(first == 'first' and middle == nil and last == 'last')
assert(select('#', include('returns.lua')) == 3)
script_name = 'include results'
)lua";
	probe(test, "include results");
	std::ofstream(overrides / "karaskel-auto4.lua") << "script_name = 'custom karaskel'";
	std::ofstream(test) << "include('karaskel.lua')";
	probe(test, "custom karaskel");
	auto moon = root / "example.moon";
	std::ofstream(root / "include/helper.moon") << "(x) -> x * 2";
	std::ofstream(moon) << "double = require 'helper'\nexport script_name = tostring double 21";
	probe(moon, "42");
	std::ofstream(overrides / "moonscript.lua") << "return {loadstring = function() return function() script_name = 'custom compiler' end end}";
	probe(moon, "custom compiler");
	std::ofstream(overrides / "utils-auto4.lua") << "script_name = 'nested override'";
	std::ofstream(test) << "include('utils.lua')";
	probe(test, "nested override");
	std::ofstream(overrides / "utils-auto4.lua") << "error('broken nested override')";
	auto failed = AutomationEngineRegistry::CreateFromFile(test, std::make_shared<RuntimeServices>());
	results.Check("nested_override_error_is_terminal", failed && !failed->GetLoadedState() && failed->GetDescription().find("broken nested override") != std::string::npos);
	std::ofstream(overrides / "utils-auto4.lua") << "script_name = 'reloaded override'";
	failed->Reload();
	results.Check("reload_uses_repaired_override", failed->GetLoadedState() && failed->GetName() == "reloaded override");
	json::Object evidence;
	evidence["window_a_text"] = Line(ass_a, 0).Text.get();
	evidence["window_b_text_after_window_a_closed"] = Line(ass_b, 0).Text.get();
	evidence["both_service_instances_released"] = lifetime_a.expired() && lifetime_b.expired();
	return evidence;
}

void ExerciseAtomicSaveBoundary(fs::path const& fixtures, fs::path const& artifacts, Results& results) {
#ifdef _WIN32
	results.Begin("atomic_ass_save_temporary_path_boundary");
	auto directory = fs::absolute(artifacts / "atomic-save-boundary");
	fs::create_directories(directory);
	auto prefix_length = directory.native().size() + 1;
	Require(prefix_length < 232, "Atomic-save artifact root is too long for the boundary scenario");
	auto destination = directory / (std::string(248 - prefix_length - 4, 'x') + ".ass");
	results.Check("destination_is_valid_but_legacy_temporary_path_crosses_limit", destination.native().size() == 248);
	auto bytes = [](fs::path const& path) {
		std::ifstream input(path, std::ios::binary);
		Require(input.is_open(), "Cannot reopen atomic-save evidence");
		return std::string(std::istreambuf_iterator<char>(input), {});
	};
	auto original = bytes(fixtures / "session.ass");
	std::ofstream(destination, std::ios::binary) << original;
	auto updated = original;
	auto position = updated.find("First line");
	Require(position != std::string::npos, "Missing independent ASS fixture text");
	updated.replace(position, 10, "Atomic boundary Ω😀");
	{
		agi::io::Save staged(destination, true);
		staged.Get().write(updated.data(), static_cast<std::streamsize>(updated.size()));
		results.Check("staged_save_preserves_complete_original_bytes", bytes(destination) == original);
		staged.Close();
	}
	results.Check("explicit_close_replaces_complete_destination_bytes", bytes(destination) == updated);
	auto reopened = ReadAssFileForCore(destination, "utf-8");
	std::vector<std::string> expected{
		"Dialogue: 0,0:00:01.00,0:00:03.00,Default,Alice,0,0,0,,Atomic boundary Ω😀",
		"Dialogue: 1,0:00:03.20,0:00:05.40,Emphasis,Bob,0,0,0,,Second line",
		"Comment: 0,0:00:00.00,0:00:00.00,Default,,0,0,0,code once,return \"stored-source\""};
	results.Check("real_reader_reopens_complete_staged_events", DialogueData(reopened) == expected);
	Line(reopened, 0).Text = "ASS writer boundary Ω😀";
	WriteAssFileForCore(&reopened, destination, agi::vfr::Framerate(), "utf-8", {});
	auto saved = ReadAssFileForCore(destination, "utf-8");
	expected[0] = "Dialogue: 0,0:00:01.00,0:00:03.00,Default,Alice,0,0,0,,ASS writer boundary Ω😀";
	results.Check("actual_ass_writer_replaces_and_reopens_complete_events", DialogueData(saved) == expected);
	results.Check("actual_ass_writer_preserves_exact_timestamps", Line(saved, 0).Start == 1000 && Line(saved, 0).End == 3000 && Line(saved, 1).Start == 3200 && Line(saved, 1).End == 5400);
	std::vector<std::string> styles;
	for (auto const& style : saved.Styles) styles.push_back(style.GetEntryData());
	results.Check("actual_ass_writer_preserves_complete_style_definitions", styles == std::vector<std::string>{
																						  "Style: Default,Arial,32,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,20,20,20,1",
																						  "Style: Emphasis,Arial,36,&H0000FFFF,&H000000FF,&H00000000,&H00000000,-1,0,0,0,100,100,0,0,1,2,0,2,20,20,20,1"});
	results.Check("both_atomic_save_paths_clean_same_directory_temporary_files", std::distance(fs::directory_iterator(directory), fs::directory_iterator{}) == 1);
#else
	results.Skip("atomic_ass_save_temporary_path_boundary", "Windows file-stream path boundary");
#endif
}

void RoundTripSrtEncoding(fs::path const& artifacts, Results& results, std::string const& id,
						  std::string const& source_bytes, std::string const& text, std::string const& expected_encoding) {
	results.Begin(id);
	auto source = artifacts / (id + ".srt");
	std::ofstream(source, std::ios::binary) << source_bytes;
	auto encoding = agi::charset::Detect(source);
	AssFile loaded;
	std::string read_error;
	try {
		SubtitleFormat::GetReader(source, encoding)->ReadFile(&loaded, source, {}, encoding, {});
	}
	catch (agi::Exception const& exception) {
		read_error = exception.GetMessage();
	}
	catch (std::exception const& exception) {
		read_error = exception.what();
	}
	json::Object detection;
	detection["encoding"] = encoding;
	detection["read_error"] = read_error;
	detection["expected_text"] = text;
	detection["actual_text"] = loaded.Events.empty() ? "" : std::string(loaded.Events.front().Text);
	std::ofstream evidence(artifacts / (id + "-detection.json"), std::ios::binary);
	agi::JsonWriter::Write(detection, evidence);
	evidence.close();
	results.Check("opens_with_complete_unicode", read_error.empty() && loaded.Events.size() == 1 && loaded.Events.front().Text == text);
	results.Check("expected_encoding_selected", encoding == expected_encoding);
	results.Check("source_milliseconds_preserved", loaded.Events.front().Start.GetMillisecond() == 1234 && loaded.Events.front().End.GetMillisecond() == 2345);
	auto saved = artifacts / (id + "-saved.srt");
	SubtitleFormat::GetWriter(saved)->WriteFile(&loaded, saved, {}, "UTF-8");
	std::ifstream saved_input(saved, std::ios::binary);
	std::string const saved_bytes((std::istreambuf_iterator<char>(saved_input)), std::istreambuf_iterator<char>());
#ifdef _WIN32
	std::string const newline = "\r\n";
#else
	std::string const newline = "\n";
#endif
	std::string const expected_bytes = "\xef\xbb\xbf" "1" + newline
		+ "00:00:01,234 --> 00:00:02,345" + newline + text + newline + newline;
	results.Check("saved_bytes_match_unicode_and_timing", saved_bytes == expected_bytes);
	AssFile reopened;
	auto reopened_encoding = agi::charset::Detect(saved);
	SubtitleFormat::GetReader(saved, reopened_encoding)->ReadFile(&reopened, saved, {}, reopened_encoding, {});
	results.Check("saved_file_reopens_without_unicode_loss", reopened.Events.size() == 1 && reopened.Events.front().Text == text && reopened.Events.front().Start.GetMillisecond() == 1234 && reopened.Events.front().End.GetMillisecond() == 2345);
}

void ExerciseSrtEncoding(fs::path const& artifacts, Results& results) {
	std::string const prefix = "1\r\n00:00:01,234 --> 00:00:02,345\r\n";
	std::string const suffix = "\r\n\r\n";
	std::string const unicode = "Unicode \xf0\x9f\x98\x80\xe2\x80\x94";
	RoundTripSrtEncoding(artifacts, results, "srt_utf8_without_bom_round_trip", prefix + unicode + suffix, unicode, "utf-8");
	std::string const boundary = std::string(65535 - prefix.size(), 'x') + "\xf0\x9f\x98\x80\xe2\x80\x94";
	RoundTripSrtEncoding(artifacts, results, "srt_utf8_mapping_boundary_round_trip", prefix + boundary + suffix, boundary, "utf-8");
	std::u16string const utf16 = u"1\r\n00:00:01,234 --> 00:00:02,345\r\nUnicode \U0001f600\u2014\r\n\r\n";
	std::string utf16_bytes = "\xff\xfe";
	for (auto value : utf16) {
		utf16_bytes.push_back(static_cast<char>(value & 0xff));
		utf16_bytes.push_back(static_cast<char>(value >> 8));
	}
	RoundTripSrtEncoding(artifacts, results, "srt_utf16_bom_round_trip", utf16_bytes, unicode, "utf-16le");
#ifdef WITH_UCHARDET
	std::string const legacy = "caf\xe9 \x93legacy\x94";
	std::string const legacy_unicode = "caf\xc3\xa9 \xe2\x80\x9clegacy\xe2\x80\x9d";
	RoundTripSrtEncoding(artifacts, results, "srt_windows1252_round_trip", prefix + legacy + suffix, legacy_unicode, "WINDOWS-1252");
	results.Begin("srt_invalid_utf8_keeps_legacy_detection");
	json::Object invalid_detection;
	for (auto const& [id, bytes] : std::vector<std::pair<std::string, std::string>>{
			 {"overlong", "\xc0\xaf"}, {"surrogate", "\xed\xa0\x80"}, {"out_of_range", "\xf4\x90\x80\x80"}, {"truncated", "\xf0\x9f\x98"}, {"invalid_after_mapping_boundary", std::string(65535, 'x') + "\xf0\x9f\x98\x80\xed\xa0\x80"}}) {
		auto source = artifacts / ("invalid-" + id + ".srt");
		auto source_bytes = prefix + bytes;
		std::ofstream(source, std::ios::binary) << source_bytes;
		agi::scoped_holder<uchardet_t> detector(uchardet_new(), uchardet_delete);
		for (size_t offset = 0; offset < source_bytes.size(); offset += 65536)
			uchardet_handle_data(detector, source_bytes.data() + offset, std::min<size_t>(65536, source_bytes.size() - offset));
		uchardet_data_end(detector);
		std::string guessed = uchardet_get_charset(detector);
		if (guessed.empty()) guessed = "binary";
		auto encoding = agi::charset::Detect(source);
		json::Object value;
		value["heuristic_encoding"] = guessed;
		value["actual_encoding"] = encoding;
		invalid_detection[id] = std::move(value);
		std::ofstream invalid_evidence(artifacts / "invalid-encoding-detection.json", std::ios::binary);
		agi::JsonWriter::Write(invalid_detection, invalid_evidence);
		results.Check(id + "_retains_heuristic_result", encoding == guessed);
	}
#else
	results.Skip("srt_windows1252_round_trip", "WITH_UCHARDET is disabled");
	results.Skip("srt_invalid_utf8_keeps_legacy_detection", "WITH_UCHARDET is disabled");
#endif
	results.Begin("srt_binary_magic_keeps_binary_detection");
	auto binary = artifacts / "binary-magic.srt";
	std::ofstream(binary, std::ios::binary) << "\x1a\x45\xdf\xa3" << prefix << unicode << suffix;
	results.Check("matroska_magic_not_overridden_by_utf8", agi::charset::Detect(binary) == "binary");
}

json::Object Run(fs::path const& artifacts, Results& results) {
	fs::path const fixtures = "tests/gui-automation/automation-neutral-runtime/fixtures";
	agi::Options options("", R"({"Path":{"Automation":{"Include":"?data/automation/include"}}})", agi::Options::FLUSH_SKIP);
	agi::Path paths;
	paths.SetToken("?data", fs::current_path());
	config::opt = &options;
	config::path = &paths;
	agi::log::LogSink log;
	agi::log::log = &log;
	agi::dispatch::Init([](agi::dispatch::Thunk const& task) { task(); }, [] { return true; });
	auto cleanup = agi::make_scope_exit([] {
		agi::dispatch::Shutdown();
		agi::log::log = nullptr;
		config::opt = nullptr;
		config::path = nullptr;
	});
	ExerciseAtomicSaveBoundary(fixtures, artifacts, results);
	ExerciseSrtEncoding(artifacts, results);
	auto services = std::make_shared<RuntimeServices>();
	auto registry = std::make_shared<FeatureRegistry>();
	AutomationEngineRegistry::Register(std::make_unique<LuaAutomationEngine>());
	ExerciseStripTags(fixtures, services, results);
	ExerciseCleanTags(fixtures, services, results);
	ExerciseFullwidth(fixtures, services, results);
	ExerciseScalarCycles(fixtures, services, results);
	ExerciseMotionEdit(fixtures, artifacts, services, results);
	ExerciseResetEdit(fixtures, artifacts, services, results);
	ExerciseMacroSelection(fixtures, services, results);
	AssFile ass = ReadAssFileForCore(fixtures / "session.ass", "utf-8");
	ass.Commit("Initialize host", AssFile::COMMIT_NEW);
	Selection selection;
	selection.Select(ass, {0, 1}, 0);
	auto host = std::make_shared<Host>(ass);
	host->ui.state.runtime_log.open(artifacts / "runtime.log", std::ios::binary | std::ios::trunc);
	Require(host->ui.state.runtime_log.is_open(), "Cannot open runtime.log");
	AutomationMacroContext context{.ass = &ass, .selection = &selection, .host = host, .document_generation = 23, .workspace_invocation_active = false};
	History history(ass);

	results.Begin("failed_candidate");
	auto failed = AutomationEngineRegistry::CreateFromFile(fixtures / "failed-load.lua", services);
	results.Check("failure_retains_diagnostic", failed && !failed->GetLoadedState() && failed->GetDescription().find("neutral-fixture-load-failure") != std::string::npos);
	failed->SetFeatureRegistry(registry);
	failed->CommitPendingFeatures();
	results.Check("partially_registered_features_discarded", failed->GetRuntimeMacros().empty() && failed->GetRuntimeFilters().empty() && registry->macros.empty() && registry->filters.empty());
	failed.reset();

	results.Begin("candidate_publication");
	auto script = AutomationEngineRegistry::CreateForEngine("Lua", fixtures / "runtime.lua", services);
	results.Check("real_lua_metadata", script && script->GetLoadedState() && script->GetName() == "Neutral runtime fixture" && script->GetVersion() == "1.0" && script->GetAuthor() == "Aegisub E2E" && script->GetEngineName() == "Lua");
	results.Check("candidate_retains_features_before_publish", script->GetRuntimeMacros().size() == 4 && script->GetRuntimeFilters().size() == 1 && registry->macros.empty());
	script->SetAutomationHost(host);
	script->SetFeatureRegistry(registry);
	results.Check("attaching_registry_does_not_publish", registry->macros.empty() && registry->filters.empty());
	script->CommitPendingFeatures();
	script->CommitPendingFeatures();
	results.Check("publish_exactly_once", registry->macros.size() == 4 && registry->filters.size() == 1 && registry->macro_activations == 4 && registry->filter_activations == 1);

	results.Begin("validation_and_toggle");
	auto& edit = registry->Find("Neutral/Edit");
	results.Check("valid_selected_pair", edit.Validate(context));
	results.Check("dynamic_help_and_flags", edit.Help() == "Selected 2: First line" && (edit.Type() & MACRO_DYNAMIC_HELP) && (edit.Type() & MACRO_TOGGLE));
	results.Check("initial_toggle_false", !edit.IsActive(context));
	selection.Select(ass, {0}, 0);
	results.Check("selection_change_invalidates", !edit.Validate(context) && edit.Help() == "Selected 1: First line");
	selection.Select(ass, {0, 1}, 0);

	results.Begin("dialog_accept_staging_and_history");
	auto original = DialogueData(ass);
	host->ui.state.during_dialog = [&] {
		results.Check("pending_undo_and_edits_not_visible_in_live_document", DialogueData(ass) == original && history.messages.empty());
		results.Check("reentrant_validation_guard", !edit.Validate(context) && !edit.IsActive(context));
		results.Check("reentrant_macro_guard", Rejects([&] { edit.Run(context); }, "already running"));
	};
	auto outcome = edit.Run(context);
	host->ui.state.during_dialog = {};
	results.Check("accepted_result_returned_to_host", outcome == AutomationInvocationOutcome::Completed);
#ifdef _WIN32
	// Restoring a previous style reuses its measurements. Failed attempts must be retried.
	constexpr int measurements_per_edit = 8 + 2;
	results.Check("lua_text_measurement_contract", services->text_extent_calls == measurements_per_edit);
#endif
	results.Check("accepted_invocation_completed", host->ui.state.observation->outcomes == std::vector{AutomationInvocationOutcome::Completed});
	results.Check("dialogs_reached_real_lua", host->ui.state.dialog_count == 1 && host->ui.state.open_count == 1 && host->ui.state.save_count == 1);
	results.Check("typed_values_changed_subtitles", Line(ass, 0).Text.get() == "accepted:|%:1" && Line(ass, 1).Text.get() == "accepted:|%:2" && Line(ass, 0).Start == 1250 && Line(ass, 1).End == 5650 && Line(ass, 0).Style.get() == "Emphasis");
	results.Check("generated_line_and_selection", ass.Events.size() == 4 && Line(ass, 3).Text.get() == "Generated: two\\Nlines" && selection.Rows() == std::vector<int>{1, 3} && selection.GetActiveLine() == &Line(ass, 3));
	results.Check("separate_undo_checkpoints", history.messages == std::vector<std::string>{"Neutral staged checkpoint", "Neutral accepted values", "Neutral/Edit"} && history.states.size() == 4);
	results.Check("history_contains_intermediate_document_states", Line(*history.states[1], 0).Text.get() == "staged before prompt" && history.states[2]->Events.size() == 3 && Line(*history.states[2], 0).Text.get() == "accepted:|%:1");
	results.Check("progress_and_clipboard_services", host->ui.state.title == "Neutral edit" && host->ui.state.message == "Committed prompt values" && host->ui.state.progress_updates > 0 && services->GetClipboard() == "neutral clipboard");
	auto accepted = DialogueData(ass);
	history.Restore(2);
	selection.Select(ass, {0, 1}, 0);
	results.Check("host_undo_restores_previous_checkpoint", ass.Events.size() == 3 && Line(ass, 1).Text.get() == "accepted:|%:2");
	history.Restore(3);
	selection.Select(ass, {1, 3}, 3);
	results.Check("host_redo_restores_document_and_selection", DialogueData(ass) == accepted && selection.Rows() == std::vector<int>{1, 3});
	selection.Select(ass, {0, 1}, 0);
	results.Check("toggle_changes_after_macro", edit.IsActive(context) && edit.Validate(context) && edit.Help() == "Selected 2: accepted:|%:1");
	SaveAndCompare(ass, artifacts / "accepted.ass", results);

	results.Begin("dialog_cancel_rollback");
	host->ui.state.cancel_dialog = true;
	outcome = edit.Run(context);
	host->ui.state.cancel_dialog = false;
#ifdef _WIN32
	results.Check("text_measurements_expire_between_invocations", services->text_extent_calls == 2 * measurements_per_edit);
#endif
	results.Check("cancelled_prompt_discards_staged_checkpoint", DialogueData(ass) == accepted && history.messages.size() == 3 && selection.Rows() == std::vector<int>{0, 1});
	results.Check("cancelled_prompt_outcome", outcome == AutomationInvocationOutcome::Cancelled && host->ui.state.observation->outcomes.back() == AutomationInvocationOutcome::Cancelled);

	results.Begin("stale_invocation_cannot_commit");
	int current_revision = 1;
	context.is_current = [&] { return current_revision == 1; };
	host->ui.state.during_dialog = [&] { ++current_revision; };
	outcome = edit.Run(context);
	host->ui.state.during_dialog = {};
	results.Check("revision_change_cancels_successful_lua_before_commit", outcome == AutomationInvocationOutcome::Cancelled && host->ui.state.observation->outcomes.back() == AutomationInvocationOutcome::Cancelled);
	results.Check("stale_staging_selection_and_history_discarded", DialogueData(ass) == accepted && selection.Rows() == std::vector<int>{0, 1} && history.messages.size() == 3);
	auto dialogs_before_stale_run = host->ui.state.dialog_count;
	outcome = edit.Run(context);
	results.Check("initial_stale_run_has_no_script_side_effects", outcome == AutomationInvocationOutcome::Cancelled && host->ui.state.dialog_count == dialogs_before_stale_run && !edit.Validate(context) && !edit.IsActive(context));
	context.is_current = {};

	results.Begin("progress_cancel_rollback");
	host->ui.state.cancel_at_percent = 30;
	auto progress_before = host->ui.state.progress_updates;
	outcome = registry->Find("Neutral/Cancel progress").Run(context);
	host->ui.state.cancel_at_percent = 0;
	results.Check("finite_progress_cancel_observed", outcome == AutomationInvocationOutcome::Cancelled && host->ui.state.progress_updates - progress_before == 3 && host->ui.state.observation->outcomes.back() == AutomationInvocationOutcome::Cancelled);
	results.Check("cancel_preserves_ass_selection_and_history", DialogueData(ass) == accepted && selection.Rows() == std::vector<int>{0, 1} && history.messages.size() == 3);

	results.Begin("runtime_failure_rollback");
	outcome = registry->Find("Neutral/Failure").Run(context);
	results.Check("lua_failure_is_distinct_from_cancel", outcome == AutomationInvocationOutcome::Failed && host->ui.state.observation->outcomes.back() == AutomationInvocationOutcome::Failed && host->ui.state.log.find("neutral-fixture-runtime-failure") != std::string::npos);
	results.Check("failure_preserves_ass_selection_and_history", DialogueData(ass) == accepted && selection.Rows() == std::vector<int>{0, 1} && history.messages.size() == 3);

	results.Begin("export_config_and_execute");
	auto *filter = script->GetRuntimeFilters().front();
	results.Check("filter_metadata_and_priority", filter->Name() == "Neutral export" && filter->Priority() == 37 && filter->Description() == "Host-neutral export values");
	auto dialog = filter->GenerateConfigDialog(context);
	results.Check("export_dialog_uses_shared_model", dialog && dialog->controls.size() == 10 && !dialog->use_buttons);
	SetDialogValues(*dialog, true);
	auto serialized = dialog->Serialise();
	std::get<AutomationDialogEdit>(Control(*dialog, "prefix").value).value = "discarded";
	std::get<AutomationDialogIntEdit>(Control(*dialog, "offset").value).value = 7;
	dialog->Unserialise(serialized);
	results.Check("export_config_escaping_roundtrip", std::get<AutomationDialogEdit>(Control(*dialog, "prefix").value).value == "export:|%" && std::get<AutomationDialogIntEdit>(Control(*dialog, "offset").value).value == -125 && dialog->Serialise() == serialized);
	filter->SaveSettings(ass, *dialog);
	results.Check("shared_settings_store_serialized_configuration", ass.Properties.automation_settings.at(filter->SettingsIdentifier()) == serialized);
	dialog.reset();
	dialog = filter->GenerateConfigDialog(context);
	results.Check("replacement_configuration_starts_with_script_defaults", dialog && std::get<AutomationDialogEdit>(Control(*dialog, "prefix").value).value == "initial" && std::get<AutomationDialogIntEdit>(Control(*dialog, "offset").value).value == 100);
	filter->LoadSettings(ass, *dialog);
	results.Check("shared_settings_restore_replacement_dialog_with_alpha", dialog->Serialise() == serialized && std::get<AutomationDialogColor>(Control(*dialog, "rgba").value).value == agi::Color(0x12, 0x34, 0x56, 0x78));
	dialog.reset();
	AssFile exported(ass);
	filter->ProcessSubs(&exported, host);
	results.Check("export_values_reach_lua_without_mutating_live_document", Line(exported, 0).Text.get() == "export:|%accepted:|%:1" && Line(exported, 0).Start.GetMillisecond() == 1125 && static_cast<int>(Line(exported, 0).Start) == 1130 && DialogueData(ass) == accepted && history.messages.size() == 3);
	SaveAndCompare(exported, artifacts / "exported.ass", results);

	results.Begin("export_configuration_failure_and_recovery");
	auto failed_config = filter->GenerateConfigDialog(context);
	results.Check("configuration_error_reported", !failed_config && services->warnings.size() == 1 &&
		services->warnings.front().find("fixture-config-error") != std::string::npos);
	services->warnings.clear();
	AssFile rejected(ass);
	bool blocked = false;
	try {
		filter->ProcessSubs(&rejected, host);
	}
	catch (agi::InvalidInputException const&) {
		blocked = true;
	}
	results.Check("failed_config_cannot_reuse_previous_values", blocked && DialogueData(rejected) == accepted);
	results.Check("invalid_model_rejected", !filter->GenerateConfigDialog(context) && services->warnings.size() == 1 &&
		services->warnings.front().find("non-table") != std::string::npos);
	services->warnings.clear();
	dialog = filter->GenerateConfigDialog(context);
	results.Check("fresh_config_after_failure", dialog && std::get<AutomationDialogEdit>(Control(*dialog, "prefix").value).value == "initial");
	filter->LoadSettings(ass, *dialog);
	filter->ProcessSubs(&rejected, host);
	results.Check("filter_recovers_with_accepted_settings", DialogueData(rejected) == DialogueData(exported));

	std::weak_ptr<AutomationDialog> released = dialog;
	dialog.reset();
	filter->ReleaseConfigDialog();
	results.Check("closing_export_releases_configuration", released.expired());
	AssFile unconfigured(ass);
	filter->ProcessSubs(&unconfigured, host);
	results.Check("execution_after_dialog_close_receives_empty_table", unconfigured.Events.back().Text.get() == "empty export configuration");

	results.Begin("export_float_configuration_roundtrip");
	auto float_script = AutomationEngineRegistry::CreateFromFile(fixtures / "float-config.lua", services);
	results.Check("float_fixture_loaded", float_script && float_script->GetLoadedState());
	float_script->SetAutomationHost(host);
	auto *float_filter = float_script->GetRuntimeFilters().front();
	std::vector<std::pair<std::string, double>> const float_values{
		{"precise", 1.2345678901234567}, {"negative", -12.345678901234567}, {"tiny", 1e-100}, {"large", 1e100}, {"subnormal", 5e-324}, {"negative_zero", -0.0}, {"maximum", 1.7976931348623157e308}, {"minimum_normal", 2.2250738585072014e-308}};
	auto float_dialog = float_filter->GenerateConfigDialog(context);
	for (auto const& [name, value] : float_values)
		std::get<AutomationDialogFloatEdit>(Control(*float_dialog, name).value).value = value;
	AssFile direct_float_exported(ass);
	float_filter->ProcessSubs(&direct_float_exported, host);
	results.Check("unsaved_floats_execute_in_real_lua_without_live_mutation", Line(direct_float_exported, 0).Text.get() == "float-config-executed:1.2345678901234567" && DialogueData(ass) == accepted && history.messages.size() == 3);
	float_filter->SaveSettings(ass, *float_dialog);
	auto const float_settings = ass.Properties.automation_settings.at(float_filter->SettingsIdentifier());
	std::ofstream(artifacts / "float-settings.txt") << float_settings << '\n';
	float_dialog.reset();
	float_dialog = float_filter->GenerateConfigDialog(context);
	float_filter->LoadSettings(ass, *float_dialog);
	for (auto const& [name, value] : float_values) {
		auto restored = std::get<AutomationDialogFloatEdit>(Control(*float_dialog, name).value).value;
		results.Check("restored_" + name + "_matches_original", restored == value && std::signbit(restored) == std::signbit(value));
	}
	float_dialog.reset();
	AssFile float_exported(ass);
	float_filter->ProcessSubs(&float_exported, host);
	results.Check("restored_floats_execute_in_real_lua_without_live_mutation", Line(float_exported, 0).Text.get() == "float-config-executed:1.2345678901234567" && DialogueData(ass) == accepted && history.messages.size() == 3);
	SaveAndCompare(float_exported, artifacts / "float-exported.ass", results);

	results.Begin("export_float_legacy_configuration");
	ass.Properties.automation_settings[float_filter->SettingsIdentifier()] = "precise:1.234568|negative: -12.345679 |tiny:+1e-100|large:1E+100|subnormal:4.9406564584124654e-324|negative_zero:-0.000000|maximum:1.7976931348623157e308|minimum_normal:2.2250738585072014e-308|legacy:1";
	float_dialog = float_filter->GenerateConfigDialog(context);
	float_filter->LoadSettings(ass, *float_dialog);
	std::vector<std::pair<std::string, double>> const legacy_values{
		{"precise", 1.234568}, {"negative", -12.345679}, {"tiny", 1e-100}, {"large", 1e100}, {"subnormal", 5e-324}, {"negative_zero", -0.0}, {"maximum", 1.7976931348623157e308}, {"minimum_normal", 2.2250738585072014e-308}};
	for (auto const& [name, value] : legacy_values) {
		auto restored = std::get<AutomationDialogFloatEdit>(Control(*float_dialog, name).value).value;
		results.Check("legacy_" + name + "_retains_saved_value", restored == value && std::signbit(restored) == std::signbit(value));
	}
	float_filter->SaveSettings(ass, *float_dialog);
	float_dialog.reset();
	float_dialog = float_filter->GenerateConfigDialog(context);
	float_filter->LoadSettings(ass, *float_dialog);
	results.Check("legacy_configuration_can_be_resaved", std::get<AutomationDialogFloatEdit>(Control(*float_dialog, "precise").value).value == 1.234568);
	float_dialog.reset();
	AssFile legacy_float_exported(ass);
	float_filter->ProcessSubs(&legacy_float_exported, host);
	results.Check("legacy_floats_execute_in_real_lua_without_live_mutation", Line(legacy_float_exported, 0).Text.get() == "legacy-float-config-executed" && DialogueData(ass) == accepted && history.messages.size() == 3);
	SaveAndCompare(legacy_float_exported, artifacts / "legacy-float-exported.ass", results);

	results.Begin("export_float_legacy_parser_semantics");
	ass.Properties.automation_settings[float_filter->SettingsIdentifier()] = "precise:garbage|negative:-12.5tail|tiny:0x1p-3|large:1e9999|subnormal:+-1|negative_zero: ";
	float_dialog = float_filter->GenerateConfigDialog(context);
	float_filter->LoadSettings(ass, *float_dialog);
	auto restored_float = [&](std::string_view name) { return std::get<AutomationDialogFloatEdit>(Control(*float_dialog, name).value).value; };
	results.Check("legacy_invalid_text_remains_zero", restored_float("precise") == 0.0);
	results.Check("legacy_numeric_prefix_remains_accepted", restored_float("negative") == -12.5);
	results.Check("legacy_hexadecimal_float_remains_accepted", restored_float("tiny") == 0.125);
	results.Check("legacy_overflow_remains_positive_infinity", std::isinf(restored_float("large")) && !std::signbit(restored_float("large")));
	results.Check("legacy_double_sign_remains_invalid_zero", restored_float("subnormal") == 0.0);
	results.Check("legacy_whitespace_remains_positive_zero", restored_float("negative_zero") == 0.0 && !std::signbit(restored_float("negative_zero")));

#ifdef _WIN32
	results.Begin("export_float_locale_independence");
	std::string const original_numeric_locale = std::setlocale(LC_NUMERIC, nullptr);
	auto restore_numeric_locale = agi::make_scope_exit([&] { std::setlocale(LC_NUMERIC, original_numeric_locale.c_str()); });
	char const *comma_locale = nullptr;
	for (auto const *candidate : {"German_Germany.1252", "de_DE.UTF-8", "de_DE"}) {
		comma_locale = std::setlocale(LC_NUMERIC, candidate);
		if (comma_locale) break;
	}
	results.Check("comma_decimal_locale_available", comma_locale && std::string(std::localeconv()->decimal_point) == ",");
	std::ofstream(artifacts / "float-locale.txt") << comma_locale << '\n'
												  << std::localeconv()->decimal_point << '\n';
	ass.Properties.automation_settings[float_filter->SettingsIdentifier()] = "precise:1,5";
	float_dialog = float_filter->GenerateConfigDialog(context);
	float_filter->LoadSettings(ass, *float_dialog);
	results.Check("legacy_comma_locale_configuration_remains_accepted", std::get<AutomationDialogFloatEdit>(Control(*float_dialog, "precise").value).value == 1.5);
	float_dialog.reset();
	ass.Properties.automation_settings[float_filter->SettingsIdentifier()] = float_settings;
	float_dialog = float_filter->GenerateConfigDialog(context);
	float_filter->LoadSettings(ass, *float_dialog);
	for (auto const& [name, value] : float_values) {
		auto restored = std::get<AutomationDialogFloatEdit>(Control(*float_dialog, name).value).value;
		results.Check("comma_locale_restored_" + name + "_matches_original", restored == value && std::signbit(restored) == std::signbit(value));
	}
	float_filter->SaveSettings(ass, *float_dialog);
	results.Check("comma_locale_writes_standard_numeric_configuration", ass.Properties.automation_settings.at(float_filter->SettingsIdentifier()) == float_settings);
	std::setlocale(LC_NUMERIC, original_numeric_locale.c_str());
	float_dialog.reset();
	AssFile locale_float_exported(ass);
	float_filter->ProcessSubs(&locale_float_exported, host);
	results.Check("comma_locale_restored_floats_execute_in_real_lua", Line(locale_float_exported, 0).Text.get() == "float-config-executed:1.2345678901234567" && DialogueData(ass) == accepted);
	SaveAndCompare(locale_float_exported, artifacts / "locale-float-exported.ass", results);
#endif
	float_script.reset();

	results.Begin("workspace_guard_and_source_binding");
	context.workspace_invocation_active = true;
	results.Check("active_workspace_disables_regular_validation", !edit.Validate(context) && !edit.IsActive(context));
	results.Check("unrelated_run_is_rejected", Rejects([&] { edit.Run(context); }, "Another Lua Workspace invocation"));
	auto& workspace = registry->Find("Neutral/Workspace");
	auto request = std::make_shared<LuaWorkspaceRunRequest>();
	request->invocation_id = 71;
	request->macro_command = workspace.Name();
	request->sources = std::make_shared<LuaWorkspaceSourceRegistry>();
	request->stop_requested = std::make_shared<std::atomic<bool>>(false);
	auto& code_line = Line(ass, 2);
	LuaWorkspaceSource source{
		.source_identity = "aegisub://lua/23/" + std::to_string(code_line.Id),
		.revision = 4,
		.display_name = "Fixture code line",
		.text = "return 'workspace-bound-result'"};
	source.uri = MakeLuaWorkspaceSourceUri(request->invocation_id, source.source_identity, source.revision);
	request->source_override = LuaWorkspaceSourceOverride{.document_generation = 23, .dialogue_id = code_line.Id, .source = source};
	host->ui.state.workspace = request;
	selection.Select(ass, {2}, 2);
	context.document_generation = 24;
	results.Check("stale_document_binding_rejected", Rejects([&] { workspace.Run(context); }, "different subtitle document"));
	context.document_generation = 23;
	request->source_override->source.source_identity = "aegisub://lua/23/wrong";
	results.Check("mismatched_source_binding_rejected", Rejects([&] { workspace.Run(context); }, "source identity"));
	request->source_override->source = source;
	results.Check("guard_failures_leave_document_intact", DialogueData(ass) == accepted && history.messages.size() == 3);
	Runner validation_runner(host->ui.state);
	results.Check("workspace_validation_accepts_bound_request", workspace.ValidateForWorkspace(context, request, validation_runner));
	outcome = workspace.Run(context);
	results.Check("bound_source_executes_without_overwriting_stored_template", ass.Events.size() == 5 && Line(ass, 4).Text.get() == "workspace-bound-result" && Line(ass, 2).Text.get() == "return \"stored-source\"" && Line(ass, 2).Comment);
	results.Check("workspace_selection_and_source_registry", selection.Rows() == std::vector<int>{4} && selection.GetActiveLine() == &Line(ass, 4) && request->sources->Find(source.uri) && request->sources->Find(source.uri)->text == source.text);
	auto clipboard_source = request->sources->Find("aegisub-builtin://aegisub/clipboard.lua");
	results.Check("workspace_registered_builtin_clipboard", clipboard_source && clipboard_source->display_name == "clipboard.lua" && clipboard_source->text.find("__clipboard_native") != std::string::npos);
	results.Check("workspace_invocation_completed", outcome == AutomationInvocationOutcome::Completed && host->ui.state.observation->outcomes.back() == AutomationInvocationOutcome::Completed);
	host->ui.state.workspace.reset();
	context.workspace_invocation_active = false;
	SaveAndCompare(ass, artifacts / "workspace.ass", results);

	results.Begin("runtime_snapshots_and_mutation_trace");
	auto const& observation = *host->ui.state.observation;
	results.Check("runtime_snapshots_have_real_host_context", !observation.snapshots.empty() && observation.snapshots.front().context_snapshot.has_project_context && observation.snapshots.front().context_snapshot.media.video_width == 1280 && observation.snapshots.front().context_snapshot.project.style_count == 2);
	auto records = host->journal->GetRecords();
	results.Check("rollback_is_recorded_by_runtime", std::ranges::count_if(records, [](auto const& record) { return record.kind == AutomationMutationRecordKind::Cancel; }) >= 3);
	std::string trace_error;
	results.Check("mutation_trace_written", host->journal->WriteTraceFile(artifacts / "mutations.ndjson", trace_error));

	results.Begin("reload_and_deactivation");
	script->Reload();
	results.Check("reload_deactivates_old_features", script->GetLoadedState() && registry->macros.empty() && registry->filters.empty() && registry->macro_deactivations == 4 && registry->filter_deactivations == 1);
	script->CommitPendingFeatures();
	results.Check("reload_publishes_new_features", registry->macros.size() == 4 && registry->filters.size() == 1 && registry->macro_activations == 8);
	selection.Select(ass, {0, 1}, 0);
	results.Check("reloaded_macro_consumes_live_document", registry->Find("Neutral/Edit").Validate(context));
	script->SetFeatureRegistry({});
	results.Check("detaching_registry_deactivates_features", registry->macros.empty() && registry->filters.empty() && script->GetRuntimeMacros().size() == 4);
	script->SetFeatureRegistry(registry);
	script->CommitPendingFeatures();
	script.reset();
	results.Check("destroy_deactivates_all_published_features", registry->macros.empty() && registry->filters.empty() && registry->macro_activations == registry->macro_deactivations && registry->filter_activations == registry->filter_deactivations);
	results.Check("no_unexpected_service_diagnostics", services->warnings.empty() && services->errors.empty());

	json::Object evidence;
	evidence["collections"] = ExerciseCollections(fixtures, artifacts, services, host, context, results);
	evidence["fresh_hosts"] = ExerciseFreshHosts(fixtures, artifacts, services, results);
	evidence["service_scopes"] = ExerciseServiceScopes(fixtures, artifacts, results);
	results.Begin("invocation_outcomes");
	json::Object outcomes;
	for (auto const& [name, outcome] : std::vector<std::pair<std::string, AutomationInvocationOutcome>>{{"completed", AutomationInvocationOutcome::Completed}, {"cancelled", AutomationInvocationOutcome::Cancelled}, {"failed", AutomationInvocationOutcome::Failed}}) {
		auto count = std::ranges::count(observation.outcomes, outcome);
		results.Check("nonzero_" + name + "_outcomes", count > 0);
		outcomes[name] = static_cast<json::Integer>(count);
	}
	evidence["outcomes"] = std::move(outcomes);
	evidence["runtime_snapshots"] = static_cast<json::Integer>(observation.snapshots.size());
	evidence["dialog_requests"] = host->ui.state.dialog_count;
	evidence["progress_updates"] = host->ui.state.progress_updates;
	evidence["host_history_commits"] = static_cast<json::Integer>(history.messages.size());
	evidence["macro_activations"] = registry->macro_activations;
	evidence["macro_deactivations"] = registry->macro_deactivations;
	evidence["filter_activations"] = registry->filter_activations;
	evidence["filter_deactivations"] = registry->filter_deactivations;
	evidence["text_extent_calls"] = services->text_extent_calls;
	json::Array files;
	for (auto const *filename : {"accepted.ass", "exported.ass", "workspace.ass", "host-snapshot.ass", "service-scope.ass", "mutations.ndjson", "runtime.log"}) files.emplace_back(filename);
	evidence["artifacts"] = std::move(files);
	return evidence;
}
}

int main(int argc, char **argv) {
	if (argc != 2) {
		std::cerr << "Usage: automation-neutral-runtime-e2e <artifact-directory>\n";
		return 2;
	}
	Results results;
	fs::path artifacts(argv[1]);
	std::error_code error;
	fs::create_directories(artifacts, error);
	if (error) {
		std::cerr << "Could not create artifact directory\n";
		return 2;
	}
	try {
		auto evidence = Run(artifacts, results);
		results.Write(artifacts, true, {}, std::move(evidence));
		std::cout << "Neutral Lua runtime E2E passed; result.json and ASS artifacts written\n";
		return 0;
	}
	catch (agi::Exception const& exception) {
		results.Write(artifacts, false, exception.GetMessage(), {});
		std::cerr << exception.GetMessage() << '\n';
	}
	catch (std::exception const& exception) {
		results.Write(artifacts, false, exception.what(), {});
		std::cerr << exception.what() << '\n';
	}
	return 1;
}
