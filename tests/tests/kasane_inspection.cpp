#include "../../src/kasane_runtime.h"
#include "../../src/ass_file.h"
#include "../../src/ass_style.h"
#include "../../src/ass/measure.h"
#include "../../src/ass_dialogue.h"
#include "../../src/subtitles_provider_input.h"
#include <gtest/gtest.h>
#include "sweep_frames.h"
#include "../../src/typesetting/ink.h"
#include "../../src/typesetting/assist.h"
#include "../../src/ass/style_match.h"
#ifdef _WIN32
#include <windows.h>
#endif
#include <numeric>

namespace {
#ifdef WITH_KASANE
using namespace aegisub::kasane;
#endif
using namespace aegisub::measure;

#ifdef _WIN32
class MeasurementContract : public testing::TestWithParam<aegisub::measure::Backend> {};
TEST_P(MeasurementContract, IsolatedCoverageAndGlyphs) {
	using namespace aegisub::measure;
	auto backend = GetParam();
	auto had_libass = GetModuleHandleW(L"ass.dll");
	auto caps = AssMeasurementService::Describe(backend);
	if (!caps.glyphs) GTEST_SKIP() << "Requires selected glyph backend";
	EXPECT_EQ(backend, caps.backend);
	EXPECT_TRUE(caps.coverage);
	EXPECT_EQ(backend == Backend::Kasane, caps.layout);
	if (backend == Backend::Kasane) EXPECT_TRUE(caps.mapping && caps.source_spans);
	AssFile file;
	file.LoadDefault();
	file.SetResolution(ScriptResolutionType::PlayRes, 640, 360);
	auto& row = file.Events.front();
	row.Start = 1000;
	row.End = 2000;
	row.Text = R"({\an7\pos(20,10)\bord0\shad0\p1}m 0 0 l 100 0 100 60 0 60)";
	Options options{.isolated = true, .play_canvas = true};
	std::vector<Sample> samples{{.index = row.Id, .video_ms = 1001}, {.index = row.Id, .video_ms = 2000}, {.index = row.Id, .video_ms = 1001}};
	AssMeasurementService service(backend);
	service.MeasureBatch(file, options, samples, [] {});
	ASSERT_TRUE(samples[0].coverage.rect) << samples[0].status.reason;
	EXPECT_EQ(backend == Backend::Kasane ? 20 : 19, samples[0].coverage.rect->left);
	EXPECT_EQ(backend == Backend::Kasane ? 120 : 121, samples[0].coverage.rect->right);
	EXPECT_STREQ("inactive", samples[1].status.state);
	ASSERT_TRUE(samples[2].coverage.rect);
	EXPECT_EQ(samples[0].coverage.rect->top, samples[2].coverage.rect->top);
	std::vector<Sample> single{samples[0]};
	service.MeasureBatch(file, options, single, [] {});
	ASSERT_TRUE(single.front().coverage.rect);
	EXPECT_EQ(samples[0].coverage.rect->bottom, single.front().coverage.rect->bottom);
	int checks = 0;
	single.push_back({.index = row.Id, .video_ms = 1100});
	EXPECT_THROW(service.MeasureBatch(file, options, single, [&] {
		if (++checks == 3) throw std::runtime_error("cancelled");
	}), std::runtime_error);
	EXPECT_TRUE(single.front().coverage.rect);
	EXPECT_FALSE(single.back().coverage.rect);
	using namespace aegisub::ink;
	constexpr Canvas canvas{.width = 640, .height = 360};
	Meter meter({.play = canvas, .layout = canvas, .storage = canvas, .output = canvas, .backend = backend});
	AssStyle style;
	style.font = "Arial";
	style.fontsize = 32;
	auto plain = meter.MeasureInk(style, "Hg8");
#ifdef KASANE_CAP_EVENT_COVERAGE
	if (backend == Backend::Kasane) {
		// Compare the borrowed event mask with the compositor's independent full-frame output.
		auto& reference = file.Styles.front();
		reference.font = "Arial";
		reference.fontsize = 32;
		reference.outline_w = reference.shadow_w = 0;
		reference.UpdateData();
		row.Text = R"({\an5\pos(320,180)}Hg8)";
		std::vector<char> bytes;
		SerializeSubtitleInput(file, -1, nullptr, bytes);
		Session session(Load());
		auto const& api = session.api;
		kasane_config config{.size = sizeof(config), .font_policy = KASANE_SYSTEM_FONTS};
		kasane_parse_options parse{.size = sizeof(parse), .format = KASANE_FORMAT_ASS};
		ASSERT_EQ(KASANE_OK, session.Initialize(&config));
		ASSERT_EQ(KASANE_OK, api.read_memory(session.library, reinterpret_cast<uint8_t const *>(bytes.data()), bytes.size(), &parse, &session.track, nullptr));
		kasane_request request{.size = sizeof(request), .time_ns = 1500000000, .output_width = 640, .output_height = 360, .storage_width = 640, .storage_height = 360, .mode = KASANE_INDEPENDENT, .views = KASANE_VIEW_PIXELS};
		kasane_frame *frame = nullptr;
		auto status = api.render_frame(session.renderer, session.track, &request, &frame, nullptr);
		std::unique_ptr<kasane_frame, decltype(api.frame_release)> guard(frame, api.frame_release);
		ASSERT_EQ(KASANE_OK, status);
		std::vector<unsigned char> pixels(640 * 360 * 4);
		kasane_target target{.size = sizeof(target), .data = pixels.data(), .capacity = pixels.size(), .width = 640, .height = 360, .stride = 640 * 4};
		ASSERT_EQ(KASANE_OK, api.write_bgra(frame, &target));
		int left = 640, top = 360, right = 0, bottom = 0;
		for (int y = 0; y < 360; ++y)
			for (int x = 0; x < 640; ++x) {
				auto alpha = pixels[(640 * y + x) * 4 + 3];
				if (alpha >= 32) {
					left = std::min(left, x);
					top = std::min(top, y);
					right = std::max(right, x + 1);
					bottom = std::max(bottom, y + 1);
				}
				if (x >= plain.left && x < plain.left + plain.width && y >= plain.top && y < plain.top + plain.height)
					ASSERT_EQ(alpha, plain.coverage[(y - plain.top) * plain.width + x - plain.left]);
			}
		EXPECT_EQ(left, plain.left);
		EXPECT_EQ(top, plain.top);
		EXPECT_EQ(right - left, plain.width);
		EXPECT_EQ(bottom - top, plain.height);
	}
#endif
	auto env = aegisub::typesetting::MeasurementEnvironment(file, canvas, backend);
	auto screen = aegisub::typesetting::FitScreen(env, style, "Hg8", plain.width, plain.height, 100, 80);
	EXPECT_DOUBLE_EQ(screen.size, 32);
	EXPECT_DOUBLE_EQ(screen.scale, 100);
	EXPECT_DOUBLE_EQ(screen.x + plain.left + plain.width * .5 - 320, 100);
	EXPECT_DOUBLE_EQ(screen.y + plain.top + plain.height * .5 - 180, 80);
	style.underline = style.strikeout = true;
	style.angle = 90;
	style.primary.a = 255;
	style.outline_w = style.shadow_w = 8;
	auto decorated = meter.MeasureInk(style, "Hg8");
	EXPECT_EQ(plain.coverage, decorated.coverage);
	EXPECT_EQ(plain.left, decorated.left);
	EXPECT_EQ(plain.top, decorated.top);
	ASSERT_EQ(plain.width * plain.height, plain.coverage.size());
	auto sum = std::accumulate(plain.coverage.begin(), plain.coverage.end(), uint64_t{});
	EXPECT_DOUBLE_EQ(plain.area, sum / 255.);
	EXPECT_DOUBLE_EQ(plain.density, sum / (255. * plain.coverage.size()));
	EXPECT_THROW(meter.MeasureInk(style, " "), std::invalid_argument);
	auto oversized = style;
	oversized.fontsize = 500;
	EXPECT_THROW(meter.MeasureInk(oversized, "WWWWWW"), std::invalid_argument);
	if (backend == Backend::Kasane) {
		auto variant = style;
		variant.bold = variant.italic = true;
		EXPECT_GT(meter.MeasureInk(variant, "Hg8").area, 0);
		variant.encoding = 256;
		EXPECT_THROW(meter.MeasureInk(variant, "Hg8"), std::invalid_argument);
		env.external_fonts = true;
		EXPECT_THROW((Meter(env)), std::invalid_argument);
	}
	auto target = style;
	target.fontsize = 20;
	for (auto axis : {Axis::Width, Axis::Height}) {
		auto fit = meter.Solve(style, target, "H|M|E|A", "H|M|E|A", 1, axis);
		ASSERT_TRUE(fit.accepted);
		EXPECT_EQ(fit.reference, fit.height);
	}
	EXPECT_THROW(meter.MeasureInk(style, "字"), std::invalid_argument);
	target.font = "__Missing_test_face__";
	EXPECT_THROW(meter.MeasureInk(target, "H"), std::invalid_argument);
	if (backend == Backend::Kasane) EXPECT_EQ(had_libass, GetModuleHandleW(L"ass.dll"));
	RecordProperty("ass_loaded", GetModuleHandleW(L"ass.dll") != nullptr ? 1 : 0);
	RecordProperty("kasane_loaded", GetModuleHandleW(L"kasane.dll") != nullptr ? 1 : 0);
	RecordProperty("version", caps.version);
	RecordProperty("Arial32_Hg8", std::to_string(plain.width) + "x" + std::to_string(plain.height) + "@" + std::to_string(plain.left) + "," + std::to_string(plain.top));
}
TEST_P(MeasurementContract, StyleAndGlyphEdits) {
	using namespace aegisub::ass;
	auto backend = GetParam();
	if (!AssMeasurementService::Describe(backend).glyphs) GTEST_SKIP();
	AssFile file;
	file.LoadDefault();
	file.SetResolution(ScriptResolutionType::PlayRes, 640, 360);
	auto& style = file.Styles.front();
	style.font = "Arial";
	style.fontsize = 24;
	style.UpdateData();
	auto& row = file.Events.front();
	row.End = 2000;
	row.Text = R"({\fs40}A)";
	auto& dst = *new AssDialogue;
	dst.End = 2000;
	dst.Text = R"({\pos(80,90)\fs24}B)";
	file.Events.push_back(dst);
	MatchRequest request{.reference = row.Id, .targets = {dst.Id}, .fields = field::Size, .backend = backend};
	StyleMatchPreview preview(file, request);
	ASSERT_TRUE(preview.Publish(file, request, "match")) << preview.Report();
	EXPECT_EQ(dst.Text.get().npos, dst.Text.get().find("\\fs24"));
	request.targets.clear();
	SharedStyleMatch shared(file, request, 0);
	SharedStyleMatch::MeasurementSession session;
	shared.Measure(session);
	ASSERT_TRUE(shared.Masks()) << shared.Report();
	EXPECT_EQ(shared.Masks()->first.height, shared.Masks()->second.height);
	auto stale = request;
	stale.backend = backend == Backend::Kasane ? Backend::Libass : Backend::Kasane;
	EXPECT_THROW(shared.Preview(file, stale), std::invalid_argument);
	ASSERT_TRUE(shared.Publish(file, request, "match"));
	EXPECT_GT(style.fontsize, 24);
	auto replacement = style;
	replacement.font = "Calibri";
	replacement.fontsize = 20;
	auto fit = session.meter->Solve(style, replacement, "H|M|E", "H|M|E", 1);
	ASSERT_TRUE(fit.accepted);
	aegisub::typesetting::Source source(file, dst);
	auto glyph = source.Replace({.start = dst.Text.get().find('B'), .end = dst.Text.get().size(), .font = replacement.font, .size = fit.size, .sx = 100, .sy = 100}, {});
	EXPECT_NE(glyph.text.npos, glyph.text.find("\\fnCalibri"));
}
INSTANTIATE_TEST_SUITE_P(Backends, MeasurementContract, testing::Values(aegisub::measure::Backend::Libass, aegisub::measure::Backend::Kasane));
#endif

struct KasaneInspection : testing::Test {
	AssFile file;
	InspectionQuery query{};
	void SetUp() override {
		file.LoadDefault();
		file.SetResolution(ScriptResolutionType::PlayRes, 640, 360);
		auto& row = file.Events.front();
		row.Start = 1000;
		row.End = 2000;
		row.Text = R"({\an7\pos(20,10)\bord0\shad0\iclip(45,25,95,55)\p1}m 0 0 l 100 0 100 60 0 60)";
		query.id = row.Id;
		query.x = 30.0 / 640;
		query.y = 20.0 / 360;
	}
	Inspection run(int filter = -1, int ms = 1001) {
		std::vector<char> bytes;
		SerializeSubtitleInput(file, filter, nullptr, bytes);
		return AssMeasurementService::Inspect(file, filter, nullptr, bytes, ms, 640, 360, query, {});
	}
};
TEST_F(KasaneInspection, RejectsDifferentInput) {
	std::vector<char> bytes;
	SerializeSubtitleInput(file, -1, nullptr, bytes);
	file.SetScriptInfo("Title", "modified");
	EXPECT_EQ(InspectionError::Snapshot, AssMeasurementService::Inspect(file, -1, nullptr, bytes, 1001, 640, 360, query, {}).error);
}
TEST_F(KasaneInspection, MeasurementReportsRuntimeCapabilities) {
	using namespace aegisub::measure;
	Options options{.play_canvas = true, .logical = true, .runs = true};
	std::vector<Sample> samples{{.index = query.id, .video_ms = 1000}};
	AssMeasurementService(Backend::Kasane).MeasureBatch(file, options, samples, [] {});
	auto const& result = samples.front();
	ASSERT_TRUE(result.layout);
#ifdef WITH_KASANE
	auto api = Load();
	if (api) {
		if (!HasLayout(*api) || !api->event_at || !api->frame_info) {
			EXPECT_STREQ("unsupported", result.status.state);
			EXPECT_STREQ("layout_abi", result.layout->status.reason);
			return;
		}
		EXPECT_STREQ("ok", result.logical.status.state);
		ASSERT_STREQ("ok", result.layout->status.state) << result.layout->status.reason;
		ASSERT_EQ(1u, result.layout->runs.size());
		auto const& run = result.layout->runs.front();
		EXPECT_STREQ("drawing", run.content);
		ASSERT_FALSE(run.node.source_spans.empty());
		EXPECT_EQ(file.Events.front().Text.get().find("m 0 0"), run.node.source_spans.front().start);
#ifdef KASANE_CAP_EVENT_COVERAGE
		if (HasCoverage(*api)) {
			auto legacy = *api;
			legacy.size = 304;
			EXPECT_TRUE(HasLayout(legacy));
			EXPECT_FALSE(HasCoverage(legacy));
			legacy.size = 192;
			EXPECT_FALSE(HasLayout(legacy));
			ASSERT_TRUE(result.coverage.rect);
			EXPECT_EQ(20, result.coverage.rect->left);
			EXPECT_EQ(120, result.coverage.rect->right);
			return;
		}
#endif
		EXPECT_STREQ("unsupported", result.coverage.status.state);
		return;
	}
	EXPECT_STREQ("kasane_runtime", result.status.reason);
#else
	EXPECT_STREQ("kasane_not_built", result.status.reason);
#endif
	EXPECT_STREQ("unavailable", result.status.state);
	EXPECT_STREQ(result.status.reason, result.layout->status.reason);
}

TEST_F(KasaneInspection, ReportsUnavailableCapabilities) {
#ifdef WITH_KASANE
	auto api = Load();
	if (api && HasLayout(*api)) {
		query.mask = true;
#ifdef KASANE_CAP_EVENT_COVERAGE
		if (HasCoverage(*api)) {
			EXPECT_TRUE(HasEventSource(*api));
			EXPECT_TRUE(HasEffective(*api));
			return;
		}
#endif
		EXPECT_EQ(InspectionError::Coverage, run().error);
		return;
	}
#endif
	EXPECT_EQ(InspectionError::Layout, run().error);
}
#ifdef WITH_KASANE
TEST_F(KasaneInspection, MeasurementKeepsTrackCollisionsSeparateFromIsolation) {
	using namespace aegisub::measure;
	auto api = Load();
	if (!api || !HasLayout(*api)) GTEST_SKIP();
	auto& first = file.Events.front();
	first.Text = "ABC";
	auto *second = new AssDialogue(first);
	file.Events.push_back(*second);
	Options options{.play_canvas = true, .ink = true, .coverage = false, .runs = true};
	std::vector<Sample> track{{.index = first.Id, .video_ms = 1001}, {.index = second->Id, .video_ms = 1001}};
	auto isolated = track;
	AssMeasurementService(Backend::Kasane).MeasureBatch(file, options, track, [] {});
	options.isolated = true;
	AssMeasurementService(Backend::Kasane).MeasureBatch(file, options, isolated, [] {});
	ASSERT_TRUE(track[0].ink.rect && track[1].ink.rect && isolated[0].ink.rect && isolated[1].ink.rect);
	EXPECT_NE(track[0].ink.rect->top, track[1].ink.rect->top);
	EXPECT_EQ(isolated[0].ink.rect->top, isolated[1].ink.rect->top);
	for (auto const *result : {&track[0], &track[1], &isolated[0], &isolated[1]}) {
		ASSERT_TRUE(result->layout);
		ASSERT_EQ(1u, result->layout->runs.size()) << result->layout->status.reason;
		auto const& run = result->layout->runs.front();
		EXPECT_EQ(1u, run.line_index);
		ASSERT_TRUE(run.node.ink.rect);
		EXPECT_DOUBLE_EQ(result->ink.rect->top, run.node.ink.rect->top);
	}
}

TEST_F(KasaneInspection, LayoutUnitMayRepresentAWholeRunWithoutPixels) {
	auto runtime = Load();
	if (!runtime || !HasLayout(*runtime)) GTEST_SKIP() << "Requires Kasane layout";
	file.Styles.front().font = "Arial";
	file.Styles.front().UpdateData();
	file.Events.front().Text = R"({\k20}ka{\k30}ra)";
	std::vector<char> bytes;
	SerializeSubtitleInput(file, -1, nullptr, bytes);
	Session session(runtime);
	auto const& api = session.api;
	SCOPED_TRACE(testing::Message() << "Kasane ABI " << api.major << '.' << api.minor << " Windows x64, Arial, 640x360");
	kasane_config config{.size = sizeof(config), .font_policy = KASANE_SYSTEM_FONTS};
	kasane_parse_options parse{.size = sizeof(parse), .format = KASANE_FORMAT_ASS};
	ASSERT_EQ(KASANE_OK, session.Initialize(&config));
	ASSERT_EQ(KASANE_OK, api.read_memory(session.library, reinterpret_cast<uint8_t const *>(bytes.data()), bytes.size(), &parse, &session.track, nullptr));
	kasane_request request{.size = sizeof(request), .time_ns = 1100000000, .output_width = 640, .output_height = 360,
		.storage_width = 640, .storage_height = 360, .mode = KASANE_INDEPENDENT, .views = KASANE_VIEW_LAYOUT};
	kasane_frame *frame = nullptr;
	ASSERT_EQ(KASANE_OK, api.render_frame(session.renderer, session.track, &request, &frame, nullptr));
	std::unique_ptr<kasane_frame, decltype(api.frame_release)> guard(frame, api.frame_release);
	kasane_frame_info info{.size = sizeof(info)};
	ASSERT_EQ(KASANE_OK, api.frame_info(frame, &info));
	EXPECT_EQ(0u, info.views & KASANE_VIEW_PIXELS);
	kasane_node parent{.size = sizeof(parent)};
	ASSERT_EQ(KASANE_OK, api.event_layout(frame, 0, &parent));
	for (auto kind : {KASANE_NODE_LINE, KASANE_NODE_RUN, KASANE_NODE_UNIT}) {
		ASSERT_GT(parent.children.count, 0u);
		kasane_node child{.size = sizeof(child)};
		ASSERT_EQ(KASANE_OK, api.node_at(frame, kind, parent.children.first, &child));
		EXPECT_EQ(parent.index, child.parent);
		EXPECT_EQ(parent.children.first, child.index);
		EXPECT_EQ(0u, child.event_id);
		EXPECT_EQ(kind, child.kind);
		parent = child;
	}
	EXPECT_EQ(KASANE_MAP_RUN, parent.mapping);
	ASSERT_EQ(2u, parent.spans.count);
	for (uint32_t i = 0; i < 2; ++i) {
		kasane_span span{.size = sizeof(span)};
		ASSERT_EQ(KASANE_OK, api.span_at(frame, parent.spans.first + i, &span));
		EXPECT_EQ(6u + i, span.begin);
		EXPECT_EQ(7u + i, span.end);
	}
}

TEST_F(KasaneInspection, LayoutMapsEscapesAndTrimmedBytesAfterExtradataAndScalesMetrics) {
	using namespace aegisub::measure;
	auto api = Load();
	if (!api || !HasLayout(*api)) GTEST_SKIP() << "Requires Kasane layout";
	file.Styles.front().font = "Arial";
	file.Styles.front().UpdateData();
	auto& row = file.Events.front();
	row.ExtradataIds = std::vector<uint32_t>{17, 20};
	row.Text = R"({\an7\pos(10,20)}A\h中  \N  B{\b1}Yo)";
	Options o{.logical = true, .ink = true, .coverage = false, .runs = true,
		.output_width = 1280, .output_height = 540, .storage_width = 640, .storage_height = 360};
	std::vector<Sample> script{{.index = row.Id, .video_ms = 1000}, {.index = row.Id, .video_ms = 1500}, {.index = row.Id, .video_ms = 1999}};
	auto output = script;
	AssMeasurementService(Backend::Kasane).MeasureBatch(file, o, script, [] {});
	o.output = true;
	AssMeasurementService(Backend::Kasane).MeasureBatch(file, o, output, [] {});
	for (size_t i = 0; i < script.size(); ++i) {
		ASSERT_TRUE(script[i].layout && output[i].layout);
		auto const& layout = *script[i].layout;
		ASSERT_STREQ("ok", layout.status.state) << layout.status.reason;
		ASSERT_EQ(2u, layout.lines.size());
		ASSERT_EQ(3u, layout.runs.size());
		ASSERT_EQ(3u, output[i].layout->runs.size());
		auto const& spans = layout.lines[0].source_spans;
		ASSERT_EQ(6u, spans.size());
		EXPECT_EQ(row.Text.get().find('A'), spans[0].start);
		EXPECT_TRUE(spans[1].escape);
		EXPECT_EQ(2u, spans[1].length);
		EXPECT_EQ(3u, spans[2].length);
		EXPECT_TRUE(spans[3].trimmed && spans[4].trimmed);
		EXPECT_TRUE(spans[5].line_break && spans[5].escape);
		EXPECT_EQ(2u, layout.runs[1].line_index);
		EXPECT_STREQ("character", layout.runs[1].mapping);
		auto const& a = layout.runs[0].node;
		auto const& b = output[i].layout->runs[0].node;
		ASSERT_EQ(3u, a.source_spans.size());
		ASSERT_TRUE(a.metrics && b.metrics && a.ink.rect && b.ink.rect && a.logical.rect && b.logical.rect);
		EXPECT_DOUBLE_EQ(a.logical.rect->left * 2, b.logical.rect->left);
		EXPECT_DOUBLE_EQ(a.ink.rect->top * 1.5, b.ink.rect->top);
		EXPECT_DOUBLE_EQ(a.metrics->advance * 2, b.metrics->advance);
		EXPECT_DOUBLE_EQ(a.metrics->baseline * 1.5, b.metrics->baseline);
		EXPECT_DOUBLE_EQ(a.metrics->ascent * 1.5, b.metrics->ascent);
		EXPECT_DOUBLE_EQ(a.metrics->descent * 1.5, b.metrics->descent);
	}
}

TEST_F(KasaneInspection, LayoutDistinguishesGeneratedBackgroundAndRetainsBoxesOnSourceMismatch) {
	using namespace aegisub::measure;
	auto api = Load();
	if (!api || !HasLayout(*api)) GTEST_SKIP() << "Requires Kasane layout";
	file.Styles.front().borderstyle = 3;
	file.Styles.front().UpdateData();
	auto& row = file.Events.front();
	row.Text = "ABC";
	Options o{.play_canvas = true, .logical = true, .coverage = false, .runs = true};
	std::vector<Sample> samples{{.index = row.Id, .video_ms = 1000}};
	AssMeasurementService(Backend::Kasane).MeasureBatch(file, o, samples, [] {});
	auto const& s = samples.front();
	ASSERT_TRUE(s.layout);
	ASSERT_EQ(2u, s.layout->runs.size()) << s.layout->status.reason;
	EXPECT_STREQ("background", s.layout->runs[0].content);
	EXPECT_STREQ("generated", s.layout->runs[0].mapping);
	EXPECT_TRUE(s.layout->runs[0].node.source_spans.empty());
	EXPECT_STREQ("text", s.layout->runs[1].content);
	row.Text = "A\r\nBC"; // Serialization removes literal line endings.
	AssMeasurementService(Backend::Kasane).MeasureBatch(file, o, samples, [] {});
	ASSERT_TRUE(s.layout && s.logical.rect && s.line_bounds.size() == 1 && s.line_bounds.front().logical.rect);
	EXPECT_STREQ("ok", s.status.state);
	EXPECT_STREQ("source_mapping", s.layout->status.reason);
	EXPECT_TRUE(s.layout->runs.empty() && s.layout->lines.empty());
}

TEST_F(KasaneInspection, ContinuousKaraoke) {
	auto runtime = Load();
	if (!runtime) GTEST_SKIP();
	ass_cases::CheckSweep([&](std::string const& script, int ms) {
		Session session(runtime);
		auto const& api = session.api;
		kasane_config config{.size = sizeof(config), .font_policy = KASANE_SYSTEM_FONTS};
		kasane_parse_options options{.size = sizeof(options), .format = KASANE_FORMAT_ASS};
		kasane_request request{.size = sizeof(request), .time_ns = ms * 1000000LL, .output_width = 640, .output_height = 360, .storage_width = 640, .storage_height = 360, .mode = KASANE_INDEPENDENT, .views = KASANE_VIEW_PIXELS};
		kasane_frame *frame = nullptr;
		if (session.Initialize(&config) != KASANE_OK ||
			api.read_memory(session.library, reinterpret_cast<uint8_t const *>(script.data()), script.size(), &options, &session.track, nullptr) != KASANE_OK ||
			api.render_frame(session.renderer, session.track, &request, &frame, nullptr) != KASANE_OK) throw std::runtime_error("Kasane sweep frame failed");
		std::unique_ptr<kasane_frame, decltype(api.frame_release)> guard(frame, api.frame_release);
		std::vector<unsigned char> pixels(640 * 360 * 4);
		kasane_target target{.size = sizeof(target), .data = pixels.data(), .capacity = pixels.size(), .width = 640, .height = 360, .stride = 640 * 4};
		EXPECT_EQ(KASANE_OK, api.write_bgra(frame, &target));
		return pixels;
	});
}
TEST_F(KasaneInspection, MapsSerializedRowsAndExactTime) {
	auto api = Load();
	if (!api || !HasLayout(*api)) GTEST_SKIP();
	auto& row = file.Events.front();
	row.ExtradataIds = std::vector<uint32_t>{17};
	auto add = [&]() -> AssDialogue& {
		auto *line = new AssDialogue(row);
		file.Events.push_back(*line);
		return *line;
	};
	add().Comment = true;
	add().Start = 1500;
	auto& duplicate = add();
	query.id = duplicate.Id;
	auto all = run();
	ASSERT_EQ(InspectionError::None, all.error);
	EXPECT_EQ(2u, all.event);
	EXPECT_EQ(1u, all.lines);
	EXPECT_FALSE(all.alpha);
	auto single = run(1001);
	ASSERT_EQ(InspectionError::None, single.error);
	EXPECT_EQ(1u, single.event);
	EXPECT_TRUE(single.single_frame);
	EXPECT_NE(InspectionError::None, run(-1, 2000).error);
	query.id = row.Id;
	auto first = run();
	ASSERT_EQ(InspectionError::None, first.error);
	EXPECT_EQ(0u, first.event);
	auto& empty = add();
	empty.ExtradataIds = std::vector<uint32_t>{};
	empty.Text = "";
	// The editor snapshot retains empty Dialogue records in read order.
	auto& after = add();
	query.id = after.Id;
	auto mapped = run();
	ASSERT_EQ(InspectionError::None, mapped.error);
	EXPECT_EQ(4u, mapped.event);
	empty.Text = " \t ";
	auto after_blank = run();
	ASSERT_EQ(InspectionError::None, after_blank.error);
	EXPECT_EQ(mapped.event, after_blank.event);
	empty.Text = " ABC"; // Kasane trims the leading space, shifting source offsets.
	EXPECT_EQ(InspectionError::Mapping, run().error);
	empty.Text = "";
	empty.Start = 3000; // Kasane drops an inverted interval.
	EXPECT_EQ(InspectionError::Mapping, run().error);
	Options options{.play_canvas = true, .logical = true, .coverage = false};
	std::vector<Sample> samples{{.index = query.id, .video_ms = 1001}};
	AssMeasurementService(Backend::Kasane).MeasureBatch(file, options, samples, [] {});
	EXPECT_STREQ("render_failed", samples.front().status.state);
	EXPECT_STREQ("event_mapping", samples.front().status.reason);
}
#ifdef KASANE_CAP_EVENT_COVERAGE
TEST_F(KasaneInspection, MeasuresTrackWithSpaceOnlyDialogue) {
	if (!AssMeasurementService::Describe(Backend::Kasane).coverage) {
		GTEST_SKIP();
	}
	file.SetResolution(ScriptResolutionType::PlayRes, 320, 180);
	auto& first = file.Events.front();
	first.Start = 0;
	first.Text = R"({\an7\pos(20,10)}ABC)";
	auto *spaces = new AssDialogue(first);
	spaces->Text = "   ";
	file.Events.push_back(*spaces);

	AssMeasurementService service(Backend::Kasane);
	Options options{.play_canvas = true};
	std::vector<Sample> samples{{.index = first.Id, .video_ms = 1000}, {.index = spaces->Id, .video_ms = 1000}};
	service.MeasureBatch(file, options, samples, [] {});
	EXPECT_TRUE(samples[0].coverage.rect) << samples[0].status.reason;
	EXPECT_STREQ("empty", samples[1].coverage.status.state) << samples[1].status.reason;
	EXPECT_FALSE(samples[1].coverage.rect);

	options.isolated = true;
	std::vector<Sample> isolated{{.index = spaces->Id, .video_ms = 1000}};
	service.MeasureBatch(file, options, isolated, [] {});
	EXPECT_STREQ("empty", isolated.front().coverage.status.state) << isolated.front().status.reason;
}

TEST_F(KasaneInspection, ReadsSelectedSourceEvenUnderOpaqueEvent) {
	auto api = Load();
	if (!api || !HasCoverage(*api)) GTEST_SKIP();
	auto *upper = new AssDialogue(file.Events.front());
	upper->Layer = 1;
	file.Events.push_back(*upper);
	query.mask = true;
	using namespace aegisub::measure;
	Options options{.play_canvas = true};
	std::vector<Sample> samples{{.index = query.id, .video_ms = 1001}, {.index = upper->Id, .video_ms = 1001}};
	AssMeasurementService(Backend::Kasane).MeasureBatch(file, options, samples, [] {});
	ASSERT_TRUE(samples[0].coverage.rect && samples[1].coverage.rect);
	EXPECT_EQ(samples[0].coverage.rect->left, samples[1].coverage.rect->left);
	auto hit = run();
	ASSERT_EQ(InspectionError::None, hit.error);
	EXPECT_EQ(255, hit.alpha);
	EXPECT_EQ(4500u, hit.pixels);
	EXPECT_EQ(6000u, hit.mask.size());
	query.x = 60.0 / 640;
	query.y = 30.0 / 360;
	EXPECT_EQ(0, run().alpha);
	file.Events.front().Text = R"({\an7\pos(20,10)\bord0\shad0\alpha&H80&\p1}m 0 0 l 100 0 100 60 0 60)";
	query.threshold = 0;
	EXPECT_EQ(InspectionError::Coverage, run().error);
	query.threshold = 200;
	auto faint = run();
	ASSERT_EQ(InspectionError::None, faint.error);
	EXPECT_EQ(127, faint.alpha);
	EXPECT_EQ(0u, faint.pixels);
	EXPECT_FALSE(faint.mask.empty());
	file.Events.front().Text = R"({\alpha&HFF&}Hidden)";
	auto hidden = run();
	ASSERT_EQ(InspectionError::None, hidden.error);
	EXPECT_EQ(0, hidden.alpha);
	EXPECT_TRUE(hidden.mask.empty());
	query.x = 1;
	EXPECT_NE(InspectionError::None, run().error);
}
#endif
#endif
}
