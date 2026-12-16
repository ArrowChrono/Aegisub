#include <gtest/gtest.h>

#include "../../src/gui_test_wx_boundary.h"

#include <optional>
#include <thread>

namespace {
struct Canvas : wxTrackable {};
}

TEST(gui_test_wx_boundary, deferred_canvas_is_shared_by_query_and_dispatch) {
	Canvas first;
	Canvas replacement;
	Canvas *current = nullptr;
	auto query = MakeWxBoundaryTarget([&] { return current; });
	auto dispatch = [target = query] { return target(); };
	EXPECT_THROW(query(), std::runtime_error);
	current = &first;
	EXPECT_EQ(query(), &first);
	current = &replacement;
	EXPECT_THROW(dispatch(), std::runtime_error);
	current = &first;
	EXPECT_EQ(dispatch(), &first);
}

TEST(gui_test_wx_boundary, existing_canvas_is_pinned_before_first_query_and_after_destruction) {
	std::optional<Canvas> canvas(std::in_place);
	Canvas replacement;
	auto *current = &*canvas;
	auto query = MakeWxBoundaryTarget([&] { return current; });
	current = &replacement;
	EXPECT_THROW(query(), std::runtime_error);
	current = &*canvas;
	EXPECT_EQ(query(), current);
	canvas.emplace();
	current = &*canvas;
	EXPECT_THROW(query(), std::runtime_error);
}

TEST(gui_test_wx_boundary, rejects_wrong_thread_before_reading_ui) {
	Canvas canvas;
	int reads = 0;
	auto current = [&] { ++reads; return &canvas; };
	auto query = MakeWxBoundaryTarget(current);
	std::thread worker([&] {
		EXPECT_THROW(MakeWxBoundaryTarget(current), std::runtime_error);
		EXPECT_THROW(query(), std::runtime_error);
	});
	worker.join();
	EXPECT_EQ(reads, 1);
}
