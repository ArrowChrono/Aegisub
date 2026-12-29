#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stop_token>
#include <string_view>
#include <functional>
#include <optional>
#include <string>
#include <vector>

class AssFile;
class AssStyle;
class TransientFontSet;
namespace agi::vfr {
class Framerate;
}
namespace aegisub::measure {
enum class BackdropKind : uint8_t { None, Rectangle, Glyphs };
struct Options {
	bool external_fonts = false;
	bool isolated = false, output = false, play_canvas = false;
	bool logical = false, ink = false, coverage = true, runs = false;
	int output_width = 0, output_height = 0, storage_width = 0, storage_height = 0;
	int play_width = 0, play_height = 0, layout_width = 0, layout_height = 0;
	BackdropKind backdrop = BackdropKind::None;
	double padding = 0; // Output pixels before coordinate conversion.
};
struct Status {
	const char *state = "render_failed", *reason = "render_failed";
};
struct Rectangle {
	double left, top, right, bottom;
};
struct Bound {
	Status status;
	std::optional<Rectangle> rect;
};
struct LineBounds {
	Bound logical, ink;
};
struct SourceSpan {
	std::size_t start, length;
	bool escape, line_break, trimmed;
	bool operator==(SourceSpan const&) const = default;
};
struct LayoutMetrics {
	// Pre-transform distances in the requested coordinates. Baseline is absolute Y.
	double advance, ascent, descent, baseline;
};
struct LayoutNode {
	std::vector<SourceSpan> source_spans;
	Bound logical, ink;
	std::optional<LayoutMetrics> metrics;
};
struct LayoutRun {
	unsigned line_index; // One-based within this event, independent of paint order.
	char const *content, *mapping;
	LayoutNode node;
	std::string text;
	bool font_valid = false;
};
struct Layout {
	Status status;
	std::vector<LayoutNode> lines;
	std::vector<LayoutRun> runs;
};
struct Backdrop {
	Status status;
	std::string path; // Absolute ASS drawing at scale 1.
};
struct Sample {
	int index, video_ms;
	int event_id = -1;
	Status status;
	Bound logical, ink, coverage;
	std::optional<unsigned> lines;
	std::vector<LineBounds> line_bounds;
	std::optional<Layout> layout;
	std::optional<Backdrop> backdrop;
};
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

enum class Backend : uint8_t {
	Libass,
	Kasane
};
struct Capabilities {
	Backend backend;
	int version = 0;
	bool layout = false, mapping = false, source_spans = false, coverage = false, glyphs = false;
};
struct Canvas {
	int width = 0, height = 0;
	bool operator==(Canvas const&) const = default;
};
struct Environment {
	Canvas play, layout, storage, output;
	std::shared_ptr<TransientFontSet const> fonts;
	Backend backend = Backend::Libass;
	bool external_fonts = false;
	bool operator==(Environment const&) const = default;
};
struct InkMetrics {
	// Tight A8 >= 32 bounds in output pixels. Area sums all character
	// coverage inside those bounds in equivalent fully opaque pixels.
	int width, height;
	double area, density;
	std::vector<unsigned char> coverage;
	int left = 0, top = 0;
};

class ProbeRenderer;
// One serial task or fitting session. No state is shared with playback.
class AssMeasurementService {
	Backend backend;
	std::unique_ptr<ProbeRenderer> renderer;

	public:
	explicit AssMeasurementService(Backend selected);
	~AssMeasurementService();
	static Capabilities Describe(Backend backend);
	static uint64_t FontGeneration();
	static bool HasExternalFonts(AssFile const& file);
	// Returns the resolved dimensions. Input indices are IDs in the supplied snapshot.
	Options MeasureBatch(AssFile const& file, Options options, std::vector<Sample>& samples, std::function<void()> const& check_cancel) const;
	static Inspection Inspect(AssFile const& file, int filter, agi::vfr::Framerate const *fps, std::vector<char> const& expected,
							  int ms, int width, int height, InspectionQuery const& query, std::stop_token const& stop);
	std::vector<Layout> MeasureLines(std::string_view script, Canvas play, int ms, size_t count);
	// Empty ink has zero dimensions. Negative dimensions indicate clipped ink.
	InkMetrics MeasureGlyphs(Environment const& env, AssStyle style, std::string const& text, bool mask);
};
}
