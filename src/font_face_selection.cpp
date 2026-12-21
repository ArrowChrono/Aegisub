#include "font_face_selection.h"

#include "ass/font_geometry.h"
#include "ass/command_scan.h"

#include <algorithm>
#include <vector>

namespace {
using aegisub::subtitle_edit_ops::ParsedLine;
using aegisub::subtitle_edit_ops::ResetStyleResolver;
using aegisub::ass::FontGeometryOverrides;
using aegisub::ass::Fields;
namespace field = aegisub::ass::field;
using aegisub::ass::NameIs;
using aegisub::ass::RawTag;
using aegisub::ass::ScanRawTags;

constexpr auto FieldCount = FontOverrideIndex(FontOverrideField::Count);
constexpr auto ScaleX = FontOverrideIndex(FontOverrideField::ScaleX);
constexpr std::array<Fields, FieldCount> Channels{field::Font, field::Size, field::Weight, field::Italic, field::Underline, field::ScaleX, field::ScaleY, field::Spacing};
constexpr std::array<std::string_view, FieldCount> TagNames{"fn", "fs", "b", "i", "u", "fscx", "fscy", "fsp"};

std::string_view Trim(std::string_view value) {
	auto const first = value.find_first_not_of(" \t");
	return first == value.npos ? value.substr(value.size())
							   : value.substr(first, value.find_last_not_of(" \t") - first + 1);
}

FontGeometry ResolveGeometry(FontGeometryOverrides const& values, AssStyle const& event_style, ResetStyleResolver const& resolve_reset) {
	auto const *style = ParsedLine::reset_target(values.reset_style, event_style, resolve_reset);
	return {.scale_x = values.scale_x.value_or(std::max(0.0, style->scalex)),
		.scale_y = values.scale_y.value_or(std::max(0.0, style->scaley)),
		.spacing = values.spacing.value_or(style->spacing)};
}

struct FontPrefix {
	FontGeometryOverrides values;
	size_t bytes = 0;
};

FontPrefix ReadThrough(ParsedLine const& line, int last) {
	FontPrefix prefix;
	for (int index = 0; index <= last; ++index) {
		auto const& block = *line.blocks[index];
		if (block.GetType() == AssBlockType::OVERRIDE) {
			ScanRawTags(block.GetRawText(), [&](RawTag const& tag) { prefix.values.Consume(tag); });
		}
		prefix.bytes += block.GetRawLength();
	}
	return prefix;
}

bool MatchesField(std::string_view name, Fields assigned, size_t index) {
	if (index >= ScaleX) {
		return assigned == Channels[index];
	}
	if (index == FontOverrideIndex(FontOverrideField::Face)) {
		return name.starts_with(TagNames[index]);
	}
	return NameIs(name, TagNames[index]);
}

void CaptureBlock(FontOverrideEdit& edit, FontGeometryOverrides& values, std::string_view body, size_t offset) {
	auto blocked = values.animated;
	auto append = offset + body.size();
	std::array<std::optional<size_t>, FieldCount> first_transform{};
	ScanRawTags(body, [&](RawTag const& tag) {
		auto const start = offset + static_cast<size_t>(tag.bytes.data() - body.data());
		if (tag.has_paren && tag.bytes.back() != ')') {
			append = start;
		}
		auto const effect = values.Consume(tag);
		blocked &= ~(effect.assigned | effect.reset);
		// A reset inside an open transform leaves no insertion point after it.
		// In a closed transform a later animation can still consume that slot.
		blocked |= effect.reset & (append == start ? field::Scale : effect.transformed);
		for (size_t i = 0; i < FieldCount; ++i) {
			if ((effect.transformed & Channels[i]) && !first_transform[i]) {
				first_transform[i] = start;
			}
			if (effect.reset & Channels[i]) {
				edit.placements[i] = {};
				first_transform[i].reset();
				continue;
			}
			if (MatchesField(tag.name, effect.assigned, i)) {
				auto const begin = offset + static_cast<size_t>(tag.name.data() - body.data()) + TagNames[i].size();
				auto const end = start + (tag.has_paren ? tag.bytes.size() : Trim(tag.bytes).size());
				edit.placements[i] = {.begin = begin, .end = end, .replaces_argument = true};
				break;
			}
		}
	});
	for (size_t i = 0; i < FieldCount; ++i) {
		if (!edit.placements[i].replaces_argument) {
			auto const pos = first_transform[i].value_or(append);
			edit.placements[i] = {.begin = pos, .end = pos, .inherits_animation = (blocked & Channels[i]) != 0};
		}
	}
}

struct Replacement {
	std::size_t begin;
	std::size_t end;
	bool replaces_argument;
	std::string text;
};

} // namespace

bool FontOverrideEdit::InheritsAnimation(FontOverrideField field) const {
	return placements[FontOverrideIndex(field)].inherits_animation;
}

FontOverrideResult FontOverrideEdit::Apply(std::string_view original, FontOverrideValues const& values,
										   int selection_start, int selection_end) const {
	FontOverrideResult result{.text = {}, .selection_start = selection_start, .selection_end = selection_end};
	std::vector<Replacement> replacements;
	std::string new_block;
	for (std::size_t field = 0; field < values.size(); ++field) {
		auto const& placement = placements[field];
		if (!values[field] || placement.inherits_animation)
			continue;
		std::string text;
		if (!placement.replaces_argument) {
			text.push_back('\\');
			text.append(TagNames[field]);
		}
		text.append(*values[field]);
		if (create_block)
			new_block += text;
		else
			replacements.push_back({.begin = placement.begin, .end = placement.end, .replaces_argument = placement.replaces_argument, .text = std::move(text)});
	}
	if (!new_block.empty()) {
		new_block.insert(new_block.begin(), '{');
		new_block.push_back('}');
		auto const pos = placements.front().begin;
		replacements.push_back({.begin = pos, .end = pos, .replaces_argument = false, .text = std::move(new_block)});
	}
	std::ranges::stable_sort(replacements, [](Replacement const& left, Replacement const& right) {
		if (left.begin != right.begin)
			return left.begin < right.begin;
		// A bare tag's argument ends at the same byte where a new tag can start.
		return left.replaces_argument && !right.replaces_argument;
	});

	std::size_t copied = 0;
	for (auto const& replacement : replacements) {
		result.text.append(original.substr(copied, replacement.begin - copied));
		auto map_position = [&](int original_pos, int& mapped_pos) {
			int const begin = static_cast<int>(replacement.begin);
			int const end = static_cast<int>(replacement.end);
			int const new_length = static_cast<int>(replacement.text.size());
			if (original_pos >= end)
				mapped_pos += new_length - (end - begin);
			else if (original_pos >= begin)
				mapped_pos = static_cast<int>(result.text.size()) + std::min(original_pos - begin, new_length);
		};
		map_position(selection_start, result.selection_start);
		map_position(selection_end, result.selection_end);
		result.text += replacement.text;
		copied = replacement.end;
	}
	result.text.append(original.substr(copied));
	return result;
}

FontGeometry ReadFontGeometry(ParsedLine const& line, int block, AssStyle const& event_style,
							  ResetStyleResolver const& resolve_reset) {
	return ResolveGeometry(ReadThrough(line, block).values, event_style, resolve_reset);
}

FontOverrideEdit CaptureFontOverrideEdit(ParsedLine const& line, int normalized_position, int raw_position,
										 AssStyle const& event_style, ResetStyleResolver const& resolve_reset) {
	auto const target = line.tag_write_target(normalized_position, raw_position);
	FontOverrideEdit edit;
	edit.create_block = target.block < 0 || line.blocks[target.block]->GetType() != AssBlockType::OVERRIDE;
	edit.read_block = edit.create_block ? target.block - 1 : target.block;
	auto [values, offset] = ReadThrough(line, target.block - 1);
	if (!edit.create_block) {
		CaptureBlock(edit, values, line.blocks[target.block]->GetRawText(), offset + 1);
	}
	else {
		auto const pos = static_cast<std::size_t>(std::clamp(target.raw_pos, static_cast<int>(offset),
															 static_cast<int>(line.line->Text.get().size())));
		for (std::size_t field = 0; field < FieldCount; ++field)
			edit.placements[field] = {.begin = pos, .end = pos, .inherits_animation = (values.animated & Channels[field]) != 0};
	}
	edit.geometry = ResolveGeometry(values, event_style, resolve_reset);
	return edit;
}

bool ShouldWriteFontFace(
	std::string_view stored_name,
	std::string_view selected_name,
	bool face_modified) {
	return face_modified && stored_name != selected_name;
}
