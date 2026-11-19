#include "automation_session.h"

#include "ass_attachment.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style.h"
#include "automation/automation_script_collection.h"
#include "automation/engine/automation_engine_registry.h"
#include "automation/local_script_references.h"
#include "automation/automation_text_extents.h"
#include "export_dialog.h"
#include "options.h"
#include "row_clipboard.h"
#include "subtitle_document.h"
#include "ui_dispatch.h"
#include "translation_service.h"

#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/log.h>
#include <libaegisub/path.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace Automation4;

agi::fs::path SubtitleDirectory(agi::fs::path const& filename) {
	return filename.empty() ? agi::fs::path() : std::filesystem::absolute(filename).parent_path();
}

agi::fs::path MediaDirectory(agi::fs::path const& filename) {
	return filename.empty() || agi::IsNonFilesystemMediaPath(filename) ? agi::fs::path() : std::filesystem::absolute(filename).parent_path();
}

struct Bindings {
	AutomationSessionSettings settings;
	agi::ui::WeakLifetime lifetime;
	void Check() const {
		if (lifetime.expired())
			throw std::runtime_error(_("The Automation host has closed."));
	}
	template <typename Callback>
		requires(!std::is_void_v<std::invoke_result_t<Callback&>>)
	[[nodiscard]] auto OnUi(Callback callback) const {
		return agi::ui::MainInvoke([this, &callback] {
			Check();
			return callback();
		});
	}
	template <typename Callback>
		requires std::is_void_v<std::invoke_result_t<Callback&>>
	void OnUi(Callback callback) const {
		agi::ui::MainInvoke([this, &callback] {
			Check();
			callback();
		});
	}
	[[nodiscard]] AutomationSessionUiServices UiServices(AutomationUiAnchor anchor = {}) const {
		return OnUi([&] {
			auto services = settings.ui_services ? settings.ui_services(anchor) : AutomationSessionUiServices{.files = settings.files, .background_runners = settings.background_runners, .notifications = settings.notifications};
			if (!services.files || !services.background_runners || !services.notifications)
				throw std::runtime_error(_("Automation UI services are unavailable."));
			return services;
		});
	}
};

class RuntimeServices final : public AutomationRuntimeServices {
	std::shared_ptr<Bindings> bindings;

	public:
	explicit RuntimeServices(std::shared_ptr<Bindings> bindings) : bindings(std::move(bindings)) {}
	[[nodiscard]] std::string Translate(std::string const& text) const override {
		return bindings->OnUi([&] { return bindings->settings.translate ? bindings->settings.translate(text) : text; });
	}
	[[nodiscard]] std::string GetClipboard() const override {
		return bindings->OnUi([&] { return bindings->settings.clipboard->Read().text; });
	}
	[[nodiscard]] bool SetClipboard(std::string const& text) const override {
		return bindings->OnUi([&] {
			bindings->settings.clipboard->Write({.text = text});
			return true;
		});
	}
	bool CalculateTextExtents(AssStyle const& style, std::string const& text, double& width, double& height,
							  double& descent, double& external_leading) const override {
		bindings->Check();
		if (bindings->settings.text_extents)
			return bindings->settings.text_extents(style, text, width, height, descent, external_leading);
		return CalculateAutomationTextExtents(style, text, width, height, descent, external_leading);
	}
	void InstallLuaModules(lua_State *state) const override {
		bindings->Check();
		if (bindings->settings.install_lua_modules)
			bindings->settings.install_lua_modules(state);
	}
	void LogWarning(std::string const& message) const override {
		LOG_W("automation/runtime") << message;
	}
	void LogError(std::string const& message) const override {
		LOG_E("automation/runtime") << message;
	}
};

class MediaState final : public AutomationMediaState {
	AutomationSessionMediaSnapshot snapshot;

	public:
	explicit MediaState(AutomationSessionMediaSnapshot snapshot) : snapshot(std::move(snapshot)) {}
	[[nodiscard]] AutomationMediaSnapshot CaptureSnapshot() const override { return snapshot.state; }
	[[nodiscard]] agi::fs::path const& AudioFile() const { return snapshot.audio_file; }
	[[nodiscard]] agi::fs::path const& VideoFile() const { return snapshot.video_file; }
	[[nodiscard]] std::optional<int> FrameFromMs(int ms) const override {
		if (!snapshot.fps.IsLoaded())
			return {};
		return snapshot.fps.CheckedFrameAtTime(ms, agi::vfr::START);
	}
	[[nodiscard]] std::optional<int> MsFromFrame(int frame) const override {
		if (!snapshot.fps.IsLoaded())
			return {};
		return snapshot.fps.CheckedTimeAtFrame(frame, agi::vfr::START);
	}
	[[nodiscard]] std::optional<AutomationVideoInfo> TryGetVideoInfo() const override {
		auto const& state = snapshot.state;
		if (!state.has_video)
			return {};
		return AutomationVideoInfo{.width = state.video_width, .height = state.video_height, .aspect_ratio = state.video_aspect_ratio, .aspect_ratio_type = state.video_aspect_ratio_type};
	}
	[[nodiscard]] std::vector<int> GetKeyframes() const override { return snapshot.state.keyframes; }
	[[nodiscard]] std::optional<AutomationAudioSelection> TryGetAudioSelection() const override {
		if (!snapshot.state.has_audio_selection)
			return {};
		return AutomationAudioSelection{.begin = snapshot.state.audio_selection_begin, .end = snapshot.state.audio_selection_end};
	}
};

class Progress final : public AutomationProgress {
	agi::ProgressSink& sink;
	AutomationUiProxy& ui;

	public:
	Progress(agi::ProgressSink& sink, AutomationUiProxy& ui) : sink(sink), ui(ui) {}
	void SetIndeterminate() override { sink.SetIndeterminate(); }
	void SetTitle(std::string const& title) override { sink.SetTitle(title); }
	void SetMessage(std::string const& message) override { sink.SetMessage(message); }
	void SetProgress(int64_t current, int64_t maximum) override { sink.SetProgress(current, maximum); }
	void Log(std::string const& message) override { sink.Log(message); }
	bool IsCancelled() override { return sink.IsCancelled(); }
	void ShowDialog(AutomationDialog& dialog) override { ui.ShowDialog(*this, dialog); }
	std::vector<agi::fs::path> RequestOpenFiles(AutomationOpenFileDialogRequest const& request) override { return ui.RequestOpenFiles(*this, request); }
	agi::fs::path RequestSaveFile(AutomationSaveFileDialogRequest const& request) override { return ui.RequestSaveFile(*this, request); }
	[[nodiscard]] int GetTraceLevel() const override { return config::GetIntOptionOrDefault("Automation/Trace Level", 3); }
};

class Runner final : public AutomationRunner {
	std::unique_ptr<agi::BackgroundRunner> runner;
	AutomationUiProxy& ui;

	public:
	Runner(std::unique_ptr<agi::BackgroundRunner> runner, AutomationUiProxy& ui) : runner(std::move(runner)), ui(ui) {}
	void Run(std::function<void(AutomationProgress *)> task) override {
		runner->Run([&](agi::ProgressSink *sink) {
			Progress progress(*sink, ui);
			task(&progress);
		});
	}
};

class UiProxy final : public AutomationUiProxy {
	std::shared_ptr<Bindings> bindings;

	public:
	explicit UiProxy(std::shared_ptr<Bindings> bindings) : bindings(std::move(bindings)) {}
	void ShowStatus(std::string const& message, int) override {
		bindings->OnUi([&] { if (bindings->settings.status) bindings->settings.status(message); });
	}
	[[nodiscard]] bool SupportsInteractiveDialogs() const override { return static_cast<bool>(bindings->settings.show_dialog); }
	[[nodiscard]] std::unique_ptr<AutomationRunner> CreateBackgroundScriptRunner(std::string const& title, AutomationUiAnchor anchor) const override {
		return bindings->OnUi([&]() -> std::unique_ptr<AutomationRunner> {
			return std::make_unique<Runner>(bindings->UiServices(anchor).background_runners->Create(title, ""), const_cast<UiProxy&>(*this));
		});
	}
	void ShowDialog(AutomationProgress& sink, AutomationDialog& dialog) override {
		if (sink.IsCancelled())
			throw agi::UserCancelException("Automation cancelled");
		bindings->OnUi([&] {
			if (!bindings->settings.show_dialog)
				throw std::runtime_error(_("Automation dialogs are unavailable."));
			bindings->settings.show_dialog(dialog);
		});
		if (sink.IsCancelled())
			throw agi::UserCancelException("Automation cancelled");
	}
	std::vector<agi::fs::path> RequestOpenFiles(AutomationProgress& sink, AutomationOpenFileDialogRequest const& request) override {
		if (sink.IsCancelled())
			throw agi::UserCancelException("Automation cancelled");
		return bindings->OnUi([&] {
			if (request.multiple)
				return bindings->UiServices().files->RequestOpenFiles({.title = request.message, .default_filename = request.file, .wildcard = request.wildcard, .default_path = request.dir, .must_exist = request.must_exist});
			auto selected = bindings->UiServices().files->RequestOpenFile({.title = request.message, .default_filename = request.file, .wildcard = request.wildcard, .default_path = request.dir, .must_exist = request.must_exist});
			return selected.empty() ? std::vector<agi::fs::path>() : std::vector<agi::fs::path>{std::move(selected)};
		});
	}
	agi::fs::path RequestSaveFile(AutomationProgress& sink, AutomationSaveFileDialogRequest const& request) override {
		if (sink.IsCancelled())
			throw agi::UserCancelException("Automation cancelled");
		return bindings->OnUi([&] {
			return bindings->UiServices().files->RequestSaveFile({.title = request.message, .default_filename = request.file, .wildcard = request.wildcard, .default_path = request.dir, .prompt_overwrite = request.prompt_overwrite});
		});
	}
	[[nodiscard]] std::shared_ptr<agi::FileDialogService> GetFileDialogService() const override { return bindings->UiServices().files; }
	[[nodiscard]] bool CanFocusSubtitleEditBox() const override { return static_cast<bool>(bindings->settings.focus_editor); }
	[[nodiscard]] std::optional<AutomationSubtitleEditBoxCursor> TryGetSubtitleEditBoxCursor() const override {
		return bindings->OnUi([&] { return bindings->settings.editor_cursor ? bindings->settings.editor_cursor() : std::optional<AutomationSubtitleEditBoxCursor>(); });
	}
	[[nodiscard]] std::optional<AutomationVisualGuideSnapshot> TryGetVisualGuides() const override {
		return bindings->OnUi([&] { return bindings->settings.visual_guides ? bindings->settings.visual_guides() : std::optional<AutomationVisualGuideSnapshot>(); });
	}
	bool ScrollAudioToTime(int ms) override {
		return bindings->OnUi([&] { return bindings->settings.scroll_audio && bindings->settings.scroll_audio(ms); });
	}
	bool FocusSubtitleEditBox() override {
		return bindings->OnUi([&] { return bindings->settings.focus_editor && bindings->settings.focus_editor(); });
	}
	bool SetSubtitleEditBoxCursor(int index, bool after) override {
		return bindings->OnUi([&] { return bindings->settings.set_editor_cursor && bindings->settings.set_editor_cursor(index, after); });
	}
	bool SetSubtitleEditBoxSelection(int start, int stop) override {
		return bindings->OnUi([&] { return bindings->settings.set_editor_selection && bindings->settings.set_editor_selection(start, stop); });
	}
};

class Host final : public AutomationHost {
	void const *identity;
	AutomationProjectSnapshot project;
	std::optional<AutomationProjectPropertiesView> properties;
	agi::fs::path filename;
	agi::Path paths;
	MediaState media;
	UiProxy ui;

	public:
	Host(SubtitleDocument const& document, std::shared_ptr<Bindings> bindings)
		: identity(document.ReadOnlyFile()), filename(document.Path()), paths(config::path ? *config::path : agi::Path()),
		  media(bindings->settings.capture_media ? bindings->settings.capture_media() : AutomationSessionMediaSnapshot()), ui(std::move(bindings)) {
		paths.SetToken("?script", SubtitleDirectory(filename));
		auto const *file = document.ReadOnlyFile();
		if (!file)
			return;
		auto const& source = file->Properties;
		auto references = document.GetMediaFileReferences();
		auto timeline = document.GetTimelineFileReferences();
		auto const state = media.CaptureSnapshot();
		paths.SetToken("?audio", state.has_audio ? MediaDirectory(media.AudioFile().empty() ? references.audio : media.AudioFile()) : agi::fs::path());
		paths.SetToken("?video", state.has_video ? MediaDirectory(media.VideoFile().empty() ? references.video : media.VideoFile()) : agi::fs::path());
		properties = AutomationProjectPropertiesView{.automation_scripts = source.automation_scripts, .export_filters = source.export_filters, .export_encoding = source.export_encoding, .style_storage = source.style_storage, .video_zoom = source.video_zoom, .ar_value = source.ar_value, .scroll_position = source.scroll_position, .active_row = document.ActiveRow(), .ar_mode = source.ar_mode, .video_position = source.video_position, .audio_file = references.audio, .video_file = references.video, .timecodes_file = timeline.timecodes, .keyframes_file = timeline.keyframes};
		project.script_filename = agi::fs::PathToString(filename.filename());
		project.subtitle_file = agi::fs::PathToString(filename);
		project.automation_scripts = source.automation_scripts;
		project.export_filters = source.export_filters;
		project.export_encoding = source.export_encoding;
		project.style_storage = source.style_storage;
		project.audio_file = agi::fs::PathToString(references.audio);
		project.video_file = agi::fs::PathToString(references.video);
		project.timecodes_file = agi::fs::PathToString(timeline.timecodes);
		project.keyframes_file = agi::fs::PathToString(timeline.keyframes);
		project.play_res_x = file->GetScriptInfoAsInt("PlayResX");
		project.play_res_y = file->GetScriptInfoAsInt("PlayResY");
		project.info_count = static_cast<int>(file->Info.size());
		project.style_count = static_cast<int>(file->Styles.size());
		project.event_count = static_cast<int>(file->Events.size());
		project.attachment_count = static_cast<int>(file->Attachments.size());
		project.extradata_count = static_cast<int>(file->Extradata.size());
		for (auto const& line : file->Events) {
			if (line.Comment)
				++project.comment_count;
			else
				++project.dialogue_count;
		}
		project.video_zoom = source.video_zoom;
		project.ar_value = source.ar_value;
		project.scroll_position = source.scroll_position;
		project.ar_mode = source.ar_mode;
		project.active_row = document.ActiveRow();
		project.video_position = source.video_position;
	}
	[[nodiscard]] bool HasProjectContext() const override { return identity != nullptr; }
	[[nodiscard]] void const *ProjectContextIdentity() const override { return identity; }
	[[nodiscard]] AutomationProjectSnapshot CaptureProjectSnapshot() const override { return project; }
	[[nodiscard]] AutomationMediaState const& Media() const override { return media; }
	[[nodiscard]] AutomationUiProxy& Ui() override { return ui; }
	[[nodiscard]] AutomationUiProxy const& Ui() const override { return ui; }
	[[nodiscard]] std::optional<agi::fs::path> TryGetFileName() const override {
		return filename.empty() ? std::optional<agi::fs::path>() : filename.filename();
	}
	[[nodiscard]] agi::fs::path DecodePath(std::string const& path) const override { return paths.Decode(path); }
	[[nodiscard]] std::optional<AutomationProjectPropertiesView> TryGetProjectProperties() const override { return properties; }
	[[nodiscard]] std::shared_ptr<AutomationMutationJournal> GetMutationJournal() const override { return {}; }
};

class Selection final : public AutomationSelection {
	std::set<AssDialogue *> selected;
	AssDialogue *active = nullptr;
	bool replaced = false;

	public:
	explicit Selection(SubtitleDocument const& document) {
		if (auto const *file = document.ReadOnlyFile()) {
			for (auto const& line : file->Events) {
				if (std::ranges::binary_search(document.SelectedRows(), line.Row))
					selected.insert(const_cast<AssDialogue *>(&line));
				if (line.Row == document.ActiveRow())
					active = const_cast<AssDialogue *>(&line);
			}
		}
	}
	[[nodiscard]] std::set<AssDialogue *> const& GetSelectedSet() const override { return selected; }
	[[nodiscard]] AssDialogue *GetActiveLine() const override { return active; }
	void SetSelectionAndActive(std::set<AssDialogue *> selection, AssDialogue *current) override {
		selected = std::move(selection);
		active = current;
		replaced = true;
	}
	bool Publish(SubtitleDocument& document) const {
		if (!replaced)
			return false;
		std::vector<int> rows;
		int active_row = -1;
		std::size_t found = 0;
		for (auto const& line : document.ReadOnlyFile()->Events) {
			if (selected.contains(const_cast<AssDialogue *>(&line))) {
				rows.push_back(line.Row);
				++found;
			}
			if (&line == active)
				active_row = line.Row;
		}
		if (found != selected.size() || (active && active_row < 0))
			throw std::runtime_error(_("Automation returned a selection outside the subtitle document."));
		return document.ApplyAutomationSelection(std::move(rows), active_row);
	}
};

class Features final : public AutomationFeatureRegistry {
	public:
	std::map<std::string, AutomationMacro *, std::less<>> macros;
	std::vector<AutomationExportFilter *> filters;
	bool ActivateMacro(AutomationMacro& macro) override { return macros.emplace(macro.Name(), &macro).second; }
	void DeactivateMacro(AutomationMacro& macro) override {
		auto found = macros.find(macro.Name());
		if (found != macros.end() && found->second == &macro)
			macros.erase(found);
	}
	void ActivateFilter(AutomationExportFilter& filter) override {
		auto const original = filter.Name();
		auto name = original;
		int copy = 1;
		while (name == ExportFilterName(ExportFilter::TransformFramerate) || name == ExportFilterName(ExportFilter::FixStyles) ||
			   std::ranges::any_of(filters, [&](auto const *existing) { return existing->Name() == name; }))
			name = original + " (" + std::to_string(copy++) + ")";
		filter.SetName(std::move(name));
		auto position = std::ranges::find_if(filters, [&](auto const *existing) { return existing->Priority() < filter.Priority(); });
		filters.insert(position, &filter);
	}
	void DeactivateFilter(AutomationExportFilter& filter) override { std::erase(filters, &filter); }
};
}

class AutomationSession::Impl {
	public:
	SubtitleDocument& document;
	agi::ui::Lifetime lifetime = agi::ui::MakeLifetime();
	std::shared_ptr<Bindings> bindings;
	std::shared_ptr<AutomationRuntimeServices> services;
	std::shared_ptr<Features> features = std::make_shared<Features>();
	bool busy = false;
	bool macro_running = false;
	int export_leases = 0;
	std::map<std::string, AutomationMacroRow, std::less<>> macro_presentation;
	presentation::Revision presentation_revision = 0;
	std::string status;
	AutomationScriptCollection<> global, local;
	AutomationScriptReloadGate global_gate, local_gate;

	Impl(SubtitleDocument& document, AutomationSessionSettings settings)
		: document(document), bindings(std::make_shared<Bindings>(Bindings{.settings = std::move(settings), .lifetime = lifetime})),
		  services(std::make_shared<aegisub::gacui::RuntimeServices>(bindings)),
		  global([this](auto, auto const&) { CheckMutation(); }, [this] { macro_presentation.clear(); Changed(); }),
		  local([this](auto, auto const&) { CheckMutation(); }, [this] { macro_presentation.clear(); SaveReferences(); Changed(); }) {
		auto const& supplied = bindings->settings;
		if (!supplied.files || !supplied.background_runners || !supplied.notifications || !supplied.clipboard || !supplied.ready)
			throw std::invalid_argument("Automation requires file, progress, notification, clipboard and readiness services.");
	}
	~Impl() { lifetime.reset(); }
	void CheckMutation() const {
		agi::ui::VerifyAccess();
		if (macro_running || export_leases)
			throw std::runtime_error(_("Automation scripts cannot be changed during macro execution or export."));
	}
	void Changed() const {
		if (bindings->settings.changed)
			bindings->settings.changed();
	}
	void CheckIdle() const {
		agi::ui::VerifyAccess();
		if (busy || export_leases)
			throw std::runtime_error(_("Automation is busy."));
	}
	[[nodiscard]] agi::fs::path BaseDirectory() const {
		return bindings->settings.automation_base_directory ? bindings->settings.automation_base_directory() : bindings->settings.automation_directory;
	}
	[[nodiscard]] std::string References(agi::fs::path const& destination) const {
		agi::Path paths = config::path ? *config::path : agi::Path();
		paths.SetToken("?script", SubtitleDirectory(destination));
		std::vector<agi::fs::path> filenames;
		for (auto const& script : local.GetScripts())
			filenames.push_back(script->GetFilename());
		return SerializeLocalScriptReferences(filenames, paths, BaseDirectory());
	}
	void SaveReferences() {
		if (document.HasDocument())
			document.SetAutomationScriptReferences(References(document.Path()));
	}
	void Attach(AutomationScriptInstance& script) {
		script.SetAutomationHost(std::make_shared<Host>(document, bindings));
		script.SetFeatureRegistry(features);
	}
	void Report(AutomationScriptLoadResult const& result) {
		std::string message;
		for (auto const& diagnostic : result.diagnostics) {
			if (!message.empty())
				message += "\n\n";
			message += diagnostic.message;
		}
		status.clear();
		if (!result.diagnostics.empty()) {
			bool const errors = result.error_count > 0 || std::ranges::any_of(result.diagnostics, [](auto const& diagnostic) { return diagnostic.error; });
			status = errors ? _("Automation scripts failed to load") : _("Automation script loading warnings");
			if (bindings->settings.status)
				bindings->settings.status(status);
			if (errors)
				bindings->UiServices().notifications->ShowError(_("Automation"), message);
			else
				bindings->UiServices().notifications->ShowWarning(_("Automation"), message);
		}
	}
	bool Load(bool autoload) {
		CheckIdle();
		busy = true;
		auto finish = agi::make_scope_exit([this] { busy = false; Changed(); });
		Changed();
		auto ticket = autoload ? global_gate.Begin() : local_gate.Begin();
		auto const revision = document.Revision();
		auto const *identity = document.ReadOnlyFile();
		auto references = document.AutomationScriptReferences();
		auto directory = SubtitleDirectory(document.Path());
		auto base_directory = BaseDirectory();
		AutomationScriptLoadResult result;
		auto runner = bindings->UiServices().background_runners->Create(_("Automation"), _("Loading scripts"));
		runner->Run([&](agi::ProgressSink *sink) {
			if (sink->IsCancelled())
				throw agi::UserCancelException("Automation loading cancelled");
			result = autoload ? LoadAutoloadScripts(bindings->settings.autoload_directories, services)
							  : LoadLocalScripts(references, directory, agi::fs::PathToString(base_directory), services);
			if (sink->IsCancelled())
				throw agi::UserCancelException("Automation loading cancelled");
		});
		if (!ticket.IsCurrent() || (!autoload && (identity != document.ReadOnlyFile() || revision != document.Revision())))
			throw agi::UserCancelException("Automation loading was superseded");
		for (auto& script : result.scripts)
			Attach(*script);
		(autoload ? global : local).ReplaceAll(std::move(result.scripts));
		Report(result);
		return result.error_count == 0 && std::ranges::none_of(result.diagnostics, [](auto const& diagnostic) { return diagnostic.error; });
	}
	std::pair<AutomationScriptCollection<> *, AutomationScriptInstance *> Find(std::string const& id) {
		auto const global_id = id.starts_with("global:");
		if (!global_id && !id.starts_with("local:"))
			throw std::invalid_argument("Unknown Automation script identity.");
		auto& collection = global_id ? global : local;
		auto *script = collection.FindById(std::string_view(id).substr(global_id ? 7 : 6));
		if (!script)
			throw std::runtime_error(_("The Automation script is no longer managed."));
		return {&collection, script};
	}
	AutomationMacroContext Context(Selection& selection) {
		auto const *identity = document.ReadOnlyFile();
		auto const revision = document.Revision();
		return {.ass = const_cast<AssFile *>(identity), .selection = &selection, .host = std::make_shared<Host>(document, bindings), .document_generation = revision, .workspace_invocation_active = false, .is_current = [this, weak = agi::ui::WeakLifetime(lifetime), identity, revision] {
					return agi::ui::MainInvoke([&] { return !weak.expired() && identity == document.ReadOnlyFile() && revision == document.Revision(); });
				}};
	}
};

AutomationSession::AutomationSession(SubtitleDocument& document, AutomationSessionSettings settings)
	: impl(std::make_shared<Impl>(document, std::move(settings))) {}
AutomationSession::~AutomationSession() { impl->lifetime.reset(); }
std::shared_ptr<AutomationRuntimeServices> AutomationSession::RuntimeServices() const { return impl->services; }
void AutomationSession::Initialize() {
	ReloadAutoload();
	DocumentAdopted();
}
void AutomationSession::DocumentAdopted() { impl->Load(false); }
void AutomationSession::ReloadAutoload() { impl->Load(true); }
bool AutomationSession::Busy() const { return impl->busy || impl->export_leases; }

void AutomationSession::AddLocalScript(agi::fs::path const& filename) {
	impl->CheckIdle();
	if (!impl->document.HasDocument())
		throw std::runtime_error(_("No subtitle document is open."));
	if (IsAutomationScriptLoaded(filename, impl->global.GetScripts(), impl->local.GetScripts()))
		throw std::runtime_error(_("This Automation script is already loaded."));
	impl->busy = true;
	auto finish = agi::make_scope_exit([this] { impl->busy = false; impl->Changed(); });
	impl->Changed();
	auto ticket = impl->local_gate.Begin();
	auto const revision = impl->document.Revision();
	AutomationScriptLoadAttempt result;
	auto runner = impl->bindings->UiServices().background_runners->Create(_("Automation"), _("Loading script"));
	runner->Run([&](agi::ProgressSink *sink) {
		result = LoadAutomationScript(filename, true, impl->services);
		if (sink->IsCancelled())
			throw agi::UserCancelException("Automation loading cancelled");
	});
	if (!ticket.IsCurrent() || revision != impl->document.Revision())
		throw agi::UserCancelException("Automation loading was superseded");
	if (!result.script)
		throw std::runtime_error(_("No Automation engine could load this file."));
	impl->Attach(*result.script);
	auto const failed = !result.script->GetLoadedState();
	auto description = result.script->GetDescription();
	impl->local.Add(std::move(result.script));
	if (failed)
		impl->bindings->UiServices().notifications->ShowWarning(_("Automation"), description);
}

void AutomationSession::RemoveScript(std::string const& id) {
	impl->CheckIdle();
	auto [collection, script] = impl->Find(id);
	if (collection != &impl->local)
		throw std::runtime_error(_("Global Automation scripts cannot be removed here."));
	impl->busy = true;
	auto finish = agi::make_scope_exit([this] { impl->busy = false; impl->Changed(); });
	impl->Changed();
	collection->Remove(script);
}

void AutomationSession::ReloadScript(std::string const& id) {
	impl->CheckIdle();
	auto [collection, script] = impl->Find(id);
	impl->busy = true;
	auto finish = agi::make_scope_exit([this] { impl->busy = false; impl->Changed(); });
	impl->Changed();
	impl->Attach(*script);
	collection->Reload(script);
	if (!script->GetLoadedState())
		impl->bindings->UiServices().notifications->ShowWarning(_("Automation"), script->GetDescription());
}

AutomationManagerSnapshot AutomationSession::Snapshot() const {
	agi::ui::VerifyAccess();
	AutomationManagerSnapshot snapshot;
	snapshot.busy = Busy();
	snapshot.status = impl->status;
	for (auto const scope : {AutomationScriptScope::Global, AutomationScriptScope::Local}) {
		auto const& collection = scope == AutomationScriptScope::Global ? impl->global : impl->local;
		for (auto const& entry : collection.GetSnapshot(scope)) {
			bool const global = scope == AutomationScriptScope::Global;
			auto const *script = collection.FindById(entry.id);
			std::string info = _("Name: ") + entry.name + _("\nDescription: ") + entry.description + _("\nAuthor: ") + entry.author +
							   _("\nVersion: ") + entry.version + _("\nFull path: ") + agi::fs::PathToString(entry.filename) + _("\nEngine: ") + entry.engine +
							   _("\nState: ") + (entry.loaded ? _("Correctly loaded") : _("Failed to load")) + _("\n\nFeatures provided by script:");
			for (auto const *macro : script->GetRuntimeMacros())
				info += _("\n    Macro: ") + macro->Display() + " (" + macro->Name() + ")";
			for (auto const *filter : script->GetRuntimeFilters())
				info += _("\n    Export filter: ") + filter->Name();
			snapshot.rows.push_back({.id = (global ? "global:" : "local:") + entry.id, .name = entry.name, .filename = agi::fs::PathToString(entry.filename.filename()), .description = entry.description, .author = entry.author, .version = entry.version, .engine = entry.engine, .info = std::move(info), .is_global = global, .loaded = entry.loaded});
		}
	}
	snapshot.info = _("Total scripts loaded: ") + std::to_string(snapshot.rows.size()) +
					_("\nGlobal scripts loaded: ") + std::to_string(impl->global.GetScripts().size()) +
					_("\nLocal scripts loaded: ") + std::to_string(impl->local.GetScripts().size()) + _("\n\nScripting engines installed:");
	for (auto const& engine : AutomationEngineRegistry::GetEngines())
		snapshot.info += "\n- " + engine->EngineName() + " (" + engine->FilenamePattern() + ")";
	return snapshot;
}

AutomationManagerActions AutomationSession::ManagerActions() {
	AutomationManagerActions actions{.snapshot = [this] { return Snapshot(); },
									 .add = [this] {
										 impl->CheckIdle();
										 std::string wildcard;
										 for (auto const& engine : AutomationEngineRegistry::GetEngines()) {
											 if (!wildcard.empty())
												 wildcard += "|";
											 wildcard += engine->EngineName() + " (" + engine->FilenamePattern() + ")|" + engine->FilenamePattern();
										 }
										 if (!wildcard.empty())
											 wildcard += "|";
										 wildcard += _("All files (*.*)|*.*");
										 auto filenames = impl->bindings->UiServices().files->RequestOpenFiles({.title = _("Add Automation script"), .wildcard = wildcard});
										 for (auto const& filename : filenames) {
											 try {
												 AddLocalScript(filename);
											 }
											 catch (agi::UserCancelException const&) {
												 throw;
											 }
											 catch (std::exception const& error) {
												 impl->bindings->UiServices().notifications->ShowError(_("Automation"), error.what());
											 }
										 } },
									 .rescan = [this] { ReloadAutoload(); },
									 .help = impl->bindings->settings.help,
									 .remove = [this](std::string const& id) { RemoveScript(id); },
									 .reload = [this](std::string const& id) { ReloadScript(id); }};
	if (!impl->document.HasDocument())
		actions.add = {};
	return actions;
}

std::vector<AutomationMacroRow> AutomationSession::Macros(bool validate) {
	agi::ui::VerifyAccess();
	std::vector<AutomationMacroRow> result;
	bool const ready = !Busy() && impl->document.HasDocument() && impl->bindings->settings.ready();
	auto const previous_busy = impl->busy;
	auto const previous_running = impl->macro_running;
	if (ready && validate)
		impl->busy = impl->macro_running = true;
	auto finish = agi::make_scope_exit([&] {
		impl->busy = previous_busy;
		impl->macro_running = previous_running;
	});
	for (auto const& [id, macro] : impl->features->macros) {
		AutomationMacroRow row{.id = id, .name = macro->Display(), .help = macro->Help()};
		if (ready && validate) {
			Selection selection(impl->document);
			auto context = impl->Context(selection);
			row.enabled = macro->Validate(context);
			row.help = macro->Help();
			if (macro->Type() & (MACRO_TOGGLE | MACRO_RADIO))
				row.checked = macro->IsActive(context);
			impl->macro_presentation[id] = row;
			impl->presentation_revision = impl->document.Revision();
		}
		else if (impl->presentation_revision == impl->document.Revision()) {
			auto cached = impl->macro_presentation.find(id);
			if (cached != impl->macro_presentation.end()) {
				row.enabled = ready && cached->second.enabled;
				row.checked = cached->second.checked;
			}
		}
		result.push_back(std::move(row));
	}
	return result;
}

bool AutomationSession::HasMacro(std::string_view id) const {
	return impl->features->macros.contains(id);
}

AutomationInvocationOutcome AutomationSession::RunMacro(std::string const& id) {
	impl->CheckIdle();
	if (!impl->document.HasDocument() || !impl->bindings->settings.ready())
		throw std::runtime_error(_("Automation cannot run while subtitle input or loading is pending. Apply the pending edit first."));
	auto found = impl->features->macros.find(id);
	if (found == impl->features->macros.end())
		throw std::runtime_error(_("The Automation macro is no longer available."));
	Selection selection(impl->document);
	auto context = impl->Context(selection);
	impl->busy = impl->macro_running = true;
	auto finish = agi::make_scope_exit([this] { impl->macro_running = impl->busy = false; impl->Changed(); });
	impl->Changed();
	if (!found->second->Validate(context))
		throw std::runtime_error(_("The Automation macro is not available for this selection."));
	AutomationInvocationOutcome outcome = AutomationInvocationOutcome::Failed;
	bool changed = impl->document.RunAutomation(context.document_generation, [&](AssFile&) { outcome = found->second->Run(context); });
	if (outcome == AutomationInvocationOutcome::Completed)
		changed = selection.Publish(impl->document) || changed;
	if (outcome == AutomationInvocationOutcome::Completed)
		impl->status = changed ? _("Automation completed") : _("Automation made no changes");
	else
		impl->status = outcome == AutomationInvocationOutcome::Cancelled ? _("Automation cancelled") : _("Automation failed");
	if (impl->bindings->settings.status)
		impl->bindings->settings.status(impl->status);
	impl->macro_presentation.clear();
	return outcome;
}

std::vector<AutomationExportFilter *> AutomationSession::Filters() const { return impl->features->filters; }
AutomationExportContext AutomationSession::ExportContext() {
	impl->CheckIdle();
	impl->bindings->Check();
	if (!impl->document.HasDocument())
		throw std::runtime_error(_("No subtitle document is open."));
	auto mode = config::GetIntOptionOrDefault("Automation/Autoreload Mode", 1);
	if (mode != 0 && !(impl->bindings->settings.export_ready ? impl->bindings->settings.export_ready() : impl->bindings->settings.ready()))
		throw std::runtime_error(_("Automation cannot reload export scripts while subtitle input or loading is pending."));
	if (((mode & 1) && !impl->Load(false)) || ((mode & 2) && !impl->Load(true)))
		throw agi::UserCancelException("Automation export reload failed; see script diagnostics.");
	struct Lease {
		std::shared_ptr<Impl> owner;
		Selection selection;
		explicit Lease(std::shared_ptr<Impl> owner) : owner(std::move(owner)), selection(this->owner->document) { ++this->owner->export_leases; }
		~Lease() {
			if (!owner->lifetime) {
				--owner->export_leases;
				return;
			}
			agi::ui::MainInvoke([this] { --owner->export_leases; owner->Changed(); });
		}
	};
	auto lease = std::make_shared<Lease>(impl);
	auto refresh = [lease] {
		return lease->owner->bindings->OnUi([&] {
			if (!lease->owner->document.HasDocument())
				throw std::runtime_error(_("No subtitle document is open."));
			lease->selection = Selection(lease->owner->document);
			return lease->owner->Context(lease->selection);
		});
	};
	auto context = refresh();
	impl->Changed();
	return {.context = std::move(context), .lifetime = lease, .filters = impl->features->filters, .refresh_context = std::move(refresh), .configuration_snapshot = [lease] {
				return lease->owner->bindings->OnUi([&] {
					auto const *file = lease->owner->document.ReadOnlyFile();
					if (!file)
						throw std::runtime_error(_("No subtitle document is open."));
					return std::make_shared<AssFile>(*file);
				});
			}};
}
std::string AutomationSession::ReferencesForSaveAs(agi::fs::path const& destination) const { return impl->References(destination); }

void AutomationSession::SaveAs(agi::fs::path const& destination) {
	impl->CheckIdle();
	impl->busy = true;
	auto finish = agi::make_scope_exit([this] { impl->busy = false; impl->Changed(); });
	impl->Changed();
	auto previous = impl->document.AutomationScriptReferences();
	impl->document.SetAutomationScriptReferences(ReferencesForSaveAs(destination));
	try {
		impl->document.SaveAs(destination);
	}
	catch (...) {
		impl->document.SetAutomationScriptReferences(std::move(previous));
		throw;
	}
}
}
