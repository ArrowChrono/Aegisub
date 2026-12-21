// Copyright (c) 2012, Thomas Goyne <plorkyeran@aegisub.org>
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

#include "libaegisub/calltip_provider.h"

#include "libaegisub/ass/command.h"
#include "libaegisub/ass/dialogue_parser.h"

#include <algorithm>
#include <utility>

namespace {
// Keep overloads together in increasing arity. Both fade spellings accept both forms.
constexpr std::pair<std::string_view, std::string_view> prototypes[] = {
	{"K", "\\KDuration"},
	{"a", "\\aAlignment"},
	{"b", "\\bWeight"},
	{"c", "\\cColour"},
	{"i", "\\i1/0"},
	{"k", "\\kDuration"},
	{"p", "\\pExponent"},
	{"q", "\\qWrap Style"},
	{"r", "\\rStyle"},
	{"s", "\\s1/0"},
	{"t", "\\t(Tags)"},
	{"t", "\\t(Acceleration,Tags)"},
	{"t", "\\t(Start Time,End Time,Tags)"},
	{"t", "\\t(Start Time,End Time,Acceleration,Tags)"},
	{"u", "\\u1/0"},
	{"1a", "\\1aAlpha"},
	{"1c", "\\1cColour"},
	{"2a", "\\2aAlpha"},
	{"2c", "\\2cColour"},
	{"3a", "\\3aAlpha"},
	{"3c", "\\3cColour"},
	{"4a", "\\4aAlpha"},
	{"4c", "\\4cColour"},
	{"an", "\\anAlignment"},
	{"be", "\\beStrength"},
	{"fe", "\\feEncoding"},
	{"fn", "\\fnFont Name"},
	{"fr", "\\frAngle"},
	{"fs", "\\fsFont Size"},
	{"kf", "\\kfDuration"},
	{"ko", "\\koDuration"},
	{"kt", "\\ktStart (cs)"},
	{"fax", "\\faxFactor"},
	{"fay", "\\fayFactor"},
	{"frx", "\\frxAngle"},
	{"fry", "\\fryAngle"},
	{"frz", "\\frzAngle"},
	{"fsp", "\\fspSpacing"},
	{"org", "\\org(X,Y)"},
	{"pbo", "\\pboOffset"},
	{"pos", "\\pos(X,Y)"},
	{"blur", "\\blurStrength"},
	{"bord", "\\bordWidth"},
	{"clip", "\\clip(Command)"},
	{"clip", "\\clip(Scale,Command)"},
	{"clip", "\\clip(X1,Y1,X2,Y2)"},
	{"fad", "\\fad(Start Time,End Time)"},
	{"fad", "\\fad(Start Alpha,Middle Alpha,End Alpha,Start In,End In,Start Out,End Out)"},
	{"fade", "\\fade(Start Time,End Time)"},
	{"fade", "\\fade(Start Alpha,Middle Alpha,End Alpha,Start In,End In,Start Out,End Out)"},
	{"fscx", "\\fscxScale"},
	{"fscy", "\\fscyScale"},
	{"move", "\\move(X1,Y1,X2,Y2)"},
	{"move", "\\move(X1,Y1,X2,Y2,Start Time,End Time)"},
	{"shad", "\\shadDepth"},
	{"alpha", "\\alphaAlpha"},
	{"iclip", "\\iclip(Command)"},
	{"iclip", "\\iclip(Scale,Command)"},
	{"iclip", "\\iclip(X1,Y1,X2,Y2)"},
	{"xbord", "\\xbordWidth"},
	{"xshad", "\\xshadDepth"},
	{"ybord", "\\ybordWidth"},
	{"yshad", "\\yshadDepth"},
};
}

namespace agi {
std::vector<std::string_view> Calltip::ParameterLabels() const {
	std::vector<std::string_view> labels;
	if (!text) return labels;
	std::string_view prototype = text;
	auto open = prototype.find('(');
	if (open == 0 || open == prototype.npos || prototype[open - 1] == ' ' || !prototype.ends_with(')')) return labels;
	for (size_t start = open + 1; start < prototype.size();) {
		auto end = prototype.find_first_of(",)", start);
		labels.push_back(prototype.substr(start, end - start));
		start = end + 1;
	}
	return labels;
}

Calltip GetTagCalltip(std::string_view name, size_t tag_position, size_t count, std::optional<size_t> active) {
	std::string_view signature;
	for (auto const& [tag, text] : prototypes) {
		if (tag != name) continue;
		signature = text;
		if (count <= 1 + static_cast<size_t>(std::ranges::count(signature, ','))) break;
	}
	if (signature.empty()) return {};

	size_t start = name.size() + 1;
	if (signature[start] != '(')
		return {.text = signature.data(), .highlight_start = start, .highlight_end = signature.size(), .tag_position = tag_position};
	if (!active) return {.text = signature.data(), .tag_position = tag_position};
	++start;
	for (size_t i = 0; i < *active; ++i) {
		auto comma = signature.find(',', start);
		if (comma == std::string_view::npos) return {};
		start = comma + 1;
	}
	return {.text = signature.data(), .highlight_start = start, .highlight_end = signature.find_first_of(",)", start), .tag_position = tag_position};
}

Calltip GetSourceCalltip(std::string_view source, size_t tag_position, size_t tag_length, size_t pos) {
	auto name = source.substr(tag_position, tag_length);
	auto open = source.find_first_not_of(" \t", tag_position + name.size());
	if (open == std::string_view::npos || source[open] != '(') return GetTagCalltip(name, tag_position, 1, 0);

	// A transform's modifier list is a single argument, including nested commas.
	auto args = source.substr(open + 1);
	args = args.substr(0, args.find_first_of(")}"));
	auto caret = std::clamp(pos, open + 1, open + 1 + args.size()) - (open + 1);
	caret = std::min(caret, args.find('\\'));
	auto start = args.substr(0, caret).rfind(',') + 1;
	auto end = args.find(',', caret);
	std::optional<size_t> active;
	size_t count = 0;
	auto remaining = args;
	while (!remaining.empty()) {
		auto arg = ass::TakeArgument(remaining);
		if (arg.empty()) break;
		auto index = static_cast<size_t>(arg.data() - args.data());
		if (index >= start && index < end) active = count;
		++count;
	}
	return GetTagCalltip(name, tag_position, count, active);
}

Calltip GetCalltip(std::vector<ass::DialogueToken> const& tokens, std::string const& text, size_t pos) {
	namespace dt = ass::DialogueTokenType;
	std::string_view source = text;
	std::string_view name;
	std::vector<std::string_view> parents;
	size_t offset = 0;
	for (auto const& token : tokens) {
		if (offset > pos) break;
		if (token.type == dt::TAG_NAME) {
			name = source.substr(offset, token.length);
		}
		else if (token.type == dt::TAG_START) {
			name = parents.empty() ? std::string_view{} : parents.back();
		}
		else if (offset == pos) break;
		else if (token.type == dt::OVR_END || token.type == dt::COMMENT) {
			parents.clear();
			name = {};
		}
		else if (token.type == dt::OPEN_PAREN) {
			parents.insert(parents.end(), token.length, name);
		}
		else if (token.type == dt::CLOSE_PAREN) {
			// Adjacent closing parentheses share one token. Only consume the ones
			// before the caret, preserving the legacy end tip for simple functions.
			auto closes = std::min({token.length, pos - offset, parents.size()});
			for (size_t i = 0; i < closes; ++i) {
				auto closed = parents.back();
				parents.pop_back();
				if (!parents.empty()) name = parents.back();
				else if (closed == "t") name = {};
			}
		}
		offset += token.length;
	}
	if (name.empty()) return {};
	return GetSourceCalltip(source, static_cast<size_t>(name.data() - source.data()), name.size(), pos);
}
}
