#pragma once

#include "perf_trace.h"
#include "video_d3d11_scene.h"
#include <libaegisub/scope_exit.h>
#include <dxgi1_2.h>
#include <cstring>
#include <vector>

namespace video_d3d11 {
// The presenter owns the swap chain, never the HWND. No GL context or
// interop registration is needed. Keep the back buffer out of the cache.
class WindowPresenter final {
	ComPtr<IDXGISwapChain1> chain;
	ComPtr<ID3D11DeviceContext> context;
	HWND window;
	UINT width = 0, height = 0;
	bool occluded = false;

	public:
	WindowPresenter(HWND hwnd, ID3D11Device *device) : window(hwnd) {
		ComPtr<IDXGIDevice> dxgi;
		Check(device->QueryInterface(IID_PPV_ARGS(&dxgi)), "Query DXGI device");
		ComPtr<IDXGIAdapter> adapter;
		Check(dxgi->GetAdapter(&adapter), "GetAdapter");
		ComPtr<IDXGIFactory2> factory;
		Check(adapter->GetParent(IID_PPV_ARGS(&factory)), "Get DXGI factory");
		DXGI_SWAP_CHAIN_DESC1 spec{};
		spec.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		spec.SampleDesc.Count = 1;
		spec.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		spec.BufferCount = 2;
		spec.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
		spec.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
		Check(factory->CreateSwapChainForHwnd(device, hwnd, &spec, nullptr, nullptr, &chain), "CreateSwapChainForHwnd");
		Check(factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER), "MakeWindowAssociation");
		device->GetImmediateContext(&context);
	}
	bool Present(ID3D11Texture2D *image) {
		if (!IsWindow(window)) throw VideoOutRenderException("DXGI window closed");
		if (!IsWindowVisible(window) || IsIconic(window)) return false;
		if (occluded) {
			auto status = chain->Present(0, DXGI_PRESENT_TEST);
			Check(status, "Test occlusion");
			if (status == DXGI_STATUS_OCCLUDED) return false;
		}
		D3D11_TEXTURE2D_DESC desc{};
		image->GetDesc(&desc);
		if (width != desc.Width || height != desc.Height) {
			Check(chain->ResizeBuffers(2, desc.Width, desc.Height, desc.Format, 0), "ResizeBuffers");
			width = desc.Width;
			height = desc.Height;
		}
		ComPtr<ID3D11Texture2D> back;
		{
			perf_trace::VideoUiDurationScope trace("d3d11.back_buffer");
			Check(chain->GetBuffer(0, IID_PPV_ARGS(&back)), "GetBuffer");
			context->CopyResource(back.Get(), image);
		}
		HRESULT result;
		{
			perf_trace::VideoUiDurationScope trace("d3d11.present");
			result = chain->Present(1, 0);
		}
		Check(result, "Present");
		occluded = result == DXGI_STATUS_OCCLUDED;
		return !occluded;
	}
};

inline std::vector<unsigned char> ReadPixels(ID3D11Texture2D *image) {
	D3D11_TEXTURE2D_DESC desc{};
	image->GetDesc(&desc);
	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = 0;
	desc.MiscFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Device> device;
	image->GetDevice(&device);
	ComPtr<ID3D11DeviceContext> context;
	device->GetImmediateContext(&context);
	ComPtr<ID3D11Texture2D> staging;
	Check(device->CreateTexture2D(&desc, nullptr, &staging), "Create readback");
	context->CopyResource(staging.Get(), image);
	D3D11_MAPPED_SUBRESOURCE data{};
	Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &data), "Read scene");
	auto unmap = agi::make_scope_exit([&] { context->Unmap(staging.Get(), 0); });
	size_t pitch = static_cast<size_t>(desc.Width) * 4;
	std::vector<unsigned char> pixels(pitch * desc.Height);
	for (UINT y = 0; y < desc.Height; ++y) std::memcpy(pixels.data() + y * pitch, static_cast<unsigned char *>(data.pData) + static_cast<size_t>(y) * data.RowPitch, pitch);
	return pixels;
}

}
