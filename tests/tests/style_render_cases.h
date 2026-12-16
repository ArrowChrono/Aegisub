#pragma once

#include <initializer_list>
#include <string>

namespace style_render {
// ASS stores primary colors in BGR order. White is reserved for built-in fallback.
enum Color { Red = 0x0000ff,
			 Green = 0x00ff00,
			 Blue = 0xff0000,
			 Yellow = 0x00ffff,
			 White = 0xffffff };

struct Style {
	char const *name;
	Color color;
};

struct Case {
	std::initializer_list<Style> styles;
	char const *event;
	char const *overrides;
	Color libass;
	Color vsfilter = libass;
};

// Independent expected fill colors. Identical copies are visually indistinguishable.
// A failed reset restores the event color, which can differ from script Default.
inline constexpr Style Default{"Default", Blue};
inline constexpr Style Foo{"Foo", Red};
inline constexpr Style Duplicate{"Foo", Green};
inline constexpr Style Lower{"foo", Green};
inline constexpr Style Star{"*Foo", Green};
inline constexpr Style LowerDefault{"default", Red};
inline constexpr Style TestStyle{"Test", Green};
inline constexpr Style Suffix{"Foo2", Yellow};

inline const Case Cases[] = {
	{{Default, Foo, Lower}, "Foo", "", Red},
	{{Default, Foo, Lower}, "foo", "", Green},
	{{Default, Lower, Foo}, "Foo", "", Red},
	{{Default, Lower, Foo}, "foo", "", Green},
	{{Default, Foo, Lower}, "FOO", "", Blue},
	{{Default, Foo, Lower}, "Foo", R"(\rfoo)", Green},
	{{Default, Foo, Lower}, "foo", R"(\rFoo)", Red},
	{{Default, Foo, Lower}, "Foo", R"(\rFOO)", Red},
	{{Default, Foo, Star}, "Foo", "", Green},
	{{Default, Foo, Star}, "*Foo", "", Green},
	{{Default, Foo, Star}, "**Foo", "", Green},
	{{Default, Foo, Star}, "Default", R"(\rFoo)", Green},
	{{Default, Foo, Star}, "Default", R"(\r*Foo)", Blue},
	{{Default, Foo, {"**Foo", Green}}, "Foo", "", Green},
	{{Default, Foo, {"**Foo", Green}}, "Default", R"(\r**Foo)", Blue},
	{{Default, Foo, Star}, "Foo2", "", Blue, Red},
	{{Default, Foo, Star}, "Default", R"(\rFoo2)", Blue, Red},
	{{Default, {"*Title", Red}}, "Title", "", Red},
	{{Default, {"*Title", Red}}, "Default", R"(\rTitle)", Red},
	{{Default, {"*Title", Red}}, "Default", R"(\r*Title)", Blue},
	{{Default, LowerDefault, TestStyle}, "default", "", Blue},
	{{Default, LowerDefault, TestStyle}, "Test", R"(\rdefault)", Red},
	{{Default, LowerDefault, TestStyle}, "Test", R"(\rDefault)", Blue},
	{{Default, LowerDefault, TestStyle}, "Test", R"(\rdefault\r)", Green},
	{{Default, LowerDefault, TestStyle}, "Test", R"(\rdefault\rMissing)", Green},
	{{Default, LowerDefault, TestStyle}, "Test", R"(\rMissing)", Green},
	{{Default, TestStyle}, "Missing", "", Blue},
	{{LowerDefault, TestStyle}, "Default", "", White},
	{{LowerDefault, TestStyle}, "default", "", White},
	{{Default, {"", Red}, TestStyle}, "Default", "", Red},
	{{Default, {"", Red}, TestStyle}, "", "", Red},
	{{Default, {"", Red}, TestStyle}, "Test", R"(\rDefault)", Red},
	{{Default, {"***", Red}, TestStyle}, "***", "", Red},
	{{Default, {"***", Red}, TestStyle}, "Test", R"(\r***)", Green},

	// Changing only the second body introduces an alias in xy-VSFilter.
	{{Default, Foo, Foo}, "Foo", "", Red},
	{{Default, Foo, Foo}, "Foo2", "", Blue},
	{{Default, Foo, Foo}, "Default", R"(\rFoo2)", Blue},
	{{Default, Foo, Duplicate}, "Foo", "", Green},
	{{Default, Foo, Duplicate}, "Default", R"(\rFoo)", Green},
	{{Default, Foo, Duplicate}, "Foo2", "", Blue, Red},
	{{Default, Foo, Duplicate}, "Default", R"(\rFoo2)", Blue, Red},
	{{Default, Suffix, Foo, Duplicate}, "Foo2", "", Yellow},
	{{Default, Suffix, Foo, Duplicate}, "Foo3", "", Blue, Red},
	{{Default, Suffix, Foo, Duplicate}, "Default", R"(\rFoo3)", Blue, Red},
	{{Default, Foo, Duplicate, Suffix}, "Foo2", "", Yellow},
	{{Default, Foo, Duplicate, Suffix}, "Foo3", "", Blue, Red},
	{{Default, Foo, Duplicate, Suffix}, "Default", R"(\rFoo3)", Blue, Red},
	{{Default, Foo, Duplicate, {"Foo", Yellow}}, "Foo", "", Yellow},
	{{Default, Foo, Duplicate, {"Foo", Yellow}}, "Foo2", "", Blue, Red},
	{{Default, Foo, Duplicate, {"Foo", Yellow}}, "Foo3", "", Blue, Green},
	{{Default, Foo, Duplicate, {"Foo", Yellow}}, "Default", R"(\rFoo3)", Blue, Green},
	{{Default, {"Foo9", Red}, {"Foo9", Green}}, "Foo10", "", Blue, Red},
	{{Default, {"Foo9", Red}, {"Foo9", Green}}, "Default", R"(\rFoo10)", Blue, Red},
};

inline std::string Script(Case const& sample) {
	std::string script = "[Script Info]\nScriptType: v4.00+\nPlayResX: 640\nPlayResY: 360\n"
						 "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, "
						 "OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, "
						 "Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n";
	for (auto const& style : sample.styles) {
		script += std::string("Style: ") + style.name + ",Arial,40," + std::to_string(style.color) + ",0,0,0,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1\n";
	}
	script += "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
			  "Dialogue: 0,0:00:00.00,0:00:10.00,";
	script += sample.event;
	script += ",,0,0,0,,{";
	script += sample.overrides;
	return script + R"(\an7\pos(280,140)\bord0\shad0\p1}m 0 0 l 80 0 80 80 0 80)" + "\n";
}
} // namespace style_render
