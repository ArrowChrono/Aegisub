#include "gacui_owned_io.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "audio_provider_factory.h"
#include "include/aegisub/audio_player.h"
#include "options.h"
#include "perf_trace.h"
#include "skia/audio/skia_audio_presenter.h"
#include "ui/gacui/audio_skia_view.h"
#include "ui/gacui/audio_waveform.h"
#include "ui/gacui/audio_window.h"
#include "ui/gacui/keyboard_shortcuts.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/workspace_window.h"
#include "ui/gacui/workspace_layout.h"
#include "ui/gacui/workspace_media_commands.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/background_runner.h>
#include <libaegisub/color.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace aegisub::gacui;
using namespace aegisub::skia::audio;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using Microsoft::WRL::ComPtr;
using Pixels = std::vector<unsigned char>;
using Clock = std::chrono::steady_clock;
constexpr int SampleRate = 32768;
void Require(bool value, std::string_view reason) {
	if (!value)
		throw std::runtime_error(std::string(reason));
}
std::vector<MarkerFrame> TimingMarkersWithExactSeconds(ContentFrame const& frame, AudioWaveformSnapshot const& view, std::size_t timing_count) {
	Require(OPT_GET("Audio/Display/Draw/Seconds")->GetBool(), "Default enabled seconds were unexpectedly disabled in the native panel fixture");
	std::vector<int> expected;
	for (auto ms = static_cast<std::int64_t>(std::ceil(view.viewport_start_ms / 1000.0L)) * 1000;
		 ms < view.viewport_end_ms; ms += 1000) {
		auto const x = static_cast<int>(std::floor(static_cast<long double>(ms - view.viewport_start_ms) * frame.width / (view.viewport_end_ms - view.viewport_start_ms)));
		if (expected.empty() || expected.back() != x)
			expected.push_back(x);
	}
	std::vector<MarkerFrame> timing;
	std::vector<int> seconds;
	for (auto const& marker : frame.markers) {
		if (marker.line_style == MarkerLineStyle::Dotted) {
			Require(marker.width == 1 && marker.x == std::floor(marker.x) && marker.color == 0xFF0064FFu,
					"Default seconds must remain one-device-pixel dotted columns with their independent blue RGB");
			seconds.push_back(static_cast<int>(marker.x));
		}
		else
			timing.push_back(marker);
	}
	Require(seconds == expected, "Native panel seconds differ from independently enumerated whole seconds in the half-open viewport");
	Require(timing.size() == timing_count && frame.markers.size() == timing_count + expected.size(), "Native panel timing/video/keyframe or seconds marker counts differ");
	return timing;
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
		return "Unexpected Skia audio panel exception";
	}
}
void Hr(HRESULT result, std::string_view operation) {
	Require(SUCCEEDED(result), std::string(operation) + ": HRESULT " + std::to_string(result));
}
GuiLabel *VisibleLabel(GuiControl& root, std::string_view text) {
	if (!root.GetVisible())
		return nullptr;
	if (auto *label = dynamic_cast<GuiLabel *>(&root)) {
		auto value = vl::wtou8(label->GetText());
		std::string_view bytes(reinterpret_cast<char const *>(value.Buffer()), static_cast<std::size_t>(value.Length()));
		if (bytes.find(text) != std::string_view::npos)
			return label;
	}
	for (vl::vint i = 0; i < root.GetChildrenCount(); ++i)
		if (auto *label = VisibleLabel(*root.GetChild(i), text))
			return label;
	return nullptr;
}
void Pixel(Pixels const& pixels, int width, int height, int x, int y, std::uint32_t color, std::string_view reason) {
	Require(width > 0 && height > 0 && pixels.size() == static_cast<std::size_t>(width) * height * 4 && x >= 0 && y >= 0 && x < width && y < height, "Invalid panel pixel assertion bounds");
	auto offset = (static_cast<std::size_t>(y) * width + x) * 4;
	for (int channel = 0; channel < 3; ++channel) {
		int expected = static_cast<int>((color >> ((2 - channel) * 8)) & 255);
		if (std::abs(static_cast<int>(pixels[offset + channel]) - expected) > 2)
			throw std::runtime_error(std::string(reason) + ": x=" + std::to_string(x) + " y=" + std::to_string(y) + " channel=" + std::to_string(channel) + " expected=" + std::to_string(expected) + " actual=" + std::to_string(pixels[offset + channel]));
	}
	Require(pixels[offset + 3] == 255, "Panel output was not opaque");
}
void WritePpm(char const *name, Pixels const& pixels, int width, int height) {
	std::ofstream file(name, std::ios::binary);
	file << "P6\n"
		 << width << ' ' << height << "\n255\n";
	for (std::size_t i = 0; i < pixels.size(); i += 4)
		file.write(reinterpret_cast<char const *>(pixels.data() + i), 3);
	Require(static_cast<bool>(file), "Cannot write panel diagnostic pixels");
}
void WritePcm(char const *name, bool spectrum, bool invert = false) {
	std::ofstream file(name, std::ios::binary);
	auto put = [&](std::uint32_t value, int bytes) { for (int i = 0; i < bytes; ++i) file.put(static_cast<char>(value >> (i * 8))); };
	file.write("RIFF", 4);
	put(36 + SampleRate * 2, 4);
	file.write("WAVEfmt ", 8);
	put(16, 4);
	put(1, 2);
	put(1, 2);
	put(SampleRate, 4);
	put(SampleRate * 2, 4);
	put(2, 2);
	put(16, 2);
	file.write("data", 4);
	put(SampleRate * 2, 4);
	for (int i = 0; i < SampleRate; ++i) {
		int value = (i % 2 ? 24576 : 8192) * (i < SampleRate / 2 ? 1 : -1) * (invert ? -1 : 1);
		if (spectrum) {
			int frequency = i < SampleRate / 2 ? 512 : 2048;
			value = static_cast<int>(std::lround(24576.0 * std::sin(2.0 * std::numbers::pi * frequency * i / SampleRate)));
		}
		put(static_cast<std::uint16_t>(static_cast<std::int16_t>(value)), 2);
	}
	file.close();
	Require(static_cast<bool>(file), "Cannot create real PCM fixture");
}
class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path path;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { return path; }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected panel multi-open"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected panel save"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected panel directory prompt"); }
	agi::InteractionResult Request(agi::InteractionRequest const&) override { throw std::runtime_error("Unexpected panel interaction prompt"); }
};
struct PlayerControl {
	std::thread::id ui = std::this_thread::get_id();
	std::atomic<int> created = 0, destroyed = 0, plays = 0;
	std::atomic<bool> playing = false, wrong_thread = false;
	std::atomic<std::int64_t> current = 0, first = 0, end = 0;
};
class SilentPlayer final : public AudioPlayer {
	std::shared_ptr<PlayerControl> control;
	std::thread::id owner = std::this_thread::get_id();
	void CheckThread() {
		if (std::this_thread::get_id() != owner || owner == control->ui)
			control->wrong_thread = true;
	}

	public:
	SilentPlayer(agi::AudioProvider *provider, std::shared_ptr<PlayerControl> value) : AudioPlayer(provider), control(std::move(value)) {
		CheckThread();
		++control->created;
	}
	~SilentPlayer() override {
		CheckThread();
		++control->destroyed;
	}
	void Play(int64_t, int64_t) override { throw std::runtime_error("Unexpected uncancellable panel playback"); }
	void PlayWithCancellation(int64_t first, int64_t count, std::stop_token const& stop) override {
		CheckThread();
		if (stop.stop_requested())
			return;
		control->first = first;
		control->current = first;
		control->end = first + count;
		control->playing = true;
		++control->plays;
	}
	void Stop() override {
		CheckThread();
		control->playing = false;
	}
	bool IsPlaying() override {
		CheckThread();
		return control->playing;
	}
	int64_t GetCurrentPosition() override {
		CheckThread();
		return control->current;
	}
	int64_t GetEndPosition() override {
		CheckThread();
		return control->end;
	}
	void SetEndPosition(int64_t value) override {
		CheckThread();
		control->end = value;
	}
	void SetVolume(double) override { CheckThread(); }
};
AudioSessionPlayerFactory PlayerFactory(std::shared_ptr<PlayerControl> player) {
	return [player = std::move(player)](agi::AudioProvider *source) { return std::make_unique<SilentPlayer>(source, player); };
}
class Gate {
	std::mutex mutex;
	std::condition_variable changed;
	bool entered = false, released = false;

	public:
	void Enter() {
		std::unique_lock lock(mutex);
		entered = true;
		changed.notify_all();
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return released; }), "Panel gate exceeded finite deadline");
	}
	void WaitEntered() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return entered; }), "Panel worker did not enter gate");
	}
	void Release() {
		std::scoped_lock lock(mutex);
		released = true;
		changed.notify_all();
	}
};
struct ReadControl {
	std::atomic<int> remaining = 0, failures = 0;
};
class FailingPcm final : public agi::AudioProvider {
	std::unique_ptr<agi::AudioProvider> source;
	std::shared_ptr<ReadControl> control;
	void FillBuffer(void *target, int64_t start, int64_t count) const override {
		if (control->remaining > 0) {
			--control->remaining;
			++control->failures;
			throw agi::AudioDecodeError("controlled panel PCM analysis failure");
		}
		source->GetAudioChecked(target, start, count);
	}

	public:
	FailingPcm(std::unique_ptr<agi::AudioProvider> provider, std::shared_ptr<ReadControl> value) : source(std::move(provider)), control(std::move(value)) {
		channels = source->GetChannels();
		sample_rate = source->GetSampleRate();
		bytes_per_sample = source->GetBytesPerSample();
		float_samples = source->AreSamplesFloat();
		num_samples = source->GetNumSamples();
		decoded_samples = source->GetDecodedSamples();
	}
};
struct Panel {
	GuiWindow window{theme::ThemeName::Window};
	std::shared_ptr<Dialogs> dialogs = std::make_shared<Dialogs>();
	std::shared_ptr<PlayerControl> player = std::make_shared<PlayerControl>();
	std::unique_ptr<AudioWindow> audio;
	smoke::OwnedKeyIo io{window};
	Panel(ExceptionHandler error, AudioSessionSourceFactory source = {}) {
		window.SetClientSize(Size(920, 420));
		audio = std::make_unique<AudioWindow>(window, dialogs, std::move(error), nullptr, std::move(source), PlayerFactory(player));
		window.ShowDeactivated();
		window.ForceCalculateSizeImmediately();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		Require(audio->UsesSkiaAudio() && audio->SkiaView(), "Configured main audio panel did not select Skia");
	}
	~Panel() {
		audio.reset();
		window.Hide();
	}
};
struct Composed {
	Pixels pixels;
	int width = 0, height = 0;
	int left = 0, top = 0, right = 0, bottom = 0;
};
Composed Compose(AudioWindow& audio, GuiWindow& window, Rect bounds, float dpi) {
	auto *provider2d = elements_windows_d2d::GetWindowsDirect2DObjectProvider();
	auto *parent_rt = provider2d->GetNativeWindowDirect2DRenderTarget(window.GetNativeWindow());
	Require(parent_rt, "Native panel parent has no actual D2D target");
	ComPtr<ID2D1Device> device2d;
	ComPtr<ID3D11Device> device3d;
	{
		ComPtr<ID2D1DeviceContext> parent;
		Hr(parent_rt->QueryInterface(IID_PPV_ARGS(&parent)), "Query actual parent D2D context");
		parent->GetDevice(&device2d);
		ComPtr<ID2D1Image> image;
		parent->GetTarget(&image);
		Require(image.Get(), "Actual parent target is empty");
		ComPtr<ID2D1Bitmap1> bitmap;
		Hr(image.As(&bitmap), "Query parent target bitmap");
		ComPtr<IDXGISurface> dxgi;
		Hr(bitmap->GetSurface(&dxgi), "Query parent surface");
		Hr(dxgi->GetDevice(IID_PPV_ARGS(&device3d)), "Query parent D3D device");
	}
	Composed result;
	result.left = static_cast<int>(bounds.x1 * dpi / 96.0);
	result.top = static_cast<int>(bounds.y1 * dpi / 96.0);
	result.right = static_cast<int>(bounds.x2 * dpi / 96.0);
	result.bottom = static_cast<int>(bounds.y2 * dpi / 96.0);
	result.width = static_cast<int>(std::ceil(bounds.x2 * dpi / 96.0)) + 16;
	result.height = static_cast<int>(std::ceil(bounds.y2 * dpi / 96.0)) + 16;
	ComPtr<ID2D1DeviceContext> context;
	Hr(device2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &context), "Create independent parent-device context");
	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = result.width;
	desc.Height = result.height;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	ComPtr<ID3D11Texture2D> texture;
	Hr(device3d->CreateTexture2D(&desc, nullptr, &texture), "Create panel composition texture");
	ComPtr<IDXGISurface> dxgi;
	Hr(texture.As(&dxgi), "Query panel composition surface");
	auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
	ComPtr<ID2D1Bitmap1> target;
	Hr(context->CreateBitmapFromDxgiSurface(dxgi.Get(), &properties, &target), "Create panel D2D target");
	context->SetTarget(target.Get());
	context->SetDpi(dpi, dpi);
	context->SetTransform(D2D1::Matrix3x2F::Identity());
	context->BeginDraw();
	context->Clear(D2D1::ColorF(17.f / 255, 31.f / 255, 47.f / 255, 1));
	// Match the pinned GacUI parent clip, including partial edge coverage.
	context->PushAxisAlignedClip(D2D1::RectF(static_cast<float>(bounds.x1), static_cast<float>(bounds.y1), static_cast<float>(bounds.x2), static_cast<float>(bounds.y2)), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
	auto element = audio.Waveform().GetComposition()->GetOwnedElement().Cast<elements::GuiDirect2DElement>();
	Require(element.Obj(), "Main audio pane did not own the Skia D2D composition element");
	elements::GuiDirect2DElementEventArgs args(element.Obj(), context.Get(), provider2d->GetDirectWriteFactory(), provider2d->GetDirect2DFactory(), bounds);
	element->Rendering.Execute(args);
	context->PopAxisAlignedClip();
	Hr(context->EndDraw(), "Finish real panel D2D composition");
	D2D1_MATRIX_3X2_F transform{};
	context->GetTransform(&transform);
	Require(transform._11 == 1 && transform._22 == 1 && transform._12 == 0 && transform._21 == 0 && transform._31 == 0 && transform._32 == 0, "Panel composition leaked parent transform");
	context->SetTarget(nullptr);
	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	Hr(device3d->CreateTexture2D(&desc, nullptr, &staging), "Create panel staging texture");
	ComPtr<ID3D11DeviceContext> dc;
	device3d->GetImmediateContext(&dc);
	dc->CopyResource(staging.Get(), texture.Get());
	D3D11_MAPPED_SUBRESOURCE mapped{};
	Hr(dc->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Read actual D2D panel pixels");
	auto unmap = agi::make_scope_exit([&] { dc->Unmap(staging.Get(), 0); });
	result.pixels.resize(static_cast<std::size_t>(result.width) * result.height * 4);
	for (int y = 0; y < result.height; ++y) {
		auto *row = static_cast<unsigned char const *>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch;
		for (int x = 0; x < result.width; ++x) {
			auto offset = (static_cast<std::size_t>(y) * result.width + x) * 4;
			result.pixels[offset] = row[x * 4 + 2];
			result.pixels[offset + 1] = row[x * 4 + 1];
			result.pixels[offset + 2] = row[x * 4];
			result.pixels[offset + 3] = row[x * 4 + 3];
		}
	}
	return result;
}
class PanelSmoke {
	std::ofstream report{"skia-audio-window-result.txt"};
	std::ofstream popup_diagnostics{"skia-audio-window-popup.txt"};
	std::vector<std::string> errors;
	MainQueue queue{[this](std::exception_ptr const& error) { errors.push_back(Describe(error)); }};
	std::shared_ptr<UiTimerHost> timers = CreateUiTimerHost([this](std::exception_ptr const& error) { errors.push_back(Describe(error)); });
	AppRuntime runtime;
	GuiWindow driver{theme::ThemeName::Window};
	bool completed = false;
	std::string failure;
	ExceptionHandler Handler() {
		return [this](std::exception_ptr const& error) { errors.push_back(Describe(error)); };
	}
	void CheckErrors() { Require(errors.empty(), errors.empty() ? "" : errors.back()); }
	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	template <class Predicate>
	void Until(Predicate&& done, std::string_view phase) {
		auto deadline = Clock::now() + std::chrono::seconds(10);
		while (!done()) {
			Require(Clock::now() < deadline, "Panel UI condition exceeded finite deadline: " + std::string(phase));
			Require(GetApplication()->RunOneCycle(), "Unexpected native quit in panel suite");
			CheckErrors();
		}
	}
	void Mouse(smoke::OwnedKeyIo& io, GuiGraphicsComposition *composition, wchar_t const *action, int x, int y) {
		auto origin = composition->GetGlobalBounds().LeftTop();
		io.Run(vl::WString(action) + vl::itow(origin.x + x) + L"," + vl::itow(origin.y + y));
		queue.Flush();
		CheckErrors();
	}
	void Click(smoke::OwnedKeyIo& io, GuiButton *button) {
		Require(button && button->GetEnabled() && button->GetVisible(), "Required panel button disabled/hidden");
		auto *composition = button->GetBoundsComposition();
		auto bounds = composition->GetGlobalBounds();
		Mouse(io, composition, L"!LeftClick:", static_cast<int>(bounds.Width() / 2), static_cast<int>(bounds.Height() / 2));
	}
	void WorkspaceAudioCommand(smoke::OwnedKeyIo& io, GuiWindow& input_window, WorkspaceWindow& workspace, char const *command) {
		Require(static_cast<bool>(popup_diagnostics), "Could not write native workspace Audio popup diagnostics");
		workspace.MediaCommands().RefreshState();
		auto *owner = workspace.MediaCommands().GetMenuButton(true);
		auto diagnose = [&](char const *phase) {
			auto bounds = owner->GetBoundsComposition()->GetGlobalBounds();
			auto *host = owner->GetRelatedControlHost();
			auto *native = host ? host->GetNativeWindow() : nullptr;
			auto *input_native = input_window.GetNativeWindow();
			auto handle = native ? windows::GetWindowsForm(native)->GetWindowHandle() : nullptr;
			auto input_handle = input_native ? windows::GetWindowsForm(input_native)->GetWindowHandle() : nullptr;
			RECT client{};
			bool const client_known = input_handle && GetClientRect(input_handle, &client);
			popup_diagnostics << "DIAGNOSTIC audio-popup phase=" << phase << " command=" << command
							  << " enabled=" << owner->GetEnabled() << " visually_enabled=" << owner->GetVisuallyEnabled()
							  << " visible=" << owner->GetVisible() << " eventually_visible=" << owner->GetBoundsComposition()->GetEventuallyVisible()
							  << " bounds=" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2
							  << " host_hwnd=" << handle << " input_hwnd=" << input_handle
							  << " input_enabled=" << (input_handle && IsWindowEnabled(input_handle))
							  << " input_visible=" << (input_handle && IsWindowVisible(input_handle))
							  << " client_known=" << client_known << " client=" << client.left << ',' << client.top << ',' << client.right << ',' << client.bottom
							  << " opening=" << owner->GetSubMenuOpening() << " popup_present=" << (owner->GetToolstripSubMenu() != nullptr);
			if (input_native) {
				auto point = input_native->Convert(Point((bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2));
				popup_diagnostics << " mapped_center=" << point.x.value << ',' << point.y.value;
			}
			popup_diagnostics << '\n'
							  << std::flush;
		};
		diagnose("before");
		Click(io, owner);
		diagnose("after");
		Require(owner->GetSubMenuOpening(), "Native workspace Audio input did not open its popup");
		auto *popup = owner->GetToolstripSubMenu();
		popup->ForceCalculateSizeImmediately();
		auto *item = workspace.MediaCommands().GetMenuItem(command);
		Require(item && item->GetRelatedControlHost() == popup, "Required workspace Audio command has no owned native popup");
		smoke::OwnedKeyIo popup_io(*popup);
		Click(popup_io, item);
		if (auto *native = popup->GetNativeWindow()) {
			auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
			MSG message{};
			for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&message);
			Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Panel Audio-popup close exceeded its finite bound");
		}
		Require(!owner->GetSubMenuOpening(), "Native workspace Audio command did not close its popup");
	}
	void ClickEditor(smoke::OwnedKeyIo& io, EditorWindow& editor, GuiButton *button) {
		auto *popup = dynamic_cast<GuiToolstripMenu *>(button->GetRelatedControlHost());
		if (!popup) {
			Click(io, button);
			return;
		}
		Require(button->GetEnabled() && button->GetVisible(), "Required panel editor menu item disabled/hidden");
		WorkspaceLayout *layout = nullptr;
		for (GuiControl *control = editor.GetTextEditor(); control && !layout; control = control->GetParent())
			layout = dynamic_cast<WorkspaceLayout *>(control);
		Require(layout, "Panel editor menu has no generated workspace layout");
		GuiToolstripButton *root_menu = nullptr;
		for (auto const& [name, item] : layout->GetMenuView().top_level) {
			if (item->GetToolstripSubMenu() == popup)
				root_menu = item;
			for (auto *control : item->GetToolstripSubMenu()->GetToolstripItems())
				if (auto *child = dynamic_cast<GuiToolstripButton *>(control); child && child->GetToolstripSubMenu() == popup)
					root_menu = item;
		}
		Require(root_menu, "Panel editor action is not owned by a native workspace menu");
		Click(io, root_menu);
		Require(root_menu->GetSubMenuOpening(), "Native panel workspace-menu input did not open its popup");
		auto *root_popup = root_menu->GetToolstripSubMenu();
		root_popup->ForceCalculateSizeImmediately();
		smoke::OwnedKeyIo root_io(*root_popup);
		if (popup != root_popup) {
			GuiToolstripButton *owner = nullptr;
			for (auto *control : root_popup->GetToolstripItems()) {
				auto *item = dynamic_cast<GuiToolstripButton *>(control);
				if (item && item->GetToolstripSubMenu() == popup)
					owner = item;
			}
			Require(owner && owner->GetEnabled(), "The panel editor menu action has no actionable workspace-menu owner");
			Click(root_io, owner);
			Require(owner->GetSubMenuOpening(), "Native panel workspace-menu input did not open its nested popup");
		}
		popup->ForceCalculateSizeImmediately();
		Require(button->GetBoundsComposition()->GetEventuallyVisible(), "Native panel editor menu input addressed a hidden item");
		smoke::OwnedKeyIo popup_io(*popup);
		Click(popup_io, button);
		for (auto *closed : {popup, root_popup}) {
			if (auto *native = closed->GetNativeWindow()) {
				auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
				MSG message{};
				for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
					DispatchMessageW(&message);
				Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Panel Workspace-popup close exceeded its finite bound");
			}
		}
		Require(!root_menu->GetSubMenuOpening(), "Native panel editor menu action did not close its workspace popup");
	}
	void Open(Panel& panel, char const *path) {
		panel.dialogs->path = path;
		Click(panel.io, panel.audio->GetButton(AudioAction::Open));
		Until([&] { return !panel.audio->Snapshot().opening; }, "open PCM");
		Require(panel.audio->Snapshot().loaded && panel.audio->Snapshot().path == path && panel.audio->Snapshot().last_open.opened, "Panel did not accept real PCM source");
	}
	Composed Draw(AudioWindow& audio, GuiWindow& window, Rect bounds = {}, float dpi = 0) {
		if (bounds.Width() == 0)
			bounds = audio.Waveform().GetComposition()->GetGlobalBounds();
		if (dpi == 0) {
			auto *rt = elements_windows_d2d::GetWindowsDirect2DObjectProvider()->GetNativeWindowDirect2DRenderTarget(window.GetNativeWindow());
			Require(rt, "No native DPI for panel composition");
			float dpi_y = 96;
			rt->GetDpi(&dpi, &dpi_y);
			Require(dpi == dpi_y, "Panel fixture requires equal native X/Y DPI");
		}
		auto deadline = Clock::now() + std::chrono::seconds(10);
		for (;;) {
			queue.Flush();
			auto pixels = Compose(audio, window, bounds, dpi);
			CheckErrors();
			auto state = audio.SkiaView()->DebugSnapshot();
			auto const& content = audio.ContentData();
			if (state.frame && !state.pending && !content.pending && state.request_id == content.request_id && (!audio.Snapshot().loaded || state.request_id || !state.error.empty()))
				return pixels;
			if (Clock::now() >= deadline) {
				std::ofstream diagnostic("panel-composition-timeout.txt");
				diagnostic << "view request=" << state.request_id << " source=" << state.source_generation << " pending=" << state.pending << " error=" << state.error
						   << "\ncontent request=" << content.request_id << " source=" << content.source_generation << " pending=" << content.pending << " tiles=" << content.tiles.size() << " error=" << content.error
						   << "\nviewport=" << state.viewport.target_width << ',' << state.viewport.target_height << " surface=" << state.surface.width << ',' << state.surface.height
						   << "\ngeneration=" << content.viewport.generation.provider << "," << content.viewport.generation.analysis
						   << "\noptions=" << OPT_GET("Audio/Renderer/Spectrum/Input Format")->GetInt() << "," << OPT_GET("Audio/Renderer/Spectrum/Mono Mix Mode")->GetInt() << "," << OPT_GET("Audio/Renderer/Spectrum/Computation Mode")->GetInt() << "," << OPT_GET("Audio/Renderer/Spectrum/FreqCurve")->GetInt()
						   << "\nloaded=" << audio.Snapshot().loaded << " opening=" << audio.Snapshot().opening << '\n';
				throw std::runtime_error("Panel composition/content did not settle before finite deadline");
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}
	void CompareParent(AudioWindow& audio, Composed const& composed) {
		auto state = audio.SkiaView()->DebugSnapshot();
		auto pixels = audio.SkiaView()->CaptureRgba();
		Require(state.surface.width > 0 && state.surface.height > 0 && pixels.size() == static_cast<std::size_t>(state.surface.width) * state.surface.height * 4 && !state.surface.failed && state.surface.drawn_revision == state.surface.content_revision, "Panel has no acknowledged opaque Skia frame");
		Require(state.surface.width == composed.right - composed.left && state.surface.height == composed.bottom - composed.top,
				"Parent destination and retained source disagree on absolute physical edges");
		// A one-to-one destination maps each fully covered parent pixel to the
		// same source texel, even with LINEAR retained. Exclude only the outer
		// pixel ring, where the real PER_PRIMITIVE clip may partially cover a
		// pixel. Interior samples must be byte-exact, not bilinear predictions.
		for (int y = composed.top + 1; y < composed.bottom - 1; ++y) {
			for (int x = composed.left + 1; x < composed.right - 1; ++x) {
				auto source = (static_cast<std::size_t>(y - composed.top) * state.surface.width + x - composed.left) * 4;
				auto target = (static_cast<std::size_t>(y) * composed.width + x) * 4;
				Require(pixels[source + 3] == 255 && composed.pixels[target + 3] == 255, "Main panel retained transparent output");
				for (int channel = 0; channel < 3; ++channel) {
					Require(composed.pixels[target + channel] == pixels[source + channel],
							"One-to-one parent composition changed a source texel: x=" + std::to_string(x) + " y=" + std::to_string(y) + " channel=" + std::to_string(channel) + " expected=" + std::to_string(pixels[source + channel]) + " actual=" + std::to_string(composed.pixels[target + channel]));
				}
			}
		}
		Pixel(composed.pixels, composed.width, composed.height, 0, 0, 0xFF111F2F, "Panel altered unrelated parent pixels");
		Require(audio.WaveformData().request_id == 0 && !audio.WaveformData().columns, "Skia main path secretly requested legacy waveform summaries");
	}
	void WavePixels(AudioWindow& audio, bool inverted = false) {
		auto state = audio.SkiaView()->DebugSnapshot();
		auto const& frame = *state.frame;
		auto pixels = audio.SkiaView()->CaptureRgba();
		WritePpm("panel-waveform-fbo.ppm", pixels, state.surface.width, state.surface.height);
		Require(frame.kind == ContentKind::Waveform && !frame.tiles.empty(), "Main waveform frame lacks real worker payloads");
		int x1 = static_cast<int>(frame.width / 4), x2 = static_cast<int>(frame.width * 3 / 4);
		int center = static_cast<int>(frame.y + frame.height / 2);
		int offset = static_cast<int>(frame.height * .30f * frame.amplitude);
		Require(offset > 2 && offset < frame.height / 2, "Fixture amplitude has no distinct peak-only region");
		int top = center - offset, bottom = center + offset;
		Pixel(pixels, state.surface.width, state.surface.height, x1, inverted ? bottom : top, frame.waveform_peak_color, "Independent positive PCM peak");
		Pixel(pixels, state.surface.width, state.surface.height, x1, inverted ? top : bottom, frame.background_color, "PCM positive half unexpectedly drew negative amplitude");
		Pixel(pixels, state.surface.width, state.surface.height, x2, inverted ? top : bottom, frame.waveform_peak_color, "Independent negative PCM peak");
		Pixel(pixels, state.surface.width, state.surface.height, x2, inverted ? bottom : top, frame.background_color, "PCM negative half unexpectedly drew positive amplitude");
	}
	void DefaultWaveform();
	void Modes();
	void Replacement();
	void Geometry();
	void DraftInput();
	void Playback();
	void ContentFailure();

	public:
	~PanelSmoke() {
		queue.Flush();
		driver.Hide();
		runtime.Shutdown();
		queue.Close();
	}
	void Run();
};
void PanelSmoke::DefaultWaveform() {
	OPT_SET("Audio/Spectrum")->SetBool(false);
	Panel panel(Handler());
	Open(panel, "panel-waveform.wav");
	auto& audio = *panel.audio;
	audio.Waveform().SetViewport(0, 1000);
	auto parent = Draw(audio, panel.window);
	CompareParent(audio, parent);
	WavePixels(audio);
	Require(!audio.IsSpectrum() && audio.Snapshot().sample_rate == SampleRate && audio.Snapshot().total_samples == SampleRate && audio.Snapshot().selected_provider == "PCM" && panel.player->created == 1 && !panel.player->wrong_thread, "Configured panel bypassed real PCM metadata/player ownership");
	bool visible_child = false;
	auto hwnd = windows::GetWindowsForm(panel.window.GetNativeWindow())->GetWindowHandle();
	EnumChildWindows(hwnd, [](HWND child, LPARAM state) -> BOOL {if(IsWindowVisible(child))*reinterpret_cast<bool*>(state)=true;return TRUE; }, reinterpret_cast<LPARAM>(&visible_child));
	Require(!visible_child, "Main Skia audio owns a separately visible child HWND");
	WritePpm("panel-waveform-parent.ppm", parent.pixels, parent.width, parent.height);
	Pass("SkiaAudioWindowDefaultPcmWaveformReachesParentD2D");
}
void PanelSmoke::Modes() {
	perf_trace::InitializeAt("panel-mode-trace", "gacui-panel-smoke", "audio");
	auto stop_trace = agi::make_scope_exit([] { perf_trace::Shutdown(); });
	OPT_SET("Audio/Spectrum")->SetBool(false);
	Panel panel(Handler());
	Open(panel, "panel-spectrum.wav");
	auto& audio = *panel.audio;
	audio.Waveform().SetViewport(0, 1000);
	Draw(audio, panel.window);
	auto previous = audio.ContentData();
	auto generation = audio.Snapshot().source_generation;
	Click(panel.io, audio.GetButton(AudioAction::ToggleSpectrum));
	Require(audio.IsSpectrum() && OPT_GET("Audio/Spectrum")->GetBool(), "Native mode button did not persist the existing spectrum option");
	auto parent = Draw(audio, panel.window);
	CompareParent(audio, parent);
	auto state = audio.SkiaView()->DebugSnapshot();
	auto const& frame = *state.frame;
	auto const& plan = *frame.spectrum_band_plan;
	Require(frame.kind == ContentKind::Spectrum && audio.ContentData().request_id != previous.request_id && frame.generation != previous.viewport.generation && audio.Snapshot().source_generation == generation && panel.player->created == 1, "Mode change reopened the source or retained old waveform analysis");
	auto band_for = [&](int frequency) {auto bin=static_cast<std::uint32_t>(frequency*2*plan.bin_count/SampleRate);for(std::size_t band=0;band<plan.bands.size();++band){auto const& value=plan.bands[band];if(bin>=value.first && bin<=value.last)return static_cast<int>(band);}throw std::runtime_error("Spectrum plan omitted a fixture frequency"); };
	auto pixels = audio.SkiaView()->CaptureRgba();
	int low = band_for(512), high = band_for(2048);
	Require(low != high, "Spectrum bands cannot distinguish fixture frequencies");
	int x1 = static_cast<int>(frame.width / 4), x2 = static_cast<int>(frame.width * 3 / 4);
	int ylow = static_cast<int>(frame.y + frame.height) - 1 - low, yhigh = static_cast<int>(frame.y + frame.height) - 1 - high;
	auto distance = [&](int x, int y, std::uint32_t color) {auto offset=(static_cast<std::size_t>(y)*state.surface.width+x)*4;int result=0;for(int channel=0;channel<3;++channel)result+=std::abs(static_cast<int>(pixels[offset+channel])-static_cast<int>((color>>((2-channel)*8))&255));return result; };
	auto quiet = frame.spectrum_palette->colors[0];
	Require(distance(x1, ylow, quiet) > 40 && distance(x2, yhigh, quiet) > 40, "Real two-frequency PCM did not produce its independent hot spectrum bands");
	Pixel(pixels, state.surface.width, state.surface.height, x1, yhigh, quiet, "Low-frequency half leaked into high band");
	Pixel(pixels, state.surface.width, state.surface.height, x2, ylow, quiet, "High-frequency half leaked into low band");
	WritePpm("panel-spectrum-parent.ppm", parent.pixels, parent.width, parent.height);
	// Real owned popup routing, not direct option writes, exercises the wx CH controls.
	constexpr std::array option_names{"Audio/Renderer/Spectrum/Input Format", "Audio/Renderer/Spectrum/Mono Mix Mode",
									  "Audio/Renderer/Spectrum/Computation Mode", "Audio/Renderer/Spectrum/FreqCurve"};
	std::array<std::int64_t, 4> saved{};
	for (std::size_t i = 0; i < saved.size(); ++i)
		saved[i] = OPT_GET(option_names[i])->GetInt();
	auto restore_options = agi::make_scope_exit([&] {
		for (std::size_t i = 0; i < saved.size(); ++i)
			OPT_SET(option_names[i])->SetInt(saved[i]);
	});
	auto ready_popup = [&](GuiToolstripMenu *popup) {
		auto *native = popup->GetNativeWindow();
		Require(native && popup->GetOpening(), "CH input requires an open native popup");
		auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
		popup->ForceCalculateSizeImmediately();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		smoke::FlushOwnedWindowTasks(*popup);
		popup->ForceCalculateSizeImmediately();
		Require(popup->GetNativeWindow() == native && windows::GetWindowsForm(native)->GetWindowHandle() == handle && popup->GetOpening(), "CH popup identity changed while settling layout");
		return handle;
	};
	auto require_target = [&](GuiToolstripMenu *popup, GuiControl *target, HWND handle) {
		Require(target && target->GetRelatedControlHost() == popup && target->GetVisuallyEnabled() && target->GetBoundsComposition()->GetEventuallyVisible(), "CH target is not actionable in its owning popup");
		auto *native = popup->GetNativeWindow();
		Require(native && windows::GetWindowsForm(native)->GetWindowHandle() == handle && IsWindowVisible(handle) && IsWindowEnabled(handle), "CH target native owner is not ready");
		auto const bounds = target->GetBoundsComposition()->GetGlobalBounds();
		auto const first = native->Convert(bounds.LeftTop());
		auto const last = native->Convert(bounds.RightBottom());
		auto const center = native->Convert(Point(bounds.x1 + bounds.Width() / 2, bounds.y1 + bounds.Height() / 2));
		RECT client{};
		Require(GetClientRect(handle, &client), "Cannot inspect CH target native client bounds");
		popup_diagnostics << "CH target hwnd=" << handle << " bounds=" << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2
						  << " native_bounds=" << first.x.value << ',' << first.y.value << ',' << last.x.value << ',' << last.y.value
						  << " native_center=" << center.x.value << ',' << center.y.value << " client=" << client.left << ',' << client.top << ',' << client.right << ',' << client.bottom << '\n'
						  << std::flush;
		Require(bounds.Width() > 0 && bounds.Height() > 0 && first.x.value >= client.left && first.y.value >= client.top && last.x.value <= client.right && last.y.value <= client.bottom &&
					center.x.value >= client.left && center.x.value < client.right && center.y.value >= client.top && center.y.value < client.bottom,
				"CH target lies outside its actual native popup client");
	};
	auto drain_closed_popups = [](auto const& handles) {
		for (auto handle : handles) {
			MSG message{};
			for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
				DispatchMessageW(&message);
			Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE) && !IsWindowVisible(handle), "CH popup close exceeded its finite native transaction bound");
		}
	};
	auto open_options = [&] {
		Click(panel.io, audio.GetButton(AudioAction::SpectrumOptions));
		auto *menu = dynamic_cast<GuiToolstripMenu *>(GetOwnedPopup(panel.window));
		Require(menu && menu->GetOpening() && menu->GetNativeWindow()->GetParent() == panel.window.GetNativeWindow(), "CH did not open its native owned popup");
		ready_popup(menu);
		return menu;
	};
	auto group_at = [](GuiToolstripMenu *menu, int index) {
		auto *group = dynamic_cast<GuiToolstripButton *>(menu->GetToolstripItems().Get(index));
		Require(group && group->GetToolstripSubMenu(), "CH option group has no submenu");
		return group;
	};
	auto select_option = [&](int group_index, int value) {
		std::ofstream("panel-mode-stage.txt", std::ios::app) << "select " << group_index << "," << value << "\n";
		auto *menu = open_options();
		auto *group = group_at(menu, group_index);
		auto menu_handle = windows::GetWindowsForm(menu->GetNativeWindow())->GetWindowHandle();
		require_target(menu, group, menu_handle);
		smoke::OwnedKeyIo menu_io(*menu);
		auto const bounds = group->GetBoundsComposition()->GetGlobalBounds();
		Mouse(menu_io, group->GetBoundsComposition(), L"!MouseMove:", static_cast<int>(bounds.Width() / 2), static_cast<int>(bounds.Height() / 2));
		auto *submenu = group->GetToolstripSubMenu();
		Require(submenu->GetOpening() && submenu->GetNativeWindow()->GetParent() == menu->GetNativeWindow(), "Native CH hover did not open its owned submenu");
		auto submenu_handle = ready_popup(submenu);
		auto *choice = dynamic_cast<GuiToolstripButton *>(submenu->GetToolstripItems().Get(value));
		Require(choice && choice->GetEnabled(), "Required CH choice is disabled");
		require_target(submenu, choice, submenu_handle);
		smoke::OwnedKeyIo choice_io(*submenu);
		Click(choice_io, choice);
		drain_closed_popups(std::array{submenu_handle, menu_handle});
		Until([&] { return !menu->GetOpening() && !submenu->GetOpening(); }, "CH popup dismissal");
		queue.Flush();
		Require(OPT_GET(option_names[group_index])->GetInt() == value, "Native CH choice did not update its existing shared option");
	};
	select_option(0, 0);
	select_option(2, 0);
	{
		auto *menu = open_options();
		auto *mix = group_at(menu, 1)->GetToolstripSubMenu();
		Require(!mix->GetToolstripItems().Get(1)->GetEnabled() && !mix->GetToolstripItems().Get(2)->GetEnabled() && !group_at(menu, 3)->GetEnabled(),
				"s16/legacy CH options exposed inapplicable frequency-bin or frequency-curve controls");
		auto handle = windows::GetWindowsForm(menu->GetNativeWindow())->GetWindowHandle();
		menu->Hide();
		drain_closed_popups(std::array{handle});
		Until([&] { return !menu->GetOpening(); }, "close CH dependency check");
	}
	select_option(0, 1);
	select_option(1, 2);
	select_option(2, 1);
	select_option(3, 4);
	Draw(audio, panel.window);
	Require(audio.ContentData().viewport.kind == ContentKind::Spectrum && audio.Snapshot().source_generation == generation && panel.player->created == 1,
			"CH configuration failed to redraw spectrum or reopened the provider/player");

	Click(panel.io, audio.GetButton(AudioAction::ToggleSpectrum));
	auto restored_parent = Draw(audio, panel.window);
	CompareParent(audio, restored_parent);
	Require(!audio.IsSpectrum() && !OPT_GET("Audio/Spectrum")->GetBool() && audio.SkiaView()->DebugSnapshot().frame->kind == ContentKind::Waveform && audio.Snapshot().source_generation == generation && panel.player->created == 1, "Returning to waveform did not preserve source identity");
	auto restored = audio.SkiaView()->DebugSnapshot();
	auto restored_pixels = audio.SkiaView()->CaptureRgba();
	// The 2048-Hz half covers complete positive and negative cycles per column.
	// These peak-only regions were quiet in the preceding spectrum image.
	auto const& wave = *restored.frame;
	int wave_x = static_cast<int>(wave.width * 3 / 4);
	int center = static_cast<int>(wave.y + wave.height / 2);
	int peak_offset = static_cast<int>(wave.height * .30f);
	Pixel(restored_pixels, restored.surface.width, restored.surface.height, wave_x, center - peak_offset, wave.waveform_peak_color, "Waveform mode return lost positive sine peaks");
	Pixel(restored_pixels, restored.surface.width, restored.surface.height, wave_x, center + peak_offset, wave.waveform_peak_color, "Waveform mode return retained stale spectrum pixels");
	Pixel(restored_pixels, restored.surface.width, restored.surface.height, wave_x, static_cast<int>(wave.y + wave.height * .05f), wave.background_color, "Restored waveform drew outside the independent sine amplitude");
	// A newly constructed Configured panel also respects a true saved option.
	OPT_SET("Audio/Spectrum")->SetBool(true);
	{
		Panel configured(Handler());
		Require(configured.audio->IsSpectrum(), "Configured panel ignored the true profile spectrum option");
	}
	OPT_SET("Audio/Spectrum")->SetBool(false);
	Pass("SkiaAudioWindowNativeModeSwitchRendersSpectrumAndReusesSource");
}
void PanelSmoke::Replacement() {
	OPT_SET("Audio/Spectrum")->SetBool(false);
	auto gate = std::make_shared<Gate>();
	AudioSessionSourceFactory factory = [gate](aegisub::media_open::MediaOpenRequest const& request, agi::BackgroundRunner *runner, agi::NotificationSink& notifications, std::shared_ptr<agi::SingleChoiceInteractionSink> choice) {
		if (request.path == "cancelled.wav")
			runner->Run([&](agi::ProgressSink *progress) {gate->Enter();if(progress->IsCancelled())throw agi::UserCancelException("controlled panel cancelled open"); });
		return GetAudioProvider(request.path, request.preferred_provider.value_or(""), *config::path, runner, notifications, std::move(choice));
	};
	Panel panel(Handler(), std::move(factory));
	auto release = agi::make_scope_exit([&] { gate->Release(); });
	Open(panel, "panel-waveform.wav");
	auto& audio = *panel.audio;
	audio.Waveform().SetViewport(0, 1000);
	Draw(audio, panel.window);
	auto old = audio.SkiaView()->DebugSnapshot();
	panel.dialogs->path = "panel-inverted.wav";
	audio.Open();
	Require(audio.ContentData().request_id == 0 && audio.ContentData().tiles.empty(), "Replacement open failed to clear the previous content synchronously");
	Until([&] { return !audio.Snapshot().opening; }, "replacement open");
	auto parent = Draw(audio, panel.window);
	CompareParent(audio, parent);
	WavePixels(audio, true);
	auto replaced = audio.SkiaView()->DebugSnapshot();
	Require(replaced.source_generation != old.source_generation && replaced.renderer_generation > old.renderer_generation && replaced.request_id != old.request_id, "Replacement reused stale CPU/GPU source identities");
	panel.dialogs->path = "missing-panel.wav";
	audio.Open();
	Require(audio.ContentData().request_id == 0 && audio.ContentData().tiles.empty(), "Failed-open attempt did not initially clear old content");
	Until([&] { return !audio.Snapshot().opening; }, "failed open");
	Draw(audio, panel.window);
	auto failed = audio.SkiaView()->DebugSnapshot();
	Require(audio.Snapshot().loaded && audio.Snapshot().path == "panel-inverted.wav" && !audio.Snapshot().last_open.opened && !audio.Snapshot().last_open.error.empty() && failed.source_generation == replaced.source_generation && failed.request_id != replaced.request_id && failed.renderer_generation > replaced.renderer_generation, "Failed open restored stale display identity or discarded accepted audio");
	WavePixels(audio, true);
	panel.dialogs->path = "cancelled.wav";
	audio.Open();
	gate->WaitEntered();
	Require(audio.Snapshot().opening && audio.ContentData().request_id == 0 && audio.ContentData().tiles.empty(), "Blocked open retained ready old content");
	Click(panel.io, audio.GetButton(AudioAction::CancelOpen));
	gate->Release();
	Draw(audio, panel.window);
	auto cancelled = audio.SkiaView()->DebugSnapshot();
	Require(audio.Snapshot().loaded && audio.Snapshot().path == "panel-inverted.wav" && cancelled.source_generation == failed.source_generation && cancelled.request_id != failed.request_id && cancelled.renderer_generation > failed.renderer_generation, "Cancelled open lost accepted source or reused old renderer identity");
	WavePixels(audio, true);
	int clear_x = static_cast<int>(cancelled.frame->width / 4);
	int clear_y = static_cast<int>(cancelled.frame->y + cancelled.frame->height / 2) + static_cast<int>(cancelled.frame->height * .30f * cancelled.frame->amplitude);
	Pixel(audio.SkiaView()->CaptureRgba(), cancelled.surface.width, cancelled.surface.height, clear_x, clear_y, cancelled.frame->waveform_peak_color, "Close fixture must initially contain a non-background negative peak");
	Click(panel.io, audio.GetButton(AudioAction::Close));
	auto empty = Draw(audio, panel.window);
	CompareParent(audio, empty);
	auto closed = audio.SkiaView()->DebugSnapshot();
	Require(!audio.Snapshot().loaded && closed.request_id == 0 && closed.source_generation == 0 && closed.frame->tiles.empty() && closed.renderer_generation > cancelled.renderer_generation, "Close retained old GPU source/payload identity");
	auto pixels = audio.SkiaView()->CaptureRgba();
	Pixel(pixels, closed.surface.width, closed.surface.height, clear_x, clear_y, closed.frame->background_color, "Close retained the previously proven signal pixels");
	Pass("SkiaAudioWindowReplacementFailureCancelAndCloseRevokeGpuIdentity");
}
void PanelSmoke::Geometry() {
	OPT_SET("Audio/Spectrum")->SetBool(false);
	Panel panel(Handler());
	Open(panel, "panel-waveform.wav");
	auto& audio = *panel.audio;
	audio.Waveform().SetViewport(31, 931);
	Draw(audio, panel.window);
	auto previous = audio.ContentData().request_id;
	// The complete two-row Audio Box toolbar and native scroll controls need
	// more fixture height; retain the original >260-pixel content assertion.
	panel.window.SetClientSize(Size(1013, 557));
	panel.window.ForceCalculateSizeImmediately();
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	auto logical = audio.Waveform().Snapshot();
	std::ofstream("panel-resize-geometry.txt") << "logical=" << logical.width << "," << logical.height << "\n";
	Require(logical.width > 800 && logical.height > 260, "Native panel resize did not update input geometry");
	auto native_bounds = Rect(16, 16, 16 + logical.width, 16 + logical.height);
	Draw(audio, panel.window, native_bounds);
	Require(audio.ContentData().request_id != previous, "Physical resize did not request resized visible content");
	for (float dpi : {120.f, 144.f, 143.9f}) {
		// At 143.9f DPI, x=960 truncates to 1439 with edge*dpi/96.0,
		// but to 1438 if a rounded float scale is multiplied a second time.
		Rect bounds = dpi == 143.9f ? Rect(960, 17, 1595, 260) : Rect(13, 17, 648, 260);
		auto parent = Draw(audio, panel.window, bounds, dpi);
		auto state = audio.SkiaView()->DebugSnapshot();
		auto const& viewport = state.viewport;
		auto width = static_cast<int>(bounds.x2 * dpi / 96.0) - static_cast<int>(bounds.x1 * dpi / 96.0);
		auto height = static_cast<int>(bounds.y2 * dpi / 96.0) - static_cast<int>(bounds.y1 * dpi / 96.0);
		Require(state.surface.width == width && state.surface.height == height && viewport.target_width == width && viewport.target_height == height && viewport.timeline.height == static_cast<int>(std::round(22 * dpi / 96.0)) && viewport.content.y == viewport.timeline.height && viewport.content.height == height - viewport.timeline.height && viewport.scrollbar.height == 0, "Fractional DPI did not use absolute-edge physical target/ruler/body geometry");
		double expected_step = static_cast<double>(logical.viewport_end_ms - logical.viewport_start_ms) / width;
		Require(std::abs(viewport.milliseconds_per_column - expected_step) < 1e-9 && std::abs(viewport.first_column_exact - logical.viewport_start_ms / expected_step) < 1e-6 && audio.ContentData().viewport.column_count == viewport.visible_column_count, "Fractional DPI changed time mapping or omitted a partial column");
		auto name = "panel-dpi-" + std::to_string(dpi) + "-parent.ppm";
		WritePpm(name.c_str(), parent.pixels, parent.width, parent.height);
		CompareParent(audio, parent);
		Require(state.frame->tiles.size() == PlanVisibleContentTiles(audio.ContentData().viewport).size(), "Fractional viewport left missing visible payloads");
	}
	auto parent = Draw(audio, panel.window, native_bounds);
	CompareParent(audio, parent);
	WritePpm("panel-resize-parent.ppm", parent.pixels, parent.width, parent.height);
	Pass("SkiaAudioWindowResizeAndFractionalDpiUsePhysicalViewport");
}
void PanelSmoke::DraftInput() {
	OPT_SET("Audio/Spectrum")->SetBool(false);
	// A constant achromatic Primary palette makes selection pixels independent
	// of waveform amplitude and gives an exact, non-self-referential oracle.
	OPT_SET("Colour/Schemes/Green/Primary/Saturation Offset")->SetDouble(0);
	OPT_SET("Colour/Schemes/Green/Primary/Saturation Scale")->SetDouble(0);
	OPT_SET("Colour/Schemes/Green/Primary/Lightness Offset")->SetDouble(64);
	OPT_SET("Colour/Schemes/Green/Primary/Lightness Scale")->SetDouble(0);
	OPT_SET("Colour/Audio Display/Line boundary Start")->SetColor(agi::Color(210, 35, 20));
	OPT_SET("Colour/Audio Display/Line boundary End")->SetColor(agi::Color(20, 35, 210));
	SubtitleDocument document;
	document.Load("panel.ass");
	SubtitleLoader loader;
	GuiWindow window(theme::ThemeName::Window);
	window.SetClientSize(Size(1100, 1040));
	auto dialogs = std::make_shared<Dialogs>();
	auto player = std::make_shared<PlayerControl>();
	WorkspaceWindow workspace(window, document, loader, dialogs, dialogs, Handler(), {}, PlayerFactory(player));
	workspace.SetDisplayMode(false, true);
	window.ShowDeactivated();
	window.ForceCalculateSizeImmediately();
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	smoke::OwnedKeyIo io(window);
	auto& audio = workspace.Audio();
	auto& editor = workspace.Editor();
	auto& wave = audio.Waveform();
	Until([&] { return workspace.IsAutomationInitialized() && !editor.CommandsBlocked(); }, "workspace startup ready");
	dialogs->path = "panel-waveform.wav";
	WorkspaceAudioCommand(io, window, workspace, "audio/open");
	Until([&] { return !audio.Snapshot().opening; }, "workspace PCM open");
	Require(audio.Snapshot().loaded && audio.UsesSkiaAudio(), "Workspace did not use configured main Skia panel");
	auto width = wave.Snapshot().width;
	Require(width > 800, "Workspace audio input has no usable width");
	wave.SetViewport(0, 1000);
	Draw(audio, window);
	auto content_id = audio.ContentData().request_id;
	auto *body = editor.GetTextEditor();
	body->SelectAll();
	body->SetSelectionText(L"draft body from panel");
	body->SetCaret(TextPos(0, 2), TextPos(0, 8));
	auto revision = document.Revision();
	auto caret_begin = body->GetCaretBegin(), caret_end = body->GetCaretEnd();
	int start_x = width / 4, end_x = width * 3 / 4;
	// Official IO converts the absolute GUI point to integer native pixels and
	// GacUI converts it back before routing. At fractional DPI that round trip
	// can truncate one logical pixel; the timing oracle uses the delivered point.
	auto routed_x = [&](int x) {
		auto origin = wave.GetComposition()->GetGlobalBounds().LeftTop();
		auto point = window.GetNativeWindow()->Convert(Point(origin.x + x, origin.y + 35));
		return window.GetNativeWindow()->Convert(point).x - origin.x;
	};
	auto routed_time = [&](int x) {
		auto const& viewport = wave.Snapshot();
		auto const time = static_cast<long double>(viewport.viewport_start_ms) + static_cast<long double>(routed_x(x)) *
																					 (viewport.viewport_end_ms - viewport.viewport_start_ms) / viewport.width;
		return std::clamp<std::int64_t>(static_cast<std::int64_t>(std::round(time)), 0, viewport.duration_ms);
	};
	auto routed_start_x = routed_x(start_x), routed_end_x = routed_x(end_x);
	auto expected_start = static_cast<std::int64_t>(std::llround(static_cast<double>(routed_start_x) * 1000 / width));
	auto expected_end = static_cast<std::int64_t>(std::llround(static_cast<double>(routed_end_x) * 1000 / width));
	Mouse(io, wave.GetComposition(), L"!LeftDown:", start_x, 35);
	Mouse(io, wave.GetComposition(), L"!MouseMove:", end_x, 35);
	Require(wave.Snapshot().dragging && window.GetNativeWindow()->IsCapturing() && editor.GetTimingRange() == WaveformRange{100, 200} && document.Revision() == revision, "Native panel preview committed timing or failed capture");
	Mouse(io, wave.GetComposition(), L"!LeftUp:", end_x, 35);
	{
		auto actual = editor.GetTimingRange();
		auto text = vl::wtou8(body->GetText());
		std::ofstream diagnostic("panel-draft-release.txt");
		diagnostic << "width=" << width << " start_x=" << start_x << " end_x=" << end_x
				   << " routed_start_x=" << routed_start_x << " routed_end_x=" << routed_end_x
				   << " expected=" << expected_start << ',' << expected_end << " actual=" << (actual ? actual->first : -1) << ',' << (actual ? actual->second : -1)
				   << "\ndragging=" << wave.Snapshot().dragging << " capture=" << window.GetNativeWindow()->IsCapturing()
				   << " draft=" << editor.HasDraft() << " revision=" << document.Revision() << " expected_revision=" << revision
				   << " committed=" << document.ActiveLine()->Start.GetMillisecond() << ',' << document.ActiveLine()->End.GetMillisecond()
				   << "\nbody=" << std::string(reinterpret_cast<char const *>(text.Buffer()), static_cast<std::size_t>(text.Length()))
				   << "\ncaret=" << body->GetCaretBegin().row << ',' << body->GetCaretBegin().column << ':' << body->GetCaretEnd().row << ',' << body->GetCaretEnd().column
				   << " expected_caret=" << caret_begin.row << ',' << caret_begin.column << ':' << caret_end.row << ',' << caret_end.column << '\n';
	}
	Require(!wave.Snapshot().dragging && !window.GetNativeWindow()->IsCapturing(), "Native panel release retained drag/capture state");
	Require(editor.HasDraft() && editor.GetTimingRange() == WaveformRange{expected_start, expected_end}, "Native panel release did not stage the exact pointer timing draft");
	Require(document.ActiveLine()->Start.GetMillisecond() == 100 && document.ActiveLine()->End.GetMillisecond() == 200 && document.Revision() == revision, "Native panel release committed timing before Apply");
	Require(body->GetText() == L"draft body from panel", "Native panel release lost the unapplied body text");
	Require(body->GetCaretBegin() == caret_begin && body->GetCaretEnd() == caret_end, "Native panel release lost the body caret/selection");
	auto parent = Draw(audio, window);
	CompareParent(audio, parent);
	auto frame = audio.SkiaView()->DebugSnapshot().frame;
	auto const timing_markers = TimingMarkersWithExactSeconds(*frame, wave.Snapshot(), 2);
	Require(timing_markers.size() == 2 && !frame->styles.empty(), "Panel selection marker fixture is malformed");
	auto const& viewport = audio.SkiaView()->DebugSnapshot().viewport;
	Require(std::abs(timing_markers[0].x - expected_start / viewport.milliseconds_per_column) < .01 && std::abs(timing_markers[1].x - expected_end / viewport.milliseconds_per_column) < .01 && audio.ContentData().request_id == content_id, "Timing draft moved analysis instead of only style/markers");
	auto selection_pixels = [&](std::int64_t first, std::int64_t last, int viewport_start, int viewport_end) {
		auto state = audio.SkiaView()->DebugSnapshot();
		auto pixels = audio.SkiaView()->CaptureRgba();
		auto x = [&](std::int64_t time) { return static_cast<int>(std::floor(static_cast<double>(time - viewport_start) * state.surface.width / (viewport_end - viewport_start))); };
		int y = state.viewport.content.y + 1;
		Pixel(pixels, state.surface.width, state.surface.height, x(first), y, 0xFFD22314, "Native selection start marker pixels");
		Pixel(pixels, state.surface.width, state.surface.height, x(last), y, 0xFF1423D2, "Native selection end marker pixels");
		Pixel(pixels, state.surface.width, state.surface.height, x(first + 10), y, 0xFF404040, "Primary GPU style does not start at the selected time");
		Pixel(pixels, state.surface.width, state.surface.height, x(first - 10), y, 0xFF000000, "Primary GPU style escaped before the selected time");
		Pixel(pixels, state.surface.width, state.surface.height, x(last - 10), y, 0xFF404040, "Primary GPU style does not extend to the selected time");
		Pixel(pixels, state.surface.width, state.surface.height, x(last + 10), y, 0xFF000000, "Primary GPU style escaped after the selected time");
	};
	selection_pixels(expected_start, expected_end, 0, 1000);
	wave.SetViewport(200, 800);
	auto panned_parent = Draw(audio, window);
	CompareParent(audio, panned_parent);
	selection_pixels(expected_start, expected_end, 200, 800);
	Require(editor.GetTimingRange() == WaveformRange{expected_start, expected_end} && document.Revision() == revision, "Panning altered the timing draft or shared history");
	wave.SetViewport(0, 1000);
	Draw(audio, window);
	editor.CommitTiming(false);
	Require(document.Revision() == revision + 1 && document.ActiveText() == "draft body from panel" && document.ActiveLine()->Start.GetMillisecond() == expected_start && document.ActiveLine()->End.GetMillisecond() == expected_end && !editor.HasDraft(), "Native Apply did not commit text/timing in one shared history transaction");
	ClickEditor(io, editor, editor.GetButton(EditorAction::Undo));
	Require(document.ActiveText() == "draft body from panel" && document.ActiveLine()->Start.GetMillisecond() == 100 && document.ActiveLine()->End.GetMillisecond() == 200 && document.IsModified() && wave.Snapshot().range == WaveformRange{100, 200}, "Native timing Undo did not preserve independent live body history");
	Draw(audio, window);
	selection_pixels(100, 200, 0, 1000);
	editor.GetStartEditor()->SetText(L"invalid draft");
	auto end_text = editor.GetEndEditor()->GetText();
	body->SetText(L"preserve invalid draft");
	auto committed_revision = document.Revision();
	Mouse(io, wave.GetComposition(), L"!LeftDown:", start_x, 35);
	Mouse(io, wave.GetComposition(), L"!MouseMove:", end_x, 35);
	Require(window.GetNativeWindow()->IsCapturing(), "Capture-cancel fixture never captured its own window");
	Require(window.GetNativeWindow()->ReleaseCapture(), "Owned native window could not release its capture");
	queue.Flush();
	Require(!wave.Snapshot().dragging && !wave.Snapshot().range && editor.GetStartEditor()->GetText() == L"invalid draft" && editor.GetEndEditor()->GetText() == end_text && body->GetText() == L"preserve invalid draft" && document.Revision() == committed_revision, "Capture loss committed/restored an invalid draft");
	Mouse(io, wave.GetComposition(), L"!LeftUp:", end_x, 35);
	editor.DiscardTiming();
	Mouse(io, wave.GetComposition(), L"!LeftDown:", start_x, 35);
	Mouse(io, wave.GetComposition(), L"!MouseMove:", end_x, 35);
	io.Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
	Require(!wave.Snapshot().dragging && wave.Snapshot().range == WaveformRange{100, 200} && !editor.HasDraft() && document.Revision() == committed_revision, "Native Escape committed the drag preview");
	Mouse(io, wave.GetComposition(), L"!LeftUp:", end_x, 35);
	auto initial = wave.Snapshot();
	WorkspaceAudioCommand(io, window, workspace, "gacui/audio/zoom-in");
	Require(wave.Snapshot().viewport_end_ms - wave.Snapshot().viewport_start_ms < initial.viewport_end_ms - initial.viewport_start_ms, "Native Zoom+ did not narrow viewport");
	auto zoomed = wave.Snapshot();
	WorkspaceAudioCommand(io, window, workspace, "gacui/audio/pan-right");
	Require(wave.Snapshot().viewport_start_ms > zoomed.viewport_start_ms, "Native Pan> did not move viewport");
	WorkspaceAudioCommand(io, window, workspace, "gacui/audio/pan-left");
	Require(wave.Snapshot().viewport_start_ms == zoomed.viewport_start_ms, "Native Pan< did not reverse pan");
	WorkspaceAudioCommand(io, window, workspace, "gacui/audio/zoom-out");
	Require(wave.Snapshot().viewport_end_ms - wave.Snapshot().viewport_start_ms == 1000, "Native Zoom- did not restore duration");
	// wx endpoint clicks are not a rectangular selection gesture: left sets
	// start, right sets end, Alt translates both while preserving duration.
	OPT_SET("Audio/Auto/Scroll")->SetBool(false);
	OPT_SET("Audio/Snap/Enable")->SetBool(false);
	audio.SetSnapPoints({});
	wave.SetViewport(0, width);
	editor.SetTimingDraft(100, 200);
	Mouse(io, wave.GetComposition(), L"!RightDown:", 360, 35);
	Mouse(io, wave.GetComposition(), L"!MouseMove:", 420, 35);
	Require(editor.GetTimingRange() == WaveformRange{100, 200} && wave.Snapshot().dragging, "Right marker preview mutated the timing draft before release");
	Mouse(io, wave.GetComposition(), L"!RightUp:", 420, 35);
	auto end_point = routed_time(420);
	{
		auto const range = editor.GetTimingRange();
		auto const& snapshot = wave.Snapshot();
		auto const bounds = wave.GetComposition()->GetGlobalBounds();
		std::ofstream("panel-right-drag.tsv") << width << '\t' << snapshot.width << '\t' << snapshot.height << '\t'
											  << snapshot.viewport_start_ms << '\t' << snapshot.viewport_end_ms << '\t' << end_point << '\t'
											  << (range ? range->first : -1) << '\t' << (range ? range->second : -1) << '\t' << document.Revision() << '\t' << committed_revision << '\t'
											  << bounds.x1 << '\t' << bounds.y1 << '\t' << bounds.x2 << '\t' << bounds.y2 << '\n';
	}
	Require(editor.GetTimingRange() == WaveformRange{100, end_point} && document.Revision() == committed_revision, "Native right drag did not edit only the end boundary");
	Mouse(io, wave.GetComposition(), L"!LeftClick:", 250, 35);
	auto start_point = routed_time(250);
	Require(editor.GetTimingRange() == WaveformRange{start_point, end_point}, "Plain left click discarded the existing end rather than setting only start");
	auto original = *editor.GetTimingRange();
	auto modified_mouse = [&](wchar_t const *action, int x, wchar_t const *modifier) {
		auto origin = wave.GetComposition()->GetGlobalBounds().LeftTop();
		io.Run(vl::WString(action) + vl::itow(origin.x + x) + L"," + vl::itow(origin.y + 35) + L"," + modifier);
		queue.Flush();
		CheckErrors();
	};
	modified_mouse(L"!LeftDown:", 300, L"Alt");
	modified_mouse(L"!MouseMove:", 350, L"Alt");
	modified_mouse(L"!LeftUp:", 350, L"Alt");
	auto delta = routed_time(350) - routed_time(300);
	Require(editor.GetTimingRange() == WaveformRange{original.first + delta, original.second + delta}, "Alt drag failed to move both boundaries by the same delta");
	audio.SetSnapPoints({600});
	OPT_SET("Audio/Snap/Enable")->SetBool(true);
	Mouse(io, wave.GetComposition(), L"!RightClick:", 596, 35);
	Require(editor.GetTimingRange()->second == 600, "Right endpoint did not snap to the supplied nearby line/keyframe marker");
	modified_mouse(L"!RightDown:", 596, L"Shift");
	modified_mouse(L"!RightUp:", 596, L"Shift");
	Require(editor.GetTimingRange()->second == routed_time(596), "Shift did not invert snapping for the native marker edit");
	auto timing_before_pan = editor.GetTimingRange();
	wave.SetViewport(100, 700);
	Mouse(io, wave.GetComposition(), L"!LeftDown:", 300, 8);
	Mouse(io, wave.GetComposition(), L"!MouseMove:", 200, 8);
	Mouse(io, wave.GetComposition(), L"!LeftUp:", 200, 8);
	Require(wave.Snapshot().viewport_start_ms > 100 && wave.Snapshot().viewport_end_ms - wave.Snapshot().viewport_start_ms == 600 && editor.GetTimingRange() == timing_before_pan && document.Revision() == committed_revision, "Timeline drag changed timing or failed to pan while retaining scale");
	wave.SetViewport(0, 1000);
	Draw(audio, window);
	auto gain_content = audio.ContentData().request_id;
	audio.SetVolumeLinked(true);
	audio.SetAmplitude(75);
	Draw(audio, window);
	Require(std::abs(audio.Snapshot().volume - 3.375) < .0001 && !audio.GetVolumeBar()->GetEnabled() &&
				std::abs(audio.SkiaView()->DebugSnapshot().frame->amplitude - 3.375f) < .0001f,
			"Linked gain did not apply wx cubic scale to waveform and output");
	audio.SetVolumeLinked(false);
	Require(std::abs(audio.Snapshot().volume - 3.375) < .0001, "Unlinking amplitude unexpectedly changed current playback gain");
	audio.SetVolume(25);
	audio.SetAmplitude(50);
	Draw(audio, window);
	Require(std::abs(audio.Snapshot().volume - .125) < .0001 && audio.GetVolumeBar()->GetEnabled() && audio.SkiaView()->DebugSnapshot().frame->amplitude == 1,
			"Unlinked amplitude changed output gain or disabled the volume slider");
	Require(audio.ContentData().request_id == gain_content, "Display amplitude rebuilt source analysis instead of reusing existing samples");
	audio.SetVolume(50);
	editor.DiscardTiming();
	// Auto commit publishes during drag, but all positions in one gesture are
	// one history entry. Escape retains already committed positions like wx.
	audio.SetSnapPoints({});
	OPT_SET("Audio/Snap/Enable")->SetBool(false);
	audio.SetAutoCommit(true);
	wave.SetViewport(0, width);
	Mouse(io, wave.GetComposition(), L"!RightDown:", 260, 35);
	Require(document.ActiveLine()->End.GetMillisecond() == routed_time(260) && wave.Snapshot().dragging, "Auto commit did not update the document on mouse-down or cancelled capture via timing echo");
	Mouse(io, wave.GetComposition(), L"!MouseMove:", 320, 35);
	Require(document.ActiveLine()->End.GetMillisecond() == routed_time(320) && wave.Snapshot().dragging, "Auto commit failed to update a continuing native marker drag");
	Mouse(io, wave.GetComposition(), L"!RightUp:", 320, 35);
	ClickEditor(io, editor, editor.GetButton(EditorAction::Undo));
	Require(document.ActiveLine()->Start.GetMillisecond() == 100 && document.ActiveLine()->End.GetMillisecond() == 200 && document.ActiveText() == "preserve invalid draft", "One Undo did not reverse the complete automatic drag while retaining live body history");
	Mouse(io, wave.GetComposition(), L"!RightDown:", 300, 35);
	Mouse(io, wave.GetComposition(), L"!MouseMove:", 360, 35);
	io.Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
	Require(!wave.Snapshot().dragging && document.ActiveLine()->End.GetMillisecond() == routed_time(360), "Escape reverted already automatically committed marker timing");
	Mouse(io, wave.GetComposition(), L"!RightUp:", 360, 35);
	ClickEditor(io, editor, editor.GetButton(EditorAction::Undo));
	Require(document.ActiveLine()->End.GetMillisecond() == 200, "Cancelled automatic gesture did not retain one reversible history entry");
	audio.SetAutoCommit(false);
	audio.SetAutoNext(false);
	auto audition_keys = [&] {
		auto plays = player->plays.load();
		io.Run(L"!KeyPress:S");
		Until([&] { return audio.Snapshot().playing; }, "audio S after toolbar");
		Require(player->plays == plays + 1 && window.GetGraphicsHost()->GetFocusedComposition() == wave.GetComposition(),
				"Toolbar button stole the Audio keyboard context from native S audition");
		io.Run(L"!KeyPress:H");
		Until([&] { return !audio.Snapshot().playing && !audio.Snapshot().stopping; }, "audio H after toolbar");
	};
	Click(io, audio.GetButton(AudioAction::PlaySelection));
	Until([&] { return audio.Snapshot().playing; }, "toolbar focus audition");
	Require(window.GetGraphicsHost()->GetFocusedComposition() == wave.GetComposition(), "Play toolbar did not retain waveform focus");
	Click(io, audio.GetButton(AudioAction::Stop));
	Until([&] { return !audio.Snapshot().playing && !audio.Snapshot().stopping; }, "toolbar focus stop");
	audition_keys();
	editor.SetTimingDraft(110, 220);
	Click(io, audio.GetButton(AudioAction::Commit));
	Require(document.ActiveLine()->Start.GetMillisecond() == 110 && document.ActiveLine()->End.GetMillisecond() == 220,
			"Native audio Commit button did not apply the pending timing transaction");
	audition_keys();
	ClickEditor(io, editor, editor.GetButton(EditorAction::Undo));
	Require(document.ActiveLine()->Start.GetMillisecond() == 100 && document.ActiveLine()->End.GetMillisecond() == 200, "Toolbar Commit Undo did not restore original timing");
	committed_revision = document.Revision();
	wave.SetViewport(0, 1000);

	audio.SetSnapPoints({});
	OPT_SET("Audio/Snap/Enable")->SetBool(false);
	Mouse(io, wave.GetComposition(), L"!LeftDown:", start_x, 35);
	Mouse(io, wave.GetComposition(), L"!MouseMove:", end_x, 35);
	audio.SetSpectrum(true);
	Require(!wave.Snapshot().dragging && !window.GetNativeWindow()->IsCapturing() && !editor.HasDraft() && document.Revision() == committed_revision, "Mode switch during capture committed preview or retained capture");
	Mouse(io, wave.GetComposition(), L"!LeftUp:", end_x, 35);
	Draw(audio, window);
	Require(audio.ContentData().viewport.kind == ContentKind::Spectrum, "Captured mode switch did not request spectrum content");
	Require(audio.WaveformData().request_id == 0, "Workspace Skia path requested legacy summaries");
	loader.CancelAndWait();
	window.Hide();
	Pass("SkiaAudioWindowOwnedInputStagesDraftAndPreservesSharedHistory");
}
void PanelSmoke::Playback() {
	OPT_SET("Audio/Spectrum")->SetBool(false);
	perf_trace::InitializeAt("panel-cursor-trace", "gacui-panel-smoke", "audio");
	auto stop_trace = agi::make_scope_exit([] { perf_trace::Shutdown(); });
	Require(perf_trace::IsCategoryEnabled(perf_trace::Category::Audio), "Cannot enable existing audio trace for retained-layer assertions");
	Panel panel(Handler());
	Open(panel, "panel-waveform.wav");
	auto& audio = *panel.audio;
	audio.Waveform().SetViewport(0, 1000);
	Draw(audio, panel.window);
	auto content = audio.ContentData();
	auto generation = audio.Snapshot().source_generation;
	audio.Waveform().SetViewport(0, 400);
	audio.Waveform().SetRange(WaveformRange{650, 750});
	audio.RefreshRangeState();
	Click(panel.io, audio.GetButton(AudioAction::FitLine));
	Require(audio.Waveform().Snapshot().viewport_start_ms == 500 && audio.Waveform().Snapshot().viewport_end_ms == 900,
			"Go to selection changed zoom instead of centering an offscreen fitting range");
	Click(panel.io, audio.GetButton(AudioAction::FitLine));
	Require(audio.Waveform().Snapshot().viewport_start_ms == 500 && audio.Waveform().Snapshot().viewport_end_ms == 900,
			"Go to an already visible selection moved the viewport");
	audio.Waveform().SetRange(WaveformRange{100, 950});
	Click(panel.io, audio.GetButton(AudioAction::FitLine));
	Require(audio.Waveform().Snapshot().viewport_start_ms == 500 && audio.Waveform().Snapshot().viewport_end_ms == 900,
			"Go to an oversized selection changed the visible middle or zoom");
	audio.Waveform().SetViewport(0, 1000);
	audio.Waveform().SetRange({});
	Draw(audio, panel.window);
	content = audio.ContentData();

	audio.SetRangeCallback([] { return std::optional(WaveformRange{0, 900}); });
	audio.Waveform().SetRange(WaveformRange{0, 900});
	Click(panel.io, audio.GetButton(AudioAction::PlayLine));
	Until([&] { return audio.Snapshot().playing; }, "silent playback start");
	panel.player->current = SampleRate / 4;
	Until([&] { return audio.Snapshot().current_sample == SampleRate / 4; }, "first playback cursor");
	auto first_parent = Draw(audio, panel.window);
	CompareParent(audio, first_parent);
	auto first = audio.SkiaView()->DebugSnapshot();
	Require(first.frame->cursor && first.frame->cursor->playback && first.frame->cursor->position_ms == 250, "Presenter cursor did not follow acknowledged audio clock");
	auto first_pixels = audio.SkiaView()->CaptureRgba();
	int y = static_cast<int>(first.frame->y + first.frame->height * .9f), x1 = static_cast<int>(first.frame->cursor->x);
	Pixel(first_pixels, first.surface.width, first.surface.height, x1, y, first.frame->cursor->color, "First real playback cursor pixels");
	panel.player->current = SampleRate / 2;
	Until([&] { return audio.Snapshot().current_sample == SampleRate / 2; }, "second playback cursor");
	auto second_parent = Draw(audio, panel.window);
	CompareParent(audio, second_parent);
	auto second = audio.SkiaView()->DebugSnapshot();
	auto second_pixels = audio.SkiaView()->CaptureRgba();
	int x2 = static_cast<int>(second.frame->cursor->x);
	Require(x2 > x1 && second.frame->cursor->position_ms == 500, "Playback cursor failed to advance");
	Pixel(second_pixels, second.surface.width, second.surface.height, x2, y, second.frame->cursor->color, "Second real playback cursor pixels");
	// Current-line audition now has a real selection. This fixture deliberately
	// configured Primary to constant achromatic64, independently of normal black.
	Pixel(second_pixels, second.surface.width, second.surface.height, x1, y, 0xFF404040, "Previous playback cursor left retained pixels");
	Require(first.presenter && second.presenter && first.frame->static_revision != 0 && second.frame->static_revision == first.frame->static_revision,
			"Playback cursor invalidated the static frame identity");
	Require(first.presenter->content_tiles_drawn > 0 && second.presenter->submits > first.presenter->submits && second.presenter->content_tiles_drawn == first.presenter->content_tiles_drawn && second.presenter->content_uploads == first.presenter->content_uploads && second.presenter->last_frame_trace.valid && second.presenter->last_frame_trace.cursor_only && second.presenter->last_frame_trace.retained_layers_reused,
			"Playback cursor rebuilt static tiles instead of using the existing retained-layer presenter path");
	Require(audio.ContentData().request_id == content.request_id && audio.ContentData().viewport.generation == content.viewport.generation && audio.ContentData().tiles == content.tiles && audio.Snapshot().source_generation == generation && panel.player->created == 1, "Playback clock reopened provider or restarted content analysis");
	audio.SetVideoPosition(125);
	audio.SetKeyframes({350, 750});
	Draw(audio, panel.window);
	auto markers = audio.SkiaView()->DebugSnapshot();
	auto const timing_and_video_markers = TimingMarkersWithExactSeconds(*markers.frame, audio.Waveform().Snapshot(), 5);
	Require(markers.frame->cursor && markers.frame->cursor->position_ms == 500 && timing_and_video_markers.size() == 5,
			"Video/keyframe markers replaced the independently acknowledged audio playback cursor");
	auto const expected_video_x = 125 / markers.viewport.milliseconds_per_column;
	Require(std::abs(timing_and_video_markers[2].x - expected_video_x) < .01 && audio.ContentData().request_id == content.request_id && panel.player->created == 1,
			"Video-position overlay changed source analysis or used the wrong frame timestamp");
	auto marker_pixels = audio.SkiaView()->CaptureRgba();
	Pixel(marker_pixels, markers.surface.width, markers.surface.height, static_cast<int>(expected_video_x), y,
		  timing_and_video_markers[2].color, "Accepted video-position marker was not rendered over waveform");
	audio.SetVideoPosition({});
	audio.SetKeyframes({});

	Click(panel.io, audio.GetButton(AudioAction::Stop));
	Until([&] { return !audio.Snapshot().playing && !audio.Snapshot().starting && !audio.Snapshot().stopping; }, "silent playback stop");
	Draw(audio, panel.window);
	Require(audio.ContentData().request_id == content.request_id && audio.ContentData().tiles == content.tiles && !panel.player->playing && !panel.player->wrong_thread, "Stop replaced content or violated silent player ownership");
	OPT_SET("Audio/Lock Scroll on Cursor")->SetBool(true);
	audio.Waveform().SetViewport(0, 300);
	auto const scroll_start_before_playback = audio.Waveform().Snapshot().viewport_start_ms;
	auto const scroll_end_before_playback = audio.Waveform().Snapshot().viewport_end_ms;
	Click(panel.io, audio.GetButton(AudioAction::PlaySelection));
	Until([&] { return audio.Snapshot().playing; }, "auto-scroll playback start");
	auto scrolling_id = audio.Snapshot().playback_id;
	panel.player->current = SampleRate * 3 / 4;
	Until([&] { return audio.Snapshot().current_sample == SampleRate * 3 / 4; }, "auto-scroll cursor acknowledgement");
	auto const& followed = audio.Waveform().Snapshot();
	{
		auto const& state = audio.Snapshot();
		std::ofstream diagnostic("panel-playback-scroll.json");
		diagnostic << std::boolalpha
				   << R"({"phase":"auto-scroll-ack","viewport_after_set":{"start_ms":)" << scroll_start_before_playback
				   << R"(,"end_ms":)" << scroll_end_before_playback
				   << R"(},"expected":{"cursor_ms":750,"span_ms":300,"current_sample":)" << SampleRate * 3 / 4
				   << R"(,"sample_rate":)" << SampleRate << R"(,"playback_id":)" << scrolling_id << R"(,"source_generation":)" << generation
				   << R"(},"actual":{"start_ms":)" << followed.viewport_start_ms << R"(,"end_ms":)" << followed.viewport_end_ms
				   << R"(,"span_ms":)" << followed.viewport_end_ms - followed.viewport_start_ms << R"(,"cursor_ms":)";
		if (followed.cursor_ms)
			diagnostic << *followed.cursor_ms;
		else
			diagnostic << "null";
		diagnostic << R"(,"playback_cursor":)" << followed.playback_cursor << R"(,"dragging":)" << followed.dragging
				   << R"(,"playing":)" << state.playing << R"(,"current_sample":)" << state.current_sample << R"(,"sample_rate":)" << state.sample_rate
				   << R"(,"playback_id":)" << state.playback_id << R"(,"source_generation":)" << state.source_generation
				   << R"(},"options":{"lock_cursor":)" << OPT_GET("Audio/Lock Scroll on Cursor")->GetBool()
				   << R"(,"auto_scroll":)" << OPT_GET("Audio/Auto/Scroll")->GetBool()
				   << R"(},"predicates":{"start_le_750":)" << (followed.viewport_start_ms <= 750)
				   << R"(,"end_gt_750":)" << (followed.viewport_end_ms > 750)
				   << R"(,"span_eq_300":)" << (followed.viewport_end_ms - followed.viewport_start_ms == 300)
				   << R"(,"same_playback":)" << (state.playback_id == scrolling_id)
				   << R"(,"same_source":)" << (state.source_generation == generation) << "}}\n";
		diagnostic.close();
		Require(static_cast<bool>(diagnostic), "Could not write playback auto-scroll diagnostics");
	}
	Require(followed.viewport_start_ms <= 750 && followed.viewport_end_ms > 750 && followed.viewport_end_ms - followed.viewport_start_ms == 300 &&
				audio.Snapshot().playback_id == scrolling_id && audio.Snapshot().source_generation == generation,
			"Auto scroll failed to follow playback without changing scale, source or playback command");
	OPT_SET("Audio/Lock Scroll on Cursor")->SetBool(false);
	audio.Waveform().SetViewport(0, 300);
	panel.player->current = SampleRate * 4 / 5;
	Until([&] { return audio.Snapshot().current_sample == SampleRate * 4 / 5; }, "disabled auto-scroll cursor");
	Require(audio.Waveform().Snapshot().viewport_start_ms == 0 && audio.Waveform().Snapshot().viewport_end_ms == 300,
			"Disabled auto scroll overrode a manually selected viewport");
	Click(panel.io, audio.GetButton(AudioAction::Stop));
	Until([&] { return !audio.Snapshot().playing && !audio.Snapshot().stopping; }, "auto-scroll playback stop");
	Pass("SkiaAudioWindowPlaybackMovesCursorWithoutRestartingAnalysis");
}
void PanelSmoke::ContentFailure() {
	OPT_SET("Audio/Spectrum")->SetBool(false);
	// This case verifies the actual PCM peaks after failure/recovery, not the
	// preceding case's constant-gray selection palette. Use the normal signal
	// palette inside its synthetic current-line audition range too.
	for (auto const *component : {"Hue Offset", "Hue Scale", "Saturation Offset", "Saturation Scale", "Lightness Offset", "Lightness Scale"}) {
		OPT_SET(std::string("Colour/Schemes/Green/Primary/") + component)->SetDouble(OPT_GET(std::string("Colour/Schemes/Green/Normal/") + component)->GetDouble());
	}
	auto control = std::make_shared<ReadControl>();
	AudioSessionSourceFactory factory = [control](aegisub::media_open::MediaOpenRequest const& request, agi::BackgroundRunner *runner, agi::NotificationSink& notifications, std::shared_ptr<agi::SingleChoiceInteractionSink> choice) { return std::make_unique<FailingPcm>(GetAudioProvider(request.path, request.preferred_provider.value_or(""), *config::path, runner, notifications, std::move(choice)), control); };
	Panel panel(Handler(), std::move(factory));
	Open(panel, "panel-waveform.wav");
	auto& audio = *panel.audio;
	audio.Waveform().SetViewport(0, 1000);
	Draw(audio, panel.window);
	auto generation = audio.Snapshot().source_generation;
	audio.SetRangeCallback([] { return std::optional(WaveformRange{0, 900}); });
	audio.Waveform().SetRange(WaveformRange{0, 900});
	Click(panel.io, audio.GetButton(AudioAction::PlayLine));
	Until([&] { return audio.Snapshot().playing; }, "play before content fault");
	control->remaining = 2;
	Click(panel.io, audio.GetButton(AudioAction::ToggleSpectrum));
	Draw(audio, panel.window);
	auto failed = audio.SkiaView()->DebugSnapshot();
	Require(control->failures == 2 && control->remaining == 0 && !failed.pending && failed.error.find("controlled panel PCM analysis failure") != std::string::npos && !audio.ContentData().error.empty() && audio.Snapshot().error.empty() && audio.Snapshot().playing && panel.player->playing && panel.player->created == 1 && panel.player->destroyed == 0, "Main panel hid a terminal content error or discarded healthy playback");
	// The view error is posted outside rendering; verify the actual native
	// activity label, not merely the debug snapshot's error mailbox.
	queue.Flush();
	Require(VisibleLabel(panel.window, "controlled panel PCM analysis failure") != nullptr, "Content failure never reached a visible native activity label");
	auto failed_id = audio.ContentData().request_id;
	Click(panel.io, audio.GetButton(AudioAction::ToggleSpectrum));
	auto parent = Draw(audio, panel.window);
	CompareParent(audio, parent);
	WavePixels(audio);
	Require(audio.SkiaView()->DebugSnapshot().error.empty() && audio.ContentData().error.empty() && audio.ContentData().request_id != failed_id && audio.Snapshot().source_generation == generation && panel.player->created == 1, "Explicit display request failed to recover with accepted provider/player");
	queue.Flush();
	Require(VisibleLabel(panel.window, "controlled panel PCM analysis failure") == nullptr, "Successful display recovery left a stale native activity error");
	Click(panel.io, audio.GetButton(AudioAction::Stop));
	Until([&] { return !audio.Snapshot().stopping; }, "stop recovered playback");
	Pass("SkiaAudioWindowContentFailureIsVisibleAndExplicitRequestRecovers");
}
void PanelSmoke::Run() {
	Require(static_cast<bool>(report), "Cannot create main panel report");
	smoke::RequireIsolatedKeyDesktop();
	auto profile = std::filesystem::current_path() / "profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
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
	Require(runtime.Initialize(std::move(options), error), "Panel runtime failed: " + error);
	OPT_SET("Audio/Display/Skia/Enabled")->SetBool(true);
	WritePcm("panel-waveform.wav", false);
	WritePcm("panel-inverted.wav", false, true);
	WritePcm("panel-spectrum.wav", true);
	std::ofstream("panel.ass") << "[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 360\n\n[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\nStyle: Default,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1\n\n[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\nDialogue: 0,0:00:00.10,0:00:00.20,Default,,0,0,0,,committed\n";
	driver.SetClientSize(Size(320, 200));
	GetApplication()->DelayExecuteInMainThread([this] {try{DefaultWaveform();Modes();Replacement();Geometry();DraftInput();Playback();ContentFailure();CheckErrors();completed=true;}catch(...){failure=Describe(std::current_exception());}driver.Close(); }, 0);
	GetApplication()->Run(&driver);
	Require(failure.empty(), failure);
	Require(completed, "Main audio panel suite did not complete");
	report << "STATUS passed\n"
		   << std::flush;
}
}
void GuiMain() {
	try {
		PanelSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("skia-audio-window-result.txt", std::ios::app) << "STATUS failed\n"
																	 << Describe(std::current_exception()) << '\n';
	}
}
