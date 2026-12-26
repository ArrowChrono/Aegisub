#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "video_renderer_placebo_d3d11.h"

#include "perf_trace.h"
#include "subtitle_overlay.h"
#include "video_renderer_error.h"
#include "video_renderer_placebo_common.h"
#include "video_renderer_placebo_runtime.h"
#include "video_d3d11_presenter.h"
#include "video_overlay_draw_context_d2d.h"

#include <libaegisub/log.h>

#include <libplacebo/d3d11.h>

#include <d3d11.h>
#include <wrl/client.h>
#ifdef GetMessage
#undef GetMessage
#endif

#include <string>

using namespace placebo_renderer;

PlaceboRendererD3D11::PlaceboRendererD3D11() {
	EnsureInitialized();
}

PlaceboRendererD3D11::~PlaceboRendererD3D11() {
	DestroyResources();
}

void PlaceboRendererD3D11::Fail(std::string const& message) {
	failed = true;
	// libplacebo can report an upload or draw failure before Present has a
	// chance to return the DXGI removal code.
	if (d3d11 && FAILED(d3d11->device->GetDeviceRemovedReason()))
		throw VideoOutDeviceLost(message);
	throw VideoOutD3D11Exception(message);
}

void PlaceboRendererD3D11::EnsureInitialized() {
	if (failed)
		throw VideoOutRenderException("D3D11 renderer is unavailable.");
	if (renderer) {
		if (FAILED(d3d11->device->GetDeviceRemovedReason()))
			throw VideoOutDeviceLost("D3D11 device was removed.");
		return;
	}

	try {
		placebo::runtime::EnsureLoaded();
		api = &placebo::runtime::GetApi();
		if (!api->HasD3D11())
			throw VideoOutInitException("The loaded libplacebo runtime does not provide the D3D11 backend.");

		struct pl_log_params log_params = {};
		log_params.log_cb = &PlaceboLogCallback;
		log_params.log_level = PL_LOG_INFO;
		log = api->log_create(PL_API_VER, &log_params);
		if (!log)
			throw VideoOutInitException("Failed to create libplacebo log.");

		CreateDevice();
		gpu = d3d11->gpu;
		renderer = api->renderer_create(log, gpu);
		if (!renderer)
			throw VideoOutInitException("Failed to create libplacebo renderer.");
		prepared = std::make_unique<PreparedFrame>(*api, gpu);

		LogInfo("Activated libplacebo D3D11 video renderer using " + placebo::runtime::GetLoadedLibrary() + " (runtime " + placebo::runtime::GetLoadedVersion() + ", fix " + std::to_string(placebo::runtime::GetLoadedFixVersion()) + ")");
	}
	catch (...) {
		DestroyResources();
		throw;
	}
}

void PlaceboRendererD3D11::CreateDevice() {
	pl_d3d11_params params{};
	params.flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
	// Let libplacebo try hardware first, then WARP on hosts without a usable GPU.
	params.allow_software = true;
	d3d11 = api->d3d11_create(log, &params);
	if (!d3d11) throw VideoOutInitException("Could not create a hardware or WARP D3D11 device.");
	scene = std::make_unique<video_d3d11::Scene>(d3d11->device);
	perf_trace::VideoUiDurationScope trace("d3d11.adapter");
	if (trace.IsActive()) {
		Microsoft::WRL::ComPtr<IDXGIDevice> dxgi;
		Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
		DXGI_ADAPTER_DESC desc{};
		if (SUCCEEDED(d3d11->device->QueryInterface(IID_PPV_ARGS(&dxgi))) && SUCCEEDED(dxgi->GetAdapter(&adapter)) && SUCCEEDED(adapter->GetDesc(&desc)))
			trace.SetDetails(static_cast<int>(desc.VendorId), static_cast<int>(desc.DeviceId));
	}
	LogInfo(d3d11->software ? "Using D3D11 WARP." : "Using hardware D3D11.");
}

void PlaceboRendererD3D11::DestroyTargetResources() noexcept {
	tools.reset();
	if (scene)
		scene->ReleaseTarget();
	if (target_rtv) {
		target_rtv->Release();
		target_rtv = nullptr;
	}
	if (target_texture)
		api->tex_destroy(gpu, &target_texture);
	target_width = 0;
	target_height = 0;
	target_texture_estimated_bytes = 0;
}

void PlaceboRendererD3D11::DestroyResources() noexcept {
	DestroyTargetResources();
	presenter.reset();
	scene.reset();
	prepared.reset();

	if (api && renderer)
		api->renderer_destroy(&renderer);
	renderer = nullptr;

	gpu = nullptr;
	if (api && d3d11)
		api->d3d11_destroy(&d3d11);
	d3d11 = nullptr;

	if (api && log)
		api->log_destroy(&log);
	log = nullptr;

	api = nullptr;
}

void PlaceboRendererD3D11::Reset() {
	DestroyResources();
	failed = false;
}

void PlaceboRendererD3D11::RecreateTargetTexture(int canvas_width, int canvas_height) {
	if (target_texture && target_width == canvas_width && target_height == canvas_height)
		return;

	DestroyTargetResources();

	D3D11_TEXTURE2D_DESC desc = {};
	desc.Width = static_cast<UINT>(canvas_width);
	desc.Height = static_cast<UINT>(canvas_height);
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

	Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
	video_d3d11::Check(d3d11->device->CreateTexture2D(&desc, nullptr, &texture), "Create video target");
	video_d3d11::Check(d3d11->device->CreateRenderTargetView(texture.Get(), nullptr, &target_rtv), "Create video target view");
	pl_d3d11_wrap_params wrap{};
	wrap.tex = texture.Get();
	target_texture = api->d3d11_wrap(gpu, &wrap);
	if (!target_texture) throw VideoOutInitException("Could not wrap the D3D11 video target.");
	scene->SetTarget(texture.Get());
	target_width = canvas_width;
	target_height = canvas_height;
	target_texture_estimated_bytes = static_cast<size_t>(canvas_width) * canvas_height * 4;
}

void PlaceboRendererD3D11::ClearTargetTexture() noexcept {
	if (!target_rtv || !d3d11 || !d3d11->device)
		return;

	Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
	d3d11->device->GetImmediateContext(&context);
	if (!context)
		return;

	// The native tool pass samples the bars as premultiplied pixels for inversion.
	float const clear_color[4] = {0.0f, 0.0f, 0.0f, 1.0f};
	context->ClearRenderTargetView(target_rtv, clear_color);
}

void PlaceboRendererD3D11::UploadFrame(SourceFrame const& frame) try {
	if (!frame.IsValid()) {
		if (prepared)
			prepared->Reset();
		if (scene)
			scene->ClearSource();
		return;
	}

	EnsureInitialized();

	{
		perf_trace::VideoUiDurationScope trace("d3d11.upload_plane", frame.native_format.format_id, frame.plane_count);
		prepared->Upload(frame);
	}
	scene->SourceChanged(frame);
}
catch (VideoOutDeviceLost const&) {
	failed = true;
	throw;
}
catch (agi::Exception const& error) {
	Fail(error.GetMessage());
}

size_t PlaceboRendererD3D11::EstimateTextureBytes() const noexcept {
	return target_texture_estimated_bytes + (scene ? scene->TextureBytes() : 0) + (prepared ? prepared->TextureBytes() : 0);
}

void PlaceboRendererD3D11::UploadOverlay(SubtitleOverlay const *overlay) try {
	EnsureInitialized();
	scene->Upload(overlay);
}
catch (VideoOutDeviceLost const&) {
	failed = true;
	throw;
}
catch (agi::Exception const& error) {
	Fail(error.GetMessage());
}

void PlaceboRendererD3D11::Render(RenderViewport const& viewport, int canvas_width, int canvas_height) {
	if (!prepared || !prepared->HasFrame() || viewport.width <= 0 || viewport.height <= 0) return;
	EnsureInitialized();
	RecreateTargetTexture(canvas_width, canvas_height);

	bool const full_canvas_crop = viewport.x == 0 && viewport.y == 0 && viewport.width == canvas_width && viewport.height == canvas_height;
	auto draw_video = [&] {
		auto border = PL_CLEAR_COLOR;
		if (!full_canvas_crop) {
			// The wrapped RTV/SRV may lack blit_dst, so only the native pass clears the bars.
			ClearTargetTexture();
			border = PL_CLEAR_SKIP;
		}
		prepared->Render(renderer, target_texture, false, viewport, canvas_width, canvas_height, border);
	};
	scene->Render(viewport, canvas_height, draw_video);
}

void PlaceboRendererD3D11::ReadImage(std::span<unsigned char> rgb) {
	if (rgb.size() != static_cast<size_t>(target_width) * target_height * 3)
		throw VideoOutRenderException("Invalid RGB capture size");
	auto pixels = video_d3d11::ReadPixels(scene->Output());
	for (size_t i = 0; i < pixels.size(); i += 4) {
		std::copy_n(pixels.data() + i, 3, rgb.data());
		rgb = rgb.subspan(3);
	}
}

void PlaceboRendererD3D11::CaptureImage(int width, int height, std::span<unsigned char> rgb) try {
	if (!prepared || !prepared->HasFrame() || width <= 0 || height <= 0)
		throw VideoOutRenderException("Invalid native capture");
	Render({.width = width, .height = height}, width, height);
	ReadImage(rgb);
}
catch (VideoOutDeviceLost const&) {
	failed = true;
	throw;
}
catch (agi::Exception const& error) {
	Fail(error.GetMessage());
}

bool PlaceboRendererD3D11::DrawWindow(void *window, RenderViewport const& viewport, int width, int height, float dpi,
	DrawTools const& draw, std::span<unsigned char> capture_rgb, std::array<float, 9> const *warp) try {
	if (!prepared || !prepared->HasFrame() || viewport.width <= 0 || viewport.height <= 0)
		return false;
	if (!presenter) {
		presenter = std::make_unique<video_d3d11::WindowPresenter>(static_cast<HWND>(window), d3d11->device);
		LogInfo("Using native D3D11 video window with Direct2D tools.");
	}
	Render(viewport, width, height);
	if (warp) scene->Warp(*warp);
	if (!tools)
		tools = std::make_unique<video_d3d11::ToolContext>(scene->Output());
	tools->Draw(dpi, draw);
	if (!capture_rgb.empty()) ReadImage(capture_rgb);
	return true;
}
catch (video_d3d11::UnsupportedTool const&) {
	throw VideoOutD3D11Exception("Unsupported native video tool");
}
catch (VideoOutDeviceLost const&) {
	failed = true;
	throw;
}
catch (agi::Exception const& error) {
	Fail(error.GetMessage());
}

bool PlaceboRendererD3D11::PresentWindow() try {
	return presenter->Present(scene->Output());
}
catch (VideoOutDeviceLost const&) {
	failed = true;
	throw;
}
catch (agi::Exception const& error) {
	Fail(error.GetMessage());
}
