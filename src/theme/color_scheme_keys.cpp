#include "color_scheme_keys.h"
namespace aegisub::theme {
SchemeKeys const& ColorSchemeKeyTable() {
	static auto const keys = [] {
		SchemeKeys table;
		auto add = [&](std::string const& key) { table.paired.push_back({.light = "Colour/" + key, .dark = "Colour/Dark/" + key}); };
		for (auto name : {"Active Border", "Background/Background", "Background/Comment", "Background/Inframe", "Background/Selected Comment", "Background/Selection", "Collision", "CPS Error", "Header", "Left Column", "Lines", "Selection", "Standard"}) add(std::string("Subtitle Grid/") + name);
		for (auto name : {"Background", "Character Marker", "Character Marker Error"}) add(std::string("Subtitle/") + name);
		for (auto name : SyntaxNames) {
			add(std::string("Subtitle/Syntax/") + name);
			add(std::string("Subtitle/Syntax/Background/") + name);
			table.typography.push_back(std::string("Colour/Subtitle/Syntax/Bold/") + name);
		}
		table.typography.emplace_back("Colour/Subtitle/Syntax/Underline/Drawing Endpoint");
		for (auto name : {"Keyframe", "Line Boundary Inactive Line", "Line boundary End", "Line boundary Start", "Play Cursor", "Seconds Line", "Syllable Boundaries"}) table.shared.push_back(std::string("Colour/Audio Display/") + name);
		for (auto name : {"Highlight Primary", "Highlight Secondary", "Lines Primary", "Lines Secondary", "Perspective Invalid Line", "Perspective Invalid Handle"}) table.shared.push_back(std::string("Colour/Visual Tools/") + name);
		table.shared.emplace_back("Audio/Colour Schemes");
		return table;
	}();
	return keys;
}
}
