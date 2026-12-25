#include "video_aspect_ratio_ops.h"

#include <libaegisub/string_utils.h>
#include <libaegisub/util.h>

#include <cmath>

namespace {

constexpr double kMinAspectRatio = 0.5;
constexpr double kMaxAspectRatio = 5.0;

bool TryParseDouble(std::string_view value, double& out) {
	while (!value.empty() && agi::util::strings::is_space(value.front())) value.remove_prefix(1);
	while (!value.empty() && agi::util::strings::is_space(value.back())) value.remove_suffix(1);
	return agi::util::try_parse(value, &out);
}

bool TryParseFractionalOrResolutionRatio(std::string_view value, double& out) {
	auto separator = value.find_first_of(":/xX");
	if (separator == std::string_view::npos)
		return false;
	if (value.find_first_of(":/xX", separator + 1) != std::string_view::npos)
		return false;

	double numerator = 0.0;
	double denominator = 0.0;
	if (!TryParseDouble(value.substr(0, separator), numerator)
		|| !TryParseDouble(value.substr(separator + 1), denominator)
		|| denominator == 0.0)
		return false;

	out = numerator / denominator;
	return std::isfinite(out);
}

}

namespace aegisub::video_aspect_ratio_ops {

ParseResult ParseCustomAspectRatio(std::string_view value) {
	double parsed = 0.0;
	if (!TryParseDouble(value, parsed) && !TryParseFractionalOrResolutionRatio(value, parsed))
		return {};

	if (!std::isfinite(parsed))
		return {};

	if (parsed < kMinAspectRatio || parsed > kMaxAspectRatio)
		return {ParseStatus::OutOfRange, parsed};

	return {ParseStatus::Valid, parsed};
}

}
