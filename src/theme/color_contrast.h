#pragma once
#include <libaegisub/color.h>
namespace aegisub::theme {
using agi::Color;
Color Composite(Color foreground, Color opaque_background);
double Luminance(Color color);
double ContrastRatio(Color foreground, Color background);
Color ReadableText(Color background);
Color ShiftLightness(Color surface, unsigned char amount);
}
