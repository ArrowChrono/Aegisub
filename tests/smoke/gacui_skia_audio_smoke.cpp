#include "gacui_owned_io.h"
#include "skia/audio/skia_audio_content_worker.h"
#include "ui/gacui/composited_audio_surface.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <GL/gl.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <fstream>
#include <memory>
#include <mutex>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using aegisub::gacui::CompositedAudioSurface;
using namespace aegisub::skia::audio;
using Microsoft::WRL::ComPtr;
using Pixels = std::vector<unsigned char>;
using Rgb = std::array<int, 3>;
constexpr Rgb Background{16, 32, 48};
constexpr Rgb Peak{224, 32, 80};
constexpr Rgb Zero{32, 128, 224};
constexpr int SampleRate = 8192;

void Require(bool condition, std::string_view reason) {
	if (!condition)
		throw std::runtime_error(std::string(reason));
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
		return "Unexpected Skia audio smoke exception";
	}
}
void Hr(HRESULT result, std::string_view operation) {
	Require(SUCCEEDED(result), std::string(operation) + ": HRESULT " + std::to_string(result));
}
HWND Handle(GuiWindow& window) {
	return windows::GetWindowsForm(window.GetNativeWindow())->GetWindowHandle();
}
void Pixel(Pixels const& pixels, int width, int height, int x, int y, Rgb color, std::string_view reason) {
	Require(width > 0 && height > 0 && pixels.size() == static_cast<std::size_t>(width) * height * 4 && x >= 0 && y >= 0 && x < width && y < height, "Invalid audio pixel assertion bounds");
	auto offset = (static_cast<std::size_t>(y) * width + x) * 4;
	for (std::size_t channel = 0; channel < 3; ++channel)
		Require(std::abs(static_cast<int>(pixels[offset + channel]) - color[channel]) <= 2,
				std::string(reason) + ": channel " + std::to_string(channel) + " expected " + std::to_string(color[channel]) + " got " + std::to_string(pixels[offset + channel]));
	Require(pixels[offset + 3] == 255, "Audio FBO or parent pixel was not opaque");
}
void WritePpm(char const *name, Pixels const& pixels, int width, int height) {
	std::ofstream file(name, std::ios::binary);
	file << "P6\n"
		 << width << ' ' << height << "\n255\n";
	for (std::size_t i = 0; i < pixels.size(); i += 4)
		file.write(reinterpret_cast<char const *>(pixels.data() + i), 3);
	Require(static_cast<bool>(file), "Cannot write Skia audio diagnostic pixels");
}
void WritePcm(char const *name, bool spectrum) {
	std::ofstream file(name, std::ios::binary);
	auto put = [&](std::uint32_t value, int bytes) {
		for (int i = 0; i < bytes; ++i)
			file.put(static_cast<char>(value >> (i * 8)));
	};
	constexpr int count = SampleRate;
	file.write("RIFF", 4);
	put(36 + count * 2, 4);
	file.write("WAVEfmt ", 8);
	put(16, 4);
	put(1, 2);
	put(1, 2);
	put(SampleRate, 4);
	put(SampleRate * 2, 4);
	put(2, 2);
	put(16, 2);
	file.write("data", 4);
	put(count * 2, 4);
	for (int i = 0; i < count; ++i) {
		// Waveform columns have independently known positive/negative endpoints.
		int value = (i % 2 ? 24576 : 8192) * (i < 1024 ? 1 : -1);
		if (spectrum) {
			int frequency = i < count / 2 ? 512 : 2048;
			value = static_cast<int>(std::lround(24576.0 * std::sin(2.0 * std::numbers::pi * frequency * i / SampleRate)));
		}
		put(static_cast<std::uint16_t>(static_cast<std::int16_t>(value)), 2);
	}
	file.close();
	Require(static_cast<bool>(file), "Cannot create deterministic PCM WAV fixture");
}
struct BuiltContent {
	ContentFrame frame;
	ContentWorkerMetrics worker;
	std::vector<std::shared_ptr<ContentTile const>> analysis;
};
BuiltContent BuildContent(ContentKind kind, int width, int height) {
	auto provider = agi::CreatePCMAudioProvider(kind == ContentKind::Waveform ? "skia-waveform.wav" : "skia-spectrum.wav", nullptr);
	Require(provider && provider->GetSampleRate() == SampleRate && provider->GetChannels() == 1 && provider->GetBytesPerSample() == 2 && !provider->AreSamplesFloat() && provider->GetNumSamples() == SampleRate, "Existing PCM provider did not decode fixture format");
	if (kind == ContentKind::Waveform) {
		std::array<std::int16_t, 2> samples{};
		provider->GetInt16MonoAudioChecked(samples.data(), 0, 2);
		Require(samples == std::array<std::int16_t, 2>{8192, 24576}, "PCM reader changed independent waveform samples");
		provider->GetInt16MonoAudioChecked(samples.data(), 1024, 2);
		Require(samples == std::array<std::int16_t, 2>{-8192, -24576}, "PCM reader lost negative waveform samples");
	}
	std::mutex mutex;
	std::condition_variable ready;
	std::string failure;
	bool callback_on_ui = false;
	int notifications = 0;
	auto ui_thread = std::this_thread::get_id();
	ContentWorker worker([&](ContentGeneration) {
		{ std::scoped_lock lock(mutex); ++notifications; callback_on_ui |= std::this_thread::get_id() == ui_thread; }
		ready.notify_all(); }, [&](ContentWorkerFailure error) {
		{ std::scoped_lock lock(mutex); failure = std::move(error.message); }
		ready.notify_all(); });
	worker.SetProvider(provider.get());
	ContentAnalysisConfig config;
	config.kind = kind;
	config.source_mode = ContentSourceMode::FloatInterleaved;
	config.milliseconds_per_pixel = kind == ContentKind::Waveform ? 1000.0 * 16 / SampleRate : 8.0;
	if (kind == ContentKind::Spectrum) {
		config.spectrum_derivation_size = 7;
		config.spectrum_derivation_distance = 4;
	}
	Require(config.IsValid(), "PCM fixture requested an invalid shared analysis configuration");
	auto generation = worker.SetAnalysis(config);
	ContentViewportRequest request{.generation = generation, .kind = kind, .first_column = 0, .column_count = static_cast<std::uint32_t>(width), .tile_column_count = 64, .spectrum_bin_count = kind == ContentKind::Spectrum ? 128u : 0u, .prefetch_tile_count = 0};
	std::shared_ptr<SpectrumBandPlan const> plan;
	if (kind == ContentKind::Spectrum) {
		plan = std::make_shared<SpectrumBandPlan>(BuildSpectrumBandPlan({.bin_count = 128, .output_height = height, .sample_rate = SampleRate, .mode = SpectrumScaleMode::LegacyLinear}));
		Require(plan->IsValid(), "Existing spectrum band planner rejected fixed viewport");
	}
	auto keys = PlanVisibleContentTiles(request);
	Require(!keys.empty(), "Existing worker planner omitted visible tiles");
	worker.Request(request, plan);
	Require(worker.Metrics().requests == 1, "ContentWorker did not accept the visible PCM request");
	{
		std::unique_lock lock(mutex);
		bool completed = ready.wait_for(lock, std::chrono::seconds(10), [&] {
			return !failure.empty() || (notifications > 0 && std::ranges::all_of(keys, [&](auto const& key) { return !!worker.FindPayload(MakeContentUploadPayloadKey(key, plan.get())); }));
		});
		if (!completed) {
			auto metrics = worker.Metrics();
			std::ofstream diagnostic("skia-audio-worker-timeout.txt");
			diagnostic << "kind=" << static_cast<int>(kind) << " decoded=" << provider->GetDecodedSamples() << " total=" << provider->GetNumSamples()
					   << " generation=" << generation.provider << ',' << generation.analysis << " columns=" << request.column_count
					   << " tiles=" << keys.size() << " requests=" << metrics.requests << " notifications=" << notifications
					   << " builds_started=" << metrics.builds_started << " builds_ready=" << metrics.builds_ready << " builds_invalid=" << metrics.builds_invalid
					   << " decode_deferred=" << metrics.decode_deferred_tiles << " payloads_ready=" << metrics.payload_builds_ready
					   << " pending=" << metrics.request_pending << " active=" << metrics.build_active << '\n';
		}
		Require(completed, "ContentWorker payload publication exceeded finite deadline");
		Require(failure.empty(), failure);
		Require(!callback_on_ui && notifications > 0, "PCM analysis did not complete on the worker thread");
	}
	BuiltContent built;
	built.frame.generation = generation;
	built.frame.static_revision = 1;
	built.frame.kind = kind;
	built.frame.width = static_cast<float>(width);
	built.frame.height = static_cast<float>(height);
	built.frame.background_color = 0xFF102030;
	built.frame.waveform_peak_color = 0xFFE02050;
	built.frame.waveform_zero_color = 0xFF2080E0;
	built.frame.draw_waveform_average = false;
	built.frame.spectrum_band_plan = plan;
	if (kind == ContentKind::Spectrum) {
		auto palette = std::make_shared<SpectrumPalette>();
		palette->revision = 1;
		for (std::size_t i = 0; i < palette->colors.size(); ++i) {
			auto value = static_cast<std::uint32_t>(i * 255 / kSpectrumPaletteFactor);
			palette->colors[i] = 0xFF001F00u | (value << 16) | (255 - value);
		}
		built.frame.spectrum_palette = std::move(palette);
	}
	for (auto const& key : keys) {
		auto payload = worker.FindPayload(MakeContentUploadPayloadKey(key, plan.get()));
		auto tile = worker.Find(key);
		Require(payload && payload->IsValid() && tile && tile->IsValid() && payload->key.tile == key, "Worker failed to retain the exact current analysis/payload pair");
		built.analysis.push_back(std::move(tile));
		built.frame.tiles.push_back(std::move(payload));
	}
	worker.SetProvider(nullptr); // Join before the real provider and callbacks disappear.
	built.worker = worker.Metrics();
	Require(built.worker.builds_ready >= keys.size() && built.worker.payload_builds_ready >= keys.size() && built.worker.builds_invalid == 0 && built.worker.payload_builds_invalid == 0, "ContentWorker did not build all visible PCM payloads successfully");
	return built;
}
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
			cls.lpszClassName = L"AegisubGacSkiaAudioSmokeForeignContext";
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
				"An audio surface operation replaced the caller's current WGL context or DC");
	}
};

class SkiaAudioSmoke {
	std::ofstream report{"skia-audio-result.txt"};
	std::unique_ptr<GuiWindow> window;
	GuiBoundsComposition *pane = nullptr;
	std::unique_ptr<CompositedAudioSurface> surface;
	ContentFrame waveform;
	ContentFrame spectrum;
	std::string failure;
	bool completed = false;
	int width = 128;
	int height = 96;
	auto ErrorHandler() {
		return [this](std::exception_ptr const& error) { failure = Describe(error); };
	}
	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	void Tick() {
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		Require(failure.empty(), failure);
	}
	void NoVisibleChild() {
		bool found = false;
		EnumChildWindows(Handle(*window), [](HWND child, LPARAM data) -> BOOL { if(IsWindowVisible(child))*reinterpret_cast<bool*>(data)=true;return TRUE; }, reinterpret_cast<LPARAM>(&found));
		Require(!found, "Skia audio surface created a separately visible child HWND");
	}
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
		context2d->PushAxisAlignedClip(D2D1::RectF(static_cast<float>(clip_bounds.x1), static_cast<float>(clip_bounds.y1),
												   static_cast<float>(clip_bounds.x2), static_cast<float>(clip_bounds.y2)),
									   D2D1_ANTIALIAS_MODE_ALIASED);
		auto element = pane->GetOwnedElement().Cast<elements::GuiDirect2DElement>();
		Require(element != nullptr, "Composited pane did not own the expected D2D element");
		elements::GuiDirect2DElementEventArgs args(element.Obj(), context2d.Get(), provider2d->GetDirectWriteFactory(),
												   provider2d->GetDirect2DFactory(), bounds);
		element->Rendering.Execute(args);
		context2d->PopAxisAlignedClip();
		Hr(context2d->EndDraw(), "Finish independent D2D composition");
		Require(failure.empty(), failure);
		Require(surface->DebugSnapshot().surface.drawn_revision == surface->DebugSnapshot().surface.content_revision, "Composition did not acknowledge the retained audio content");
		D2D1_MATRIX_3X2_F transform{};
		context2d->GetTransform(&transform);
		Require(transform._11 == 1 && transform._22 == 1 && transform._12 == 0 && transform._21 == 0 &&
					transform._31 == 0 && transform._32 == 0,
				"Audio composition leaked its orientation transform to the parent");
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

	Pixels Compose() {
		auto bounds = Rect(16, 16, 16 + width, 16 + height);
		auto pixels = ComposeIntoIndependentTarget(bounds, bounds);
		auto state = surface->DebugSnapshot();
		Require(state.surface.width == width && state.surface.height == height && state.surface.visible && !state.surface.failed, "Composited audio target did not match its visible viewport");
		auto renders = surface->DebugInteropRenderCount();
		auto submits = state.presenter.submits;
		auto retained = surface->CaptureRgba();
		Require(surface->DebugInteropRenderCount() == renders && surface->DebugSnapshot().presenter.submits == submits, "Diagnostic readback rendered or submitted an additional audio frame");
		Require(retained.size() == static_cast<std::size_t>(width) * height * 4, "No completed shared audio framebuffer");
		for (int y = 0; y < 144; ++y) {
			for (int x = 0; x < 192; ++x) {
				if (x < 16 || y < 16 || x >= 16 + width || y >= 16 + height) {
					Pixel(pixels, 192, 144, x, y, {17, 31, 47}, "Unrelated parent D2D pixels");
					continue;
				}
				auto offset = (static_cast<std::size_t>(y - 16) * width + x - 16) * 4;
				Pixel(pixels, 192, 144, x, y, {retained[offset], retained[offset + 1], retained[offset + 2]}, "Parent D2D differs from top-left shared-FBO audio pixels");
				Require(retained[offset + 3] == 255, "Shared audio framebuffer contains transparent pixels");
			}
		}
		NoVisibleChild();
		return pixels;
	}
	Pixels Draw(ContentFrame const& frame) {
		auto before = surface->DebugSnapshot();
		auto renders = surface->DebugInteropRenderCount();
		surface->Present(frame);
		auto pending = surface->DebugSnapshot();
		Require(pending.has_content && pending.surface.content_revision > before.surface.content_revision && pending.surface.drawn_revision != pending.surface.content_revision, "Present failed to invalidate previous audio draw acknowledgement");
		Require(surface->DebugInteropRenderCount() == renders && pending.presenter.submits == before.presenter.submits, "Present rendered eagerly instead of leaving composition to the parent");
		auto pixels = Compose();
		auto after = surface->DebugSnapshot();
		Require(surface->DebugInteropRenderCount() > renders && after.surface.present_count > before.surface.present_count && after.presenter.submits > 0 && after.presenter.surface_acquisitions > 0, "Existing Skia Presenter did not submit content through shared FBO and D2D");
		return pixels;
	}
	void WaveformPixels(Pixels const& pixels) {
		Pixel(pixels, width, height, 32, height / 4, Peak, "Positive PCM must draw above the midpoint in the left half");
		Pixel(pixels, width, height, 32, height * 3 / 4, Background, "Positive PCM must not mirror below the midpoint");
		Pixel(pixels, width, height, 96, height * 3 / 4, Peak, "Negative PCM must draw below the midpoint in the right half");
		Pixel(pixels, width, height, 96, height / 4, Background, "Negative PCM must not mirror above the midpoint");
		Pixel(pixels, width, height, 10, height / 2, Zero, "Waveform zero line RGB ordering");
	}
	void SpectrumPixels(Pixels const& pixels) {
		int low = height - 1 - 16 * height / 128;
		int high = height - 1 - 64 * height / 128;
		Pixel(pixels, width, height, 24, low, {255, 31, 0}, "512-Hz low band must be bright and near the bottom");
		Pixel(pixels, width, height, 24, high, {0, 31, 255}, "512-Hz PCM must not populate the high band");
		Pixel(pixels, width, height, 88, high, {255, 31, 0}, "2048-Hz high band must move upward in the right half");
		Pixel(pixels, width, height, 88, low, {0, 31, 255}, "2048-Hz PCM must not retain the old low band");
	}
	void RealWaveform() {
		auto built = BuildContent(ContentKind::Waveform, width, height);
		Require(built.analysis.size() >= 2, "Waveform fixture did not span distinct worker tiles");
		auto const& positive = built.analysis[0]->waveform[32];
		auto const& negative = built.analysis[1]->waveform[32];
		// The established waveform envelope includes zero for an absent polarity.
		Require(positive.peak_min == 0.f && positive.peak_max == 0.75f && positive.average_max == 0.5f && negative.peak_min == -0.75f && negative.peak_max == 0.f && negative.average_min == -0.5f, "Shared waveform analysis did not retain independently known PCM endpoints");
		waveform = std::move(built.frame);
		auto parent = Draw(waveform);
		WaveformPixels(surface->CaptureRgba());
		WritePpm("skia-audio-waveform-parent.ppm", parent, 192, 144);
		auto state = surface->DebugSnapshot();
		Require(state.presenter.content_uploads >= waveform.tiles.size() && state.presenter.content_tiles_drawn >= waveform.tiles.size(), "Original Presenter bypassed waveform worker payload uploads");
		auto count = surface->DebugInteropRenderCount();
		auto reused = Compose();
		Require(reused == parent && surface->DebugInteropRenderCount() == count, "Unchanged parent composition rebuilt or altered retained audio pixels");
		Pass("SkiaAudioRealPcmWorkerWaveformReachesParentD2D");
	}
	void RealSpectrum() {
		auto built = BuildContent(ContentKind::Spectrum, width, height);
		Require(built.analysis.size() >= 2, "Spectrum fixture did not span distinct worker tiles");
		auto const& left = built.analysis[0]->spectrum_power;
		auto const& right = built.analysis[1]->spectrum_power;
		Require(left[24 * 128 + 16] > 1.2f && left[24 * 128 + 64] < 0.01f && right[24 * 128 + 64] > 1.2f && right[24 * 128 + 16] < 0.01f, "Shared FFT analysis did not locate independent 512/2048-Hz PCM frequencies");
		spectrum = std::move(built.frame);
		auto parent = Draw(spectrum);
		SpectrumPixels(surface->CaptureRgba());
		WritePpm("skia-audio-spectrum-parent.ppm", parent, 192, 144);
		auto state = surface->DebugSnapshot();
		Require(state.presenter.palette_uploads > 0 && state.presenter.content_tiles_drawn >= spectrum.tiles.size(), "Original Presenter bypassed spectrum worker payload/palette upload");
		Pass("SkiaAudioRealPcmWorkerSpectrumReachesParentD2D");
	}
	void ClearAndEmpty() {
		auto empty = waveform;
		empty.tiles.clear();
		++empty.static_revision;
		Draw(empty);
		auto pixels = surface->CaptureRgba();
		for (int y = 0; y < height; ++y)
			for (int x = 0; x < width; ++x)
				Pixel(pixels, width, height, x, y, y == height / 2 ? Zero : Background, "Missing payload retained a previous waveform/spectrum");
		Require(surface->DebugSnapshot().has_content, "An empty-tile frame was silently discarded");
		auto submissions = surface->DebugSnapshot().presenter.submits;
		surface->Clear();
		Require(!surface->DebugSnapshot().has_content, "Clear retained the content frame");
		Compose();
		pixels = surface->CaptureRgba();
		for (int y = 0; y < height; ++y)
			for (int x = 0; x < width; ++x)
				Pixel(pixels, width, height, x, y, {0, 0, 0}, "Clear must produce opaque black without stale audio");
		Require(surface->DebugSnapshot().presenter.submits == submissions, "Clear unexpectedly submitted an old Skia audio frame");
		Pass("SkiaAudioClearsAndEmptyFramesRemoveRetainedContent");
	}
	void Resize() {
		Draw(spectrum);
		auto old = surface->DebugSnapshot();
		width = 160;
		height = 112;
		pane->SetExpectedBounds(Rect(16, 16, 16 + width, 16 + height));
		window->ForceCalculateSizeImmediately();
		auto rebuilt = BuildContent(ContentKind::Spectrum, width, height);
		Require(rebuilt.frame.spectrum_band_plan->revision != spectrum.spectrum_band_plan->revision && rebuilt.frame.spectrum_band_plan->output_height == height, "Resize fixture did not rebuild the actual spectrum band plan");
		spectrum = std::move(rebuilt.frame);
		auto parent = Draw(spectrum);
		auto current = surface->DebugSnapshot();
		Require(current.renderer_generation > old.renderer_generation && current.presenter.surface_acquisitions == 1 && current.presenter.submits == 1 && current.presenter.content_uploads == spectrum.tiles.size(), "Resize did not retire the old Presenter/FBO before reacquiring and uploading its new output");
		SpectrumPixels(surface->CaptureRgba());
		WritePpm("skia-audio-resized-parent.ppm", parent, 192, 144);
		waveform = BuildContent(ContentKind::Waveform, width, height).frame;
		Draw(waveform);
		WaveformPixels(surface->CaptureRgba());
		Pass("SkiaAudioResizeRebuildsTargetAndContentGeometry");
	}
	void Context() {
		ForeignContext foreign;
		surface->Present(spectrum);
		foreign.Check();
		Compose();
		foreign.Check();
		SpectrumPixels(surface->CaptureRgba());
		foreign.Check();
		surface->Clear();
		foreign.Check();
		Compose();
		foreign.Check();
		Pass("SkiaAudioRestoresForeignGlContext");
	}
	void Auxiliary(bool reject_after_close, ForeignContext& foreign) {
		auto owner = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		owner->SetClientSize(Size(360, 240));
		auto *area = new GuiBoundsComposition;
		area->SetExpectedBounds(Rect(0, 0, width, height));
		owner->GetContainerComposition()->AddChild(area);
		auto detached = std::make_unique<CompositedAudioSurface>(*owner, *area, ErrorHandler());
		detached->Present(waveform);
		owner->ShowDeactivated();
		owner->ForceCalculateSizeImmediately();
		Tick();
		Require(detached->DebugInteropRenderCount() > 0 && !detached->CaptureRgba().empty(), "Owner-first destruction never initialized the Skia/shared texture resources");
		foreign.Check();
		Require(DestroyWindow(Handle(*owner)) != 0, "Cannot destroy the auxiliary owned HWND");
		if (reject_after_close) {
			auto rejected = [&](auto&& operation) {
				bool failed = false;
				try {
					operation();
				}
				catch (std::runtime_error const& error) {
					failed = std::string(error.what()).find("native owner has been destroyed") != std::string::npos;
				}
				Require(failed, "Unavailable native audio surface did not report its actual owner error");
				foreign.Check();
			};
			rejected([&] { detached->Present(waveform); });
			rejected([&] { detached->Clear(); });
			rejected([&] { static_cast<void>(detached->CaptureRgba()); });
			auto state = detached->DebugSnapshot();
			Require(!state.surface.visible && state.surface.failed, "Unavailable audio surface retained a successful visible state");
		}
		detached.reset();
		foreign.Check();
	}
	void Lifetime() {
		ForeignContext foreign;
		Draw(waveform);
		foreign.Check();
		surface.reset();
		foreign.Check();
		Require(!pane->GetOwnedElement(), "Surface-first destruction retained its D2D callback element");
		Tick();
		surface = std::make_unique<CompositedAudioSurface>(*window, *pane, ErrorHandler());
		Draw(waveform);
		foreign.Check();
		Auxiliary(false, foreign);
		Pass("SkiaAudioReleasesBothDestructionOrders");
		Auxiliary(true, foreign);
		Pass("SkiaAudioRejectsDestroyedNativeOwner");
	}

	public:
	void Run() {
		Require(static_cast<bool>(report), "Cannot create Skia audio smoke result");
		aegisub::gacui::smoke::RequireIsolatedKeyDesktop();
		WritePcm("skia-waveform.wav", false);
		WritePcm("skia-spectrum.wav", true);
		window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		window->SetText(L"AegisubGac Skia audio composited smoke");
		window->SetClientSize(Size(480, 320));
		pane = new GuiBoundsComposition;
		pane->SetExpectedBounds(Rect(16, 16, 16 + width, 16 + height));
		window->GetContainerComposition()->AddChild(pane);
		surface = std::make_unique<CompositedAudioSurface>(*window, *pane, ErrorHandler());
		GetApplication()->DelayExecuteInMainThread([this] {
			try {
				RealWaveform();
				RealSpectrum();
				ClearAndEmpty();
				Resize();
				Context();
				Lifetime();
				Require(failure.empty(), failure);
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
		Require(completed, "Skia audio smoke event loop ended before all checks");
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
		SkiaAudioSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("skia-audio-result.txt", std::ios::app) << "STATUS failed\n"
															  << Describe(std::current_exception()) << '\n';
	}
}
