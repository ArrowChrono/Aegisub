#pragma once
#include "ass_language_cases.h"
#include <gtest/gtest.h>

namespace ass_cases {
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
