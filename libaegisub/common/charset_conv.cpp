// Copyright (c) 2010, Thomas Goyne <plorkyeran@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

#include <libaegisub/charset_conv.h>
#include <libaegisub/icu.h>
#include "charset_6937.h"

#include <algorithm>
#include <bit>
#include <cerrno>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <clocale>
#else
#include <langinfo.h>
#endif

namespace agi::charset {
std::string GetEncodingName(std::string const& name) {
	struct Encoding { char const *display; char const *id; };
	static constexpr Encoding encodings[] = {
#define ADD(pretty, real) {pretty, real},
#include <libaegisub/charsets.def>
#undef ADD
	};
	auto const *entry = std::ranges::find(encodings, name, &Encoding::display);
	return entry == std::end(encodings) ? name : entry->id;
}

namespace {
std::string local_encoding() {
#ifdef _WIN32
#ifdef _MSC_VER
	// The CRT locale can override the process code page on just this thread.
	auto cp = ___lc_codepage_func();
	if (cp == 0) cp = GetACP();
#else
	auto cp = GetACP();
#endif
	return cp == CP_UTF8 ? "UTF-8" : "windows-" + std::to_string(cp);
#else
	return nl_langinfo(CODESET);
#endif
}

using Handle = std::unique_ptr<UConverter, decltype(&ucnv_close)>;
Handle open_converter(std::string name, bool output) {
	if (name.empty() || name == "char" || name == "CHAR") name = local_encoding();
	if (name == "wchar_t" || name == "WCHAR_T") {
		constexpr bool le = std::endian::native == std::endian::little;
		if constexpr (sizeof(wchar_t) == 2)
			name = le ? "UTF-16LE" : "UTF-16BE";
		else
			name = le ? "UTF-32LE" : "UTF-32BE";
	}
	// Writers add their own BOM. Unqualified Unicode output historically uses big endian.
	if (output && !ucnv_compareNames(name.c_str(), "UTF-16")) name = "UTF-16BE";
	if (output && !ucnv_compareNames(name.c_str(), "UTF-32")) name = "UTF-32BE";
	UErrorCode status = U_ZERO_ERROR;
	Handle handle(ucnv_open(name.c_str(), &status), ucnv_close);
	if (U_FAILURE(status)) throw UnsupportedConversion("Cannot open encoding " + name + ": " + u_errorName(status));
	return handle;
}

void U_CALLCONV substitute(const void*, UConverterFromUnicodeArgs *args, const UChar*, int32_t,
                          UChar32 cp, UConverterCallbackReason reason, UErrorCode *status) {
	if (reason != UCNV_UNASSIGNED) return;
	*status = U_ZERO_ERROR;
	if (cp == 0xfeff) return;
	// Encode substitutions through the target converter, including its shift state.
	const UChar *text = u"?";
	switch (cp) {
		case 0x2026: text = u"..."; break;
		case 0x2013: case 0x2014: text = u"-"; break;
		case 0x2018: case 0x2019: text = u"'"; break;
		case 0x201c: case 0x201d: text = u"\""; break;
	}
	auto const *end = text + u_strlen(text);
	ucnv_cbFromUWriteUChars(args, &text, end, 0, status);
}

// ICU's STOP callback silently discards unmappable default-ignorable characters.
// Keep the incoming error, including for a BOM in strict mode.
void U_CALLCONV reject(const void*, UConverterFromUnicodeArgs*, const UChar*, int32_t,
                       UChar32, UConverterCallbackReason, UErrorCode*) { }

void check(UErrorCode status) {
	if (U_SUCCESS(status)) return;
	if (status == U_INVALID_CHAR_FOUND || status == U_ILLEGAL_CHAR_FOUND || status == U_TRUNCATED_CHAR_FOUND ||
	    status == U_ILLEGAL_ESCAPE_SEQUENCE || status == U_UNSUPPORTED_ESCAPE_SEQUENCE)
		throw BadInput(u_errorName(status));
	throw ConversionFailure(u_errorName(status));
}

size_t byte_length(char const *str, size_t width) {
	if (width == 1) return std::strlen(str);
	size_t n = 0;
	while (std::memcmp(str + n, "\0\0\0", width)) n += width;
	return n;
}
}

struct CharsetConverter::Impl {
	Handle source;
	Handle target;
	bool subst;
	UChar pivot[512];
	UChar *read = pivot;
	UChar *write = pivot;
	bool pending = false;
	int trailing_byte = -1;

	Impl(std::string const& from, std::string const& to, bool subst)
	: source(open_converter(from, false))
	, target(to == "ISO-6937-2" ? Handle(nullptr, ucnv_close) : open_converter(to, true))
	, subst(subst) {
		UErrorCode status = U_ZERO_ERROR;
		ucnv_setToUCallBack(source.get(), UCNV_TO_U_CALLBACK_STOP, nullptr, nullptr, nullptr, &status);
		if (target)
			ucnv_setFromUCallBack(target.get(), subst ? substitute : reject, nullptr, nullptr, nullptr, &status);
		check(status);
	}

	UErrorCode encode6937(char const*& in, char const *end, char *&out, char const *limit) {
		if (!pending) {
			ucnv_resetToUnicode(source.get());
			trailing_byte = -1;
		}
		if (trailing_byte >= 0) {
			if (out == limit) return U_BUFFER_OVERFLOW_ERROR;
			*out++ = static_cast<char>(trailing_byte);
			trailing_byte = -1;
		}
		while (in < end) {
			if (out == limit) return U_BUFFER_OVERFLOW_ERROR;
			UErrorCode status = U_ZERO_ERROR;
			auto cp = ucnv_getNextUChar(source.get(), &in, end, &status);
			if (U_FAILURE(status)) return status;
			int value = Encode6937(cp);
			if (value == 0 && cp != 0) {
				if (!subst) return U_INVALID_CHAR_FOUND;
				value = '?';
			}
			if (value > 255) {
				*out++ = static_cast<char>(value >> 8);
				if (out == limit) {
					trailing_byte = value & 0xff;
					return U_BUFFER_OVERFLOW_ERROR;
				}
			}
			*out++ = static_cast<char>(value);
		}
		return U_ZERO_ERROR;
	}

	bool drain(char const*& in, char const *end, char *&out, char const *limit) {
		UErrorCode status = U_ZERO_ERROR;
		if (target)
			ucnv_convertEx(target.get(), source.get(), &out, limit, &in, end, pivot, &read, &write,
		               std::end(pivot), !pending, true, &status);
		else
			status = encode6937(in, end, out, limit);
		pending = status == U_BUFFER_OVERFLOW_ERROR;
		if (!pending) check(status);
		return !pending;
	}

	template<typename Sink>
	void convert(char const *src, size_t len, Sink sink) {
		pending = false;
		auto end = src + len;
		do {
			char buffer[1024];
			char *out = buffer;
			drain(src, end, out, std::end(buffer));
			sink(buffer, out - buffer);
		} while (pending);
	}
};

CharsetConverter::CharsetConverter(char const *from, char const *to, bool subst)
: impl(std::make_unique<Impl>(GetEncodingName(from), GetEncodingName(to), subst)) { }
CharsetConverter::~CharsetConverter() = default;

std::string CharsetConverter::Convert(char const *src, size_t len) {
	std::string result;
	Convert(src, len, result);
	return result;
}

void CharsetConverter::Convert(char const *src, size_t len, std::string& dest) {
	impl->convert(src, len, [&](char const *data, size_t n) { dest.append(data, n); });
}

size_t CharsetConverter::Convert(char const *src, size_t len, char *dest, size_t capacity) {
	if (len == std::string::npos) len = SrcStrLen(src);
	impl->convert(src, len, [&](char const *data, size_t n) {
		if (n > capacity) throw BufferTooSmall("Destination buffer too small");
		if (n) std::memcpy(dest, data, n);
		dest += n;
		capacity -= n;
	});
	return 0;
}

size_t CharsetConverter::Convert(char const **src, size_t *len, char **dest, size_t *capacity) {
	if (src == nullptr || *src == nullptr) {
		impl->pending = false;
		return 0;
	}
	auto end = *src + *len;
	auto limit = *dest + *capacity;
	bool done = impl->drain(*src, end, *dest, limit);
	*len = end - *src;
	*capacity = limit - *dest;
	if (done) return 0;
	errno = E2BIG;
	return std::string::npos;
}

size_t CharsetConverter::RequiredBufferSize(std::string const& str) {
	return RequiredBufferSize(str.data(), str.size());
}

size_t CharsetConverter::RequiredBufferSize(char const *src, size_t len) {
	size_t size = 0;
	impl->convert(src, len, [&](char const*, size_t n) { size += n; });
	return size;
}

size_t CharsetConverter::SourceUnitSize() const {
	return ucnv_getMinCharSize(impl->source.get());
}

size_t CharsetConverter::SrcStrLen(char const *str) {
	return byte_length(str, SourceUnitSize());
}
size_t CharsetConverter::DstStrLen(char const *str) {
	return byte_length(str, impl->target ? ucnv_getMinCharSize(impl->target.get()) : 1);
}

bool IsConversionSupported(char const *src, char const *dst) {
	try {
		CharsetConverter converter(src, dst);
		return true;
	}
	catch (UnsupportedConversion const&) { return false; }
}
}
