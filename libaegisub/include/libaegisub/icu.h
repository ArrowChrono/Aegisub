#pragma once

#ifdef AEGISUB_SYSTEM_ICU
#include <sdkddkver.h>
#include <icu.h>
#else
#include <unicode/ubidi.h>
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/ucol.h>
#include <unicode/ucnv.h>
#include <unicode/ucnv_cb.h>
#include <unicode/uloc.h>
#include <unicode/unorm2.h>
#include <unicode/ustring.h>
#include <unicode/utext.h>
#include <unicode/utf8.h>
#include <unicode/utf16.h>
#endif

#include <algorithm>
#include <string_view>

namespace agi::unicode {
// The Windows SDK U8_NEXT macro takes an int32_t* even on 64-bit hosts. Decode one
// scalar at a time without narrowing the caller's absolute byte offset.
inline UChar32 next(std::string_view text, size_t& offset) {
	auto const remaining = text.substr(offset);
	auto const length = static_cast<int32_t>(std::min<size_t>(remaining.size(), U8_MAX_LENGTH));
	int32_t consumed = 0;
	UChar32 cp;
	U8_NEXT(reinterpret_cast<uint8_t const *>(remaining.data()), consumed, length, cp);
	offset += consumed;
	return cp;
}
}
