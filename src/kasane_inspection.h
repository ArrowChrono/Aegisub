#pragma once
#include <cstdint>
#include <optional>
#include <stop_token>
#include <vector>
class AssFile;
namespace agi::vfr {
class Framerate;
}
namespace aegisub::kasane {
struct InspectionQuery {
	int id;
	double x, y; // Normalized position in the uncropped image, top left origin.
	bool mask = false;
	unsigned threshold = 1;
};
enum class InspectionError : uint8_t {
	None,
	Snapshot,
	Mapping,
	Layout,
	Coverage,
	Geometry,
	Render
};
struct Inspection {
	InspectionError error = InspectionError::Render;
	bool single_frame = false;
	uint32_t event = 0, lines = 0;
	double anchor_x = 0, anchor_y = 0;
	struct Box {
		double x, y, width, height;
	};
	std::optional<Box> logical, ink;
	std::optional<int> alpha;
	int x = 0, y = 0, left = 0, top = 0, width = 0, height = 0;
	uint64_t pixels = 0;
	std::vector<uint8_t> mask;
};
Inspection Inspect(AssFile const& file, int filter, agi::vfr::Framerate const *fps, std::vector<char> const& expected,
				   int ms, int width, int height, InspectionQuery const& query, std::stop_token const& stop);
}
