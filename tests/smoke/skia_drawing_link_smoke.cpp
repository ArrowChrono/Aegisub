#include "drawing/document.h"
#include <include/core/SkPath.h>
#include <algorithm>

int main() {
	auto oval = SkPath::Oval(SkRect::MakeWH(100, 100));
	if (!oval.contains(50, 50) || oval.contains(0, 0)) {
		return 1;
	}

	// Go through the static core. Calling the DLL directly can hide duplicate
	// PathOps objects pulled in by references within the core archive.
	using namespace aegisub::drawing;
	Layer rectangle(PathData{});
	Layer ellipse(PathData{});
	Layer group(PathData{});
	rectangle.shape = Shape{};
	ellipse.shape = Shape{.kind = ShapeKind::Ellipse, .width = 50, .height = 50};
	// Keep a gap between the contours. Tangent corners can be joined by PathOps.
	group.children = {rectangle, Layer(TransformPath(ellipse.Evaluate(), {.dx = 25, .dy = 25}))};
	group.operations = {Operation::Difference};
	auto ring = group.Evaluate();
	using namespace agi::ass::drawing;
	if (std::ranges::count(ring.commands, PathVerb::MoveTo, &PathCommand::verb) != 2) {
		return 2;
	}
	Layer probe(PathData{});
	probe.shape = Shape{.width = 1, .height = 1};
	group.operations = {Operation::Intersection};
	group.children = {Layer(ring), Layer(TransformPath(probe.Evaluate(), {.dx = 50, .dy = 50}))};
	if (!group.Evaluate().empty()) {
		return 3;
	}
	group.children.back() = probe;
	return group.Evaluate().empty() ? 4 : 0;
}
