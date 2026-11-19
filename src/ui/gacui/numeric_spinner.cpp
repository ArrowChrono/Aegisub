#include "numeric_spinner.h"

#include "AegisubIntegerSpinner.h"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

namespace aegisub::gacui {
namespace {
constexpr int maximum_decimal_places = std::numeric_limits<double>::digits - std::numeric_limits<double>::min_exponent;
constexpr size_t format_buffer_size = 1 + std::numeric_limits<double>::max_exponent10 + 1 + 1 + maximum_decimal_places;
}

vl::Nullable<double> ParseNumericText(vl::WString const& text, vl::vint decimal_places) {
	if (decimal_places < 0 || decimal_places > maximum_decimal_places || text.Length() == 0)
		return {};
	vl::vint position = text[0] == L'-' ? 1 : 0;
	auto integer_start = position;
	while (position < text.Length() && text[position] >= L'0' && text[position] <= L'9')
		++position;
	if (position == integer_start)
		return {};
	if (position < text.Length()) {
		if (decimal_places == 0 || text[position] != L'.')
			return {};
		auto fractional_start = ++position;
		while (position < text.Length() && text[position] >= L'0' && text[position] <= L'9')
			++position;
		if (position == fractional_start || position - fractional_start > decimal_places)
			return {};
	}
	if (position != text.Length())
		return {};

	std::string ascii;
	ascii.reserve(static_cast<size_t>(text.Length()));
	for (vl::vint i = 0; i < text.Length(); ++i)
		ascii.push_back(static_cast<char>(text[i]));
	if (decimal_places == 0) {
		int32_t value = 0;
		auto result = std::from_chars(ascii.data(), ascii.data() + ascii.size(), value);
		if (result.ec != std::errc{} || result.ptr != ascii.data() + ascii.size())
			return {};
		return vl::Nullable<double>(static_cast<double>(value));
	}
	double value = 0.0;
	auto result = std::from_chars(ascii.data(), ascii.data() + ascii.size(), value, std::chars_format::fixed);
	if (result.ec != std::errc{} || result.ptr != ascii.data() + ascii.size() || !std::isfinite(value))
		return {};
	return vl::Nullable<double>(value);
}

namespace {
vl::WString FormatNumericValue(double value, vl::vint decimal_places) {
	if (decimal_places < 0 || decimal_places > maximum_decimal_places || !std::isfinite(value))
		return {};
	std::array<char, format_buffer_size> buffer;
	std::to_chars_result result;
	if (decimal_places == 0) {
		if (value < std::numeric_limits<int32_t>::min() || value > std::numeric_limits<int32_t>::max() || std::trunc(value) != value)
			return {};
		result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), static_cast<int32_t>(value));
	}
	else {
		result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value == 0.0 ? 0.0 : value,
							   std::chars_format::fixed, static_cast<int>(decimal_places));
	}
	if (result.ec != std::errc{})
		return {};
	return vl::atow(vl::AString::CopyFrom(buffer.data(), static_cast<vl::vint>(result.ptr - buffer.data())));
}
}

void ConfigureNumericSpinner(generated::NumericSpinner& spinner) {
	auto parse = spinner.GetParseText();
	spinner.SetParseText(decltype(parse){ParseNumericText});
	auto format = spinner.GetFormatValue();
	spinner.SetFormatValue(decltype(format){FormatNumericValue});
}
}
