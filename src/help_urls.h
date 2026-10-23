#pragma once

#include <string>
#include <string_view>

namespace aegisub::help {

inline constexpr char VisualTypesettingPage[] = "Visual_Typesetting";

std::string GlobalUrl(std::string_view command);
std::string ManualPageUrl(std::string_view slug);

}
