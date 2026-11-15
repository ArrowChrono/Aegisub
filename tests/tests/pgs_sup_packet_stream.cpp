// Copyright (c) 2026, Aegisub Project

#include <main.h>

#include "../../src/pgs_sup_packet_stream.h"
#include "../../src/secondary_subtitle_packet_io.h"

#include <algorithm>
#include <cstring>
#include <cstdint>
#include <fstream>
#include <istream>
#include <sstream>
#include <streambuf>
#include <limits>
#include <stop_token>
#include <string>

namespace {
void AppendBe32(std::string& value, uint32_t number) {
	value.push_back(static_cast<char>(number >> 24));
	value.push_back(static_cast<char>(number >> 16));
	value.push_back(static_cast<char>(number >> 8));
	value.push_back(static_cast<char>(number));
}

void AppendSegment(std::string& value, uint32_t pts, uint32_t dts, unsigned char type, std::string payload) {
	value += "PG";
	AppendBe32(value, pts);
	AppendBe32(value, dts);
	value.push_back(static_cast<char>(type));
	value.push_back(static_cast<char>(payload.size() >> 8));
	value.push_back(static_cast<char>(payload.size()));
	value += payload;
}

std::string MakeSegments(size_t count) {
	std::string data;
	data.reserve(count * 16);
	for (size_t i = 0; i < count; ++i)
		AppendSegment(data, static_cast<uint32_t>((i + 1) * 90), 0, 0x80, "pl");
	return data;
}
}

TEST(pgs_sup_packet_stream, parses_segments_and_90khz_timestamps) {
	std::string data;
	AppendSegment(data, 90000, 0, 0x16, "pcs");
	AppendSegment(data, 180000, 90000, 0x80, "");

	auto stream = ParsePgsSupPacketStream(data);
	ASSERT_EQ(kSecondarySubtitleCodecHdmvPgs, stream.codec_id);
	ASSERT_EQ(2u, stream.packets.size());
	EXPECT_EQ(1000000000, stream.packets[0].pts_ns);
	EXPECT_EQ(kSecondarySubtitleTimestampUnknown, stream.packets[0].dts_ns);
	EXPECT_EQ(2000000000, stream.packets[1].pts_ns);
	EXPECT_EQ(1000000000, stream.packets[1].dts_ns);
	EXPECT_EQ(std::string("\x16\0\3pcs", 6), stream.packets[0].payload);
}

TEST(pgs_sup_packet_stream, unwraps_32bit_timestamp_rollover) {
	std::string data;
	AppendSegment(data, 0xfffffff0u, 0, 0x80, "");
	AppendSegment(data, 0x00000010u, 0, 0x80, "");

	auto stream = ParsePgsSupPacketStream(data);
	EXPECT_LT(stream.packets[0].pts_ns, stream.packets[1].pts_ns);
	EXPECT_EQ(32 * 1000000000LL / 90000, stream.packets[1].pts_ns - stream.packets[0].pts_ns);
}

TEST(pgs_sup_packet_stream, saturates_when_fractional_second_exceeds_int64_range) {
	auto const max_ns = static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
	auto const max_seconds = max_ns / 1000000000ULL;
	auto const whole_second_ticks = max_seconds * 90000ULL;

	EXPECT_EQ(
		static_cast<int64_t>(max_seconds * 1000000000ULL),
		pgs_sup::TicksToNanoseconds(whole_second_ticks));
	EXPECT_EQ(
		std::numeric_limits<int64_t>::max(),
		pgs_sup::TicksToNanoseconds(whole_second_ticks + 89999ULL));
}

TEST(pgs_sup_packet_stream, rejects_truncated_and_invalid_input) {
	EXPECT_THROW(ParsePgsSupPacketStream(""), PgsSupParseError);
	EXPECT_THROW(ParsePgsSupPacketStream("not a sup file"), PgsSupParseError);

	std::string data;
	AppendSegment(data, 0, 0, 0x16, "abc");
	data.pop_back();
	EXPECT_THROW(ParsePgsSupPacketStream(data), PgsSupParseError);
}

TEST(pgs_sup_packet_stream, unstopped_token_preserves_full_parse) {
	auto const data = MakeSegments(3);
	std::stop_source source;
	auto stream = ParsePgsSupPacketStream(data, source.get_token());
	ASSERT_EQ(3u, stream.packets.size());
	EXPECT_EQ(kSecondarySubtitleCodecHdmvPgs, stream.codec_id);
	std::ofstream output("data/packet-cancel-roundtrip.sup", std::ios::binary);
	output.write(data.data(), static_cast<std::streamsize>(data.size()));
	output.close();
	ASSERT_TRUE(output.good());
	auto file_stream = ReadPgsSupPacketStream("data/packet-cancel-roundtrip.sup", source.get_token());
	ASSERT_EQ(3u, file_stream.packets.size());
	EXPECT_EQ(1000000, file_stream.packets.front().pts_ns);
	EXPECT_EQ(3000000, file_stream.packets.back().pts_ns);
}

// Cancellation takes precedence over format validation; the same malformed
// input retains its parse error when there is no stop request.
TEST(pgs_sup_packet_stream, cancelled_parse_never_reaches_corrupt_segment) {
	std::string data = MakeSegments(64);
	data += "not-a-segment"; // Invalid magic directly after 64 good segments.

	EXPECT_THROW(ParsePgsSupPacketStream(data), PgsSupParseError);

	std::stop_source source;
	source.request_stop();
	EXPECT_THROW(ParsePgsSupPacketStream(data, source.get_token()), agi::UserCancelException);
}

TEST(pgs_sup_packet_stream, cancelled_empty_input_does_not_report_a_format_error) {
	std::stop_source source;
	source.request_stop();
	EXPECT_THROW(ParsePgsSupPacketStream({}, source.get_token()), agi::UserCancelException);
}

TEST(pgs_sup_packet_stream, cancelled_read_does_not_open_the_file) {
	agi::fs::path const missing = "data/parser-cancel-missing.sup";
	ASSERT_FALSE(agi::fs::FileExists(missing));
	std::stop_source source;
	source.request_stop();
	EXPECT_THROW(ReadPgsSupPacketStream(missing, source.get_token()), agi::UserCancelException);
}

class CancellingPacketInput final : public std::streambuf {
	std::string_view remaining;
	std::stop_source& source;
	size_t const cancel_after;

	void Consumed(size_t count) {
		remaining.remove_prefix(count);
		bytes_read += count;
		if (bytes_read >= cancel_after)
			source.request_stop();
	}

	int_type underflow() override {
		return remaining.empty() ? traits_type::eof() : traits_type::to_int_type(remaining.front());
	}
	int_type uflow() override {
		auto const value = underflow();
		if (!traits_type::eq_int_type(value, traits_type::eof()))
			Consumed(1);
		return value;
	}
	std::streamsize xsgetn(char *output, std::streamsize count) override {
		max_request = std::max(max_request, static_cast<size_t>(count));
		auto const size = std::min(remaining.size(), static_cast<size_t>(count));
		std::memcpy(output, remaining.data(), size);
		Consumed(size);
		return static_cast<std::streamsize>(size);
	}

	public:
	size_t bytes_read = 0;
	size_t max_request = 0;
	CancellingPacketInput(std::string_view data, std::stop_source& source, size_t cancel_after)
		: remaining(data), source(source), cancel_after(cancel_after) {}
};

TEST(secondary_subtitle_packet_io, unstopped_chunks_preserve_binary_data_and_eof_boundaries) {
	for (size_t size : {size_t{0}, size_t{1}, size_t{65536}, size_t{65537}, size_t{131072}}) {
		SCOPED_TRACE(size);
		std::string expected(size, 'x');
		if (size > 1)
			expected[1] = '\0';
		std::istringstream input(expected);
		EXPECT_EQ(expected, secondary_subtitle_packet_io::ReadStream(input, "packets.sup"));
	}
}

TEST(secondary_subtitle_packet_io, stop_during_read_aborts_before_the_next_bounded_chunk) {
	std::string const data(3 * 65536 + 7, 'x');
	std::stop_source source;
	CancellingPacketInput buffer(data, source, 4096);
	std::istream input(&buffer);
	EXPECT_THROW(secondary_subtitle_packet_io::ReadStream(input, "packets.sup", source.get_token()), agi::UserCancelException);
	EXPECT_TRUE(source.stop_requested());
	EXPECT_GT(buffer.bytes_read, 0u);
	EXPECT_LE(buffer.bytes_read, 65536u);
	EXPECT_LE(buffer.max_request, 65536u);
}

TEST(secondary_subtitle_packet_io, stopped_input_does_not_consume_any_bytes) {
	std::stop_source source;
	source.request_stop();
	CancellingPacketInput buffer("must not be consumed", source, 4096);
	std::istream input(&buffer);
	EXPECT_THROW(secondary_subtitle_packet_io::ReadStream(input, "packets.sup", source.get_token()), agi::UserCancelException);
	EXPECT_EQ(0u, buffer.bytes_read);
}

TEST(secondary_subtitle_packet_io, stream_error_is_not_accepted_as_a_partial_result) {
	std::istringstream input("discard partial input");
	input.setstate(std::ios::badbit);
	EXPECT_THROW(secondary_subtitle_packet_io::ReadStream(input, "packets.sup"), agi::io::IOFatal);
}
