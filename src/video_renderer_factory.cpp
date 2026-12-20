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

#include "video_renderer_factory.h"

#include "video_renderer_opengl.h"
#include "options.h"

#ifdef WITH_LIBPLACEBO
#include "video_renderer_placebo_gl.h"
#if defined(_WIN32)
#include "video_renderer_placebo_d3d11.h"
#endif
#endif

#include <libaegisub/exception.h>
#include <libaegisub/log.h>
#include <libaegisub/make_unique.h>

#include <cstdlib>

namespace {
VideoRendererBackendDecision SelectBackend(std::string_view option) {
#ifdef WITH_LIBPLACEBO
	constexpr bool available = true;
#else
	constexpr bool available = false;
#endif
#ifdef _WIN32
	auto const *override_backend = std::getenv("AEGISUB_LIBPLACEBO_BACKEND");
	return ResolveVideoRendererBackend(option, available, true, override_backend ? override_backend : "");
#else
	return ResolveVideoRendererBackend(option, available, false);
#endif
}
}

bool ConfiguredVideoRendererUsesNativeWindow() {
	return SelectBackend(OPT_GET("Video/Renderer/Backend")->GetString()).actual == VideoRendererBackend::PlaceboD3D11;
}

VideoRendererCreateResult CreateConfiguredVideoRenderer() {
	return CreateVideoRendererForOption(OPT_GET("Video/Renderer/Backend")->GetString());
}

VideoRendererCreateResult CreateVideoRendererForOption(std::string_view option_value) {
	auto const decision = SelectBackend(option_value);
	VideoRendererCreateResult result;
	result.requested = decision.requested;
	result.actual = decision.actual;
	result.fell_back = decision.fell_back;
	if (decision.fell_back)
		result.fallback_reason = "libplacebo support was not compiled into this build.";
#ifdef WITH_LIBPLACEBO
	try {
#ifdef _WIN32
		if (decision.actual == VideoRendererBackend::PlaceboD3D11)
			result.renderer = agi::make_unique<PlaceboRendererD3D11>();
#endif
		if (decision.actual == VideoRendererBackend::PlaceboOpenGL)
			result.renderer = agi::make_unique<PlaceboRendererGL>();
	}
	catch (agi::Exception const& err) {
		result.fell_back = true;
		result.actual = VideoRendererBackend::OpenGL;
		result.fallback_reason = err.GetMessage();
	}
#endif
	if (result.fell_back)
		LOG_W("video/out/placebo") << "Falling back to OpenGLVideoRenderer: " << result.fallback_reason;
	if (result.actual == VideoRendererBackend::OpenGL)
		result.renderer = agi::make_unique<OpenGLVideoRenderer>();
	return result;
}
