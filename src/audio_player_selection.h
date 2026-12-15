#pragma once
#include "include/aegisub/audio_player.h"
#include "factory_manager.h"
#include <algorithm>
#include <utility>

namespace audio_selection {
inline std::string Migrate(std::string const& name, std::vector<std::string> const& available) {
	auto has = [&](auto const& item) { return std::ranges::find(available, item) != available.end(); };
	if (has(name)) return name;
	if (name == "DirectSound" || name == "DirectSound-old") {
		if (has("XAudio2")) return "XAudio2";
		return has("miniaudio") ? "miniaudio" : name;
	}
	for (auto old : {"ALSA", "PulseAudio", "CoreAudio", "OpenAL", "OSS", "PortAudio"})
		if (name == old && has("miniaudio")) return "miniaudio";
	return name;
}

inline std::string ImportDevice(std::string const& current, std::string const& legacy, std::vector<std::pair<std::string, std::string>> const& outputs) {
	if (!current.empty() || legacy.empty() || legacy == "Default") return current;
	std::string match;
	for (auto const& [name, key] : outputs) {
		if (name != legacy) continue;
		if (!match.empty()) return {};
		match = key;
	}
	return match;
}

template <class Factories, class Create>
auto Open(Factories const& factories, std::string const& preferred, Create create) {
	if (std::empty(factories)) throw AudioPlayerOpenError("No audio players are available.");
	std::string error;
	for (auto const *factory : GetSorted(factories, preferred)) {
		try {
			return create(*factory);
		}
		catch (AudioPlayerOpenError const& err) {
			error += std::string(factory->name) + " factory: " + err.GetMessage() + "\n";
		}
	}
	throw AudioPlayerOpenError(error);
}
}
