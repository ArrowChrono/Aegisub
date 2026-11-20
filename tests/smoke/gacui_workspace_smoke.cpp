#include "AegisubIntegerSpinner.h"
#include "gacui_owned_io.h"
#include "gacui_test_services.h"
#include <VlppOS.Windows.h>
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_io_core.h"
#include "ass_style.h"
#include "ass_style_storage.h"
#include "ass_attachment.h"
#include "command_help.generated.h"
#include "vector2d.h"
#include "visual_tool_render_snapshot.h"
#include "ui/gacui/attachment_manager_dialog.h"
#include "ui/gacui/automation_session.h"
#include "ui/gacui/align_to_video_dialog.h"
#include "ui/gacui/color_picker_dialog.h"
#include "ui/gacui/scenechange_progress_dialog.h"
#include "ui/gacui/preferences_dialog.h"
#include "ui/gacui/spell_checker_dialog.h"
#include "ui/gacui/styling_assistant_dialog.h"
#include "ui/gacui/subtitle_properties_dialog.h"
#include "ui/gacui/select_lines_dialog.h"
#include "ui/gacui/timing_processor_dialog.h"
#include "timing_processor_preferences.h"
#include "ui/gacui/video_jump_dialog.h"
#include "options.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/editor_window.h"
#include "ui/gacui/native_file_drop.h"
#include "ui/gacui/style_manager_dialog.h"
#include "ui/gacui/style_editor_dialog.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/tooltip_label.h"
#include "ui/gacui/video_window.h"
#include "ui/gacui/single_choice_dialog.h"
#include "ui/gacui/secondary_subtitle_view.h"
#include "video_provider_manager.h"
#include "include/aegisub/video_provider.h"
#include "ui/gacui/workspace_layout.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/workspace_window.h"
#include "ui_services.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/json.h>
#include <libaegisub/cajun/writer.h>
#include <libaegisub/scope_exit.h>

#include <d2d1_1.h>
#include <d3d11.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <GacUI.h>

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using aegisub::gacui::EditorAction;
using aegisub::gacui::SubtitleDocument;
using aegisub::gacui::VideoAction;
using aegisub::gacui::VideoVisualTool;
using aegisub::gacui::WorkspaceWindow;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using Clock = std::chrono::steady_clock;

constexpr std::array ExpectedVisualToolbarModes{
	VideoVisualTool::Cross, VideoVisualTool::Drag, VideoVisualTool::RectClip,
	VideoVisualTool::RotateZ, VideoVisualTool::RotateXY, VideoVisualTool::Scale,
	VideoVisualTool::Shear, VideoVisualTool::VectorClip, VideoVisualTool::Measure};

[[nodiscard]] Size ExpectedTooltipSize(GuiTooltip& popup, vl::vint content_height) {
	Size minimum(aegisub::gacui::TooltipContentWidth, content_height);
	auto add_margin = [&](Margin const& margin) {
		minimum.x += std::max<vl::vint>(0, margin.left) + std::max<vl::vint>(0, margin.right);
		minimum.y += std::max<vl::vint>(0, margin.top) + std::max<vl::vint>(0, margin.bottom);
	};
	for (auto *node = popup.GetContainerComposition(); node; node = node->GetParent()) {
		add_margin(node->GetInternalMargin());
		if (auto *bounds = dynamic_cast<GuiBoundsComposition *>(node))
			add_margin(bounds->GetAlignmentToParent());
	}
	auto *native = popup.GetNativeWindow();
	return native->Convert(native->Convert(minimum));
}

void Require(bool condition, std::string_view message) {
	if (!condition) {
		throw std::runtime_error(std::string(message));
	}
}

std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& exception) {
		return exception.GetMessage();
	}
	catch (vl::Error const& exception) {
		auto bytes = vl::wtou8(vl::WString(exception.Description()));
		return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
	}
	catch (std::exception const& exception) {
		return exception.what();
	}
	catch (...) {
		return "Unexpected workspace smoke exception";
	}
}

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

std::string FromGac(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

class MainQueue {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> pending;
	std::thread::id ui_thread = std::this_thread::get_id();

	public:
	AppRuntimeMainQueueHooks Hooks() {
		return {
			.invoke_main = [this](agi::dispatch::Thunk task) {
				{
					std::scoped_lock lock(mutex);
					pending.push_back(std::move(task));
				}
				changed.notify_all(); },
			.is_main_thread = [this] { return std::this_thread::get_id() == ui_thread; },
			.flush_main_jobs = [this] { return Flush(); }};
	}

	std::size_t Flush() {
		std::deque<agi::dispatch::Thunk> ready;
		{
			std::scoped_lock lock(mutex);
			ready.swap(pending);
		}
		for (auto& task : ready) {
			task();
		}
		return ready.size();
	}

	void WaitForPost() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return !pending.empty(); }),
				"The workspace worker did not queue its completion before the deadline");
	}

	void RunOne() {
		WaitForPost();
		agi::dispatch::Thunk task;
		{
			std::scoped_lock lock(mutex);
			task = std::move(pending.front());
			pending.pop_front();
		}
		task();
	}

	template <class Predicate>
	void Until(Predicate&& done, Clock::time_point deadline = Clock::now() + std::chrono::seconds(20)) {
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				Require(changed.wait_until(lock, deadline, [&] { return !pending.empty(); }),
						"The workspace did not reach the expected state before the deadline");
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
			Require(Clock::now() < deadline, "Workspace callbacks exceeded their total deadline");
		}
	}
};

class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path open_path;
	agi::fs::path save_path;
	std::deque<agi::InteractionResult> decisions;
	int open_requests = 0;
	int save_requests = 0;
	int discard_requests = 0;

	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const& request) override {
		Require(request.must_exist, "The workspace allowed nonexistent inputs in its open dialog");
		++open_requests;
		return open_path;
	}
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override {
		throw std::runtime_error("Unexpected workspace multi-open dialog");
	}
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const& request) override {
		Require(!save_path.empty() && request.prompt_overwrite && request.default_extension == "ass", "Unexpected workspace save dialog or invalid ASS overwrite contract");
		++save_requests;
		auto destination = std::move(save_path);
		save_path.clear();
		return destination;
	}
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override {
		throw std::runtime_error("Unexpected workspace directory dialog");
	}
	agi::InteractionResult Request(agi::InteractionRequest const& request) override {
		Require(request.buttons == agi::InteractionButtons::YesNoCancel && !decisions.empty(),
				"The workspace displayed an unexpected discard prompt");
		++discard_requests;
		auto result = decisions.front();
		decisions.pop_front();
		return result;
	}
};

class AlignObservedDialogs final : public FakeDialogService {
	struct CaptureState {
		GuiWindow *message = nullptr;
		vl::Ptr<IGuiGraphicsEventHandler> settled_handler, closed_handler;
		vl::Ptr<INativeDelay> capture_delay, deadline_delay;
		Clock::time_point deadline = Clock::now() + std::chrono::seconds(5);
		bool scheduled = false, capturing = false, captured = false;
		std::exception_ptr error;

		void Disconnect() {
			if (message) {
				message->ControlSignalTrigerred.Detach(settled_handler);
				message->WindowClosed.Detach(closed_handler);
			}
			settled_handler = nullptr;
			closed_handler = nullptr;
			if (capture_delay)
				capture_delay->Cancel();
			if (deadline_delay)
				deadline_delay->Cancel();
			capture_delay = nullptr;
			deadline_delay = nullptr;
		}
		~CaptureState() { Disconnect(); }
		void Close() {
			if (message)
				SendMessageW(windows::GetWindowsForm(message->GetNativeWindow())->GetWindowHandle(), WM_CLOSE, 0, 0);
		}
	};
	std::shared_ptr<CaptureState> capture;

	GuiWindow *CreateMessageBoxDialog(vl::Ptr<IMessageBoxDialogViewModel> model) override {
		Require(!capture, "Alignment mismatch fixture attempted a second stock message capture");
		auto *message = FakeDialogService::CreateMessageBoxDialog(model);
		capture = std::make_shared<CaptureState>();
		capture->message = message;
		std::weak_ptr<CaptureState> weak = capture;
		capture->closed_handler = message->WindowClosed.AttachLambda([weak](auto *, auto&) {
			if (auto state = weak.lock())
				state->message = nullptr;
		});
		capture->settled_handler = message->ControlSignalTrigerred.AttachLambda([weak](auto *, GuiControlSignalEventArgs& args) {
			if (args.controlSignal != ControlSignal::UpdateFullfilled)
				return;
			auto state = weak.lock();
			if (!state || !state->message || state->scheduled)
				return;
			state->scheduled = true;
			state->capture_delay = GetApplication()->DelayExecuteInMainThread([weak] {
				auto state = weak.lock();
				if (!state || !state->message)
					return;
				state->capturing = true;
				try {
					Require(Clock::now() < state->deadline, "Stock mismatch dialog did not settle within five seconds");
					aegisub::gacui::smoke::CaptureWindow(*state->message, "main-toolbar-align-mismatch.bmp");
					Require(!state->error && Clock::now() < state->deadline, "Stock mismatch capture exceeded its five-second deadline");
					state->captured = true;
					state->deadline_delay->Cancel();
					aegisub::gacui::smoke::OwnedKeyIo input(*state->message);
					input.Run(L"!KeyPress:Enter");
				}
				catch (...) {
					state->error = std::current_exception();
					state->Close();
				}
				state->capturing = false;
			},
																			  0);
		});
		capture->deadline_delay = GetApplication()->DelayExecuteInMainThread([weak] {
			auto state = weak.lock();
			if (!state || !state->message || state->captured)
				return;
			state->error = std::make_exception_ptr(std::runtime_error("Stock mismatch dialog did not settle and capture within five seconds"));
			if (!state->capturing)
				state->Close();
		},
																			 5000);
		return message;
	}

	public:
	int returned = 0;
	INativeWindow *owner = nullptr;
	vl::WString text;
	MessageBoxButtonsOutput ShowMessageBox(INativeWindow *window, vl::WString const& message, vl::WString const& title,
										   MessageBoxButtonsInput buttons, MessageBoxDefaultButton default_button, MessageBoxIcons icon, MessageBoxModalOptions modal) override {
		owner = window;
		text = message;
		auto result = FakeDialogService::ShowMessageBox(window, message, title, buttons, default_button, icon, modal);
		capture->Disconnect();
		if (capture->error)
			std::rethrow_exception(capture->error);
		Require(capture->captured, "Stock mismatch dialog closed without publishing its settled capture");
		++returned;
		return result;
	}
};

constexpr auto InitialText = R"({\an7\pos(30,35)\fs40}MMMM)";
constexpr auto DictionarySuffix = R"(\N{\fs12}😀 café wrng typo wrng)";

void WriteFixtures() {
	std::ofstream subtitles("workspace.ass", std::ios::binary);
	subtitles << R"([Script Info]
ScriptType: v4.00+
PlayResX: 320
PlayResY: 180
LayoutResX: 320
LayoutResY: 180
YCbCr Matrix: TV.601
ScaledBorderAndShadow: yes

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,36,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:00.00,0:00:00.99,Default,,0,0,0,,)"
			  << InitialText << R"(
Dialogue: 0,0:00:01.00,0:00:02.80,Default,,0,0,0,,{\an7\pos(30,110)\fs36\c&H00FF00&}WWW
)";
	Require(static_cast<bool>(subtitles), "Could not write the live-subtitle fixture");
	subtitles.close();
	std::filesystem::copy_file("workspace.ass", "replacement.ass", std::filesystem::copy_options::overwrite_existing);
	{
		std::ifstream input("workspace.ass", std::ios::binary);
		std::ostringstream contents;
		contents << input.rdbuf();
		auto combined = contents.str();
		auto const position = combined.find(InitialText);
		Require(input && position != std::string::npos, "Could not read the combined dictionary fixture source");
		combined.insert(position + std::string_view(InitialText).size(), DictionarySuffix);
		std::ofstream output("combined-input.ass", std::ios::binary);
		output << combined;
		Require(static_cast<bool>(output), "Could not write the combined dictionary fixture");
	}
	std::ofstream video("workspace.y4m", std::ios::binary);
	video << "YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg\n";
	std::string luma(320 * 180, 16);
	std::string chroma(320 * 180 / 2, static_cast<char>(128));
	for (int frame = 0; frame < 75; ++frame) {
		video << "FRAME\n"
			  << luma << chroma;
	}
	Require(static_cast<bool>(video), "Could not write the workspace video fixture");
	std::ofstream audio("toolbar-audio.wav", std::ios::binary);
	auto integer = [&](std::uint32_t value, int bytes) {
		for (int index = 0; index < bytes; ++index)
			audio.put(static_cast<char>(value >> (index * 8)));
	};
	audio << "RIFF";
	integer(36 + 48000, 4);
	audio << "WAVEfmt ";
	integer(16, 4);
	integer(1, 2);
	integer(1, 2);
	integer(8000, 4);
	integer(16000, 4);
	integer(2, 2);
	integer(16, 2);
	audio << "data";
	integer(48000, 4);
	for (int sample = 0; sample < 24000; ++sample)
		integer(sample % 32 < 16 ? 4096 : static_cast<std::uint16_t>(-4096), 2);
	Require(static_cast<bool>(audio), "Could not write the toolbar PCM fixture");
}

std::size_t LitPixels(std::vector<unsigned char> const& pixels) {
	std::size_t count = 0;
	for (std::size_t i = 0; i + 3 < pixels.size(); i += 4) {
		if (pixels[i] > 8 || pixels[i + 1] > 8 || pixels[i + 2] > 8) {
			++count;
		}
	}
	return count;
}

void RequireBlack(std::vector<unsigned char> const& pixels, std::string_view description) {
	Require(!pixels.empty() && pixels.size() % 4 == 0, "Black-frame assertion requires a nonempty RGBA image");
	for (std::size_t offset = 0; offset < pixels.size(); offset += 4) {
		if (pixels[offset] != 0 || pixels[offset + 1] != 0 || pixels[offset + 2] != 0) {
			throw std::runtime_error(std::string(description) + ": pixel " + std::to_string(offset / 4) + " has RGB " + std::to_string(pixels[offset]) + ',' + std::to_string(pixels[offset + 1]) + ',' + std::to_string(pixels[offset + 2]) + " instead of 0,0,0");
		}
	}
}

struct ChoiceScenario {
	std::mutex mutex;
	std::optional<agi::SingleChoiceInteractionRequest> request;
	std::atomic<int> answer{-2};
	void Arm(agi::SingleChoiceInteractionRequest value) {
		std::scoped_lock lock(mutex);
		request = std::move(value);
		answer = -2;
	}
};

std::vector<unsigned char> SourceViewportPixels(std::vector<unsigned char> const& pixels, aegisub::gacui::CompositedVideoSurfaceSnapshot const& surface) {
	auto const& viewport = surface.viewport;
	Require(surface.width > 0 && surface.height > 0 && pixels.size() == static_cast<std::size_t>(surface.width) * surface.height * 4 &&
				viewport.x >= 0 && viewport.y >= 0 && viewport.width > 0 && viewport.height > 0 && viewport.x + viewport.width <= surface.width &&
				viewport.y + viewport.height <= surface.height,
			"Complete source viewport does not lie inside its actual composited RGBA frame");
	std::vector<unsigned char> result;
	result.reserve(static_cast<std::size_t>(viewport.width) * viewport.height * 4);
	auto const first_row = surface.height - viewport.y - viewport.height;
	for (int row = 0; row < viewport.height; ++row) {
		auto const offset = (static_cast<std::size_t>(first_row + row) * surface.width + viewport.x) * 4;
		result.insert(result.end(), pixels.begin() + offset, pixels.begin() + offset + static_cast<std::size_t>(viewport.width) * 4);
	}
	return result;
}

class WorkspaceSmoke {
	std::ofstream report{"workspace-result.txt"};
	MainQueue queue;
	AppRuntime runtime;
	SubtitleDocument document;
	aegisub::gacui::SubtitleLoader loader;
	std::shared_ptr<Dialogs> dialogs = std::make_shared<Dialogs>();
	std::shared_ptr<ChoiceScenario> choice_scenario = std::make_shared<ChoiceScenario>();
	std::shared_ptr<aegisub::gacui::smoke::PlayerControl> player = std::make_shared<aegisub::gacui::smoke::PlayerControl>();
	std::shared_ptr<aegisub::gacui::RowClipboard> clipboard = std::make_shared<aegisub::gacui::smoke::MemoryRowClipboard>();
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<WorkspaceWindow> workspace;
	std::unique_ptr<aegisub::gacui::smoke::OwnedKeyIo> io;
	aegisub::gacui::WorkspaceLayout *layout = nullptr;
	vl::vint subtitle_only_height = 0;
	std::vector<std::string> errors;
	std::vector<unsigned char> initial_pixels;
	aegisub::gacui::CompositedVideoSurfaceSnapshot initial_surface;
	std::size_t capture_sequence = 0;
	std::string failure;
	bool completed = false;
	bool const command_publication_only = [] {
		wchar_t mode[2]{};
		return GetEnvironmentVariableW(L"AEGISUB_GACUI_COMMAND_PUBLICATION_ONLY", mode, 2) == 1 && mode[0] == L'1';
	}();
	bool visual_rail_only = [] { auto mode = std::getenv("AEGISUB_GACUI_VISUAL_RAIL_ONLY"); return mode && std::string_view(mode) == "1"; }();
	bool secondary_sources_only = [] { auto mode = std::getenv("AEGISUB_GACUI_SECONDARY_SOURCES_ONLY"); return mode && std::string_view(mode) == "1"; }();
	bool secondary_style_watch_only = [] { auto mode = std::getenv("AEGISUB_GACUI_SECONDARY_STYLE_WATCH_ONLY"); return mode && std::string_view(mode) == "1"; }();
	Clock::time_point scene_deadline = Clock::now() + std::chrono::seconds(60);
	vl::Ptr<INativeDelay> startup_delay;
	Clock::time_point startup_deadline;

	void Pass(char const *name) {
		report << "PASS " << name << '\n'
			   << std::flush;
	}

	aegisub::gacui::AudioSessionPlayerFactory IsolatedPlayerFactory() {
		return [control = player](agi::AudioProvider *provider) { return std::make_unique<aegisub::gacui::smoke::SilentPlayer>(provider, control); };
	}

	static HDROP MakeNativeFileDrop(std::vector<std::wstring> const& paths) {
		std::wstring names;
		for (auto const& path : paths) {
			names += path;
			names.push_back(L'\0');
		}
		names.push_back(L'\0');
		if (paths.empty())
			names.push_back(L'\0');
		auto memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPFILES) + names.size() * sizeof(wchar_t));
		Require(memory != nullptr, "Could not allocate a native drop payload");
		auto release = agi::make_scope_exit([&] { GlobalFree(memory); });
		auto *drop = static_cast<DROPFILES *>(GlobalLock(memory));
		Require(drop != nullptr, "Could not lock a native drop payload");
		drop->pFiles = sizeof(DROPFILES);
		drop->fWide = TRUE;
		std::memcpy(reinterpret_cast<unsigned char *>(drop) + sizeof(DROPFILES), names.data(), names.size() * sizeof(wchar_t));
		GlobalUnlock(memory);
		release.release();
		return reinterpret_cast<HDROP>(memory);
	}

	void PendingStartupRejectsCompetingInputsAndPreShowDestruction() {
		agi::MRUManager recent("startup-pending-mru.json", "{}");
		recent.Add("Subtitle", "workspace.ass");
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore_mru = agi::make_scope_exit([&] { config::mru = previous_mru; });
		SubtitleDocument pending_document;
		aegisub::gacui::SubtitleLoader pending_loader;
		auto pending_dialogs = std::make_shared<Dialogs>();
		pending_dialogs->open_path = "workspace.ass";
		auto pending_window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		auto const revision = pending_document.Revision();
		auto const error_count = errors.size();
		{
			std::vector<agi::fs::path> startup_paths{"workspace.ass", "replacement.ass", "workspace.y4m", "toolbar-audio.wav"};
			WorkspaceWindow pending(*pending_window, pending_document, pending_loader, pending_dialogs, pending_dialogs, [this](std::exception_ptr const& error) { errors.push_back(Describe(error)); }, aegisub::gacui::AudioSessionSourceFactory{}, IsolatedPlayerFactory(), aegisub::gacui::VideoSessionSourceFactory{}, aegisub::gacui::PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, clipboard, std::shared_ptr<agi::hotkey::Hotkey>{}, std::shared_ptr<agi::BackgroundRunnerFactory>{}, aegisub::gacui::AudioDisplayBackend::Configured, {}, startup_paths);
			startup_paths.clear();
			auto const open = pending.Editor().QueryCommand("subtitle/open");
			auto const indexed = pending.MediaCommands().QueryCommand("recent/subtitle/0");
			Require(!pending.IsAutomationInitialized() && open.exists && !open.enabled && indexed.exists && !indexed.enabled,
					"Pending startup did not reserve the common replacement command boundary before initialization");
			pending.Editor().Open();
			pending.Editor().OpenPath("competing-startup.ass");
			pending.OpenInputs({"competing-project.ass", "workspace.y4m"});
			Require(pending.MediaCommands().Execute("recent/subtitle/0"), "A blocked indexed startup competitor was not consumed");
			auto const handle = windows::GetWindowsForm(pending_window->GetNativeWindow())->GetWindowHandle();
			Require(IsWindow(handle) && (GetWindowLongPtrW(handle, GWL_EXSTYLE) & WS_EX_ACCEPTFILES),
					"The pre-show pending workspace has no registered native drop host");
			auto const drop = MakeNativeFileDrop({L"drop/\u5b57\u5e55 \U0001F3AC.ass", L"drop/competing-startup.ass"});
			SendMessageW(handle, WM_DROPFILES, reinterpret_cast<WPARAM>(drop), 0);
			Require(GlobalFlags(reinterpret_cast<HGLOBAL>(drop)) == GMEM_INVALID_HANDLE,
					"A blocked pre-show native drop retained its transferred payload");
			Require(!pending.Editor().GetInputChoiceDialog() && pending_dialogs->open_requests == 0 && pending_dialogs->discard_requests == 0 &&
						!pending_loader.IsLoading() && !pending.Video().Snapshot().loaded && !pending.Video().Snapshot().opening &&
						!pending.Audio().Snapshot().loaded && !pending.Audio().Snapshot().opening && errors.size() == error_count &&
						!pending_document.HasDocument() && pending_document.Path().empty() && pending_document.Revision() == revision &&
						*recent.Get("Subtitle") == std::vector<agi::fs::path>{"workspace.ass"},
					"A pending startup competitor opened a picker or input choice, started a loader or changed document/MRU state");
		}
		queue.Flush();
		Require(!pending_loader.IsLoading() && !pending_document.HasDocument() && pending_document.Path().empty() &&
					pending_document.Revision() == revision && errors.size() == error_count && pending_dialogs->open_requests == 0 &&
					pending_dialogs->discard_requests == 0 &&
					*recent.Get("Subtitle") == std::vector<agi::fs::path>{"workspace.ass"},
				"Pre-show workspace destruction delivered its pending startup or queued callbacks into the former host");
		Pass("WorkspacePendingStartupRejectsCompetingInputsAndPreShowDestruction");
	}

	void AggregateProjectInputs() {
		auto const old_linked = OPT_GET("App/Auto/Load Linked Files")->GetInt();
		auto const old_auto_audio = OPT_GET("Video/Open Audio")->GetBool();
		auto const old_secondary = OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool();
		auto restore_options = agi::make_scope_exit([&] {
			OPT_SET("App/Auto/Load Linked Files")->SetInt(old_linked);
			OPT_SET("Video/Open Audio")->SetBool(old_auto_audio);
			OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(old_secondary);
		});
		OPT_SET("App/Auto/Load Linked Files")->SetInt(1);
		OPT_SET("Video/Open Audio")->SetBool(true);
		OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(false);
		auto read = [](agi::fs::path const& path) {
			std::ifstream input(path, std::ios::binary);
			Require(static_cast<bool>(input), "Could not read an aggregate fixture");
			std::ostringstream contents;
			contents << input.rdbuf();
			Require(!input.bad(), "Aggregate fixture read failed");
			return contents.str();
		};
		auto write = [](agi::fs::path const& path, std::string const& bytes) {
			std::ofstream output(path, std::ios::binary);
			output << bytes;
			Require(static_cast<bool>(output), "Could not write an aggregate fixture");
		};
		auto absolute = [](agi::fs::path const& path) { return std::filesystem::absolute(path).lexically_normal(); };
		auto const owner_bytes = read("workspace.ass");
		auto chosen_bytes = owner_bytes;
		auto const first_text = chosen_bytes.find(InitialText);
		Require(first_text != std::string::npos, "Aggregate fixture has no first literal event");
		chosen_bytes.replace(first_text, std::string_view(InitialText).size(), "Aggregate chosen primary Ω");
		auto const events = chosen_bytes.find("[Events]");
		Require(events != std::string::npos, "Aggregate fixture has no events section");
		chosen_bytes.insert(events, "[Aegisub Project Garbage]\nVideo File: linked-decoy.y4m\nAudio File: linked-decoy.wav\nTimecodes File: linked-decoy-timecodes.txt\nKeyframes File: linked-decoy-keyframes.log\n\n");
		write("aggregate-owner.ass", owner_bytes);
		write("aggregate-chosen.ass", chosen_bytes);
		for (auto const *path : {"aggregate-video-1.y4m", "aggregate-video-2.y4m"})
			std::filesystem::copy_file("workspace.y4m", path, std::filesystem::copy_options::overwrite_existing);
		for (auto const *path : {"aggregate-audio-1.wav", "aggregate-audio-2.wav"})
			std::filesystem::copy_file("toolbar-audio.wav", path, std::filesystem::copy_options::overwrite_existing);
		for (int index : {1, 2}) {
			std::ostringstream timecodes;
			timecodes << "# timecode format v2\n";
			for (int frame = 0; frame < 75; ++frame)
				timecodes << frame * (index == 1 ? 50 : 60) << '\n';
			write("aggregate-timecodes-" + std::to_string(index) + ".txt", timecodes.str());
		}
		write("aggregate-keyframes-1.log", "# keyframe format v1\nfps 0\n0\n3\n8\n18\n");
		write("aggregate-keyframes-2.log", "# keyframe format v1\nfps 0\n0\n7\n13\n");
		agi::MRUManager recent("aggregate-mru.json", "{}");
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore_mru = agi::make_scope_exit([&] { config::mru = previous_mru; });
		SubtitleDocument input_document;
		aegisub::gacui::SubtitleLoader input_loader;
		auto input_dialogs = std::make_shared<Dialogs>();
		auto input_window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		input_window->SetClientSize(Size(1000, 800));
		std::vector<std::string> input_errors;
		auto input = std::make_unique<WorkspaceWindow>(*input_window, input_document, input_loader, input_dialogs, input_dialogs, [&](std::exception_ptr const& error) { input_errors.push_back(Describe(error)); }, aegisub::gacui::AudioSessionSourceFactory{}, IsolatedPlayerFactory(), aegisub::gacui::VideoSessionSourceFactory{}, aegisub::gacui::PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, clipboard);
		input->SetAutomaticSceneChangeEnabled(true);
		input_window->ShowWithOwner(window.get());
		queue.Until([&] { return input->IsAutomationInitialized() && !input->GetAutomationSession()->Busy(); });
		auto finish = [&] {
			queue.Until([&] {
				return !input->IsInputBusy() && !input_loader.IsLoading() && input->IsAssociatedMediaComplete() && input->IsAutomaticSceneChangeComplete() &&
					   !input->Video().Snapshot().opening && !input->Audio().Snapshot().opening &&
					   !input->GetAutomationSession()->Busy();
			});
			Require(input_window->GetEnabled() && !input->Editor().CommandsBlocked(), "Aggregate completion did not release its live owner");
		};
		auto choose = [&](aegisub::gacui::SingleChoiceDialog& dialog, std::optional<int> selection) {
			Require(dialog.IsOpen() && !input_window->GetEnabled(), "Aggregate choice did not own its native modal boundary");
			auto const handle = windows::GetWindowsForm(dialog.GetWindow()->GetNativeWindow())->GetWindowHandle();
			if (selection)
				dialog.GetChoices()->SetSelected(*selection, true);
			auto *button = selection ? dialog.GetAcceptButton() : dialog.GetCancelButton();
			GuiEventArgs clicked(button->GetBoundsComposition());
			button->Clicked.Execute(clicked);
			auto const deadline = Clock::now() + std::chrono::seconds(2);
			while (IsWindow(handle) && IsWindowVisible(handle) && Clock::now() < deadline) {
				MSG message{};
				if (PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE))
					DispatchMessageW(&message);
				aegisub::gacui::smoke::FlushOwnedWindowTasks(*input_window);
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
			Require(!IsWindow(handle) || !IsWindowVisible(handle), "Aggregate choice close exceeded its fixed deadline");
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*input_window);
		};
		auto records = [&] {
			std::vector<std::string> result;
			auto const *file = input_document.ReadOnlyFile();
			result.reserve(file->Info.size() + file->Styles.size() + file->Events.size());
			for (auto const& info : input_document.ReadOnlyFile()->Info)
				result.push_back(info.GetEntryData());
			for (auto const& style : input_document.ReadOnlyFile()->Styles)
				result.push_back(style.GetEntryData());
			for (auto const& line : input_document.ReadOnlyFile()->Events)
				result.push_back(line.GetEntryData());
			return result;
		};
		input->Editor().OpenPath(absolute("aggregate-owner.ass"));
		Require(input_loader.IsLoading(), "The ordinary subtitle Open did not reserve its reader before returning");
		auto const ordinary_generation = input->InputGeneration();
		auto const ordinary_paths = input->InputPaths();
		auto const ordinary_video_revision = input->Video().Snapshot().open_revision;
		auto const ordinary_audio_revision = input->Audio().Snapshot().open_revision;
		auto const ordinary_recent = *recent.Get("Subtitle");
		input->OpenInputs({"aggregate-video-2.y4m", "aggregate-audio-2.wav"});
		Require(input_loader.IsLoading() && input->InputGeneration() == ordinary_generation && input->InputPaths() == ordinary_paths &&
					!input->IsInputBusy() && !input->Editor().GetInputChoiceDialog() && !input->GetInputDestinationDialog() &&
					input->Video().Snapshot().open_revision == ordinary_video_revision && input->Audio().Snapshot().open_revision == ordinary_audio_revision &&
					*recent.Get("Subtitle") == ordinary_recent,
				"An aggregate request acquired an owner or media while an ordinary subtitle reader was pending");
		queue.Until([&] { return !input_loader.IsLoading() && input->IsAssociatedMediaComplete(); });
		queue.Flush();
		Require(input_document.Path() == absolute("aggregate-owner.ass") && !input->IsInputBusy() && input->InputGeneration() == ordinary_generation &&
					input->InputPaths() == ordinary_paths && input->Video().Snapshot().open_revision == ordinary_video_revision &&
					input->Audio().Snapshot().open_revision == ordinary_audio_revision && !input->Video().Snapshot().loaded && !input->Audio().Snapshot().loaded &&
					recent.GetEntry("Subtitle", 0) == absolute("aggregate-owner.ass"),
				"A rejected aggregate request replayed after the ordinary subtitle reader completed");
		auto const before_revision = input_document.Revision();
		auto const before_records = records();
		auto const before_recent = *recent.Get("Subtitle");
		std::vector<agi::fs::path> batch{"aggregate-owner.ass", "aggregate-chosen.ass", "aggregate-chosen.ass", "aggregate-video-1.y4m", "aggregate-video-2.y4m",
										 "aggregate-audio-1.wav", "aggregate-audio-2.wav", "aggregate-timecodes-1.txt", "aggregate-timecodes-2.txt", "aggregate-keyframes-1.log", "aggregate-keyframes-2.log"};
		input->OpenInputs(batch);
		batch.assign(2, "competing-project.ass");
		auto *candidates = input->Editor().GetInputChoiceDialog();
		Require(candidates && candidates->IsOpen() && input->IsInputBusy() && !input_loader.IsLoading() &&
					input_document.Revision() == before_revision && records() == before_records && *recent.Get("Subtitle") == before_recent &&
					!input->Video().Snapshot().loaded && !input->Audio().Snapshot().loaded,
				"Aggregate classification or candidate selection mutated an owner before its shared reader");
		std::array<std::string, 3> const labels{"aggregate-owner.ass", "aggregate-chosen.ass", "aggregate-chosen.ass"};
		Require(candidates->GetChoices()->GetItems().Count() == 3, "Aggregate subtitle candidates lost order or duplicate paths");
		for (vl::vint index = 0; index < 3; ++index)
			Require(FromGac(candidates->GetChoices()->GetItems().Get(index)->GetText()) == labels[index], "Aggregate chooser did not retain its owned literal candidates");
		input->OpenInputs({"aggregate-owner.ass", "aggregate-video-2.y4m"});
		choose(*candidates, 1);
		queue.Until([&] { return input->Video().Snapshot().opening; });
		auto const opening_revision = input->Video().Snapshot().open_revision;
		Require(input->IsInputBusy() && !input->IsAssociatedMediaComplete() && !input_loader.IsLoading() &&
					input_document.Path() == absolute("aggregate-chosen.ass"),
				"The resource-opening phase released aggregate ownership before the accepted video completed");
		input->OpenInputs({"aggregate-owner.ass", "aggregate-video-2.y4m"});
		auto *remaining_choice = input->Editor().GetInputChoiceDialog();
		Require(input->IsInputBusy() && input->Video().Snapshot().open_revision == opening_revision &&
					!input_loader.IsLoading() && (!remaining_choice || !remaining_choice->IsOpen()),
				"A competing resource-phase request superseded the reserved aggregate owner");
		finish();
		auto const& first_video = input->Video().Snapshot();
		{
			std::ofstream trace("workspace-aggregate-first-state.tsv");
			trace << "field	actual	expected\n";
			auto scalar = [&](std::string_view name, auto const& actual, auto const& expected) { trace << name << '	' << actual << '	' << expected << '\n'; };
			auto text = [&](std::string_view name, std::string const& actual, std::string const& expected) {
				trace << name << '	' << std::quoted(actual) << '	' << std::quoted(expected) << '\n';
			};
			text("document.path", agi::fs::PathToString(input_document.Path()), agi::fs::PathToString(absolute("aggregate-chosen.ass")));
			scalar("document.rows", input_document.RowCount(), 2);
			scalar("document.modified", input_document.IsModified(), false);
			scalar("document.can_undo", input_document.CanUndo(), false);
			scalar("document.can_redo", input_document.CanRedo(), false);
			scalar("document.revision", input_document.Revision(), input_document.CommittedRevision());
			text("editor.body", FromGac(input->Editor().GetTextEditor()->GetText()), "Aggregate chosen primary Ω");
			std::size_t row = 0;
			for (auto const& line : input_document.ReadOnlyFile()->Events) {
				auto const expected = row == 0 ? std::string("Aggregate chosen primary Ω") : std::string(R"({\an7\pos(30,110)\fs36\c&H00FF00&}WWW)");
				text("event.text." + std::to_string(row), line.Text, expected);
				trace << "event.entry." << row++ << '	' << std::quoted(line.GetEntryData()) << '	' << "source fixture event" << '\n';
			}
			for (auto const& info : input_document.ReadOnlyFile()->Info)
				trace << "document.info	" << std::quoted(info.GetEntryData()) << '	' << "source fixture info" << '\n';
			for (auto const& style : input_document.ReadOnlyFile()->Styles)
				trace << "document.style	" << std::quoted(style.GetEntryData()) << '	' << "source fixture style" << '\n';
			scalar("video.loaded", first_video.loaded, true);
			scalar("video.open_revision", first_video.open_revision, opening_revision);
			text("video.path", agi::fs::PathToString(first_video.path), agi::fs::PathToString(absolute("aggregate-video-1.y4m")));
			scalar("video.frame_count", first_video.frame_count, 75);
			text("video.timecodes", agi::fs::PathToString(first_video.timecodes_file), agi::fs::PathToString(absolute("aggregate-timecodes-1.txt")));
			scalar("video.timecodes_loaded", first_video.summary.timecodes.IsLoaded(), true);
			scalar("video.time_at_frame_2", first_video.summary.timecodes.IsLoaded() ? first_video.summary.timecodes.TimeAtFrame(2) : -1, 100);
			text("video.keyframes_path", agi::fs::PathToString(first_video.keyframes_file), agi::fs::PathToString(absolute("aggregate-keyframes-1.log")));
			trace << "video.keyframes	";
			for (auto frame : first_video.summary.keyframes)
				trace << frame << ',';
			trace << "	0,3,8,18,\n";
			auto const& first_audio = input->Audio().Snapshot();
			scalar("audio.loaded", first_audio.loaded, true);
			text("audio.path", agi::fs::PathToString(first_audio.path), agi::fs::PathToString(absolute("aggregate-audio-1.wav")));
			scalar("audio.sample_rate", first_audio.sample_rate, 32000);
			scalar("audio.total_samples", first_audio.total_samples, 96000);
			auto const& subtitle_recent = *recent.Get("Subtitle");
			text("mru.subtitle.first", subtitle_recent.empty() ? "<empty>" : agi::fs::PathToString(subtitle_recent.front()), agi::fs::PathToString(absolute("aggregate-chosen.ass")));
			for (auto const& path : subtitle_recent)
				trace << "mru.subtitle.entry	" << std::quoted(agi::fs::PathToString(path)) << '\n';
			scalar("errors.count", input_errors.size(), 0);
			for (auto const& message : input_errors)
				trace << "error	" << std::quoted(message) << '\n';
			scalar("input.busy", input->IsInputBusy(), false);
			scalar("associated.complete", input->IsAssociatedMediaComplete(), true);
			scalar("automatic_scenechange.complete", input->IsAutomaticSceneChangeComplete(), true);
			scalar("chosen_source_bytes_preserved", read("aggregate-chosen.ass") == chosen_bytes, true);
			trace.close();
			Require(static_cast<bool>(trace), "Could not retain the aggregate first-state diagnostic");
		}
		Require(input_document.Path() == absolute("aggregate-chosen.ass") && input_document.RowCount() == 2 &&
					input_document.ReadOnlyFile()->Events.front().Text == "Aggregate chosen primary Ω" &&
					input_document.ReadOnlyFile()->Events.back().Text == R"({\an7\pos(30,110)\fs36\c&H00FF00&}WWW)" &&
					!input_document.IsModified() && !input_document.CanUndo() && !input_document.CanRedo() &&
					first_video.loaded && first_video.open_revision == opening_revision && first_video.path == absolute("aggregate-video-1.y4m") && first_video.frame_count == 75 &&
					first_video.timecodes_file == absolute("aggregate-timecodes-1.txt") && first_video.summary.timecodes.TimeAtFrame(2) == 100 &&
					first_video.keyframes_file == absolute("aggregate-keyframes-1.log") && first_video.summary.keyframes == std::vector<int>({0, 3, 8, 18}) &&
					input->Audio().Snapshot().loaded && input->Audio().Snapshot().path == absolute("aggregate-audio-1.wav") &&
					input->Audio().Snapshot().sample_rate == 32000 && input->Audio().Snapshot().total_samples == 96000 && input_errors.empty() &&
					recent.GetEntry("Subtitle", 0) == absolute("aggregate-chosen.ass"),
				"Aggregate explicit first-of-kind resources lost to linked files, auto audio, a busy replay or partial subtitle adoption");
		queue.Flush();
		Require(!input->IsInputBusy() && input_document.Path() == absolute("aggregate-chosen.ass") &&
					input->Video().Snapshot().path == absolute("aggregate-video-1.y4m") && read("aggregate-chosen.ass") == chosen_bytes,
				"A consumed aggregate competitor replayed after completion or rewrote its subtitle source");
		Pass("WorkspaceAggregateExplicitProjectOverridesLinkedMediaAndRejectsBusyReplay");

		auto const stable_video_revision = input->Video().Snapshot().open_revision;
		auto const stable_audio_revision = input->Audio().Snapshot().open_revision;
		auto const stable_recent = *recent.Get("Subtitle");
		auto const stable_discard = input_dialogs->discard_requests;
		auto require_stale_media_retained = [&] {
			Require(input->Video().Snapshot().open_revision == stable_video_revision && input->Video().Snapshot().path == absolute("aggregate-video-1.y4m") &&
						input->Audio().Snapshot().open_revision == stable_audio_revision && input->Audio().Snapshot().path == absolute("aggregate-audio-1.wav") &&
						input->Video().Snapshot().timecodes_file == absolute("aggregate-timecodes-1.txt") &&
						input->Video().Snapshot().keyframes_file == absolute("aggregate-keyframes-1.log") &&
						*recent.Get("Subtitle") == stable_recent && input_dialogs->discard_requests == stable_discard && input_errors.empty() &&
						read("aggregate-chosen.ass") == chosen_bytes && read("aggregate-owner.ass") == owner_bytes,
					"A stale aggregate selection applied old explicit media, prompted dirty or changed MRU/source bytes");
		};
		input->OpenInputs({"aggregate-owner.ass", "aggregate-chosen.ass", "aggregate-video-2.y4m", "aggregate-audio-2.wav"});
		candidates = input->Editor().GetInputChoiceDialog();
		Require(candidates && candidates->IsOpen(), "The stale candidate witness did not reach its owned selection boundary");
		Require(input_document.ApplyText("New owner during aggregate candidate selection Ω"), "Could not advance the owner revision during candidate selection");
		auto const candidate_revision = input_document.Revision();
		auto const candidate_records = records();
		choose(*candidates, 0);
		finish();
		Require(input_document.Revision() == candidate_revision && input_document.Path() == absolute("aggregate-chosen.ass") && records() == candidate_records,
				"A stale candidate result replaced the new primary document revision");
		require_stale_media_retained();
		OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(true);
		input->OpenInputs({"aggregate-owner.ass", "aggregate-video-2.y4m", "aggregate-audio-2.wav"});
		auto *stale_destination = input->GetInputDestinationDialog();
		Require(stale_destination && stale_destination->IsOpen(), "The stale destination witness did not reach its owned destination boundary");
		Require(input_document.ApplyText("New owner during aggregate destination selection Ω"), "Could not advance the owner revision during destination selection");
		auto const destination_revision = input_document.Revision();
		auto const destination_records = records();
		choose(*stale_destination, 0);
		finish();
		Require(input_document.Revision() == destination_revision && input_document.Path() == absolute("aggregate-chosen.ass") && records() == destination_records,
				"A stale destination result replaced the new primary document revision");
		require_stale_media_retained();
		OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(false);

		Require(input_document.ApplyText("Retained dirty aggregate owner Ω"), "Could not dirty the aggregate cancellation owner");
		input->Editor().GetTextEditor()->SetCaret(TextPos(0, 8), TextPos(0, 2));
		input->Editor().GetStartEditor()->SetText(L"aggregate timing draft");
		auto const dirty_revision = input_document.Revision(), dirty_committed = input_document.CommittedRevision();
		auto const dirty_records = records();
		auto const dirty_recent = *recent.Get("Subtitle");
		auto const dirty_rows = input_document.SelectedRows();
		auto const dirty_active = input_document.ActiveRow();
		auto retained = [&] {
			Require(input_document.Path() == absolute("aggregate-chosen.ass") && input_document.Revision() == dirty_revision &&
						input_document.CommittedRevision() == dirty_committed && records() == dirty_records && input_document.IsModified() &&
						input_document.CanUndo() && !input_document.CanRedo() && input_document.SelectedRows() == dirty_rows && input_document.ActiveRow() == dirty_active &&
						input->Editor().HasDraft() && input->Editor().GetStartEditor()->GetText() == L"aggregate timing draft" &&
						input->Editor().GetTextEditor()->GetCaretBegin() == TextPos(0, 8) && input->Editor().GetTextEditor()->GetCaretEnd() == TextPos(0, 2) &&
						*recent.Get("Subtitle") == dirty_recent && read("aggregate-chosen.ass") == chosen_bytes && read("aggregate-owner.ass") == owner_bytes,
					"An unadopted aggregate subtitle changed full primary contents, history, draft, native caret, MRU or source bytes");
		};
		auto const discard_before = input_dialogs->discard_requests;
		input_dialogs->decisions.push_back(agi::InteractionResult::Cancel);
		input->OpenInputs({"aggregate-owner.ass", "aggregate-video-2.y4m", "aggregate-audio-2.wav"});
		finish();
		retained();
		Require(input_dialogs->discard_requests == discard_before + 1 && input->Video().Snapshot().path == absolute("aggregate-video-2.y4m") &&
					input->Audio().Snapshot().path == absolute("aggregate-audio-2.wav"),
				"Dirty Cancel did not skip only the subtitle while allowing independent explicit media");
		input->OpenInputs({"aggregate-owner.ass", "aggregate-chosen.ass", "aggregate-audio-1.wav"});
		candidates = input->Editor().GetInputChoiceDialog();
		Require(candidates && candidates->IsOpen() && input_dialogs->discard_requests == discard_before + 1,
				"Aggregate candidate selection prompted for dirty changes before choosing a subtitle");
		choose(*candidates, std::nullopt);
		finish();
		retained();
		Require(input->Audio().Snapshot().path == absolute("aggregate-audio-1.wav") && input_dialogs->discard_requests == discard_before + 1,
				"Candidate Cancel did not preserve the primary owner and continue independent audio");
		OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(true);
		input->OpenInputs({"aggregate-owner.ass", "aggregate-audio-2.wav"});
		auto *destination = input->GetInputDestinationDialog();
		Require(destination && destination->IsOpen() && destination->GetChoices()->GetItems().Count() == 2 &&
					FromGac(destination->GetChoices()->GetItems().Get(0)->GetText()) == "Main subtitles" &&
					FromGac(destination->GetChoices()->GetItems().Get(1)->GetText()) == "Secondary subtitles" &&
					destination->GetChoices()->GetSelectedItemIndex() == 0 && input_dialogs->discard_requests == discard_before + 1,
				"Aggregate destination did not expose an explicit main/secondary choice before dirty confirmation");
		choose(*destination, std::nullopt);
		finish();
		retained();
		Require(input->Audio().Snapshot().path == absolute("aggregate-audio-2.wav") && input_errors.empty() &&
					input_dialogs->discard_requests == discard_before + 1,
				"Destination Cancel changed the main owner, prompted dirty or discarded independent audio");
		Pass("WorkspaceAggregateSubtitleAndDestinationCancelPreserveOwnerAndLoadIndependentMedia");

		OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(false);
		auto const accepted_video = input->Video().Snapshot().path;
		auto const accepted_video_revision = input->Video().Snapshot().open_revision;
		auto const accepted_video_generation = input->Video().Snapshot().source_generation;
		auto const accepted_timecodes = input->Video().Snapshot().timecodes_file;
		auto const accepted_keyframes = input->Video().Snapshot().keyframes_file;
		auto const accepted_timing = input->Video().Snapshot().summary.timecodes.TimeAtFrame(2);
		auto const error_count = input_errors.size();
		input->OpenInputs({"missing-aggregate-video.y4m", "aggregate-audio-1.wav", "aggregate-timecodes-2.txt", "aggregate-keyframes-2.log"});
		finish();
		retained();
		auto const& failed_video = input->Video().Snapshot();
		{
			std::ofstream trace("workspace-aggregate-failed-video-state.tsv");
			trace << "field\tactual\texpected\n"
				  << "errors.count\t" << input_errors.size() << '\t' << error_count << '\n'
				  << "video.last_open.kind\t" << static_cast<int>(failed_video.last_open.kind) << '\t' << static_cast<int>(aegisub::media_open::MediaKind::Video) << '\n'
				  << "video.last_open.status\t" << static_cast<int>(failed_video.last_open.status) << '\t' << static_cast<int>(aegisub::media_open::OpenStatus::FileNotFound) << '\n'
				  << "video.last_open.opened\t" << failed_video.last_open.opened << "\t0\n"
				  << "video.last_open.error\t" << std::quoted(failed_video.last_open.error) << "\tnonempty\n"
				  << "video.open_revision\t" << failed_video.open_revision << '\t' << accepted_video_revision + 1 << '\n'
				  << "video.source_generation\t" << failed_video.source_generation << '\t' << accepted_video_generation << '\n'
				  << "video.path\t" << std::quoted(agi::fs::PathToString(failed_video.path)) << '\t' << std::quoted(agi::fs::PathToString(accepted_video)) << '\n'
				  << "video.timecodes\t" << std::quoted(agi::fs::PathToString(failed_video.timecodes_file)) << '\t' << std::quoted(agi::fs::PathToString(accepted_timecodes)) << '\n'
				  << "video.keyframes\t" << std::quoted(agi::fs::PathToString(failed_video.keyframes_file)) << '\t' << std::quoted(agi::fs::PathToString(accepted_keyframes)) << '\n'
				  << "audio.path\t" << std::quoted(agi::fs::PathToString(input->Audio().Snapshot().path)) << '\t' << std::quoted(agi::fs::PathToString(absolute("aggregate-audio-1.wav"))) << '\n';
			trace.close();
			Require(static_cast<bool>(trace), "Could not retain the aggregate failed-video diagnostic");
		}
		Require(input_errors.size() == error_count && failed_video.last_open.kind == aegisub::media_open::MediaKind::Video &&
					failed_video.last_open.status == aegisub::media_open::OpenStatus::FileNotFound && !failed_video.last_open.opened && !failed_video.last_open.error.empty() &&
					failed_video.open_revision == accepted_video_revision + 1 && failed_video.source_generation == accepted_video_generation && input->Video().Snapshot().loaded &&
					input->Video().Snapshot().path == accepted_video && input->Video().Snapshot().timecodes_file == accepted_timecodes &&
					input->Video().Snapshot().keyframes_file == accepted_keyframes && input->Video().Snapshot().summary.timecodes.TimeAtFrame(2) == accepted_timing &&
					input->Audio().Snapshot().loaded && input->Audio().Snapshot().path == absolute("aggregate-audio-1.wav"),
				"A failed explicit video rebound its dependent timeline inputs to an old provider or dropped independent audio");
		Pass("WorkspaceAggregateFailedVideoSkipsDependentTimelineAndLoadsIndependentAudio");
		input_loader.CancelAndWait();
		input.reset();
		queue.Flush();
		input_window->Close();
	}

	void PendingSecondaryResourcesTeardown() {
		auto const old_linked = OPT_GET("App/Auto/Load Linked Files")->GetInt();
		auto const old_auto_audio = OPT_GET("Video/Open Audio")->GetBool();
		auto const old_secondary = OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool();
		auto restore_options = agi::make_scope_exit([&] {
			OPT_SET("App/Auto/Load Linked Files")->SetInt(old_linked);
			OPT_SET("Video/Open Audio")->SetBool(old_auto_audio);
			OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(old_secondary);
		});
		OPT_SET("App/Auto/Load Linked Files")->SetInt(0);
		OPT_SET("Video/Open Audio")->SetBool(false);
		OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(true);
		auto read = [](agi::fs::path const& path) {
			std::ifstream source(path, std::ios::binary);
			Require(static_cast<bool>(source), "Could not read a pending-secondary teardown artifact");
			std::ostringstream bytes;
			bytes << source.rdbuf();
			Require(!source.bad(), "Pending-secondary teardown artifact read failed");
			return bytes.str();
		};
		std::filesystem::copy_file("replacement.ass", "pending-secondary-teardown.ass", std::filesystem::copy_options::overwrite_existing);
		std::filesystem::copy_file("workspace.y4m", "pending-secondary-teardown.y4m", std::filesystem::copy_options::overwrite_existing);
		auto const primary_bytes = read("workspace.ass");
		auto const secondary_bytes = read("pending-secondary-teardown.ass");
		auto const video_bytes = read("pending-secondary-teardown.y4m");
		auto const expected_video = std::filesystem::absolute("pending-secondary-teardown.y4m").lexically_normal();
		struct ResourceGate {
			std::mutex mutex;
			std::condition_variable changed;
			Clock::time_point deadline;
			int entered = 0;
			int exited = 0;
			bool cancelled = false;
			bool timed_out = false;
			agi::fs::path path;
		};
		auto gate = std::make_shared<ResourceGate>();
		auto factory_owner = std::make_shared<int>(0);
		auto const weak_factory_owner = std::weak_ptr<int>(factory_owner);
		aegisub::gacui::VideoSessionSourceFactory source_factory = [gate, factory_owner](auto const& request, agi::BackgroundRunner *runner, std::shared_ptr<agi::SingleChoiceInteractionSink> choices) {
			Require(factory_owner && runner, "The resource worker lost its owned factory or progress runner");
			auto exited = agi::make_scope_exit([&] {
				std::scoped_lock lock(gate->mutex);
				++gate->exited;
			});
			auto source = VideoProviderFactory::GetProviderWithPreferred(request.path, request.color_matrix, request.preferred_provider.value_or(""), runner, std::move(choices));
			Require(static_cast<bool>(source), "The gated resource did not construct its real video provider");
			runner->Run([&](agi::ProgressSink *progress) {
				progress->SetMessage("Pending-secondary resource teardown witness");
				std::unique_lock lock(gate->mutex);
				gate->path = request.path;
				++gate->entered;
				gate->changed.notify_all();
				while (!progress->IsCancelled() && Clock::now() < gate->deadline)
					gate->changed.wait_until(lock, std::min(gate->deadline, Clock::now() + std::chrono::milliseconds(5)));
				gate->cancelled = progress->IsCancelled();
				gate->timed_out = !gate->cancelled;
				Require(gate->cancelled, "The pending resource did not receive teardown cancellation before its deadline");
			});
			return source;
		};
		factory_owner.reset();
		agi::MRUManager recent("pending-secondary-teardown-mru.json", "{}");
		recent.Add("Subtitle", "workspace.ass");
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore_mru = agi::make_scope_exit([&] { config::mru = previous_mru; });
		SubtitleDocument input_document;
		input_document.Load("workspace.ass");
		aegisub::gacui::SubtitleLoader input_loader;
		auto input_dialogs = std::make_shared<Dialogs>();
		std::vector<std::string> input_errors;
		auto input_window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		input_window->SetClientSize(Size(1000, 800));
		auto input = std::make_unique<WorkspaceWindow>(*input_window, input_document, input_loader, input_dialogs, input_dialogs, [&](std::exception_ptr const& error) {
			auto message = Describe(error);
			std::ofstream trace("pending-secondary-errors.txt", std::ios::app);
			trace << message << '\n';
			Require(static_cast<bool>(trace), "Could not retain a pending-secondary diagnostic");
			input_errors.push_back(std::move(message)); }, aegisub::gacui::AudioSessionSourceFactory{}, IsolatedPlayerFactory(), std::move(source_factory), aegisub::gacui::PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, clipboard);
		source_factory = {};
		auto cleanup = agi::make_scope_exit([&] {
			input_loader.CancelAndWait();
			input.reset();
			input_window.reset();
		});
		input_window->ShowWithOwner(window.get());
		queue.Until([&] { return input->IsAutomationInitialized() && !input->GetAutomationSession()->Busy() && input->IsAssociatedMediaComplete(); });
		Require(input_document.ApplyText("Dirty primary retained through pending secondary teardown Ω"), "Could not dirty the resource teardown owner");
		input->Editor().GetTextEditor()->SetCaret(TextPos(0, 9), TextPos(0, 2));
		input->Editor().GetStartEditor()->SetText(L"pending secondary timing draft");
		auto snapshot = [&](agi::fs::path const& path) {
			WriteAssFileForCore(input_document.ReadOnlyFile(), path, {}, "UTF-8",
								AssWriteOptions{.write_project_garbage = true, .write_ui_state = true, .write_extradata = true});
			return read(path);
		};
		auto const owner_snapshot = snapshot("pending-secondary-primary-before.ass");
		auto const owner_path = input_document.Path();
		auto const owner_revision = input_document.Revision();
		auto const owner_committed = input_document.CommittedRevision();
		auto const owner_active = input_document.ActiveRow();
		auto const owner_anchor = input_document.AnchorRow();
		auto const owner_rows = input_document.SelectedRows();
		auto const owner_recent = *recent.Get("Subtitle");
		auto retained = [&] {
			Require(input_document.Path() == owner_path && input_document.Revision() == owner_revision &&
						input_document.CommittedRevision() == owner_committed && input_document.IsModified() && input_document.CanUndo() && !input_document.CanRedo() &&
						input_document.ActiveRow() == owner_active && input_document.AnchorRow() == owner_anchor && input_document.SelectedRows() == owner_rows &&
						snapshot("pending-secondary-primary-after.ass") == owner_snapshot && *recent.Get("Subtitle") == owner_recent &&
						read("workspace.ass") == primary_bytes && read("pending-secondary-teardown.ass") == secondary_bytes && read("pending-secondary-teardown.y4m") == video_bytes &&
						input_dialogs->open_requests == 0 && input_dialogs->save_requests == 0 && input_dialogs->discard_requests == 0 && input_errors.empty(),
					"Pending-secondary resource teardown changed primary contents/history/selection, MRU, source bytes or delivered a late error/prompt");
		};
		auto const deadline = Clock::now() + std::chrono::seconds(20);
		gate->deadline = deadline;
		auto const& secondary = input->SecondarySubtitles();
		auto const current_secondary_revision = secondary.Snapshot().source_revision;
		Require(secondary.IsFollowingCurrentScript() && secondary.Document() == &input_document && current_secondary_revision != 0,
				"Pending-secondary teardown did not start with the borrowed Current Script source");
		input->OpenInputs({"pending-secondary-teardown.ass", "pending-secondary-teardown.y4m"});
		auto *destination = input->GetInputDestinationDialog();
		Require(destination && destination->IsOpen() && !input_window->GetEnabled(), "The teardown witness did not reach its owned subtitle destination choice");
		auto const destination_handle = windows::GetWindowsForm(destination->GetWindow()->GetNativeWindow())->GetWindowHandle();
		destination->GetChoices()->SetSelected(1, true);
		GuiEventArgs accepted(destination->GetAcceptButton()->GetBoundsComposition());
		destination->GetAcceptButton()->Clicked.Execute(accepted);
		while (IsWindow(destination_handle) && IsWindowVisible(destination_handle) && Clock::now() < deadline) {
			MSG message{};
			if (PeekMessageW(&message, destination_handle, WM_CLOSE, WM_CLOSE, PM_REMOVE))
				DispatchMessageW(&message);
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*input_window);
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
		Require(!IsWindow(destination_handle) || !IsWindowVisible(destination_handle), "The teardown destination choice exceeded its total deadline");
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*input_window);
		queue.Until([&] { return !input_loader.IsLoading() && input->Video().Snapshot().opening; }, deadline);
		{
			std::unique_lock lock(gate->mutex);
			Require(gate->changed.wait_until(lock, deadline, [&] { return gate->entered != 0; }), "The teardown resource factory did not enter before its total deadline");
			Require(gate->entered == 1 && gate->exited == 0 && gate->path == expected_video && !gate->cancelled && !gate->timed_out,
					"The teardown witness did not retain exactly one live resource operation");
		}
		Require(input->IsInputBusy() && !input->IsAssociatedMediaComplete() && input->Video().Snapshot().opening_path == expected_video &&
					input_window->GetEnabled() && !input_loader.IsLoading() &&
					input->Editor().HasDraft() && input->Editor().GetStartEditor()->GetText() == L"pending secondary timing draft" &&
					input->Editor().GetTextEditor()->GetCaretBegin() == TextPos(0, 9) && input->Editor().GetTextEditor()->GetCaretEnd() == TextPos(0, 2),
				"The live Resources phase lost its aggregate owner or changed the primary draft/caret");
		Require(secondary.IsFollowingCurrentScript() && secondary.Document() == &input_document &&
					secondary.Snapshot().source_revision == current_secondary_revision,
				"The pending resource open replaced or republished the Current Script secondary source");
		retained();
		auto const handle = windows::GetWindowsForm(input_window->GetNativeWindow())->GetWindowHandle();
		Require(IsWindow(handle) && (GetWindowLongPtrW(handle, GWL_EXSTYLE) & WS_EX_ACCEPTFILES), "The teardown witness lost its owned native input host");
		input.reset();
		{
			std::scoped_lock lock(gate->mutex);
			Require(gate->entered == 1 && gate->cancelled && !gate->timed_out && gate->exited == 1 && Clock::now() < deadline,
					"Workspace teardown did not cancel and join exactly one resource worker within its original deadline");
		}
		Require(weak_factory_owner.expired() && IsWindow(handle) && !(GetWindowLongPtrW(handle, GWL_EXSTYLE) & WS_EX_ACCEPTFILES),
				"Workspace teardown retained a factory owner or its native drop registration");
		queue.Flush();
		retained();
		Require(input_document.ApplyText("Borrowed owner remains editable after pending secondary teardown Ω"), "The borrowed primary did not survive pending resource teardown");
		auto const edited_snapshot = snapshot("pending-secondary-edited-before.ass");
		auto const edited_revision = input_document.Revision();
		auto const edited_committed = input_document.CommittedRevision();
		auto const edited_active = input_document.ActiveRow();
		auto const edited_anchor = input_document.AnchorRow();
		auto const edited_rows = input_document.SelectedRows();
		queue.Flush();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		queue.Flush();
		Require(input_document.Path() == owner_path && edited_revision > owner_revision && input_document.Revision() == edited_revision &&
					input_document.CommittedRevision() == edited_committed && input_document.ActiveRow() == edited_active &&
					input_document.AnchorRow() == edited_anchor && input_document.SelectedRows() == edited_rows &&
					snapshot("pending-secondary-edited-after.ass") == edited_snapshot &&
					input_document.ActiveText() == "Borrowed owner remains editable after pending secondary teardown Ω" &&
					input_errors.empty() && *recent.Get("Subtitle") == owner_recent && read("workspace.ass") == primary_bytes && read("pending-secondary-teardown.ass") == secondary_bytes,
				"Late resource work or a detached document listener published after workspace destruction");
		input_window.reset();
		Require(!IsWindow(handle), "The pending resource teardown left its owned native window alive");
		cleanup.release();
		Pass("WorkspacePendingSecondaryResourcesTeardownCancelsWorkerAndRejectsLateWork");
	}

	void NativeFileDropOwnershipAndDelivery() {
		using aegisub::gacui::NativeFileDropTarget;
		static_assert(!std::is_copy_constructible_v<NativeFileDropTarget> && !std::is_copy_assignable_v<NativeFileDropTarget>);
		auto host = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		auto const handle = windows::GetWindowsForm(host->GetNativeWindow())->GetWindowHandle();
		Require(IsWindow(handle) && !(GetWindowLongPtrW(handle, GWL_EXSTYLE) & WS_EX_ACCEPTFILES),
				"The isolated native drop host is missing or already registered");
		std::vector<std::vector<agi::fs::path>> deliveries;
		std::vector<std::string> drop_errors;
		std::vector<bool> released_before_delivery;
		std::vector<bool> released_before_error;
		HDROP in_flight = nullptr;
		bool throw_from_delivery = false;
		{
			NativeFileDropTarget target(*host, [&](std::vector<agi::fs::path> paths) {
				released_before_delivery.push_back(GlobalFlags(reinterpret_cast<HGLOBAL>(in_flight)) == GMEM_INVALID_HANDLE);
				deliveries.push_back(std::move(paths));
				if (throw_from_delivery)
					throw std::runtime_error("native-drop-callback-failure"); }, [&](std::exception_ptr const& error) {
				released_before_error.push_back(GlobalFlags(reinterpret_cast<HGLOBAL>(in_flight)) == GMEM_INVALID_HANDLE);
				drop_errors.push_back(Describe(error)); });
			Require(GetWindowLongPtrW(handle, GWL_EXSTYLE) & WS_EX_ACCEPTFILES, "The live adapter did not accept native file drops");
			std::vector<std::wstring> const names{
				L"drop/\u5b57\u5e55 \U0001F3AC.ass", L"drop/audio \u00e9.wav", L"drop/\u5b57\u5e55 \U0001F3AC.ass", L"drop/" + std::wstring(360, L'x') + L".mkv"};
			in_flight = MakeNativeFileDrop(names);
			SendMessageW(handle, WM_DROPFILES, reinterpret_cast<WPARAM>(in_flight), 0);
			std::vector<agi::fs::path> expected;
			expected.reserve(names.size());
			for (auto const& name : names)
				expected.emplace_back(name);
			Require(deliveries == std::vector<std::vector<agi::fs::path>>{expected} && drop_errors.empty() &&
						released_before_delivery == std::vector<bool>{true},
					"Native drop delivery lost Unicode, order, duplicates, long filenames or payload ownership");
			Pass("NativeFileDropUnicodeOrderDuplicatesAndReleaseBeforeDelivery");

			in_flight = MakeNativeFileDrop({});
			SendMessageW(handle, WM_DROPFILES, reinterpret_cast<WPARAM>(in_flight), 0);
			Require(deliveries.size() == 2 && deliveries.back().empty() && drop_errors.empty() &&
						released_before_delivery == std::vector<bool>({true, true}),
					"An empty native drop was not delivered exactly once as an owned empty list");
			Pass("NativeFileDropEmptyPayloadDeliveredAndReleased");

			throw_from_delivery = true;
			in_flight = MakeNativeFileDrop({L"drop/callback-error.ass"});
			SendMessageW(handle, WM_DROPFILES, reinterpret_cast<WPARAM>(in_flight), 0);
			Require(deliveries.size() == 3 && deliveries.back() == std::vector<agi::fs::path>{"drop/callback-error.ass"} &&
						drop_errors == std::vector<std::string>{"native-drop-callback-failure"} &&
						released_before_delivery == std::vector<bool>({true, true, true}) && released_before_error == std::vector<bool>{true},
					"A native drop callback failure escaped, was suppressed, or reached the reporter before payload release");
			Pass("NativeFileDropCallbackFailureReportedAfterRelease");
		}
		Require(!(GetWindowLongPtrW(handle, GWL_EXSTYLE) & WS_EX_ACCEPTFILES), "Adapter destruction left native drops registered");
		SendMessageW(handle, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"native-drop-detached"));
		std::array<wchar_t, 64> title{};
		GetWindowTextW(handle, title.data(), static_cast<int>(title.size()));
		Require(std::wstring(title.data()) == L"native-drop-detached" && deliveries.size() == 3 && drop_errors.size() == 1,
				"Detached native forwarding damaged the live host or invoked an unbound callback");
		throw_from_delivery = false;
		{
			auto target = std::make_unique<NativeFileDropTarget>(*host, [&](std::vector<agi::fs::path> paths) { deliveries.push_back(std::move(paths)); }, [&](std::exception_ptr const& error) { drop_errors.push_back(Describe(error)); });
			Require(GetWindowLongPtrW(handle, GWL_EXSTYLE) & WS_EX_ACCEPTFILES, "The adapter could not rebind its former native host");
			in_flight = MakeNativeFileDrop({L"drop/rebound.ass"});
			SendMessageW(handle, WM_DROPFILES, reinterpret_cast<WPARAM>(in_flight), 0);
			Require(deliveries.size() == 4 && deliveries.back() == std::vector<agi::fs::path>{"drop/rebound.ass"} && drop_errors.size() == 1,
					"Rebinding delivered to the old callback or duplicated a native payload");
			host.reset();
			Require(!IsWindow(handle), "Destroying the drop host did not destroy its native window");
			target.reset();
			Require(deliveries.size() == 4 && drop_errors.size() == 1, "Native host destruction invoked an obsolete drop callback or reporter");
		}
		{
			auto reentrant_host = std::make_unique<GuiWindow>(theme::ThemeName::Window);
			auto const reentrant_handle = windows::GetWindowsForm(reentrant_host->GetNativeWindow())->GetWindowHandle();
			std::vector<std::vector<agi::fs::path>> reentrant_deliveries;
			std::vector<std::string> reentrant_errors;
			bool released_before_reentrant_delivery = false;
			bool released_before_reentrant_error = false;
			bool detached_inside_delivery = false;
			std::unique_ptr<NativeFileDropTarget> target;
			target = std::make_unique<NativeFileDropTarget>(*reentrant_host, [&](std::vector<agi::fs::path> paths) {
				released_before_reentrant_delivery = GlobalFlags(reinterpret_cast<HGLOBAL>(in_flight)) == GMEM_INVALID_HANDLE;
				reentrant_deliveries.push_back(std::move(paths));
				SendMessageW(reentrant_handle, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"native-drop-reentrant"));
				target.reset();
				detached_inside_delivery = !(GetWindowLongPtrW(reentrant_handle, GWL_EXSTYLE) & WS_EX_ACCEPTFILES);
				throw std::runtime_error("native-drop-detached-callback-failure"); }, [&](std::exception_ptr const& error) {
				released_before_reentrant_error = GlobalFlags(reinterpret_cast<HGLOBAL>(in_flight)) == GMEM_INVALID_HANDLE;
				reentrant_errors.push_back(Describe(error)); });
			in_flight = MakeNativeFileDrop({L"drop/reentrant-detach.ass"});
			SendMessageW(reentrant_handle, WM_DROPFILES, reinterpret_cast<WPARAM>(in_flight), 0);
			Require(!target && IsWindow(reentrant_handle) && detached_inside_delivery &&
						!(GetWindowLongPtrW(reentrant_handle, GWL_EXSTYLE) & WS_EX_ACCEPTFILES) &&
						reentrant_deliveries == std::vector<std::vector<agi::fs::path>>{{"drop/reentrant-detach.ass"}} &&
						reentrant_errors == std::vector<std::string>{"native-drop-detached-callback-failure"} &&
						released_before_reentrant_delivery && released_before_reentrant_error,
					"Reentrant drop teardown lost its original callback error, retained registration or reported before payload release");
			std::array<wchar_t, 64> reentrant_title{};
			GetWindowTextW(reentrant_handle, reentrant_title.data(), static_cast<int>(reentrant_title.size()));
			Require(std::wstring(reentrant_title.data()) == L"native-drop-reentrant",
					"A live drop callback could not reenter its native host before detaching");
		}
		Pass("NativeFileDropUnbindRebindAndNativeDestroyLifetime");
	}

	bool NativeMediaAction(GuiButton *button) {
		std::string_view command;
		bool audio_menu = true;
		for (auto const& [action, name] : std::array<std::pair<aegisub::gacui::AudioAction, char const *>, 3>{{{aegisub::gacui::AudioAction::Open, "audio/open"}, {aegisub::gacui::AudioAction::Close, "audio/close"}, {aegisub::gacui::AudioAction::CancelOpen, "gacui/audio/cancel-open"}}})
			if (button == workspace->Audio().GetButton(action))
				command = name;
		if (button == workspace->Video().GetButton(VideoAction::CancelOpen)) {
			Require(workspace->MediaCommands().Execute("gacui/video/cancel-open"), "Video cancellation command is not registered");
			return true;
		}
		if (button == workspace->Video().GetButton(VideoAction::Previous) || button == workspace->Video().GetButton(VideoAction::Next)) {
			aegisub::gacui::smoke::OwnedKeyIo video_io(workspace->Video().GetWindow());
			auto const bounds = workspace->Video().GetDisplayComposition()->GetGlobalBounds();
			Require(workspace->Video().Snapshot().loaded && bounds.Width() > 0 && bounds.Height() > 0, "Native video stepping requires a loaded visible display");
			video_io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
			Require(workspace->MediaCommands().KeyboardContext() == "Video", "Native video stepping did not acquire Video context");
			video_io.Run(button == workspace->Video().GetButton(VideoAction::Next) ? L"!KeyPress:Right" : L"!KeyPress:Left");
			return true;
		}
		for (auto const& [action, name] : std::array<std::pair<VideoAction, char const *>, 2>{{{VideoAction::Open, "video/open"}, {VideoAction::Close, "video/close"}}})
			if (button == workspace->Video().GetButton(action)) {
				command = name;
				audio_menu = false;
			}
		if (command.empty())
			return false;
		workspace->MediaCommands().RefreshState();
		auto *owner = workspace->MediaCommands().GetMenuButton(audio_menu);
		auto click = [](aegisub::gacui::smoke::OwnedKeyIo& target, GuiControl *control) {
			auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
			Require(control->GetEnabled() && control->GetBoundsComposition()->GetEventuallyVisible() && bounds.Width() > 0 && bounds.Height() > 0,
					"A native media menu control is hidden, empty or disabled");
			target.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		};
		window->ForceCalculateSizeImmediately();
		click(*io, owner);
		Require(owner->GetSubMenuOpening(), "Native media-menu input did not open its popup");
		auto *popup = owner->GetToolstripSubMenu();
		popup->ForceCalculateSizeImmediately();
		auto *item = workspace->MediaCommands().GetMenuItem(std::string(command));
		Require(item && item->GetRelatedControlHost() == popup, "A media action is not a leaf in its native popup");
		aegisub::gacui::smoke::OwnedKeyIo popup_io(*popup);
		click(popup_io, item);
		if (auto *native = popup->GetNativeWindow()) {
			auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
			MSG message{};
			for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&message);
			Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Media-popup close exceeded its finite bound");
		}
		Require(!owner->GetSubMenuOpening(), "Native media action did not close its popup");
		return true;
	}
	void Click(GuiButton *button) {
		if (NativeMediaAction(button))
			return;
		Require(button->GetEnabled(), "A required workspace control was disabled");
		GuiEventArgs event(button->GetBoundsComposition());
		button->Clicked.Execute(event);
	}
	void Click(EditorAction action) { Click(workspace->Editor().GetButton(action)); }
	void Click(VideoAction action) { Click(workspace->Video().GetButton(action)); }

	void SetLiveText(std::string const& text) {
		auto *editor = workspace->Editor().GetTextEditor();
		Require(editor->GetEnabled(), "The workspace text editor is disabled");
		editor->SelectAll();
		editor->SetSelectionText(ToGac(text));
		Require(!workspace->Editor().HasDraft() && document.ActiveText() == text && FromGac(editor->GetText()) == text,
				"The actual workspace text editor did not write live text");
	}

	std::vector<unsigned char> Capture() {
		for (int phase = 0; phase < 3; ++phase) {
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		}
		auto snapshot = workspace->Video().DebugSurfaceSnapshot();
		auto pixels = workspace->Video().CaptureRgba();
		std::ofstream trace_geometry("workspace-video-frame-geometry.tsv", std::ios::app);
		auto const& state = workspace->Video().Snapshot();
		trace_geometry << capture_sequence++ << '\t' << workspace->IsVideoVisible() << '\t' << workspace->IsAudioVisible() << '\t' << state.source_generation
					   << '\t' << state.requested_frame << '\t' << state.displayed_frame << '\t' << state.frame_revision << '\t' << workspace->Video().DebugAcceptedFrameCount()
					   << '\t' << snapshot.width << ',' << snapshot.height << '\t' << snapshot.viewport.x << ',' << snapshot.viewport.y << ',' << snapshot.viewport.width << ',' << snapshot.viewport.height
					   << '\t' << snapshot.upload_revision << '\t' << snapshot.drawn_revision << '\t' << workspace->Video().GetZoom();
		if (layout) {
			auto const panel = layout->GetVideoPanelView();
			for (auto *control : std::array<GuiControl *, 3>{panel.content, panel.image_scroll, panel.display}) {
				auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
				trace_geometry << '\t' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2;
			}
			auto const view = panel.image_scroll->GetViewSize();
			trace_geometry << '\t' << view.x << ',' << view.y << '\t' << panel.activity->GetVisible();
		}
		trace_geometry << '\t' << (pixels == initial_pixels) << '\n';

		auto rendered = snapshot.width > 0 && snapshot.height > 0 && snapshot.visible && pixels.size() == static_cast<std::size_t>(snapshot.width) * snapshot.height * 4;
		if (!rendered) {
			std::ofstream trace("workspace-layout-trace.txt", std::ios::app);
			trace << "Capture failed: visible=" << snapshot.visible << " width=" << snapshot.width << " height=" << snapshot.height
				  << " failed=" << snapshot.failed << " rgba_bytes=" << pixels.size() << " frame=" << snapshot.frame_number
				  << " drawn_frame=" << snapshot.drawn_frame_number << " upload_revision=" << snapshot.upload_revision
				  << " drawn_revision=" << snapshot.drawn_revision << " present_count=" << snapshot.present_count
				  << " viewport=" << snapshot.viewport.x << ',' << snapshot.viewport.y << ',' << snapshot.viewport.width << ',' << snapshot.viewport.height
				  << " gl_version=" << snapshot.gl_version << '\n';
			auto const& state = workspace->Video().Snapshot();
			trace << "Session: loaded=" << state.loaded << " opening=" << state.opening << " subtitles_ready=" << state.subtitles_ready
				  << " subtitles_pending=" << state.subtitles_pending << " frame_pending=" << state.frame_pending
				  << " requested=" << state.requested_frame << " displayed=" << state.displayed_frame
				  << " source_generation=" << state.source_generation << " frame_revision=" << state.frame_revision
				  << " accepted_frames=" << workspace->Video().DebugAcceptedFrameCount()
				  << " frame_error=" << state.last_frame_error << " subtitles_error=" << state.subtitles_error << '\n';
			if (auto *native = window->GetNativeWindow()) {
				trace << "Native window: visible=" << native->IsVisible() << " actively_refreshing=" << native->IsActivelyRefreshing() << '\n';
			}
			else {
				trace << "Native window: null\n";
			}
			auto element = workspace->Video().GetDisplayComposition()->GetOwnedElement();
			trace << "Display: owned_element=" << (element != nullptr) << " renderer=" << (element && element->GetRenderer()) << '\n';
			auto describe = [&](std::string_view name, GuiGraphicsComposition *composition) {
				if (!composition) {
					trace << name << ": null\n";
					return;
				}
				auto bounds = composition->GetGlobalBounds();
				trace << name << ": visible=" << composition->GetVisible() << " eventually_visible=" << composition->GetEventuallyVisible()
					  << " render_target=" << (composition->GetRenderTarget() != nullptr)
					  << " bounds=" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2;
				if (auto *target = composition->GetRenderTarget()) {
					trace << " clipper_covers_target=" << target->IsClipperCoverWholeTarget();
				}
				trace << '\n';
			};
			std::size_t depth = 0;
			for (GuiGraphicsComposition *composition = workspace->Video().GetDisplayComposition(); composition; composition = composition->GetParent()) {
				describe("display_ancestor_" + std::to_string(depth++), composition);
			}
			if (layout) {
				describe("video_mount", layout->GetVideoMount()->GetBoundsComposition());
				describe("audio_mount", layout->GetAudioMount()->GetBoundsComposition());
				describe("editor_mount", layout->GetEditorMount()->GetBoundsComposition());
				describe("grid_mount", layout->GetGridMount()->GetBoundsComposition());
				describe("status_mount", layout->GetStatusMount()->GetBoundsComposition());
				describe("layout_table", layout->GetLayoutTable());
				describe("work_table", layout->GetWorkTable());
				describe("media_table", layout->GetMediaTable());
				describe("audio_table", layout->GetAudioTable());
				trace << "Dividers: main_height=" << layout->GetWorkTable()->GetRowOption(0).absolute
					  << " video_width=" << layout->GetMediaTable()->GetColumnOption(0).absolute
					  << " audio_height=" << layout->GetAudioTable()->GetRowOption(0).absolute << '\n';
			}
		}
		Require(rendered,
				"The combined window did not complete an actual composited video render");
		return pixels;
	}

	void CheckOpaqueComposition() {
		using Microsoft::WRL::ComPtr;
		auto hr = [](HRESULT result, std::string_view operation) { Require(SUCCEEDED(result), operation); };
		auto *provider = elements_windows_d2d::GetWindowsDirect2DObjectProvider();
		auto *parent = provider->GetNativeWindowDirect2DRenderTarget(window->GetNativeWindow());
		Require(parent != nullptr, "Workspace has no actual parent Direct2D render target");
		float dpi_x = 96, dpi_y = 96;
		parent->GetDpi(&dpi_x, &dpi_y);
		auto size = parent->GetPixelSize();
		ComPtr<ID2D1Device> device2d;
		ComPtr<ID3D11Device> device3d;
		{
			ComPtr<ID2D1DeviceContext> context;
			hr(parent->QueryInterface(IID_PPV_ARGS(&context)), "Query workspace parent Direct2D context");
			context->GetDevice(&device2d);
			ComPtr<ID2D1Image> image;
			context->GetTarget(&image);
			Require(image != nullptr, "Workspace parent Direct2D context has no target");
			ComPtr<ID2D1Bitmap1> bitmap;
			hr(image.As(&bitmap), "Query workspace parent bitmap");
			ComPtr<IDXGISurface> surface;
			hr(bitmap->GetSurface(&surface), "Query workspace parent DXGI surface");
			hr(surface->GetDevice(IID_PPV_ARGS(&device3d)), "Query workspace parent Direct3D device");
		}
		// The parent swapchain uses DISCARD, so post-Present backbuffer contents
		// are not a valid oracle. Use the real element callback on the same device,
		// bounds and DPI, preserving the existing frame and parent swapchain.
		ComPtr<ID2D1DeviceContext> context2d;
		hr(device2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &context2d), "Create workspace composition test context");
		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = size.width;
		desc.Height = size.height;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_DEFAULT;
		desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
		ComPtr<ID3D11Texture2D> texture;
		hr(device3d->CreateTexture2D(&desc, nullptr, &texture), "Create workspace composition test texture");
		ComPtr<IDXGISurface> dxgi;
		hr(texture.As(&dxgi), "Query workspace composition test surface");
		auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
												  D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi_x, dpi_y);
		ComPtr<ID2D1Bitmap1> target;
		hr(context2d->CreateBitmapFromDxgiSurface(dxgi.Get(), &properties, &target), "Create workspace composition test bitmap");
		context2d->SetTarget(target.Get());
		context2d->SetDpi(dpi_x, dpi_y);
		context2d->BeginDraw();
		context2d->Clear(D2D1::ColorF(17.0F / 255, 31.0F / 255, 47.0F / 255, 1));
		auto *display = workspace->Video().GetDisplayComposition();
		auto bounds = display->GetGlobalBounds();
		auto element = display->GetOwnedElement().Cast<elements::GuiDirect2DElement>();
		Require(element != nullptr, "Workspace video does not own a Direct2D element");
		auto before = workspace->Video().DebugSurfaceSnapshot();
		elements::GuiDirect2DElementEventArgs args(element.Obj(), context2d.Get(), provider->GetDirectWriteFactory(), provider->GetDirect2DFactory(), bounds);
		element->Rendering.Execute(args);
		hr(context2d->EndDraw(), "Finish actual workspace video composition");
		context2d->SetTarget(nullptr);
		auto after = workspace->Video().DebugSurfaceSnapshot();
		Require(!after.failed && after.present_count == before.present_count + 1 && after.width == before.width && after.height == before.height &&
					after.upload_revision == before.upload_revision && after.frame_number == before.frame_number,
				"The real composition callback failed or changed the retained video frame");
		desc.Usage = D3D11_USAGE_STAGING;
		desc.BindFlags = 0;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		ComPtr<ID3D11Texture2D> staging;
		hr(device3d->CreateTexture2D(&desc, nullptr, &staging), "Create workspace composition readback");
		ComPtr<ID3D11DeviceContext> context3d;
		device3d->GetImmediateContext(&context3d);
		context3d->CopyResource(staging.Get(), texture.Get());
		D3D11_MAPPED_SUBRESOURCE mapped{};
		hr(context3d->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Read actual workspace Direct2D pixels");
		auto unmap = agi::make_scope_exit([&] { context3d->Unmap(staging.Get(), 0); });
		auto pixel = [&](int x, int y) {
			return static_cast<unsigned char const *>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch + static_cast<std::size_t>(x) * 4;
		};
		BITMAPFILEHEADER header{.bfType = 0x4d42, .bfSize = static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)) + size.width * size.height * 4, .bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
		BITMAPINFOHEADER info{.biSize = sizeof(BITMAPINFOHEADER), .biWidth = static_cast<LONG>(size.width), .biHeight = -static_cast<LONG>(size.height), .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB};
		std::ofstream bitmap("workspace-composited-video.bmp", std::ios::binary);
		bitmap.write(reinterpret_cast<char const *>(&header), sizeof(header));
		bitmap.write(reinterpret_cast<char const *>(&info), sizeof(info));
		for (UINT y = 0; y < size.height; ++y) {
			bitmap.write(reinterpret_cast<char const *>(pixel(0, static_cast<int>(y))), static_cast<std::streamsize>(size.width) * 4);
		}
		Require(static_cast<bool>(bitmap), "Could not write actual workspace composition pixels");
		auto *outside = pixel(0, 0);
		Require(outside[0] == 47 && outside[1] == 31 && outside[2] == 17 && outside[3] == 255,
				"Video composition overwrote the distinct background outside its bounds");
		auto left = static_cast<int>(bounds.x1 * dpi_x / 96.0);
		auto top = static_cast<int>(bounds.y1 * dpi_y / 96.0);
		Require(left > 0 && top > 0 && left + after.width <= static_cast<int>(size.width) && top + after.height <= static_cast<int>(size.height),
				"Composited video bounds do not fit the independent parent-sized target");
		std::size_t white = 0, letterbox = 0;
		for (int y = 2; y < after.height - 2; ++y) {
			for (int x = 2; x < after.width - 2; ++x) {
				auto *value = pixel(left + x, top + y);
				// This fixture is black video with white subtitles. Any colored
				// background contribution exposes transparency, even if alpha is 255.
				Require(value[0] == value[1] && value[1] == value[2] && value[3] == 255,
						"Video or letterbox exposed the colored parent background after display restoration");
				if (value[0] > 160) {
					++white;
				}
				auto const& view = after.viewport;
				if (x < view.x - 1 || x > view.x + view.width || y < view.y - 1 || y > view.y + view.height) {
					Require(value[0] == 0, "Restored letterbox did not overwrite its parent background with black");
					++letterbox;
				}
			}
		}
		Require(white > 100 && letterbox > 0, "Actual restored composition lost its white subtitle glyphs or black letterbox coverage");
		auto const& view = after.viewport;
		auto *source_black = pixel(left + view.x + view.width * 3 / 4, top + view.y + view.height * 3 / 4);
		Require(source_black[0] == 0 && source_black[1] == 0 && source_black[2] == 0,
				"Restored source-video black did not overwrite the colored parent background");
	}

	void WaitFrame(std::uint64_t previous_count, int frame) {
		queue.Until([&] {
			auto const& snapshot = workspace->Video().Snapshot();
			return workspace->Video().DebugAcceptedFrameCount() > previous_count && snapshot.displayed_frame == frame;
		});
	}

	[[nodiscard]] std::array<Rect, 4> WorkspaceGeometry() {
		window->ForceCalculateSizeImmediately();
		return {layout->GetVideoMount()->GetBoundsComposition()->GetGlobalBounds(),
				layout->GetAudioMount()->GetBoundsComposition()->GetGlobalBounds(),
				layout->GetEditorMount()->GetBoundsComposition()->GetGlobalBounds(),
				layout->GetGridMount()->GetBoundsComposition()->GetGlobalBounds()};
	}

	void CheckDisplayGeometry(bool video, bool audio) {
		auto bounds = WorkspaceGeometry();
		auto upper = layout->GetMediaTable()->GetGlobalBounds();
		auto work = layout->GetWorkTable()->GetGlobalBounds();
		auto status = layout->GetStatusMount()->GetBoundsComposition()->GetGlobalBounds();
		auto outer = layout->GetLayoutTable()->GetGlobalBounds();
		Require(workspace->IsVideoVisible() == video && workspace->IsAudioVisible() == audio &&
					layout->GetVideoMount()->GetVisible() == video && layout->GetAudioMount()->GetVisible() == audio,
				"Display mode disagrees with the actual media mounts");
		Require(bounds[2].Width() > 0 && bounds[2].Height() > 0 && bounds[3].Height() > 0 &&
					bounds[3].x1 == work.x1 && bounds[3].x2 == work.x2 && bounds[3].y1 >= upper.y2 && bounds[3].y2 == work.y2,
				"Subtitle grid is not a separate full-width region below the media/editor area");
		Require(bounds[2].x2 == upper.x2 && bounds[2].y2 == upper.y2,
				"The subtitle editor does not fill the lower right region");
		Require(status.Width() == work.Width() && status.x1 == work.x1 && status.y1 >= work.y2 && status.y2 == outer.y2,
				"The status bar is not fixed below the main media/grid splitter");
		if (video) {
			Require(bounds[0].Width() > 0 && bounds[0].Height() > 0 && bounds[0].x1 == upper.x1 &&
						bounds[0].y1 == upper.y1 && bounds[0].y2 == upper.y2 && bounds[2].x1 >= bounds[0].x2,
					"Video is not to the left of the audio/editor column");
		}
		else {
			Require(layout->GetMediaTable()->GetColumnOption(0).absolute == 0 && layout->GetMediaTable()->GetCellPadding() == 0 &&
						bounds[2].x1 == upper.x1 && !layout->GetVideoSplitter()->GetVisible(),
					"Hiding video left an empty column or active splitter");
		}
		if (audio) {
			Require(bounds[1].Width() > 0 && bounds[1].Height() > 0 && bounds[1].x1 == bounds[2].x1 &&
						bounds[1].x2 == bounds[2].x2 && bounds[1].y1 == upper.y1 && bounds[2].y1 >= bounds[1].y2,
					"Audio is not above the editor in their shared right-hand column");
		}
		else {
			Require(layout->GetAudioTable()->GetRowOption(0).absolute == 0 && layout->GetAudioTable()->GetCellPadding() == 0 &&
						bounds[2].y1 == upper.y1 && !layout->GetAudioSplitter()->GetVisible(),
					"Hiding audio left an empty row or active splitter");
		}
	}

	void CompiledWorkspaceLayout() {
		std::vector<GuiControl *> pending{window.get()};
		while (!pending.empty()) {
			auto *control = pending.back();
			pending.pop_back();
			Require(control != nullptr, "The workspace control tree contains a null node");
			if (auto *generated = dynamic_cast<aegisub::gacui::WorkspaceLayout *>(control); generated != nullptr) {
				Require(layout == nullptr, "The workspace created duplicate compiled XML layout instances");
				layout = generated;
			}
			for (vl::vint index = 0; index < control->GetChildrenCount(); ++index) {
				pending.push_back(control->GetChild(index));
			}
		}
		Require(layout != nullptr, "The actual workspace did not instantiate its compiled XML layout");
		Require(OPT_GET("Subtitle/Edit Box/Display Height")->GetInt() == 600 && layout->GetWorkTable()->GetRowOption(0).absolute == 600,
				"Workspace startup did not consume the already stored height without a new option notification");
		Pass("WorkspaceConsumesStoredEditorHeightDuringConstruction");
		OPT_SET("Subtitle/Edit Box/Display Height")->SetInt(-1);
		queue.Flush();
		window->ForceCalculateSizeImmediately();
		auto const editor_mounts = layout->GetEditorMounts();
		auto const& panel = editor_mounts.panel;
		auto const& editor = workspace->Editor();
		Require(panel.body == editor.GetTextEditor() && panel.start == editor.GetStartEditor() && panel.end == editor.GetEndEditor() &&
					panel.duration == editor.GetDurationEditor() && panel.comment == editor.GetCommentCheck() && panel.style == editor.GetStyleCombo() &&
					panel.actor == editor.GetActorEditor() && panel.effect == editor.GetEffectEditor() && panel.layer->GetTextEditor() == editor.GetLayerEditor() &&
					panel.show_original == editor.GetShowOriginalCheck() && panel.original == editor.GetOriginalEditor(),
				"The workspace editor used fallback controls instead of its declared XML panel");
		for (int index = 0; index < 3; ++index) {
			Require(panel.margins[static_cast<std::size_t>(index)]->GetTextEditor() == editor.GetMarginEditor(index) &&
						panel.modes[static_cast<std::size_t>(index)] == editor.GetTimeModeButton(static_cast<SubtitleTimeDisplayMode>(index)),
					"The editor lost an XML margin field or time-mode button");
		}
		for (auto action : {EditorAction::Bold, EditorAction::Italic, EditorAction::Underline, EditorAction::Strikeout, EditorAction::Font,
							EditorAction::ColorPrimary, EditorAction::ColorSecondary, EditorAction::ColorOutline, EditorAction::ColorShadow,
							EditorAction::NextLine, EditorAction::Revert, EditorAction::Clear, EditorAction::ClearText, EditorAction::InsertOriginal})
			Require(editor_mounts.buttons[static_cast<std::size_t>(action)] == editor.GetButton(action),
					"An editor command did not bind its declared XML button");
		Require(panel.body->GetEditMode() == GuiDocumentEditMode::Editable && panel.original->GetEditMode() == GuiDocumentEditMode::Selectable &&
					!panel.body->GetAcceptTabInput() && !panel.original->GetAcceptTabInput() && panel.table && panel.original_row,
				"The XML panel lost editable body, copyable original or tab-navigation behavior");
		auto const audio_panel = layout->GetAudioPanelView();
		auto const& audio = workspace->Audio();
		for (std::size_t index = 0; index < audio_panel.buttons.size(); ++index)
			Require(audio_panel.buttons[index] && audio_panel.buttons[index] == audio.GetButton(static_cast<aegisub::gacui::AudioAction>(index)),
					"A workspace audio action used a fallback control instead of its XML button");
		Require(audio_panel.display && !audio.GetProviderChoice() && audio_panel.volume == audio.GetVolumeBar() &&
					audio_panel.amplitude == audio.GetAmplitudeBar() && audio_panel.horizontal_zoom == audio.GetHorizontalZoomBar() &&
					audio_panel.scrollbar == audio.GetScrollbar() && audio.Waveform().GetComposition()->GetParent() == audio_panel.display->GetContainerComposition(),
				"The workspace audio controls or renderer bypassed their XML view");
		static constexpr std::array audio_commands{
			"time/prev", "time/next", "audio/play/selection", "audio/play/line", "audio/stop", "",
			"audio/play/selection/before", "audio/play/selection/after", "audio/play/selection/begin", "audio/play/selection/end", "audio/play/to_end", "",
			"time/lead/in", "time/lead/out", "", "audio/commit", "audio/go_to", "", "audio/opt/autocommit", "audio/opt/autonext",
			"audio/opt/autoscroll", "audio/opt/spectrum", "app/toggle/global_hotkeys", "", "audio/karaoke"};
		Require(audio_panel.toolbar && audio_panel.toolbar->GetFlowItems().Count() == audio_commands.size() && audio_panel.slider_group,
				"The audio toolbar does not have the wx 20-command and five-separator inventory");
		std::ofstream audio_inventory("audio-toolbar-inventory.tsv");
		audio_inventory << "index\tcommand\tenabled\ticon\n";
		std::size_t audio_button = 0, audio_separator = 0;
		for (std::size_t index = 0; index < audio_commands.size(); ++index) {
			auto *item = audio_panel.toolbar->GetFlowItems().Get(static_cast<vl::vint>(index));
			if (audio_commands[index][0] == '\0') {
				Require(item == audio_panel.separators[audio_separator++], "The audio toolbar separator lost its wx position");
				audio_inventory << index << "\tseparator\t0\t0\n";
				continue;
			}
			auto *button = audio_panel.toolbar_buttons[audio_button];
			Require(button && button->GetBoundsComposition()->GetParent() == item && button->GetVisible() && button->GetText().Length() == 0 &&
						button->GetTooltipControl() && audio_panel.images[audio_button] && audio_panel.images[audio_button]->GetImage(),
					"The wx audio command lost its declared icon-only button, help or flow ordering");
			if (index == audio_commands.size() - 1)
				Require(!button->GetEnabled(), "Unimplemented karaoke was presented as operational");
			audio_inventory << index << '\t' << audio_commands[index] << '\t' << button->GetEnabled() << "\t1\n";
			++audio_button;
		}
		Require(audio_button == 20 && audio_separator == 5 && static_cast<bool>(audio_inventory), "Could not verify the complete wx audio inventory");
		for (auto action : {aegisub::gacui::AudioAction::Open, aegisub::gacui::AudioAction::Close, aegisub::gacui::AudioAction::CancelOpen,
							aegisub::gacui::AudioAction::ZoomIn, aegisub::gacui::AudioAction::ZoomOut, aegisub::gacui::AudioAction::PanLeft, aegisub::gacui::AudioAction::PanRight})
			Require(!audio.GetButton(action)->GetBoundsComposition()->GetEventuallyVisible(), "An extra diagnostic audio command is visible in the wx pane");
		bool expect_skia = false;
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
		expect_skia = OPT_GET("Audio/Display/Skia/Enabled")->GetBool();
#endif
		Require(audio.UsesSkiaAudio() == expect_skia, "Workspace audio backend did not honor its explicit fixture selection");
		for (auto const& [action, selected] : std::array<std::pair<aegisub::gacui::AudioAction, bool>, 6>{{{aegisub::gacui::AudioAction::ToggleAutoCommit, OPT_GET("Audio/Auto/Commit")->GetBool()},
																										   {aegisub::gacui::AudioAction::ToggleAutoNext, OPT_GET("Audio/Next Line on Commit")->GetBool()},
																										   {aegisub::gacui::AudioAction::ToggleAutoScroll, OPT_GET("Audio/Auto/Scroll")->GetBool()},
																										   {aegisub::gacui::AudioAction::ToggleSpectrum, expect_skia && OPT_GET("Audio/Spectrum")->GetBool()},
																										   {aegisub::gacui::AudioAction::ToggleMedusa, OPT_GET("Audio/Medusa Timing Hotkeys")->GetBool()},
																										   {aegisub::gacui::AudioAction::ToggleLink, OPT_GET("Audio/Link")->GetBool()}}}) {
			auto *toggle = dynamic_cast<GuiSelectableButton *>(audio.GetButton(action));
			Require(toggle && toggle->GetSelected() == selected, "An XML audio toggle lost its actual selectable theme state");
		}
		auto *table = layout->GetLayoutTable();
		Require(table != nullptr && table->GetRows() == 4 && table->GetColumns() == 1,
				"The compiled workspace lost its menu, toolbar, work or status region");
		Require(table->GetRowOption(0).composeType == GuiCellOption::MinSize &&
					table->GetRowOption(1).composeType == GuiCellOption::MinSize && table->GetRowOption(2).composeType == GuiCellOption::Percentage &&
					table->GetRowOption(3).composeType == GuiCellOption::MinSize &&
					layout->GetWorkTable()->GetRows() == 2 && layout->GetMediaTable()->GetColumns() == 2 && layout->GetAudioTable()->GetRows() == 2,
				"Compiled workspace did not preserve its independently sized nested regions");
		std::array<GuiControl *, 7> mounts{layout->GetMenuMount(), layout->GetToolbarMount(), layout->GetVideoMount(),
										   layout->GetAudioMount(), layout->GetEditorMount(), layout->GetGridMount(), layout->GetStatusMount()};
		std::array<GuiControl *, 7> controls{workspace->MediaCommands().GetMenuButton(false), workspace->Editor().GetButton(EditorAction::Open),
											 workspace->Video().GetButton(VideoAction::Open), workspace->Audio().GetButton(aegisub::gacui::AudioAction::Open),
											 workspace->Editor().GetTextEditor(), workspace->Editor().GetGrid(), workspace->Editor().GetStatusLabel()};
		for (std::size_t row = 0; row < mounts.size(); ++row) {
			Require(mounts[row] != nullptr, "A named compiled workspace mount is missing");
			for (std::size_t previous = 0; previous < row; ++previous) {
				Require(mounts[row] != mounts[previous], "Compiled workspace names alias the same mount");
			}
			auto *owner = controls[row];
			while (owner != nullptr && owner != mounts[row]) {
				owner = owner->GetParent();
			}
			Require(owner == mounts[row], "An existing workspace controller bypassed its named XML mount");
		}
		auto *summary_owner = static_cast<GuiControl *>(workspace->Editor().GetSummaryLabel());
		while (summary_owner && summary_owner != mounts[6])
			summary_owner = summary_owner->GetParent();
		Require(summary_owner == mounts[6], "The status summary escaped the bottom status mount");
		CheckDisplayGeometry(false, false);
		subtitle_only_height = layout->GetWorkTable()->GetRowOption(0).absolute;
		workspace->SetDisplayMode(true, true);
		CheckDisplayGeometry(true, true);
		// The initial media split must stay above the edit box's own minimum: the
		// metadata, numeric and button rows plus the body editor all live there.
		Require(layout->GetWorkTable()->GetRowOption(0).absolute == 480 && layout->GetMediaTable()->GetColumnOption(0).absolute == 400 &&
					layout->GetAudioTable()->GetRowOption(0).absolute == 210,
				"Explicitly showing empty media panes lost their initial split dimensions");
		auto const initial = WorkspaceGeometry();
		window->SetClientSize(Size(1200, 1160));
		CheckDisplayGeometry(true, true);
		auto const enlarged = WorkspaceGeometry();
		Require(enlarged[0].GetSize() == initial[0].GetSize() && enlarged[1].Width() > initial[1].Width() &&
					enlarged[1].Height() == initial[1].Height() && enlarged[3].Height() > initial[3].Height(),
				"Window resize changed fixed media dimensions instead of growing the editor/grid regions");
		window->SetClientSize(Size(1100, 1040));
		Require(WorkspaceGeometry() == initial && layout->GetVideoMount() == mounts[2] && layout->GetAudioMount() == mounts[3] &&
					workspace->Editor().GetTextEditor() == controls[4] && workspace->Editor().GetGrid() == controls[5],
				"Resizing the compiled layout recreated controls or failed to restore the original geometry");
		Pass("WorkspaceCompiledXmlPreservesNamedMountsAndGeometry");
		auto const video_panel = layout->GetVideoPanelView();
		GuiScrollContainer *rail_scroll = nullptr;
		for (auto *control = video_panel.visual_tools[0]->GetParent(); control && control != video_panel.content; control = control->GetParent())
			if (auto *scroll = dynamic_cast<GuiScrollContainer *>(control))
				rail_scroll = scroll;
		Require(rail_scroll != nullptr && !video_panel.visual_vector_toolbar->GetVisible() && !video_panel.visual_measure_toolbar->GetVisible(), "Visual rail did not start with its secondary tools hidden");
		std::ofstream rail_geometry("visual-rail-geometry.tsv");
		rail_geometry << "mode\twidth\tvector_visible\tmeasure_visible\n";
		int rail_capture = 0;
		auto rail_width = [&] {
			// Scrollbar ranges update asynchronously; observe completed native layout,
			// not a mixture of the new outer allocation and the old viewport.
			aegisub::gacui::smoke::CaptureWindow(*window, "visual-rail-width-" + std::to_string(rail_capture++) + ".bmp");
			auto const width = rail_scroll->GetBoundsComposition()->GetCachedBounds().Width();
			rail_geometry << static_cast<int>(workspace->Video().GetVisualTool()) << '\t' << width << '\t'
						  << video_panel.visual_vector_toolbar->GetVisible() << '\t' << video_panel.visual_measure_toolbar->GetVisible() << '\n'
						  << std::flush;
			Require(static_cast<bool>(rail_geometry), "Could not retain rendered visual rail geometry");
			return width;
		};
		auto const idle_width = rail_width();
		Require(idle_width > 0 && idle_width < 2 * video_panel.visual_tools[0]->GetBoundsComposition()->GetCachedBounds().Width(),
				"Idle visual rail is wider than a single primary toolbar");
		for (auto mode : {VideoVisualTool::VectorClip, VideoVisualTool::Measure}) {
			workspace->Video().SetVisualTool(mode);
			auto const expanded_width = rail_width();
			Require(workspace->Video().GetVisualTool() == mode &&
						video_panel.visual_vector_toolbar->GetVisible() == (mode == VideoVisualTool::VectorClip) &&
						video_panel.visual_measure_toolbar->GetVisible() == (mode == VideoVisualTool::Measure),
					"Visual rail capture lost its owning tool mode");
			workspace->Video().SetVisualTool(VideoVisualTool::None);
			auto const restored_width = rail_width();
			Require(expanded_width > idle_width && restored_width == idle_width,
					"Hidden visual subtools reserve sidebar width: idle=" + std::to_string(idle_width) + " visible=" + std::to_string(expanded_width) + " hidden=" + std::to_string(restored_width));
		}
		Pass("WorkspaceVisualRailCollapsesHiddenSubtools");
	}

	// The edit-box font options hold a UTF-8 face and a point size, and an empty
	// face means the platform font rather than whatever was displayed last.
	void EditBoxFontFollowsOptions() {
		auto& editor = workspace->Editor();
		auto const body = editor.GetTextEditor()->GetDisplayFont();
		Require(body.fontFamily == vl::WString(L"Arial") && body.size == 19 && editor.GetOriginalEditor()->GetDisplayFont().size == 19,
				"The edit-box font options did not reach the body and the original text at the converted size");
		aegisub::gacui::smoke::CaptureWindow(*window, "editbox-font.bmp");
		OPT_SET("Subtitle/Edit Box/Font Size")->SetInt(9);
		Require(editor.GetTextEditor()->GetDisplayFont().size == 12, "A changed edit-box font size did not apply live");
		OPT_SET("Subtitle/Edit Box/Font Face")->SetString("");
		Require(editor.GetTextEditor()->GetDisplayFont().fontFamily == GetCurrentController()->ResourceService()->GetDefaultFont().fontFamily,
				"Clearing the edit-box face did not fall back to the platform font");
		OPT_SET("Subtitle/Edit Box/Font Size")->SetInt(10);
		Pass("WorkspaceEditBoxFontFollowsOptions");
	}

	void TooltipsWrapAndRefitToTheirText() {
		auto find_popup = [&] {
			for (auto *candidate : GetApplication()->GetWindows()) {
				if (auto *found = dynamic_cast<GuiTooltip *>(candidate))
					return found;
			}
			return static_cast<GuiTooltip *>(nullptr);
		};
		// Three edit-box help strings, ordered by how many lines they wrap into. One
		// popup window serves them all, so a popup that kept a former owner's size
		// shows up as a later one measuring like an earlier one.
		std::array<std::pair<char const *, GuiControl *>, 3> owners{
			std::pair{"tooltip-show-original.bmp", static_cast<GuiControl *>(workspace->Editor().GetShowOriginalCheck())},
			std::pair{"tooltip-color.bmp", static_cast<GuiControl *>(workspace->Editor().GetButton(EditorAction::ColorPrimary))},
			std::pair{"tooltip-bold.bmp", static_cast<GuiControl *>(workspace->Editor().GetButton(EditorAction::Bold))}};
		std::array<vl::vint, 3> heights{};
		aegisub::gacui::smoke::OwnedKeyIo tooltip_io(*window);
		tooltip_io.Run(L"!MouseMove:1,1");
		for (std::size_t index = 0; index < owners.size(); ++index) {
			auto const [artifact, owner] = owners[index];
			auto *content = owner->GetTooltipControl();
			Require(content != nullptr, "An edit-box control lost its tooltip content");
			owner->DisplayTooltip(Point(0, 0));
			for (int i = 0; i < 6; ++i) {
				window->ForceCalculateSizeImmediately();
				if (auto *popup = find_popup())
					popup->ForceCalculateSizeImmediately();
				GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
				std::this_thread::sleep_for(std::chrono::milliseconds(25));
			}
			auto *popup = find_popup();
			Require(popup != nullptr, "Displaying an edit-box tooltip opened no popup window");
			Require(GetApplication()->GetTooltipOwner() == owner && popup->GetTemporaryContentControl() == content,
					"A delayed tooltip from another control replaced the requested edit-box help");
			auto const client = popup->GetClientSize();
			auto const text = content->GetBoundsComposition()->GetCachedMinSize();
			auto const expected = ExpectedTooltipSize(*popup, text.y);
			Require(client.x == expected.x,
					"An edit-box tooltip popup is not the wrapped width: client=" + std::to_string(client.x) + ',' + std::to_string(client.y) +
						" text=" + std::to_string(text.x) + ',' + std::to_string(text.y));
			Require(client.y == expected.y, "An edit-box tooltip popup does not fit its wrapped text height");
			Require(client.y <= 10 * (owner->GetDisplayFont().size + 4),
					"An edit-box tooltip wrapped one character per line instead of fitting its known help text");
			if (index == 1) {
				auto help = FromGac(content->GetText());
				std::erase(help, '\r');
				Require(help == "Set the primary fill color (\\c) at the cursor position\nDouble-click to pick this color straight from the video.",
						"The color tooltip lost its line break or exposed an XML entity as literal help text");
			}
			heights[index] = client.y;
			aegisub::gacui::smoke::CaptureWindow(*popup, artifact);
			Require(GetApplication()->GetTooltipOwner() == owner && popup->GetTemporaryContentControl() == content,
					"The tooltip capture rendered another control's content");
			owner->CloseTooltip();
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
		}
		// The last two share the popup the first one had already grown, so this chain
		// is what fails when a popup is never re-fitted to its own text.
		Require(heights[0] > heights[1] && heights[1] > heights[2],
				"Edit-box tooltip popups did not shrink to fit successively shorter help text");
		auto const& main_buttons = workspace->Editor().GetMainToolbarButtons();
		auto const revision = document.Revision();
		auto const selected = document.SelectedRows();
		std::array<vl::vint, 3> main_heights{};
		std::ofstream tip_layout("main-toolbar-tooltip-layout.tsv");
		for (std::size_t index = 0; index < 3; ++index) {
			auto *owner = main_buttons.at(std::array<std::size_t, 3>{0, 18, 1}[index]).second;
			auto *content = owner->GetTooltipControl();
			Require(dynamic_cast<GuiLabel *>(content), "Main toolbar help is not a themed XML label");
			auto const bounds = owner->GetBoundsComposition()->GetGlobalBounds();
			tooltip_io.Run(vl::WString(L"!MouseMove:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
			auto const deadline = Clock::now() + std::chrono::seconds(2);
			while (GetApplication()->GetTooltipOwner() != owner && Clock::now() < deadline) {
				GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
				aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
				std::this_thread::sleep_for(std::chrono::milliseconds(25));
			}
			auto *popup = find_popup();
			Require(popup && popup->GetOpening() && GetApplication()->GetTooltipOwner() == owner && popup->GetTemporaryContentControl() == content,
					"Native main-toolbar hover did not show its own help before the deadline");
			for (int phase = 0; phase < 6; ++phase) {
				window->ForceCalculateSizeImmediately();
				popup->ForceCalculateSizeImmediately();
				GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
				std::this_thread::sleep_for(std::chrono::milliseconds(25));
			}
			auto const client = popup->GetClientSize();
			auto const minimum = content->GetBoundsComposition()->GetCachedMinSize();
			Require(client == ExpectedTooltipSize(*popup, minimum.y) &&
						client.y <= 10 * (owner->GetDisplayFont().size + 4),
					"Main toolbar help lost normal wrapping or popup fitting: client=" + std::to_string(client.x) + ',' + std::to_string(client.y) +
						" minimum=" + std::to_string(minimum.x) + ',' + std::to_string(minimum.y));
			main_heights[index] = client.y;
			tip_layout << index << '\t' << FromGac(content->GetText()) << '\t' << client.x << '\t' << client.y << '\n';
			aegisub::gacui::smoke::CaptureWindow(*popup, "main-toolbar-tooltip-" + std::to_string(index) + ".bmp");
			Require(GetApplication()->GetTooltipOwner() == owner && popup->GetTemporaryContentControl() == content,
					"Main toolbar help capture used stale content from another owner");
			tooltip_io.Run(L"!MouseMove:1,1");
			owner->CloseTooltip();
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		}
		Require(main_heights[1] > main_heights[0] && main_heights[2] == main_heights[0] && tip_layout &&
					document.Revision() == revision && document.SelectedRows() == selected,
				"Main toolbar help did not grow/shrink normally or hover altered the document");
		Pass("WorkspaceTooltipsWrapAndRefitToTheirText");
	}

	void NativeToolbarClick(GuiButton *button) {
		window->ForceCalculateSizeImmediately();
		for (auto *control = button->GetParent(); control; control = control->GetParent()) {
			if (auto *scroll = dynamic_cast<GuiScrollContainer *>(control)) {
				auto const bounds = button->GetBoundsComposition()->GetGlobalBounds();
				auto const viewport = scroll->TypedControlTemplateObject(true)->GetContainerComposition()->GetGlobalBounds();
				if (bounds.y1 < viewport.y1 || bounds.y2 > viewport.y2) {
					auto position = scroll->GetViewPosition();
					position.y += bounds.y1 < viewport.y1 ? bounds.y1 - viewport.y1 : bounds.y2 - viewport.y2;
					scroll->SetViewPosition(position);
					window->ForceCalculateSizeImmediately();
					aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
					window->ForceCalculateSizeImmediately();
				}
				break;
			}
		}
		auto *composition = button->GetBoundsComposition();
		auto const bounds = composition->GetGlobalBounds();
		Require(button->GetRelatedControlHost() == window.get() && button->GetVisible() && bounds.Width() > 0 && bounds.Height() > 0,
				"Native toolbar input addressed the wrong host or a hidden/empty control");
		auto *root = window->GetGraphicsHost()->GetMainComposition();
		auto const root_bounds = root->GetGlobalBounds();
		auto const center = Point((bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2);
		auto *hit = root->FindVisibleComposition(Point(center.x - root_bounds.x1, center.y - root_bounds.y1), true);
		bool hit_button = false;
		for (auto *control = hit ? hit->GetRelatedControl() : nullptr; control; control = control->GetParent())
			hit_button = hit_button || control == button;
		int down_count = 0, up_count = 0, click_count = 0;
		bool down_enabled = false, up_enabled = false;
		Rect down_bounds, up_bounds;
		auto *receiver = composition->GetEventReceiver();
		auto down = receiver->mouseDown.AttachLambda([&](auto *, auto&) {
			++down_count;
			down_enabled = button->GetVisuallyEnabled();
			down_bounds = composition->GetGlobalBounds();
		});
		auto up = receiver->mouseUp.AttachLambda([&](auto *, auto&) {
			++up_count;
			up_enabled = button->GetVisuallyEnabled();
			up_bounds = composition->GetGlobalBounds();
		});
		auto clicked = button->Clicked.AttachLambda([&](auto *, auto&) { ++click_count; });
		auto disconnect = agi::make_scope_exit([&] {
			receiver->mouseDown.Detach(down);
			receiver->mouseUp.Detach(up);
			button->Clicked.Detach(clicked);
		});
		std::ofstream trace("workspace-toolbar-input.tsv", std::ios::app);
		auto const before_mode = workspace ? static_cast<int>(workspace->Video().GetVisualTool()) : -1;
		trace << "before\t" << reinterpret_cast<std::uintptr_t>(button) << "\thit=" << hit_button
			  << "\tenabled=" << button->GetEnabled() << "\tvisually_enabled=" << button->GetVisuallyEnabled()
			  << "\tmode=" << before_mode << "\tbounds=" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << '\n'
			  << std::flush;
		Require(hit_button, "Native toolbar target is not the actual hit-tested control");
		io->Run(vl::WString(L"!LeftClick:") + vl::itow(center.x) + L"," + vl::itow(center.y));
		trace << "after\t" << reinterpret_cast<std::uintptr_t>(button) << "\tdown=" << down_count << "\tup=" << up_count << "\tclicked=" << click_count
			  << "\tdown_enabled=" << down_enabled << "\tup_enabled=" << up_enabled
			  << "\tdown_bounds=" << down_bounds.x1 << ',' << down_bounds.y1 << ',' << down_bounds.x2 << ',' << down_bounds.y2
			  << "\tup_bounds=" << up_bounds.x1 << ',' << up_bounds.y1 << ',' << up_bounds.x2 << ',' << up_bounds.y2
			  << "\tmode=" << (workspace ? static_cast<int>(workspace->Video().GetVisualTool()) : -1) << '\n'
			  << std::flush;
		Require(static_cast<bool>(trace), "Cannot retain actual toolbar input evidence");
	}

	void NativeGridSelectRow(int row, bool extend = false) {
		auto *grid = workspace->Editor().GetGrid();
		grid->EnsureItemVisible(row);
		window->ForceCalculateSizeImmediately();
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		auto *arranger = grid->GetArranger();
		auto *style = arranger->GetVisibleStyle(row);
		Require(style != nullptr, "Native grid preparation did not expose its target row");
		auto const bounds = arranger->GetCallback()->GetItemBounds(style)->GetGlobalBounds();
		auto const viewport = grid->GetBoundsComposition()->GetGlobalBounds();
		Require(bounds.Height() > 0 && bounds.y1 >= viewport.y1 && bounds.y2 <= viewport.y2,
				"Native grid preparation addressed a clipped or empty row");
		if (extend)
			io->Run(L"!KeyDown:Shift");
		io->Run(vl::WString(L"!LeftClick:") + vl::itow(viewport.x1 + 20) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		if (extend)
			io->Run(L"!KeyUp:Shift");
		Require(document.ActiveRow() == row && FromGac(workspace->Editor().GetTextEditor()->GetText()) == document.ActiveText(),
				"Native grid row selection did not synchronize active subtitle and edit-box text");
	}

	void MainToolbarInventory() {
		static constexpr std::array expected{
			"subtitle/new",
			"subtitle/open",
			"subtitle/save",
			"video/jump",
			"video/zoom/in",
			"video/zoom/out",
			"video/jump/start",
			"video/jump/end",
			"time/snap/start_video",
			"time/snap/end_video",
			"subtitle/select/visible",
			"time/snap/scene",
			"time/frame/current",
			"time/align",
			"tool/style/manager",
			"subtitle/properties",
			"subtitle/attachment",
			"tool/font_collector",
			"am/meta",
			"tool/assdraw",
			"time/shift",
			"tool/style/assistant",
			"tool/translation_assistant",
			"tool/resampleres",
			"tool/time/postprocess",
			"tool/time/kanji",
			"subtitle/spellcheck",
			"app/options",
			"grid/tag/cycle_hiding"};
		auto& editor = workspace->Editor();
		auto const& buttons = editor.GetMainToolbarButtons();
		Require(buttons.size() == expected.size(), "The main toolbar is missing wx command inventory");
		auto const revision = document.Revision();
		auto const selected = document.SelectedRows();
		auto const modified = document.IsModified();
		auto const undo = document.CanUndo(), redo = document.CanRedo();
		int disabled = 0;
		std::ofstream inventory("main-toolbar-inventory.tsv");
		inventory << "command\tenabled\thelp\n";
		for (std::size_t index = 0; index < expected.size(); ++index) {
			auto const& [command, button] = buttons[index];
			Require(command == expected[index] && button->GetVisible() && button->GetText().Length() == 0 &&
						button->GetTooltipControl() != nullptr,
					"The main toolbar lost wx ordering, icon-only shape or hover help");
			auto const state = editor.QueryCommand(command);
			auto const descriptor = editor.DescribeCommand(command);
			auto const help = agi::CommandHelp(expected[index]);
			Require(!help.empty() && FromGac(button->GetTooltipControl()->GetText()) == help,
					"The actual main toolbar tooltip differs from the generated command help");
			bool const implemented = command != "tool/assdraw";
			Require(state.exists == implemented && descriptor.has_value() == implemented &&
					(!descriptor || (descriptor->toolbar_icon && descriptor->id == (command == "am/meta" ? "am/manager" : command))) &&
					button->GetEnabled() == state.enabled,
					"The native toolbar and the shared command descriptor or state disagree");
			if (implemented && command != "subtitle/new" && command != "subtitle/open" && command != "app/options" && command != "grid/tag/cycle_hiding" && command != "am/meta") {
				Require(!button->GetEnabled(), "A document or video toolbar command was enabled before its source existed");
				NativeToolbarClick(button);
			}
			if (command == "am/meta") {
				auto const active = document.ActiveRow(), anchor = document.AnchorRow();
				Require(!document.HasDocument() && button->GetEnabled(), "Automation Manager must be available without a subtitle document");
				NativeToolbarClick(button);
				auto *manager = workspace->GetAutomationManagerDialog();
				Require(manager && manager->IsOpen() && !window->GetEnabled(), "Native Automation toolbar did not open its owned no-document manager");
				auto *host = manager->GetWindow();
				host->ForceCalculateSizeImmediately();
				aegisub::gacui::smoke::FlushOwnedWindowTasks(*host);
				Require(manager->GetControl("info")->GetEnabled() && manager->GetControl("rescan")->GetEnabled() && !manager->GetControl("add")->GetEnabled() && !manager->GetControl("remove")->GetEnabled() && !manager->GetControl("reload")->GetEnabled() && workspace->GetAutomationSession()->Snapshot().rows.empty(), "No-document manager lost global operations or enabled local script mutation");
				aegisub::gacui::smoke::CaptureWindow(*host, "main-toolbar-automation-no-document.bmp");
				auto click = [](GuiWindow& target, GuiControl *control) {
					target.ForceCalculateSizeImmediately();
					aegisub::gacui::smoke::FlushOwnedWindowTasks(target);
					auto bounds = control->GetBoundsComposition()->GetGlobalBounds();
					Require(control->GetEnabled() && bounds.Width() > 0 && bounds.Height() > 0, "No-document Automation native target is disabled or empty");
					aegisub::gacui::smoke::OwnedKeyIo input(target);
					input.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
				};
				auto wait_closed = [this](auto const& closed) {
					auto const deadline = Clock::now() + std::chrono::seconds(20);
					while (!closed()) {
						Require(Clock::now() < deadline, "Native Automation modal did not close before the deadline");
						Require(GetApplication()->RunOneCycle(), "Workspace closed before its Automation modal completed");
						queue.Flush();
						Require(Clock::now() < deadline, "Native Automation modal exceeded its total deadline");
					}
				};
				click(*host, manager->GetControl("info"));
				auto *info = manager->GetInfoWindow();
				Require(info && info->GetOpening(), "Native no-document Show Info did not open its owned information dialog");
				auto text = FromGac(manager->GetInfoText()->GetText());
				Require(text.find("Total scripts loaded: 0") != std::string::npos && text.find("Global scripts loaded: 0") != std::string::npos && text.find("Local scripts loaded: 0") != std::string::npos && text.find("Scripting engines installed:") != std::string::npos, "No-document Show Info did not report actual empty global/local collections and engine inventory");
				aegisub::gacui::smoke::CaptureWindow(*info, "main-toolbar-automation-no-document-info.bmp");
				click(*info, manager->GetControl("infoClose"));
				wait_closed([&] { return manager->GetInfoWindow() == nullptr; });
				click(*host, manager->GetControl("close"));
				wait_closed([&] { return !manager->IsOpen(); });
				Require(window->GetEnabled() && !document.HasDocument() && document.Revision() == revision && document.SelectedRows() == selected && document.ActiveRow() == active && document.AnchorRow() == anchor && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo, "Native no-document Automation Manager/Info round trip changed document, selection or history");
			}
			if (command == "app/options")
				Require(button->GetEnabled() && workspace->Editor().QueryCommand(command).enabled, "Preferences must remain available without subtitles");
			if (command == "grid/tag/cycle_hiding") {
				auto const mode = OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt();
				std::array const direct_commands{"grid/tags/show", "grid/tags/simplify", "grid/tags/hide"};
				for (int target : {2, 0, 1}) {
					Require(workspace->Editor().QueryCommand(direct_commands[target]).enabled && workspace->Editor().ExecuteCommand(direct_commands[target]),
							"Direct tag command must remain available without subtitles");
					Require(OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() == target && workspace->Editor().QueryCommand(direct_commands[target]).checked,
							"Direct tag command did not select its fixed mode without subtitles");
				}
				OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(mode);
				Require(button->GetEnabled(), "Tag display cycling must remain available without subtitles");
				for (int step = 1; step <= 3; ++step) {
					NativeToolbarClick(button);
					Require(OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() == (mode + step) % 3,
							"Native tag display cycling did not update its shared option without subtitles");
				}
			}
			if (index == 14)
				Require(workspace->Editor().QueryCommand(command).exists && !workspace->Editor().QueryCommand(command).enabled && !button->GetEnabled(), "Styles Manager must be registered but unavailable before a document is loaded");
			if (!implemented) {
				Require(!button->GetEnabled(), "An unimplemented wx toolbar command was presented as operational");
				NativeToolbarClick(button);
				++disabled;
			}
			inventory << command << '\t' << button->GetEnabled() << '\t' << FromGac(button->GetTooltipControl()->GetText()) << '\n';
		}
		Require(disabled == 1 && document.Revision() == revision && document.SelectedRows() == selected &&
					document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo,
				"Disabled toolbar input changed shared document, selection or history");
		Require(static_cast<bool>(inventory), "Could not write the main toolbar inventory artifact");
		NativeToolbarClick(workspace->Editor().GetButton(EditorAction::New));
		Require(document.HasDocument() && document.Path().empty() && !document.CanUndo() &&
					workspace->Editor().GetButton(EditorAction::Save)->GetEnabled() &&
					!workspace->Editor().GetButton(EditorAction::SnapStart)->GetEnabled() &&
					!workspace->Editor().GetButton(EditorAction::SnapEnd)->GetEnabled(),
				"The native New toolbar command did not publish document and video guard states");
		Pass("WorkspaceWxMainToolbarInventoryAndDisabledNativeInput");
	}

	void CommandPublication() {
		auto& editor = workspace->Editor();
		auto *options = OPT_SET("Subtitle/Edit Box/Command Buttons/Commands");
		auto *visible = OPT_SET("Subtitle/Edit Box/Command Buttons/Enabled");
		auto *sync = OPT_SET("Video/Subtitle Sync");
		auto const old_entries = options->GetListString();
		bool const old_visible = visible->GetBool();
		bool const old_sync = sync->GetBool();
		auto restore = agi::make_scope_exit([&] {
			options->SetListString(old_entries);
			visible->SetBool(old_visible);
			sync->SetBool(old_sync);
			queue.Flush();
		});
		// Subtitle sync starts a separate video seek when the active row changes.
		sync->SetBool(false);
		options->SetListString({"edit/undo", "edit/line/delete", "video/aspect/default", "unavailable/probe"});
		visible->SetBool(true);
		queue.Flush();
		auto *bar = editor.GetCommandButtonsRow();
		Require(bar && bar->GetVisible() && bar->Children().Count() == 3, "Commands Bar did not retain the known commands and omit the unavailable command");
		auto const alias = editor.DescribeCommand("video/aspect/default");
		auto const canonical = editor.DescribeCommand("video/ar/default");
		Require(alias && canonical && alias->id == "video/ar/default" && alias->label == canonical->label && alias->help == canonical->help,
				"Serialized aspect alias did not resolve to its canonical descriptor");
		NativeGridSelectRow(0);
		editor.GetTextEditor()->SetFocused();
		queue.Flush();
		auto& video = workspace->Video();
		auto const deadline = Clock::now() + std::chrono::seconds(10);
		auto drain_ui = [&] {
			queue.Flush();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window, aegisub::gacui::smoke::RequireIsolatedKeyDesktop, deadline);
			queue.Flush();
		};
		queue.Until([&] { return !video.Snapshot().frame_pending && !video.Snapshot().subtitles_pending; }, deadline);
		drain_ui();
		auto const& state = video.Snapshot();
		auto const frame = state.displayed_frame;
		auto const generation = state.source_generation;
		auto const revision = state.frame_revision;
		auto const version = state.accepted_frame_version;
		Require(state.loaded && !state.opening && frame >= 0 && state.requested_frame == frame && version && !state.frame_pending,
				"The command publication probe requires a settled video frame");
		std::ofstream trace("command-publication.tsv");
		trace << "action\tcatalog_reads\tpublications\tbar_rebuilds\n";
		std::ofstream context("command-publication-context.tsv");
		context << "phase\tdpi\tbackend\tsource_generation\tframe\tframe_revision\tprovider\tcontent\n";
		auto record_frame = [&](char const *phase) {
			auto const hwnd = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
			context << phase << '\t' << GetDpiForWindow(hwnd) << '\t' << video.DebugSurfaceSnapshot().renderer_backend
					<< '\t' << state.source_generation << '\t' << state.displayed_frame << '\t' << state.frame_revision
					<< '\t' << state.accepted_frame_version->provider << '\t' << state.accepted_frame_version->content << '\n' << std::flush;
			Require(static_cast<bool>(context), "Unable to write accepted-frame context");
		};
		record_frame("before_edit");
		auto work = editor.DebugCommandWork();
		auto record = [&](char const *action) {
			auto const next = editor.DebugCommandWork();
			auto const publications = next.publications - work.publications;
			trace << action << '\t' << next.catalog_reads - work.catalog_reads << '\t' << publications
				  << '\t' << next.bar_rebuilds - work.bar_rebuilds << '\n' << std::flush;
			Require(trace && next.catalog_reads == work.catalog_reads && next.bar_rebuilds == work.bar_rebuilds && editor.GetCommandButtonsRow() == bar,
					std::string(action) + ": state-only work reread the catalog or rebuilt the Commands Bar");
			work = next;
			return publications;
		};
		auto const original = document.ActiveText();
		// Owned key IO drains native tasks. Worker delivery uses the separate
		// MainQueue in this fixture, so the edit can be sampled before acceptance.
		io->Run(L"!Type:x");
		auto const edit_publications = record("edit");
		Require(document.ActiveText() != original && document.CanUndo(), "Representative native body edit never committed");
		Require(state.frame_pending && state.frame_revision == revision, "The edit did not leave its overlay update pending on MainQueue");
		queue.Until([&] {
			Require(state.source_generation == generation && state.requested_frame == frame, "The edit superseded the measured video frame");
			Require(state.last_frame_error.empty() && state.subtitles_error.empty(), "The overlay update failed before acceptance");
			return !state.frame_pending && state.frame_revision > revision;
		}, deadline);
		auto const video_publications = record("edit_video_completion");
		Require(state.displayed_frame == frame && state.accepted_frame_version && state.accepted_frame_version->provider == version->provider &&
				state.accepted_frame_version->content > version->content,
				"The edit did not deliver a new subtitle overlay on the same source frame");
		record_frame("accepted_overlay");
		drain_ui();
		auto const edit_deferred = record("edit_deferred");
		auto const edited_frame_revision = state.frame_revision;
		NativeGridSelectRow(1);
		auto const selection_publications = record("selection");
		drain_ui();
		auto const selection_deferred = record("selection_deferred");
		Require(!state.frame_pending && state.frame_revision == edited_frame_revision && document.SelectedRows() == std::vector<int>{1},
				"Row selection with subtitle sync disabled changed the video frame or selected set");
		Require(edit_publications == 1 && video_publications == 1 && edit_deferred == 0 && selection_publications == 1 && selection_deferred == 0,
				"Expected one publication each for the edit, accepted overlay and selection, with no duplicate deferred publications");
		editor.Undo();
		Pass("WorkspaceStateOnlyCommandsDoNotRebuildConfiguredButtons");
	}

	void MainToolbarRegisteredRoutes() {
		auto& editor = workspace->Editor();
		auto const& toolbar = editor.GetMainToolbarButtons();
		auto click = [this](GuiWindow& target, GuiControl *control) {
			target.ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(target);
			auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
			Require(control->GetEnabled() && bounds.Width() > 0 && bounds.Height() > 0,
					"Registered toolbar route addressed a disabled or empty dialog control");
			auto handle = windows::GetWindowsForm(target.GetNativeWindow())->GetWindowHandle();
			aegisub::gacui::smoke::OwnedKeyIo target_io(target);
			target_io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
			MSG message{};
			for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&message);
			Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Toolbar dialog close exceeded its finite bound");
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		};
		auto close = [this](GuiWindow& target) {
			auto handle = windows::GetWindowsForm(target.GetNativeWindow())->GetWindowHandle();
			SendMessageW(handle, WM_CLOSE, 0, 0);
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			queue.Flush();
		};
		auto parity = [&](std::size_t index) {
			auto const& [command, button] = toolbar[index];
			auto *menu = workspace->MediaCommands().GetMenuItem(command);
			Require(menu && menu->GetEnabled() == button->GetEnabled() &&
						button->GetEnabled() == editor.QueryCommand(command).enabled,
					"Registered editor toolbar and menu disagreed with their shared command guard");
		};
		for (auto index : {15U, 16U, 21U, 22U, 23U, 26U, 27U})
			parity(index);
		auto title = document.ReadOnlyFile()->GetScriptInfo("Title");
		auto revision = document.Revision();
		NativeToolbarClick(toolbar[15].second);
		queue.Flush();
		auto *properties = editor.GetSubtitlePropertiesDialog();
		Require(properties && properties->IsOpen() && !window->GetEnabled(), "Properties toolbar did not acquire its modal owner");
		Require(!workspace->MediaCommands().GetMenuItem("video/jump")->GetEnabled() && !toolbar[3].second->GetEnabled(),
				"Video jump remained available behind the toolbar Properties modal");
		for (auto index : {4U, 5U, 6U, 7U}) {
			auto const& [command, button] = toolbar[index];
			auto *item = workspace->MediaCommands().GetMenuItem(command);
			Require((index < 6 || (item && !item->GetEnabled())) && !button->GetEnabled(), "Video toolbar command remained actionable behind Properties: " + command);
			auto const frame = workspace->Video().Snapshot().requested_frame;
			auto const zoom = workspace->Video().GetZoom();
			Require(workspace->MediaCommands().Execute(command) && workspace->Video().Snapshot().requested_frame == frame && workspace->Video().GetZoom() == zoom,
					"Modal video command was not consumed without affecting media");
		}
		RequireTimingCommandsBlocked();
		properties->GetField(0)->SetText(L"Toolbar route title");
		aegisub::gacui::smoke::CaptureWindow(*properties->GetWindow(), "main-toolbar-properties.bmp");
		click(*properties->GetWindow(), properties->GetAcceptButton());
		queue.Until([&] { return !editor.CommandsBlocked(); });
		Require(document.Revision() > revision && document.ReadOnlyFile()->GetScriptInfo("Title") == "Toolbar route title",
				"Native Properties toolbar route did not commit its script-info edit");
		editor.Undo();
		Require(document.ReadOnlyFile()->GetScriptInfo("Title") == title, "Toolbar Properties edit was not undoable");
		auto selected = document.SelectedRows();
		revision = document.Revision();
		editor.GetStartEditor()->SetText(L"invalid");
		parity(16);
		Require(!toolbar[16].second->GetEnabled(), "Attachment toolbar ignored invalid timing input");
		NativeToolbarClick(toolbar[16].second);
		Require(!editor.GetAttachmentManagerDialog() && document.Revision() == revision && document.SelectedRows() == selected,
				"Disabled Attachment toolbar mutated the draft document");
		editor.DiscardDraft();
		parity(16);
		Require(toolbar[16].second->GetEnabled(), "Attachment toolbar did not recover after discarding invalid timing");
		NativeToolbarClick(toolbar[16].second);
		queue.Flush();
		auto *attachments = editor.GetAttachmentManagerDialog();
		Require(attachments && attachments->IsOpen(), "Attachment toolbar did not open its implemented manager");
		aegisub::gacui::smoke::CaptureWindow(*attachments->GetWindow(), "main-toolbar-attachments.bmp");
		close(*attachments->GetWindow());
		queue.Until([&] { return !editor.CommandsBlocked(); });
		auto const menus = layout->GetMenuView();
		for (auto const *name : {"File", "Subtitle"}) {
			auto *menu = menus.top_level.at(name);
			click(*window, menu);
			auto *popup = menu->GetToolstripSubMenu();
			Require(popup && popup->GetOpening(), "Attachments menu did not open on its native owner");
			auto const& items = popup->GetToolstripItems();
			GuiToolstripButton *leaf = nullptr;
			for (vl::vint i = 0; i < items.Count(); ++i) {
				auto *item = dynamic_cast<GuiToolstripButton *>(items.Get(i));
				if (item && item->GetText() == L"Attachments...")
					leaf = item;
			}
			Require(leaf && leaf->GetEnabled(), "Attachments leaf is missing or disabled");
			click(*popup, leaf);
			queue.Flush();
			attachments = editor.GetAttachmentManagerDialog();
			Require(attachments && attachments->IsOpen() && !window->GetEnabled(), "Attachments leaf did not open the workspace's modal manager");
			close(*attachments->GetWindow());
			queue.Until([&] { return !editor.CommandsBlocked(); });
			Require(document.Revision() == revision && document.SelectedRows() == selected, "Closing Attachments changed the subtitle selection or history");
		}
		NativeToolbarClick(toolbar[21].second);
		auto *styling = editor.GetStylingAssistantDialog();
		Require(styling && styling->IsOpen() && window->GetEnabled(), "Styling toolbar did not open its modeless assistant");
		aegisub::gacui::smoke::CaptureWindow(*styling->GetWindow(), "main-toolbar-styling.bmp");
		close(*styling->GetWindow());
		NativeToolbarClick(toolbar[27].second);
		auto *preferences = editor.GetPreferencesDialog();
		Require(preferences && preferences->IsOpen(), "Preferences toolbar did not open its implemented dialog");
		aegisub::gacui::smoke::CaptureWindow(*preferences->GetWindow(), "main-toolbar-preferences.bmp");
		close(*preferences->GetWindow());
		queue.Until([&] { return !editor.CommandsBlocked(); });
		Require(document.Revision() == revision && document.SelectedRows() == selected,
				"Non-editing toolbar dialogs changed document history or selection");
		Require(toolbar[3].second->GetEnabled() && workspace->MediaCommands().GetMenuItem("video/jump")->GetEnabled(),
				"Video Jump did not recover after toolbar modals closed");
		auto accepted = workspace->Video().DebugAcceptedFrameCount();
		NativeToolbarClick(toolbar[3].second);
		auto *jump = workspace->Video().GetJumpDialog();
		Require(jump && jump->IsOpen(), "Video Jump toolbar did not use the registered media command");
		jump->GetFrameInput()->SetText(L"10");
		aegisub::gacui::smoke::CaptureWindow(*jump->GetWindow(), "main-toolbar-jump.bmp");
		click(*jump->GetWindow(), jump->GetAcceptButton());
		queue.Until([&] { return !workspace->Video().IsJumpDialogOpen(); });
		WaitFrame(accepted, 10);
		Require(document.Revision() == revision && document.SelectedRows() == selected,
				"Video Jump toolbar changed subtitle data rather than only presentation");
		accepted = workspace->Video().DebugAcceptedFrameCount();
		NativeToolbarClick(toolbar[3].second);
		jump = workspace->Video().GetJumpDialog();
		Require(jump && jump->IsOpen(), "Video Jump toolbar did not reopen to restore the scene");
		jump->GetFrameInput()->SetText(L"0");
		click(*jump->GetWindow(), jump->GetAcceptButton());
		queue.Until([&] { return !workspace->Video().IsJumpDialogOpen(); });
		WaitFrame(accepted, 0);
		Require(document.Revision() == revision && document.SelectedRows() == selected,
				"Restoring the initial video frame changed subtitle data or selection");
		for (auto index : {15U, 16U, 21U, 27U})
			parity(index);
		Pass("WorkspaceNativeRegisteredToolbarRoutesShareGuardsAndCommitEffects");
	}

	void StyleManagerEntryRoutes() {
		auto& editor = workspace->Editor();
		Require(editor.QueryCommand("tool/style/manager").exists && editor.QueryCommand("tool/style/manager").enabled, "Loaded workspace did not enable the registered Styles Manager command");
		Require(editor.SetTimingDraft(0, 1500), "Could not stage the Manager draft-preservation scenario");
		auto *body = editor.GetTextEditor();
		auto text = body->GetText();
		auto start = editor.GetStartEditor()->GetText(), end = editor.GetEndEditor()->GetText();
		auto revision = document.Revision();
		auto selected = document.SelectedRows();
		auto modified = document.IsModified(), can_undo = document.CanUndo(), can_redo = document.CanRedo();
		auto click_in = [this](GuiWindow& target, GuiControl *control) {
			target.ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(target);
			auto bounds = control->GetBoundsComposition()->GetGlobalBounds();
			auto client = target.GetClientSize();
			Require(control->GetEnabled() && bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y, "Styles Manager native entry control was disabled or outside its owned client");
			for (auto *parent = control->GetBoundsComposition()->GetParent(); parent; parent = parent->GetParent()) {
				auto area = parent->GetGlobalBounds();
				Require(bounds.x1 >= area.x1 && bounds.y1 >= area.y1 && bounds.x2 <= area.x2 && bounds.y2 <= area.y2, "Styles Manager entry control was clipped by an ancestor");
			}
			aegisub::gacui::smoke::OwnedKeyIo target_io(target);
			target_io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		};
		auto drain = [](HWND handle) {
			MSG message{};
			for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&message);
			Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Styles Manager owned close exceeded its finite bound");
		};
		auto *subtitle_menu = layout->GetMenuView().top_level.at("Subtitle");
		click_in(*window, subtitle_menu);
		auto *popup = subtitle_menu->GetToolstripSubMenu();
		auto popup_handle = windows::GetWindowsForm(popup->GetNativeWindow())->GetWindowHandle();
		auto *menu_item = workspace->MediaCommands().GetMenuItem("tool/style/manager");
		Require(menu_item != nullptr, "Existing Subtitle menu was not mapped to Styles Manager");
		click_in(*popup, menu_item);
		drain(popup_handle);
		queue.Flush();
		auto *manager = editor.GetStyleManagerDialog();
		Require(manager && manager->IsOpen() && window->GetEnabled() && !editor.CommandsBlocked(), "Native Styles Manager menu did not open a modeless owned singleton");
		auto manager_lifetime = manager->GetLifetime();
		auto const& toolbar = editor.GetMainToolbarButtons().at(14);
		Require(toolbar.first == "tool/style/manager" && toolbar.second->GetEnabled(), "Existing Styles Manager toolbar slot was not enabled");
		NativeToolbarClick(toolbar.second);
		Require(editor.GetStyleManagerDialog() == manager && !manager_lifetime.expired(), "Native Styles Manager toolbar reopened instead of raising its singleton");
		click_in(*window, body);
		io->Run(L"!KeyPress:Ctrl+A");
		Require(body->GetCaretBegin() != body->GetCaretEnd() && window->GetEnabled(), "Modeless Styles Manager prevented native main-editor selection");
		auto caret_begin = body->GetCaretBegin(), caret_end = body->GetCaretEnd();
		aegisub::gacui::smoke::CaptureWindow(*manager->GetWindow(), "workspace-style-manager-modeless.bmp");
		aegisub::gacui::smoke::CaptureWindow(*window, "workspace-style-manager-owner-draft.bmp");
		click_in(*manager->GetWindow(), manager->GetButton("currentNew"));
		auto *child = manager->GetStyleEditor();
		Require(child && child->IsOpen() && !window->GetEnabled() && editor.CommandsBlocked() && !editor.QueryCommand("tool/style/manager").enabled && !editor.OpenStyleManager(BuildFontFamilySelectionModel({}, true, {"Arial"})), "Manager Style child did not block the main owner and command reentry");
		auto child_handle = windows::GetWindowsForm(child->GetWindow()->GetNativeWindow())->GetWindowHandle();
		click_in(*child->GetWindow(), child->GetControl("cancel"));
		drain(child_handle);
		queue.Flush();
		Require(!child->IsOpen() && window->GetEnabled() && !editor.CommandsBlocked(), "Manager child Cancel did not restore modeless main-editor authority");
		auto manager_handle = windows::GetWindowsForm(manager->GetWindow()->GetNativeWindow())->GetWindowHandle();
		click_in(*manager->GetWindow(), manager->GetButton("close"));
		drain(manager_handle);
		for (int phase = 0; phase < 4; ++phase)
			queue.Flush();
		Require(!editor.GetStyleManagerDialog() && manager_lifetime.expired() && window->GetEnabled() && !editor.CommandsBlocked(), "Deferred Styles Manager close did not release its exact instance and main owner");
		Require(editor.HasDraft() && body->GetText() == text && editor.GetStartEditor()->GetText() == start && editor.GetEndEditor()->GetText() == end && body->GetCaretBegin() == caret_begin && body->GetCaretEnd() == caret_end && document.Revision() == revision && document.SelectedRows() == selected && document.IsModified() == modified && document.CanUndo() == can_undo && document.CanRedo() == can_redo, "Manager menu/toolbar/child lifecycle changed the existing draft, document or history");
		editor.DiscardDraft();
		Require(!editor.HasDraft() && document.ActiveText() == InitialText, "Manager entry scenario did not restore its temporary timing draft");
		Pass("WorkspaceNativeStyleManagerRoutesPreserveDraftAndModelessOwnership");
	}

	void MainToolbarVideoNavigation() {
		auto& video = workspace->Video();
		auto& editor = workspace->Editor();
		auto const& toolbar = editor.GetMainToolbarButtons();
		std::ofstream trace("main-toolbar-video-navigation.tsv");
		trace << "phase\tzoom\tframe\tdraft\tviewport-width\tviewport-height\n";
		auto record = [&](char const *phase) {
			auto surface = video.DebugSurfaceSnapshot();
			trace << phase << '\t' << video.GetZoom() << '\t' << video.Snapshot().displayed_frame << '\t' << editor.HasDraft()
				  << '\t' << surface.viewport.width << '\t' << surface.viewport.height << '\n';
		};
		auto parity = [&](std::size_t index, bool enabled) {
			auto const& [command, button] = toolbar[index];
			auto *item = workspace->MediaCommands().GetMenuItem(command);
			Require((index < 6 || (item && item->GetEnabled() == enabled)) && button->GetEnabled() == enabled,
					"Video navigation menu and toolbar disagree with their shared command guard: " + command);
		};
		for (auto index : {4U, 5U, 6U, 7U})
			parity(index, true);
		auto const original_zoom = video.GetZoom();
		Require(video.SetZoom(1.3), "Could not stage custom zoom for additive toolbar steps");
		NativeToolbarClick(toolbar[4].second);
		Require(std::abs(video.GetZoom() - 1.425) < 0.000001, "Zoom In was not an additive 12.5 percent step from custom zoom");
		Capture();
		auto surface = video.DebugSurfaceSnapshot();
		Require(surface.viewport.width == 456 && surface.viewport.height == 257,
				"Native Zoom In did not resize the actual composited source viewport");
		record("custom-plus-step");
		aegisub::gacui::smoke::CaptureWindow(*window, "main-toolbar-video-custom-step.bmp");
		NativeToolbarClick(toolbar[5].second);
		Require(std::abs(video.GetZoom() - 1.3) < 0.000001, "Zoom Out did not invert the additive custom-zoom step");
		Require(video.SetZoom(.125), "Could not stage the minimum zoom");
		NativeToolbarClick(toolbar[5].second);
		Capture();
		Require(video.GetZoom() == .125 && video.DebugSurfaceSnapshot().viewport.width == 40,
				"Zoom Out below the minimum changed the retained 12.5 percent frame");
		record("minimum-retained");
		Require(video.SetZoom(original_zoom), "Could not restore zoom after step checks");

		NativeGridSelectRow(1);
		queue.Until([&] { return video.Snapshot().displayed_frame == 25 && !video.Snapshot().frame_pending; });
		Require(editor.SetTimingDraft(1600, 2400), "Could not stage pending timing for committed line navigation");
		auto const start_text = editor.GetStartEditor()->GetText(), end_text = editor.GetEndEditor()->GetText();
		auto const text = editor.GetTextEditor()->GetText();
		auto const selected = document.SelectedRows();
		auto const revision = document.Revision();
		auto const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
		auto preserved = [&] {
			Require(editor.HasDraft() && editor.GetStartEditor()->GetText() == start_text && editor.GetEndEditor()->GetText() == end_text &&
						editor.GetTextEditor()->GetText() == text && document.SelectedRows() == selected && document.Revision() == revision &&
						document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
						document.ActiveLine()->Start.GetMillisecond() == 1000 && document.ActiveLine()->End.GetMillisecond() == 2800,
					"Line-boundary navigation applied or discarded draft timing, or modified subtitles/history/selection");
		};
		auto jump = [&](std::size_t index, int frame, char const *phase) {
			auto before = video.DebugAcceptedFrameCount();
			if (std::string_view(phase) == "cfr-start-committed") {
				auto bounds = video.GetDisplayComposition()->GetGlobalBounds();
				io->Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
				io->Run(L"!KeyPress:Ctrl+1");
			}
			else
				NativeToolbarClick(toolbar[index].second);
			WaitFrame(before, frame);
			preserved();
			Capture();
			record(phase);
		};
		jump(7, 69, "cfr-end-exclusive");
		jump(6, 25, "cfr-start-committed");
		std::ofstream timecodes("toolbar-vfr.txt");
		timecodes << "# timecode format v2\n";
		for (int frame = 0; frame < 75; ++frame)
			timecodes << frame * 40 + (frame >= 24 ? 40 : 0) << '\n';
		timecodes.close();
		Require(static_cast<bool>(timecodes), "Could not write irregular line-navigation timecodes");
		video.LoadTimecodes("toolbar-vfr.txt");
		jump(7, 68, "vfr-end-exclusive");
		jump(6, 24, "vfr-start-committed");
		aegisub::gacui::smoke::CaptureWindow(*window, "main-toolbar-video-vfr-draft.bmp");
		workspace->SetVideoDetached(true);
		RequireVisualRail(*workspace->GetDetachedVideoWindow(), 0, "detached-navigation");
		{
			auto& detached = *workspace->GetDetachedVideoWindow();
			aegisub::gacui::smoke::OwnedKeyIo detached_io(detached);
			auto const panel = layout->GetVideoPanelView();
			for (std::size_t mode : {1u, 2u, 0u}) {
				auto const bounds = panel.visual_tools[mode]->GetBoundsComposition()->GetGlobalBounds();
				detached_io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
				Require(video.GetVisualTool() == ExpectedVisualToolbarModes[mode], "Detached native rail input did not select its visual mode");
				RequireVisualRail(detached, mode, "detached-mode-" + std::to_string(mode));
			}
		}
		workspace->MediaCommands().RefreshState();
		parity(4, false);
		parity(5, false);
		parity(6, true);
		parity(7, true);
		auto const detached_zoom = video.GetZoom();
		NativeToolbarClick(toolbar[4].second);
		NativeToolbarClick(toolbar[5].second);
		Require(video.GetZoom() == detached_zoom, "Disabled detached zoom toolbar changed automatic detached fitting");
		jump(7, 68, "detached-end-committed");
		aegisub::gacui::smoke::CaptureWindow(*workspace->GetDetachedVideoWindow(), "main-toolbar-video-detached-end.bmp");
		workspace->SetVideoDetached(false);
		video.CloseTimecodes();
		editor.DiscardDraft();
		NativeGridSelectRow(0);
		auto before = video.DebugAcceptedFrameCount();
		video.Seek(0);
		WaitFrame(before, 0);
		Require(video.GetZoom() == original_zoom && Capture() == initial_pixels && errors.empty(),
				"Video toolbar navigation did not restore source timing, zoom and original overlay pixels");
		Require(static_cast<bool>(trace), "Could not write video toolbar navigation evidence");
		Pass("WorkspaceNativeVideoToolbarStepsAndCommittedBoundariesPreserveDraft");
	}

	void TimecodesDraftPreservation() {
		auto& editor = workspace->Editor();
		auto& video = workspace->Video();
		NativeGridSelectRow(1);
		queue.Until([&] { return video.Snapshot().displayed_frame == 25 && !video.Snapshot().frame_pending; });
		Require(editor.GetTimeDisplayMode() == SubtitleTimeDisplayMode::Ass && video.Snapshot().timecodes_file.empty(),
				"Timecodes draft scenario did not start from the original ASS/CFR source");
		auto const original_body = document.ActiveText();
		auto const original_pixels = Capture();
		auto read_source = [] {
			std::ifstream source("workspace.ass", std::ios::binary);
			Require(static_cast<bool>(source), "Could not read persisted subtitle source");
			return std::string{std::istreambuf_iterator<char>{source}, std::istreambuf_iterator<char>{}};
		};
		auto const source_bytes = read_source();
		std::ofstream timecodes("timecodes-draft-vfr.txt");
		timecodes << "# timecode format v2\n";
		for (int frame = 0; frame < 75; ++frame)
			timecodes << frame * 40 + (frame >= 24 ? 40 : 0) << '\n';
		timecodes.close();
		Require(static_cast<bool>(timecodes), "Could not write real irregular timecodes");
		auto native_click = [&](GuiControl *control) {
			window->ForceCalculateSizeImmediately();
			auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
			Require(control->GetVisuallyEnabled() && control->GetBoundsComposition()->GetEventuallyVisible() && bounds.Width() > 0 && bounds.Height() > 0,
					"Timecodes draft native input addressed a hidden or disabled control");
			io->Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		};
		auto native_text = [&](GuiControl *control, vl::WString const& text) {
			native_click(control);
			io->Run(L"!KeyPress:Ctrl+A");
			io->Run(vl::WString(L"!Type:") + text);
		};
		auto *body = editor.GetTextEditor();
		auto const unicode_body = original_body + " Ω😀";
		native_click(body);
		io->Run(L"!KeyPress:Ctrl+End");
		io->Run(L"!Type: Ω😀");
		Require(document.ActiveText() == unicode_body && body->GetText() == ToGac(unicode_body) && document.CanUndo(),
				"Native Unicode body input did not reach the live document and real undo history");
		queue.Until([&] { return !video.Snapshot().frame_pending && !video.Snapshot().subtitles_pending; });
		auto const unicode_pixels = Capture();
		std::array<int, 4> events{};
		agi::signal::Connection content_connection = document.AddContentChangedListener([&] { ++events[0]; });
		agi::signal::Connection active_connection = document.AddActiveLineChangedListener([&] { ++events[1]; });
		agi::signal::Connection selected_connection = document.AddSelectedSetChangedListener([&] { ++events[2]; });
		agi::signal::Connection caret_connection = document.AddTextSelectionChangedListener([&] { ++events[3]; });
		auto entries = [&] {
			std::vector<std::string> result;
			for (auto const& line : document.ReadOnlyFile()->Events)
				result.push_back(line.GetEntryData());
			return result;
		};
		auto const committed_entries = entries();
		auto const revision = document.Revision();
		auto const selected = document.SelectedRows();
		auto const active = document.ActiveRow(), anchor = document.AnchorRow();
		auto const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
		auto const path = document.Path();
		auto const ids = document.QueryRows(0, 2).rows;
		auto const video_generation = video.Snapshot().source_generation;
		std::ofstream trace("timecodes-draft-preservation.tsv");
		std::ofstream event_trace("timecodes-draft-events.tsv");
		std::ofstream actual_trace("timecodes-draft-actual.tsv");
		std::ofstream cell_trace("timecodes-draft-realized-cells.tsv");
		cell_trace << "phase\tstart\tend\n";
		actual_trace << "phase\tmode\tstart\tend\tduration\trange-start-ms\trange-end-ms\n";
		trace << "phase\tmode\tstart\tend\tduration\tactor\teffect\tlayer\tmargin\tcaret-begin\tcaret-end\tframe\trevision\tcontent-events\tactive-events\tselected-events\tcaret-events\n";
		event_trace << "phase\trow\tid\tevent\n";
		auto stage = [&](wchar_t const *start, wchar_t const *end, wchar_t const *duration) {
			native_text(editor.GetStartEditor(), vl::WString(start));
			native_text(editor.GetEndEditor(), vl::WString(end));
			native_text(editor.GetDurationEditor(), vl::WString(duration));
			native_text(editor.GetActorEditor(), L"Pending Actor Ω");
			native_text(editor.GetEffectEditor(), L"Pending Effect café");
			native_text(editor.GetLayerEditor(), L"-");
			native_text(editor.GetMarginEditor(0), L"oops");
			native_click(body);
			io->Run(L"!KeyPress:Ctrl+Home");
			io->Run(L"!KeyPress:Ctrl+Shift+End");
			auto const selection = document.TextSelection();
			Require(body->GetCaretBegin() == TextPos(0, 0) && body->GetCaretEnd() == TextPos(0, ToGac(unicode_body).Length()) &&
						selection.insertion_point == ToGac(unicode_body).Length() && selection.selection_start == 0 && selection.selection_end == ToGac(unicode_body).Length(),
					"Native Unicode body selection did not cover the exact UTF-16 range");
		};
		auto realized_times = [&] {
			auto *grid = editor.GetGrid();
			std::array<Rect, 2> columns;
			std::vector<GuiGraphicsComposition *> pending{grid->GetBoundsComposition()};
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				if (auto *header = dynamic_cast<GuiListViewColumnHeader *>(node->GetAssociatedControl()); header && (header->GetText() == L"Start" || header->GetText() == L"End"))
					columns[header->GetText() == L"Start" ? 0 : 1] = header->GetBoundsComposition()->GetGlobalBounds();
				for (auto *child : node->Children())
					pending.push_back(child);
			}
			auto *style = grid->GetArranger()->GetVisibleStyle(1);
			Require(style && columns[0].Width() > 0 && columns[1].Width() > 0, "Actual selected row or native time-column headers missing");
			pending = {style};
			std::array<vl::WString, 2> text;
			std::array<bool, 2> found{};
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				auto const bounds = node->GetGlobalBounds();
				if (auto label = node->GetOwnedElement().Cast<elements::GuiSolidLabelElement>(); label && node->GetEventuallyVisible() && bounds.Width() > 0 && bounds.Height() > 0) {
					for (std::size_t column = 0; column < columns.size(); ++column) {
						if (bounds.x1 < columns[column].x1 || bounds.x1 >= columns[column].x2)
							continue;
						Require(!found[column], "Actual time column contains ambiguous realized labels");
						found[column] = true;
						text[column] = label->GetText();
					}
				}
				for (auto *child : node->Children())
					pending.push_back(child);
			}
			Require(found[0] && found[1], "Actual realized Start/End labels unavailable");
			return text;
		};
		auto verify = [&](char const *phase, wchar_t const *start, wchar_t const *end, wchar_t const *duration,
						  std::pair<std::int64_t, std::int64_t> range, std::array<int, 4> const& expected_events, aegisub::gacui::SubtitleTextSelection const& selection) {
			Require(Capture() == unicode_pixels, std::string(phase) + ": settled timecode/display refresh changed actual Unicode subtitle pixels");
			auto const grid_text = realized_times();
			bool const frame_mode = std::string_view(phase).starts_with("frame-");
			bool const vfr_phase = std::string_view(phase) == "frame-vfr-loaded";
			vl::WString const committed_start = frame_mode ? (vfr_phase ? L"24" : L"25") : L"0:00:01.00";
			vl::WString const committed_end = frame_mode ? (vfr_phase ? L"68" : L"69") : L"0:00:02.80";
			cell_trace << phase << '\t' << FromGac(grid_text[0]) << '\t' << FromGac(grid_text[1]) << '\n'
					   << std::flush;
			Require(editor.GetTimeDisplayMode() == (frame_mode ? SubtitleTimeDisplayMode::Frame : SubtitleTimeDisplayMode::Ass) &&
						grid_text[0] == committed_start && grid_text[1] == committed_end,
					std::string(phase) + ": actual realized time labels differ from independent committed ASS/CFR/VFR literals: " + FromGac(grid_text[0]) + "," + FromGac(grid_text[1]));
			auto const actual_range = editor.GetTimingRange();
			auto const actual_start = FromGac(editor.GetStartEditor()->GetText());
			auto const actual_end = FromGac(editor.GetEndEditor()->GetText());
			auto const actual_duration = FromGac(editor.GetDurationEditor()->GetText());
			auto const actual_mode = static_cast<int>(editor.GetTimeDisplayMode());
			auto const actual_range_text = actual_range ? std::to_string(actual_range->first) + "," + std::to_string(actual_range->second) : "unavailable";
			actual_trace << phase << '	' << actual_mode << '	' << actual_start << '	' << actual_end << '	' << actual_duration << '	'
						 << (actual_range ? std::to_string(actual_range->first) : "unavailable") << '	' << (actual_range ? std::to_string(actual_range->second) : "unavailable") << '\n'
						 << std::flush;
			Require(editor.HasDraft() && editor.GetStartEditor()->GetText() == vl::WString(start) && editor.GetEndEditor()->GetText() == vl::WString(end) &&
						editor.GetDurationEditor()->GetText() == vl::WString(duration) && actual_range == std::optional{range},
					std::string(phase) + ": timecodes changed pending timing or its independent CFR/VFR projection: actual mode=" + std::to_string(actual_mode) +
						" start=" + actual_start + " end=" + actual_end + " duration=" + actual_duration + " range=" + actual_range_text);
			Require(editor.GetActorEditor()->GetText() == L"Pending Actor Ω" && editor.GetEffectEditor()->GetText() == L"Pending Effect café" &&
						editor.GetLayerEditor()->GetText() == L"-" && editor.GetMarginEditor(0)->GetText() == L"oops",
					std::string(phase) + ": timecode callback reloaded raw metadata or invalid integer input");
			auto const current_selection = document.TextSelection();
			Require(body->GetText() == ToGac(unicode_body) && document.ActiveText() == unicode_body && body->GetCaretBegin() == TextPos(0, 0) &&
						body->GetCaretEnd() == TextPos(0, ToGac(unicode_body).Length()) && current_selection.insertion_point == selection.insertion_point &&
						current_selection.selection_start == selection.selection_start && current_selection.selection_end == selection.selection_end && events == expected_events,
					std::string(phase) + ": callback changed Unicode body, UTF-16 caret/selection or independent document events");
			auto rows = document.QueryRows(0, 2).rows;
			Require(document.Path() == path && read_source() == source_bytes && entries() == committed_entries && document.Revision() == revision &&
						document.SelectedRows() == selected && document.ActiveRow() == active && document.AnchorRow() == anchor && document.IsModified() == modified &&
						document.CanUndo() == undo && document.CanRedo() == redo && rows[0].line_id == ids[0].line_id && rows[1].line_id == ids[1].line_id &&
						rows[1].start_ms == 1000 && rows[1].end_ms == 2800 && video.Snapshot().source_generation == video_generation &&
						video.Snapshot().displayed_frame == 25 && errors.empty(),
					std::string(phase) + ": callback changed committed source/IDs/selection/history or original video frame");
			trace << phase << '\t' << static_cast<int>(editor.GetTimeDisplayMode()) << '\t' << FromGac(editor.GetStartEditor()->GetText()) << '\t' << FromGac(editor.GetEndEditor()->GetText())
				  << '\t' << FromGac(editor.GetDurationEditor()->GetText()) << '\t' << FromGac(editor.GetActorEditor()->GetText()) << '\t' << FromGac(editor.GetEffectEditor()->GetText())
				  << '\t' << FromGac(editor.GetLayerEditor()->GetText()) << '\t' << FromGac(editor.GetMarginEditor(0)->GetText()) << "\t0,0\t0," << ToGac(unicode_body).Length()
				  << '\t' << video.Snapshot().displayed_frame << '\t' << document.Revision();
			for (int count : events)
				trace << '\t' << count;
			trace << '\n';
			for (std::size_t row = 0; row < rows.size(); ++row)
				event_trace << phase << '\t' << row << '\t' << rows[row].line_id << '\t' << committed_entries[row] << '\n';
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::CaptureWindow(*window, std::string("timecodes-draft-") + phase + ".bmp");
		};
		stage(L"0:00:01.37", L"0:00:02.43", L"0:00:01.06");
		auto expected_events = events;
		auto selection = document.TextSelection();
		verify("ass-native-draft", L"0:00:01.37", L"0:00:02.43", L"0:00:01.06", {1370, 2430}, expected_events, selection);
		video.LoadTimecodes("timecodes-draft-vfr.txt");
		Require(video.Snapshot().timecodes_file == "timecodes-draft-vfr.txt" && video.Snapshot().summary.timecodes.IsVFR(), "Real VFR load did not replace source timing");
		verify("ass-vfr-loaded", L"0:00:01.37", L"0:00:02.43", L"0:00:01.06", {1370, 2430}, expected_events, selection);
		video.CloseTimecodes();
		Require(video.Snapshot().timecodes_file.empty() && !video.Snapshot().summary.timecodes.IsVFR(), "Close timecodes did not restore actual provider CFR");
		verify("ass-cfr-restored", L"0:00:01.37", L"0:00:02.43", L"0:00:01.06", {1370, 2430}, expected_events, selection);
		native_click(editor.GetTimeModeButton(SubtitleTimeDisplayMode::Frame));
		Require(editor.GetTimeDisplayMode() == SubtitleTimeDisplayMode::Frame, "Native Frame mode did not become active");
		verify("frame-native-draft", L"35", L"60", L"26", {1370, 2430}, expected_events, selection);
		video.LoadTimecodes("timecodes-draft-vfr.txt");
		verify("frame-vfr-loaded", L"34", L"59", L"26", {1370, 2430}, expected_events, selection);
		auto *cells = dynamic_cast<list::IListViewItemView *>(editor.GetGrid()->GetItemProvider()->RequestView(list::IListViewItemView::Identifier));
		Require(cells && cells->GetSubItem(1, 1) == L"24" && cells->GetSubItem(1, 2) == L"68", "Frame-mode grid projection used draft timing instead of unchanged committed VFR boundaries");
		video.CloseTimecodes();
		verify("frame-cfr-restored", L"35", L"60", L"26", {1370, 2430}, expected_events, selection);
		Require(cells->GetSubItem(1, 1) == L"25" && cells->GetSubItem(1, 2) == L"69", "Close-timecodes grid projection failed to restore literal committed CFR boundaries");
		native_click(editor.GetTimeModeButton(SubtitleTimeDisplayMode::Ass));
		verify("ass-after-frame", L"0:00:01.37", L"0:00:02.43", L"0:00:01.06", {1370, 2430}, expected_events, selection);
		editor.DiscardDraft();
		NativeEditorMenuClick("Edit", EditorAction::Undo);
		Require(!editor.HasDraft() && document.ActiveText() == original_body && body->GetText() == ToGac(original_body) && read_source() == source_bytes,
				"Explicit discard/Undo did not restore the original source body after the focused scenario");
		queue.Until([&] { return !video.Snapshot().frame_pending && !video.Snapshot().subtitles_pending; });
		Require(Capture() == original_pixels, "Timecode draft cleanup did not restore original actual subtitle pixels");
		NativeGridSelectRow(0);
		auto before = video.DebugAcceptedFrameCount();
		video.Seek(0);
		WaitFrame(before, 0);
		Require(Capture() == initial_pixels && static_cast<bool>(trace) && static_cast<bool>(event_trace) && static_cast<bool>(cell_trace), "Timecode draft scenario failed original viewport restoration or artifact writes");
		Pass("WorkspaceTimecodesDraftPreservation");
	}

	void MainToolbarVisibleSelection() {
		auto& editor = workspace->Editor();
		auto& video = workspace->Video();
		auto const& toolbar = editor.GetMainToolbarButtons();
		auto const revision = document.Revision();
		auto const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
		Require(document.RowCount() == 2, "Select Visible fixture must contain its two representative lines");
		auto lines = [&] {
			auto const& events = document.ReadOnlyFile()->Events;
			return std::array{events.front().GetEntryData(), events.back().GetEntryData()};
		};
		auto const original_lines = lines();
		int content_changes = 0, commits = 0;
		agi::signal::Connection content_connection = document.AddContentChangedListener([&] { ++content_changes; });
		agi::signal::Connection commit_connection = document.AddCommitDetailsListener([&](AssFileCommitDetails const&) { ++commits; });
		std::ofstream trace("main-toolbar-visible-selection.tsv");
		trace << "phase\tui-revision\tcontent-changes\tcommits\n";
		auto record = [&](char const *phase) { trace << phase << '\t' << document.Revision() << '\t' << content_changes << '\t' << commits << '\n'; };
		record("initial");
		auto before = video.DebugAcceptedFrameCount();
		video.Seek(25);
		WaitFrame(before, 25);
		Require(toolbar[10].second->GetEnabled(), "Displayed video did not enable Select Visible toolbar");
		NativeToolbarClick(toolbar[10].second);
		Require(document.SelectedRows() == std::vector<int>{1} && document.ActiveRow() == 1 &&
					FromGac(editor.GetTextEditor()->GetText()) == document.ActiveText(),
				"Native Select Visible did not select, activate and project the first committed visible line into the edit box");
		record("first-visible");
		auto const selected_revision = document.Revision();
		Require(editor.SetTimingDraft(1200, 2500), "Could not stage Select Visible timing guard");
		auto const start = editor.GetStartEditor()->GetText(), end = editor.GetEndEditor()->GetText();
		Require(!toolbar[10].second->GetEnabled(), "Select Visible stayed enabled with an unapplied timing draft");
		NativeToolbarClick(toolbar[10].second);
		Require(editor.HasDraft() && editor.GetStartEditor()->GetText() == start && editor.GetEndEditor()->GetText() == end &&
					document.SelectedRows() == std::vector<int>{1} && document.ActiveRow() == 1 && document.Revision() == selected_revision,
				"Disabled Select Visible discarded timing draft or changed row authority");
		editor.DiscardDraft();
		before = video.DebugAcceptedFrameCount();
		video.Seek(74);
		WaitFrame(before, 74);
		NativeToolbarClick(toolbar[10].second);
		Require(document.SelectedRows().empty() && document.ActiveRow() == 1,
				"Empty Select Visible did not clear selection while retaining the active line");
		record("empty-visible");
		Require(lines() == original_lines && content_changes == 0 && commits == 0 && document.Revision() > revision &&
					document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo,
				"Select Visible changed subtitle contents/history or failed to invalidate its selection projection: revision=" +
					std::to_string(revision) + "->" + std::to_string(document.Revision()) + ", content=" + std::to_string(content_changes) +
					", commits=" + std::to_string(commits) + ", modified=" + std::to_string(modified) + "->" + std::to_string(document.IsModified()) +
					", undo=" + std::to_string(undo) + "->" + std::to_string(document.CanUndo()) +
					", redo=" + std::to_string(redo) + "->" + std::to_string(document.CanRedo()));
		NativeGridSelectRow(0);
		before = video.DebugAcceptedFrameCount();
		video.Seek(0);
		WaitFrame(before, 0);
		Require(Capture() == initial_pixels && static_cast<bool>(trace), "Select Visible scene did not restore its original pixels or write evidence");
		Pass("WorkspaceNativeVisibleSelectionPreservesHistoryAndDraft");
	}

	void MainToolbarTagDisplay() {
		auto& editor = workspace->Editor();
		auto const& toolbar = editor.GetMainToolbarButtons();
		auto const mode = OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt();
		auto const revision = document.Revision();
		auto const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
		auto const selected = document.SelectedRows();
		auto const active = document.ActiveRow();
		Require(document.ActiveRow() == 0 && document.ActiveText() == InitialText && FromGac(editor.GetTextEditor()->GetText()) == InitialText,
				"Tag display capture did not start from synchronized first-line edit-box text");
		Require(editor.SetTimingDraft(1200, 2500), "Could not stage tag display timing-draft preservation");
		auto const start = editor.GetStartEditor()->GetText(), end = editor.GetEndEditor()->GetText();
		auto *cells = dynamic_cast<list::IListViewItemView *>(editor.GetGrid()->GetItemProvider()->RequestView(list::IListViewItemView::Identifier));
		Require(cells != nullptr, "Native subtitle grid does not expose its rendered cell view");
		OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(0);
		std::ofstream trace("main-toolbar-tag-display.tsv");
		trace << "mode\trow-zero-rendered-text\n";
		for (int expected = 0; expected < 3; ++expected) {
			std::array const tag_commands{"grid/tags/show", "grid/tags/simplify", "grid/tags/hide"};
			for (int repeat = 0; repeat < 2; ++repeat) {
				if (repeat == 0) {
					OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt((expected + 2) % 3);
					Require(workspace->MediaCommands().GetMenuItem(tag_commands[(expected + 2) % 3])->GetSelected(),
							"External tag option update did not refresh native radio selection");
				}
				Require(editor.QueryCommand(tag_commands[expected]).enabled && editor.ExecuteCommand(tag_commands[expected]),
						"Direct tag display command was not available with a pending timing draft");
				Require(OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() == expected, "Direct tag display command did not select its fixed shared mode");
				for (int candidate = 0; candidate < 3; ++candidate) {
					auto state = editor.QueryCommand(tag_commands[candidate]);
					auto *item = workspace->MediaCommands().GetMenuItem(tag_commands[candidate]);
					Require(state.exists && state.enabled && state.checked == (candidate == expected) && item && item->GetSelected() == state.checked,
							"Direct tag display radio state disagrees with the shared option or native menu");
				}
				Require(editor.HasDraft() && editor.GetStartEditor()->GetText() == start && editor.GetEndEditor()->GetText() == end &&
							document.SelectedRows() == selected && document.ActiveRow() == active && document.Revision() == revision &&
							document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo,
						"Direct tag display command changed draft, selection or document history");
			}
			auto const rendered = cells->GetSubItem(0, static_cast<vl::vint>(aegisub::grid::SubtitleGridColumn::Text) - 1);
			auto const expected_text = expected == 0 ? ToGac(InitialText) : expected == 1 ? ToGac(OPT_GET("Subtitle/Grid/Hide Overrides Char")->GetString() + "MMMM")
																						  : vl::WString(L"MMMM");
			Require(rendered == expected_text && editor.GetGrid()->GetItemProvider()->GetTextValue(0) == expected_text,
					"Tag display mode did not reach native grid rendering and text value");
			trace << expected << '\t' << FromGac(rendered) << '\n';
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			aegisub::gacui::smoke::CaptureWindow(*window, "main-toolbar-grid-tags-" + std::to_string(expected) + ".bmp");
			NativeToolbarClick(toolbar[28].second);
			Require(OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt() == (expected + 1) % 3, "Native tag toolbar did not advance its shared display mode");
			Require(editor.HasDraft() && editor.GetStartEditor()->GetText() == start && editor.GetEndEditor()->GetText() == end &&
						document.SelectedRows() == selected && document.ActiveRow() == active && document.Revision() == revision &&
						document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo,
					"Tag cycling discarded timing draft or changed shared subtitles, row authority or history");
		}
		OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(mode);
		editor.DiscardDraft();
		Require(Capture() == initial_pixels && static_cast<bool>(trace), "Tag display scene did not restore its original pixels or write evidence");
		Pass("WorkspaceNativeTagModesPreserveHistoryAndDraft");
	}

	void MainToolbarSnapActions() {
		auto const start = document.ActiveLine()->Start.GetMillisecond();
		auto const end = document.ActiveLine()->End.GetMillisecond();
		for (auto action : {EditorAction::SnapStart, EditorAction::SnapEnd}) {
			auto *button = workspace->Editor().GetButton(action);
			Require(button->GetEnabled(), "A loaded displayed frame did not enable its toolbar snap action");
			auto accepted = workspace->Video().DebugAcceptedFrameCount();
			workspace->Video().Seek(10);
			WaitFrame(accepted, 10);
			auto const revision = document.Revision();
			NativeToolbarClick(button);
			Require(document.Revision() > revision && document.IsModified() && document.CanUndo() &&
						(action == EditorAction::SnapStart ? document.ActiveLine()->Start.GetMillisecond() == 380 : document.ActiveLine()->End.GetMillisecond() == 420),
					"Native toolbar frame snapping did not commit the displayed 25 fps frame boundary");
			Click(EditorAction::Undo);
			Require(document.ActiveLine()->Start.GetMillisecond() == start && document.ActiveLine()->End.GetMillisecond() == end,
					"Undo did not restore the toolbar snap timing");
		}
		auto accepted = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(accepted, 0);
		Pass("WorkspaceNativeMainToolbarSnapActionsPublishSharedTiming");
	}

	void Ui07DrainClose(HWND handle, Clock::time_point deadline) {
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count) {
			Require(Clock::now() < deadline, "UI07 close exceeded its scenario deadline");
			DispatchMessageW(&message);
		}
		Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE) && Clock::now() < deadline,
				"UI07 native close did not finish within its finite bound");
	}

	void Ui07Click(GuiWindow& host, GuiControl *control, Clock::time_point deadline, bool enabled = true, bool hover = false) {
		Require(Clock::now() < deadline && control, "UI07 native target is missing or its scenario expired");
		host.ForceCalculateSizeImmediately();
		aegisub::gacui::smoke::FlushOwnedWindowTasks(host, aegisub::gacui::smoke::RequireIsolatedKeyDesktop, deadline);
		auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
		auto const client = host.GetClientSize();
		auto *native = host.GetNativeWindow();
		Require(native && native->IsVisible(), "UI07 input requires its visible actual native host");
		auto const first = native->Convert(Point(bounds.x1, bounds.y1));
		auto const last = native->Convert(Point(bounds.x2, bounds.y2));
		auto const native_client = native->GetClientSize();
		std::ofstream target("ui07-native-targets.tsv", std::ios::app);
		target << reinterpret_cast<std::uintptr_t>(native) << '\t' << reinterpret_cast<std::uintptr_t>(control) << '\t'
			   << first.x.value << '\t' << first.y.value << '\t' << last.x.value << '\t' << last.y.value << '\t'
			   << native_client.x.value << '\t' << native_client.y.value << '\n'
			   << std::flush;
		Require(static_cast<bool>(target), "Cannot retain UI07 native input geometry");
		Require(first.x.value >= 0 && first.y.value >= 0 && last.x.value <= native_client.x.value && last.y.value <= native_client.y.value,
				"UI07 complete target bounds are clipped by the actual native client");
		Require(control->GetVisible() && control->GetRelatedControlHost() == &host && control->GetEnabled() == enabled &&
					bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y,
				"UI07 native target has the wrong host, enabled state or client geometry");
		for (auto *parent = control->GetBoundsComposition()->GetParent(); parent; parent = parent->GetParent()) {
			auto const area = parent->GetGlobalBounds();
			Require(bounds.x1 >= area.x1 && bounds.y1 >= area.y1 && bounds.x2 <= area.x2 && bounds.y2 <= area.y2,
					"UI07 native target is clipped by an ancestor");
		}
		aegisub::gacui::smoke::OwnedKeyIo input(host);
		input.Run(vl::WString(hover ? L"!MouseMove:" : L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		Require(Clock::now() < deadline, "UI07 native input exceeded its scenario deadline");
	}

	void Ui07Menu(WorkspaceWindow& target, GuiWindow& host, aegisub::gacui::WorkspaceLayout& view,
				  char const *menu, char const *command, Clock::time_point deadline, bool enabled = true) {
		auto *owner = view.GetMenuView().top_level.at(menu);
		Ui07Click(host, owner, deadline);
		Require(owner->GetSubMenuOpening(), "UI07 native menu owner did not open its popup");
		auto *popup = owner->GetToolstripSubMenu();
		auto const handle = windows::GetWindowsForm(popup->GetNativeWindow())->GetWindowHandle();
		auto *item = target.MediaCommands().GetMenuItem(command);
		Require(item && item->GetToolstripSubMenu() == nullptr && target.Editor().QueryCommand(command).exists &&
					target.Editor().QueryCommand(command).enabled == enabled,
				"UI07 regular menu leaf or shared command state is missing");
		Ui07Click(*popup, item, deadline, enabled);
		if (!enabled && owner->GetSubMenuOpening()) {
			aegisub::gacui::smoke::OwnedKeyIo input(*popup);
			input.Run(L"!KeyPress:Esc");
		}
		Ui07DrainClose(handle, deadline);
		Require(!owner->GetSubMenuOpening(), "UI07 native menu popup remained open after its transaction");
	}

	void Ui07Type(GuiWindow& host, GuiSinglelineTextBox *field, wchar_t const *text, Clock::time_point deadline) {
		Ui07Click(host, field, deadline);
		aegisub::gacui::smoke::OwnedKeyIo input(host);
		input.Run(L"!KeyPress:Ctrl+A");
		input.Run(vl::WString(L"!Type:") + text);
		Require(field->GetText() == text && Clock::now() < deadline, "UI07 native text input did not reach its exact field");
	}

	void Ui07MenuInventoryAndNoDocumentGuards() {
		auto const deadline = Clock::now() + std::chrono::seconds(15);
		Require(!document.HasDocument(), "UI07 no-document scenario ran after subtitle adoption");
		auto const revision = document.Revision(), committed = document.CommittedRevision();
		auto const selected = document.SelectedRows();
		auto const active = document.ActiveRow(), anchor = document.AnchorRow();
		auto const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
		std::ofstream trace("ui07-menu-inventory.tsv");
		trace << "menu\tcommand\tindex\tprevious\tnext\tenabled\n";
		for (auto const& route : std::array{
				 std::array{"Subtitle", "tool/line/select", "grid/swap", "subtitle/select/all"},
				 std::array{"Timing", "tool/time/postprocess", "time/shift", "tool/time/kanji"}}) {
			auto *popup = layout->GetMenuView().top_level.at(route[0])->GetToolstripSubMenu();
			auto& items = popup->GetToolstripItems();
			auto *item = workspace->MediaCommands().GetMenuItem(route[1]);
			auto *previous = workspace->MediaCommands().GetMenuItem(route[2]);
			auto *next = workspace->MediaCommands().GetMenuItem(route[3]);
			Require(item && previous && next && item->GetRelatedControlHost() == popup && item->GetToolstripSubMenu() == nullptr,
					"UI07 command is not a real leaf of its regular native menu");
			auto const index = items.IndexOf(item);
			Require(index > 0 && index + 1 < items.Count() && items[index - 1] == previous && items[index + 1] == next,
					"UI07 menu command did not preserve its reference tool group ordering");
			Require(item->GetVisible() && item->GetText().Length() > 0 && !item->GetEnabled() &&
						!workspace->Editor().QueryCommand(route[1]).enabled,
					"UI07 no-document menu guard diverged from its registered command");
			trace << route[0] << '\t' << route[1] << '\t' << index << '\t' << route[2] << '\t' << route[3] << "\t0\n";
			Ui07Menu(*workspace, *window, *layout, route[0], route[1], deadline, false);
		}
		Require(!workspace->Editor().GetSelectLinesDialog() && !workspace->Editor().GetTimingProcessorDialog() &&
					!document.HasDocument() && document.Revision() == revision && document.CommittedRevision() == committed &&
					document.SelectedRows() == selected && document.ActiveRow() == active && document.AnchorRow() == anchor &&
					document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo,
				"UI07 disabled native menu input created a dialog or changed the empty workspace");
		trace.close();
		Require(static_cast<bool>(trace) && Clock::now() < deadline, "UI07 menu inventory artifact close failed or scenario expired");
		Pass("WorkspaceUi07NativeMenuInventoryAndNoDocumentGuards");
	}

	void Ui07SelectLinesNativeSingleton() {
		auto const deadline = Clock::now() + std::chrono::seconds(15);
		auto& editor = workspace->Editor();
		std::array const keys{"Condition", "Mode", "Field", "Action"};
		std::array<std::int64_t, 4> values;
		for (std::size_t index = 0; index < keys.size(); ++index)
			values[index] = OPT_GET(std::string("Tool/Select Lines/") + keys[index])->GetInt();
		auto const option_text = OPT_GET("Tool/Select Lines/Text")->GetString();
		auto const option_case = OPT_GET("Tool/Select Lines/Match/Case")->GetBool();
		auto const option_dialogue = OPT_GET("Tool/Select Lines/Match/Dialogue")->GetBool();
		auto const option_comment = OPT_GET("Tool/Select Lines/Match/Comment")->GetBool();
		auto restore_values = [&] {
			for (std::size_t index = 0; index < keys.size(); ++index)
				OPT_SET(std::string("Tool/Select Lines/") + keys[index])->SetInt(values[index]);
			OPT_SET("Tool/Select Lines/Text")->SetString(option_text);
			OPT_SET("Tool/Select Lines/Match/Case")->SetBool(option_case);
			OPT_SET("Tool/Select Lines/Match/Dialogue")->SetBool(option_dialogue);
			OPT_SET("Tool/Select Lines/Match/Comment")->SetBool(option_comment);
		};
		auto restore_options = agi::make_scope_exit([&] { restore_values(); });
		Require(document.RowCount() == 2 && document.SelectedRows() == std::vector<int>{0} && document.ActiveRow() == 0 && !editor.HasDraft(),
				"UI07 Select Lines did not receive the restored representative two-line fixture");
		auto entries = [&] {
			std::vector<std::string> result;
			for (auto const& line : document.ReadOnlyFile()->Events)
				result.push_back(line.GetEntryData());
			return result;
		};
		auto const original = entries();
		auto const revision = document.Revision(), committed = document.CommittedRevision();
		auto const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
		int content = 0;
		agi::signal::Connection connection = document.AddContentChangedListener([&] { ++content; });
		Require(editor.SetTimingDraft(80, 880), "UI07 could not stage its pending timing draft");
		auto const start = editor.GetStartEditor()->GetText(), end = editor.GetEndEditor()->GetText();
		auto const body = editor.GetTextEditor()->GetText();
		std::ofstream trace("ui07-select-lines.tsv");
		trace << "phase\trevision\tcommitted\tselected-count\tactive\tdraft\tcontent\n";
		auto record = [&](char const *phase) {
			trace << phase << '\t' << document.Revision() << '\t' << document.CommittedRevision() << '\t' << document.SelectedRows().size()
				  << '\t' << document.ActiveRow() << '\t' << editor.HasDraft() << '\t' << content << '\n';
		};
		Ui07Menu(*workspace, *window, *layout, "Subtitle", "tool/line/select", deadline);
		auto *dialog = editor.GetSelectLinesDialog();
		Require(dialog && dialog->IsOpen() && window->GetEnabled() && !editor.CommandsBlocked(), "UI07 Select Lines did not open its existing modeless owner");
		auto *host = dialog->GetWindow();
		auto *native = host->GetNativeWindow();
		auto const handle = windows::GetWindowsForm(native)->GetWindowHandle();
		auto const owner_handle = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		std::ofstream ownership("ui07-select-lines-owner.tsv");
		ownership << "dialog\towner\tget_parent\tgw_owner\tstyle\tgui_parent_matches\n"
				  << handle << '\t' << owner_handle << '\t' << GetParent(handle) << '\t' << GetWindow(handle, GW_OWNER) << '\t'
				  << GetWindowLongPtrW(handle, GWL_STYLE) << '\t' << (native->GetParent() == window->GetNativeWindow()) << '\n';
		ownership.close();
		Require(static_cast<bool>(ownership), "UI07 could not retain modeless native ownership diagnostics");
		Require(native->GetParent() == window->GetNativeWindow() && GetWindow(handle, GW_OWNER) == owner_handle,
				"UI07 modeless dialog has the wrong native owner");
		Ui07Menu(*workspace, *window, *layout, "Subtitle", "tool/line/select", deadline);
		Require(editor.GetSelectLinesDialog() == dialog && dialog->GetWindow() == host && host->GetNativeWindow() == native &&
					windows::GetWindowsForm(native)->GetWindowHandle() == handle && dialog->IsOpen(),
				"UI07 repeated native entry replaced the Select Lines singleton");
		Ui07Click(*window, editor.GetStartEditor(), deadline);
		io->Run(L"!KeyPress:Ctrl+A");
		Require(window->GetGraphicsHost()->GetFocusedComposition() == editor.GetStartEditor()->GetFocusableComposition() &&
					editor.GetStartEditor()->GetCaretBegin() != editor.GetStartEditor()->GetCaretEnd(),
				"UI07 modeless selection owner prevented native editor interaction");
		Require(document.Revision() == revision && document.SelectedRows() == std::vector<int>{0}, "UI07 opening or raising selection changed the document authority");
		record("raised-owner-editable");
		for (auto name : {"matches", "regex", "textField", "set"})
			Ui07Click(*host, dialog->GetButton(name), deadline);
		auto *dialogue = dynamic_cast<GuiSelectableButton *>(dialog->GetButton("dialogue"));
		Require(dialogue != nullptr, "UI07 Select Lines dialogue selector is missing");
		if (!dialogue->GetSelected())
			Ui07Click(*host, dialogue, deadline);
		Ui07Type(*host, dialog->GetMatchText(), L"MMMM|WWW", deadline);
		Ui07Click(*host, dialog->GetButton("apply"), deadline);
		Require(dialog->IsOpen() && document.SelectedRows() == std::vector<int>({0, 1}) && document.ActiveRow() == 0 &&
					entries() == original && document.CommittedRevision() == committed && content == 0 &&
					document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo && editor.HasDraft() &&
					editor.GetStartEditor()->GetText() == start && editor.GetEndEditor()->GetText() == end && editor.GetTextEditor()->GetText() == body,
				"UI07 matching Apply did not select both committed lines while preserving same-active draft, events and global history");
		record("apply-two-real-matches");
		auto const applied_revision = document.Revision();
		Ui07Type(*host, dialog->GetMatchText(), L"unapplied query must not select lines", deadline);
		Ui07Click(*host, dialog->GetButton("cancel"), deadline);
		Ui07DrainClose(handle, deadline);
		queue.Flush();
		Require(!dialog->IsOpen() && window->GetEnabled() && !editor.CommandsBlocked() && document.Revision() == applied_revision &&
					document.SelectedRows() == std::vector<int>({0, 1}) && document.ActiveRow() == 0 && entries() == original &&
					document.CommittedRevision() == committed && content == 0 && document.IsModified() == modified && document.CanUndo() == undo &&
					document.CanRedo() == redo && editor.HasDraft() && editor.GetStartEditor()->GetText() == start && editor.GetEndEditor()->GetText() == end &&
					editor.GetTextEditor()->GetText() == body,
				"UI07 Cancel applied its unsubmitted query or damaged selection, content, draft or history");
		record("cancel-unapplied-query");
		restore_values();
		Ui07Menu(*workspace, *window, *layout, "Subtitle", "tool/line/select", deadline);
		dialog = editor.GetSelectLinesDialog();
		Require(dialog && dialog->IsOpen() && FromGac(dialog->GetMatchText()->GetText()) == option_text,
				"UI07 restored selection preferences did not seed the replacement closed-dialog owner");
		auto const restored_handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
		Ui07Click(*dialog->GetWindow(), dialog->GetButton("cancel"), deadline);
		Ui07DrainClose(restored_handle, deadline);
		Require(!dialog->IsOpen() && OPT_GET("Tool/Select Lines/Text")->GetString() == option_text &&
					OPT_GET("Tool/Select Lines/Match/Case")->GetBool() == option_case &&
					OPT_GET("Tool/Select Lines/Match/Dialogue")->GetBool() == option_dialogue &&
					OPT_GET("Tool/Select Lines/Match/Comment")->GetBool() == option_comment,
				"UI07 closed selection dialog would re-persist temporary test preferences");
		for (std::size_t index = 0; index < keys.size(); ++index)
			Require(OPT_GET(std::string("Tool/Select Lines/") + keys[index])->GetInt() == values[index], "UI07 selection group preferences were not restored");
		editor.DiscardDraft();
		NativeGridSelectRow(0);
		Require(entries() == original && document.SelectedRows() == std::vector<int>{0} && document.ActiveRow() == 0 && !editor.HasDraft() &&
					document.CommittedRevision() == committed && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
					Capture() == initial_pixels && workspace->Video().IsCurrentFrameDrawn(),
				"UI07 Select Lines cleanup failed to restore document, draft, history and rendered subtitle state");
		record("restored");
		trace.close();
		Require(static_cast<bool>(trace) && Clock::now() < deadline, "UI07 selection artifact close failed or scenario expired");
		Pass("WorkspaceUi07SelectLinesNativeSingletonPreservesDraftAndHistory");
	}

	void Ui07TimingPostProcessorNativeModal() {
		auto const deadline = Clock::now() + std::chrono::seconds(15);
		auto const preferences = aegisub::LoadTimingProcessorPreferences(*config::opt);
		auto restore_preferences = agi::make_scope_exit([&] { aegisub::SaveTimingProcessorPreferences(*config::opt, preferences, true); });
		auto const shared_revision = document.Revision(), shared_committed = document.CommittedRevision();
		auto const shared_selected = document.SelectedRows();
		auto const shared_active = document.ActiveRow(), shared_anchor = document.AnchorRow();
		auto const shared_modified = document.IsModified(), shared_undo = document.CanUndo(), shared_redo = document.CanRedo();
		std::vector<std::string> shared_events;
		for (auto const& line : document.ReadOnlyFile()->Events)
			shared_events.push_back(line.GetEntryData());
		SubtitleDocument fixture;
		fixture.Load("workspace.ass");
		aegisub::gacui::SubtitleLoader fixture_loader;
		auto fixture_dialogs = std::make_shared<Dialogs>();
		auto host = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		host->SetClientSize(Size(1100, 1040));
		std::vector<std::string> fixture_errors;
		auto target = std::make_unique<WorkspaceWindow>(*host, fixture, fixture_loader, fixture_dialogs, fixture_dialogs, [&](std::exception_ptr const& error) { fixture_errors.push_back(Describe(error)); }, aegisub::gacui::AudioSessionSourceFactory{}, IsolatedPlayerFactory(), aegisub::gacui::VideoSessionSourceFactory{}, aegisub::gacui::PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, clipboard);
		aegisub::gacui::WorkspaceLayout *view = nullptr;
		std::vector<GuiControl *> pending{host.get()};
		while (!pending.empty()) {
			auto *control = pending.back();
			pending.pop_back();
			if (auto *candidate = dynamic_cast<aegisub::gacui::WorkspaceLayout *>(control)) {
				Require(!view, "UI07 local workspace has duplicate compiled layouts");
				view = candidate;
			}
			for (vl::vint index = 0; index < control->GetChildrenCount(); ++index)
				pending.push_back(control->GetChild(index));
		}
		Require(view, "UI07 local workspace did not mount its real compiled menu layout");
		host->Show();
		auto until = [&](auto const& done) {
			while (!done()) {
				Require(Clock::now() < deadline && GetApplication()->RunOneCycle(), "UI07 local workspace did not finish before its scenario deadline");
				queue.Flush();
				aegisub::gacui::smoke::FlushOwnedWindowTasks(*host);
			}
			Require(Clock::now() < deadline, "UI07 local workspace exceeded its total scenario deadline");
		};
		until([&] { return target->IsAutomationInitialized(); });
		auto& editor = target->Editor();
		auto entries = [&] {
			std::vector<std::string> result;
			for (auto const& line : fixture.ReadOnlyFile()->Events)
				result.push_back(line.GetEntryData());
			return result;
		};
		auto const original = entries();
		auto const revision = fixture.Revision(), committed = fixture.CommittedRevision();
		auto const selected = fixture.SelectedRows();
		auto const active = fixture.ActiveRow(), anchor = fixture.AnchorRow();
		Require(original.size() == 2 && selected == std::vector<int>{0} && active == 0 && !fixture.IsModified() &&
					!fixture.CanUndo() && !fixture.CanRedo() && !editor.HasDraft(),
				"UI07 isolated timing fixture did not start with clean two-line history");
		int content = 0;
		agi::signal::Connection connection = fixture.AddContentChangedListener([&] { ++content; });
		std::ofstream trace("ui07-timing-postprocessor.tsv");
		trace << "phase\trevision\tcommitted\tcontent\tundo\tredo\towner-enabled\tblocked\n";
		auto record = [&](char const *phase) {
			trace << phase << '\t' << fixture.Revision() << '\t' << fixture.CommittedRevision() << '\t' << content << '\t'
				  << fixture.CanUndo() << '\t' << fixture.CanRedo() << '\t' << host->GetEnabled() << '\t' << editor.CommandsBlocked() << '\n';
		};
		auto parity = [&](bool selection, bool timing) {
			target->MediaCommands().RefreshState();
			for (auto const& state : std::array{std::pair{"tool/line/select", selection}, std::pair{"tool/time/postprocess", timing}}) {
				auto *item = target->MediaCommands().GetMenuItem(state.first);
				Require(item && item->GetEnabled() == state.second && editor.QueryCommand(state.first).enabled == state.second,
						"UI07 native menu guard diverged from its existing registered command");
			}
		};
		auto unchanged = [&] {
			Require(entries() == original && fixture.Revision() == revision && fixture.CommittedRevision() == committed &&
						fixture.SelectedRows() == selected && fixture.ActiveRow() == active && fixture.AnchorRow() == anchor &&
						!fixture.IsModified() && !fixture.CanUndo() && !fixture.CanRedo() && content == 0,
					"UI07 guarded or cancelled timing interaction changed actual events, selection, revision or clean history");
		};
		parity(true, true);
		editor.GetStartEditor()->SetText(L"invalid timing");
		Require(editor.HasDraft(), "UI07 invalid timing did not create an editor draft");
		parity(true, false);
		Ui07Menu(*target, *host, *view, "Timing", "tool/time/postprocess", deadline, false);
		Require(!editor.GetTimingProcessorDialog() && editor.GetStartEditor()->GetText() == L"invalid timing", "UI07 invalid-timing menu input opened a dialog or discarded its draft");
		unchanged();
		editor.DiscardDraft();
		Ui07Menu(*target, *host, *view, "View", "app/options", deadline);
		auto *options = editor.GetPreferencesDialog();
		Require(options && options->IsOpen() && !host->GetEnabled(), "UI07 competing Preferences modal did not block its actual owner");
		parity(false, false);
		Require(editor.ExecuteCommand("tool/line/select") && editor.ExecuteCommand("tool/time/postprocess") &&
					!editor.GetSelectLinesDialog() && !editor.GetTimingProcessorDialog(),
				"UI07 another modal admitted selection or timing command reentry");
		auto const options_handle = windows::GetWindowsForm(options->GetWindow()->GetNativeWindow())->GetWindowHandle();
		Ui07Click(*options->GetWindow(), options->GetControl("cancel"), deadline);
		Ui07DrainClose(options_handle, deadline);
		until([&] { return !options->IsOpen() && !editor.CommandsBlocked(); });
		unchanged();
		editor.OpenPath("replacement.ass");
		Require(fixture_loader.IsLoading(), "UI07 loader fixture did not reserve replacement ownership");
		parity(false, false);
		Ui07Menu(*target, *host, *view, "Subtitle", "tool/line/select", deadline, false);
		Ui07Menu(*target, *host, *view, "Timing", "tool/time/postprocess", deadline, false);
		Require(!editor.GetSelectLinesDialog() && !editor.GetTimingProcessorDialog(), "UI07 loading guard admitted a native dialog entry");
		editor.CancelLoad();
		until([&] { return !fixture_loader.IsLoading(); });
		unchanged();
		record("guards-and-cancelled-loader");
		parity(true, true);
		Ui07Menu(*target, *host, *view, "Timing", "tool/time/postprocess", deadline);
		auto *dialog = editor.GetTimingProcessorDialog();
		Require(dialog && dialog->IsOpen() && !host->GetEnabled() && editor.CommandsBlocked(), "UI07 native Timing menu did not open its existing modal owner");
		parity(false, false);
		Require(editor.ExecuteCommand("tool/time/postprocess") && editor.GetTimingProcessorDialog() == dialog,
				"UI07 open timing modal was replaced by command reentry");
		auto const cancel_handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
		Ui07Click(*dialog->GetWindow(), dialog->GetControl("cancel"), deadline);
		Ui07DrainClose(cancel_handle, deadline);
		Require(!dialog->GetWindow()->GetOpening() && dialog->IsOpen() && editor.CommandsBlocked(), "UI07 timing Cancel lost its pending-completion ownership boundary");
		parity(false, false);
		Require(editor.ExecuteCommand("tool/time/postprocess") && editor.GetTimingProcessorDialog() == dialog,
				"UI07 pending modal completion admitted another timing dialog");
		record("cancel-pending-completion");
		until([&] { return !dialog->IsOpen() && !editor.CommandsBlocked(); });
		unchanged();
		record("cancel-completed-without-mutation");
		Ui07Menu(*target, *host, *view, "Timing", "tool/time/postprocess", deadline);
		dialog = editor.GetTimingProcessorDialog();
		Require(dialog && dialog->IsOpen(), "UI07 second native timing entry did not open after actual completion");
		for (auto const& setting : std::array{std::pair{"addLeadIn", false}, std::pair{"addLeadOut", true},
											  std::pair{"adjacent", false}, std::pair{"keyframes", false}, std::pair{"onlySelection", true}}) {
			auto *check = dynamic_cast<GuiSelectableButton *>(dialog->GetControl(setting.first));
			Require(check, "UI07 timing dialog did not expose its production settings control");
			if (check->GetSelected() != setting.second)
				Ui07Click(*dialog->GetWindow(), check, deadline);
		}
		Ui07Click(*dialog->GetWindow(), dialog->GetControl("all"), deadline);
		auto *lead_out = dynamic_cast<GuiSinglelineTextBox *>(dialog->GetControl("leadOut"));
		Require(lead_out, "UI07 lead-out field is not a production numeric editor");
		Ui07Type(*dialog->GetWindow(), lead_out, L"100", deadline);
		Require(dialog->Settings().lead_out && !dialog->Settings().lead_in && !dialog->Settings().adjacent && !dialog->Settings().keyframes &&
					dialog->Settings().only_selection && dialog->Settings().milliseconds[1] == 100 && dialog->Settings().styles == std::vector<std::string>{"Default"},
				"UI07 native settings did not specify the intended selected-line lead-out operation");
		auto expected = original;
		auto const timing_position = expected.front().find("0:00:00.99");
		Require(timing_position != std::string::npos, "UI07 literal source timing fixture changed");
		expected.front().replace(timing_position, std::string_view("0:00:00.99").size(), "0:00:01.09");
		auto const accept_handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
		Ui07Click(*dialog->GetWindow(), dialog->GetControl("accept"), deadline);
		Ui07DrainClose(accept_handle, deadline);
		until([&] { return !dialog->IsOpen() && !editor.CommandsBlocked(); });
		Require(entries() == expected && fixture.ReadOnlyFile()->Events.front().Start.GetMillisecond() == 0 &&
					fixture.ReadOnlyFile()->Events.front().End.GetMillisecond() == 1090 && fixture.ReadOnlyFile()->Events.back().Start.GetMillisecond() == 1000 &&
					fixture.ReadOnlyFile()->Events.back().End.GetMillisecond() == 2800 && fixture.Revision() == revision + 1 &&
					fixture.CommittedRevision() == committed + 1 && content == 1 && fixture.CanUndo() && !fixture.CanRedo() && fixture.IsModified() &&
					fixture.SelectedRows() == selected && fixture.ActiveRow() == active && !editor.HasDraft(),
				"UI07 timing Apply did not produce exactly one literal selected-line transaction with untouched other event data");
		record("apply-one-literal-timing-transaction");
		Ui07Menu(*target, *host, *view, "Edit", "edit/undo", deadline);
		Require(entries() == original && content == 2 && !fixture.CanUndo() && fixture.CanRedo() && !fixture.IsModified() &&
					fixture.SelectedRows() == selected && fixture.ActiveRow() == active && !editor.HasDraft(),
				"UI07 one native Undo did not restore all original events and clean history");
		record("one-undo-restores-original-events");
		Require(fixture_errors.empty() && !fixture_loader.IsLoading() && !editor.CommandsBlocked() && !dialog->IsOpen(), "UI07 local fixture retained an error, loader or pending modal owner at teardown");
		connection = {};
		target.reset();
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*host);
		queue.Flush();
		auto const host_handle = windows::GetWindowsForm(host->GetNativeWindow())->GetWindowHandle();
		host->Close();
		Ui07DrainClose(host_handle, deadline);
		host.reset();
		std::vector<std::string> actual_shared_events;
		for (auto const& line : document.ReadOnlyFile()->Events)
			actual_shared_events.push_back(line.GetEntryData());
		Require(actual_shared_events == shared_events && document.Revision() == shared_revision && document.CommittedRevision() == shared_committed &&
					document.SelectedRows() == shared_selected && document.ActiveRow() == shared_active && document.AnchorRow() == shared_anchor &&
					document.IsModified() == shared_modified && document.CanUndo() == shared_undo && document.CanRedo() == shared_redo &&
					Capture() == initial_pixels && workspace->Video().IsCurrentFrameDrawn(),
				"UI07 isolated timing workflow changed the shared document, complete history branch or rendered subtitle state");
		trace.close();
		Require(static_cast<bool>(trace) && Clock::now() < deadline, "UI07 timing artifact close failed or scenario expired");
		Pass("WorkspaceUi07TimingPostProcessorNativeModalCancelApplyUndo");
	}

	void NativeEditorMenuClick(char const *menu, EditorAction action) {
		auto *owner = layout->GetMenuView().top_level.at(menu);
		NativeToolbarClick(owner);
		Require(owner->GetSubMenuOpening(), "Native editor input did not open the regular menu");
		auto *popup = owner->GetToolstripSubMenu();
		popup->ForceCalculateSizeImmediately();
		auto *item = workspace->Editor().GetButton(action);
		Require(item && item->GetEnabled() && item->GetRelatedControlHost() == popup,
				"Editor action was not mounted in its regular native popup");
		auto bounds = item->GetBoundsComposition()->GetGlobalBounds();
		Require(bounds.Width() > 0 && bounds.Height() > 0, "Regular editor menu leaf has empty bounds");
		aegisub::gacui::smoke::OwnedKeyIo popup_io(*popup);
		popup_io.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		auto handle = windows::GetWindowsForm(popup->GetNativeWindow())->GetWindowHandle();
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE) && !owner->GetSubMenuOpening(),
				"Regular editor menu close exceeded its finite bound");
	}

	using TimingRows = std::array<std::pair<int, int>, 2>;
	TimingRows CommittedTimingRows() {
		Require(document.RowCount() == 2, "Timing toolbar fixture lost its distinct two lines");
		auto const& rows = document.ReadOnlyFile()->Events;
		return {{{rows.front().Start.GetMillisecond(), rows.front().End.GetMillisecond()},
				 {rows.back().Start.GetMillisecond(), rows.back().End.GetMillisecond()}}};
	}

	void RequireTimingProjection(TimingRows const& expected) {
		auto const actual = CommittedTimingRows();
		Require(actual == expected, "Timing command committed incorrect actual milliseconds: row0=" +
										std::to_string(actual[0].first) + "," + std::to_string(actual[0].second) + "; row1=" +
										std::to_string(actual[1].first) + "," + std::to_string(actual[1].second) + "; expected row0=" +
										std::to_string(expected[0].first) + "," + std::to_string(expected[0].second) + "; row1=" +
										std::to_string(expected[1].first) + "," + std::to_string(expected[1].second));
		auto& editor = workspace->Editor();
		auto *cells = dynamic_cast<list::IListViewItemView *>(editor.GetGrid()->GetItemProvider()->RequestView(list::IListViewItemView::Identifier));
		Require(cells != nullptr, "Timing toolbar grid does not expose its rendered cells");
		for (int row = 0; row < 2; ++row) {
			Require(FromGac(cells->GetSubItem(row, 1)) == agi::Time(expected[row].first).GetAssFormatted() &&
						FromGac(cells->GetSubItem(row, 2)) == agi::Time(expected[row].second).GetAssFormatted(),
					"Timing command did not publish ASS storage projection to the native grid");
		}
		auto const active = document.ActiveRow();
		Require(active >= 0 && FromGac(editor.GetTextEditor()->GetText()) == document.ActiveText() &&
					FromGac(editor.GetStartEditor()->GetText()) == agi::Time(expected[active].first).GetAssFormatted() &&
					FromGac(editor.GetEndEditor()->GetText()) == agi::Time(expected[active].second).GetAssFormatted(),
				"Timing command failed to synchronize active row and edit-box storage projection");
	}

	void WriteToolbarTimingVfr() {
		std::ofstream timecodes("toolbar-timing-vfr.txt");
		timecodes << "# timecode format v2\n";
		for (int frame = 0; frame < 80; ++frame)
			timecodes << frame * 40 + (frame >= 3 ? 13 : 0) + (frame >= 19 ? 27 : 0) + (frame >= 41 ? 11 : 0) << '\n';
		timecodes.close();
		Require(static_cast<bool>(timecodes), "Could not write irregular timing toolbar timecodes");
	}

	void RequireTimingCommandsBlocked() {
		auto const revision = document.Revision();
		auto const selected = document.SelectedRows();
		auto const active = document.ActiveRow();
		auto const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
		auto const start = workspace->Editor().GetStartEditor()->GetText(), end = workspace->Editor().GetEndEditor()->GetText();
		auto const draft = workspace->Editor().HasDraft();
		for (auto index : {11U, 12U}) {
			auto const& [command, button] = workspace->Editor().GetMainToolbarButtons()[index];
			Require(!button->GetEnabled() && !workspace->Editor().QueryCommand(command).enabled,
					"Unavailable timing command remained actionable: " + command);
			Require(workspace->Editor().ExecuteCommand(command), "Blocked timing command was not recognized");
		}
		Require(document.Revision() == revision && document.SelectedRows() == selected && document.ActiveRow() == active &&
					document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo &&
					workspace->Editor().GetStartEditor()->GetText() == start && workspace->Editor().GetEndEditor()->GetText() == end &&
					workspace->Editor().HasDraft() == draft,
				"Blocked timing command changed draft, document, selection or history");
	}

	void TimingToolbarDraftGuards(std::size_t index, TimingRows const& expected) {
		auto& editor = workspace->Editor();
		auto const original = CommittedTimingRows();
		auto const revision = document.Revision();
		editor.GetStartEditor()->SetText(L"invalid timing");
		Require(editor.HasDraft(), "Invalid timing scenario did not create a real edit-box draft");
		RequireTimingCommandsBlocked();
		NativeToolbarClick(editor.GetMainToolbarButtons()[index].second);
		Require(document.Revision() == revision && CommittedTimingRows() == original && editor.GetStartEditor()->GetText() == L"invalid timing",
				"Disabled timing toolbar input applied or discarded invalid timing");
		editor.DiscardDraft();
		Require(editor.SetTimingDraft(1200, 2500), "Could not stage valid timing draft for toolbar command");
		Require(editor.GetMainToolbarButtons()[index].second->GetEnabled(), "Valid timing draft incorrectly disabled toolbar command");
		NativeToolbarClick(editor.GetMainToolbarButtons()[index].second);
		Require(!editor.HasDraft(), "Timing toolbar command failed to commit its valid pending timing draft");
		RequireTimingProjection(expected);
		NativeEditorMenuClick("Edit", EditorAction::Undo);
		RequireTimingProjection(TimingRows{{{1200, 2500}, {1200, 2500}}});
		NativeEditorMenuClick("Edit", EditorAction::Undo);
		RequireTimingProjection(original);
	}

	void MainMenuRowActions() {
		Require(!workspace->Editor().GetRowsMenuButton(), "Workspace retained the synthetic Tools owner");
		NativeGridSelectRow(0);
		auto entries = [&] {
			auto const& rows = document.ReadOnlyFile()->Events;
			return std::array{rows.front().GetEntryData(), rows.back().GetEntryData()};
		};
		auto const original = entries();
		int content = 0;
		agi::signal::Connection connection = document.AddContentChangedListener([&] { ++content; });
		NativeEditorMenuClick("Subtitle", EditorAction::Duplicate);
		Require(document.RowCount() == 3 && content == 1, "Regular Subtitle Duplicate did not execute exactly once");
		NativeEditorMenuClick("Edit", EditorAction::Undo);
		Require(document.RowCount() == 2 && entries() == original && content == 2,
				"Regular Edit Undo did not restore one duplicated row exactly once");
		NativeEditorMenuClick("Edit", EditorAction::Redo);
		Require(document.RowCount() == 3 && content == 3, "Regular Edit Redo did not repeat the single duplicate transaction");
		NativeEditorMenuClick("Edit", EditorAction::Undo);
		NativeGridSelectRow(0);
		NativeEditorMenuClick("Subtitle", EditorAction::MoveDown);
		Require(document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>{1} && document.RowCount() == 2 &&
					entries() == std::array{original[1], original[0]} && content == 5,
				"Regular Subtitle Move Down did not move the selected line once and retain its authority");
		auto const accepted_before_restore = workspace->Video().DebugAcceptedFrameCount();
		NativeEditorMenuClick("Edit", EditorAction::Undo);
		Require(document.ActiveRow() == 0 && entries() == original && content == 6,
				"Regular Edit Undo failed to restore row ordering and active subtitle");
		WaitFrame(accepted_before_restore, 0);
		queue.Until([&] {
			auto const& state = workspace->Video().Snapshot();
			return !state.frame_pending && !state.subtitles_pending;
		});
		Require(document.ActiveRow() == 0 && document.SelectedRows() == std::vector<int>{0} && entries() == original &&
					workspace->Video().Snapshot().requested_frame == 0 && workspace->Video().Snapshot().displayed_frame == 0 &&
					FromGac(workspace->Editor().GetTextEditor()->GetText()) == document.ActiveText() && Capture() == initial_pixels &&
					workspace->Video().IsCurrentFrameDrawn(),
				"Regular-menu cleanup failed to restore stable original document, frame and glyph pixels");
		window->ForceCalculateSizeImmediately();
		aegisub::gacui::smoke::CaptureWindow(*window, "regular-menu-row-actions.bmp");
		std::ofstream trace("regular-menu-row-actions.tsv");
		trace << "rows\tactive\tcontent\ttools-present\n"
			  << document.RowCount() << '\t' << document.ActiveRow() << '\t' << content << "\t0\n";
		Require(static_cast<bool>(trace), "Could not write regular-menu row action evidence");
		Pass("WorkspaceNativeRegularMenusExecuteRowAndHistoryActionsOnce");
	}

	std::pair<std::size_t, std::size_t> TimingToolbarSubtitlePixels() {
		auto pixels = Capture();
		auto const surface = workspace->Video().DebugSurfaceSnapshot();
		Require(workspace->Video().IsCurrentFrameDrawn() && surface.viewport.width == 320 && surface.viewport.height == 180,
				"Timing toolbar evidence did not draw the current frame at the original source size");
		auto const source = SourceViewportPixels(pixels, surface);
		std::size_t white = 0, green = 0;
		for (int y = 0; y < 180; ++y) {
			for (int x = 0; x < 320; ++x) {
				auto const offset = (static_cast<std::size_t>(y) * 320 + x) * 4;
				if (y < 90 && source[offset] > 32 && source[offset + 1] > 32 && source[offset + 2] > 32)
					++white;
				if (y >= 90 && source[offset] < 4 && source[offset + 1] > 32 && source[offset + 2] < 4)
					++green;
			}
		}
		return {white, green};
	}

	void WaitTimingToolbarRedo(std::uint64_t previous_count, int frame) {
		WaitFrame(previous_count, frame);
		queue.Until([&] {
			auto const& state = workspace->Video().Snapshot();
			return !state.frame_pending && !state.subtitles_pending;
		});
		Require(workspace->Video().Snapshot().requested_frame == frame && workspace->Video().Snapshot().displayed_frame == frame,
				"Timing toolbar Redo changed the displayed frame instead of rerendering its new subtitle snapshot");
	}

	void MainToolbarSceneTiming() {
		auto& video = workspace->Video();
		auto& editor = workspace->Editor();
		auto *button = editor.GetMainToolbarButtons()[11].second;
		NativeGridSelectRow(0);
		NativeGridSelectRow(1, true);
		Require(document.SelectedRows() == std::vector<int>({0, 1}), "Native grid Shift click did not select both distinct lines");
		auto const original = CommittedTimingRows();
		std::ofstream keys("toolbar-timing-keyframes.txt");
		keys << "# keyframe format v1\nfps 0\n3\n19\n41\n63\n";
		keys.close();
		Require(static_cast<bool>(keys), "Could not write irregular toolbar keyframes");
		video.LoadKeyframes("toolbar-timing-keyframes.txt");
		int content = 0, commits = 0, commit_type = 0;
		std::size_t changed_lines = 0;
		agi::signal::Connection content_connection = document.AddContentChangedListener([&] { ++content; });
		agi::signal::Connection commit_connection = document.AddCommitDetailsListener([&](AssFileCommitDetails const& details) {
			++commits;
			commit_type = details.type;
			changed_lines = details.changed_lines.size();
		});
		std::ofstream trace("main-toolbar-scene-timing.tsv");
		trace << "mode\tframe\tstart-ms\tend-ms\tactive\tcontent\tcommits\twhite-pixels\tgreen-pixels\n";
		struct Case {
			int frame;
			int start;
			int end;
		};
		std::array<Case, 4> const cfr{{{.frame = 1, .start = 0, .end = 100}, {.frame = 3, .start = 100, .end = 740}, {.frame = 25, .start = 740, .end = 1620}, {.frame = 70, .start = 2500, .end = 2980}}};
		std::array<Case, 4> const vfr{{{.frame = 1, .start = 0, .end = 110}, {.frame = 3, .start = 110, .end = 770}, {.frame = 25, .start = 770, .end = 1670}, {.frame = 70, .start = 2550, .end = 3030}}};
		for (int mode = 0; mode < 2; ++mode) {
			if (mode) {
				WriteToolbarTimingVfr();
				video.LoadTimecodes("toolbar-timing-vfr.txt");
			}
			for (auto const& scene : mode ? vfr : cfr) {
				auto accepted = video.DebugAcceptedFrameCount();
				video.Seek(scene.frame);
				WaitFrame(accepted, scene.frame);
				Require(button->GetEnabled(), "Loaded keyframes did not enable scene snap");
				auto revision = document.Revision();
				auto content_before = content, commits_before = commits;
				NativeToolbarClick(button);
				TimingRows const expected{{{scene.start, scene.end}, {scene.start, scene.end}}};
				RequireTimingProjection(expected);
				Require(document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>({0, 1}) && document.Revision() > revision &&
							document.IsModified() && document.CanUndo() && content == content_before + 1 && commits == commits_before + 1 && commit_type == AssFile::COMMIT_DIAG_TIME && changed_lines == 2,
						"Scene toolbar did not publish exactly one selected-set content transaction");
				NativeEditorMenuClick("Edit", EditorAction::Undo);
				RequireTimingProjection(original);
				Require(document.CanRedo(), "Scene timing undo did not retain redo history");
				auto const accepted_before_redo = video.DebugAcceptedFrameCount();
				NativeEditorMenuClick("Edit", EditorAction::Redo);
				RequireTimingProjection(expected);
				WaitTimingToolbarRedo(accepted_before_redo, scene.frame);
				auto const [white, green] = TimingToolbarSubtitlePixels();
				trace << mode << '\t' << scene.frame << '\t' << scene.start << '\t' << scene.end << '\t' << document.ActiveRow() << '\t' << content << '\t' << commits << '\t' << white << '\t' << green << '\n';
				trace.flush();
				Require(white > 100 && green > 100, "Scene Redo did not render both selected lines' white and green glyphs within their new common range");
				window->ForceCalculateSizeImmediately();
				aegisub::gacui::smoke::CaptureWindow(*window, "main-toolbar-scene-" + std::to_string(mode) + "-" + std::to_string(scene.frame) + ".bmp");
				NativeEditorMenuClick("Edit", EditorAction::Undo);
				RequireTimingProjection(original);
			}
		}
		video.CloseTimecodes();
		auto draft_frame = video.DebugAcceptedFrameCount();
		video.Seek(25);
		WaitFrame(draft_frame, 25);
		TimingToolbarDraftGuards(11, TimingRows{{{740, 1620}, {740, 1620}}});
		video.CloseKeyframes();
		Require(!button->GetEnabled(), "Scene snap remained enabled without keyframes");
		NativeGridSelectRow(0);
		auto accepted = video.DebugAcceptedFrameCount();
		video.Seek(0);
		WaitFrame(accepted, 0);
		Require(static_cast<bool>(trace) && errors.empty(), "Scene timing failed to write current evidence or raised errors");
		Pass("WorkspaceNativeSceneTimingPublishesCfrVfrSelectedSetAndHistory");
	}

	void MainToolbarShiftTiming() {
		auto& video = workspace->Video();
		auto& editor = workspace->Editor();
		auto *button = editor.GetMainToolbarButtons()[12].second;
		NativeGridSelectRow(0);
		NativeGridSelectRow(1, true);
		Require(document.SelectedRows() == std::vector<int>({0, 1}), "Shift timing requires native selection of both distinct lines");
		auto const original = CommittedTimingRows();
		int content = 0, commits = 0, commit_type = 0;
		std::size_t changed_lines = 0;
		agi::signal::Connection content_connection = document.AddContentChangedListener([&] { ++content; });
		agi::signal::Connection commit_connection = document.AddCommitDetailsListener([&](AssFileCommitDetails const& details) {
			++commits;
			commit_type = details.type;
			changed_lines = details.changed_lines.size();
		});
		std::ofstream trace("main-toolbar-shift-timing.tsv");
		trace << "mode\tphase\trow\tstart-ms\tend-ms\tstart-frame\tend-frame\tactive\tcontent\tcommits\twhite-pixels\tgreen-pixels\n";
		for (int mode = 0; mode < 2; ++mode) {
			if (mode) {
				WriteToolbarTimingVfr();
				video.LoadTimecodes("toolbar-timing-vfr.txt");
			}
			auto accepted = video.DebugAcceptedFrameCount();
			video.Seek(30);
			WaitFrame(accepted, 30);
			auto const revision = document.Revision();
			auto const content_before = content, commits_before = commits;
			Require(button->GetEnabled(), "Displayed video did not enable shift to frame");
			NativeToolbarClick(button);
			TimingRows const expected = mode ? TimingRows{{{233, 1220}, {1220, 3031}}} : TimingRows{{{180, 1180}, {1180, 2980}}};
			auto const actual = CommittedTimingRows();
			for (int row = 0; row < 2; ++row)
				trace << mode << "\tcommand-result\t" << row << '\t' << actual[row].first << '\t' << actual[row].second << "\t\t\t" << document.ActiveRow() << '\t' << content << '\t' << commits << "\t\t\n";
			trace.flush();
			RequireTimingProjection(expected);
			Require(document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>({0, 1}) && document.Revision() > revision &&
						document.CanUndo() && document.IsModified() && content == content_before + 1 && commits == commits_before + 1 && commit_type == AssFile::COMMIT_DIAG_TIME && changed_lines == 2,
					"Shift toolbar did not commit exactly one transaction while retaining active/selected rows");
			agi::vfr::Framerate fps = mode ? agi::vfr::Framerate("toolbar-timing-vfr.txt") : agi::vfr::Framerate(25.);
			for (int row = 0; row < 2; ++row) {
				auto const start_frame = fps.FrameAtTime(expected[row].first, agi::vfr::START), end_frame = fps.FrameAtTime(expected[row].second, agi::vfr::END);
				int const delta = mode ? 6 : 5;
				Require(start_frame - fps.FrameAtTime(original[row].first, agi::vfr::START) == delta &&
							end_frame - fps.FrameAtTime(original[row].second, agi::vfr::END) == delta,
						"Shift to current frame lost selected-line START/END relative frame offsets");
				trace << mode << "\tverified-frame-offsets\t" << row << '\t' << expected[row].first << '\t' << expected[row].second << '\t' << start_frame << '\t' << end_frame << '\t' << document.ActiveRow() << '\t' << content << '\t' << commits << "\t\t\n";
			}
			NativeEditorMenuClick("Edit", EditorAction::Undo);
			RequireTimingProjection(original);
			auto const accepted_before_redo = video.DebugAcceptedFrameCount();
			NativeEditorMenuClick("Edit", EditorAction::Redo);
			RequireTimingProjection(expected);
			WaitTimingToolbarRedo(accepted_before_redo, 30);
			auto const [white, green] = TimingToolbarSubtitlePixels();
			for (int row = 0; row < 2; ++row)
				trace << mode << "\trendered-redo\t" << row << '\t' << expected[row].first << '\t' << expected[row].second << "\t\t\t" << document.ActiveRow() << '\t' << content << '\t' << commits << '\t' << white << '\t' << green << '\n';
			trace.flush();
			Require(white == 0 && green > 100, "Shift Redo did not render only the green active line after the first selected line's shifted end");
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::CaptureWindow(*window, "main-toolbar-shift-" + std::to_string(mode) + ".bmp");
			NativeEditorMenuClick("Edit", EditorAction::Undo);
			RequireTimingProjection(original);
		}
		video.CloseTimecodes();
		auto draft_frame = video.DebugAcceptedFrameCount();
		video.Seek(35);
		WaitFrame(draft_frame, 35);
		TimingToolbarDraftGuards(12, TimingRows{{{1380, 2700}, {1380, 2700}}});
		NativeGridSelectRow(0);
		auto accepted = video.DebugAcceptedFrameCount();
		video.Seek(0);
		WaitFrame(accepted, 0);
		Require(static_cast<bool>(trace) && errors.empty(), "Shift timing failed to write current evidence or raised errors");
		Pass("WorkspaceNativeShiftTimingRetainsCfrVfrFrameOffsetsAndHistory");
	}

	void MainToolbarAlignToVideo() {
		auto& video = workspace->Video();
		auto& editor = workspace->Editor();
		auto *entry = editor.GetMainToolbarButtons()[13].second;
		auto const original = CommittedTimingRows();
		auto const original_tolerance = OPT_GET("Tool/Align to Video/Tolerance")->GetInt();
		auto const original_detect = OPT_GET("Tool/Align to Video/Detect Fade")->GetBool();
		auto const original_round = OPT_GET("Tool/Align to Video/Round Fade Times")->GetBool();
		auto const original_maximized = OPT_GET("Tool/Align to Video/Maximized")->GetBool();
		OPT_SET("Tool/Align to Video/Maximized")->SetBool(false);
		OPT_SET("Tool/Align to Video/Tolerance")->SetInt(0);
		OPT_SET("Tool/Align to Video/Detect Fade")->SetBool(false);
		OPT_SET("Tool/Align to Video/Round Fade Times")->SetBool(false);
		std::ifstream source("workspace.ass", std::ios::binary);
		std::string const source_bytes{std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>()};
		std::array<int, 2> const ids{document.ReadOnlyFile()->Events.front().Id, document.ReadOnlyFile()->Events.back().Id};
		std::array<std::string, 2> const entries{document.ReadOnlyFile()->Events.front().GetEntryData(), document.ReadOnlyFile()->Events.back().GetEntryData()};
		auto unchanged_metadata = [&] {
			int index = 0;
			for (auto const& line : document.ReadOnlyFile()->Events) {
				Require(index < 2 && line.Id == ids[index] &&
							line.GetEntryData(agi::Time(original[index].first).GetAssFormatted(), agi::Time(original[index].second).GetAssFormatted()) == entries[index],
						"Alignment changed stable line order, IDs, text bytes or unrelated metadata");
				++index;
			}
			Require(index == 2, "Alignment changed the number of source lines");
		};
		auto write_video = [&](char const *name, int first) {
			std::ofstream output(name, std::ios::binary);
			output << "YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg\n";
			std::string const chroma(320 * 180 / 2, static_cast<char>(128));
			for (int frame = 0; frame < 75; ++frame) {
				std::string luma(320 * 180, 16);
				if (frame >= first && frame <= 8)
					for (int y = 30; y < 150; ++y)
						for (int x = 40; x < 280; ++x)
							luma[y * 320 + x] = static_cast<char>(235);
				output << "FRAME\n"
					   << luma << chroma;
			}
			output.close();
			Require(static_cast<bool>(output), "Could not write real key-point plateau video");
		};
		write_video("align-interior.y4m", 4);
		write_video("align-first.y4m", 0);
		std::ofstream geometry("main-toolbar-align-layout.tsv");
		geometry << "phase\tcontent-width\tcontent-height\tleft\ttop\tright\tbottom\tcolumn-gap\trow-gap\tsidebar-width\tbutton-gap\tsidebar-row-gap\n";
		auto check_layout = [&](aegisub::gacui::AlignToVideoDialog *dialog, std::string_view phase) {
			auto& target = *dialog->GetWindow();
			target.ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(target);
			target.ForceCalculateSizeImmediately();
			auto const area = target.GetContainerComposition()->GetGlobalBounds();
			auto const preview = dialog->GetPreviewComposition()->GetGlobalBounds();
			auto const sidebar = dialog->GetControl("detectFade")->GetBoundsComposition()->GetGlobalBounds();
			auto const accept = dialog->GetControl("accept")->GetBoundsComposition()->GetGlobalBounds();
			auto const cancel = dialog->GetControl("cancel")->GetBoundsComposition()->GetGlobalBounds();
			auto const x = dialog->GetControl("x")->GetBoundsComposition()->GetGlobalBounds();
			auto const y = dialog->GetControl("y")->GetBoundsComposition()->GetGlobalBounds();
			geometry << phase << '\t' << area.Width() << '\t' << area.Height() << '\t'
					 << preview.x1 - area.x1 << '\t' << preview.y1 - area.y1 << '\t'
					 << area.x2 - sidebar.x2 << '\t' << area.y2 - cancel.y2 << '\t'
					 << sidebar.x1 - preview.x2 << '\t' << accept.y1 - preview.y2 << '\t'
					 << sidebar.Width() << '\t' << cancel.x1 - accept.x2 << '\t' << y.y1 - x.y2 << '\n';
			geometry.flush();
			Require(static_cast<bool>(geometry), "Could not publish Align layout geometry");
			Require(preview.x1 - area.x1 == 10 && preview.y1 - area.y1 == 10 &&
						area.x2 - sidebar.x2 == 10 && area.y2 - cancel.y2 == 10,
					"Align layout did not retain its independent ten-pixel outer inset");
			Require(sidebar.x1 - preview.x2 == 8 && accept.y1 - preview.y2 == 8,
					"Align preview, sidebar and footer did not retain eight-pixel layout gaps");
			Require(y.y1 - x.y2 == 6, "Align sidebar did not retain six-pixel input row spacing");
			Require(preview.Width() > 0 && preview.Height() > 0 && sidebar.Width() == 280 &&
						cancel.x2 == sidebar.x2 && accept.y1 == cancel.y1 && accept.y2 == cancel.y2 && cancel.x1 - accept.x2 == 6,
					"Align resizing clipped its preview, changed its sidebar width or disturbed its button row");
			for (auto name : {"x", "y", "tolerance", "color", "detectFade", "roundFadeTimes", "accept", "cancel"}) {
				auto const bounds = dialog->GetControl(name)->GetBoundsComposition()->GetGlobalBounds();
				Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= area.x1 + 10 && bounds.y1 >= area.y1 + 10 &&
							bounds.x2 <= area.x2 - 10 && bounds.y2 <= area.y2 - 10,
						"Align layout clipped an input or action outside its content inset");
			}
		};
		auto open_source = [&](char const *path) {
			video.Open(path);
			queue.Until([&] { return video.Snapshot().loaded && !video.Snapshot().opening && video.Snapshot().path == path; });
			auto accepted = video.DebugAcceptedFrameCount();
			video.Seek(6);
			WaitFrame(accepted, 6);
			Capture();
		};
		auto click = [&](GuiWindow& target, GuiControl *control) {
			target.ForceCalculateSizeImmediately();
			auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
			Require(control->GetEnabled() && bounds.Width() > 0 && bounds.Height() > 0, "Align native input addressed a disabled or empty control");
			aegisub::gacui::smoke::OwnedKeyIo input(target);
			input.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		};
		auto dispatch_close = [](HWND handle) {
			MSG message{};
			for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&message);
			Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Align native close exceeded its finite bound");
		};
		auto drain_close = [&](HWND handle) {
			dispatch_close(handle);
			for (int phase = 0; phase < 4; ++phase)
				queue.Flush();
		};
		auto open_dialog = [&] {
			Require(entry->GetEnabled() && editor.QueryCommand("time/align").enabled, "Loaded committed inputs did not enable Align to Video");
			NativeToolbarClick(entry);
			auto *dialog = workspace->GetAlignToVideoDialog();
			Require(dialog && dialog->IsOpen() && !window->GetEnabled(), "Native time/align toolbar did not open its owned modal dialog");
			Require(!entry->GetEnabled() && !editor.QueryCommand("time/align").enabled,
					"Opening Align left the mounted command enabled");
			return dialog;
		};
		auto field = [](aegisub::gacui::AlignToVideoDialog *dialog, char const *name) {
			auto *text = dynamic_cast<GuiSinglelineTextBox *>(dialog->GetControl(name));
			Require(text != nullptr, "Align dialog did not expose a numeric text control");
			return text;
		};
		auto edit = [&](aegisub::gacui::AlignToVideoDialog *dialog, char const *name, wchar_t const *text) {
			auto *control = field(dialog, name);
			click(*dialog->GetWindow(), control);
			aegisub::gacui::smoke::OwnedKeyIo input(*dialog->GetWindow());
			input.Run(L"!KeyPress:Ctrl+A");
			input.Run(vl::WString(L"!Type:") + text);
			Require(control->GetText() == text, "Native Align numeric edit lost entered text");
		};
		auto cancel = [&](aegisub::gacui::AlignToVideoDialog *dialog) {
			auto handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
			click(*dialog->GetWindow(), dialog->GetControl("cancel"));
			dispatch_close(handle);
			// Sample command state as soon as the close transaction releases the owner.
			queue.Until([&] { return !dialog->IsOpen(); });
			Require(window->GetEnabled(), "Align Cancel did not restore the workspace owner");
			Require(entry->GetEnabled() && editor.QueryCommand("time/align").enabled,
					"Align Cancel left the mounted command disabled when it restored the workspace owner");
		};
		open_source("align-interior.y4m");
		NativeGridSelectRow(0);
		NativeGridSelectRow(1, true);
		auto accepted = video.DebugAcceptedFrameCount();
		video.Seek(6);
		WaitFrame(accepted, 6);
		Require(document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>({0, 1}), "Align fixture requires nonfirst active line inside a multiselection");
		auto const revision_before_cancel = document.Revision();
		auto const undo_before_cancel = document.CanUndo(), redo_before_cancel = document.CanRedo();
		auto *dialog = open_dialog();
		Require(dialog->GetWindow()->GetClientSize() == Size(1024, 700), "Align initial client size differs from its default size");
		aegisub::gacui::smoke::CaptureWindow(*dialog->GetWindow(), "main-toolbar-align-layout-opened.bmp");
		check_layout(dialog, "opened");
		Require(field(dialog, "x")->GetText() == L"0" && field(dialog, "y")->GetText() == L"0" && field(dialog, "tolerance")->GetText() == L"0", "Align defaults did not initialize all numeric fields");
		Require(!dialog->GetControl("roundFadeTimes")->GetEnabled(), "Round Fade Times must start disabled without Detect Fade");
		edit(dialog, "x", L"159");
		click(*dialog->GetWindow(), dialog->GetControl("xUp"));
		Require(field(dialog, "x")->GetText() == L"160", "Native Align coordinate spinner did not increase by one pixel");
		edit(dialog, "y", L"90");
		edit(dialog, "tolerance", L"4");
		click(*dialog->GetWindow(), dialog->GetControl("toleranceDown"));
		Require(field(dialog, "tolerance")->GetText() == L"3", "Native Align tolerance spinner did not decrease by one");
		click(*dialog->GetWindow(), dialog->GetControl("detectFade"));
		Require(dialog->GetControl("roundFadeTimes")->GetEnabled(), "Detect Fade did not enable dependent rounding");
		click(*dialog->GetWindow(), dialog->GetControl("roundFadeTimes"));
		auto const initial_size = dialog->GetWindow()->GetClientSize();
		for (auto const size : {Size(640, 400), Size(1280, 900), initial_size}) {
			dialog->GetWindow()->SetClientSize(size);
			check_layout(dialog, "resized");
			Require(dialog->GetWindow()->GetClientSize() == size && field(dialog, "x")->GetText() == L"160" &&
						field(dialog, "y")->GetText() == L"90" && field(dialog, "tolerance")->GetText() == L"3" &&
						dynamic_cast<GuiSelectableButton *>(dialog->GetControl("detectFade"))->GetSelected() &&
						dynamic_cast<GuiSelectableButton *>(dialog->GetControl("roundFadeTimes"))->GetSelected(),
					"Align resize did not reach the requested client size or changed pending scan options");
			aegisub::gacui::smoke::CaptureWindow(*dialog->GetWindow(), "main-toolbar-align-layout-" + std::to_string(size.x) + "x" + std::to_string(size.y) + ".bmp");
		}
		aegisub::gacui::smoke::CaptureWindow(*dialog->GetWindow(), "main-toolbar-align-options.bmp");
		cancel(dialog);
		Require(OPT_GET("Tool/Align to Video/Tolerance")->GetInt() == 3 && OPT_GET("Tool/Align to Video/Detect Fade")->GetBool() && OPT_GET("Tool/Align to Video/Round Fade Times")->GetBool(), "Align Cancel did not persist user scan options");
		Require(document.Revision() == revision_before_cancel && document.CanUndo() == undo_before_cancel && document.CanRedo() == redo_before_cancel, "Align Cancel changed document or history");
		RequireTimingProjection(original);
		Require(editor.SetTimingDraft(1200, 2500), "Could not stage valid timing draft for Align entry guard");
		Require(!entry->GetEnabled() && !editor.QueryCommand("time/align").enabled, "Align incorrectly admitted a valid uncommitted timing draft");
		NativeToolbarClick(entry);
		Require(!workspace->GetAlignToVideoDialog()->IsOpen() && editor.HasDraft() && document.Revision() == revision_before_cancel, "Disabled Align native click consumed the timing draft");
		editor.DiscardDraft();
		std::ofstream trace("main-toolbar-align-timing.tsv");
		trace << "mode\tgate-first\tgate-last\tactive-id\tstart-ms\tend-ms\tselected-count\tcommit-count\tchanged-lines\n";
		int commits = 0, commit_type = 0;
		std::size_t changed_lines = 0;
		agi::signal::Connection commit_connection = document.AddCommitDetailsListener([&](AssFileCommitDetails const& details) {
			++commits;
			commit_type = details.type;
			changed_lines = details.changed_lines.size();
		});
		for (int mode = 0; mode < 5; ++mode) {
			if (mode == 1) {
				WriteToolbarTimingVfr();
				video.LoadTimecodes("toolbar-timing-vfr.txt");
			}
			if (mode == 3)
				open_source("align-interior.y4m");
			if (mode == 2) {
				video.CloseTimecodes();
				open_source("align-first.y4m");
			}
			auto count = video.DebugAcceptedFrameCount();
			video.Seek(6);
			WaitFrame(count, 6);
			dialog = open_dialog();
			if (mode == 0) {
				Require(field(dialog, "tolerance")->GetText() == L"3" && dynamic_cast<GuiSelectableButton *>(dialog->GetControl("detectFade"))->GetSelected() && dynamic_cast<GuiSelectableButton *>(dialog->GetControl("roundFadeTimes"))->GetSelected(), "Reopened Align did not restore Cancel-persisted options");
				click(*dialog->GetWindow(), dialog->GetControl("detectFade"));
				Require(!dialog->GetControl("roundFadeTimes")->GetEnabled(), "Disabling Detect Fade did not disable rounding");
			}
			if (mode == 3) {
				click(*dialog->GetWindow(), dialog->GetControl("detectFade"));
				click(*dialog->GetWindow(), dialog->GetControl("roundFadeTimes"));
			}
			if (mode == 4)
				click(*dialog->GetWindow(), dialog->GetControl("roundFadeTimes"));
			edit(dialog, "tolerance", L"0");
			dialog->GetWindow()->ForceCalculateSizeImmediately();
			auto const preview = dialog->GetPreviewComposition()->GetGlobalBounds();
			auto scale = std::min(static_cast<double>(preview.Width()) / 320., static_cast<double>(preview.Height()) / 180.);
			auto width = static_cast<vl::vint>(320. * scale), height = static_cast<vl::vint>(180. * scale);
			auto const image_x = preview.x1 + (preview.Width() - width) / 2, image_y = preview.y1 + (preview.Height() - height) / 2;
			aegisub::gacui::smoke::OwnedKeyIo input(*dialog->GetWindow());
			auto mouse = [&](wchar_t const *action, vl::vint x, vl::vint y) { input.Run(vl::WString(action) + vl::itow(x) + L"," + vl::itow(y)); };
			auto const target_x = image_x + static_cast<vl::vint>(std::ceil(160.5 * static_cast<double>(width) / 320.));
			auto const target_y = image_y + static_cast<vl::vint>(std::ceil(90.5 * static_cast<double>(height) / 180.));
			mouse(L"!LeftDown:", image_x + width / 4, image_y + height / 3);
			mouse(L"!MouseMove:", target_x, target_y);
			mouse(L"!LeftUp:", target_x, target_y);
			std::ofstream point_trace("main-toolbar-align-point-geometry-" + std::to_string(mode) + ".tsv");
			point_trace << "preview-x1\tpreview-y1\tpreview-x2\tpreview-y2\timage-x\timage-y\timage-width\timage-height\ttarget-x\ttarget-y\tsource-pixel-x\tsource-pixel-y\tactual-x\tactual-y\n"
						<< preview.x1 << '\t' << preview.y1 << '\t' << preview.x2 << '\t' << preview.y2 << '\t'
						<< image_x << '\t' << image_y << '\t' << width << '\t' << height << '\t'
						<< target_x << '\t' << target_y << "\t[160,161)\t[90,91)\t"
						<< FromGac(field(dialog, "x")->GetText()) << '\t' << FromGac(field(dialog, "y")->GetText()) << '\n';
			point_trace.close();
			aegisub::gacui::smoke::CaptureWindow(*dialog->GetWindow(), "main-toolbar-align-point-after-drag-" + std::to_string(mode) + ".bmp");
			Require(field(dialog, "x")->GetText() == L"160" && field(dialog, "y")->GetText() == L"90", "Aspect-fit native point drag did not map preview center to source coordinates: actual=" + FromGac(field(dialog, "x")->GetText()) + "," + FromGac(field(dialog, "y")->GetText()));
			Require(image_y > preview.y1 || image_x > preview.x1, "Align preview fixture did not expose a letterbox rejection partition");
			mouse(L"!LeftClick:", preview.x1 + 1, preview.y1 + 1);
			Require(field(dialog, "x")->GetText() == L"160" && field(dialog, "y")->GetText() == L"90", "Letterbox click changed the sampled key point");
			if (mode == 0) {
				click(*dialog->GetWindow(), dialog->GetControl("color"));
				auto *color = dialog->GetColorDialog();
				Require(color && color->IsOpen() && color->GetColor() == agi::Color(255, 255, 255), "Point drag did not sample decoded white rectangle color");
				auto color_handle = windows::GetWindowsForm(color->GetWindow()->GetNativeWindow())->GetWindowHandle();
				click(*color->GetWindow(), color->GetHtmlEditor());
				aegisub::gacui::smoke::OwnedKeyIo color_input(*color->GetWindow());
				color_input.Run(L"!KeyPress:Ctrl+A");
				color_input.Run(L"!Type:#000000");
				click(*color->GetWindow(), color->GetButton(aegisub::gacui::ColorPickerAction::Cancel));
				drain_close(color_handle);
				click(*dialog->GetWindow(), dialog->GetControl("color"));
				color = dialog->GetColorDialog();
				Require(color && color->GetColor() == agi::Color(255, 255, 255), "Color child Cancel changed the key-point color");
				color_handle = windows::GetWindowsForm(color->GetWindow()->GetNativeWindow())->GetWindowHandle();
				click(*color->GetWindow(), color->GetButton(aegisub::gacui::ColorPickerAction::Accept));
				drain_close(color_handle);
			}
			aegisub::gacui::smoke::CaptureWindow(*dialog->GetWindow(), "main-toolbar-align-point-" + std::to_string(mode) + ".bmp");
			auto const before = commits;
			auto const revision = document.Revision();
			auto const source_generation = video.Snapshot().source_generation;
			auto const timing_revision = video.Snapshot().timing_revision;
			auto const handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
			click(*dialog->GetWindow(), dialog->GetControl("accept"));
			Require(video.Snapshot().keypoint_pending && !dialog->GetControl("cancel")->GetEnabled() && !dialog->GetControl("accept")->GetEnabled(), "Accepted Align did not retain physical pending ownership and disable reentry/cancel");
			check_layout(dialog, "scanning");
			for (auto name : {"x", "xUp", "xDown", "y", "yUp", "yDown", "tolerance", "toleranceUp", "toleranceDown", "color", "detectFade", "roundFadeTimes", "accept", "cancel"})
				Require(!dialog->GetControl(name)->GetVisuallyEnabled(), "Align scan left an input or action interactable");
			Require(document.Revision() == revision && CommittedTimingRows() == original && video.Snapshot().source_generation == source_generation && video.Snapshot().timing_revision == timing_revision, "Pending Align changed document or video metadata before completion publication");
			auto *progress = dialog->GetScanProgressDialog();
			Require(progress && progress->IsOpen() && (!progress->GetCancelButton()->GetVisible() || !progress->GetCancelButton()->GetEnabled()), "Align scan did not show a noncancelable native progress dialog");
			aegisub::gacui::smoke::CaptureWindow(*progress->GetWindow(), "main-toolbar-align-progress-" + std::to_string(mode) + ".bmp");
			aegisub::gacui::smoke::OwnedKeyIo progress_input(*progress->GetWindow());
			progress_input.Run(L"!KeyPress:Esc");
			SendMessageW(windows::GetWindowsForm(progress->GetWindow()->GetNativeWindow())->GetWindowHandle(), WM_CLOSE, 0, 0);
			Require(progress->IsOpen() && video.Snapshot().keypoint_pending, "ESC or native close canceled the noncancelable Align scan");
			queue.Until([&] { return !video.Snapshot().keypoint_pending; });
			drain_close(handle);
			TimingRows const expected = (mode == 0 || mode >= 3) ? TimingRows{{original[0], {140, 340}}} : mode == 1 ? TimingRows{{original[0], {153, 353}}}
																													 : TimingRows{{original[0], {0, 340}}};
			RequireTimingProjection(expected);
			unchanged_metadata();
			Require(!dialog->IsOpen() && window->GetEnabled() && document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>({0, 1}) && commits == before + 1 && commit_type == AssFile::COMMIT_DIAG_TIME && changed_lines == 1, "Align did not publish exactly one active-line transaction while preserving the selected set");
			Capture();
			aegisub::gacui::smoke::CaptureWindow(*window, "main-toolbar-align-result-" + std::to_string(mode) + ".bmp");
			trace << mode << '\t' << (mode == 2 ? 0 : 4) << "\t8\t" << ids[1] << '\t' << expected[1].first << '\t' << expected[1].second << "\t2\t" << commits - before << '\t' << changed_lines << '\n';
			trace.flush();
			NativeEditorMenuClick("Edit", EditorAction::Undo);
			RequireTimingProjection(original);
			NativeEditorMenuClick("Edit", EditorAction::Redo);
			RequireTimingProjection(expected);
			unchanged_metadata();
			NativeEditorMenuClick("Edit", EditorAction::Undo);
			RequireTimingProjection(original);
		}
		{
			AlignObservedDialogs observed;
			GetNativeServiceSubstitution()->Substitute(&observed, false);
			auto unsubstitute = agi::make_scope_exit([&] { GetNativeServiceSubstitution()->Unsubstitute(&observed); });
			dialog = open_dialog();
			edit(dialog, "x", L"160");
			edit(dialog, "y", L"90");
			edit(dialog, "tolerance", L"0");
			click(*dialog->GetWindow(), dialog->GetControl("color"));
			auto *color = dialog->GetColorDialog();
			auto const color_handle = windows::GetWindowsForm(color->GetWindow()->GetNativeWindow())->GetWindowHandle();
			click(*color->GetWindow(), color->GetHtmlEditor());
			aegisub::gacui::smoke::OwnedKeyIo color_input(*color->GetWindow());
			color_input.Run(L"!KeyPress:Ctrl+A");
			color_input.Run(L"!Type:#000000");
			Require(color->GetColor() == agi::Color(0, 0, 0), "Native child color input did not select mismatch black");
			click(*color->GetWindow(), color->GetButton(aegisub::gacui::ColorPickerAction::Accept));
			drain_close(color_handle);
			auto const mismatch_revision = document.Revision();
			auto const mismatch_undo = document.CanUndo(), mismatch_redo = document.CanRedo();
			click(*dialog->GetWindow(), dialog->GetControl("accept"));
			queue.Until([&] { return observed.returned == 1 && !video.Snapshot().keypoint_pending; });
			Require(observed.owner == dialog->GetWindow()->GetNativeWindow() && observed.text == L"Selected position and color are not within tolerance!" &&
						dialog->IsOpen() && dialog->GetControl("accept")->GetEnabled() && document.Revision() == mismatch_revision && document.CanUndo() == mismatch_undo && document.CanRedo() == mismatch_redo,
					"Real anchor mismatch did not keep the Align dialog retryable while preserving document/history");
			RequireTimingProjection(original);
			check_layout(dialog, "retryable");
			for (auto name : {"x", "y", "tolerance", "color", "detectFade", "accept", "cancel"})
				Require(dialog->GetControl(name)->GetVisuallyEnabled(), "Align mismatch did not restore editable retry controls");
			cancel(dialog);
		}
		std::ofstream gradient("align-gradient.y4m", std::ios::binary);
		gradient << "YUV4MPEG2 W24 H24 F24000:1001 Ip A1:1 C420jpeg\n";
		std::string const gradient_chroma(24 * 24 / 2, static_cast<char>(128));
		for (int frame = 0; frame < 90; ++frame) {
			int const visibility = frame < 5 ? 0 : frame < 25 ? (frame - 5) * 5
											   : frame <= 45  ? 100
											   : frame < 66   ? (65 - frame) * 5
															  : 0;
			std::string luma(24 * 24, 16);
			for (int y = 8; y < 15; ++y)
				for (int x = 8; x < 15; ++x)
					luma[y * 24 + x] = static_cast<char>(16 + 219 * visibility / 100);
			gradient << "FRAME\n"
					 << luma << gradient_chroma;
		}
		gradient.close();
		Require(static_cast<bool>(gradient), "Could not publish real gradual-fade Y4M fixture");
		video.Open("align-gradient.y4m");
		queue.Until([&] { return video.Snapshot().loaded && !video.Snapshot().opening && video.Snapshot().path == "align-gradient.y4m"; });
		auto gradient_frame = video.DebugAcceptedFrameCount();
		video.Seek(35);
		WaitFrame(gradient_frame, 35);
		std::string const original_active_text = document.ActiveText();
		std::ofstream fade_trace("main-toolbar-align-fade.tsv");
		fade_trace << "round\tfirst-visible\tfull-in\tfull-out\tlast-visible\tstart-ms\tend-ms\tfade-in-ms\tfade-out-ms\ttext\n";
		for (int round = 0; round < 2; ++round) {
			auto const anchor_count = video.DebugAcceptedFrameCount();
			video.Seek(35);
			WaitFrame(anchor_count, 35);
			dialog = open_dialog();
			Require(dynamic_cast<GuiSelectableButton *>(dialog->GetControl("detectFade"))->GetSelected(), "Real gradual fade must use enabled Detect Fade");
			click(*dialog->GetWindow(), dialog->GetControl("roundFadeTimes"));
			Require(dynamic_cast<GuiSelectableButton *>(dialog->GetControl("roundFadeTimes"))->GetSelected() == static_cast<bool>(round), "Native fade rounding option did not select the requested precision");
			edit(dialog, "x", L"10");
			edit(dialog, "y", L"10");
			edit(dialog, "tolerance", L"20");
			aegisub::gacui::smoke::CaptureWindow(*dialog->GetWindow(), "main-toolbar-align-gradient-" + std::to_string(round) + ".bmp");
			auto const before = commits;
			auto const handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
			click(*dialog->GetWindow(), dialog->GetControl("accept"));
			Require(video.Snapshot().keypoint_pending, "Gradual fade Accept did not launch real decoder scan");
			queue.Until([&] { return !video.Snapshot().keypoint_pending; });
			drain_close(handle);
			TimingRows const expected{{original[0], {230, 2690}}};
			RequireTimingProjection(expected);
			std::string const fade_tag = round ? "\\fad(810,810)" : "\\fad(813,813)";
			std::string const expected_text = original_active_text.substr(0, 1) + fade_tag + original_active_text.substr(1);
			Require(document.ActiveText() == expected_text && commits == before + 1 && changed_lines == 1 && document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>({0, 1}), "Real gradual fade did not insert the exact independent raw/rounded ASS fade while preserving active-only scope");
			AssDialogue normalized(static_cast<AssDialogueBase const&>(document.ReadOnlyFile()->Events.back()));
			normalized.Text = original_active_text;
			Require(normalized.Id == ids[1] && normalized.GetEntryData(agi::Time(original[1].first).GetAssFormatted(), agi::Time(original[1].second).GetAssFormatted()) == entries[1] && document.ReadOnlyFile()->Events.front().Id == ids[0] && document.ReadOnlyFile()->Events.front().GetEntryData() == entries[0], "Gradual fade changed unrelated source metadata, order or the nonactive selected line");
			Capture();
			aegisub::gacui::smoke::CaptureWindow(*window, "main-toolbar-align-fade-result-" + std::to_string(round) + ".bmp");
			fade_trace << round << "\t6\t25\t45\t64\t230\t2690\t" << (round ? 810 : 813) << '\t' << (round ? 810 : 813) << '\t' << document.ActiveText() << '\n';
			fade_trace.flush();
			NativeEditorMenuClick("Edit", EditorAction::Undo);
			RequireTimingProjection(original);
			Require(document.ActiveText() == original_active_text, "Gradual-fade Undo did not restore original raw text bytes");
			NativeEditorMenuClick("Edit", EditorAction::Redo);
			RequireTimingProjection(expected);
			Require(document.ActiveText() == expected_text, "Gradual-fade Redo did not restore exact fade precision");
			NativeEditorMenuClick("Edit", EditorAction::Undo);
			RequireTimingProjection(original);
			unchanged_metadata();
		}
		Require(static_cast<bool>(fade_trace), "Could not publish exact gradual fade evidence");
		video.Open("workspace.y4m");
		queue.Until([&] { return video.Snapshot().loaded && !video.Snapshot().opening && video.Snapshot().path == "workspace.y4m"; });
		NativeGridSelectRow(0);
		auto restored = video.DebugAcceptedFrameCount();
		video.Seek(0);
		WaitFrame(restored, 0);
		OPT_SET("Tool/Align to Video/Tolerance")->SetInt(original_tolerance);
		OPT_SET("Tool/Align to Video/Detect Fade")->SetBool(original_detect);
		OPT_SET("Tool/Align to Video/Round Fade Times")->SetBool(original_round);
		OPT_SET("Tool/Align to Video/Maximized")->SetBool(original_maximized);
		std::ifstream source_after("workspace.ass", std::ios::binary);
		std::string const bytes_after{std::istreambuf_iterator<char>(source_after), std::istreambuf_iterator<char>()};
		Require(source_bytes == bytes_after && Capture() == initial_pixels && errors.empty() && static_cast<bool>(trace), "Align scenario changed source bytes, failed to restore actual original video or failed artifact publication");
		Pass("WorkspaceNativeAlignToVideoCfrVfrActiveLineHistoryAndFirstFrame");
		Pass("WorkspaceNativeAlignToVideoRealGradientRawAndRoundedFade");
		Pass("WorkspaceAlignToVideoInsetsResizeAndScanningState");
	}

	void MainToolbarSave() {
		Require(document.IsModified(), "The native toolbar save scenario has no unsaved edit");
		auto const revision = document.Revision();
		auto const text = document.ActiveText();
		NativeToolbarClick(workspace->Editor().GetButton(EditorAction::Save));
		Require(!document.IsModified() && document.Revision() == revision + 1 && document.ActiveText() == text,
				"Native toolbar Save did not publish the saved document checkpoint");
		SubtitleDocument reloaded;
		reloaded.Load("workspace.ass");
		Require(reloaded.RowCount() == document.RowCount() && reloaded.ActiveText() == text,
				"Native toolbar Save did not persist the shared edited document");
		Pass("WorkspaceNativeMainToolbarSavePersistsEditedDocument");
	}

	void MinimumWindowStatus() {
		std::ofstream geometry("main-toolbar-layout.tsv");
		geometry << "client_width\tclient_height\tdpi\tcommand\tx1\ty1\tx2\ty2\n";
		workspace->SetDisplayMode(true, true);
		for (auto size : {Size(1280, 800), Size(1040, 740), Size(1600, 1000)}) {
			window->SetClientSize(size);
			CheckDisplayGeometry(true, true);
			Require(window->GetClientSize() == size, "The status bar increased the supported window minimum size");
			auto open = workspace->Editor().GetButton(EditorAction::Open)->GetBoundsComposition()->GetGlobalBounds();
			auto toolbar = layout->GetToolbarMount()->GetBoundsComposition()->GetGlobalBounds();
			Require(!workspace->Editor().GetButton(EditorAction::CancelLoad)->GetVisible() && !workspace->Editor().GetRowsMenuButton(),
					"Idle toolbar commands overflowed into an isolated second row at the supported minimum width");
			vl::vint right = toolbar.x1;
			for (auto const& [command, button] : workspace->Editor().GetMainToolbarButtons()) {
				auto const bounds = button->GetBoundsComposition()->GetGlobalBounds();
				Require(bounds.y1 == open.y1 && bounds.x1 >= right && bounds.x2 <= toolbar.x2 && bounds.Width() == 24,
						"A wx main toolbar icon wrapped, overlapped or escaped its supported viewport: " + command);
				right = bounds.x2;
				geometry << size.x << '\t' << size.y << '\t'
						 << GetDpiForWindow(windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle()) << '\t'
						 << command << '\t' << bounds.x1 << '\t' << bounds.y1 << '\t' << bounds.x2 << '\t' << bounds.y2 << '\n';
			}
			aegisub::gacui::smoke::CaptureWindow(*window, "main-toolbar-" + std::to_string(size.x) + "x" + std::to_string(size.y) + ".bmp");
			auto bar = layout->GetStatusMount()->GetBoundsComposition()->GetGlobalBounds();
			auto activity = workspace->Editor().GetStatusLabel()->GetBoundsComposition()->GetGlobalBounds();
			auto summary = workspace->Editor().GetSummaryLabel()->GetBoundsComposition()->GetGlobalBounds();
			Require(activity.x1 >= bar.x1 && activity.x2 <= summary.x1 && summary.x2 <= bar.x2 &&
						activity.y1 >= bar.y1 && activity.y2 <= bar.y2 && summary.y1 >= bar.y1 && summary.y2 <= bar.y2,
					"The bottom status text overlaps or escapes its supported client width");
		}
		window->SetClientSize(Size(1100, 1040));
		workspace->SetDisplayMode(false, false);
		CheckDisplayGeometry(false, false);
		Require(static_cast<bool>(geometry), "Could not write main toolbar layout evidence");
		Pass("WorkspaceStatusRemainsVisibleAtStartupAndMinimumSizes");
	}

	void Drag(GuiGraphicsComposition *splitter, vl::vint dx, vl::vint dy, char const *trace_name = nullptr) {
		auto bounds = splitter->GetGlobalBounds();
		Require(splitter->GetEventuallyVisible() && bounds.Width() > 0 && bounds.Height() > 0,
				"Cannot drag an empty or hidden workspace splitter");
		auto x = (bounds.x1 + bounds.x2) / 2, y = (bounds.y1 + bounds.y2) / 2;
		std::ofstream drag_trace;
		if (trace_name) {
			drag_trace.open(trace_name);
			Require(static_cast<bool>(drag_trace), "Cannot create the bounded splitter trace");
			drag_trace << "phase\tcoordinate-space\tx\ty\tdx\tdy\trow0-option\trow0-cell-height\twork-height\twork-padding"
						  "\tsplitter-cached-y1\tsplitter-cached-y2\tsplitter-global-y1\tsplitter-global-y2"
						  "\tcommands-height\tcommands-min-height\tcommands-parent-height\tcommands-parent-min-height"
						  "\teditor-height\teditor-min-height\tedit-table-min-height\tclient-width\tclient-height"
						  "\troot-x1\troot-y1\troot-x2\troot-y2\n";
		}
		auto trace = [&](char const *phase, vl::vint input_x, vl::vint input_y, char const *coordinate_space = "requested-logical") {
			if (!trace_name)
				return;
			auto *table = layout->GetWorkTable();
			auto const cached = splitter->GetCachedBounds();
			auto const global = splitter->GetGlobalBounds();
			auto *commands = workspace->Editor().GetCommandButtonsRow();
			auto *editor_mount = layout->GetEditorMount()->GetBoundsComposition();
			auto const root = window->GetBoundsComposition()->GetGlobalBounds();
			auto const client = window->GetClientSize();
			drag_trace << phase << '\t' << coordinate_space << '\t' << input_x << '\t' << input_y << '\t' << dx << '\t' << dy << '\t'
					   << table->GetRowOption(0).absolute << '\t' << table->GetSitedCell(0, 0)->GetCachedBounds().Height() << '\t'
					   << table->GetCachedBounds().Height() << '\t' << table->GetCellPadding() << '\t'
					   << cached.y1 << '\t' << cached.y2 << '\t' << global.y1 << '\t' << global.y2 << '\t'
					   << commands->GetCachedBounds().Height() << '\t' << commands->GetCachedMinSize().y << '\t'
					   << commands->GetParent()->GetCachedBounds().Height() << '\t' << commands->GetParent()->GetCachedMinSize().y << '\t'
					   << editor_mount->GetCachedBounds().Height() << '\t' << editor_mount->GetCachedMinSize().y << '\t'
					   << layout->GetEditorMounts().panel.table->GetCachedMinSize().y << '\t' << client.x << '\t' << client.y << '\t'
					   << root.x1 << '\t' << root.y1 << '\t' << root.x2 << '\t' << root.y2 << '\n'
					   << std::flush;
			Require(static_cast<bool>(drag_trace), "Could not write the bounded splitter trace");
		};
		auto mouse = [&](wchar_t const *action, vl::vint px, vl::vint py) {
			io->Run(vl::WString(action) + vl::itow(px) + L"," + vl::itow(py));
		};
		auto input = [&] {
			trace("before", x, y);
			mouse(L"!LeftDown:", x, y);
			trace("down", x, y);
			Require(window->GetNativeWindow()->IsCapturing(), "Native splitter press did not capture its own window");
			mouse(L"!MouseMove:", x + dx, y + dy);
			trace("move", x + dx, y + dy);
			mouse(L"!LeftUp:", x + dx, y + dy);
			trace("up", x + dx, y + dy);
			window->ForceCalculateSizeImmediately();
			Require(!window->GetNativeWindow()->IsCapturing(), "Native splitter release retained mouse capture");
		};
		if (trace_name) {
			auto *receiver = splitter->GetEventReceiver();
			auto down = receiver->mouseDown.AttachLambda([&](auto *, GuiMouseEventArgs& args) { trace("event-down", args.x, args.y, "event-local"); });
			auto disconnect_down = agi::make_scope_exit([&] { receiver->mouseDown.Detach(down); });
			auto move = receiver->mouseMove.AttachLambda([&](auto *, GuiMouseEventArgs& args) { trace("event-move", args.x, args.y, "event-local"); });
			auto disconnect_move = agi::make_scope_exit([&] { receiver->mouseMove.Detach(move); });
			auto up = receiver->mouseUp.AttachLambda([&](auto *, GuiMouseEventArgs& args) { trace("event-up", args.x, args.y, "event-local"); });
			auto disconnect_up = agi::make_scope_exit([&] { receiver->mouseUp.Detach(up); });
			input();
		}
		else
			input();
	}

	void IndependentNativeSplitters() {
		auto initial = WorkspaceGeometry();
		auto main_height = layout->GetWorkTable()->GetRowOption(0).absolute;
		auto audio_height = layout->GetAudioTable()->GetRowOption(0).absolute;
		auto video_width = layout->GetMediaTable()->GetColumnOption(0).absolute;
		Drag(layout->GetAudioSplitter(), 0, 32);
		auto audio_drag = WorkspaceGeometry();
		Require(audio_drag[1].Height() > initial[1].Height() && audio_drag[2].Height() < initial[2].Height() &&
					audio_drag[0] == initial[0] && audio_drag[3] == initial[3] && layout->GetWorkTable()->GetRowOption(0).absolute == main_height,
				"Dragging audio/editor moved the video or whole-width grid divider");
		auto audio_after = layout->GetAudioTable()->GetRowOption(0).absolute;
		Drag(layout->GetMainSplitter(), 0, 36);
		auto main_drag = WorkspaceGeometry();
		Require(main_drag[0].Height() > audio_drag[0].Height() && main_drag[2].Height() > audio_drag[2].Height() &&
					main_drag[3].Height() < audio_drag[3].Height() && main_drag[1].Height() == audio_drag[1].Height() &&
					layout->GetAudioTable()->GetRowOption(0).absolute == audio_after,
				"Dragging upper/grid changed the independent audio height or failed to resize the upper region");
		Drag(layout->GetVideoSplitter(), 24, 0);
		auto width_drag = WorkspaceGeometry();
		Require(width_drag[0].Width() > main_drag[0].Width() && width_drag[2].Width() < main_drag[2].Width() &&
					width_drag[3] == main_drag[3] && width_drag[1].Height() == main_drag[1].Height(),
				"The video width splitter changed independent vertical partitions");
		auto const adjusted_upper = layout->GetWorkTable()->GetRowOption(0).absolute;
		auto const adjusted_audio = layout->GetAudioTable()->GetRowOption(0).absolute;
		auto const adjusted_video = layout->GetMediaTable()->GetColumnOption(0).absolute;
		std::ofstream resize_trace("splitter-resize.tsv");
		resize_trace << "client-height\tupper-height\taudio-height\tvideo-width\n";
		for (auto const height : {1160, 1100, 1040}) {
			window->SetClientSize(Size(1100, height));
			CheckDisplayGeometry(true, true);
			auto const resized = WorkspaceGeometry();
			resize_trace << height << '\t' << layout->GetWorkTable()->GetRowOption(0).absolute << '\t'
						 << layout->GetAudioTable()->GetRowOption(0).absolute << '\t' << layout->GetMediaTable()->GetColumnOption(0).absolute << '\n';
			Require(window->GetClientSize() == Size(1100, height) &&
						layout->GetWorkTable()->GetRowOption(0).absolute == adjusted_upper &&
						layout->GetAudioTable()->GetRowOption(0).absolute == adjusted_audio &&
						layout->GetMediaTable()->GetColumnOption(0).absolute == adjusted_video &&
						resized[0] == width_drag[0] && resized[1] == width_drag[1] && resized[2] == width_drag[2],
					"Ordinary unclamped resize reset user-adjusted splitter tracks or pane geometry");
		}
		resize_trace.close();
		Require(static_cast<bool>(resize_trace), "Could not retain splitter resize geometry evidence");
		Pass("WorkspaceNativeResizePreservesAdjustedSplitterTracks");
		window->SetClientSize(Size(1200, 1160));
		CheckDisplayGeometry(true, true);
		auto before_resize_drag = WorkspaceGeometry();
		Drag(layout->GetAudioSplitter(), 0, -16);
		Require(WorkspaceGeometry()[1].Height() < before_resize_drag[1].Height() && WorkspaceGeometry()[3] == before_resize_drag[3],
				"The independent audio splitter stopped responding after window resize");
		Drag(layout->GetAudioSplitter(), 0, 10000);
		auto editor_bounds = WorkspaceGeometry()[2];
		auto *body_bounds = workspace->Editor().GetTextEditor()->GetBoundsComposition();
		auto body = body_bounds->GetGlobalBounds();
		Require(editor_bounds.Height() >= 200 && body.Height() >= body_bounds->GetPreferredMinSize().y &&
					body.y1 >= editor_bounds.y1 && body.y2 <= editor_bounds.y2,
				"Extreme audio dragging collapsed the subtitle input below its declared minimum");
		Drag(layout->GetAudioSplitter(), 0, -10000);
		Require(WorkspaceGeometry()[1].Height() >= 180, "Extreme audio dragging collapsed the waveform panel");
		Drag(layout->GetMainSplitter(), 0, 10000);
		Require(WorkspaceGeometry()[3].Height() >= 140, "Extreme upper/grid dragging collapsed the full-width grid");
		Drag(layout->GetMainSplitter(), 0, -10000);
		CheckDisplayGeometry(true, true);
		auto minimum = WorkspaceGeometry();
		Require(minimum[0].Height() >= 320 && minimum[1].Height() >= 180 && minimum[2].Height() >= 200,
				"Extreme upper/grid dragging collapsed a media or subtitle-editing pane");
		Drag(layout->GetVideoSplitter(), 10000, 0);
		Require(WorkspaceGeometry()[2].Width() >= 620, "Extreme video dragging collapsed the editor/audio column");
		Drag(layout->GetVideoSplitter(), -10000, 0);
		Require(WorkspaceGeometry()[0].Width() >= 360, "Extreme video dragging collapsed the video pane");
		window->SetClientSize(Size(1100, 1040));
		window->ForceCalculateSizeImmediately();
		Drag(layout->GetMainSplitter(), 0, main_height - layout->GetWorkTable()->GetRowOption(0).absolute);
		Drag(layout->GetAudioSplitter(), 0, audio_height - layout->GetAudioTable()->GetRowOption(0).absolute);
		Drag(layout->GetVideoSplitter(), video_width - layout->GetMediaTable()->GetColumnOption(0).absolute, 0);
		CheckDisplayGeometry(true, true);
		Require(document.RowCount() == 0 && !document.IsModified() && !document.CanUndo() &&
					!workspace->Video().Snapshot().loaded && !workspace->Audio().Snapshot().loaded && errors.empty(),
				"Layout input changed document history or created media sources");
		workspace->SetDisplayMode(false, false);
		CheckDisplayGeometry(false, false);
		Pass("WorkspaceNativeSplittersResizeIndependentRegions");
	}

	void PreferredEditorAreaHeight() {
		auto *height_option = OPT_SET("Subtitle/Edit Box/Display Height");
		auto *commands_option = OPT_SET("Subtitle/Edit Box/Command Buttons/Commands");
		auto *commands_enabled = OPT_SET("Subtitle/Edit Box/Command Buttons/Enabled");
		auto const old_height = height_option->GetInt();
		auto const old_commands = commands_option->GetListString();
		auto const old_enabled = commands_enabled->GetBool();
		auto const old_original = workspace->Editor().GetShowOriginalCheck()->GetSelected();
		auto const old_size = window->GetClientSize();
		auto const old_upper = layout->GetWorkTable()->GetRowOption(0).absolute;
		auto const old_video = workspace->IsVideoVisible(), old_audio = workspace->IsAudioVisible();
		auto const revision = document.Revision();
		auto const modified = document.IsModified();
		auto const undo = document.CanUndo(), redo = document.CanRedo();
		auto const selected = document.SelectedRows();
		auto *body = workspace->Editor().GetTextEditor();
		auto const text = body->GetText();
		auto const caret_begin = body->GetCaretBegin(), caret_end = body->GetCaretEnd();
		std::ofstream evidence("editor-area-height.tsv");
		evidence << "phase\tpreference\tclient-height\tupper-height\tgrid-height\tbody-height\tcommands-height\tcommands-min-height\tcommands-width\tcommands-cell-height\n";
		auto settled = [&](char const *phase) {
			queue.Flush();
			for (int layout_phase = 0; layout_phase < 2; ++layout_phase) {
				window->GetBoundsComposition()->ForceCalculateSizeImmediately();
				aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			}
			auto geometry = WorkspaceGeometry();
			auto const upper = layout->GetWorkTable()->GetRowOption(0).absolute;
			for (int frame = 0; frame < 4; ++frame) {
				window->ForceCalculateSizeImmediately();
				Require(WorkspaceGeometry() == geometry && layout->GetWorkTable()->GetRowOption(0).absolute == upper,
						std::string("Editor height produced a layout feedback loop after settling: ") + phase);
			}
			auto const body_bounds = body->GetBoundsComposition()->GetGlobalBounds();
			auto *commands = workspace->Editor().GetCommandButtonsRow();
			evidence << phase << '\t' << height_option->GetInt() << '\t' << window->GetClientSize().y << '\t' << upper
					 << '\t' << geometry[3].Height() << '\t' << body_bounds.Height() << '\t'
					 << (commands && commands->GetVisible() ? commands->GetCachedBounds().Height() : 0) << '\t'
					 << (commands ? commands->GetCachedMinSize().y : 0) << '\t' << (commands ? commands->GetCachedBounds().Width() : 0) << '\t'
					 << (commands ? commands->GetParent()->GetCachedBounds().Height() : 0) << '\n';
			Require(geometry[3].Height() >= 140 && body_bounds.Height() >= body->GetBoundsComposition()->GetPreferredMinSize().y &&
						body_bounds.y1 >= geometry[2].y1 && body_bounds.y2 <= geometry[2].y2,
					"Preferred editor area height squeezed the grid or subtitle body below its minimum");
			return upper;
		};
		commands_enabled->SetBool(false);
		workspace->Editor().GetShowOriginalCheck()->SetSelected(false);
		window->SetClientSize(Size(1400, 1040));
		height_option->SetInt(600);
		for (auto [video, audio] : std::array{std::pair{false, false}, std::pair{false, true}, std::pair{true, false}, std::pair{true, true}}) {
			workspace->SetDisplayMode(video, audio);
			CheckDisplayGeometry(video, audio);
			Require(settled("preferred-media-mode") == 600 && height_option->GetInt() == 600,
					"The saved height was not consumed by the whole edit-area/grid divider in every media mode");
		}
		workspace->Editor().GetShowOriginalCheck()->SetSelected(true);
		Require(settled("original-visible") == 600, "Show Original changed a sufficient explicit whole-area preference");
		height_option->SetInt(640);
		Require(settled("apply-with-original") == 640, "Applying height while Original was visible did not update the divider");
		workspace->Editor().GetShowOriginalCheck()->SetSelected(false);
		Require(settled("original-hidden") == 640, "Hiding Original restored a stale pre-Apply divider height");
		window->SetClientSize(Size(1400, 720));
		Require(settled("small-window") < 640 && height_option->GetInt() == 640,
				"Window shrink failed to reserve Grid space or overwrote the saved height");
		window->SetClientSize(Size(1400, 1040));
		Require(settled("restored-window") == 640, "Restoring window space lost the unclamped preferred height");
		aegisub::gacui::smoke::CaptureWindow(*window, "editor-height-explicit-restored.bmp");
		auto const original_zoom = workspace->Video().GetZoom();
		Require(workspace->Video().SetZoom(.5), "Could not request a smaller video viewport with explicit editor height");
		Capture();
		auto const zoomed = workspace->Video().DebugSurfaceSnapshot().viewport;
		Require(zoomed.width == 160 && zoomed.height == 90 && settled("explicit-height-half-zoom") == 640 && height_option->GetInt() == 640,
				"Video zoom replaced the explicit whole-area height or failed to update rendered viewport size");
		Require(workspace->Video().SetZoom(original_zoom), "Could not restore video zoom after preferred-height checks");
		Capture();
		Require(settled("explicit-height-restored-zoom") == 640, "Restoring video zoom discarded the explicit height");
		Pass("WorkspaceExplicitEditorHeightSurvivesVideoZoom");
		Pass("WorkspaceEditorAreaPreferenceSurvivesMediaAndWindowChanges");
		auto const previous_audio = layout->GetAudioTable()->GetRowOption(0).absolute;
		auto const previous_video = layout->GetMediaTable()->GetColumnOption(0).absolute;
		Drag(layout->GetMainSplitter(), 0, 24);
		Drag(layout->GetAudioSplitter(), 0, 100);
		Drag(layout->GetVideoSplitter(), 280, 0);
		auto const dragged_upper = settled("explicit-preference-native-drags");
		auto const dragged_audio = layout->GetAudioTable()->GetRowOption(0).absolute;
		auto const dragged_video = layout->GetMediaTable()->GetColumnOption(0).absolute;
		Require(dragged_upper > 640 && dragged_audio > previous_audio && dragged_video > previous_video && height_option->GetInt() == 640,
				"An explicit height preference prevented independent native splitter input or persisted a session drag");
		window->SetClientSize(Size(1100, 720));
		Require(settled("dragged-tracks-small-window") < dragged_upper &&
					layout->GetAudioTable()->GetRowOption(0).absolute < dragged_audio &&
					layout->GetMediaTable()->GetColumnOption(0).absolute < dragged_video,
				"The smaller native window did not exercise all three splitter clamps");
		window->SetClientSize(Size(1400, 1040));
		Require(settled("dragged-tracks-restored-window") == dragged_upper &&
					layout->GetAudioTable()->GetRowOption(0).absolute == dragged_audio &&
					layout->GetMediaTable()->GetColumnOption(0).absolute == dragged_video && height_option->GetInt() == 640,
				"Layout notifications discarded a dragged preferred track while the native window was clamped");
		height_option->SetInt(640);
		Drag(layout->GetAudioSplitter(), 0, previous_audio - layout->GetAudioTable()->GetRowOption(0).absolute);
		Drag(layout->GetVideoSplitter(), previous_video - layout->GetMediaTable()->GetColumnOption(0).absolute, 0);
		Require(settled("reapply-after-native-drags") == 640, "Reapplying height did not replace the session's native divider override");
		Pass("WorkspaceExplicitEditorHeightPreservesNativeDividerRequests");
		commands_option->SetListString({"edit/undo|Undo subtitle editing changes", "edit/redo|Redo subtitle editing changes",
										"edit/line/copy|Copy selected subtitle lines", "edit/line/paste|Paste copied subtitle lines",
										"subtitle/insert/before|Insert a subtitle before selection", "subtitle/insert/after|Insert a subtitle after selection",
										"subtitle/find|Find text in subtitle document", "time/shift|Shift subtitle timing values"});
		commands_enabled->SetBool(true);
		height_option->SetInt(-1);
		settled("commands-wide");
		auto const wide_commands = workspace->Editor().GetCommandButtonsRow()->GetCachedBounds().Height();
		window->SetClientSize(Size(1100, 1040));
		settled("commands-wrapped");
		Require(workspace->Editor().GetCommandButtonsRow()->GetCachedBounds().Height() > wide_commands,
				"The representative Commands Bar did not wrap at the narrower editor width");
		workspace->Editor().GetShowOriginalCheck()->SetSelected(true);
		auto const expanded = settled("automatic-extra-controls");
		aegisub::gacui::smoke::CaptureWindow(*window, "editor-height-auto-wrapped.bmp");
		Drag(layout->GetMainSplitter(), 0, 24, "editor-height-drag-trace.tsv");
		Require(settled("automatic-extra-controls-drag") == expanded + 24 && height_option->GetInt() == -1,
				"Automatic divider drag counted the visible extra controls twice or persisted the session height");
		workspace->Editor().GetShowOriginalCheck()->SetSelected(false);
		auto const without_original = settled("automatic-drag-original-hidden");
		Require(without_original < expanded + 24, "Hiding Original did not release its automatic height after a native drag");
		workspace->Editor().GetShowOriginalCheck()->SetSelected(true);
		Require(settled("automatic-drag-original-restored") == expanded + 24,
				"Revealing Original lost the automatic native divider request");
		height_option->SetInt(-1);
		Require(settled("automatic-extra-controls-reapplied") == expanded, "Reapplying automatic sizing retained the old session override");
		Pass("WorkspaceAutomaticEditorHeightDragCountsExtraControlsOnce");
		height_option->SetInt(0);
		auto const minimum = settled("lower-bound");
		Require(minimum <= expanded && height_option->GetInt() == 0, "Legal zero height was not clamped without changing its option");
		height_option->SetInt(2000);
		Require(settled("upper-bound") > minimum && height_option->GetInt() == 2000,
				"Legal maximum height did not reserve Grid space while retaining its preference");
		height_option->SetInt(-1);
		auto const restored_auto = settled("restore-auto");
		Require(restored_auto == 480 + 134 + 10 + workspace->Editor().GetCommandButtonsRow()->GetCachedMinSize().y,
				"Restore did not use automatic base height plus Original and the Commands Bar intrinsic content minimum");
		auto const restored_geometry = WorkspaceGeometry();
		auto const restored_commands = workspace->Editor().GetCommandButtonsRow()->GetCachedBounds();
		auto const restored_commands_min = workspace->Editor().GetCommandButtonsRow()->GetCachedMinSize();
		for (int cycle = 0; cycle < 3; ++cycle) {
			height_option->SetInt(0);
			settled("repeat-lower-bound");
			height_option->SetInt(2000);
			settled("repeat-upper-bound");
			height_option->SetInt(-1);
			Require(settled("repeat-restore-auto") == restored_auto && WorkspaceGeometry() == restored_geometry &&
						workspace->Editor().GetCommandButtonsRow()->GetCachedBounds() == restored_commands &&
						workspace->Editor().GetCommandButtonsRow()->GetCachedMinSize() == restored_commands_min,
					"Repeated preferred-height clamps drifted the automatic workspace or Commands Bar geometry");
		}
		aegisub::gacui::smoke::CaptureWindow(*window, "editor-height-auto-restored.bmp");
		commands_enabled->SetBool(false);
		workspace->Editor().GetShowOriginalCheck()->SetSelected(false);
		Require(settled("automatic-controls-hidden") == 480, "Hiding extra controls did not return the automatic base height");
		Pass("WorkspaceEditorAreaPreferenceCoordinatesOriginalAndWrappedCommands");
		commands_option->SetListString(old_commands);
		commands_enabled->SetBool(old_enabled);
		workspace->Editor().GetShowOriginalCheck()->SetSelected(old_original);
		height_option->SetInt(old_height);
		window->SetClientSize(old_size);
		workspace->SetDisplayMode(old_video, old_audio);
		settled("restored-options");
		Drag(layout->GetMainSplitter(), 0, old_upper - layout->GetWorkTable()->GetRowOption(0).absolute);
		Require(settled("restored-session-divider") == old_upper, "Height acceptance did not restore the existing session divider");
		Require(document.Revision() == revision && document.IsModified() == modified && document.CanUndo() == undo &&
					document.CanRedo() == redo && document.SelectedRows() == selected && body->GetText() == text &&
					body->GetCaretBegin() == caret_begin && body->GetCaretEnd() == caret_end,
				"Height, content visibility or Restore modified document history, text, selection or caret");
		evidence.close();
		Require(static_cast<bool>(evidence), "Could not retain editor area height evidence");
	}

	void OpenCombinedDocuments() {
		dialogs->open_path = "workspace.ass";
		NativeToolbarClick(workspace->Editor().GetButton(EditorAction::Open));
		Require(loader.IsLoading() && workspace->Editor().GetButton(EditorAction::CancelLoad)->GetVisible() &&
					!workspace->Editor().GetButton(EditorAction::New)->GetEnabled() &&
					!workspace->Editor().GetButton(EditorAction::Save)->GetEnabled() &&
					!workspace->Editor().GetButton(EditorAction::SnapStart)->GetEnabled() &&
					!workspace->Editor().GetButton(EditorAction::SnapEnd)->GetEnabled(),
				"Native Open did not publish the loading toolbar guards and cancel action");
		queue.Until([&] { return !loader.IsLoading(); });
		Require(document.RowCount() == 2 && document.ActiveRow() == 0 && document.ActiveText() == InitialText && FromGac(workspace->Editor().GetTextEditor()->GetText()) == InitialText,
				"The combined editor did not load the complete subtitle document");
		RequireTimingCommandsBlocked();
		dialogs->open_path = "workspace.y4m";
		Click(VideoAction::Open);
		RequireTimingCommandsBlocked();
		queue.Until([&] {
			auto const& state = workspace->Video().Snapshot();
			if (!state.last_open.error.empty())
				throw std::runtime_error("OpenCombinedDocuments video open failed: " + state.last_open.error);
			if (!state.subtitles_error.empty())
				throw std::runtime_error("OpenCombinedDocuments subtitle renderer failed: " + state.subtitles_error);
			return state.loaded && state.subtitles_ready && !state.subtitles_pending;
		});
		auto before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(before, 0);
		initial_pixels = Capture();
		initial_surface = workspace->Video().DebugSurfaceSnapshot();
		Require(LitPixels(initial_pixels) > 100, "The real libass renderer did not draw the initial white glyphs over black video");
		Require(workspace->IsVideoVisible() && !workspace->IsAudioVisible(),
				"Opening video did not reveal only its previously hidden media pane");
		Require(workspace->Video().Snapshot().selected_provider == "YUV4MPEG" && dialogs->open_requests == 2 && errors.empty(), "The combined controls lost video factory selection or reported an error");
		Pass("WorkspaceOpensSubtitleAndVideoControlsWithRealLibassPixels");
	}

	void SecondaryStyleCatalogWatch() {
		auto const deadline = scene_deadline;
		auto& secondary = workspace->SecondarySubtitles();
		auto& commands = workspace->MediaCommands();
		auto pump = [&] {
			Require(Clock::now() < deadline, "Style catalog watch exceeded its immutable 60-second deadline");
			queue.Flush();
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window, aegisub::gacui::smoke::RequireIsolatedKeyDesktop, deadline);
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		};
		auto wait = [&](auto&& ready, char const *message) {
			auto const stage_deadline = std::min(deadline, Clock::now() + std::chrono::seconds(8));
			while (!ready()) { Require(Clock::now() < stage_deadline, message); pump(); }
		};
		auto quiet = [&] { auto const until = Clock::now() + std::chrono::milliseconds(400); while (Clock::now() < until) pump(); };
		auto execute = [&](char const *name) {
			commands.RefreshState();
			Require(commands.QueryCommand(name).enabled && commands.Execute(name), "Style catalog watch command was not enabled and consumed");
		};
		dialogs->open_path = "workspace.ass";
		Click(EditorAction::Open);
		wait([&] { return !loader.IsLoading(); }, "Style-watch primary load did not finish");
		SetLiveText("Style watch primary history Ω");
		wait([&] { return workspace->IsAssociatedMediaComplete() && commands.QueryCommand("video/secondary_subtitles/current").enabled; }, "Style-watch primary owner did not become ready");
		auto const revision = document.Revision(), committed = document.CommittedRevision();
		auto const text = document.ActiveText();
		auto const selected = document.SelectedRows();
		auto const undo = document.CanUndo(), redo = document.CanRedo(), modified = document.IsModified();
		agi::MRUManager recent("style-watch-mru.json", "{}");
		recent.Add("Subtitle", "workspace.ass");
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore_mru = agi::make_scope_exit([&] { config::mru = previous_mru; });
		auto const primary_recent = *recent.Get("Subtitle");
		auto primary = [&] {
			Require(document.Path() == "workspace.ass" && document.Revision() == revision && document.CommittedRevision() == committed &&
					document.ActiveText() == text && document.SelectedRows() == selected && document.CanUndo() == undo && document.CanRedo() == redo &&
					document.IsModified() == modified && !workspace->Editor().HasDraft() && FromGac(workspace->Editor().GetTextEditor()->GetText()) == text && *recent.Get("Subtitle") == primary_recent,
				"Style catalog reload changed primary ownership, history, fields, selection or MRU");
		};
		auto catalog = [](char const *name, double font_size) {
			AssStyleStorage storage;
			storage.LoadCatalog(name);
			storage.clear();
			auto style = std::make_unique<AssStyle>();
			style->name = "Default";
			style->font = "Arial";
			style->fontsize = font_size;
			style->UpdateData();
			storage.push_back(std::move(style));
			storage.Save();
			AssStyleStorage written;
			written.LoadCatalog(name);
			auto const *saved = written.GetStyle("Default");
			Require(saved && saved->fontsize == font_size, "Style-watch catalog fixture did not serialize the expected font size");
		};
		catalog("watch-a", 24);
		catalog("watch-b", 63);
		OPT_SET("Subtitle Format/SRT/Default Style Catalog")->SetString("watch-a");
		std::filesystem::create_directory("style-watch-input");
		std::ofstream input("style-watch-input/subtitles.srt", std::ios::binary);
		input << "1\n00:00:00,000 --> 00:00:02,000\nCatalog witness Ω\n\n";
		input.close();
		Require(static_cast<bool>(input), "Could not create the independent style-watch subtitle source");
		auto has_size = [&](double font_size) {
			auto const *source = secondary.Document();
			if (!source || source == &document || !source->ReadOnlyFile() || source->ActiveText() != "Catalog witness Ω")
				return false;
			for (auto const& style : source->ReadOnlyFile()->Styles)
				if (style.name == "Default")
					return style.fontsize == font_size;
			return false;
		};
		auto const before_open = secondary.Snapshot().source_revision;
		dialogs->open_path = "style-watch-input/subtitles.srt";
		execute("video/secondary_subtitles/open");
		wait([&] { return !loader.IsLoading() && has_size(24) && secondary.Snapshot().source_revision >= before_open + 2; }, "Style-watch initial source and reconciliation did not finish");
		quiet();
		primary();
		auto version = secondary.Snapshot().source_revision;
		catalog("watch-a", 44);
		wait([&] { return !loader.IsLoading() && has_size(44) && secondary.Snapshot().source_revision > version; }, "Selected style catalog file change did not reload the published SRT source");
		primary();
		Pass("SecondaryStyleCatalogFileChangeReloadsPublishedText");

		OPT_SET("Subtitle Format/SRT/Default Style Catalog")->SetString("watch-b");
		wait([&] { return !loader.IsLoading() && has_size(63); }, "Style catalog preference change did not rebind and reload the source");
		quiet();
		version = secondary.Snapshot().source_revision;
		catalog("watch-a", 85);
		quiet();
		Require(secondary.Snapshot().source_revision == version && has_size(63), "An obsolete style catalog still triggered a source reload");
		primary();
		Pass("SecondaryStyleCatalogPreferenceChangeReplacesOldSubscription");

		execute("video/secondary_subtitles/toggle");
		Require(!OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool(), "Style-watch hidden witness did not update its real option");
		catalog("watch-b", 79);
		quiet();
		Require(secondary.Snapshot().source_revision == version && has_size(63) && !loader.IsLoading(), "A hidden source bypassed the style-watch readiness boundary");
		execute("video/secondary_subtitles/toggle");
		wait([&] { return !loader.IsLoading() && has_size(79); }, "Showing the source did not consume its pending style change");
		Click(workspace->Editor().GetMainToolbarButtons().at(15).second);
		auto *properties = workspace->Editor().GetSubtitlePropertiesDialog();
		Require(properties && properties->IsOpen() && !window->GetEnabled() && workspace->Editor().CommandsBlocked(), "Style-watch busy witness did not acquire its real modal owner");
		version = secondary.Snapshot().source_revision;
		catalog("watch-b", 91);
		quiet();
		Require(secondary.Snapshot().source_revision == version && has_size(79) && !loader.IsLoading(), "A busy owner did not defer its pending style change");
		auto *host = properties->GetWindow();
		auto const handle = windows::GetWindowsForm(host->GetNativeWindow())->GetWindowHandle();
		Ui07Click(*host, properties->GetCancelButton(), deadline);
		Ui07DrainClose(handle, deadline);
		wait([&] { return !workspace->Editor().CommandsBlocked() && !loader.IsLoading() && has_size(91); }, "Modal release did not consume its pending style change");
		execute("video/secondary_subtitles/current");
		version = secondary.Snapshot().source_revision;
		catalog("watch-b", 103);
		OPT_SET("Subtitle Format/SRT/Default Style Catalog")->SetString("watch-a");
		quiet();
		Require(secondary.IsFollowingCurrentScript() && secondary.Document() == &document && secondary.Snapshot().source_revision == version && !loader.IsLoading(),
				"Retired style callbacks or preference changes replaced the current script");
		primary();
		Require(errors.empty() && Clock::now() < deadline, "Style watch reported an error or exceeded its immutable deadline");
		std::ofstream receipt("style-watch-summary.tsv");
		receipt << "primary_revision\tcurrent_source_revision\told_catalog_retired\thidden_deferred\tmodal_deferred\n" << revision << '\t' << version << "\t1\t1\t1\n";
		receipt.flush();
		Require(static_cast<bool>(receipt), "Could not retain the style watch summary");
		Pass("SecondaryStyleCatalogDefersHiddenBusyAndRetiresOnReplacement");
	}

	void SecondarySessionSources() {
		auto const deadline = scene_deadline;
		std::vector<GuiControl *> pending{window.get()};
		while (!pending.empty()) {
			auto *control = pending.back();
			pending.pop_back();
			if (auto *view = dynamic_cast<aegisub::gacui::WorkspaceLayout *>(control)) {
				Require(!layout, "Source roster found duplicate compiled workspace layouts");
				layout = view;
			}
			for (vl::vint index = 0; index < control->GetChildrenCount(); ++index)
				pending.push_back(control->GetChild(index));
		}
		Require(layout, "Source roster has no compiled workspace layout");
		using Kind = aegisub::gacui::SecondarySourceKind;
		auto& commands = workspace->MediaCommands();
		auto& secondary = workspace->SecondarySubtitles();
		auto pump = [&] {
			Require(Clock::now() < deadline, "Source roster exceeded its immutable 60-second deadline");
			queue.Flush();
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window, aegisub::gacui::smoke::RequireIsolatedKeyDesktop, deadline);
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		};
		auto wait = [&](auto&& ready) { while (!ready()) pump(); };
		auto execute = [&](char const *name) {
			commands.RefreshState();
			Require(commands.QueryCommand(name).enabled && commands.Execute(name), "Source roster command was not enabled and consumed");
		};
		dialogs->open_path = "workspace.ass";
		Click(EditorAction::Open);
		wait([&] { return !loader.IsLoading(); });
		Require(document.RowCount() == 2 && FromGac(workspace->Editor().GetTextEditor()->GetText()) == InitialText,
				"Source roster baseline did not load through the actual editor owner");
		SetLiveText("Primary history witness Ω");
		pump();
		wait([&] { return workspace->IsAssociatedMediaComplete() && commands.QueryCommand("video/secondary_subtitles/current").enabled; });
		agi::MRUManager recent("source-roster-mru.json", "{}");
		recent.Add("Subtitle", "workspace.ass");
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore_mru = agi::make_scope_exit([&] { config::mru = previous_mru; });
		auto const revision = document.Revision(), committed = document.CommittedRevision();
		auto const selected = document.SelectedRows();
		auto const primary_text = document.ActiveText();
		auto const history_undo = document.CanUndo(), history_redo = document.CanRedo(), modified = document.IsModified();
		auto const mru = *recent.Get("Subtitle");
		std::ofstream primary_receipts("source-roster-primary-invariants.tsv");
		primary_receipts << "sequence\tpath_ok\trevision_ok\tcommitted_ok\trows_ok\ttext_ok\tselection_ok\tundo_ok\tredo_ok\tmodified_ok\tdraft_clear\tbody_ok\tmru_ok\n";
		std::size_t primary_sequence = 0;
		auto retain_primary = [&] {
			primary_receipts << primary_sequence++ << '\t' << (document.Path() == "workspace.ass") << '\t' << (document.Revision() == revision) << '\t'
							 << (document.CommittedRevision() == committed) << '\t' << (document.RowCount() == 2) << '\t' << (document.ActiveText() == primary_text) << '\t'
							 << (document.SelectedRows() == selected) << '\t' << (document.CanUndo() == history_undo) << '\t' << (document.CanRedo() == history_redo) << '\t'
							 << (document.IsModified() == modified) << '\t' << !workspace->Editor().HasDraft() << '\t'
							 << (FromGac(workspace->Editor().GetTextEditor()->GetText()) == primary_text) << '\t' << (*recent.Get("Subtitle") == mru) << '\n'
							 << std::flush;
			Require(static_cast<bool>(primary_receipts), "Could not retain the exact primary invariant receipts");
			Require(document.Path() == "workspace.ass" && document.Revision() == revision && document.CommittedRevision() == committed &&
						document.RowCount() == 2 && document.ActiveText() == primary_text && document.SelectedRows() == selected &&
						document.CanUndo() == history_undo && document.CanRedo() == history_redo && document.IsModified() == modified &&
						!workspace->Editor().HasDraft() && FromGac(workspace->Editor().GetTextEditor()->GetText()) == primary_text && *recent.Get("Subtitle") == mru,
					"Source roster changed primary ownership, history, fields, selection or MRU");
		};
		retain_primary();
		execute("video/secondary_subtitles/current");
		Require(workspace->SecondarySources().size() == 1 && workspace->SecondarySources().front().kind == Kind::CurrentScript &&
					workspace->SelectedSecondarySource() == workspace->SecondarySources().front().id && secondary.Document() == &document,
				"Successful Current Script selection was not recorded in the session source roster");
		auto const current_id = workspace->SelectedSecondarySource();
		std::ifstream source_file("workspace.ass", std::ios::binary);
		std::ostringstream source_stream;
		source_stream << source_file.rdbuf();
		Require(source_file && !source_file.bad(), "Could not read independent source roster fixture");
		auto const source_bytes = source_stream.str();
		auto write = [&](char const *path, char const *text) {
			auto bytes = source_bytes;
			auto const offset = bytes.find(InitialText);
			Require(offset != std::string::npos, "Source roster fixture lost its literal sentinel");
			bytes.replace(offset, std::string_view(InitialText).size(), text);
			std::ofstream output(path, std::ios::binary | std::ios::trunc);
			output << bytes;
			Require(static_cast<bool>(output), "Could not write source roster fixture");
		};
		write("roster-a.ass", "Roster A first Ω");
		write("roster-b.ass", "Roster B Ω");
		auto open = [&](char const *path, char const *text) {
			dialogs->open_path = path;
			execute("video/secondary_subtitles/open");
			wait([&] { return !loader.IsLoading() && secondary.Document() && secondary.Document()->ActiveText() == text; });
			retain_primary();
		};
		open("roster-a.ass", "Roster A first Ω");
		auto const a_id = workspace->SelectedSecondarySource();
		open("roster-b.ass", "Roster B Ω");
		auto const b_id = workspace->SelectedSecondarySource();
		Require(a_id != current_id && b_id != a_id && b_id != current_id && workspace->SecondarySources().size() == 3,
				"Distinct successful sources did not retain stable, distinct descriptor identities");
		write("roster-a.ass", "Roster A reread Ω");
		auto const requests = dialogs->open_requests;
		auto *video_menu = commands.GetMenuButton(false);
		Ui07Click(*window, video_menu, deadline);
		Require(video_menu->GetSubMenuOpening(), "Source roster video menu did not open through owned native IO");
		auto *video_popup = video_menu->GetToolstripSubMenu();
		GuiToolstripButton *secondary_menu = nullptr;
		for (auto *control : video_popup->GetToolstripItems()) {
			auto *button = dynamic_cast<GuiToolstripButton *>(control);
			if (button && button->GetToolstripSubMenu() && button->GetToolstripSubMenu()->GetToolstripItems().Contains(commands.GetMenuItem("video/secondary_subtitles/current")))
				secondary_menu = button;
		}
		Require(secondary_menu, "Source roster lost its actual XML parent menu");
		aegisub::gacui::smoke::LeaveOwnedPopupParent(*window, *video_popup, deadline);
		Ui07Click(*video_popup, secondary_menu, deadline, true, true);
		Require(secondary_menu->GetSubMenuOpening(), "Source roster secondary menu did not open through owned native IO");
		auto *sources_menu = layout->GetMenuView().secondary_sources_menu;
		Require(sources_menu && sources_menu->GetEnabled(), "Loaded session source submenu is absent or disabled");
		auto *secondary_popup = secondary_menu->GetToolstripSubMenu();
		aegisub::gacui::smoke::LeaveOwnedPopupParent(*video_popup, *secondary_popup, deadline);
		Ui07Click(*secondary_popup, sources_menu, deadline, true, true);
		Require(sources_menu->GetSubMenuOpening(), "Session source submenu did not open through owned native IO");
		auto *popup = sources_menu->GetToolstripSubMenu();
		popup->ForceCalculateSizeImmediately();
		std::vector<GuiToolstripButton *> items;
		std::function<void(GuiControl *)> collect = [&](GuiControl *control) {
			if (!control->GetVisible()) return;
			if (auto *button = dynamic_cast<GuiToolstripButton *>(control)) items.push_back(button);
			for (vl::vint index = 0; index < control->GetChildrenCount(); ++index) collect(control->GetChild(index));
		};
		collect(popup);
		Require(items.size() == 3 && std::ranges::count_if(items, [](auto *item) { return item->GetSelected(); }) == 1,
				"Session source XML menu did not project exactly three descriptions and one active check");
		auto found = std::ranges::find_if(items, [](auto *item) { return FromGac(item->GetText()).find("roster-a.ass") != std::string::npos; });
		Require(found != items.end() && !(*found)->GetSelected(), "Session source menu did not expose inactive A");
		auto const active = std::ranges::find_if(items, [](auto *item) { return FromGac(item->GetText()).find("roster-b.ass") != std::string::npos; });
		Require(active != items.end() && (*active)->GetSelected(), "Session source menu did not check the independently selected B source");
		GuiGraphicsComposition *active_mark = nullptr;
		int visible_marks = 0;
		std::function<void(GuiGraphicsComposition *)> find_mark = [&](GuiGraphicsComposition *composition) {
			if (auto *label = dynamic_cast<elements::GuiSolidLabelElement *>(composition->GetOwnedElement().Obj());
				label && label->GetText() == L"✓" && composition->GetVisible() && composition->GetEventuallyVisible()) {
				active_mark = composition;
				++visible_marks;
			}
			for (vl::vint index = 0; index < composition->Children().Count(); ++index)
				find_mark(composition->Children().Get(index));
		};
		find_mark((*active)->GetBoundsComposition());
		std::ofstream mark_receipt("source-roster-visible-mark.tsv");
		mark_receipt << "selected\tvisible_glyphs\n"
					 << (*active)->GetSelected() << '\t' << visible_marks << '\n'
					 << std::flush;
		Require(static_cast<bool>(mark_receipt), "Cannot retain the actual source-menu selection glyph inventory");
		Require(active_mark && visible_marks == 1, "Active session source has no visible native selection glyph");
		aegisub::gacui::smoke::CaptureWindow(*popup, "source-roster-menu.bmp");
		auto const mark_bounds = active_mark->GetGlobalBounds();
		auto const mark_first = popup->GetNativeWindow()->Convert(Point(mark_bounds.x1, mark_bounds.y1));
		auto const mark_last = popup->GetNativeWindow()->Convert(Point(mark_bounds.x2, mark_bounds.y2));
		std::ifstream image("source-roster-menu.bmp", std::ios::binary);
		BITMAPFILEHEADER image_header{};
		BITMAPINFOHEADER image_info{};
		image.read(reinterpret_cast<char *>(&image_header), sizeof(image_header));
		image.read(reinterpret_cast<char *>(&image_info), sizeof(image_info));
		auto const native_size = popup->GetNativeWindow()->GetClientSize();
		Require(image && image_header.bfType == 0x4d42 && image_info.biBitCount == 32 && image_info.biCompression == BI_RGB &&
					image_info.biWidth == native_size.x.value && image_info.biHeight == -native_size.y.value,
				"Source selection glyph capture is not the actual top-down native client image");
		Require(mark_first.x.value >= 0 && mark_first.y.value >= 0 && mark_last.x.value <= image_info.biWidth &&
					mark_last.y.value <= -image_info.biHeight && mark_last.x.value > mark_first.x.value && mark_last.y.value > mark_first.y.value,
				"Source selection glyph is not completely inside its captured native client");
		std::vector<unsigned char> mark_pixels(static_cast<std::size_t>(image_info.biWidth) * -image_info.biHeight * 4);
		image.seekg(image_header.bfOffBits);
		image.read(reinterpret_cast<char *>(mark_pixels.data()), static_cast<std::streamsize>(mark_pixels.size()));
		std::size_t light_pixels = 0;
		for (auto y = mark_first.y.value; y < mark_last.y.value; ++y) {
			for (auto x = mark_first.x.value; x < mark_last.x.value; ++x) {
				auto const offset = (static_cast<std::size_t>(y) * image_info.biWidth + x) * 4;
				if (mark_pixels[offset] > 200 && mark_pixels[offset + 1] > 200 && mark_pixels[offset + 2] > 200)
					++light_pixels;
			}
		}
		mark_receipt << "drawn_light_pixels\n"
					 << light_pixels << '\n'
					 << std::flush;
		Require(image && mark_receipt && light_pixels > 0, "The selected source glyph did not draw pixels in its actual icon slot");
		auto const popup_handle = windows::GetWindowsForm(popup->GetNativeWindow())->GetWindowHandle();
		aegisub::gacui::smoke::LeaveOwnedPopupParent(*secondary_popup, *popup, deadline);
		Ui07Click(*popup, *found, deadline);
		Ui07DrainClose(popup_handle, deadline);
		wait([&] { return !loader.IsLoading() && secondary.Document() && secondary.Document()->ActiveText() == "Roster A reread Ω"; });
		Require(workspace->SelectedSecondarySource() == a_id && workspace->SecondarySources().size() == 3 && dialogs->open_requests == requests,
				"Native quick switch cached old decoded content, duplicated a descriptor or opened a file picker");
		retain_primary();
		Pass("SecondarySessionSourcesRememberDescriptorsAndReloadWithoutPicker");

		workspace->SelectSecondarySource(b_id);
		Require(loader.IsLoading(), "Quick switch did not retain its real asynchronous text-input owner");
		Click(EditorAction::CancelLoad);
		loader.CancelAndWait();
		wait([&] { return !loader.IsLoading(); });
		Require(workspace->SelectedSecondarySource() == a_id && workspace->SecondarySources().size() == 3 && secondary.Document()->ActiveText() == "Roster A reread Ω" && errors.empty(),
				"Cancelled quick switch published a partial source or changed the roster");
		workspace->SelectSecondarySource(b_id);
		Require(loader.IsLoading(), "Hidden-intent witness was not asynchronous");
		execute("video/secondary_subtitles/toggle");
		wait([&] { return !loader.IsLoading() && workspace->SelectedSecondarySource() == b_id; });
		Require(!OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool() && !layout->GetSecondaryMount()->GetVisible() && secondary.Document()->ActiveText() == "Roster B Ω",
				"Successful quick switch overwrote the user's newer hidden intent");
		std::filesystem::rename("roster-a.ass", "roster-a.offline");
		auto restore_source = agi::make_scope_exit([] { std::filesystem::rename("roster-a.offline", "roster-a.ass"); });
		workspace->SelectSecondarySource(a_id);
		wait([&] { return !loader.IsLoading(); });
		Require(errors.size() == 1 && errors.front().find("roster-a.ass") != std::string::npos && workspace->SelectedSecondarySource() == b_id &&
					workspace->SecondarySources().size() == 3 && secondary.Document()->ActiveText() == "Roster B Ω" && !OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool(),
				"Failed quick switch did not report its source and preserve the last successful source/visibility");
		retain_primary();
		Pass("SecondarySessionSourcesRetainSuccessOnCancelFailureAndNewHiddenIntent");

		workspace->Video().Open("subtitle-intake/currentmulti-ass-utf8.mkv");
		wait([&] { auto const& state = workspace->Video().Snapshot(); return state.loaded && !state.opening && workspace->IsAssociatedMediaComplete(); });
		auto const generation = workspace->Video().Snapshot().source_generation;
		auto choose = [&](std::optional<int> index) {
			execute("video/secondary_subtitles/open/from_video");
			wait([&] { auto *choice = workspace->GetSecondaryChoiceDialog(); return choice && choice->IsOpen(); });
			auto *choice = workspace->GetSecondaryChoiceDialog();
			Require(!window->GetEnabled() && choice->GetChoices()->GetItems().Count() == 2, "Embedded source track choice lost its owned two-track contract");
			auto *host = choice->GetWindow();
			auto const handle = windows::GetWindowsForm(host->GetNativeWindow())->GetWindowHandle();
			if (index) choice->GetChoices()->SetSelected(*index, true);
			Ui07Click(*host, index ? choice->GetAcceptButton() : choice->GetCancelButton(), deadline);
			Ui07DrainClose(handle, deadline);
			wait([&] { return !workspace->GetSecondaryChoiceDialog() && !commands.QueryCommand("video/secondary_subtitles/cancel").enabled; });
		};
		choose({});
		Require(workspace->SecondarySources().size() == 3 && workspace->SelectedSecondarySource() == b_id && secondary.Document()->ActiveText() == "Roster B Ω",
				"Cancelled embedded choice changed the successful source or descriptors");
		choose(0);
		auto const embedded_id = workspace->SelectedSecondarySource();
		auto const embedded = workspace->SecondarySources().back();
		Require(workspace->SecondarySources().size() == 4 && embedded.kind == Kind::Embedded && embedded.id == embedded_id &&
					embedded.selection.track_number == 2 && embedded.video_generation == generation && secondary.Document() && secondary.Document()->RowCount() == 4,
				"Accepted embedded source did not retain video and track identity");
		choose(1);
		Require(workspace->SecondarySources().size() == 5 && workspace->SecondarySources().back().selection.track_number == 3,
				"Two embedded tracks in the same video collapsed into one descriptor");
		workspace->SelectSecondarySource(embedded_id);
		wait([&] {
			Require(!workspace->GetSecondaryChoiceDialog(), "Quick track switch incorrectly reopened its selection dialog");
			return workspace->SelectedSecondarySource() == embedded_id && !commands.QueryCommand("video/secondary_subtitles/cancel").enabled;
		});
		Require(workspace->SecondarySources().size() == 5 && secondary.Document()->RowCount() == 4, "Quick embedded switch duplicated or partially published its source");
		workspace->SelectSecondarySource(current_id);
		workspace->Video().Open("workspace.y4m");
		wait([&] { auto const& state = workspace->Video().Snapshot(); return state.loaded && !state.opening && state.path == "workspace.y4m"; });
		pump();
		Require(workspace->SecondarySources().size() == 3 && std::ranges::none_of(workspace->SecondarySources(), [](auto const& source) { return source.kind == Kind::Embedded; }) &&
					workspace->SelectedSecondarySource() == current_id && secondary.Document() == &document,
				"Video retirement retained obsolete embedded descriptors or changed a valid current-script source");
		auto const source_revision = secondary.Snapshot().source_revision;
		workspace->SelectSecondarySource(embedded_id);
		pump();
		Require(secondary.Snapshot().source_revision == source_revision && secondary.Document() == &document && workspace->SelectedSecondarySource() == current_id,
				"A retired source-menu identity initiated another load or selected a different entry");
		retain_primary();
		Require(errors.size() == 1 && dialogs->open_requests == requests && Clock::now() < deadline, "Source roster lost its error/picker inventory or deadline");
		std::ofstream receipt("source-roster-summary.tsv");
		receipt << "sources_retained\tactive_current\tprimary_revision\tprimary_undo\tprimary_redo\terrors_expected\tfile_pickers\n"
				<< workspace->SecondarySources().size() << '\t' << (workspace->SelectedSecondarySource() == current_id) << '\t' << revision << '\t' << history_undo << '\t' << history_redo << "\t1\t" << requests << '\n';
		receipt.flush();
		Require(static_cast<bool>(receipt), "Could not retain source roster identity receipt");
		Pass("SecondarySessionSourcesRetireEmbeddedWithAcceptedVideoIdentity");

		auto const retained_count = workspace->SecondarySources().size();
		std::string last_path;
		for (int index = 0; index < 64; ++index) {
			last_path = "roster-" + std::string(64, 'W') + "-" + std::to_string(index) + ".ass";
			write(last_path.c_str(), "Long roster source Ω");
			open(last_path.c_str(), "Long roster source Ω");
		}
		auto const last_id = workspace->SelectedSecondarySource();
		auto const picker_count = dialogs->open_requests;
		workspace->SelectSecondarySource(current_id);
		pump();
		Require(workspace->SelectedSecondarySource() == current_id && secondary.Document() == &document,
				"Long roster setup did not retire the external watcher before its reread witness");
		write(last_path.c_str(), "Long roster reread Ω");
		Ui07Click(*window, video_menu, deadline);
		Require(video_menu->GetSubMenuOpening(), "Long roster Video menu did not open");
		aegisub::gacui::smoke::LeaveOwnedPopupParent(*window, *video_popup, deadline);
		Ui07Click(*video_popup, secondary_menu, deadline, true, true);
		Require(secondary_menu->GetSubMenuOpening(), "Long roster secondary menu did not open");
		aegisub::gacui::smoke::LeaveOwnedPopupParent(*video_popup, *secondary_popup, deadline);
		Ui07Click(*secondary_popup, sources_menu, deadline, true, true);
		Require(sources_menu->GetSubMenuOpening(), "Long roster source menu did not open");
		popup->ForceCalculateSizeImmediately();
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*popup, aegisub::gacui::smoke::RequireIsolatedKeyDesktop, deadline);
		items.clear();
		collect(popup);
		Require(items.size() == retained_count + 64 && std::ranges::count_if(items, [](auto *item) { return item->GetSelected(); }) == 1,
				"Long roster lost successful descriptors or its unique active source");
		auto last_item = std::ranges::find_if(items, [&](auto *item) { return FromGac(item->GetText()).find(last_path) != std::string::npos; });
		Require(last_item != items.end() && !(*last_item)->GetSelected(), "Long roster lost the inactive final source");
		auto const long_handle = windows::GetWindowsForm(popup->GetNativeWindow())->GetWindowHandle();
		RECT popup_bounds{};
		MONITORINFO monitor{};
		monitor.cbSize = sizeof(monitor);
		Require(GetWindowRect(long_handle, &popup_bounds) && GetMonitorInfoW(MonitorFromWindow(long_handle, MONITOR_DEFAULTTONEAREST), &monitor),
				"Cannot obtain the actual owned source popup and monitor bounds");
		std::ofstream viewport_receipt("source-roster-viewport.tsv");
		viewport_receipt << "items\tleft\ttop\tright\tbottom\twork_left\twork_top\twork_right\twork_bottom\tdpi\n"
						 << items.size() << '\t' << popup_bounds.left << '\t' << popup_bounds.top << '\t' << popup_bounds.right << '\t' << popup_bounds.bottom << '\t'
						 << monitor.rcWork.left << '\t' << monitor.rcWork.top << '\t' << monitor.rcWork.right << '\t' << monitor.rcWork.bottom << '\t' << GetDpiForWindow(long_handle) << '\n'
						 << std::flush;
		Require(viewport_receipt && popup_bounds.left >= monitor.rcWork.left && popup_bounds.top >= monitor.rcWork.top &&
					popup_bounds.right <= monitor.rcWork.right && popup_bounds.bottom <= monitor.rcWork.bottom,
				"Session source popup exceeds its native monitor work area");
		GuiScrollContainer *source_scroll = nullptr;
		std::vector<GuiControl *> scroll_controls{popup};
		while (!scroll_controls.empty()) {
			auto *control = scroll_controls.back();
			scroll_controls.pop_back();
			if (auto *scroll = dynamic_cast<GuiScrollContainer *>(control)) {
				Require(!source_scroll, "Source popup has ambiguous scroll ownership");
				source_scroll = scroll;
			}
			for (vl::vint index = 0; index < control->GetChildrenCount(); ++index)
				scroll_controls.push_back(control->GetChild(index));
		}
		Require(source_scroll, "Long source roster has no native scroll viewport");
		aegisub::gacui::smoke::LeaveOwnedPopupParent(*secondary_popup, *popup, deadline);
		Ui07Click(*popup, source_scroll, deadline, true, true);
		aegisub::gacui::smoke::OwnedKeyIo menu_io(*popup);
		auto const wheel_bounds = source_scroll->GetBoundsComposition()->GetGlobalBounds();
		menu_io.Run(vl::WString(L"!MouseMove:") + vl::itow((wheel_bounds.x1 + wheel_bounds.x2) / 2) + L"," + vl::itow((wheel_bounds.y1 + wheel_bounds.y2) / 2));
		menu_io.Run(L"!MouseWheelDown:256");
		popup->ForceCalculateSizeImmediately();
		Require(source_scroll->GetViewPosition().y > 0, "Native wheel did not move the source roster's owning viewport");
		aegisub::gacui::smoke::CaptureWindow(*popup, "source-roster-long-scrolled.bmp");
		Ui07Click(*popup, *last_item, deadline);
		Ui07DrainClose(long_handle, deadline);
		wait([&] { return !loader.IsLoading() && secondary.Document() && secondary.Document()->ActiveText() == "Long roster reread Ω"; });
		Require(workspace->SelectedSecondarySource() == last_id && workspace->SecondarySources().size() == retained_count + 64 &&
					dialogs->open_requests == picker_count && errors.size() == 1 && Clock::now() < deadline,
				"Native long-roster selection cached content, opened another picker or changed identity/error inventory");
		retain_primary();
		Pass("SecondarySessionSourcesBoundLongRosterAndKeepLastEntryReachable");
	}

	void SecondarySourceWorkflowPreservesPrimary() {
		auto const deadline = Clock::now() + std::chrono::seconds(40);
		auto const old_visible = OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool();
		auto& secondary = workspace->SecondarySubtitles();
		auto& commands = workspace->MediaCommands();
		auto restore = agi::make_scope_exit([&] {
			secondary.Publish(nullptr);
			OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(old_visible);
		});
		agi::MRUManager recent("secondary-workflow-mru.json", "{}");
		recent.Add("Subtitle", "workspace.ass");
		auto *previous_mru = std::exchange(config::mru, &recent);
		auto restore_mru = agi::make_scope_exit([&] { config::mru = previous_mru; });
		auto const original_text = document.ActiveText();
		auto const video_generation = workspace->Video().Snapshot().source_generation;
		auto const video_open = workspace->Video().Snapshot().open_revision;
		auto const video_path = workspace->Video().Snapshot().path;
		auto const video_frame = workspace->Video().Snapshot().displayed_frame;
		std::ofstream trace("secondary-workflow.tsv");
		trace << "phase	source_revision	drawn_source_revision	video_generation	drawn_generation	video_open	drawn_open	frame	upload	drawn	primary_revision	primary_committed	primary_undo	primary_redo	primary_modified\n";
		auto pump = [&] {
			Require(Clock::now() < deadline, "Secondary source workflow exceeded its non-resettable total deadline");
			queue.Flush();
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window, aegisub::gacui::smoke::RequireIsolatedKeyDesktop, deadline);
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
		};
		auto execute = [&](char const *command) {
			commands.RefreshState();
			auto *item = commands.GetMenuItem(command);
			Require(item && item->GetEnabled() && commands.QueryCommand(command).enabled, "Secondary source command is missing from the actual enabled XML menu");
			Require(commands.Execute(command), "The actual Workspace media-command route did not consume its secondary source command");
		};
		auto drawn = [&](char const *phase) {
			for (;;) {
				pump();
				auto const state = secondary.Snapshot();
				auto const surface = secondary.DebugSurfaceSnapshot();
				auto const primary = workspace->Video().DebugSurfaceSnapshot();
				if (secondary.IsCurrentFrameDrawn() && workspace->Video().IsCurrentFrameDrawn() && !state.video.opening &&
					!state.video.subtitles_pending && !state.video.frame_pending && surface.visible &&
					state.drawn_source_revision == state.source_revision && state.drawn_video_source_generation == video_generation &&
					state.drawn_video_open_revision == video_open && surface.drawn_frame_number == video_frame &&
					surface.drawn_revision == surface.upload_revision && primary.drawn_frame_number == video_frame &&
					primary.drawn_revision == primary.upload_revision) {
					Require(!surface.failed && !primary.failed && errors.empty(), "Secondary workflow lost a real renderer or reported an error");
					auto const area = secondary.GetDisplayComposition()->GetCachedClientArea();
					Require(area.Width() > 0 && area.Height() > 0 && surface.logical_width == area.Width() && surface.logical_height == area.Height(), "Secondary workflow source did not reach its actual allocated surface");
					auto image = secondary.CaptureFrameRgba();
					Require(image.width == 320 && image.height == 180 && image.rgba.size() == 320 * 180 * 4 && LitPixels(image.rgba) > 100, "Secondary workflow source did not render actual subtitle glyphs over its real video frame");
					std::ofstream raw(std::string("secondary-workflow-") + phase + ".rgba", std::ios::binary);
					raw.write(reinterpret_cast<char const *>(image.rgba.data()), static_cast<std::streamsize>(image.rgba.size()));
					aegisub::gacui::smoke::CaptureWindow(*window, std::string("secondary-workflow-") + phase + ".bmp");
					trace << phase << '	' << state.source_revision << '	' << state.drawn_source_revision << '	' << state.video_source_generation << '	' << state.drawn_video_source_generation << '	' << state.video_open_revision << '	' << state.drawn_video_open_revision << '	' << surface.drawn_frame_number << '	' << surface.upload_revision << '	' << surface.drawn_revision << '\t' << document.Revision() << '\t' << document.CommittedRevision() << '\t' << document.CanUndo() << '\t' << document.CanRedo() << '\t' << document.IsModified() << '\n'
						  << std::flush;
					Require(raw && trace, "Could not retain reproducible secondary source workflow artifacts");
					return image.rgba;
				}
			}
		};
		execute("video/secondary_subtitles/current");
		Require(secondary.IsFollowingCurrentScript() && secondary.Document() == &document && commands.GetMenuItem("video/secondary_subtitles/current")->GetSelected(), "Current-script command did not bind the live primary document and XML selection state");
		auto const before_edit = secondary.Snapshot().source_revision;
		auto follow_pixels = drawn("current-script");
		Require(document.ApplyText(R"({\an7\pos(30,35)\fs40}FOLLOW)"), "Current-script workflow could not create its primary history witness");
		Require(secondary.Snapshot().source_revision > before_edit, "Current-script source did not observe a real primary content change");
		auto edited_pixels = drawn("current-script-edited");
		Require(edited_pixels != follow_pixels, "Current-script follow acknowledged a revision without drawing the edited subtitle glyphs");
		Pass("WorkspaceSecondaryCurrentScriptCommandFollowsActualPrimaryEdits");
		auto const primary_path = document.Path();
		auto const primary_revision = document.Revision();
		auto const primary_committed = document.CommittedRevision();
		auto const primary_text = document.ActiveText();
		auto const primary_selected = document.SelectedRows();
		auto const primary_undo = document.CanUndo(), primary_redo = document.CanRedo(), primary_modified = document.IsModified();
		auto const primary_recent = *recent.Get("Subtitle");
		auto require_primary = [&] {
			Require(document.Path() == primary_path && document.Revision() == primary_revision && document.CommittedRevision() == primary_committed &&
						document.ActiveText() == primary_text && document.SelectedRows() == primary_selected && document.CanUndo() == primary_undo &&
						document.CanRedo() == primary_redo && document.IsModified() == primary_modified && *recent.Get("Subtitle") == primary_recent &&
						workspace->Video().Snapshot().path == video_path && workspace->Video().Snapshot().source_generation == video_generation &&
						workspace->Video().Snapshot().open_revision == video_open && workspace->Video().Snapshot().displayed_frame == video_frame,
					"Secondary source switch or reload changed primary ownership, history, selection, MRU or video identity");
		};
		std::ifstream original("workspace.ass", std::ios::binary);
		std::ostringstream source_bytes;
		source_bytes << original.rdbuf();
		Require(original && !original.bad(), "Could not read the independent secondary workflow fixture source");
		auto const source = source_bytes.str();
		std::filesystem::create_directories("secondary-workflow-source");
		agi::fs::path const external = "secondary-workflow-source/subtitles.ass";
		auto write_source = [&](std::string const& text) {
			auto bytes = source;
			auto const offset = bytes.find(InitialText);
			Require(offset != std::string::npos, "Secondary workflow fixture lost its literal event sentinel");
			bytes.replace(offset, std::string_view(InitialText).size(), text);
			std::ofstream output(external, std::ios::binary | std::ios::trunc);
			output << bytes;
			Require(static_cast<bool>(output), "Could not rewrite the owned secondary workflow source");
		};
		std::string const first_external = R"({\an7\pos(10,20)\fs28}EXTERNAL ONE)";
		write_source(first_external);
		dialogs->open_path = external;
		auto const open_requests = dialogs->open_requests;
		auto const before_external_open = secondary.Snapshot().source_revision;
		execute("video/secondary_subtitles/open");
		while (loader.IsLoading())
			pump();
		Require(dialogs->open_requests == open_requests + 1 && secondary.Document() && secondary.Document() != &document &&
					!secondary.IsFollowingCurrentScript() && secondary.SourcePath() == std::filesystem::absolute(external).lexically_normal() &&
					secondary.Document()->ActiveText() == first_external && !commands.GetMenuItem("video/secondary_subtitles/current")->GetSelected(),
				"External secondary command did not replace the borrowed current script with its actual independently loaded document");
		drawn("external-open");
		while (secondary.Snapshot().source_revision < before_external_open + 2 || loader.IsLoading())
			pump();
		auto const external_pixels = drawn("external-reconciled");
		Require(external_pixels != edited_pixels, "External source publication retained the preceding current-script image");
		require_primary();
		auto const unrelated_revision = secondary.Snapshot().source_revision;
		auto const *unrelated_owner = secondary.Document();
		std::ofstream("secondary-workflow-source/unrelated.txt") << "Unrelated directory activity must not reload the subtitle source\n";
		auto const unrelated_until = Clock::now() + std::chrono::milliseconds(400);
		while (Clock::now() < unrelated_until)
			pump();
		Require(secondary.Snapshot().source_revision == unrelated_revision && secondary.Document() == unrelated_owner && !loader.IsLoading(), "An unrelated same-directory write replaced the actual secondary source");
		require_primary();
		Pass("WorkspaceSecondaryUnrelatedDirectoryWriteKeepsPublishedSource");
		auto const external_revision = secondary.Snapshot().source_revision;
		std::string const updated = R"({\an7\pos(10,20)\fs28}AUTO RELOADED TWO)";
		write_source(updated);
		while (!secondary.Document() || secondary.Document()->ActiveText() != updated || secondary.Snapshot().source_revision <= external_revision || loader.IsLoading())
			pump();
		auto const reloaded_pixels = drawn("external-auto-reloaded");
		Require(reloaded_pixels != external_pixels && secondary.SourcePath() == std::filesystem::absolute(external).lexically_normal(), "Real directory-change reload retained old glyphs or switched its source");
		require_primary();
		Pass("WorkspaceSecondaryExternalFileChangeReloadsWithoutPrimaryHistoryOrMruMutation");
		NativeToolbarClick(workspace->Editor().GetMainToolbarButtons().at(15).second);
		queue.Flush();
		auto *properties = workspace->Editor().GetSubtitlePropertiesDialog();
		Require(properties && properties->IsOpen() && !window->GetEnabled() && workspace->Editor().CommandsBlocked(), "Secondary reload deferral did not acquire its actual primary-owner modal");
		auto const modal_revision = secondary.Snapshot().source_revision;
		std::string const modal_update = R"({\an7\pos(10,20)\fs28}AFTER MODAL FOUR)";
		write_source(modal_update);
		auto const modal_until = Clock::now() + std::chrono::milliseconds(400);
		while (Clock::now() < modal_until)
			pump();
		Require(secondary.Snapshot().source_revision == modal_revision && secondary.Document()->ActiveText() == updated && !loader.IsLoading() &&
					workspace->Editor().CommandsBlocked() && !window->GetEnabled(),
				"Real secondary reload bypassed the live modal-owner readiness boundary");
		require_primary();
		properties->GetWindow()->ForceCalculateSizeImmediately();
		auto const cancel_bounds = properties->GetCancelButton()->GetBoundsComposition()->GetGlobalBounds();
		Require(cancel_bounds.Width() > 0 && cancel_bounds.Height() > 0 && properties->GetCancelButton()->GetEnabled(), "Secondary workflow could not address its actual modal cancel target");
		auto modal_handle = windows::GetWindowsForm(properties->GetWindow()->GetNativeWindow())->GetWindowHandle();
		aegisub::gacui::smoke::OwnedKeyIo modal_io(*properties->GetWindow());
		modal_io.Run(vl::WString(L"!LeftClick:") + vl::itow((cancel_bounds.x1 + cancel_bounds.x2) / 2) + L"," + vl::itow((cancel_bounds.y1 + cancel_bounds.y2) / 2));
		MSG modal_message{};
		for (int count = 0; count < 32 && Clock::now() < deadline && PeekMessageW(&modal_message, modal_handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&modal_message);
		Require(!PeekMessageW(&modal_message, modal_handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Secondary workflow modal close exceeded its finite dispatch bound");
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window, aegisub::gacui::smoke::RequireIsolatedKeyDesktop, deadline);
		queue.Flush();
		Require(!properties->IsOpen() && window->GetEnabled() && !workspace->Editor().CommandsBlocked(), "Secondary workflow native Cancel did not release its actual modal owner");
		while (workspace->Editor().CommandsBlocked() || !secondary.Document() || secondary.Document()->ActiveText() != modal_update || loader.IsLoading())
			pump();
		auto const modal_pixels = drawn("external-modal-released");
		Require(modal_pixels != reloaded_pixels, "Modal-owner release did not present the pending real secondary source change");
		require_primary();
		Pass("WorkspaceSecondaryExternalChangeWaitsForActualModalOwnerAndPreservesPrimary");
		NativeToolbarClick(layout->GetVideoPanelView().secondary_subtitles);
		Require(!OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool() && !layout->GetSecondaryMount()->GetVisible() && commands.QueryCommand("video/secondary_subtitles/toggle").exists && !commands.QueryCommand("video/secondary_subtitles/toggle").checked, "Secondary workflow native toggle did not share the dispatcher state or suspend the hidden source");
		auto const hidden_revision = secondary.Snapshot().source_revision;
		std::string const hidden_update = R"({\an7\pos(10,20)\fs28}VISIBLE AGAIN THREE)";
		write_source(hidden_update);
		auto const hidden_until = Clock::now() + std::chrono::milliseconds(400);
		while (Clock::now() < hidden_until)
			pump();
		Require(secondary.Snapshot().source_revision == hidden_revision && secondary.Document()->ActiveText() == modal_update && !loader.IsLoading(), "Hidden-source readiness gate unexpectedly reloaded its document");
		require_primary();
		NativeToolbarClick(layout->GetVideoPanelView().secondary_subtitles);
		while (!secondary.Document() || secondary.Document()->ActiveText() != hidden_update || loader.IsLoading())
			pump();
		auto const resumed_pixels = drawn("external-visible-again");
		Require(resumed_pixels != modal_pixels, "Revealing the secondary strip did not draw the source change made while hidden");
		require_primary();
		Pass("WorkspaceSecondaryHiddenSourceChangeResumesOnActualToolbarReveal");
		auto const busy_reload_revision = secondary.Snapshot().source_revision;
		std::string const busy_reload_update = R"({\an7\pos(10,20)\fs28}HIDDEN WHILE RELOADING FIVE)";
		write_source(busy_reload_update);
		execute("video/secondary_subtitles/reload");
		Require(loader.IsLoading(), "Secondary reload command did not retain its real asynchronous input owner before publication");
		execute("video/secondary_subtitles/toggle");
		Require(!commands.QueryCommand("video/secondary_subtitles/toggle").checked && !layout->GetVideoPanelView().secondary_subtitles->GetSelected(), "Busy visibility command did not update the actual toolbar from the shared owner");
		Require(!layout->GetSecondaryMount()->GetVisible(), "Hiding during a real secondary reload did not hide its actual host");
		while (loader.IsLoading() || !secondary.Document() || secondary.Document()->ActiveText() != busy_reload_update || secondary.Snapshot().source_revision <= busy_reload_revision)
			pump();
		Require(!OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool() && !layout->GetSecondaryMount()->GetVisible(), "Secondary reload completion overrode the user's newer hidden preference");
		require_primary();
		Pass("WorkspaceSecondaryBusyReloadPreservesNewerHiddenPreference");
		NativeToolbarClick(layout->GetVideoPanelView().secondary_subtitles);
		auto const busy_reload_pixels = drawn("external-busy-reload-revealed");
		Require(busy_reload_pixels != resumed_pixels, "Revealing the secondary strip did not draw the source published while hidden during reload");
		require_primary();
		execute("video/secondary_subtitles/current");
		require_primary();
		Require(secondary.IsFollowingCurrentScript() && secondary.Document() == &document, "Secondary current-script command did not release its external source");
		Require(document.Undo() && document.ActiveText() == original_text && !document.IsModified(), "Secondary workflow did not preserve its original real primary undo checkpoint");
		drawn("restored-current-script");
	}

	void AppliedPreferencesVisualLifecycle() {
		auto& editor = workspace->Editor();
		auto& video = workspace->Video();
		Require(video.IsCurrentFrameDrawn(), "Combined fixture setup requires the original actually drawn source");
		auto const fixture_frame = video.CaptureFrameRgba();
		Require(fixture_frame.width == 320 && fixture_frame.height == 180 && fixture_frame.rgba.size() == 320 * 180 * 4,
				"Original fixture capture did not retain its natural source geometry");
		std::string const initial_text = std::string(InitialText) + DictionarySuffix;
		Click(VideoAction::Close);
		Require(!video.Snapshot().loaded, "Combined fixture setup did not release the unrelated video association");
		dialogs->open_path = "combined-input.ass";
		NativeToolbarClick(editor.GetButton(EditorAction::Open));
		queue.Until([&] { return !loader.IsLoading(); });
		Require(document.ActiveText() == initial_text && document.RowCount() == 2,
				"Combined workflow did not load its Unicode dictionary sentinels into the existing workspace");
		dialogs->open_path = std::filesystem::absolute("workspace.y4m");
		Click(VideoAction::Open);
		queue.Until([&] { return video.Snapshot().loaded && video.Snapshot().subtitles_ready && !video.Snapshot().subtitles_pending; });
		auto const initial_accepted = video.DebugAcceptedFrameCount();
		video.Seek(0);
		WaitFrame(initial_accepted, 0);
		auto const panel = layout->GetVideoPanelView();
		auto *const body = editor.GetTextEditor();
		auto *const workspace_identity = workspace.get();
		auto const owner_handle = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		auto const source_generation = video.Snapshot().source_generation;
		auto const backend = video.DebugSurfaceSnapshot().renderer_backend;
		Require(backend == "opengl" && !document.CanUndo() && !document.CanRedo() && !document.IsModified(),
				"Combined Preferences workflow requires the original constructed OpenGL surface and fresh document history");
		auto const old_height = OPT_GET("Subtitle/Edit Box/Display Height")->GetInt();
		auto const old_dictionary = OPT_GET("Path/Dictionary")->GetString();
		auto const old_renderer = OPT_GET("Video/Renderer/Backend")->GetString();
		auto const old_tag_mode = OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt();
		OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(0);
		config::opt->Flush();
		auto const old_detached_x = OPT_GET("Video/Detached/Last/X")->GetInt();
		auto const old_detached_y = OPT_GET("Video/Detached/Last/Y")->GetInt();
		auto const old_detached_maximized = OPT_GET("Video/Detached/Maximized")->GetBool();
		auto read_config = [] {
			std::ifstream input("profile/user/config.json", std::ios::binary);
			Require(static_cast<bool>(input), "Cannot read the combined workflow configuration");
			return agi::json_util::parse(input);
		};
		auto canonical = [](json::UnknownElement const& value) {
			std::ostringstream output;
			agi::JsonWriter::Write(value, output);
			return output.str();
		};
		auto const config_before = canonical(read_config());
		auto expected_config = read_config();
		auto& expected_root = static_cast<json::Object&>(expected_config);
		static_cast<json::Object&>(static_cast<json::Object&>(expected_root.at("Subtitle")).at("Edit Box")).at("Display Height") = 640;
		static_cast<json::Object&>(static_cast<json::Object&>(expected_root.at("Video")).at("Renderer")).at("Backend") = "libplacebo";
#ifdef WITH_HUNSPELL
		constexpr bool expected_dictionary_available = true;
#else
		constexpr bool expected_dictionary_available = false;
#endif
		bool dictionary_available = expected_dictionary_available;
		std::string exact_applied_config, unrelated_config;
		auto require_config = [&] {
			Require(OPT_GET("Subtitle/Edit Box/Display Height")->GetInt() == 640 &&
						OPT_GET("Path/Dictionary")->GetString() == (dictionary_available ? "?user/combined visual dictionaries/字典" : old_dictionary) &&
						OPT_GET("Video/Renderer/Backend")->GetString() == "libplacebo",
					"Combined workflow lost the three applied runtime preferences");
			auto actual = read_config();
			static_cast<json::Object&>(static_cast<json::Object&>(actual).at("Video")).erase("Detached");
			Require(canonical(actual) == unrelated_config, "Visual/history/host operations changed applied or unrelated persisted preferences");
		};
		auto events = [&] {
			std::vector<std::string> result;
			for (auto const& line : document.ReadOnlyFile()->Events)
				result.push_back(line.GetEntryData());
			return result;
		};
		auto metadata = [&] {
			std::vector<std::string> result;
			for (auto const& info : document.ReadOnlyFile()->Info)
				result.push_back(info.GetEntryData());
			for (auto const& style : document.ReadOnlyFile()->Styles)
				result.push_back(style.GetEntryData());
			Require(document.ReadOnlyFile()->Attachments.empty(), "Combined visual workflow introduced an attachment");
			return result;
		};
		auto const original_events = events();
		auto const original_metadata = metadata();
		auto const original_revision = document.Revision();
		auto const original_committed = document.CommittedRevision();
		auto const original_path = document.Path();
		auto const selected = document.SelectedRows();
		auto click = [](GuiWindow& host, GuiControl *control) {
			host.ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(host);
			auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
			auto const client = host.GetClientSize();
			Require(control->GetVisuallyEnabled() && bounds.Width() > 0 && bounds.Height() > 0 &&
						bounds.x1 >= 0 && bounds.y1 >= 0 && bounds.x2 <= client.x && bounds.y2 <= client.y,
					"Combined workflow native input addressed a disabled, empty or out-of-client control");
			aegisub::gacui::smoke::OwnedKeyIo input(host);
			input.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
			auto handle = windows::GetWindowsForm(host.GetNativeWindow())->GetWindowHandle();
			MSG message{};
			for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&message);
			Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Combined input did not finish its native close transaction");
		};
		auto type = [&](GuiWindow& host, GuiControl *control, vl::WString const& value) {
			click(host, control);
			aegisub::gacui::smoke::OwnedKeyIo input(host);
			input.Run(L"!KeyPress:Ctrl+A");
			input.Run(value.Length() ? vl::WString(L"!Type:") + value : L"!KeyPress:Backspace");
		};
		auto focus_body_start = [&] {
			Require(window->GetGraphicsHost()->SetFocus(body->GetFocusableComposition()), "Cannot focus the combined owner body");
			io->Run(L"!KeyPress:Ctrl+Home");
		};
		auto open_spell = [&] {
			for (auto const& [command, button] : editor.GetMainToolbarButtons())
				if (command == "subtitle/spellcheck")
					NativeToolbarClick(button);
			auto *dialog = editor.GetSpellCheckerDialog();
			Require(dialog && dialog->IsOpen() && dialog->GetWindow()->GetOpening(), "Native spell-check command did not open its real consumer");
			return dialog;
		};
		std::ofstream dictionary_trace("combined-dictionary.tsv");
		dictionary_trace << "phase\twindow\tword\tbegin\tend\trevision\tcommitted\tsource\tlanguage\tpath\n";
		auto require_spell = [&](aegisub::gacui::SpellCheckerDialog& dialog, char const *word, int first, char const *phase) {
			auto const last = first + 4;
			auto const& selection = document.TextSelection();
			auto *const native = dialog.GetWindow()->GetNativeWindow();
			auto const handle = windows::GetWindowsForm(native)->GetWindowHandle();
			Require(dialog.IsOpen() && native->GetParent() == window->GetNativeWindow() && GetWindow(handle, GW_OWNER) == owner_handle &&
						dialog.GetWindow()->GetEnabled() == window->GetEnabled() && FromGac(dialog.GetControl("original")->GetText()) == word &&
						OPT_GET("Tool/Spell Checker/Language")->GetString() == "en_US" && document.ActiveRow() == 0 &&
						body->GetCaretBegin() == TextPos(0, first) && body->GetCaretEnd() == TextPos(0, last) &&
						selection.insertion_point == last && selection.selection_start == first && selection.selection_end == last,
					std::string(phase) + ": real dictionary consumer lost its word, UTF-16 bookmark, language or native owner");
			dictionary_trace << phase << '\t' << handle << '\t' << word << '\t' << first << '\t' << last << '\t' << document.Revision() << '\t'
							 << document.CommittedRevision() << '\t' << video.Snapshot().source_generation << "\ten_US\t" << OPT_GET("Path/Dictionary")->GetString() << '\n'
							 << std::flush;
			Require(static_cast<bool>(dictionary_trace), "Cannot retain real dictionary consumer evidence");
		};
		auto dictionary_case = [&](char const *name) {
			if (dictionary_available)
				Pass(name);
			else
				report << "SKIP " << name << " Hunspell unavailable\n"
					   << std::flush;
		};
		aegisub::gacui::SpellCheckerDialog *old_spell = nullptr;
		HWND old_spell_handle = nullptr;
		constexpr int first_word = static_cast<int>(std::string_view(InitialText).size()) + 17;
		if (dictionary_available) {
			focus_body_start();
			old_spell = open_spell();
			old_spell_handle = windows::GetWindowsForm(old_spell->GetWindow()->GetNativeWindow())->GetWindowHandle();
			require_spell(*old_spell, "wrng", first_word, "old-before-draft");
			type(*old_spell->GetWindow(), old_spell->GetControl("replacement"), L"unapplied replacement Ω😀");
		}
		else {
			focus_body_start();
			for (int i = 0; i < 3; ++i)
				io->Run(L"!KeyPress:Shift+Right");
		}
		auto require_old_spell = [&](char const *phase) {
			if (!dictionary_available)
				return;
			Require(editor.GetSpellCheckerDialog() == old_spell && windows::GetWindowsForm(old_spell->GetWindow()->GetNativeWindow())->GetWindowHandle() == old_spell_handle &&
						old_spell->GetControl("replacement")->GetText() == L"unapplied replacement Ω😀",
					"Combined Preferences replaced the old spell-checker session or its pending replacement");
			require_spell(*old_spell, "wrng", first_word, phase);
		};
		auto caret_begin = body->GetCaretBegin(), caret_end = body->GetCaretEnd();
		auto bookmark = document.TextSelection();
		auto const original_start = editor.GetStartEditor()->GetText(), original_end = editor.GetEndEditor()->GetText();
		auto const original_actor = editor.GetActorEditor()->GetText(), original_layer = editor.GetLayerEditor()->GetText();
		type(*window, editor.GetStartEditor(), L"0:00:00.10");
		type(*window, editor.GetEndEditor(), L"0:00:00.80");
		type(*window, editor.GetActorEditor(), L"Pending combined actor Ω😀");
		type(*window, editor.GetLayerEditor(), L"-");
		Require(editor.HasDraft() && !editor.CanVisualEditInput(), "Native combined owner inputs did not create a protected draft");
		Require(editor.GetStartEditor()->GetText() == L"0:00:00.10" && editor.GetEndEditor()->GetText() == L"0:00:00.80" &&
					editor.GetActorEditor()->GetText() == L"Pending combined actor Ω😀" && editor.GetLayerEditor()->GetText() == L"-",
				"Native owner draft inputs differ: " + FromGac(editor.GetStartEditor()->GetText()) + " | " + FromGac(editor.GetEndEditor()->GetText()) +
					" | " + FromGac(editor.GetActorEditor()->GetText()) + " | " + FromGac(editor.GetLayerEditor()->GetText()));
		auto require_owner = [&] {
			Require(workspace.get() == workspace_identity && &workspace->Video() == &video &&
						windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle() == owner_handle && document.Path() == original_path &&
						document.ActiveRow() == 0 && document.SelectedRows() == selected && metadata() == original_metadata,
					"Combined workflow replaced its workspace/native owner, document path, rows or unrelated ASS metadata");
			auto const current = document.TextSelection();
			Require(current.insertion_point == bookmark.insertion_point && current.selection_start == bookmark.selection_start && current.selection_end == bookmark.selection_end &&
						body->GetCaretBegin() == caret_begin && body->GetCaretEnd() == caret_end,
					"Combined workflow changed the document bookmark or actual native body caret/selection");
		};
		auto open_preferences = [&] {
			for (auto const& [command, button] : editor.GetMainToolbarButtons())
				if (command == "app/options")
					NativeToolbarClick(button);
			auto *dialog = editor.GetPreferencesDialog();
			Require(dialog && dialog->IsOpen() && !window->GetEnabled(), "Native app/options did not open one modal Preferences owner");
			return dialog;
		};
		auto *preferences = open_preferences();
		Require(editor.GetActorEditor()->GetText() == L"Pending combined actor Ω😀" && editor.GetLayerEditor()->GetText() == L"-",
				"Opening modal Preferences with a live spell checker reset the protected metadata draft");
		auto& preferences_host = *preferences->GetWindow();
		auto const preference_generation = preferences->ShowGeneration();
		auto page = [&](int index) {
			auto *tree = preferences->GetPageTree();
			Require(preferences_host.GetGraphicsHost()->SetFocus(tree->GetFocusableComposition()), "Cannot focus the real Preferences page tree");
			aegisub::gacui::smoke::OwnedKeyIo input(preferences_host);
			input.Run(L"!KeyPress:Home");
			for (int i = 0; i < index; ++i)
				input.Run(L"!KeyPress:Down");
			Require(preferences->SelectedPage() == index, "Native Preferences navigation selected the wrong stable page tag");
		};
		auto expose = [&](char const *name, char const *page_id) {
			auto *control = preferences->GetControl(name);
			auto *scroll = dynamic_cast<GuiScrollContainer *>(preferences->GetControl(std::string("page:") + page_id));
			Require(scroll, "Combined Preferences page lacks its real scroll container");
			auto const deadline = Clock::now() + std::chrono::seconds(5);
			for (;;) {
				preferences_host.ForceCalculateSizeImmediately();
				aegisub::gacui::smoke::FlushOwnedWindowTasks(preferences_host);
				auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
				auto const viewport = scroll->GetContainerComposition()->GetParent()->GetGlobalBounds();
				if (bounds.x1 >= viewport.x1 && bounds.x2 <= viewport.x2 && bounds.y1 >= viewport.y1 && bounds.y2 <= viewport.y2)
					return control;
				Require(Clock::now() < deadline, "Native scrolling did not expose the combined Preferences field");
				aegisub::gacui::smoke::OwnedKeyIo input(preferences_host);
				input.Run(vl::WString(L"!MouseMove:") + vl::itow((viewport.x1 + viewport.x2) / 2) + L"," + vl::itow((viewport.y1 + viewport.y2) / 2));
				input.Run(bounds.y2 > viewport.y2 ? L"!MouseWheelDown:3" : L"!MouseWheelUp:3");
			}
		};
		page(6);
		dictionary_available = preferences->GetControl("dictionaryPath")->GetEnabled();
		Require(dictionary_available == expected_dictionary_available, "Dictionary editing capability differs from the independent build configuration");
		if (dictionary_available) {
			type(preferences_host, expose("dictionaryPath", "interface"), L"?user/combined visual dictionaries/字典");
			static_cast<json::Object&>(expected_root.at("Path")).at("Dictionary") = "?user/combined visual dictionaries/字典";
		}
		else
			Require(preferences->GetControl("dictionaryPath")->GetText() == ToGac(old_dictionary), "Unavailable dictionary editing lost its baseline value");
		exact_applied_config = canonical(expected_config);
		static_cast<json::Object&>(expected_root.at("Video")).erase("Detached");
		unrelated_config = canonical(expected_config);
		{
			std::ofstream capability("combined-preferences-capabilities.txt");
			capability << "dictionary_editable=" << dictionary_available << "\nexpected_config_changes=" << (dictionary_available ? 3 : 2) << '\n';
			Require(static_cast<bool>(capability), "Cannot retain combined Preferences capability evidence");
		}
		type(preferences_host, expose("editorPreferredHeight", "interface"), L"640");
		page(14);
		auto *choice = dynamic_cast<GuiComboBoxListControl *>(expose("videoRenderer", "advancedVideo"));
		Require(choice, "Combined Preferences lacks the native renderer choice");
		click(preferences_host, choice);
		{
			aegisub::gacui::smoke::OwnedKeyIo input(preferences_host);
			input.Run(L"!KeyPress:Home");
			input.Run(L"!KeyPress:Down");
			input.Run(L"!KeyPress:Enter");
		}
		Require(choice->GetSelectedIndex() == 1 && canonical(read_config()) == config_before && preferences->GetControl("apply")->GetEnabled(),
				"Combined native page edits did not remain one unpersisted valid draft");
		require_old_spell("old-preferences-draft");
		click(preferences_host, preferences->GetControl("apply"));
		Require(preferences->ShowGeneration() == preference_generation && !preferences->GetControl("apply")->GetEnabled() && canonical(read_config()) == exact_applied_config,
				"One combined Apply did not persist exactly the capability-supported literal options in the original dialog transaction");
		require_config();
		require_owner();
		require_old_spell("old-applied");
		Require(events() == original_events && document.Revision() == original_revision && document.CommittedRevision() == original_committed &&
					!document.CanUndo() && !document.CanRedo() && !document.IsModified() && editor.HasDraft() &&
					editor.GetStartEditor()->GetText() == L"0:00:00.10" && editor.GetEndEditor()->GetText() == L"0:00:00.80" &&
					editor.GetActorEditor()->GetText() == L"Pending combined actor Ω😀" && editor.GetLayerEditor()->GetText() == L"-" &&
					body->GetCaretBegin() == caret_begin && body->GetCaretEnd() == caret_end,
				"Combined Apply changed owner draft/history: " + FromGac(editor.GetStartEditor()->GetText()) + " | " + FromGac(editor.GetEndEditor()->GetText()) +
					" | " + FromGac(editor.GetActorEditor()->GetText()) + " | " + FromGac(editor.GetLayerEditor()->GetText()) +
					" | events=" + std::to_string(events() == original_events) + " revision=" + std::to_string(document.Revision()) + "/" + std::to_string(original_revision) +
					" committed=" + std::to_string(document.CommittedRevision()) + "/" + std::to_string(original_committed) + " dirty=" + std::to_string(document.IsModified()) +
					" draft=" + std::to_string(editor.HasDraft()) + " undo=" + std::to_string(document.CanUndo()) + " redo=" + std::to_string(document.CanRedo()));
		aegisub::gacui::smoke::CaptureWindow(preferences_host, "combined-preferences-applied.bmp");
		page(6);
		if (dictionary_available)
			type(preferences_host, expose("dictionaryPath", "interface"), L"?user/discarded combined dictionaries/字典");
		type(preferences_host, expose("editorPreferredHeight", "interface"), L"720");
		Require(preferences->GetControl("apply")->GetEnabled() && canonical(read_config()) == exact_applied_config,
				"Subsequent Preferences draft replaced the already applied configuration");
		require_old_spell("old-post-apply-draft");
		click(preferences_host, preferences->GetControl("cancel"));
		Require(!preferences->IsOpen() && window->GetEnabled() && canonical(read_config()) == exact_applied_config, "Cancel after combined Apply changed its baseline or modality");
		require_old_spell("old-cancelled");
		NativeToolbarClick(panel.visual_tools[1]);
		Require(!panel.visual_move->GetEnabled() && !editor.CanVisualEditInput() && events() == original_events &&
					editor.GetStartEditor()->GetText() == L"0:00:00.10" && editor.GetEndEditor()->GetText() == L"0:00:00.80" &&
					editor.GetActorEditor()->GetText() == L"Pending combined actor Ω😀" && editor.GetLayerEditor()->GetText() == L"-",
				"Preferences Cancel or visual mode selection consumed the protected owner draft");
		type(*window, editor.GetStartEditor(), original_start);
		type(*window, editor.GetEndEditor(), original_end);
		type(*window, editor.GetActorEditor(), original_actor);
		type(*window, editor.GetLayerEditor(), original_layer);
		Require(!editor.HasDraft() && editor.CanVisualEditInput() && events() == original_events && document.Revision() == original_revision,
				"Explicit native restoration of owner inputs changed the document or left visual editing blocked");
		if (dictionary_available) {
			click(*old_spell->GetWindow(), old_spell->GetControl("ignore"));
			require_spell(*old_spell, "typo", first_word + 5, "old-next-typo");
			click(*old_spell->GetWindow(), old_spell->GetControl("ignore"));
			require_spell(*old_spell, "wrng", first_word + 10, "old-next-wrng");
			Require(windows::GetWindowsForm(old_spell->GetWindow()->GetNativeWindow())->GetWindowHandle() == old_spell_handle &&
						events() == original_events && document.Revision() == original_revision && document.CommittedRevision() == original_committed &&
						!document.IsModified() && !document.CanUndo() && !document.CanRedo(),
					"Old-engine traversal replaced its native session or changed document history");
			aegisub::gacui::smoke::CaptureWindow(*old_spell->GetWindow(), "combined-old-dictionary.bmp");
			click(*old_spell->GetWindow(), old_spell->GetControl("cancel"));
			Require(!old_spell->IsOpen() && !old_spell->GetWindow()->GetOpening(), "Old spell-checker Cancel did not complete its native close");
			caret_begin = TextPos(0, first_word + 10);
			caret_end = TextPos(0, first_word + 14);
			bookmark = {.insertion_point = first_word + 14, .selection_start = first_word + 10, .selection_end = first_word + 14};
			require_owner();
			require_config();
		}
		dictionary_case("WorkspaceCombinedPreferencesPreservesLiveDictionaryEngine");
		NativeToolbarClick(panel.visual_tools[0]);
		std::ofstream trace("combined-preferences-visual.tsv");
		trace << "phase\trevision\tcommitted\tsource\tframe_revision\tframe\tbackend\tlogical_width\tlogical_height\tupload\tdrawn\n";
		auto rendered = [&](char const *phase, std::optional<std::uint64_t> accepted_before = {}, bool preview = false) {
			auto const deadline = Clock::now() + std::chrono::seconds(10);
			for (;;) {
				queue.Flush();
				window->ForceCalculateSizeImmediately();
				video.GetWindow().ForceCalculateSizeImmediately();
				aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
				aegisub::gacui::smoke::FlushOwnedWindowTasks(video.GetWindow());
				GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
				aegisub::gacui::smoke::CaptureWindow(video.GetWindow(), std::string("combined-") + phase + ".bmp");
				auto const state = video.DebugSurfaceSnapshot();
				auto const area = video.GetDisplayComposition()->GetCachedClientArea();
				if ((!accepted_before || video.DebugAcceptedFrameCount() > *accepted_before) && !video.Snapshot().frame_pending && video.Snapshot().subtitles_ready && !video.Snapshot().subtitles_pending && (preview || !video.DebugVisualInteractionPending()) &&
					video.IsCurrentFrameDrawn() && state.visible && state.drawn_frame_number == 0 && state.drawn_revision == state.upload_revision &&
					state.logical_width == area.Width() && state.logical_height == area.Height()) {
					std::ostringstream diagnostic;
					diagnostic << "Combined workflow renderer failure at " << phase << ": expected=" << backend << " actual=" << state.renderer_backend << " failed=" << state.failed;
					for (auto const& error : errors)
						diagnostic << " | " << error;
					Require(state.renderer_backend == backend && !state.failed && errors.empty(), diagnostic.str());
					trace << phase << '\t' << document.Revision() << '\t' << document.CommittedRevision() << '\t' << video.Snapshot().source_generation << '\t'
						  << video.Snapshot().frame_revision << '\t' << state.drawn_frame_number << '\t' << state.renderer_backend << '\t' << state.logical_width << '\t'
						  << state.logical_height << '\t' << state.upload_revision << '\t' << state.drawn_revision << '\n'
						  << std::flush;
					auto image = video.CaptureFrameRgba();
					Require(image.width == 320 && image.height == 180 && image.rgba.size() == 320 * 180 * 4, "Combined workflow captured incorrect natural source geometry");
					std::ofstream raw(std::string("combined-") + phase + ".rgba", std::ios::binary);
					raw.write(reinterpret_cast<char const *>(image.rgba.data()), static_cast<std::streamsize>(image.rgba.size()));
					Require(static_cast<bool>(raw) && static_cast<bool>(trace), "Cannot retain combined native rendering evidence");
					return image.rgba;
				}
				Require(Clock::now() < deadline, "Combined workflow did not present the current frame in its actual allocated native host");
			}
		};
		auto const before_pixels = rendered("applied-owner");
		Require(layout->GetWorkTable()->GetRowOption(0).absolute == 640 && video.Snapshot().source_generation == source_generation, "Applied height did not reach the actual workspace track or replaced the source");
		Pass("WorkspaceCombinedPreferencesApplyPreservesDraftAndPersistsEditableKeys");
		NativeToolbarClick(panel.visual_tools[1]);
		rendered("drag-ready");
		Point delivered;
		auto *receiver = video.GetDisplayComposition()->GetEventReceiver();
		auto observed = receiver->mouseMove.AttachLambda([&](auto *, GuiMouseEventArgs& args) { delivered = Point(args.x, args.y); });
		auto disconnect = agi::make_scope_exit([&] { receiver->mouseMove.Detach(observed); });
		auto point_at = [&](double x, double y) {
			auto const state = video.DebugSurfaceSnapshot();
			auto const bounds = video.GetDisplayComposition()->GetGlobalBounds();
			return Point(bounds.x1 + static_cast<vl::vint>(std::lround((state.viewport.x + x * state.viewport.width / 320) * state.logical_width / state.width)),
						 bounds.y1 + static_cast<vl::vint>(std::lround((state.height - state.viewport.y - state.viewport.height + y * state.viewport.height / 180) * state.logical_height / state.height)));
		};
		auto mouse = [&](wchar_t const *action, Point point) { io->Run(vl::WString(action) + vl::itow(point.x) + L"," + vl::itow(point.y)); };
		mouse(L"!MouseMove:", point_at(30, 35));
		rendered("drawn-drag-handle");
		auto const drag_surface = video.DebugSurfaceSnapshot();
		Require(drag_surface.drawn_visual_tool_snapshot && drag_surface.drawn_visual_tool_snapshot->HitTest(Vector2D(static_cast<float>(delivered.x), static_cast<float>(delivered.y))), "Combined drag input did not address an actually drawn position handle");
		auto const start = delivered;
		mouse(L"!LeftDown:", point_at(30, 35));
		Require(window->GetNativeWindow()->IsCapturing() && video.DebugVisualInteractionPending(), "Combined visual pointer press did not acquire a live captured interaction");
		auto const preview_before = video.DebugAcceptedFrameCount();
		mouse(L"!MouseMove:", point_at(54, 47));
		auto const end = delivered;
		Require(rendered("drag-preview", preview_before, true) != before_pixels && window->GetNativeWindow()->IsCapturing(), "Live captured visual preview failed to move actual subtitle pixels");
		Require(document.Revision() == original_revision && events() == original_events && !document.CanUndo(), "Live visual preview committed before pointer release");
		mouse(L"!LeftUp:", point_at(54, 47));
		Require(!window->GetNativeWindow()->IsCapturing() && document.Revision() == original_revision + 1 && document.CommittedRevision() == original_committed + 1 && document.CanUndo() && !document.CanRedo(), "One visual pointer gesture did not commit exactly one history transaction and release capture");
		auto const edited_text = document.ActiveText();
		std::string const prefix = R"({\an7\fs40\pos()";
		std::string const suffix = std::string(")}MMMM") + DictionarySuffix;
		Require(edited_text.starts_with(prefix) && edited_text.ends_with(suffix), "Visual drag changed non-target ASS text or lost canonical override ordering");
		std::istringstream coordinates(edited_text.substr(prefix.size(), edited_text.size() - prefix.size() - suffix.size()));
		double x = 0, y = 0;
		char comma = 0;
		coordinates >> x >> comma >> y;
		double const dx = static_cast<double>(end.x - start.x) * 320 * drag_surface.width / (drag_surface.viewport.width * drag_surface.logical_width);
		double const dy = static_cast<double>(end.y - start.y) * 180 * drag_surface.height / (drag_surface.viewport.height * drag_surface.logical_height);
		Require(coordinates && coordinates.peek() == std::char_traits<char>::eof() && comma == ',' && x == std::round((30 + dx) * 1000) / 1000 && y == std::round((35 + dy) * 1000) / 1000,
				"Visual drag ASS position does not match the independently observed native pointer delta at ASS serialization precision");
		auto expected_events = original_events;
		expected_events[0].replace(expected_events[0].size() - initial_text.size(), initial_text.size(), edited_text);
		auto require_projection = [&](std::string const& expected) {
			Require(FromGac(body->GetText()) == expected, "Combined visual history did not refresh the actual edit-box body");
			auto *row = editor.GetGrid()->GetArranger()->GetVisibleStyle(0);
			Require(row, "Combined visual row is not actually realized");
			std::vector<GuiGraphicsComposition *> nodes{row};
			bool found = false;
			while (!nodes.empty()) {
				auto *node = nodes.back();
				nodes.pop_back();
				if (auto label = node->GetOwnedElement().Cast<elements::GuiSolidLabelElement>())
					found = found || FromGac(label->GetText()) == expected;
				for (auto *child : node->Children())
					nodes.push_back(child);
			}
			Require(found, "Combined visual history did not refresh the realized grid text");
		};
		Require(events() == expected_events, "Visual drag changed non-target ASS rows or fields");
		require_projection(edited_text);
		require_owner();
		require_config();
		NativeToolbarClick(panel.visual_tools[0]);
		auto const edited_pixels = rendered("drag-committed");
		Require(edited_pixels != before_pixels && LitPixels(edited_pixels) > 100, "Visual drag did not move actual rendered subtitle glyphs");
		auto accepted_before = video.DebugAcceptedFrameCount();
		NativeEditorMenuClick("Edit", EditorAction::Undo);
		Require(events() == original_events && document.Revision() == original_revision + 2 && document.CommittedRevision() == original_committed + 2 && !document.CanUndo() && document.CanRedo() && !document.IsModified(), "One native Undo did not restore the entire visual gesture and original history checkpoint");
		require_owner();
		require_config();
		require_projection(initial_text);
		Require(rendered("single-undo", accepted_before) == before_pixels, "One native Undo failed to restore the original drawn subtitle pixels");
		accepted_before = video.DebugAcceptedFrameCount();
		NativeEditorMenuClick("Edit", EditorAction::Redo);
		Require(events() == expected_events && document.Revision() == original_revision + 3 && document.CommittedRevision() == original_committed + 3 && document.CanUndo() && !document.CanRedo() && document.IsModified(), "One native Redo did not restore the complete visual transaction");
		require_owner();
		require_config();
		require_projection(edited_text);
		Require(rendered("single-redo", accepted_before) == edited_pixels, "One native Redo failed to restore the complete edited subtitle image");
		Pass("WorkspaceAppliedPreferencesVisualDragCommitsOneUndoRedo");
		auto const history_revision = document.Revision(), history_committed = document.CommittedRevision();
		auto detach = [&] {
			auto *menu = workspace->MediaCommands().GetMenuButton(false);
			click(*window, menu);
			auto *popup = menu->GetToolstripSubMenu();
			click(*popup, workspace->MediaCommands().GetMenuItem("video/detach"));
			Require(!menu->GetSubMenuOpening() && workspace->IsVideoDetached(), "Native video/detach did not finish its popup transaction");
		};
		auto require_history = [&] {
			require_owner();
			require_config();
			require_projection(edited_text);
			Require(events() == expected_events && document.Revision() == history_revision && document.CommittedRevision() == history_committed && document.CanUndo() && !document.CanRedo() && document.IsModified(), "Host or source lifecycle changed visual text, history or modified checkpoint");
		};
		detach();
		auto *const detached = workspace->GetDetachedVideoWindow();
		auto const detached_handle = windows::GetWindowsForm(detached->GetNativeWindow())->GetWindowHandle();
		{
			std::ofstream ownership("combined-host-ownership.tsv");
			ownership << "main\tdetached\tgw_owner\tget_parent\tgui_parent_matches\tmain_enabled\tdetached_enabled\n"
					  << owner_handle << '\t' << detached_handle << '\t' << GetWindow(detached_handle, GW_OWNER) << '\t' << GetParent(detached_handle) << '\t'
					  << (detached->GetNativeWindow()->GetParent() == window->GetNativeWindow()) << '\t' << window->GetEnabled() << '\t' << detached->GetEnabled() << '\n';
			Require(static_cast<bool>(ownership), "Cannot retain detached native ownership diagnostics");
		}
		Require(&video.GetWindow() == detached && detached->GetNativeWindow()->GetParent() == window->GetNativeWindow() &&
					GetWindow(detached_handle, GW_OWNER) == owner_handle && window->GetEnabled(),
				"Detached visual host lost its actual GUI parent/native owner");
		Require(rendered("detached") == edited_pixels && video.Snapshot().source_generation == source_generation, "Detaching replaced the source or lost the edited pixels");
		require_history();
		Require(open_preferences() == preferences && preferences->ShowGeneration() == preference_generation + 1 && !detached->GetEnabled(), "Reopening Preferences from a detached workspace replaced its owner or failed to disable both hosts");
		page(6);
		Require(preferences->GetControl("dictionaryPath")->GetText() == ToGac(dictionary_available ? "?user/combined visual dictionaries/字典" : old_dictionary) && preferences->GetControl("editorPreferredHeight")->GetText() == L"640", "Detached Preferences reopen lost the applied Interface baseline");
		page(14);
		Require(choice->GetSelectedIndex() == 1 && !preferences->GetControl("apply")->GetEnabled(), "Detached Preferences reopen lost the clean applied renderer baseline");
		click(preferences_host, preferences->GetControl("cancel"));
		Require(!preferences->IsOpen() && window->GetEnabled() && detached->GetEnabled(), "Detached Preferences Cancel failed to restore both owner hosts");
		require_history();
		Require(rendered("detached-preferences-reopen") == edited_pixels, "Preferences reopen discarded detached edited glyph pixels");
		Pass("WorkspaceAppliedPreferencesDetachedDialogReopenPreservesOwnerAndConfig");
		SendMessageW(detached_handle, WM_CLOSE, 0, 0);
		Require(!workspace->IsVideoDetached() && &video.GetWindow() == window.get() && !detached->GetOpening() && IsWindow(detached_handle), "Native detached close did not reattach while retaining the owned window");
		Require(rendered("reattached") == edited_pixels && video.Snapshot().source_generation == source_generation, "Reattaching replaced the source or the latest visual image");
		detach();
		Require(workspace->GetDetachedVideoWindow() == detached && windows::GetWindowsForm(detached->GetNativeWindow())->GetWindowHandle() == detached_handle, "Detached reopen created a second host instead of reusing its owned native window");
		require_history();
		Require(rendered("detached-reopened") == edited_pixels && video.Snapshot().source_generation == source_generation, "Detached reopen republished an obsolete visual source/image");
		SendMessageW(detached_handle, WM_CLOSE, 0, 0);
		require_history();
		Pass("WorkspaceAppliedPreferencesDetachCloseReopenKeepsSourceAndHistory");
		Click(VideoAction::Close);
		Require(!video.Snapshot().loaded && !workspace->IsVideoVisible(), "Combined source close retained its loaded video host");
		require_history();
		dialogs->open_path = std::filesystem::absolute("workspace.y4m");
		Click(VideoAction::Open);
		queue.Until([&] { return video.Snapshot().loaded && video.Snapshot().subtitles_ready && !video.Snapshot().subtitles_pending; });
		auto const accepted = video.DebugAcceptedFrameCount();
		video.Seek(0);
		WaitFrame(accepted, 0);
		Require(video.Snapshot().source_generation > source_generation && video.Snapshot().selected_provider == "YUV4MPEG", "Actual source reopen did not create a new source generation through the real provider");
		require_history();
		Require(rendered("source-reopened") == edited_pixels, "Actual source reopen restored stale pre-edit subtitles or changed the startup renderer");
		Pass("WorkspaceAppliedPreferencesVideoSourceReopenRetainsVisualEditAndConfig");
		auto read_bytes = [](agi::fs::path const& path) {
			std::ifstream input(path, std::ios::binary);
			Require(static_cast<bool>(input), "Cannot read combined persistence evidence");
			std::ostringstream contents;
			contents << input.rdbuf();
			Require(!input.bad(), "Combined persistence evidence could not be read completely");
			return contents.str();
		};
		auto const source_bytes = read_bytes(original_path);
		auto const saved_path = std::filesystem::absolute("combined-visual.ass");
		auto const save_source = video.Snapshot().source_generation;
		auto const save_revision = document.Revision(), save_committed = document.CommittedRevision();
		auto const save_requests = dialogs->save_requests;
		auto const discard_requests = dialogs->discard_requests;
		dialogs->save_path = saved_path;
		NativeEditorMenuClick("File", EditorAction::SaveAs);
		Require(dialogs->save_path.empty() && dialogs->save_requests == save_requests + 1 && document.Path() == saved_path &&
					!document.IsModified() && document.CanUndo() && !document.CanRedo() && document.Revision() == save_revision + 1 && document.CommittedRevision() == save_committed,
				"Native combined Save As did not preserve the visual transaction and publish exactly one clean saved checkpoint");
		auto require_saved_owner = [&](std::string const& text) {
			Require(workspace.get() == workspace_identity && &workspace->Video() == &video &&
						windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle() == owner_handle && document.Path() == saved_path &&
						document.ActiveRow() == 0 && document.SelectedRows() == selected && metadata() == original_metadata &&
						body->GetCaretBegin() == caret_begin && body->GetCaretEnd() == caret_end &&
						document.TextSelection().insertion_point == bookmark.insertion_point && document.TextSelection().selection_start == bookmark.selection_start &&
						document.TextSelection().selection_end == bookmark.selection_end && video.Snapshot().source_generation == save_source,
					"Combined Save As or saved-checkpoint history changed owner, metadata, rows, caret, bookmark or source");
			require_projection(text);
			require_config();
		};
		auto require_disk = [&](std::vector<std::string> const& expected) {
			SubtitleDocument persisted;
			persisted.Load(saved_path);
			std::vector<std::string> disk_events, disk_metadata;
			for (auto const& line : persisted.ReadOnlyFile()->Events)
				disk_events.push_back(line.GetEntryData());
			for (auto const& info : persisted.ReadOnlyFile()->Info)
				disk_metadata.push_back(info.GetEntryData());
			for (auto const& style : persisted.ReadOnlyFile()->Styles)
				disk_metadata.push_back(style.GetEntryData());
			Require(disk_events == expected && disk_metadata == original_metadata && persisted.ReadOnlyFile()->Attachments.empty(),
					"Independent ASS reload lost complete visual events or unrelated script metadata/styles/attachments");
			auto const media = persisted.GetMediaFileReferences();
			Require(!media.video.empty() && std::filesystem::equivalent(media.video, video.Snapshot().path) && media.audio.empty() &&
						persisted.GetTimelineFileReferences().timecodes.empty() && persisted.GetTimelineFileReferences().keyframes.empty(),
					"Combined ASS save did not retain exactly the owned video association");
			Require(read_bytes(original_path) == source_bytes, "Combined Save As or continued editing changed the original input file");
		};
		require_saved_owner(edited_text);
		require_disk(expected_events);
		auto const saved_bytes = read_bytes(saved_path);
		Require(rendered("visual-saved") == edited_pixels, "Saving visual edits changed their actual subtitle image");
		NativeEditorMenuClick("Edit", EditorAction::Undo);
		Require(events() == original_events && document.IsModified() && !document.CanUndo() && document.CanRedo() &&
					document.Revision() == save_revision + 2 && document.CommittedRevision() == save_committed + 1,
				"One Undo after visual Save As did not cross the saved checkpoint without creating extra history");
		require_saved_owner(initial_text);
		Require(rendered("saved-checkpoint-undo") == before_pixels && read_bytes(saved_path) == saved_bytes, "Saved-checkpoint Undo changed disk or failed to restore original glyphs");
		NativeEditorMenuClick("Edit", EditorAction::Redo);
		Require(events() == expected_events && !document.IsModified() && document.CanUndo() && !document.CanRedo() &&
					document.Revision() == save_revision + 3 && document.CommittedRevision() == save_committed + 2,
				"One Redo after visual Save As did not return to its exact clean saved checkpoint");
		require_saved_owner(edited_text);
		Require(rendered("saved-checkpoint-redo") == edited_pixels && read_bytes(saved_path) == saved_bytes, "Saved-checkpoint Redo changed disk or failed to restore saved glyphs");
		Pass("WorkspaceAppliedPreferencesVisualSaveAsPreservesSourceAndCheckpoint");
		auto const *previous_file = document.ReadOnlyFile();
		dialogs->open_path = saved_path;
		NativeToolbarClick(editor.GetButton(EditorAction::Open));
		queue.Until([&] { return !loader.IsLoading(); });
		Require(document.ReadOnlyFile() != previous_file && document.Path() == saved_path && events() == expected_events && metadata() == original_metadata &&
					!document.IsModified() && !document.CanUndo() && !document.CanRedo() && document.ActiveRow() == 0 && document.SelectedRows() == selected &&
					document.TextSelection().insertion_point == 0 && document.TextSelection().selection_start == 0 && document.TextSelection().selection_end == 0 &&
					body->GetCaretBegin() == TextPos(0, 0) && body->GetCaretEnd() == TextPos(0, 0),
				"Native saved-ASS reopen failed to replace the document, restore complete content or reset the previous history/bookmark");
		require_projection(edited_text);
		require_config();
		Require(rendered("saved-document-reopened") == edited_pixels && video.Snapshot().source_generation == save_source && dialogs->discard_requests == discard_requests,
				"Saved-ASS reopen prompted for discard, replaced the existing associated video or restored obsolete glyphs");
		require_disk(expected_events);
		Pass("WorkspaceAppliedPreferencesSavedVisualReopenRestoresContentAndPixels");
		auto consume_new_dictionary = [&](std::string const& text, bool at_end, char const *phase) {
			if (!dictionary_available)
				return;
			auto const content = events();
			auto const revision = document.Revision(), committed = document.CommittedRevision();
			auto const undo = document.CanUndo(), redo = document.CanRedo(), modified = document.IsModified();
			auto const disk = read_bytes(saved_path);
			focus_body_start();
			auto *current = open_spell();
			auto const ascii_prefix = text.find(DictionarySuffix);
			Require(ascii_prefix != std::string::npos, "Saved visual edit lost its independent dictionary sentinel suffix");
			require_spell(*current, "typo", static_cast<int>(ascii_prefix) + 22, phase);
			aegisub::gacui::smoke::CaptureWindow(*current->GetWindow(), std::string("combined-") + phase + ".bmp");
			click(*current->GetWindow(), current->GetControl("cancel"));
			Require(!current->IsOpen() && !current->GetWindow()->GetOpening(), "New spell-checker Cancel did not complete its native close");
			auto const typo_start = static_cast<int>(ascii_prefix) + 22;
			auto const& cancelled_selection = document.TextSelection();
			Require(body->GetCaretBegin() == TextPos(0, typo_start) && body->GetCaretEnd() == TextPos(0, typo_start + 4) &&
						cancelled_selection.insertion_point == typo_start + 4 && cancelled_selection.selection_start == typo_start && cancelled_selection.selection_end == typo_start + 4,
					"New spell-checker Cancel changed its last native selection or UTF-16 bookmark");
			focus_body_start();
			if (at_end)
				io->Run(L"!KeyPress:Ctrl+End");
			auto const position = at_end ? ToGac(text).Length() : 0;
			auto const& selection = document.TextSelection();
			Require(events() == content && document.Revision() == revision && document.CommittedRevision() == committed &&
						document.CanUndo() == undo && document.CanRedo() == redo && document.IsModified() == modified &&
						document.Path() == saved_path && document.SelectedRows() == selected && metadata() == original_metadata &&
						workspace.get() == workspace_identity && windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle() == owner_handle &&
						video.Snapshot().source_generation == save_source && read_bytes(saved_path) == disk &&
						body->GetCaretBegin() == TextPos(0, position) && body->GetCaretEnd() == TextPos(0, position) &&
						selection.insertion_point == position && selection.selection_start == position && selection.selection_end == position,
					"New dictionary consumer changed saved content, history, owner/source, disk or the restored UTF-16 bookmark");
			require_projection(text);
			require_disk(content);
			require_config();
		};
		consume_new_dictionary(edited_text, false, "new-reopened-dictionary");
		Require(rendered("new-reopened-consumer") == edited_pixels, "New dictionary session changed the reopened visual image");
		dictionary_case("WorkspaceAppliedPreferencesSavedVisualReopenUsesNewDictionary");
		Require(window->GetGraphicsHost()->SetFocus(body->GetFocusableComposition()), "Cannot focus the reopened visual subtitle body");
		io->Run(L"!KeyPress:Ctrl+End");
		auto require_end_caret = [&](std::string const& text) {
			auto const end = ToGac(text).Length();
			auto const& selection = document.TextSelection();
			Require(body->GetCaretBegin() == TextPos(0, end) && body->GetCaretEnd() == TextPos(0, end) &&
						selection.insertion_point == end && selection.selection_start == end && selection.selection_end == end,
					"Continued visual editing failed to retain its collapsed UTF-16 end caret and document bookmark");
		};
		require_end_caret(edited_text);
		io->Run(L"!Type: Ω😀");
		auto const continued_text = edited_text + " Ω😀";
		auto continued_events = expected_events;
		continued_events[0] += " Ω😀";
		Require(events() == continued_events && document.IsModified() && document.CanUndo() && !document.CanRedo(), "Reopened visual subtitle did not accept one live Unicode typing transaction");
		require_projection(continued_text);
		require_end_caret(continued_text);
		auto const continued_pixels = rendered("reopened-live-edit");
		Require(continued_pixels != edited_pixels && read_bytes(saved_path) == saved_bytes, "Continued live Unicode editing changed disk implicitly or failed to update subtitle glyphs");
		NativeEditorMenuClick("Edit", EditorAction::Undo);
		Require(events() == expected_events && !document.IsModified() && !document.CanUndo() && document.CanRedo(), "One Undo after document reopen did not restore the saved visual text and clean checkpoint");
		require_projection(edited_text);
		require_end_caret(edited_text);
		Require(rendered("reopened-live-undo") == edited_pixels, "Reopened-body Undo did not restore the saved visual image");
		NativeEditorMenuClick("Edit", EditorAction::Redo);
		Require(events() == continued_events && document.IsModified() && document.CanUndo() && !document.CanRedo(), "One Redo after document reopen did not restore the complete live Unicode edit");
		require_projection(continued_text);
		require_end_caret(continued_text);
		Require(rendered("reopened-live-redo") == continued_pixels, "Reopened-body Redo did not restore the complete continued subtitle image");
		auto const continued_revision = document.Revision(), continued_committed = document.CommittedRevision();
		NativeToolbarClick(editor.GetButton(EditorAction::Save));
		Require(document.Path() == saved_path && events() == continued_events && !document.IsModified() && document.CanUndo() && !document.CanRedo() &&
					document.Revision() == continued_revision + 1 && document.CommittedRevision() == continued_committed && dialogs->save_requests == save_requests + 1 &&
					dialogs->discard_requests == discard_requests && metadata() == original_metadata && video.Snapshot().source_generation == save_source,
				"Normal Save after reopened visual editing changed the owner/source, requested another dialog or failed to publish the existing transaction's saved checkpoint");
		require_end_caret(continued_text);
		require_disk(continued_events);
		require_config();
		Require(rendered("continued-edit-saved") == continued_pixels, "Saving the continued Unicode edit changed its current subtitle image");
		Pass("WorkspaceAppliedPreferencesReopenedVisualEditUndoRedoAndSave");
		consume_new_dictionary(continued_text, true, "new-continued-dictionary");
		Require(rendered("new-continued-consumer") == continued_pixels, "New dictionary session changed the continued visual image");
		dictionary_case("WorkspaceAppliedPreferencesContinuedEditUsesNewDictionary");
		Click(VideoAction::Close);
		Require(!video.Snapshot().loaded && !workspace->IsVideoVisible(), "Combined cleanup did not close its unassociated video before reopening subtitles");
		OPT_SET("Subtitle/Edit Box/Display Height")->SetInt(old_height);
		OPT_SET("Path/Dictionary")->SetString(old_dictionary);
		OPT_SET("Video/Renderer/Backend")->SetString(old_renderer);
		OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(old_tag_mode);
		OPT_SET("Video/Detached/Last/X")->SetInt(old_detached_x);
		OPT_SET("Video/Detached/Last/Y")->SetInt(old_detached_y);
		OPT_SET("Video/Detached/Maximized")->SetBool(old_detached_maximized);
		config::opt->Flush();
		dialogs->open_path = "workspace.ass";
		NativeToolbarClick(editor.GetButton(EditorAction::Open));
		queue.Until([&] { return !loader.IsLoading(); });
		auto fixture_events = original_events;
		fixture_events[0].replace(fixture_events[0].size() - initial_text.size(), initial_text.size(), InitialText);
		Require(events() == fixture_events && !document.CanUndo() && !document.CanRedo(), "Explicit document reopen did not reset the fixture history for following independent scenarios");
		dialogs->open_path = "workspace.y4m";
		Click(VideoAction::Open);
		queue.Until([&] { return video.Snapshot().loaded && video.Snapshot().subtitles_ready && !video.Snapshot().subtitles_pending; });
		auto const restored_accepted = video.DebugAcceptedFrameCount();
		video.Seek(0);
		WaitFrame(restored_accepted, 0);
		Require(rendered("fixture-restored") == fixture_frame.rgba, "Combined cleanup did not restore the original rendered subtitles before accepting the next scenario baseline");
		initial_pixels = Capture();
		initial_surface = video.DebugSurfaceSnapshot();
	}

	void RequireVisualRail(GuiWindow& owner, std::size_t mode, std::string const& stage) {
		owner.ForceCalculateSizeImmediately();
		aegisub::gacui::smoke::FlushOwnedWindowTasks(owner);
		owner.ForceCalculateSizeImmediately();
		auto const view = layout->GetVideoPanelView();
		Require(view.content && view.image_scroll && view.visual_move && view.content->GetRelatedControlHost() == &owner &&
					view.image_scroll->GetRelatedControlHost() == &owner && !view.tracks->GetVisible() && !view.activity->GetVisible(),
				stage + ": visual rail is not owned by the actual settled video host");
		auto const pane = view.content->GetContainerComposition()->GetGlobalBounds();
		auto const viewport = view.image_scroll->GetBoundsComposition()->GetGlobalBounds();
		auto const image = view.display->GetBoundsComposition()->GetGlobalBounds();
		std::ofstream trace("video-panel-visual-rail.tsv", std::ios::app);
		trace << stage << "\tpane\t" << pane.x1 << ',' << pane.y1 << ',' << pane.x2 << ',' << pane.y2
			  << "\tviewport\t" << viewport.x1 << ',' << viewport.y1 << ',' << viewport.x2 << ',' << viewport.y2 << '\n'
			  << std::flush;
		Require(viewport.Width() > 0 && viewport.Height() > 0 && viewport.y1 == pane.y1 + 5 && viewport.x2 <= pane.x2 && viewport.y2 <= pane.y2,
				stage + ": left visual rail added a top toolbar or clipped the image viewport");
		GuiScrollContainer *rail_scroll = nullptr;
		for (auto *control = view.visual_tools[0]->GetParent(); control && control != view.content; control = control->GetParent())
			if (auto *scroll = dynamic_cast<GuiScrollContainer *>(control)) {
				Require(!rail_scroll, stage + ": visual rail has multiple scroll owners");
				rail_scroll = scroll;
			}
		Require(rail_scroll && rail_scroll != view.image_scroll && rail_scroll->GetRelatedControlHost() == &owner,
				stage + ": visual tools do not have an independent owned scroll container");
		auto const rail_bounds = rail_scroll->GetBoundsComposition()->GetGlobalBounds();
		auto const rail_content = rail_scroll->GetContainerComposition()->GetGlobalBounds();
		Require(rail_bounds.y1 == viewport.y1 && rail_bounds.y2 == viewport.y2 && viewport.x1 == rail_bounds.x2 + 2 &&
					image.x1 == viewport.x1 + 1 && image.y1 == viewport.y1 + 1,
				stage + ": independent rail/image viewport allocations or one-DIP image border differ from the declared layout");
		for (std::size_t index = 0; index < view.visual_tools.size(); ++index)
			Require(view.visual_tools[index] && view.visual_tools[index]->GetSelected() == (index == mode),
					stage + ": visual tools lost their exclusive selected state");
		std::array ordered{view.visual_tools[0], view.visual_tools[1], view.visual_tools[3], view.visual_tools[4], view.visual_tools[5],
						   view.visual_tools[2], view.visual_tools[7], view.visual_tools[6], view.visual_tools[8], view.motion_track, view.geometry_linking};
		Rect previous;
		for (std::size_t index = 0; index < ordered.size(); ++index) {
			auto *button = ordered[index];
			Require(button && button->GetRelatedControlHost() == &owner && button->GetVisible() && button->GetBoundsComposition()->GetEventuallyVisible(),
					stage + ": visual rail button lost visibility or native ownership");
			auto const bounds = button->GetBoundsComposition()->GetGlobalBounds();
			trace << stage << "\tmain\t" << index << '\t' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << '\n'
				  << std::flush;
			Require(bounds.Width() == 24 && bounds.Height() == 24 && bounds.x1 == rail_content.x1 &&
						(index == 0 ? bounds.y1 == rail_content.y1 : bounds.y1 == previous.y2 + (index == 10 ? 8 : 2)),
					stage + ": visual rail differs from the default 24-DIP allocation, XML order or separator spacing: index=" + std::to_string(index));
			previous = bounds;
		}
		bool const drag = mode == 1;
		Require(view.visual_move->GetRelatedControlHost() == &owner && view.visual_move->GetVisible() == drag,
				stage + ": position/move subtool is not restricted to Drag in its owning host");
		if (drag) {
			auto const bounds = view.visual_move->GetBoundsComposition()->GetGlobalBounds();
			trace << stage << "\tdrag\t" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2
				  << "\tcontent\t" << rail_content.x1 << ',' << rail_content.y1 << ',' << rail_content.x2 << ',' << rail_content.y2 << '\n'
				  << std::flush;
			Require(view.visual_move->GetBoundsComposition()->GetEventuallyVisible() && bounds.Width() == 24 && bounds.Height() == 24 &&
						bounds.x1 == previous.x1 && bounds.x2 == previous.x2 && bounds.y1 >= previous.y2 + 2,
					stage + ": Drag subtool is not separate from the top modes in the scroll content");
			// Hidden normalization controls retain their Bottom slots in the stock layout.
			auto previous_slot = bounds;
			for (auto *button : view.visual_normalize) {
				auto const slot = button->GetBoundsComposition()->GetGlobalBounds();
				Require(!button->GetVisible() && slot.Width() == 24 && slot.Height() == 24 && slot.x1 == bounds.x1 && slot.x2 == bounds.x2 &&
							slot.y1 == previous_slot.y2 + 2,
						stage + ": Drag rail lost its two hidden normalization slots");
				previous_slot = slot;
			}
			Require(previous_slot.y2 == rail_content.y2,
					stage + ": bottom subtool group is not aligned with the virtual rail content");
		}
		else
			Require(!view.visual_move->GetEnabled(), stage + ": hidden non-Drag subtool remains enabled");
		auto const original_scroll = rail_scroll->GetViewPosition();
		auto const image_scroll = view.image_scroll->GetViewPosition();
		auto reachable = [&](GuiSelectableButton *button) {
			bool owned = false;
			for (auto *control = button->GetParent(); control; control = control->GetParent()) {
				Require(control != view.image_scroll, stage + ": visual tool scrolls with the image viewport");
				owned = owned || control == rail_scroll;
			}
			Require(owned, stage + ": visual tool escaped its declared scroll owner");
			auto *clip = rail_scroll->TypedControlTemplateObject(true)->GetContainerComposition();
			auto const before = button->GetBoundsComposition()->GetGlobalBounds();
			auto const viewport_bounds = clip->GetGlobalBounds();
			auto position = rail_scroll->GetViewPosition();
			position.y += before.y1 - viewport_bounds.y1;
			rail_scroll->SetViewPosition(position);
			owner.ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(owner);
			owner.ForceCalculateSizeImmediately();
			auto *composition = button->GetBoundsComposition();
			auto const bounds = composition->GetGlobalBounds();
			for (auto *ancestor = composition->GetParent(); ancestor; ancestor = ancestor->GetParent()) {
				auto const area = ancestor->GetGlobalBounds();
				Require(bounds.x1 >= area.x1 && bounds.y1 >= area.y1 && bounds.x2 <= area.x2 && bounds.y2 <= area.y2,
						stage + ": scrolled visual tool is clipped by an ancestor");
			}
			auto *native = owner.GetNativeWindow();
			auto const first = native->Convert(Point(bounds.x1, bounds.y1)), last = native->Convert(Point(bounds.x2, bounds.y2));
			auto const client = native->GetClientSize();
			Require(first.x.value >= 0 && first.y.value >= 0 && last.x.value <= client.x.value && last.y.value <= client.y.value,
					stage + ": scrolled visual tool is clipped by the native client");
			auto *root = owner.GetGraphicsHost()->GetMainComposition();
			auto const root_bounds = root->GetGlobalBounds();
			auto *hit = root->FindVisibleComposition(Point((bounds.x1 + bounds.x2) / 2 - root_bounds.x1, (bounds.y1 + bounds.y2) / 2 - root_bounds.y1), true);
			bool hit_button = false;
			for (auto *control = hit ? hit->GetRelatedControl() : nullptr; control; control = control->GetParent())
				hit_button = hit_button || control == button;
			Require(hit_button && view.image_scroll->GetViewPosition() == image_scroll, stage + ": visual rail target is not mouse reachable or scrolling moved the image");
			trace << stage << "\treachable\t" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << "\tscroll=" << rail_scroll->GetViewPosition().y << '\n';
		};
		for (auto *button : ordered)
			reachable(button);
		if (drag)
			reachable(view.visual_move);
		rail_scroll->SetViewPosition(original_scroll);
		owner.ForceCalculateSizeImmediately();
		aegisub::gacui::smoke::FlushOwnedWindowTasks(owner);
		if (&owner == window.get()) {
			auto const content_minimum = view.content->GetBoundsComposition()->GetCachedMinSize();
			auto const content_size = view.content->GetBoundsComposition()->GetCachedBounds().GetSize();
			auto const view_size = view.image_scroll->GetViewSize();
			auto const requested = layout->GetRequestedVideoPaneSize(Size(640, 480));
			Size const expected(std::max({vl::vint{360}, content_minimum.x, vl::vint{640} + content_size.x - view_size.x + 1}),
								std::max({vl::vint{320}, content_minimum.y, vl::vint{480} + content_size.y - view_size.y + 1}));
			trace << stage << "\trequested-pane\t" << requested.x << ',' << requested.y << "\texpected\t" << expected.x << ',' << expected.y
				  << "\tminimum\t" << content_minimum.x << ',' << content_minimum.y << "\tcontent\t" << content_size.x << ',' << content_size.y
				  << "\tview\t" << view_size.x << ',' << view_size.y << '\n'
				  << std::flush;
			Require(requested == expected,
					stage + ": requested main video pane double-counts the visual rail minimum as viewport decoration: requested=" +
						std::to_string(requested.x) + "," + std::to_string(requested.y) + " expected=" + std::to_string(expected.x) + "," + std::to_string(expected.y));
		}
		trace << stage << '\t' << mode << '\t' << pane.x1 << ',' << pane.y1 << ',' << pane.x2 << ',' << pane.y2
			  << '\t' << previous.x1 << ',' << previous.y1 << ',' << previous.x2 << ',' << previous.y2
			  << '\t' << viewport.x1 << ',' << viewport.y1 << ',' << viewport.x2 << ',' << viewport.y2 << '\t' << view.visual_move->GetVisible() << '\n';
		Require(static_cast<bool>(trace), stage + ": cannot write visual rail geometry evidence");
	}

	void VideoPanelControls() {
		auto const view = layout->GetVideoPanelView();
		auto const revision = document.Revision();
		auto const selected = document.SelectedRows();
		auto const zoom_index = view.zoom->GetSelectedIndex();
		Require(!workspace->Video().GetProviderChoice() && !view.status->GetVisible() &&
					!view.transport_status->GetVisible() && !view.activity->GetVisible(),
				"Loaded workspace video exposed diagnostic chrome");
		Require(view.play->GetVisible() && view.play_line->GetVisible() && view.stop->GetVisible() &&
					view.autoscroll->GetVisible() && view.secondary_subtitles->GetVisible() &&
					view.secondary_subtitles->GetEnabled() && view.secondary_subtitles->GetSelected() == OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool(),
				"Video toolbar lost the wx commands or its available shared secondary-subtitle toggle state");
		Require(view.zoom_items->GetItems().Count() == 24, "Video zoom lost the wx preset range");
		Require(FromGac(view.frame_number->GetText()) == "0" && FromGac(view.frame_time->GetText()) == "0:00:00.000" &&
					FromGac(view.relative_time->GetText()) == "+0ms; -990ms; 990ms",
				"Initial video time fields do not describe the displayed frame and active line");
		std::ofstream geometry("video-panel-layout.tsv");
		geometry << "control\tx\ty\twidth\theight\n";
		window->ForceCalculateSizeImmediately();
		auto const content = view.content->GetBoundsComposition()->GetGlobalBounds();
		Rect previous;
		bool first = true;
		for (auto const& [name, control] : std::array<std::pair<char const *, GuiControl *>, 9>{
				 std::pair{"play", view.play}, {"play_line", view.play_line}, {"stop", view.stop}, {"autoscroll", view.autoscroll}, {"secondary", view.secondary_subtitles}, {"frame", view.frame_number}, {"time", view.frame_time}, {"relative", view.relative_time}, {"zoom", view.zoom}}) {
			auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
			Require(bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= content.x1 && bounds.x2 <= content.x2 &&
						bounds.y1 >= content.y1 && bounds.y2 <= content.y2,
					"Video bottom control clipped outside its XML pane");
			Require(first || bounds.y1 >= previous.y2 || (bounds.y1 == previous.y1 && bounds.x1 >= previous.x2),
					"Video controls overlap or lose the wx order");
			first = false;
			previous = bounds;
			geometry << name << '\t' << bounds.x1 << '\t' << bounds.y1 << '\t' << bounds.Width() << '\t' << bounds.Height() << '\n';
			Require(dynamic_cast<GuiLabel *>(control->GetTooltipControl()), "Video help is not a themed XML label");
		}
		aegisub::gacui::smoke::CaptureWindow(*window, "video-panel-initial.bmp");
		auto const hover_bounds = view.autoscroll->GetBoundsComposition()->GetGlobalBounds();
		io->Run(vl::WString(L"!MouseMove:") + vl::itow((hover_bounds.x1 + hover_bounds.x2) / 2) + L"," + vl::itow((hover_bounds.y1 + hover_bounds.y2) / 2));
		auto const hover_deadline = Clock::now() + std::chrono::seconds(2);
		while (GetApplication()->GetTooltipOwner() != view.autoscroll && Clock::now() < hover_deadline) {
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			std::this_thread::sleep_for(std::chrono::milliseconds(25));
		}
		GuiTooltip *video_tooltip = nullptr;
		for (auto *candidate : GetApplication()->GetWindows())
			if (auto *popup = dynamic_cast<GuiTooltip *>(candidate); popup && popup->GetTemporaryContentControl() == view.autoscroll->GetTooltipControl())
				video_tooltip = popup;
		Require(video_tooltip && video_tooltip->GetOpening() && GetApplication()->GetTooltipOwner() == view.autoscroll, "Native video hover did not show its own help");
		for (int phase = 0; phase < 6; ++phase) {
			window->ForceCalculateSizeImmediately();
			video_tooltip->ForceCalculateSizeImmediately();
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			std::this_thread::sleep_for(std::chrono::milliseconds(25));
		}
		auto const tooltip_size = video_tooltip->GetClientSize();
		auto const tooltip_minimum = view.autoscroll->GetTooltipControl()->GetBoundsComposition()->GetCachedMinSize();
		Require(tooltip_size == ExpectedTooltipSize(*video_tooltip, tooltip_minimum.y) && tooltip_size.y < 80,
				"Video help did not fit its normally wrapped themed label");
		aegisub::gacui::smoke::CaptureWindow(*video_tooltip, "video-panel-tooltip.bmp");
		view.autoscroll->CloseTooltip();
		io->Run(L"!MouseMove:1,1");
		auto const secondary_enabled = OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool();
		auto& secondary = workspace->SecondarySubtitles();
		auto restore_secondary = agi::make_scope_exit([&] {
			secondary.Publish(nullptr);
			OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(secondary_enabled);
		});
		auto secondary_source = std::make_shared<SubtitleDocument>();
		secondary_source->Load("workspace.ass");
		OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(false);
		secondary.Publish(secondary_source);
		auto const primary_path = workspace->Video().Snapshot().path;
		auto const primary_generation = workspace->Video().Snapshot().source_generation;
		auto const primary_open = workspace->Video().Snapshot().open_revision;
		auto const primary_frame = workspace->Video().Snapshot().displayed_frame;
		auto const primary_body = FromGac(workspace->Editor().GetTextEditor()->GetText());
		auto const primary_undo = document.CanUndo(), primary_redo = document.CanRedo();
		auto const secondary_deadline = Clock::now() + std::chrono::seconds(20);
		auto require_secondary_draw = [&] {
			auto ready = [&] {
				auto const drawn = workspace->Video().DebugSurfaceSnapshot();
				return secondary.IsCurrentFrameDrawn() && drawn.visible && drawn.drawn_frame_number == primary_frame && drawn.drawn_revision == drawn.upload_revision;
			};
			while (!ready()) {
				Require(Clock::now() < secondary_deadline, "Secondary toolbar visibility did not reach its actual drawn identity before the deadline");
				queue.Flush();
				window->ForceCalculateSizeImmediately();
				aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
				GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
			auto const state = secondary.Snapshot();
			auto const drawn = workspace->Video().DebugSurfaceSnapshot();
			Require(OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool() && view.secondary_subtitles->GetSelected() && layout->GetSecondaryMount()->GetVisible() &&
						secondary.Document() == secondary_source.get() && secondary.Document() != &document &&
						state.drawn_video_source_generation == primary_generation && state.drawn_video_open_revision == primary_open && state.video.displayed_frame == primary_frame &&
						workspace->Video().Snapshot().path == primary_path && workspace->Video().Snapshot().source_generation == primary_generation &&
						workspace->Video().Snapshot().open_revision == primary_open && workspace->Video().Snapshot().displayed_frame == primary_frame &&
						drawn.drawn_frame_number == primary_frame && drawn.drawn_revision == drawn.upload_revision && !drawn.failed &&
						document.Revision() == revision && document.SelectedRows() == selected && document.CanUndo() == primary_undo && document.CanRedo() == primary_redo &&
						FromGac(workspace->Editor().GetTextEditor()->GetText()) == primary_body,
					"Secondary toolbar show changed the primary owner or acknowledged a mismatched secondary/main drawn frame");
		};
		NativeToolbarClick(view.secondary_subtitles);
		require_secondary_draw();
		aegisub::gacui::smoke::CaptureWindow(*window, "video-panel-secondary-visible.bmp");
		NativeToolbarClick(view.secondary_subtitles);
		Require(!OPT_GET("Video/Secondary Subtitles/Enabled")->GetBool() && !view.secondary_subtitles->GetSelected() &&
					!layout->GetSecondaryMount()->GetVisible() && !secondary.IsCurrentFrameDrawn() && document.Revision() == revision,
				"Secondary toolbar hide retained a visible or drawn strip or modified the primary document");
		NativeToolbarClick(view.secondary_subtitles);
		require_secondary_draw();
		secondary.Publish(nullptr);
		OPT_SET("Video/Secondary Subtitles/Enabled")->SetBool(secondary_enabled);
		Require(!layout->GetSecondaryMount()->GetVisible() && !secondary.Document(), "Secondary toolbar fixture cleanup retained its source or mount");
		NativeToolbarClick(view.play);
		Require(workspace->Playback().Snapshot().phase != aegisub::gacui::PlaybackPhase::Stopped, "Native video Play did not start transport");
		Require(window->GetGraphicsHost()->SetFocus(view.frame_number->GetFocusableComposition()), "Could not focus video frame input");
		auto before = workspace->Video().DebugAcceptedFrameCount();
		io->Run(L"!KeyPress:Ctrl+A");
		io->Run(L"!Type:10");
		io->Run(L"!KeyPress:Enter");
		WaitFrame(before, 10);
		Require(FromGac(view.frame_number->GetText()) == "10" && FromGac(view.frame_time->GetText()) == "0:00:00.400" &&
					FromGac(view.relative_time->GetText()) == "+400ms; -590ms; 990ms",
				"Native frame Enter did not seek and update both time fields");
		Require(workspace->Playback().Snapshot().phase == aegisub::gacui::PlaybackPhase::Stopped, "Frame entry did not stop playback before seeking");
		before = workspace->Video().DebugAcceptedFrameCount();
		io->Run(L"!KeyPress:Up");
		WaitFrame(before, 11);
		Require(FromGac(view.frame_number->GetText()) == "11", "Native frame arrow did not step the video");
		view.zoom->SetSelectedIndex(3);
		auto const half_pixels = Capture();
		auto const half = workspace->Video().DebugSurfaceSnapshot();
		Require(half.viewport.width == 160 && half.viewport.height == 90 && LitPixels(half_pixels) > 10,
				"50 percent zoom did not scale the actual rendered video and subtitles");
		aegisub::gacui::smoke::CaptureWindow(*window, "video-panel-half-zoom.bmp");
		Require(document.Revision() == revision && document.SelectedRows() == selected && errors.empty(), "Frame/zoom controls changed the document or selection");
		NativeToolbarClick(view.autoscroll);
		Require(!OPT_GET("Video/Subtitle Sync")->GetBool() && !view.autoscroll->GetSelected(), "Video autoscroll did not publish its shared option");
		auto *grid = workspace->Editor().GetGrid();
		GuiItemMouseEventArgs row_event(grid->GetBoundsComposition());
		row_event.itemIndex = 1;
		row_event.left = true;
		grid->ItemLeftButtonDown.Execute(row_event);
		queue.Flush();
		Require(document.ActiveRow() == 1 && workspace->Video().Snapshot().requested_frame == 11 &&
					FromGac(view.relative_time->GetText()) == "-560ms; -2360ms; 1800ms",
				"Disabled autoscroll still sought or failed to refresh active-line relative time");
		NativeToolbarClick(view.autoscroll);
		Require(OPT_GET("Video/Subtitle Sync")->GetBool() && view.autoscroll->GetSelected(), "Video autoscroll did not restore its shared option");
		before = workspace->Video().DebugAcceptedFrameCount();
		GuiItemMouseEventArgs first_row_event(grid->GetBoundsComposition());
		first_row_event.itemIndex = 0;
		first_row_event.left = true;
		grid->ItemLeftButtonDown.Execute(first_row_event);
		WaitFrame(before, 0);
		Require(document.ActiveText() == InitialText && !document.IsModified(), "Autoscroll/selection commands changed subtitle content");
		auto const revision_after_selection = document.Revision();
		view.zoom->SetSelectedIndex(zoom_index);
		before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(before, 0);
		auto const restored = Capture();
		if (restored != initial_pixels || document.Revision() != revision_after_selection || document.SelectedRows() != selected || !errors.empty()) {
			report << "video_restore pixels_equal=" << (restored == initial_pixels) << " revision=" << document.Revision()
				   << " original_revision=" << revision_after_selection << " selection_equal=" << (document.SelectedRows() == selected)
				   << " errors=" << errors.size() << " zoom=" << view.zoom->GetSelectedIndex() << " frame=" << workspace->Video().Snapshot().displayed_frame << '\n'
				   << std::flush;
			aegisub::gacui::smoke::CaptureWindow(*window, "video-panel-restore-failed.bmp");
		}
		Require(restored == initial_pixels && document.Revision() == revision_after_selection && document.SelectedRows() == selected && errors.empty(),
				"Video frame/zoom controls changed the document or failed to restore the original render");
		auto const original_size = window->GetClientSize();
		auto const original_width = layout->GetMediaTable()->GetColumnOption(0).absolute;
		window->SetClientSize(Size(1400, original_size.y));
		window->ForceCalculateSizeImmediately();
		layout->GetMediaTable()->SetColumnOption(0, GuiCellOption::AbsoluteOption(620));
		window->ForceCalculateSizeImmediately();
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		auto const toolbar_y = view.play->GetBoundsComposition()->GetGlobalBounds().y1;
		Require(view.zoom->GetBoundsComposition()->GetGlobalBounds().y1 == toolbar_y,
				"Wide video pane did not keep the wx controls in one row");
		aegisub::gacui::smoke::CaptureWindow(*window, "video-panel-wide.bmp");
		RequireVisualRail(*window, 0, "wide-standard");
		layout->GetMediaTable()->SetColumnOption(0, GuiCellOption::AbsoluteOption(original_width));
		window->SetClientSize(original_size);
		Require(Capture() == initial_pixels, "Returning from wide video layout did not restore the retained frame");
		auto const visual_revision = document.Revision();
		auto const visual_had_undo = document.CanUndo();
		auto& visual_editor = workspace->Editor();
		auto const hide_overrides = OPT_GET("Subtitle/Grid/Hide Overrides")->GetInt();
		auto restore_tags = agi::make_scope_exit([&] { OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(hide_overrides); });
		OPT_SET("Subtitle/Grid/Hide Overrides")->SetInt(0);
		auto require_visual_ui = [&](int row, std::string const& expected, std::string const& stage) {
			auto const body = FromGac(visual_editor.GetTextEditor()->GetText());
			auto *realized = visual_editor.GetGrid()->GetArranger()->GetVisibleStyle(row);
			std::vector<GuiGraphicsComposition *> pending;
			if (realized)
				pending.push_back(realized);
			std::vector<std::string> labels;
			bool found = false;
			while (!pending.empty()) {
				auto *node = pending.back();
				pending.pop_back();
				if (auto label = node->GetOwnedElement().Cast<elements::GuiSolidLabelElement>()) {
					auto value = FromGac(label->GetText());
					found = found || value == expected;
					labels.push_back(std::move(value));
				}
				for (auto *child : node->Children())
					pending.push_back(child);
			}
			std::ofstream trace("video-panel-visual-ui.tsv", std::ios::app);
			trace << stage << "\trow=" << row << "\tactive=" << document.ActiveRow() << "\trevision=" << document.Revision()
				  << "\texpected=" << expected << "\tmodel=" << document.ActiveText() << "\tbody=" << body << "\terrors=" << errors.size();
			if (!errors.empty())
				trace << "\tlast-error=" << errors.back();
			for (auto const& label : labels)
				trace << "\tlabel=" << label;
			trace << '\n'
				  << std::flush;
			Require(body == expected, stage + ": actual edit-box body differs from the independently expected visual-edit text");
			Require(realized != nullptr, stage + ": subtitle grid row is not actually realized");
			Require(found, stage + ": realized subtitle grid text did not refresh with the visual edit");
		};
		std::ofstream visual_trace{"video-panel-visual-toolbar.tsv"};
		visual_trace << "stage\tmode\tmove_enabled\tpending\trevision\tframe_revision\n";
		for (std::size_t mode : {1u, 2u, 0u, 1u}) {
			Require(view.visual_tools[mode] && view.visual_tools[mode]->GetEnabled(), "Compiled XML visual-tool button is missing or disabled for loaded media");
			NativeToolbarClick(view.visual_tools[mode]);
			Require(workspace->Video().GetVisualTool() == ExpectedVisualToolbarModes[mode], "Native XML toolbar click did not select the requested visual mode");
			for (std::size_t index = 0; index < view.visual_tools.size(); ++index)
				Require(view.visual_tools[index]->GetSelected() == (index == mode), "XML visual-tool buttons did not keep mutually exclusive selected state");
			if (mode != 1)
				Require(!view.visual_move->GetEnabled(), "Non-Drag XML mode enabled the move/position toggle");
			RequireVisualRail(*window, mode, "narrow-mode-" + std::to_string(mode));
			aegisub::gacui::smoke::CaptureWindow(*window, "video-panel-visual-mode-" + std::to_string(mode) + ".bmp");
			auto const ready_deadline = Clock::now() + std::chrono::seconds(5);
			while (mode == 1 && !view.visual_move->GetEnabled()) {
				Require(Clock::now() < ready_deadline, "XML Drag mode never enabled move/position after its actual snapshot was drawn");
				queue.Flush();
				aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
				GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			}
			visual_trace << "mode-ready\t" << mode << '\t' << view.visual_move->GetEnabled() << '\t' << workspace->Video().DebugVisualInteractionPending()
						 << '\t' << document.Revision() << '\t' << workspace->Video().Snapshot().frame_revision << '\n'
						 << std::flush;
		}
		Require(document.Revision() == visual_revision && document.ActiveText() == InitialText && document.SelectedRows() == selected,
				"Selecting visual-tool modes changed subtitle content/history or row selection");
		auto before_toggle = workspace->Video().DebugAcceptedFrameCount();
		NativeToolbarClick(view.visual_move);
		visual_trace << "toggle-click\t1\t" << view.visual_move->GetEnabled() << '\t' << workspace->Video().DebugVisualInteractionPending()
					 << '\t' << document.Revision() << '\t' << workspace->Video().Snapshot().frame_revision << '\n'
					 << std::flush;
		Require(document.Revision() == visual_revision + 1 && document.ActiveText().find("\\move(30,35,30,35,") != std::string::npos &&
					document.ActiveText().find("\\pos(") == std::string::npos && document.SelectedRows() == selected,
				"One native click of the enabled XML move toggle did not synchronously replace position with a timed move in one transaction");
		require_visual_ui(0, document.ActiveText(), "visual-toggle");
		WaitFrame(before_toggle, 0);
		Require(view.visual_move->GetSelected(), "The Drag position/move subtool did not reflect the committed move mode");
		RequireVisualRail(*window, 1, "narrow-move");
		aegisub::gacui::smoke::CaptureWindow(*window, "video-panel-visual-move.bmp");
		auto const before_undo = workspace->Video().DebugAcceptedFrameCount();
		Require(window->GetGraphicsHost()->SetFocus(visual_editor.GetTextEditor()->GetFocusableComposition()), "Could not focus the real edit box for native Undo");
		io->Run(L"!KeyPress:Ctrl+Z");
		Require(document.ActiveText() == InitialText && document.CanUndo() == visual_had_undo,
				"One native Undo did not reverse the XML move toggle and restore its original history boundary");
		require_visual_ui(0, InitialText, "visual-toggle-undo");
		visual_trace << "undo-applied\t1\t" << view.visual_move->GetEnabled() << '\t' << workspace->Video().DebugVisualInteractionPending()
					 << '\t' << document.Revision() << '\t' << workspace->Video().Snapshot().frame_revision << '\n'
					 << std::flush;
		WaitFrame(before_undo, 0);
		Require(!view.visual_move->GetSelected(), "Undo did not restore the Drag position/move subtool's position mode");
		NativeToolbarClick(view.visual_tools[0]);
		Require(workspace->Video().GetVisualTool() == VideoVisualTool::Cross && !view.visual_move->GetEnabled() &&
					document.SelectedRows() == selected && Capture() == initial_pixels,
				"Restoring Standard/Cross after XML visual-tool verification did not restore the original video, selection, and toggle guard");
		Pass("WorkspaceNativeXmlVisualToolsSelectModesToggleMoveAndUndo");
		NativeToolbarClick(view.visual_tools[1]);
		auto const before_second_frame = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(25);
		WaitFrame(before_second_frame, 25);
		Capture();
		Require(document.ActiveRow() == 0, "Seeking to the second line unexpectedly changed the active document row");
		auto visual_point = [&](double x, double y) {
			auto const surface = workspace->Video().DebugSurfaceSnapshot();
			auto const area = view.display->GetBoundsComposition()->GetCachedClientArea();
			auto const bounds = view.display->GetBoundsComposition()->GetGlobalBounds();
			return Point(bounds.x1 + static_cast<vl::vint>(std::lround((surface.viewport.x + x * surface.viewport.width / 320.0) * area.Width() / surface.width)),
						 bounds.y1 + static_cast<vl::vint>(std::lround((surface.height - surface.viewport.y - surface.viewport.height + y * surface.viewport.height / 180.0) * area.Height() / surface.height)));
		};
		auto visual_mouse = [&](wchar_t const *action, Point point) {
			io->Run(vl::WString(action) + vl::itow(point.x) + L"," + vl::itow(point.y));
		};
		auto const second_raw = std::string(R"({\an7\pos(30,110)\fs36\c&H00FF00&}WWW)");
		auto const second_text = std::string(R"({\an7\fs36\c&H00FF00&\pos(30,110)}WWW)");
		auto const selection_had_undo = document.CanUndo();
		auto const selection_modified = document.IsModified();
		Require(std::next(document.ReadOnlyFile()->Events.begin())->Text.get() == second_raw,
				"Visual row-selection fixture did not preserve its original mixed-tag ordering");
		visual_mouse(L"!MouseMove:", visual_point(30, 110));
		visual_mouse(L"!LeftClick:", visual_point(30, 110));
		Require(document.ActiveRow() == 1 && document.SelectedRows() == std::vector<int>{1}, "Clicking the visible second video feature did not select its actual subtitle row");
		require_visual_ui(1, second_text, "visual-select-second-row");
		Require(window->GetGraphicsHost()->SetFocus(visual_editor.GetTextEditor()->GetFocusableComposition()), "Could not focus the visually selected row's actual edit box");
		io->Run(L"!KeyPress:Ctrl+End");
		io->Run(L"!Type:!");
		Require(document.ActiveText() == second_text + "!" && document.ReadOnlyFile()->Events.front().Text.get() == InitialText,
				"Typing after a visual row selection overwrote another row or reused the previous row's stale text");
		require_visual_ui(1, second_text + "!", "visual-selected-row-typing");
		aegisub::gacui::smoke::CaptureWindow(*window, "video-panel-visual-selection-editor.bmp");
		io->Run(L"!KeyPress:Ctrl+Z");
		Require(document.ActiveText() == second_text, "Native Undo did not restore typing in the visually selected row");
		require_visual_ui(1, second_text, "visual-selected-row-typing-undo");
		io->Run(L"!KeyPress:Ctrl+Z");
		Require(document.ReadOnlyFile()->Events.front().Text.get() == InitialText &&
					std::next(document.ReadOnlyFile()->Events.begin())->Text.get() == second_raw &&
					document.CanUndo() == selection_had_undo && document.IsModified() == selection_modified,
				"One additional native Undo did not restore the exact mixed-tag text and checkpoint before visual selection normalization");
		NativeGridSelectRow(0);
		queue.Until([&] { return workspace->Video().Snapshot().displayed_frame == 0 && !workspace->Video().Snapshot().frame_pending; });
		Capture();
		auto const draft_revision = document.Revision();
		Require(visual_editor.SetTimingDraft(100, 800), "Could not prepare a real staged timing input for visual-tool refusal");
		auto const draft_start = visual_editor.GetStartEditor()->GetText();
		auto const draft_end = visual_editor.GetEndEditor()->GetText();
		visual_mouse(L"!LeftDown:", visual_point(30, 35));
		visual_mouse(L"!MouseMove:", visual_point(45, 45));
		visual_mouse(L"!LeftUp:", visual_point(45, 45));
		Require(visual_editor.HasDraft() && visual_editor.GetStartEditor()->GetText() == draft_start && visual_editor.GetEndEditor()->GetText() == draft_end &&
					document.Revision() == draft_revision && document.ActiveText() == InitialText && document.SelectedRows() == selected,
				"Visual pointer input consumed staged timing, changed its document, or discarded its selection");
		visual_editor.DiscardDraft();
		auto const before_actor_frame = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(25);
		WaitFrame(before_actor_frame, 25);
		Capture();
		auto *actor = visual_editor.GetActorEditor();
		auto const original_actor = actor->GetText();
		auto const metadata_revision = document.Revision();
		auto const metadata_undo = document.CanUndo();
		auto const metadata_redo = document.CanRedo();
		Require(window->GetGraphicsHost()->SetFocus(actor->GetFocusableComposition()), "Could not focus the actual Actor editor");
		io->Run(L"!KeyPress:Ctrl+A");
		io->Run(L"!Type:Uncommitted visual actor");
		Require(actor->GetText() == L"Uncommitted visual actor" && !visual_editor.CanVisualEditInput() && !view.visual_move->GetEnabled(),
				"A pending Actor edit did not immediately disable visual editing and the XML move toggle");
		visual_mouse(L"!MouseMove:", visual_point(30, 110));
		visual_mouse(L"!LeftClick:", visual_point(30, 110));
		NativeToolbarClick(view.visual_move);
		Require(document.ActiveRow() == 0 && document.SelectedRows() == selected && document.Revision() == metadata_revision &&
					document.CanUndo() == metadata_undo && document.CanRedo() == metadata_redo && document.ActiveText() == InitialText &&
					actor->GetText() == L"Uncommitted visual actor" && ToGac(document.ActiveLine()->Actor.get()) == original_actor,
				"Visual selection or toggle committed, discarded, or redirected pending Actor input");
		aegisub::gacui::smoke::CaptureWindow(*window, "video-panel-visual-pending-actor.bmp");
		Require(window->GetGraphicsHost()->SetFocus(actor->GetFocusableComposition()), "Could not restore focus to pending Actor input");
		io->Run(L"!KeyPress:Ctrl+A");
		io->Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_BACK));
		if (original_actor.Length())
			io->Run(vl::WString(L"!Type:") + original_actor);
		Require(actor->GetText() == original_actor && visual_editor.CanVisualEditInput() && document.Revision() == metadata_revision,
				"Restoring Actor input did not restore visual edit readiness without changing history");
		auto *duration = visual_editor.GetDurationEditor();
		auto const original_duration = duration->GetText();
		auto const original_start_ms = document.ActiveLine()->Start.GetMillisecond();
		auto const original_end_ms = document.ActiveLine()->End.GetMillisecond();
		Require(window->GetGraphicsHost()->SetFocus(duration->GetFocusableComposition()), "Could not focus the actual Duration editor");
		io->Run(L"!KeyPress:Ctrl+A");
		io->Run(L"!Type:0:00:01.50");
		Require(duration->GetText() == L"0:00:01.50" && duration->GetText() != original_duration && !visual_editor.CanVisualEditInput() && !view.visual_move->GetEnabled(),
				"A non-Enter Duration edit did not disable visual editing and the move toggle");
		visual_mouse(L"!LeftClick:", visual_point(30, 110));
		Require(document.ActiveRow() == 0 && document.SelectedRows() == selected && document.Revision() == metadata_revision &&
					document.CanUndo() == metadata_undo && document.CanRedo() == metadata_redo && document.ActiveLine()->Start.GetMillisecond() == original_start_ms &&
					document.ActiveLine()->End.GetMillisecond() == original_end_ms && duration->GetText() == L"0:00:01.50",
				"Visual input consumed the pending Duration or changed its model, selection, or history");
		aegisub::gacui::smoke::CaptureWindow(*window, "video-panel-visual-pending-duration.bmp");
		Require(window->GetGraphicsHost()->SetFocus(duration->GetFocusableComposition()), "Could not restore focus to pending Duration input");
		io->Run(L"!KeyPress:Ctrl+A");
		io->Run(vl::WString(L"!Type:") + original_duration);
		Require(duration->GetText() == original_duration && visual_editor.CanVisualEditInput() && view.visual_move->GetEnabled() && document.Revision() == metadata_revision,
				"Restoring canonical Duration did not reenable visual editing without a commit");
		auto const before_actor_restore = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(before_actor_restore, 0);
		NativeToolbarClick(view.visual_tools[0]);
		Require(Capture() == initial_pixels && !visual_editor.HasDraft() && document.ActiveText() == InitialText,
				"Visual integration checks did not restore the original editor, frame, and draft state");
		Pass("WorkspaceVisualToolsSynchronizeEditorGridSelectionAndPreserveDraft");
	}

	void VideoInputInteraction() {
		auto const view = layout->GetVideoPanelView();
		auto const revision = document.Revision();
		auto const selected = document.SelectedRows();
		auto native_click = [this](GuiControl *control) {
			window->ForceCalculateSizeImmediately();
			auto bounds = control->GetBoundsComposition()->GetGlobalBounds();
			Require(control->GetVisuallyEnabled() && bounds.Width() > 0 && bounds.Height() > 0, "Native video input addressed an unavailable control");
			io->Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		};
		auto type = [&](GuiSinglelineTextBox *control, wchar_t const *text, bool enter) {
			native_click(control);
			io->Run(L"!KeyPress:Ctrl+A");
			io->Run(vl::WString(L"!Type:") + text);
			if (enter)
				io->Run(L"!KeyPress:Enter");
		};
		type(view.frame_number, L"20", false);
		auto before = workspace->Video().DebugAcceptedFrameCount();
		NativeToolbarClick(view.frame_up);
		WaitFrame(before, 21);
		Require(FromGac(view.frame_number->GetText()) == "21", "Mouse frame-up discarded its typed target before stepping");
		type(view.frame_number, L"25", false);
		before = workspace->Video().DebugAcceptedFrameCount();
		native_click(view.frame_time);
		queue.Flush();
		Require(FromGac(view.frame_number->GetText()) == "21" && workspace->Video().DebugAcceptedFrameCount() == before,
				"Frame focus loss committed an unfinished draft instead of restoring the presented frame");
		before = workspace->Video().DebugAcceptedFrameCount();
		type(view.frame_number, L"9999999", true);
		WaitFrame(before, 74);
		Require(FromGac(view.frame_number->GetText()) == "74", "Frame Enter did not clamp to the final frame");
		before = workspace->Video().DebugAcceptedFrameCount();
		NativeToolbarClick(view.frame_down);
		WaitFrame(before, 73);
		before = workspace->Video().DebugAcceptedFrameCount();
		type(view.frame_number, L"-5", true);
		WaitFrame(before, 0);
		Require(FromGac(view.frame_number->GetText()) == "0", "Negative frame input did not clamp to frame zero");
		auto viewport = [&] {
			auto pixels = Capture();
			return std::pair{workspace->Video().DebugSurfaceSnapshot().viewport, std::move(pixels)};
		};
		type(view.zoom_editor, L"130%", false);
		Require(!view.zoom->GetSubMenuOpening(), "Clicking the editable zoom text opened the preset popup");
		native_click(view.frame_time);
		auto pending = viewport();
		Require(pending.first.width == 320 && pending.first.height == 180, "Zoom focus loss applied text without Enter");
		native_click(view.zoom_editor);
		io->Run(L"!KeyPress:Enter");
		auto custom = viewport();
		Require(custom.first.width == 416 && custom.first.height == 234 && LitPixels(custom.second) > 100,
				"Typed 130 percent zoom did not reach the actual video and subtitle renderer");
		aegisub::gacui::smoke::CaptureWindow(*window, "video-input-custom-zoom.bmp");
		for (auto text : {L"invalid%", L"0%", L"1e300%"}) {
			type(view.zoom_editor, text, true);
			auto rejected = viewport();
			Require(rejected.first.width == 416 && rejected.first.height == 234 && rejected.second == custom.second && errors.empty(),
					"Invalid or unsupported zoom altered the retained renderer or reported a terminal error");
		}
		type(view.zoom_editor, L"95", true);
		auto plain = viewport();
		Require(plain.first.width == 304 && plain.first.height == 171, "Zoom required a percent suffix that wx does not require");
		type(view.zoom_editor, L"1%", true);
		auto minimum = viewport();
		Require(minimum.first.width == 40 && minimum.first.height == 23, "Typed zoom did not clamp to 12.5 percent with independently rounded dimensions");
		type(view.zoom_editor, L"350%", true);
		auto above_presets = viewport();
		Require(above_presets.first.width == 1120 && above_presets.first.height == 630, "Typed zoom was capped at the preset list maximum");
		window->ForceCalculateSizeImmediately();
		auto const zoom_bounds = view.zoom->GetBoundsComposition()->GetGlobalBounds();
		io->Run(vl::WString(L"!LeftClick:") + vl::itow(zoom_bounds.x2 - 6) + L"," + vl::itow((zoom_bounds.y1 + zoom_bounds.y2) / 2));
		Require(view.zoom->GetSubMenuOpening(), "Zoom arrow did not open the retained preset list");
		view.zoom->GetSubMenu()->ForceCalculateSizeImmediately();
		std::ofstream focus_trace("video-input-popup-focus.tsv");
		auto record_zoom_focus = [&](char const *phase) {
			auto *focused = window->GetGraphicsHost()->GetFocusedComposition();
			focus_trace << "zoom_focus phase=" << phase << " combo_focusable=" << static_cast<void *>(view.zoom->GetFocusableComposition())
						<< " focus=" << static_cast<void *>(focused) << " editor_focusable=" << static_cast<void *>(view.zoom_editor->GetFocusableComposition())
						<< " popup_focus=" << static_cast<void *>(view.zoom->GetSubMenu()->GetGraphicsHost()->GetFocusedComposition())
						<< " list_index=" << view.zoom_items->GetSelectedItemIndex() << " selected=" << view.zoom->GetSelectedIndex()
						<< " open=" << view.zoom->GetSubMenuOpening() << " text=" << FromGac(view.zoom_editor->GetText()) << '\n'
						<< std::flush;
		};
		record_zoom_focus("opened");
		io->Run(L"!KeyPress:Home");
		record_zoom_focus("home");
		for (int step = 0; step < 3; ++step)
			io->Run(L"!KeyPress:Down");
		io->Run(L"!KeyPress:Enter");
		record_zoom_focus("enter");
		auto *popup_native = view.zoom->GetSubMenu()->GetNativeWindow();
		Require(popup_native, "Zoom preset popup lost its native window before closing");
		auto const popup_handle = windows::GetWindowsForm(popup_native)->GetWindowHandle();
		auto const close_deadline = Clock::now() + std::chrono::seconds(2);
		while (view.zoom->GetSubMenuOpening() && Clock::now() < close_deadline) {
			MSG message{};
			if (PeekMessageW(&message, popup_handle, WM_CLOSE, WM_CLOSE, PM_REMOVE))
				DispatchMessageW(&message);
			else
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
		}
		record_zoom_focus("closed");
		if (view.zoom->GetSubMenuOpening())
			aegisub::gacui::smoke::CaptureWindow(*view.zoom->GetSubMenu(), "video-input-popup-failed.bmp");
		Require(!view.zoom->GetSubMenuOpening(), "Preset Enter did not close the zoom popup");
		auto preset = viewport();
		Require(preset.first.width == 160 && preset.first.height == 90 && FromGac(view.zoom_editor->GetText()) == "50%",
				"A preset selection did not replace a custom zoom and synchronize editable text");
		type(view.zoom_editor, L"100%", true);
		Require(Capture() == initial_pixels && document.Revision() == revision && document.SelectedRows() == selected && errors.empty(),
				"Video input interactions changed subtitles or failed to restore the initial rendered frame");
		aegisub::gacui::smoke::CaptureWindow(*window, "video-input-restored.bmp");
	}

	void NativeTrackChoiceInteraction() {
		auto const revision = document.Revision();
		auto const selected = document.SelectedRows();
		auto const active = document.ActiveRow(), anchor = document.AnchorRow();
		auto const modified = document.IsModified(), undo = document.CanUndo(), redo = document.CanRedo();
		auto owner_handle = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		auto *restore_focus = workspace->Editor().GetTextEditor()->GetFocusableComposition();
		auto unchanged_document = [&] {
			Require(document.Revision() == revision && document.SelectedRows() == selected && document.ActiveRow() == active &&
						document.AnchorRow() == anchor && document.IsModified() == modified && document.CanUndo() == undo && document.CanRedo() == redo && errors.empty(),
					"Track interaction changed the subtitle document, selection or history, or reported an unexpected error");
		};
		auto make_request = [](int count, int default_choice) {
			agi::SingleChoiceInteractionRequest request;
			request.title = "Select a video track";
			request.message = "Choose a video track to open:";
			request.default_choice = default_choice;
			request.request_id = "track_choice.video";
			for (int index = 0; index < count; ++index)
				request.choices.push_back("Track " + std::to_string(index + 1) + " — 中文 / 日本語 / café");
			return request;
		};
		auto contained = [](aegisub::gacui::SingleChoiceDialog& dialog) {
			auto const client = dialog.GetWindow()->GetContainerComposition()->GetGlobalBounds();
			auto const list = dialog.GetChoices()->GetBoundsComposition()->GetGlobalBounds();
			auto const accept = dialog.GetAcceptButton()->GetBoundsComposition()->GetGlobalBounds();
			auto const cancel = dialog.GetCancelButton()->GetBoundsComposition()->GetGlobalBounds();
			auto inside = [&](Rect bounds) {
				return bounds.Width() > 0 && bounds.Height() > 0 && bounds.x1 >= client.x1 && bounds.y1 >= client.y1 && bounds.x2 <= client.x2 && bounds.y2 <= client.y2;
			};
			Require(inside(list) && inside(accept) && inside(cancel) && list.y2 <= accept.y1 && list.y2 <= cancel.y1 && accept.x2 <= cancel.x1,
					"Track choice list or footer is clipped or overlaps another active control");
		};
		std::ofstream scroll_trace("track-choice-scroll-state.tsv");
		scroll_trace << "phase\tselection\tview-top\tview-bottom\ttotal-height\trow-top\trow-bottom\tviewport-top\tviewport-bottom\n";
		enum class ScrollPosition : std::uint8_t { Visible,
												   Top,
												   Bottom };
		auto scroll_state = [&](aegisub::gacui::SingleChoiceDialog& dialog, char const *phase, int selection, ScrollPosition position, bool clipped_caption = false) {
			dialog.GetWindow()->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*dialog.GetWindow());
			auto *list = dialog.GetChoices();
			auto const view = list->GetViewBounds();
			auto const total = list->GetArranger()->GetTotalSize();
			auto *style = list->GetArranger()->GetVisibleStyle(selection);
			Require(style, "Selected scroll-list track has no rendered item bounds");
			auto const row = style->GetGlobalBounds();
			auto const viewport = list->GetContainerComposition()->GetGlobalBounds();
			scroll_trace << phase << '\t' << list->GetSelectedItemIndex() << '\t' << view.y1 << '\t' << view.y2 << '\t' << total.y
						 << '\t' << row.y1 << '\t' << row.y2 << '\t' << viewport.y1 << '\t' << viewport.y2 << '\n'
						 << std::flush;
			Require(list->GetSelectedItemIndex() == selection && view.Height() > 0 && view.Height() < total.y && list->GetVerticalScroll()->GetEnabled() &&
						row.Width() > 0 && row.Height() > 0 && row.y1 >= viewport.y1 && row.y2 <= viewport.y2 &&
						(clipped_caption ? row.x1 <= viewport.x1 && row.x2 >= viewport.x2 : row.x1 >= viewport.x1 && row.x2 <= viewport.x2),
					"Native list navigation lost its selected row or did not keep it fully inside the scrolling viewport");
			Require(position == ScrollPosition::Visible || (position == ScrollPosition::Bottom ? view.y1 > 0 && view.y2 == total.y && list->GetVerticalScroll()->GetPosition() == list->GetVerticalScroll()->GetMaxPosition() : view.y1 == 0),
					"Native list navigation did not reach the requested real scroll endpoint");
			contained(dialog);
		};
		auto begin = [&](int count, int default_choice) {
			Require(window->GetGraphicsHost()->SetFocus(restore_focus), "Could not establish track-dialog return focus");
			choice_scenario->Arm(make_request(count, default_choice));
			dialogs->open_path = "workspace.y4m";
			Click(VideoAction::Open);
			queue.Until([&] { auto *dialog = workspace->Video().GetChoiceDialog(); return dialog && dialog->IsOpen(); });
			queue.Flush();
			auto *dialog = workspace->Video().GetChoiceDialog();
			dialog->GetWindow()->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*dialog->GetWindow());
			std::ofstream layout_trace("track-choice-layout.tsv", std::ios::app);
			auto const client = dialog->GetWindow()->GetClientSize();
			auto const view_bounds = dialog->GetChoices()->GetBoundsComposition()->GetCachedBounds();
			auto const view_min = dialog->GetChoices()->GetBoundsComposition()->GetCachedMinSize();
			auto const container_min = dialog->GetWindow()->GetContainerComposition()->GetCachedMinSize();
			auto const total = dialog->GetChoices()->GetArranger()->GetTotalSize();
			layout_trace << count << '\t' << client.x << '\t' << client.y << '\t' << view_bounds.Width() << '\t' << view_bounds.Height()
						 << '\t' << view_min.x << '\t' << view_min.y << '\t' << container_min.x << '\t' << container_min.y << '\t' << total.x << '\t' << total.y << '\n';
			auto choice_handle = windows::GetWindowsForm(dialog->GetWindow()->GetNativeWindow())->GetWindowHandle();
			Require(!IsWindowEnabled(owner_handle) && GetWindow(choice_handle, GW_OWNER) == owner_handle,
					"Track choice is not a native owned modal window");
			Require(!workspace->Video().GetButton(VideoAction::ChooseTrack)->GetVisible(), "Modal choice retained the inline Use track button");
			Require(dialog->GetChoices()->GetItems().Count() == count && dialog->GetChoices()->GetSelectedItemIndex() == std::clamp(default_choice, 0, count - 1),
					"Track choice lost items or its clamped default selection");
			contained(*dialog);
			return dialog;
		};
		auto pump_close = [&](aegisub::gacui::SingleChoiceDialog& dialog) {
			auto popup_handle = windows::GetWindowsForm(dialog.GetWindow()->GetNativeWindow())->GetWindowHandle();
			auto const deadline = Clock::now() + std::chrono::seconds(2);
			while (!IsWindowEnabled(owner_handle) && Clock::now() < deadline) {
				MSG message{};
				if (PeekMessageW(&message, popup_handle, WM_CLOSE, WM_CLOSE, PM_REMOVE))
					DispatchMessageW(&message);
				aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
			Require(IsWindowEnabled(owner_handle), "Track dialog did not restore its native owner after closing");
		};
		auto finish_open = [&] {
			queue.Until([&] { return !workspace->Video().Snapshot().opening; });
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			Require(window->GetGraphicsHost()->GetFocusedComposition() == restore_focus, "Track dialog failed to restore the prior editor focus");
			unchanged_document();
		};
		auto *choice_small = begin(3, 1);
		Require(choice_small->GetChoices()->GetView() == TextListView::Radio, "Small wx-style track choices did not use radio presentation");
		aegisub::gacui::smoke::CaptureWindow(*choice_small->GetWindow(), "track-choice-radio.bmp");
		aegisub::gacui::smoke::OwnedKeyIo small_io(*choice_small->GetWindow());
		auto *radio_style = choice_small->GetChoices()->GetArranger()->GetVisibleStyle(0);
		Require(radio_style, "The first radio track row has no rendered item bounds");
		auto const radio_bounds = radio_style->GetGlobalBounds();
		small_io.Run(vl::WString(L"!LeftClick:") + vl::itow(radio_bounds.x1 + 10) + L"," + vl::itow((radio_bounds.y1 + radio_bounds.y2) / 2));
		queue.Flush();
		Require(choice_small->GetChoices()->GetSelectedItemIndex() == 0 && choice_small->GetChoices()->GetItems().Get(0)->GetChecked() &&
					!choice_small->GetChoices()->GetItems().Get(1)->GetChecked() && !choice_small->GetChoices()->GetItems().Get(2)->GetChecked(),
				"Native radio click did not select exactly one track");
		small_io.Run(L"!KeyPress:Down");
		small_io.Run(L"!KeyPress:Down");
		queue.Flush();
		small_io.Run(L"!KeyPress:Enter");
		pump_close(*choice_small);
		finish_open();
		Require(choice_scenario->answer == 2 && workspace->Video().Snapshot().last_open.opened, "Modal radio Enter did not deliver one selected index to the waiting real-provider open");
		auto before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(before, 0);
		Require(Capture() == initial_pixels, "Accepted track choice changed the actual YUV/subtitle render");
		auto *choice_large = begin(15, 99);
		Require(choice_large->GetChoices()->GetView() == TextListView::Text, "Long track choices did not use the scrollable list presentation");
		aegisub::gacui::smoke::CaptureWindow(*choice_large->GetWindow(), "track-choice-scroll.bmp");
		aegisub::gacui::smoke::OwnedKeyIo large_io(*choice_large->GetWindow());
		large_io.Run(L"!KeyPress:Home");
		scroll_state(*choice_large, "provider-home", 0, ScrollPosition::Top);
		large_io.Run(L"!KeyPress:End");
		scroll_state(*choice_large, "provider-end", 14, ScrollPosition::Bottom);
		aegisub::gacui::smoke::CaptureWindow(*choice_large->GetWindow(), "track-choice-scroll-end.bmp");
		large_io.Run(L"!KeyPress:Home");
		scroll_state(*choice_large, "provider-home-restored", 0, ScrollPosition::Top);
		large_io.Run(L"!KeyPress:Down");
		choice_large->GetWindow()->ForceCalculateSizeImmediately();
		auto *list_style = choice_large->GetChoices()->GetArranger()->GetVisibleStyle(1);
		Require(list_style, "The selected list track row has no rendered item bounds");
		auto const list_bounds = list_style->GetGlobalBounds();
		large_io.Run(vl::WString(L"!LeftDbClick:") + vl::itow((list_bounds.x1 + list_bounds.x2) / 2) + L"," + vl::itow((list_bounds.y1 + list_bounds.y2) / 2));
		pump_close(*choice_large);
		finish_open();
		Require(choice_scenario->answer == 1 && workspace->Video().Snapshot().last_open.opened, "Scrollable track list keyboard selection did not reach the provider");
		before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(before, 0);
		auto generation = workspace->Video().Snapshot().source_generation;
		auto accepted = workspace->Video().DebugAcceptedFrameCount();
		auto retained_pixels = Capture();
		auto retained_surface = workspace->Video().DebugSurfaceSnapshot();
		auto viewport_pixels = [](std::vector<unsigned char> const& pixels, aegisub::gacui::CompositedVideoSurfaceSnapshot const& surface) {
			Require(pixels.size() == static_cast<std::size_t>(surface.width) * surface.height * 4, "Source viewport crop used mismatched capture geometry");
			auto const viewport = surface.viewport;
			auto const top = surface.height - viewport.y - viewport.height;
			Require(viewport.width > 0 && viewport.height > 0 && viewport.x >= 0 && top >= 0 && viewport.x + viewport.width <= surface.width && top + viewport.height <= surface.height,
					"Retained source viewport is clipped or unavailable");
			std::vector<unsigned char> crop;
			crop.reserve(static_cast<std::size_t>(viewport.width) * viewport.height * 4);
			for (int row = 0; row < viewport.height; ++row) {
				auto start = (static_cast<std::size_t>(top + row) * surface.width + viewport.x) * 4;
				crop.insert(crop.end(), pixels.begin() + start, pixels.begin() + start + static_cast<std::size_t>(viewport.width) * 4);
			}
			return crop;
		};
		auto const retained_viewport = viewport_pixels(retained_pixels, retained_surface);
		auto *cancel = begin(3, 0);
		aegisub::gacui::smoke::OwnedKeyIo(*cancel->GetWindow()).Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
		pump_close(*cancel);
		finish_open();
		auto const cancel_pixels = Capture();
		auto const cancel_surface = workspace->Video().DebugSurfaceSnapshot();
		std::ofstream cancel_trace("track-choice-cancel.tsv");
		cancel_trace << "answer\tgeneration-before\tgeneration-after\taccepted-before\taccepted-after\tpixels-before\tpixels-after\twidth\theight\tframe\n"
					 << choice_scenario->answer << '\t' << generation << '\t' << workspace->Video().Snapshot().source_generation << '\t' << accepted
					 << '\t' << workspace->Video().DebugAcceptedFrameCount() << '\t' << initial_pixels.size() << '\t' << cancel_pixels.size()
					 << '\t' << cancel_surface.width << '\t' << cancel_surface.height << '\t' << workspace->Video().Snapshot().displayed_frame << '\n';
		aegisub::gacui::smoke::CaptureWindow(*window, "track-choice-cancel.bmp");
		Require(choice_scenario->answer == -1 && workspace->Video().Snapshot().source_generation == generation &&
					workspace->Video().DebugAcceptedFrameCount() == accepted && workspace->Video().Snapshot().displayed_frame == 0 &&
					viewport_pixels(cancel_pixels, cancel_surface) == retained_viewport,
				"Track Escape replaced or redrew the previously accepted media");
		begin(15, 4);
		workspace->Video().CancelOpen();
		finish_open();
		auto const pending_cancel_pixels = Capture();
		auto const pending_cancel_surface = workspace->Video().DebugSurfaceSnapshot();
		Require(IsWindowEnabled(owner_handle) && workspace->Video().Snapshot().source_generation == generation &&
					viewport_pixels(pending_cancel_pixels, pending_cancel_surface) == retained_viewport,
				"Cancelling a pending open left its modal choice or lost the accepted source");
		dialogs->open_path = "workspace.y4m";
		Click(VideoAction::Open);
		queue.Until([&] { auto const& state = workspace->Video().Snapshot(); return !state.opening && state.subtitles_ready && !state.subtitles_pending; });
		before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(before, 0);
		Require(Capture() == initial_pixels, "Successful reopen did not clear transient feedback and restore the original canvas");
		auto const direct_source = workspace->Video().Snapshot();
		auto const direct_accepted = workspace->Video().DebugAcceptedFrameCount();
		auto const direct_pixels = Capture();
		auto const direct_viewport = viewport_pixels(direct_pixels, workspace->Video().DebugSurfaceSnapshot());
		auto unchanged_source = [&] {
			auto const& state = workspace->Video().Snapshot();
			auto pixels = Capture();
			Require(state.loaded && !state.opening && state.source_generation == direct_source.source_generation && state.path == direct_source.path &&
						state.displayed_frame == direct_source.displayed_frame && workspace->Video().DebugAcceptedFrameCount() == direct_accepted &&
						viewport_pixels(pixels, workspace->Video().DebugSurfaceSnapshot()) == direct_viewport,
					"Standalone track choice changed the accepted source, frame or composited viewport");
			unchanged_document();
		};
		struct CompletionCase {
			char const *phase;
			int count;
			int default_choice;
			bool accept;
			bool long_text = false;
		};
		std::ofstream completion_trace("track-choice-completion.tsv");
		completion_trace << "phase\tcallbacks\tresult\towner-enabled\tframe\tsource-generation\n";
		std::ofstream long_trace("track-choice-long-text.tsv");
		long_trace << "phase\tselection\tclient-width\tviewport-width\tcaption-min-width\tvisible-caption-width\tmessage-min-width\tmessage-width\n";
		for (auto const& test : std::array<CompletionCase, 4>{{{.phase = "accept-last", .count = 15, .default_choice = 0, .accept = true},
															   {.phase = "reopen-cancel", .count = 15, .default_choice = 4, .accept = false},
															   {.phase = "empty-cancel", .count = 0, .default_choice = 0, .accept = false},
															   {.phase = "long-text-cancel", .count = 15, .default_choice = 4, .accept = false, .long_text = true}}}) {
			Require(window->GetGraphicsHost()->SetFocus(restore_focus), "Could not establish standalone choice return focus");
			int callbacks = 0;
			std::optional<int> result;
			{
				auto request = make_request(test.count, test.default_choice);
				if (test.long_text) {
					request.message = "Choose the video track whose language, description and edition match this project:";
					for (auto& caption : request.choices)
						caption += " — An extended video track description with original language and alternate edition details, followed by accessibility and mastering notes, ending with a horizontally reachable suffix: END OF TRACK";
				}
				aegisub::gacui::SingleChoiceDialog dialog(request, [&](std::optional<int> choice) {
					++callbacks;
					result = choice;
				});
				dialog.Show(*window);
				queue.Flush();
				dialog.GetWindow()->ForceCalculateSizeImmediately();
				aegisub::gacui::smoke::FlushOwnedWindowTasks(*dialog.GetWindow());
				auto handle = windows::GetWindowsForm(dialog.GetWindow()->GetNativeWindow())->GetWindowHandle();
				Require(dialog.IsOpen() && !IsWindowEnabled(owner_handle) && GetWindow(handle, GW_OWNER) == owner_handle && callbacks == 0 &&
							dialog.GetChoices()->GetItems().Count() == test.count,
						"Standalone choice did not establish its native modal owner, initial items or pending callback");
				aegisub::gacui::smoke::CaptureWindow(*dialog.GetWindow(), std::string("track-choice-") + test.phase + ".bmp");
				contained(dialog);
				aegisub::gacui::smoke::OwnedKeyIo input(*dialog.GetWindow());
				if (test.long_text) {
					auto find_text = [&](auto&& self, GuiGraphicsComposition *node, vl::WString const& text) -> GuiGraphicsComposition * {
						if (auto label = node->GetOwnedElement().Cast<elements::GuiSolidLabelElement>(); label && label->GetText() == text)
							return node;
						for (vl::vint index = 0; index < node->Children().Count(); ++index)
							if (auto *found = self(self, node->Children().Get(index), text))
								return found;
						return nullptr;
					};
					auto *message = find_text(find_text, dialog.GetWindow()->GetBoundsComposition(), ToGac(request.message));
					Require(message, "The long choice prompt lost its actual text element");
					auto const message_min = message->GetOwnedElement()->GetRenderer()->GetMinSize();
					auto const message_bounds = message->GetGlobalBounds();
					auto const client = dialog.GetWindow()->GetContainerComposition()->GetGlobalBounds();
					auto *list = dialog.GetChoices();
					auto const list_bounds = list->GetBoundsComposition()->GetGlobalBounds();
					auto *style = list->GetArranger()->GetVisibleStyle(test.default_choice);
					Require(style, "Long track selection has no realized row");
					auto *caption = find_text(find_text, style, ToGac(request.choices[test.default_choice]));
					Require(caption, "The long track caption lost its actual text element");
					auto label = caption->GetOwnedElement().Cast<elements::GuiSolidLabelElement>();
					auto const caption_min = label->GetRenderer()->GetMinSize();
					auto const viewport = list->GetContainerComposition()->GetGlobalBounds();
					auto const caption_bounds = caption->GetGlobalBounds();
					auto const visible_width = std::min(caption_bounds.x2, viewport.x2) - std::max(caption_bounds.x1, viewport.x1);
					long_trace << "initial" << '\t' << list->GetSelectedItemIndex() << '\t' << client.Width() << '\t' << viewport.Width()
							   << '\t' << caption_min.x << '\t' << visible_width << '\t' << message_min.x << '\t' << message_bounds.Width() << '\n'
							   << std::flush;
					auto *native = dialog.GetWindow()->GetNativeWindow();
					auto const preferred = dialog.GetWindow()->GetBoundsComposition()->GetCachedMinSize();
					auto const converted = native->Convert(preferred);
					auto const roundtrip = native->Convert(converted);
					auto const actual_native = native->GetClientSize();
					auto const actual_logical = dialog.GetWindow()->GetClientSize();
					std::ofstream("track-choice-initial-size.tsv") << "preferred=" << preferred.x << ',' << preferred.y
																   << " converted=" << converted.x.value << ',' << converted.y.value
																   << " roundtrip=" << roundtrip.x << ',' << roundtrip.y
																   << " native=" << actual_native.x.value << ',' << actual_native.y.value
																   << " logical=" << actual_logical.x << ',' << actual_logical.y
																   << " message=" << message_min.x << ',' << message_min.y << ',' << message_bounds.Width() << ',' << message_bounds.Height() << '\n';
					auto const dpi = static_cast<vl::vint>(GetDpiForWindow(handle));
					Require(dpi > 0, "Could not read the owned choice window DPI");
					std::ofstream extent_trace("track-choice-native-extents.tsv");
					extent_trace << "dpi\tlogical-width\tlogical-height\tnative-width\tnative-height\troundtrip-width\troundtrip-height\n";
					for (auto requested : std::array<Size, 12>{Size(0, 0), Size(1, 3), Size(2, 6), Size(3, 1), Size(4, 4), Size(5, 7),
															   Size(6, 2), Size(7, 5), Size(8, 8), Size(633, 418), Size(634, 419), Size(635, 420)}) {
						auto const pixels = native->Convert(requested);
						auto const restored = native->Convert(pixels);
						extent_trace << dpi << '\t' << requested.x << '\t' << requested.y << '\t' << pixels.x.value << '\t' << pixels.y.value
									 << '\t' << restored.x << '\t' << restored.y << '\n'
									 << std::flush;
						Require(restored.x >= requested.x && restored.y >= requested.y &&
									pixels.x.value * 96 >= requested.x * dpi && pixels.y.value * 96 >= requested.y * dpi &&
									(pixels.x.value == 0 || (pixels.x.value - 1) * 96 < requested.x * dpi) &&
									(pixels.y.value == 0 || (pixels.y.value - 1) * 96 < requested.y * dpi),
								"Native extent conversion undercut the logical minimum or added an unnecessary device pixel");
					}
					Require(message->GetEventuallyVisible() && message_min.x > 0 && message_min.y > 0 && message_bounds.Width() >= message_min.x && message_bounds.Height() >= message_min.y &&
								message_bounds.x1 >= client.x1 && message_bounds.x2 <= client.x2 && message_bounds.y1 >= client.y1 && message_bounds.y2 <= list_bounds.y1,
							"Long choice prompt is hidden, clipped or overlaps the list");
					Require(!label->GetEllipse() && !label->GetWrapLine() && !label->GetMultiline() && caption_min.x > viewport.Width() && visible_width > 0 &&
								visible_width < caption_min.x && !list->GetHorizontalScroll()->GetEnabled() && list->GetHorizontalScroll()->GetPosition() == 0 &&
								list->GetItems().Get(test.default_choice)->GetText() == ToGac(request.choices[test.default_choice]),
							"Long track text changed its native single-line clipping contract");
					scroll_state(dialog, test.phase, test.default_choice, ScrollPosition::Visible, true);
					auto size = dialog.GetWindow()->GetClientSize();
					size.x += caption_min.x - visible_width + 32;
					dialog.GetWindow()->SetClientSize(size);
					aegisub::gacui::smoke::CaptureWindow(*dialog.GetWindow(), "track-choice-long-text-expanded.bmp");
					contained(dialog);
					style = list->GetArranger()->GetVisibleStyle(test.default_choice);
					Require(style, "Resizing the long track choice lost its selected row");
					caption = find_text(find_text, style, ToGac(request.choices[test.default_choice]));
					Require(caption, "Resizing the long track choice lost its actual caption");
					auto const expanded_viewport = list->GetContainerComposition()->GetGlobalBounds();
					auto const expanded_caption = caption->GetGlobalBounds();
					auto const expanded_message = message->GetGlobalBounds();
					auto const expanded_visible = std::min(expanded_caption.x2, expanded_viewport.x2) - std::max(expanded_caption.x1, expanded_viewport.x1);
					long_trace << "expanded" << '\t' << list->GetSelectedItemIndex() << '\t' << dialog.GetWindow()->GetClientSize().x << '\t' << expanded_viewport.Width()
							   << '\t' << caption_min.x << '\t' << expanded_visible << '\t' << message_min.x << '\t' << expanded_message.Width() << '\n'
							   << std::flush;
					Require(expanded_viewport.Width() > viewport.Width() && expanded_visible > visible_width && expanded_visible >= caption_min.x &&
								expanded_caption.x1 >= expanded_viewport.x1 && expanded_caption.x1 + caption_min.x <= expanded_viewport.x2 &&
								expanded_message.Width() >= message_min.x && expanded_message.Height() >= message_min.y &&
								list->GetSelectedItemIndex() == test.default_choice && !list->GetHorizontalScroll()->GetEnabled(),
							"Native resize did not expose the complete long caption and prompt while preserving selection");
					std::ofstream resize_trace("track-choice-minimum-recovery.tsv");
					resize_trace << "cycle\tphase\tlogical-width\tlogical-height\tnative-width\tnative-height\tprompt-width\tprompt-height\n";
					for (int cycle = 0; cycle < 3; ++cycle) {
						for (bool shrink : {false, true}) {
							auto const requested = shrink ? Size(preferred.x - 1, preferred.y - 1) : dialog.GetWindow()->GetClientSize();
							dialog.GetWindow()->SetClientSize(requested);
							aegisub::gacui::smoke::FlushOwnedWindowTasks(*dialog.GetWindow());
							dialog.GetWindow()->ForceCalculateSizeImmediately();
							contained(dialog);
							auto const logical = dialog.GetWindow()->GetClientSize();
							auto const pixels = native->GetClientSize();
							auto const prompt = message->GetGlobalBounds();
							resize_trace << cycle << '\t' << (shrink ? "minimum-recovery" : "same-size") << '\t' << logical.x << '\t' << logical.y
										 << '\t' << pixels.x.value << '\t' << pixels.y.value << '\t' << prompt.Width() << '\t' << prompt.Height() << '\n'
										 << std::flush;
							Require(logical == (shrink ? preferred : requested) && pixels == native->Convert(logical) &&
										prompt.Width() >= message_min.x && prompt.Height() >= message_min.y &&
										list->GetSelectedItemIndex() == test.default_choice && callbacks == 0 && !IsWindowEnabled(owner_handle),
									"Repeated native resize drifted, undercut the content minimum or changed modal choice state");
						}
					}
					input.Run(L"!KeyPress:End");
					scroll_state(dialog, "long-text-bottom", 14, ScrollPosition::Bottom, true);
				}
				else if (test.count) {
					scroll_state(dialog, test.phase, test.default_choice, ScrollPosition::Visible);
					input.Run(L"!KeyPress:Home");
					scroll_state(dialog, "standalone-home", 0, ScrollPosition::Top);
					Require(dialog.GetAcceptButton()->GetEnabled(), "A valid reopened choice did not enable OK");
					input.Run(L"!KeyPress:End");
					scroll_state(dialog, test.accept ? "accept-last-end" : "reopen-cancel-end", 14, ScrollPosition::Bottom);
				}
				else {
					Require(dialog.GetChoices()->GetSelectedItemIndex() == -1 && !dialog.GetAcceptButton()->GetEnabled(), "Empty choices selected a stale row or enabled OK");
					input.Run(L"!KeyPress:Enter");
					queue.Flush();
					Require(dialog.IsOpen() && !IsWindowEnabled(owner_handle) && callbacks == 0 && !dialog.GetAcceptButton()->GetEnabled(),
							"Enter accepted an empty choice or released its native modal owner");
				}
				auto *button = test.accept ? dialog.GetAcceptButton() : dialog.GetCancelButton();
				auto const bounds = button->GetBoundsComposition()->GetGlobalBounds();
				input.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
				pump_close(dialog);
				for (int drain = 0; drain < 2; ++drain) {
					queue.Flush();
					aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
				}
				Require(!dialog.IsOpen() && callbacks == 1 && result == (test.accept ? std::optional<int>(14) : std::nullopt),
						"Native choice Accept or Cancel did not finish exactly once with its selected index or cancellation");
				Require(IsWindowEnabled(owner_handle) && window->GetGraphicsHost()->GetFocusedComposition() == restore_focus,
						"Standalone choice failed to restore its native owner and previous focus");
			}
			queue.Flush();
			Require(callbacks == 1, "Destroying a completed choice invoked its callback again");
			unchanged_source();
			completion_trace << test.phase << '\t' << callbacks << '\t' << result.value_or(-1) << '\t' << IsWindowEnabled(owner_handle)
							 << '\t' << workspace->Video().Snapshot().displayed_frame << '\t' << workspace->Video().Snapshot().source_generation << '\n'
							 << std::flush;
		}
		Pass("WorkspaceNativeSingleChoiceInitialMinimumSurvivesDpiConversion");
		Pass("WorkspaceNativeSingleChoiceScrollReopenAndCompletion");
	}

	void AudioMountEvent() {
		auto requests = dialogs->open_requests;
		auto revision = document.Revision();
		auto accepted = workspace->Video().DebugAcceptedFrameCount();
		dialogs->open_path.clear();
		Click(workspace->Audio().GetButton(aegisub::gacui::AudioAction::Open));
		std::ofstream state("workspace-audio-mount-cancel-state.tsv");
		auto const& video = workspace->Video().Snapshot();
		state << "field\tbefore\tafter\n"
			  << "open-requests\t" << requests << '\t' << dialogs->open_requests << '\n'
			  << "audio-opening\t\t" << workspace->Audio().Snapshot().opening << '\n'
			  << "audio-loaded\t\t" << workspace->Audio().Snapshot().loaded << '\n'
			  << "revision\t" << revision << '\t' << document.Revision() << '\n'
			  << "active-text\t" << InitialText << '\t' << document.ActiveText() << '\n'
			  << "accepted-frames\t" << accepted << '\t' << workspace->Video().DebugAcceptedFrameCount() << '\n'
			  << "video-pending\t\t" << video.frame_pending << '\n'
			  << "subtitles-pending\t\t" << video.subtitles_pending << '\n'
			  << "errors-count\t\t" << errors.size() << '\n';
		for (auto const& error : errors)
			state << "error\t\t" << error << '\n';
		state.flush();

		Require(dialogs->open_requests == requests + 1 && !workspace->Audio().Snapshot().opening &&
					!workspace->Audio().Snapshot().loaded && document.Revision() == revision && document.ActiveText() == InitialText &&
					workspace->Video().DebugAcceptedFrameCount() == accepted && Capture() == initial_pixels && errors.empty(),
				"The audio control in its XML mount lost its chooser event or changed the accepted workspace on cancellation");
		Pass("WorkspaceCompiledAudioMountKeepsExistingControlEvents");
	}

	void NativeSelectableToolbarInput() {
		using aegisub::gacui::AudioAction;
		auto const video_visible = workspace->IsVideoVisible();
		auto const audio_visible = workspace->IsAudioVisible();
		workspace->SetDisplayMode(true, true);
		window->ForceCalculateSizeImmediately();
		aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
		auto const audio_view = layout->GetAudioPanelView();
		auto const video_view = layout->GetVideoPanelView();
		auto find_image = [&](auto&& self, GuiGraphicsComposition *node, elements::GuiImageFrameElement *image) -> GuiGraphicsComposition * {
			if (node->GetOwnedElement().Obj() == image)
				return node;
			for (vl::vint index = 0; index < node->Children().Count(); ++index)
				if (auto *found = self(self, node->Children().Get(index), image))
					return found;
			return nullptr;
		};
		auto hit = [&](GuiButton *button, Point point) {
			auto *root = window->GetGraphicsHost()->GetMainComposition();
			auto bounds = root->GetGlobalBounds();
			auto *node = root->FindVisibleComposition(Point(point.x - bounds.x1, point.y - bounds.y1), true);
			for (; node; node = node->GetParent())
				if (node == button->GetBoundsComposition())
					return true;
			return false;
		};
		std::ofstream inventory("selectable-toolbar-native-layout.tsv");
		inventory << "name\tbutton-bounds\tpreferred-min\ticon-bounds\ttransparent\ticon-hit\tdecoration-hit\thost\tenabled\tvisually-enabled\timage-enabled\n";
		std::string invalid_geometry;
		auto inspect = [&](char const *name, GuiButton *button, elements::GuiImageFrameElement *image, bool stretch) {
			auto *toggle = dynamic_cast<GuiToolstripButton *>(button);
			auto *icon = find_image(find_image, button->GetBoundsComposition(), image);
			Require(toggle && !toggle->GetAutoSelection() && !toggle->GetAutoFocus() && image && image->GetImage() &&
						button->GetText().Length() == 0 && button->GetTooltipControl() && button->GetRelatedControlHost() == window.get() && icon,
					"Selectable toolbar lost its declared control, passive icon, tooltip or native host");
			auto bounds = button->GetBoundsComposition()->GetGlobalBounds();
			auto inner = icon->GetGlobalBounds();
			auto minimum = button->GetBoundsComposition()->GetPreferredMinSize();
			bool const icon_hit = hit(button, Point((inner.x1 + inner.x2) / 2, (inner.y1 + inner.y2) / 2));
			bool const decoration_hit = hit(button, Point(bounds.x1 + 2, bounds.y1 + 2));
			inventory << name << '\t' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2 << '\t'
					  << minimum.x << ',' << minimum.y << '\t' << inner.x1 << ',' << inner.y1 << ',' << inner.x2 << ',' << inner.y2 << '\t'
					  << icon->GetTransparentToMouse() << '\t' << icon_hit << '\t' << decoration_hit << '\t' << (button->GetRelatedControlHost() == window.get()) << '\t'
					  << button->GetEnabled() << '\t' << button->GetVisuallyEnabled() << '\t' << image->GetEnabled() << '\n'
					  << std::flush;
			if (!(bounds.Width() >= 24 && (stretch || bounds.Width() == 24) && bounds.Height() == 24 && minimum == Size(24, 24) && inner.Width() == bounds.Width() - 8 && inner.Height() == 16 &&
				  inner.x1 - bounds.x1 == 4 && inner.y1 - bounds.y1 == 4 && icon->GetTransparentToMouse() && icon_hit && decoration_hit))
				invalid_geometry += std::string(name) + ' ';
		};
		inspect("video-autoscroll", video_view.autoscroll, video_view.images[3], false);
		for (auto const& [action, image] : std::array{
				 std::pair{AudioAction::ToggleAutoCommit, 14}, std::pair{AudioAction::ToggleAutoNext, 15},
				 std::pair{AudioAction::ToggleAutoScroll, 16}, std::pair{AudioAction::ToggleSpectrum, 17},
				 std::pair{AudioAction::ToggleMedusa, 18}, std::pair{AudioAction::ToggleLink, 20}})
			inspect(("audio-" + std::to_string(image)).c_str(), workspace->Audio().GetButton(action), audio_view.images[image], action == AudioAction::ToggleLink);
		Require(static_cast<bool>(inventory), "Cannot write selectable toolbar native geometry");
		Require(invalid_geometry.empty(), "Selectable toolbar changed its video/audio sizing, inset or hit-test ownership: " + invalid_geometry);
		int rebuilds = 0;
		auto reinstall = [&](GuiSelectableButton *button, elements::GuiImageFrameElement *image) {
			auto factory = button->GetControlTemplate();
			if (!factory)
				return;
			auto *container = button->GetContainerComposition();
			auto *owner = find_image(find_image, button->GetBoundsComposition(), image);
			auto bitmap = image->GetImage();
			auto *parent = button->GetParent();
			auto *help = button->GetTooltipControl();
			auto selected = button->GetSelected();
			auto enabled = button->GetEnabled();
			for (int round = 0; round < 2; ++round) {
				button->SetControlTemplate(factory);
				window->ForceCalculateSizeImmediately();
				Require(button->GetContainerComposition() == container && find_image(find_image, button->GetBoundsComposition(), image) == owner &&
							image->GetImage() == bitmap && button->GetParent() == parent && button->GetTooltipControl() == help &&
							button->GetSelected() == selected && button->GetEnabled() == enabled && button->GetRelatedControlHost() == window.get(),
						"Toolbar template reinstall lost stable content, state, tooltip or ownership");
				++rebuilds;
			}
		};
		reinstall(video_view.autoscroll, video_view.images[3]);
		for (auto const& [action, image] : std::array{
				 std::pair{AudioAction::ToggleAutoCommit, 14}, std::pair{AudioAction::ToggleAutoNext, 15},
				 std::pair{AudioAction::ToggleAutoScroll, 16}, std::pair{AudioAction::ToggleSpectrum, 17},
				 std::pair{AudioAction::ToggleMedusa, 18}, std::pair{AudioAction::ToggleLink, 20}})
			reinstall(static_cast<GuiSelectableButton *>(workspace->Audio().GetButton(action)), audio_view.images[image]);
		std::ofstream rebuild_trace("selectable-toolbar-template-rebuilds.txt");
		rebuild_trace << "explicit-template-rebuilds=" << rebuilds << '\n';
		rebuild_trace.close();
		Require(static_cast<bool>(rebuild_trace) && (rebuilds == 0 || rebuilds == 14), "Toolbar template coverage is partial or cannot be recorded");
		auto probe = [&](char const *phase) {
			window->ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(*window);
			windows::WindowsAutomationService service;
			Require(service.Available() && service.CanDumpControlTree(), "Native Controls service is unavailable for toolbar inspection");
			auto stem = std::string("toolbar-probe-") + phase;
			std::ofstream controls(stem + "-controls.json", std::ios::binary);
			controls << FromGac(service.DumpControlTree());
			controls.close();
			Require(static_cast<bool>(controls), "Cannot write native toolbar Controls snapshot");
			auto *native = window->GetNativeWindow();
			auto hwnd = windows::GetWindowsForm(native)->GetWindowHandle();
			std::array<wchar_t, 256> desktop{};
			DWORD needed = 0;
			Require(GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, desktop.data(), sizeof(desktop), &needed) != FALSE,
					"Cannot read native toolbar desktop identity");
			std::ofstream state(stem + ".tmp", std::ios::binary);
			state << "{\"phase\":" << std::quoted(phase) << R"(,"window":{"hwnd":)" << reinterpret_cast<std::uintptr_t>(hwnd)
				  << ",\"pid\":" << GetCurrentProcessId() << ",\"desktopName\":" << std::quoted(FromGac(vl::WString(desktop.data())))
				  << ",\"title\":" << std::quoted(FromGac(native->GetTitle())) << "},\"targets\":[";
			bool first_target = true;
			auto target = [&](char const *name, GuiSelectableButton *button) {
				auto *composition = button->GetBoundsComposition();
				auto full = composition->GetGlobalBounds();
				auto bounds = full;
				for (auto *parent = composition->GetParent(); parent; parent = parent->GetParent()) {
					auto clip = parent->GetGlobalBounds();
					bounds.x1 = std::max(bounds.x1, clip.x1);
					bounds.y1 = std::max(bounds.y1, clip.y1);
					bounds.x2 = std::min(bounds.x2, clip.x2);
					bounds.y2 = std::min(bounds.y2, clip.y2);
				}
				Require(bounds.Width() > 0 && bounds.Height() > 0, "Toolbar UIA target is fully clipped");
				auto origin = native->GetClientBoundsInScreen().LeftTop();
				auto position = native->Convert(bounds.LeftTop());
				auto size = native->Convert(bounds.GetSize());
				if (!first_target)
					state << ',';
				first_target = false;
				state << "{\"name\":" << std::quoted(name) << ",\"logicalFullBounds\":[" << full.x1 << ',' << full.y1 << ',' << full.x2 << ',' << full.y2
					  << "],\"logicalClippedBounds\":[" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2
					  << "],\"nativeScreenBounds\":[" << origin.x.value + position.x.value << ',' << origin.y.value + position.y.value << ','
					  << origin.x.value + position.x.value + size.x.value << ',' << origin.y.value + position.y.value + size.y.value << "],\"selected\":" << (button->GetSelected() ? "true" : "false")
					  << ",\"enabled\":" << (button->GetEnabled() ? "true" : "false") << ",\"visuallyEnabled\":" << (button->GetVisuallyEnabled() ? "true" : "false") << '}';
			};
			target("video-autoscroll", video_view.autoscroll);
			for (auto const& [action, name] : std::array{
					 std::pair{AudioAction::ToggleAutoCommit, "audio-autocommit"}, std::pair{AudioAction::ToggleAutoNext, "audio-autonext"},
					 std::pair{AudioAction::ToggleAutoScroll, "audio-autoscroll"}, std::pair{AudioAction::ToggleSpectrum, "audio-spectrum"},
					 std::pair{AudioAction::ToggleMedusa, "audio-medusa"}, std::pair{AudioAction::ToggleLink, "audio-link"}})
				target(name, static_cast<GuiSelectableButton *>(workspace->Audio().GetButton(action)));
			state << "]}";
			state.close();
			Require(static_cast<bool>(state) && MoveFileExW(ToGac(stem + ".tmp").Buffer(), ToGac(stem + ".json").Buffer(), MOVEFILE_REPLACE_EXISTING) != FALSE,
					"Cannot publish toolbar UIA inspection rendezvous");
			auto const deadline = Clock::now() + std::chrono::seconds(12);
			for (;;) {
				std::ifstream acknowledgement(stem + ".ack", std::ios::binary);
				if (acknowledgement) {
					std::string answer;
					std::getline(acknowledgement, answer, '\0');
					Require(answer == "PASS", "Toolbar UIA inspection failed: " + answer);
					break;
				}
				Require(Clock::now() < deadline, "Toolbar UIA inspection exceeded its finite rendezvous");
				Require(GetApplication()->RunOneCycle(), "Workspace closed during toolbar UIA inspection");
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
		};
		auto roi = [&](GuiButton *button, std::string const& name) {
			io->Run(L"!MouseMove:1,1");
			Require(window->GetGraphicsHost()->SetFocus(workspace->Editor().GetTextEditor()->GetFocusableComposition()),
					"Could not park focus for native toolbar capture");
			aegisub::gacui::smoke::CaptureWindow(*window, name);
			std::ifstream input(name, std::ios::binary);
			BITMAPFILEHEADER file{};
			BITMAPINFOHEADER info{};
			input.read(reinterpret_cast<char *>(&file), sizeof(file));
			input.read(reinterpret_cast<char *>(&info), sizeof(info));
			Require(input && file.bfType == 0x4d42 && info.biBitCount == 32 && info.biCompression == BI_RGB && info.biHeight < 0,
					"Native toolbar capture is not the final top-down BGRA composition");
			auto bounds = button->GetBoundsComposition()->GetGlobalBounds();
			auto *native = window->GetNativeWindow();
			auto first = native->Convert(Point(bounds.x1, bounds.y1));
			auto last = native->Convert(Point(bounds.x2, bounds.y2));
			Require(first.x.value >= 0 && first.y.value >= 0 && last.x.value <= info.biWidth && last.y.value <= -info.biHeight,
					"Selectable toolbar ROI escapes its native capture");
			std::vector<unsigned char> pixels;
			for (auto y = first.y.value; y < last.y.value; ++y)
				for (auto x = first.x.value; x < last.x.value; ++x) {
					auto logical = native->Convert(NativePoint(x, y));
					if (logical.x >= bounds.x1 + 4 && logical.x < bounds.x2 - 4 && logical.y >= bounds.y1 + 4 && logical.y < bounds.y2 - 4)
						continue;
					input.seekg(static_cast<std::streamoff>(file.bfOffBits) + (static_cast<std::streamoff>(y) * info.biWidth + x) * 4);
					std::array<char, 4> pixel{};
					input.read(pixel.data(), pixel.size());
					for (int channel = 0; channel < 3; ++channel)
						pixels.push_back(static_cast<unsigned char>(pixel[channel]));
				}
			Require(input && !pixels.empty(), "Cannot read native toolbar decoration ROI");
			return pixels;
		};
		auto const revision = document.Revision();
		auto const committed = document.CommittedRevision();
		auto const rows = document.SelectedRows();
		auto const active = document.ActiveRow();
		auto const text = document.ActiveText();
		auto const undo = document.CanUndo(), redo = document.CanRedo();
		auto const video_generation = workspace->Video().Snapshot().source_generation;
		std::ofstream input_trace("selectable-toolbar-native-input.tsv");
		input_trace << "loaded\toption\tstep\texpected-count\tclicks\tchanges\texpected-selected\toption-selected\tbutton-selected\tfocus-target\tfocus-neutral\timage-same\taudio-generation\texpected-audio-generation\tvideo-generation\texpected-video-generation\trevision\texpected-revision\tcommitted\texpected-committed\trows-same\tactive-same\ttext-same\tundo-same\tredo-same\n";
		auto exercise = [&](bool loaded) {
			auto const generation = workspace->Audio().Snapshot().source_generation;
			Require(workspace->Audio().Snapshot().loaded == loaded, "Selectable toolbar scenario has the wrong audio state");
			std::size_t index = 0;
			for (auto const& [action, option] : std::array{
					 std::pair{AudioAction::ToggleAutoCommit, "Audio/Auto/Commit"},
					 std::pair{AudioAction::ToggleAutoNext, "Audio/Next Line on Commit"},
					 std::pair{AudioAction::ToggleAutoScroll, "Audio/Auto/Scroll"}}) {
				auto *button = static_cast<GuiSelectableButton *>(workspace->Audio().GetButton(action));
				auto *image = audio_view.images[14 + index++];
				auto bitmap = image->GetImage();
				auto const original = OPT_GET(option)->GetBool();
				int clicks = 0;
				int changes = 0;
				agi::signal::Connection changed = OPT_SUB(option, [&](auto const&) { ++changes; });
				auto clicked = button->Clicked.AttachLambda([&](auto *, GuiEventArgs&) { ++clicks; });
				auto detach = agi::make_scope_exit([&] { button->Clicked.Detach(clicked); });
				auto assert_state = [&](int count, bool selected, char const *step) {
					input_trace << loaded << '\t' << option << '\t' << step << '\t' << count << '\t' << clicks << '\t' << changes << '\t'
								<< selected << '\t' << OPT_GET(option)->GetBool() << '\t' << button->GetSelected() << '\t'
								<< (window->GetGraphicsHost()->GetFocusedComposition() == button->GetFocusableComposition()) << '\t'
								<< (window->GetGraphicsHost()->GetFocusedComposition() == window->GetGraphicsHost()->GetMainComposition()) << '\t' << (image->GetImage() == bitmap) << '\t'
								<< workspace->Audio().Snapshot().source_generation << '\t' << generation << '\t' << workspace->Video().Snapshot().source_generation << '\t' << video_generation << '\t'
								<< document.Revision() << '\t' << revision << '\t' << document.CommittedRevision() << '\t' << committed << '\t' << (document.SelectedRows() == rows) << '\t'
								<< (document.ActiveRow() == active) << '\t' << (document.ActiveText() == text) << '\t' << (document.CanUndo() == undo) << '\t' << (document.CanRedo() == redo) << '\n'
								<< std::flush;
					Require(static_cast<bool>(input_trace), "Cannot write selectable toolbar native input evidence");
					Require(clicks == count && changes == count && OPT_GET(option)->GetBool() == selected && button->GetSelected() == selected &&
								image->GetImage() == bitmap && button->GetRelatedControlHost() == window.get() &&
								workspace->Audio().Snapshot().source_generation == generation && workspace->Audio().Snapshot().loaded == loaded &&
								workspace->Video().Snapshot().source_generation == video_generation && document.Revision() == revision &&
								document.CommittedRevision() == committed && document.SelectedRows() == rows && document.ActiveRow() == active &&
								document.ActiveText() == text && document.CanUndo() == undo && document.CanRedo() == redo,
							std::string("Native selectable toolbar input duplicated, lost selection or altered document/media identity: ") + option + " " + step);
				};
				Require(button->GetEnabled() && button->GetVisuallyEnabled(), "Audio auto options were disabled without a loaded source");
				std::vector<unsigned char> before;
				if (!loaded && index == 1) {
					before = roi(button, "toolbar-auto-initial.bmp");
					probe("initial");
				}
				NativeToolbarClick(button);
				assert_state(1, !original, "icon-click");
				if (!loaded && index == 1) {
					auto opposite = roi(button, "toolbar-auto-opposite.bmp");
					Require(before.size() == opposite.size() && before != opposite, "Selected toolbar decoration did not change actual native pixels");
					probe("opposite");
				}
				auto bounds = button->GetBoundsComposition()->GetGlobalBounds();
				io->Run(vl::WString(L"!LeftClick:") + vl::itow(bounds.x1 + 2) + L"," + vl::itow(bounds.y1 + 2));
				assert_state(2, original, "decoration-click");
				Require(window->GetGraphicsHost()->SetFocus(button->GetFocusableComposition()), "Could not focus inherited native toolbar key target");
				io->Run(L"!KeyPress:Space");
				assert_state(3, !original, "space");
				if (loaded)
					Require(window->GetGraphicsHost()->GetFocusedComposition() == workspace->Audio().Waveform().GetComposition(), "Loaded audio toolbar did not restore waveform focus after Space");
				Require(window->GetGraphicsHost()->SetFocus(button->GetFocusableComposition()), "Could not refocus native toolbar Enter target");
				io->Run(L"!KeyPress:Enter");
				assert_state(4, original, "enter");
				if (loaded)
					Require(window->GetGraphicsHost()->GetFocusedComposition() == workspace->Audio().Waveform().GetComposition(), "Loaded audio toolbar did not restore waveform focus after Enter");
				button->SetEnabled(false);
				NativeToolbarClick(button);
				auto neutral_focus = [&] {
					auto *host = window->GetGraphicsHost();
					auto *neutral = host->GetMainComposition();
					Require(host->SetFocus(neutral), "Could not park disabled toolbar keys outside editable controls");
					button->SetFocused();
					Require(host->GetFocusedComposition() == neutral, "Disabled toolbar accepted native control focus");
				};
				neutral_focus();
				io->Run(L"!KeyPress:Space");
				io->Run(L"!KeyPress:Enter");
				assert_state(4, original, "disabled");
				Require(!button->GetVisuallyEnabled() && !image->GetEnabled(), "Disabled toolbar did not disable its passive image");
				if (!loaded && index == 1) {
					static_cast<void>(roi(button, "toolbar-auto-disabled.bmp"));
					probe("disabled");
				}
				button->SetEnabled(true);
				auto *parent = button->GetParent();
				Require(parent && parent->GetEnabled(), "Toolbar ancestor was already disabled");
				parent->SetEnabled(false);
				NativeToolbarClick(button);
				neutral_focus();
				io->Run(L"!KeyPress:Space");
				io->Run(L"!KeyPress:Enter");
				assert_state(4, original, "ancestor-disabled");
				Require(!button->GetVisuallyEnabled() && !image->GetEnabled(), "Disabled toolbar ancestor did not propagate to its image");
				parent->SetEnabled(true);
				Require(button->GetVisuallyEnabled() && image->GetEnabled(), "Toolbar did not restore native input and image after re-enabling");
				NativeToolbarClick(button);
				assert_state(5, !original, "restore-first");
				NativeToolbarClick(button);
				assert_state(6, original, "restore-second");
			}
		};
		exercise(false);
		workspace->Audio().Open("toolbar-audio.wav", "PCM");
		queue.Until([&] { return !workspace->Audio().Snapshot().opening; });
		Require(workspace->Audio().Snapshot().loaded && workspace->Audio().Snapshot().error.empty(), "Toolbar PCM source did not load");
		exercise(true);
		workspace->Audio().Close();
		queue.Until([&] { return !workspace->Audio().Snapshot().loaded; });
		workspace->SetDisplayMode(video_visible, audio_visible);
		Require(errors.empty(), "Selectable toolbar scenario reported a runtime error");
		Pass("WorkspaceNativeSelectableToolbarInputPreservesState");
	}

	void NativeDisplayMode(bool video, bool audio) {
		auto click = [](aegisub::gacui::smoke::OwnedKeyIo& target, GuiControl *control) {
			auto bounds = control->GetBoundsComposition()->GetGlobalBounds();
			Require(control->GetEnabled() && bounds.Width() > 0 && bounds.Height() > 0,
					"A native display-mode control is not actionable");
			target.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		};
		auto *button = workspace->MediaCommands().GetViewMenuButton();
		Require(button != nullptr, "The workspace did not expose its View menu");
		click(*io, button);
		Require(button->GetSubMenuOpening(), "Native View-menu input did not open its popup");
		auto *popup = button->GetToolstripSubMenu();
		popup->ForceCalculateSizeImmediately();
		auto const *command = video ? (audio ? "app/display/full" : "app/display/video_subs")
									: (audio ? "app/display/audio_subs" : "app/display/subs");
		auto *item = workspace->MediaCommands().GetMenuItem(command);
		Require(item != nullptr, "The View popup is missing a display-mode command");
		aegisub::gacui::smoke::OwnedKeyIo popup_io(*popup);
		click(popup_io, item);
		if (auto *native = popup->GetNativeWindow(); native != nullptr) {
			auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
			MSG message{};
			// Only this owned popup's pending close is drained, never user input.
			for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count) {
				DispatchMessageW(&message);
			}
			Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "View-popup close exceeded its finite bound");
		}
		Require(!button->GetSubMenuOpening() && workspace->IsVideoVisible() == video && workspace->IsAudioVisible() == audio && item->GetSelected(),
				"Native View selection did not close its popup and select the requested display mode");
	}

	void DisplayModesPreserveWorkspace() {
		Require(workspace->Editor().SetTimingDraft(0, 1500), "Could not stage layout-preservation timing");
		auto *body = workspace->Editor().GetTextEditor();
		body->SetCaret(TextPos(0, 2), TextPos(0, 7));
		auto text = body->GetText();
		auto caret_begin = body->GetCaretBegin(), caret_end = body->GetCaretEnd();
		auto revision = document.Revision();
		auto selected = document.SelectedRows();
		auto video = workspace->Video().Snapshot();
		auto audio = workspace->Audio().Snapshot();
		auto accepted = workspace->Video().DebugAcceptedFrameCount();
		auto can_undo = document.CanUndo(), can_redo = document.CanRedo(), modified = document.IsModified();
		workspace->SetDisplayMode(true, true);
		CheckDisplayGeometry(true, true);
		auto const before_drag = layout->GetWorkTable()->GetRowOption(0).absolute;
		Drag(layout->GetMainSplitter(), 0, 24);
		Require(layout->GetWorkTable()->GetRowOption(0).absolute == before_drag + 24,
				"Display-mode fixture did not establish its independently dragged upper-region request");
		auto full = WorkspaceGeometry();
		auto main_height = layout->GetWorkTable()->GetRowOption(0).absolute;
		auto audio_height = layout->GetAudioTable()->GetRowOption(0).absolute;
		auto video_width = layout->GetMediaTable()->GetColumnOption(0).absolute;
		for (auto [show_video, show_audio] : std::array{std::pair{false, false}, std::pair{false, true}, std::pair{true, false}, std::pair{true, true}}) {
			NativeDisplayMode(show_video, show_audio);
			CheckDisplayGeometry(show_video, show_audio);
			auto once = WorkspaceGeometry();
			workspace->SetDisplayMode(show_video, show_audio);
			Require(WorkspaceGeometry() == once, "Repeating the same display mode reset the user's splitter geometry");
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			auto const& current_video = workspace->Video().Snapshot();
			auto const& current_audio = workspace->Audio().Snapshot();
			Require(document.Revision() == revision && document.RowCount() == 2 && document.ActiveRow() == 0 &&
						document.SelectedRows() == selected && document.ActiveText() == InitialText && document.IsModified() == modified &&
						document.CanUndo() == can_undo && document.CanRedo() == can_redo && workspace->Editor().HasDraft() &&
						workspace->Editor().GetTextEditor() == body && body->GetText() == text &&
						body->GetCaretBegin() == caret_begin && body->GetCaretEnd() == caret_end,
					"Display changes modified committed subtitles, draft, caret, selection or shared history");
			Require(current_video.loaded && current_video.path == video.path && current_video.source_generation == video.source_generation &&
						current_video.requested_frame == video.requested_frame && current_video.displayed_frame == video.displayed_frame &&
						current_video.frame_revision == video.frame_revision && workspace->Video().DebugAcceptedFrameCount() == accepted &&
						current_audio.loaded == audio.loaded && current_audio.source_generation == audio.source_generation &&
						current_audio.path == audio.path && current_audio.playback_id == audio.playback_id &&
						current_audio.current_sample == audio.current_sample && errors.empty(),
					"Display changes reopened media, issued a seek or changed existing source/position authority");
			auto surface = workspace->Video().DebugSurfaceSnapshot();
			Require(surface.visible == show_video && !surface.failed, "Composited video visibility disagrees with its display mode");
			if (show_video) {
				auto pixels = Capture();
				auto const current_surface = workspace->Video().DebugSurfaceSnapshot();
				std::ofstream comparison("workspace-display-mode-pixels.tsv", std::ios::app);
				comparison << show_video << '\t' << show_audio << '\t' << initial_surface.width << ',' << initial_surface.height << '\t'
						   << current_surface.width << ',' << current_surface.height << '\t' << initial_surface.viewport.width << ',' << initial_surface.viewport.height
						   << '\t' << current_surface.viewport.width << ',' << current_surface.viewport.height << '\t' << (pixels == initial_pixels)
						   << '\t' << (SourceViewportPixels(pixels, current_surface) == SourceViewportPixels(initial_pixels, initial_surface)) << '\n';
				Require(current_surface.viewport.width == initial_surface.viewport.width && current_surface.viewport.height == initial_surface.viewport.height &&
							SourceViewportPixels(pixels, current_surface) == SourceViewportPixels(initial_pixels, initial_surface) && workspace->Video().IsCurrentFrameDrawn() &&
							workspace->Video().Snapshot().source_generation == video.source_generation && workspace->Video().Snapshot().requested_frame == video.requested_frame &&
							workspace->Video().Snapshot().displayed_frame == video.displayed_frame && workspace->Video().Snapshot().frame_revision == video.frame_revision &&
							workspace->Video().DebugAcceptedFrameCount() == accepted,
						"Showing video did not redraw every retained source/subtitle viewport pixel without a new seek");
				auto const actual = workspace->Video().GetDisplayComposition()->GetGlobalBounds();
				auto const scale = GetDpiForWindow(windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle()) / 96.0;
				Require(current_surface.width == static_cast<int>(actual.x2 * scale) - static_cast<int>(actual.x1 * scale) &&
							current_surface.height == static_cast<int>(actual.y2 * scale) - static_cast<int>(actual.y1 * scale),
						"Retained video FBO dimensions do not match the settled physical display edges");
				CheckOpaqueComposition();
			}
			std::ofstream("workspace-display-mode-tracks.tsv", std::ios::app)
				<< show_video << '\t' << show_audio << '\t' << layout->GetWorkTable()->GetRowOption(0).absolute << '\t'
				<< (show_video || show_audio ? main_height : subtitle_only_height) << '\t' << layout->GetMediaTable()->GetColumnOption(0).absolute << '\t'
				<< video_width << '\t' << layout->GetAudioTable()->GetRowOption(0).absolute << '\t' << audio_height << '\n';
			Require(layout->GetWorkTable()->GetRowOption(0).absolute == (show_video || show_audio ? main_height : subtitle_only_height) &&
						(!show_video || layout->GetMediaTable()->GetColumnOption(0).absolute == video_width) &&
						(!show_audio || layout->GetAudioTable()->GetRowOption(0).absolute == audio_height),
					"Restoring media visibility lost an independently dragged divider size");
		}
		Require(WorkspaceGeometry() == full, "All-pane restoration did not recover its saved geometry");
		workspace->SetDisplayMode(true, false);
		CheckDisplayGeometry(true, false);
		auto require_draft = [&] {
			Require(document.Revision() == revision && document.SelectedRows() == selected && document.ActiveText() == InitialText &&
						document.IsModified() == modified && document.CanUndo() == can_undo && document.CanRedo() == can_redo &&
						workspace->Editor().HasDraft() && workspace->Editor().GetTextEditor() == body && body->GetText() == text &&
						body->GetCaretBegin() == caret_begin && body->GetCaretEnd() == caret_end,
					"Opening video changed the existing document, history, selection or unapplied draft");
		};
		workspace->SetDisplayMode(false, false);
		Require(!workspace->IsVideoVisible() && workspace->Video().Snapshot().loaded &&
					workspace->Video().Snapshot().source_generation == video.source_generation,
				"Hiding loaded video lost its source before replacement");
		dialogs->open_path = "workspace.y4m";
		Click(VideoAction::Open);
		Require(workspace->Video().Snapshot().opening && workspace->Video().Snapshot().loaded &&
					workspace->Video().Snapshot().source_generation == video.source_generation &&
					workspace->IsVideoVisible() && !workspace->IsAudioVisible(),
				"Replacing hidden loaded video did not immediately reveal its opening pane while retaining the accepted source");
		RequireTimingCommandsBlocked();
		require_draft();
		queue.Until([&] {
			auto const& state = workspace->Video().Snapshot();
			return !state.opening && state.subtitles_ready && !state.subtitles_pending;
		});
		Require(workspace->Video().Snapshot().loaded && workspace->Video().Snapshot().last_open.opened &&
					workspace->Video().Snapshot().source_generation != video.source_generation,
				"Replacing hidden loaded video did not accept a new source generation");
		auto before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(before, 0);
		auto const original_source_pixels = SourceViewportPixels(initial_pixels, initial_surface);
		auto const original_viewport = initial_surface.viewport;
		std::vector<unsigned char> stable_original_pixels;
		aegisub::gacui::CompositedVideoSurfaceSnapshot stable_original_surface;
		auto matches_original_frame = [&](char const *stage) {
			auto const source = workspace->Video().Snapshot();
			auto const accepted_before_capture = workspace->Video().DebugAcceptedFrameCount();
			auto pixels = Capture();
			auto const surface = workspace->Video().DebugSurfaceSnapshot();
			bool const matches = surface.viewport.width == original_viewport.width && surface.viewport.height == original_viewport.height &&
								 SourceViewportPixels(pixels, surface) == original_source_pixels;
			std::ofstream comparison("workspace-reopened-source-pixels.tsv", std::ios::app);
			comparison << stage << '\t' << initial_surface.width << ',' << initial_surface.height << '\t' << surface.width << ',' << surface.height
					   << '\t' << original_viewport.width << ',' << original_viewport.height << '\t' << surface.viewport.width << ',' << surface.viewport.height
					   << '\t' << (pixels == initial_pixels) << '\t' << matches << '\n';
			Require(workspace->Video().Snapshot().source_generation == source.source_generation && workspace->Video().Snapshot().requested_frame == source.requested_frame &&
						workspace->Video().Snapshot().displayed_frame == source.displayed_frame && workspace->Video().Snapshot().frame_revision == source.frame_revision &&
						workspace->Video().DebugAcceptedFrameCount() == accepted_before_capture && surface.frame_number == 0 && surface.drawn_frame_number == 0 &&
						surface.drawn_revision == surface.upload_revision && workspace->Video().IsCurrentFrameDrawn(),
					"Reopened source redraw changed its accepted frame authority or did not draw the complete current upload");
			auto const actual = workspace->Video().GetDisplayComposition()->GetGlobalBounds();
			auto const scale = GetDpiForWindow(windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle()) / 96.0;
			Require(surface.width == static_cast<int>(actual.x2 * scale) - static_cast<int>(actual.x1 * scale) &&
					surface.height == static_cast<int>(actual.y2 * scale) - static_cast<int>(actual.y1 * scale),
					"Reopened video FBO does not match the settled physical image display edges");
			stable_original_pixels = std::move(pixels);
			stable_original_surface = surface;
			return matches;
		};
		Require(workspace->IsVideoVisible() && !workspace->IsAudioVisible() && matches_original_frame("replacement") &&
					workspace->Video().IsCurrentFrameDrawn() && errors.empty(),
				"The replacement video pane did not render the unchanged committed subtitle frame");
		require_draft();

		Click(VideoAction::Close);
		Require(!workspace->Video().Snapshot().loaded && !workspace->IsVideoVisible(), "Closing video did not hide the unloaded pane");
		dialogs->open_path = "missing-workspace-video.y4m";
		Click(VideoAction::Open);
		Require(workspace->Video().Snapshot().opening && !workspace->Video().Snapshot().loaded && workspace->IsVideoVisible(),
				"Opening video without a current source did not immediately reveal its activity pane");
		queue.Until([&] { return !workspace->Video().Snapshot().opening; });
		auto const& failed = workspace->Video().Snapshot();
		Require(!failed.loaded && !failed.last_open.opened && !failed.last_open.error.empty() && failed.path.empty() &&
					failed.displayed_frame == -1 && workspace->IsVideoVisible() && !workspace->IsAudioVisible(),
				"A failed first video open hid its error pane or retained a nonexistent source");
		require_draft();
		dialogs->open_path = "workspace.y4m";
		Click(VideoAction::Open);
		queue.Until([&] {
			auto const& state = workspace->Video().Snapshot();
			return !state.opening && state.subtitles_ready && !state.subtitles_pending;
		});
		Require(workspace->Video().Snapshot().loaded && workspace->Video().Snapshot().last_open.opened &&
					workspace->Video().Snapshot().last_open.error.empty() && workspace->Video().Snapshot().path == "workspace.y4m",
				"Opening valid video after a failed first open did not clear the failure and restore its source");
		before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(before, 0);
		Require(workspace->IsVideoVisible() && !workspace->IsAudioVisible() && matches_original_frame("reopen-after-failure") &&
					workspace->Video().IsCurrentFrameDrawn() && errors.empty(),
				"Opening valid video after a failed first open did not restore the original composited frame");
		require_draft();
		Click(EditorAction::Discard);
		Require(!workspace->Editor().HasDraft() && document.Revision() == revision && matches_original_frame("draft-cleanup"),
				"Layout-only draft cleanup unexpectedly changed the document or displayed subtitle");
		Require(SourceViewportPixels(stable_original_pixels, stable_original_surface) == original_source_pixels,
				"Stable reopened canvas does not contain every original source/subtitle viewport pixel");
		std::ofstream rebase("workspace-stable-canvas-baseline.tsv", std::ios::app);
		rebase << "after-verified-replacement-reopen-draft-cleanup\t" << initial_surface.width << ',' << initial_surface.height << '\t'
			   << stable_original_surface.width << ',' << stable_original_surface.height << '\t' << original_viewport.width << ',' << original_viewport.height
			   << '\t' << stable_original_surface.viewport.width << ',' << stable_original_surface.viewport.height << "\t1\n";
		Require(static_cast<bool>(rebase), "Verified stable-canvas baseline artifact was not written");
		initial_pixels = std::move(stable_original_pixels);
		initial_surface = stable_original_surface;
		Pass("WorkspaceDisplayModesPreserveDocumentDraftAndVideo");
	}

	void RejectQueuedOldOverlay() {
		queue.Flush();
		auto before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(1);
		queue.WaitForPost();
		Require(workspace->Video().DebugAcceptedFrameCount() == before && workspace->Video().Snapshot().displayed_frame == 0,
				"The old subtitle packet was not held at the UI dispatch boundary");
		SetLiveText("");
		queue.RunOne();
		Require(workspace->Video().DebugAcceptedFrameCount() == before && workspace->Video().Snapshot().displayed_frame == 0,
				"An already queued packet with obsolete glyphs was accepted after a newer subtitle edit");
		WaitFrame(before, 1);
		Require(document.ActiveText().empty(), "The newer subtitle edit did not replace the committed text");
		RequireBlack(Capture(), "The newer edit retained obsolete subtitle pixels");
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Undo);
		WaitFrame(before, 1);
		Require(document.ActiveText() == InitialText && Capture() == initial_pixels,
				"Undo after rejecting an obsolete packet did not restore the actual glyph pixels");
		before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(before, 0);
		Pass("WorkspaceRejectsAlreadyQueuedSubtitlePacketAfterNewEdit");
	}

	void ClearRestoreAndReopenOverlay() {
		constexpr auto replacement = R"({\an7\pos(220,35)\fs40}II)";
		SetLiveText(replacement);
		auto before = workspace->Video().DebugAcceptedFrameCount();
		WaitFrame(before, 0);
		auto latest_pixels = Capture();
		Require(LitPixels(latest_pixels) > 25 && latest_pixels != initial_pixels,
				"The distinct subtitle edit did not change actual rendered glyph pixels");
		before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().SetSubtitles(nullptr);
		WaitFrame(before, 0);
		Require(document.ActiveText() == replacement, "Explicitly clearing the subtitle snapshot changed the document");
		RequireBlack(Capture(), "Explicitly clearing the subtitle snapshot retained stale pixels");
		before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().SetSubtitles(document.ReadOnlyFile());
		WaitFrame(before, 0);
		Require(Capture() == latest_pixels, "Restoring the subtitle snapshot did not restore the latest glyph pixels");
		Click(VideoAction::Close);
		Require(!workspace->Video().Snapshot().loaded && !workspace->IsVideoVisible() && document.ActiveText() == replacement,
				"Closing the video lost the current subtitle document");
		dialogs->open_path = "workspace.y4m";
		Click(VideoAction::Open);
		queue.Until([&] {
			auto const& state = workspace->Video().Snapshot();
			return state.loaded && state.subtitles_ready && !state.subtitles_pending;
		});
		before = workspace->Video().DebugAcceptedFrameCount();
		workspace->Video().Seek(0);
		WaitFrame(before, 0);
		Require(workspace->IsVideoVisible() && document.ActiveText() == replacement && Capture() == latest_pixels,
				"Reopening video restored an obsolete subtitle snapshot instead of the latest edited glyphs");
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Undo);
		WaitFrame(before, 0);
		Require(document.ActiveText() == InitialText && Capture() == initial_pixels,
				"Shared history no longer updated rendered subtitles after video reopen");
		Pass("WorkspaceClearsRestoresAndPreservesLatestSubtitlePixelsAcrossVideoReopen");
	}

	void LiveEditHistory() {
		auto before = workspace->Video().DebugAcceptedFrameCount();
		SetLiveText("");
		WaitFrame(before, 0);
		Require(document.ActiveText().empty() && document.CanUndo() && !workspace->Editor().HasDraft(),
				"Live empty text did not commit the edit through shared history");
		RequireBlack(Capture(), "Live empty text retained pixels of the previous subtitle overlay");
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Undo);
		WaitFrame(before, 0);
		Require(document.ActiveText() == InitialText && Capture() == initial_pixels,
				"Shared Undo did not restore the original text and actual rendered glyph pixels");
		before = workspace->Video().DebugAcceptedFrameCount();
		Click(EditorAction::Redo);
		WaitFrame(before, 0);
		Require(document.ActiveText().empty(), "Shared Redo did not restore empty subtitle text");
		RequireBlack(Capture(), "Shared Redo retained stale libass glyphs instead of restoring the empty overlay");
		Pass("WorkspaceLiveUndoRedoUpdatesRealOverlayAndClearsOldGlyphs");
	}

	void ActiveLineSeeking() {
		auto *grid = workspace->Editor().GetGrid();
		auto click_row = [&](int row) {
			GuiItemMouseEventArgs event(grid->GetBoundsComposition());
			event.itemIndex = row;
			event.left = true;
			grid->ItemLeftButtonDown.Execute(event);
		};
		auto before = workspace->Video().DebugAcceptedFrameCount();
		click_row(1);
		WaitFrame(before, 25);
		auto pixels = Capture();
		std::size_t green = 0;
		for (std::size_t i = 0; i + 3 < pixels.size(); i += 4) {
			if (pixels[i + 1] > 32 && pixels[i] < 4 && pixels[i + 2] < 4) {
				++green;
			}
		}
		Require(document.ActiveRow() == 1 && workspace->Video().Snapshot().requested_frame == 25 && workspace->Video().GetSeekBar()->GetPosition() == 25 && green > 100,
				"Selecting a subtitle did not seek to its 1000 ms start and render that line's green glyphs");
		before = workspace->Video().DebugAcceptedFrameCount();
		click_row(0);
		WaitFrame(before, 0);
		Require(document.ActiveRow() == 0, "Selecting the first line did not change the active row");
		RequireBlack(Capture(), "Returning to the empty first line retained the other line's subtitle pixels");
		Pass("WorkspaceActiveLineSelectionSeeksSharedTimelineAndReplacesOverlay");
	}

	void FailedAndCancelledLoad() {
		auto before_edit = workspace->Video().DebugAcceptedFrameCount();
		SetLiveText("Keep this live workspace text");
		WaitFrame(before_edit, 0);
		auto draft = FromGac(workspace->Editor().GetTextEditor()->GetText());
		auto revision = document.Revision();
		auto accepted = workspace->Video().DebugAcceptedFrameCount();
		auto pixels = Capture();
		auto assert_retained = [&] {
			Require(document.Path() == "workspace.ass" && document.Revision() == revision && document.ActiveText() == draft && !workspace->Editor().HasDraft() && FromGac(workspace->Editor().GetTextEditor()->GetText()) == draft,
					"An unsuccessful subtitle replacement lost the document or unapplied draft");
			Require(workspace->Video().Snapshot().path == "workspace.y4m" && workspace->Video().Snapshot().displayed_frame == 0 && workspace->Video().DebugAcceptedFrameCount() == accepted && Capture() == pixels,
					"An unsuccessful subtitle replacement changed the accepted media or rendered pixels");
		};
		dialogs->open_path = "missing-workspace.ass";
		dialogs->decisions.push_back(agi::InteractionResult::No);
		auto error_count = errors.size();
		Click(EditorAction::Open);
		queue.Until([&] { return !loader.IsLoading(); });
		Require(errors.size() == error_count + 1, "A failed subtitle load did not report its error exactly once");
		assert_retained();
		queue.Flush();
		dialogs->open_path = "replacement.ass";
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Click(EditorAction::Open);
		queue.WaitForPost();
		Require(loader.IsLoading() && !workspace->Editor().QueryCommand("tool/style/manager").enabled && !workspace->Editor().GetMainToolbarButtons().at(14).second->GetEnabled(), "Styles Manager remained actionable while subtitle replacement was loading");
		Click(EditorAction::CancelLoad);
		loader.CancelAndWait();
		queue.Until([&] { return !loader.IsLoading(); });
		Require(errors.size() == error_count + 1, "Cancelled subtitle loading reported a spurious error");
		assert_retained();
		Pass("WorkspaceFailedAndCancelledSubtitleLoadPreservesMediaDocumentAndDraft");
	}

	void PendingShutdown() {
		queue.Flush();
		workspace->Video().Seek(50);
		queue.WaitForPost();
		dialogs->open_path = "replacement.ass";
		dialogs->decisions.push_back(agi::InteractionResult::No);
		Click(EditorAction::Open);
		loader.CancelAndWait();
		auto revision = document.Revision();
		auto text = document.ActiveText();
		auto error_count = errors.size();
		workspace.reset();
		queue.Flush();
		Require(document.Path() == "workspace.ass" && document.Revision() == revision && document.ActiveText() == text && errors.size() == error_count,
				"Destroying the workspace delivered queued video or subtitle work into the former host");
		Require(document.ApplyText("Edit after workspace destruction"), "The borrowed document did not survive workspace destruction");
		queue.Flush();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		Require(errors.size() == error_count, "A detached document listener accessed the destroyed workspace");
		Pass("WorkspaceShutdownRejectsQueuedMediaLoadsAndDisconnectsDocumentSignals");
	}

	void ScheduleStartupChecks() {
		startup_delay = GetApplication()->DelayExecuteInMainThread([this] {
			try {
				queue.Flush();
				Require(Clock::now() < startup_deadline, "Workspace Automation initialization did not finish within ten seconds");
				if (workspace && workspace->IsAutomationInitialized() && !workspace->GetAutomationSession()->Busy() && window->GetEnabled() &&
					std::ranges::any_of(workspace->Editor().GetMainToolbarButtons(), [](auto const& entry) { return entry.first == "am/meta" && entry.second->GetEnabled(); })) {
					startup_delay = GetApplication()->DelayExecuteInMainThread([this] {startup_delay=nullptr;RunScenes(); }, 0);
					return;
				}
				ScheduleStartupChecks();
			}
			catch (...) {
				failure = Describe(std::current_exception());
				window->Close();
			}
		},
																   20);
	}
	void RunScenes() {
		try {
			window->ForceCalculateSizeImmediately();
			if (command_publication_only) {
				OpenCombinedDocuments();
				CommandPublication();
				workspace.reset();
				queue.Flush();
				Require(errors.empty(), "The command publication scenario reported a runtime error");
				completed = true;
				window->Close();
				return;
			}
			if (secondary_sources_only || secondary_style_watch_only) {
				if (secondary_style_watch_only) SecondaryStyleCatalogWatch();
				else SecondarySessionSources();
				workspace.reset();
				queue.Flush();
				completed = true;
				window->Close();
				return;
			}
			CompiledWorkspaceLayout();
			if (visual_rail_only) {
				Require(errors.empty(), "Visual rail layout reported a runtime error");
				workspace.reset();
				queue.Flush();
				completed = true;
				window->Close();
				return;
			}
			IndependentNativeSplitters();
			MinimumWindowStatus();
			Ui07MenuInventoryAndNoDocumentGuards();
			MainToolbarInventory();
			OpenCombinedDocuments();
			AggregateProjectInputs();
			PendingSecondaryResourcesTeardown();
			SecondarySourceWorkflowPreservesPrimary();
			AppliedPreferencesVisualLifecycle();
			PreferredEditorAreaHeight();
			MainToolbarRegisteredRoutes();
			CommandPublication();
			StyleManagerEntryRoutes();
			VideoPanelControls();
			VideoInputInteraction();
			NativeTrackChoiceInteraction();
			MainToolbarVideoNavigation();
			TimecodesDraftPreservation();
			MainToolbarVisibleSelection();
			MainToolbarTagDisplay();
			MainToolbarSnapActions();
			MainToolbarSceneTiming();
			MainToolbarShiftTiming();
			MainToolbarAlignToVideo();
			MainMenuRowActions();
			Ui07SelectLinesNativeSingleton();
			Ui07TimingPostProcessorNativeModal();
			EditBoxFontFollowsOptions();
			TooltipsWrapAndRefitToTheirText();
			AudioMountEvent();
			NativeSelectableToolbarInput();
			DisplayModesPreserveWorkspace();
			RejectQueuedOldOverlay();
			ClearRestoreAndReopenOverlay();
			LiveEditHistory();
			MainToolbarSave();
			ActiveLineSeeking();
			FailedAndCancelledLoad();
			PendingShutdown();
			completed = true;
		}
		catch (...) {
			failure = Describe(std::current_exception());
			loader.CancelAndWait();
			workspace.reset();
		}
		window->Close();
	}

	public:
	~WorkspaceSmoke() {
		if (startup_delay)
			startup_delay->Cancel();
		loader.CancelAndWait();
		io.reset();
		workspace.reset();
		queue.Flush();
		window.reset();
		runtime.Shutdown();
	}

	void Run() {
		Require(static_cast<bool>(report), "Could not create the workspace smoke report");
		aegisub::gacui::smoke::RequireIsolatedKeyDesktop();
		WriteFixtures();
		auto profile = std::filesystem::current_path() / "profile";
		std::filesystem::create_directories(profile / "user");
		std::filesystem::create_directories(profile / "local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = aegisub::gacui::CreateUiTimerHost([this](std::exception_ptr const& error) { errors.push_back(Describe(error)); });
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string error;
		Require(runtime.Initialize(std::move(options), error), "Could not initialize the workspace runtime: " + error);
#ifdef WITH_HUNSPELL
		OPT_SET("Path/Dictionary")->SetString("?user/dictionaries");
		OPT_SET("Tool/Spell Checker/Language")->SetString("en_US");
		OPT_SET("Tool/Spell Checker/Skip Uppercase")->SetBool(true);
#endif
		OPT_SET("Audio/Display/Skia/Enabled")->SetBool(true);
		OPT_SET("Path/Automation/Autoload")->SetString("");
		OPT_SET("Video/Script Resolution Mismatch")->SetInt(0);
		if (secondary_sources_only || secondary_style_watch_only) OPT_SET("Video/Open Audio")->SetBool(false);
		if (!command_publication_only && !visual_rail_only && !secondary_sources_only && !secondary_style_watch_only) {
			PendingStartupRejectsCompetingInputsAndPreShowDestruction();
			NativeFileDropOwnershipAndDelivery();
		}
		window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		// Use a deterministic test viewport for raster and splitter assertions,
		// independently of the main application's startup size.
		window->SetClientSize(Size(1100, 1040));
		// The edit-box font comes from the store, so the workspace is built with a
		// distinctive face and size to check the point-to-pixel conversion, the
		// control it lands on and the live update.
		OPT_SET("Subtitle/Edit Box/Font Face")->SetString("Arial");
		OPT_SET("Subtitle/Edit Box/Font Size")->SetInt(14);
		OPT_SET("Subtitle/Edit Box/Display Height")->SetInt(600);
		config::opt->Flush();
		aegisub::gacui::VideoSessionSourceFactory video_source = [scenario = choice_scenario](auto const& request, auto *runner, std::shared_ptr<agi::SingleChoiceInteractionSink> choices) {
			std::optional<agi::SingleChoiceInteractionRequest> choice;
			{
				std::scoped_lock lock(scenario->mutex);
				choice = std::exchange(scenario->request, {});
			}
			if (choice) {
				auto answer = choices->RequestSingleChoice(*choice);
				scenario->answer = answer.value_or(-1);
				if (!answer)
					throw agi::UserCancelException("Track choice cancelled");
			}
			return VideoProviderFactory::GetProviderWithPreferred(request.path, request.color_matrix, request.preferred_provider.value_or(""), runner, std::move(choices));
		};
		workspace = std::make_unique<WorkspaceWindow>(*window, document, loader, dialogs, dialogs, [this](std::exception_ptr const& exception) { errors.push_back(Describe(exception)); }, aegisub::gacui::AudioSessionSourceFactory{}, IsolatedPlayerFactory(), std::move(video_source), aegisub::gacui::PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, clipboard);
		io = std::make_unique<aegisub::gacui::smoke::OwnedKeyIo>(*window);
		startup_deadline = Clock::now() + std::chrono::seconds(10);
		ScheduleStartupChecks();
		GetApplication()->Run(window.get());
		Require(failure.empty(), failure);
		Require(completed, "The workspace window closed before its checks completed");
		{
			std::scoped_lock lock(player->mutex);
			Require(((command_publication_only || visual_rail_only || secondary_sources_only || secondary_style_watch_only) ? player->created == 0 : player->created > 0) && player->created == player->destroyed && !player->wrong_thread, "Workspace audio substitution retained a player or crossed its worker boundary");
			std::ofstream isolation("isolated-services.tsv");
			isolation << "audio_players_created\taudio_players_destroyed\tsimulated_starts\tphysical_audio\tsystem_clipboard\n"
					  << player->created << '\t' << player->destroyed << '\t' << player->starts.size() << "\t0\t0\n";
			isolation.flush();
			Require(static_cast<bool>(isolation), "Could not record isolated workspace services");
		}
		report << "STATUS passed\n"
			   << std::flush;
	}
};

}

void GuiMain() {
	try {
		vl::presentation::FakeClipboardService clipboard;
		vl::presentation::GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto unsubstitute = agi::make_scope_exit([&] { vl::presentation::GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		Require(vl::presentation::GetCurrentController()->ClipboardService() == &clipboard, "Mandatory in-process workspace clipboard substitution was not installed");
		WorkspaceSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("workspace-result.txt", std::ios::app) << "STATUS failed\n"
															 << Describe(std::current_exception()) << '\n';
	}
}
