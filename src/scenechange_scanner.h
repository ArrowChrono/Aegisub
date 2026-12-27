#pragma once

#include "scenechange_native_api.h"
#include <libaegisub/fs_fwd.h>
#include <functional>

namespace agi {
class ProgressSink;
}

namespace scenechange {
using FillFrame = std::function<void(int, scenechange_provider_frame_buffer const&)>;

// Runs synchronously on the decoder worker. Restore is called before publication,
// including on failure, so no caller can observe a partially scanned file.
void Generate(KeyframeRequest const& request, int width, int height, int frames,
			  agi::fs::path const& output, agi::ProgressSink *progress,
			  FillFrame const& fill, std::function<void()> const& restore);
}
