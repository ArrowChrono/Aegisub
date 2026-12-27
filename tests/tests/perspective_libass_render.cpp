#include "../../src/ass/path_layout.h"
#include "../../src/ass_dialogue.h"
#include "../../src/align_video/apply.h"
#include "../../src/ass_file.h"
#include "../../src/ass_info.h"
#include "../../src/ass_io_core.h"
#include "../../src/ass_style.h"
#include "../../src/font_face_selection.h"
#include "../../src/libass_runtime.h"
#include "../../src/motion_track/apply_source.h"
#include "../../src/motion_track/geometry_tags.h"
#include "../../src/perspective_apply_plan.h"
#include "../../src/perspective_ass_state.h"
#include "../../src/geometry/perspective_quad_edit_state.h"
#include "../../src/perspective_tag_solver.h"

#include "../../src/ass/output_optimization.h"
#include "../../src/ass/semantics.h"
#include "../../src/ass/structured_edit.h"
#include "ass_event_render.h"
#include "style_render_cases.h"

#include <gtest/gtest.h>

#include <ass/ass.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <tuple>
#include <cstddef>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

using perspective::BoundsKind;
using perspective::ForwardInput;
using perspective::MakeHomography;
using perspective::Quad;
using perspective::Rect;
using perspective::Resolution;
using perspective::SolvePerspectiveTags;
using perspective::Vec2;

constexpr int RenderWidth = 640;
constexpr int RenderHeight = 360;

struct RenderedMask {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> alpha;
    std::vector<unsigned char> composite;
    unsigned center_bgr = 0;
    std::vector<unsigned> colors;

    unsigned char At(int x, int y) const {
        if (x < 0 || y < 0 || x >= width || y >= height)
            return 0;
        return alpha[static_cast<std::size_t>(y) * width + x];
    }
};

std::string StyleLine(int scale_x = 100, int scale_y = 100) {
    return
        "Style: Default,Arial,40,&H00FFFFFF,&H00FFFFFF,&H00000000,&H00000000,"
        "0,0,0,0," + std::to_string(scale_x) + "," + std::to_string(scale_y)
        + ",0,0,1,0,0,7,0,0,0,1";
}

std::string AssHeader(int scale_x = 100, int scale_y = 100) {
    return std::string(
        "[Script Info]\n"
        "ScriptType: v4.00+\n"
        "PlayResX: 640\n"
        "PlayResY: 360\n"
        "WrapStyle: 2\n"
        "ScaledBorderAndShadow: yes\n"
        "\n"
        "[V4+ Styles]\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, "
            "OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, "
            "ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, "
            "Alignment, MarginL, MarginR, MarginV, Encoding\n")
        + StyleLine(scale_x, scale_y) + "\n"
        "\n"
        "[Events]\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, "
            "Effect, Text\n";
}

std::string MakeScript(
    std::string const& event_text,
    int scale_x = 100,
    int scale_y = 100) {
    return AssHeader(scale_x, scale_y)
        + "Dialogue: 0,0:00:00.00,0:00:10.00,Default,,0,0,0,,"
        + event_text + "\n";
}

std::string MakeTransformTags(
    perspective::SerializedTransformState const& serialized,
    std::string_view geometry_mode) {
    std::string result = "{\\an7\\pos" + serialized.position;
    if (serialized.origin)
        result += "\\org" + *serialized.origin;
    result += "\\fscx" + serialized.scale_x;
    result += "\\fscy" + serialized.scale_y;
    result += "\\fax" + serialized.shear_x;
    result += "\\fay" + serialized.shear_y;
    result += "\\frx" + serialized.rotation_x;
    result += "\\fry" + serialized.rotation_y;
    result += "\\frz" + serialized.rotation_z;
    result += geometry_mode;
    result += "}";
    return result;
}

using FrameTimes = std::array<long long, 3>;
RenderedMask Render(
    ASS_Library* library, ASS_Renderer* renderer, std::string script,
    long long now_ms = 0, FrameTimes *times = nullptr, bool composite = false) {
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    auto const& api = libass::runtime::GetApi();
    auto *mutable_data = script.data();
    auto *track = api.ass_read_memory(
        library, mutable_data, script.size(), nullptr);
    EXPECT_NE(nullptr, track);
    if (!track)
        return {};

    api.ass_set_frame_size(renderer, RenderWidth, RenderHeight);
    api.ass_set_storage_size(renderer, RenderWidth, RenderHeight);
    auto loaded = Clock::now();
    auto *images = api.ass_render_frame(renderer, track, now_ms, nullptr);
    auto rendered = Clock::now();

    RenderedMask result;
    result.width = RenderWidth;
    result.height = RenderHeight;
    result.alpha.assign(static_cast<std::size_t>(RenderWidth) * RenderHeight, 0);
    if (composite) result.composite.resize(result.alpha.size() * 4);
    for (auto *image = images; image; image = image->next) {
        if (image->w && image->h) result.colors.push_back(image->color);
        for (int y = 0; y < image->h; ++y) {
            for (int x = 0; x < image->w; ++x) {
                int const dst_x = image->dst_x + x;
                int const dst_y = image->dst_y + y;
                if (dst_x < 0 || dst_y < 0
                    || dst_x >= RenderWidth || dst_y >= RenderHeight)
                    continue;
                auto const source_alpha = image->bitmap[
                    static_cast<std::ptrdiff_t>(y) * image->stride + x];
                if (dst_x == RenderWidth / 2 && dst_y == RenderHeight / 2
                    && source_alpha == 255 && (image->color & 0xff) == 0) {
                    auto const rgba = image->color;
                    result.center_bgr = (rgba >> 24) | ((rgba >> 8) & 0xff00) | ((rgba << 8) & 0xff0000);
                }
                auto& destination = result.alpha[
                    static_cast<std::size_t>(dst_y) * RenderWidth + dst_x];
                destination = std::max(destination, source_alpha);
                if (composite) {
                    auto pixel = &result.composite[(dst_y * RenderWidth + dst_x) * 4];
                    unsigned opacity = source_alpha * (255 - (image->color & 255)) / 255;
                    for (unsigned k = 0; k < 4; ++k) {
                        unsigned color = k == 3 ? 255 : (image->color >> (8 * (k + 1))) & 255;
                        pixel[k] = static_cast<unsigned char>((color * opacity + pixel[k] * (255 - opacity) + 127) / 255);
                    }
                }
            }
        }
    }
    if (times) {
        auto ns = [](auto delta) { return std::chrono::duration_cast<std::chrono::nanoseconds>(delta).count(); };
        *times = {ns(loaded - start), ns(rendered - loaded), ns(Clock::now() - rendered)};
    }
    api.ass_free_track(track);
    return result;
}

struct MaskStats {
    std::size_t opaque_pixels = 0;
    double alpha_area = 0.0;
    Vec2 centroid;
};

struct MaskBounds {
    int left = RenderWidth;
    int top = RenderHeight;
    int right = 0;
    int bottom = 0;

    int Width() const { return right - left; }
    int Height() const { return bottom - top; }
    bool Empty() const { return left >= right || top >= bottom; }
};

MaskBounds GetMaskBounds(RenderedMask const& mask, unsigned char threshold = 16) {
    MaskBounds result;
    for (int y = 0; y < mask.height; ++y) {
        for (int x = 0; x < mask.width; ++x) {
            if (mask.At(x, y) < threshold)
                continue;
            result.left = std::min(result.left, x);
            result.top = std::min(result.top, y);
            result.right = std::max(result.right, x + 1);
            result.bottom = std::max(result.bottom, y + 1);
        }
    }
    return result;
}

#ifdef _WIN32
std::pair<double, double> GetGdiExtent(
    std::string_view font, std::wstring_view text = L"\u4e2d") {
    auto *dc = CreateCompatibleDC(nullptr);
    EXPECT_NE(nullptr, dc);
    if (!dc)
        return {};
    LOGFONTW descriptor {};
    descriptor.lfHeight = 40 * 64;
    descriptor.lfWeight = FW_NORMAL;
    descriptor.lfOutPrecision = OUT_TT_PRECIS;
    descriptor.lfQuality = ANTIALIASED_QUALITY;
    auto const wide_font = std::wstring(font.begin(), font.end());
    wcsncpy_s(descriptor.lfFaceName, wide_font.c_str(), 31);
    auto *selected_font = CreateFontIndirectW(&descriptor);
    EXPECT_NE(nullptr, selected_font);
    if (!selected_font) {
        DeleteDC(dc);
        return {};
    }
    auto *old_font = SelectObject(dc, selected_font);
    SIZE size {};
    EXPECT_TRUE(GetTextExtentPoint32W(
        dc, text.data(), static_cast<int>(text.size()), &size));
    SelectObject(dc, old_font);
    DeleteObject(selected_font);
    DeleteDC(dc);
    return {size.cx / 64.0, size.cy / 64.0};
}

bool VerticalCjkTextExtents(
    AssStyle*, std::string const&,
    double& width, double& height,
    double& descent, double& external_leading) {
    auto const extent = GetGdiExtent(
        "@Microsoft YaHei",
        L"\u5929\u5730\u3001\u3002\uff01\uff1f\uff08\uff09\u300c\u300d");
    width = extent.first;
    height = extent.second;
    descent = 0.0;
    external_leading = 0.0;
    return width > 0.0 && height > 0.0;
}

bool ArialTextExtents(
    AssStyle*, std::string const& text,
    double& width, double& height,
    double& descent, double& external_leading) {
    auto const extent = GetGdiExtent(
        "Arial", std::wstring(text.begin(), text.end()));
    width = extent.first;
    height = extent.second;
    descent = 0.0;
    external_leading = 0.0;
    return width > 0.0 && height > 0.0;
}
#endif

MaskStats GetStats(RenderedMask const& mask, unsigned char threshold = 16) {
    MaskStats result;
    double weighted_x = 0.0;
    double weighted_y = 0.0;
    for (int y = 0; y < mask.height; ++y) {
        for (int x = 0; x < mask.width; ++x) {
            auto const alpha = mask.At(x, y);
            if (alpha >= threshold)
                ++result.opaque_pixels;
            double const weight = static_cast<double>(alpha) / 255.0;
            result.alpha_area += weight;
            weighted_x += (x + 0.5) * weight;
            weighted_y += (y + 0.5) * weight;
        }
    }
    if (result.alpha_area > 0.0)
        result.centroid = {
            weighted_x / result.alpha_area,
            weighted_y / result.alpha_area};
    return result;
}

double SignedDistanceOutside(Vec2 point, Quad const& quad) {
    double minimum = std::numeric_limits<double>::infinity();
    for (std::size_t index = 0; index < quad.size(); ++index) {
        auto const start = quad[index];
        auto const end = quad[(index + 1) % quad.size()];
        auto const edge = end - start;
        auto const length = std::hypot(edge.x, edge.y);
        if (length <= 0.0)
            return std::numeric_limits<double>::infinity();
        minimum = std::min(
            minimum,
            edge.Cross(point - start) / length);
    }
    return std::max(0.0, -minimum);
}

double MaxMaskDistanceOutside(RenderedMask const& mask, Quad const& target) {
    double result = 0.0;
    for (int y = 0; y < mask.height; ++y) {
        for (int x = 0; x < mask.width; ++x) {
            if (mask.At(x, y) < 16)
                continue;
            result = std::max(
                result,
                SignedDistanceOutside({x + 0.5, y + 0.5}, target));
        }
    }
    return result;
}

double PolygonArea(Quad const& quad) {
    double area = 0.0;
    for (std::size_t index = 0; index < quad.size(); ++index)
        area += quad[index].Cross(quad[(index + 1) % quad.size()]);
    return std::abs(area) / 2.0;
}

ForwardInput MakeSourceInput() {
    ForwardInput source;
    source.play_resolution = {640.0, 360.0};
    source.bounds = {
        Rect {0.0, 0.0, 400.0, 60.0},
        BoundsKind::Drawing,
        Resolution {400.0, 60.0},
        {0.0, 0.0},
        {}};
    source.state.alignment = 7;
    source.state.position = {80.0, 80.0};
    return source;
}

struct LibassSession {
    ASS_Library* library = nullptr;
    ASS_Renderer* renderer = nullptr;

    ~LibassSession() {
        if (!library && !renderer)
            return;
        auto const& api = libass::runtime::GetApi();
        if (renderer)
            api.ass_renderer_done(renderer);
        if (library)
            api.ass_library_done(library);
    }
};

struct FontEvidence {
    std::array<char, 512> selection{}, provider{};
};

LibassSession StartLibass(FontEvidence *evidence = nullptr) {
    LibassSession result;
    auto const& api = libass::runtime::GetApi();
    result.library = api.ass_library_init();
    if (!result.library)
        return result;
    if (evidence) {
        api.ass_set_message_cb(result.library, [](int, char const *format, va_list args, void *data) {
            auto& log = *static_cast<FontEvidence *>(data);
            std::array<char, 512> message{};
            std::vsnprintf(message.data(), message.size(), format, args);
            std::string_view text(message.data());
            if (text.starts_with("fontselect:")) log.selection = message;
            if (text.starts_with("Using font provider")) log.provider = message;
        }, evidence);
    }
    api.ass_set_extract_fonts(result.library, 0);
    result.renderer = api.ass_renderer_init(result.library);
    if (!result.renderer)
        return result;
    api.ass_set_font_scale(result.renderer, 1.0);
    api.ass_set_fonts(result.renderer, nullptr, "Sans", 1, nullptr, true);
    return result;
}

}

TEST(perspective_libass_render, language_frames_match_static_controls) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP() << libass::runtime::GetLoadError();
	auto const& api = libass::runtime::GetApi();
	RecordProperty("library", libass::runtime::GetLoadedLibrary());
	RecordProperty("version", api.ass_library_version());
	if (api.ass_library_version() != 0x01705000) GTEST_SKIP() << "Requires libass 0.17.5";
	FontEvidence font;
	auto const session = StartLibass(&font);
	ASSERT_NE(nullptr, session.renderer);
	auto check = [&](ass_cases::FrameCase const& sample) {
		SCOPED_TRACE(testing::Message() << sample.id << " at " << sample.ms << " ms: " << sample.input);
		auto frame = [&](char const *text) { return Render(session.library, session.renderer, ass_cases::Script(text), sample.ms); };
		auto actual = frame(sample.input);
		auto reference = frame(sample.reference);
		auto negative = frame(sample.negative);
		ASSERT_GT(GetStats(reference).opaque_pixels, 0U);
		ASSERT_GT(GetStats(negative).opaque_pixels, 0U);
		ASSERT_FALSE(reference.colors.empty());
		ASSERT_TRUE(reference.alpha != negative.alpha || reference.colors != negative.colors);
		EXPECT_TRUE(actual.alpha == reference.alpha);
		EXPECT_EQ(reference.colors, actual.colors);
	};
	for (auto const& sample : ass_cases::OverloadFrames) check(sample);
	for (auto const& sample : ass_cases::CommonFrames) check(sample);
	for (auto const& sample : ass_cases::LibassFrames) check(sample);
	RecordProperty("font_provider", font.provider.data());
	RecordProperty("font_selection", font.selection.data());
#ifdef _WIN32
	EXPECT_NE(std::string_view(font.provider.data()).find("directwrite"), std::string_view::npos);
	EXPECT_NE(std::string_view(font.selection.data()).find("ArialMT, 0, ArialMT"), std::string_view::npos);
#endif
}

#include "sweep_frames.h"
TEST(perspective_libass_render, continuous_karaoke) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP() << libass::runtime::GetLoadError();
	auto session = StartLibass();
	ASSERT_TRUE(session.renderer);
	ass_cases::CheckSweep([&](std::string const& script, int ms) {
		return Render(session.library, session.renderer, script, ms, nullptr, true).composite;
	});
}

TEST(perspective_libass_render, auto_blur_layers) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP() << libass::runtime::GetLoadError();
	auto session = StartLibass();
	ASSERT_TRUE(session.renderer);
	std::printf("libass %x 640x360 LayoutRes 640x360\n", libass::runtime::GetLoadedVersion());
	auto frame = [&](std::string const& name, std::string const& script, int ms) {
		auto pixels = Render(session.library, session.renderer, script, ms, nullptr, true).composite;
		if (auto dir = std::getenv("AEGISUB_BLUR_STUDY")) {
			auto base = std::filesystem::path(dir) / name;
			std::ofstream input(base.string() + ".ass", std::ios::binary);
			std::ofstream output(base.string() + ".bgra", std::ios::binary);
			input << script;
			output.write(reinterpret_cast<char const*>(pixels.data()), pixels.size());
			input.close();
			output.close();
			EXPECT_TRUE(input && output);
		}
		return pixels;
	};
	for (int ms : {0, 150, 300, 900, 1350, 1500}) {
		auto suffix = std::to_string(ms);
		auto value = ms == 0 || ms == 1500 ? "4" : ms == 150 || ms == 1350 ? "2.5" : "1";
		auto actual = frame("animated" + suffix, ass_cases::BlurLayers(ass_cases::BlurAnimation), ms);
		auto expected = frame("static" + suffix, ass_cases::BlurLayers(std::string("\\blur") + value), ms);
		EXPECT_TRUE(actual == expected) << ms;
		ASSERT_EQ(640 * 360 * 4, actual.size());
		EXPECT_EQ(255, actual[(180 * 640 + 320) * 4]);
		EXPECT_NE(actual, frame("reverse" + suffix, ass_cases::BlurLayers(ass_cases::BlurAnimation, true), ms));
	}
}

TEST(perspective_libass_render, tracked_defocus_softens_fill_and_outline) {
	using namespace aegisub::motion_track;
	if (!libass::runtime::IsAvailable()) GTEST_SKIP() << libass::runtime::GetLoadError();
	auto session = StartLibass();
	ASSERT_TRUE(session.renderer);
	AssFile file;
	file.LoadDefault();
	file.SetScriptInfo("LayoutResX", "640");
	file.SetScriptInfo("LayoutResY", "360");
	auto& line = file.Events.front();
	line.Text = R"({\an7\pos(200,100)\p1\shad0\bord24\3c&H404040&}m 0 0 l 240 0 240 160 0 160)";
	line.End = 950;
	ApplyPlanInput input;
	input.storage_width = input.script_width = 640;
	input.storage_height = input.script_height = 360;
	input.timecodes = agi::vfr::Framerate(10.0);
	input.video_frame_count = 10;
	input.direction_domain = input.decode_interval = {.first = 0, .last = 9};
	input.options.apply_defocus = true;
	for (int i = 0; i < 10; ++i)
		input.samples.push_back({.frame = i, .status = TrackStatus::Ok, .defocus = i == 3 ? 4 / 1.13 : 0});
	MotionTrackApplySource source;
	source.Capture(file, {&line}, input.timecodes, input.video_frame_count);
	auto render = [&](std::string const& data) { return Render(session.library, session.renderer, data, 300, nullptr, true).composite; };
	auto const reference = ass_cases::BlurLayers(R"(\blur4)");
	auto const expected = render(reference);
	for (bool split : {false, true}) {
		input.options.split_defocus = split;
		auto plan = BuildApplyPlan(file, source.Targets(), input);
		ASSERT_TRUE(plan.can_publish()) << plan.message;
		std::vector<AssDialogue *> outputs;
		auto preview = source.PreviewCopy(file, plan, input.timecodes, outputs);
		ASSERT_TRUE(preview);
		auto script = reference.substr(0, reference.find("Dialogue:"));
		for (auto const& event : preview->Events) script += event.GetEntryData() + "\n";
		EXPECT_EQ(split, render(script) == expected) << script;
	}
}

TEST(perspective_libass_render, fade_quantization) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP() << libass::runtime::GetLoadError();
	RecordProperty("version", libass::runtime::GetApi().ass_library_version());
	auto session = StartLibass();
	ASSERT_TRUE(session.renderer);
	AssFile file;
	file.LoadDefault();
	auto& line = file.Events.front();
	line.Text = ass_cases::FadeText;
	line.Start = 200;
	line.End = 1800;
	auto output = aegisub::align_video::Plan(file, line, {.end_ms = 2000, .fade_in_ms = 400, .fade_out_ms = 400}, {}, {.fade = true});
	ASSERT_EQ(ass_cases::Fitted, output.text);
	ass_cases::CheckFade([&](std::string const& data, int ms) { return Render(session.library, session.renderer, data, ms, nullptr, true).composite; }, [](std::string name, std::string const& data) {
		if (auto dir = std::getenv("AEGISUB_FADE_STUDY")) {
			std::ofstream stream(std::filesystem::path(dir) / (name + ".ass"), std::ios::binary);
			stream << data;
			stream.close();
			ASSERT_TRUE(stream);
		} }, output.text);
}

TEST(perspective_libass_render, align_video_joint_layers) {
	using namespace aegisub::video_analysis;
	using namespace aegisub::align_video;
	if (!libass::runtime::IsAvailable()) GTEST_SKIP() << libass::runtime::GetLoadError();
	auto session = StartLibass();
	ASSERT_TRUE(session.renderer);
	AssFile file;
	file.LoadDefault();
	auto& line = file.Events.front();
	line.Text = R"({\an7\pos(200,100)\p1\shad0\bord24\3c&H404040&\blur1}m 0 0 l 240 0 240 160 0 160)";
	auto script = [](Output const& output) {
		auto data = ass_cases::Script(output.text);
		data.insert(data.find("WrapStyle"), "LayoutResX: 640\nLayoutResY: 360\n");
		if (output.new_layer) data += "Dialogue: 1,0:00:00.00,0:00:02.00,Default,,0,0,0,," + output.fill + "\n";
		return data;
	};
	for (std::string name : {"joint", "middle", "fade", "outline"}) {
		SCOPED_TRACE(name);
		bool middle = name == "middle", split = name == "outline";
		std::vector<Sample> samples;
		for (int ms : {0, 200, 400, 600, 800, 1000, 1200, 1400, 1600, 1800, 1990}) {
			double blur = middle ? (ms == 1000 ? 4 : 1) : 1 + std::max(0, 600 - std::min(ms, 2000 - ms)) / 200.;
			samples.push_back({.frame = static_cast<int>(samples.size()), .ms = ms, .fit = {.width = std::sqrt(blur * blur - 1)}});
		}
		auto output = Plan(file, line, {.start_ms = 0, .end_ms = 2000, .fade_in_ms = 400, .fade_out_ms = 400}, samples, {.timing = true, .fade = !middle, .blur = name != "fade", .outline = split});
		ASSERT_EQ(split, output.new_layer.has_value());
		if (split) {
			AssFile copy(file);
			output.Install(copy, copy.Events.front(), nullptr);
			ASSERT_EQ(2, std::distance(copy.Events.begin(), copy.Events.end()));
			for (auto const& row : copy.Events) EXPECT_EQ(2000, int(row.End));
		}
		auto data = script(output);
		if (auto dir = std::getenv("AEGISUB_ALIGN_STUDY")) {
			std::ofstream stream(std::filesystem::path(dir) / (name + ".ass"), std::ios::binary);
			stream << data;
			stream.close();
			ASSERT_TRUE(stream);
		}
		for (int ms : {200, 400, 600, 1000, 1400, 1600, 1800}) {
			auto pixels = Render(session.library, session.renderer, data, ms, nullptr, true).composite;
			ASSERT_EQ(640 * 360 * 4, pixels.size());
			int alpha = pixels[(180 * 640 + 320) * 4 + 3];
			EXPECT_NEAR(middle || (ms >= 400 && ms <= 1600) ? 255 : 128, alpha, 2) << ms;
		}
	}
}

TEST(perspective_libass_render, output_copies_match_independent_color_and_axes) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP() << libass::runtime::GetLoadError();
	if (libass::runtime::GetLoadedVersion() != 0x01705000) GTEST_SKIP() << "Requires libass 0.17.5";
	using namespace aegisub::ass;
	auto const session = StartLibass();
	ASSERT_TRUE(session.renderer);
	auto frame = [&](std::string const& text) { return Render(session.library, session.renderer, ass_cases::Script(text), 500); };
	auto literal = frame(R"(A\\{\blur1.00}B)");
	auto shortened = frame(R"(A\\{\blur1}B)");
	ASSERT_GT(GetStats(shortened).opaque_pixels, 0u);
	EXPECT_TRUE(literal.alpha != shortened.alpha);
	auto rounded = frame(R"({\b0.99999999999999999}ABC)");
	EXPECT_TRUE(rounded.alpha == frame(R"({\b0}ABC)").alpha);
	EXPECT_TRUE(rounded.alpha != frame(R"({\b1}ABC)").alpha);
	auto reset = frame(R"({\r(Alt)}ABC)");
	EXPECT_TRUE(reset.alpha == frame(R"({\bord5}ABC)").alpha);
	EXPECT_TRUE(reset.alpha != frame(R"({\bord8}ABC)").alpha);
	auto spaced = frame(R"({\ rAlt}ABC)");
	EXPECT_TRUE(spaced.alpha == frame(R"({\bord5}ABC)").alpha);
	EXPECT_TRUE(spaced.alpha != frame("ABC").alpha);
	auto timed = ParseDialogueText(R"({\blur0\t(0,900,1,\blur4)}ABC)");
	PropertyGrant window{.source = timed, .allowed = timed->Tags()[1].span, .text = timed->Blocks().back().span, .name = "blur",
		.action = StaticAction::BlurTransform, .protected_fields = field::All & ~field::Blur, .targets = {{.target = Target::Libass, .event = {.border = 2}, .styles_complete = true, .duration_ms = 2000}}};
	auto tween = PreviewBlurTransform(window, window.version, timed, "100,900,2,8");
	EXPECT_TRUE(frame(tween->Source()).alpha == frame(R"({\blur2}ABC)").alpha);
	EXPECT_TRUE(frame(tween->Source()).alpha != frame(R"({\blur4}ABC)").alpha);
	for (auto const& sample : ass_cases::Properties) {
		SCOPED_TRACE(sample.name);
		auto tree = ParseDialogueText("ABC");
		StyleValues style{.border = 2, .size = 40, .scale_x = 100, .scale_y = 100, .alpha = {0, 0, 0, 0},
			.attributes = {.weight = 0, .italic = 0, .underline = 0, .strike = 0, .colors = {0xffffff, 0xffff, 0xff00, 0}}, .family = "Arial"};
		PropertyGrant access{.source = tree, .allowed = tree->Blocks().front().span, .text = tree->Blocks().front().span, .name = sample.name,
			.protected_fields = field::All & ~Lookup(sample.name)->writes,
			.targets = {{.target = Target::Libass, .event = style, .styles_complete = true, .duration_ms = 2000, .scaled_border_and_shadow = "yes"}}};
		auto candidate = PreviewProperty(access, access.version, tree, sample.value).candidate;
		std::string prefix = sample.probe;
		auto expected = frame(prefix + sample.reference);
		auto negative = frame(prefix + "ABC");
		auto actual = frame(prefix + candidate->Source());
		EXPECT_TRUE(expected.alpha != negative.alpha || expected.colors != negative.colors);
		EXPECT_TRUE(expected.alpha == actual.alpha && expected.colors == actual.colors);
	}
	auto reference = frame(R"({\xbord3\ybord3\blur0.5\1c&H12ABEF&}ABC)");
	ASSERT_GT(GetStats(reference).opaque_pixels, 0U);
	ASSERT_FALSE(reference.colors.empty());
	ASSERT_TRUE(reference.alpha != frame(R"({\xbord4\ybord3\blur0.5\1c&H12ABEF&}ABC)").alpha);
	ASSERT_TRUE(reference.colors != frame(R"({\xbord3\ybord3\blur0.5\1c&H12ABEE&}ABC)").colors);
	auto source = ParseDialogueText(ass_cases::Optimize);
	OutputGrant grant{.version = {.document = 1, .revision = 2, .line = 3, .context = 4}, .source = source, .allowed = source->Blocks().front().span,
		.targets = {{.target = Target::Libass, .event = {.border = 2}, .styles_complete = true, .relative_ms = 500, .duration_ms = 2000, .scaled_border_and_shadow = "yes"}}};
	auto copies = PreviewOutput(grant, grant.version, source, {.order = {OutputRank::MeasuredCost}, .measure = [&](Snapshot const& tree) {
		auto start = std::chrono::steady_clock::now();
		auto actual = frame(tree->Source());
		auto elapsed = std::chrono::steady_clock::now() - start;
		EXPECT_TRUE(actual.alpha == reference.alpha) << tree->Source();
		EXPECT_EQ(reference.colors, actual.colors) << tree->Source();
		return std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count();
	}});
	ASSERT_GT(copies.size(), 2U);
	EXPECT_TRUE(std::ranges::is_sorted(copies, {}, &OutputCandidate::cost));
	auto axes = ParseDialogueText(R"({\bord3\xbord5\ybord3.00}ABC)");
	grant.source = axes;
	grant.allowed = axes->Blocks().front().span;
	auto unequal = frame(R"({\xbord5\ybord3}ABC)");
	ASSERT_TRUE(unequal.alpha != frame(R"({\bord5}ABC)").alpha);
	auto compact = PreviewOutput(grant, grant.version, axes, {.order = {OutputRank::Bytes}});
	EXPECT_EQ(R"({\bord3\xbord5}ABC)", compact.front().tree->Source());
	for (auto const& copy : compact) EXPECT_TRUE(unequal.alpha == frame(copy.tree->Source()).alpha);

	grant.source = ParseDialogueText(R"({\blur1\blur2\bord3\xbord3\ybord3}ABC)");
	grant.allowed = grant.source->Blocks().front().span;
	auto combined = PreviewOutput(grant, grant.version, grant.source, {.order = {OutputRank::Bytes}});
	auto expected = frame(R"({\xbord3\ybord3\blur2}ABC)");
	ASSERT_TRUE(expected.alpha != frame(R"({\bord3\blur1}ABC)").alpha);
	for (auto const& copy : combined) {
		auto actual = frame(copy.tree->Source());
		EXPECT_TRUE(expected.alpha == actual.alpha) << copy.tree->Source();
		EXPECT_EQ(expected.colors, actual.colors);
	}
	EXPECT_EQ(R"({\blur2\bord3}ABC)", combined.front().tree->Source());

	grant.source = ParseDialogueText(ass_cases::MultiOutput);
	grant.allowed = {.start = 0, .length = grant.source->Source().size()};
	grant.multiple_runs = true;
	auto multi = PreviewOutput(grant, grant.version, grant.source, {.order = {OutputRank::Bytes, OutputRank::Editability}});
	ASSERT_EQ(ass_cases::MultiExpected, multi.front().tree->Source());
	auto control = frame(ass_cases::MultiExpected);
	ASSERT_GT(GetStats(control).opaque_pixels, 0u);
	ASSERT_NE(control.colors, frame(ass_cases::MultiNegative).colors);
	for (auto const& copy : multi) {
		auto actual = frame(copy.tree->Source()); // Warm this candidate in the same renderer.
		EXPECT_TRUE(actual.alpha == control.alpha) << copy.tree->Source();
		EXPECT_EQ(control.colors, actual.colors);
		std::array<FrameTimes, 7> samples;
		for (auto& times : samples) Render(session.library, session.renderer, ass_cases::Script(copy.tree->Source()), 500, &times);
		std::printf("[MultiOutput] copies=%zu bytes=%zu error=%g load/render/mask ns", multi.size(), copy.tree->Source().size(), copy.error);
		for (size_t i = 0; i < 3; ++i) {
			std::ranges::sort(samples, {}, [i](auto const& times) { return times[i]; });
			std::printf(" %lld/%lld/%lld", samples.front()[i], samples[3][i], samples.back()[i]);
		}
		std::puts("");
	}
}

TEST(perspective_libass_render, output_timed_experiments_disagree_between_samples) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP() << libass::runtime::GetLoadError();
	auto const session = StartLibass();
	ASSERT_TRUE(session.renderer);
	auto mask = [&](std::string const& script, int time) { return Render(session.library, session.renderer, script, time).alpha; };
	ass_cases::CheckEventBoundaries(mask);
}

TEST(perspective_libass_render, static_border_previews_match_independent_axes) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP() << libass::runtime::GetLoadError();
	using namespace aegisub::ass;
	auto const session = StartLibass();
	ASSERT_TRUE(session.renderer);
	if (libass::runtime::GetLoadedVersion() != 0x01705000) GTEST_SKIP() << "Requires libass 0.17.5";
	auto source = ParseDialogueText(ass_cases::StaticBorder);
	auto mask = [&](std::string const& text) { return Render(session.library, session.renderer, ass_cases::Script(text), 500).alpha; };
	auto check = [&](BorderIntent intent, char const *reference, char const *negative) {
		BorderGrant grant{.version = {.document = 1, .revision = 1, .line = 1, .context = 1}, .source = source,
			.allowed = source->Blocks().front().span, .text = source->Blocks().back().span, .intent = intent,
			.targets = {{.target = Target::Libass, .event = {.border = 2}, .styles_complete = true, .relative_ms = 500, .duration_ms = 2000, .scaled_border_and_shadow = "yes"}}};
		auto preview = PreviewBorder(grant, grant.version, source, intent, 3);
		auto expected = mask(reference);
		ASSERT_TRUE(std::ranges::any_of(expected, [](auto byte) { return byte != 0; }));
		ASSERT_TRUE(expected != mask(negative));
		EXPECT_TRUE(mask(preview.candidate->Source()) == expected);
	};
	check(BorderIntent::Source, R"({\xbord5\ybord3}ABC)", R"({\bord3}ABC)");
	check(BorderIntent::Both, R"({\bord3}ABC)", R"({\xbord5\ybord3}ABC)");
	check(BorderIntent::Horizontal, R"({\xbord3\ybord2}ABC)", R"({\bord3}ABC)");
}

TEST(perspective_libass_render, position_previews_match_independent_static_anchors) {
	if (!libass::runtime::IsAvailable())
		GTEST_SKIP() << libass::runtime::GetLoadError();
	auto const session = StartLibass();
	ASSERT_NE(nullptr, session.renderer);
	RecordProperty("libass_version", libass::runtime::GetLoadedVersion());
	using namespace aegisub::ass;
	auto const source = ParseDialogueText(ass_cases::S03);
	Context context{.target = Target::Libass, .event = {.border = 2, .alignment = 7}, .styles_complete = true, .relative_ms = 500, .duration_ms = 2000};
	auto const preview = PreviewPosition(source, context, source->Source().rfind("pos"));
	ASSERT_TRUE(preview);
	auto mask = [&](std::string const& text) { return Render(session.library, session.renderer, ass_cases::Script(text), 500).alpha; };
	auto const first = mask(R"({\an7\pos(80,80)}ABC)");
	auto const second = mask(R"({\an7\pos(500,300)}ABC)");
	ASSERT_TRUE(std::ranges::any_of(first, [](auto byte) { return byte != 0; }));
	ASSERT_TRUE(std::ranges::any_of(second, [](auto byte) { return byte != 0; }));
	ASSERT_TRUE(first != second);
	EXPECT_TRUE(first == mask(source->Source()));
	EXPECT_TRUE(first == mask(preview->keep));
	EXPECT_TRUE(second == mask(preview->adopt));
}

TEST(perspective_libass_render, drawing_edits_preserve_mixed_text_and_layer_order) {
	if (!libass::runtime::IsAvailable()) GTEST_SKIP() << libass::runtime::GetLoadError();
	auto const session = StartLibass();
	ASSERT_NE(nullptr, session.renderer);
	ass_cases::CheckDrawingEdits([&](std::string const& script) { return Render(session.library, session.renderer, script, 1000, nullptr, true).composite; });
}

TEST(perspective_libass_render, drawing_layers_keep_script_offsets) {
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	row.End = 2000;
	auto path = aegisub::path_layout::Import("m 90 80 l 140 80 140 110 90 110", 1, true).data;
	auto text = aegisub::path_layout::NewDrawing(file, row, path, agi::ass::drawing::Point{.x = 50, .y = 60});
	std::string reference = R"({\an7\pos(90,80)\p1}m 0 0 l 50 0 50 30 0 30{\p0})";
	if (!libass::runtime::IsAvailable()) GTEST_SKIP() << libass::runtime::GetLoadError();
	auto const session = StartLibass();
	ASSERT_NE(nullptr, session.renderer);
	auto expected = Render(session.library, session.renderer, MakeScript(reference), 1000);
	ASSERT_GT(GetStats(expected).opaque_pixels, 0u);
	EXPECT_TRUE(expected.alpha == Render(session.library, session.renderer, MakeScript(text), 1000).alpha) << text;
}

TEST(perspective_libass_render, occupancy_and_order_match_static_references) {
	if (!libass::runtime::IsAvailable())
		GTEST_SKIP() << libass::runtime::GetLoadError();
	auto const session = StartLibass();
	ASSERT_NE(nullptr, session.renderer);
	RecordProperty("libass_version", libass::runtime::GetLoadedVersion());
	auto check = [&](std::string const& input, std::string const& reference) {
		auto const observed = Render(session.library, session.renderer, MakeScript(input), 1000);
		auto const expected = Render(session.library, session.renderer, MakeScript(reference), 1000);
		ASSERT_GT(GetStats(expected).opaque_pixels, 0u);
		EXPECT_TRUE(observed.alpha == expected.alpha) << input;
	};
	// The shared rendering fixture uses style alignment 7.
	check(R"({\an0\an2}Align)", R"({\an7}Align)");
	check(ass_cases::E02, R"({\pos(320,100)}Pos)");
	check(ass_cases::E04, R"({\an7\pos(0,60)}Bad)");
	check(ass_cases::O05, R"({\fs20}A{\fs50}B)");
}

TEST(perspective_libass_render, style_identity_colors) {
    if (!libass::runtime::IsAvailable())
        GTEST_SKIP() << libass::runtime::GetLoadError();
    auto const session = StartLibass();
    ASSERT_NE(nullptr, session.renderer);
    for (auto const& sample : style_render::Cases) {
        auto const script = style_render::Script(sample);
        SCOPED_TRACE(script);
        auto const mask = Render(session.library, session.renderer, script);
        EXPECT_EQ(sample.libass, mask.center_bgr);
    }
}

TEST(font_face_selection, scale_writer_preserves_the_libass_animation_target) {
	if (!libass::runtime::IsAvailable())
		GTEST_SKIP() << libass::runtime::GetLoadError();
	auto const session = StartLibass();
	ASSERT_NE(nullptr, session.renderer);
	AssDialogue line;
	line.Text = R"({\t(0,1000,\fscx200)}TEST)";
	AssStyle const style;
	auto const edit = CaptureFontOverrideEdit(aegisub::subtitle_edit_ops::ParsedLine(&line), 0, 2, style, {});
	FontOverrideValues values;
	values[FontOverrideIndex(FontOverrideField::ScaleX)] = "110";
	auto const actual = edit.Apply(line.Text.get(), values, 2, 2).text;
	std::string const expected = R"({\fscx110\t(0,1000,\fscx200)}TEST)";
	int last_width = 0;
	for (int const time : {0, 500, 1200}) {
		SCOPED_TRACE(time);
		auto const observed = Render(session.library, session.renderer, MakeScript(actual), time);
		auto const reference = Render(session.library, session.renderer, MakeScript(expected), time);
		EXPECT_TRUE(observed.alpha == reference.alpha);
		auto const bounds = GetMaskBounds(observed);
		int const width = bounds.right - bounds.left;
		EXPECT_GT(width, last_width);
		last_width = width;
	}
	auto const final = Render(session.library, session.renderer, MakeScript(actual), 1200);
	auto const target = Render(session.library, session.renderer, MakeScript(R"({\fscx200}TEST)"), 1200);
	EXPECT_TRUE(final.alpha == target.alpha);
}

TEST(font_face_selection, libass_distinguishes_empty_invalid_and_prefixed_geometry_arguments) {
	if (!libass::runtime::IsAvailable())
		GTEST_SKIP() << libass::runtime::GetLoadError();
	auto const session = StartLibass();
	ASSERT_NE(nullptr, session.renderer);
	for (auto const& [input, expected] : {
			 std::pair{R"({\fscx80\fscx\fsp20\fsp}TEST)", "TEST"},
			 std::pair{R"({\fscxabc}TEST)", R"({\fscx0}TEST)"},
			 std::pair{R"({\fspabc}TEST)", R"({\fsp0}TEST)"},
			 std::pair{R"({\fscx110.25tail\fsp-1.5px}TEST)", R"({\fscx110.25\fsp-1.5}TEST)"},
		 }) {
		SCOPED_TRACE(input);
		auto const observed = Render(session.library, session.renderer, MakeScript(input, 120));
		auto const reference = Render(session.library, session.renderer, MakeScript(expected, 120));
		EXPECT_TRUE(observed.alpha == reference.alpha);
	}
}

TEST(perspective_libass_render, generated_tags_match_hand_drawn_quad_for_vector_and_text) {
    if (!libass::runtime::IsAvailable())
        GTEST_SKIP() << "libass runtime is unavailable: "
            << libass::runtime::GetLoadError();

    auto session = StartLibass();
    ASSERT_NE(nullptr, session.library);
    ASSERT_NE(nullptr, session.renderer);

    auto const source = MakeSourceInput();
    Quad const target {{{140.0, 110.0}, {500.0, 90.0},
        {470.0, 250.0}, {120.0, 235.0}}};
    auto const solved = SolvePerspectiveTags({
        source, target, {1.0, 1.0}, 0.1});
    ASSERT_TRUE(solved) << perspective::DescribeSolverError(solved.error);

    auto const marker_tags = MakeTransformTags(
        solved.candidate->serialized, "\\p1");
    auto const marker = Render(
        session.library,
        session.renderer,
        MakeScript(marker_tags + "m 0 0 l 400 0 l 400 60 l 0 60"));
    auto const marker_stats = GetStats(marker);
    ASSERT_GT(marker_stats.alpha_area, 1000.0);
    EXPECT_LT(MaxMaskDistanceOutside(marker, target), 3.0);
    EXPECT_NEAR(
        marker_stats.alpha_area,
        PolygonArea(target),
        1500.0);

    auto const source_text = Render(
        session.library,
        session.renderer,
        MakeScript("{\\an7\\pos(80,80)}Perspective"));
    auto const rewritten = perspective::RewritePerspectiveTags(
        "{\\an7\\pos(80,80)}Perspective",
        source.state,
        source.state,
        *solved.candidate);
    ASSERT_TRUE(rewritten) << perspective::DescribeRewriteError(rewritten.error);
    ASSERT_TRUE(rewritten.changed);
    auto const transformed_text = Render(
        session.library,
        session.renderer,
        MakeScript(rewritten.text));
    auto const source_stats = GetStats(source_text);
    auto const transformed_stats = GetStats(transformed_text);
    ASSERT_GT(source_stats.alpha_area, 10.0);
    ASSERT_GT(transformed_stats.alpha_area, 10.0);
    EXPECT_LT(MaxMaskDistanceOutside(transformed_text, target), 5.0);

    auto const expected_homography = MakeHomography(source.bounds.rectangle, target);
    ASSERT_TRUE(expected_homography);
    auto const source_local_centroid = source_stats.centroid - source.state.position;
    auto const expected_centroid = expected_homography.value.Map(source_local_centroid);
    ASSERT_TRUE(expected_centroid);
    // A projective warp changes the alpha weighting across a glyph, so its
    // raster centroid is not exactly the homography of the source centroid.
    EXPECT_NEAR(transformed_stats.centroid.x, expected_centroid->x, 8.0);
    EXPECT_NEAR(transformed_stats.centroid.y, expected_centroid->y, 8.0);
}

// The review's repro, rendered: a nested tag written with a space after its
// backslash animates for libass exactly like the canonical spelling (the
// review measured identical masks and a 11967 px gap to the static drawing).
// The evaluator used to parse the nested body space-blind, so it saw a static
// line where the renderer animated one.
TEST(perspective_libass_render, spaced_nested_animation_renders_like_the_canonical_form) {
    if (!libass::runtime::IsAvailable())
        GTEST_SKIP() << "libass runtime is unavailable: "
            << libass::runtime::GetLoadError();

    auto session = StartLibass();
    ASSERT_NE(nullptr, session.library);
    ASSERT_NE(nullptr, session.renderer);

    std::string const prefix = "\\an7\\pos(200,200)";
    std::string const drawing = "m 0 0 l 200 0 200 80 0 80";
    std::string const spaced =
        "{" + prefix + "\\t(0,1000,\\ frz30)\\p1}" + drawing;
    std::string const canonical =
        "{" + prefix + "\\t(0,1000,\\frz30)\\p1}" + drawing;
    // A space before the argument region rides along with the tag name in
    // the scanner; libass matches the tag by prefix and renders it exactly
    // like the canonical spelling.
    std::string const spaced_paren =
        "{" + prefix + "\\t (0,1000,\\ frz30)\\p1}" + drawing;
    auto const still = Render(
        session.library, session.renderer,
        MakeScript("{" + prefix + "\\p1}" + drawing));
    auto const canonical_mask = Render(
        session.library, session.renderer, MakeScript(canonical), 2000);
    auto const spaced_mask = Render(
        session.library, session.renderer, MakeScript(spaced), 2000);
    auto const spaced_paren_mask = Render(
        session.library, session.renderer, MakeScript(spaced_paren), 2000);

    ASSERT_GT(GetStats(still).alpha_area, 100.0);
    ASSERT_GT(GetStats(canonical_mask).alpha_area, 100.0);
    ASSERT_EQ(spaced_mask.alpha.size(), canonical_mask.alpha.size());
    ASSERT_GT(GetStats(spaced_mask).alpha_area, 100.0);
    ASSERT_GT(GetStats(spaced_paren_mask).alpha_area, 100.0);
    std::size_t spaced_vs_canonical = 0;
    std::size_t spaced_paren_vs_canonical = 0;
    std::size_t spaced_vs_still = 0;
    for (std::size_t index = 0; index < spaced_mask.alpha.size(); ++index) {
        if (spaced_mask.alpha[index] != canonical_mask.alpha[index])
            ++spaced_vs_canonical;
        if (spaced_paren_mask.alpha[index] != canonical_mask.alpha[index])
            ++spaced_paren_vs_canonical;
        if (std::abs(static_cast<int>(spaced_mask.alpha[index])
                - static_cast<int>(still.alpha[index])) > 16)
            ++spaced_vs_still;
    }
    EXPECT_EQ(0u, spaced_vs_canonical);
    EXPECT_EQ(0u, spaced_paren_vs_canonical);
    EXPECT_GT(spaced_vs_still, 1000u);
}

TEST(perspective_libass_render, ordinary_text_minimal_style_tags_render_target) {
#ifndef _WIN32
    GTEST_SKIP() << "the renderer-compatible Arial extent provider is Windows-specific";
#else
    if (!libass::runtime::IsAvailable())
        GTEST_SKIP() << "libass runtime is unavailable: "
            << libass::runtime::GetLoadError();

    auto session = StartLibass();
    ASSERT_NE(nullptr, session.library);
    ASSERT_NE(nullptr, session.renderer);

    constexpr int StyleScaleX = 125;
    constexpr int StyleScaleY = 90;
    auto const original = std::string(
        "{\\an7\\pos(90,80)\\fscx100\\fscy100}Perspective");
    AssFile file;
    file.Info.emplace_back("PlayResX", "640");
    file.Info.emplace_back("PlayResY", "360");
    file.Info.emplace_back("WrapStyle", "2");
    file.Styles.push_back(*new AssStyle(StyleLine(StyleScaleX, StyleScaleY)));
    auto *line = new AssDialogue;
    line->Start = 0;
    line->End = 10000;
    line->Text = original;
    file.Events.push_back(*line);

    perspective::PerspectiveApplyContext context;
    context.frame_number = 0;
    context.capture_time_ms = 0;
    context.play_resolution = {640.0, 360.0};
    context.video_storage_resolution = Resolution {640.0, 360.0};
    context.output_mapping = {1.0, 1.0};
    auto const capture = perspective::CapturePerspectiveSource(
        file, *line, context, ArialTextExtents);
    ASSERT_TRUE(capture)
        << perspective::DescribePerspectivePlanError(capture.error);
    ASSERT_TRUE(capture.source->current_quad);
    EXPECT_DOUBLE_EQ(100.0, capture.source->state.transform.scale_x);
    EXPECT_DOUBLE_EQ(100.0, capture.source->state.transform.scale_y);
    EXPECT_DOUBLE_EQ(
        static_cast<double>(StyleScaleX),
        capture.source->state.event_style_transform.scale_x);
    EXPECT_DOUBLE_EQ(
        static_cast<double>(StyleScaleY),
        capture.source->state.event_style_transform.scale_y);

    auto target_input = capture.source->forward_input;
    target_input.state.position = {185.0, 105.0};
    target_input.state.origin.reset();
    target_input.state.scale_x = StyleScaleX;
    target_input.state.scale_y = StyleScaleY;
    target_input.state.shear_x = 0.16;
    target_input.state.shear_y = 0.0;
    target_input.state.rotation_x = 12.0;
    target_input.state.rotation_y = -18.0;
    target_input.state.rotation_z = 7.0;
    auto const target_forward = perspective::ForwardQuad(target_input);
    ASSERT_TRUE(target_forward)
        << perspective::DescribeForwardError(target_forward.error);
    auto const target = target_forward.quad;
    auto const top_edge = target[1] - target[0];
    auto const bottom_edge = target[2] - target[3];
    EXPECT_GT(std::abs(top_edge.Cross(bottom_edge)), 1.0);

    auto const planned = perspective::BuildPerspectiveMutationPlan(
        file, context, *capture.source, target, 0.1, ArialTextExtents);
    ASSERT_TRUE(planned)
        << perspective::DescribePerspectivePlanError(planned.error);
    EXPECT_FALSE(planned.plan->Candidate().state.origin);
    EXPECT_FALSE(planned.plan->Candidate().serialized.origin);
    EXPECT_NE(
        perspective::CandidateFamily::ProjectiveExplicitOrigin,
        planned.plan->Family());
    EXPECT_LE(planned.plan->MaxError(), 0.1);

    auto const& rewritten = planned.plan->ReplacementText();
    SCOPED_TRACE("rewritten ASS event: " + rewritten);
    EXPECT_EQ(std::string::npos, rewritten.find("\\org"));
    EXPECT_EQ(std::string::npos, rewritten.find("\\fscx"));
    EXPECT_EQ(std::string::npos, rewritten.find("\\fscy"));
    EXPECT_NE(std::string::npos, rewritten.find("\\frx"));
    EXPECT_NE(std::string::npos, rewritten.find("\\fry"));
    EXPECT_NE(std::string::npos, rewritten.find("Perspective"));

    auto const source_rendered = Render(
        session.library,
        session.renderer,
        MakeScript(original, StyleScaleX, StyleScaleY));
    auto const transformed_rendered = Render(
        session.library,
        session.renderer,
        MakeScript(rewritten, StyleScaleX, StyleScaleY));
    auto const source_stats = GetStats(source_rendered);
    auto const transformed_stats = GetStats(transformed_rendered);
    ASSERT_GT(source_stats.alpha_area, 100.0);
    ASSERT_GT(transformed_stats.alpha_area, 100.0);
    EXPECT_LT(MaxMaskDistanceOutside(transformed_rendered, target), 5.0);
    EXPECT_GT(std::hypot(
        transformed_stats.centroid.x - source_stats.centroid.x,
        transformed_stats.centroid.y - source_stats.centroid.y), 50.0);
#endif
}

TEST(perspective_libass_render, vertical_cjk_perspective_tags_render_inside_target) {
#ifndef _WIN32
    GTEST_SKIP() << "the @ CJK vertical-face contract is Windows-specific";
#else
    if (!libass::runtime::IsAvailable())
        GTEST_SKIP() << "libass runtime is unavailable: "
            << libass::runtime::GetLoadError();

    auto session = StartLibass();
    ASSERT_NE(nullptr, session.library);
    ASSERT_NE(nullptr, session.renderer);

    auto const text = "\xE5\xA4\xA9\xE5\x9C\xB0\xE3\x80\x81\xE3\x80\x82"
        "\xEF\xBC\x81\xEF\xBC\x9F\xEF\xBC\x88\xEF\xBC\x89"
        "\xE3\x80\x8C\xE3\x80\x8D";
    auto const original = std::string(
        "{\\an7\\pos(100,30)\\frz270\\fn@Microsoft YaHei\\fs40}") + text;
    AssFile file;
    file.Info.emplace_back("PlayResX", "640");
    file.Info.emplace_back("PlayResY", "360");
    file.Info.emplace_back("WrapStyle", "2");
    file.Styles.push_back(*new AssStyle(
        "Style: Default,Arial,40,&H00FFFFFF,&H00FFFFFF,&H00000000,"
        "&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1"));
    auto *line = new AssDialogue;
    line->Start = 0;
    line->End = 10000;
    line->Text = original;
    file.Events.push_back(*line);

    perspective::PerspectiveApplyContext context;
    context.frame_number = 0;
    context.capture_time_ms = 0;
    context.play_resolution = {640.0, 360.0};
    context.video_storage_resolution = Resolution {640.0, 360.0};
    context.output_mapping = {1.0, 1.0};
    auto const capture = perspective::CapturePerspectiveSource(
        file, *line, context, VerticalCjkTextExtents);
    ASSERT_TRUE(capture)
        << perspective::DescribePerspectivePlanError(capture.error);
    ASSERT_TRUE(capture.source->current_quad);

    auto target = perspective::PerspectiveQuadFromOppositeCorners(
        {165.0, 25.0}, {270.0, 325.0},
        perspective::PerspectiveFirstEdgeDirection(*capture.source));
    target[1].x -= 20.0;
    target[2].y -= 25.0;
    target[3] = target[3] + Vec2 {15.0, 20.0};
    auto const planned = perspective::BuildPerspectiveMutationPlan(
        file, context, *capture.source, target, 0.1, VerticalCjkTextExtents);
    ASSERT_TRUE(planned)
        << perspective::DescribePerspectivePlanError(planned.error);
    EXPECT_EQ("270", planned.plan->Candidate().serialized.rotation_z);

    auto const source_rendered = Render(
        session.library, session.renderer, MakeScript(original));
    auto const source_bounds = GetMaskBounds(source_rendered);
    ASSERT_GT(GetStats(source_rendered).alpha_area, 100.0);
    EXPECT_LT(source_bounds.Width(), source_bounds.Height());

    auto const& rewritten = planned.plan->ReplacementText();
    EXPECT_NE(std::string::npos, rewritten.find("\\frz270"));

    auto const rendered = Render(
        session.library, session.renderer, MakeScript(rewritten));
    auto const stats = GetStats(rendered);
    ASSERT_GT(stats.alpha_area, 100.0);
    EXPECT_LT(MaxMaskDistanceOutside(rendered, target), 10.0);
    auto const rendered_bounds = GetMaskBounds(rendered);
    EXPECT_LT(rendered_bounds.Width(), rendered_bounds.Height());
#endif
}

namespace {
using namespace aegisub::motion_track;
using RasterMotionCase = std::tuple<TrackModel, ApplyMode, bool>;

constexpr unsigned char RasterForeground = 16;
constexpr int RasterRadius = 2;
constexpr double RasterInteriorCoverage = 0.995;

std::string RasterCaseName(RasterMotionCase const& value) {
	return std::string(std::get<0>(value) == TrackModel::Affine ? "Affine" : "Homography") + (std::get<1>(value) == ApplyMode::Exact ? "Exact" : "Compact") + (std::get<2>(value) ? "InverseClip" : "NormalClip");
}

std::string RasterPolygon(std::vector<Vec2> const& points,
						  std::array<double, 9> const& matrix) {
	std::ostringstream drawing;
	drawing << std::setprecision(17);
	for (size_t i = 0; i < points.size(); ++i) {
		auto const [x, y] = points[i];
		double const w = matrix[6] * x + matrix[7] * y + matrix[8];
		drawing << (i == 0 ? "m " : i == 1 ? " l "
										   : " ")
				<< (matrix[0] * x + matrix[1] * y + matrix[2]) / w << ' '
				<< (matrix[3] * x + matrix[4] * y + matrix[5]) / w;
	}
	return drawing.str();
}

std::string RasterEvent(std::vector<Vec2> const& shape,
						std::vector<Vec2> const& clip,
						std::array<double, 9> const& matrix, bool inverse) {
	return std::string(R"({\an7\pos(0,0)\bord0\shad0\)") + (inverse ? "iclip(" : "clip(") + RasterPolygon(clip, matrix) + ")\\p1}" + RasterPolygon(shape, matrix);
}

void WriteRasterText(std::filesystem::path const& path, std::string const& value) {
	std::ofstream stream(path, std::ios::binary);
	ASSERT_TRUE(stream.is_open()) << path.generic_string();
	stream << value;
	stream.close();
	ASSERT_FALSE(stream.fail()) << path.generic_string();
}

std::string ReadRasterText(std::filesystem::path const& path) {
	std::ifstream stream(path, std::ios::binary);
	EXPECT_TRUE(stream.is_open()) << path.generic_string();
	return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

void WriteRasterMask(std::filesystem::path const& path, RenderedMask const& mask) {
	std::ofstream stream(path, std::ios::binary);
	ASSERT_TRUE(stream.is_open()) << path.generic_string();
	stream << "P5\n"
		   << mask.width << ' ' << mask.height << "\n255\n";
	stream.write(reinterpret_cast<char const *>(mask.alpha.data()), mask.alpha.size());
	stream.close();
	ASSERT_FALSE(stream.fail()) << path.generic_string();
}

bool RasterContains(RenderedMask const& mask, int x, int y) {
	return mask.At(x, y) >= RasterForeground;
}

std::vector<std::pair<int, int>> RasterBoundary(RenderedMask const& mask) {
	std::vector<std::pair<int, int>> result;
	for (int y = 0; y < mask.height; ++y)
		for (int x = 0; x < mask.width; ++x)
			if (RasterContains(mask, x, y) && (!RasterContains(mask, x - 1, y) || !RasterContains(mask, x + 1, y) || !RasterContains(mask, x, y - 1) || !RasterContains(mask, x, y + 1)))
				result.emplace_back(x, y);
	return result;
}

double RasterBoundaryDistance(std::vector<std::pair<int, int>> const& from,
							  std::vector<std::pair<int, int>> const& to) {
	if (from.empty() || to.empty())
		return std::numeric_limits<double>::infinity();
	double maximum_squared = 0;
	for (auto const& [x, y] : from) {
		double nearest_squared = std::numeric_limits<double>::infinity();
		for (auto const& [other_x, other_y] : to) {
			double const dx = x - other_x, dy = y - other_y;
			nearest_squared = std::min(nearest_squared, dx * dx + dy * dy);
			if (nearest_squared == 0)
				break;
		}
		maximum_squared = std::max(maximum_squared, nearest_squared);
	}
	return std::sqrt(maximum_squared);
}

struct RasterMetrics {
	double actual_to_reference = 0;
	double reference_to_actual = 0;
	size_t actual_pixels = 0;
	size_t reference_pixels = 0;
	size_t eroded_pixels = 0;
	size_t covered_eroded_pixels = 0;
	size_t outside_dilated_pixels = 0;
};

RasterMetrics MeasureRaster(RenderedMask const& actual, RenderedMask const& reference) {
	RasterMetrics result;
	auto const actual_boundary = RasterBoundary(actual);
	auto const reference_boundary = RasterBoundary(reference);
	result.actual_to_reference = RasterBoundaryDistance(actual_boundary, reference_boundary);
	result.reference_to_actual = RasterBoundaryDistance(reference_boundary, actual_boundary);
	for (int y = 0; y < reference.height; ++y) {
		for (int x = 0; x < reference.width; ++x) {
			bool const occupied = RasterContains(actual, x, y);
			bool const expected = RasterContains(reference, x, y);
			result.actual_pixels += occupied;
			result.reference_pixels += expected;
			bool eroded = true, dilated = false;
			for (int dy = -RasterRadius; dy <= RasterRadius; ++dy) {
				for (int dx = -RasterRadius; dx <= RasterRadius; ++dx) {
					if (dx * dx + dy * dy > RasterRadius * RasterRadius)
						continue;
					bool const neighbor = RasterContains(reference, x + dx, y + dy);
					eroded &= neighbor;
					dilated |= neighbor;
				}
			}
			result.eroded_pixels += eroded;
			result.covered_eroded_pixels += eroded && occupied;
			result.outside_dilated_pixels += occupied && !dilated;
		}
	}
	return result;
}

class motion_track_libass_render : public testing::TestWithParam<RasterMotionCase> {};
using TextMotionCase = std::tuple<TrackModel, ApplyMode>;
class motion_track_text_libass_render : public testing::TestWithParam<TextMotionCase> {};

std::string TextCaseName(TextMotionCase const& value) {
	return std::string(std::get<0>(value) == TrackModel::Affine ? "Affine" : "Homography") + (std::get<1>(value) == ApplyMode::Exact ? "Exact" : "Compact");
}
}

TEST(perspective_libass_render, projected_cubic_clip_matches_saved_dense_reference) {
	if (!libass::runtime::IsAvailable())
		GTEST_SKIP() << libass::runtime::GetLoadError();
	auto session = StartLibass();
	ASSERT_NE(nullptr, session.library);
	ASSERT_NE(nullptr, session.renderer);
	std::array<double, 9> const matrix{1, 0.1, 120, 0.05, 1, 60, 0.0009, 0.00035, 1};
	std::vector<Vec2> curve;
	for (int i = 0; i <= 512; ++i) {
		double const t = i / 512.0, u = 1 - t;
		curve.push_back({.x = 300 * t * t * (3 * u + t), .y = 600 * u * t});
	}
	std::string const prefix = R"({\an7\pos(0,0)\bord0\shad0\clip()";
	std::string const suffix = R"()\p1}m 0 0 l 620 0 620 330 0 330)";
	auto const actual = TransformGeometryTags(prefix + "m 0 0 b 0 200 300 200 300 0" + suffix,
		perspective::Matrix3(matrix), 0.05);
	ASSERT_TRUE(actual.success) << actual.error;
	auto const directory = std::filesystem::path("artifacts") / "projected-cubic";
	std::filesystem::create_directories(directory);
	auto const path = directory / "clip.ass";
	WriteRasterText(path, MakeScript(actual.text));
	auto reloaded = ReadAssFileForCore(path, "UTF-8");
	ASSERT_EQ(1u, reloaded.Events.size());
	auto const saved = directory / "reloaded.ass";
	WriteAssFileForCore(&reloaded, saved, agi::vfr::Framerate(25.0), "UTF-8", AssWriteOptions{});
	auto const mask = Render(session.library, session.renderer, ReadRasterText(saved));
	auto const reference = Render(session.library, session.renderer, MakeScript(prefix + RasterPolygon(curve, matrix) + suffix));
	auto const measured = MeasureRaster(mask, reference);
	ASSERT_GT(measured.reference_pixels, 1000u);
	ASSERT_GT(measured.actual_pixels, 1000u);
	EXPECT_LE(measured.actual_to_reference, RasterRadius);
	EXPECT_LE(measured.reference_to_actual, RasterRadius);
	EXPECT_EQ(0u, measured.outside_dilated_pixels);
}

TEST_P(motion_track_libass_render, saved_motion_matches_raw_matrix_polygon_reference) {
	if (!libass::runtime::IsAvailable())
		GTEST_SKIP() << libass::runtime::GetLoadError();
	auto session = StartLibass();
	ASSERT_NE(nullptr, session.library);
	ASSERT_NE(nullptr, session.renderer);
	auto const [model, mode, inverse] = GetParam();
	auto const directory = std::filesystem::path("artifacts") / "motion-render-precision" / RasterCaseName(GetParam());
	std::filesystem::create_directories(directory);
	std::vector<Vec2> const shape{{.x = 100, .y = 75}, {.x = 390, .y = 75}, {.x = 390, .y = 225}, {.x = 280, .y = 225}, {.x = 280, .y = 185}, {.x = 100, .y = 185}};
	std::vector<Vec2> const clip = inverse
									   ? std::vector<Vec2>{{.x = 210, .y = 105}, {.x = 310, .y = 115}, {.x = 305, .y = 170}, {.x = 215, .y = 165}}
									   : std::vector<Vec2>{{.x = 140, .y = 60}, {.x = 365, .y = 90}, {.x = 340, .y = 215}, {.x = 120, .y = 200}};
	std::array<double, 9> const identity{1, 0, 0, 0, 1, 0, 0, 0, 1};
	auto const source_script = MakeScript(RasterEvent(shape, clip, identity, inverse));
	auto const source_path = directory / "source.ass";
	WriteRasterText(source_path, source_script);
	AssFile file = ReadAssFileForCore(source_path, "UTF-8");
	ASSERT_EQ(1u, file.Events.size());
	file.Events.front().End = 400;
	WriteAssFileForCore(&file, source_path, agi::vfr::Framerate(10.0), "UTF-8", AssWriteOptions{});
	ApplyPlanInput input;
	input.model = model;
	input.options.mode = mode;
	input.options.position_decimals = 4;
	input.options.compact_epsilon = 0.05;
	input.storage_width = input.script_width = RenderWidth;
	input.storage_height = input.script_height = RenderHeight;
	input.timecodes = agi::vfr::Framerate(10.0);
	input.video_frame_count = 4;
	input.decode_interval = input.direction_domain = {.first = 0, .last = 3};
	for (int frame = 0; frame < 4; ++frame) {
		TrackSample sample;
		sample.frame = frame;
		sample.model = model;
		sample.status = TrackStatus::Ok;
		double const p = model == TrackModel::Homography ? 0.00012 + 0.00003 * frame : 0;
		double const q = model == TrackModel::Homography ? -0.00009 - 0.00002 * frame : 0;
		sample.transform.matrix = {1.03 + 0.015 * frame, 0.09 + 0.015 * frame, 12.0 + 4 * frame,
								   -0.06 - 0.01 * frame, 0.96 + 0.012 * frame, 22.0 + 3 * frame,
								   p, q, 1};
		sample.center_x = sample.transform.matrix[2];
		sample.center_y = sample.transform.matrix[5];
		input.samples.push_back(sample);
	}
	MotionTrackApplySource source;
	source.Capture(file, {&file.Events.front()}, input.timecodes, input.video_frame_count);
	auto const plan = BuildApplyPlan(file, source.Targets(), input);
	ASSERT_TRUE(plan.has_mutations()) << plan.message;
	int commits = 0;
	std::vector<AssDialogue *> selection = source.Targets();
	std::string message;
	ASSERT_TRUE(source.Apply(file, plan, input.timecodes, [&](std::vector<AssDialogue *> const& lines) {
            file.Commit("motion render precision", AssFile::COMMIT_DIAG_ADDREM
                | AssFile::COMMIT_DIAG_TIME | AssFile::COMMIT_DIAG_TEXT);
            selection = lines;
            ++commits; }, message)) << message;
	ASSERT_EQ(1, commits);
	ASSERT_FALSE(selection.empty());
	auto const applied_path = directory / "applied.ass";
	WriteAssFileForCore(&file, applied_path, input.timecodes, "UTF-8", AssWriteOptions{});
	AssFile reopened = ReadAssFileForCore(applied_path, "UTF-8");
	auto const reloaded_path = directory / "reloaded.ass";
	WriteAssFileForCore(&reopened, reloaded_path, input.timecodes, "UTF-8", AssWriteOptions{});
	auto const reloaded_script = ReadRasterText(reloaded_path);
	std::ofstream metrics(directory / "metrics.tsv", std::ios::binary);
	ASSERT_TRUE(metrics.is_open());
	metrics << "frame\ttime_ms\tactive_events\tactual_pixels\treference_pixels"
			   "\tactual_to_reference_px\treference_to_actual_px\teroded_pixels"
			   "\tcovered_eroded_pixels\teroded_coverage\toutside_dilated2_pixels\n";
	for (int frame = 0; frame < 4; ++frame) {
		SCOPED_TRACE(frame);
		int const time = input.timecodes.TimeAtFrame(frame);
		int active = 0;
		for (auto const& line : reopened.Events)
			active += line.Start.GetMillisecond() <= time && time < line.End.GetMillisecond();
		EXPECT_EQ(1, active);
		auto const reference_script = MakeScript(
			RasterEvent(shape, clip, input.samples[frame].transform.matrix, inverse));
		auto const prefix = "frame-" + std::to_string(frame);
		WriteRasterText(directory / (prefix + "-reference.ass"), reference_script);
		auto const actual = Render(session.library, session.renderer, reloaded_script, time);
		auto const reference = Render(session.library, session.renderer, reference_script, time);
		ASSERT_EQ(reference.width, actual.width);
		ASSERT_EQ(reference.height, actual.height);
		auto diff = actual;
		for (size_t i = 0; i < diff.alpha.size(); ++i)
			diff.alpha[i] = static_cast<unsigned char>(std::abs(static_cast<int>(actual.alpha[i]) - static_cast<int>(reference.alpha[i])));
		WriteRasterMask(directory / (prefix + "-actual.pgm"), actual);
		WriteRasterMask(directory / (prefix + "-reference.pgm"), reference);
		WriteRasterMask(directory / (prefix + "-diff.pgm"), diff);
		auto const measured = MeasureRaster(actual, reference);
		double const coverage = measured.eroded_pixels
									? static_cast<double>(measured.covered_eroded_pixels) / measured.eroded_pixels
									: 0;
		metrics << frame << '\t' << time << '\t' << active << '\t' << measured.actual_pixels
				<< '\t' << measured.reference_pixels << '\t' << measured.actual_to_reference
				<< '\t' << measured.reference_to_actual << '\t' << measured.eroded_pixels
				<< '\t' << measured.covered_eroded_pixels << '\t' << std::setprecision(17)
				<< coverage << '\t' << measured.outside_dilated_pixels << '\n';
		metrics.flush();
		ASSERT_TRUE(metrics.good());
		EXPECT_GT(measured.actual_pixels, 100u);
		EXPECT_GT(measured.reference_pixels, 100u);
		EXPECT_GT(measured.eroded_pixels, 100u);
		EXPECT_LE(measured.actual_to_reference, RasterRadius);
		EXPECT_LE(measured.reference_to_actual, RasterRadius);
		EXPECT_GE(coverage, RasterInteriorCoverage);
		EXPECT_EQ(0u, measured.outside_dilated_pixels);
	}
	metrics.close();
	EXPECT_FALSE(metrics.fail());
}


TEST_P(motion_track_text_libass_render, saved_ordinary_text_matches_analytic_ass_reference) {
#ifndef _WIN32
	GTEST_SKIP() << "the renderer-compatible Arial extent provider is Windows-specific";
#else
	if (!libass::runtime::IsAvailable())
		GTEST_SKIP() << libass::runtime::GetLoadError();
	auto session = StartLibass();
	ASSERT_NE(nullptr, session.library);
	ASSERT_NE(nullptr, session.renderer);
	auto const [model, mode] = GetParam();
	auto const directory = std::filesystem::path("artifacts") / "motion-render-precision" / (TextCaseName(GetParam()) + "Text");
	std::filesystem::create_directories(directory);
	auto const source_path = directory / "source.ass";
	WriteRasterText(source_path, MakeScript("{\\an7\\pos(120,90)}Motion"));
	AssFile file = ReadAssFileForCore(source_path, "UTF-8");
	ASSERT_EQ(1u, file.Events.size());
	file.Events.front().End = 300;
	ApplyPlanInput input;
	input.model = model;
	input.options.mode = mode;
	input.options.position_decimals = 4;
	input.options.compact_epsilon = 0.05;
	input.origin_center_x = 120;
	input.origin_center_y = 90;
	input.storage_width = input.script_width = RenderWidth;
	input.storage_height = input.script_height = RenderHeight;
	input.timecodes = agi::vfr::Framerate(10.0);
	input.video_frame_count = 3;
	input.decode_interval = input.direction_domain = {.first = 0, .last = 2};
	input.text_extents = ArialTextExtents;
	WriteAssFileForCore(&file, source_path, input.timecodes, "UTF-8", AssWriteOptions{});
	std::array<std::string, 3> reference_scripts;
	for (int frame = 0; frame < 3; ++frame) {
		double const angle_degrees = 10 + 5 * frame;
		double const tilt_degrees = model == TrackModel::Homography ? 12 + 2 * frame : 0;
		double const scale_x_percent = 110 + 5 * frame;
		double const scale_y_percent = 90 + 2 * frame;
		double const shear = 0.1 + 0.025 * frame;
		double const radians = std::acos(-1.0) / 180;
		double const c = std::cos(angle_degrees * radians), sn = std::sin(angle_degrees * radians);
		double const a = scale_x_percent / 100 * c;
		double const b = scale_x_percent / 100 * shear * c - scale_y_percent / 100 * sn;
		double const d = scale_x_percent / 100 * sn;
		double const e = scale_x_percent / 100 * shear * sn + scale_y_percent / 100 * c;
		double const ct = std::cos(tilt_degrees * radians), st = std::sin(tilt_degrees * radians);
		TrackSample sample;
		sample.frame = frame;
		sample.model = model;
		sample.status = TrackStatus::Ok;
		sample.center_x = 120;
		sample.center_y = 90;
		sample.transform.matrix = {a, b, 0, ct * d, ct * e, 0, st * d / 312.5, st * e / 312.5, 1};
		input.samples.push_back(sample);
		std::ostringstream tags;
		tags << std::setprecision(17) << R"({\an7\pos(120,90)\org(120,90)\fscx)"
			 << scale_x_percent << "\\fscy" << scale_y_percent << "\\fax" << shear
			 << "\\frz" << -angle_degrees << "\\frx" << -tilt_degrees << "}Motion";
		reference_scripts[frame] = MakeScript(tags.str());
	}
	MotionTrackApplySource source;
	source.Capture(file, {&file.Events.front()}, input.timecodes, input.video_frame_count);
	auto const plan = BuildApplyPlan(file, source.Targets(), input);
	ASSERT_TRUE(plan.has_mutations()) << plan.message;
	int commits = 0;
	std::vector<AssDialogue *> selection = source.Targets();
	std::string message;
	ASSERT_TRUE(source.Apply(file, plan, input.timecodes, [&](std::vector<AssDialogue *> const& lines) {
            file.Commit("motion text render precision", AssFile::COMMIT_DIAG_ADDREM
                | AssFile::COMMIT_DIAG_TIME | AssFile::COMMIT_DIAG_TEXT);
            selection = lines;
            ++commits; }, message)) << message;
	ASSERT_EQ(1, commits);
	ASSERT_FALSE(selection.empty());
	auto const applied_path = directory / "applied.ass";
	WriteAssFileForCore(&file, applied_path, input.timecodes, "UTF-8", AssWriteOptions{});
	AssFile reopened = ReadAssFileForCore(applied_path, "UTF-8");
	auto const reloaded_path = directory / "reloaded.ass";
	WriteAssFileForCore(&reopened, reloaded_path, input.timecodes, "UTF-8", AssWriteOptions{});
	auto const reloaded_script = ReadRasterText(reloaded_path);
	std::ofstream metrics(directory / "metrics.tsv", std::ios::binary);
	ASSERT_TRUE(metrics.is_open());
	metrics << "frame\ttime_ms\tactive_events\tactual_pixels\treference_pixels"
			   "\tactual_to_reference_px\treference_to_actual_px\tnormalized_alpha_l1\n";
	for (int frame = 0; frame < 3; ++frame) {
		SCOPED_TRACE(frame);
		int const time = input.timecodes.TimeAtFrame(frame);
		int active = 0;
		for (auto const& line : reopened.Events)
			active += line.Start.GetMillisecond() <= time && time < line.End.GetMillisecond();
		EXPECT_EQ(1, active);
		auto const prefix = "frame-" + std::to_string(frame);
		WriteRasterText(directory / (prefix + "-reference.ass"), reference_scripts[frame]);
		auto const actual = Render(session.library, session.renderer, reloaded_script, time);
		auto const reference = Render(session.library, session.renderer, reference_scripts[frame], time);
		ASSERT_EQ(reference.width, actual.width);
		ASSERT_EQ(reference.height, actual.height);
		auto diff = actual;
		double absolute_difference = 0, reference_alpha = 0;
		for (size_t i = 0; i < diff.alpha.size(); ++i) {
			diff.alpha[i] = static_cast<unsigned char>(std::abs(static_cast<int>(actual.alpha[i]) - static_cast<int>(reference.alpha[i])));
			absolute_difference += diff.alpha[i];
			reference_alpha += reference.alpha[i];
		}
		WriteRasterMask(directory / (prefix + "-actual.pgm"), actual);
		WriteRasterMask(directory / (prefix + "-reference.pgm"), reference);
		WriteRasterMask(directory / (prefix + "-diff.pgm"), diff);
		auto const measured = MeasureRaster(actual, reference);
		double const normalized_alpha_l1 = reference_alpha > 0
											   ? absolute_difference / reference_alpha
											   : std::numeric_limits<double>::infinity();
		metrics << frame << '\t' << time << '\t' << active << '\t' << measured.actual_pixels
				<< '\t' << measured.reference_pixels << '\t' << measured.actual_to_reference
				<< '\t' << measured.reference_to_actual << '\t' << std::setprecision(17)
				<< normalized_alpha_l1 << '\n';
		metrics.flush();
		ASSERT_TRUE(metrics.good());
		EXPECT_GT(measured.actual_pixels, 100u);
		EXPECT_GT(measured.reference_pixels, 100u);
		EXPECT_LE(measured.actual_to_reference, RasterRadius);
		EXPECT_LE(measured.reference_to_actual, RasterRadius);
		EXPECT_LE(normalized_alpha_l1, 0.02);
	}
	metrics.close();
	EXPECT_FALSE(metrics.fail());
#endif
}

INSTANTIATE_TEST_SUITE_P(
	NonTranslation, motion_track_libass_render,
	testing::Combine(testing::Values(TrackModel::Affine, TrackModel::Homography),
					 testing::Values(ApplyMode::Exact, ApplyMode::Compact), testing::Bool()),
	[](testing::TestParamInfo<RasterMotionCase> const& info) { return RasterCaseName(info.param); });

INSTANTIATE_TEST_SUITE_P(
	NonTranslation, motion_track_text_libass_render,
	testing::Combine(testing::Values(TrackModel::Affine, TrackModel::Homography),
					 testing::Values(ApplyMode::Exact, ApplyMode::Compact)),
	[](testing::TestParamInfo<TextMotionCase> const& info) { return TextCaseName(info.param); });
