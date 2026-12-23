#include "ass_diagnostics.h"
#include "ass_dialogue.h"
#include "automation/karaoke_line_classifier.h"
#include "compat.h"
#include <libaegisub/string_utils.h>
#include <libaegisub/icu.h>
#include <wx/translation.h>
#include <algorithm>
#include <tuple>

namespace aegisub::ass {
bool ExcludedFromDiagnostics(AssDialogue const& line) {
	return line.Comment && (agi::util::strings::istarts_with(line.Effect.get(), "template") || Automation4::IsKaraokeCodeLine(line.Comment, line.Effect.get()));
}
TextSpan Diagnostic::Marker() const {
	if (!issue.span.length && (issue.code == "missing_close_brace" || issue.code == "missing_close_paren")) return issue.related.value_or(issue.span);
	return issue.span;
}
std::vector<Diagnostic> CollectDiagnostics(std::span<Evaluation const> models) {
	std::vector<Diagnostic> result;
	for (auto const& model : models) {
		auto add = [&](Issue const& issue, bool syntax) {
			Diagnostic item{.issue = issue, .syntax = syntax, .targets = {model.target}};
			// A shared spelling can end at different bytes in the target parsers.
			auto const& tags = model.tree->Tags();
			auto after = std::ranges::upper_bound(tags, issue.span.start, {}, [](auto const& t) { return t.span.start; });
			if (after != tags.begin() && model.target != Target::Unspecified) {
				auto tag = std::prev(after);
				if (tag->span == issue.span || (syntax && issue.span.start < tag->span.End() && issue.span.End() <= tag->span.End()))
					item.consumed = model.operations.at(tag - tags.begin()).consumed;
			}
			result.push_back(std::move(item));
		};
		for (auto const& issue : model.tree->Diagnostics()) add(issue, true);
		if (model.target == Target::Unspecified) continue;
		for (auto const& issue : model.issues) {
			// Static checks deliberately omit the playback sample required to project motion.
			if (!model.relative_ms && issue.code == "missing_time") continue;
			add(issue, false);
		}
	}
	auto key = [](Diagnostic const& d) {
		auto const& i = d.issue;
		auto span = [](std::optional<TextSpan> s) { return std::tuple{s.has_value(), s.value_or(TextSpan{}).start, s.value_or(TextSpan{}).length}; };
		return std::tuple{i.span.start, i.code, i.span.length, d.syntax, span(i.related), span(d.consumed)};
	};
	std::ranges::sort(result, [&](auto const& a, auto const& b) { return std::pair{key(a), a.targets.front()} < std::pair{key(b), b.targets.front()}; });
	size_t count = 0;
	for (auto& d : result) {
		if (count && key(result[count - 1]) == key(d)) {
			auto& targets = result[count - 1].targets;
			if (targets.back() != d.targets.front()) targets.push_back(d.targets.front());
		}
		else {
			if (&result[count] != &d) result[count] = std::move(d);
			++count;
		}
	}
	result.resize(count);
	std::ranges::stable_sort(result, {}, [](Diagnostic const& d) { return std::tuple{d.issue.span.start, d.issue.code, d.targets.front()}; });
	return result;
}
wxString SeverityName(std::string_view severity) {
	if (severity == "incomplete") return _("Incomplete");
	if (severity == "warning") return _("Warning");
	if (severity == "info") return _("Information");
	return _("Error");
}
wxString SourceFragment(std::string_view source, TextSpan span) {
	auto text = source.substr(span.start, span.length);
	wxString result;
	size_t offset = 0;
	for (int i = 0; i < 40 && offset < text.size(); ++i) {
		auto cp = agi::unicode::next(text, offset);
		result += wxUniChar(cp < 0 ? 0xfffd : cp == 0 ? 0x2400 : cp);
	}
	if (offset < text.size()) result += wxS("…");
	return result;
}
wxString Explain(Issue const& issue) {
	if (issue.code == "missing_target") return _("Choose a player to evaluate this line.");
	if (issue.code == "invalid_encoding") return _("Check the font encoding number.");
	if (issue.code == "trailing_characters") return _("Unexpected characters after the number. Use a number without a unit, for example 8 instead of 8px.");
	if (issue.code == "invalid_coordinate") return _("Check the coordinates or vector clip scale.");
	if (issue.code == "invalid_scalar") return _("The value does not match the parameter format for this tag.");
	if (issue.code == "invalid_alpha") return _("Use two hexadecimal digits, for example &H80&.");
	if (issue.code == "invalid_number" || issue.code == "number_out_of_range") return _("Expected a finite non-negative decimal number.");
	if (issue.code == "missing_close_brace") return _("Missing closing brace");
	if (issue.code == "missing_close_paren") return _("Missing closing parenthesis");
	if (issue.code == "transform_scope_divergence") return _("Players disagree on where this transform ends.");
	if (issue.code == "ambiguous_name") return _("This extension can be read as a different tag by another player.");
	if (issue.code == "occupied_position") return _("The earlier position applies for the whole line. Editing this position will not move it.");
	if (issue.code == "occupied_alignment") return _("An earlier alignment already applies to the entire line.");
	if (issue.code == "invalid_arguments" || issue.code == "missing_coordinates") return _("Check the number and order of the parameters.");
	if (issue.code == "empty_transform_parameter") return _("Check the empty timing parameters in this transform.");
	if (issue.code == "invalid_transform") return _("Expected optional timing parameters followed by a list of tags.");
	if (issue.code == "missing_tag_name") return _("Missing tag name");
	if (issue.code == "invalid_alignment") return _("Invalid alignment value");
	if (issue.code == "occupied_line_property") return _("An earlier tag already sets this line property.");
	if (issue.code == "damaged_source") return _("Incomplete or damaged text limits evaluation.");
	if (issue.code == "unknown_drawing_mode") return _("The drawing mode cannot be determined.");
	if (issue.code == "noncanonical_drawing_mode") return _("Players may interpret this drawing mode differently.");
	if (issue.code == "command_padding") return _("Players may handle whitespace before a tag differently.");
	if (issue.code == "depth_limit") return _("Tag nesting exceeds the analysis limit.");
	if (issue.code == "extra_argument_group") return _("Unexpected extra argument group");
	if (issue.code == "unexpected_close_paren") return _("Unexpected closing parenthesis");
	if (issue.code == "nested_open_brace") return _("Unexpected opening brace inside a block");
	if (issue.code == "embedded_nul") return _(L"A null character (␀) may cut the line short.");
	if (issue.code == "invalid_utf8") return _(L"The marked text (�) is not valid UTF-8.");
	if (issue.code == "unknown_reset") return _("The reset style is ambiguous.");
	if (issue.code == "incomplete_style_table") return _("The style table is incomplete.");
	if (issue.code == "missing_time") return _("Evaluation needs timing information.");
	if (issue.code == "unsupported_value") return _("This value is unsupported.");
	if (issue.code == "unsupported_renderer_script") return _("A renderer script may change this result.");
	if (issue.code == "unsupported_transform") return _("This transform cannot be evaluated for this target.");
	if (issue.code == "unsupported_tag") return _("This tag cannot be evaluated for this target.");
	if (issue.code == "invalid_time") return _("Invalid timing parameters");
	if (issue.code == "unknown_position") return _("The position cannot be determined.");
	if (issue.code == "missing_resolution") return _("Evaluation needs the script resolution.");
	if (issue.Category() == "context") return _("This player needs more information to evaluate the line.");
	if (issue.Category() == "compatibility") return _("Players may read this tag differently.");
	if (issue.Category() == "order") return _("Check the order of the tags.");
	if (issue.Category() == "value") return _("Check the value of this parameter.");
	return _("Check the syntax of the highlighted text.");
}
}
