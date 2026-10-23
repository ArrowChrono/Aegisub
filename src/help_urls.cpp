#include "help_urls.h"

#include <stdexcept>

namespace aegisub::help {

std::string GlobalUrl(std::string_view command) {
	if (command == "help/contents")
		return "https://mirimirim.github.io/aegisite/docs";
	if (command == "help/changelog")
		return "https://mirimirim.github.io/aegisite/changelog/";
	if (command == "help/website")
		return "https://mirimirim.github.io/aegisite";
	if (command == "help/bugs")
		return "https://github.com/AmusementClub/Aegisub/issues";
	if (command == "help/video")
		return ManualPageUrl(VisualTypesettingPage);
	throw std::invalid_argument("Unknown help command: " + std::string(command));
}

std::string ManualPageUrl(std::string_view slug) {
	auto const anchor = slug.find('#');
	std::string result = "http://docs.aegisub.org/3.2/";
	result.append(slug.substr(0, anchor));
	result += '/';
	if (anchor != std::string_view::npos)
		result.append(slug.substr(anchor));
	return result;
}

}
