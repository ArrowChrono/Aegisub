#include "auto_blur.h"
#include "../ass_dialogue.h"
#include "../ass_file.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace aegisub::video_analysis {
namespace {
constexpr int side = 64;
Patch Gaussian(Patch const& source, double sigma) {
	int radius = static_cast<int>(std::ceil(3 * sigma));
	std::vector<double> kernel;
	for (int i = -radius; i <= radius; i++) kernel.push_back(std::exp(-.5 * i * i / (sigma * sigma)));
	auto total = std::accumulate(kernel.begin(), kernel.end(), 0.);
	Patch input = source, output{};
	for (int pass = 0; pass < 2; pass++) {
		for (int y = 0; y < side; y++)
			for (int x = 0; x < side; x++) {
				double sum = 0;
				for (int i = -radius; i <= radius; i++) sum += kernel[i + radius] * input[y * side + std::clamp(x + i, 0, side - 1)];
				output[x * side + y] = static_cast<float>(sum / total);
			}
		input = output;
	}
	return input;
}
// Profiling out positive gain and DC offset gives the unexplained fraction of variance.
struct Moments {
	double x = 0, y = 0, xx = 0, xy = 0, yy = 0, n = 0;
	void Add(double a, double b) {
		x += a;
		y += b;
		xx += a * a;
		xy += a * b;
		yy += b * b;
		n++;
	}
	[[nodiscard]] double Loss() const {
		double a = xx - x * x / n, b = yy - y * y / n, c = xy - x * y / n;
		if (a < n || b < n || c < .08 * a || c > 4 * a) return 1;
		return std::max(0., 1 - c * c / (a * b));
	}
};
double Cubic(double a, double b, double c, double d, double t) { return b + .5 * t * (c - a + t * (2 * a - 5 * b + 4 * c - d + t * (3 * (b - c) + d - a))); }
struct Match {
	double x = 0, y = 0, loss = 1, gain = 0;
	std::array<double, 4> blocks{};
};
Match Compare(Patch const& ref, Patch const& target, double dx, double dy) {
	// Resample the reference. Interpolating the observation would itself add
	// apparent defocus to every fractional translation.
	int ix = static_cast<int>(std::floor(-dx)), iy = static_cast<int>(std::floor(-dy));
	double u = -dx - ix, v = -dy - iy;
	Moments all, blocks[4];
	for (int y = 16; y < 48; y++)
		for (int x = 16; x < 48; x++) {
			auto p = ref.data() + (y + iy) * side + x + ix;
			auto row = [&](int k) {
				auto q = p + k * side;
				return Cubic(q[-1], q[0], q[1], q[2], u);
			};
			double b = target[y * side + x], a = u == 0 && v == 0 ? *p : Cubic(row(-1), row(0), row(1), row(2), v);
			all.Add(a, b);
			blocks[2 * (y >= 32) + (x >= 32)].Add(a, b);
		}
	Match result{.x = dx, .y = dy, .loss = all.Loss()};
	if (result.loss < 1) result.gain = (all.xy - all.x * all.y / all.n) / (all.xx - all.x * all.x / all.n);
	for (int i = 0; i < 4; i++) result.blocks[i] = blocks[i].Loss();
	return result;
}
}
Reference::Reference(Patch const& patch) {
	double energy = 0, high = 0;
	Moments stats;
	for (int y = 16; y < 48; y++)
		for (int x = 16; x < 48; x++) {
			int i = y * side + x;
			stats.Add(patch[i], patch[i]);
			energy += std::pow(patch[i + 1] - patch[i], 2) + std::pow(patch[i + side] - patch[i], 2);
			high += std::pow(4 * patch[i] - patch[i + 1] - patch[i - 1] - patch[i + side] - patch[i - side], 2);
		}
	if (stats.xx - stats.x * stats.x / stats.n < 36 * stats.n || energy < 4 * stats.n || high < .35 * energy) throw std::invalid_argument("weak_reference");
	templates.push_back(patch);
	for (int i = 1; i <= 21; i++) templates.push_back(Gaussian(patch, i * .2));
	if (Compare(templates[0], templates[6], 0, 0).loss < .01) throw std::invalid_argument("ambiguous_reference");
}
Fit Reference::Measure(Patch const& patch) const {
	Match best;
	// Register at several scales so defocus does not displace a fine-detail peak.
	int seed = 0;
	for (int i : {0, 6, 14, 20})
		for (int y = -4; y <= 4; y++)
			for (int x = -4; x <= 4; x++) {
				auto hit = Compare(templates[i], patch, x, y);
				if (hit.loss < best.loss) {
					best = hit;
					seed = i;
				}
			}
	if (best.loss > .55) return {.width = 0, .failure = Failure::Mismatch};
	for (double step : {.5, .25, .125, .0625}) {
		auto origin = best;
		for (int y = -1; y <= 1; y++)
			for (int x = -1; x <= 1; x++) {
				auto hit = Compare(templates[seed], patch, origin.x + x * step, origin.y + y * step);
				if (hit.loss < best.loss) best = hit;
			}
	}
	std::vector<Match> matches;
	matches.reserve(templates.size());
	for (auto const& image : templates) matches.push_back(Compare(image, patch, best.x, best.y));
	auto peak = std::ranges::min_element(matches, {}, &Match::loss);
	auto index = peak - matches.begin();
	if (peak->loss > .16) return {.width = 0, .failure = Failure::Mismatch};
	if (peak + 1 == matches.end() || peak->loss > .07) return {.width = 0, .failure = Failure::Weak};
	int votes = 0;
	for (int k = 0; k < 4; k++) {
		auto block = std::ranges::min_element(matches, {}, [&](Match const& m) { return m.blocks[k]; });
		if (block->blocks[k] < .1 && std::abs(block - peak) <= 2) votes++;
	}
	if (votes < 3) return {.width = 0, .failure = Failure::Weak};
	for (auto it = matches.begin(); it != matches.end(); ++it)
		if (std::abs(it - peak) >= 3 && it->loss - peak->loss < .0004 + .04 * peak->loss) return {.width = 0, .failure = Failure::Weak};
	// A broader template must explain substantially more than the residual
	// noise floor. Compression alone can otherwise win the first nonzero bin.
	bool sharp = index <= 1 || matches.front().loss <= 1.5 * peak->loss;
	return {.width = sharp ? 0. : index * .2, .dx = best.x, .dy = best.y, .gain = sharp ? matches.front().gain : peak->gain};
}

double BlurScale(std::string_view backend, int layout_height, int storage_height) {
	// Least-squares straight-edge calibration, see docs/auto-blur.md.
	double units = backend == "libass" ? 1.133 : backend == "CSRI/Kasane" ? 1.126 : 1.;
	return units * layout_height / storage_height;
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
