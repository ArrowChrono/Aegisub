#include "auto_blur.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace aegisub::video_analysis {
double BlurScale(int layout_height, int storage_height) {
	// Least-squares straight-edge calibration, see docs/auto-blur.md.
	return 1.13 * layout_height / storage_height;
}
Curve BuildCurve(std::span<Sample const> samples, int start, int end, Settings settings) {
	if (samples.empty() || start < 0 || end <= start || settings.base < 0 || settings.strength < 0 || settings.scale <= 0 || settings.smoothing_ms < 0) throw std::invalid_argument("invalid_curve");
	Curve curve{.origin = start};
	auto n = samples.size();
	std::vector<double> widths(n);
	for (size_t i = 0; i < n; i++) {
		auto const& s = samples[i];
		if (s.frame < 0 || s.fit.width < 0 || s.ms < start || s.ms >= end || (i && (samples[i - 1].ms >= s.ms || samples[i - 1].frame != s.frame - 1))) throw std::invalid_argument("time_quantization");
		auto state = s.fit.failure == Failure::None ? Coverage::Measured : Coverage::Missing;
		widths[i] = state == Coverage::Measured ? s.fit.width : 0;
		if (s.fit.failure == Failure::Weak && i && i + 1 < n) {
			auto const& a = samples[i - 1];
			auto const& b = samples[i + 1];
			if (a.fit.failure == Failure::None && b.fit.failure == Failure::None && b.ms > a.ms && b.ms - a.ms <= 120 && std::hypot(a.fit.dx - b.fit.dx, a.fit.dy - b.fit.dy) < 2 && std::abs(a.fit.width - b.fit.width) < 1) {
				widths[i] = std::lerp(a.fit.width, b.fit.width, static_cast<double>(s.ms - a.ms) / (b.ms - a.ms));
				state = Coverage::Interpolated;
			}
		}
		curve.coverage.push_back(state);
	}
	for (size_t i = 0; i < n; i++) {
		double total = widths[i], weight = 1;
		// A sharp reference must still read back as the base on the next application.
		if (widths[i] > 0 && settings.smoothing_ms)
			for (int direction : {-1, 1}) {
				for (auto j = i + direction; j < n && curve.coverage[j] != Coverage::Missing; j += direction) {
					auto distance = std::abs(samples[i].ms - samples[j].ms);
					if (distance >= settings.smoothing_ms) break;
					double w = 1. - static_cast<double>(distance) / settings.smoothing_ms;
					total += widths[j] * w;
					weight += w;
				}
			}
		auto value = std::hypot(settings.base, total / weight * settings.scale * settings.strength);
		if (!std::isfinite(value)) throw std::invalid_argument("invalid_width");
		curve.values.push_back(std::round(value * 1000) / 1000);
		curve.changed |= value - settings.base > .025;
	}
	curve.initial = curve.values.front();
	// Split at the worst real-time interpolation error. Pin both sides of every hole.
	std::vector<bool> keep(n);
	keep.front() = keep.back() = true;
	for (size_t i = 1; i < n; i++)
		if ((widths[i] == 0) != (widths[i - 1] == 0)) keep[i] = keep[i - 1] = true;
	for (size_t first = 0; first + 1 < n;) {
		size_t last = first + 1;
		while (!keep[last]) last++;
		double worst = .025;
		size_t split = 0;
		for (auto i = first + 1; i < last; i++) {
			auto t = static_cast<double>(samples[i].ms - samples[first].ms) / (samples[last].ms - samples[first].ms);
			double error = std::abs(curve.values[i] - std::lerp(curve.values[first], curve.values[last], t));
			if (error > worst) {
				worst = error;
				split = i;
			}
		}
		if (split) {
			keep[split] = true;
			continue;
		}
		if (curve.values[first] != curve.values[last]) curve.windows.push_back({.start = samples[first].ms - start, .end = samples[last].ms - start, .value = curve.values[last]});
		first = last;
	}
	return curve;
}

BlurReadbackError::BlurReadbackError(ass::Target model, int index, double value, std::optional<double> measured)
	: std::invalid_argument("blur_readback"), target(model), frame(index), expected(value), actual(measured) {}

ass::Snapshot PreviewCurve(ass::Snapshot const& tree, Curve const& curve, std::span<Sample const> samples,
						   int start, int end, bool replace_animation, std::optional<double> reject_base) {
	if (start < 0 || start >= end || samples.empty() || samples.size() != curve.values.size()) throw std::invalid_argument("invalid_curve");
	// A ramp can cross the event even when both measured endpoints lie outside.
	int origin = curve.origin;
	double previous = curve.initial, initial = previous;
	std::vector<ass::BlurWindow> windows;
	for (auto w : curve.windows) {
		int a = w.start + origin, b = w.end + origin;
		auto at = [&](int ms) { return std::lerp(previous, w.value, static_cast<double>(std::clamp(ms, a, b) - a) / (b - a)); };
		if (a <= start) initial = at(start);
		if (b > start && a < end) windows.push_back({.start = std::max(a, start) - start, .end = std::min(b, end) - start, .value = at(end)});
		previous = w.value;
	}
	if (reject_base && (!curve.changed || (windows.empty() && std::abs(initial - *reject_base) < .025))) throw std::invalid_argument("no_blur");
	auto result = ass::PreviewBlurCurve(tree, end - start, initial, windows, replace_animation);
	for (auto target : {ass::Target::Libass, ass::Target::VSFilter})
		for (size_t i = 0; i < samples.size(); ++i) {
			int ms = samples[i].ms;
			if (ms < start || ms >= end) continue;
			auto read = ass::Evaluate(result, {.target = target, .relative_ms = ms - start, .duration_ms = end - start}, ass::EvaluateMode::ValuesOnly);
			for (auto const& run : read.runs)
				if (!run.blur.number || std::abs(*run.blur.number - curve.values[i]) > .026) throw BlurReadbackError(target, samples[i].frame, curve.values[i], run.blur.number);
		}
	return result;
}

std::pair<ass::Snapshot, ass::Snapshot> Split(ass::Snapshot const& source) {
	auto [lower, upper] = ass::PreviewOutlineLayers(source);
	for (auto target : {ass::Target::Libass, ass::Target::VSFilter}) {
		for (auto const& op : ass::Bind(*source, target)) {
			auto const& tag = source->Tags().at(op.node);
			if (op.binding != ass::Binding::Exact || op.definition == ass::Lookup("r") || (op.writes & ass::field::Karaoke) ||
				((op.transform || tag.block) && (op.writes & (ass::field::Alpha1 | ass::field::Alpha2 | ass::field::Border | ass::field::Shadow)))) throw std::invalid_argument("layer_conflict");
		}
		for (auto const& tree : {lower, upper}) {
			auto line = ass::Evaluate(tree, {.target = target, .relative_ms = 0});
			for (auto const& run : line.runs) {
				if (tree == lower ? (run.alpha[0].number != 255 || run.alpha[1].number != 255) : (run.x.number != 0 || run.y.number != 0 || run.attributes.shadow_x.number != 0 || run.attributes.shadow_y.number != 0)) throw std::invalid_argument("layer_conflict");
			}
		}
	}
	return {lower, upper};
}
void Output::Install(AssFile& file, AssDialogue& first, AssDialogue *second) const {
	if (timing && (second || timing->first < 0 || timing->first >= timing->second)) throw std::invalid_argument("invalid_timing");
	if ((second && new_layer) || second == &first || (second || new_layer) != !fill.empty()) throw std::invalid_argument("invalid_layer_plan");
	// Finish potentially allocating string interning before touching either row.
	decltype(first.Text) primary(text), secondary(fill);
	if (new_layer) {
		auto extra = std::make_unique<AssDialogue>(first);
		extra->Text = secondary;
		extra->Layer = *new_layer;
		if (timing) {
			extra->Start = timing->first;
			extra->End = timing->second;
		}
		file.Events.insert(std::next(file.iterator_to(first)), *extra);
		extra.release();
	}
	if (timing) {
		first.Start = timing->first;
		first.End = timing->second;
	}
	first.Text = primary;
	if (second) second->Text = secondary;
}
void Output::Commit(AssFile& file, AssDialogue& first, AssDialogue *second, std::string const& description) const {
	if (!timing && !new_layer && text == first.Text.get() && (!second || fill == second->Text.get())) return;
	Install(file, first, second);
	file.Commit(description, (timing ? AssFile::COMMIT_DIAG_TIME : 0) | AssFile::COMMIT_DIAG_TEXT | (new_layer ? AssFile::COMMIT_DIAG_ADDREM : 0));
}
LayerPlan PlanLayers(AssFile const& file, AssDialogue const& source, bool positioned, std::optional<std::pair<int, int>> timing) {
	LayerPlan result;
	bool crosses = source.Layer == std::numeric_limits<int>::max();
	bool before = true;
	for (auto const& line : file.Events) {
		if (&line == &source) {
			before = false;
			continue;
		}
		if (line.Comment || (timing ? line.End <= timing->first || line.Start >= timing->second : !line.CollidesWith(&source))) continue;
		auto delta = static_cast<int64_t>(line.Layer) - source.Layer;
		if (delta != 0 && delta != 1) continue;
		result.overlapping_rows.emplace_back(line.Row, line.Layer);
		// Inserting after the source at L+1 can cross a later L row or
		// an earlier L+1 row. Same-layer adjacency preserves both orders.
		crosses |= before ? delta == 1 : delta == 0;
	}
	if (positioned) result.fill = crosses ? source.Layer : source.Layer + 1;
	return result;
}
}
