#include "path_metrics.h"

#include "../ass/path_layout.h"
#include "../ass_dialogue.h"
#include "../translation_service.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>

#include "../ass/syntax_tree.h"
#include "../ass_file.h"
#include "../ass_info.h"
#include "../ass_parse_error.h"
#include "../ass_style.h"

namespace aegisub::path_layout {
namespace {
MeasuredRun Unavailable() {
	return {.error = _("No reliable Kasane metrics for this font or space. Use equal spacing and script anchors.")};
}

std::optional<Metrics> ReadMetrics(measure::Layout const& layout, std::string_view expected) {
	if (layout.lines.size() != 1 || !layout.lines.front().metrics) return {};
	auto const& line = *layout.lines.front().metrics;
	if (line.advance <= 0 || line.ascent <= 0 || line.descent < 0) return {};
	double advance = 0;
	for (auto const& run : layout.runs) {
		if (std::string_view(run.content) == "background") continue;
		if (std::string_view(run.content) != "text" || !run.font_valid || !run.node.metrics || run.node.metrics->advance < 0 || run.text.empty() || !expected.starts_with(run.text)) return {};
		expected.remove_prefix(run.text.size());
		advance += run.node.metrics->advance;
	}
	if (!expected.empty() || !std::isfinite(advance) || std::abs(advance - line.advance) > 1e-6) return {};
	return line;
}
struct MeasurementContext {
	measure::AssMeasurementService service{measure::Backend::Kasane};
	std::string script;
	int width = 0, height = 0;

	explicit MeasurementContext(AssFile const& file) {
		if (measure::AssMeasurementService::HasExternalFonts(file)) return;
		file.GetResolution(ScriptResolutionType::PlayRes, width, height);
		if (width <= 0 || height <= 0) return;
		script = "\xef\xbb\xbf[Script Info]\n";
		for (auto const& info : file.Info) script += info.GetEntryData() + "\n";
		if (file.GetScriptInfo("PlayResX").empty() && file.GetScriptInfo("PlayResY").empty())
			script += "PlayResX: " + std::to_string(width) + "\nPlayResY: " + std::to_string(height) + "\n";
		script += "[V4+ Styles]\n";
		for (auto const& style : file.Styles) script += style.RenderedDefinition().GetEntryData() + "\n";
		script += "[Events]\n";
	}
};

struct MeasurementEvent {
	std::string entry, visible;
	bool positioned;
	Metrics metrics{};
};

std::optional<MeasurementEvent> PrepareEvent(AssFile const& file, AssDialogue const& input) {
	AssDialogue line(static_cast<AssDialogueBase const&>(input));
	// The splitter uses an empty string for one reserved space. Kasane trims
	// ordinary spaces at line ends, so measure one hard space in its place.
	if (line.Text.get().empty()) line.Text = "\\h";
	auto inspection = Inspect(file, line, true);
	if (!inspection.error.empty() || inspection.units.size() != 1) return {};
	auto tree = ass::ParseDialogueText(line.Text.get(), ass::LeafMode::Omit);
	std::string visible;
	for (auto const& block : tree->Blocks()) {
		if (block.kind != ass::BlockKind::Text) continue;
		auto text = tree->Slice(block.span);
		// Kasane trims a leading literal space even when a combining mark follows it.
		// Measure the same cluster with an ASS hard space, preserving the suffix.
		if (text == " " || text.starts_with("\xc2\xa0")) {
			auto copy = tree->Source();
			auto length = text == " " ? 1u : 2u;
			copy.replace(block.span.start, length, "\\h");
			line.Text = copy;
			text = std::string_view(line.Text.get()).substr(block.span.start, block.span.length - length + 2);
		}
		if (text.starts_with("\\h")) {
			visible += "\xc2\xa0";
			text.remove_prefix(2);
		}
		visible += text;
	}
	return MeasurementEvent{.entry = line.GetEntryData(), .visible = std::move(visible), .positioned = inspection.position.has_value()};
}

bool MeasureEvents(MeasurementContext& context, AssDialogue const& line, std::span<MeasurementEvent> events) {
	auto script = context.script;
	for (auto const& event : events) {
		script += event.entry;
		script += '\n';
	}
	auto layouts = context.service.MeasureLines(script, {.width = context.width, .height = context.height}, static_cast<int>(line.Start), events.size());
	if (layouts.size() != events.size()) return false;
	for (size_t i = 0; i < events.size(); ++i) {
		auto metrics = ReadMetrics(layouts[i], events[i].visible);
		if (!metrics) return false;
		events[i].metrics = *metrics;
	}
	return true;
}

MeasuredRun MeasureAtScale(AssFile const& file, AssDialogue const& line, std::vector<std::string> const& texts, double factor, MeasurementContext& context) {
	if (context.script.empty()) return Unavailable();
	MeasuredRun result;
	result.texts.reserve(texts.size());
	AssDialogue unit(static_cast<AssDialogueBase const&>(line));
	// Within one line and scale, identical complete ASS events share all
	// measurement inputs, including style overrides and reserved spaces.
	std::unordered_map<std::string_view, size_t> seen;
	std::vector<MeasurementEvent> events;
	std::vector<size_t> order;
	order.reserve(texts.size());
	for (auto const& text : texts) {
		auto [it, inserted] = seen.emplace(text, result.texts.size());
		if (!inserted) {
			result.texts.push_back(result.texts[it->second]);
			order.push_back(order[it->second]);
			continue;
		}
		order.push_back(events.size());
		unit.Text = text;
		if (factor != 1) {
			auto scaled = ScaleWidth(file, unit, factor);
			if (!scaled.error.empty()) return {.error = std::move(scaled.error)};
			unit.Text = scaled.text;
		}
		try {
			auto event = PrepareEvent(file, unit);
			if (!event) return Unavailable();
			events.push_back(std::move(*event));
		}
		catch (SubtitleFormatParseError const&) {
			return Unavailable();
		}
		result.texts.push_back(unit.Text.get());
	}
	// Explicitly positioned events bypass ASS collision placement. Keep automatic
	// events isolated so their baselines cannot be shifted by another unit.
	constexpr size_t batch_limit = 256;
	for (size_t first = 0; first < events.size();) {
		size_t end = first + 1;
		if (events[first].positioned)
			while (end < events.size() && events[end].positioned && end - first < batch_limit) ++end;
		if (!MeasureEvents(context, line, std::span(events).subspan(first, end - first)))
			return Unavailable();
		first = end;
	}
	result.metrics.reserve(texts.size());
	for (auto index : order) {
		result.metrics.push_back(events[index].metrics);
		result.advance += events[index].metrics.advance;
	}
	return result;
}
}

std::optional<Metrics> Measure(AssFile const& file, AssDialogue const& line) {
	auto run = MeasureRun(file, line, {line.Text.get()});
	if (run.metrics.empty()) return {};
	return run.metrics.front();
}

MeasuredRun MeasureRun(AssFile const& file, AssDialogue const& line, std::vector<std::string> const& texts) {
	MeasurementContext context(file);
	return MeasureAtScale(file, line, texts, 1, context);
}

MeasuredRun FitWidth(AssFile const& file, AssDialogue const& line, MeasuredRun const& original, double target) {
	auto failure = [] { return MeasuredRun{.error = _("The measured text does not fit. Adjust the path or spacing.")}; };
	if (!(target > 0 && std::isfinite(target) && original.advance > 0)) return failure();
	if (original.advance <= target && target - original.advance <= .05) return original;

	// Measured advances are quantized. Bracket the transition instead of
	// oscillating across it, retaining the actual text of the lower step.
	double factor = target / original.advance;
	double low = 0, high = 0;
	MeasurementContext context(file);
	MeasuredRun best;
	for (int i = 0; i < 16; ++i) {
		auto candidate = MeasureAtScale(file, line, original.texts, factor, context);
		if (!candidate.error.empty()) return candidate;
		double delta = target - candidate.advance;
		if (delta >= 0) {
			if (delta <= .05) return candidate;
			low = factor;
			best = std::move(candidate);
		}
		else
			high = factor;
		if (low && high) {
			if ((high - low) * original.advance <= .01) return best;
			factor = std::midpoint(low, high);
		}
		else {
			double step = std::max(std::abs(delta), std::ldexp(.05, i)) / original.advance;
			factor = delta > 0 ? factor + step : std::max(factor / 2, factor - step);
		}
	}
	// Many equal advances can jump together. Keep the measured lower step
	// even if the bracket has not reached subpixel precision yet.
	if (low && high) return best;
	return failure();
}
}