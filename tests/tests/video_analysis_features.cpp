#include "video_analysis/local_features.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace {
using namespace aegisub::video_analysis;

struct LocalImage {
	static constexpr int width = 128, height = 96, stride = (width * 4) + 20;
	std::vector<unsigned char> pixels = std::vector<unsigned char>(stride * height, 255);
	BgraView view{.data = pixels.data(), .stride = stride, .width = width, .height = height};
	template <class F>
	void Fill(F brightness) {
		for (int y = 0; y < height; ++y) {
			for (int x = 0; x < width; ++x) {
				auto *p = pixels.data() + ((view.flipped ? height - y - 1 : y) * stride) + (x * 4);
				std::fill_n(p, 3, static_cast<unsigned char>(std::round(brightness(x + 0.5, y + 0.5))));
			}
		}
	}
};

struct video_analysis_features_flipped : testing::Test {
	LocalImage image;
	void SetUp() override {
		image.view.flipped = true;
		image.Fill([](double x, double y) { return 25 + (200 * std::clamp(x - 23.8, 0., 1.) * std::clamp(y - 29.2, 0., 1.)); });
	}
};
TEST_F(video_analysis_features_flipped, finds_subpixel_edges_in_padded_rows) {
	auto edge = FindLocalEdge(image.view, {.x = 20, .y = 26}, {.x = 110, .y = 27});
	ASSERT_TRUE(edge);
	EXPECT_NEAR(edge->first.y, 29.7, 0.25);
	EXPECT_NEAR(edge->second.y, 29.7, 0.25);
	EXPECT_GT(edge->confidence, 0);
}

TEST_F(video_analysis_features_flipped, finds_subpixel_corners_in_padded_rows) {
	auto corner = FindLocalCorner(image.view, {.x = 20, .y = 26}, {.x = 20, .y = 82}, {.x = 110, .y = 27});
	ASSERT_TRUE(corner);
	EXPECT_NEAR(corner->point.x, 24.3, 0.25);
	EXPECT_NEAR(corner->point.y, 29.7, 0.25);
	EXPECT_GT(corner->confidence, 0);
}

TEST(video_analysis_features, fits_a_sloping_edge_despite_a_stronger_occluder) {
	LocalImage image;
	image.Fill([](double x, double y) {
		if (x > 50 && x < 73) {
			return y > 42 ? 255. : 0.;
		}
		return 190 - (150 * std::clamp(y - 24 - (0.2 * x) + 0.5, 0., 1.));
	});
	auto edge = FindLocalEdge(image.view, {.x = 14, .y = 31}, {.x = 114, .y = 50});
	ASSERT_TRUE(edge);
	for (auto point : {edge->first, edge->second}) {
		EXPECT_NEAR(point.y, 24 + (0.2 * point.x), 0.25);
	}
}

TEST(video_analysis_features, refuses_weak_features) {
	LocalImage image;
	image.Fill([](double x, double y) { return y > 32 && x > 32 ? 104. : 100.; });
	EXPECT_FALSE(FindLocalEdge(image.view, {.x = 34, .y = 30}, {.x = 110, .y = 30}));
	EXPECT_FALSE(FindLocalCorner(image.view, {.x = 30, .y = 30}, {.x = 30, .y = 87}, {.x = 110, .y = 30}));
}

TEST(video_analysis_features, refuses_ambiguous_or_out_of_band_features) {
	LocalImage image;
	image.Fill([](double, double y) { return y > 30 && y < 40 ? 220. : 30.; });
	EXPECT_FALSE(FindLocalEdge(image.view, {.x = 14, .y = 35}, {.x = 114, .y = 35}));
	EXPECT_FALSE(FindLocalEdge(image.view, {.x = 14, .y = 55}, {.x = 114, .y = 55}));
	EXPECT_FALSE(FindLocalCorner(image.view, {.x = 30, .y = 30}, {.x = 30, .y = 87}, {.x = 110, .y = 30}));
}

TEST(video_analysis_features, rejects_parallel_supporting_lines) {
	LocalImage image;
	image.Fill([](double, double y) { return y > 30 ? 220. : 30.; });
	ASSERT_TRUE(FindLocalEdge(image.view, {.x = 30, .y = 30}, {.x = 100, .y = 31}));
	ASSERT_TRUE(FindLocalEdge(image.view, {.x = 30, .y = 30}, {.x = 110, .y = 30}));
	EXPECT_FALSE(FindLocalCorner(image.view, {.x = 30, .y = 30}, {.x = 100, .y = 31}, {.x = 110, .y = 30}));
}

TEST(video_analysis_features, rejects_opposing_peaks_on_a_thin_stripe) {
	LocalImage image;
	image.Fill([](double, double y) { return y > 30 && y < 32 ? 220. : 30.; });
	EXPECT_FALSE(FindLocalEdge(image.view, {.x = 14, .y = 31}, {.x = 114, .y = 31}));
}

TEST(video_analysis_features, rejects_invalid_views_and_degenerate_segments) {
	LocalImage image;
	EXPECT_FALSE(FindLocalEdge(image.view, {.x = 25, .y = 25}, {.x = 25, .y = 25}));
	EXPECT_FALSE(FindLocalEdge(image.view, {.x = 25, .y = 25}, {.x = NAN, .y = 25}));
	image.view.stride = LocalImage::width;
	EXPECT_FALSE(FindLocalEdge(image.view, {.x = 25, .y = 25}, {.x = 99, .y = 25}));
	EXPECT_FALSE(FindLocalCorner({}, {.x = 30, .y = 30}, {.x = 30, .y = 87}, {.x = 110, .y = 30}));
}
}
