#include "style_match.h"
#include "document_edit.h"
#include "geometry_source.h"
#include "workspace.h"
#include "../ass_dialogue.h"
#include "../ass_time_projection.h"
#include "../ass_style_resolution.h"
#include "measure.h"
#include "../translation_service.h"
#include "publish_edit.h"
#include <libaegisub/ass/text.h>
#include <libaegisub/background_runner.h>
#include <libaegisub/exception.h>
#include <libaegisub/icu.h>
#include <libaegisub/unicode.h>
#include <algorithm>
#include <cmath>
#include <sstream>

namespace aegisub::ass {
namespace {
namespace f = field;
namespace sr = ass_style_resolution;
constexpr std::array models{Target::Libass, Target::VSFilter};
constexpr Fields allowed = f::Size | f::Border | f::Blur | f::Edge | f::Shadow | f::Colors | f::Alpha;
using Values = std::map<Fields, double>;
struct Line {
	std::array<Evaluation, 2> views;
	int style = -1;
	std::string body;
	[[nodiscard]] Run const& First() const { return views.front().runs.front(); }
};
void Require(bool ok, std::string const& reason) {
	if (!ok) throw std::invalid_argument(reason);
}
std::string Model(Target t) { return t == Target::Libass ? "libass: " : "VSFilter: "; }
Line Read(EventCapture& capture, AssDialogue const& row) {
	Require(!row.Comment && row.Effect.get().empty() && row.End > row.Start,
			_("Select dialogue with positive duration and empty Effect."));
	auto tree = ParseDialogueText(row.Text.get(), LeafMode::Omit);
	Line line;
	for (auto const& block : tree->Blocks()) {
		if (block.kind == BlockKind::Text && line.body.empty())
			line.body = tree->Slice(block.span);
		else
			Require(block.kind == BlockKind::Override && line.body.empty(),
					_("Only leading overrides and a single static text run are supported."));
	}
	auto events = capture.CaptureTargets(row, tree, models);
	Require(events.size() == models.size(), _("Both rendering targets are required."));
	for (size_t i = 0; i < models.size(); ++i) {
		auto const& e = events[i];
		auto target = models[i];
		auto prefix = Model(target);
		Require(e.context.target == target && e.context.styles_complete && e.event_style >= 0 &&
					(!i || line.style == e.event_style) && e.context.event.border_style == 1,
				prefix + _("Expected a resolved ordinary outline style shared by both targets."));
		line.style = e.event_style;
		auto& v = line.views[i];
		v = e.At(std::nullopt);
		Require(!v.damage && !v.uncertain_line && v.issues.empty() && tree->Diagnostics().empty() &&
					!HasUnmodeledMarkup(target, *tree) && v.runs.size() == 1 && !v.runs.front().timed &&
					v.Layout().level && v.alignment.number && tree->Slice(v.runs.front().text) == line.body,
				prefix + _("Unresolved, dynamic or ambiguous text."));
		size_t index = 0;
		for (auto const& block : tree->Blocks())
			if (block.kind == BlockKind::Override) {
				size_t pos = block.span.start + 1;
				while (index < v.operations.size() && v.operations[index].consumed.start < block.span.End()) {
					auto const& op = v.operations[index++];
					auto const& tag = tree->Tags().at(op.node);
					Require(op.definition && op.binding == Binding::Exact && !op.transform && op.consumed == tag.span &&
								tag.span.start == pos,
							prefix + _("Cannot separate mixed or inexact overrides."));
					auto mask = op.definition->writes;
					Require(mask &&
								!(mask & ~(allowed | f::Font | f::Scale | f::Encoding | f::Weight | f::Italic |
										   f::Underline | f::Strike | f::Spacing | f::Position | f::Alignment)) &&
								op.definition->name != "move" &&
								(!(mask & (f::Position | f::Alignment)) || ExactGeometryCommand(*tree, op, target)),
							prefix + _("Unsupported command") + " " + std::string(tree->Slice(tag.name)));
					pos = tag.span.End();
				}
				Require(pos + 1 == block.span.End(), prefix + _("Cannot separate mixed overrides."));
			}
		Require(index == v.operations.size() && v.runs.front().attributes.angle_z.number == 0,
				prefix + _("Rotated or ambiguous text is unsupported."));
	}
	for (Fields bit = 1; bit <= f::Style; bit <<= 1)
		Require(line.First().SameValue(line.views.back().runs.front(), bit),
				_("libass and VSFilter disagree about a style field.") + " " + std::to_string(bit));
	return line;
}
double Number(Run const& run, Fields key) {
	auto const& p = run.At(key);
	Require(p.state == ValueState::Known && p.number && std::isfinite(*p.number),
			_("Unknown style value.") + " " + std::to_string(key));
	return *p.number;
}
AssStyle Sample(Run const& r) {
	AssStyle s;
	s.font = r.font.family.get();
	s.fontsize = Number(r, f::Size);
	s.scalex = Number(r, f::ScaleX);
	s.scaley = Number(r, f::ScaleY);
	s.spacing = Number(r, f::Spacing);
	s.encoding = static_cast<int>(Number(r, f::Encoding));
	auto weight = Number(r, f::Weight);
	Require(weight == 0 || weight == 1, _("Custom font weight cannot be measured."));
	s.bold = weight == 1;
	s.italic = Number(r, f::Italic) != 0;
	return s;
}
std::string MatchTag(Fields key, double value) {
	static std::map<Fields, std::string> const names{
		{f::Size, "fs"}, {f::BorderX, "xbord"}, {f::BorderY, "ybord"}, {f::ShadowX, "xshad"}, {f::ShadowY, "yshad"}, {f::Edge, "be"}, {f::Blur, "blur"}, {f::Color1, "1c"}, {f::Color2, "2c"}, {f::Color3, "3c"}, {f::Color4, "4c"}, {f::Alpha1, "1a"}, {f::Alpha2, "2a"}, {f::Alpha3, "3a"}, {f::Alpha4, "4a"}};
	auto const& name = names.at(key);
	auto tag = "\\" + name;
	if (key == f::Edge) {
		Require(value >= 0 && value <= 100 && value == std::trunc(value), _("Invalid edge blur passes."));
		return tag + std::to_string(static_cast<int>(value));
	}
	if (key & f::Shadow) return tag + (value < 0 ? "-" : "") + FormatAbsolute("bord", std::abs(value));
	return tag + FormatAbsolute(name, value);
}
Fields SetStyle(AssStyle& s, Values const& values) {
	Fields stored = 0;
	if (values.contains(f::Size)) {
		s.fontsize = values.at(f::Size);
		stored |= f::Size;
	}
	auto pair = [&](Fields x, Fields y, double& dest) {
		if (values.contains(x) && values.contains(y) && values.at(x) == values.at(y) && values.at(x) >= 0) {
			dest = values.at(x);
			stored |= x | y;
		}
	};
	pair(f::BorderX, f::BorderY, s.outline_w);
	pair(f::ShadowX, f::ShadowY, s.shadow_w);
	std::array colors{&s.primary, &s.secondary, &s.outline, &s.shadow};
	for (size_t i = 0; i < 4; ++i) {
		auto c = f::Color1 << i, a = f::Alpha1 << i;
		auto& out = *colors[i];
		if (values.contains(c)) {
			auto v = static_cast<unsigned>(values.at(c));
			out.r = v & 255;
			out.g = (v >> 8) & 255;
			out.b = (v >> 16) & 255;
			stored |= c;
		}
		if (values.contains(a)) {
			out.a = static_cast<unsigned char>(values.at(a));
			stored |= a;
		}
	}
	return stored;
}
void SerializeMatch(AssStyle& proposed, AssStyle const& original) {
	// Existing in-memory decimals may carry more precision than the ASS writer.
	// Compare those fields to their original wire values without rounding the live style.
	auto expected = proposed;
	auto rendered = original.RenderedDefinition();
	for (auto member : {&AssStyle::fontsize, &AssStyle::scalex, &AssStyle::scaley, &AssStyle::spacing,
						&AssStyle::angle, &AssStyle::outline_w, &AssStyle::shadow_w}) {
		if (proposed.*member == original.*member) expected.*member = rendered.*member;
	}
	proposed.UpdateData();
	Require(proposed.name == original.name && proposed.font == original.font &&
				expected == AssStyle(proposed.GetEntryData()),
			_("The requested value did not survive serialization."));
}
bool SelectChanges(Line const& before, Values& values, bool new_style) {
	Fields changed = 0;
	for (auto [key, value] : values)
		if (Number(before.First(), key) != value) changed |= key;
	if (!changed) return false;
	if (!new_style) {
		// Removing a combined override also removes its unchanged axis or channels.
		// Rewrite those together only if the whole tag was authorized.
		for (auto const& op : before.views.front().operations)
			if (op.definition->writes & changed) changed |= op.definition->writes;
		std::erase_if(values, [changed](auto const& item) {
			return !(item.first & changed);
		});
	}
	return true;
}
std::string Rewrite(Line const& line, Values const& values, Fields stored) {
	Fields mask = 0;
	std::string tags;
	for (auto [bit, value] : values) {
		mask |= bit;
		if (!(bit & stored)) tags += MatchTag(bit, value);
	}
	auto const& view = line.views.front();
	std::string result, keep;
	size_t block = 0;
	for (auto const& op : view.operations) {
		auto const& node = view.tree->Tags()[op.node];
		if (node.block != block) {
			if (!keep.empty()) result += "{" + keep + "}";
			keep.clear();
			block = node.block;
		}
		auto writes = op.definition->writes;
		if (!(writes & mask))
			keep += view.tree->Slice(node.span);
		else
			Require(!(writes & ~mask), _("A combined tag also controls a locked field."));
	}
	keep += tags;
	if (!keep.empty()) result += "{" + keep + "}";
	return result + line.body;
}
void Verify(Line const& src, Line const& candidate, Values const& wanted) {
	for (size_t i = 0; i < models.size(); ++i) {
		auto const& a = src.views[i];
		auto const& b = candidate.views[i];
		auto prefix = Model(models[i]);
		Require(src.body == candidate.body && a.Layout().level == b.Layout().level &&
					a.alignment.number == b.alignment.number,
				prefix + _("Text, alignment or positioning classification changed."));
		auto const& before = a.runs.front();
		auto const& after = b.runs.front();
		for (Fields bit = 1; bit <= f::Style; bit <<= 1) {
			if (wanted.contains(bit))
				Require(std::abs(Number(after, bit) - wanted.at(bit)) < 1e-6,
						prefix + _("The requested value did not survive serialization.") + " " + std::to_string(bit));
			else
				Require(before.SameValue(after, bit),
						prefix + _("A locked value changed.") + " " + std::to_string(bit));
		}
		auto protectedTags = [&](Evaluation const& v) {
			std::vector<std::string_view> tags;
			for (auto const& op : v.operations) {
				auto writes = op.definition->writes;
				for (auto [key, value] : wanted) writes &= ~key;
				if (writes) tags.push_back(v.tree->Slice(op.consumed));
			}
			return tags;
		};
		Require(protectedTags(a) == protectedTags(b), prefix + _("The source of a locked property changed."));
	}
}
void AppendSamples(std::string const& text, std::vector<std::string>& samples) {
	for (auto glyph : agi::unicode::graphemes(text)) {
		size_t offset = 0;
		if (!u_isalnum(agi::unicode::next(glyph, offset))) continue;
		samples.emplace_back(glyph);
		if (samples.size() == 12) break;
	}
}
std::string JoinSamples(std::vector<std::string> const& samples) {
	std::string result;
	// Repeat the entire short set to preserve equal weights in the median.
	int copies = samples.size() == 1 ? 3 : samples.size() == 2 ? 2
															   : 1;
	for (int i = 0; i < copies; ++i) {
		for (auto const& glyph : samples) {
			if (!result.empty()) result += '|';
			result += glyph;
		}
	}
	return result;
}
}
std::string PlainMatchSamples(std::string const& text) {
	std::vector<std::string> samples;
	AppendSamples(text, samples);
	return JoinSamples(samples);
}
std::pair<std::string, std::string> MatchSamples(AssFile& file, int reference, std::optional<int> target,
												 std::set<AssDialogue *> const& selected, std::string source) {
	auto graph = sr::BuildStyleDefinitions(file);
	std::vector<std::string> from, to;
	for (auto& line : file.Events) {
		if (line.Comment) continue;
		if (line.Id != reference) {
			if (to.size() == 12 || !selected.contains(&line)) continue;
			if (target) {
				auto [a, b] = graph.Event(line.Style.get());
				if (a != b || a.row != *target || a.reason != sr::Reason::Direct) continue;
			}
		}
		auto& samples = line.Id == reference ? from : to;
		auto text = line.GetStrippedText();
		for (size_t i = 0; i + 1 < text.size(); ++i) {
			if (text[i] == '\\' && agi::ass::ClassifyTextEscape(text[i + 1]) != agi::ass::TextEscape::Unrecognized)
				text[++i] = ' ';
		}
		AppendSamples(text, samples);
	}
	if (source.empty()) source = JoinSamples(from.empty() ? to : from);
	if (source.empty()) source = "H|M|E";
	return {source, to.empty() ? source : JoinSamples(to)};
}
MatchSource::MatchSource(AssFile& file, MatchRequest const& options)
	: request(options), script(file, {}), styles(file.Styles.begin(), file.Styles.end()),
	  fonts(file.GetTransientFonts()), generation(measure::AssMeasurementService::FontGeneration()) {
	for (auto const& row : file.Events) lines.emplace_back(row);
}
SharedStyleMatch::SharedStyleMatch(AssFile& file, MatchRequest const& options, int target)
	: MatchSource(file, options), index(target), candidate(styles.at(index)) {
	Require((request.apply_inline || request.targets.empty()) && !request.new_styles &&
				(request.fields || request.vertical_margin || request.apply_inline) &&
				!(request.fields & ~(allowed | f::Spacing)) && request.ratio > 0 && request.ratio <= 10 &&
				(!request.fit_width || ((request.fields & f::Size) && request.axis == ink::Axis::Height)),
			_("Invalid fields, ratio or selection."));
	auto graph = sr::BuildStyleResolutionGraph(file);
	// Changing equality between duplicate definitions can reassign VSFilter aliases.
	Require(std::ranges::count(graph.styles, graph.styles.at(index).definition_key, &sr::StyleRecord::definition_key) == 1 &&
				graph.Editable(candidate.name) == graph.styles.at(index).style && candidate.borderstyle == 1 && candidate.angle == 0,
			_("Expected a resolved ordinary outline style shared by both targets."));
	std::set<int> selected(request.targets.begin(), request.targets.end());
	std::vector<sr::StyleUsage const *> authorized;
	AssDialogue const *last = nullptr;
	for (auto const& usage : graph.usages) {
		if (usage.comment) continue;
		auto [a, b] = usage.targets;
		Require(a.reason != sr::Reason::Unknown && b.reason != sr::Reason::Unknown &&
					(a.row == index) == (b.row == index),
				_("Ambiguous style reference.") + " #" + std::to_string(usage.line_number));
		if (a.row != index || usage.line == last) continue;
		last = usage.line;
		if (usage.kind == sr::StyleUsageKind::EventStyle && a.reason == sr::Reason::Direct &&
			b.reason == sr::Reason::Direct && last->Id != request.reference && selected.contains(last->Id))
			authorized.push_back(&usage);
		auto [start, end] = GetAssDialogueTimesForOutput(last->Start, last->End, AssTimeOutputMode::LegacyRounding);
		starts.push_back(start);
		ends.push_back(std::max(start, end));
		if (last->Text.get().find("{\\") != std::string::npos) ++overrides;
	}
	std::ranges::sort(starts);
	std::ranges::sort(ends);
	auto row = std::ranges::find_if(file.Events, [&](auto const& line) { return line.Id == request.reference; });
	Require(row != file.Events.end(), _("Reference line changed."));
	EventCapture capture(file);
	auto ref = Read(capture, *row);
	auto const& run = ref.First();
	auto sbas = file.GetScriptInfo("ScaledBorderAndShadow");
	if (request.fields & (f::Border | f::Blur | f::Shadow))
		Require(sbas == "yes" || sbas == "no" || sbas == "Yes" || sbas == "No",
				_("Specify ScaledBorderAndShadow as yes or no."));
	Values values;
	for (Fields bit = 1; bit <= f::Style; bit <<= 1) {
		if (!(request.fields & bit) || bit == f::Size || bit == f::Spacing) continue;
		auto value = Number(run, bit);
		if (bit & (f::Border | f::Shadow)) value = std::round(value * request.ratio * 1000) / 1000;
		MatchTag(bit, value);
		values[bit] = value;
	}
	auto stored = SetStyle(candidate, values);
	std::erase_if(values, [stored](auto const& item) { return item.first & stored; });
	for (auto [bit, value] : values) {
		if (!request.apply_inline && (bit & (f::Blur | f::Edge)) && value == 0) continue;
		inline_tags += MatchTag(bit, value);
	}
	if (!inline_tags.empty()) inline_tags = "{" + inline_tags + "}";
	if (request.apply_inline && !values.empty()) {
		Require(!authorized.empty(), _("Select dialogue using the target style, then uncheck and recheck inline effects."));
		report = inline_tags + "  " + _("Locked lines") + " (" + std::to_string(authorized.size()) + ")";
		for (auto usage : authorized) {
			auto const& line = *usage->line;
			auto number = "#" + std::to_string(usage->line_number);
			report += " " + number;
			try {
				auto before = Read(capture, line);
				auto wanted = values;
				if (!SelectChanges(before, wanted, false)) continue;
				auto text = Rewrite(before, wanted, 0);
				AssDialogue serialized(StageDialogue(line, text).GetEntryData());
				Require(serialized.Text.get() == text && serialized.Style == line.Style,
						_("Dialogue serialization changed the proposed edit."));
				Verify(before, Read(capture, serialized), wanted);
				inline_edits.emplace(line.Id, std::move(text));
			}
			catch (std::invalid_argument const& e) {
				throw std::invalid_argument(number + " " + e.what());
			}
		}
		report += "\n";
	}
	else if (!inline_tags.empty())
		report = inline_tags + "\n" + _("ASS styles cannot store these tags. Copy them into the target line to use them.") + "\n";
	if (request.vertical_margin) {
		auto alignment = *ref.views.front().alignment.number;
		Require((alignment < 4 || alignment > 6) && (candidate.alignment < 4 || candidate.alignment > 6) &&
					!std::ranges::any_of(ref.views.front().operations, [](auto const& op) { return op.definition->writes & f::Position; }),
				_("Vertical margin requires edge alignment without explicit positioning."));
		candidate.Margin[2] = row->Margin[2] ? row->Margin[2] : styles.at(ref.style).Margin[2];
	}
	if (request.fields & f::Spacing) {
		auto spacing = Number(run, f::Spacing);
		Require(spacing >= 0 && candidate.scalex > 0, _("Unsupported style spacing."));
		candidate.spacing = std::round(spacing * Number(run, f::ScaleX) * request.ratio / candidate.scalex * 1000) / 1000;
	}
	if (candidate.spacing && candidate.alignment % 3 != 1)
		report += _("Trailing spacing can shift centered or right-aligned text. Check \\fsp0 before the final character.") + "\n";
	if (request.fields & f::Size) {
		reference = Sample(run);
		file.GetResolution(ScriptResolutionType::PlayRes, env.play.width, env.play.height);
		file.GetResolution(ScriptResolutionType::LayoutRes, env.layout.width, env.layout.height);
		env.storage = request.storage == ink::Canvas{} ? env.layout : request.storage;
		env.output = request.output == ink::Canvas{} ? env.storage : request.output;
		env.fonts = fonts;
		env.backend = request.backend;
		env.external_fonts = request.backend == measure::Backend::Kasane && measure::AssMeasurementService::HasExternalFonts(file);
		if (auto caps = measure::AssMeasurementService::Describe(request.backend); caps.glyphs)
			version = caps.version;
		else
			report += (request.backend == measure::Backend::Libass ? _("libass unavailable. Font size remains locked.") : _("Kasane unavailable. Font size remains locked."));
	}
	SerializeMatch(candidate, styles[index]);
}
size_t SharedStyleMatch::Visible(int milliseconds) const {
	return (std::ranges::upper_bound(starts, milliseconds) - starts.begin()) -
		   (std::ranges::upper_bound(ends, milliseconds) - ends.begin());
}
void SharedStyleMatch::Measure(MeasurementSession& session) {
	if (!version) return;
	try {
		// Reuse the catalog and renderer, never sample results or font selections.
		auto const& prev = session.environment;
		if (!session.meter || generation != session.generation || version != session.version ||
			env != prev) {
			session = {.environment = env, .generation = generation, .version = version, .meter = std::make_unique<ink::Meter>(env)};
		}
		auto& meter = *session.meter;
		auto fit = meter.Solve(reference, candidate, request.from, request.to, request.ratio, request.axis);
		std::ostringstream details;
		details << fit.reference << " → " << fit.height << " px  \\fs" << fit.size << "\n";
		report += details.str();
		if (!fit.accepted) {
			report += _("Outside tolerance. Size locked.");
			return;
		}
		auto next = candidate;
		next.fontsize = fit.size;
		if (request.fit_width) {
			double goal = meter.MedianInk(reference, request.from, ink::Axis::Width) * request.ratio;
			auto width = meter.MedianInk(next, request.to, ink::Axis::Width);
			auto error = std::abs(width - goal);
			// Rasterized widths are quantized. Recheck the proportional estimate and
			// adjacent pixel steps without changing the selected integer size.
			for (double step : {0., -1., 1., -2., 2.}) {
				if (error == 0) break;
				if (goal + step <= 0) continue;
				auto trial = next;
				trial.scalex = std::round(candidate.scalex * (goal + step) / width * 1000) / 1000;
				if (trial.scalex <= 0) continue;
				if (request.fields & f::Spacing)
					trial.spacing = std::round(candidate.spacing * candidate.scalex / trial.scalex * 1000) / 1000;
				auto span = meter.TryMedianInk(trial, request.to, ink::Axis::Width);
				if (!span) continue;
				auto residual = std::abs(*span - goal);
				if (residual < error) {
					next = trial;
					error = residual;
				}
			}
			auto height = meter.MedianInk(next, request.to, ink::Axis::Height);
			auto target_height = fit.reference * request.ratio;
			Require(error <= std::max(1., goal * .02) && std::abs(height - target_height) <= std::max(1., target_height * .02),
					_("Outside tolerance. Size locked."));
			report += "\\fscx" + std::to_string(next.scalex) + "\n";
		}
		SerializeMatch(next, styles[index]);
		masks.emplace(meter.MeasureInk(reference, request.from.substr(0, request.from.find('|'))),
					  meter.MeasureInk(next, request.to.substr(0, request.to.find('|'))));
		candidate = std::move(next);
	}
	catch (std::invalid_argument const& e) {
		report += _("Size locked") + " " + e.what();
	}
}
std::unique_ptr<AssFile> SharedStyleMatch::Preview(AssFile& file, MatchRequest const& live) const {
	CheckSource(file, live);
	auto copy = std::make_unique<AssFile>(file);
	*std::next(copy->Styles.begin(), index) = candidate;
	auto line = lines.begin();
	for (auto& row : copy->Events) {
		row.Id = (line++)->id;
		if (auto it = inline_edits.find(row.Id); it != inline_edits.end()) row.Text = it->second;
	}
	return copy;
}
bool SharedStyleMatch::Publish(AssFile& file, MatchRequest const& live, std::string const& label) const {
	CheckSource(file, live);
	if (!Changed()) return false;
	auto pending = candidate;
	auto& style = *std::next(file.Styles.begin(), index);
	bool update_style = candidate != styles.at(index);
	std::vector<AssDialogue *> changed;
	std::vector<decltype(AssDialogue::Text)> texts;
	for (auto& row : file.Events) {
		if (auto it = inline_edits.find(row.Id); it != inline_edits.end()) {
			changed.push_back(&row);
			texts.emplace_back(it->second);
		}
	}
	int flags = update_style ? AssFile::COMMIT_STYLES : 0;
	if (!changed.empty()) flags |= AssFile::COMMIT_DIAG_TEXT;
	int id;
	PublishEdit(file, label, flags, changed, id, [&] {
		if (update_style) style.SwapMatchState(pending);
		for (size_t i = 0; i < changed.size(); ++i) changed[i]->Text.swap(texts[i]);
	});
	return true;
}
StyleMatchPreview::StyleMatchPreview(AssFile& file, MatchRequest const& options, agi::BackgroundRunner *runner)
	: MatchSource(file, options) {
	Require(!request.apply_inline && request.fields && !(request.fields & ~allowed) && request.ratio > 0 && request.ratio <= 10 &&
				!request.targets.empty(),
			_("Invalid fields, ratio or selection."));
	auto sbas = file.GetScriptInfo("ScaledBorderAndShadow");
	if (request.fields & (f::Border | f::Blur | f::Shadow))
		Require(sbas == "yes" || sbas == "no" || sbas == "Yes" || sbas == "No",
				_("Specify ScaledBorderAndShadow as yes or no."));
	std::set<int> selected(request.targets.begin(), request.targets.end());
	Require(!selected.contains(request.reference) && selected.size() == request.targets.size(),
			_("Select separate reference and target lines."));
	AssFile candidate(file);
	auto next = candidate.Events.begin();
	std::vector<AssDialogue *> rows, copies;
	AssDialogue *reference = nullptr;
	for (auto& row : file.Events) {
		rows.push_back(&row);
		copies.push_back(&*next++);
		if (row.Id == request.reference) reference = &row;
	}
	Require(reference, _("Reference line changed."));
	EventCapture capture(file);
	auto read = [](EventCapture& c, AssDialogue const& row, size_t index) {
		try {
			return Read(c, row);
		}
		catch (std::invalid_argument const& e) {
			throw std::invalid_argument("#" + std::to_string(index + 1) + " " + e.what());
		}
	};
	auto ref = read(capture, *reference, std::ranges::find(rows, reference) - rows.begin());
	std::ostringstream out;
	ink::Environment env{.storage = request.storage, .output = request.output, .fonts = fonts, .backend = request.backend,
		.external_fonts = request.backend == measure::Backend::Kasane && measure::AssMeasurementService::HasExternalFonts(file)};
	file.GetResolution(ScriptResolutionType::PlayRes, env.play.width, env.play.height);
	file.GetResolution(ScriptResolutionType::LayoutRes, env.layout.width, env.layout.height);
	if (env.storage == ink::Canvas{}) env.storage = env.layout;
	if (env.output == ink::Canvas{}) env.output = env.storage;
	std::map<size_t, Line> inputs;
	for (size_t i = 0; i < rows.size(); ++i)
		if (selected.erase(rows[i]->Id)) inputs.emplace(i, read(capture, *rows[i], i));
	Require(selected.empty(), _("Target selection changed."));
	Require(env.storage.width > 0 && env.storage.height > 0 && env.output.width > 0 && env.output.height > 0 &&
				env.play.width > 0 && env.play.height > 0 && env.layout.width > 0 && env.layout.height > 0,
			_("Invalid measurement canvas."));
	out << "PlayRes " << env.play.width << "×" << env.play.height << " / LayoutRes " << env.layout.width << "×"
		<< env.layout.height << " / SBAS " << sbas << " / PAR ";
	if (request.pixel_aspect)
		out << *request.pixel_aspect;
	else
		out << _("unknown");
	out << "\n";
	struct Observation {
		std::optional<double> size;
		std::string report;
	};
	std::map<size_t, Observation> measured;
	if (request.fields & f::Size) {
		auto caps = measure::AssMeasurementService::Describe(request.backend);
		if (caps.glyphs) version = caps.version;
	}
	if (version) {
		out << (request.backend == measure::Backend::Libass ? "libass " : "Kasane ") << version << " / " << env.output.width << "x" << env.output.height << " / " << request.from
			<< " → " << request.to << "\n"
			<< _("Catalog coverage only. Renderer face and shaped glyph ownership are unknown.") << "\n";
		// The modal runner joins before returning. Only detached evaluations and owned font data cross threads.
		std::exception_ptr failure;
		auto measure = [&](agi::ProgressSink *sink) {
			try {
				ink::Meter meter(env);
				for (auto const& [index, before] : inputs) {
					if (sink && sink->IsCancelled()) throw agi::UserCancelException("Cancelled by user");
					std::ostringstream details;
					auto& result = measured[index];
					try {
						auto target = Sample(before.First());
						auto fit = meter.Solve(Sample(ref.First()), target, request.from, request.to, request.ratio);
						details << _("Sample height (reference, current, fitted)") << " " << fit.reference << ", "
								<< fit.current << ", " << fit.height << " px; \\fs" << fit.size << " Δ "
								<< fit.height - fit.reference * request.ratio << " px\n";
						if (fit.accepted) {
							if (fit.size != target.fontsize) result.size = fit.size;
						}
						else
							details << _("Outside tolerance. Size locked.") << "\n";
						try {
							details << _("Original text height") << " " << meter.Observe(target, before.body)
									<< " px\n";
						}
						catch (std::invalid_argument const& e) {
							details << e.what() << "\n";
						}
					}
					catch (std::invalid_argument const& e) {
						details << _("Size locked") << " " << e.what() << "\n";
					}

					result.report = details.str();
					if (sink) sink->SetProgress(measured.size(), inputs.size());
				}
			}
			catch (std::invalid_argument const& e) {
				out << e.what() << "\n";
			}
			catch (...) {
				failure = std::current_exception();
			}
		};
		if (runner)
			runner->Run(measure);
		else
			measure(nullptr);
		if (failure) std::rethrow_exception(failure);
		CheckSource(file, request);
	}
	else if (request.fields & f::Size)
		out << (request.backend == measure::Backend::Libass ? _("libass unavailable. Font size remains locked.") : _("Kasane unavailable. Font size remains locked.")) << "\n";
	std::map<size_t, Values> expected;
	std::map<AssDialogue *, int> rebound;
	size_t next_style = 1;
	for (auto const& [i, before] : inputs) {
		auto& original = *rows[i];
		auto& copy = *copies[i];
		auto const& run = before.First();
		Values values;
		out << "#" << i + 1 << " " << run.font.family.get() << " " << Number(run, f::ScaleX) << "% × "
			<< Number(run, f::ScaleY) << "%\n";
		for (Fields bit = 1; bit <= f::Style; bit <<= 1)
			if (bit & request.fields && bit != f::Size) {
				auto value = Number(ref.First(), bit);
				if (bit & (f::Border | f::Shadow | f::Blur)) value = std::round(value * request.ratio * 1000) / 1000;
				values[bit] = value;
				try {
					out << MatchTag(bit, value);
				}
				catch (std::invalid_argument const& e) {
					throw std::invalid_argument("#" + std::to_string(i + 1) + " libass / VSFilter: " + e.what());
				}
			}
		if (request.fields & f::Border) {
			// Report nominal display distances, never feed display scaling back into ASS parameters.
			auto grid = sbas == "yes" || sbas == "Yes" ? env.layout : env.storage;
			double x = values.contains(f::BorderX) ? values.at(f::BorderX) : Number(run, f::BorderX);
			double y = values.contains(f::BorderY) ? values.at(f::BorderY) : Number(run, f::BorderY);
			out << "  " << _("Nominal outline (X × Y)") << " ";
			if (request.pixel_aspect)
				out << x * env.output.width / grid.width * *request.pixel_aspect;
			else
				out << _("unknown");
			out << " × " << y * env.output.height / grid.height << " px";
		}
		if ((request.fields & (f::Blur | f::Edge)) &&
			((values.contains(f::Edge) ? values.at(f::Edge) : Number(run, f::Edge)) > 0) &&
			((values.contains(f::Blur) ? values.at(f::Blur) : Number(run, f::Blur)) > 0))
			out << " " << _("Both blur and edge blur are active.");
		if ((request.fields & (f::Border | f::Blur)) &&
			((Number(run, f::BorderX) > 0 || Number(run, f::BorderY) > 0) !=
			 ((values.contains(f::BorderX) ? values.at(f::BorderX) : Number(run, f::BorderX)) > 0 ||
			  (values.contains(f::BorderY) ? values.at(f::BorderY) : Number(run, f::BorderY)) > 0)))
			out << " " << _("Outline crosses zero. Check the blur plane.");
		if (request.fields & (f::Border | f::Blur))
			out << " "
				<< _("Border rasterization can switch blur planes. VSFilter threshold 0.333333, libass blur range "
					 "0–100.");
		out << "\n";
		if (auto it = measured.find(i); it != measured.end()) {
			out << it->second.report;
			if (it->second.size) values[f::Size] = *it->second.size;
		}
		if (!SelectChanges(before, values, request.new_styles)) continue;
		Fields stored = 0;
		if (request.new_styles) {
			auto style = styles.at(before.style).RenderedDefinition();
			stored = SetStyle(style, values);
			if (stored) {
				auto found = std::ranges::find_if(added, [&](auto const& s) {
					return style.HasSameProperties(s);
				});
				auto index = static_cast<size_t>(found - added.begin());
				if (found == added.end()) {
					do {
						style.name = next_style == 1 ? "Matched" : "Matched " + std::to_string(next_style);
						++next_style;
					} while (file.GetStyle(style.name));
					style.UpdateData();
					added.emplace_back(style.GetEntryData());
					candidate.Styles.push_back(*new AssStyle(added.back()));
				}
				copy.Style = added[index].name;
				rebound[&original] = static_cast<int>(styles.size() + index);
			}
		}
		try {
			copy.Text = Rewrite(before, values, stored);
		}
		catch (std::invalid_argument const& e) {
			throw std::invalid_argument("#" + std::to_string(i + 1) + " libass / VSFilter: " + e.what());
		}
		expected.emplace(i, values);
		changes.push_back({.index = i, .text = copy.Text.get(), .style = copy.Style.get()});
		out << copy.Style.get() << " " << copy.Text.get() << "\n";
	}
	if (!added.empty()) {
		auto a = sr::BuildStyleResolutionGraph(file), b = sr::BuildStyleResolutionGraph(candidate);
		Require(a.usages.size() == b.usages.size() && b.styles.size() == styles.size() + added.size(),
				_("Style reference count changed."));
		for (size_t i = 0; i < a.usages.size(); ++i) {
			auto const& old = a.usages[i];
			auto const& now = b.usages[i];
			bool ok = old.raw_name == now.raw_name && old.targets == now.targets;
			if (old.kind == sr::StyleUsageKind::EventStyle && rebound.contains(old.line)) {
				int index = rebound.at(old.line);
				ok = now.targets.libass.row == index && now.targets.xy.row == index;
			}
			Require(ok && old.kind == now.kind && old.line_number == now.line_number,
					_("A style reference would change.") + " #" + std::to_string(old.line_number) + " " + old.raw_name);
		}
	}
	EventCapture staged(candidate);
	for (auto const& [i, wanted] : expected) {
		AssDialogue serialized(copies[i]->GetEntryData());
		Require(serialized.Text == copies[i]->Text && serialized.Style == copies[i]->Style,
				_("Dialogue serialization changed the proposed edit."));
		try {
			Verify(inputs.at(i), Read(staged, serialized), wanted);
		}
		catch (std::invalid_argument const& e) {
			throw std::invalid_argument("#" + std::to_string(i + 1) + " " + e.what());
		}
	}
	report = out.str();
}
void MatchSource::CheckSource(AssFile& file, MatchRequest const& live) const {
	auto stale = _("The selection, document or measurement environment changed. Preview again.");
	Require(live == request && script.Matches(file) && fonts == file.GetTransientFonts() &&
				generation == measure::AssMeasurementService::FontGeneration() &&
				(!version || version == measure::AssMeasurementService::Describe(request.backend).version) &&
				std::ranges::equal(file.Styles, styles) && lines.size() == file.Events.size(),
			stale);
	size_t index = 0;
	for (auto& row : file.Events) {
		Require(lines.at(index++).Matches(row), stale);
	}
}
bool StyleMatchPreview::Publish(AssFile& file, MatchRequest const& live, std::string const& label) const {
	CheckSource(file, live);
	std::vector<AssDialogue *> rows;
	for (auto& row : file.Events) rows.push_back(&row);
	if (changes.empty()) return false;
	AssFile pending;
	for (auto const& style : added) pending.Styles.push_back(*new AssStyle(style));
	std::vector<AssDialogue *> changed;
	std::vector<decltype(AssDialogue::Text)> texts, names;
	int flags = added.empty() ? 0 : AssFile::COMMIT_STYLES | AssFile::COMMIT_DIAG_META;
	for (auto const& c : changes) {
		changed.push_back(rows[c.index]);
		texts.emplace_back(c.text);
		names.emplace_back(c.style);
		if (rows[c.index]->Text.get() != c.text) flags |= AssFile::COMMIT_DIAG_TEXT;
	}
	int id;
	PublishEdit(file, label, flags, changed, id, [&] {
		if (!added.empty()) {
			if (!pending.Styles.empty())
				file.Styles.splice(file.Styles.end(), pending.Styles);
			else
				pending.Styles.splice(pending.Styles.end(), file.Styles, std::next(file.Styles.begin(), styles.size()),
									  file.Styles.end());
		}
		for (size_t i = 0; i < changed.size(); ++i) {
			changed[i]->Text.swap(texts[i]);
			changed[i]->Style.swap(names[i]);
		}
	});
	return true;
}
}
