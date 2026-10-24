#include "gacui_automation_fixture.h"
#include "gacui_window_capture.h"

#include "ui/gacui/editor_window.h"
#include "ui/gacui/workspace_window.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/workspace_layout.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/localization.h"
#include "ui/gacui/preferences_dialog.h"
#include "ui/gacui/preferences_options.h"
#include "AegisubProgress.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/ui_services.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "options.h"

#include <libaegisub/cajun/writer.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/json.h>
#include <libaegisub/option_value.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <exception>
#include <mutex>
#include <optional>
#include <sstream>
#include <type_traits>
#include <utility>
#include <vector>
#include <tlhelp32.h>

namespace aegisub::gacui::close_exit_smoke {
using namespace smoke;
using namespace vl::presentation::compositions;
using TimingRange = std::pair<std::int64_t, std::int64_t>;

constexpr auto edited_body = "{\\b1}Close exit edited, \xF0\x9F\x98\x80!\\NSecond fragment";
constexpr auto initial_body = "{\\i1}A b, \xF0\x9F\x98\x80\xE2\x80\x94z!";
constexpr auto unsaved_title = "Unsaved subtitle changes";
constexpr auto unsaved_message = "Save your subtitle changes, including pending audio timing?\nYes: Save. No: Discard. Cancel: Keep editing.";

void RequireCloseExitDesktop() {
	auto const required = GetEnvironmentVariableW(L"AEGISUB_CLOSE_EXIT_DESKTOP", nullptr, 0);
	Require(required > 1, "Close/exit requires its supervisor's explicit private-desktop identity");
	std::wstring expected(required, L'\0');
	auto const length = GetEnvironmentVariableW(L"AEGISUB_CLOSE_EXIT_DESKTOP", expected.data(), required);
	Require(length == required - 1, "Could not read the complete close/exit desktop identity");
	expected.resize(length);
	auto const desktop = GetThreadDesktop(GetCurrentThreadId());
	Require(desktop != nullptr, "Could not acquire the close/exit thread desktop");
	DWORD bytes = 0;
	Require(!GetUserObjectInformationW(desktop, UOI_NAME, nullptr, 0, &bytes) && GetLastError() == ERROR_INSUFFICIENT_BUFFER &&
				bytes >= 2 * sizeof(wchar_t) && bytes % sizeof(wchar_t) == 0,
			"Could not determine the complete close/exit thread desktop name size");
	std::wstring actual(bytes / sizeof(wchar_t), L'\0');
	DWORD copied_bytes = 0;
	Require(GetUserObjectInformationW(desktop, UOI_NAME, actual.data(), bytes, &copied_bytes) != FALSE && copied_bytes == bytes &&
				actual.find(L'\0') == actual.size() - 1,
			"Could not read the complete close/exit thread desktop name");
	actual.pop_back();
	Require(actual == expected, "Close/exit must run on the supervisor's exact private desktop");
	RequireIsolatedKeyDesktop();
}

std::string Narrow(vl::WString const& value) {
	auto bytes = vl::wtou8(value);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

template <class T>
std::string Canonical(T const& value) {
	std::ostringstream output;
	agi::JsonWriter::Write(value, output);
	return output.str();
}

template <class T>
json::UnknownElement Clone(T const& value) {
	std::istringstream input(Canonical(value));
	return agi::json_util::parse(input);
}

template <class... T>
json::Array JsonArray(T&&...values) {
	json::Array result;
	result.reserve(sizeof...(T));
	(result.emplace_back(std::forward<T>(values)), ...);
	return result;
}

template <class T>
void Artifact(std::string const& name, T const& value) {
	std::ofstream output(name, std::ios::binary);
	agi::JsonWriter::Write(value, output);
	output.close();
	Require(static_cast<bool>(output), "Could not publish close/exit artifact");
}

std::string Bytes(std::filesystem::path const& name) {
	std::ifstream input(name, std::ios::binary);
	Require(static_cast<bool>(input), "Could not read close/exit input artifact");
	std::ostringstream output;
	output << input.rdbuf();
	Require(!input.bad(), "Could not read complete close/exit artifact");
	return output.str();
}

std::string JsonBytes(std::string const& bytes) {
	std::istringstream input(bytes);
	return Canonical(agi::json_util::parse(input));
}

std::string Failure(std::exception_ptr const& failure) {
	try {
		std::rethrow_exception(failure);
	}
	catch (vl::Exception const& error) {
		return Narrow(error.Message());
	}
	catch (agi::Exception const& error) {
		return error.GetMessage();
	}
	catch (...) {
		return FailureText(failure);
	}
}

template <class T>
void AtomicArtifact(std::string const& path, T const& value, bool replace = false) {
	auto const temporary = path + ".tmp";
	Require(!std::filesystem::exists(temporary), "A bridge publication must not reuse an unfinished temporary file");
	Artifact(temporary, value);
	Require(MoveFileExW(Wide(temporary).Buffer(), Wide(path).Buffer(), MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0)) != FALSE,
			"Could not atomically publish this close/exit bridge identity");
}

std::string ControlTheme(GuiControl& control) {
	switch (control.GetControlThemeName()) {
		case theme::ThemeName::Window: return "Window";
#define GUI_DEFINE_THEME_NAME(TEMPLATE, CONTROL) \
	case theme::ThemeName::CONTROL: return #CONTROL;
			GUI_CONTROL_TEMPLATE_TYPES(GUI_DEFINE_THEME_NAME)
#undef GUI_DEFINE_THEME_NAME
		default: throw std::logic_error("An input target has no standard Controls theme identity");
	}
}

class RecordedInteractions final : public agi::InteractionSink {
	std::shared_ptr<agi::InteractionSink> inner;
	std::function<void(char const *, bool)> observe;

	public:
	std::optional<agi::InteractionRequest> active;
	json::Array returned;
	RecordedInteractions(std::shared_ptr<agi::InteractionSink> inner, std::function<void(char const *, bool)> observe)
		: inner(std::move(inner)), observe(std::move(observe)) {}
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		Require(!active, "A close/exit interaction must not recursively overwrite another request");
		active = request;
		auto clear = agi::make_scope_exit([this] { active.reset(); });
		observe("unsaved", true);
		auto const answer = inner->Request(request);
		observe("unsaved", false);
		json::Object record;
		record["title"] = request.title;
		record["message"] = request.message;
		record["result"] = static_cast<int64_t>(answer);
		returned.emplace_back(std::move(record));
		Artifact("close-exit-interactions.json", returned);
		return answer;
	}
};

class RecordedFiles final : public agi::FileDialogService {
	std::shared_ptr<agi::FileDialogService> inner;
	std::function<void(char const *, bool)> observe;

	public:
	std::optional<agi::SaveFileDialogRequest> active_save;
	std::optional<agi::OpenFileDialogRequest> active_open;
	agi::fs::path open_result;
	int save_requests = 0;
	int save_returns = 0;
	int open_requests = 0, open_returns = 0;
	RecordedFiles(std::shared_ptr<agi::FileDialogService> inner, std::function<void(char const *, bool)> observe)
		: inner(std::move(inner)), observe(std::move(observe)) {}
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const& request) override {
		Require(!active_open, "Open chooser request must not recursively overwrite another request");
		active_open = request;
		auto clear = agi::make_scope_exit([this] { active_open.reset(); });
		++open_requests;
		observe("open", true);
		open_result = inner->RequestOpenFile(request);
		++open_returns;
		observe("open", false);
		return open_result;
	}
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const& request) override { return inner->RequestOpenFiles(request); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const& request) override { return inner->RequestSelectDirectory(request); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const& request) override {
		Require(!active_save, "Save chooser request must not recursively overwrite another request");
		active_save = request;
		++save_requests;
		auto clear = agi::make_scope_exit([this] { active_save.reset(); });
		observe("saveas", true);
		auto result = inner->RequestSaveFile(request);
		++save_returns;
		Require(result.empty(), "This close/exit scenario only cancels the real save chooser");
		observe("saveas", false);
		return result;
	}
};

void RequireCloseCommands(WorkspaceWindow& workspace, json::Array& diagnostics, bool enabled, GuiToolstripMenu *rendered_popup = nullptr, std::uint64_t rendered_frames = 0) {
	auto& editor = workspace.Editor();
	WorkspaceLayout *layout = nullptr;
	for (GuiControl *control = workspace.MediaCommands().GetMenuButton(false); control && !layout; control = control->GetParent())
		layout = dynamic_cast<WorkspaceLayout *>(control);
	WorkspaceMenuView view{};
	if (layout) view = layout->GetMenuView();
	auto const file = view.top_level.find("File");
	auto *file_popup = file == view.top_level.end() ? nullptr : file->second->GetToolstripSubMenu();
	auto id = [](auto *pointer) { return static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(pointer)); };
	bool editor_matches = true, media_matches = true, mapping_matches = layout && file_popup, cache_matches = true;
	json::Array commands;
	for (auto const *name : {"subtitle/close", "app/exit"}) {
		auto const state = editor.QueryCommand(name);
		auto const media = workspace.MediaCommands().QueryCommand(name);
		auto *item = workspace.MediaCommands().GetMenuItem(name);
		auto const mapped = view.editor_items.find(name);
		auto *mapped_item = mapped == view.editor_items.end() ? nullptr : mapped->second;
		auto *host = item ? item->GetRelatedControlHost() : nullptr;
		json::Object command;
		command["name"] = name;
		command["expected_enabled"] = enabled;
		command["editor_exists"] = state.exists;
		command["editor_enabled"] = state.enabled;
		command["media_exists"] = media.exists;
		command["media_enabled"] = media.enabled;
		command["item_exists"] = item != nullptr;
		command["cached_enabled"] = item ? json::UnknownElement(item->GetEnabled()) : json::UnknownElement{};
		command["item_id"] = id(item);
		command["mapped_item_id"] = id(mapped_item);
		command["host_id"] = id(host);
		command["host_native_id"] = id(host ? host->GetNativeWindow() : nullptr);
		command["file_popup_id"] = id(file_popup);
		command["popup_opening"] = file_popup ? json::UnknownElement(file_popup->GetOpening()) : json::UnknownElement{};
		commands.emplace_back(std::move(command));
		editor_matches = editor_matches && state.exists && state.enabled == enabled;
		media_matches = media_matches && media.exists && media.enabled == enabled;
		mapping_matches = mapping_matches && item && item == mapped_item && host == file_popup;
		cache_matches = cache_matches && item && item->GetEnabled() == enabled;
	}
	json::Object diagnostic;
	diagnostic["commands"] = std::move(commands);
	diagnostic["rendered_popup_id"] = id(rendered_popup);
	diagnostic["rendered_frames"] = static_cast<int64_t>(rendered_frames);
	diagnostic["cached_state_authoritative"] = rendered_popup != nullptr;
	diagnostics.emplace_back(std::move(diagnostic));
	Artifact("close-exit-command-states.json", diagnostics);
	Require(editor_matches, "Close and Exit must exist and mirror the actual owner interaction guard");
	Require(media_matches, "Close and Exit media routing must mirror the live editor close guard");
	Require(mapping_matches, "Close and Exit must map to their actual XML controls and the same File popup host");
	if (rendered_popup) {
		Require(rendered_popup == file_popup && rendered_popup->GetOpening() && rendered_popup->GetNativeWindow()->IsVisible() && rendered_frames > 0,
				"Cached File command state requires the actual rendered open native popup");
		Require(cache_matches, "Close and Exit must have real XML File menu controls with matching enabled state");
	}
}

struct Answer {
	std::string kind;
	int button;
};

struct CloseHandleDeleter {
	void operator()(void *handle) const noexcept {
		if (!CloseHandle(handle)) std::terminate();
	}
};
using NativeHandle = std::unique_ptr<void, CloseHandleDeleter>;
struct ExistingThread {
	DWORD id;
	NativeHandle handle;
};

class Fixture final : public INativeControllerListener {
	AppRuntime runtime;
	std::string error;
	MainQueue queue{[this](std::exception_ptr const& failure) { RecordFailure(failure); }};
	SubtitleDocument document;
	SubtitleLoader loader;
	GuiWindow owner{theme::ThemeName::Window};
	agi::ui::UiActivationScope activation;
	std::unique_ptr<WorkspaceWindow> workspace;
	EditorWindow *editor = nullptr;
	PreferencesDialog *preferences = nullptr;
	std::shared_ptr<RecordedInteractions> interactions;
	std::shared_ptr<RecordedFiles> files;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::string phase;
	std::string case_id;
	std::string saved_error;
	std::string baseline_bytes;
	std::string baseline_config;
	std::string baseline_hotkeys;
	std::string invariant;
	std::string media_invariant;
	json::Array snapshots, events, dialogs, teardown, preferences_geometry, menu_geometry, command_diagnostics, load_diagnostics, diagnostic_errors;
	std::string last_load_diagnostic;
	std::uint64_t progress_changes = 0;
	json::Array progress_observations;
	json::UnknownElement last_progress_windows{json::Array{}};
	std::string progress_signature;
	std::deque<Answer> answers;
	std::chrono::steady_clock::time_point deadline;
	HWND owner_hwnd = nullptr;
	DWORD ui_thread = GetCurrentThreadId();
	std::int64_t input_sequence = 0, native_sequence = 0;
	std::uint64_t deadline_tick_ms = 0, owner_rendered = 0;
	std::string input_action;

	struct BodyInputSubscription {
		GuiGraphicsComposition *composition = nullptr;
		GuiGraphicsEventReceiver *receiver = nullptr;
		vl::Ptr<IGuiGraphicsEventHandler> down, up, got_focus, lost_focus, character, key;
	};
	static constexpr std::int64_t body_input_event_limit = 128;
	std::int64_t body_input_sequence = 0, body_input_event_count = 0, body_input_retained_count = 0;
	bool body_input_observing = false, body_input_failed = false;

	json::Object active_native;
	json::Array native_requests, open_dialogs;
	std::size_t native_business_requests = 0;
	bool native_active = false;
	int step = 0;
	int closing = 0, ready = 0, closed = 0;
	int preferences_closed = 0, preferences_queued_closed = 0;
	GuiWindow *preferences_window = nullptr;
	INativeWindow *preferences_native = nullptr;
	std::uint64_t preferences_rendered = 0, preferences_render_boundary = 0;
	GuiToolstripButton *file_exit_item = nullptr;
	GuiToolstripMenu *file_menu = nullptr;
	INativeWindow *file_menu_native = nullptr;
	std::uint64_t file_menu_rendered = 0;
	bool running = false, action = false, capturing = false;
	bool expected_save_error = false;
	bool final_close = false;
	bool loader_gate = false;
	std::mutex held_mutex;
	std::vector<agi::dispatch::Thunk> held;
	std::vector<ExistingThread> existing_threads;
	json::Array thread_observations;
	NativeHandle publisher_handle;
	DWORD publisher_thread = 0;
	std::int64_t publisher_created = 0;
	int publisher_posts = 0;
	bool reader_terminated_before_close_prompt = false;
	bool released_completion_rejected = false;
	AppRuntimeMainQueueHooks base_hooks;
	std::uint64_t publication_started = 0, publication_returned = 0;
	int publication_depth = 0;
	DWORD original_attributes = INVALID_FILE_ATTRIBUTES;
	bool attributes_changed = false;

	void Event(char const *name) {
		json::Object event;
		event["event"] = name;
		event["pid"] = static_cast<int64_t>(GetCurrentProcessId());
		event["step"] = int64_t{step};
		event["window_closing_count"] = int64_t{closing};
		event["window_ready_count"] = int64_t{ready};
		event["window_closed_count"] = int64_t{closed};
		events.emplace_back(std::move(event));
		Artifact("close-exit-events.json", events);
		ObserveProgress(name, true);
	}

	void RecordFailure(std::exception_ptr const& failure) {
		if (error.empty()) {
			error = Failure(failure);
			std::ofstream("close-exit-first-error.txt", std::ios::binary) << error;
		}
	}

	TimingRange InitialTiming() const {
		if (phase == "saveas-cancel") return {0, 5000};
		if (phase == "clean-restart") return {1230, 5680};
		return {1000, 4000};
	}

	static json::Object TimingQuery(std::optional<TimingRange> const& timing) {
		json::Object query;
		query["available"] = timing.has_value();
		query["range"] = timing ? json::UnknownElement(JsonArray(timing->first, timing->second)) : json::UnknownElement{};
		return query;
	}

	void PublicationReceipt(char const *boundary) const {
		json::Object receipt;
		receipt["boundary"] = boundary;
		receipt["pid"] = static_cast<int64_t>(GetCurrentProcessId());
		receipt["ui_thread_id"] = static_cast<int64_t>(ui_thread);
		receipt["execution_depth"] = int64_t{publication_depth};
		receipt["started_count"] = static_cast<int64_t>(publication_started);
		receipt["returned_count"] = static_cast<int64_t>(publication_returned);
		Artifact("diagnostics/close-exit-ui-publication.json", receipt);
	}

	static void ProgressControls(GuiControl& root, GuiWindow& host, json::Array& controls) {
		auto *scroll = dynamic_cast<GuiScroll *>(&root);
		auto const *kind = dynamic_cast<GuiLabel *>(&root) ? "label" : dynamic_cast<GuiMultilineTextBox *>(&root) ? "log"
																   : dynamic_cast<GuiButton *>(&root)             ? "button"
																   : scroll                                       ? "scroll"
																												  : nullptr;
		if (kind) {
			Require(root.GetRelatedControlHost() == &host, "Observed progress control changed its exact real window host");
			json::Object control;
			control["kind"] = kind;
			control["control_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(&root));
			control["host_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(root.GetRelatedControlHost()));
			control["text"] = Narrow(root.GetText());
			control["visible"] = root.GetVisible();
			control["eventually_visible"] = root.GetBoundsComposition()->GetEventuallyVisible();
			control["enabled"] = root.GetEnabled();
			if (scroll) {
				control["position"] = static_cast<int64_t>(scroll->GetPosition());
				control["total_size"] = static_cast<int64_t>(scroll->GetTotalSize());
			}
			controls.emplace_back(std::move(control));
		}
		for (vl::vint i = 0; i < root.GetChildrenCount(); ++i) ProgressControls(*root.GetChild(i), host, controls);
	}

	void ObserveProgress(char const *boundary, bool force = false) {
		Require(GetCurrentThreadId() == ui_thread, "Real progress diagnostics require this fixture UI thread");
		json::Object observation;
		observation["pid"] = static_cast<int64_t>(GetCurrentProcessId());
		observation["ui_thread_id"] = static_cast<int64_t>(ui_thread);
		observation["owner_window_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(&owner));
		observation["owner_native_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(owner.GetNativeWindow()));
		observation["owner_hwnd"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(owner_hwnd));
		observation["worker_done_available"] = false;
		observation["worker_done"] = json::UnknownElement{};
		observation["worker_done_unavailable_reason"] = "The actual public ProgressWindow controls do not expose worker completion";
		json::Array progress_windows;
		for (auto *candidate : GetApplication()->GetWindows()) {
			auto *window = dynamic_cast<generated::ProgressWindow *>(candidate);
			if (!window) continue;
			auto *native = window->GetNativeWindow();
			if (!native || native->GetParent() != owner.GetNativeWindow()) continue;
			auto const hwnd = windows::GetWindowsForm(native)->GetWindowHandle();
			Require(IsWindow(hwnd) && GetWindow(hwnd, GW_OWNER) == owner_hwnd, "Observed progress does not belong to this exact live workspace HWND");
			DWORD pid = 0;
			Require(GetWindowThreadProcessId(hwnd, &pid) == ui_thread && pid == GetCurrentProcessId(), "Observed progress escaped this fixture UI thread or process");
			json::Object state;
			state["window_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(window));
			state["native_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(native));
			state["hwnd"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(hwnd));
			state["native_parent_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(native->GetParent()));
			state["native_owner_hwnd"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(GetWindow(hwnd, GW_OWNER)));
			state["caption"] = Narrow(window->GetText());
			state["opening"] = window->GetOpening();
			state["visible"] = native->IsVisible();
			state["enabled"] = window->GetEnabled();
			state["native_enabled"] = native->IsEnabled();
			json::Array controls;
			ProgressControls(*window, *window, controls);
			state["controls"] = std::move(controls);
			progress_windows.emplace_back(std::move(state));
		}
		if (!progress_windows.empty()) last_progress_windows = Clone(progress_windows);
		observation["windows"] = std::move(progress_windows);
		auto signature = Canonical(observation);
		if (!force && signature == progress_signature) return;
		progress_signature = std::move(signature);
		observation["boundary"] = boundary;
		observation["step"] = int64_t{step};
		observation["publication_depth"] = int64_t{publication_depth};
		observation["publication_started_count"] = static_cast<int64_t>(publication_started);
		observation["publication_returned_count"] = static_cast<int64_t>(publication_returned);
		++progress_changes;
		if (progress_observations.size() == 64) progress_observations.erase(progress_observations.begin());
		progress_observations.emplace_back(std::move(observation));
		json::Object diagnostic;
		diagnostic["total_observations"] = static_cast<int64_t>(progress_changes);
		diagnostic["retained_observations"] = static_cast<int64_t>(progress_observations.size());
		diagnostic["overflow_observations"] = static_cast<int64_t>(progress_changes - progress_observations.size());
		diagnostic["history_complete"] = progress_changes == progress_observations.size();
		diagnostic["observations"] = Clone(progress_observations);
		diagnostic["last_window_states"] = Clone(last_progress_windows);
		Artifact("diagnostics/close-exit-progress.json", diagnostic);
	}

	agi::dispatch::Thunk TrackMainPublication(agi::dispatch::Thunk thunk) {
		return [this, thunk = std::move(thunk)]() mutable {
			Require(GetCurrentThreadId() == ui_thread, "A real main-queue publication executed outside this fixture UI thread");
			++publication_depth;
			++publication_started;
			{
				auto returned = agi::make_scope_exit([this] { --publication_depth; ++publication_returned; });
				if (step == 1) PublicationReceipt("entered");
				ObserveProgress("publication-entered");
				thunk();
			}
			ObserveProgress("publication-returned");
			if (step == 1) PublicationReceipt("returned");
		};
	}

	bool LoadedProjectionReady() {
		auto const timing = editor->GetTimingRange();
		auto const committed = document.TimingRange(document.ActiveRow());
		auto const expected = InitialTiming();
		auto const expected_body = phase == "saveas-cancel" ? "" : phase == "clean-restart" ? edited_body
																							: initial_body;
		auto const expected_start = phase == "saveas-cancel" ? "0:00:00.00" : phase == "clean-restart" ? "0:00:01.23"
																									   : "0:00:01.00";
		auto const expected_end = phase == "saveas-cancel" ? "0:00:05.00" : phase == "clean-restart" ? "0:00:05.68"
																									 : "0:00:04.00";
		auto const expected_duration = phase == "saveas-cancel" ? "0:00:05.00" : phase == "clean-restart" ? "0:00:04.45"
																										  : "0:00:03.00";
		auto const body = document.ActiveText();
		auto const body_view = SubtitleDocument::NormalizeBodyText(Narrow(editor->GetTextEditor()->GetText()));
		auto const start = Narrow(editor->GetStartEditor()->GetText());
		auto const end = Narrow(editor->GetEndEditor()->GetText());
		auto const duration = Narrow(editor->GetDurationEditor()->GetText());
		auto const automation_busy = !workspace->IsAutomationInitialized() || workspace->GetAutomationSession()->Busy();
		auto const projected = publication_depth == 0 && !loader.IsLoading() && !automation_busy && !editor->CommandsBlocked() &&
							   document.HasDocument() && document.ActiveLine() && document.ActiveRow() == 0 && document.AnchorRow() == 0 &&
							   document.RowCount() == (phase == "saveas-cancel" ? 1 : 3) && document.SelectedRows() == std::vector<int>{0} &&
							   agi::fs::PathToString(document.Path()) == (phase == "saveas-cancel" ? "" : "baseline.ass") &&
							   !document.IsModified() && !editor->HasDraft() && body == expected_body && body_view == expected_body &&
							   timing == expected && committed == expected && editor->GetTimeDisplayMode() == SubtitleTimeDisplayMode::Ass &&
							   start == expected_start && end == expected_end && duration == expected_duration;
		json::Object observation;
		observation["ready"] = projected;
		observation["loader_loading"] = loader.IsLoading();
		observation["automation_busy"] = automation_busy;
		observation["commands_blocked"] = editor->CommandsBlocked();
		observation["has_document"] = document.HasDocument();
		observation["has_active_line"] = document.ActiveLine() != nullptr;
		observation["path"] = agi::fs::PathToString(document.Path());
		observation["rows"] = int64_t{document.RowCount()};
		observation["active"] = int64_t{document.ActiveRow()};
		observation["anchor"] = int64_t{document.AnchorRow()};
		observation["body"] = body;
		observation["body_view"] = body_view;
		observation["start_view"] = start;
		observation["end_view"] = end;
		observation["duration_view"] = duration;
		observation["time_display_mode"] = static_cast<int64_t>(editor->GetTimeDisplayMode());
		observation["dirty"] = document.IsModified();
		observation["draft"] = editor->HasDraft();
		observation["timing_query"] = TimingQuery(timing);
		observation["committed_query"] = TimingQuery(committed);
		observation["publication_depth"] = int64_t{publication_depth};
		observation["publication_started_count"] = static_cast<int64_t>(publication_started);
		observation["publication_returned_count"] = static_cast<int64_t>(publication_returned);
		auto signature = Canonical(observation);
		if (signature != last_load_diagnostic) {
			last_load_diagnostic = std::move(signature);
			load_diagnostics.emplace_back(std::move(observation));
			Artifact("close-exit-load-publication.json", load_diagnostics);
		}
		return projected;
	}

	json::Object OwnerState() {
		json::Object state;
		state["native_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(owner.GetNativeWindow()));
		state["source_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(document.ReadOnlyFile()));
		state["body_control_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(editor->GetTextEditor()));
		state["path"] = agi::fs::PathToString(document.Path());
		state["body"] = document.ActiveText();
		state["body_view"] = SubtitleDocument::NormalizeBodyText(Narrow(editor->GetTextEditor()->GetText()));
		state["revision"] = static_cast<int64_t>(document.Revision());
		state["committed_revision"] = static_cast<int64_t>(document.CommittedRevision());
		state["rows"] = int64_t{document.RowCount()};
		state["active"] = int64_t{document.ActiveRow()};
		state["anchor"] = int64_t{document.AnchorRow()};
		state["line_id"] = int64_t{document.ActiveLine()->Id};
		json::Array selected;
		for (auto row : document.SelectedRows()) selected.emplace_back(int64_t{row});
		state["selected"] = std::move(selected);
		state["dirty"] = document.IsModified();
		state["can_undo"] = document.CanUndo();
		state["can_redo"] = document.CanRedo();
		state["local_can_undo"] = editor->GetTextEditor()->CanUndo();
		state["local_can_redo"] = editor->GetTextEditor()->CanRedo();
		state["draft"] = editor->HasDraft();
		auto const committed = document.TimingRange(document.ActiveRow());
		Require(committed.has_value(), "The active close/exit row must retain its committed timing authority");
		state["committed_start_ms"] = int64_t{committed->first};
		state["committed_end_ms"] = int64_t{committed->second};
		state["start_view"] = Narrow(editor->GetStartEditor()->GetText());
		state["end_view"] = Narrow(editor->GetEndEditor()->GetText());
		state["duration_view"] = Narrow(editor->GetDurationEditor()->GetText());
		json::Array caret;
		for (auto position : {editor->GetTextEditor()->GetCaretBegin(), editor->GetTextEditor()->GetCaretEnd()}) {
			caret.emplace_back(static_cast<int64_t>(position.row));
			caret.emplace_back(static_cast<int64_t>(position.column));
		}
		state["caret"] = std::move(caret);
		return state;
	}

	json::Object Palette() const {
		std::array<std::pair<char const *, agi::Color>, 5> const expected{{
			{"Colour/Subtitle/Syntax/Normal", {17, 34, 51}},
			{"Colour/Subtitle/Background", {23, 29, 37}},
			{"Colour/Subtitle/Syntax/Drawing X", {12, 34, 56}},
			{"Colour/Subtitle/Syntax/Background/Error", {90, 80, 70}},
			{"Colour/Subtitle/Syntax/Karaoke Variable", {65, 43, 21}},
		}};
		json::Object palette;
		for (auto const& [name, expected_color] : expected) {
			auto color = OPT_GET(name)->GetColor();
			Require(color == expected_color, "Close/exit changed an independently seeded custom RGB sentinel");
			json::Array components;
			for (auto component : {color.r, color.g, color.b, color.a}) components.emplace_back(static_cast<int64_t>(component));
			palette[name] = std::move(components);
		}
		auto *body_template = dynamic_cast<templates::GuiDocumentViewerTemplate *>(editor->GetTextEditor()->GetControlTemplateObject());
		Require(body_template, "The close/exit editor must use its real document viewer template");
		auto background = body_template->GetOwnedElement().Cast<elements::GuiSolidBackgroundElement>();
		Require(background && background->GetColor() == Color(23, 29, 37) && body_template->GetCaretColor() == Color(17, 34, 51),
				"Close/exit custom RGB must reach the actual body background and caret");
		return palette;
	}

	void CheckInvariant() {
		Require(Canonical(OwnerState()) == invariant, "A cancelled or blocked close changed the exact document, body, timing, selection or history owner");
		auto const timing = editor->GetTimingRange();
		if (loader.IsLoading())
			Require(!timing, "An in-flight subtitle load must explicitly make the live timing query unavailable");
		else
			Require(timing == (phase == "clean-restart" ? InitialTiming() : TimingRange{1234, 5678}), "A cancelled or blocked close changed the exact available live timing range");
		Require(Bytes("profile/user/config.json") == baseline_config && Bytes("profile/user/hotkey.json") == baseline_hotkeys,
				"An uncommitted close/exit interaction changed persisted configuration bytes");
		(void)Palette();
		if (!media_invariant.empty())
			Require(Canonical(MediaOwner()) == media_invariant, "Cancelled or blocked close changed generated media sources, loaded state or the actual playing owner");
	}

	json::Object MediaOwner() const {
		auto const& audio = workspace->Audio().Snapshot();
		auto const& video = workspace->Video().Snapshot();
		auto const& transport = workspace->Playback().Snapshot();
		json::Object media;
		media["audio_loaded"] = audio.loaded;
		media["video_loaded"] = video.loaded;
		media["audio_opening"] = audio.opening;
		media["video_opening"] = video.opening;
		media["audio_path"] = agi::fs::PathToString(audio.path);
		media["video_path"] = agi::fs::PathToString(video.path);
		media["audio_source_generation"] = static_cast<int64_t>(audio.source_generation);
		media["video_source_generation"] = static_cast<int64_t>(video.source_generation);
		media["audio_playing"] = audio.playing;
		media["audio_playback_id"] = static_cast<int64_t>(audio.playback_id);
		media["transport_phase"] = static_cast<int64_t>(transport.phase);
		media["transport_audio_clock"] = transport.audio_clock;
		return media;
	}

	json::Object MediaState() const {
		auto media = MediaOwner();
		auto const& video = workspace->Video().Snapshot();
		auto const& transport = workspace->Playback().Snapshot();
		auto const surface = workspace->Video().DebugSurfaceSnapshot();
		media["video_current_frame_drawn"] = workspace->Video().IsCurrentFrameDrawn();
		media["video_displayed_frame"] = int64_t{video.displayed_frame};
		media["video_requested_frame"] = int64_t{video.requested_frame};
		media["video_frame_pending"] = video.frame_pending;
		media["video_playback_request_pending"] = video.playback_request_pending;
		media["video_drawn_frame"] = int64_t{surface.drawn_frame_number};
		media["video_surface_frame"] = int64_t{surface.frame_number};
		media["video_upload_revision"] = static_cast<int64_t>(surface.upload_revision);
		media["video_drawn_revision"] = static_cast<int64_t>(surface.drawn_revision);
		media["video_present_count"] = static_cast<int64_t>(surface.present_count);
		media["transport_target_frame"] = int64_t{transport.target_frame};
		return media;
	}

	void Snapshot(char const *stage) {
		Require(!capturing, "Close/exit capture must not re-enter another capture");
		capturing = true;
		auto leave = agi::make_scope_exit([this] { capturing = false; });
		json::Object snapshot;
		snapshot["stage"] = stage;
		snapshot["owner"] = OwnerState();
		auto const timing = editor->GetTimingRange();
		bool const expected_loading = phase == "loader-cancel" && (std::string_view(stage) == "loader-completion-held" || std::string_view(stage) == "close-cancel");
		Require(loader.IsLoading() == expected_loading, "A close/exit stage crossed its explicit loader availability boundary");
		if (expected_loading)
			Require(!timing, "A held loader completion must expose an unavailable live timing query, not a retained fallback");
		else
			Require(timing == (std::string_view(stage) == "loaded" || phase == "clean-restart" ? InitialTiming() : TimingRange{1234, 5678}),
					"A close/exit stage lost its exact available live timing authority");
		snapshot["timing_query"] = TimingQuery(timing);
		snapshot["palette"] = Palette();
		snapshot["owner_enabled"] = owner.GetEnabled();
		snapshot["native_enabled"] = owner.GetNativeWindow()->IsEnabled();
		snapshot["owner_opening"] = owner.GetOpening();
		snapshot["modal_blocked"] = owner.GetBlockedByModalWindow();
		snapshot["owner_hwnd"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(owner_hwnd));
		snapshot["loader_loading"] = loader.IsLoading();
		snapshot["window_closing_count"] = int64_t{closing};
		snapshot["window_ready_count"] = int64_t{ready};
		snapshot["window_closed_count"] = int64_t{closed};
		std::string const prefix = std::string("close-exit-") + stage;
		std::string const config_file = prefix + "-config.json";
		std::string const hotkey_file = prefix + "-hotkey.json";
		std::ofstream(config_file, std::ios::binary) << Bytes("profile/user/config.json");
		std::ofstream(hotkey_file, std::ios::binary) << Bytes("profile/user/hotkey.json");
		snapshot["config_file"] = config_file;
		snapshot["hotkey_file"] = hotkey_file;
		if (std::filesystem::exists("profile/user/mru.json")) {
			auto const mru_file = prefix + "-mru.json";
			std::ofstream(mru_file, std::ios::binary) << Bytes("profile/user/mru.json");
			snapshot["mru_file"] = mru_file;
		}
		auto const image = prefix + "-owner.bmp";
		CaptureWindow(owner, image, RequireCloseExitDesktop);
		if (!media_invariant.empty()) snapshot["media"] = MediaState();
		snapshot["owner_image"] = image;
		if (preferences && preferences->IsOpen()) {
			auto const preferences_image = prefix + "-preferences.bmp";
			CaptureWindow(*preferences->GetWindow(), preferences_image, RequireCloseExitDesktop);
			snapshot["preferences_image"] = preferences_image;
		}
		if (file_menu && file_menu->GetOpening()) {
			auto const menu_image = prefix + "-menu.bmp";
			CaptureWindow(*file_menu, menu_image, RequireCloseExitDesktop);
			snapshot["menu_image"] = menu_image;
		}
		snapshots.emplace_back(std::move(snapshot));
		Artifact("close-exit-snapshots.json", snapshots);
		Require(std::chrono::steady_clock::now() < deadline, "Close/exit capture exceeded the non-resetting scenario deadline");
	}

	static std::int64_t Integer(json::Object const& value, char const *name) {
		return static_cast<json::Integer const&>(value.at(name));
	}

	static std::string const& String(json::Object const& value, char const *name) {
		return static_cast<json::String const&>(value.at(name));
	}

	static bool Boolean(json::Object const& value, char const *name) {
		return static_cast<json::Boolean const&>(value.at(name));
	}

	std::string BridgePath(char const *kind) const {
		std::ostringstream path;
		path << "diagnostics/" << kind << '-' << std::setw(6) << std::setfill('0') << input_sequence << ".json";
		return path.str();
	}

	static std::string NativeStatePath(std::int64_t sequence, char const *transition) {
		std::ostringstream path;
		path << "diagnostics/native-state-" << std::setw(6) << std::setfill('0') << sequence << '-' << transition << ".json";
		return path.str();
	}

	void PublishNativeState(char const *transition) const {
		auto snapshot = Clone(active_native);
		auto& state = static_cast<json::Object&>(snapshot);
		state["schema"] = int64_t{1};
		state["phase"] = phase;
		state["transition"] = transition;
		state["completed"] = std::string_view(transition) == "completed";
		AtomicArtifact(NativeStatePath(native_sequence, transition), snapshot);
	}

	void ObserveNative(char const *kind, bool entering) {
		Require(GetCurrentThreadId() == ui_thread, "A real native API request must retain this fixture UI thread");
		Require(action && input_sequence > 0, "A native request requires this exact active external input");
		if (!entering) {
			Require(native_active && String(active_native, "kind") == kind, "A native API returned outside its recorded request identity");
			if (std::string_view(kind) == "open")
				Require(files->open_returns == 1 && std::filesystem::absolute(files->open_result).lexically_normal() == std::filesystem::absolute("replacement.ass").lexically_normal(),
						"The actual Open API did not return this fixture's replacement subtitle");
			active_native["active"] = false;
			active_native["returned"] = std::string_view(kind) != "save-error";
			active_native["completed"] = true;
			native_requests.at(static_cast<std::size_t>(native_sequence - 1)) = Clone(active_native);
			PublishNativeState("completed");
			AtomicArtifact("diagnostics/native-request-history.json", native_requests, true);
			native_active = false;
			return;
		}
		Require(!native_active, "A native request must not overwrite a still-active request");
		json::Object request;
		request["kind"] = kind;
		request["input_sequence"] = input_sequence;
		request["native_sequence"] = ++native_sequence;
		request["pid"] = static_cast<int64_t>(GetCurrentProcessId());
		request["ui_thread_id"] = static_cast<int64_t>(ui_thread);
		request["owner_hwnd"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(owner_hwnd));
		request["active"] = true;
		request["returned"] = false;
		request["loader_loading"] = loader.IsLoading();
		if (std::string_view(kind) == "open") {
			Require(phase == "loader-cancel" && input_action == "open-subtitle" && files->active_open && files->open_requests == 1,
					"Only the loader scenario may issue one actual replacement Open chooser");
			request["title"] = files->active_open->title;
			request["text"] = "";
			request["wildcard"] = files->active_open->wildcard;
			request["relative_path"] = "replacement.ass";
			request["required_button_ids"] = JsonArray(int64_t{IDOK}, int64_t{IDCANCEL});
		}
		else {
			Require(native_business_requests < answers.size() && answers.at(native_business_requests).kind == kind,
					"The actual native API does not match this input's predeclared transaction");
			auto const& expected = answers.at(native_business_requests++);
			if (std::string_view(kind) == "unsaved") {
				Require(interactions->active && interactions->active->title == unsaved_title && interactions->active->message == unsaved_message &&
							interactions->active->buttons == agi::InteractionButtons::YesNoCancel,
						"The real close request changed its complete unsaved-body-and-timing question");
				request["title"] = interactions->active->title;
				request["text"] = interactions->active->message;
				request["required_button_ids"] = JsonArray(int64_t{IDYES}, int64_t{IDNO}, int64_t{IDCANCEL});
			}
			else if (std::string_view(kind) == "saveas") {
				Require(files->active_save && files->active_save->title == "Save ASS subtitles", "Unnamed close must enter its real Save ASS subtitles API");
				request["title"] = files->active_save->title;
				request["text"] = "";
				request["required_button_ids"] = JsonArray(int64_t{IDOK}, int64_t{IDCANCEL});
			}
			else {
				Require(std::string_view(kind) == "save-error" && expected_save_error && !saved_error.empty(), "Unexpected native error notification");
				request["title"] = "Close/exit save";
				request["text"] = saved_error;
				request["required_button_ids"] = JsonArray(int64_t{IDOK});
				request["completion_boundary"] = "notification-proof-and-ui-fence";
			}
			if (phase == "loader-cancel" && publisher_handle) {
				auto const terminated = WaitForSingleObject(publisher_handle.get(), 0) == WAIT_OBJECT_0;
				request["loader_publisher_thread_id"] = static_cast<int64_t>(publisher_thread);
				request["loader_publisher_terminated"] = terminated;
				if (step == 3 && expected.button == IDCANCEL) {
					Require(terminated && loader.IsLoading(), "The close prompt must follow real reader retirement while its queued completion is still held");
					reader_terminated_before_close_prompt = true;
					Event("ClosePromptAfterReaderJoin");
				}
			}
		}
		native_requests.emplace_back(Clone(request));
		active_native = std::move(request);
		native_active = true;
		PublishNativeState("enter");
		AtomicArtifact("diagnostics/native-request-history.json", native_requests, true);
	}

	void ImportResponse(json::Object const& response) {
		Require(Integer(response, "schema") == 1 && Integer(response, "sequence") == input_sequence && String(response, "phase") == phase &&
					Integer(response, "pid") == GetCurrentProcessId(),
				"External input response has a stale or foreign identity");
		auto const& status = String(response, "status");
		Require(status == "submitted" || status == "failed", "External input returned an unknown status");
		if (status == "failed") {
			Require(!String(response, "detail").empty(), "A failed external input must preserve its actual first error");
			throw std::runtime_error(String(response, "detail"));
		}
		Require(Boolean(response, "controls_fence") || final_close, "Queued input is not this operation's actual UI-queue completion fence");
		auto const& observed = static_cast<json::Array const&>(response.at("native_dialogs"));
		Require(observed.size() == answers.size() && native_business_requests == answers.size(), "External native proof does not cover the actual complete transaction");
		for (std::size_t index = 0; index < observed.size(); ++index) {
			auto const& proof = static_cast<json::Object const&>(observed.at(index));
			auto const native_id = Integer(proof, "active_native_sequence");
			Require(native_id > 0 && native_id <= native_sequence && Integer(proof, "active_input_sequence") == input_sequence,
					"Native proof escaped this actual API/input sequence");
			auto const& request = static_cast<json::Object const&>(native_requests.at(static_cast<std::size_t>(native_id - 1)));
			auto const& expected = answers.at(index);
			Require(Integer(request, "input_sequence") == input_sequence && String(request, "kind") == expected.kind &&
						String(proof, "kind") == expected.kind && Integer(proof, "button_id") == expected.button &&
						String(proof, "title") == String(request, "title") && String(proof, "text") == String(request, "text") &&
						Canonical(proof.at("required_button_ids")) == Canonical(request.at("required_button_ids")),
					"Native proof does not match the actual request, exact content, buttons and selected answer");
			Require(Integer(proof, "dialog_id") > 0 && Integer(proof, "pid") == GetCurrentProcessId() && Integer(proof, "owner_hwnd") == static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(owner_hwnd)) &&
						Integer(proof, "ui_thread_id") == ui_thread && Integer(proof, "dialog_thread_id") > 0 &&
						(expected.kind == "saveas" || Integer(proof, "dialog_thread_id") == ui_thread),
					"Native proof escaped the exact process, editor owner or message-dialog thread");
			Require(Boolean(request, "returned") || expected.kind == "save-error", "Native proof preceded the actual API return");
			auto imported = Clone(proof);
			auto& record = static_cast<json::Object&>(imported);
			record["loader_loading"] = Boolean(request, "loader_loading");
			if (request.contains("loader_publisher_terminated")) {
				record["loader_publisher_thread_id"] = Integer(request, "loader_publisher_thread_id");
				record["loader_publisher_terminated"] = Boolean(request, "loader_publisher_terminated");
			}
			dialogs.emplace_back(std::move(imported));
		}
		auto const& opened = static_cast<json::Array const&>(response.at("open_dialogs"));
		Require(opened.size() == (input_action == "open-subtitle" ? 1u : 0u), "Only the replacement input may contain one actual Open chooser proof");
		for (auto const& value : opened) {
			auto const& proof = static_cast<json::Object const&>(value);
			auto const native_id = Integer(proof, "active_native_sequence");
			Require(native_id > 0 && native_id <= native_sequence && Integer(proof, "active_input_sequence") == input_sequence,
					"Open chooser proof escaped its actual request sequence");
			auto const& request = static_cast<json::Object const&>(native_requests.at(static_cast<std::size_t>(native_id - 1)));
			Require(String(request, "kind") == "open" && Boolean(request, "returned") && files->open_requests == 1 && files->open_returns == 1 &&
						Integer(proof, "pid") == GetCurrentProcessId() && Integer(proof, "owner_hwnd") == static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(owner_hwnd)) &&
						String(proof, "title") == String(request, "title"),
					"Actual replacement Open request and external proof disagree");
			open_dialogs.emplace_back(Clone(value));
		}
		if (native_active) {
			Require(String(active_native, "kind") == "save-error", "An external response preceded its real native API return");
			ObserveNative("save-error", false);
		}
		answers.clear();
		if (!dialogs.empty()) Artifact("close-exit-native-dialogs.json", dialogs);
		AtomicArtifact("diagnostics/open-dialogs.json", open_dialogs, true);
	}

	void Prepare(std::function<void()> const& operation) {
		Require(!action, "Internal fixture preparation must not overlap external input");
		action = true;
		auto reset = agi::make_scope_exit([this] { action = false; });
		operation();
		Require(error.empty(), error.c_str());
	}

	static json::Object BodyCompositionPath(GuiGraphicsComposition *composition) {
		json::Object path;
		path["composition_id"] = composition ? json::UnknownElement(static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(composition))) : json::UnknownElement{};
		json::Array ancestors;
		while (composition && ancestors.size() < 128) {
			json::Object node;
			node["composition_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(composition));
			node["parent_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(composition->GetParent()));
			node["has_receiver"] = composition->HasEventReceiver();
			node["visible"] = composition->GetVisible();
			node["transparent_to_mouse"] = composition->GetTransparentToMouse();
			auto const cached = composition->GetCachedBounds();
			auto const global = composition->GetGlobalBounds();
			node["parent_bounds"] = JsonArray(static_cast<int64_t>(cached.x1), static_cast<int64_t>(cached.y1), static_cast<int64_t>(cached.x2), static_cast<int64_t>(cached.y2));
			node["global_bounds"] = JsonArray(static_cast<int64_t>(global.x1), static_cast<int64_t>(global.y1), static_cast<int64_t>(global.x2), static_cast<int64_t>(global.y2));
			auto *control = composition->GetRelatedControl();
			node["associated_control_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(composition->GetAssociatedControl()));
			node["related_control_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(control));
			node["control_theme"] = control ? json::UnknownElement(static_cast<int64_t>(control->GetControlThemeName())) : json::UnknownElement{};
			node["control_host_id"] = control ? json::UnknownElement(static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(control->GetRelatedControlHost()))) : json::UnknownElement{};
			ancestors.emplace_back(std::move(node));
			composition = composition->GetParent();
		}
		path["leaf_to_root"] = std::move(ancestors);
		path["complete"] = composition == nullptr;
		path["ancestor_limit"] = int64_t{128};
		return path;
	}

	json::Object BodyInputState() {
		Require(GetCurrentThreadId() == ui_thread, "Body input observations require the original owner UI thread");
		auto *body = editor->GetTextEditor();
		auto *native = owner.GetNativeWindow();
		Require(body->GetRelatedControlHost() == &owner && native && windows::GetWindowsForm(native)->GetWindowHandle() == owner_hwnd,
				"Body input observations must retain the original body and native owner");
		json::Object state;
		state["pid"] = static_cast<int64_t>(GetCurrentProcessId());
		state["ui_thread_id"] = static_cast<int64_t>(GetCurrentThreadId());
		state["owner_hwnd"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(owner_hwnd));
		state["owner_native_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(native));
		state["native_enabled"] = native->IsEnabled();
		state["native_activated"] = native->IsActivated();
		state["body_control_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(body));
		state["body_enabled"] = body->GetEnabled();
		state["body_visually_enabled"] = body->GetVisuallyEnabled();
		state["body_edit_mode"] = static_cast<int64_t>(body->GetEditMode());
		state["body_focused"] = body->GetFocused();
		state["host_focused_composition_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(owner.GetGraphicsHost()->GetFocusedComposition()));
		state["body_text_utf16_units"] = static_cast<int64_t>(body->GetText().Length());
		state["document_revision"] = static_cast<int64_t>(document.Revision());
		state["document_dirty"] = document.IsModified();
		auto const begin = body->GetCaretBegin();
		auto const end = body->GetCaretEnd();
		state["caret"] = JsonArray(static_cast<int64_t>(begin.row), static_cast<int64_t>(begin.column), static_cast<int64_t>(end.row), static_cast<int64_t>(end.column));
		return state;
	}

	void BodyInputArtifact(std::string const& boundary, json::Object observation) {
		Require(action && input_action == "body-edit" && input_sequence == body_input_sequence,
				"Body input diagnostics lost their single active request identity");
		observation["schema"] = int64_t{1};
		observation["phase"] = phase;
		observation["case_id"] = case_id;
		observation["input_sequence"] = body_input_sequence;
		observation["action"] = input_action;
		observation["boundary"] = boundary;
		observation["tick_ms"] = static_cast<int64_t>(GetTickCount64());
		observation["deadline_tick_ms"] = static_cast<int64_t>(deadline_tick_ms);
		observation["state"] = BodyInputState();
		AtomicArtifact(BridgePath(("body-input-" + boundary).c_str()), observation);
	}

	void BodyInputDiagnosticFailure(std::exception_ptr const& failure) {
		body_input_failed = true;
		diagnostic_errors.emplace_back(Failure(failure));
		if (std::uncaught_exceptions() == 0) RecordFailure(failure);
	}

	template <class T>
	void ObserveBodyInput(char const *kind, GuiGraphicsComposition *sender, T const& arguments) {
		if (!body_input_observing) return;
		try {
			++body_input_event_count;
			if (body_input_event_count > body_input_event_limit) {
				if (body_input_event_count == body_input_event_limit + 1) {
					json::Object overflow;
					overflow["retained_events"] = body_input_event_limit;
					overflow["first_unretained_event"] = body_input_event_count;
					overflow["history_complete"] = false;
					BodyInputArtifact("overflow", std::move(overflow));
				}
				return;
			}
			json::Object event;
			event["event"] = kind;
			event["event_index"] = body_input_event_count;
			event["sender_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(sender));
			event["composition_source_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(arguments.compositionSource));
			event["event_source_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(arguments.eventSource));
			event["handled_at_observer"] = arguments.handled;
			if constexpr (std::is_same_v<T, GuiMouseEventArgs>) {
				event["sender_local_point"] = JsonArray(static_cast<int64_t>(arguments.x), static_cast<int64_t>(arguments.y));
				event["button"] = static_cast<int64_t>(arguments.button);
				event["source_path"] = BodyCompositionPath(arguments.compositionSource);
			}
			if constexpr (std::is_same_v<T, GuiKeyEventArgs> || std::is_same_v<T, GuiCharEventArgs>)
				event["code"] = static_cast<int64_t>(arguments.code);
			if constexpr (!std::is_same_v<T, GuiEventArgs>) {
				event["ctrl"] = arguments.ctrl;
				event["shift"] = arguments.shift;
				event["alt"] = arguments.alt;
			}
			BodyInputArtifact("event-" + std::to_string(body_input_event_count), std::move(event));
			++body_input_retained_count;
		}
		catch (...) {
			body_input_observing = false;
			BodyInputDiagnosticFailure(std::current_exception());
		}
	}

	void AttachBodyInput(BodyInputSubscription& subscription) {
		if (!subscription.composition || !subscription.composition->HasEventReceiver()) return;
		auto *receiver = subscription.receiver = subscription.composition->GetEventReceiver();
		subscription.down = receiver->mouseDown.AttachLambda([this](auto *sender, auto& arguments) { ObserveBodyInput("mouse-down", sender, arguments); });
		subscription.up = receiver->mouseUp.AttachLambda([this](auto *sender, auto& arguments) { ObserveBodyInput("mouse-up", sender, arguments); });
		subscription.got_focus = receiver->gotFocus.AttachLambda([this](auto *sender, auto& arguments) { ObserveBodyInput("got-focus", sender, arguments); });
		subscription.lost_focus = receiver->lostFocus.AttachLambda([this](auto *sender, auto& arguments) { ObserveBodyInput("lost-focus", sender, arguments); });
		subscription.character = receiver->charInput.AttachLambda([this](auto *sender, auto& arguments) { ObserveBodyInput("char-input", sender, arguments); });
		subscription.key = receiver->keyDown.AttachLambda([this](auto *sender, auto& arguments) { ObserveBodyInput("key-down", sender, arguments); });
	}

	void DetachBodyInput(BodyInputSubscription& subscription) {
		if (!subscription.receiver) return;
		auto detach = [this](auto& event, auto& handler) {
			if (!handler) return;
			try {
				Require(event.Detach(handler), "Could not detach this body input diagnostic handler");
			}
			catch (...) {
				BodyInputDiagnosticFailure(std::current_exception());
			}
			handler = nullptr;
		};
		detach(subscription.receiver->mouseDown, subscription.down);
		detach(subscription.receiver->mouseUp, subscription.up);
		detach(subscription.receiver->gotFocus, subscription.got_focus);
		detach(subscription.receiver->lostFocus, subscription.lost_focus);
		detach(subscription.receiver->charInput, subscription.character);
		detach(subscription.receiver->keyDown, subscription.key);
	}

	void PerformInput(char const *kind, json::Object parameters = {}, std::initializer_list<Answer> expected = {}, bool wait_for_close = false,
					  GuiWindow *host = nullptr, std::function<bool()> const& completed = {}) {
		Require(!action && answers.empty() && !native_active, "External close/exit operations must be one-shot and non-overlapping");
		auto *async_service = dynamic_cast<SharedAsyncService *>(windows::GetWindowsNativeController()->AsyncService());
		Require(async_service && GetCurrentThreadId() == ui_thread && async_service->IsInMainThread(owner.GetNativeWindow()),
				"External input requires the owner's native UI async service");
		action = true;
		auto reset = agi::make_scope_exit([this] { action = false; });
		input_action = kind;
		std::optional<int> deferred_quit;
		auto return_quit = agi::make_scope_exit([&] { if (deferred_quit) PostQuitMessage(*deferred_quit); });
		++input_sequence;
		bool received = false, body_completed = false;
		bool const observe_body = input_action == "body-edit";
		std::array<BodyInputSubscription, 3> body_subscriptions;
		auto finish_body = [&] {
			if (!observe_body) return;
			body_input_observing = false;
			for (auto& subscription : body_subscriptions) DetachBodyInput(subscription);
			try {
				json::Object post;
				post["response_imported"] = received;
				post["input_completed"] = body_completed;
				post["observed_events"] = body_input_event_count;
				post["retained_events"] = body_input_retained_count;
				post["overflow_events"] = std::max(int64_t{0}, body_input_event_count - body_input_event_limit);
				post["observer_failed"] = body_input_failed;
				post["observed_count_complete"] = !body_input_failed;
				post["history_complete"] = !body_input_failed && body_input_event_count == body_input_retained_count;
				post["focused_path"] = BodyCompositionPath(owner.GetGraphicsHost()->GetFocusedComposition());
				BodyInputArtifact("post", std::move(post));
			}
			catch (...) {
				BodyInputDiagnosticFailure(std::current_exception());
			}
		};
		auto remove_body_observers = agi::make_scope_exit([&] { finish_body(); });
		if (observe_body) {
			body_input_sequence = input_sequence;
			body_input_event_count = body_input_retained_count = 0;
			body_input_failed = false;
			auto *body = editor->GetTextEditor();
			auto *graphics = owner.GetGraphicsHost();
			body_subscriptions[0].composition = body->GetContainerComposition()->GetParent();
			body_subscriptions[1].composition = body->GetFocusableComposition();
			body_subscriptions[2].composition = graphics->GetMainComposition();
			json::Array observers;
			std::array<char const *, 3> const roles{"body-mouse-area", "body-focusable", "owner-main"};
			for (std::size_t index = 0; index < body_subscriptions.size(); ++index) {
				auto& subscription = body_subscriptions[index];
				bool duplicate = false;
				for (std::size_t previous = 0; previous < index; ++previous)
					if (body_subscriptions[previous].composition == subscription.composition) duplicate = true;
				if (!duplicate) AttachBodyInput(subscription);
				json::Object observer;
				observer["role"] = roles[index];
				observer["path"] = BodyCompositionPath(subscription.composition);
				observer["subscribed"] = subscription.receiver != nullptr;
				observer["deduplicated"] = duplicate;
				observers.emplace_back(std::move(observer));
			}
			auto const& published_target = static_cast<json::Object const&>(parameters.at("target"));
			auto const& center = static_cast<json::Array const&>(published_target.at("center"));
			Point const point(static_cast<vl::vint>(static_cast<json::Integer const&>(center.at(0))), static_cast<vl::vint>(static_cast<json::Integer const&>(center.at(1))));
			auto const native_point = owner.GetNativeWindow()->Convert(point);
			auto const roundtrip = owner.GetNativeWindow()->Convert(native_point);
			json::Object pre;
			pre["target"] = Clone(published_target);
			pre["logical_center"] = JsonArray(static_cast<int64_t>(point.x), static_cast<int64_t>(point.y));
			pre["native_center"] = JsonArray(static_cast<int64_t>(native_point.x.value), static_cast<int64_t>(native_point.y.value));
			pre["logical_roundtrip"] = JsonArray(static_cast<int64_t>(roundtrip.x), static_cast<int64_t>(roundtrip.y));
			pre["hit_path"] = BodyCompositionPath(graphics->GetMainComposition()->FindVisibleComposition(point, true));
			pre["focused_path"] = BodyCompositionPath(graphics->GetFocusedComposition());
			pre["observers"] = std::move(observers);
			pre["event_limit"] = body_input_event_limit;
			pre["mouse_area_binding"] = "vendor/gacui/Import/GacUI.cpp:GuiDocumentViewer::AfterControlTemplateInstalled_";
			pre["hit_test_binding"] = "vendor/gacui/Import/GacUI.cpp:GuiGraphicsHost::OnMouseInput";
			pre["observer_order"] = "appended-after-existing-handlers; no receiver creation; handled unchanged";
			pre["event_scope"] = "existing receivers only; a handled route may not reach an ancestor observer";
			BodyInputArtifact("pre", std::move(pre));
			body_input_observing = true;
		}
		native_business_requests = 0;
		answers.assign(expected);
		auto const before_closing = closing;
		auto& target = host ? *host : owner;
		json::Object request;
		request["schema"] = int64_t{1};
		request["sequence"] = input_sequence;
		request["phase"] = phase;
		request["case_id"] = case_id;
		request["pid"] = static_cast<int64_t>(GetCurrentProcessId());
		request["ui_thread_id"] = static_cast<int64_t>(ui_thread);
		request["owner_hwnd"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(owner_hwnd));
		request["owner_native_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(owner.GetNativeWindow()));
		request["target_native_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(target.GetNativeWindow()));
		request["window_title"] = Narrow(target.GetText());
		request["action"] = kind;
		request["parameters"] = std::move(parameters);
		request["deadline_tick_ms"] = static_cast<int64_t>(deadline_tick_ms);
		request["final_close"] = final_close;
		json::Array expected_dialogs;
		for (auto const& answer : answers) {
			json::Object entry;
			entry["kind"] = answer.kind;
			entry["button_id"] = int64_t{answer.button};
			expected_dialogs.emplace_back(std::move(entry));
		}
		request["expected_dialogs"] = std::move(expected_dialogs);
		AtomicArtifact(BridgePath("request"), request);
		while (!received || (wait_for_close && closing == before_closing) || (completed && !completed())) {
			Require(error.empty(), error.c_str());
			Require(std::chrono::steady_clock::now() < deadline, "External input exceeded the original non-resetting sixty-second deadline");
			if (!received && std::filesystem::exists(BridgePath("response"))) {
				std::ifstream input(BridgePath("response"), std::ios::binary);
				Require(static_cast<bool>(input), "Could not read this external input response");
				auto response = agi::json_util::parse(input);
				ImportResponse(static_cast<json::Object const&>(response));
				received = true;
			}
			if (received && (!wait_for_close || closing != before_closing) && (!completed || completed())) break;
			MSG message{};
			bool const has_message = PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != FALSE;
			if (has_message) {
				if (message.message == WM_QUIT) {
					Require(!deferred_quit, "A single final retirement produced more than one quit message");
					deferred_quit = static_cast<int>(message.wParam);
					Require(final_close && wait_for_close && closing == before_closing + 1 && ready == 1 && closed == 1,
							"GUI quit before this exact final close completed all lifecycle events");
					continue;
				}
				TranslateMessage(&message);
				DispatchMessageW(&message);
			}
			Require(error.empty(), error.c_str());
			Require(std::chrono::steady_clock::now() < deadline, "External input exceeded the original non-resetting sixty-second deadline");
			async_service->ExecuteAsyncTasks();
			Require(error.empty(), error.c_str());
			Require(std::chrono::steady_clock::now() < deadline, "External input exceeded the original non-resetting sixty-second deadline");
			if (!has_message) {
				auto const result = MsgWaitForMultipleObjectsEx(0, nullptr, 100, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
				Require(result != WAIT_FAILED, "External input UI message wait failed");
				Require(std::chrono::steady_clock::now() < deadline, "External input exceeded the original non-resetting sixty-second deadline");
			}
		}
		Require(error.empty(), error.c_str());
		Require(answers.empty(), "External input returned without all actual native request proofs");
		body_completed = true;
		finish_body();
		remove_body_observers.release();
		Require(error.empty(), error.c_str());
	}

	void CancelClose(char const *command, char const *stage) {
		auto const before_closing = closing;
		PerformInput(command ? (std::string_view(command) == "subtitle/close" ? "subtitle-close" : "app-exit") : "native-close", {}, {{.kind = "unsaved", .button = IDCANCEL}}, true);
		Require(closing == before_closing + 1 && ready == 0 && closed == 0 && owner.GetOpening(), "Cancelled close must make one closing attempt and never retire the owner");
		CheckInvariant();
		Snapshot(stage);
	}

	void Finish(char const *command, int button = IDNO) {
		RequireCloseCommands(*workspace, command_diagnostics, true);
		final_close = true;
		PerformInput(command ? (std::string_view(command) == "subtitle/close" ? "subtitle-close" : "app-exit") : "native-close", {}, {{.kind = "unsaved", .button = button}}, true);
	}

	json::Object TargetGeometry(char const *name, GuiWindow& host, INativeWindow *native, GuiControl *button, std::uint64_t rendered, std::uint64_t boundary) {
		Require(native && native == host.GetNativeWindow() && host.GetOpening() && native->IsVisible() && (&host == &owner || native->GetParent() == owner.GetNativeWindow()) && rendered > boundary,
				"A native target requires its same actual owner after the requested layout has rendered");
		Require(button && button->GetEnabled() && button->GetRelatedControlHost() == &host, "Actual GUI action is unavailable or belongs to another native host");
		auto rect = button->GetBoundsComposition()->GetGlobalBounds();
		Require(button->GetBoundsComposition()->GetEventuallyVisible() && rect.Width() > 0 && rect.Height() > 0, "Actual Preferences button has no allocated visible bounds");
		auto const client = host.GetClientSize();
		auto const native_client = native->GetClientSize();
		auto const top_left = native->Convert(Point(rect.x1, rect.y1));
		auto const bottom_right = native->Convert(Point(rect.x2, rect.y2));
		auto const handle = windows::GetWindowsForm(native)->GetWindowHandle();
		RECT actual_client{};
		Require(GetClientRect(handle, &actual_client) != FALSE && actual_client.left == 0 && actual_client.top == 0 &&
					actual_client.right == native_client.x.value && actual_client.bottom == native_client.y.value,
				"Preferences SDK native extent differs from the same HWND's actual native client");
		Require(rect.x1 >= 0 && rect.y1 >= 0 && rect.x2 <= client.x && rect.y2 <= client.y &&
					top_left.x.value >= 0 && top_left.y.value >= 0 && bottom_right.x.value <= actual_client.right && bottom_right.y.value <= actual_client.bottom,
				"Actual Preferences button is not fully contained in its logical allocation and actual native client");
		json::Object geometry;
		geometry["control"] = name;
		geometry["native_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(native));
		geometry["native_parent_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(native->GetParent()));
		geometry["owner_native_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(owner.GetNativeWindow()));
		geometry["hwnd"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(handle));
		geometry["rendered_frames"] = static_cast<int64_t>(rendered);
		geometry["render_boundary"] = static_cast<int64_t>(boundary);
		geometry["logical_bounds"] = JsonArray(static_cast<int64_t>(rect.x1), static_cast<int64_t>(rect.y1), static_cast<int64_t>(rect.x2), static_cast<int64_t>(rect.y2));
		geometry["logical_client"] = JsonArray(static_cast<int64_t>(client.x), static_cast<int64_t>(client.y));
		geometry["native_bounds_points"] = JsonArray(static_cast<int64_t>(top_left.x.value), static_cast<int64_t>(top_left.y.value), static_cast<int64_t>(bottom_right.x.value), static_cast<int64_t>(bottom_right.y.value));
		geometry["native_client"] = JsonArray(static_cast<int64_t>(actual_client.right), static_cast<int64_t>(actual_client.bottom));
		json::Array ancestors;
		for (auto *parent = button->GetBoundsComposition()->GetParent(); parent; parent = parent->GetParent()) {
			auto const clip = parent->GetGlobalBounds();
			Require(rect.x1 >= clip.x1 && rect.y1 >= clip.y1 && rect.x2 <= clip.x2 && rect.y2 <= clip.y2, "Actual Preferences button is clipped by its owner");
			ancestors.emplace_back(JsonArray(static_cast<int64_t>(clip.x1), static_cast<int64_t>(clip.y1), static_cast<int64_t>(clip.x2), static_cast<int64_t>(clip.y2)));
		}
		geometry["ancestor_clips"] = std::move(ancestors);
		geometry["fully_allocated"] = true;
		return geometry;
	}

	json::Object InputTarget(char const *name, GuiWindow& host, GuiControl *control, std::uint64_t rendered, char const *text_kind) {
		json::Object target;
		target["name"] = name;
		target["window_title"] = Narrow(host.GetText());
		target["native_id"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(host.GetNativeWindow()));
		target["hwnd"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(windows::GetWindowsForm(host.GetNativeWindow())->GetWindowHandle()));
		target["control_type"] = ControlTheme(*control);
		target["text_kind"] = text_kind;
		target["text"] = std::string_view(text_kind) == "none" ? "" : Narrow(control->GetText());
		auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
		json::Object rectangle;
		rectangle["x1"] = static_cast<int64_t>(bounds.x1);
		rectangle["y1"] = static_cast<int64_t>(bounds.y1);
		rectangle["x2"] = static_cast<int64_t>(bounds.x2);
		rectangle["y2"] = static_cast<int64_t>(bounds.y2);
		target["bounds"] = std::move(rectangle);
		target["center"] = JsonArray(static_cast<int64_t>((bounds.x1 + bounds.x2) / 2), static_cast<int64_t>((bounds.y1 + bounds.y2) / 2));
		target["geometry"] = TargetGeometry(name, host, host.GetNativeWindow(), control, rendered, 0);
		return target;
	}

	void ClickPreferences(char const *name) {
		Require(preferences_window == preferences->GetWindow(), "Preferences target changed its captured window identity");
		auto *button = dynamic_cast<GuiButton *>(preferences->GetControl(name));
		preferences_geometry.emplace_back(TargetGeometry(name, *preferences_window, preferences_native, button, preferences_rendered, preferences_render_boundary));
		Artifact("close-exit-preferences-geometry.json", preferences_geometry);
		preferences_render_boundary = preferences_rendered;
		json::Object parameters;
		parameters["name"] = name;
		parameters["target"] = InputTarget(name, *preferences_window, button, preferences_rendered, "elementText");
		PerformInput("preferences-click", std::move(parameters), {}, false, preferences_window,
					 std::string_view(name) == "restoreEditorColors" ? std::function<bool()>([this] { return preferences->GetControl("apply")->GetEnabled(); }) : std::function<bool()>{});
	}

	void Tick() {
		Require(std::chrono::steady_clock::now() < deadline, "Close/exit scenario exceeded its non-resetting sixty-second total deadline");
		Require(error.empty(), error.c_str());
		if (step == 0) {
			if (!owner.GetOpening() || !owner.GetNativeWindow()->IsVisible() || editor->CommandsBlocked() || !workspace->IsAutomationInitialized()) return;
			RequireCloseCommands(*workspace, command_diagnostics, true);
			if (phase == "saveas-cancel")
				Prepare([this] { Require(editor->New(), "Cannot create the real unnamed close/exit document"); });
			else
				Prepare([this] { editor->OpenPath("baseline.ass"); });
			step = 1;
			return;
		}
		if (step == 1) {
			if (!LoadedProjectionReady()) return;
			Require(document.HasDocument() && document.ActiveRow() == 0 && (phase == "saveas-cancel" || document.RowCount() == 3), "Close/exit must load the complete representative multi-row ASS");
			Require(!document.IsModified() && !editor->HasDraft(), "Close/exit initial document must be clean");
			Snapshot("loaded");
			if (phase == "clean-restart") {
				Require(document.ActiveText() == edited_body && document.TimingRange(0) == std::pair<std::int64_t, std::int64_t>{1230, 5680}, "Fresh process did not reload the exact previously saved body and rounded ASS timing");
				file_exit_item = workspace->MediaCommands().GetMenuItem("app/exit");
				Require(file_exit_item, "Clean restart must retain the real XML File Exit menu item before opening its popup");
				file_menu = dynamic_cast<GuiToolstripMenu *>(file_exit_item->GetRelatedControlHost());
				Require(file_menu, "File Exit lost its actual native popup owner");
				file_menu_native = file_menu->GetNativeWindow();
				auto element = vl::Ptr<elements::GuiDirect2DElement>(elements::GuiDirect2DElement::Create());
				element->Rendering.AttachLambda([this](auto *, auto&) { ++file_menu_rendered; });
				auto observer = std::make_unique<GuiBoundsComposition>();
				observer->SetAlignmentToParent(Margin(0, 0, 0, 0));
				observer->SetTransparentToMouse(true);
				observer->SetOwnedElement(element);
				Require(file_menu->GetContainerComposition()->AddChild(observer.get()), "Could not observe the actual File menu render boundary");
				observer.release();
				invariant = Canonical(OwnerState());
				json::Object parameters;
				parameters["keys"] = "Alt+F";
				PerformInput("key", std::move(parameters));
				step = 8;
				return;
			}
			json::Object parameters;
			parameters["text"] = edited_body;
			parameters["target"] = InputTarget("body", owner, editor->GetTextEditor(), owner_rendered, "elementDocument");
			PerformInput("body-edit", std::move(parameters), {}, false, nullptr, [this] {
				return document.ActiveText() == edited_body && Narrow(editor->GetTextEditor()->GetText()) == edited_body && document.IsModified() && document.CanUndo();
			});
			Require(document.ActiveText() == edited_body && document.IsModified() && document.CanUndo(), "Real body TextChanged must update shared dirty text/history");
			Require(editor->SetTimingDraft(1234, 5678) && editor->HasDraft(), "Cannot stage independent pending audio timing");
			invariant = Canonical(OwnerState());
			Snapshot("edited");
			step = 2;
			return;
		}
		if (phase == "native-discard")
			NativeDiscard();
		else if (phase == "command-save")
			CommandSave();
		else if (phase == "saveas-cancel")
			SaveAsCancel();
		else if (phase == "save-failure")
			SaveFailure();
		else if (phase == "loader-cancel")
			LoaderCancel();
		else if (phase == "clean-restart")
			CleanRestartMenu();
		else
			Require(false, "Clean restart remained open after the actual File Exit menu action");
	}

	void CleanRestartMenu() {
		Require(step == 8 && file_exit_item == workspace->MediaCommands().GetMenuItem("app/exit"), "File Exit changed the actual bound XML target identity");
		if (!file_menu->GetOpening() || !file_menu_native->IsVisible() || !file_menu_rendered) return;
		CheckInvariant();
		RequireCloseCommands(*workspace, command_diagnostics, true);
		menu_geometry.emplace_back(TargetGeometry("fileExit", *file_menu, file_menu_native, file_exit_item, file_menu_rendered, 0));
		RequireCloseCommands(*workspace, command_diagnostics, true, file_menu, file_menu_rendered);
		Artifact("close-exit-menu-geometry.json", menu_geometry);
		Snapshot("menu-open");
		Snapshot("before-menu-exit");
		final_close = true;
		json::Object parameters;
		parameters["keys"] = "X";
		PerformInput("key", std::move(parameters), {}, true, file_menu);
		step = 99;
	}

	void NativeDiscard() {
		if (step == 2) {
			Require(workspace->MediaCommands().Execute("audio/open/blank"), "Generated real silence command is unavailable");
			workspace->Video().Open("?dummy:25:2500:1280:720:20:40:60:c");
			step = 3;
			return;
		}
		if (step == 3) {
			auto const& audio = workspace->Audio().Snapshot();
			auto const& video = workspace->Video().Snapshot();
			if (audio.opening || video.opening || !audio.loaded || !video.loaded || !workspace->IsAssociatedMediaComplete()) return;
			Require(audio.error.empty() && video.last_frame_error.empty(), "Real generated media failed to open");
			workspace->Playback().PlayRange(0, 60000);
			step = 4;
			return;
		}
		if (step == 4) {
			auto const& audio = workspace->Audio().Snapshot();
			auto const& video = workspace->Video().Snapshot();
			auto const& transport = workspace->Playback().Snapshot();
			auto const surface = workspace->Video().DebugSurfaceSnapshot();
			Require(transport.phase != PlaybackPhase::Error && !surface.failed, "Real media transport or rendered video failed");
			if (transport.phase != PlaybackPhase::Playing || !audio.playing || !audio.playback_id || !workspace->Video().IsCurrentFrameDrawn() ||
				video.playback_request_pending || transport.target_frame != video.displayed_frame) return;
			Require(audio.loaded && video.loaded && !audio.opening && !video.opening && audio.source_generation && video.source_generation &&
						video.displayed_frame == surface.drawn_frame_number && video.displayed_frame == surface.frame_number &&
						surface.upload_revision == surface.drawn_revision && surface.drawn_revision,
					"Playing media acceptance requires this current source and transport target to match the actually drawn frame");
			media_invariant = Canonical(MediaOwner());
			Artifact("close-exit-media-playing.json", MediaState());
			invariant = Canonical(OwnerState());
			Snapshot("media-playing");
			PerformInput("preferences-open", {}, {}, false, nullptr, [this] {
				auto *dialog = editor->GetPreferencesDialog();
				return dialog && dialog->IsOpen() && dialog->GetWindow()->GetOpening();
			});
			preferences = editor->GetPreferencesDialog();
			Require(preferences && preferences->IsOpen(), "Real Preferences did not open while body/timing remained dirty");
			preferences_window = preferences->GetWindow();
			preferences_native = preferences_window->GetNativeWindow();
			auto element = vl::Ptr<elements::GuiDirect2DElement>(elements::GuiDirect2DElement::Create());
			element->Rendering.AttachLambda([this](auto *, auto&) { ++preferences_rendered; });
			auto observer = std::make_unique<GuiBoundsComposition>();
			observer->SetAlignmentToParent(Margin(0, 0, 0, 0));
			observer->SetTransparentToMouse(true);
			observer->SetOwnedElement(element);
			Require(preferences_window->GetContainerComposition()->AddChild(observer.get()), "Could not observe the actual Preferences render boundary");
			observer.release();
			preferences->GetWindow()->WindowClosed.AttachLambda([this](auto *, auto&) {
				++preferences_closed;
				GetApplication()->InvokeInMainThread(nullptr, [this] { ++preferences_queued_closed; });
			});
			step = 5;
			return;
		}
		if (step == 5) {
			if (preferences_rendered <= preferences_render_boundary) return;
			if (preferences->SelectedPage() != 7) {
				auto *pages = preferences->GetPageTree();
				bool found = false;
				for (vint index = 0; index < pages->GetItemProvider()->Count(); ++index) {
					auto node = pages->GetNodeItemView()->RequestNode(index);
					auto data = pages->Nodes()->GetTreeViewData(node.Obj());
					if (vl::reflection::description::UnboxValue<vint>(data->tag) == 7) {
						json::Object parameters;
						parameters["target"] = InputTarget("pageTree", *preferences_window, pages, preferences_rendered, "none");
						parameters["item_text"] = Narrow(data->text);
						parameters["index"] = static_cast<int64_t>(index);
						PerformInput("preferences-colors", std::move(parameters), {}, false, preferences_window, [this] { return preferences->SelectedPage() == 7; });
						found = true;
						break;
					}
				}
				Require(found && preferences->SelectedPage() == 7, "Cannot select the actual Preferences Colors page");
				preferences_render_boundary = preferences_rendered;
				preferences_native->RedrawContent();
				return;
			}
			auto *scroll = dynamic_cast<GuiScrollContainer *>(preferences->GetControl("page:colors"));
			Require(scroll, "Colors page lost its actual scrolling owner");
			auto const content = scroll->GetBoundsComposition()->GetGlobalBounds();
			auto const target = preferences->GetControl("restoreEditorColors")->GetBoundsComposition()->GetGlobalBounds();
			if (target.y1 < content.y1 || target.y2 > content.y2) {
				auto const before = scroll->GetViewPosition();
				json::Object parameters;
				parameters["target"] = InputTarget("colorsViewport", *preferences_window, scroll, preferences_rendered, "none");
				parameters["direction"] = target.y1 < content.y1 ? "up" : "down";
				PerformInput("preferences-scroll-restore", std::move(parameters), {}, false, preferences_window, [scroll, before] { return scroll->GetViewPosition() != before; });
				preferences_render_boundary = preferences_rendered;
				preferences_native->RedrawContent();
				return;
			}
			preferences_render_boundary = preferences_rendered;
			preferences_native->RedrawContent();
			step = 6;
			return;
		}
		if (step == 6) {
			if (preferences_rendered <= preferences_render_boundary) return;
			ClickPreferences("restoreEditorColors");
			Require(preferences->GetControl("apply")->GetEnabled() && !owner.GetEnabled() && owner.GetBlockedByModalWindow(), "Pending real Restore must disable its actual owner");
			RequireCloseCommands(*workspace, command_diagnostics, false);
			auto const before = closing;
			Prepare([this] { editor->ExecuteCommand("subtitle/close"); editor->ExecuteCommand("app/exit"); });
			Require(closing == before, "Disabled Close/Exit direct execution reached WindowClosing");
			json::Object guard;
			guard["source"] = "internal-disabled-command-guard-probe-not-GUI-input";
			guard["window_closing_unchanged"] = closing == before;
			AtomicArtifact("diagnostics/internal-disabled-command-guard.json", guard);
			PerformInput("native-close", {}, {}, true);
			Require(closing == before + 1 && ready == 0 && closed == 0 && preferences->IsOpen(), "Native close must reject the actual disabled Preferences owner");
			CheckInvariant();
			Snapshot("preferences-pending");
			ClickPreferences("cancel");
			step = 7;
			return;
		}
		if (step == 7) {
			if (preferences_queued_closed != 1) return;
			Require(preferences_closed == 1 && !preferences->IsOpen() && owner.GetEnabled() && !owner.GetBlockedByModalWindow(), "Preferences Cancel did not complete exactly one queued owner reenabling transaction");
			CheckInvariant();
			Snapshot("preferences-cancelled");
			CancelClose(nullptr, "native-cancel");
			Snapshot("before-discard");
			Require(Bytes("baseline.ass") == baseline_bytes, "Cancelled native close rewrote the named ASS");
			step = 99;
			Finish(nullptr);
		}
	}

	void CommandSave() {
		Require(step == 2, "Unexpected command-save state");
		CancelClose("subtitle/close", "subtitle-cancel");
		CancelClose("app/exit", "app-cancel");
		Snapshot("before-save");
		step = 99;
		Finish("subtitle/close", IDYES);
	}

	void SaveAsCancel() {
		Require(step == 2, "Unexpected unnamed save-cancel state");
		PerformInput("app-exit", {}, {{.kind = "unsaved", .button = IDYES}, {.kind = "saveas", .button = IDCANCEL}}, true);
		Require(files->save_requests == 1 && files->save_returns == 1 && document.Path().empty() && !document.CanSave() && ready == 0 && closed == 0,
				"Cancelled native Save As must keep the unnamed owner open without selecting a path");
		CheckInvariant();
		Snapshot("saveas-cancel");
		Snapshot("before-discard");
		step = 99;
		Finish("app/exit");
	}

	void SaveFailure() {
		Require(step == 2, "Unexpected read-only save-failure state");
		original_attributes = GetFileAttributesW(L"baseline.ass");
		Require(original_attributes != INVALID_FILE_ATTRIBUTES && !(original_attributes & FILE_ATTRIBUTE_READONLY), "Read-only save scenario requires an owned writable baseline");
		Require(SetFileAttributesW(L"baseline.ass", original_attributes | FILE_ATTRIBUTE_READONLY) != FALSE, "Cannot establish the owned real read-only save failure");
		attributes_changed = true;
		expected_save_error = true;
		PerformInput("app-exit", {}, {{.kind = "unsaved", .button = IDYES}, {.kind = "save-error", .button = IDOK}}, true);
		expected_save_error = false;
		Require(!saved_error.empty() && ready == 0 && closed == 0 && owner.GetOpening() && document.IsModified() && !editor->HasDraft() &&
					document.ActiveText() == edited_body && document.TimingRange(0) == std::pair<std::int64_t, std::int64_t>{1234, 5678} && Bytes("baseline.ass") == baseline_bytes,
				"Failed real save must preserve disk bytes and dirty body plus the already applied timing");
		invariant = Canonical(OwnerState());
		Snapshot("save-failed");
		CancelClose(nullptr, "native-cancel");
		Snapshot("before-discard");
		step = 99;
		Finish("app/exit");
	}

	void LoaderCancel() {
		if (step == 2) {
			Require(!OPT_GET("App/Auto/Reload External Changes")->GetBool() && !OPT_GET("App/Auto/Save")->GetBool() &&
						!OPT_GET("App/Auto/Save on Every Change")->GetBool() && !OPT_GET("Discord/Enabled")->GetBool() &&
						!workspace->Audio().Snapshot().loaded && !workspace->Audio().Snapshot().opening && !workspace->Video().Snapshot().loaded &&
						!workspace->Video().Snapshot().opening && workspace->IsAutomationInitialized() && !workspace->GetAutomationSession()->Busy(),
					"Loader publication identity requires its independently seeded background-owner isolation partition");
			CaptureExistingThreads();
			{
				std::scoped_lock lock(held_mutex);
				loader_gate = true;
			}
			json::Object parameters;
			parameters["relative_path"] = "replacement.ass";
			PerformInput("open-subtitle", std::move(parameters), {{.kind = "unsaved", .button = IDNO}});
			Require(loader.IsLoading(), "Replacement open must start the real subtitle reader");
			CheckInvariant();
			step = 3;
			return;
		}
		Require(step == 3, "Unexpected queued loader cancellation state");
		{
			std::scoped_lock lock(held_mutex);
			if (held.empty()) return;
			Require(publisher_thread != 0, "A queued loader completion requires the new reader thread's retained object identity");
		}
		Artifact("close-exit-loader-gate.json", GateEvidence());
		Event("LoaderCompletionHeld");
		Snapshot("loader-completion-held");
		CancelClose("app/exit", "close-cancel");
		Require(loader.IsLoading(), "The queued completion boundary must remain explicitly observable before release");
		std::vector<agi::dispatch::Thunk> release;
		{
			std::scoped_lock lock(held_mutex);
			loader_gate = false;
			release.swap(held);
		}
		for (auto& completion : release) base_hooks.invoke_main(std::move(completion));
		queue.Flush();
		Require(!loader.IsLoading(), "The real cancelled stale completion did not retire the pending reader state");
		CheckInvariant();
		released_completion_rejected = true;
		Artifact("close-exit-loader-gate.json", GateEvidence());
		Event("StaleLoaderCompletionRejected");
		Snapshot("stale-completion-released");
		Snapshot("before-discard");
		step = 99;
		Finish("app/exit");
	}

	static std::int64_t ThreadCreated(HANDLE handle) {
		FILETIME created{}, exited{}, kernel{}, user{};
		Require(GetThreadTimes(handle, &created, &exited, &kernel, &user) != FALSE, "Could not identify an owned worker thread object");
		return static_cast<std::int64_t>((static_cast<std::uint64_t>(created.dwHighDateTime) << 32) | created.dwLowDateTime);
	}

	void CaptureExistingThreads() {
		auto raw = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
		Require(raw != INVALID_HANDLE_VALUE, "Could not inventory existing worker thread objects before the replacement reader");
		NativeHandle snapshot(raw);
		THREADENTRY32 entry{.dwSize = sizeof(THREADENTRY32)};
		Require(Thread32First(snapshot.get(), &entry) != FALSE, "Could not begin the existing worker thread inventory");
		do {
			if (entry.th32OwnerProcessID != GetCurrentProcessId() || entry.th32ThreadID == ui_thread) continue;
			auto thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, entry.th32ThreadID);
			if (!thread && GetLastError() == ERROR_INVALID_PARAMETER) continue;
			Require(thread != nullptr, "Could not retain an existing owned worker thread object");
			NativeHandle handle(thread);
			json::Object observation;
			observation["thread_id"] = static_cast<int64_t>(entry.th32ThreadID);
			observation["created"] = ThreadCreated(handle.get());
			thread_observations.emplace_back(std::move(observation));
			existing_threads.push_back({.id = entry.th32ThreadID, .handle = std::move(handle)});
		} while (Thread32Next(snapshot.get(), &entry));
		Require(GetLastError() == ERROR_NO_MORE_FILES, "Existing worker thread inventory ended with an unexpected failure");
	}

	void RestoreAttributes() {
		if (!attributes_changed) return;
		Require(SetFileAttributesW(L"baseline.ass", original_attributes) != FALSE, "Could not restore the owned baseline file attributes");
		Require(GetFileAttributesW(L"baseline.ass") == original_attributes, "Owned baseline attributes did not round-trip after real save failure");
		attributes_changed = false;
	}

	json::Object GateEvidence() {
		std::scoped_lock lock(held_mutex);
		json::Object gate;
		gate["existing_threads"] = Clone(thread_observations);
		gate["publisher_thread_id"] = static_cast<int64_t>(publisher_thread);
		gate["publisher_created"] = publisher_created;
		gate["publisher_post_count"] = int64_t{publisher_posts};
		gate["reader_terminated_before_close_prompt"] = reader_terminated_before_close_prompt;
		gate["released_completion_rejected"] = released_completion_rejected;
		gate["identity"] = "new retained thread object after actual Editor.OpenPath replacement dispatch; existing live objects and UI publications pass through";
		return gate;
	}

	void WriteResult(bool passed) {
		json::Object result;
		result["status"] = passed ? "passed" : "failed";
		result["phase"] = phase;
		result["pid"] = static_cast<int64_t>(GetCurrentProcessId());
		result["ui_thread_id"] = static_cast<int64_t>(ui_thread);
		result["owner_hwnd"] = static_cast<int64_t>(reinterpret_cast<std::uintptr_t>(owner_hwnd));
		result["case_ids"] = JsonArray(case_id);
		result["snapshots"] = Clone(snapshots);
		result["events"] = Clone(events);
		result["native_dialogs"] = Clone(dialogs);
		result["preferences_geometry"] = Clone(preferences_geometry);
		result["menu_geometry"] = Clone(menu_geometry);
		result["file_menu_dispatch"] = "AutomationService HTTP Controls/IO owner Alt+F then actual popup X access key";
		result["interactions"] = interactions ? Clone(interactions->returned) : json::UnknownElement(json::Array{});
		result["window_closing_count"] = int64_t{closing};
		result["window_ready_count"] = int64_t{ready};
		result["window_closed_count"] = int64_t{closed};
		result["teardown"] = Clone(teardown);
		result["normal_exit"] = passed;
		result["detail"] = error;
		result["diagnostic_errors"] = Clone(diagnostic_errors);
		result["total_timeout_seconds"] = int64_t{60};
		result["physical_mouse_acceptance"] = false;
		result["native_dialog_dispatch"] = "external-worker-validated-owned-HWND-button-BM_CLICK";
		result["native_close_dispatch"] = "AutomationService HTTP IO !Exit/INativeWindow::Hide(true)";
		result["input_source"] = "standard-AutomationService-Controls-IO-and-external-native-worker";
		result["input_count"] = input_sequence;
		result["native_requests"] = Clone(native_requests);
		result["open_dialogs"] = Clone(open_dialogs);
		result["open_dialog_requests"] = int64_t{files ? files->open_requests : 0};
		result["open_dialog_returns"] = int64_t{files ? files->open_returns : 0};
		result["open_return_path"] = files && !files->open_result.empty() ? files->open_result.lexically_normal().filename().string() : std::string{};
		result["save_error"] = saved_error;
		result["loader_gate"] = GateEvidence();
		Artifact("close-exit-result.json", result);
	}

	public:
	void GlobalTimer() override {
		if (!running || capturing) return;
		try {
			ObserveProgress("timer");
			Require(std::chrono::steady_clock::now() < deadline, "Close/exit scenario exceeded its non-resetting sixty-second total deadline");
			if (action) {
				Require(error.empty(), error.c_str());
				return;
			}
			if (publication_depth > 0) {
				PublicationReceipt("timer-deferred");
				return;
			}
			Tick();
		}
		catch (...) {
			RecordFailure(std::current_exception());
			try {
				ObserveProgress("failure", true);
			}
			catch (...) {
				diagnostic_errors.emplace_back(Failure(std::current_exception()));
			}
			WriteResult(false);
			if (!action && publication_depth == 0) {
				running = false;
				workspace.reset();
				editor = nullptr;
				owner.Close();
			}
		}
	}

	void Run() {
		deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
		deadline_tick_ms = GetTickCount64() + static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count());
		std::filesystem::create_directory("diagnostics");
		Require(std::filesystem::is_directory("diagnostics"), "Could not prepare the isolated close/exit diagnostics directory");
		PublicationReceipt("prepared");
		ObserveProgress("prepared", true);
		active_native["active"] = false;
		AtomicArtifact("diagnostics/native-request-history.json", native_requests, true);
		AtomicArtifact("diagnostics/open-dialogs.json", open_dialogs, true);
		std::ifstream("close-exit-phase.txt") >> phase;
		std::array<std::pair<char const *, char const *>, 6> const phases{{
			{"native-discard", "NativeDiscardClosePreservesPendingPreferencesAndCancels"},
			{"command-save", "CommandsCancelThenSaveBodyAndTiming"},
			{"saveas-cancel", "SaveAsCancelKeepsUnnamedDocument"},
			{"save-failure", "SaveFailurePreservesDiskDataAndAppliedTiming"},
			{"clean-restart", "CleanRestartFileExitPreservesSavedState"},
			{"loader-cancel", "LoaderCloseCancelRejectsQueuedReplacement"},
		}};
		for (auto const& [name, id] : phases)
			if (phase == name) case_id = id;
		Require(!case_id.empty(), "Close/exit requires an explicit supported lifecycle phase");
		baseline_bytes = Bytes("baseline.ass");
		baseline_config = Bytes("profile/user/config.json");
		baseline_hotkeys = Bytes("profile/user/hotkey.json");
		base_hooks = queue.Hooks();
		auto hooks = base_hooks;
		hooks.invoke_main = [this](agi::dispatch::Thunk thunk) {
			thunk = TrackMainPublication(std::move(thunk));
			auto const thread = GetCurrentThreadId();
			if (thread != ui_thread) {
				std::scoped_lock lock(held_mutex);
				if (loader_gate) {
					bool existing = false;
					for (auto const& object : existing_threads)
						if (object.id == thread) {
							auto const status = WaitForSingleObject(object.handle.get(), 0);
							Require(status == WAIT_TIMEOUT || status == WAIT_OBJECT_0, "Could not observe an existing worker thread object's lifetime");
							existing = status == WAIT_TIMEOUT;
						}
					if (!existing) {
						if (!publisher_thread) {
							publisher_handle.reset(OpenThread(THREAD_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, thread));
							Require(publisher_handle != nullptr, "Could not retain the replacement reader's publishing thread object");
							publisher_thread = thread;
							publisher_created = ThreadCreated(publisher_handle.get());
						}
						Require(publisher_thread == thread && WaitForSingleObject(publisher_handle.get(), 0) == WAIT_TIMEOUT,
								"A second new thread object attempted to publish inside the isolated reader boundary");
						++publisher_posts;
						held.push_back(std::move(thunk));
						return;
					}
				}
			}
			base_hooks.invoke_main(std::move(thunk));
		};
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.config_defaults = GacColorDefaultsConfig();
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(std::filesystem::current_path() / "profile/local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = std::move(hooks);
		options.ui_timer_host = CreateUiTimerHost([this](std::exception_ptr const& failure) { RecordFailure(failure); });
		options.initialize_commands = false;
		options.initialize_ui_locale = true;
		options.locale_host = BuildGacuiRuntimeLocaleHost();
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string failure;
		Require(runtime.Initialize(std::move(options), failure), failure.c_str());
		InitializeGridColorDefaults();
		owner.SetText(Wide("Close/exit automation owner"));
		owner.SetClientSize(Size(1360, 900));
		auto restore_attributes = agi::make_scope_exit([this] { if (attributes_changed && !SetFileAttributesW(L"baseline.ass", original_attributes)) std::terminate(); });
		auto observe = [this](char const *kind, bool entering) {
			try {
				ObserveNative(kind, entering);
			}
			catch (...) {
				auto const failure = std::current_exception();
				RecordFailure(failure);
				std::rethrow_exception(failure);
			}
		};
		interactions = std::make_shared<RecordedInteractions>(CreateInteractionSink(owner, activation.GetLifetime()), observe);
		files = std::make_shared<RecordedFiles>(CreateFileDialogService(owner, activation.GetLifetime()), observe);
		notifications = CreateNotificationSink(owner, activation.GetLifetime());
		workspace = std::make_unique<WorkspaceWindow>(owner, document, loader, files, interactions, [this](std::exception_ptr const& failure) {
			if (error.empty() && expected_save_error && saved_error.empty()) {
				saved_error = Failure(failure);
				try {
					std::ofstream output("close-exit-save-error.txt", std::ios::binary);
					output << saved_error;
					output.close();
					Require(static_cast<bool>(output), "Could not preserve the actual expected save exception");
					ObserveNative("save-error", true);
					notifications->ShowError("Close/exit save", saved_error);
				}
				catch (...) {
					RecordFailure(std::current_exception());
				}
			}
			else
				RecordFailure(failure);
		});
		editor = &workspace->Editor();
		owner_hwnd = windows::GetWindowsForm(owner.GetNativeWindow())->GetWindowHandle();
		auto render_element = vl::Ptr<elements::GuiDirect2DElement>(elements::GuiDirect2DElement::Create());
		render_element->Rendering.AttachLambda([this](auto *, auto&) { ++owner_rendered; });
		auto render_observer = std::make_unique<GuiBoundsComposition>();
		render_observer->SetAlignmentToParent(Margin(0, 0, 0, 0));
		render_observer->SetTransparentToMouse(true);
		render_observer->SetOwnedElement(render_element);
		Require(owner.GetContainerComposition()->AddChild(render_observer.get()), "Could not observe the exact main window's input allocation render boundary");
		render_observer.release();
		owner.WindowClosing.AttachLambda([this](auto *, auto&) { ++closing; Event("WindowClosing"); });
		owner.WindowReadyToClose.AttachLambda([this](auto *, auto&) { ++ready; Event("WindowReadyToClose"); });
		owner.WindowClosed.AttachLambda([this](auto *, auto&) { ++closed; running = false; Event("WindowClosed"); });
		GetCurrentController()->CallbackService()->InstallListener(this);
		auto uninstall = agi::make_scope_exit([this] { running = false; GetCurrentController()->CallbackService()->UninstallListener(this); });
		running = true;
		Event("Run");
		GetApplication()->Run(&owner);
		activation.Deactivate();
		teardown.emplace_back("activation-deactivated");
		loader.CancelAndWait();
		teardown.emplace_back("loader-cancelled-and-joined");
		std::vector<agi::dispatch::Thunk> release;
		{
			std::scoped_lock lock(held_mutex);
			loader_gate = false;
			release.swap(held);
		}
		for (auto& thunk : release) base_hooks.invoke_main(std::move(thunk));
		workspace.reset();
		editor = nullptr;
		teardown.emplace_back("workspace-retired");
		queue.Flush();
		teardown.emplace_back("queue-drained");
		runtime.Shutdown();
		teardown.emplace_back("runtime-shutdown");
		queue.Close();
		teardown.emplace_back("queue-closed");
		RestoreAttributes();
		teardown.emplace_back("owned-file-attributes-restored");
		Require(error.empty(), error.c_str());
		Require(final_close && ready == 1 && closed == 1 && answers.empty(), "Close/exit must finish one accepted close and one real owner retirement");
		Require(files->open_requests == (phase == "loader-cancel" ? 1 : 0) && files->open_returns == files->open_requests &&
					open_dialogs.size() == static_cast<std::size_t>(files->open_requests),
				"The complete workflow lost its exact replacement chooser/API evidence");
		Require(JsonBytes(Bytes("profile/user/config.json")) == JsonBytes(baseline_config) && JsonBytes(Bytes("profile/user/hotkey.json")) == JsonBytes(baseline_hotkeys), "Ordinary process exit changed complete typed seeded configuration");
		if (phase != "command-save") Require(Bytes("baseline.ass") == baseline_bytes, "A non-saving close/exit changed the original ASS bytes");
		teardown.emplace_back("normal-exit-receipt");
		WriteResult(true);
		std::ofstream output("fixture-result.txt", std::ios::binary);
		output << "STATUS passed\nnormal_exit=true\n";
		output.close();
		Require(static_cast<bool>(output), "Could not publish normal close/exit receipt");
	}
};
}

void GuiMain() {
	using namespace aegisub::gacui::smoke;
	using namespace aegisub::gacui::close_exit_smoke;
	std::exception_ptr first_error;
	json::Array shutdown_errors;
	bool started = false;
	auto *plugin = AutomationFixturePlugin::instance;
	auto retain = [&](std::exception_ptr const& failure) {
		if (!first_error)
			first_error = failure;
		else
			shutdown_errors.emplace_back(Failure(failure));
	};
	try {
		RequireCloseExitDesktop();
		Require(plugin && GetCurrentController()->AutomationService() == &plugin->automation, "Close/exit requires its real substituted AutomationService");
		std::ifstream transport("diagnostics/transport.txt");
		std::string mode;
		int port = 0;
		transport >> mode >> port;
		Require(mode == "http" && port > 0 && port <= 65535, "Close/exit requires one explicit HTTP transport port");
		windows::StartWindowsHttpAutomationService(Wide("Automation/AegisubCloseExitFixture-" + std::to_string(GetCurrentProcessId())), port);
		started = true;
		Fixture fixture;
		fixture.Run();
	}
	catch (...) {
		retain(std::current_exception());
	}
	if (started) {
		try {
			windows::StopWindowsHttpAutomationService();
		}
		catch (...) {
			retain(std::current_exception());
		}
	}
	if (plugin) {
		try {
			plugin->automation.Stop();
		}
		catch (...) {
			retain(std::current_exception());
		}
	}
	if (first_error) {
		std::ofstream output("fixture-result.txt", std::ios::binary);
		output << "STATUS failed\n"
			   << Failure(first_error) << "\nsecondary_shutdown_errors=" << Canonical(shutdown_errors) << '\n';
		output.close();
		Require(static_cast<bool>(output), "Could not preserve the original close/exit error after stopping automation");
	}
}
