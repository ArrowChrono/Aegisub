#pragma once

#include "visual_edit_controller.h"

class AssDialogue;
class AssFile;
class AssStyle;
namespace agi::vfr {
class Framerate;
}

namespace aegisub::ass {
struct GeometrySource;
}

namespace aegisub::visual_edit {

[[nodiscard]] bool CanEditClip(std::string const& source, bool vector);
[[nodiscard]] RectClip ReadRectClip(std::string const& source, Vector2D script_size);
// A preview can recover partial paths. Only editable authorizes a write.
[[nodiscard]] VectorClip ReadVectorClip(std::string const& source, visual_vector_clip::ClipDecoder *active = nullptr);

struct Placement {
	Vector2D position;
	std::optional<Move> move;
	std::optional<Vector2D> origin;
};
struct Transform {
	Placement placement;
	Vector2D scale;
	float rotation_x, rotation_y, rotation_z, fax, fay;
};

[[nodiscard]] Placement ReadPlacement(AssDialogue const& dialogue, AssStyle const *style, Vector2D script_size);
[[nodiscard]] Transform ReadTransform(AssDialogue const& dialogue, AssStyle const *style, Vector2D script_size,
									  ass::GeometrySource *source = nullptr);
Line ReadLine(AssDialogue const& dialogue, AssStyle const *style, Vector2D script_size);
Line ReadLine(AssDialogue const& dialogue, AssStyle const *style, Vector2D script_size, agi::vfr::Framerate const& timecodes);
void RefreshGeometryFromText(Line& line, Vector2D script_size);
std::vector<Line> BuildLines(AssFile const& file, agi::vfr::Framerate const& timecodes, Vector2D script_size);
enum class ClipDirection : std::uint8_t { Explicit, Preserve };
void SetOverride(AssDialogue& line, std::string tag, std::string const& value, ClipDirection direction = ClipDirection::Explicit);
std::string SetOverride(std::string const& text, std::string const& tag, std::string const& value);

}
