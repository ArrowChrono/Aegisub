#include "include/aegisub/video_provider.h"
#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "options.h"
#include "secondary_subtitle_decoder.h"
#include "source_frame.h"
#include "subtitle_overlay.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/resize_repaint.h"
#include "ui/gacui/secondary_subtitle_view.h"
#include "ui/gacui/subtitle_document.h"
#include <d2d1_1.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <libaegisub/exception.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/fs.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>

#include <GacUI.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <CommCtrl.h>
#include <GL/gl.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

std::unique_ptr<VideoProvider> CreateYUV4MPEGVideoProvider(agi::fs::path const&, std::string const&, agi::BackgroundRunner *);

namespace {

using aegisub::gacui::CompositedVideoSurface;
using aegisub::gacui::CompositedVideoSurfaceSnapshot;
using aegisub::gacui::ResizeRepaint;
using Microsoft::WRL::ComPtr;
using namespace vl::presentation;
using namespace vl::presentation::compositions;
using namespace vl::presentation::controls;
using Rgb = std::array<int, 3>;

void Require(bool condition, std::string_view message) {
	if (!condition)
		throw std::runtime_error(std::string(message));
}

template <class Exception, class Action>
void RequireThrows(Action&& action, std::string_view message) {
	bool caught = false;
	try {
		action();
	}
	catch (Exception const&) {
		caught = true;
	}
	Require(caught, message);
}

std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& exception) {
		return exception.GetMessage();
	}
	catch (std::exception const& exception) {
		return exception.what();
	}
	catch (...) {
		return "Unexpected native video smoke exception";
	}
}

HWND Handle(GuiWindow& window) {
	return windows::GetWindowsForm(window.GetNativeWindow())->GetWindowHandle();
}

class SecondaryPreviewQueue {
	std::mutex mutex;
	std::deque<agi::dispatch::Thunk> pending;
	std::thread::id owner = std::this_thread::get_id();

	public:
	AppRuntimeMainQueueHooks Hooks() {
		return {.invoke_main = [this](agi::dispatch::Thunk task) {
			std::scoped_lock lock(mutex);
			pending.push_back(std::move(task)); },
				.is_main_thread = [this] { return std::this_thread::get_id() == owner; },
				.flush_main_jobs = [this] { return Flush(); }};
	}
	std::size_t Flush() {
		std::deque<agi::dispatch::Thunk> ready;
		{
			std::scoped_lock lock(mutex);
			ready.swap(pending);
		}
		for (auto& task : ready)
			task();
		return ready.size();
	}
};

class SecondaryPreviewSource final : public VideoProvider {
	std::shared_ptr<std::atomic<int>> living;

	public:
	explicit SecondaryPreviewSource(std::shared_ptr<std::atomic<int>> living) : living(std::move(living)) { ++*this->living; }
	~SecondaryPreviewSource() override { --*living; }
	void GetFrame(int index, VideoFrame& frame) override {
		Require(index >= 0 && index < 8, "Secondary preview requested a frame outside its source");
		frame.width = 160;
		frame.height = 90;
		frame.pitch = 640;
		frame.flipped = false;
		frame.data.assign(frame.pitch * frame.height, 0);
		for (std::size_t offset = 0; offset < frame.data.size(); offset += 4) {
			frame.data[offset] = static_cast<unsigned char>(index);
			frame.data[offset + 3] = 255;
		}
	}
	void SetColorSpace(std::string const&) override {}
	[[nodiscard]] int GetFrameCount() const override { return 8; }
	[[nodiscard]] int GetWidth() const override { return 160; }
	[[nodiscard]] int GetHeight() const override { return 90; }
	[[nodiscard]] double GetDAR() const override { return 16.0 / 9.0; }
	[[nodiscard]] agi::vfr::Framerate GetFPS() const override { return agi::vfr::Framerate(25.0); }
	[[nodiscard]] std::vector<int> GetKeyFrames() const override { return {0, 4}; }
	[[nodiscard]] std::string GetColorSpace() const override { return "None"; }
	[[nodiscard]] std::string GetDecoderName() const override { return "SecondaryPreviewSource"; }
	[[nodiscard]] std::string GetWarning() const override { return {}; }
	[[nodiscard]] bool HasAudio() const override { return false; }
};

class ForeignContext {
	HWND window = nullptr;
	HDC dc = nullptr;
	HGLRC context = nullptr;
	HDC previous_dc = wglGetCurrentDC();
	HGLRC previous_context = wglGetCurrentContext();

	void Release() noexcept {
		if (wglGetCurrentContext() == context)
			wglMakeCurrent(previous_dc, previous_context);
		if (context)
			wglDeleteContext(context);
		if (dc)
			ReleaseDC(window, dc);
		if (window)
			DestroyWindow(window);
	}

	public:
	ForeignContext() {
		try {
			WNDCLASSW cls{};
			cls.style = CS_OWNDC;
			cls.lpfnWndProc = DefWindowProcW;
			cls.hInstance = GetModuleHandleW(nullptr);
			cls.lpszClassName = L"AegisubGacVideoSmokeForeignContext";
			Require(RegisterClassW(&cls) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS,
					"Could not register the independent WGL window");
			window = CreateWindowExW(0, cls.lpszClassName, L"Foreign context", WS_POPUP,
									 0, 0, 32, 32, nullptr, nullptr, cls.hInstance, nullptr);
			Require(window != nullptr, "Could not create the independent WGL window");
			dc = GetDC(window);
			Require(dc != nullptr, "Could not acquire the independent WGL DC");
			PIXELFORMATDESCRIPTOR descriptor{};
			descriptor.nSize = sizeof(descriptor);
			descriptor.nVersion = 1;
			descriptor.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
			descriptor.iPixelType = PFD_TYPE_RGBA;
			descriptor.cColorBits = 32;
			auto format = ChoosePixelFormat(dc, &descriptor);
			Require(format != 0 && SetPixelFormat(dc, format, &descriptor), "Could not set independent WGL pixel format");
			context = wglCreateContext(dc);
			Require(context != nullptr && wglMakeCurrent(dc, context), "Could not activate independent WGL context");
		}
		catch (...) {
			Release();
			throw;
		}
	}
	~ForeignContext() { Release(); }
	ForeignContext(ForeignContext const&) = delete;
	ForeignContext& operator=(ForeignContext const&) = delete;

	void Check() const {
		Require(wglGetCurrentContext() == context && wglGetCurrentDC() == dc,
				"A video operation replaced the caller's current WGL context or DC");
	}
};

void WriteVideoFixture() {
	std::ofstream file("quadrants.y4m", std::ios::binary);
	Require(static_cast<bool>(file), "Could not create deterministic Y4M fixture");
	file << "YUV4MPEG2 W32 H16 F25:1 Ip A1:1 C420jpeg\n";
	// BT.601 limited-range red, green, blue, white quadrants. The second
	// frame rotates their placement to expose stale uploads and orientation.
	constexpr std::array<std::array<unsigned char, 3>, 4> colors{{{81, 90, 240}, {145, 54, 34}, {41, 240, 110}, {235, 128, 128}}};
	for (int frame = 0; frame < 2; ++frame) {
		file << "FRAME\n";
		for (int plane = 0; plane < 3; ++plane) {
			int width = plane == 0 ? 32 : 16;
			int height = plane == 0 ? 16 : 8;
			for (int y = 0; y < height; ++y)
				for (int x = 0; x < width; ++x) {
					auto quadrant = (x >= width / 2 ? 1 : 0) + (y >= height / 2 ? 2 : 0);
					file.put(static_cast<char>(colors[(quadrant + frame) % 4][plane]));
				}
		}
	}
	file.close();
	Require(static_cast<bool>(file), "Could not finish deterministic Y4M fixture");
}

void Pixel(std::vector<unsigned char> const& pixels, int width, int height,
		   int x, int y, Rgb expected, std::string_view description) {
	Require(width > 0 && height > 0 && pixels.size() == static_cast<std::size_t>(width) * height * 4,
			"Framebuffer dimensions did not match the diagnostic readback");
	Require(x >= 0 && y >= 0 && x < width && y < height, "Pixel assertion was outside the framebuffer");
	auto offset = (static_cast<std::size_t>(y) * width + x) * 4;
	for (int channel = 0; channel < 3; ++channel) {
		auto actual = static_cast<int>(pixels[offset + channel]);
		Require(std::abs(actual - expected[channel]) <= 2,
				std::string(description) + ": channel " + std::to_string(channel) + " expected " +
					std::to_string(expected[channel]) + ", got " + std::to_string(actual));
	}
}

void Hr(HRESULT result, std::string_view operation) {
	Require(SUCCEEDED(result), std::string(operation) + ": HRESULT " + std::to_string(result));
}

void NoVisibleChild(HWND owner) {
	bool found = false;
	EnumChildWindows(owner, [](HWND child, LPARAM data) -> BOOL {
		if (IsWindowVisible(child))
			*reinterpret_cast<bool *>(data) = true;
		return TRUE; }, reinterpret_cast<LPARAM>(&found));
	Require(!found, "Composited video created a separately visible child HWND");
}

class CompositedSmoke {
	struct ModalResizeState {
		std::ofstream diagnostics{"video-resize-native.txt"};
		RECT initial{};
		RECT initial_client{};
		std::chrono::steady_clock::time_point deadline;
		bool active = false;
		bool waiting_frame = false;
		bool finished = false;
		int entered = 0;
		int exited = 0;
		int step = 0;
		int presented_steps = 0;
		int parent_paints = 0;
		std::string failure;
	};
	ModalResizeState *modal_resize = nullptr;
	std::ofstream report{"video-result.txt"};
	std::unique_ptr<VideoProvider> provider;
	VideoFrame frame;
	std::unique_ptr<GuiWindow> window;
	GuiBoundsComposition *clip = nullptr;
	GuiBoundsComposition *pane = nullptr;
	std::unique_ptr<ResizeRepaint> pump;
	std::unique_ptr<CompositedVideoSurface> surface;
	std::string backend = std::getenv("AEGISUB_GACUI_VIDEO_RENDERER") ? std::getenv("AEGISUB_GACUI_VIDEO_RENDERER") : "opengl";
	std::string failure;
	bool completed = false;
	bool checking_resize = false;
	uint64_t parent_renders = 0;
	D2D1_SIZE_U parent_size{};

	auto ErrorHandler() {
		return [this](std::exception_ptr const& error) { failure = Describe(error); };
	}
	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	void Tick() {
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		Require(failure.empty(), failure);
	}
	void Present(int number, SubtitleOverlay const *overlay = nullptr) {
		provider->GetFrame(number, frame);
		surface->Present(MakeSourceFrameView(frame, provider->GetColorMetadata()), number, overlay);
		Require(failure.empty(), failure);
	}
	void Quadrants(std::vector<unsigned char> const& pixels, CompositedVideoSurfaceSnapshot const& state, int number) {
		constexpr std::array<Rgb, 4> colors{{{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255}}};
		auto const& view = state.viewport;
		Require(view.width > 0 && view.height > 0 && std::abs(view.width - 2 * view.height) <= 1,
				"The retained source aspect ratio changed");
		for (int quadrant = 0; quadrant < 4; ++quadrant)
			Pixel(pixels, state.width, state.height, view.x + view.width * (quadrant % 2 ? 3 : 1) / 4,
				  view.y + view.height * (quadrant / 2 ? 3 : 1) / 4, colors[(quadrant + number) % 4], "Decoded quadrant");
	}
	void CheckGlFrame(int number) {
		auto count = surface->DebugInteropRenderCount();
		auto state = surface->DebugSnapshot();
		auto pixels = surface->CaptureRgba();
		Require(surface->DebugInteropRenderCount() == count, "Diagnostic GL readback unexpectedly redrew the retained image");
		Require(state.visible && state.frame_number == number, "Composited snapshot did not retain the latest visible frame");
		Quadrants(pixels, state, number);
	}

	// Render through the actual composition callback into an independent target
	// on the parent's D2D device. This observes GPU-composited pixels, not a screen
	// capture or a GetDC fallback on an inactive desktop.
	std::vector<unsigned char> ComposeIntoIndependentTarget(
		Rect bounds = Rect(16, 16, 144, 112), Rect clip_bounds = Rect(16, 16, 144, 112), float dpi = 96) {
		auto *provider2d = elements_windows_d2d::GetWindowsDirect2DObjectProvider();
		auto *parent_rt = provider2d->GetNativeWindowDirect2DRenderTarget(window->GetNativeWindow());
		Require(parent_rt != nullptr, "Gac parent had no actual D2D render target");
		ComPtr<ID2D1Device> device2d;
		ComPtr<ID3D11Device> device3d;
		{
			ComPtr<ID2D1DeviceContext> parent_context;
			Hr(parent_rt->QueryInterface(IID_PPV_ARGS(&parent_context)), "Query parent D2D context");
			parent_context->GetDevice(&device2d);
			ComPtr<ID2D1Image> image;
			parent_context->GetTarget(&image);
			Require(image != nullptr, "Actual parent D2D context had no target");
			ComPtr<ID2D1Bitmap1> bitmap;
			Hr(image.As(&bitmap), "Query actual parent target bitmap");
			ComPtr<IDXGISurface> dxgi;
			Hr(bitmap->GetSurface(&dxgi), "Query actual parent target surface");
			Hr(dxgi->GetDevice(IID_PPV_ARGS(&device3d)), "Query actual parent D3D device");
		}
		// All parent swapchain target references have now been released.
		ComPtr<ID2D1DeviceContext> context2d;
		Hr(device2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &context2d), "Create independent D2D context");
		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = 192;
		desc.Height = 144;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_DEFAULT;
		desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
		ComPtr<ID3D11Texture2D> texture;
		Hr(device3d->CreateTexture2D(&desc, nullptr, &texture), "Create independent composition texture");
		ComPtr<IDXGISurface> dxgi;
		Hr(texture.As(&dxgi), "Query independent composition surface");
		auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
												  D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
		ComPtr<ID2D1Bitmap1> target;
		Hr(context2d->CreateBitmapFromDxgiSurface(dxgi.Get(), &properties, &target), "Create independent D2D target");
		context2d->SetTarget(target.Get());
		context2d->SetDpi(dpi, dpi);
		context2d->SetTransform(D2D1::Matrix3x2F::Identity());
		context2d->BeginDraw();
		context2d->Clear(D2D1::ColorF(17.0f / 255, 31.0f / 255, 47.0f / 255, 1));
		// The real GacUI parent uses this clip mode. Fractional edge coverage
		// is distinct from resampling the fully covered interior texels.
		context2d->PushAxisAlignedClip(D2D1::RectF(static_cast<float>(clip_bounds.x1), static_cast<float>(clip_bounds.y1),
												   static_cast<float>(clip_bounds.x2), static_cast<float>(clip_bounds.y2)),
									   D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
		auto element = pane->GetOwnedElement().Cast<elements::GuiDirect2DElement>();
		Require(element != nullptr, "Composited pane did not own the expected D2D element");
		elements::GuiDirect2DElementEventArgs args(element.Obj(), context2d.Get(), provider2d->GetDirectWriteFactory(),
												   provider2d->GetDirect2DFactory(), bounds);
		auto before = surface->DebugInteropRenderCount();
		element->Rendering.Execute(args);
		context2d->PopAxisAlignedClip();
		Hr(context2d->EndDraw(), "Finish independent D2D composition");
		Require(failure.empty(), failure);
		Require(surface->DebugInteropRenderCount() > before, "Composition callback did not render through shared GL texture");
		D2D1_MATRIX_3X2_F transform{};
		context2d->GetTransform(&transform);
		Require(transform._11 == 1 && transform._22 == 1 && transform._12 == 0 && transform._21 == 0 &&
					transform._31 == 0 && transform._32 == 0,
				"Video composition leaked its orientation transform to the parent");
		context2d->SetTarget(nullptr);
		desc.Usage = D3D11_USAGE_STAGING;
		desc.BindFlags = 0;
		desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		ComPtr<ID3D11Texture2D> staging;
		Hr(device3d->CreateTexture2D(&desc, nullptr, &staging), "Create diagnostic staging texture");
		ComPtr<ID3D11DeviceContext> context3d;
		device3d->GetImmediateContext(&context3d);
		context3d->CopyResource(staging.Get(), texture.Get());
		D3D11_MAPPED_SUBRESOURCE mapped{};
		Hr(context3d->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Read actual D2D-composited pixels");
		auto unmap = agi::make_scope_exit([&] { context3d->Unmap(staging.Get(), 0); });
		std::vector<unsigned char> pixels(192 * 144 * 4);
		for (std::size_t y = 0; y < 144; ++y) {
			auto *row = static_cast<unsigned char const *>(mapped.pData) + y * mapped.RowPitch;
			for (std::size_t x = 0; x < 192; ++x) {
				auto offset = (y * 192 + x) * 4;
				pixels[offset] = row[x * 4 + 2];
				pixels[offset + 1] = row[x * 4 + 1];
				pixels[offset + 2] = row[x * 4];
				pixels[offset + 3] = row[x * 4 + 3];
			}
		}
		return pixels;
	}

	void CompareOneToOneComposition(std::vector<unsigned char> const& pixels, Rect bounds, Rect clip_bounds, float dpi) {
		auto state = surface->DebugSnapshot();
		auto source = surface->CaptureRgba();
		int left = static_cast<int>(bounds.x1 * dpi / 96.0), top = static_cast<int>(bounds.y1 * dpi / 96.0);
		int right = static_cast<int>(bounds.x2 * dpi / 96.0), bottom = static_cast<int>(bounds.y2 * dpi / 96.0);
		double clip_left = clip_bounds.x1 * dpi / 96.0, clip_top = clip_bounds.y1 * dpi / 96.0;
		double clip_right = clip_bounds.x2 * dpi / 96.0, clip_bottom = clip_bounds.y2 * dpi / 96.0;
		Require(state.width == right - left && state.height == bottom - top &&
					source.size() == static_cast<std::size_t>(state.width) * state.height * 4,
				"Video source and one-to-one parent destination have different physical edges");
		Require(pixels.size() == 192 * 144 * 4, "Video parent readback has unexpected dimensions");
		constexpr std::array<unsigned char, 4> background{17, 31, 47, 255};
		int compared = 0;
		for (int y = 0; y < 144; ++y) {
			for (int x = 0; x < 192; ++x) {
				auto target = (static_cast<std::size_t>(y) * 192 + x) * 4;
				bool outside = x < left || x >= right || y < top || y >= bottom ||
							   x + 1 <= clip_left || x >= clip_right || y + 1 <= clip_top || y >= clip_bottom;
				if (outside) {
					for (int channel = 0; channel < 4; ++channel)
						Require(pixels[target + channel] == background[channel], "Video composition altered a pixel outside its destination or inherited clip");
				}
				else if (x > left && x < right - 1 && y > top && y < bottom - 1 &&
						 x >= std::ceil(clip_left) && x < std::floor(clip_right) && y >= std::ceil(clip_top) && y < std::floor(clip_bottom)) {
					auto texel = (static_cast<std::size_t>(y - top) * state.width + x - left) * 4;
					for (int channel = 0; channel < 3; ++channel)
						Require(pixels[target + channel] == source[texel + channel],
								"One-to-one video parent composition changed a fully covered source texel: x=" + std::to_string(x) + " y=" + std::to_string(y) + " channel=" + std::to_string(channel));
					Require(pixels[target + 3] == 255, "One-to-one video parent composition became transparent");
					++compared;
				}
			}
		}
		Require(compared > 4000, "Fractional composition did not compare a representative fully covered video region");
		// A fractional inherited clip legitimately blends its boundary pixel.
		// Check that coverage independently instead of allowing its tolerance
		// to mask any mismatch in the byte-exact interior comparison above.
		int edge_x = static_cast<int>(std::floor(clip_left));
		int edge_y = static_cast<int>((std::ceil(clip_top) + std::floor(clip_bottom)) / 2);
		Require(edge_x > left && edge_x < right - 1 && edge_y > top && edge_y < bottom - 1 && clip_left != edge_x,
				"Fractional video clip fixture has no partially covered interior boundary");
		auto texel = (static_cast<std::size_t>(edge_y - top) * state.width + edge_x - left) * 4;
		double coverage = edge_x + 1 - clip_left;
		Rgb expected{};
		bool distinct = false;
		for (int channel = 0; channel < 3; ++channel) {
			expected[channel] = static_cast<int>(std::lround(source[texel + channel] * coverage + background[channel] * (1 - coverage)));
			distinct = distinct || (std::abs(expected[channel] - source[texel + channel]) > 8 && std::abs(expected[channel] - background[channel]) > 8);
		}
		Require(distinct, "Fractional video clip boundary is indistinguishable from its source or background");
		Pixel(pixels, 192, 144, edge_x, edge_y, expected, "PER_PRIMITIVE inherited clip coverage");
	}

	void CheckCompositionPixels(bool cleared) {
		auto pixels = ComposeIntoIndependentTarget();
		for (int y = 0; y < 144; ++y) {
			for (int x = 0; x < 192; ++x) {
				auto offset = static_cast<std::size_t>(y * 192 + x) * 4;
				Require(pixels[offset + 3] == 255, "Final D2D parent target contains transparent pixels");
				bool inside = x >= 16 && x < 144 && y >= 16 && y < 112;
				if (!inside)
					Pixel(pixels, 192, 144, x, y, {17, 31, 47}, "Outside video composition bounds");
				else if (cleared || y < 32 || y >= 96)
					Pixel(pixels, 192, 144, x, y, {0, 0, 0}, "Composited clear or letterbox");
			}
		}
		if (!cleared) {
			Pixel(pixels, 192, 144, 48, 48, {255, 0, 0}, "D2D top-left red quadrant");
			Pixel(pixels, 192, 144, 112, 48, {0, 255, 0}, "D2D top-right green quadrant");
			Pixel(pixels, 192, 144, 48, 80, {0, 0, 255}, "D2D bottom-left blue quadrant");
			Pixel(pixels, 192, 144, 112, 80, {255, 255, 255}, "D2D bottom-right white quadrant");
		}
	}

	void DecodedAndOverlay() {
		Present(0);
		Require(frame.data.size() == frame.width * frame.height * 4, "Decoded fixture was not tightly packed BGRA");
		for (std::size_t offset = 3; offset < frame.data.size(); offset += 4)
			Require(frame.data[offset] == 0, "Decoded fixture no longer exercises zero source alpha padding");
		Tick();
		CheckGlFrame(0);
		Require(surface->DebugSnapshot().renderer_backend == backend, "The selected video renderer silently changed backend");
		std::ofstream backend_report("video-backend.txt");
		backend_report << "requested=" << backend << "\nactual=" << surface->DebugSnapshot().renderer_backend << '\n';
		backend_report.close();
		Require(static_cast<bool>(backend_report), "Could not record the actual video backend");
		Present(1);
		std::ranges::fill(frame.data, 0);
		Tick();
		CheckGlFrame(1);
		SubtitleOverlayStorage storage;
		storage.Reset(8, 4, false);
		storage.has_visible_content = true;
		for (std::size_t i = 0; i < storage.pixels.size(); i += 4) {
			storage.pixels[i] = 128;
			storage.pixels[i + 1] = 0;
			storage.pixels[i + 2] = 128;
			storage.pixels[i + 3] = 128;
		}
		auto overlay = storage.MakeView(true);
		overlay.canvas_width = 32;
		overlay.canvas_height = 16;
		overlay.target_x = 4;
		overlay.target_y = 2;
		overlay.composition_mode = SubtitleOverlayCompositionMode::PremultipliedAlpha;
		Present(0, &overlay);
		Tick();
		auto state = surface->DebugSnapshot();
		auto pixels = surface->CaptureRgba();
		auto const& view = state.viewport;
		Pixel(pixels, state.width, state.height, view.x + view.width / 4, view.y + view.height / 4,
			  {255, 0, 128}, "Premultiplied overlay over decoded video");
		Pixel(pixels, state.width, state.height, view.x + 3 * view.width / 4, view.y + view.height / 4,
			  {0, 255, 0}, "Video outside premultiplied overlay");
		auto const before_capture = surface->DebugSnapshot();
		auto raw = surface->CaptureFrameRgba(true);
		auto subtitled = surface->CaptureFrameRgba(false);
		Require(raw.width == 32 && raw.height == 16 && subtitled.width == 32 && subtitled.height == 16,
				"Frame capture did not preserve natural source dimensions");
		Pixel(raw.rgba, raw.width, raw.height, 8, 4, {255, 0, 0}, "Raw capture excluded subtitle overlay");
		Pixel(subtitled.rgba, subtitled.width, subtitled.height, 8, 4, {255, 0, 128}, "Subtitled capture retained overlay");
		Require(surface->DebugSnapshot().drawn_revision == before_capture.drawn_revision &&
					surface->DebugSnapshot().present_count == before_capture.present_count,
				"Frame capture submitted or invalidated the parent preview");
		Require(surface->CaptureRgba() == pixels, "Frame capture changed the retained preview pixels");
		Present(1, &overlay);
		Tick();
		auto resumed = surface->DebugSnapshot();
		auto resumed_pixels = surface->CaptureRgba();
		Pixel(resumed_pixels, resumed.width, resumed.height, resumed.viewport.x + 3 * resumed.viewport.width / 4,
			  resumed.viewport.y + resumed.viewport.height / 4, {0, 0, 255}, "Preview restored its framebuffer after frame capture");
		Pass("CompositedSurfaceCapturesRawAndSubtitleFramesWithoutChangingPreview");
		Present(0);
		Tick();
		CheckGlFrame(0);
		Pass("CompositedSurfaceRendersDecodedFramesAndOverlay");
		CheckCompositionPixels(false);
		Pass("CompositedSurfaceProducesOpaqueD2DPixels");
		surface->Clear();
		CheckCompositionPixels(true);
		Require(surface->DebugSnapshot().frame_number == -1, "Clear retained the source frame metadata");
		auto empty = surface->CaptureRgba();
		Require(!empty.empty(), "Clear did not preserve a readable black framebuffer");
		for (std::size_t offset = 0; offset < empty.size(); offset += 4)
			Require(empty[offset] == 0 && empty[offset + 1] == 0 && empty[offset + 2] == 0,
					"Clear retained nonblack video or overlay pixels");
		Pass("CompositedSurfaceClearsRetainedPixels");
		Present(0);
		Tick();
	}

	void NpotSourceAndDirtyOverlayEdges() {
		VideoFrame source{.data = std::vector<unsigned char>(30 * 18 * 4), .width = 30, .height = 18, .pitch = 30 * 4, .flipped = false};
		auto fill = [](std::vector<unsigned char>& pixels, Rgb color) {
			for (std::size_t offset = 0; offset < pixels.size(); offset += 4) {
				pixels[offset] = static_cast<unsigned char>(color[2]);
				pixels[offset + 1] = static_cast<unsigned char>(color[1]);
				pixels[offset + 2] = static_cast<unsigned char>(color[0]);
				pixels[offset + 3] = 255;
			}
		};
		auto check_edges = [&](Rgb edge, Rgb corner, Rgb center) {
			ComposeIntoIndependentTarget();
			auto state = surface->DebugSnapshot();
			auto pixels = surface->CaptureRgba();
			auto const& view = state.viewport;
			Require(view.width > 30 && view.height > 18 && view.width % 30 != 0 && view.height % 18 != 0,
					"The NPOT edge check did not exercise fractional upscaling");
			// glViewport is bottom-origin; diagnostic capture is top-origin.
			int top = state.height - view.y - view.height;
			int right = view.x + view.width - 1;
			int bottom = top + view.height - 1;
			Pixel(pixels, state.width, state.height, right, top + view.height / 2, edge, "NPOT right padding guard");
			Pixel(pixels, state.width, state.height, view.x + view.width / 2, bottom, edge, "NPOT bottom padding guard");
			Pixel(pixels, state.width, state.height, right, bottom, corner, "NPOT bottom-right padding guard");
			Pixel(pixels, state.width, state.height, view.x + view.width / 2, top + view.height / 2, center, "NPOT unchanged interior");
		};
		// Two different uploads reuse the same NPOT allocation: a guard which
		// remains uninitialized or retains the first color cannot satisfy both.
		for (Rgb color : {Rgb{255, 0, 0}, Rgb{0, 255, 0}}) {
			fill(source.data, color);
			surface->Present(MakeSourceFrameView(source), 0);
			check_edges(color, color, color);
		}
		fill(source.data, {0, 0, 0});
		SubtitleOverlayStorage storage;
		storage.Reset(30, 18, false);
		storage.has_visible_content = true;
		fill(storage.pixels, {255, 0, 0});
		auto overlay = storage.MakeView(true);
		surface->Present(MakeSourceFrameView(source), 0, &overlay);
		check_edges({255, 0, 0}, {255, 0, 0}, {255, 0, 0});
		auto set_pixel = [&](int x, int y, Rgb color) {
			auto offset = static_cast<std::size_t>(y * 30 + x) * 4;
			storage.pixels[offset] = static_cast<unsigned char>(color[2]);
			storage.pixels[offset + 1] = static_cast<unsigned char>(color[1]);
			storage.pixels[offset + 2] = static_cast<unsigned char>(color[0]);
		};
		for (int y = 0; y < 18; ++y)
			set_pixel(29, y, {0, 0, 255});
		for (int x = 0; x < 30; ++x)
			set_pixel(x, 17, {0, 0, 255});
		storage.dirty_rects = {{.x = 29, .y = 0, .width = 1, .height = 18}, {.x = 0, .y = 17, .width = 30, .height = 1}};
		overlay = storage.MakeView(true);
		surface->Present(MakeSourceFrameView(source), 0, &overlay);
		check_edges({0, 0, 255}, {0, 0, 255}, {255, 0, 0});
		set_pixel(29, 17, {0, 255, 0});
		storage.dirty_rects = {{.x = 29, .y = 17, .width = 1, .height = 1}};
		overlay = storage.MakeView(true);
		surface->Present(MakeSourceFrameView(source), 0, &overlay);
		check_edges({0, 0, 255}, {0, 255, 0}, {255, 0, 0});
		surface->Present(MakeSourceFrameView(source), 0);
		check_edges({0, 0, 0}, {0, 0, 0}, {0, 0, 0});
		Pass("CompositedSurfaceReplicatesNpotSourceAndDirtyOverlayEdges");
		Present(0);
		Tick();
	}

	void Resize() {
		auto owner = Handle(*window);
		NoVisibleChild(owner);
		RECT initial{};
		Require(GetWindowRect(owner, &initial) != 0, "Could not inspect the isolated resize owner");
		checking_resize = true;
		auto reset = agi::make_scope_exit([&] { checking_resize = false; });
		SendMessageW(owner, WM_ENTERSIZEMOVE, 0, 0);
		for (int step = 1; step <= 12; ++step) {
			auto scale = step <= 6 ? step : 12 - step;
			auto before_parent = parent_renders;
			auto before_video = surface->DebugInteropRenderCount();
			RECT proposed = initial;
			proposed.right += scale * 19;
			proposed.bottom += scale * 13;
			SendMessageW(owner, WM_SIZING, WMSZ_BOTTOMRIGHT, reinterpret_cast<LPARAM>(&proposed));
			Require(SetWindowPos(owner, nullptr, 0, 0, proposed.right - proposed.left, proposed.bottom - proposed.top,
								 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != 0,
					"Could not resize the owned parent HWND");
			Require(InvalidateRect(owner, nullptr, FALSE) != 0, "Could not invalidate the isolated resize owner");
			UpdateWindow(owner);
			// No extra timer, readback, or redraw may repair stale resize evidence.
			Require(failure.empty(), failure);
			Require(parent_renders > before_parent && surface->DebugInteropRenderCount() > before_video,
					"Owned resize paint did not render parent and composited GL video before returning");
			RECT client{};
			Require(GetClientRect(owner, &client) != 0 && std::cmp_equal(client.right, parent_size.width) &&
						std::cmp_equal(client.bottom, parent_size.height),
					"Resize painted into stale parent target dimensions");
			NoVisibleChild(owner);
		}
		SendMessageW(owner, WM_EXITSIZEMOVE, 0, 0);
		Pass("CompositedSurfaceResizesInsideParentWithoutVisibleChild");
	}

	void ClipAndVisibility() {
		// The real D2D clip, not an HWND region, owns the final visible pixels.
		auto pixels = ComposeIntoIndependentTarget(Rect(16, 16, 144, 112), Rect(32, 40, 128, 88));
		for (int y = 0; y < 144; ++y)
			for (int x = 0; x < 192; ++x)
				if (x < 32 || x >= 128 || y < 40 || y >= 88)
					Pixel(pixels, 192, 144, x, y, {17, 31, 47}, "Outside inherited composition clip");
		Pixel(pixels, 192, 144, 48, 48, {255, 0, 0}, "Video retained inside composition clip");
		Tick();
		auto no_submission = [&](std::string_view state_name) {
			auto before = surface->DebugSnapshot().present_count;
			auto parent_before = parent_renders;
			window->GetGraphicsHost()->RequestRender();
			Tick();
			Require(parent_renders > parent_before, "Visibility test did not exercise a parent render");
			Require(surface->DebugSnapshot().present_count == before, std::string(state_name) + " pane still submitted video pixels");
			Require(!surface->DebugSnapshot().visible, std::string(state_name) + " pane still reported visible output");
			NoVisibleChild(Handle(*window));
		};
		clip->SetVisible(false);
		no_submission("Hidden ancestor");
		clip->SetVisible(true);
		Tick();
		CheckGlFrame(0);
		pane->SetAlignmentToParent(Margin(-1, -1, -1, -1));
		auto bounds = clip->GetCachedBounds();
		pane->SetExpectedBounds(Rect(Point(bounds.Width() + 20, 0), Size(32, 16)));
		Tick();
		Require(!surface->DebugSnapshot().visible, "Fully clipped pane reported visible output");
		NoVisibleChild(Handle(*window));
		// GacUI still invokes a leaf element renderer when its bounds are
		// outside the current ancestor clip. A clipped DrawBitmap is valid;
		// assert its final pixels instead of requiring an optimization in GacUI.
		pixels = ComposeIntoIndependentTarget(Rect(16, 16, 144, 112), Rect(150, 120, 180, 130));
		for (int y = 0; y < 144; ++y)
			for (int x = 0; x < 192; ++x)
				Pixel(pixels, 192, 144, x, y, {17, 31, 47}, "Fully clipped composition output");
		pane->SetExpectedBounds(Rect(Point(0, 0), Size(0, 16)));
		no_submission("Zero width");
		pane->SetAlignmentToParent(Margin(0, 0, 0, 0));
		Tick();
		Require(clip->RemoveChild(pane), "Could not detach the video composition");
		no_submission("Detached");
		Require(clip->AddChild(pane), "Could not reattach the video composition");
		Tick();
		CheckGlFrame(0);
		Pass("CompositedSurfaceUsesCompositionClipAndVisibility");
	}

	void FractionalDpi() {
		for (float dpi : {120.f, 144.f}) {
			Rect bounds = dpi == 120.f ? Rect(1, 3, 132, 98) : Rect(3, 5, 124, 91);
			Rect clip_bounds(9, 11, 113, 83);
			auto pixels = ComposeIntoIndependentTarget(bounds, clip_bounds, dpi);
			if (dpi == 120.f) {
				// Absolute edges have different fractional residues: scaling width
				// alone gives 163, but independently truncated edges span 164.
				auto state = surface->DebugSnapshot();
				Require(state.width == 164 && state.height == 119,
						"Fractional DPI did not size the shared texture from absolute physical edges");
				CheckGlFrame(0);
			}
			auto name = "video-dpi-" + std::to_string(dpi) + "-parent.ppm";
			std::ofstream artifact(name, std::ios::binary);
			artifact << "P6\n192 144\n255\n";
			for (std::size_t offset = 0; offset < pixels.size(); offset += 4)
				artifact.write(reinterpret_cast<char const *>(pixels.data() + offset), 3);
			Require(static_cast<bool>(artifact), "Could not write fractional-DPI video composition artifact");
			CompareOneToOneComposition(pixels, bounds, clip_bounds, dpi);
		}
		{
			// A synthetic target isolates the minimum-one-texel contract. This
			// is neither an actual Windows DPI nor a live-parent clip assertion.
			auto pixels = ComposeIntoIndependentTarget(Rect(0, 0, 1, 1), Rect(0, 0, 2, 2), 48);
			auto state = surface->DebugSnapshot();
			auto source = surface->CaptureRgba();
			std::ofstream artifact("video-minimum-span-parent.ppm", std::ios::binary);
			artifact << "P6\n192 144\n255\n";
			for (std::size_t offset = 0; offset < pixels.size(); offset += 4)
				artifact.write(reinterpret_cast<char const *>(pixels.data() + offset), 3);
			Require(static_cast<bool>(artifact), "Could not write minimum-span video composition pixels");
			std::ofstream geometry("video-minimum-span.json");
			geometry << R"({"synthetic_target":true,"dpi":48,"bounds":[0,0,1,1],"clip":[0,0,2,2],)"
					 << R"("source_width":)" << state.width << R"(,"source_height":)" << state.height
					 << R"(,"source_bytes":)" << source.size() << R"(,"parent_width":192,"parent_height":144,"source_rgba":)";
			if (source.size() >= 4)
				geometry << '[' << static_cast<int>(source[0]) << ',' << static_cast<int>(source[1]) << ',' << static_cast<int>(source[2]) << ',' << static_cast<int>(source[3]) << ']';
			else
				geometry << "null";
			geometry << ",\"parent_origin_rgba\":[" << static_cast<int>(pixels[0]) << ',' << static_cast<int>(pixels[1]) << ',' << static_cast<int>(pixels[2]) << ',' << static_cast<int>(pixels[3]) << "]}\n";
			Require(static_cast<bool>(geometry), "Could not write minimum-span video composition geometry");
			Require(state.width == 1 && state.height == 1 && source.size() == 4,
					"Subpixel DIP bounds did not retain a one-by-one physical source");
			constexpr std::array<unsigned char, 4> background{17, 31, 47, 255};
			// The decoded provider's fourth byte is unused. The compositor uses
			// ALPHA_MODE_IGNORE, so require exact RGB and an opaque parent alpha.
			Require(!std::equal(source.begin(), source.begin() + 3, background.begin()),
					"Minimum-span source RGB is indistinguishable from the parent background");
			for (int y = 0; y < 144; ++y)
				for (int x = 0; x < 192; ++x)
					for (int channel = 0; channel < 4; ++channel) {
						auto offset = (static_cast<std::size_t>(y) * 192 + x) * 4 + channel;
						auto expected = x == 0 && y == 0 && channel < 3 ? source[channel] : background[channel];
						Require(pixels[offset] == expected, "Minimum-span composition did not transfer exactly one source texel at the origin");
					}
		}
		auto const previous_parent_renders = parent_renders;
		auto const previous_gl_renders = surface->DebugInteropRenderCount();
		window->GetGraphicsHost()->RequestRender();
		Tick();
		Require(parent_renders > previous_parent_renders, "Synthetic composition was not followed by a real parent render");
		Require(surface->DebugInteropRenderCount() > previous_gl_renders, "Real parent render retained the synthetic one-pixel GL target");
		CheckGlFrame(0);
		Pass("CompositedSurfaceSizesFractionalDpiFromAbsoluteEdges");
	}

	void RejectInvalidFrames() {
		Present(1);
		Tick();
		auto state = surface->DebugSnapshot();
		auto renders = surface->DebugInteropRenderCount();
		RequireThrows<std::invalid_argument>([&] { surface->Present(SourceFrame{}, 0); },
											 "Empty source frame was accepted");
		RequireThrows<std::invalid_argument>([&] { surface->Present(MakeSourceFrameView(frame), -1); },
											 "Negative source frame index was accepted");
		auto invalid = MakeSourceFrameView(frame);
		invalid.width = 0;
		RequireThrows<std::invalid_argument>([&] { surface->Present(invalid, 0); },
											 "Zero-width source frame was accepted");
		Require(surface->DebugSnapshot().frame_number == state.frame_number &&
					surface->DebugSnapshot().present_count == state.present_count &&
					surface->DebugInteropRenderCount() == renders,
				"Rejected input changed the latest frame or submitted pixels");
		CheckGlFrame(1);
		Tick();
		CheckGlFrame(1);
		Pass("CompositedSurfaceRejectsInvalidFramesWithoutLosingImage");
		Present(0);
		Tick();
	}

	static LRESULT CALLBACK ModalWindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam,
											UINT_PTR, DWORD_PTR data) {
		auto *self = reinterpret_cast<CompositedSmoke *>(data);
		if (auto *state = self->modal_resize) {
			if (message == WM_ENTERSIZEMOVE || message == WM_EXITSIZEMOVE || message == WM_CANCELMODE ||
				message == WM_CAPTURECHANGED || message == WM_KEYDOWN || message == WM_KEYUP || message == WM_LBUTTONUP ||
				message == WM_ACTIVATE || message == WM_ACTIVATEAPP) {
				state->diagnostics << "message=" << message << " wparam=" << wparam << " active=" << state->active
								   << " step=" << state->step << " waiting=" << state->waiting_frame << '\n'
								   << std::flush;
			}
			if (message == WM_ENTERSIZEMOVE) {
				++state->entered;
				state->active = true;
			}
			else if (message == WM_EXITSIZEMOVE) {
				++state->exited;
				state->active = false;
			}
			else if (message == WM_PAINT && state->active)
				++state->parent_paints;
		}
		return DefSubclassProc(hwnd, message, wparam, lparam);
	}

	static void CancelModalResize(HWND owner) {
		SendMessageW(owner, WM_CANCELMODE, 0, 0);
		if (GetCapture() == owner)
			ReleaseCapture();
		PostMessageW(owner, WM_CANCELMODE, 0, 0);
	}

	static void CALLBACK ModalResizeTimer(HWND owner, UINT, UINT_PTR id, DWORD) {
		auto *self = reinterpret_cast<CompositedSmoke *>(id);
		auto *state = self->modal_resize;
		if (!state)
			return;
		try {
			Require(std::chrono::steady_clock::now() < state->deadline,
					"Native sizing did not complete a parent presentation before its deadline");
			Require(state->active, "The native owner timer ran outside the system sizing loop");
			if (!state->failure.empty() || state->finished) {
				CancelModalResize(owner);
				return;
			}
			if (state->waiting_frame)
				return;
			constexpr std::array<POINT, 3> changes{{{.x = 24, .y = 18}, {.x = 56, .y = 36}, {.x = 0, .y = 0}}};
			auto change = changes[state->step++];
			auto step = state->step;
			auto expected_width = state->initial_client.right + change.x;
			auto expected_height = state->initial_client.bottom + change.y;
			auto presents = self->surface->DebugSnapshot().present_count;
			auto parent_renders = self->parent_renders;
			state->waiting_frame = true;
			// Observe completion rather than entry into a Rendering callback.
			// This does not force a redraw or establish visible DWM presentation
			// on the inactive desktop; actual visual acceptance is separate.
			auto *host = self->window->GetBoundsComposition()->GetRelatedGraphicsHost();
			host->InvokeAfterRendering([self, step, expected_width, expected_height, presents, parent_renders] {
				auto *current = self->modal_resize;
				if (!current || current->step != step || !current->waiting_frame)
					return;
				try {
					Require(current->active, "The resized parent was only presented after leaving native sizing");
					Require(std::cmp_equal(self->parent_size.width, expected_width) &&
								std::cmp_equal(self->parent_size.height, expected_height),
							"Native sizing completed a stale-size parent render target");
					NoVisibleChild(Handle(*self->window));
					Require(self->parent_renders > parent_renders, "Native sizing skipped parent composition");
					Require(self->surface->DebugSnapshot().present_count > presents,
							"Native sizing presented the parent without refreshing the resized video");
					++current->presented_steps;
					current->waiting_frame = false;
					if (step == 3) {
						Require(std::chrono::steady_clock::now() < current->deadline,
								"Native sizing completed its final presentation after the deadline");
						// Finish with the verified draw, not an unrelated later timer tick.
						// Post cancellation so the current render stack can unwind first.
						Require(PostMessageW(Handle(*self->window), WM_CANCELMODE, 0, 0) != 0,
								"Could not end native sizing after the final presentation");
						current->finished = true;
					}
					current->diagnostics << "step=" << step << " presented_while_sizing=1 parent_paints="
										 << current->parent_paints << '\n'
										 << std::flush;
				}
				catch (...) {
					current->failure = Describe(std::current_exception());
				}
			});
			Require(SetWindowPos(owner, nullptr, 0, 0,
								 state->initial.right - state->initial.left + change.x,
								 state->initial.bottom - state->initial.top + change.y,
								 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != 0,
					"Could not resize the isolated owner inside its native sizing loop");
		}
		catch (...) {
			state->failure = Describe(std::current_exception());
			CancelModalResize(owner);
		}
	}

	void NativeModalResize() {
		auto *owner = Handle(*window);
		Require(GetWindowThreadProcessId(owner, nullptr) == GetCurrentThreadId(), "Native sizing must run on the window's owning thread");
		auto input = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
		Require(input != nullptr, "Could not verify the isolated sizing desktop");
		auto close_input = agi::make_scope_exit([&] { CloseDesktop(input); });
		std::array<wchar_t, 256> input_name{};
		std::array<wchar_t, 256> thread_name{};
		DWORD needed = 0;
		Require(GetUserObjectInformationW(input, UOI_NAME, input_name.data(), sizeof(input_name), &needed) != 0 &&
					GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, thread_name.data(), sizeof(thread_name), &needed) != 0 &&
					std::wstring_view(input_name.data()) != std::wstring_view(thread_name.data()),
				"Native sizing tests must not run on the user's input desktop");
		ModalResizeState state;
		Require(static_cast<bool>(state.diagnostics), "Could not create native sizing diagnostics");
		Require(GetWindowRect(owner, &state.initial) != 0 && GetClientRect(owner, &state.initial_client) != 0,
				"Could not read initial native sizing bounds");
		modal_resize = &state;
		checking_resize = true;
		auto id = reinterpret_cast<UINT_PTR>(this);
		auto cleanup = agi::make_scope_exit([&] {
			KillTimer(owner, id);
			RemoveWindowSubclass(owner, ModalWindowProc, id);
			modal_resize = nullptr;
			checking_resize = false;
		});
		Require(SetWindowSubclass(owner, ModalWindowProc, id, reinterpret_cast<DWORD_PTR>(this)) != 0,
				"Could not observe native sizing messages");
		state.deadline = std::chrono::steady_clock::now() + std::chrono::seconds(6);
		Require(SetTimer(owner, id, 50, ModalResizeTimer) != 0, "Could not arm the isolated sizing driver");
		// This is the actual DefWindowProc modal loop. The test never moves the
		// system cursor, changes focus, sends global input, or synthesizes paint.
		// Use the keyboard menu entry and select an edge in this window's queue;
		// the mouse-hit low bits would require a physically held mouse button.
		Require(PostMessageW(owner, WM_KEYDOWN, VK_RIGHT, 1) != 0 &&
					PostMessageW(owner, WM_KEYUP, VK_RIGHT, static_cast<LPARAM>(0xC0000001u)) != 0,
				"Could not select the isolated keyboard sizing edge");
		SendMessageW(owner, WM_SYSCOMMAND, SC_SIZE, 0);
		state.diagnostics << "entered=" << state.entered << " exited=" << state.exited
						  << " presented_steps=" << state.presented_steps << " finished=" << state.finished
						  << " failure=" << state.failure << '\n';
		Require(state.failure.empty(), state.failure);
		Require(state.entered == 1 && state.exited == 1 && state.finished && state.presented_steps == 3,
				"The isolated native sizing loop did not enter, present every size, and exit normally");
		Pass("CompositedSurfacePresentsDuringSystemSizingLoop");
	}

	void RetireLostContext() {
		SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
		Present(0);
		Tick();
		CheckGlFrame(0);
		std::vector<HWND> context_windows;
		Require(EnumThreadWindows(GetCurrentThreadId(), [](HWND candidate, LPARAM state) -> BOOL {
			std::array<wchar_t, 256> name{};
			auto length = GetClassNameW(candidate, name.data(), static_cast<int>(name.size()));
			if (std::wstring_view(name.data(), static_cast<std::size_t>(length)) == L"AegisubGacCompositedGLContext")
				reinterpret_cast<std::vector<HWND> *>(state)->push_back(candidate);
			return TRUE; }, reinterpret_cast<LPARAM>(&context_windows)) != 0, "Could not enumerate the smoke context window");
		Require(context_windows.size() == 1, "Context-retirement smoke did not find exactly one owned native context window");
		Require(DestroyWindow(context_windows.front()) != 0, "Could not invalidate the owned context window");
		std::ofstream marker("video-context-retirement.txt");
		marker << "before-retirement\n";
		marker.close();
		Require(static_cast<bool>(marker), "Could not persist the context-retirement marker");
		std::set_terminate([] {
			if (auto *output = std::fopen("video-context-retirement.txt", "a")) {
				std::fputs("entered-terminate\n", output);
				std::fclose(output);
			}
			std::_Exit(86);
		});
		surface.reset();
		throw std::runtime_error("Retiring the invalidated context returned without fail-fast");
	}

	void ContextAndLifetime() {
		ForeignContext foreign;
		Present(1);
		foreign.Check();
		Tick();
		foreign.Check();
		CheckGlFrame(1);
		foreign.Check();
		for (bool raw : {true, false}) {
			auto capture = surface->CaptureFrameRgba(raw);
			foreign.Check();
			Require(capture.width == 32 && capture.height == 16, "Natural frame capture lost dimensions with a foreign current context");
		}
		surface->Clear();
		foreign.Check();
		Tick();
		foreign.Check();
		Pass("CompositedSurfaceRestoresForeignContext");
		surface.reset();
		foreign.Check();
		Tick();
		surface = std::make_unique<CompositedVideoSurface>(*window, *pane, ErrorHandler(), backend);
		Present(0);
		Tick();
		CheckGlFrame(0);
		foreign.Check();
		{
			auto auxiliary = std::make_unique<GuiWindow>(theme::ThemeName::Window);
			auxiliary->SetClientSize(Size(128, 96));
			auto *area = new GuiBoundsComposition;
			area->SetAlignmentToParent(Margin(0, 0, 0, 0));
			auxiliary->GetContainerComposition()->AddChild(area);
			auto detached = std::make_unique<CompositedVideoSurface>(*auxiliary, *area, ErrorHandler(), backend);
			detached->Present(MakeSourceFrameView(frame, provider->GetColorMetadata()), 0);
			auxiliary->ShowDeactivated();
			auxiliary->ForceCalculateSizeImmediately();
			Tick();
			Require(detached->DebugInteropRenderCount() > 0 && !detached->CaptureRgba().empty(),
					"Owner-first destruction did not exercise an initialized shared texture");
			foreign.Check();
			Require(DestroyWindow(Handle(*auxiliary)) != 0, "Could not destroy auxiliary native owner before its adapter");
			RequireThrows<std::runtime_error>([&] { detached->Present(MakeSourceFrameView(frame), 0); },
											  "Present silently succeeded after native owner destruction");
			RequireThrows<std::runtime_error>([&] { detached->Clear(); },
											  "Clear silently succeeded after native owner destruction");
			RequireThrows<std::runtime_error>([&] { detached->CaptureRgba(); },
											  "Capture silently succeeded after native owner destruction");
			Require(!detached->DebugSnapshot().visible, "Destroyed native owner retained a visible video snapshot");
			detached.reset();
			foreign.Check();
		}
		Require(failure.empty(), failure);
		NoVisibleChild(Handle(*window));
		Pass("CompositedSurfaceReleasesBothDestructionOrders");
	}

	void SecondarySubtitlePreviewOwnsIndependentDrawnFrames() {
		using aegisub::gacui::SecondarySubtitleView;
		using aegisub::gacui::SubtitleDocument;
		using aegisub::gacui::VideoSession;
		auto *previous_log = std::exchange(agi::log::log, nullptr);
		auto restore_log = agi::make_scope_exit([&] { agi::log::log = previous_log; });
		SecondaryPreviewQueue queue;
		AppRuntime runtime;
		auto const profile = std::filesystem::current_path() / "secondary-profile";
		std::filesystem::create_directories(profile / "user");
		std::filesystem::create_directories(profile / "local");
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		std::string initialization_error;
		Require(runtime.Initialize(std::move(options), initialization_error), "Could not initialize secondary preview runtime: " + initialization_error);
		OPT_SET("Video/Renderer/Backend")->SetString(backend);
		auto flush_before_shutdown = agi::make_scope_exit([&] { queue.Flush(); });
		auto living = std::make_shared<std::atomic<int>>(0);
		auto accepted_track_answers = std::make_shared<std::atomic<int>>(0);
		agi::SingleChoiceInteractionRequest const track_request{.title = "Preview tracks", .message = "Choose a video track", .choices = {"Track 0", "Track 1"}, .default_choice = 0, .request_id = "secondary-preview-tracks"};
		aegisub::gacui::VideoSessionSourceFactory factory = [living, accepted_track_answers, track_request](auto const& request, auto *, auto const& choices) {
			if (request.path == "secondary-multitrack.scripted") {
				auto const selected = choices->RequestSingleChoice(track_request);
				Require(selected == 1, "The accepted non-default main video track was not replayed to the secondary decoder");
				++*accepted_track_answers;
			}
			return std::make_unique<SecondaryPreviewSource>(living);
		};
		auto make_document = [](char const *color) {
			auto result = std::make_shared<SubtitleDocument>();
			result->New();
			result->RunAutomation(result->Revision(), [](AssFile& file) {
				file.SetScriptInfo("PlayResX", "160");
				file.SetScriptInfo("PlayResY", "90");
				file.Events.front().End = 2000;
				file.Commit("Set preview resolution", AssFile::COMMIT_SCRIPTINFO);
			});
			Require(result->ApplyText(std::string(R"({\an7\pos(0,0)\bord0\shad0\1c&H)") + color + "&\\p1}m 0 0 l 160 0 160 90 0 90"),
					"Could not prepare independent preview subtitle content");
			return result;
		};
		auto primary_document = make_document("0000FF");
		auto secondary_document = make_document("00FF00");
		auto const primary_revision = primary_document->Revision();
		auto const primary_text = primary_document->ActiveLine()->Text.get();
		std::weak_ptr<SubtitleDocument> secondary_lifetime = secondary_document;
		auto *mount = new GuiCustomControl(theme::ThemeName::CustomControl);
		mount->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
		window->AddChild(mount);
		auto remove_mount = agi::make_scope_exit([&] {
			auto *bounds = mount->GetBoundsComposition();
			bounds->GetParent()->RemoveChild(bounds);
			delete mount;
		});
		std::vector<std::string> preview_errors;
		auto preview = std::make_unique<SecondarySubtitleView>(*window, *mount, factory, [&](std::exception_ptr const& error) { preview_errors.push_back(Describe(error)); });
		preview->Publish(secondary_document);
		preview->SetVisible(true);
		secondary_document.reset();
		Require(!secondary_lifetime.expired() && preview->Document() != primary_document.get(), "Secondary preview did not retain its independent read-only source");
		int primary_choice_requests = 0;
		VideoSession primary({.on_frame_ready = [this](VideoRenderPacket const& packet, double) { surface->Present(packet, {}); },
							  .on_error = [&](std::string const& error) { preview_errors.push_back(error); },
							  .on_choice = [&](agi::SingleChoiceInteractionRequest const& request, std::function<void(std::optional<int>)> const& reply) {
			Require(request.request_id == track_request.request_id && request.choices == track_request.choices,
				"The primary decoder changed its track request identity");
			++primary_choice_requests;
			reply(1); }},
							 factory);
		primary.SetSubtitles(primary_document->ReadOnlyFile());
		primary.Open("secondary-preview.scripted");
		auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
		auto until = [&](auto const& done) {
			while (!done()) {
				Require(std::chrono::steady_clock::now() < deadline, "Secondary preview scenario exceeded its total deadline");
				queue.Flush();
				preview->Sync(primary.Snapshot());
				window->ForceCalculateSizeImmediately();
				window->GetGraphicsHost()->RequestRender();
				Tick();
				Require(preview_errors.empty(), preview_errors.empty() ? "" : preview_errors.front());
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
		};
		until([&] { return primary.Snapshot().loaded && primary.Snapshot().displayed_frame == 0 && preview->IsCurrentFrameDrawn(); });
		auto const main_pixels = surface->CaptureFrameRgba();
		auto const secondary_pixels = preview->CaptureFrameRgba();
		Pixel(main_pixels.rgba, main_pixels.width, main_pixels.height, 80, 45, {255, 0, 0}, "Independent main subtitles");
		Pixel(secondary_pixels.rgba, secondary_pixels.width, secondary_pixels.height, 80, 45, {0, 255, 0}, "Independent secondary subtitles");
		Require(preview->Snapshot().video.displayed_frame == primary.Snapshot().displayed_frame &&
					preview->DebugSurfaceSnapshot().drawn_frame_number == primary.Snapshot().displayed_frame &&
					primary_document->Revision() == primary_revision && primary_document->ActiveLine()->Text.get() == primary_text,
				"Secondary subtitles changed the main source or acknowledged a different frame");
		Pass("SecondarySubtitlePreviewDrawsIndependentSubtitlesAtMainFrame");
		primary.Seek(5);
		until([&] { return primary.Snapshot().displayed_frame == 5 && preview->IsCurrentFrameDrawn() && preview->Snapshot().video.displayed_frame == 5; });
		{
			std::ofstream timecodes("secondary-preview-timecodes.txt");
			timecodes << "# timecode format v2\n0\n1000\n2000\n3000\n4000\n5000\n6000\n7000\n";
			Require(static_cast<bool>(timecodes), "Could not write secondary preview timecodes");
		}
		primary.LoadTimecodes("secondary-preview-timecodes.txt");
		preview->Sync(primary.Snapshot());
		until([&] { return !primary.Snapshot().frame_pending && preview->IsCurrentFrameDrawn() && preview->Snapshot().video.timecodes_file == primary.Snapshot().timecodes_file; });
		auto const retimed_pixels = preview->CaptureFrameRgba();
		Pixel(retimed_pixels.rgba, retimed_pixels.width, retimed_pixels.height, 80, 45, {0, 0, 5}, "Secondary external timecodes");
		primary.Open("secondary-preview-replacement.scripted");
		preview->Sync(primary.Snapshot());
		Require(!preview->IsCurrentFrameDrawn() && preview->DebugSurfaceSnapshot().frame_number == -1,
				"Pending main replacement retained a historical secondary image");
		primary.CancelOpen();
		preview->Sync(primary.Snapshot());
		until([&] { return preview->IsCurrentFrameDrawn() && preview->Snapshot().video.path == primary.Snapshot().path; });
		primary.Open("secondary-preview-replacement.scripted");
		preview->Sync(primary.Snapshot());
		until([&] { return primary.Snapshot().path == "secondary-preview-replacement.scripted" && preview->Snapshot().video.path == primary.Snapshot().path && preview->IsCurrentFrameDrawn(); });
		preview->SetVisible(false);
		Require(!preview->IsCurrentFrameDrawn() && !mount->GetVisible(), "Hidden secondary preview still reported a drawn frame");
		preview->SetVisible(true);
		until([&] { return preview->IsCurrentFrameDrawn(); });
		auto replacement_document = make_document("FF0000");
		auto const old_source_revision = preview->Snapshot().source_revision;
		preview->Publish(replacement_document);
		Require(!preview->IsCurrentFrameDrawn() && secondary_lifetime.expired(), "Secondary document replacement retained a stale source or draw acknowledgement");
		until([&] { return preview->IsCurrentFrameDrawn(); });
		auto const replacement_pixels = preview->CaptureFrameRgba();
		Pixel(replacement_pixels.rgba, replacement_pixels.width, replacement_pixels.height, 80, 45, {0, 0, 255}, "Replacement secondary subtitles");
		Require(preview->Snapshot().source_revision > old_source_revision &&
					preview->Snapshot().source_revision == preview->Snapshot().drawn_source_revision &&
					preview->Snapshot().video_source_generation == preview->Snapshot().drawn_video_source_generation &&
					primary_document->Revision() == primary_revision && primary_document->ActiveLine()->Text.get() == primary_text,
				"Secondary source replacement acknowledged mismatched identities or changed the main document");
		secondary_lifetime = replacement_document;
		replacement_document.reset();
		primary.Open("secondary-multitrack.scripted");
		preview->Sync(primary.Snapshot());
		until([&] { return primary.Snapshot().path == "secondary-multitrack.scripted" && preview->IsCurrentFrameDrawn() && preview->Snapshot().video.path == primary.Snapshot().path; });
		Require(primary_choice_requests == 1 && *accepted_track_answers == 2 && primary.Snapshot().source_choices.size() == 1 &&
					primary.Snapshot().source_choices.front().selection == 1 && preview->Snapshot().video.source_choices.size() == 1 &&
					preview->Snapshot().video.source_choices.front().selection == 1,
				"Secondary opening did not replay exactly the accepted track selection without another primary choice");
		Pass("SecondarySubtitlePreviewReplaysAcceptedTrackWithoutNewChoice");
		auto const accepted_generation = primary.Snapshot().source_generation;
		auto const accepted_frame = primary.Snapshot().displayed_frame;
		preview.reset();
		std::vector<std::string> terminal_errors;
		auto failed_opens = std::make_shared<std::atomic<int>>(0);
		preview = std::make_unique<SecondarySubtitleView>(*window, *mount, [failed_opens](auto const&, auto *, auto const&) -> std::unique_ptr<VideoProvider> {
				++*failed_opens;
				throw VideoOpenError("secondary-source-open-failure"); }, [&](std::exception_ptr const& error) { terminal_errors.push_back(Describe(error)); });
		preview->Publish(make_document("00FF00"));
		preview->Sync(primary.Snapshot());
		until([&] { return !preview->Snapshot().video.opening && terminal_errors.size() == 1; });
		for (int input = 0; input < 8; ++input) {
			preview->Sync(primary.Snapshot());
			queue.Flush();
		}
		Require(*failed_opens == 1 && terminal_errors == std::vector<std::string>{"secondary-source-open-failure"} &&
					!preview->IsCurrentFrameDrawn() && !preview->Snapshot().video.frame_pending && preview->DebugSurfaceSnapshot().frame_number == -1,
				"A failed secondary open retried, suppressed its error, or retained a false ready frame");
		preview.reset();
		terminal_errors.clear();
		auto mismatched_choices = std::make_shared<std::atomic<int>>(0);
		preview = std::make_unique<SecondarySubtitleView>(*window, *mount, [track_request, mismatched_choices](auto const&, auto *, auto const& choices) -> std::unique_ptr<VideoProvider> {
				auto changed_request = track_request;
				std::swap(changed_request.choices[0], changed_request.choices[1]);
				auto const answer = choices->RequestSingleChoice(changed_request);
				Require(!answer, "Secondary decoder chose a default or mismatched track identity");
				++*mismatched_choices;
				throw agi::UserCancelException("secondary-track-identity-mismatch"); }, [&](std::exception_ptr const& error) { terminal_errors.push_back(Describe(error)); });
		preview->Publish(make_document("00FF00"));
		preview->Sync(primary.Snapshot());
		until([&] { return !preview->Snapshot().video.opening && terminal_errors.size() == 1; });
		for (int input = 0; input < 8; ++input) {
			preview->Sync(primary.Snapshot());
			queue.Flush();
		}
		Require(*mismatched_choices == 1 && terminal_errors.size() == 1 && !preview->IsCurrentFrameDrawn() &&
					primary_choice_requests == 1 && primary.Snapshot().source_generation == accepted_generation &&
					primary.Snapshot().path == "secondary-multitrack.scripted" && primary.Snapshot().displayed_frame == accepted_frame &&
					primary_document->Revision() == primary_revision && primary_document->ActiveLine()->Text.get() == primary_text,
				"A rejected secondary track identity retried, reported twice, requested new UI or changed the accepted primary source");
		Pass("SecondarySubtitlePreviewReportsTerminalOpenFailureOnce");
		preview.reset();
		preview = std::make_unique<SecondarySubtitleView>(*window, *mount, factory, [&](std::exception_ptr const& error) { preview_errors.push_back(Describe(error)); });
		primary.Seek(0);
		preview->FollowCurrentScript(*primary_document);
		preview->SetVisible(true);
		until([&] { return primary.Snapshot().displayed_frame == 0 && preview->IsCurrentFrameDrawn(); });
		Require(preview->IsFollowingCurrentScript() && preview->Document() == primary_document.get(),
				"Current-script preview did not bind the borrowed main document");
		auto const followed_source_revision = preview->Snapshot().source_revision;
		auto const followed_pixels = preview->CaptureFrameRgba();
		Pixel(followed_pixels.rgba, followed_pixels.width, followed_pixels.height, 80, 45, {255, 0, 0}, "Followed main subtitles");
		Require(primary_document->ApplyText(R"({\an7\pos(0,0)\bord0\shad0\1c&HFF0000&\p1}m 0 0 l 160 0 160 90 0 90)"),
				"Could not edit the followed main subtitle document");
		until([&] { return preview->IsCurrentFrameDrawn() && preview->Snapshot().source_revision > followed_source_revision; });
		auto const edited_source_revision = preview->Snapshot().source_revision;
		auto const edited_pixels = preview->CaptureFrameRgba();
		Pixel(edited_pixels.rgba, edited_pixels.width, edited_pixels.height, 80, 45, {0, 0, 255}, "Followed subtitle edit");
		Require(preview->Snapshot().drawn_source_revision == edited_source_revision,
				"Followed subtitle edit acknowledged a historical source revision");
		Pass("SecondarySubtitlePreviewFollowsCurrentScriptEditsWithDrawnRevision");
		Require(primary_document->Undo(), "Could not undo the followed subtitle edit");
		until([&] { return preview->IsCurrentFrameDrawn() && preview->Snapshot().source_revision > edited_source_revision; });
		auto const undone_source_revision = preview->Snapshot().source_revision;
		auto const undone_pixels = preview->CaptureFrameRgba();
		Pixel(undone_pixels.rgba, undone_pixels.width, undone_pixels.height, 80, 45, {255, 0, 0}, "Followed subtitle undo");
		Require(preview->Snapshot().drawn_source_revision == undone_source_revision && primary_document->ActiveLine()->Text.get() == primary_text,
				"Followed subtitle undo lost source identity or main history");
		Pass("SecondarySubtitlePreviewFollowsCurrentScriptUndo");
		primary_document->New();
		until([&] { return preview->IsCurrentFrameDrawn() && preview->Snapshot().source_revision > undone_source_revision; });
		auto const new_source_revision = preview->Snapshot().source_revision;
		auto const new_pixels = preview->CaptureFrameRgba();
		Pixel(new_pixels.rgba, new_pixels.width, new_pixels.height, 80, 45, {0, 0, 0}, "Followed new subtitle document");
		Require(preview->IsFollowingCurrentScript() && preview->Document() == primary_document.get() &&
					preview->Snapshot().drawn_source_revision == new_source_revision,
				"Creating a main document lost the follow binding or retained a historical draw");
		Pass("SecondarySubtitlePreviewFollowsNewCurrentScript");
		auto external_document = make_document("00FF00");
		secondary_lifetime = external_document;
		preview->Publish(external_document);
		external_document.reset();
		until([&] { return preview->IsCurrentFrameDrawn(); });
		auto const external_source_revision = preview->Snapshot().source_revision;
		Require(!preview->IsFollowingCurrentScript() && preview->Document() != primary_document.get(),
				"Publishing external subtitles did not cancel current-script follow");
		Require(primary_document->ApplyText("Main document edit after external source publication"),
				"Could not edit the main document after ending follow");
		queue.Flush();
		preview->Sync(primary.Snapshot());
		until([&] { return preview->IsCurrentFrameDrawn(); });
		auto const external_pixels = preview->CaptureFrameRgba();
		Pixel(external_pixels.rgba, external_pixels.width, external_pixels.height, 80, 45, {0, 255, 0}, "External subtitles after main edit");
		Require(preview->Snapshot().source_revision == external_source_revision &&
					preview->Snapshot().drawn_source_revision == external_source_revision && !preview->IsFollowingCurrentScript(),
				"A retired current-script listener replaced or invalidated the external subtitle source");
		Pass("SecondarySubtitlePreviewExternalSourceDisconnectsCurrentScriptFollow");
		if (secondary_subtitle_decoder::IsAvailable(kSecondarySubtitleCodecHdmvPgs)) {
			auto write_capture = [](char const *path, auto const& image) {
				std::ofstream artifact(path, std::ios::binary);
				artifact << "P6\n"
						 << image.width << ' ' << image.height << "\n255\n";
				for (std::size_t offset = 0; offset < image.rgba.size(); offset += 4)
					artifact.write(reinterpret_cast<char const *>(image.rgba.data() + offset), 3);
				artifact.close();
				Require(static_cast<bool>(artifact), "Could not persist the actual secondary preview capture");
			};
			auto make_bitmap = [](unsigned char luma, char const *path) {
				auto stream = std::make_shared<SecondarySubtitlePacketStream>();
				stream->codec_id = kSecondarySubtitleCodecHdmvPgs;
				stream->fallback_canvas_width = 160;
				stream->fallback_canvas_height = 90;
				std::ofstream sup(path, std::ios::binary);
				auto segment = [&](unsigned char type, std::string const& payload) {
					std::string packet;
					packet.push_back(static_cast<char>(type));
					packet.push_back(static_cast<char>(payload.size() >> 8));
					packet.push_back(static_cast<char>(payload.size()));
					packet += payload;
					sup.write("PG\0\0\0\0\0\0\0\0", 10);
					sup.write(packet.data(), static_cast<std::streamsize>(packet.size()));
					stream->packets.push_back({.pts_ns = 0, .duration_ns = 10000000000LL, .payload = std::move(packet)});
				};
				segment(0x16, std::string("\0\xa0\0\x5a\x10\0\0\x80\0\0\x01\0\0\0\0\0\0\0\0", 19));
				segment(0x17, std::string("\x01\0\0\0\0\0\0\xa0\0\x5a", 10));
				std::string palette("\0\0\x01", 3);
				palette.push_back(static_cast<char>(luma));
				palette += std::string("\x80\x80\xff", 3);
				segment(0x14, palette);
				std::string object("\0\0\0\xc0\0\x02\x20\0\xa0\0\x5a", 11);
				for (int row = 0; row < 90; ++row)
					object += std::string("\0\xc0\xa0\x01\0\0", 6);
				segment(0x15, object);
				segment(0x80, {});
				sup.close();
				Require(static_cast<bool>(sup), "Could not write the reproducible secondary PGS fixture");
				return stream;
			};
			auto white_bitmap = make_bitmap(235, "secondary-preview-white.sup");
			auto const before_bitmap_revision = preview->Snapshot().source_revision;
			preview->PublishBitmap(white_bitmap, "secondary-preview-white.sup");
			Require(!preview->IsCurrentFrameDrawn() && !preview->Document() && secondary_lifetime.expired(),
					"Publishing bitmap subtitles retained the text source or its draw acknowledgement");
			until([&] { return preview->IsCurrentFrameDrawn(); });
			auto const white_pixels = preview->CaptureFrameRgba();
			write_capture("secondary-preview-white.ppm", white_pixels);
			Pixel(white_pixels.rgba, white_pixels.width, white_pixels.height, 80, 45, {255, 255, 255}, "Decoded white PGS subtitles");
			auto const white_revision = preview->Snapshot().source_revision;
			Require(white_revision > before_bitmap_revision && preview->Snapshot().drawn_source_revision == white_revision &&
						preview->SourcePath() == "secondary-preview-white.sup" && preview->Snapshot().video.displayed_frame == 0,
					"Bitmap decode, upload and draw did not acknowledge the published source and current frame");
			Pass("SecondarySubtitlePreviewDrawsDecodedPgsBitmap");
			preview->SetVisible(false);
			Require(!preview->IsCurrentFrameDrawn(), "Hiding the bitmap preview retained a draw acknowledgement");
			preview->SetVisible(true);
			until([&] { return preview->IsCurrentFrameDrawn(); });
			auto black_bitmap = make_bitmap(16, "secondary-preview-black.sup");
			preview->PublishBitmap(black_bitmap, "secondary-preview-black.sup");
			Require(!preview->IsCurrentFrameDrawn(), "Replacing bitmap subtitles at the same frame accepted a historical draw");
			until([&] { return preview->IsCurrentFrameDrawn() && preview->Snapshot().source_revision > white_revision; });
			auto const black_pixels = preview->CaptureFrameRgba();
			write_capture("secondary-preview-black.ppm", black_pixels);
			Pixel(black_pixels.rgba, black_pixels.width, black_pixels.height, 80, 45, {0, 0, 0}, "Replacement black PGS subtitles");
			auto const black_revision = preview->Snapshot().source_revision;
			Require(preview->Snapshot().drawn_source_revision == black_revision && preview->SourcePath() == "secondary-preview-black.sup",
					"Bitmap replacement acknowledged a historical source identity");
			Pass("SecondarySubtitlePreviewRejectsHistoricalPgsDrawAtSameFrame");
			preview->Publish(make_document("00FF00"));
			Require(!preview->IsCurrentFrameDrawn(), "Bitmap-to-text switching retained the bitmap draw acknowledgement");
			until([&] { return preview->IsCurrentFrameDrawn(); });
			auto const text_pixels = preview->CaptureFrameRgba();
			write_capture("secondary-preview-text.ppm", text_pixels);
			Pixel(text_pixels.rgba, text_pixels.width, text_pixels.height, 80, 45, {0, 255, 0}, "Text source after PGS subtitles");
			Require(preview->Document() && preview->Snapshot().source_revision > black_revision &&
						preview->Snapshot().drawn_source_revision == preview->Snapshot().source_revision,
					"Bitmap-to-text switching did not publish the text draw identity");
			Pass("SecondarySubtitlePreviewSwitchesFromPgsBitmapToText");
		}
		else
			report << "CONFIG PGS decoder unavailable; positive bitmap presentation scenarios not run\n";
		primary.Close();
		preview->Sync(primary.Snapshot());
		Require(!preview->IsCurrentFrameDrawn() && preview->DebugSurfaceSnapshot().frame_number == -1,
				"Closing the primary source retained a ready secondary frame");
		preview->Publish({});
		Require(!preview->Document() && secondary_lifetime.expired() && !mount->GetVisible(), "Clearing secondary subtitles retained the borrowed document or visible strip");
		preview.reset();
		primary.Shutdown();
		queue.Flush();
		Require(*living == 0 && preview_errors.empty(), "Secondary preview destruction retained a decoder or delivered a late failure");
		Pass("SecondarySubtitlePreviewRejectsStaleFramesAndRetiresOwnedSources");
	}

	public:
	void Run() {
		Require(static_cast<bool>(report), "Could not create composited video smoke report");
		WriteVideoFixture();
		provider = CreateYUV4MPEGVideoProvider("quadrants.y4m", "", nullptr);
		Require(provider->GetWidth() == 32 && provider->GetHeight() == 16 && provider->GetFrameCount() == 2,
				"The existing Y4M provider did not decode fixture metadata");
		window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		window->SetText(L"AegisubGac composited GL smoke");
		window->SetClientSize(Size(640, 480));
		window->SetSizeBox(true);
		clip = new GuiBoundsComposition;
		clip->SetAlignmentToParent(Margin(24, 40, 24, 40));
		window->GetContainerComposition()->AddChild(clip);
		pane = new GuiBoundsComposition;
		pane->SetAlignmentToParent(Margin(0, 0, 0, 0));
		clip->AddChild(pane);
		provider->GetFrame(0, frame);
		for (auto invalid : {"", "libplacebo-vulkan", "unknown"}) {
			{
				CompositedVideoSurface rejected(*window, *pane, ErrorHandler(), invalid);
				rejected.Clear();
				Require(!rejected.DebugSnapshot().failed && rejected.DebugSnapshot().renderer_backend.empty(),
						"An unused invalid backend prevented creating or clearing the video host");
				RequireThrows<std::invalid_argument>([&] { rejected.Present({}, 0); }, "Invalid input initialized a renderer");
				Require(!rejected.DebugSnapshot().failed && rejected.DebugSnapshot().renderer_backend.empty(),
						"Invalid input consumed the deferred backend initialization");
				RequireThrows<std::invalid_argument>([&] { rejected.Present(MakeSourceFrameView(frame), 0); },
													 "Unknown video renderer silently fell back");
				Require(rejected.DebugSnapshot().failed && rejected.DebugSnapshot().renderer_backend.empty() &&
							rejected.DebugSnapshot().frame_number == -1,
						"Rejected backend did not leave a failed, uninitialized surface");
				RequireThrows<std::runtime_error>([&] { rejected.Clear(); }, "Clear concealed a terminal backend failure");
			}
			Require(!pane->GetOwnedElement(), "Rejected renderer retained a compositor element");
		}
		if (std::getenv("AEGISUB_GACUI_VIDEO_EXPECT_BACKEND_FAILURE")) {
			Require(backend == "libplacebo", "Unavailable-backend smoke must request libplacebo");
			std::string rejected;
			{
				CompositedVideoSurface unavailable(*window, *pane, ErrorHandler(), backend);
				unavailable.Clear();
				Require(!unavailable.DebugSnapshot().failed && unavailable.DebugSnapshot().renderer_backend.empty(),
						"Unavailable backend prevented opening an empty video host");
				try {
					unavailable.Present(MakeSourceFrameView(frame), 0);
				}
				catch (...) {
					rejected = Describe(std::current_exception());
				}
				Require(rejected.find("libplacebo") != std::string::npos, "Unavailable renderer did not report a libplacebo failure");
				Require(unavailable.DebugSnapshot().failed && unavailable.DebugSnapshot().renderer_backend.empty() &&
							unavailable.DebugSnapshot().frame_number == -1,
						"Unavailable backend published a successful renderer or frame");
				RequireThrows<std::runtime_error>([&] { unavailable.Present(MakeSourceFrameView(frame), 0); },
												  "Unavailable backend did not remain terminal");
			}
			Require(!pane->GetOwnedElement(), "Unavailable renderer retained a compositor element");
			std::ofstream backend_report("video-backend.txt");
			backend_report << "requested=" << backend << "\nrejected=" << rejected << '\n';
			backend_report.close();
			Require(static_cast<bool>(backend_report), "Could not record the rejected video backend");
			Pass("CompositedSurfaceRejectsUnavailableBackend");
			report << "STATUS passed\n"
				   << std::flush;
			return;
		}
		Pass("CompositedSurfaceRejectsUnknownBackend");
		{
			auto captured_backend = backend;
			surface = std::make_unique<CompositedVideoSurface>(*window, *pane, ErrorHandler(), captured_backend);
			captured_backend.assign("unknown");
		}
		surface->Clear();
		Require(!surface->DebugSnapshot().failed && surface->DebugSnapshot().renderer_backend.empty(),
				"The empty video host eagerly initialized its renderer");
		pump = std::make_unique<ResizeRepaint>(*window, ErrorHandler());
		auto *frame_probe = new GuiBoundsComposition;
		frame_probe->SetExpectedBounds(Rect(Point(0, 0), Size(1, 1)));
		auto *observer = elements::GuiDirect2DElement::Create();
		observer->Rendering.AttachLambda([this](GuiGraphicsComposition *, elements::GuiDirect2DElementEventArgs& args) {
			++parent_renders;
			parent_size = args.rt->GetPixelSize();
			if (!surface || !checking_resize)
				return;
			try {
				auto interop = surface->DebugInteropRenderCount();
				Require(interop > 0, "Parent drew without an initialized composited GL pane");
				auto bounds = pane->GetGlobalBounds();
				auto first = window->GetNativeWindow()->Convert(bounds.LeftTop());
				auto last = window->GetNativeWindow()->Convert(bounds.RightBottom());
				auto state = surface->DebugSnapshot();
				Require(state.visible && state.width == last.x.value - first.x.value &&
							state.height == last.y.value - first.y.value,
						"Parent observed stale composited video dimensions inside its own draw transaction: actual " +
							std::to_string(state.width) + "x" + std::to_string(state.height) + " expected " +
							std::to_string(last.x.value - first.x.value) + "x" + std::to_string(last.y.value - first.y.value));
			}
			catch (...) {
				failure = Describe(std::current_exception());
			}
		});
		frame_probe->SetOwnedElement(vl::Ptr(observer));
		window->GetContainerComposition()->AddChild(frame_probe);
		GetApplication()->DelayExecuteInMainThread([this] {
			try {
				Require(failure.empty(), failure);
				if (std::getenv("AEGISUB_GACUI_VIDEO_RETIRE_LOST_CONTEXT"))
					RetireLostContext();
				DecodedAndOverlay();
				NpotSourceAndDirtyOverlayEdges();
				Resize();
				NativeModalResize();
				ClipAndVisibility();
				FractionalDpi();
				RejectInvalidFrames();
				ContextAndLifetime();
				SecondarySubtitlePreviewOwnsIndependentDrawnFrames();
				completed = true;
			}
			catch (...) {
				failure = Describe(std::current_exception());
			}
			window->Close();
		},
												   100);
		GetApplication()->Run(window.get());
		Require(failure.empty(), failure);
		Require(completed, "Composited smoke window closed before all checks completed");
		pump.reset();
		surface.reset();
		report << "STATUS passed\n"
			   << std::flush;
	}
};
}

void GuiMain() {
	auto log = std::make_unique<agi::log::LogSink>();
	agi::log::log = log.get();
	auto clear_log = agi::make_scope_exit([] { agi::log::log = nullptr; });
	try {
		CompositedSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("video-result.txt", std::ios::app) << "STATUS failed\n"
														 << Describe(std::current_exception()) << '\n';
	}
}
