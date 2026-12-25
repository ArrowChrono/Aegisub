#pragma once

#include "ivideo_renderer.h"
#include "source_frame.h"

#include "video/presentation.h"
#include <memory>
#include <string>
#include <vector>

namespace video_d3d11 { class Scene; class ToolContext; class WindowPresenter; }
class VideoOverlayDrawContext;
struct SubtitleOverlay;
struct ID3D11RenderTargetView;
struct pl_d3d11_t;
namespace placebo_renderer { class PreparedFrame; }
struct pl_gpu_t;
struct pl_log_t;
struct pl_renderer_t;
struct pl_tex_t;

namespace placebo::runtime {
struct Api;
}

class PlaceboRendererD3D11 final : public IVideoRenderer, public VideoPresentation {
	std::unique_ptr<placebo_renderer::PreparedFrame> prepared;
	std::unique_ptr<video_d3d11::Scene> scene;
	std::unique_ptr<video_d3d11::WindowPresenter> presenter;
	std::unique_ptr<video_d3d11::ToolContext> tools;

	placebo::runtime::Api const *api = nullptr;
	pl_log_t const *log = nullptr;
	pl_d3d11_t const *d3d11 = nullptr;
	pl_gpu_t const *gpu = nullptr;
	pl_renderer_t *renderer = nullptr;
	pl_tex_t const *target_texture = nullptr;
	ID3D11RenderTargetView *target_rtv = nullptr;
	int target_width = 0;
	int target_height = 0;
	size_t target_texture_estimated_bytes = 0;
	bool failed = false;

	void EnsureInitialized();
	[[noreturn]] void Fail(std::string const& message);
	void CreateDevice();
	void ReadImage(std::span<unsigned char> rgb);
	void DestroyResources() noexcept;
	void DestroyTargetResources() noexcept;
	void RecreateTargetTexture(int canvas_width, int canvas_height);
	void ClearTargetTexture() noexcept;

	public:
	PlaceboRendererD3D11();
	~PlaceboRendererD3D11() override;
	bool DrawWindow(void *window, RenderViewport const& viewport, int width, int height, float dpi,
		DrawTools const& draw, std::span<unsigned char> capture_rgb, std::array<float, 9> const *warp = nullptr) override;
	bool PresentWindow() override;
	void CaptureImage(int width, int height, std::span<unsigned char> rgb) override;

	[[nodiscard]] char const *GetDebugName() const noexcept override { return "libplacebo-d3d11"; }
	[[nodiscard]] size_t EstimateTextureBytes() const noexcept override;
	[[nodiscard]] std::vector<SourceFrameOutputMode> GetPreferredSourceModes() const override {
		return {SourceFrameOutputMode::Native, SourceFrameOutputMode::Bgra8};
	}
	void Reset() override;
	void UploadFrame(SourceFrame const& frame) override;
	void UploadOverlay(SubtitleOverlay const *overlay) override;
	void Render(RenderViewport const& viewport, int canvas_width, int canvas_height) override;
};