#pragma once
#include <array>
#include <cstdint>
#include <string>
namespace aegisub::gacui {
struct PreferencesOptions {
	std::array<bool, 6> flags{};
	std::string font_face;
	std::int64_t font_size = 10;
	std::int64_t find_history = 16;
	bool operator==(PreferencesOptions const&) const = default;
};
PreferencesOptions ReadPreferencesOptions();
void ResetPreferencesOptions();
void WritePreferencesOptions(PreferencesOptions const& options);
}
