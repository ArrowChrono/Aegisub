#pragma once

#include "video_render_geometry.h"
#include "video_renderer_error.h"
#include "video_renderer_opengl_overlay_upload_plan.h"
#include "render_types.h"

#include <array>
#include <d2d1_1.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <limits>

namespace video_d3d11 {
using Microsoft::WRL::ComPtr;

inline void Check(HRESULT result, char const *operation) {
	if (result == DXGI_ERROR_DEVICE_REMOVED || result == DXGI_ERROR_DEVICE_RESET || result == DXGI_ERROR_DEVICE_HUNG)
		throw VideoOutDeviceLost(std::string(operation) + " lost device (" + std::to_string(result) + ")");
	if (FAILED(result)) throw VideoOutRenderException(operation, result);
}

// One context per video device. The clean SDR surface is independent of
// subtitle updates and is never handed to WGL or the swap chain.
class Scene final {
	ComPtr<ID2D1DeviceContext> draw;
	ComPtr<ID2D1Bitmap1> target;
	ComPtr<ID2D1Bitmap1> subtitles;
	ComPtr<ID2D1Bitmap1> composite;
	ComPtr<ID3D11Texture2D> clean;
	ComPtr<ID3D11Texture2D> output;
	ComPtr<ID3D11DeviceContext> immediate;
	OpenGLVideoRendererOverlayLayerState layer;
	SourceFrameGeometry geometry;
	bool native = false;
	bool valid = false;
	RenderViewport cached = {};

	public:
	explicit Scene(ID3D11Device *device) {
		ComPtr<IDXGIDevice> dxgi;
		Check(device->QueryInterface(IID_PPV_ARGS(&dxgi)), "Query DXGI device");
		ComPtr<ID2D1Device> d2d;
		Check(D2D1CreateDevice(dxgi.Get(), nullptr, &d2d), "D2D1CreateDevice");
		Check(d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &draw), "CreateDeviceContext");
		device->GetImmediateContext(&immediate);
	}
	[[nodiscard]] ID3D11Texture2D *Output() const noexcept { return output.Get(); }
	void ReleaseTarget() noexcept {
		valid = false;
		draw->SetTarget(nullptr);
		target.Reset();
		composite.Reset();
		clean.Reset();
		output.Reset();
	}
	void SetTarget(ID3D11Texture2D *texture) {
		ReleaseTarget();
		ComPtr<IDXGISurface> surface;
		Check(texture->QueryInterface(IID_PPV_ARGS(&surface)), "Query target surface");
		auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_R8G8B8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
		Check(draw->CreateBitmapFromDxgiSurface(surface.Get(), &props, &target), "Create D2D video target");
		output = texture;
	}
	void ClearSource() noexcept {
		valid = false;
		clean.Reset();
		subtitles.Reset();
		layer = {};
	}
	void SourceChanged(SourceFrame const& frame) {
		valid = false;
		geometry = frame.geometry;
		native = SourceFrameHasUnbakedDisplayTransform(frame);
	}
	[[nodiscard]] size_t TextureBytes() const noexcept {
		auto size = clean ? target->GetPixelSize() : D2D1_SIZE_U{};
		return (static_cast<size_t>(size.width) * size.height * (composite ? 2 : 1) + static_cast<size_t>(layer.width) * layer.height) * 4;
	}
	void Warp(std::array<float, 9> const& m) {
		// Keep the clean video cache intact. Direct2D cannot sample its own target.
		if (!composite) {
			auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, target->GetPixelFormat());
			Check(draw->CreateBitmap(target->GetPixelSize(), nullptr, 0, &props, &composite), "Create preview bitmap");
		}
		Check(composite->CopyFromBitmap(nullptr, target.Get(), nullptr), "Copy preview scene");
		// Direct2D multiplies row vectors, with the homogeneous divisor in column four.
		D2D1_MATRIX_4X4_F const transform{m[0], m[3], 0, m[6], m[1], m[4], 0, m[7],
			0, 0, 1, 0, m[2], m[5], 0, m[8]};
		draw->SetTarget(target.Get());
		draw->BeginDraw();
		draw->SetTransform(D2D1::Matrix3x2F::Identity());
		draw->Clear(D2D1::ColorF(D2D1::ColorF::Black));
		draw->DrawBitmap(composite.Get(), nullptr, 1, D2D1_INTERPOLATION_MODE_LINEAR, nullptr, &transform);
		auto result = draw->EndDraw();
		draw->SetTarget(nullptr);
		Check(result, "Transform preview scene");
	}
	void Upload(SubtitleOverlay const *overlay) {
		SubtitleOverlay adjusted;
		if (overlay) adjusted = AdjustSubtitleOverlayForSourceGeometry(*overlay, geometry);
		auto plan = DecideOpenGLVideoRendererOverlayUploadPlan(layer, overlay ? &adjusted : nullptr);
		using Action = OpenGLVideoRendererOverlayUploadAction;
		if (plan.action == Action::FullUpload || plan.action == Action::DirtyUpload) {
			auto const& plane = adjusted.planes[0];
			if (plane.stride < static_cast<ptrdiff_t>(adjusted.width) * 4 || plane.stride > std::numeric_limits<UINT>::max()) throw VideoOutRenderException("Invalid subtitle pitch");
			if (plan.action == Action::FullUpload) {
				auto alpha = adjusted.composition_mode == SubtitleOverlayCompositionMode::OpaqueReplace ? D2D1_ALPHA_MODE_IGNORE : D2D1_ALPHA_MODE_PREMULTIPLIED;
				auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, alpha));
				auto size = D2D1::SizeU(adjusted.width, adjusted.height);
				if (!subtitles || layer.width != adjusted.width || layer.height != adjusted.height || layer.composition_mode != adjusted.composition_mode) {
					Check(draw->CreateBitmap(size, plane.data, static_cast<UINT>(plane.stride), &props, subtitles.ReleaseAndGetAddressOf()), "Create subtitle bitmap");
				}
				else
					Check(subtitles->CopyFromMemory(nullptr, plane.data, static_cast<UINT>(plane.stride)), "Upload subtitle bitmap");
			}
			else {
				for (int i = 0; i < adjusted.dirty_rect_count; ++i) {
					auto const& r = adjusted.dirty_rects[i];
					if (r.width <= 0 || r.height <= 0) continue;
					int const left = std::max(0, r.x), top = std::max(0, r.y);
					int const right = static_cast<int>(std::min<int64_t>(adjusted.width, static_cast<int64_t>(r.x) + r.width));
					int const bottom = static_cast<int>(std::min<int64_t>(adjusted.height, static_cast<int64_t>(r.y) + r.height));
					if (left >= right || top >= bottom) continue;
					auto rect = D2D1::RectU(left, top, right, bottom);
					Check(subtitles->CopyFromMemory(&rect, plane.data + top * plane.stride + static_cast<ptrdiff_t>(left) * 4, static_cast<UINT>(plane.stride)), "Upload subtitle rectangle");
				}
			}
		}
		layer = plan.next_state;
	}
	template <class DrawVideo>
	void Render(RenderViewport const& viewport, int height, DrawVideo render_video) {
		if (!clean) {
			D3D11_TEXTURE2D_DESC desc{};
			output->GetDesc(&desc);
			desc.MiscFlags = 0;
			ComPtr<ID3D11Device> device;
			output->GetDevice(&device);
			Check(device->CreateTexture2D(&desc, nullptr, &clean), "Create clean video cache");
		}
		if (!valid || viewport.x != cached.x || viewport.y != cached.y || viewport.width != cached.width || viewport.height != cached.height) {
			render_video();
			immediate->CopyResource(clean.Get(), output.Get());
			cached = viewport;
			valid = true;
		}
		else
			immediate->CopyResource(output.Get(), clean.Get());
		if (!layer.has_visible_content) return;
		auto layout = native ? BuildVideoRenderOutputLayout(layer.canvas_width, layer.canvas_height, geometry) : BuildVideoRenderOutputLayout(layer.canvas_width, layer.canvas_height);
		auto point = [&](float x, float y) {
			// GL flips the output canvas after positioning and rotation.
			auto p = TransformVideoRenderPoint(layout, x + layer.offset_x, y + layer.offset_y);
			if (layer.flipped) p.y = layout.output_height - p.y;
			return D2D1::Point2F(viewport.x + p.x * viewport.width / layout.output_width, height - viewport.y - viewport.height + p.y * viewport.height / layout.output_height);
		};
		auto p = point(0, 0), x = point(static_cast<float>(layer.width), 0), y = point(0, static_cast<float>(layer.height));
		draw->SetTarget(target.Get());
		draw->BeginDraw();
		draw->SetTransform(D2D1::Matrix3x2F::Identity());
		draw->PushAxisAlignedClip(D2D1::RectF(static_cast<float>(viewport.x), static_cast<float>(height - viewport.y - viewport.height),
											  static_cast<float>(viewport.x + viewport.width), static_cast<float>(height - viewport.y)),
								  D2D1_ANTIALIAS_MODE_ALIASED);
		draw->SetTransform(D2D1::Matrix3x2F((x.x - p.x) / layer.width, (x.y - p.y) / layer.width, (y.x - p.x) / layer.height, (y.y - p.y) / layer.height, p.x, p.y));
		draw->DrawBitmap(subtitles.Get());
		draw->PopAxisAlignedClip();
		auto result = draw->EndDraw();
		draw->SetTarget(nullptr);
		Check(result, "Compose D3D11 subtitles");
	}
};
}
