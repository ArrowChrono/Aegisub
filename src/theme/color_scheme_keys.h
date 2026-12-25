#pragma once
#include <array>
#include <string>
#include <vector>
namespace aegisub::theme {
enum class ThemeTone {
	Light,
	Dark
};

inline constexpr std::array SyntaxNames{"Brackets", "Comment", "Drawing Command", "Drawing X", "Drawing Y", "Error", "Karaoke Template", "Karaoke Variable", "Line Break", "Normal", "Parameters", "Slashes", "Tags"};
struct SchemeKey {
	std::string light, dark;
	std::string const& For(ThemeTone tone) const { return tone == ThemeTone::Dark ? dark : light; }
};
struct SchemeKeys {
	std::vector<SchemeKey> paired;
	std::vector<std::string> shared, typography;
};
SchemeKeys const& ColorSchemeKeyTable();
}
