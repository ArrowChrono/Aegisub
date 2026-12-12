#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <ostream>
#include <utility>

namespace aegisub::grid {

// Only disjoint work belongs here. The host and the renderer already report
// enclosing intervals, layout creation, glyph rasterization and presentation.
enum class PaintStage : std::size_t {
	Format,
	Cps,
	Numeric,
	Label,
	Utf8,
	Wide,
	Truncate,
	WxString,
	WxMeasure,
	WxDraw,
	WxBuffer,
	WxSubmit,
	LayoutLookup,
	Background,
	Rules,
	Clip,
	Count
};

// A paint and a width pass can use the same painter, even on the same stack.
// Restore the previous collector when a nested pass finishes.
class PaintTrace final {
	struct Sample {
		double ms = 0;
		unsigned calls = 0;
	};
	inline static thread_local PaintTrace *current = nullptr;
	PaintTrace *previous;
	std::array<Sample, static_cast<std::size_t>(PaintStage::Count)> samples;
	unsigned rejected_cps = 0;

	public:
	explicit PaintTrace(bool enabled) noexcept : previous(std::exchange(current, enabled ? this : nullptr)) {}
	~PaintTrace() { current = previous; }
	PaintTrace(PaintTrace const&) = delete;
	PaintTrace& operator=(PaintTrace const&) = delete;

	[[nodiscard]] static PaintTrace const *Current() noexcept { return current; }

	static void RejectCps() noexcept {
		if (current) ++current->rejected_cps;
	}

	class Timer final {
		using Clock = std::chrono::steady_clock;
		Sample *sample;
		Clock::time_point start;

		public:
		explicit Timer(PaintStage stage) noexcept : sample(current ? &current->samples[static_cast<std::size_t>(stage)] : nullptr) {
			if (sample) start = Clock::now();
		}
		Timer(Timer const&) = delete;
		Timer& operator=(Timer const&) = delete;
		~Timer() { Stop(); }
		void Stop() noexcept {
			if (!sample) return;
			sample->ms += std::chrono::duration<double, std::milli>(Clock::now() - start).count();
			++sample->calls;
			sample = nullptr;
		}
	};

	friend std::ostream& operator<<(std::ostream& out, PaintTrace const& trace) {
		if (current != &trace) return out;
		static constexpr std::array names{
			"format", "cps", "numeric", "label", "utf8", "wide", "truncate", "wx_string", "wx_measure", "wx_draw",
			"wx_buffer", "wx_submit", "layout_lookup", "background", "rules", "clip"};
		static_assert(names.size() == static_cast<std::size_t>(PaintStage::Count));
		for (std::size_t i = 0; i < names.size(); ++i) {
			auto const& sample = trace.samples[i];
			out << ' ' << names[i] << "_ms=" << sample.ms << ' ' << names[i] << "_calls=" << sample.calls;
		}
		return out << " cps_rejected=" << trace.rejected_cps;
	}
};

template <class F>
auto TimedPaint(PaintStage stage, F&& work) {
	PaintTrace::Timer timer(stage);
	return std::forward<F>(work)();
}

} // namespace aegisub::grid
