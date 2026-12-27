#include <main.h>

#include "../../src/ffms_native_format_info.h"

#include <gtest/gtest.h>

TEST(ffms_native_format_info, maps_semiplanar_and_planar_families) {
	FFMSNativeFormatIds ids;
	ids.nv12 = 1;
	ids.p010le = 2;
	ids.yuv420p = 3;
	ids.yuv422p10le = 4;

	SourceFrameFormatInfo info;
	ASSERT_TRUE(TryGetFFMSNativeSourceFrameFormatInfo(1, ids, info));
	EXPECT_EQ(SourceFrameColorFamily::YCbCr, info.color_family);
	EXPECT_EQ(2, info.plane_count);
	EXPECT_EQ(2, info.planes[1].components_per_sample);
	EXPECT_EQ(2, info.planes[1].bytes_per_sample);

	ASSERT_TRUE(TryGetFFMSNativeSourceFrameFormatInfo(2, ids, info));
	EXPECT_EQ(10, info.planes[0].bits_per_component);
	EXPECT_EQ(4, info.planes[1].bytes_per_sample);
	EXPECT_EQ(6, info.planes[0].component_shift[0]);
	EXPECT_EQ(6, info.planes[1].component_shift[0]);
	EXPECT_EQ(22, info.planes[1].component_shift[1]);

	ASSERT_TRUE(TryGetFFMSNativeSourceFrameFormatInfo(3, ids, info));
	EXPECT_EQ(3, info.plane_count);
	EXPECT_EQ(2, info.planes[1].width_divisor);
	EXPECT_EQ(2, info.planes[1].height_divisor);

	ASSERT_TRUE(TryGetFFMSNativeSourceFrameFormatInfo(4, ids, info));
	EXPECT_EQ(2, info.planes[1].width_divisor);
	EXPECT_EQ(1, info.planes[1].height_divisor);
	EXPECT_EQ(10, info.planes[2].bits_per_component);
}

TEST(ffms_native_format_info, rejects_unknown_pixfmt_ids) {
	FFMSNativeFormatIds ids;
	ids.nv12 = 1;

	SourceFrameFormatInfo info;
	EXPECT_FALSE(TryGetFFMSNativeSourceFrameFormatInfo(99, ids, info));
	EXPECT_FALSE(TryGetFFMSNativeSourceFrameFormatInfo(-1, ids, info));
}

#ifdef WITH_SCENECHANGE
#include "../../src/ffms_scenechange.h"

TEST(ffms_scenechange, copies_rows_and_repeats_only_visible_edges) {
	constexpr int width = 65, height = 49, pitch = 91, stride = 103;
	std::vector<uint8_t> source(pitch * height, 0xFF);
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x)
			source[y * pitch + x] = static_cast<uint8_t>(x + y);
	for (int step : {pitch, -pitch}) {
		std::vector<uint8_t> buffer(64 * stride + 2, 0xFE);
		scenechange_provider_plane plane{.data = buffer.data() + 1, .stride = stride, .width = 80, .height = 64};
		auto const *first = source.data() + (step < 0 ? (height - 1) * pitch : 0);
		ffms::CopyScenePlane(first, step, width, height, plane);
		EXPECT_EQ(0xFE, buffer.front());
		EXPECT_EQ(0xFE, buffer.back());
		for (int y = 0; y < 64; ++y) {
			int row = std::min(y, height - 1);
			if (step < 0) row = height - 1 - row;
			for (int x = 0; x < stride; ++x)
				ASSERT_EQ(x < 80 ? std::min(x, width - 1) + row : 0xFE, plane.data[y * stride + x]);
		}
	}
}

TEST(ffms_scenechange, rejects_invalid_source_before_copy) {
	uint8_t data[4]{};
	scenechange_provider_plane plane{.data = data, .stride = 2, .width = 2, .height = 2};
	EXPECT_THROW(ffms::CopyScenePlane(nullptr, 2, 2, 2, plane), VideoDecodeError);
	for (int step : {-1, 0, 1})
		EXPECT_THROW(ffms::CopyScenePlane(data, step, 2, 2, plane), VideoDecodeError);
}
#endif
