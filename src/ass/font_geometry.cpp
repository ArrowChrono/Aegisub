#include "font_geometry.h"
#include "binder.h"
#include "command_scan.h"

#include <algorithm>

namespace aegisub::ass {
namespace {
Fields GeometryField(std::string_view name) {
	if (ResetArgument(name)) {
		return field::Style;
	}
	return name.starts_with("fsp") ? field::Spacing : ScaleFields(name);
}

std::string_view GeometryArgument(RawTag const& tag, Fields channel) {
	auto const length = channel == field::ScaleX || channel == field::ScaleY ? 4 : 3;
	return ScalarArgument(tag.name.substr(length), tag.args);
}

// A reset discards earlier scale animations even at progress zero.
// Keep later animation dependencies in the same modifier list.
void InspectTransform(std::string_view body, FontGeometryEffect& effect, unsigned depth = 0) {
	if (depth == 32) {
		return;
	}
	ScanRawTags(TransformBody(body), [&](RawTag const& tag) {
		if (NameIs(tag.name, "t") && tag.has_paren) {
			InspectTransform(tag.args, effect, depth + 1);
			return;
		}
		auto const fields = GeometryField(tag.name);
		if (fields != field::Style && (fields & field::Scale) && ImmediateScaleReset(fields, GeometryArgument(tag, fields), Target::Libass)) {
			effect.reset |= fields;
			effect.transformed &= ~fields;
		}
		else {
			effect.transformed |= fields & (field::Scale | field::Spacing);
		}
	});
}

std::optional<double> ReadValue(RawTag const& tag, Fields channel) {
	auto const argument = GeometryArgument(tag, channel);
	if (argument.find_first_not_of(" \t") == std::string_view::npos) {
		return {};
	}
	auto const number = ArgToDouble(argument);
	return channel == field::Spacing ? number : std::max(0.0, number);
}
}

FontGeometryEffect FontGeometryOverrides::Consume(RawTag const& tag) {
	FontGeometryEffect effect;
	if (NameIs(tag.name, "t") && tag.has_paren) {
		InspectTransform(tag.args, effect);
	}
	else {
		auto const fields = GeometryField(tag.name);
		if (fields == field::Style || fields == field::Scale) {
			effect.reset = fields;
		}
		else {
			effect.assigned = fields;
		}
	}
	animated = (animated & ~(effect.reset | effect.assigned)) | effect.transformed;
	if (effect.reset == field::Style) {
		reset_style = ReadResetName(tag.Command(), Target::Libass).value();
		spacing.reset();
	}
	if ((effect.reset & field::ScaleX) != 0) {
		scale_x.reset();
	}
	if ((effect.reset & field::ScaleY) != 0) {
		scale_y.reset();
	}
	switch (effect.assigned) {
		case field::ScaleX: scale_x = ReadValue(tag, field::ScaleX); break;
		case field::ScaleY: scale_y = ReadValue(tag, field::ScaleY); break;
		case field::Spacing: spacing = ReadValue(tag, field::Spacing); break;
	}
	return effect;
}
}
