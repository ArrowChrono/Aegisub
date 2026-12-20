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

#include "video_renderer_placebo_gl.h"

#include "video_render_opengl_proc_loader.h"
#include "legacy_gl_draw.h"
#include "subtitle_overlay.h"
#include "video_renderer_error.h"
#include "video_renderer_placebo_common.h"
#include "video_renderer_placebo_runtime.h"

#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>

#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

#ifdef HAVE_OPENGL_GL_H
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#else
#include <GL/gl.h>
#include <GL/glext.h>
#endif

namespace {
using namespace placebo_renderer;

template <typename Proc>
Proc LoadOptionalProc(char const *name, char const *fallback_name = nullptr) {
	if (auto *proc = opengl::GetProcAddress(name))
		return reinterpret_cast<Proc>(proc);
	if (fallback_name) {
		if (auto *proc = opengl::GetProcAddress(fallback_name))
			return reinterpret_cast<Proc>(proc);
	}
	return nullptr;
}

void ThrowGlRenderError(char const* operation, GLenum err) {
	if (agi::log::log)
		LOG_E(kPlaceboLogTag) << operation << " failed with error code " << err;
	throw VideoOutRenderException(operation, err);
}

void CheckGlRenderError(char const* operation) {
	if (GLenum err = glGetError())
		ThrowGlRenderError(operation, err);
}

}

struct PlaceboRendererGL::Functions {
	PFNGLACTIVETEXTUREPROC ActiveTexture = nullptr;
	PFNGLBINDBUFFERPROC BindBuffer = nullptr;
	PFNGLUSEPROGRAMPROC UseProgram = nullptr;
	PFNGLBINDFRAMEBUFFERPROC BindFramebuffer = nullptr;
	PFNGLBINDVERTEXARRAYPROC BindVertexArray = nullptr;
	PFNGLDELETEFRAMEBUFFERSPROC DeleteFramebuffers = nullptr;
	PFNGLGENFRAMEBUFFERSPROC GenFramebuffers = nullptr;
	PFNGLFRAMEBUFFERTEXTURE2DPROC FramebufferTexture2D = nullptr;
	PFNGLCHECKFRAMEBUFFERSTATUSPROC CheckFramebufferStatus = nullptr;
};

PlaceboRendererGL::PlaceboRendererGL() {
	try {
		EnsureInitialized();
	}
	catch (...) {
		DestroyResources();
		throw;
	}
}

PlaceboRendererGL::~PlaceboRendererGL() {
	DestroyResources();
}

void PlaceboRendererGL::EnsureInitialized() {
	if (renderer)
		return;

	try {
		placebo::runtime::EnsureLoaded();
		api = &placebo::runtime::GetApi();
		if (!api->HasOpenGL()) throw VideoOutInitException("The loaded libplacebo runtime does not provide the OpenGL backend.");

		struct pl_log_params log_params = {};
		log_params.log_cb = &PlaceboLogCallback;
		log_params.log_level = PL_LOG_INFO;
		log = api->log_create(PL_API_VER, &log_params);
		if (!log)
			throw VideoOutInitException("Failed to create libplacebo log.");

		opengl = api->opengl_create(log, nullptr);
		if (!opengl)
			throw VideoOutInitException("Failed to create libplacebo OpenGL context wrapper.");

		renderer = api->renderer_create(log, opengl->gpu);
		if (!renderer)
			throw VideoOutInitException("Failed to create libplacebo renderer.");
		prepared = std::make_unique<PreparedFrame>(*api, opengl->gpu);

		functions = std::make_unique<Functions>();
		functions->ActiveTexture = LoadOptionalProc<PFNGLACTIVETEXTUREPROC>("glActiveTexture");
		functions->BindBuffer = LoadOptionalProc<PFNGLBINDBUFFERPROC>("glBindBuffer");
		functions->UseProgram = LoadOptionalProc<PFNGLUSEPROGRAMPROC>("glUseProgram");
		functions->BindFramebuffer = LoadOptionalProc<PFNGLBINDFRAMEBUFFERPROC>("glBindFramebuffer", "glBindFramebufferEXT");
		functions->BindVertexArray = LoadOptionalProc<PFNGLBINDVERTEXARRAYPROC>("glBindVertexArray");
		functions->DeleteFramebuffers = LoadOptionalProc<PFNGLDELETEFRAMEBUFFERSPROC>("glDeleteFramebuffers", "glDeleteFramebuffersEXT");
		functions->GenFramebuffers = LoadOptionalProc<PFNGLGENFRAMEBUFFERSPROC>("glGenFramebuffers", "glGenFramebuffersEXT");
		functions->FramebufferTexture2D = LoadOptionalProc<PFNGLFRAMEBUFFERTEXTURE2DPROC>("glFramebufferTexture2D", "glFramebufferTexture2DEXT");
		functions->CheckFramebufferStatus = LoadOptionalProc<PFNGLCHECKFRAMEBUFFERSTATUSPROC>("glCheckFramebufferStatus", "glCheckFramebufferStatusEXT");

		LogInfo("Activated libplacebo video renderer using "
			+ placebo::runtime::GetLoadedLibrary()
			+ " (runtime " + placebo::runtime::GetLoadedVersion()
			+ ", fix " + std::to_string(placebo::runtime::GetLoadedFixVersion()) + ")");
	}
	catch (...) {
		DestroyResources();
		throw;
	}
}

void PlaceboRendererGL::DestroyMappedAVFrame() noexcept {
	if (api && opengl && mapped_avframe && api->unmap_avframe)
		api->unmap_avframe(opengl->gpu, mapped_avframe.get());
	mapped_avframe.reset();
}

void PlaceboRendererGL::DestroyAVFrameTextures() noexcept {
	for (auto& texture : image_avframe_textures) {
		if (api && opengl && texture)
			api->tex_destroy(opengl->gpu, &texture);
		texture = nullptr;
	}
	image_avframe_texture_estimated_bytes = 0;
}

void PlaceboRendererGL::DestroyImageResources() noexcept {
	if (prepared)
		prepared->Reset();
	DestroyMappedAVFrame();
	DestroyAVFrameTextures();
}

void PlaceboRendererGL::DestroyTargetResources() noexcept {
	if (api && opengl && target_texture)
		api->tex_destroy(opengl->gpu, &target_texture);
	target_texture = nullptr;
	if (functions && functions->DeleteFramebuffers && target_render_framebuffer) {
		auto framebuffer = static_cast<GLuint>(target_render_framebuffer);
		functions->DeleteFramebuffers(1, &framebuffer);
	}
	target_render_framebuffer = 0;
	if (target_gl_texture) {
		auto texture = static_cast<GLuint>(target_gl_texture);
		glDeleteTextures(1, &texture);
	}
	target_gl_texture = 0;
	target_width = 0;
	target_height = 0;
	target_framebuffer = 0;
	target_texture_estimated_bytes = 0;
}

void PlaceboRendererGL::DestroyResources() noexcept {
	DestroyTargetResources();
	prepared.reset();
	DestroyMappedAVFrame();
	DestroyAVFrameTextures();

	if (api && renderer)
		api->renderer_destroy(&renderer);
	renderer = nullptr;

	if (api && opengl)
		api->opengl_destroy(&opengl);
	opengl = nullptr;

	if (api && log)
		api->log_destroy(&log);
	log = nullptr;

	functions.reset();
	api = nullptr;
}

void PlaceboRendererGL::Reset() {
	DestroyResources();
}

void PlaceboRendererGL::RecreateTargetTexture(int canvas_width, int canvas_height) {
	GLint framebuffer = 0;
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
	auto const framebuffer_id = static_cast<unsigned int>(framebuffer);
	if (target_texture
		&& target_width == canvas_width
		&& target_height == canvas_height) {
		target_framebuffer = framebuffer_id;
		return;
	}

	DestroyTargetResources();
	target_framebuffer = framebuffer_id;

	// Render libplacebo into our own RGBA texture, then present it using the
	// same fixed-function textured quad path as the legacy OpenGL renderer.
	if (!functions
		|| !functions->BindFramebuffer
		|| !functions->DeleteFramebuffers
		|| !functions->GenFramebuffers
		|| !functions->FramebufferTexture2D
		|| !functions->CheckFramebufferStatus)
		throw VideoOutInitException("OpenGL framebuffer objects are required for libplacebo offscreen rendering.");

	GLuint texture = 0;
	GLuint framebuffer_object = 0;
	auto cleanup = agi::make_scope_exit([&] {
		if (framebuffer_object)
			functions->DeleteFramebuffers(1, &framebuffer_object);
		if (texture)
			glDeleteTextures(1, &texture);
	});

	GLint previous_framebuffer = 0;
	GLint previous_draw_buffer = GL_BACK;
	glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer);
	glGetIntegerv(GL_DRAW_BUFFER, &previous_draw_buffer);
	auto restore_framebuffer = agi::make_scope_exit([&] {
		functions->BindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previous_framebuffer));
		glDrawBuffer(static_cast<GLenum>(previous_draw_buffer));
	});

	glGenTextures(1, &texture);
	CheckGlRenderError("glGenTextures");
	glBindTexture(GL_TEXTURE_2D, texture);
	CheckGlRenderError("glBindTexture");
	auto restore_texture = agi::make_scope_exit([] { glBindTexture(GL_TEXTURE_2D, 0); });
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	CheckGlRenderError("glTexParameteri(GL_TEXTURE_MIN_FILTER)");
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	CheckGlRenderError("glTexParameteri(GL_TEXTURE_MAG_FILTER)");
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	CheckGlRenderError("glTexParameteri(GL_TEXTURE_WRAP_S)");
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	CheckGlRenderError("glTexParameteri(GL_TEXTURE_WRAP_T)");
	glTexImage2D(
		GL_TEXTURE_2D,
		0,
		GL_RGBA8,
		canvas_width,
		canvas_height,
		0,
		GL_RGBA,
		GL_UNSIGNED_BYTE,
		nullptr);
	CheckGlRenderError("glTexImage2D");

	functions->GenFramebuffers(1, &framebuffer_object);
	CheckGlRenderError("glGenFramebuffers");
	functions->BindFramebuffer(GL_FRAMEBUFFER, framebuffer_object);
	CheckGlRenderError("glBindFramebuffer");
	functions->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
	CheckGlRenderError("glFramebufferTexture2D");
	if (functions->CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
		throw VideoOutInitException("Failed to create libplacebo offscreen render framebuffer.");

	struct pl_opengl_wrap_params params = {};
	params.texture = texture;
	params.framebuffer = framebuffer_object;
	params.width = canvas_width;
	params.height = canvas_height;
	params.target = GL_TEXTURE_2D;
	params.iformat = GL_RGBA8;
	target_texture = api->opengl_wrap(opengl->gpu, &params);
	if (!target_texture)
		throw VideoOutInitException("Failed to wrap the offscreen OpenGL texture for libplacebo rendering.");

	target_gl_texture = texture;
	target_render_framebuffer = framebuffer_object;
	target_width = canvas_width;
	target_height = canvas_height;
	target_texture_estimated_bytes = static_cast<size_t>(canvas_width) * static_cast<size_t>(canvas_height) * 4;
	texture = 0;
	framebuffer_object = 0;
}

void PlaceboRendererGL::UploadFrame(SourceFrame const& frame) {
	if (!frame.IsValid()) {
		DestroyImageResources();
		return;
	}

	EnsureInitialized();
	if (mapped_avframe) {
		prepared->Reset();
		DestroyMappedAVFrame();
	}
	legacy_gl::ResetPixelStoreState();
	auto restore_pixel_store = agi::make_scope_exit([] { legacy_gl::ResetPixelStoreState(); });

	if (frame.output_mode == SourceFrameOutputMode::Native
		&& frame.native_payload_kind == SourceFrameNativePayloadKind::FFmpegAVFrame
		&& frame.native_payload
		&& api->map_avframe
		&& api->unmap_avframe) {
		auto mapped = std::make_unique<pl_frame>();
		bool mapped_ok = api->map_avframe(opengl->gpu, mapped.get(), image_avframe_textures.data(), frame.native_payload);
		if (mapped_ok) {
			mapped_avframe = std::move(mapped);
			auto rollback = agi::make_scope_exit([this] { DestroyImageResources(); });
			image_avframe_texture_estimated_bytes = 0;
			for (auto texture : image_avframe_textures) {
				if (texture)
					image_avframe_texture_estimated_bytes += static_cast<size_t>(texture->params.w) * static_cast<size_t>(texture->params.h) * 4;
			}
			prepared->UseMapped(frame, *mapped_avframe);
			rollback.release();
			return;
		}
	}
	DestroyAVFrameTextures();

	prepared->Upload(frame);
}

size_t PlaceboRendererGL::EstimateTextureBytes() const noexcept {
	return target_texture_estimated_bytes + image_avframe_texture_estimated_bytes + (prepared ? prepared->TextureBytes() : 0);
}

void PlaceboRendererGL::UploadOverlay(SubtitleOverlay const*) {
}

void PlaceboRendererGL::Render(RenderViewport const& viewport, int canvas_width, int canvas_height) {
	if (!prepared || !prepared->HasFrame() || viewport.width <= 0 || viewport.height <= 0)
		return;

	EnsureInitialized();
	RecreateTargetTexture(canvas_width, canvas_height);

	GLint output_draw_buffer = GL_BACK;
	glGetIntegerv(GL_DRAW_BUFFER, &output_draw_buffer);
	auto restore_output_framebuffer = agi::make_scope_exit([&] {
		if (functions && functions->BindFramebuffer) {
			functions->BindFramebuffer(GL_FRAMEBUFFER, target_framebuffer);
			glDrawBuffer(static_cast<GLenum>(output_draw_buffer));
		}
		legacy_gl::ResetCompatibilityState();
	});

	if (functions && functions->BindFramebuffer) {
		functions->BindFramebuffer(GL_FRAMEBUFFER, target_render_framebuffer);
		CheckGlRenderError("glBindFramebuffer");
		glDrawBuffer(GL_COLOR_ATTACHMENT0);
		CheckGlRenderError("glDrawBuffer");
	}
	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_STENCIL_TEST);
	glDisable(GL_CULL_FACE);
	glDisable(GL_BLEND);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
	glClearStencil(0);
	glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

	prepared->Render(renderer, target_texture, true, viewport, canvas_width, canvas_height);

	if (functions && functions->BindFramebuffer) {
		functions->BindFramebuffer(GL_FRAMEBUFFER, target_framebuffer);
		CheckGlRenderError("glBindFramebuffer");
		glDrawBuffer(static_cast<GLenum>(output_draw_buffer));
		CheckGlRenderError("glDrawBuffer");
	}
	legacy_gl::ResetCompatibilityState();

	glDisable(GL_SCISSOR_TEST);
	glDisable(GL_STENCIL_TEST);
	glDisable(GL_CULL_FACE);
	glDisable(GL_BLEND);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	glViewport(0, 0, canvas_width, canvas_height);
	glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
	glClearStencil(0);
	glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
	legacy_gl::DrawTexturedQuad(target_gl_texture, canvas_width, canvas_height);
	if (GLenum err = glGetError())
		ThrowGlRenderError("legacy_gl::DrawTexturedQuad", err);
}
