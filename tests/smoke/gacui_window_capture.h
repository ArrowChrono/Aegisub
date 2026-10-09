#pragma once

#include "gacui_owned_io.h"

#include <libaegisub/scope_exit.h>

#include <d2d1_1.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace aegisub::gacui::smoke {

// Read the owned window's actual final composition before its DISCARD swapchain
// is presented. Neither the input desktop nor the post-Present backbuffer is an
// oracle. The last transparent element observes the render without drawing.
inline void CaptureWindow(vl::presentation::controls::GuiWindow& window, std::filesystem::path const& path) {
	using namespace vl::presentation;
	using namespace vl::presentation::compositions;
	using Microsoft::WRL::ComPtr;
	RequireIsolatedKeyDesktop();
	for (int phase = 0; phase < 2; ++phase) {
		window.GetBoundsComposition()->ForceCalculateSizeImmediately();
		FlushOwnedWindowTasks(window);
	}
	auto check = [](HRESULT result) {
		if (FAILED(result))
			throw std::runtime_error("Could not capture the owned window's Direct2D composition");
	};
	vl::Ptr<elements::GuiDirect2DElement> element(elements::GuiDirect2DElement::Create());
	auto *observer = new GuiBoundsComposition;
	observer->SetAlignmentToParent(Margin(0, 0, 0, 0));
	observer->SetOwnedElement(element);
	auto *parent = window.GetContainerComposition();
	bool captured = false;
	std::exception_ptr failure;
	auto rendering = element->Rendering.AttachLambda([&](auto *, elements::GuiDirect2DElementEventArgs& args) {
		if (captured || failure)
			return;
		try {
			ComPtr<ID2D1DeviceContext> context2d;
			check(args.rt->QueryInterface(IID_PPV_ARGS(&context2d)));
			check(context2d->Flush());
			ComPtr<ID2D1Image> target;
			context2d->GetTarget(&target);
			ComPtr<ID2D1Bitmap1> bitmap;
			check(target.As(&bitmap));
			ComPtr<IDXGISurface> surface;
			check(bitmap->GetSurface(&surface));
			ComPtr<ID3D11Texture2D> texture;
			check(surface.As(&texture));
			ComPtr<ID3D11Device> device;
			texture->GetDevice(&device);
			D3D11_TEXTURE2D_DESC description{};
			texture->GetDesc(&description);
			if (description.Format != DXGI_FORMAT_B8G8R8A8_UNORM || description.SampleDesc.Count != 1)
				throw std::runtime_error("Unexpected owned-window capture pixel format");
			description.Usage = D3D11_USAGE_STAGING;
			description.BindFlags = 0;
			description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
			description.MiscFlags = 0;
			ComPtr<ID3D11Texture2D> staging;
			check(device->CreateTexture2D(&description, nullptr, &staging));
			ComPtr<ID3D11DeviceContext> context3d;
			device->GetImmediateContext(&context3d);
			context3d->CopyResource(staging.Get(), texture.Get());
			D3D11_MAPPED_SUBRESOURCE mapped{};
			check(context3d->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
			auto unmap = agi::make_scope_exit([&] { context3d->Unmap(staging.Get(), 0); });
			BITMAPFILEHEADER header{.bfType = 0x4d42, .bfSize = static_cast<DWORD>(sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)) + description.Width * description.Height * 4, .bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER)};
			BITMAPINFOHEADER info{.biSize = sizeof(BITMAPINFOHEADER), .biWidth = static_cast<LONG>(description.Width), .biHeight = -static_cast<LONG>(description.Height), .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB};
			std::ofstream output(path, std::ios::binary);
			output.write(reinterpret_cast<char const *>(&header), sizeof(header));
			output.write(reinterpret_cast<char const *>(&info), sizeof(info));
			for (UINT row = 0; row < description.Height; ++row)
				output.write(static_cast<char const *>(mapped.pData) + static_cast<std::size_t>(row) * mapped.RowPitch, static_cast<std::streamsize>(description.Width) * 4);
			if (!output)
				throw std::runtime_error("Could not write the owned-window capture");
			captured = true;
		}
		catch (...) {
			failure = std::current_exception();
		}
	});
	auto detach = agi::make_scope_exit([&] {
		if (observer->GetParent())
			parent->RemoveChild(observer);
		element->Rendering.Detach(rendering);
		delete observer;
	});
	parent->AddChild(observer);
	window.GetBoundsComposition()->ForceCalculateSizeImmediately();
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	if (failure)
		std::rethrow_exception(failure);
	if (!captured)
		throw std::runtime_error("The owned window did not render its capture observer");
}

}
