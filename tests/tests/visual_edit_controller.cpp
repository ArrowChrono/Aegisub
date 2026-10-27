#include <main.h>

#include "../../src/visual_edit_controller.h"
#include "../../src/video_overlay_draw_context.h"
#include "../../src/visual_tool_drag_snapshot.h"

using namespace aegisub::visual_edit;

namespace {
class TransformOverlayRecorder final : public VideoOverlayDrawContext {
	public:
	std::vector<std::pair<Vector2D, Vector2D>> lines;
	void SetLineColour(agi::Color const&, float, int) override {}
	void SetFillColour(agi::Color const&, float) override {}
	void SetInvert() override {}
	void ClearInvert() override {}
	void DrawLine(Vector2D first, Vector2D second) override { lines.emplace_back(first, second); }
	void DrawLines(size_t, float const *, size_t) override {}
	void DrawLineStrip(Vector2D const *, size_t) override {}
	void DrawRectangle(Vector2D, Vector2D) override {}
	void DrawPolygon(Vector2D const *, size_t) override {}
	void DrawMultiPolygon(std::vector<float> const&, std::vector<int> const&, std::vector<int> const&, Vector2D, Vector2D, bool) override {}
	void DrawCircle(Vector2D, float) override {}
	void DrawTriangle(Vector2D, Vector2D, Vector2D) override {}
	VideoOverlayTextExtent MeasureText(std::string const&, VideoOverlayTextStyle const&) override { return {}; }
	void DrawText(std::string const&, int, int, VideoOverlayTextStyle const&) override {}
};

Line MakeLine(int id, int row, std::string text, Vector2D position) {
	Line line;
	line.id = id;
	line.row = row;
	line.text = std::move(text);
	line.position = position;
	line.first_frame = 0;
	line.last_frame = 100;
	line.clip = {.first = {0, 0}, .second = {639, 479}, .inverse = false};
	return line;
}
Viewport Canvas() { return {.video_position = {0, 0}, .video_size = {640, 480}, .script_size = {640, 480}}; }
PointerInput Input(PointerPhase phase, Vector2D point, bool down = false, bool control = false, bool alt = false, bool shift = false) {
	return {.phase = phase, .position = point, .left_down = down, .shift = shift, .control = control, .alt = alt};
}
}

TEST(visual_edit_controller, simultaneous_move_endpoints_are_serialized_after_all_positions_and_times_change) {
	auto line = MakeLine(7, 0, "{\\move(20,30,100,120,0,100)}A", {20, 30});
	line.move = Move{.start = {20, 30}, .end = {100, 120}, .start_ms = 0, .end_ms = 100};
	Controller controller(Mode::Drag);
	controller.Reset({line}, {7}, 7, {.number = 12, .time_ms = 500}, Canvas());
	controller.Pointer(Input(PointerPhase::Press, {100, 120}, true, true));
	controller.Pointer(Input(PointerPhase::Release, {100, 120}, false, true));
	controller.Pointer(Input(PointerPhase::Press, {20, 30}, true));
	controller.Pointer(Input(PointerPhase::Move, {30, 50}, true));
	ASSERT_EQ(1u, controller.IncrementalChanges().size());
	EXPECT_EQ("{\\move(30,50,110,140,500,600)}A", controller.IncrementalChanges()[0].text);
	EXPECT_EQ(line.text, controller.DraftChanges()[0].original_text);
	controller.Pointer(Input(PointerPhase::Release, {40, 60}));
	EXPECT_EQ("{\\move(40,60,120,150,500,600)}A", controller.DraftChanges()[0].text);
	EXPECT_FALSE(controller.IsInteracting());
}

TEST(visual_edit_controller, clip_hold_preserves_each_selected_inverse_mode_and_clamps_only_creation) {
	auto first = MakeLine(1, 0, "{\\clip(0,0,639,479)}A", {40, 40});
	auto second = MakeLine(2, 1, "{\\iclip(0,0,639,479)}B", {80, 80});
	second.clip.inverse = true;
	Controller controller(Mode::RectClip);
	controller.Reset({first, second}, {1, 2}, 1, {.number = 12, .time_ms = 500}, Canvas());
	controller.Pointer(Input(PointerPhase::Press, {30, 40}, true, false, true));
	controller.Pointer(Input(PointerPhase::Release, {700, 500}, false, false, true));
	ASSERT_EQ(2u, controller.DraftChanges().size());
	EXPECT_EQ("{\\clip(30,40,640,480)}A", controller.DraftChanges()[0].text);
	EXPECT_EQ("{\\iclip(30,40,640,480)}B", controller.DraftChanges()[1].text);
	controller.Pointer(Input(PointerPhase::Press, {640, 480}, true));
	controller.Pointer(Input(PointerPhase::Release, {700, 550}));
	EXPECT_EQ("{\\clip(30,40,700,550)}A", controller.DraftChanges()[0].text);
	EXPECT_EQ("{\\iclip(30,40,700,550)}B", controller.DraftChanges()[1].text);
}

TEST(visual_edit_controller, new_clip_without_alt_narrows_selection_but_dragging_corner_does_not) {
	auto first = MakeLine(1, 0, "A", {40, 40});
	auto second = MakeLine(2, 1, "B", {80, 80});
	Controller controller(Mode::RectClip);
	controller.Reset({first, second}, {1, 2}, 2, {.number = 12, .time_ms = 500}, Canvas());
	auto result = controller.Pointer(Input(PointerPhase::Press, {30, 40}, true));
	EXPECT_TRUE(result.selection_changed);
	EXPECT_EQ((std::set<int>{2}), controller.SelectedLines());
	controller.Pointer(Input(PointerPhase::Release, {100, 120}));
	ASSERT_EQ(1u, controller.DraftChanges().size());
	EXPECT_EQ(2, controller.DraftChanges()[0].id);
	EXPECT_EQ("{\\clip(30,40,100,120)}B", controller.DraftChanges()[0].text);
}

TEST(visual_edit_controller, clip_hold_uses_parsed_inverse_mode_not_literal_body_text) {
	auto line = MakeLine(1, 0, "{\\clip(0,0,639,479)}literal \\iclip text", {40, 40});
	Controller controller(Mode::RectClip);
	controller.Reset({line}, {1}, 1, {.number = 12, .time_ms = 500}, Canvas());
	controller.Pointer(Input(PointerPhase::Press, {30, 40}, true));
	controller.Pointer(Input(PointerPhase::Release, {100, 120}));
	ASSERT_EQ(1u, controller.DraftChanges().size());
	EXPECT_EQ("{\\clip(30,40,100,120)}literal \\iclip text", controller.DraftChanges()[0].text);
}

TEST(visual_edit_controller, double_click_restores_pre_click_selection_and_translates_invisible_move_and_origin) {
	auto first = MakeLine(1, 0, "{\\pos(20,30)\\org(10,10)}A", {20, 30});
	first.origin = Vector2D(10, 10);
	auto second = MakeLine(2, 1, "{\\move(100,120,140,160)\\org(90,100)}B", {100, 120});
	second.move = Move{.start = {100, 120}, .end = {140, 160}, .start_ms = 0, .end_ms = 0};
	second.origin = Vector2D(90, 100);
	second.first_frame = 80;
	Controller controller(Mode::Drag);
	controller.Reset({first, second}, {1, 2}, 1, {.number = 12, .time_ms = 500}, Canvas());
	controller.Pointer(Input(PointerPhase::Press, {200, 200}, true));
	controller.Pointer(Input(PointerPhase::Release, {200, 200}));
	EXPECT_EQ((std::set<int>{1}), controller.SelectedLines());
	controller.Pointer(Input(PointerPhase::DoubleClick, {50, 70}));
	EXPECT_EQ((std::set<int>{1, 2}), controller.SelectedLines());
	ASSERT_EQ(2u, controller.DraftChanges().size());
	EXPECT_EQ("{\\pos(50,70)\\org(40,50)}A", controller.DraftChanges()[0].text);
	EXPECT_EQ("{\\move(130,160,170,200)\\org(120,140)}B", controller.DraftChanges()[1].text);
}

TEST(visual_edit_controller, double_click_normalizes_conflicting_position_tags_before_next_drag) {
	auto line = MakeLine(1, 0, R"({\pos(80,60)\move(10,20,30,40)}A)", {80, 60});
	line.move = Move{.start = {10, 20}, .end = {30, 40}, .start_ms = 0, .end_ms = 0};
	Controller controller(Mode::Drag);
	controller.Reset({line}, {1}, 1, {.number = 0, .time_ms = 0}, Canvas());
	controller.Pointer(Input(PointerPhase::Press, {160, 100}, true));
	controller.Pointer(Input(PointerPhase::Release, {160, 100}));
	controller.Pointer(Input(PointerPhase::DoubleClick, {160, 100}));
	ASSERT_EQ(1u, controller.DraftChanges().size());
	EXPECT_EQ(R"({\move(90,60,110,80)}A)", controller.DraftChanges()[0].text);
	auto snapshot = std::dynamic_pointer_cast<VisualToolDragSnapshot const>(controller.CaptureSnapshot(std::make_shared<VisualToolRenderContext>(), {}));
	ASSERT_TRUE(snapshot);
	ASSERT_EQ(2u, snapshot->features.size());
	EXPECT_EQ(Vector2D(90, 60), snapshot->features[0].pos);
	EXPECT_EQ(Vector2D(110, 80), snapshot->features[1].pos);
	auto hit = snapshot->HitTest({90, 60});
	ASSERT_TRUE(hit);
	EXPECT_EQ(std::optional<int>(1), hit->line_id);
	EXPECT_EQ(DRAG_BIG_SQUARE, hit->type);
	EXPECT_FALSE(snapshot->HitTest({160, 100}));
	controller.AcceptChanges();
	auto begin = controller.Pointer(Input(PointerPhase::Press, {90, 60}, true), snapshot.get());
	EXPECT_TRUE(begin.interaction_began);
	controller.Pointer(Input(PointerPhase::Release, {100, 70}), snapshot.get());
	ASSERT_EQ(1u, controller.DraftChanges().size());
	EXPECT_EQ(R"({\move(90,60,110,80)}A)", controller.DraftChanges()[0].original_text);
	EXPECT_EQ(R"({\move(100,70,110,80,0,0)}A)", controller.DraftChanges()[0].text);
}

TEST(visual_edit_controller, capture_loss_keeps_draft_and_shift_constrains_script_delta_through_viewport) {
	auto line = MakeLine(1, 0, "{\\pos(20,30)}A", {20, 30});
	Controller controller(Mode::Drag);
	controller.Reset({line}, {1}, 1, {.number = 12, .time_ms = 500}, {.video_position = {10, 20}, .video_size = {1280, 960}, .script_size = {640, 480}});
	controller.Pointer(Input(PointerPhase::Press, {50, 80}, true));
	controller.Pointer(Input(PointerPhase::Move, {90, 100}, true, false, false, true));
	auto result = controller.FinishInteraction();
	EXPECT_TRUE(result.interaction_ended);
	EXPECT_EQ(CaptureAction::Release, result.capture);
	ASSERT_EQ(1u, controller.DraftChanges().size());
	EXPECT_EQ("{\\pos(40,30)}A", controller.DraftChanges()[0].text);
	EXPECT_FALSE(controller.IsInteracting());
}

TEST(visual_edit_controller, snapshot_miss_never_hits_unpresented_live_geometry) {
	auto line = MakeLine(1, 0, "{\\pos(20,30)}A", {20, 30});
	Controller controller(Mode::Drag);
	controller.Reset({line}, {1}, 1, {.number = 12, .time_ms = 500}, Canvas());
	auto snapshot = controller.CaptureSnapshot(std::make_shared<VisualToolRenderContext>(), {});
	controller.Pointer(Input(PointerPhase::Press, {20, 30}, true));
	controller.Pointer(Input(PointerPhase::Release, {200, 200}));
	controller.Pointer(Input(PointerPhase::Press, {200, 200}, true), snapshot.get());
	EXPECT_FALSE(controller.IsInteracting());
	controller.Pointer(Input(PointerPhase::Move, {250, 250}, true), snapshot.get());
	ASSERT_EQ(1u, controller.DraftChanges().size());
	EXPECT_EQ("{\\pos(200,200)}A", controller.DraftChanges()[0].text);
}

TEST(visual_edit_controller, toggle_uses_per_line_frame_times_and_keeps_unrelated_override_blocks) {
	auto first = MakeLine(1, 0, R"({\pos(20,30)\b1}A{\pos(8,9)})", {20, 30});
	first.position_to_move_start_ms = -5;
	first.position_to_move_end_ms = 36;
	auto second = MakeLine(2, 1, "{\\move(100,120,140,160,10,90)}B", {100, 120});
	second.move = Move{.start = {100, 120}, .end = {140, 160}, .start_ms = 10, .end_ms = 90};
	Controller controller(Mode::Drag);
	controller.Reset({first, second}, {1, 2}, 1, {.number = 12, .time_ms = 500}, Canvas());
	controller.ToggleMovePosition();
	ASSERT_EQ(2u, controller.DraftChanges().size());
	EXPECT_EQ("{\\b1\\move(20,30,20,30,-5,36)}A{\\pos(8,9)}", controller.DraftChanges()[0].text);
	EXPECT_EQ("{\\pos(100,120)}B", controller.DraftChanges()[1].text);
}

TEST(visual_edit_controller, toggle_preserves_position_precedence_from_retained_later_override_block) {
	auto line = MakeLine(1, 0, R"({\pos(20,30)\b1}A{\pos(8,9)})", {20, 30});
	line.position_to_move_start_ms = -5;
	line.position_to_move_end_ms = 36;
	Controller controller(Mode::Drag);
	controller.Reset({line}, {1}, 1, {.number = 0, .time_ms = 0}, Canvas());
	controller.ToggleMovePosition();
	ASSERT_EQ(1u, controller.DraftChanges().size());
	EXPECT_EQ(R"({\b1\move(20,30,20,30,-5,36)}A{\pos(8,9)})", controller.DraftChanges()[0].text);
	EXPECT_TRUE(controller.ActiveLineHasMove());
	auto snapshot = std::dynamic_pointer_cast<VisualToolDragSnapshot const>(controller.CaptureSnapshot(std::make_shared<VisualToolRenderContext>(), {}));
	ASSERT_TRUE(snapshot);
	ASSERT_EQ(2u, snapshot->features.size());
	EXPECT_EQ(Vector2D(8, 9), snapshot->features[0].pos);
	EXPECT_EQ(Vector2D(20, 30), snapshot->features[1].pos);
	auto hit = snapshot->HitTest({8, 9});
	ASSERT_TRUE(hit);
	EXPECT_EQ(std::optional<int>(1), hit->line_id);
	EXPECT_EQ(DRAG_BIG_SQUARE, hit->type);
}

TEST(visual_edit_controller, prepared_press_allows_selection_autoseek_before_capture_and_move_time_anchor) {
	auto first = MakeLine(1, 0, "{\\pos(20,30)}A", {20, 30});
	auto second = MakeLine(2, 1, "{\\move(100,120,200,220,10,210)}B", {100, 120});
	second.start_ms = 400;
	second.first_frame = 10;
	second.move = Move{.start = {100, 120}, .end = {200, 220}, .start_ms = 10, .end_ms = 210};
	Controller controller(Mode::Drag);
	controller.Reset({first, second}, {1}, 1, {.number = 25, .time_ms = 1000}, Canvas());
	auto select = controller.Pointer(Input(PointerPhase::Press, {100, 120}, true), nullptr, true);
	EXPECT_TRUE(select.selection_changed);
	EXPECT_FALSE(select.interaction_began);
	EXPECT_EQ(CaptureAction::None, select.capture);
	EXPECT_FALSE(controller.IsInteracting());
	EXPECT_EQ(std::optional<int>(2), controller.ActiveLine());
	controller.SetFrame({.number = 10, .time_ms = 400});
	auto begin = controller.BeginPreparedPress();
	EXPECT_TRUE(begin.interaction_began);
	EXPECT_EQ(CaptureAction::Capture, begin.capture);
	EXPECT_TRUE(controller.IsInteracting());
	controller.Pointer(Input(PointerPhase::Move, {110, 140}, true));
	auto end = controller.Pointer(Input(PointerPhase::Release, {120, 150}));
	EXPECT_TRUE(end.interaction_ended);
	EXPECT_EQ(CaptureAction::Release, end.capture);
	EXPECT_FALSE(controller.IsInteracting());
	ASSERT_EQ(1u, controller.DraftChanges().size());
	EXPECT_EQ("{\\move(120,150,200,220,0,210)}B", controller.DraftChanges()[0].text);
}

TEST(visual_edit_controller, clip_corner_multiselection_survives_seek_within_active_line) {
	auto line = MakeLine(1, 0, "{\\clip(0,0,639,479)}A", {20, 30});
	Controller controller(Mode::RectClip);
	controller.Reset({line}, {1}, 1, {.number = 12, .time_ms = 500}, Canvas());
	controller.Pointer(Input(PointerPhase::Press, {0, 0}, true));
	controller.Pointer(Input(PointerPhase::Release, {0, 0}));
	controller.Pointer(Input(PointerPhase::Press, {639, 479}, true, true));
	controller.Pointer(Input(PointerPhase::Release, {639, 479}, false, true));
	controller.SetFrame({.number = 13, .time_ms = 540});
	controller.Pointer(Input(PointerPhase::Press, {0, 0}, true));
	controller.Pointer(Input(PointerPhase::Release, {10, 20}));
	ASSERT_EQ(1u, controller.DraftChanges().size());
	EXPECT_EQ("{\\clip(10,20,649,499)}A", controller.DraftChanges()[0].text);
}

TEST(visual_edit_controller, incremental_line_update_preserves_other_selection_and_refreshes_geometry_and_timing) {
	auto first = MakeLine(1, 0, "{\\pos(20,30)}A", {20, 30});
	auto second = MakeLine(2, 1, "{\\pos(80,80)}B", {80, 80});
	Controller controller(Mode::Drag);
	controller.Reset({first, second}, {1, 2}, 1, {.number = 12, .time_ms = 500}, Canvas());
	second.text = "{\\pos(90,90)\\b1}B";
	second.position = {90, 90};
	second.first_frame = 30;
	controller.UpdateLines(std::span(&second, 1));
	auto hidden = controller.CaptureSnapshot(std::make_shared<VisualToolRenderContext>(), {});
	EXPECT_FALSE(hidden->HitTest({90, 90}));
	controller.SetFrame({.number = 30, .time_ms = 1200});
	auto visible = controller.CaptureSnapshot(std::make_shared<VisualToolRenderContext>(), {});
	ASSERT_TRUE(visible->HitTest({90, 90}));
	EXPECT_EQ(std::optional<int>(2), visible->HitTest({90, 90})->line_id);
	controller.Pointer(Input(PointerPhase::Press, {20, 30}, true));
	controller.Pointer(Input(PointerPhase::Release, {30, 50}));
	ASSERT_EQ(2u, controller.DraftChanges().size());
	EXPECT_EQ("{\\pos(30,50)}A", controller.DraftChanges()[0].text);
	EXPECT_EQ(second.text, controller.DraftChanges()[1].original_text);
	EXPECT_EQ("{\\b1\\pos(100,110)}B", controller.DraftChanges()[1].text);
}

TEST(visual_edit_controller, optional_override_planner_rejects_entire_batch_and_restores_last_valid_features) {
	auto first = MakeLine(1, 0, R"({\pos(20,30)\org(10,10)}A)", {20, 30});
	first.origin = Vector2D(10, 10);
	auto second = MakeLine(2, 1, R"({\pos(100,120)}B)", {100, 120});
	Controller controller(Mode::Drag);
	controller.Reset({first, second}, {1, 2}, 1, {.number = 12, .time_ms = 500}, Canvas());
	int calls = 0;
	OverridePlanner planner = [&](std::span<OverrideEdit const> edits) -> std::optional<std::vector<VisualTextEdit>> {
		EXPECT_EQ(2u, edits.size());
		for (auto const& edit : edits) {
			EXPECT_EQ(OverrideIntent::Translation, edit.intent);
			EXPECT_EQ("\\pos", edit.tag);
		}
		if (++calls > 1)
			return std::nullopt;
		EXPECT_EQ(Vector2D(10, 20), edits[0].translation);
		return std::vector<VisualTextEdit>{
			{.id = 1, .row = 0, .original_text = first.text, .text = R"({\pos(30,50)\org(20,30)}A)"},
			{.id = 2, .row = 1, .original_text = second.text, .text = R"({\pos(110,140)}B)"}};
	};
	controller.Pointer(Input(PointerPhase::Press, {20, 30}, true), nullptr, false, planner);
	controller.Pointer(Input(PointerPhase::Move, {30, 50}, true), nullptr, false, planner);
	ASSERT_EQ(2u, controller.DraftChanges().size());
	EXPECT_EQ(R"({\pos(30,50)\org(20,30)}A)", controller.DraftChanges()[0].text);
	controller.Pointer(Input(PointerPhase::Move, {60, 80}, true), nullptr, false, planner);
	EXPECT_TRUE(controller.IsInteracting());
	EXPECT_TRUE(controller.IncrementalChanges().empty());
	ASSERT_EQ(2u, controller.DraftChanges().size());
	EXPECT_EQ(R"({\pos(30,50)\org(20,30)}A)", controller.DraftChanges()[0].text);
	EXPECT_EQ(R"({\pos(110,140)}B)", controller.DraftChanges()[1].text);
	auto snapshot = std::dynamic_pointer_cast<VisualToolDragSnapshot const>(controller.CaptureSnapshot({}, {}));
	ASSERT_TRUE(snapshot);
	ASSERT_EQ(3u, snapshot->features.size());
	EXPECT_EQ(Vector2D(30, 50), snapshot->features[0].pos);
	EXPECT_EQ(Vector2D(20, 30), snapshot->features[1].pos);
	EXPECT_EQ(Vector2D(110, 140), snapshot->features[2].pos);
	controller.Pointer(Input(PointerPhase::Release, {60, 80}), nullptr, false, planner);
	EXPECT_FALSE(controller.IsInteracting());
	EXPECT_TRUE(controller.IncrementalChanges().empty());
	EXPECT_EQ(3, calls);
}

TEST(visual_edit_controller, planned_double_click_includes_invisible_rows_and_keeps_source_on_rejection) {
	auto first = MakeLine(1, 0, R"({\pos(20,30)}A)", {20, 30});
	auto second = MakeLine(2, 1, R"({\move(100,120,140,160,10,90)\org(90,100)}B)", {100, 120});
	second.move = Move{.start = {100, 120}, .end = {140, 160}, .start_ms = 10, .end_ms = 90};
	second.origin = Vector2D(90, 100);
	second.first_frame = 80;
	Controller controller(Mode::Drag);
	controller.Reset({first, second}, {1, 2}, 1, {.number = 12, .time_ms = 500}, Canvas());
	bool accept = false;
	OverridePlanner planner = [&](std::span<OverrideEdit const> edits) -> std::optional<std::vector<VisualTextEdit>> {
		EXPECT_EQ(3u, edits.size());
		for (auto const& edit : edits) {
			EXPECT_EQ(OverrideIntent::Translation, edit.intent);
			EXPECT_EQ(Vector2D(30, 40), edit.translation);
		}
		if (!accept)
			return std::nullopt;
		return std::vector<VisualTextEdit>{
			{.id = 1, .row = 0, .original_text = first.text, .text = R"({\pos(50,70)}A)"},
			{.id = 2, .row = 1, .original_text = second.text, .text = R"({\move(130,160,170,200,10,90)\org(120,140)}B)"}};
	};
	controller.Pointer(Input(PointerPhase::Press, {200, 200}, true));
	controller.Pointer(Input(PointerPhase::Release, {200, 200}));
	controller.Pointer(Input(PointerPhase::DoubleClick, {50, 70}), nullptr, false, planner);
	EXPECT_TRUE(controller.DraftChanges().empty());
	auto rejected = std::dynamic_pointer_cast<VisualToolDragSnapshot const>(controller.CaptureSnapshot({}, {}));
	ASSERT_TRUE(rejected);
	ASSERT_EQ(1u, rejected->features.size());
	EXPECT_EQ(Vector2D(20, 30), rejected->features[0].pos);
	accept = true;
	controller.Pointer(Input(PointerPhase::Press, {200, 200}, true));
	controller.Pointer(Input(PointerPhase::Release, {200, 200}));
	controller.Pointer(Input(PointerPhase::DoubleClick, {50, 70}), nullptr, false, planner);
	ASSERT_EQ(2u, controller.DraftChanges().size());
	EXPECT_EQ(first.text, controller.DraftChanges()[0].original_text);
	EXPECT_EQ(R"({\pos(50,70)}A)", controller.DraftChanges()[0].text);
	EXPECT_EQ(second.text, controller.DraftChanges()[1].original_text);
	EXPECT_EQ(R"({\move(130,160,170,200,10,90)\org(120,140)}B)", controller.DraftChanges()[1].text);
}

TEST(visual_edit_controller, prepared_press_can_preserve_times_for_all_selected_move_rows) {
	auto first = MakeLine(1, 0, R"({\move(20,30,60,70,10,100)}A)", {20, 30});
	first.move = Move{.start = {20, 30}, .end = {60, 70}, .start_ms = 10, .end_ms = 100};
	auto second = MakeLine(2, 1, R"({\move(100,120,160,170,40,140)\clip(0,0,20,20)}B)", {100, 120});
	second.move = Move{.start = {100, 120}, .end = {160, 170}, .start_ms = 40, .end_ms = 140};
	Controller controller(Mode::Drag);
	controller.Reset({first, second}, {1, 2}, 1, {.number = 12, .time_ms = 500}, Canvas());
	controller.Pointer(Input(PointerPhase::Press, {20, 30}, true), nullptr, true);
	EXPECT_EQ((std::vector<int>{1, 2}), controller.SelectedMoveLines());
	controller.BeginPreparedPress(true);
	controller.Pointer(Input(PointerPhase::Release, {30, 50}));
	ASSERT_EQ(2u, controller.DraftChanges().size());
	EXPECT_EQ(R"({\move(30,50,60,70,10,100)}A)", controller.DraftChanges()[0].text);
	EXPECT_EQ(R"({\clip(0,0,20,20)\move(110,140,160,170,40,140)}B)", controller.DraftChanges()[1].text);
}

TEST(visual_edit_controller, rotate_z_uses_active_angle_for_selection_and_replaces_legacy_alias) {
	auto first = MakeLine(1, 0, R"({\fr30\org(100,100)}日本語)", {140, 140});
	first.origin = Vector2D(100, 100);
	first.rotation_z = 30;
	auto second = MakeLine(2, 1, R"({\frz75\b1}العربية)", {200, 200});
	second.rotation_z = 75;
	Controller controller(Mode::RotateZ);
	controller.Reset({first, second}, {1, 2}, 1, {}, Canvas());
	auto snapshot = controller.CaptureSnapshot(std::make_shared<VisualToolRenderContext>(), {});
	ASSERT_TRUE(snapshot);
	EXPECT_TRUE(controller.Pointer(Input(PointerPhase::Press, {200, 100}, true), snapshot.get()).interaction_began);
	controller.Pointer(Input(PointerPhase::Move, {100, 0}, true), snapshot.get());
	ASSERT_EQ(2u, controller.DraftChanges().size());
	EXPECT_EQ(R"({\org(100,100)\frz120}日本語)", controller.DraftChanges()[0].text);
	EXPECT_EQ(R"({\b1\frz120}العربية)", controller.DraftChanges()[1].text);
	EXPECT_EQ(first.text, controller.DraftChanges()[0].original_text);
	auto result = controller.FinishInteraction();
	EXPECT_TRUE(result.interaction_ended);
	EXPECT_EQ(CaptureAction::Release, result.capture);
	controller.AcceptChanges();
	EXPECT_TRUE(controller.DraftChanges().empty());
	EXPECT_FALSE(controller.Pointer(Input(PointerPhase::Release, {100, 0})).interaction_ended);
}

TEST(visual_edit_controller, rotate_origin_uses_each_lines_fallback_and_anisotropic_viewport) {
	auto first = MakeLine(1, 0, R"({\org(100,100)\frz20}A)", {150, 150});
	first.origin = Vector2D(100, 100);
	auto second = MakeLine(2, 1, R"({\pos(200,150)}B)", {200, 150});
	Controller controller(Mode::RotateZ);
	controller.Reset({first, second}, {1, 2}, 1, {}, {.video_position = {10, 20}, .video_size = {1280, 480}, .script_size = {640, 480}});
	auto snapshot = controller.CaptureSnapshot(std::make_shared<VisualToolRenderContext>(), {});
	ASSERT_TRUE(snapshot);
	ASSERT_TRUE(snapshot->HitTest({210, 120}));
	controller.Pointer(Input(PointerPhase::Press, {210, 120}, true), snapshot.get());
	controller.Pointer(Input(PointerPhase::Release, {250, 150}), snapshot.get());
	ASSERT_EQ(2u, controller.DraftChanges().size());
	EXPECT_EQ(R"({\frz20\org(120,130)}A)", controller.DraftChanges()[0].text);
	EXPECT_EQ(R"({\pos(200,150)\org(220,180)}B)", controller.DraftChanges()[1].text);
	EXPECT_EQ((std::set<int>{1, 2}), controller.SelectedLines());
}

TEST(visual_edit_controller, scale_preserves_selection_and_uses_display_delta_with_snap_and_ratio) {
	auto first = MakeLine(1, 0, R"({\fscx150\fscy80\pos(100,100)}A)", {100, 100});
	first.scale = {150, 80};
	auto second = MakeLine(2, 1, R"({\b1}B)", {300, 300});
	Controller controller(Mode::Scale);
	controller.Reset({first, second}, {1, 2}, 1, {}, {.video_position = {10, 20}, .video_size = {1280, 960}, .script_size = {640, 480}});
	controller.Pointer(Input(PointerPhase::Press, {400, 400}, true));
	controller.Pointer(Input(PointerPhase::Move, {440, 380}, true, true));
	ASSERT_EQ(2u, controller.DraftChanges().size());
	EXPECT_EQ(R"({\pos(100,100)\fscx200\fscy100}A)", controller.DraftChanges()[0].text);
	EXPECT_EQ(R"({\b1\fscx200\fscy100}B)", controller.DraftChanges()[1].text);
	controller.Pointer(Input(PointerPhase::Release, {440, 380}, false, false, true));
	ASSERT_EQ(2u, controller.DraftChanges().size());
	EXPECT_EQ(R"({\pos(100,100)\fscx200\fscy106}A)", controller.DraftChanges()[0].text);
	EXPECT_EQ((std::set<int>{1, 2}), controller.SelectedLines());
}

TEST(visual_edit_controller, transform_empty_interactions_and_invisible_active_lines_do_not_edit) {
	for (auto mode : {Mode::RotateZ, Mode::Scale}) {
		auto line = MakeLine(1, 0, R"({\pos(100,100)\frz30\fscx150}A)", {100, 100});
		Controller controller(mode);
		controller.Reset({line}, {1}, 1, {}, Canvas());
		controller.Pointer(Input(PointerPhase::Press, {200, 200}, true));
		controller.Pointer(Input(PointerPhase::Release, {200, 200}));
		EXPECT_TRUE(controller.DraftChanges().empty());
		controller.SetFrame({.number = 101});
		EXPECT_FALSE(controller.CaptureSnapshot(std::make_shared<VisualToolRenderContext>(), {}));
		EXPECT_FALSE(controller.Pointer(Input(PointerPhase::Press, {200, 200}, true)).interaction_began);
	}
}

TEST(visual_edit_controller, transform_active_outside_selection_tracks_preview_without_editing_active) {
	for (auto mode : {Mode::RotateZ, Mode::Scale}) {
		auto active = MakeLine(1, 0, R"({\pos(200,200)\frz30\fscx120\fscy80}Active)", {200, 200});
		active.rotation_z = mode == Mode::RotateZ ? 30 : 0;
		active.scale = mode == Mode::Scale ? Vector2D(120, 80) : Vector2D(100, 100);
		auto selected = MakeLine(2, 1, R"({\b1}Selected)", {300, 300});
		Controller controller(mode);
		controller.Reset({active, selected}, {2}, 1, {}, Canvas());
		auto context = std::make_shared<VisualToolRenderContext>();
		auto before = controller.CaptureSnapshot(context, {});
		controller.Pointer(Input(PointerPhase::Press, {300, 200}, true), before.get());
		controller.Pointer(Input(PointerPhase::Move, mode == Mode::RotateZ ? Vector2D(200, 100) : Vector2D(340, 180), true), before.get());
		ASSERT_EQ(1u, controller.DraftChanges().size());
		EXPECT_EQ(2, controller.DraftChanges()[0].id);
		EXPECT_EQ(std::optional<int>(1), controller.ActiveLine());
		EXPECT_EQ((std::set<int>{2}), controller.SelectedLines());
		auto preview = controller.CaptureSnapshot(context, {});
		TransformOverlayRecorder drawn;
		preview->Draw(drawn);
		size_t const axis = mode == Mode::RotateZ ? 3 : 0;
		ASSERT_GT(drawn.lines.size(), axis);
		if (mode == Mode::RotateZ) {
			EXPECT_EQ(R"({\b1\frz120}Selected)", controller.DraftChanges()[0].text);
			EXPECT_NEAR(225, drawn.lines[axis].first.X(), .001f);
			EXPECT_NEAR(243.30127f, drawn.lines[axis].first.Y(), .001f);
		}
		else {
			EXPECT_EQ(R"({\b1\fscx170\fscy105}Selected)", controller.DraftChanges()[0].text);
			EXPECT_EQ(Vector2D(295, 116), drawn.lines[0].first);
			EXPECT_EQ(Vector2D(295, 284), drawn.lines[0].second);
		}
		controller.FinishInteraction();
		TransformOverlayRecorder retired;
		controller.CaptureSnapshot(context, {})->Draw(retired);
		ASSERT_GT(retired.lines.size(), axis);
		EXPECT_NE(drawn.lines[axis], retired.lines[axis]);
		TransformOverlayRecorder retained;
		preview->Draw(retained);
		EXPECT_EQ(drawn.lines, retained.lines);
	}
}

TEST(visual_edit_controller, transform_return_to_press_restores_exact_source_and_erases_drafts) {
	for (auto mode : {Mode::RotateZ, Mode::Scale}) {
		auto line = MakeLine(1, 0, R"({\fr30\fscx150.5\b1}Text{\i1}続き)", {200, 200});
		line.rotation_z = 30;
		line.scale = {150.5f, 80.f};
		Controller controller(mode);
		controller.Reset({line}, {1}, 1, {}, Canvas());
		controller.Pointer(Input(PointerPhase::Press, {300, 200}, true));
		controller.Pointer(Input(PointerPhase::Move, {320, 180}, true));
		ASSERT_EQ(1u, controller.DraftChanges().size());
		controller.Pointer(Input(PointerPhase::Move, {300, 200}, true));
		EXPECT_TRUE(controller.DraftChanges().empty());
		ASSERT_EQ(1u, controller.IncrementalChanges().size());
		EXPECT_EQ(line.text, controller.IncrementalChanges()[0].text);
		controller.Pointer(Input(PointerPhase::Release, {300, 200}));
		EXPECT_TRUE(controller.DraftChanges().empty());
	}
}
