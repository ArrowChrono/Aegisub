// Copyright (c) 2026
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

#pragma once

#include "kasane_inspection.h"
#include "source_frame.h"
#include "subtitle_overlay.h"
#include "video_frame.h"
#include "video_frame_diff.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <variant>

class VisualToolRenderSnapshot;
struct VideoSubtitleSampleSource;

// Captured at subtitle submission, including Project-initiated loads. The
// version is scoped to delivery_version.provider and changes even on undo.
struct VideoSubtitleInput {
	std::uint64_t document = 0;
	std::int64_t revision = 0;
	std::uint64_t version = 0;
	std::string renderer;

	bool operator==(VideoSubtitleInput const&) const = default;
};

struct VideoSubtitleCandidate {
	int id;
	std::string original;
	std::string replacement;
};

using VideoSubtitleQuery = std::variant<std::optional<VideoSubtitleCandidate>, aegisub::kasane::InspectionQuery>;

// An isolated storage-space sample. Neither side includes display overlays.
struct VideoSubtitleSample {
	std::shared_ptr<const VideoFrame> background, original, candidate;
	VideoSubtitleInput input;
	int video_ms = 0;
	std::optional<FrameDiff> original_observation, candidate_observation;
	// Direct BGR comparison of both composites. Absent for an unpaired sample.
	std::optional<bool> matching_pixels;
	std::optional<aegisub::kasane::Inspection> inspection;
};

struct VideoRenderDeliveryVersion {
	std::uint64_t provider = 0;
	std::uint64_t content = 0;
	std::uint64_t request = 0;

	bool operator==(VideoRenderDeliveryVersion const&) const = default;
};

enum class VideoRenderDeliveryClass {
	EveryFrame,
	VisualSubtitleIntermediate,
	VisualSubtitleFinal
};

struct VideoSubtitleUpdateOptions {
	VideoRenderDeliveryClass delivery_class = VideoRenderDeliveryClass::EveryFrame;
	std::uint64_t visual_interaction_id = 0;
	bool force_current_frame_render = false;
	std::shared_ptr<const VisualToolRenderSnapshot> visual_tool_snapshot;
};

struct VideoRenderPacket {
	// For compatibility-only subtitle providers, this may already hold the
	// final baked BGRA display frame rather than a subtitle-free source frame.
	std::shared_ptr<VideoFrame> source_frame_storage;
	std::shared_ptr<void> source_frame_owner;
	std::shared_ptr<VideoFrame> composited_frame_storage;
	std::shared_ptr<SubtitleOverlayStorage> subtitle_overlay_storage;

	int frame_number = -1; // zero-based
	VideoRenderDeliveryVersion delivery_version;
	VideoSubtitleInput subtitle_input;
	std::shared_ptr<const VideoSubtitleSampleSource> subtitle_sample_source;
	VideoRenderDeliveryClass delivery_class = VideoRenderDeliveryClass::EveryFrame;
	std::uint64_t visual_interaction_id = 0;
	std::shared_ptr<const VisualToolRenderSnapshot> visual_tool_snapshot;
	SourceFrame source_frame;
	SubtitleOverlay subtitle_overlay;
	bool has_subtitle_overlay = false;
	bool allow_source_frame_upload_reuse = true;
	double time = 0.0; // EXACT frame start in milliseconds

	bool HasDistinctCompositedFrame() const {
		return static_cast<bool>(composited_frame_storage)
			&& composited_frame_storage != source_frame_storage;
	}

	std::shared_ptr<VideoFrame> DisplayFrame() const {
		return composited_frame_storage ? composited_frame_storage : source_frame_storage;
	}
};
