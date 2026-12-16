#include "simd/bgra_transform.h"

#undef HWY_TARGET_INCLUDE
#define HWY_TARGET_INCLUDE "simd/bgra_to_rgb.cpp"
#include <hwy/foreach_target.h>
#include <hwy/highway.h>

HWY_BEFORE_NAMESPACE();
namespace aegisub::bgra::HWY_NAMESPACE {
void ConvertRows(VideoFrame const& frame, unsigned char *dst) {
	for (size_t y = 0; y < frame.height; ++y) {
		auto row = frame.flipped ? frame.height - 1 - y : y;
		auto const *src = frame.data.data() + row * frame.pitch;
		size_t x = 0;
		// SSE2 emulates the byte shuffles for RGB packing more slowly than the scalar loop.
#if HWY_TARGET != HWY_SCALAR && (!defined(HWY_SSE2) || HWY_TARGET != HWY_SSE2)
		namespace hn = hwy::HWY_NAMESPACE;
		const hn::ScalableTag<uint8_t> d;
		const size_t lanes = hn::Lanes(d);
		for (; x + lanes <= frame.width; x += lanes) {
			hn::Vec<decltype(d)> b, g, r, a;
			hn::LoadInterleaved4(d, src + 4 * x, b, g, r, a);
			hn::StoreInterleaved3(r, g, b, d, dst + 3 * x);
		}
#endif
		for (; x < frame.width; ++x) {
			dst[3 * x] = src[4 * x + 2];
			dst[3 * x + 1] = src[4 * x + 1];
			dst[3 * x + 2] = src[4 * x];
		}
		dst += frame.width * 3;
	}
}

} // namespace aegisub::bgra::HWY_NAMESPACE
HWY_AFTER_NAMESPACE();

#if HWY_ONCE
namespace aegisub::bgra {
HWY_EXPORT(ConvertRows);

void ToRgb24(VideoFrame const& frame, unsigned char *dst) {
	HWY_DYNAMIC_DISPATCH(ConvertRows)(frame, dst);
}
} // namespace aegisub::bgra
#endif
