#include <main.h>

#include "../../src/vobsub_packet_stream.h"

#include <libaegisub/fs.h>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace {
constexpr size_t kSectorSize = 2048;

constexpr char kPalette[] =
	"000000, ff0000, 00ff00, 0000ff, ffffff, 808080, 800000, 008000, "
	"000080, 808000, 800080, 008080, c0c0c0, ff8080, 80ff80, 8080ff";

void AppendBe16(std::string& value, uint16_t number) {
	value.push_back(static_cast<char>(number >> 8));
	value.push_back(static_cast<char>(number));
}

std::string MakePes(unsigned char substream_id, std::string_view fragment) {
	std::string pes("\0\0\1\xbd", 4);
	auto const packet_length = static_cast<uint16_t>(3 + 1 + fragment.size());
	AppendBe16(pes, packet_length);
	pes.push_back(static_cast<char>(0x80)); // MPEG-2 PES marker bits
	pes.push_back(0);                       // no PTS/DTS; IDX time is authoritative
	pes.push_back(0);                       // no optional-header data
	pes.push_back(static_cast<char>(substream_id));
	pes.append(fragment);
	return pes;
}

std::string MakeSector(std::initializer_list<std::string_view> packets) {
	// The parser needs only the MPEG-2 marker form and stuffing length from the
	// pack header, but use a correctly-sized 14-byte header as real VobSub does.
	std::string sector("\0\0\1\xba", 4);
	sector.append("\x44\0\0\0\0\0\0\0\0\0", 10);
	for (auto packet : packets)
		sector.append(packet);

	if (sector.size() > kSectorSize - 6)
		throw std::logic_error("Test VobSub sector is too large.");
	std::string padding("\0\0\1\xbe", 4);
	auto const padding_size = static_cast<uint16_t>(kSectorSize - sector.size() - 6);
	AppendBe16(padding, padding_size);
	padding.append(padding_size, static_cast<char>(0xff));
	sector += padding;
	return sector;
}

std::string MakeSpu() {
	return std::string(
		"\x00\x24\x00\x06\x90\x90\x00\x00\x00\x1e"
		"\x03\x00\x10\x04\x00\xf0"
		"\x05\x00\x00\x01\x00\x00\x01"
		"\x06\x00\x04\x00\x05\x01\xff"
		"\x00\x5a\x00\x1e\x02\xff",
		36);
}

std::string MakeTimestampIndex(size_t packet_count) {
	std::string idx =
		"# VobSub index file, v7 (do not modify this line!)\n"
		"size: 720x480\n"
		"palette: ";
	idx += kPalette;
	idx += "\nid: en, index: 0\n";
	for (size_t i = 0; i < packet_count; ++i) {
		auto const total_ms = static_cast<unsigned long long>(i) * 40;
		char line[128];
		std::snprintf(line, sizeof(line),
					  "timestamp: %02llu:%02llu:%02llu:%03llu, filepos: %09llx\n",
					  total_ms / 3600000, (total_ms / 60000) % 60, (total_ms / 1000) % 60, total_ms % 1000,
					  static_cast<unsigned long long>(i) * kSectorSize);
		idx += line;
	}
	return idx;
}

std::string MakeSubSectors(size_t count, unsigned char substream_id) {
	auto const spu = MakeSpu();
	std::string sub;
	sub.reserve(count * kSectorSize);
	for (size_t i = 0; i < count; ++i)
		sub += MakeSector({MakePes(substream_id, spu)});
	return sub;
}

std::string MakeSingleTrackIndex(std::string_view filepos = "000000000") {
	std::string idx =
		"# VobSub index file, v7 (do not modify this line!)\n"
		"size: 720x480\n"
		"palette: ";
	idx += kPalette;
	idx +=
		"\n"
		"id: en, index: 0\n"
		"timestamp: 00:00:01:000, filepos: ";
	idx += filepos;
	idx.push_back('\n');
	return idx;
}
}

TEST(vobsub_packet_stream, parses_tracks_default_codec_private_and_cumulative_delay) {
	std::string idx =
		"# VobSub index file, v7 (do not modify this line!)\r\n"
		"size: 720x480\r\n"
		"palette: ";
	idx += kPalette;
	idx +=
		"\r\n"
		"langidx: 1\r\n"
		"id: en, index: 0\r\n"
		"timestamp: 00:00:01:000, filepos: 000000000\r\n"
		"id: ja, index: 1\r\n"
		"alt: Japanese signs\r\n"
		"delay: +00:00:00:250\r\n"
		"delay: -00:00:00:050\r\n"
		"timestamp: 00:00:02:000, filepos: 000000800\r\n";

	auto parsed = ParseVobSubIndex(idx);
	ASSERT_EQ(2u, parsed.tracks.size());
	EXPECT_EQ(720, parsed.fallback_canvas_width);
	EXPECT_EQ(480, parsed.fallback_canvas_height);
	EXPECT_EQ(1, parsed.default_track_index);
	EXPECT_FALSE(parsed.tracks[0].is_default);
	EXPECT_TRUE(parsed.tracks[1].is_default);
	EXPECT_EQ("en", parsed.tracks[0].language);
	EXPECT_EQ("ja", parsed.tracks[1].language);
	EXPECT_EQ("Japanese signs", parsed.tracks[1].name);
	ASSERT_EQ(1u, parsed.tracks[0].packets.size());
	ASSERT_EQ(1u, parsed.tracks[1].packets.size());
	EXPECT_EQ(1000000000, parsed.tracks[0].packets[0].pts_ns);
	EXPECT_EQ(2200000000, parsed.tracks[1].packets[0].pts_ns);
	EXPECT_EQ(0x800u, parsed.tracks[1].packets[0].filepos);
	EXPECT_NE(std::string::npos, parsed.codec_private.find("size: 720x480"));
	EXPECT_NE(std::string::npos, parsed.codec_private.find("palette: 000000"));
	EXPECT_EQ(std::string::npos, parsed.codec_private.find("id: en"));
}

TEST(vobsub_packet_stream, assembles_complete_spu_across_pes_sectors_and_filters_substreams) {
	auto const spu = MakeSpu();
	auto const first_fragment = std::string_view(spu).substr(0, 11);
	auto const second_fragment = std::string_view(spu).substr(11);
	auto const first_pes = MakePes(0x20, first_fragment);
	auto const unrelated_pes = MakePes(0x21, "not part of the selected SPU");
	auto const second_pes = MakePes(0x20, second_fragment);
	std::string sub = MakeSector({first_pes, unrelated_pes});
	sub += MakeSector({second_pes});

	auto stream = ParseVobSubPacketStream(MakeSingleTrackIndex(), sub, 0);
	EXPECT_EQ(kSecondarySubtitleCodecDvdSubtitle, stream.codec_id);
	EXPECT_EQ(720, stream.fallback_canvas_width);
	EXPECT_EQ(480, stream.fallback_canvas_height);
	ASSERT_EQ(1u, stream.packets.size());
	EXPECT_EQ(1000000000, stream.packets[0].pts_ns);
	EXPECT_EQ(kSecondarySubtitleTimestampUnknown, stream.packets[0].dts_ns);
	EXPECT_EQ(spu, stream.packets[0].payload);
}

TEST(vobsub_packet_stream, selects_langidx_by_default) {
	auto const spu = MakeSpu();
	auto const english = MakePes(0x20, spu);
	auto japanese_spu = spu;
	japanese_spu[6] = static_cast<char>(0x5a);
	auto const japanese = MakePes(0x21, japanese_spu);
	std::string sub = MakeSector({english});
	sub += MakeSector({japanese});

	std::string idx =
		"# VobSub index file, v7 (do not modify this line!)\n"
		"langidx: 1\n"
		"id: en, index: 0\n"
		"timestamp: 00:00:01:000, filepos: 000000000\n"
		"id: ja, index: 1\n"
		"timestamp: 00:00:02:000, filepos: 000000800\n";

	auto stream = ParseVobSubPacketStream(idx, sub);
	ASSERT_EQ(1u, stream.packets.size());
	EXPECT_EQ(2000000000, stream.packets[0].pts_ns);
	EXPECT_EQ(japanese_spu, stream.packets[0].payload);
}

TEST(vobsub_packet_stream, accepts_global_delay_before_first_language_id) {
	std::string idx =
		"# VobSub index file, v7\n"
		"size: 720x480\n"
		"delay: +00:00:01:250\n"
		"id: en, index: 0\n"
		"timestamp: 00:00:02:000, filepos: 000000000\n";

	auto parsed = ParseVobSubIndex(idx);
	ASSERT_EQ(1u, parsed.tracks.size());
	ASSERT_EQ(1u, parsed.tracks[0].packets.size());
	EXPECT_EQ(3250000000, parsed.tracks[0].packets[0].pts_ns);
}

TEST(vobsub_packet_stream, normalizes_codec_private_keys_for_ffmpeg) {
	std::string idx =
		"# VobSub index file, v7\n"
		"SIZE: 720x480\n"
		"PALETTE: ";
	idx += kPalette;
	idx +=
		"\n"
		"id: en, index: 0\n"
		"timestamp: 00:00:00:000, filepos: 000000000\n";

	auto parsed = ParseVobSubIndex(idx);
	EXPECT_NE(std::string::npos, parsed.codec_private.find("size: 720x480"));
	EXPECT_NE(std::string::npos, parsed.codec_private.find("palette: 000000"));
	EXPECT_EQ(std::string::npos, parsed.codec_private.find("SIZE:"));
	EXPECT_EQ(std::string::npos, parsed.codec_private.find("PALETTE:"));
}

TEST(vobsub_packet_stream, accepts_hddvd_four_byte_spu_length) {
	std::string hd_spu("\0\0\0\0\0\x0a", 6);
	hd_spu += "data";
	auto const pes = MakePes(0x20, hd_spu);
	auto const sub = MakeSector({pes});

	auto stream = ParseVobSubPacketStream(MakeSingleTrackIndex(), sub, 0);
	ASSERT_EQ(1u, stream.packets.size());
	EXPECT_EQ(hd_spu, stream.packets[0].payload);
}

TEST(vobsub_packet_stream, rejects_bad_index_fields_and_truncated_sub_data) {
	EXPECT_THROW(ParseVobSubIndex("not an idx file"), VobSubParseError);
	EXPECT_THROW(ParseVobSubIndex(
		"# VobSub index file, v7\n"
		"id: en, index: 0\n"
		"timestamp: 00:60:00:000, filepos: 0\n"), VobSubParseError);
	EXPECT_THROW(ParseVobSubIndex(
		"# VobSub index file, v7\n"
		"id: en, index: 0\n"
		"timestamp: 00:00:00:000, filepos: xyz\n"), VobSubParseError);
	EXPECT_THROW(ParseVobSubPacketStream(MakeSingleTrackIndex(), "", 0), VobSubParseError);

	auto const spu = MakeSpu();
	auto const pes = MakePes(0x20, std::string_view(spu).substr(0, 8));
	auto const truncated = MakeSector({pes});
	EXPECT_THROW(ParseVobSubPacketStream(MakeSingleTrackIndex(), truncated, 0), VobSubParseError);
}

TEST(vobsub_packet_stream, unstopped_token_preserves_full_extraction) {
	auto const sub = MakeSubSectors(1, 0x20);
	std::stop_source source;
	auto stream = ParseVobSubPacketStream(MakeTimestampIndex(1), sub, 0, source.get_token());
	ASSERT_EQ(1u, stream.packets.size());
	EXPECT_EQ(MakeSpu(), stream.packets[0].payload);
	EXPECT_EQ(kSecondarySubtitleCodecDvdSubtitle, stream.codec_id);
	std::ofstream index_file("data/packet-cancel-roundtrip.idx", std::ios::binary);
	index_file << MakeTimestampIndex(1);
	index_file.close();
	ASSERT_TRUE(index_file.good());
	std::ofstream sub_file("data/packet-cancel-roundtrip.sub", std::ios::binary);
	sub_file.write(sub.data(), static_cast<std::streamsize>(sub.size()));
	sub_file.close();
	ASSERT_TRUE(sub_file.good());
	auto index = ReadVobSubIndex("data/packet-cancel-roundtrip.idx", source.get_token());
	ASSERT_EQ(1u, index.tracks.size());
	auto file_stream = ReadVobSubPacketStream("data/packet-cancel-roundtrip.idx", 0, source.get_token());
	ASSERT_EQ(1u, file_stream.packets.size());
	EXPECT_EQ(MakeSpu(), file_stream.packets.front().payload);
}

// The index line loop must observe a stop request before it walks into the
// malformed line: pre-stopped parses surface UserCancelException while the
// unstopped oracle run proves the malformed line is otherwise reached.
TEST(vobsub_packet_stream, cancelled_index_parse_never_reaches_malformed_timestamp) {
	std::string idx = MakeTimestampIndex(256);
	idx += "timestamp: 00:60:00:000, filepos: 0\n"; // Minute 60 is malformed.

	EXPECT_THROW(ParseVobSubIndex(idx), VobSubParseError);

	std::stop_source source;
	source.request_stop();
	EXPECT_THROW(ParseVobSubIndex(idx, source.get_token()), agi::UserCancelException);
}

// The packet loop must observe a stop request before it reaches the packet
// whose PES is missing: pre-stopped parses surface UserCancelException while
// the unstopped oracle run proves extraction otherwise fails at that packet.
TEST(vobsub_packet_stream, cancelled_packet_extraction_never_reaches_missing_pes) {
	auto sub = MakeSubSectors(2, 0x20);
	sub += MakeSector({MakePes(0x21, MakeSpu())}); // Third packet: wrong language.
	auto const idx = MakeTimestampIndex(3);

	EXPECT_THROW(ParseVobSubPacketStream(idx, sub, 0), VobSubParseError);

	std::stop_source source;
	source.request_stop();
	EXPECT_THROW(ParseVobSubPacketStream(idx, sub, 0, source.get_token()), agi::UserCancelException);
}

TEST(vobsub_packet_stream, cancelled_reads_do_not_open_index_or_companion_files) {
	agi::fs::path const missing = "data/parser-cancel-missing.idx";
	ASSERT_FALSE(agi::fs::FileExists(missing));
	std::stop_source source;
	source.request_stop();
	EXPECT_THROW(ReadVobSubIndex(missing, source.get_token()), agi::UserCancelException);
	EXPECT_THROW(ReadVobSubPacketStream(missing, 0, source.get_token()), agi::UserCancelException);
}
