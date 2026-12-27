#pragma once

#include "spline.h"
#include "drawing/document.h"
#include "geometry/layout_path.h"

#include <libaegisub/color.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <set>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

class VideoOverlayDrawContext;

namespace aegisub::visual_vector_clip {

enum class Mode : std::uint8_t {
	Drag,
	Line,
	Bicubic,
	Convert,
	Insert,
	Remove,
	Freehand,
	FreehandSmooth,
	Move
};

constexpr int kModeCount = 9;

struct Feature {
	std::size_t curve_index = 0;
	int point = 0;
	Vector2D position;
	bool square = false;
	bool selected = false;
	bool active = false;
};

using Node = std::pair<std::size_t, int>;
using NodeSelection = std::set<Node>;
bool CycleConstraint(agi::ass::drawing::PathData const& path, std::vector<drawing::Handle>& handles, Node key);
// Returns true when the paired control also needs to be refreshed.
bool MoveNode(agi::ass::drawing::PathData& path, std::vector<drawing::Handle>& handles, Node key, agi::ass::drawing::Point target, bool release);
[[nodiscard]] NodeSelection BoxSelection(std::span<Feature const> features, Vector2D first, Vector2D second, NodeSelection initial);
[[nodiscard]] NodeSelection ClickSelection(NodeSelection selected, Node key, bool additive, bool moved);
[[nodiscard]] std::vector<Feature> MakeFeatures(agi::ass::drawing::PathData const& path);
agi::ass::drawing::Point& Control(agi::ass::drawing::PathCommand& command, int point);
bool EditSegment(agi::ass::drawing::PathData& path, std::size_t index, double parameter, Mode mode);
bool RemovePoint(agi::ass::drawing::PathData& path, std::size_t index, int point, bool refit = true);

struct SnapSettings {
	bool nodes = true, canvas = true, grid = true;
	drawing::SnapOptions geometry;
};
[[nodiscard]] NodeSelection PendingAppendNodes(agi::ass::drawing::PathData const& path);
struct SnapGuide {
	Vector2D position;
	drawing::SnapKind kind;
	bool vertical = false, horizontal = false;
};
std::optional<SnapGuide> SnapTarget(agi::ass::drawing::PathData const& path, Vector2D pointer, Vector2D scale, Vector2D size, SnapSettings settings, NodeSelection const& selected, std::optional<agi::ass::drawing::Point> anchor = {});
// Query lazily so a constrained drag never builds exclusions or evaluates geometry.
// Keep the original point precision on a miss, even when the guide uses display floats.
template<class Query>
std::optional<Vector2D> UpdateSnap(std::optional<SnapGuide>& guide, bool enabled, Query query) {
	guide.reset();
	if (enabled) guide = query();
	if (guide) return guide->position;
	return {};
}
void DrawSnap(VideoOverlayDrawContext& context, SnapGuide guide, Vector2D size, agi::Color colour, Vector2D origin = {0, 0});

struct ClosestPoint {
	std::size_t curve_index = 0;
	float parameter = 0;
	Vector2D position;
	std::optional<spline_detail::ClosingSegment> closing;
};

struct OverlayState {
	agi::ass::drawing::PathData const& path;
	std::span<Feature const> features;
	Mode mode = Mode::Drag;
	bool inverse = false;
	Vector2D video_position;
	Vector2D video_size;
	Vector2D pointer;
	bool pointer_valid = false;
	bool holding = false;
	Vector2D drag_start;
	agi::Color line_colour;
	agi::Color highlight_primary;
	agi::Color highlight_secondary;
	float shaded_alpha = 0.5F;
};

[[nodiscard]] std::optional<path_layout::Hit> HitSegment(agi::ass::drawing::PathData const& screen, Vector2D pointer, double radius);
void AppendFeatures(agi::ass::drawing::PathData const& path, std::size_t curve_index, std::vector<Feature>& features);
bool SamePath(agi::ass::drawing::PathData const& left, agi::ass::drawing::PathData const& right);
[[nodiscard]] std::optional<std::size_t> HitTest(std::span<Feature const> features, Vector2D pointer, float radius = 0);
[[nodiscard]] bool InBox(Vector2D first, Vector2D second, Vector2D point);
[[nodiscard]] std::optional<ClosestPoint> FindClosest(agi::ass::drawing::PathData const& path, Vector2D pointer);
[[nodiscard]] std::string BuildClipValue(std::string_view drawing, int scale);
[[nodiscard]] bool IsIntegerEncodable(float coordinate);
[[nodiscard]] bool IsEditableDrawing(std::string_view drawing, int scale, ClipDecoder *active = nullptr);
[[nodiscard]] bool IsEncodable(agi::ass::drawing::PathData const& path, ClipCoordinates coordinates, int scale);
bool Convert(agi::ass::drawing::PathData& path, ClosestPoint const& closest);
bool Insert(agi::ass::drawing::PathData& path, ClosestPoint const& closest);
void AppendAt(agi::ass::drawing::PathData& path, size_t at, Mode mode, agi::ass::drawing::Point point);
enum class FreehandSampling : uint8_t { Workbench,
										Clip,
										SmoothClip };
bool SampleFreehand(agi::ass::drawing::PathData& path, agi::ass::drawing::Point point, float distance_squared, FreehandSampling sampling, bool final);
void Append(agi::ass::drawing::PathData& path, Mode mode, Vector2D pointer);
void UpdateAppend(agi::ass::drawing::PathData& path, Mode mode, Vector2D pointer);
void BeginFreehand(agi::ass::drawing::PathData& path, Vector2D pointer);
bool UpdateFreehand(agi::ass::drawing::PathData& path, Mode mode, Vector2D pointer, bool final);
void DrawSelectionBox(VideoOverlayDrawContext& context, Vector2D start, Vector2D end);
void DrawInsertMarker(VideoOverlayDrawContext& context, Vector2D position, agi::Color colour);
void DrawHandles(VideoOverlayDrawContext& context, std::span<Feature const> features, agi::Color line_colour,
                 agi::Color highlight_primary, agi::Color highlight_secondary);
void DrawOverlay(VideoOverlayDrawContext& context, OverlayState const& state);

}
