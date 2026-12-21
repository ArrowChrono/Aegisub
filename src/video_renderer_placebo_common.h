#pragma once

#include "video_renderer_error.h"
#include "video_renderer_placebo_source_frame.h"
#include "video_renderer_placebo_runtime.h"

#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>

#include <libplacebo/colorspace.h>
#include <libplacebo/utils/dolbyvision.h>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

namespace placebo_renderer {

inline constexpr char kPlaceboLogTag[] = "video/out/placebo";
inline constexpr std::array<uint64_t, 4> kBgra8Masks = {
	0x00ff0000ull,
	0x0000ff00ull,
	0x000000ffull,
	0xff000000ull};

inline void LogInfo(std::string const& message) {
	if (agi::log::log)
		LOG_I(kPlaceboLogTag) << message;
}

inline void PlaceboLogCallback(void *, enum pl_log_level level, const char *msg) {
	if (!agi::log::log)
		return;

	switch (level) {
		case PL_LOG_FATAL:
		case PL_LOG_ERR:
			LOG_E(kPlaceboLogTag) << msg;
			break;
		case PL_LOG_WARN:
			LOG_W(kPlaceboLogTag) << msg;
			break;
		case PL_LOG_INFO:
			LOG_I(kPlaceboLogTag) << msg;
			break;
		case PL_LOG_DEBUG:
		case PL_LOG_TRACE:
			LOG_D(kPlaceboLogTag) << msg;
			break;
		default:
			break;
	}
}

inline bool BuildBgra8PlaneData(placebo::runtime::Api const& api, SourceFrame const& frame, struct pl_plane_data& data) {
	if (!frame.IsValid() || frame.output_mode != SourceFrameOutputMode::Bgra8 || frame.pixel_format != SourceFramePixelFormat::Bgra8)
		return false;

	auto const& plane = frame.planes[0];
	auto *pixels = plane.data;
	ptrdiff_t stride = plane.stride;
	size_t row_stride = static_cast<size_t>(stride < 0 ? -stride : stride);
	if (!pixels || row_stride == 0)
		return false;
	if (stride < 0)
		pixels += static_cast<ptrdiff_t>(plane.height - 1) * stride;

	data = {};
	data.type = PL_FMT_UNORM;
	data.width = frame.width;
	data.height = frame.height;
	data.pixel_stride = 4;
	data.row_stride = row_stride;
	data.pixels = pixels;
	uint64_t masks[4] = {
		kBgra8Masks[0],
		kBgra8Masks[1],
		kBgra8Masks[2],
		kBgra8Masks[3]};
	api.plane_data_from_mask(&data, masks);
	return true;
}

inline void CopyDolbyVisionComponent(pl_dovi_metadata::pl_reshape_data& dst, SourceFrameDolbyVisionReshapeComponent const& src) {
	dst.num_pivots = src.num_pivots;
	for (int i = 0; i < 9; ++i)
		dst.pivots[i] = src.pivots[static_cast<size_t>(i)];
	for (int i = 0; i < 8; ++i) {
		dst.method[i] = src.method[static_cast<size_t>(i)];
		for (int k = 0; k < 3; ++k)
			dst.poly_coeffs[i][k] = src.poly_coeffs[static_cast<size_t>(i)][static_cast<size_t>(k)];
		dst.mmr_order[i] = src.mmr_order[static_cast<size_t>(i)];
		dst.mmr_constant[i] = src.mmr_constant[static_cast<size_t>(i)];
		for (int j = 0; j < 3; ++j) {
			for (int k = 0; k < 7; ++k)
				dst.mmr_coeffs[i][j][k] = src.mmr_coeffs[static_cast<size_t>(i)][static_cast<size_t>(j)][static_cast<size_t>(k)];
		}
	}
}

inline void FillDolbyVisionMetadata(pl_dovi_metadata& dst, SourceFrameDolbyVisionMetadata const& src) {
	for (int i = 0; i < 3; ++i)
		dst.nonlinear_offset[i] = src.nonlinear_offset[static_cast<size_t>(i)];
	auto *nonlinear = &dst.nonlinear.m[0][0];
	auto *linear = &dst.linear.m[0][0];
	for (int i = 0; i < 9; ++i) {
		nonlinear[i] = src.nonlinear[static_cast<size_t>(i)];
		linear[i] = src.linear[static_cast<size_t>(i)];
	}
	for (int c = 0; c < 3; ++c)
		CopyDolbyVisionComponent(dst.comp[c], src.comp[static_cast<size_t>(c)]);
}

inline void ApplyDolbyVisionMetadata(
	placebo::runtime::Api const& api,
	struct pl_frame& image,
	SourceFrameDolbyVisionMetadata const& dovi,
	struct pl_dovi_metadata const *metadata) {
	if (!dovi.valid || !metadata)
		return;

	image.repr.sys = PL_COLOR_SYSTEM_DOLBYVISION;
	image.repr.dovi = metadata;
	image.color.primaries = PL_COLOR_PRIM_BT_2020;
	image.color.transfer = PL_COLOR_TRC_PQ;
	if (api.hdr_rescale) {
		image.color.hdr.min_luma = api.hdr_rescale(PL_HDR_PQ, PL_HDR_NITS, dovi.source_min_pq);
		image.color.hdr.max_luma = api.hdr_rescale(PL_HDR_PQ, PL_HDR_NITS, dovi.source_max_pq);
	}
	image.color.hdr.max_pq_y = dovi.max_pq_y;
	image.color.hdr.avg_pq_y = dovi.avg_pq_y;
	if (api.hdr_metadata_from_dovi_rpu && !dovi.rpu.empty())
		api.hdr_metadata_from_dovi_rpu(&image.color.hdr, dovi.rpu.data(), dovi.rpu.size());
}

// Owns only textures created by upload_plane. A mapped frame borrows its
// planes from the GL backend until that backend unmaps the AVFrame.
class PreparedFrame final {
	placebo::runtime::Api const& api;
	pl_gpu gpu;
	std::array<pl_tex, PL_MAX_PLANES> textures = {};
	pl_frame image = {};
	std::unique_ptr<pl_dovi_metadata> dovi;
	size_t texture_bytes = 0;

	void SetMetadata(SourceFrame const& frame) {
		if (frame.dolby_vision.valid) {
			dovi = std::make_unique<pl_dovi_metadata>();
			FillDolbyVisionMetadata(*dovi, frame.dolby_vision);
			ApplyDolbyVisionMetadata(api, image, frame.dolby_vision, dovi.get());
		}
		else
			dovi.reset();
		image.crop = BuildPlaceboSourceFrameCropRect(frame);
		image.rotation = BuildPlaceboSourceFrameRotation(frame);
		// Crop in storage coordinates. Display Y runs along source X after
		// a quarter turn, so reverse that axis without moving the crop.
		if (SourceFrameHasUnbakedDisplayTransform(frame) && frame.geometry.display_vflip) {
			if (image.rotation == PL_ROTATION_90 || image.rotation == PL_ROTATION_270)
				std::swap(image.crop.x0, image.crop.x1);
			else
				std::swap(image.crop.y0, image.crop.y1);
		}
	}

public:
	PreparedFrame(placebo::runtime::Api const& api, pl_gpu gpu) : api(api), gpu(gpu) {}
	PreparedFrame(PreparedFrame const&) = delete;
	PreparedFrame& operator=(PreparedFrame const&) = delete;
	~PreparedFrame() { Reset(); }

	[[nodiscard]] bool HasFrame() const noexcept { return image.num_planes > 0; }
	[[nodiscard]] size_t TextureBytes() const noexcept { return texture_bytes; }

	void Reset() noexcept {
		image = {};
		for (auto& texture : textures) {
			if (texture)
				api.tex_destroy(gpu, &texture);
		}
		dovi.reset();
		texture_bytes = 0;
	}

	void UseMapped(SourceFrame const& frame, pl_frame const& mapped) {
		Reset();
		image = mapped;
		SetMetadata(frame);
	}

	void Upload(SourceFrame const& frame) {
		auto rollback = agi::make_scope_exit([this] { Reset(); });
		image = {};
		texture_bytes = 0;
		bool const native = frame.output_mode == SourceFrameOutputMode::Native;
		image.num_planes = native ? frame.plane_count : 1;
		for (int i = image.num_planes; i < PL_MAX_PLANES; ++i) {
			if (textures[i])
				api.tex_destroy(gpu, &textures[i]);
		}
		for (int i = 0; i < image.num_planes; ++i) {
			pl_plane_data data = {};
			bool const built = native ? BuildPlaceboNativePlaneData(frame, i, data) : BuildBgra8PlaneData(api, frame, data);
			if (!built)
				throw VideoOutRenderException("libplacebo could not describe the source frame for upload.");
			if (native && api.plane_data_align) {
				pl_bit_encoding ignored_bits = {};
				api.plane_data_align(&data, &ignored_bits);
			}
			auto& plane = image.planes[i];
			if (!api.upload_plane(gpu, &plane, &textures[i], &data))
				throw VideoOutRenderException("libplacebo failed to upload the source frame.");
			plane.flipped = (frame.planes[i].stride < 0) != frame.flipped;
			plane.address_mode = PL_TEX_ADDRESS_CLAMP;
			texture_bytes += data.row_stride * static_cast<size_t>(data.height);
		}
		image.repr = BuildPlaceboSourceFrameRepr(frame);
		image.color = BuildPlaceboSourceFrameColorSpace(frame);
		if (api.frame_set_chroma_location && PlaceboSourceFrameNeedsExplicitChromaLocation(frame))
			api.frame_set_chroma_location(&image, ResolvePlaceboChromaLocation(frame));
		SetMetadata(frame);
		rollback.release();
	}

	void Render(pl_renderer renderer, pl_tex texture, bool flipped, RenderViewport const& viewport, int width, int height,
		pl_clear_mode border = PL_CLEAR_COLOR) const {
		pl_frame target = {};
		target.num_planes = 1;
		auto& plane = target.planes[0];
		plane.texture = texture;
		plane.flipped = flipped;
		plane.address_mode = PL_TEX_ADDRESS_CLAMP;
		plane.components = 4;
		plane.component_mapping[0] = PL_CHANNEL_R;
		plane.component_mapping[1] = PL_CHANNEL_G;
		plane.component_mapping[2] = PL_CHANNEL_B;
		plane.component_mapping[3] = PL_CHANNEL_A;
		target.repr = BuildPlaceboRenderTargetRepr();
		target.crop = BuildPlaceboRenderTargetCropRect(viewport, width, height);
		// Subtitles are composited after conversion to the SDR preview target.
		bool const hdr = api.color_space_is_hdr ? api.color_space_is_hdr(&image.color)
			: image.color.transfer == PL_COLOR_TRC_PQ || image.color.transfer == PL_COLOR_TRC_HLG;
		target.color = hdr ? BuildPlaceboSDRRenderTargetColorSpace() : image.color;
		pl_render_params params = {};
		params.border = border;
		if (!api.render_image(renderer, &image, &target, &params))
			throw VideoOutRenderException("libplacebo failed to render the video frame.");
	}
};

}
