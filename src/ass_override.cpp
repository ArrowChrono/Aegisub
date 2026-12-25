// Copyright (c) 2005, Rodrigo Braz Monteiro
// Copyright (c) 2010, Thomas Goyne <plorkyeran@aegisub.org>
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions are met:
//
//   * Redistributions of source code must retain the above copyright notice,
//     this list of conditions and the following disclaimer.
//   * Redistributions in binary form must reproduce the above copyright notice,
//     this list of conditions and the following disclaimer in the documentation
//     and/or other materials provided with the distribution.
//   * Neither the name of the Aegisub Group nor the names of its contributors
//     may be used to endorse or promote products derived from this software
//     without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
// POSSIBILITY OF SUCH DAMAGE.
//
// Aegisub Project http://www.aegisub.org/

#include "ass_dialogue.h"

#include "ass/command_scan.h"
#include "ass/font_geometry.h"
#include "ass/tag_definition.h"
#include "ass_compat.h"

#include <libaegisub/color.h>
#include <libaegisub/exception.h>
#include <libaegisub/make_unique.h>
#include <libaegisub/string_utils.h>
#include <libaegisub/util.h>

#include <algorithm>
#include <array>
#include <limits>

AssOverrideParameter::AssOverrideParameter(VariableDataType type, AssParameterClass classification)
: type(type)
, classification(classification)
{
}

AssOverrideParameter::~AssOverrideParameter() = default;

void AssOverrideParameter::SetEmpty() {
	omitted = false;
	empty = true;
	value.clear();
	block.reset();
}

template<> std::string AssOverrideParameter::Get<std::string>() const {
	if (omitted) throw agi::InternalError("AssOverrideParameter::Get() called on omitted parameter");
	if (block.get()) {
		std::string str(block->GetText());
		if (agi::util::strings::starts_with(str, "{")) str.erase(begin(str));
		if (agi::util::strings::ends_with(str, "}")) str.erase(end(str) - 1);
		return str;
	}
	return value;
}

std::string_view AssOverrideParameter::TextForParsing(std::string& serialized) const {
	if (!omitted && !block) return value;
	serialized = Get<std::string>();
	return serialized;
}

template<> int AssOverrideParameter::Get<int>() const {
	std::string serialized;
	auto const text = TextForParsing(serialized);
	if (classification == AssParameterClass::ALPHA) {
		int alpha = 0;
		AssCompat::ParseOverrideAlpha(text, alpha);
		return agi::util::mid<int>(0, alpha, 255);
	}
	int value = 0;
	bool karaoke = classification == AssParameterClass::KARAOKE || classification == AssParameterClass::KARAOKE_START;
	AssCompat::ParseInteger(text, value, karaoke ? AssCompat::IntegerOverflow::Reject : AssCompat::IntegerOverflow::Wrap);
	return value;
}

template<> double AssOverrideParameter::Get<double>() const {
	double value = 0.0;
	std::string serialized;
	AssCompat::ParseFloat(TextForParsing(serialized), value);
	return value;
}

template<> float AssOverrideParameter::Get<float>() const {
	return static_cast<float>(Get<double>());
}

template<> bool AssOverrideParameter::Get<bool>() const {
	return Get<int>() != 0;
}

template<> agi::Color AssOverrideParameter::Get<agi::Color>() const {
	agi::Color color;
	std::string serialized;
	AssCompat::ParseOverrideColor(TextForParsing(serialized), color);
	return color;
}

template<> AssDialogueBlockOverride *AssOverrideParameter::Get<AssDialogueBlockOverride*>() const {
	if (!block) {
		block = agi::make_unique<AssDialogueBlockOverride>(Get<std::string>());
		block->ParseTags();
	}
	return block.get();
}

template<> void AssOverrideParameter::Set<std::string>(std::string new_value) {
	omitted = false;
	empty = false;
	value = new_value;
	block.reset();
}

template<> void AssOverrideParameter::Set<int>(int new_value) {
	if (classification == AssParameterClass::ALPHA)
		Set(AssCompat::FormatOverrideAlpha(new_value));
	else
		Set(AssCompat::FormatInteger(new_value));
}

template<> void AssOverrideParameter::Set<double>(double new_value) {
	Set(AssCompat::FormatFloat(new_value));
}

template<> void AssOverrideParameter::Set<bool>(bool new_value) {
	Set<int>(new_value);
}

namespace {
// Keep raw slots in the mutable tag. Only nonempty arguments take part in
// selecting the fade signature and the two duration anchors.
void parse_fade(AssOverrideTag& tag, aegisub::ass::TagDefinition const& def, std::vector<std::string> const& values) {
	using enum AssParameterClass;
	auto const count = std::ranges::count_if(values, [](auto const& value) { return !value.empty(); });
	auto const signature = def.EditorParameters(count);
	if (signature.empty()) {
		return;
	}
	std::array<size_t, 7> slots{};
	size_t next = 0;
	auto& params = tag.Params;
	for (auto const& value : values) {
		if (value.empty()) {
			params.emplace_back(VariableDataType::INT, NORMAL).SetEmpty();
			continue;
		}
		slots[next] = params.size();
		auto const& spec = signature[next++];
		params.emplace_back(spec.type, spec.classification).Set(value);
	}
	if (count == 7) {
		if (!aegisub::ass::UsesFadeDurations(params[slots[3]].Get(0), params[slots[6]].Get(0))) {
			return;
		}
		params[slots[3]].classification = params[slots[6]].classification = NORMAL;
		params[slots[5]].classification = RELATIVE_TIME_END;
	}
	auto& fade_in = params[slots[count == 7 ? 4 : 0]];
	if (fade_in.Get(0) == 0) {
		fade_in.classification = NORMAL;
	}
}

// Classify the original interval before any callback rewrites a slot.
void classify_time_slots(AssOverrideTag& tag, aegisub::ass::TagDefinition const& def) {
	using enum AssParameterClass;
	auto& params = tag.Params;
	if (def.name == "move" && params[4].Get(1) == 0 && params[5].Get(1) == 0) {
		params[4].classification = params[5].classification = NORMAL;
	}
	else if (def.name == "t" && params[1].Get(1) == 0) {
		params[1].classification = NORMAL;
		if (params[0].Get(1) == 0) {
			params[0].classification = NORMAL;
		}
	}
}

void parse_parameters(AssOverrideTag& tag, std::string_view command, aegisub::ass::TagDefinition const& def, std::string_view& suffix) {
	auto values = aegisub::ass::EditorArguments(command, def, &suffix);
	if (def.writes == aegisub::ass::field::Fade) {
		parse_fade(tag, def, values);
		return;
	}
	if (command.size() == def.name.size() && !def.editor->empty()) {
		values.emplace_back();
	}
	auto count = values.size();
	constexpr size_t mask_width = std::numeric_limits<std::uint8_t>::digits;
	auto mask = count > 0 && count <= mask_width ? 1U << (count - 1) : 0U;
	size_t index = 0;
	for (auto const& spec : def.EditorParameters(count)) {
		auto& param = tag.Params.emplace_back(spec.type, spec.classification);
		if ((spec.arity_mask & mask) == 0 || index >= count) {
			continue;
		}
		auto const& value = values[index++];
		if (value.empty()) {
			param.SetEmpty();
		}
		else {
			param.Set(value);
		}
	}
	if (!tag.Params.empty()) {
		classify_time_slots(tag, def);
	}
}

// Identical digits may occur in the suffix and the list. Bind the actual
// source slot before splicing edits and preserve incompatible forms intact.
bool bind_metric_source(AssOverrideTag& tag, std::string_view& raw, std::string& result) {
	std::string_view argument;
	if (tag.Name == "\\fs") {
		argument = aegisub::ass::FontNumberArgument(raw);
		if (aegisub::ass::IsRelativeFontSize(argument) || !aegisub::ass::ParseTagNumber(argument)) {
			return false;
		}
	}
	else if (tag.Name == "\\pbo" && raw.find('(') != std::string_view::npos) {
		argument = agi::ass::NumericListArgument(raw).value_or(std::string_view{});
		// An empty list falls back to the prefix, including its padding.
		argument.remove_prefix(aegisub::ass::CommandPadding(argument));
		argument = argument.substr(0, argument.find_last_not_of(" \t") + 1);
		if (!aegisub::ass::ParseTagInteger(argument)) {
			return false;
		}
	}
	else {
		return true;
	}
	auto const offset = static_cast<size_t>(argument.data() - raw.data());
	result.append(raw.substr(0, offset));
	raw.remove_prefix(offset);
	tag.Params.front().Set(std::string(argument));
	return true;
}

}

// The parser trims parameters. Splice only the changed values into the original
// bytes so whitespace, omitted arguments and unrelated tags survive, even in \t.
std::string RewriteOverrideParameters(AssDialogueBlockOverride& block,
	std::function<void(AssOverrideTag const&, AssOverrideParameter&)> const& rewrite) {
	std::string_view body = block.GetRawText();
	std::string result;
	for (auto& tag : block.Tags) {
		auto raw = aegisub::ass::TakeOverrideTag(body);
		// The general parser counts trailing bytes as an extra parameter.
		// Ignore whitespace for argument binding only, keeping it in the output.
		if (raw.ends_with(' ') || raw.ends_with('\t')) {
			auto trimmed = agi::util::strings::trim_right_copy(raw);
			if (trimmed.ends_with(')')) {
				tag.SetText(trimmed);
			}
		}
		result += tag.Name;
		raw.remove_prefix(tag.Name.size());
		if (!bind_metric_source(tag, raw, result)) {
			result.append(raw);
			continue;
		}
		for (auto& param : tag.Params) {
			if (param.omitted || param.empty) {
				continue;
			}
			auto value = param.Get<std::string>();
			auto pos = raw.find(value);
			if (pos == std::string_view::npos) {
				throw agi::InternalError("Parsed override does not match its source");
			}
			result.append(raw.substr(0, pos));
			if (param.GetType() == VariableDataType::BLOCK) {
				result += RewriteOverrideParameters(*param.Get<AssDialogueBlockOverride*>(), rewrite);
			}
			else {
				rewrite(tag, param);
				result += param.Get<std::string>();
			}
			raw.remove_prefix(pos + value.size());
		}
		result.append(raw);
	}
	return result;
}

void AssDialogueBlockOverride::ParseTags() {
	ParseTags(0);
}

int AssDialogueBlockOverride::ParseTags(int drawing_level) {
	Tags.clear();
	std::string_view remaining = text;
	while (!remaining.empty()) {
		Tags.emplace_back(std::string(aegisub::ass::TakeSourceTag(remaining, drawing_level)));
	}
	return drawing_level;
}

void AssDialogueBlockOverride::AddTag(std::string const& tag) {
	Tags.emplace_back(tag);
}

std::string AssDialogueBlockOverride::GetText() {
	std::string serialized = "{";
	for (auto const& tag : Tags)
		serialized += static_cast<std::string>(tag);
	serialized += "}";
	return serialized;
}

void AssDialogueBlockOverride::ProcessParameters(ProcessParametersCallback callback, void *userData) {
	for (auto& tag : Tags) {
		for (auto& par : tag.Params) {
			if (par.omitted || par.empty) continue;

			callback(tag.Name, &par, userData);

			// Go recursive if it's a block parameter
			if (par.GetType() == VariableDataType::BLOCK)
				par.Get<AssDialogueBlockOverride*>()->ProcessParameters(callback, userData);
		}
	}
}

AssOverrideTag::AssOverrideTag(std::string const& text) {
	SetText(text);
}

void AssOverrideTag::Clear() {
	suffix.reset();
	Params.clear();
	valid = false;
}

void AssOverrideTag::SetText(const std::string &text) {
	Clear();
	if (text.starts_with('\\')) {
		auto command = std::string_view(text).substr(1);
		if (auto const *def = aegisub::ass::RecognizeEditorPrefix(command)) {
			Params.reserve(6);
			std::string_view tail;
			parse_parameters(*this, command, *def, tail);
			// A fade with no supported signature has no safe mutable slots.
			// Keep it opaque so serializing a different edit cannot discard its bytes.
			if (def->writes == aegisub::ass::field::Fade && Params.empty()) {
				Name = text;
				return;
			}
			if (!tail.empty()) {
				suffix = std::make_unique<std::string>(tail);
			}
			Name.assign(1, '\\');
			Name.append(def->name);
			valid = true;
			return;
		}
	}

	// Junk tag
	Name = text;
	valid = false;
}

std::optional<std::string> AssOverrideTag::ResetStyleName() const {
	if (Name == "\\r") {
		auto raw = Params.empty() ? std::string{} : Params.front().Get(std::string{});
		return std::string(aegisub::ass::ReadScalarArgument(raw));
	}
	if (!valid && Name.starts_with('\\')) {
		auto name = aegisub::ass::ResetArgument(std::string_view(Name).substr(1));
		if (name) {
			return std::string(aegisub::ass::ReadScalarArgument(*name));
		}
	}
	return {};
}

AssOverrideTag::operator std::string() const {
	std::string result = Name;

	// Determine if it needs parentheses
	bool parentheses = Params.size() > 1;
	if (parentheses) result += "(";

	// Add parameters
	bool first = true;
	for (auto const& param : Params) {
		if (param.omitted) continue;
		if (!first)
			result += ",";
		if (!param.empty)
			result += param.Get<std::string>();
		first = false;
	}

	if (parentheses) result += ")";
	if (suffix) {
		result += *suffix;
	}
	return result;
}
