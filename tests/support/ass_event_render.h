#pragma once
#include "ass_language_cases.h"
#include "../../src/ass/path_layout.h"
#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include <libaegisub/color.h>
#include <gtest/gtest.h>

namespace ass_cases {
template <class Render>
void CheckDrawingEdits(Render frame) {
	using namespace aegisub::path_layout;
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	row.End = 2000;
	row.Text = R"({\an7\pos(80,90)}L{\p2}m 0 0 l 20 0 20 60 0 60{\p0}R)";
	auto caret = row.Text.get().find("m 0");
	auto edited = LocalDrawing(file, row, caret);
	edited.commands.at(1).p1.x = 45;
	auto mixed = frame(Script(ReplaceLocalDrawing(file, row, caret, edited)));
	EXPECT_TRUE(mixed == frame(Script(R"({\an7\pos(80,90)}L{\p2}m 0 0 l 90 0 20 60 0 60{\p0}R)")));
	EXPECT_TRUE(mixed != frame(Script(row.Text.get())));

	auto layers = [](std::string const& back, std::string const& front) {
		return Script(back) + "Dialogue: 1,0:00:00.00,0:00:02.00,Default,,0,0,0,," + front + "\n";
	};
	agi::ass::drawing::Point anchor{.x = 50, .y = 60};
	agi::Color red(255, 0, 0), blue(0, 0, 255);
	auto back = NewDrawing(file, row, Import("m 50 60 l 150 60 150 120 50 120", 1, true).data, anchor, &red);
	auto front = NewDrawing(file, row, Import("m 90 80 l 180 80 180 140 90 140", 1, true).data, anchor, &blue);
	auto result = frame(layers(back, front));
	EXPECT_TRUE(result == frame(layers(R"({\an7\pos(50,60)\1c&H0000FF&\p1}m 0 0 l 100 0 100 60 0 60{\p0})",
									   R"({\an7\pos(90,80)\1c&HFF0000&\p1}m 0 0 l 90 0 90 60 0 60{\p0})")));
	EXPECT_TRUE(result != frame(layers(front, back)));
}

inline std::string FadeScript(std::string const& text, bool clipped) {
	auto data = Script(text);
	data.insert(data.find("WrapStyle"), "LayoutResX: 640\nLayoutResY: 360\n");
	if (clipped) {
		data.replace(data.find("0:00:00.00"), 10, "0:00:00.20");
		data.replace(data.find("0:00:02.00"), 10, "0:00:01.80");
	}
	return data;
}

inline constexpr char FadeText[] = R"({\pos(200,100)\bord0\shad4}Test)";
inline constexpr char Fitted[] = R"({\fade(128,0,128,0,200,1400,1600)\pos(200,100)\bord0\shad4}Test)";

template <class Render, class Export>
void CheckFade(Render frame, Export write, std::string const& fitted) {
	auto original = FadeScript(R"({\fad(400,400)})" + std::string(FadeText), false);
	auto full = FadeScript(R"({\fade(255,0,255,0,400,1600,2000)})" + std::string(FadeText), false);
	auto shifted = FadeScript(R"({\fade(255,0,255,-200,200,1400,1800)})" + std::string(FadeText), true);
	auto fit = FadeScript(fitted, true);
	write("fad", original);
	write("fade", full);
	write("shifted", shifted);
	write("fitted", fit);
	struct Control {
		int ms, alpha, fit_alpha;
	};
	for (auto [ms, alpha, fit_alpha] : {Control{0, 255, -1}, {199, 128, -1}, {200, 127, 128}, {201, 126, 127}, {300, 63, 64}, {400, 0, 0}, {1000, 0, 0}, {1600, 0, 0}, {1700, 63, 64}, {1799, 126, 127}, {1800, 127, -1}, {1999, 254, -1}}) {
		SCOPED_TRACE(ms);
		auto still = [&](int value) {
			auto a = std::to_string(value);
			return frame(FadeScript("{\\fade(" + a + "," + a + "," + a + ",0,0,0,0)}" + FadeText, false), ms);
		};
		auto reference = still(alpha);
		EXPECT_TRUE(frame(original, ms) == reference);
		EXPECT_TRUE(frame(full, ms) == reference);
		if (fit_alpha >= 0) {
			EXPECT_TRUE(frame(shifted, ms) == reference);
			EXPECT_TRUE(frame(fit, ms) == still(fit_alpha));
		}
		if (ms == 200) EXPECT_TRUE(reference != still(128));
	}
}

template <class Render>
void CheckEventBoundaries(Render mask) {
	auto split = [](std::string const& first, std::string const& second) {
		auto script = ass_cases::Script(first);
		script.replace(script.find("0:00:02.00"), 10, "0:00:01.00");
		return script + "Dialogue: 0,0:00:01.00,0:00:02.00,Default,,0,0,0,," + second + "\n";
	};
	// Replacing a transform with its endpoint loses its earlier state.
	auto animation = ass_cases::Script(R"({\bord2\t(0,1000,\bord8)}ABC)");
	auto final = ass_cases::Script(R"({\bord8}ABC)");
	EXPECT_TRUE(mask(animation, 1500) == mask(final, 1500));
	EXPECT_TRUE(mask(animation, 500) != mask(final, 500));
	// Adjacent equal text restarts a fade at the second event boundary.
	std::string fade = R"({\fad(300,0)}ABC)";
	auto separate = split(fade, fade);
	auto merged = ass_cases::Script(fade);
	EXPECT_TRUE(mask(separate, 500) == mask(merged, 500));
	EXPECT_TRUE(mask(separate, 1000) != mask(merged, 1000));
	// A linear fit through the two anchors misses the held first position.
	auto held = split(R"({\pos(80,80)}ABC)", R"({\pos(400,80)}ABC)");
	auto fitted = ass_cases::Script(R"({\move(80,80,400,80,0,1000)}ABC)");
	for (int time : {0, 1000}) EXPECT_TRUE(mask(held, time) == mask(fitted, time));
	EXPECT_TRUE(mask(held, 500) != mask(fitted, 500));
	auto repeated = split("ABC", "ABC");
	auto single = ass_cases::Script("ABC");
	for (int time : {0, 999, 1000, 1001, 1999}) {
		EXPECT_TRUE(mask(repeated, time) == mask(single, time));
		EXPECT_TRUE(mask(repeated, time) != mask(ass_cases::Script("ABD"), time));
	}
}
}
