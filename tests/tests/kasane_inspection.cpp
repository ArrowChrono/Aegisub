#include "../../src/kasane_inspection.h"
#include "../../src/kasane_runtime.h"
#include "../../src/ass_file.h"
#include "../../src/ass_dialogue.h"
#include "../../src/subtitles_provider_input.h"
#include <gtest/gtest.h>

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
