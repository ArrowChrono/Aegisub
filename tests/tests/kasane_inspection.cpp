#include "../../src/kasane_inspection.h"
#include "../../src/kasane_runtime.h"
#include "../../src/ass_file.h"
#include "../../src/ass_style.h"
#include "../../src/ass/measure.h"
#include "../../src/ass_dialogue.h"
#include "../../src/subtitles_provider_input.h"
#include <gtest/gtest.h>
#include "sweep_frames.h"

namespace {
using namespace aegisub::kasane;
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
		return Inspect(file, filter, nullptr, bytes, ms, 640, 360, query, {});
	}
};
TEST_F(KasaneInspection, RejectsDifferentInput) {
	std::vector<char> bytes;
	SerializeSubtitleInput(file, -1, nullptr, bytes);
	file.SetScriptInfo("Title", "modified");
	EXPECT_EQ(InspectionError::Snapshot, Inspect(file, -1, nullptr, bytes, 1001, 640, 360, query, {}).error);
}
TEST_F(KasaneInspection, MeasurementReportsRuntimeCapabilities) {
	using namespace aegisub::measure;
	Options options{.play_canvas = true, .logical = true, .runs = true};
	std::vector<Sample> samples{{.index = query.id, .video_ms = 1000}};
	Measure(file, options, samples, [] {});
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
	Measure(file, options, track, [] {});
	options.isolated = true;
	Measure(file, options, isolated, [] {});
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
	Measure(file, o, script, [] {});
	o.output = true;
	Measure(file, o, output, [] {});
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
	Measure(file, o, samples, [] {});
	auto const& s = samples.front();
	ASSERT_TRUE(s.layout);
	ASSERT_EQ(2u, s.layout->runs.size()) << s.layout->status.reason;
	EXPECT_STREQ("background", s.layout->runs[0].content);
	EXPECT_STREQ("generated", s.layout->runs[0].mapping);
	EXPECT_TRUE(s.layout->runs[0].node.source_spans.empty());
	EXPECT_STREQ("text", s.layout->runs[1].content);
	row.Text = "A\r\nBC"; // Serialization removes literal line endings.
	Measure(file, o, samples, [] {});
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
	empty.Start = 3000; // Kasane drops an inverted interval.
	EXPECT_EQ(InspectionError::Mapping, run().error);
}
#ifdef KASANE_CAP_EVENT_COVERAGE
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
	Measure(file, options, samples, [] {});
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
