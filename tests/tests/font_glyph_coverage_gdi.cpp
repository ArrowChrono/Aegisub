#include <gtest/gtest.h>

#include "../../src/font_glyph_coverage_gdi.h"

namespace {
HRESULT WINAPI UnavailableCMap(HDC, SCRIPT_CACHE *, WCHAR const *, int, DWORD, WORD *) {
	return E_HANDLE;
}

TEST(GdiGlyphCoverage, FallbackUsesUnsignedSentinelAndSkipsSurrogates) {
	std::string missing;
	auto lookup = [](HDC, WCHAR const *, int count, WORD *indices, DWORD flags) -> DWORD {
		EXPECT_EQ(GGI_MARK_NONEXISTING_GLYPHS, flags);
		if (count != 4) {
			return GDI_ERROR;
		}
		indices[0] = 0x7FFF;
		indices[1] = indices[2] = indices[3] = 0xFFFF;
		return 4;
	};
	EXPECT_EQ(S_OK, font_collector::gdi::AppendMissingGlyphs(nullptr, L"AB\U0001F600", missing, UnavailableCMap, lookup));
	EXPECT_EQ("B", missing);
}

TEST(GdiGlyphCoverage, FailedFallbackDiscardsUnreliableIndices) {
	std::string missing;
	auto lookup = [](HDC, WCHAR const *, int count, WORD *indices, DWORD) -> DWORD {
		EXPECT_EQ(2, count);
		if (count != 2) {
			return GDI_ERROR;
		}
		indices[0] = 0xFFFF;
		indices[1] = 0x7FFF;
		return GDI_ERROR;
	};
	EXPECT_EQ(E_FAIL, font_collector::gdi::AppendMissingGlyphs(nullptr, L"AB", missing, UnavailableCMap, lookup));
	EXPECT_TRUE(missing.empty());
}
}
