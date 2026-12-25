// Copyright (c) 2013, Thomas Goyne <plorkyeran@aegisub.org>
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
//
// Aegisub Project http://www.aegisub.org/

#include <libaegisub/util.h>
#include <libaegisub/string_utils.h>

#include <charconv>
#include <cmath>
#include <limits>
#include <string_view>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#endif

#include <main.h>

class lagi_util : public libagi { };

namespace agi {
TEST(lagi_util, try_parse_double) {
	double d = 0.0;
	EXPECT_TRUE(util::try_parse("1.0", &d));
	EXPECT_EQ(1.0, d);

	EXPECT_FALSE(util::try_parse("aaa", &d));
	EXPECT_EQ(1.0, d);

	EXPECT_FALSE(util::try_parse("2aaa", &d));
	EXPECT_EQ(1.0, d);
}

TEST(lagi_util, try_parse_bounded_numbers) {
	std::string_view input = "x+12.5e-1y";
	double d = 0;
	ASSERT_TRUE(util::try_parse(input.substr(1, 8), &d));
	EXPECT_EQ(1.25, d);
	int i = 0;
	ASSERT_TRUE(util::try_parse(input.substr(1, 3), &i));
	EXPECT_EQ(12, i);
	EXPECT_FALSE(util::try_parse(std::string_view{}, &i));
	EXPECT_EQ(12, i);
	EXPECT_FALSE(util::try_parse(std::string_view{}, &d));
	EXPECT_FALSE(util::try_parse(std::string_view("1\0x", 3), &d));
	for (auto text : {"+", "+-1", "++1", " 2", "2 ", "1e", "1e999", "1e-999"}) {
		EXPECT_FALSE(util::try_parse(text, &d)) << text;
	}
	EXPECT_EQ(1.25, d);
	ASSERT_TRUE(util::try_parse("-0", &d));
	EXPECT_TRUE(std::signbit(d));
	ASSERT_TRUE(util::try_parse("-.0", &d));
	EXPECT_TRUE(std::signbit(d));
	ASSERT_TRUE(util::try_parse("+Infinity", &d));
	EXPECT_TRUE(std::isinf(d));
	ASSERT_TRUE(util::try_parse("NaN", &d));
	EXPECT_TRUE(std::isnan(d));
}

TEST(lagi_util, try_parse_double_prefix) {
	std::string_view text = "-1.25e2px";
	auto const first = text.data();
	auto const end = first + text.size();
	double value = 42;
	auto fixed = util::try_parse(first, end, value, std::chars_format::fixed);
	ASSERT_EQ(std::errc{}, fixed.ec);
	EXPECT_EQ(first + 5, fixed.ptr);
	EXPECT_EQ(-1.25, value);
	auto general = util::try_parse(first, end, value);
	ASSERT_EQ(std::errc{}, general.ec);
	EXPECT_EQ(first + 7, general.ptr);
	EXPECT_EQ(-125, value);
	for (std::string_view bad : {"+1", " 1", ".", ""}) {
		auto result = util::try_parse(bad.data(), bad.data() + bad.size(), value);
		EXPECT_EQ(std::errc::invalid_argument, result.ec);
		EXPECT_EQ(bad.data(), result.ptr);
		EXPECT_EQ(-125, value);
	}
	for (std::string_view bad : {"1e999px", "1e-999px"}) {
		auto result = util::try_parse(bad.data(), bad.data() + bad.size(), value);
		EXPECT_EQ(std::errc::result_out_of_range, result.ec);
		EXPECT_EQ(bad.data() + bad.size() - 2, result.ptr);
		EXPECT_EQ(-125, value);
		auto scientific = util::try_parse(bad.data(), bad.data() + bad.size(), value, std::chars_format::scientific);
		EXPECT_EQ(std::errc::result_out_of_range, scientific.ec);
		EXPECT_EQ(result.ptr, scientific.ptr);
		EXPECT_EQ(-125, value);
	}
}

TEST(lagi_util, try_parse_double_rounding) {
	double value = 0;
	ASSERT_TRUE(util::try_parse("4.9406564584124654e-324", &value));
	EXPECT_EQ(std::numeric_limits<double>::denorm_min(), value);
	ASSERT_TRUE(util::try_parse("1.7976931348623157e308", &value));
	EXPECT_EQ(std::numeric_limits<double>::max(), value);
	ASSERT_TRUE(util::try_parse("9007199254740993", &value));
	EXPECT_EQ(9007199254740992., value);
	ASSERT_TRUE(util::try_parse("9007199254740995", &value));
	EXPECT_EQ(9007199254740996., value);
}

TEST(lagi_util, try_parse_int) {
	int i = 0;
	EXPECT_TRUE(util::try_parse("1", &i));
	EXPECT_EQ(1, i);

	EXPECT_FALSE(util::try_parse("2.0", &i));
	EXPECT_EQ(1.0, i);
	ASSERT_TRUE(util::try_parse("+2147483647", &i));
	EXPECT_EQ(2147483647, i);
	ASSERT_TRUE(util::try_parse("-2147483648", &i));
	for (auto text : {"2147483648", "-2147483649", "+-1", " 1", "1 ", "8px"}) {
		EXPECT_FALSE(util::try_parse(text, &i));
		EXPECT_EQ(-2147483647 - 1, i);
	}
}

TEST(lagi_util, split_any_skips_empty_segments) {
	std::vector<std::string> parts;
	util::strings::for_each_split_any("\r\nfirst\n\nsecond\rthird\r\n", "\r\n", [&](util::strings::view part) {
		parts.emplace_back(part);
	});

	ASSERT_EQ(3u, parts.size());
	EXPECT_EQ("first", parts[0]);
	EXPECT_EQ("second", parts[1]);
	EXPECT_EQ("third", parts[2]);
}

TEST(lagi_util, split_any_handles_no_delimiters) {
	std::vector<std::string> parts;
	util::strings::for_each_split_any("single", "\r\n", [&](util::strings::view part) {
		parts.emplace_back(part);
	});

	ASSERT_EQ(1u, parts.size());
	EXPECT_EQ("single", parts[0]);
}

TEST(lagi_util, split_any_preserves_empty_segments_when_requested) {
	auto parts = util::strings::split_any("16::9", ":", false);
	ASSERT_EQ(3u, parts.size());
	EXPECT_EQ("16", parts[0]);
	EXPECT_EQ("", parts[1]);
	EXPECT_EQ("9", parts[2]);
}

TEST(lagi_util, join_strings) {
	std::vector<std::string> parts = {"*.ass", "*.ssa", "*.srt"};
	EXPECT_EQ("*.ass,*.ssa,*.srt", util::strings::join(parts, ","));
	EXPECT_EQ("*.ass;*.ssa;*.srt", util::strings::join(parts, ";"));
}

#ifdef _WIN32
namespace {
constexpr DWORD kMsVcThreadNameException = 0x406D1388;

#pragma pack(push, 8)
struct ExpectedThreadNameInfo {
	DWORD dwType;
	LPCSTR szName;
	DWORD dwThreadID;
	DWORD dwFlags;
};
#pragma pack(pop)

constexpr DWORD kExpectedThreadNameParamCount =
	static_cast<DWORD>(sizeof(ExpectedThreadNameInfo) / sizeof(ULONG_PTR));

struct SingleThreadNameCapture {
	std::atomic<DWORD> target_thread_id{0};
	std::atomic<size_t> count{0};
	DWORD number_of_parameters = 0;
	ExpectedThreadNameInfo payload{};
};

SingleThreadNameCapture g_single_thread_name_capture;

LONG CALLBACK CaptureSingleThreadNameVeh(EXCEPTION_POINTERS *exception_info) {
	if (exception_info == nullptr || exception_info->ExceptionRecord == nullptr)
		return EXCEPTION_CONTINUE_SEARCH;

	auto const& record = *exception_info->ExceptionRecord;
	if (record.ExceptionCode != kMsVcThreadNameException)
		return EXCEPTION_CONTINUE_SEARCH;

	auto const expected_tid = g_single_thread_name_capture.target_thread_id.load(std::memory_order_acquire);
	if (expected_tid == 0 || GetCurrentThreadId() != expected_tid)
		return EXCEPTION_CONTINUE_SEARCH;

	auto const slot = g_single_thread_name_capture.count.fetch_add(1, std::memory_order_relaxed);
	if (slot == 0) {
		g_single_thread_name_capture.number_of_parameters = record.NumberParameters;
		g_single_thread_name_capture.payload = {};
		auto const bytes_to_copy = std::min(
			sizeof(g_single_thread_name_capture.payload),
			static_cast<size_t>(record.NumberParameters) * sizeof(ULONG_PTR));
		std::memcpy(&g_single_thread_name_capture.payload, record.ExceptionInformation, bytes_to_copy);
	}
	return EXCEPTION_CONTINUE_SEARCH;
}

class ScopedSingleThreadNameVeh {
	PVOID handle = nullptr;

	public:
	explicit ScopedSingleThreadNameVeh(DWORD thread_id) {
		g_single_thread_name_capture.count.store(0, std::memory_order_relaxed);
		g_single_thread_name_capture.number_of_parameters = 0;
		g_single_thread_name_capture.payload = {};
		g_single_thread_name_capture.target_thread_id.store(thread_id, std::memory_order_release);
		handle = AddVectoredExceptionHandler(1, CaptureSingleThreadNameVeh);
	}

	~ScopedSingleThreadNameVeh() {
		g_single_thread_name_capture.target_thread_id.store(0, std::memory_order_release);
		if (handle != nullptr)
			RemoveVectoredExceptionHandler(handle);
	}

	ScopedSingleThreadNameVeh(ScopedSingleThreadNameVeh const&) = delete;
	ScopedSingleThreadNameVeh& operator=(ScopedSingleThreadNameVeh const&) = delete;

	[[nodiscard]] bool installed() const { return handle != nullptr; }
};
} // namespace

TEST(lagi_util, set_thread_name_raises_pointer_sized_exception_info) {
	static constexpr char kThreadName[] = "AegisubTestThread";

	{
		ScopedSingleThreadNameVeh guard(GetCurrentThreadId());
		ASSERT_TRUE(guard.installed());
		util::SetThreadName(kThreadName);
	}

	auto const captured_count = g_single_thread_name_capture.count.load(std::memory_order_acquire);
	if (captured_count == 0U && IsDebuggerPresent() != FALSE)
		GTEST_SKIP() << "Attached debugger consumed MS_VC_EXCEPTION before the vectored exception handler ran";

	ASSERT_EQ(1U, captured_count);
	EXPECT_EQ(kExpectedThreadNameParamCount, g_single_thread_name_capture.number_of_parameters);
	EXPECT_EQ(0x1000U, g_single_thread_name_capture.payload.dwType);
	EXPECT_EQ(kThreadName, g_single_thread_name_capture.payload.szName);
	ASSERT_NE(nullptr, g_single_thread_name_capture.payload.szName);
	EXPECT_EQ(std::string_view(kThreadName), std::string_view(g_single_thread_name_capture.payload.szName));
	EXPECT_EQ(static_cast<DWORD>(-1), g_single_thread_name_capture.payload.dwThreadID);
	EXPECT_EQ(0U, g_single_thread_name_capture.payload.dwFlags);
}
#endif
}
