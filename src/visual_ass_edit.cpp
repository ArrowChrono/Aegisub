// Copyright (c) 2013, Thomas Goyne <plorkyeran@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
//
// Aegisub Project http://www.aegisub.org/

#include "visual_ass_edit.h"

#include "ass/binder.h"
#include "ass/command_scan.h"
#include "ass/geometry_source.h"
#include "ass/semantics.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"
#include "visual_tool_shear_policy.h"

#include <libaegisub/ass/text.h>
#include <libaegisub/vfr.h>

#include <algorithm>
#include <string_view>
#include <unordered_map>

namespace aegisub::visual_edit {
namespace {
// A rectangle can be converted to an editable path when it is the only mask.
// If both are present each tool must keep its own coordinates and direction.
void ReadRectangle(RectClip& clip, ass::SyntaxTree const& tree, ass::ClipSelection const& masks) {
	auto const *rectangle = masks.rectangle;
	auto const *path = masks.path;
	bool const exact = masks.exact;
	clip.editable = exact;
	if (rectangle) {
		auto point = [&](size_t i) {
			return Vector2D(static_cast<float>(ass::ArgToDouble(tree.Slice(rectangle->parameters[i]))),
				static_cast<float>(ass::ArgToDouble(tree.Slice(rectangle->parameters[i + 1]))));
		};
		clip = {.first = point(0), .second = point(2), .inverse = rectangle->definition->name == "iclip", .editable = exact};
	}
	else if (path) clip.inverse = path->definition->name == "iclip";
}

VectorClip ReadVector(ass::SyntaxTree const& tree, ass::ClipSelection const& masks, visual_vector_clip::ClipDecoder *active = nullptr) {
	auto const *rectangle = masks.rectangle;
	auto const *path = masks.path;
	bool const exact = masks.exact;
	VectorClip vector;
	vector.editable = exact;
	if (path) {
		vector.inverse = path->definition->name == "iclip";
		vector.drawing = tree.Slice(path->parameters.back());
		vector.scale = masks.path_scale;
	}
	else if (rectangle) {
		vector.inverse = rectangle->definition->name == "iclip";
		if (!masks.rectangle_edges) return vector;
		auto const& points = *masks.rectangle_edges;
		auto point = [&](size_t x, size_t y) { return std::to_string(points[x]) + " " + std::to_string(points[y]); };
		vector.drawing = "m " + point(0, 1) + " l " + point(2, 1) + " " + point(2, 3) + " " + point(0, 3);
	}
	vector.editable = vector.editable && visual_vector_clip::IsEditableDrawing(vector.drawing, vector.scale, active);
	return vector;
}

bool CanEditVector(ass::SyntaxTree const& tree, ass::ClipSelection const& masks) {
	if (!masks.exact) return false;
	if (masks.path)
		return visual_vector_clip::IsEditableDrawing(tree.Slice(masks.path->parameters.back()), masks.path_scale);
	// An integral edge can round out of range when projected to screen coordinates.
	return !masks.rectangle_edges || std::ranges::all_of(*masks.rectangle_edges, [](int edge) {
		return visual_vector_clip::IsIntegerEncodable(static_cast<float>(edge));
	});
}

Placement ProjectPlacement(ass::LinePlacement const& placement, AssDialogue const& dialogue,
						   AssStyle const *style, Vector2D script_size) {
	Placement line;
	auto vector = [](ass::LinePlacement::Point p) { return Vector2D(static_cast<float>(p.x), static_cast<float>(p.y)); };
	if (placement.start) {
		line.position = vector(*placement.start);
		if (auto const& move = placement.motion) {
			line.move = Move{.start = line.position, .end = vector(move->end), .start_ms = move->start_ms, .end_ms = move->end_ms};
		}
	}
	else {
		auto const margins = style != nullptr ? ass::ResolveMargins(dialogue.Margin, style->Margin) : dialogue.Margin;
		int const keypad = placement.alignment.value_or(0);
		int const fallback = style != nullptr ? style->alignment : 2;
		int const alignment = keypad != 0 ? keypad : fallback;
		auto const point = ass::DefaultAnchor(script_size.X(), script_size.Y(), alignment, margins);
		// The visual tools historically put implicit handles on integer coordinates.
		line.position = {static_cast<int>(point.x), static_cast<int>(point.y)};
	}
	if (placement.origin) {
		line.origin = vector(*placement.origin);
	}
	return line;
}
}

bool CanEditClip(std::string const& source, bool vector) {
	if (source.find("clip") == std::string::npos) return true;
	ass::SyntaxTree const tree(source, ass::TextSyntax::Literal, ass::LeafMode::Omit);
	auto const operations = ass::Bind(tree, ass::Target::Libass);
	auto const masks = ass::SelectClips(tree, operations);
	return vector ? CanEditVector(tree, masks) : masks.exact;
}

RectClip ReadRectClip(std::string const& source, Vector2D script_size) {
	RectClip clip{.first = {0, 0}, .second = script_size - 1};
	if (source.find("clip") == std::string::npos) return clip;
	ass::SyntaxTree const tree(source, ass::TextSyntax::Literal, ass::LeafMode::Omit);
	auto const operations = ass::Bind(tree, ass::Target::Libass);
	ReadRectangle(clip, tree, ass::SelectClips(tree, operations));
	return clip;
}

VectorClip ReadVectorClip(std::string const& source, visual_vector_clip::ClipDecoder *active) {
	VectorClip clip;
	if (source.find("clip") != std::string::npos) {
		ass::SyntaxTree const tree(source, ass::TextSyntax::Literal, ass::LeafMode::Omit);
		auto const operations = ass::Bind(tree, ass::Target::Libass);
		clip = ReadVector(tree, ass::SelectClips(tree, operations), active);
	}
	if (active && (!clip.editable || clip.drawing.empty())) {
		active->scale = clip.scale;
		active->DecodeFromAss(clip.drawing);
	}
	return clip;
}

Placement ReadPlacement(AssDialogue const& dialogue, AssStyle const *style, Vector2D script_size) {
	return ProjectPlacement(ass::ReadSourcePlacement(dialogue.Text.get()), dialogue, style, script_size);
}

namespace {
Transform ReadGeometry(AssDialogue const& dialogue, AssStyle const *style, Vector2D script_size,
					   ass::GeometrySource *source, Line *full) {
	auto const& text = dialogue.Text.get();
	std::string_view remaining = text;
	ass::ShearSource shear;
	ass::LinePlacement placement;
	bool const clips = full && text.find("clip") != std::string::npos;
	bool pose_tags = false;
	if (source != nullptr) {
		*source = {};
	}
	while (!remaining.empty()) {
		bool const initial = remaining.size() == text.size();
		auto [kind, body] = ass::TakeSourceBlock(remaining);
		if (kind != ass::BlockKind::Override) {
			if (source != nullptr && kind == ass::BlockKind::Text) {
				source->Content();
			}
			continue;
		}
		if (full || source) ass::ReadGeometryBlock(body, initial, shear, source);
		placement.Consume(body);
		pose_tags |= body.find('f') != std::string::npos;
	}
	if (full) full->static_shear = visual_shear::IsStatic(shear);
	ass::StaticPose pose;
	if (style != nullptr) {
		pose.angle_z = style->angle;
		pose.scale_x = style->scalex;
		pose.scale_y = style->scaley;
	}
	if (full) full->clip = {.first = {0, 0}, .second = script_size - 1};
	if (clips || pose_tags) {
		ass::SyntaxTree const tree(text, ass::TextSyntax::Literal, ass::LeafMode::Omit);
		auto operations = ass::Bind(tree, ass::Target::Libass);
		if (clips) {
			auto const masks = ass::SelectClips(tree, operations);
			ReadRectangle(full->clip, tree, masks);
			full->vector_clip = ReadVector(tree, masks);
		}
		if (pose_tags) {
			pose = ass::LeadingPose(tree, std::move(operations), pose);
		}
	}
	return {.placement = ProjectPlacement(placement, dialogue, style, script_size),
		.scale = Vector2D(static_cast<float>(pose.scale_x), static_cast<float>(pose.scale_y)),
		.rotation_x = static_cast<float>(pose.angle_x), .rotation_y = static_cast<float>(pose.angle_y),
		.rotation_z = static_cast<float>(pose.angle_z), .fax = static_cast<float>(pose.shear_x), .fay = static_cast<float>(pose.shear_y)};
}
}

Transform ReadTransform(AssDialogue const& dialogue, AssStyle const *style, Vector2D script_size, ass::GeometrySource *source) {
	return ReadGeometry(dialogue, style, script_size, source, nullptr);
}

Line ReadLine(AssDialogue const& dialogue, AssStyle const *style, Vector2D script_size) {
	Line line;
	line.id = dialogue.Id;
	line.row = dialogue.Row;
	line.text = dialogue.Text.get();
	line.start_ms = dialogue.Start;
	auto const transform = ReadGeometry(dialogue, style, script_size, nullptr, &line);
	line.position = transform.placement.position;
	line.move = transform.placement.move;
	line.origin = transform.placement.origin;
	line.scale = transform.scale;
	line.rotation_x = transform.rotation_x;
	line.rotation_y = transform.rotation_y;
	line.rotation_z = transform.rotation_z;
	line.fax = transform.fax;
	line.fay = transform.fay;
	return line;
}

Line ReadLine(AssDialogue const& dialogue, AssStyle const *style, Vector2D script_size, agi::vfr::Framerate const& timecodes) {
	auto line = ReadLine(dialogue, style, script_size);
	if (!dialogue.Comment) {
		line.first_frame = timecodes.FrameAtTime(dialogue.Start, agi::vfr::START);
		line.last_frame = timecodes.FrameAtTime(dialogue.End, agi::vfr::END);
	}
	line.position_to_move_start_ms = timecodes.TimeAtFrame(timecodes.FrameAtTime(dialogue.Start, agi::vfr::START)) - dialogue.Start;
	line.position_to_move_end_ms = timecodes.TimeAtFrame(timecodes.FrameAtTime(dialogue.Start, agi::vfr::END)) - dialogue.Start;
	return line;
}

void RefreshGeometryFromText(Line& line, Vector2D script_size) {
	AssDialogue dialogue{AssDialogueBase{}};
	dialogue.Text = line.text;
	auto geometry = ReadLine(dialogue, nullptr, script_size);
	line.position = geometry.position;
	line.move = geometry.move;
	line.origin = geometry.origin;
	line.clip = geometry.clip;
	line.vector_clip = std::move(geometry.vector_clip);
}

std::vector<Line> BuildLines(AssFile const& file, agi::vfr::Framerate const& timecodes, Vector2D script_size) {
	std::unordered_map<std::string, AssStyle const *> styles;
	for (auto const& style : file.Styles)
		styles.emplace(style.name, &style);
	std::vector<Line> lines;
	lines.reserve(file.Events.size());
	for (auto const& dialogue : file.Events) {
		auto style = styles.find(dialogue.Style.get());
		auto line = ReadLine(dialogue, style == styles.end() ? nullptr : style->second, script_size, timecodes);
		lines.push_back(std::move(line));
	}
	return lines;
}

void SetOverride(AssDialogue& line, std::string tag, std::string const& value, ClipDirection direction) {
	std::string_view remove;
	if (tag == "\\1c")
		remove = "\\c";
	else if (tag == "\\frz")
		remove = "\\fr";
	else if (tag == "\\pos")
		remove = "\\move";
	else if (tag == "\\move")
		remove = "\\pos";
	else if (tag == "\\clip")
		remove = "\\iclip";
	else if (tag == "\\iclip")
		remove = "\\clip";
	auto const& source = line.Text.get();
	if ((tag == "\\clip" || tag == "\\iclip") && source.find("clip") != std::string::npos) {
		ass::SyntaxTree const tree(source, ass::TextSyntax::Literal, ass::LeafMode::Omit);
		auto const operations = ass::Bind(tree, ass::Target::Libass);
		auto const masks = ass::SelectClips(tree, operations);
		if (!masks.exact) {
			return;
		}
		AssOverrideTag replacement(tag + value);
		bool const rectangle = replacement.Params.size() == 4;
		if (!rectangle && !CanEditVector(tree, masks)) return;
		auto const *slot = rectangle || !masks.path ? masks.rectangle : masks.path;
		if (direction == ClipDirection::Preserve) {
			auto const *mask = slot ? slot : masks.path;
			tag = mask && mask->definition->name == "iclip" ? "\\iclip" : "\\clip";
			remove = tag == "\\clip" ? "\\iclip" : "\\clip";
			replacement.Name = tag;
		}
		// Only collapse aliases in a leading block containing one kind of exact mask.
		if (rectangle && !slot && masks.path) {
			line.Text = "{" + static_cast<std::string>(replacement) + "}" + source;
			return;
		}
		if (slot && ((masks.rectangle && masks.path) || tree.Tags()[slot->node].block != 0)) {
			auto const span = slot->consumed;
			line.Text = std::string(source).replace(span.start, span.length, static_cast<std::string>(replacement));
			return;
		}
	}
	auto const [open, close] = agi::ass::NextBraceBlock(source, 0, agi::ass::BraceMode::Source);
	if (open != 0 || close == std::string::npos || (close > 1 && source.find('\\') >= close)) {
		line.Text = "{" + tag + value + "}" + source;
		return;
	}
	std::string_view body(source.data() + 1, close - 1);
	std::string result = "{";
	result.reserve(source.size() + tag.size() + value.size());
	while (!body.empty()) {
		auto const raw = ass::TakeOverrideTag(body);
		if (raw.starts_with('\\')) {
			auto const command = ass::Recognize(raw.substr(1));
			auto const spelling = raw.substr(0, command.name.size() + 1);
			if (!command.ambiguous && (spelling == tag || spelling == remove)) {
				continue;
			}
		}
		result.append(raw);
	}
	// A preserved nested or padded placement can still win the first slot.
	bool prepend = false;
	if (tag == "\\pos" || tag == "\\move" || tag == "\\org") {
		ass::LinePlacement kept;
		kept.Consume(std::string_view(result).substr(1));
		prepend = kept.depth_limit || (tag == "\\org" ? kept.origin.has_value() : kept.start.has_value());
	}
	// Normalize only the generated command. Clip encoders include a trailing separator.
	result.insert(prepend ? 1 : result.size(), static_cast<std::string>(AssOverrideTag(tag + value)));
	result.append(source, close);
	line.Text = std::move(result);
}

std::string SetOverride(std::string const& text, std::string const& tag, std::string const& value) {
	AssDialogue line{AssDialogueBase{}};
	line.Text = text;
	SetOverride(line, tag, value);
	return line.Text.get();
}
}
