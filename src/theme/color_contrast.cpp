#include "color_contrast.h"
#include <algorithm>
#include <cmath>
namespace aegisub::theme {
Color Composite(Color fg, Color bg) {
	auto channel = [&](int f, int b) { return static_cast<unsigned char>((f * (255 - fg.a) + b * fg.a + 127) / 255); };
	return {channel(fg.r, bg.r), channel(fg.g, bg.g), channel(fg.b, bg.b)};
}
double Luminance(Color c) {
	auto linear = [](double v) {
		v /= 255.;
		return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
	};
	return 0.2126 * linear(c.r) + 0.7152 * linear(c.g) + 0.0722 * linear(c.b);
}
double ContrastRatio(Color fg, Color bg) {
	auto a = Luminance(Composite(fg, bg)), b = Luminance(bg);
	return (std::max(a, b) + 0.05) / (std::min(a, b) + 0.05);
}
Color ReadableText(Color bg) { return Luminance(bg) > std::sqrt(0.0525) - 0.05 ? Color{} : Color{255, 255, 255}; }
Color ShiftLightness(Color surface, unsigned char amount) {
	auto tint = ReadableText(surface);
	tint.a = 255 - amount;
	return Composite(tint, surface);
}
}
