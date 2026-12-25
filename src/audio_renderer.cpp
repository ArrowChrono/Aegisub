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
#include "theme/refresh_counts.h"
#include "audio_display_analysis.h"
#include "audio_analysis_session.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/log.h>
#include <libaegisub/make_unique.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <array>
#include <compare>
#include <iterator>
#include <limits>
#include <list>
#include <map>
#include <stdexcept>
#include <wx/bitmap.h>
#include <wx/dc.h>
#include <wx/dcmemory.h>
#include <wx/image.h>
#ifdef __WXMSW__
#include <wx/msw/wrapwin.h>
#endif

namespace {
	template<typename T>
	bool compare_and_set(T &var, const T new_value)
	{
		if (var == new_value) return false;
		var = new_value;
		return true;
	}

	struct BitmapKey {
		double pixel_ms;
		int index;
		auto operator<=>(BitmapKey const&) const = default;
	};
}

// Only resident tiles need an index, independent of audio duration and zoom.
class AudioRenderer::BitmapCache {
	struct Tile {
		BitmapKey key;
		AudioRenderingStyle style;
		wxBitmap bitmap;
		size_t bytes;
	};
	using Tiles = std::list<Tile>;
	struct Style {
		std::map<BitmapKey, Tiles::iterator> index;
		size_t bytes = 0;
	};

	// Bound native handles even on very short panels. This still allows
	// four styles across an 8192-pixel view at 32 pixels per tile.
	static constexpr size_t max_tiles = 1024;
	Tiles lru;
	std::array<Style, AudioStyle_MAX> styles;
	size_t budget = 0;
	size_t bytes = 0;

	void Evict(Tiles::iterator tile) {
		auto& style = styles[tile->style];
		style.index.erase(tile->key);
		style.bytes -= tile->bytes;
		bytes -= tile->bytes;
		lru.erase(tile);
	}

public:
	static constexpr size_t max_style_bytes = 16U << 20;

	void SetBudget(size_t limit) {
		budget = limit;
		while (bytes > budget) {
			Evict(std::prev(lru.end()));
		}
	}

	void Clear() {
		while (!lru.empty()) {
			Evict(lru.begin());
		}
	}

	[[nodiscard]] bool Contains(BitmapKey key, AudioRenderingStyle style) const {
		return styles[style].index.contains(key);
	}

	wxBitmap Find(BitmapKey key, AudioRenderingStyle style) {
		auto& index = styles[style].index;
		auto it = index.find(key);
		if (it == index.end()) {
			return {};
		}
		lru.splice(lru.begin(), lru, it->second);
		return it->second->bitmap;
	}

	void Store(BitmapKey key, int last, AudioRenderingStyle style, wxBitmap const& bitmap) {
		auto const pixels = static_cast<size_t>(bitmap.GetWidth()) * bitmap.GetHeight();
		auto const cost = sizeof(wxBitmap) + (pixels * ((bitmap.GetDepth() + 7) / 8));
		if (cost > budget || cost > max_style_bytes) {
			return;
		}

		auto& cache = styles[style];
		while (bytes + cost > budget || cache.bytes + cost > max_style_bytes || lru.size() >= max_tiles) {
			auto victim = std::prev(lru.end());
			if (cache.bytes + cost > max_style_bytes) {
				while (victim->style != style) {
					--victim;
				}
			}
			// A scan wider than the cache must not evict the next hit before
			// it is drawn. Draw this miss once without retaining it instead.
			if (victim->style == style && victim->key.pixel_ms == key.pixel_ms &&
				victim->key.index > key.index && victim->key.index <= last) {
				return;
			}
			Evict(victim);
		}
		lru.push_front({.key = key, .style = style, .bitmap = bitmap, .bytes = cost});
		auto rollback = agi::make_scope_exit([this] { lru.pop_front(); });
		if (!cache.index.emplace(key, lru.begin()).second) {
			throw std::logic_error("Duplicate audio bitmap");
		}
		rollback.release();
		cache.bytes += cost;
		bytes += cost;
	}
};

AudioRenderer::AudioRenderer()
: bitmaps(agi::make_unique<BitmapCache>())
{
	SetMillisecondsPerPixel(1);
	SetHeight(1);
}

AudioRenderer::~AudioRenderer() = default;

void AudioRenderer::SetMillisecondsPerPixel(const double new_pixel_ms)
{
	if (compare_and_set(pixel_ms, new_pixel_ms))
	{
		if (renderer)
			renderer->SetMillisecondsPerPixel(pixel_ms);

		ResetPaintState();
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
	}
}

void AudioRenderer::SetCacheMaxSize(const size_t max_size, size_t upload_budget)
{
	// Pool the four shares so a single visible style can use idle space
	// without taking any memory from analysis or lifting the per-style cap.
	auto const bitmap_budget = AudioStyle_MAX * std::min(max_size / 8, BitmapCache::max_style_bytes);
	if (upload_budget > max_size - bitmap_budget) {
		throw std::invalid_argument("Audio upload budget exceeds the analysis share");
	}
	bitmaps->SetBudget(bitmap_budget);
	cache_renderer_maxsize = max_size - bitmap_budget - upload_budget;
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

bool AudioRenderer::TouchBitmap(int index, AudioRenderingStyle style) {
	return bitmaps->Find({.pixel_ms = pixel_ms, .index = index}, style).IsOk();
}

void AudioRenderer::DrawPixels(wxBitmap& bitmap, std::span<unsigned char> pixels) {
	auto const size = bitmap.GetSize();
	if (pixels.size() != static_cast<size_t>(size.x) * size.y * 3) {
		throw std::logic_error("Incorrect audio bitmap dimensions");
	}
	wxMemoryDC target(bitmap);
#ifdef __WXMSW__
	// A spectrum tile has DWORD-aligned scanlines. Upload top-down BGR
	// directly to the cached bitmap, keeping its device-compatible format.
	if (size.x % 4 == 0) {
		auto bgr = std::make_unique_for_overwrite<unsigned char[]>(pixels.size());
		for (size_t i = 0; i < pixels.size(); i += 3) {
			bgr[i] = pixels[i + 2];
			bgr[i + 1] = pixels[i + 1];
			bgr[i + 2] = pixels[i];
		}
		BITMAPINFO info{};
		auto& header = info.bmiHeader;
		header.biSize = sizeof(header);
		header.biWidth = size.x;
		header.biHeight = -size.y;
		header.biPlanes = 1;
		header.biBitCount = 24;
		header.biCompression = BI_RGB;
		if (SetDIBitsToDevice(static_cast<HDC>(target.GetHandle()), 0, 0, size.x, size.y,
			0, 0, 0, size.y, bgr.get(), &info, DIB_RGB_COLORS) == size.y) {
			return;
		}
	}
#endif
	wxImage image(size.x, size.y, pixels.data(), true);
	wxBitmap tile(image);
	target.DrawBitmap(tile, 0, 0);
}

bool AudioRenderer::PrepareBitmap(int index, AudioRenderingStyle style, std::span<unsigned char> pixels) {
	return GetCachedBitmap(index, index, style, true, pixels).IsOk() &&
		bitmaps->Contains({.pixel_ms = pixel_ms, .index = index}, style);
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

wxBitmap AudioRenderer::GetCachedBitmap(int i, int last, AudioRenderingStyle style, bool preparing, std::span<unsigned char> pixels) {
	assert(provider);
	assert(renderer);

	BitmapKey const key{.pixel_ms = pixel_ms, .index = i};
	if (auto bitmap = bitmaps->Find(key, style); bitmap.IsOk()) {
		++bitmap_cache_hits;
		return bitmap;
	}

	int const first = i * cache_bitmap_width;
	AudioAnalysisBlock block;
	if (analysis != nullptr && pixels.empty()) {
		block = first == pinned_first ? pinned : analysis->TryAcquire(first, cache_bitmap_width, !preparing);
		// Leave failures and missing-block bookkeeping to the actual paint.
		if (preparing && block.status != AudioAnalysisStatus::Ready) return {};
		if (block.error) std::rethrow_exception(block.error);
		if (block.status != AudioAnalysisStatus::Ready) {
			pending_bitmaps.insert(i);
			return {};
		}
		// Only the completion callback can retire a pending repaint. Another
		// style in this tile may still be blank even if this segment is ready.
	}

	++bitmap_cache_misses;
	wxBitmap bmp(cache_bitmap_width, pixel_height);
	if (!bmp.IsOk()) {
		return {};
	}
	if (!pixels.empty()) {
		DrawPixels(bmp, pixels);
	}
	else if (analysis != nullptr) {
		renderer->RenderAnalysis(bmp, block, style);
	}
	else if (!renderer->TryRender(bmp, first, style)) {
		needs_prefetch = true;
		return {};
	}

	bitmaps->Store(key, last, style, bmp);
	needs_age = !analysis;
	needs_prefetch = true;
	return bmp;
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
				if (auto bitmap = GetCachedBitmap(i, lastbitmap, style); bitmap.IsOk())
					dc.DrawBitmap(bitmap, bitmap_origin);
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

	if (needs_age) {
		renderer->AgeCache(cache_renderer_maxsize);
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

void AudioRenderer::ResetPaintState() {
	needs_age = false;
	needs_prefetch = false;
	pending_bitmaps.clear();
	ReleaseFirstBitmap();
}

void AudioRenderer::Invalidate() {
	if (auto *probe = aegisub::theme::refresh_probe) ++probe->audio_cache;
	bitmaps->Clear();
	ResetPaintState();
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
