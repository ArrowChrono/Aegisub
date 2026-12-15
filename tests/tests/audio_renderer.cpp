#include <main.h>
#include <spectrum_test_signal.h>

#include "../../src/audio_analysis_session.h"
#include "../../src/audio_colorscheme.h"
#include "../../src/audio_display_source.h"
#include "../../src/audio_renderer.h"
#include "../../src/audio_renderer_spectrum.h"
#include "../../src/audio_renderer_waveform.h"
#include "../../src/audio_waveform_summary_cache.h"
#include "../../src/options.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/log.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <future>
#include <memory>
#include <numbers>
#include <semaphore>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <wx/dcmemory.h>
#include <wx/image.h>
#include <wx/init.h>

namespace {
class PartiallyFailingAudioProvider final : public agi::AudioProvider {
	public:
	mutable std::array<int, 3> reads{};
	bool fail_middle = true;
	bool unexpected_error = false;

	PartiallyFailingAudioProvider() {
		channels = 1;
		num_samples = 96;
		decoded_samples = num_samples;
		sample_rate = 1000;
		bytes_per_sample = sizeof(int16_t);
		float_samples = false;
	}

	void FillBuffer(void *buffer, int64_t start, int64_t count) const override {
		++reads.at(static_cast<size_t>(start / 32));
		auto *samples = static_cast<int16_t *>(buffer);
		std::fill_n(samples, static_cast<size_t>(count / 2), int16_t{32767});
		if (unexpected_error)
			throw std::runtime_error("unexpected renderer failure");
		if (fail_middle && start < 64 && start + count > 32)
			throw agi::AudioDecodeError("persistent middle block failure");
		for (int64_t i = 0; i < count; ++i)
			samples[i] = static_cast<int16_t>((1 + (start + i) / 32) * 8192);
	}
};

// Real checked display reads and waveform summaries feed a small, deterministic
// bitmap provider, so the renderer's failed-cache rollback is visible in pixels.
class SummaryBitmapProvider final : public AudioRendererBitmapProvider {
	std::unique_ptr<AudioDisplaySource> source;
	AudioWaveformSummaryCache summaries;

	void OnSetProvider() override {
		summaries.SetSource(nullptr);
		source = CreateInt16MonoAudioDisplaySource(provider);
		summaries.SetSource(source.get());
	}

	void OnSetMillisecondsPerPixel() override {
		summaries.SetMillisecondsPerPixel(pixel_ms);
	}

	public:
	void Render(wxBitmap& bitmap, int start, AudioRenderingStyle) override {
		wxMemoryDC dc(bitmap);
		dc.SetBackground(wxBrush(wxColour(255, 0, 255)));
		dc.Clear();
		auto block = summaries.Get(static_cast<size_t>(start / 32));
		if (!block || !block->has_exact_pcm16)
			throw std::runtime_error("missing waveform summary");
		for (int x = 0; x < bitmap.GetWidth(); ++x) {
			auto const value = static_cast<unsigned char>(block->pcm16_summaries[x].peak_max / 128);
			dc.SetPen(wxPen(wxColour(value, value, value)));
			dc.DrawLine(x, 0, x, bitmap.GetHeight());
		}
	}

	void RenderBlank(wxDC& dc, wxRect const& rect, AudioRenderingStyle) override {
		dc.SetPen(*wxTRANSPARENT_PEN);
		dc.SetBrush(*wxBLACK_BRUSH);
		dc.DrawRectangle(rect);
	}

	void AgeCache(size_t max_size) override { summaries.Age(max_size); }

	bool HasSummary(size_t block) { return !!summaries.GetIfReady(block); }
};

class AudioRendererBitmapTest : public testing::Test {
	struct Tiles final : AudioRendererBitmapProvider {
		int builds = 0;
		void Render(wxBitmap& bitmap, int start, AudioRenderingStyle style) override {
			++builds;
			wxMemoryDC dc(bitmap);
			dc.SetBackground(wxBrush(wxColour(1 + start / 32 % 251, 10 + style, 0)));
			dc.Clear();
		}
		void RenderBlank(wxDC&, wxRect const&, AudioRenderingStyle) override {
			ADD_FAILURE() << "Unexpected blank in fully decoded audio";
		}
	} tiles;
	wxInitializer wx;
	static constexpr int height = 480;
	std::unique_ptr<agi::AudioProvider> source = agi::CreateDummyAudioProvider("dummy-audio:", nullptr);

protected:
	AudioRenderer renderer;

	void SetUp() override {
		ASSERT_TRUE(wx.IsOk());
		ASSERT_TRUE(source);
		renderer.SetAudioProvider(source.get());
		renderer.SetRenderer(&tiles);
		renderer.SetHeight(height);
		renderer.SetMillisecondsPerPixel(20.0);
		renderer.SetCacheMaxSize(48 * 1024 * 1024);
	}

	int Paint(int start, int width, AudioRenderingStyle style = AudioStyle_Normal) {
		wxBitmap output(width, height, 24);
		tiles.builds = 0;
		{
			wxMemoryDC dc(output);
			renderer.Render(dc, wxPoint(0, 0), start, width, style);
		}
		auto const image = output.ConvertToImage();
		for (int x = 0; x < width; ++x) {
			if (image.GetRed(x, 0) != 1 + (start + x) / 32 % 251 || image.GetGreen(x, 0) != 10 + style) {
				ADD_FAILURE() << "Incorrect bitmap at column " << start + x << " for style " << style;
				break;
			}
		}
		return tiles.builds;
	}

	void LimitToTiles(size_t count) {
		wxBitmap tile(32, height);
		// Allow room for bookkeeping, but not for another tile. Half goes to analysis.
		auto const bytes = 32 * height * ((tile.GetDepth() + 7) / 8);
		renderer.SetCacheMaxSize(2 * (count * bytes + 1024));
	}
};

TEST_F(AudioRendererBitmapTest, reuses_wide_view_on_forward_and_reverse_scroll) {
	EXPECT_EQ(120, Paint(0, 3840));
	EXPECT_EQ(2, Paint(64, 3840));
	EXPECT_EQ(0, Paint(0, 3840));
	EXPECT_EQ(0, Paint(1, 3840));
}

TEST_F(AudioRendererBitmapTest, oversized_repaint_reuses_resident_tiles_before_eviction) {
	LimitToTiles(2);
	EXPECT_EQ(4, Paint(0, 128));
	EXPECT_EQ(2, Paint(0, 128));
	EXPECT_EQ(2, Paint(32, 128));
	EXPECT_EQ(3, Paint(0, 128)); // The rightmost cached tile just left the viewport.
}

TEST_F(AudioRendererBitmapTest, styles_share_the_limit_and_shrinking_reclaims_idle_tiles) {
	LimitToTiles(2);
	EXPECT_EQ(1, Paint(0, 32));
	EXPECT_EQ(1, Paint(0, 32, AudioStyle_Selected));
	EXPECT_EQ(0, Paint(0, 32));
	EXPECT_EQ(1, Paint(32, 32, AudioStyle_Primary));
	EXPECT_EQ(0, Paint(0, 32));
	EXPECT_EQ(1, Paint(0, 32, AudioStyle_Selected));
	LimitToTiles(1);
	EXPECT_EQ(0, Paint(0, 32, AudioStyle_Selected));
	EXPECT_EQ(1, Paint(0, 32));
	renderer.SetCacheMaxSize(0);
	EXPECT_EQ(1, Paint(0, 32));
	EXPECT_EQ(1, Paint(0, 32));
}

TEST_F(AudioRendererBitmapTest, distinguishes_zoom_levels_across_the_slider_range) {
	// Slider levels -30, 0 and +50, followed by further wheel zooms.
	for (double pixel_ms : {2000.0, 20.0, 2000.0 / 1350, 2000.0 / 1375, 1.0}) {
		renderer.SetMillisecondsPerPixel(pixel_ms);
		EXPECT_EQ(2, Paint(4095, 32));
		EXPECT_EQ(0, Paint(4095, 32));
	}
	EXPECT_EQ(1, Paint(8'999'968, 32));
	EXPECT_EQ(0, Paint(8'999'968, 32));
}

TEST_F(AudioRendererBitmapTest, reuses_resident_tiles_on_zoom_return_by_style) {
	LimitToTiles(6);
	EXPECT_EQ(2, Paint(0, 64));
	renderer.SetMillisecondsPerPixel(40);
	EXPECT_EQ(2, Paint(0, 64));
	EXPECT_EQ(1, Paint(0, 32, AudioStyle_Selected));
	renderer.SetMillisecondsPerPixel(100);
	EXPECT_EQ(1, Paint(0, 32));
	renderer.SetMillisecondsPerPixel(40);
	EXPECT_EQ(0, Paint(0, 64));
	EXPECT_EQ(0, Paint(0, 32, AudioStyle_Selected));
	renderer.SetMillisecondsPerPixel(20);
	EXPECT_EQ(0, Paint(0, 64));
}

TEST_F(AudioRendererBitmapTest, other_zooms_share_the_budget_without_protecting_unrelated_columns) {
	LimitToTiles(2);
	EXPECT_EQ(2, Paint(32, 64));
	renderer.SetMillisecondsPerPixel(40);
	// Tile 1 at 20 ms is not a future hit in this scan of tiles 0 and 1.
	EXPECT_EQ(2, Paint(0, 64));
	EXPECT_EQ(0, Paint(0, 64));
	renderer.SetMillisecondsPerPixel(20);
	EXPECT_EQ(2, Paint(32, 64));
	EXPECT_EQ(0, Paint(32, 64));
}

TEST_F(AudioRendererBitmapTest, source_and_display_changes_invalidate_inactive_zooms) {
	auto replacement = agi::CreateDummyAudioProvider("dummy-audio:", nullptr);
	ASSERT_TRUE(replacement);
	renderer.SetMillisecondsPerPixel(40);
	EXPECT_EQ(1, Paint(0, 32));
	auto check = [&](auto change) {
		renderer.SetMillisecondsPerPixel(20);
		change();
		renderer.SetMillisecondsPerPixel(40);
		EXPECT_EQ(1, Paint(0, 32));
		EXPECT_EQ(0, Paint(0, 32));
	};
	check([&] { renderer.SetAudioProvider(replacement.get()); });
	check([&] { renderer.SetAmplitudeScale(2.0F); });
	check([&] { renderer.SetHeight(240); });
	check([&] { renderer.Invalidate(); });
}

class RendererLogCapture final : public agi::log::Emitter {
	public:
	std::vector<std::string> messages;

	void log(agi::log::SinkMessage const& message) override {
		if (std::string_view(message.section) == "audio/renderer")
			messages.push_back(message.message);
	}
};

class AudioRendererFailureTest : public testing::Test {
	wxInitializer wx;
	RendererLogCapture *log_capture = nullptr;

	protected:
	PartiallyFailingAudioProvider source;
	SummaryBitmapProvider bitmap_provider;
	AudioRenderer renderer;

	void SetUp() override {
		ASSERT_TRUE(wx.IsOk());
		auto capture = std::make_unique<RendererLogCapture>();
		log_capture = capture.get();
		agi::log::log->Subscribe(std::move(capture));
		renderer.SetAudioProvider(&source);
		renderer.SetRenderer(&bitmap_provider);
		renderer.SetHeight(8);
		renderer.SetCacheMaxSize(4 * 1024 * 1024);
	}

	void TearDown() override {
		if (log_capture)
			agi::log::log->Unsubscribe(log_capture);
	}

	wxImage Paint(AudioRenderingStyle style = AudioStyle_Normal) {
		wxBitmap output(96, 8, 24);
		{
			wxMemoryDC dc(output);
			dc.SetBackground(wxBrush(wxColour(0, 255, 255)));
			dc.Clear();
			renderer.Render(dc, wxPoint(0, 0), 0, 96, style);
		}
		return output.ConvertToImage();
	}

	void ExpectColumns(wxImage const& image, int first, int last, unsigned char value) {
		ASSERT_TRUE(image.IsOk());
		for (int x = first; x < last; ++x) {
			SCOPED_TRACE(x);
			EXPECT_EQ(value, image.GetRed(x, 4));
			EXPECT_EQ(value, image.GetGreen(x, 4));
			EXPECT_EQ(value, image.GetBlue(x, 4));
		}
	}

	std::vector<std::string> const& ErrorMessages() const { return log_capture->messages; }
};
}

namespace {
class SpectrumRendererTest : public testing::Test {
	wxInitializer wx;
	std::string const gray = R"({"Hue Offset":0.0,"Hue Scale":0.0,"Saturation Offset":0.0,
		"Saturation Scale":0.0,"Lightness Offset":0.0,"Lightness Scale":255.0})";
	std::string const defaults = R"({"Audio":{"Display":{"Waveform Style":1}},"Colour":{"Schemes":{"Gray":{"Normal":)" + gray
		+ R"(,"Inactive":)" + gray + R"(,"Selection":)" + gray + R"(,"Primary":)" + gray + "}}}}";
	agi::Options options{"", {defaults.data(), defaults.size()}, agi::Options::FLUSH_SKIP};
	agi::Options *previous = config::opt;

	void SetUp() override {
		ASSERT_TRUE(wx.IsOk());
		config::opt = &options;
	}
	void TearDown() override { config::opt = previous; }
};
}

TEST_F(SpectrumRendererTest, pending_analysis_never_populates_a_bitmap_or_reads_on_the_paint_thread) {
	struct GatedProvider final : agi::AudioProvider {
		std::thread::id ui = std::this_thread::get_id();
		mutable std::binary_semaphore reading{0}, resume{0};
		mutable std::atomic<int> reads{0}, ui_reads{0};
		GatedProvider() {
			channels = 1;
			sample_rate = 48000;
			num_samples = 48000;
			decoded_samples = num_samples;
			bytes_per_sample = sizeof(int16_t);
			float_samples = false;
		}
		void FillBuffer(void *buffer, int64_t, int64_t count) const override {
			if (std::this_thread::get_id() == ui) ++ui_reads;
			if (++reads == 1) {
				reading.release();
				if (!resume.try_acquire_for(std::chrono::seconds(3))) throw std::runtime_error("paint blocked on read");
			}
			std::fill_n(static_cast<int16_t *>(buffer), count, int16_t{8192});
		}
	} source;
	std::binary_semaphore ready{0};
	AudioAnalysisSession session(source, 1);
	AudioSpectrumRenderer spectrum("Gray");
	spectrum.SetResolution(9, 6);
	AudioRenderer renderer;
	renderer.SetAudioProvider(&source);
	renderer.SetRenderer(&spectrum);
	renderer.SetHeight(32);
	renderer.SetAmplitudeScale(1.f);
	renderer.SetCacheMaxSize(4 * 1024 * 1024);
	renderer.SetMillisecondsPerPixel(1.0);
	auto paint = [&](AudioRenderingStyle style) {
		wxBitmap bitmap(32, 32, 24);
		{
			wxMemoryDC dc(bitmap);
			renderer.Render(dc, wxPoint(0, 0), 0, 32, style);
		}
		return bitmap.ConvertToImage().GetRed(0, 31);
	};
	session.Submit({.count = 32, .pixel_ms = 1, .spectrum = true}, [&](auto, int, int) { ready.release(); });
	bool const started = source.reading.try_acquire_for(std::chrono::seconds(2));
	renderer.SetAnalysisSession(&session);
	auto const cold = paint(AudioStyle_Normal);
	source.resume.release();
	ASSERT_TRUE(started);
	ASSERT_TRUE(ready.try_acquire_for(std::chrono::seconds(2)));
	EXPECT_EQ(0, cold);
	auto const reads = source.reads.load();
	// A selection can split a tile. A late hit in the second style must not
	// cancel the repaint still owed to the first style.
	EXPECT_GT(paint(AudioStyle_Selected), 0);
	EXPECT_TRUE(renderer.ConsumePending(0));
	EXPECT_GT(paint(AudioStyle_Normal), 0);
	EXPECT_FALSE(renderer.ConsumePending(0));
	EXPECT_EQ(reads, source.reads.load());
	EXPECT_EQ(0, source.ui_reads.load());
}

TEST_F(SpectrumRendererTest, ready_spectrum_matches_fractional_zoom_and_all_styles_through_eof) {
	spectrum_test::ToneProvider source(spectrum_test::signals[0]);
	std::binary_semaphore ready{0};
	AudioAnalysisSession session(source, 1);
	// A 60-sample column stays within a single 64-sample hop. Column 17
	// contains the four remaining samples. The rest of the bitmap is blank.
	session.Submit({.count = 32, .pixel_ms = 1.25, .spectrum = true, .format = AudioSpectrumInputFormat::Float32,
		.mix = AudioSpectrumMonoMixMode::PerBinAveragePower, .zoom_factor = 1600}, [&](auto, int, int) { ready.release(); });
	ASSERT_TRUE(ready.try_acquire_for(std::chrono::seconds(2)));
	auto const columns = session.TryAcquire(0, 32);
	ASSERT_TRUE(columns.power[17]);
	ASSERT_FALSE(columns.power[18]);
	// Keep styles distinguishable even with the fixture's grayscale palette.
	OPT_SET("Colour/Schemes/Gray/Inactive/Lightness Offset")->SetDouble(16.0);
	OPT_SET("Colour/Schemes/Gray/Selection/Lightness Offset")->SetDouble(32.0);
	OPT_SET("Colour/Schemes/Gray/Primary/Lightness Offset")->SetDouble(48.0);
	AudioSpectrumRenderer previous("Gray"), shared("Gray");
	for (auto *renderer : {&previous, &shared}) {
		renderer->SetInputFormat(AudioSpectrumInputFormat::Float32);
		renderer->SetMonoMixMode(AudioSpectrumMonoMixMode::PerBinAveragePower);
		renderer->SetResolution(9, 6);
		renderer->SetProvider(&source, renderer == &shared);
		renderer->SetMillisecondsPerPixel(1.25);
		renderer->SetAmplitudeScale(1.f);
	}
	for (int height : {117, 551}) {
		for (auto style : {AudioStyle_Normal, AudioStyle_Selected, AudioStyle_Inactive, AudioStyle_Primary}) {
			wxBitmap baseline(32, height, 24), actual(32, height, 24);
			previous.Render(baseline, 0, style);
			shared.RenderAnalysis(actual, columns, style);
			auto const expected = baseline.ConvertToImage();
			auto const result = actual.ConvertToImage();
			ASSERT_TRUE(expected.IsOk() && result.IsOk());
			EXPECT_TRUE(std::equal(expected.GetData(), expected.GetData() + 32 * height * 3, result.GetData())) << height << ' ' << style;
		}
	}
	wxBitmap oversized(33, 32, 24);
	EXPECT_THROW(shared.RenderAnalysis(oversized, columns, AudioStyle_Normal), std::logic_error);
}

TEST_F(SpectrumRendererTest, waveform_paints_exact_ready_samples_without_rereading_after_restyle) {
	PartiallyFailingAudioProvider source;
	source.fail_middle = false;
	std::binary_semaphore ready{0};
	AudioAnalysisSession session(source, 1);
	AudioWaveformRenderer wave("Gray");
	AudioRenderer renderer;
	renderer.SetAnalysisSession(&session);
	renderer.SetAudioProvider(&source);
	renderer.SetRenderer(&wave);
	renderer.SetAmplitudeScale(1.f);
	renderer.SetHeight(32);
	renderer.SetCacheMaxSize(1024 * 1024);
	session.Submit({.count = 32, .pixel_ms = 1}, [&](auto, int, int) { ready.release(); });
	ASSERT_TRUE(ready.try_acquire_for(std::chrono::seconds(2)));
	auto const reads = source.reads;
	for (auto style : {AudioStyle_Normal, AudioStyle_Selected}) {
		wxBitmap bitmap(32, 32, 24);
		{
			wxMemoryDC dc(bitmap);
			renderer.Render(dc, wxPoint(0, 0), 0, 32, style);
		}
		auto pixels = bitmap.ConvertToImage();
		EXPECT_GT(pixels.GetRed(12, 13), pixels.GetRed(12, 10));
		EXPECT_EQ(reads, source.reads);
	}
}

TEST_F(SpectrumRendererTest, failed_session_bitmap_retries_on_a_later_paint_without_scrolling) {
	PartiallyFailingAudioProvider source;
	std::binary_semaphore ready{0};
	AudioAnalysisSession session(source, 1);
	AudioWaveformRenderer wave("Gray");
	AudioRenderer renderer;
	renderer.SetAnalysisSession(&session);
	renderer.SetAudioProvider(&source);
	renderer.SetRenderer(&wave);
	renderer.SetAmplitudeScale(1.f);
	renderer.SetHeight(32);
	renderer.SetCacheMaxSize(1024 * 1024);
	auto paint = [&] {
		wxBitmap bitmap(32, 32, 24);
		{
			wxMemoryDC dc(bitmap);
			renderer.Render(dc, wxPoint(0, 0), 32, 32, AudioStyle_Normal);
		}
		return bitmap.ConvertToImage().GetRed(12, 10);
	};
	session.Submit({.first = 32, .count = 32, .pixel_ms = 1}, [&](auto, int, int) { ready.release(); });
	ASSERT_TRUE(ready.try_acquire_for(std::chrono::seconds(2)));
	EXPECT_EQ(AudioAnalysisStatus::Failed, session.TryAcquire(32, 32, false).status);
	EXPECT_EQ(0, paint());
	EXPECT_EQ(2, source.reads[1]);
	source.fail_middle = false;
	EXPECT_EQ(0, paint());
	ASSERT_TRUE(ready.try_acquire_for(std::chrono::seconds(2)));
	EXPECT_TRUE(renderer.ConsumePending(32));
	EXPECT_GT(paint(), 0);
	EXPECT_EQ(3, source.reads[1]);
}

TEST_F(SpectrumRendererTest, overview_preserves_every_burst_placement) {
	for (int ms : {40, 100}) {
		spectrum_test::BurstProvider provider(ms);
		AudioSpectrumRenderer renderer("Gray");
		renderer.SetResolution(9, 6);
		renderer.SetMillisecondsPerPixel(ms);
		renderer.SetAmplitudeScale(1.f);
		renderer.SetProvider(&provider);
		wxBitmap bitmap(3 * ms + 1, 512, 24);
		renderer.Render(bitmap, 0, AudioStyle_Normal);
		auto image = bitmap.ConvertToImage();
		ASSERT_TRUE(image.IsOk());
		int silent = 0;
		for (int x = 0; x < 3 * ms; x += 3) {
			if (!image.GetRed(x, 511 - 85) && !image.GetRed(x + 1, 511 - 85) && !image.GetRed(x + 2, 511 - 85))
				++silent;
		}
		EXPECT_EQ(0, silent) << ms;
		EXPECT_EQ(0, image.GetRed(3 * ms, 511 - 85));
	}
}

TEST_F(SpectrumRendererTest, spectrum_bitmap_waits_for_last_window_and_reuses_prefetched_columns) {
	struct Progressive final : agi::AudioProvider {
		mutable std::atomic<int> premature{0};
		Progressive() {
			channels = 1;
			sample_rate = 48000;
			num_samples = 48000 * 5;
			bytes_per_sample = sizeof(int16_t);
			float_samples = false;
		}
		void Publish(int64_t count) { decoded_samples = count; }
		void FillBuffer(void *buffer, int64_t start, int64_t count) const override {
			if (start + count > GetDecodedSamples())
				++premature;
			auto *out = static_cast<int16_t *>(buffer);
			std::fill_n(out, count, int16_t{0});
			if (start <= 61439 && start + count > 61439)
				out[61439 - start] = 32767;
		}
	} source;
	AudioSpectrumRenderer spectrum("Gray");
	spectrum.SetResolution(9, 6);
	AudioRenderer renderer;
	renderer.SetRenderer(&spectrum);
	renderer.SetAudioProvider(&source);
	renderer.SetHeight(32);
	renderer.SetAmplitudeScale(1.f);
	renderer.SetCacheMaxSize(4 * 1024 * 1024);
	renderer.SetMillisecondsPerPixel(40.0);
	auto paint = [&](int start) {
		wxBitmap bitmap(32, 32, 24);
		{
			wxMemoryDC dc(bitmap);
			renderer.Render(dc, wxPoint(0, 0), start, 32, AudioStyle_Normal);
		}
		return bitmap.ConvertToImage();
	};
	// Last included sample 61439, last FFT center 61376, half-window 512.
	source.Publish(61887);
	EXPECT_EQ(0, paint(0).GetRed(31, 0));
	source.Publish(61888);
	EXPECT_GT(paint(0).GetRed(31, 0), 0);
	source.Publish(123328);
	renderer.Prefetch(0, 32);
	AudioRendererCacheMetrics metrics;
	auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	do {
		metrics = {};
		ASSERT_TRUE(renderer.GetCacheMetrics(metrics));
		if (metrics.prefetch_builds >= 32)
			break;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	} while (std::chrono::steady_clock::now() < deadline);
	ASSERT_GE(metrics.prefetch_builds, 32u);
	auto const hits = metrics.source_cache_hits;
	paint(32);
	metrics = {};
	ASSERT_TRUE(renderer.GetCacheMetrics(metrics));
	EXPECT_EQ(hits + 32, metrics.source_cache_hits);
	EXPECT_EQ(0, source.premature.load());
}

TEST_F(SpectrumRendererTest, overview_paint_defers_cold_columns_and_prepares_the_next_scroll) {
	spectrum_test::BurstProvider provider(100);
	std::promise<std::pair<int, int>> ready;
	AudioSpectrumRenderer spectrum("Gray", [&](int first, int count) { ready.set_value({first, count}); });
	spectrum.SetResolution(9, 6);
	AudioRenderer renderer;
	renderer.SetRenderer(&spectrum);
	renderer.SetAudioProvider(&provider);
	renderer.SetHeight(32);
	renderer.SetAmplitudeScale(1.f);
	renderer.SetCacheMaxSize(4 * 1024 * 1024);
	renderer.SetMillisecondsPerPixel(100.0);
	auto paint = [&](int start, int length) {
		wxBitmap bitmap(length, 32, 24);
		{
			wxMemoryDC dc(bitmap);
			renderer.Render(dc, wxPoint(0, 0), start, length, AudioStyle_Normal);
		}
		return bitmap.ConvertToImage();
	};
	// A partial paint still needs the complete first bitmap. Do not cache
	// the placeholder, or count a synchronous build as a prefetch hit.
	EXPECT_EQ(0, paint(0, 19).GetRed(1, 26));
	AudioRendererCacheMetrics cold;
	ASSERT_TRUE(renderer.GetCacheMetrics(cold));
	EXPECT_EQ(0u, cold.visible_builds);
	EXPECT_EQ(0u, cold.prefetch_builds);
	renderer.Prefetch(0, 19);
	auto repaint = ready.get_future();
	ASSERT_EQ(std::future_status::ready, repaint.wait_for(std::chrono::seconds(2)));
	EXPECT_EQ(std::make_pair(0, 32), repaint.get());
	EXPECT_GT(paint(0, 19).GetRed(1, 26), 0);
	renderer.Prefetch(0, 19);
	auto const deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	AudioRendererCacheMetrics warm;
	do {
		warm = {};
		ASSERT_TRUE(renderer.GetCacheMetrics(warm));
		if (warm.prefetch_builds >= 160)
			break;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	} while (std::chrono::steady_clock::now() < deadline);
	auto const next = paint(32, 120);
	EXPECT_GT(next.GetRed(148 - 32, 26), 0);
	AudioRendererCacheMetrics after;
	ASSERT_TRUE(renderer.GetCacheMetrics(after));
	EXPECT_EQ(0u, after.visible_builds);
	EXPECT_EQ(128u, after.source_cache_hits - warm.source_cache_hits);
}

TEST_F(SpectrumRendererTest, partial_scroll_during_a_cold_read_repaints_both_missing_ranges) {
	struct GatedProvider final : agi::AudioProvider {
		mutable std::binary_semaphore reading{0};
		mutable std::binary_semaphore resume{0};
		mutable bool first_read = true;
		GatedProvider() {
			channels = 1;
			sample_rate = 48000;
			num_samples = 48000 * 5;
			decoded_samples = num_samples;
			bytes_per_sample = sizeof(int16_t);
			float_samples = false;
		}
		void FillBuffer(void *buffer, int64_t, int64_t count) const override {
			if (std::exchange(first_read, false)) {
				reading.release();
				if (!resume.try_acquire_for(std::chrono::seconds(3)))
					throw std::runtime_error("Timed out waiting for the second paint");
			}
			std::fill_n(static_cast<int16_t *>(buffer), count, int16_t{8192});
		}
	} source;
	std::promise<std::pair<int, int>> ready;
	auto repaint = ready.get_future();
	AudioSpectrumRenderer spectrum("Gray", [&](int first, int count) { ready.set_value({first, count}); });
	spectrum.SetResolution(9, 6);
	spectrum.SetMillisecondsPerPixel(40.0);
	spectrum.SetProvider(&source);
	wxBitmap bitmap(32, 32, 24);
	ASSERT_FALSE(spectrum.TryRender(bitmap, 0, AudioStyle_Normal));
	spectrum.Prefetch(0, 32);
	ASSERT_TRUE(source.reading.try_acquire_for(std::chrono::seconds(2)));
	// ScrollWindow keeps the previous blank pixels. Only the newly exposed
	// strip is painted while the first worker request is still running.
	EXPECT_FALSE(spectrum.TryRender(bitmap, 32, AudioStyle_Normal));
	spectrum.Prefetch(32, 32);
	source.resume.release();
	ASSERT_EQ(std::future_status::ready, repaint.wait_for(std::chrono::seconds(2)));
	EXPECT_EQ(std::make_pair(0, 64), repaint.get());
}

TEST_F(SpectrumRendererTest, small_overview_budget_preserves_the_first_pending_bitmap) {
	spectrum_test::BurstProvider provider(100);
	std::binary_semaphore ready{0};
	AudioSpectrumRenderer spectrum("Gray", [&](int, int) { ready.release(); });
	spectrum.SetResolution(9, 6);
	spectrum.SetMillisecondsPerPixel(100.0);
	spectrum.SetAmplitudeScale(1.f);
	spectrum.SetProvider(&provider);
	spectrum.AgeCache(32 * 512 * sizeof(float));
	wxBitmap bitmap(32, 32, 24);
	ASSERT_FALSE(spectrum.TryRender(bitmap, 0, AudioStyle_Normal));
	ASSERT_FALSE(spectrum.TryRender(bitmap, 96, AudioStyle_Normal));
	spectrum.Prefetch(0, 128);
	ASSERT_TRUE(ready.try_acquire_for(std::chrono::seconds(2)));
	ASSERT_TRUE(spectrum.TryRender(bitmap, 0, AudioStyle_Normal));
	EXPECT_GT(bitmap.ConvertToImage().GetRed(1, 26), 0);
}

TEST_F(SpectrumRendererTest, failed_deferred_overview_read_is_reported_and_retryable) {
	PartiallyFailingAudioProvider source;
	std::binary_semaphore ready{0};
	AudioSpectrumRenderer spectrum("Gray", [&](int, int) { ready.release(); });
	spectrum.SetResolution(4, 4);
	spectrum.SetMillisecondsPerPixel(48.0);
	spectrum.SetAmplitudeScale(1.f);
	spectrum.SetProvider(&source);
	wxBitmap bitmap(32, 32, 24);
	ASSERT_FALSE(spectrum.TryRender(bitmap, 0, AudioStyle_Normal));
	spectrum.Prefetch(0, 32);
	ASSERT_TRUE(ready.try_acquire_for(std::chrono::seconds(2)));
	EXPECT_THROW(spectrum.TryRender(bitmap, 0, AudioStyle_Normal), agi::AudioDecodeError);
	source.fail_middle = false;
	ASSERT_FALSE(spectrum.TryRender(bitmap, 0, AudioStyle_Normal));
	spectrum.Prefetch(0, 32);
	ASSERT_TRUE(ready.try_acquire_for(std::chrono::seconds(2)));
	EXPECT_TRUE(spectrum.TryRender(bitmap, 0, AudioStyle_Normal));
}

TEST_F(SpectrumRendererTest, dbfs_calibrates_dc_and_sine_power_for_every_window_size) {
	AudioColorScheme const palette(12, "Gray", AudioStyle_Normal);
	AudioSpectrumRenderer renderer("Gray");
	renderer.SetAmplitudeScale(0.125f);
	renderer.SetDecibelScale(AudioSpectrumDbfs{.range_db = 65, .gain_db = 12});
	for (int bins : {256, 512, 1024, 2048}) {
		renderer.SetResolution(std::bit_width(static_cast<unsigned>(bins)) - 1, 6);
		AudioAnalysisBlock block;
		// An on-bin sine has half the DFT magnitude of an equal DC level.
		int x = 0;
		for (double db : {-90., -77., -44.5, -12., 0.}) {
			auto data = std::make_shared<float[]>(bins);
			double const magnitude = bins * std::pow(10., db / 20.);
			data[0] = static_cast<float>(4 * magnitude * magnitude);
			data[32] = static_cast<float>(magnitude * magnitude);
			block.power[x++] = std::move(data);
		}
		wxBitmap bitmap(32, bins, 24);
		renderer.RenderAnalysis(bitmap, block, AudioStyle_Normal);
		auto const image = bitmap.ConvertToImage();
		ASSERT_TRUE(image.IsOk());
		int col = 0;
		for (float level : {0.f, 0.f, 0.5f, 1.f, 1.f}) {
			auto const expected = palette.get(level).Red();
			EXPECT_EQ(expected, image.GetRed(col, bins - 1)) << bins << ' ' << col;
			EXPECT_EQ(expected, image.GetRed(col, bins - 33)) << bins << ' ' << col;
			EXPECT_EQ(palette.get(0.f).Red(), image.GetRed(col, bins - 70));
			++col;
		}
		EXPECT_EQ(palette.get(0.f).Red(), image.GetRed(5, bins - 1));
	}
}

TEST_F(SpectrumRendererTest, dbfs_interpolates_squared_amplitudes_before_log_and_restores_legacy) {
	AudioSpectrumRenderer renderer("Gray");
	renderer.SetResolution(9, 6);
	renderer.SetAmplitudeScale(1.f);
	AudioAnalysisBlock block;
	auto power = std::make_shared<float[]>(512);
	power[0] = 1024.f * 1024.f * 0.0001f;
	power[32] = 512.f * 512.f * 0.0001f;
	block.power[0] = power;
	AudioColorScheme const palette(12, "Gray", AudioStyle_Normal);
	auto paint = [&] {
		wxBitmap bitmap(32, 1024, 24);
		renderer.RenderAnalysis(bitmap, block, AudioStyle_Normal);
		return bitmap.ConvertToImage();
	};
	auto const legacy = paint();
	// The bottom row is halfway from DC to bin 1. Row 64 is halfway from
	// bin 32 to silence. Each half-power sample is -43.0103 dBFS.
	for (float range : {50.f, 65.f, 80.f}) {
		renderer.SetDecibelScale(AudioSpectrumDbfs{.range_db = range, .gain_db = 0});
		auto const image = paint();
		auto const half = palette.get(1.f - 43.0103f / range).Red();
		EXPECT_EQ(half, image.GetRed(0, 1023));
		EXPECT_EQ(half, image.GetRed(0, 959));
		EXPECT_EQ(palette.get(1.f - 40.f / range).Red(), image.GetRed(0, 960));
	}
	renderer.SetDecibelScale(std::nullopt);
	auto const restored = paint();
	EXPECT_TRUE(std::equal(legacy.GetData(), legacy.GetData() + 32 * 1024 * 3, restored.GetData()));
}

TEST_F(SpectrumRendererTest, dbfs_measures_a_half_bin_sine_in_the_rectangular_window) {
	struct HalfBinTone final : agi::AudioProvider {
		HalfBinTone() {
			channels = 1;
			sample_rate = 48000;
			num_samples = 1024;
			decoded_samples = num_samples;
			bytes_per_sample = sizeof(float);
			float_samples = true;
		}
		void FillBuffer(void *buffer, int64_t first, int64_t count) const override {
			for (int64_t i = 0; i < count; ++i)
				static_cast<float *>(buffer)[i] = static_cast<float>(std::sin(2 * std::numbers::pi * 32.5 * (first + i) / 1024));
		}
	} source;
	AudioSpectrumRenderer renderer("Gray");
	renderer.SetResolution(9, 9);
	renderer.SetInputFormat(AudioSpectrumInputFormat::Float32);
	renderer.SetProvider(&source);
	renderer.SetMillisecondsPerPixel(11.);
	renderer.SetAmplitudeScale(1.f);
	renderer.SetDecibelScale(AudioSpectrumDbfs{.range_db = 65, .gain_db = -24});
	wxBitmap bitmap(1, 512, 24);
	renderer.Render(bitmap, 1, AudioStyle_Normal);
	// Direct 1024-point DFT at bin 32 gives -3.856206 dBFS for this phase.
	AudioColorScheme const palette(12, "Gray", AudioStyle_Normal);
	EXPECT_EQ(palette.get((65.f - 24.f - 3.856206f) / 65.f).Red(), bitmap.ConvertToImage().GetRed(0, 480));
}

TEST_F(SpectrumRendererTest, dbfs_restyles_resident_channel_power_with_q0_and_q1) {
	for (bool continuous : {false, true}) {
		spectrum_test::ToneProvider source(spectrum_test::signals[0]);
		std::binary_semaphore ready{0};
		AudioAnalysisSession session(source, 1);
		// Q0 column 1 is centered on sample 512. Q1 uses the whole 1024-frame file.
		session.Submit({.count = 2, .pixel_ms = continuous ? 25. : 11., .spectrum = true,
			.format = AudioSpectrumInputFormat::Float32, .mix = AudioSpectrumMonoMixMode::PerBinAveragePower,
			.continuous_spectrum = continuous}, [&](auto, int, int) { ready.release(); });
		ASSERT_TRUE(ready.try_acquire_for(std::chrono::seconds(2)));
		auto const block = session.TryAcquire(0, 2);
		ASSERT_EQ(AudioAnalysisStatus::Ready, block.status);
		auto const before = session.Snapshot();
		AudioSpectrumRenderer renderer("Gray");
		renderer.SetResolution(9, 6);
		renderer.SetProvider(&source, true);
		renderer.SetAmplitudeScale(1.f);
		wxBitmap bitmap(32, 512, 24);
		renderer.RenderAnalysis(bitmap, block, AudioStyle_Normal);
		AudioColorScheme const palette(12, "Gray", AudioStyle_Normal);
		for (float gain : {-24.f, 0.f, 12.f, 36.f}) {
			renderer.SetDecibelScale(AudioSpectrumDbfs{.range_db = 65, .gain_db = gain});
			renderer.RenderAnalysis(bitmap, block, AudioStyle_Normal);
			auto const image = bitmap.ConvertToImage();
			// One channel is silent. Mean power is 0.05 squared / 2, or -29.0309 dBFS.
			auto const colour = palette.get(std::clamp((65.f + gain - 29.0309f) / 65.f, 0.f, 1.f));
			int const x = continuous ? 0 : 1;
			EXPECT_EQ(colour.Red(), image.GetRed(x, 479));
			EXPECT_EQ(colour.Green(), image.GetGreen(x, 479));
			EXPECT_EQ(colour.Blue(), image.GetBlue(x, 479));
		}
		EXPECT_EQ(before.reads, session.Snapshot().reads);
		EXPECT_EQ(before.transforms, session.Snapshot().transforms);
	}
}

TEST_F(SpectrumRendererTest, spectrum_levels_follow_channels_across_provider_changes) {
	AudioColorScheme const palette(12, "Gray", AudioStyle_Normal);
	AudioSpectrumRenderer renderer("Gray");
	renderer.SetInputFormat(AudioSpectrumInputFormat::Float32);
	renderer.SetResolution(9, 9);
	renderer.SetMillisecondsPerPixel(11.0); // Column 1 falls in the hop centered on sample 512.
	renderer.SetAmplitudeScale(1.f);
	using Mode = AudioSpectrumMonoMixMode;
	for (auto mode : {Mode::MonoAverage, Mode::PerBinMaxPower, Mode::PerBinAveragePower}) {
		SCOPED_TRACE(static_cast<int>(mode));
		renderer.SetMonoMixMode(mode);
		for (auto const& signal : spectrum_test::signals) {
			SCOPED_TRACE(signal.name);
			spectrum_test::ToneProvider provider(signal);
			renderer.SetProvider(&provider);
			wxBitmap bitmap(1, 512, 24);
			renderer.Render(bitmap, 1, AudioStyle_Normal);
			auto image = bitmap.ConvertToImage();
			ASSERT_TRUE(image.IsOk());
			float expected = spectrum_test::full_level;
			if (mode == Mode::MonoAverage)
				expected = signal.mixed_level;
			else if (mode == Mode::PerBinAveragePower)
				expected = signal.average_level;
			EXPECT_EQ(palette.get(expected).Red(), image.GetRed(0, 511 - 32));
			renderer.SetProvider(nullptr);
		}
	}
}

TEST_F(AudioRendererFailureTest, failed_block_is_blank_and_later_blocks_still_render) {
	wxImage image;
	ASSERT_NO_THROW(image = Paint());
	ExpectColumns(image, 0, 32, 64);
	ExpectColumns(image, 32, 64, 0);
	ExpectColumns(image, 64, 96, 192);
	EXPECT_EQ((std::array<int, 3>{1, 2, 1}), source.reads);
	EXPECT_TRUE(bitmap_provider.HasSummary(0));
	EXPECT_FALSE(bitmap_provider.HasSummary(1));
	EXPECT_TRUE(bitmap_provider.HasSummary(2));
}

TEST_F(AudioRendererFailureTest, failed_bitmap_and_analysis_recover_on_next_paint) {
	ASSERT_NO_THROW(Paint());
	source.fail_middle = false;
	wxImage image;
	ASSERT_NO_THROW(image = Paint());
	ExpectColumns(image, 0, 32, 64);
	ExpectColumns(image, 32, 64, 128);
	ExpectColumns(image, 64, 96, 192);
	EXPECT_TRUE(bitmap_provider.HasSummary(1));
	EXPECT_EQ((std::array<int, 3>{1, 3, 1}), source.reads);
	ASSERT_NO_THROW(image = Paint());
	ExpectColumns(image, 32, 64, 128);
	EXPECT_EQ((std::array<int, 3>{1, 3, 1}), source.reads);
}

TEST_F(AudioRendererFailureTest, failure_reports_once_until_provider_changes_and_detaches) {
	ASSERT_NO_THROW(Paint());
	renderer.Invalidate();
	ASSERT_NO_THROW(Paint());
	ASSERT_NO_THROW(Paint(AudioStyle_Selected));
	ASSERT_EQ(1u, ErrorMessages().size());
	EXPECT_EQ("Audio display read failed: persistent middle block failure", ErrorMessages()[0]);
	EXPECT_EQ(6, source.reads[1]);

	PartiallyFailingAudioProvider replacement;
	renderer.SetAudioProvider(&replacement);
	ASSERT_NO_THROW(Paint());
	ASSERT_EQ(2u, ErrorMessages().size());
	EXPECT_EQ(ErrorMessages()[0], ErrorMessages()[1]);
	EXPECT_EQ(2, replacement.reads[1]);
	renderer.SetAudioProvider(nullptr);
	ASSERT_NO_THROW(Paint());
	EXPECT_EQ(2u, ErrorMessages().size());
}

TEST_F(AudioRendererFailureTest, unexpected_render_errors_still_propagate_without_caching) {
	source.unexpected_error = true;
	EXPECT_THROW(Paint(), std::runtime_error);
	EXPECT_TRUE(ErrorMessages().empty());
	EXPECT_FALSE(bitmap_provider.HasSummary(0));
	source.unexpected_error = false;
	source.fail_middle = false;
	wxImage image;
	ASSERT_NO_THROW(image = Paint());
	ExpectColumns(image, 0, 32, 64);
	EXPECT_EQ(2, source.reads[0]);
}
