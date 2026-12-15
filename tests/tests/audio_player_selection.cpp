#include <main.h>
#include "../../src/audio_player_selection.h"
#include <stdexcept>

namespace {
using namespace audio_selection;
const std::vector<std::string> windows{"XAudio2", "miniaudio"};
TEST(audio_selection, migration_requires_retirement_and_replacement) {
	for (auto name : {"DirectSound", "DirectSound-old"}) {
		EXPECT_EQ("XAudio2", Migrate(name, windows));
		EXPECT_EQ("miniaudio", Migrate(name, {"miniaudio"}));
		EXPECT_EQ(name, Migrate(name, {name, "XAudio2", "miniaudio"}));
	}
	for (auto name : {"ALSA", "PulseAudio", "OSS", "CoreAudio", "OpenAL", "PortAudio"}) {
		EXPECT_EQ("miniaudio", Migrate(name, windows));
		EXPECT_EQ(name, Migrate(name, {"XAudio2"}));
	}
	for (auto name : {"", "other", "XAudio2", "miniaudio"}) EXPECT_EQ(name, Migrate(name, windows));
}
TEST(audio_selection, imports_only_unique_device_names_without_overwriting_a_choice) {
	std::vector<std::pair<std::string, std::string>> outputs{{"USB", "a"}, {"USB", "b"}, {"HDMI", "c"}};
	EXPECT_EQ("c", ImportDevice("", "HDMI", outputs));
	EXPECT_EQ("", ImportDevice("", "USB", outputs));
	EXPECT_EQ("", ImportDevice("", "missing", outputs));
	EXPECT_EQ("default", ImportDevice("default", "HDMI", outputs));
	EXPECT_EQ("unplugged", ImportDevice("unplugged", "HDMI", outputs));
}

TEST(audio_selection, tries_each_once_and_only_recovers_open_errors) {
	struct Factory {
		std::string name;
		bool hidden = false;
	};
	Factory const factories[] = {{.name = "XAudio2"}, {.name = "miniaudio"}};
	for (auto preferred : {"", "unknown", "XAudio2", "miniaudio"}) {
		std::vector<std::string> tried;
		auto selected = Open(factories, preferred, [&](Factory const& player) {
			tried.push_back(player.name);
			if (tried.size() == 1) throw AudioPlayerOpenError("busy");
			return player.name;
		});
		ASSERT_EQ(2u, tried.size());
		EXPECT_EQ(std::string(preferred) == "miniaudio" ? "miniaudio" : "XAudio2", tried.front());
		EXPECT_NE(tried.front(), selected);
	}
	int calls = 0;
	EXPECT_THROW(Open(factories, "", [&](auto const&) -> int {
					 ++calls;
					 throw std::logic_error("bug");
				 }),
				 std::logic_error);
	EXPECT_EQ(1, calls);
	try {
		Open(factories, "", [](Factory const& player) -> int { throw AudioPlayerOpenError(player.name + " failed"); });
		FAIL();
	}
	catch (AudioPlayerOpenError const& e) {
		for (auto const& name : windows) EXPECT_NE(std::string::npos, e.GetMessage().find(name + " failed"));
	}
	EXPECT_THROW(Open(std::vector<Factory>{{.name = "miniaudio"}}, "", [](auto const&) -> int { throw AudioPlayerOpenError("offline"); }), AudioPlayerOpenError);
}
}
