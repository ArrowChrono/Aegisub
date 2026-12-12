// Copyright (c) 2009-2010, Niels Martin Hansen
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

/// @file audio_renderer.cpp
/// @brief Base classes for audio renderers (spectrum, waveform, ...)
/// @ingroup audio_ui

#include "audio_renderer.h"
#include "audio_display_analysis.h"
#include "audio_analysis_session.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/log.h>
#include <libaegisub/make_unique.h>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <wx/dc.h>

namespace {
	template<typename T>
	bool compare_and_set(T &var, const T new_value)
	{
		if (var == new_value) return false;
		var = new_value;
		return true;
	}
}

AudioRendererBitmapCacheBitmapFactory::AudioRendererBitmapCacheBitmapFactory(AudioRenderer *renderer)
: renderer(renderer), block_size(0)
{
	assert(renderer);
}

std::unique_ptr<wxBitmap> AudioRendererBitmapCacheBitmapFactory::ProduceBlock(int /* i */)
{
	std::unique_ptr<wxBitmap> ret = agi::make_unique<wxBitmap>(renderer->cache_bitmap_width, renderer->pixel_height);
	block_size = sizeof(wxBitmap) + static_cast<size_t>(ret->GetWidth()) * ret->GetHeight() * ((ret->GetDepth() + 7) / 8);
	return ret;
}

size_t AudioRendererBitmapCacheBitmapFactory::GetBlockSize() const
{
	assert(block_size);
	return block_size;
}

AudioRenderer::AudioRenderer()
{
	bitmaps.reserve(AudioStyle_MAX);
	for (int i = 0; i < AudioStyle_MAX; ++i)
		bitmaps.emplace_back(256, AudioRendererBitmapCacheBitmapFactory(this));

	// Make sure there's *some* values for those fields, and in the caches
	SetMillisecondsPerPixel(1);
	SetHeight(1);
}

void AudioRenderer::SetMillisecondsPerPixel(const double new_pixel_ms)
{
	if (compare_and_set(pixel_ms, new_pixel_ms))
	{
		if (renderer)
			renderer->SetMillisecondsPerPixel(pixel_ms);

		ResetBlockCount();
	}
}

void AudioRenderer::SetHeight(const int _pixel_height)
{
	if (compare_and_set(pixel_height, _pixel_height))
		Invalidate();
}

void AudioRenderer::SetAmplitudeScale(const float _amplitude_scale)
{
	if (compare_and_set(amplitude_scale, _amplitude_scale))
	{
		// A scaling of 0 or a negative scaling makes no sense
		assert(amplitude_scale > 0);
		if (renderer)
			renderer->SetAmplitudeScale(amplitude_scale);
		Invalidate();
	}
}

void AudioRenderer::SetRenderer(AudioRendererBitmapProvider *const _renderer)
{
	if (compare_and_set(renderer, _renderer))
	{
		Invalidate();

		if (renderer)
		{
			renderer->SetProvider(provider, analysis != nullptr);
			renderer->SetAmplitudeScale(amplitude_scale);
			renderer->SetMillisecondsPerPixel(pixel_ms);
		}
	}
}

void AudioRenderer::SetAudioProvider(agi::AudioProvider *const _provider) {
	if (compare_and_set(provider, _provider)) {
		decode_error_reported = false;
		Invalidate();

		if (renderer)
			renderer->SetProvider(provider, analysis != nullptr);

		ResetBlockCount();
	}
}

void AudioRenderer::SetCacheMaxSize(const size_t max_size)
{
	// Limit the bitmap cache sizes to 16 MB hard, to avoid the risk of exhausting
	// system bitmap object resources and similar. Experimenting shows that 16 MB
	// bitmap cache should be plenty even if working with a one hour audio clip.
	cache_bitmap_maxsize = std::min<size_t>(max_size/8, 0x1000000);
	// The renderer gets whatever is left.
	cache_renderer_maxsize = max_size - 4*cache_bitmap_maxsize;
	if (analysis)
		analysis->SetBudget(cache_renderer_maxsize);
}

void AudioRenderer::SetAnalysisSession(AudioAnalysisSession *session) {
	if (analysis == session) return;
	analysis = session;
	if (renderer) renderer->SetProvider(provider, analysis != nullptr);
	Invalidate();
	if (analysis) analysis->SetBudget(cache_renderer_maxsize);
}

void AudioRenderer::SetAnalysisViewport(int first, int count) {
	pending_bitmaps.erase(pending_bitmaps.begin(), pending_bitmaps.lower_bound(first / cache_bitmap_width));
	pending_bitmaps.erase(pending_bitmaps.upper_bound((first + count - 1) / cache_bitmap_width), pending_bitmaps.end());
}

bool AudioRenderer::PinFirstBitmap(int first) {
	auto block = analysis->TryAcquire(first, cache_bitmap_width, false);
	if (block.status != AudioAnalysisStatus::Ready)
		return block.status == AudioAnalysisStatus::Failed;
	pinned_first = first;
	pinned = std::move(block);
	return true;
}

void AudioRenderer::ReleaseFirstBitmap() {
	pinned_first = -1;
	pinned = {};
}

void AudioRenderer::ResetBlockCount()
{
	if (provider)
	{
		const size_t total_blocks = NumBlocks(provider->GetNumSamples());
		for (auto& bmp : bitmaps) bmp.SetBlockCount(total_blocks);
	}
}

size_t AudioRenderer::NumBlocks(const int64_t samples) const
{
	return GetAudioDisplayBlockCount(samples, provider->GetSampleRate(), pixel_ms, cache_bitmap_width);
}

wxBitmap const *AudioRenderer::GetCachedBitmap(const int i, const AudioRenderingStyle style)
{
	assert(provider);
	assert(renderer);

	AudioAnalysisBlock block;
	if (analysis && !bitmaps[style].Contains(i)) {
		int const first = i * cache_bitmap_width;
		block = first == pinned_first ? pinned : analysis->TryAcquire(first, cache_bitmap_width);
		if (block.error) std::rethrow_exception(block.error);
		if (block.status != AudioAnalysisStatus::Ready) {
			pending_bitmaps.insert(i);
			return nullptr;
		}
		pending_bitmaps.erase(i);
	}
	bool created = false;
	auto& bmp = bitmaps[style].Get(i, &created);
	if (created)
	{
		++bitmap_cache_misses;
		try {
			if (!bmp.IsOk()) {
				bitmaps[style].Discard(i);
				return nullptr;
			}
			if (analysis)
				renderer->RenderAnalysis(bmp, block, style);
			else if (!renderer->TryRender(bmp, i * cache_bitmap_width, style)) {
				bitmaps[style].Discard(i);
				needs_prefetch = true;
				return nullptr;
			}
		}
		catch (...) {
			// Keep other bitmaps and their pending preparation intact.
			bitmaps[style].Discard(i);
			throw;
		}
		needs_age = true;
		needs_prefetch = true;
	}
	else
		++bitmap_cache_hits;

	assert(bmp.IsOk());
	return &bmp;
}

int AudioRenderer::GetRenderReadyColumns(int64_t decoded_samples) const {
	if (!provider || !renderer)
		return 0;
	// The session checks the exact column dependencies, including FFT lookahead.
	if (analysis) decoded_samples = provider->GetNumSamples();
	return GetAudioDisplayRenderLength(0, std::numeric_limits<int>::max(), provider->GetNumSamples(), decoded_samples,
		provider->GetSampleRate(), pixel_ms, cache_bitmap_width, renderer->GetSampleLookahead(), renderer->GetSampleHop());
}

void AudioRenderer::Render(wxDC &dc, wxPoint origin, const int start, const int length, const AudioRenderingStyle style)
{
	assert(start >= 0);

	if (!provider) return;
	if (!renderer) return;
	if (length <= 0) return;

	const int render_length = std::clamp(GetRenderReadyColumns(provider->GetDecodedSamples()) - start, 0, length);
	const wxDCClipper clipper(dc, wxRect(origin, wxSize(length, pixel_height)));
	if (render_length > 0) {
		const int firstbitmap = start / cache_bitmap_width;
		const int lastbitmap = static_cast<int>((static_cast<int64_t>(start) + render_length - 1) / cache_bitmap_width);
		// Clip the final bitmap at the audio endpoint as well as the viewport.
		const wxDCClipper audio_clipper(dc, wxRect(origin, wxSize(render_length, pixel_height)));
		wxPoint bitmap_origin = origin;
		bitmap_origin.x -= start % cache_bitmap_width;
		for (int i = firstbitmap; i <= lastbitmap; ++i) {
			try {
				if (auto const *bitmap = GetCachedBitmap(i, style))
					dc.DrawBitmap(*bitmap, bitmap_origin);
				else
					renderer->RenderBlank(dc, wxRect(bitmap_origin, wxSize(cache_bitmap_width, pixel_height)), style);
			}
			catch (agi::AudioDecodeError const& error) {
				// Keep a failed tile out of the bitmap cache, but finish painting
				// the remaining audio and overlays. A later paint may retry it.
				renderer->RenderBlank(dc, wxRect(bitmap_origin, wxSize(cache_bitmap_width, pixel_height)), style);
				if (!decode_error_reported) {
					decode_error_reported = true;
					LOG_E("audio/renderer") << "Audio display read failed: " << error.GetMessage();
				}
			}
			bitmap_origin.x += cache_bitmap_width;
		}
	}

	if (render_length < length)
		renderer->RenderBlank(dc, wxRect(origin.x + render_length, origin.y, length - render_length, pixel_height), style);

	if (needs_age)
	{
		bitmaps[style].Age(cache_bitmap_maxsize);
		if (!analysis) renderer->AgeCache(cache_renderer_maxsize);
		needs_age = false;
	}

}

void AudioRenderer::Prefetch(int start, int length)
{
	if (analysis || !needs_prefetch || !provider || !renderer || start < 0 || length <= 0)
		return;
	needs_prefetch = false;
	// A partial paint still fills complete cache bitmaps. Start the margins
	// outside those bitmaps so the next scroll can consume whole blocks.
	int const first = start - start % cache_bitmap_width;
	int64_t const end = static_cast<int64_t>(start) + length + cache_bitmap_width - 1;
	int64_t const aligned_length = end - end % cache_bitmap_width - first;
	renderer->Prefetch(first, static_cast<int>(std::min<int64_t>(aligned_length, std::numeric_limits<int>::max())));
}

bool AudioRenderer::GetCacheMetrics(AudioRendererCacheMetrics &metrics) const
{
	if (!renderer) return false;
	if (analysis) {
		auto const s = analysis->Snapshot();
		metrics.content_kind = renderer->GetSampleLookahead() ? AudioRendererContentKind::Spectrum : AudioRendererContentKind::Waveform;
		metrics.generation = analysis->Epoch();
		metrics.source_cache_hits = s.hits;
		metrics.source_cache_misses = s.reads;
		metrics.visible_builds = s.transforms - s.prefetch_transforms;
		metrics.prefetch_builds = s.prefetch_transforms;
		metrics.prefetch_requests = s.prefetch_requests;
		metrics.prefetch_enabled = s.prefetch_enabled;
		metrics.stale_drops = s.cancellations;
		metrics.evictions = s.evictions;
		metrics.cache_entries = s.entries;
		metrics.cache_bytes = s.resident_bytes + s.index_bytes + s.scratch_bytes + s.borrowed_bytes + s.inflight_bytes;
		metrics.cache_budget_bytes = s.effective_budget;
	}
	else if (!renderer->GetCacheMetrics(metrics)) return false;
	metrics.bitmap_cache_hits = bitmap_cache_hits;
	metrics.bitmap_cache_misses = bitmap_cache_misses;
	return true;
}

void AudioRenderer::Invalidate()
{
	for (auto& bmp : bitmaps) bmp.Age(0);
	needs_age = false;
	needs_prefetch = false;
	pending_bitmaps.clear();
	ReleaseFirstBitmap();
	bitmap_cache_hits = 0;
	bitmap_cache_misses = 0;
}

void AudioRendererBitmapProvider::RenderAnalysis(wxBitmap&, AudioAnalysisBlock const&, AudioRenderingStyle) {
	throw std::logic_error("Renderer cannot consume analysis blocks");
}

void AudioRendererBitmapProvider::SetProvider(agi::AudioProvider *const _provider, bool shared)
{
	if (provider == _provider && shared_analysis == shared) return;
	provider = _provider;
	shared_analysis = shared;
	OnSetProvider();
}

void AudioRendererBitmapProvider::SetMillisecondsPerPixel(const double new_pixel_ms)
{
	if (compare_and_set(pixel_ms, new_pixel_ms))
		OnSetMillisecondsPerPixel();
}

void AudioRendererBitmapProvider::SetAmplitudeScale(const float _amplitude_scale)
{
	if (compare_and_set(amplitude_scale, _amplitude_scale))
		OnSetAmplitudeScale();
}
