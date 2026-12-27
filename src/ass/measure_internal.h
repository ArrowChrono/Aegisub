#pragma once
#include "measure.h"
#include "../subtitles_provider_input.h"
#include <map>
namespace aegisub::measure {
inline constexpr Status ok{.state = "ok", .reason = "ok"}, empty{.state = "empty", .reason = "no_pixels"};
using Groups = std::map<std::pair<int, int>, std::vector<Sample *>>;
struct SceneInput {
	std::vector<char> bytes;
	size_t header = 0;
	std::vector<SerializedDialogue> rows;
	std::map<int, std::string_view> originals;
	std::vector<char> Isolate(SerializedDialogue const& row) const;
};
using CancelCheck = std::function<void()>;
void Fail(Sample& s, Status status);
void FailGroups(Groups const& groups, Status status);
Bound Box(Options const& o, bool logical, double x, double y, double w, double h);
void Libass(Options const&, Groups const&, SceneInput const&, CancelCheck const&);
struct InspectionRequest {
	InspectionQuery const& query;
	Inspection& result;
	std::stop_token stop;
};
void Kasane(Options const&, Groups const&, SceneInput const&, CancelCheck const&, InspectionRequest const * = nullptr);
Capabilities DescribeLibass();
Capabilities DescribeKasane();
// Borrowed only during the frame callback. Threshold fragments before compositing.
struct Plane {
	int x, y, width, height, pitch;
	unsigned char const *data;
};
InkMetrics Crop(std::span<const Plane> images, Canvas output, bool mask);
class ProbeRenderer {
	public:
	virtual ~ProbeRenderer() = default;
	virtual InkMetrics Glyph(std::string& script, Environment const& env, bool mask) = 0;
	virtual std::vector<Layout> Lines(std::string_view, Canvas, int, size_t) { return {}; }
};
std::unique_ptr<ProbeRenderer> LibassProbe();
std::unique_ptr<ProbeRenderer> KasaneProbe();
}
