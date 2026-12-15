#pragma once
#include "include/aegisub/audio_player.h"
#include <utility>

std::unique_ptr<AudioPlayer> CreateMiniaudioPlayer(agi::AudioProvider *, AudioPlayerHost const&);
std::vector<std::pair<std::string, std::string>> MiniaudioDevices();
void ImportMiniaudioDevice();
bool IsMiniaudioPlayer(AudioPlayer const *player);
