#include "gacui_owned_io.h"
#include "gacui_video_property_prompt.h"
#include "gacui_window_capture.h"
#include "app_runtime.h"
#include "include/aegisub/video_provider.h"
#include "options.h"
#include "ui/gacui/keyboard_shortcuts.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/video_details_dialog.h"
#include "ui/gacui/workspace_media_commands.h"
#include "ui/gacui/workspace_window.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/hotkey.h>
#include <libaegisub/scope_exit.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace aegisub::gacui;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using Clock = std::chrono::steady_clock;
void Require(bool condition, std::string const& message) {
	if (!condition)
		throw std::runtime_error(message);
}
std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& e) {
		return e.GetMessage();
	}
	catch (std::exception const& e) {
		return e.what();
	}
	catch (...) {
		return "Unknown details smoke exception";
	}
}
class Queue {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> tasks;
	std::thread::id owner = std::this_thread::get_id();

	public:
	AppRuntimeMainQueueHooks Hooks() {
		return {.invoke_main = [this](agi::dispatch::Thunk task) {
            { std::scoped_lock lock(mutex); tasks.push_back(std::move(task)); }
            changed.notify_all(); }, .is_main_thread = [this] { return std::this_thread::get_id() == owner; }, .flush_main_jobs = [this] { return Flush(); }};
	}
	std::size_t Flush() {
		std::deque<agi::dispatch::Thunk> ready;
		{
			std::scoped_lock lock(mutex);
			ready.swap(tasks);
		}
		for (auto& task : ready)
			task();
		return ready.size();
	}
	template <class Predicate>
	void Until(Predicate done) {
		auto deadline = Clock::now() + std::chrono::seconds(15);
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				Require(changed.wait_until(lock, deadline, [&] { return !tasks.empty(); }), "Video details state deadline expired");
				task = std::move(tasks.front());
				tasks.pop_front();
			}
			task();
			Require(Clock::now() < deadline, "Video details callbacks exceeded deadline");
		}
	}
};
class Source final : public VideoProvider {
	bool minimal;
	std::shared_ptr<std::atomic<int>> living;

	public:
	Source(bool minimal, std::shared_ptr<std::atomic<int>> living) : minimal(minimal), living(std::move(living)) { ++*this->living; }
	~Source() override { --*living; }
	void GetFrame(int, VideoFrame& frame) override {
		frame.width = GetWidth();
		frame.height = GetHeight();
		frame.pitch = frame.width * 4;
		frame.flipped = false;
		frame.data.assign(static_cast<std::size_t>(frame.pitch) * frame.height, 80);
	}
	void SetColorSpace(std::string const&) override {}
	[[nodiscard]] int GetFrameCount() const override { return minimal ? 1 : 240; }
	[[nodiscard]] int GetWidth() const override { return 1280; }
	[[nodiscard]] int GetHeight() const override { return 720; }
	[[nodiscard]] double GetDAR() const override { return 16. / 9.; }
	[[nodiscard]] agi::vfr::Framerate GetFPS() const override { return agi::vfr::Framerate(int64_t{24000}, int64_t{1001}); }
	[[nodiscard]] std::vector<int> GetKeyFrames() const override { return {0}; }
	[[nodiscard]] std::string GetColorSpace() const override { return minimal ? "None" : "TV.709"; }
	[[nodiscard]] std::string GetRealColorSpace() const override { return minimal ? "None" : "PC.2020"; }
	[[nodiscard]] SourceFrameColorMetadata GetColorMetadata() const override {
		if (minimal)
			return {};
		return {.matrix = "BT.709", .primaries = "BT.2020", .transfer = "PQ", .range = SourceFrameColorRange::Limited};
	}
	[[nodiscard]] SourceFrameColorMetadata GetRealColorMetadata() const override {
		if (minimal)
			return {};
		return {.matrix = "BT.2020", .primaries = "BT.2020", .transfer = "PQ", .range = SourceFrameColorRange::Full};
	}
	[[nodiscard]] std::string GetNativeFormatDescription() const override { return minimal ? "" : "yuv420p10le 字幕"; }
	[[nodiscard]] std::string GetDecoderName() const override { return "Details decoder 日本語"; }
	[[nodiscard]] std::string GetWarning() const override { return minimal ? "" : "Color warning café / 字幕 / مرحبا"; }
};
class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path path;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { return path; }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected multi-open"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected save"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected directory chooser"); }
	agi::InteractionResult Request(agi::InteractionRequest const&) override { throw std::runtime_error("Unexpected interaction"); }
};
void ClosePosted(GuiWindow& window) {
	auto handle = windows::GetWindowsForm(window.GetNativeWindow())->GetWindowHandle();
	MSG message{};
	for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
		DispatchMessageW(&message);
	Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Details close exceeded message bound");
}
void Run() {
	smoke::RequireIsolatedKeyDesktop();
	std::ofstream report("video-details-result.txt");
	Queue queue;
	AppRuntime runtime;
	auto profile = std::filesystem::current_path() / "profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
	std::vector<std::string> errors;
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.main_queue_hooks = queue.Hooks();
	options.ui_timer_host = CreateUiTimerHost([&](auto const& error) { errors.push_back(Describe(error)); });
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), "Details runtime initialization failed: " + error);
	OPT_SET("Video/Open Audio")->SetBool(false);
	OPT_SET("Video/Detached/Enabled")->SetBool(false);
	OPT_SET("Audio/Medusa Timing Hotkeys")->SetBool(false);
	std::ofstream("details.ass") << "[Script Info]\nScriptType: v4.00+\nPlayResX: 1280\nPlayResY: 720\n"
									"[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
									"Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n"
									"[Events]\nDialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,\n";
	std::ofstream("details-hotkeys.json") << R"({"Video":{"video/details":["F6"]},"Default":{"video/details":["F6"]}})";
	SubtitleDocument document;
	document.Load("details.ass");
	SubtitleLoader loader;
	auto dialogs = std::make_shared<Dialogs>();
	auto living = std::make_shared<std::atomic<int>>(0);
	auto hotkeys = std::shared_ptr<agi::hotkey::Hotkey>(LoadEditorHotkeys("details-hotkeys.json", *config::opt));
	GuiWindow driver(theme::ThemeName::Window);
	GuiWindow owner(theme::ThemeName::Window);
	owner.SetClientSize(Size(1100, 900));
	std::unique_ptr<WorkspaceWindow> workspace;
	bool completed = false;
	std::string failure;
	GetApplication()->DelayExecuteInMainThread([&] {
		try {
			workspace = std::make_unique<WorkspaceWindow>(owner, document, loader, dialogs, dialogs, [&](auto const& error) { errors.push_back(Describe(error)); }, AudioSessionSourceFactory{}, AudioSessionPlayerFactory{}, [living](auto const& request, auto, auto const&) { return std::make_unique<Source>(request.path == "minimal.video", living); }, PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, std::shared_ptr<RowClipboard>{}, hotkeys);
			owner.ShowDeactivated();
			owner.ForceCalculateSizeImmediately();
			auto& video = workspace->Video();
			auto& commands = workspace->MediaCommands();
			auto *item = commands.GetMenuItem("video/details");
			Require(item && !item->GetEnabled(), "Details XML item missing or enabled without source");
			Require(commands.Execute("video/details") && !video.GetDetailsDialog(), "Disabled details command was not consumed");
			dialogs->path = agi::fs::path(L"字幕 café 日本語.video");
			commands.Execute("video/open");
			Require(video.Snapshot().opening && !item->GetEnabled(), "Details was enabled during source open");
			Require(commands.Execute("video/details") && !video.GetDetailsDialog(), "Opening guard created details");
			queue.Until([&] { return video.Snapshot().loaded && !video.Snapshot().opening && !video.Snapshot().frame_pending && !video.Snapshot().subtitles_pending; });
			smoke::CancelVideoPropertyPrompts(*workspace, owner, document, "TV.709", [&] { return queue.Flush(); });
			Require(item->GetEnabled(), "Loaded source did not enable XML details item");
			owner.GetGraphicsHost()->SetFocus(video.GetDisplayComposition());
			smoke::OwnedKeyIo(owner).Run(L"!KeyPress:F6");
			auto *details = video.GetDetailsDialog();
			Require(details && details->IsOpen() && !owner.GetEnabled(), "Native Video shortcut did not open modal details");
			Require(Narrow(workspace->Editor().GetStatusLabel(2)->GetText()) == "Show Video Details", "Details command caption was not published");
			std::array<std::string, 11> expected{
				"字幕 café 日本語.video", "24000/1001 (23.976 fps)", "1280x720 (16:9)", "240 frames (0:00:09.968)",
				"Details decoder 日本語", "Bgra8", "yuv420p10le 字幕",
				"matrix=BT.709,primaries=BT.2020,transfer=PQ,range=Limited",
				"matrix=BT.2020,primaries=BT.2020,transfer=PQ,range=Full",
				"PC.2020 -> TV.709", "Color warning café / 字幕 / مرحبا"};
			std::array<std::string, 11> expected_labels{"File name:", "FPS:", "Resolution:", "Length:", "Decoder:", "Source output mode:", "Source format:", "Render color metadata:", "Source color metadata:", "Matrix override:", "Warning:"};
			std::ofstream field_report("video-details-fields.txt");
			for (std::size_t index = 0; index < expected.size(); ++index) {
				auto *value = details->GetValue(index);
				Require(Narrow(details->GetLabel(index)->GetText()) == expected_labels[index], "Details label differs from wx");
				Require(Narrow(value->GetText()) == expected[index], "Details field mismatch at " + std::to_string(index) + ": " + Narrow(value->GetText()));
				Require(value->GetEditMode() == GuiDocumentEditMode::Selectable, "Details value is editable or unselectable");
				field_report << Narrow(details->GetLabel(index)->GetText()) << ' ' << Narrow(value->GetText()) << '\n';
			}
			field_report.close();
			Require(static_cast<bool>(field_report), "Could not write video details field evidence");
			smoke::CaptureWindow(*details->GetWindow(), "video-details-full.bmp");
			auto frame = video.Snapshot().requested_frame;
			Require(commands.Execute("video/frame/next") && video.Snapshot().requested_frame == frame, "Workspace command ran behind modal details");
			Require(commands.Execute("video/details", true) && video.GetDetailsDialog() == details, "Repeated details command replaced modal");
			smoke::OwnedKeyIo(*details->GetWindow()).Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
			ClosePosted(*details->GetWindow());
			Require(!details->IsOpen() && owner.GetEnabled(), "Escape failed to close details or restore owner");
			Require(commands.Execute("video/details", true) && !details->IsOpen() && video.GetDetailsDialog() == details, "Repeated details command reopened a closed dialog");
			smoke::OwnedKeyIo(owner).Run(L"!KeyPress:Alt+V");
			smoke::OwnedKeyIo(owner).Run(L"!KeyPress:V");
			details = video.GetDetailsDialog();
			Require(details && details->IsOpen(), "Existing XML Video Details menu leaf did not open its dialog");
			smoke::OwnedKeyIo(*details->GetWindow()).Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_RETURN));
			ClosePosted(*details->GetWindow());
			Require(!details->IsOpen() && owner.GetEnabled(), "OK keyboard action did not close details");
			report << "PASS VideoDetailsMatchesWxFieldsAndModalGuards\n"
				   << std::flush;
			workspace->SetVideoDetached(true);
			auto *detached = workspace->GetDetachedVideoWindow();
			detached->GetGraphicsHost()->SetFocus(video.GetDisplayComposition());
			smoke::OwnedKeyIo(*detached).Run(L"!KeyPress:F6");
			details = video.GetDetailsDialog();
			Require(details && details->IsOpen() && !owner.GetEnabled() && !detached->GetEnabled(), "Detached details did not disable both hosts");
			smoke::CaptureWindow(*details->GetWindow(), "video-details-detached.bmp");
			workspace->SetVideoDetached(false);
			Require(!video.GetDetailsDialog() && owner.GetEnabled(), "Reparent retained source-owned details or disabled owner");
			commands.Execute("video/details");
			video.Close();
			Require(!video.GetDetailsDialog() && owner.GetEnabled() && !item->GetEnabled(), "Source close retained details or command enablement");
			dialogs->path = "minimal.video";
			commands.Execute("video/open");
			queue.Until([&] { return video.Snapshot().loaded && !video.Snapshot().opening && !video.Snapshot().frame_pending && !video.Snapshot().subtitles_pending; });
			smoke::CancelVideoPropertyPrompts(*workspace, owner, document, "None", [&] { return queue.Flush(); });
			commands.Execute("video/details");
			details = video.GetDetailsDialog();
			Require(Narrow(details->GetValue(3)->GetText()) == "1 frame" && Narrow(details->GetValue(6)->GetText()) == "Unavailable", "Minimal source details defaults differ from wx");
			Require(Narrow(details->GetValue(7)->GetText()) == "matrix=Unknown,primaries=Unknown,transfer=Unknown,range=Unknown", "Unknown color metadata differs from wx");
			Require(!details->GetValue(9)->GetBoundsComposition()->GetParent()->GetVisible() && !details->GetValue(10)->GetBoundsComposition()->GetParent()->GetVisible(), "Optional metadata rows were not hidden");
			smoke::CaptureWindow(*details->GetWindow(), "video-details-minimal.bmp");
			video.CancelOpen();
			Require(!video.GetDetailsDialog() && owner.GetEnabled(), "CancelOpen retained details modal");
			commands.Execute("video/details");
			workspace.reset();
			queue.Flush();
			Require(owner.GetEnabled() && living->load() == 0, "Owner teardown retained modal state or provider");
			Require(errors.empty(), "Details smoke reported error: " + (errors.empty() ? std::string{} : errors.front()));
			report << "PASS VideoDetailsDetachedSourceAndOwnerLifetimes\nSTATUS passed\n"
				   << std::flush;
			completed = true;
		}
		catch (...) {
			failure = Describe(std::current_exception());
			workspace.reset();
			queue.Flush();
		}
		driver.Close();
	},
											   0);
	GetApplication()->Run(&driver);
	Require(failure.empty(), failure);
	Require(completed, "Details smoke closed before completion");
}
}
void GuiMain() {
	try {
		FakeClipboardService clipboard;
		GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto restore = agi::make_scope_exit([&] { GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		Require(GetCurrentController()->ClipboardService() == &clipboard, "Details smoke did not install mandatory process-local clipboard");
		Run();
	}
	catch (...) {
		std::ofstream("video-details-result.txt", std::ios::app) << "STATUS failed\n"
																 << Describe(std::current_exception()) << '\n';
	}
}
