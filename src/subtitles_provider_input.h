#pragma once
#include <cstddef>
#include <vector>
class AssFile;
namespace agi::vfr {
class Framerate;
}

struct SerializedDialogue {
	int id, layer, start, end;
	size_t begin, length;
};

// Returns the byte offset immediately after the Events header.
size_t SerializeSubtitleInput(AssFile const& file, int time, agi::vfr::Framerate const *fps,
							  std::vector<char>& buffer, std::vector<SerializedDialogue> *emitted = nullptr);
