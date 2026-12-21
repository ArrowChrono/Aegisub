#include "ass_font_state.h"

#include "ass_compat.h"
#include "ass/command_scan.h"
#include "ass/font_geometry.h"
#include "ass/tag_definition.h"
#include "ass_override_visit.h"
#include "ass_style.h"

#include <cmath>
#include <limits>
#include <utility>

namespace aegisub::ass {
namespace {

std::string RawValue(AssOverrideTag const& tag) {
	if (tag.Params.empty() || tag.Params.front().omitted || tag.Params.front().empty)
		return {};
	return tag.Params.front().Get<std::string>();
}

bool HasParameter(AssOverrideTag const& tag) {
	return !tag.Params.empty() && !tag.Params.front().omitted;
}

bool ParseInteger(std::string_view text, int& value) {
	return AssCompat::ParseInteger(text, value);
}

AssFontRequest RequestFromStyle(AssFontStyleBaseline const& style) {
	AssFontRequest request;
	request.family = style.family;
	request.effective_weight = style.weight;
	request.italic = style.italic;
	request.charset = style.charset;
	request.height = style.height;
	return request;
}

} // namespace

AssFontStyleBaseline MakeAssFontStyleBaseline(AssStyle const& style) {
	return {
		style.font,
		style.bold ? BoldFontWeight : DefaultFontWeight,
		style.italic,
		style.encoding,
		style.fontsize,
	};
}

int LegacyAssBoldFromEffectiveWeight(int effective_weight) noexcept {
	if (effective_weight == DefaultFontWeight)
		return 0;
	if (effective_weight == BoldFontWeight)
		return 1;
	return effective_weight;
}

int LegacyAssBoldArgument(AssFontRequest const& request) noexcept {
	if (request.has_explicit_bold && !request.raw_bold_tag.empty()) {
		int raw_value = 0;
		if (ParseInteger(FontNumberArgument(request.raw_bold_tag), raw_value)) {
			return raw_value;
		}
	}
	return LegacyAssBoldFromEffectiveWeight(request.effective_weight);
}

int NormalizeVsfilterAssWeight(int raw_value, int event_style_weight) noexcept {
	if (!IsSwitchValue(field::Weight, raw_value))
		return event_style_weight;
	if (raw_value == 0)
		return DefaultFontWeight;
	return raw_value == 1 ? BoldFontWeight : raw_value;
}

bool NormalizeVsfilterAssItalic(int raw_value, bool event_style_italic) noexcept {
	return IsSwitchValue(field::Italic, raw_value) ? raw_value != 0 : event_style_italic;
}

int NormalizeVsfilterAssCharset(int raw_value, int event_style_charset) noexcept {
	(void)event_style_charset;
	return raw_value < 0 ? DefaultCharset : raw_value;
}

AssFontStateEvaluator::AssFontStateEvaluator(AssFontStyleBaseline event_style)
: event_style(std::move(event_style))
, request(RequestFromStyle(this->event_style))
{
}

void AssFontStateEvaluator::SetCurrentStyle(AssFontStyleBaseline const& style) {
	request = RequestFromStyle(style);
}

void AssFontStateEvaluator::ResetToEventStyle() {
	SetCurrentStyle(event_style);
}

std::string ResolveFontFamily(AssOverrideTag const& tag, std::string const& event_family) {
	auto const raw = RawValue(tag);
	auto const family = FontFamilyArgument(raw);
	return family.empty() ? event_family : std::string(family);
}

bool IsFontAffectingTag(AssOverrideTag const& tag) {
	return tag.Name == "\\fn" || tag.Name == "\\b" || tag.Name == "\\i" ||
	       tag.Name == "\\fe" || tag.Name == "\\fs" || tag.ResetStyleName().has_value();
}

bool HasUnparsedFontRequest(AssOverrideTag const& tag) {
	if (tag.IsValid()) {
		return false;
	}
	// The mutable parser stores an unrecognized command whole, including
	// any children of a padded transform. Check every possible dispatch.
	std::string_view const raw = tag.Name;
	for (auto pos = raw.find('\\'); pos != std::string_view::npos; pos = raw.find('\\', pos + 1)) {
		auto const tail = raw.substr(pos + 1);
		auto const *def = RecognizeEditorPrefix(tail.substr(CommandPadding(tail)));
		if (def == nullptr) {
			continue;
		}
		// ResetStyleName already projects a top-level padded reset.
		constexpr auto font = field::Font | field::Size | field::Weight | field::Italic | field::Encoding;
		if ((def->writes & font) != 0 && (pos != 0 || def->writes != field::Style)) {
			return true;
		}
	}
	return false;
}

bool AssFontStateEvaluator::ApplyTag(
	AssOverrideTag const& tag,
	AssFontResetStyleResolver const& resolve_reset_style) {
	if (auto name = tag.ResetStyleName()) {
		if (name->empty()) {
			ResetToEventStyle();
			return true;
		}

		auto style = resolve_reset_style ? resolve_reset_style(*name) : std::nullopt;
		if (style) {
			SetCurrentStyle(*style);
		}
		else {
			request.valid = false;
		}
		return true;
	}

	if (!request.valid) {
		return false;
	}
	if (auto const *nested = TransformBlock(tag)) {
		return ApplyTags(nested->Tags, resolve_reset_style);
	}
	if (!IsFontAffectingTag(tag)) {
		return false;
	}
	ApplyLeaf(tag, 1.0, std::numeric_limits<double>::max());
	return true;
}

void AssFontStateEvaluator::ApplyLeaf(AssOverrideTag const& tag, double progress, double max_size_argument) {
	if (tag.Name == "\\fn") {
		request.has_explicit_family = HasParameter(tag);
		request.family = ResolveFontFamily(tag, event_style.family);
		return;
	}

	if (tag.Name == "\\b") {
		request.has_explicit_bold = HasParameter(tag);
		request.raw_bold_tag = RawValue(tag);
		int value = 0;
		if (!request.has_explicit_bold || tag.Params.front().empty ||
		    !ParseInteger(FontNumberArgument(request.raw_bold_tag), value)) {
			request.effective_weight = event_style.weight;
			return;
		}
		request.effective_weight = NormalizeVsfilterAssWeight(value, event_style.weight);
		return;
	}

	if (tag.Name == "\\i") {
		request.has_explicit_italic = HasParameter(tag);
		request.raw_italic_tag = RawValue(tag);
		int value = 0;
		if (!request.has_explicit_italic || tag.Params.front().empty ||
		    !ParseInteger(FontNumberArgument(request.raw_italic_tag), value)) {
			request.italic = event_style.italic;
			return;
		}
		request.italic = NormalizeVsfilterAssItalic(value, event_style.italic);
		return;
	}

	if (tag.Name == "\\fe") {
		request.has_explicit_charset = HasParameter(tag);
		request.raw_charset_tag = RawValue(tag);
		int value = 0;
		if (!request.has_explicit_charset || tag.Params.front().empty ||
		    !ParseInteger(FontNumberArgument(request.raw_charset_tag), value)) {
			request.charset = event_style.charset;
			return;
		}
		request.charset = NormalizeVsfilterAssCharset(value, event_style.charset);
		return;
	}

	if (tag.Name == "\\fs") {
		request.has_explicit_height = HasParameter(tag);
		request.raw_height_tag = RawValue(tag);
		auto const argument = FontNumberArgument(request.raw_height_tag);
		double value = 0.0;
		if (!AssCompat::ParseFloat(argument, value) || !std::isfinite(value) || std::abs(value) > max_size_argument) {
			request.height = event_style.height;
			return;
		}
		if (IsRelativeFontSize(argument)) {
			value = RelativeFontSize(request.height, value, progress);
		}
		else if (progress != 1.0) {
			value = std::lerp(request.height, value, progress);
		}
		request.height = std::isfinite(value) && value > 0.0 ? value : event_style.height;
	}
}

bool AssFontStateEvaluator::ApplyTags(
	std::vector<AssOverrideTag> const& tags,
	AssFontResetStyleResolver const& resolve_reset_style) {
	bool affected = false;
	for (auto const& tag : tags) {
		affected |= ApplyTag(tag, resolve_reset_style);
	}
	return affected;
}

void AssFontStateEvaluator::ApplyBlock(
	AssDialogueBlockOverride const& block,
	AssFontResetStyleResolver const& resolve_reset_style) {
	ApplyTags(block.Tags, resolve_reset_style);
}

AssFontRequest EvaluateAssFontTags(
	AssFontStyleBaseline event_style,
	std::vector<AssOverrideTag> const& tags,
	AssFontResetStyleResolver const& resolve_reset_style) {
	AssFontStateEvaluator evaluator(std::move(event_style));
	evaluator.ApplyTags(tags, resolve_reset_style);
	return evaluator.Request();
}

AssFontRequest EvaluateAssFontBlock(
	AssFontStyleBaseline event_style,
	AssDialogueBlockOverride const& block,
	AssFontResetStyleResolver const& resolve_reset_style) {
	AssFontStateEvaluator evaluator(std::move(event_style));
	evaluator.ApplyBlock(block, resolve_reset_style);
	return evaluator.Request();
}

} // namespace aegisub::ass
