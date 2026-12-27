#include "assist.h"
#include "../ass/syntax_tree.h"
#include "../ass_dialogue.h"
#include "../ass_style_resolution.h"
#include "../perspective_ass_state.h"
#include "../translation_service.h"
#include <libaegisub/unicode.h>
#include <cmath>
#include <format>
#include <stdexcept>

namespace aegisub::typesetting {
namespace {
void Require(bool ok) {
	if (!ok) throw std::invalid_argument(_("Choose a static single line with one text run and simple overrides."));
}
std::string Key(std::string_view name) {
	if (name == "c") return "1c";
	if (name == "fr") return "frz";
	if (name == "move") return "pos";
	return std::string(name);
}
std::string FontTags(AssStyle const& from, AssStyle const& to) {
	std::string tags;
	if (from.font != to.font) tags += "\\fn" + to.font;
	// The panel round-trips values through Number even when a field is untouched.
	auto append = [&](char const *tag, double previous, double value) {
		auto formatted = Number(value);
		if (formatted != Number(previous)) tags += tag + formatted;
	};
	append("\\fs", from.fontsize, to.fontsize);
	append("\\fscx", from.scalex, to.scalex);
	append("\\fscy", from.scaley, to.scaley);
	return tags;
}
}
ink::Environment MeasurementEnvironment(AssFile const& file, ink::Canvas video, measure::Backend backend) {
	ink::Environment env;
	env.backend = backend;
	env.external_fonts = backend == measure::Backend::Kasane && measure::AssMeasurementService::HasExternalFonts(file);
	file.GetResolution(ScriptResolutionType::PlayRes, env.play.width, env.play.height);
	file.GetLayoutResolution(env.layout.width, env.layout.height);
	// libass defaults the layout to video storage. Keep measured bounds in PlayRes units.
	if (env.layout.width <= 0 || env.layout.height <= 0) env.layout = video;
	env.storage = video;
	env.output = env.play;
	env.fonts = file.GetTransientFonts();
	return env;
}
ScreenFit FitScreen(ink::Environment const& env, AssStyle style, std::string const& text, double w, double h, double x, double y) {
	aegisub::ink::Meter meter(env);
	auto original = meter.MeasureInk(style, text);
	style.fontsize *= h / original.height;
	style.scalex *= w / original.width * original.height / h;
	auto fitted = meter.MeasureInk(style, text);
	x -= fitted.left + fitted.width * .5 - env.play.width / 2;
	y -= fitted.top + fitted.height * .5 - env.play.height / 2;
	return {.x = x, .y = y, .size = style.fontsize, .scale = style.scalex};
}
std::string Number(double value) {
	Require(std::isfinite(value));
	auto s = std::format("{:.4f}", value);
	while (s.ends_with('0')) s.pop_back();
	if (s.ends_with('.')) s.pop_back();
	return s == "-0" ? "0" : s;
}
Source::Source(AssFile& file, AssDialogue const& line) : original(line.Text.get()) {
	Require(!line.Comment && line.End > line.Start && line.Effect.get().empty());
	auto base = ass_style_resolution::BuildStyleDefinitions(file).Editable(line.Style.get());
	Require(base);
	base_style = *base;
	style = base_style;
	ass::SyntaxTree tree(original);
	Require(tree.Diagnostics().empty() && !tree.Blocks().empty() && tree.Blocks().back().kind == ass::BlockKind::Text);
	plain = tree.Slice(tree.Blocks().back().span);
	Require(!plain.empty() && plain.find_first_of("{}\\\r\n") == plain.npos);
	size_t bytes = 0;
	for (auto const& block : tree.Blocks())
		if (block.kind == ass::BlockKind::Override) bytes += 2;
	for (auto const& tag : tree.Tags()) {
		auto name = Key(tree.Slice(tag.name));
		static std::set<std::string> const supported = {"pos", "an", "fn", "fs", "fscx", "fscy", "fsp", "b", "i", "u", "s", "bord", "shad", "blur", "be", "1c", "2c", "3c", "4c", "alpha", "1a", "2a", "3a", "4a", "q", "frz", "frx", "fry", "fax", "fay", "org"};
		Require(supported.contains(name) && !tag.parent && tree.Slice(tag.name) != "move");
		commands.emplace_back(name, tree.Slice(tag.span));
		bytes += tag.span.length;
	}
	Require(bytes + plain.size() == original.size());
	int w, h;
	file.GetResolution(ScriptResolutionType::PlayRes, w, h);
	auto state = perspective::PerspectiveEvent(file, line, {.width = static_cast<double>(w), .height = static_cast<double>(h)}).At(line.Start);
	Require(state.CanApply() && !state.value.drawing_mode);
	auto const& t = state.value.transform;
	auto const& f = state.value.text_style;
	style.font = f.font_name;
	style.fontsize = f.font_size;
	style.scalex = t.scale_x;
	style.scaley = t.scale_y;
	style.bold = f.font_weight >= 600;
	style.italic = f.italic;
	style.spacing = f.spacing;
	style.encoding = f.encoding;
	style.alignment = t.alignment;
	style.angle = t.rotation_z;
	x = t.position.x;
	y = t.position.y;
	available = f.available_wrap_width;
	wrap = f.wrap_style != 2;
}
std::string Source::Keep(std::set<std::string> const& replaced) const {
	std::string kept;
	for (auto const& [key, raw] : commands)
		if (!replaced.contains(key)) kept += raw;
	return kept;
}
Draft Source::Edit(std::string const& tags) const {
	ass::SyntaxTree tree("{" + tags + "}");
	Require(tree.Diagnostics().empty() && tree.Blocks().size() == 1 && !tree.Tags().empty());
	std::set<std::string> fields;
	for (auto const& tag : tree.Tags()) fields.insert(Key(tree.Slice(tag.name)));
	return {.text = "{" + Keep(fields) + tags + "}" + plain, .extra = {}};
}
size_t Source::CountSelection(size_t start, size_t end) const {
	size_t offset = original.size() - plain.size();
	auto invalid = [] { throw std::invalid_argument(_("Select the characters to replace in the subtitle editor.")); };
	if (start < offset || start >= end || end > original.size()) invalid();
	size_t count = 0;
	for (auto glyph : agi::unicode::graphemes(plain)) {
		if (offset >= start && offset < end) ++count;
		size_t next = offset + glyph.size();
		if ((offset < start && next > start) || (offset < end && next > end)) invalid();
		offset = next;
	}
	return count;
}
Draft Source::Replace(Glyph const& g, perspective::AssTextExtentsProvider measure) const {
	auto count = CountSelection(g.start, g.end);
	Require(!g.font.empty() && g.font.find_first_of("{}\\\r\n") == g.font.npos && g.size > 0 && g.sx > 0 && g.sy > 0);
	auto replacement = style;
	replacement.font = g.font;
	replacement.fontsize = g.size;
	replacement.scalex = g.sx;
	replacement.scaley = g.sy;
	auto selected = original.substr(g.start, g.end - g.start);
	auto after = original.substr(g.end);
	auto before = original.substr(0, g.start);
	if (!g.split) {
		auto tags = FontTags(style, replacement);
		if (tags.empty()) return {.text = original, .extra = {}};
		if (g.start == original.size() - plain.size()) {
			// Fold the first run into the leading overrides, including resets to the style.
			before.clear();
			tags = Keep({"fn", "fs", "fscx", "fscy"}) + FontTags(base_style, replacement);
		}
		if (!tags.empty()) before += "{" + tags + "}";
		if (!after.empty()) after = "{" + FontTags(replacement, style) + "}" + after;
		return {.text = before + selected + after, .extra = {}};
	}
	Require(measure && style.angle == 0);
	for (auto const& [key, raw] : commands) Require(key != "frx" && key != "fry" && key != "fax" && key != "fay" && key != "org");
	std::string spaces;
	for (size_t i = 0; i < count; ++i) spaces += "　";
	auto prefix = plain.substr(0, g.start - (original.size() - plain.size()));
	struct Box {
		double w = 0, h = 0, d = 0;
	};
	auto box = [&](AssStyle face, std::string const& text) {
		Box b;
		double leading = 0;
		if (!text.empty() && (!measure(&face, text, b.w, b.h, b.d, leading) || !(b.w > 0 && b.h > 0))) throw std::invalid_argument(_("Unable to measure the replacement position."));
		return b;
	};
	auto row = box(style, prefix + spaces + after);
	Require(!wrap || row.w <= available);
	auto part = box(replacement, selected);
	// Use the placeholder advances for alignment and match the replacement baseline.
	auto const horizontal = ((style.alignment - 1) % 3) / 2.0;
	auto const vertical = ((style.alignment - 1) / 3) / 2.0;
	auto const slot_center = x - row.w * horizontal + box(style, prefix).w + box(style, spaces).w / 2;
	auto const anchor_x = slot_center + part.w * (horizontal - .5) + g.dx;
	auto const anchor_y = y + (row.h - part.h) * vertical - row.d + part.d + g.dy;
	auto tags = Keep({"an", "pos", "fn", "fs", "fscx", "fscy"});
	if (style.alignment != base_style.alignment) tags += "\\an" + std::to_string(style.alignment);
	tags += "\\pos(" + Number(anchor_x) + "," + Number(anchor_y) + ")" + FontTags(base_style, replacement);
	return {.text = before + "{" + selected + "}" + spaces + after, .extra = "{" + tags + "}" + selected};
}
}
