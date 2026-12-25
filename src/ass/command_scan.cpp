#include "command_scan.h"
#include "tag_definition.h"

#include "../ass_compat.h"
#include <libaegisub/string_utils.h>

namespace aegisub::ass {
namespace {
std::vector<std::string> TokenizeEditorArguments(std::string_view command, TagDefinition const& def, std::string_view *suffix) {
	auto text = command.substr(def.name.size());
	if (def.writes == field::Fade) {
		text.remove_prefix(CommandPadding(text));
		auto const close = text.find(')');
		if (!text.starts_with('(') || close == std::string_view::npos) {
			return {};
		}
		// A nested open makes the target's first close disagree with the
		// mutable parser's balanced list. Preserve the entire command verbatim.
		if (text.find('(', 1) < close) {
			return {};
		}
		if (suffix != nullptr) {
			*suffix = text.substr(close + 1);
		}
		text = text.substr(0, close + 1);
	}
	if (text.starts_with('(')) return EditorArgumentList(text);
	std::vector<std::string> parameters;

	if (text.empty()) {
		return parameters;
	}

	// Trimming a literal family named "0" would turn it into a reset.
	if (def.name == "fn" && CommandPadding(text) != 0 && FontFamilyArgument(text) == "0")
		parameters.emplace_back(text);
	// Leading whitespace is part of a strict reset name.
	else if (def.name == "r")
		parameters.emplace_back(*ResetArgument(command));
	else
		parameters.emplace_back(agi::util::strings::trim_copy(text));
	return parameters;
}
}

std::vector<std::string> EditorArgumentList(std::string_view text) {
	std::vector<std::string> parameters;
	parameters.reserve(6);
	// Legacy blocks accept a modifier tail in any parenthesized command.
	CommandScan scan(CommandScan::Syntax::Modifiers);
	size_t start = 1;
	for (size_t i = 0; i < text.size(); ++i) {
		auto event = scan.Read(text[i]);
		if (event != CommandScan::Event::Separator && scan.Depth() != 0) {
			continue;
		}
		parameters.emplace_back(agi::util::strings::trim_copy(agi::util::strings::subview(text, start, i - start)));
		start = i + 1;
		if (scan.Depth() == 0) {
			// Keep any trailing bytes as one untrimmed parameter for round trips.
			if (start < text.size()) {
				parameters.emplace_back(text.substr(start));
			}
			return parameters;
		}
	}
	parameters.emplace_back(agi::util::strings::trim_copy(agi::util::strings::subview(text, start)));
	return parameters;
}

std::vector<std::string> EditorArguments(std::string_view command, TagDefinition const& def, std::string_view *suffix) {
	bool const numeric_font = IsNumericFontField(def.writes);
	if (numeric_font) {
		auto const text = command.substr(def.name.size());
		// Encoding has one string slot. The font inventory needs the complete
		// spelling, including any padding, extra slots and trailing text.
		if (def.writes == field::Encoding && !text.empty()) {
			return {std::string(text)};
		}
		// Removing the outer list would make the inner '(' start a new
		// argument lookup when the font request reads the mutable slot.
		if (text.starts_with('(') && HasNestedFontArgument(text)) {
			return {std::string(text)};
		}
	}
	auto values = TokenizeEditorArguments(command, def, suffix);
	// Keep a later nonempty scalar instead of turning an empty first slot into a reset.
	if ((def.name == "r" || def.name == "fn" || numeric_font) && values.size() > 1 && values.front().empty()) {
		auto const raw = def.name == "r" ? *ResetArgument(command) : command.substr(def.name.size());
		auto const list = raw.substr(0, raw.find_last_not_of(" \t") + 1);
		auto const argument = numeric_font ? FontNumberArgument(list) : ReadScalarArgument(list);
		if (!argument.empty() && argument != list) {
			values.assign(1, std::string(raw));
		}
	}
	return values;
}

std::string_view TakeSourceTag(std::string_view& remaining, int& drawing_level) {
	auto raw = TakeOverrideTag(remaining);
	if (!raw.starts_with('\\')) {
		return raw;
	}
	auto command = raw.substr(1);
	auto padding = CommandPadding(command);
	command.remove_prefix(padding);
	if (command.starts_with('p')) {
		// Padded names bypass the mutable editor's prefix table.
		auto const *def = padding == 0 ? RecognizeEditorPrefix(command) : nullptr;
		if ((def != nullptr ? def->name : Recognize(command).name) == "p") {
			drawing_level = agi::ass::DrawingLevel(command.substr(1)).value_or(0);
		}
	}
	return raw;
}

std::vector<std::string_view> SplitLibassArgs(std::string_view region) {
	std::vector<std::string_view> parts;
	while (!region.empty()) {
		auto part = TakeArgument(region);
		if (!part.empty()) {
			parts.push_back(part);
		}
	}
	return parts;
}

std::string_view TransformBody(std::string_view region) {
	for (size_t i = 0; i < TransformArguments::max_slots && !region.empty(); ++i) {
		auto const part = TakeArgument(region);
		if (part.find('\\') != std::string_view::npos) {
			return part;
		}
	}
	return {};
}

bool ContainsAuthoredMove(std::string_view modifiers) {
	while (true) {
		auto const start = modifiers.find('\\');
		if (start == std::string_view::npos) {
			return false;
		}
		modifiers.remove_prefix(start + 1);
		if (modifiers.substr(CommandPadding(modifiers)).starts_with("move")) {
			return true;
		}
	}
}

double ArgToDouble(std::string_view value) {
	double out = 0.0;
	AssCompat::ParseFloat(value, out);
	return out;
}
}
