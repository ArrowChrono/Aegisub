// Copyright (c) 2007, Rodrigo Braz Monteiro
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

/// @file subtitles_provider.h
/// @brief Declaration of base-class for subtitle renderers
/// @ingroup main_headers subtitle_rendering
///

#pragma once

#include "../../source_frame.h"
#include "../../subtitle_overlay.h"
#include "../../provider_catalog.h"

#include <libaegisub/fs_fwd.h>

#include <memory>
#include <span>
#include <string>
#include <vector>

class AssFile;
struct AssDialogueBase;
class TransientFontSet;
struct VideoFrame;
namespace agi { namespace vfr { class Framerate; } }

enum class SubtitleRenderMode {
	CompatibilityFrameOnly,
	PremultipliedOverlay
};

class SubtitlesProvider {
	std::shared_ptr<std::vector<char>> serialized;
	size_t events_offset = 0;
	std::vector<char> const& SerializeInput(AssFile *subs, int time, agi::vfr::Framerate const* fps);
	virtual void LoadSubtitles(const char *data, size_t len)=0;

public:
	virtual ~SubtitlesProvider() = default;
	void LoadSubtitles(AssFile *subs, int time = -1, agi::vfr::Framerate const* fps = nullptr);
	virtual void OnActivated() { }
	virtual std::string GetDebugName() const { return "unknown"; }
	// Only an active libass renderer with the same font environment can issue
	// a factory. A debug name or a configured preference alone is insufficient.
	using IsolatedFactory = std::unique_ptr<SubtitlesProvider>(*)(std::shared_ptr<const TransientFontSet>);
	[[nodiscard]] virtual IsolatedFactory GetIsolatedLibassFactory(std::shared_ptr<const TransientFontSet> const&) const { return nullptr; }
	[[nodiscard]] std::shared_ptr<const std::vector<char>> SerializedInput() const { return serialized; }
	[[nodiscard]] std::shared_ptr<const std::vector<char>> SerializedFrameInput(
		std::span<AssDialogueBase const> visible, agi::vfr::Framerate const& fps) const;
	virtual SubtitleRenderMode GetRenderMode() const { return SubtitleRenderMode::CompatibilityFrameOnly; }
	virtual bool RenderOverlayClearsTarget() const { return false; }
	virtual bool SupportsOverlayDirtyRects() const { return false; }
	virtual bool RenderOverlay(SourceFrame const&, SubtitleOverlay&, double) { return false; }
	virtual void DrawSubtitles(VideoFrame &dst, double time)=0;
	virtual void Reinitialize() { }
};

namespace agi { class BackgroundRunner; }

struct SubtitleRenderEnvironment {
	agi::BackgroundRunner *background_runner = nullptr;
	std::shared_ptr<const TransientFontSet> transient_fonts;
	std::string preferred_provider;
};

struct SubtitlesProviderFactory {
	static std::unique_ptr<SubtitlesProvider> GetProvider(SubtitleRenderEnvironment const& env);
	static aegisub::provider_catalog::ProviderCatalog GetCatalog(std::string const& preferred_provider = {});
	static std::vector<std::string> GetClasses();
};
