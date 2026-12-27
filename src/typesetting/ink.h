#pragma once
#include <memory>
#include <optional>
#include <string>
#include <vector>
class TransientFontSet;
class AssStyle;
namespace aegisub::ink {
struct Canvas {
	int width = 0, height = 0;
	bool operator==(Canvas const&) const = default;
};
struct Image {
	int x, y, width, height, type;
	unsigned color;
	std::vector<unsigned char> pixels;
};
class Renderer {
	struct State;
	std::unique_ptr<State> state;

	public:
	Renderer(Canvas storage, Canvas output, std::shared_ptr<TransientFontSet const> const& fonts);
	~Renderer();
	std::vector<Image> Render(std::string script);
};
struct Environment {
	Canvas play, layout, storage, output;
	std::shared_ptr<TransientFontSet const> fonts;
};
struct InkMetrics {
	// Tight A8 >= 32 bounds in output pixels. Area sums all character
	// coverage inside those bounds in equivalent fully opaque pixels.
	int width, height;
	double area, density;
	std::vector<unsigned char> coverage;
	int left = 0, top = 0;
};
enum class Axis : unsigned char { Height,
								  Width };
struct Fit {
	double size, reference, current, height;
	bool accepted;
};
class Meter {
	struct State;
	std::unique_ptr<State> state;

	public:
	explicit Meter(Environment env);
	~Meter();
	// Throws invalid_argument if catalog coverage requires substitution or is ambiguous.
	void VerifyFont(AssStyle const& style, std::string const& text) const;
	Fit Solve(AssStyle const& reference, AssStyle const& target, std::string const& from, std::string const& to,
			  double ratio, Axis axis = Axis::Height);
	int Observe(AssStyle const& style, std::string const& text);
	// An empty or clipped probe has no usable span. Font and sample errors still throw.
	std::optional<int> TryMedianInk(AssStyle const& style, std::string const& text, Axis axis);
	int MedianInk(AssStyle const& style, std::string const& text, Axis axis);
	// Require a verified single face. Density includes internal whitespace.
	InkMetrics MeasureInk(AssStyle const& style, std::string const& text);
};
}
