#pragma once
#include "geometry/drawing_ops.h"
#include <libaegisub/cajun/elements.h>
#include <memory>
#include <optional>
namespace aegisub::drawing {
enum class Handle : uint8_t { Corner,
							  Smooth,
							  Symmetric };
struct Layer {
	PathData path;
	std::vector<Handle> handles;
	std::optional<Shape> shape;
	std::vector<Layer> children;
	std::vector<Operation> operations;
	explicit Layer(PathData path);
	void MoveHandle(size_t node, bool incoming, Point target, bool release);
	[[nodiscard]] PathData Evaluate() const;
	static Layer Group(PathData const& contours, Operation operation);
	static Layer Group(PathData const& contours, std::vector<Operation> operations);
};
struct Preset {
	PathData path;
	std::optional<Shape> shape;
};
json::Object SavePreset(PathData const& path, std::optional<Shape> const& shape);
Preset ReadPreset(json::Object const& entry);
using LayersList = std::vector<Layer>;
class DrawingDocument {
	std::vector<std::shared_ptr<LayersList const>> history{std::make_shared<LayersList const>()};
	size_t cursor = 0;

	public:
	[[nodiscard]] LayersList const& Layers() const { return *history[cursor]; }
	void Apply(LayersList layers);
	bool Undo();
	bool Redo();
};
}
