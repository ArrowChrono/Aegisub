#include "audio_skia_view.h"
#include "translation_service.h"
#include "audio_seconds_markers.h"

#include "audio_color_palette.h"
#include "audio_rendering_style.h"
#include "audio_session.h"
#include "audio_waveform.h"
#include "composited_audio_surface.h"
#include "options.h"
#include "ui_dispatch.h"

#include <GacUI.h>
#include <libaegisub/ass/time.h>
#include <libaegisub/color.h>
#include <libaegisub/exception.h>
#include <libaegisub/signal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace aegisub::gacui {
namespace {

namespace audio = aegisub::skia::audio;

std::uint32_t Argb(std::array<unsigned char, 3> const& rgb) {
	return 0xff000000u | (static_cast<std::uint32_t>(rgb[0]) << 16) | (static_cast<std::uint32_t>(rgb[1]) << 8) | rgb[2];
}

std::uint32_t Argb(agi::Color const& color) {
	return Argb(std::array<unsigned char, 3>{color.r, color.g, color.b});
}

std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& exception) {
		return exception.GetMessage();
	}
	catch (std::exception const& exception) {
		return exception.what();
	}
	catch (...) {
		return _("Unknown Skia audio display error");
	}
}

int Milliseconds(std::int64_t time) {
	return static_cast<int>(std::clamp<std::int64_t>(time, 0, std::numeric_limits<int>::max()));
}

}

class AudioSkiaView::Impl final {
	vl::presentation::compositions::GuiBoundsComposition& composition;
	std::function<std::uint64_t(AudioContentRequest)> request_content;
	std::function<void()> cancel_content;
	std::function<void(std::string const&)> display_error;
	agi::ui::Lifetime lifetime = agi::ui::MakeLifetime();
	std::vector<agi::signal::Connection> connections;
	AudioWaveformSnapshot view;
	AudioSessionSnapshot source;
	AudioContentDataSnapshot content;
	audio::ContentAnalysisConfig analysis;
	audio::SpectrumScaleMode spectrum_scale = audio::SpectrumScaleMode::LegacyLinear;
	float frequency_reference = 1.f / 3.f;
	std::size_t cache_budget = audio::kDefaultContentCacheBudgetBytes;
	bool draw_average = true;
	std::array<audio::StyleFrame, AudioStyle_MAX> styles;
	std::array<std::uint32_t, 2> chrome_background{};
	std::array<std::uint32_t, 2> chrome_foreground{};
	std::uint32_t start_color = 0xffd80000u;
	std::uint32_t end_color = 0xff0000d8u;
	std::uint32_t cursor_color = 0xffffffffu;
	float amplitude = 1.f;
	int marker_width = 2;
	std::uint64_t palette_revision = 0;
	std::shared_ptr<audio::SpectrumBandPlan const> band_plan;
	using BandKey = std::tuple<std::uint32_t, int, int, audio::SpectrumScaleMode, float>;
	std::optional<BandKey> band_key;
	std::optional<AudioContentRequest> desired;
	std::optional<AudioContentRequest> submitted;
	std::uint64_t submitted_source = 0;
	std::uint64_t request_id = 0;
	bool issuing = false;
	bool dispatch_queued = false;
	bool terminal = false;
	bool geometry_error = false;
	std::string error;
	std::string reported_error;
	audio::FrameViewport viewport;
	std::shared_ptr<audio::ContentFrame const> prepared_frame;
	std::optional<CompositedGlLayout> prepared_layout;
	std::uint64_t view_revision = 0;
	std::uint64_t prepared_revision = 0;
	bool prepared_focus = false;
	std::uint64_t frame_revision = 0;
	bool static_dirty = true;
	// Retire this first: its prepare/error callbacks borrow the fields above.
	std::unique_ptr<CompositedAudioSurface> surface;

	void QueueDispatch() {
		if (dispatch_queued)
			return;
		dispatch_queued = true;
		agi::ui::MainAsyncIfAlive(lifetime, [this] {
			dispatch_queued = false;
			Dispatch();
		});
	}

	void SetError(std::string next) {
		if (error == next)
			return;
		error = std::move(next);
		QueueDispatch();
	}

	void Fail(std::exception_ptr const& failure) {
		if (terminal)
			return;
		terminal = true;
		desired.reset();
		SetError(Describe(failure));
		QueueDispatch();
	}

	void Invalidate(bool reset_content = false) {
		if (terminal || !surface)
			return;
		try {
			if (reset_content)
				surface->ResetContent();
			else
				surface->Invalidate();
		}
		catch (...) {
			// A native owner/device failure can be detected before Rendering.
			// Keep the same visible terminal state as an asynchronous draw failure.
			Fail(std::current_exception());
		}
	}

	void Dispatch() {
		if (terminal || !source.loaded || source.opening || !desired) {
			if (request_id != 0) {
				request_id = 0;
				cancel_content();
			}
		}
		else if (!submitted || submitted_source != source.source_generation || *submitted != *desired) {
			submitted = desired;
			submitted_source = source.source_generation;
			issuing = true;
			try {
				request_id = request_content(*desired);
				if (request_id == 0)
					throw std::logic_error("Skia audio content request did not return a current identity");
				if (content.request_id != request_id)
					content = {};
			}
			catch (...) {
				request_id = 0;
				content = {};
				SetError(Describe(std::current_exception()));
			}
			issuing = false;
		}
		if (reported_error != error) {
			reported_error = error;
			display_error(error);
		}
	}

	void PrepareBandPlan(int height) {
		if (analysis.kind != audio::ContentKind::Spectrum) {
			band_plan.reset();
			band_key.reset();
			return;
		}
		auto const bins = static_cast<std::uint32_t>(std::size_t{1} << analysis.spectrum_derivation_size);
		BandKey key{bins, height, source.sample_rate, spectrum_scale, frequency_reference};
		if (band_key == key)
			return;
		auto plan = audio::BuildSpectrumBandPlan({.bin_count = bins,
												  .output_height = height,
												  .sample_rate = source.sample_rate,
												  .mode = spectrum_scale,
												  .frequency_reference_position = frequency_reference});
		if (!plan.IsValid())
			throw std::invalid_argument(_("Skia audio spectrum band plan is unavailable for this viewport"));
		band_plan = std::make_shared<audio::SpectrumBandPlan>(std::move(plan));
		band_key = key;
	}

	[[nodiscard]] bool MatchesContent() const {
		if (!desired || !submitted || *desired != *submitted || request_id == 0 ||
			content.request_id != request_id || content.source_generation != source.source_generation ||
			content.viewport.generation.provider == 0 || content.viewport.generation.analysis == 0)
			return false;
		auto expected = desired->viewport;
		expected.generation = content.viewport.generation;
		return expected == content.viewport &&
			   (!band_plan || (content.spectrum_band_plan && content.spectrum_band_plan->revision == band_plan->revision));
	}

	std::optional<audio::ContentFrame> Prepare(CompositedGlLayout const& layout) {
		if (terminal)
			return std::nullopt;
		auto *host = composition.GetRelatedGraphicsHost();
		bool const focused = host && host->GetFocusedComposition() == &composition;
		if (prepared_layout && prepared_focus != focused)
			Invalidate();
		if (terminal)
			return std::nullopt;
		if (prepared_frame && prepared_layout == layout && prepared_revision == view_revision && prepared_focus == focused)
			return *prepared_frame;
		if (prepared_layout != layout || prepared_focus != focused)
			static_dirty = true;
		try {
			auto const ruler = std::min(layout.height, static_cast<int>(std::lround(22 * layout.scale_y)));
			if (layout.width > 8191 || layout.height - ruler > 8192)
				throw std::invalid_argument(_("Skia audio viewport exceeds 8191 physical columns or 8192 content rows"));
			if (layout.width <= 0 || layout.height <= ruler) {
				desired.reset();
				viewport = {};
				prepared_frame.reset();
				if (request_id != 0)
					QueueDispatch();
				return std::nullopt;
			}
			auto const span = view.viewport_end_ms - view.viewport_start_ms;
			if (span <= 0)
				throw std::invalid_argument(_("Skia audio viewport requires an ordered millisecond range"));
			auto const step = static_cast<double>(span) / layout.width;
			auto const exact = static_cast<double>(view.viewport_start_ms) / step;
			if (!std::isfinite(exact) || exact < 0 || exact > std::numeric_limits<int>::max() - 8192.0)
				throw std::invalid_argument(_("Skia audio position exceeds its global column range; zoom out to continue"));
			auto const first = static_cast<std::uint64_t>(std::floor(exact));
			auto const offset = static_cast<double>(first) - exact;
			viewport = {.target_width = layout.width,
						.target_height = layout.height,
						.content_scale = layout.scale_x,
						.timeline = {.x = 0, .y = 0, .width = layout.width, .height = ruler},
						.content = {.x = 0, .y = ruler, .width = layout.width, .height = layout.height - ruler},
						.scrollbar = {.x = 0, .y = layout.height, .width = layout.width, .height = 0},
						.scroll_left = 0,
						.logical_audio_width = layout.width,
						.first_column_exact = exact,
						.first_column = first,
						.first_column_offset = offset,
						.visible_column_count = static_cast<std::uint32_t>(std::ceil(layout.width - offset)),
						.milliseconds_per_column = step};
			if (!viewport.IsValid())
				throw std::invalid_argument(_("Skia audio viewport has unsupported physical geometry or scale"));
			bool const loaded = source.loaded && !source.opening && source.sample_rate > 0;
			if (loaded) {
				PrepareBandPlan(viewport.content.height);
				AudioContentRequest next{
					.analysis = analysis,
					.viewport = {.generation = {}, .kind = analysis.kind, .first_column = first, .column_count = viewport.visible_column_count, .tile_column_count = 256, .spectrum_bin_count = band_plan ? band_plan->bin_count : 0, .prefetch_tile_count = 1},
					.spectrum_band_plan = band_plan,
					.cache_budget_bytes = cache_budget};
				next.analysis.milliseconds_per_pixel = step;
				ValidateAudioContentRequest(next, source.sample_rate);
				desired = std::move(next);
				if (!submitted || submitted_source != source.source_generation || *desired != *submitted)
					QueueDispatch();
			}
			else {
				desired.reset();
				if (request_id != 0)
					QueueDispatch();
			}
			if (geometry_error) {
				geometry_error = false;
				SetError({});
			}
			auto frame = BuildFrame(layout, loaded, focused);
			prepared_frame = std::make_shared<audio::ContentFrame>(frame);
			prepared_layout = layout;
			prepared_revision = view_revision;
			prepared_focus = focused;
			static_dirty = false;
			return frame;
		}
		catch (...) {
			desired.reset();
			submitted.reset();
			viewport = {};
			prepared_frame.reset();
			geometry_error = true;
			SetError(Describe(std::current_exception()));
			if (request_id != 0)
				QueueDispatch();
			return std::nullopt;
		}
	}

	audio::ContentFrame BuildFrame(CompositedGlLayout const& layout, bool loaded, bool focused) {
		auto frame = audio::ContentFrame{};
		bool const matches = loaded && MatchesContent();
		frame.generation = matches ? content.viewport.generation : audio::ContentGeneration{.provider = 1, .analysis = 1};
		frame.static_revision = static_dirty || !prepared_frame ? ++frame_revision : frame_revision;
		frame.kind = loaded ? analysis.kind : audio::ContentKind::Waveform;
		frame.first_column = viewport.first_column;
		frame.x = 0;
		frame.y = static_cast<float>(viewport.content.y);
		frame.width = static_cast<float>(viewport.content.width);
		frame.height = static_cast<float>(viewport.content.height);
		frame.first_column_offset = static_cast<float>(viewport.first_column_offset);
		frame.content_scale = static_cast<float>(layout.scale_x);
		frame.text_style = {.face = OPT_GET("Audio/Karaoke/Font Face")->GetString(),
							.size = static_cast<float>(std::clamp(OPT_GET("Audio/Karaoke/Font Size")->GetInt() * (96.0 / 72.0) * layout.scale_y, 4.0, 256.0))};
		if (frame.text_style.face.empty())
			frame.text_style.face = "Segoe UI";
		frame.draw_waveform_average = draw_average;
		frame.amplitude = amplitude;
		auto const& normal = styles[AudioStyle_Normal];
		frame.background_color = normal.background_color;
		frame.waveform_peak_color = normal.waveform_peak_color;
		frame.waveform_average_color = normal.waveform_average_color;
		frame.waveform_zero_color = normal.waveform_zero_color;
		if (frame.kind == audio::ContentKind::Spectrum) {
			frame.spectrum_palette = normal.spectrum_palette;
			frame.spectrum_band_plan = band_plan;
			frame.background_color = normal.spectrum_palette->colors.front();
		}
		if (matches)
			frame.tiles = content.tiles;
		auto x = [this](std::int64_t time) {
			return static_cast<float>((static_cast<long double>(time) - view.viewport_start_ms) / viewport.milliseconds_per_column);
		};
		auto append_style = [&](int index, float begin, float end) {
			if (end <= begin)
				return;
			auto style = styles[index];
			style.x = begin;
			style.width = end - begin;
			if (frame.kind == audio::ContentKind::Spectrum)
				style.background_color = style.spectrum_palette->colors.front();
			frame.styles.push_back(std::move(style));
		};
		// Partition overlaps once, using wx's Normal < Inactive < Selected < Primary priority.
		struct Boundary {
			float x;
			int style;
			int delta;
		};
		std::vector<Boundary> boundaries{{.x = 0, .style = AudioStyle_Normal, .delta = 1},
										 {.x = frame.width, .style = AudioStyle_Normal, .delta = -1}};
		auto add_range = [&](WaveformRange range, int style) {
			auto first = std::clamp(x(range.first), 0.f, frame.width);
			auto last = std::clamp(x(range.second), first, frame.width);
			if (last > first) {
				boundaries.push_back({.x = first, .style = style, .delta = 1});
				boundaries.push_back({.x = last, .style = style, .delta = -1});
			}
		};
		auto const width = static_cast<int>(std::clamp(std::round(marker_width * layout.scale_x), 1.0, static_cast<double>(std::numeric_limits<int>::max())));
		if (loaded && view.enabled && OPT_GET("Audio/Display/Draw/Seconds")->GetBool()) {
			auto const color = Argb(OPT_GET("Colour/Audio Display/Seconds Line")->GetColor());
			for (auto const pixel : BuildAudioSecondsColumns(view.viewport_start_ms, view.viewport_end_ms, viewport.content.width))
				frame.markers.push_back({.x = static_cast<float>(pixel), .color = color, .line_style = audio::MarkerLineStyle::Dotted});
		}
		for (auto const& context : view.context_ranges) {
			add_range(context.range, context.selected ? AudioStyle_Selected : AudioStyle_Inactive);
			auto const color = Argb(OPT_GET("Colour/Audio Display/Line Boundary Inactive Line")->GetColor());
			frame.markers.push_back({.x = x(context.range.first), .color = color, .width = width});
			frame.markers.push_back({.x = x(context.range.second), .color = color, .width = width});
		}
		if (view.range)
			add_range(*view.range, AudioStyle_Primary);
		std::ranges::sort(boundaries, [](auto const& a, auto const& b) { return a.x < b.x; });
		std::array<int, AudioStyle_MAX> counts{};
		float previous = 0;
		for (auto const& boundary : boundaries) {
			int style = AudioStyle_Primary;
			while (style > AudioStyle_Normal && counts[style] == 0)
				--style;
			append_style(style, previous, boundary.x);
			counts[boundary.style] += boundary.delta;
			previous = boundary.x;
		}

		if (view.range) {
			frame.markers.push_back({.x = x(view.range->first), .color = start_color, .width = width});
			frame.markers.push_back({.x = x(view.range->second), .color = end_color, .width = width});
		}
		if (view.video_position_ms && OPT_GET("Audio/Display/Draw/Video Position")->GetBool())
			frame.markers.push_back({.x = x(*view.video_position_ms), .color = cursor_color});
		if (OPT_GET("Audio/Display/Draw/Keyframes in Dialogue Mode")->GetBool()) {
			auto color = Argb(OPT_GET("Colour/Audio Display/Keyframe")->GetColor());
			for (auto position : view.keyframes)
				frame.markers.push_back({.x = x(position), .color = color});
		}

		if (view.cursor_ms && source.loaded) {
			frame.cursor = std::make_shared<audio::CursorFrame>(audio::CursorFrame{
				.x = x(*view.cursor_ms), .color = cursor_color, .label = !view.playback_cursor && OPT_GET("Audio/Display/Draw/Cursor Time")->GetBool() ? agi::Time(Milliseconds(*view.cursor_ms)).GetAssFormatted() : std::string{}, .position_ms = Milliseconds(*view.cursor_ms), .playback = view.playback_cursor, .font_face = {}});
		}
		frame.timeline = std::make_shared<audio::TimelineFrame>(audio::TimelineFrame{
			.y = 0, .height = viewport.timeline.height, .scroll_left = 0, .scroll_left_exact = viewport.first_column_exact, .duration_ms = Milliseconds(view.duration_ms), .milliseconds_per_pixel = viewport.milliseconds_per_column, .background_color = chrome_background[focused], .foreground_color = chrome_foreground[focused]});
		return frame;
	}

	public:
	Impl(vl::presentation::controls::GuiWindow& window,
		 vl::presentation::compositions::GuiBoundsComposition& composition,
		 std::function<std::uint64_t(AudioContentRequest)> request_content,
		 std::function<void()> cancel_content, std::function<void(std::string const&)> display_error)
		: composition(composition), request_content(std::move(request_content)),
		  cancel_content(std::move(cancel_content)), display_error(std::move(display_error)) {
		if (!this->request_content || !this->cancel_content || !this->display_error)
			throw std::invalid_argument("Skia audio view requires content and error callbacks");
		RefreshSettings();
		surface = std::make_unique<CompositedAudioSurface>(window, composition, [this](std::exception_ptr const& failure) { Fail(failure); }, [this](CompositedGlLayout const& layout) { return Prepare(layout); });
		for (auto const *name : {"Audio/Karaoke/Font Face", "Audio/Karaoke/Font Size", "Audio/Spectrum", "Audio/Renderer/Spectrum/Quality", "Audio/Renderer/Spectrum/Input Format",
								 "Audio/Renderer/Spectrum/Mono Mix Mode", "Audio/Renderer/Spectrum/Computation Mode", "Audio/Renderer/Spectrum/FreqCurve",
								 "Audio/Renderer/Spectrum/Memory Max", "Audio/Display/Waveform Style", "Colour/Audio Display/Spectrum",
								 "Colour/Audio Display/Waveform", "Colour/Audio Display/Line boundary Start", "Colour/Audio Display/Line boundary End", "Colour/Audio Display/Line Boundary Inactive Line",
								 "Audio/Line Boundaries Thickness", "Audio/Display/Draw/Cursor Time", "Audio/Display/Draw/Seconds", "Colour/Audio Display/Seconds Line", "Audio/Zoom/Vertical", "Colour/Audio Display/Play Cursor",
								 "Audio/Display/Draw/Video Position", "Audio/Display/Draw/Keyframes in Dialogue Mode", "Colour/Audio Display/Keyframe"})
			connections.emplace_back(OPT_SUB(name, &Impl::RefreshSettings, this));
	}
	~Impl() {
		connections.clear();
		lifetime.reset();
		surface.reset();
	}

	void Refresh(AudioWaveformSnapshot const& next_view, AudioSessionSnapshot const& next_source) {
		bool const same_static = std::tie(view.duration_ms, view.viewport_start_ms, view.viewport_end_ms, view.range,
										  view.enabled, view.dragging, view.width, view.height, view.context_ranges, view.video_position_ms, view.keyframes) ==
									 std::tie(next_view.duration_ms, next_view.viewport_start_ms, next_view.viewport_end_ms, next_view.range,
											  next_view.enabled, next_view.dragging, next_view.width, next_view.height, next_view.context_ranges, next_view.video_position_ms, next_view.keyframes) &&
								 std::tie(source.source_generation, source.loaded, source.opening, source.sample_rate) ==
									 std::tie(next_source.source_generation, next_source.loaded, next_source.opening, next_source.sample_rate);
		if (same_static && view.cursor_ms == next_view.cursor_ms && view.playback_cursor == next_view.playback_cursor && source.playing == next_source.playing)
			return;
		static_dirty |= !same_static;
		++view_revision;
		bool const changed_source = source.source_generation != next_source.source_generation;
		bool const resumed_source = source.opening && !next_source.opening;
		view = next_view;
		source = next_source;
		if (changed_source) {
			content = {};
			request_id = 0;
			submitted.reset();
			desired.reset();
			if (!terminal) {
				if (!geometry_error)
					SetError({});
				Invalidate(true);
			}
		}
		if (resumed_source)
			submitted.reset();
		if (!source.loaded || source.opening) {
			desired.reset();
			if (request_id != 0)
				QueueDispatch();
		}
		Invalidate();
	}

	void SetContent(AudioContentDataSnapshot const& next) {
		if (next.request_id == 0) {
			static_dirty = true;
			++view_revision;
			content = next;
			request_id = 0;
			submitted.reset();
			if (!terminal) {
				if (!geometry_error)
					SetError(next.error);
				Invalidate(true);
			}
			return;
		}
		if (next.source_generation != source.source_generation || (!issuing && request_id != 0 && request_id != next.request_id))
			return;
		if (content == next)
			return;
		static_dirty = true;
		++view_revision;
		content = next;
		request_id = next.request_id;
		if (!terminal) {
			if (!geometry_error)
				SetError(next.error);
			Invalidate();
		}
	}

	void RefreshSettings() {
		if (terminal)
			return;
		auto const previous_analysis = analysis;
		auto const previous_scale = spectrum_scale;
		auto const previous_reference = frequency_reference;
		auto const previous_budget = cache_budget;
		bool const retry = !error.empty();
		analysis = {};
		analysis.kind = OPT_GET("Audio/Spectrum")->GetBool() ? audio::ContentKind::Spectrum : audio::ContentKind::Waveform;
		analysis.source_mode = audio::ContentSourceMode::Int16Mono;
		if (analysis.kind == audio::ContentKind::Spectrum) {
			auto quality = static_cast<int>(std::clamp<std::int64_t>(OPT_GET("Audio/Renderer/Spectrum/Quality")->GetInt(), -2, 5));
#if defined(WITH_PFFFT) || defined(WITH_FFTW3)
			quality += 2;
#endif
			quality = std::clamp(quality, 0, 5);
			constexpr std::size_t sizes[] = {8, 9, 9, 9, 10, 11};
			constexpr std::size_t distances[] = {8, 8, 7, 6, 6, 5};
			analysis.spectrum_derivation_size = sizes[quality];
			analysis.spectrum_derivation_distance = distances[quality];
			if (std::clamp<std::int64_t>(OPT_GET("Audio/Renderer/Spectrum/Input Format")->GetInt(), 0, 1) == 1) {
				analysis.source_mode = audio::ContentSourceMode::FloatInterleaved;
				analysis.spectrum_channel_mode = static_cast<audio::SpectrumChannelMode>(
					std::clamp<std::int64_t>(OPT_GET("Audio/Renderer/Spectrum/Mono Mix Mode")->GetInt(), 0, 2));
			}
		}
		spectrum_scale = OPT_GET("Audio/Renderer/Spectrum/Computation Mode")->GetInt() == 0 ? audio::SpectrumScaleMode::LegacyLinear : audio::SpectrumScaleMode::FrequencyCurve;
		frequency_reference = audio::SpectrumFrequencyReferenceForPreset(static_cast<int>(std::clamp<std::int64_t>(OPT_GET("Audio/Renderer/Spectrum/FreqCurve")->GetInt(), 0, 4)));
		auto const mebibytes = std::max<std::int64_t>(0, OPT_GET("Audio/Renderer/Spectrum/Memory Max")->GetInt());
		cache_budget = std::max<std::size_t>(1, static_cast<std::size_t>(std::min<std::uint64_t>(mebibytes, std::numeric_limits<std::size_t>::max() / (1024 * 1024))) * (1024 * 1024));
		draw_average = OPT_GET("Audio/Display/Waveform Style")->GetInt() != 0;
		amplitude = static_cast<float>(std::pow(std::clamp<std::int64_t>(OPT_GET("Audio/Zoom/Vertical")->GetInt(), 1, 100) / 50.0, 3));
		auto const waveform_scheme = OPT_GET("Colour/Audio Display/Waveform")->GetString();
		auto const spectrum_scheme = OPT_GET("Colour/Audio Display/Spectrum")->GetString();
		for (int index = 0; index < AudioStyle_MAX; ++index) {
			AudioColorPalette palette(6, waveform_scheme, index);
			auto& style = styles[index];
			style.background_color = Argb(palette.Rgb(0.f));
			style.waveform_peak_color = Argb(palette.Rgb(0.4f));
			style.waveform_average_color = Argb(palette.Rgb(0.7f));
			style.waveform_zero_color = Argb(palette.Rgb(draw_average ? 1.f : 0.4f));
			if (analysis.kind == audio::ContentKind::Spectrum) {
				AudioColorPalette spectrum(12, spectrum_scheme, index);
				auto colors = std::make_shared<audio::SpectrumPalette>();
				colors->revision = ++palette_revision;
				for (std::size_t i = 0; i < colors->colors.size(); ++i)
					colors->colors[i] = Argb(spectrum.Rgb(static_cast<float>(i) / audio::kSpectrumPaletteFactor));
				style.spectrum_palette = std::move(colors);
			}
			else
				style.spectrum_palette.reset();
		}
		auto const& chrome_scheme = analysis.kind == audio::ContentKind::Spectrum ? spectrum_scheme : waveform_scheme;
		for (int focused = 0; focused < 2; ++focused) {
			auto prefix = "Colour/Schemes/" + chrome_scheme + (focused ? "/UI Focused/" : "/UI/");
			chrome_background[focused] = Argb(OPT_GET(prefix + "Dark")->GetColor());
			chrome_foreground[focused] = Argb(OPT_GET(prefix + "Light")->GetColor());
		}
		start_color = Argb(OPT_GET("Colour/Audio Display/Line boundary Start")->GetColor());
		end_color = Argb(OPT_GET("Colour/Audio Display/Line boundary End")->GetColor());
		cursor_color = Argb(OPT_GET("Colour/Audio Display/Play Cursor")->GetColor());
		marker_width = static_cast<int>(std::clamp<std::int64_t>(OPT_GET("Audio/Line Boundaries Thickness")->GetInt(), 1, std::numeric_limits<int>::max()));
		if (retry || previous_analysis != analysis || previous_scale != spectrum_scale ||
			previous_reference != frequency_reference || previous_budget != cache_budget)
			submitted.reset();
		SetError({});
		geometry_error = false;
		static_dirty = true;
		++view_revision;
		Invalidate();
	}

	[[nodiscard]] AudioSkiaViewSnapshot DebugSnapshot() const {
		auto const state = surface->DebugSnapshot();
		return {.surface = state.surface, .frame = prepared_frame, .viewport = viewport, .request_id = request_id, .source_generation = source.source_generation, .renderer_generation = state.renderer_generation, .presenter = std::make_shared<audio::PresenterMetrics>(state.presenter), .pending = source.loaded && error.empty() && (content.pending || !MatchesContent()), .error = error};
	}
	std::vector<unsigned char> CaptureRgba() { return surface->CaptureRgba(); }
};

AudioSkiaView::AudioSkiaView(vl::presentation::controls::GuiWindow& window,
							 vl::presentation::compositions::GuiBoundsComposition& composition,
							 std::function<std::uint64_t(AudioContentRequest)> request_content,
							 std::function<void()> cancel_content,
							 std::function<void(std::string const&)> display_error)
	: impl(std::make_unique<Impl>(window, composition, std::move(request_content), std::move(cancel_content), std::move(display_error))) {}
AudioSkiaView::~AudioSkiaView() = default;
void AudioSkiaView::Refresh(AudioWaveformSnapshot const& view, AudioSessionSnapshot const& audio) { impl->Refresh(view, audio); }
void AudioSkiaView::SetContent(AudioContentDataSnapshot const& content) { impl->SetContent(content); }
void AudioSkiaView::RefreshSettings() { impl->RefreshSettings(); }
AudioSkiaViewSnapshot AudioSkiaView::DebugSnapshot() const { return impl->DebugSnapshot(); }
std::vector<unsigned char> AudioSkiaView::CaptureRgba() { return impl->CaptureRgba(); }

}
