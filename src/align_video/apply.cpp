#include "apply.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include "../ass_style.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace aegisub::align_video {
namespace {
using namespace video_analysis;
std::string Fade(std::string const& text, AssFadeTiming t, int start, int end) {
	if (!t.fade_in_ms && !t.fade_out_ms) return text;
	auto tree = ass::ParseDialogueText(text);
	ass::FadeGrant grant{.source = tree, .duration = end - start};
	int in = t.start_ms + t.fade_in_ms, out = t.end_ms - t.fade_out_ms;
	if (start == t.start_ms && end == t.end_ms) return ass::PreviewFullFade(grant, {}, tree, t.fade_in_ms, t.fade_out_ms).text;
	auto alpha = [&](int ms) {
		if (ms < in && t.fade_in_ms) return static_cast<int>(std::round(255. * std::min(in - ms, t.fade_in_ms) / t.fade_in_ms));
		if (ms > out && t.fade_out_ms) return static_cast<int>(std::round(255. * std::min(ms - out, t.fade_out_ms) / t.fade_out_ms));
		return 0;
	};
	if (start >= t.end_ms || end <= t.start_ms) throw std::invalid_argument("no_overlap");
	auto relative = [&](int ms) { return std::clamp(ms, start, end) - start; };
	int a = relative(t.start_ms), b = relative(in), c = relative(out), d = relative(t.end_ms);
	if (a == b && c == d) return ass::PreviewRemoveFade(grant, {}, tree)->Source();
	return ass::PreviewFade(grant, {}, tree, {.values = {alpha(start), alpha(start + b), alpha(end), a, b, c, d}, .status = ass::FadeStatus::Resolved})->Source();
}

std::string Blur(ass::Snapshot const& tree, std::span<Sample const> samples, int start, int end, Settings settings) {
	if (samples.empty() || samples.back().ms == std::numeric_limits<int>::max() || samples.front().ms >= end || samples.back().ms < start) throw std::invalid_argument("no_overlap");
	int origin = std::min(start, samples.front().ms);
	auto curve = BuildCurve(samples, origin, std::max(end, samples.back().ms + 1), settings);
	return PreviewCurve(tree, curve, samples, start, end, false, settings.base)->Source();
}
std::pair<int, int> EventTimes(AssDialogue const& source, AssFadeTiming t, bool timing) {
	return GetAssDialogueTimesForOutput(timing ? agi::Time(t.start_ms) : source.Start,
										timing ? agi::Time(t.end_ms) : source.End, AssTimeOutputMode::LegacyRounding);
}
}
video_analysis::LayerPlan OutlineLayers(AssFile const& file, AssDialogue const& source, AssFadeTiming t, bool timing) {
	auto [start, end] = EventTimes(source, t, timing);
	auto tree = ass::ParseDialogueText(source.Text.get());
	auto state = ass::Evaluate(tree, {.target = ass::Target::Libass, .relative_ms = 0, .duration_ms = end - start});
	return PlanLayers(file, source, state.position.has_value(), {{start, end}});
}
video_analysis::Output Plan(AssFile& file, AssDialogue const& source, AssFadeTiming t, std::span<video_analysis::Sample const> samples, Options options) {
	Output output{.text = source.Text.get()};
	auto [start, end] = EventTimes(source, t, options.timing);
	if (options.timing && (start != source.Start || end != source.End)) output.timing = {{start, end}};
	if (end <= start) throw std::invalid_argument("invalid_timing");
	if (options.fade && (t.fade_in_ms || t.fade_out_ms)) {
		auto tree = ass::ParseDialogueText(output.text);
		if (ass::FindTag(tree, {.name = "alpha", .nested = true})) throw std::invalid_argument("animated_alpha");
		if (options.round) t = RoundAssFadeTimingToCentiseconds(t);
		if (options.timing) {
			int full_in = t.start_ms + t.fade_in_ms, full_out = t.end_ms - t.fade_out_ms;
			if (t.fade_in_ms) t.fade_in_ms = std::clamp(full_in - start, 0, end - start);
			if (t.fade_out_ms) t.fade_out_ms = std::clamp(end - full_out, 0, end - start - t.fade_in_ms);
			t.start_ms = start;
			t.end_ms = end;
		}
		output.text = Fade(output.text, t, start, end);
	}
	if (!options.blur) return output;
	if (!source.Effect.get().empty()) throw std::invalid_argument("event_effect");
	auto tree = ass::ParseDialogueText(output.text);
	auto style = file.GetStyle(source.Style.get());
	auto evaluated = ass::Evaluate(tree, {.target = ass::Target::Libass, .event = {.border = style ? style->outline_w : 0.}, .relative_ms = 0, .duration_ms = end - start});
	if (evaluated.runs.empty()) throw std::invalid_argument("empty_text");
	Settings settings{.base = evaluated.runs.front().blur.number.value_or(0), .scale = options.scale};
	if (options.outline) {
		if (!style || style->borderstyle != 1 || !std::ranges::any_of(evaluated.runs, [](auto const& run) { return run.x.number.value_or(0) > 0 || run.y.number.value_or(0) > 0; })) throw std::invalid_argument("outline_required");
		auto pair = Split(tree);
		auto layers = OutlineLayers(file, source, t, options.timing);
		output.new_layer = layers.fill ? layers.fill : options.fill_layer;
		if (!output.new_layer || *output.new_layer < source.Layer) throw std::invalid_argument("fill_layer");
		tree = pair.first;
		output.fill = pair.second->Source();
	}
	output.text = Blur(tree, samples, start, end, settings);
	return output;
}
}
