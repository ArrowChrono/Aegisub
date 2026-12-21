#include <main.h>

#include "../../src/include/aegisub/subtitles_provider.h"
#include "../../src/secondary_subtitle_decoder.h"

#include <libaegisub/exception.h>

namespace {
void CheckBitmap(std::shared_ptr<SecondarySubtitlePacketStream> const& stream, int alpha) {
	ASSERT_TRUE(secondary_subtitle_decoder::IsAvailable(stream->codec_id));
	auto provider = secondary_subtitle_decoder::Create(stream);
	for (bool flipped : {false, true}) {
		SubtitleOverlayStorage storage;
		storage.Reset(3, 2, flipped);
		auto overlay = storage.MakeView(true);
		ASSERT_TRUE(provider->RenderOverlay({}, overlay, 1.0));
		EXPECT_EQ("Kasane", provider->GetDebugName());
		EXPECT_TRUE(overlay.has_visible_content);
		EXPECT_EQ(alpha, storage.pixels[(flipped ? storage.pitch : 0) + 3]);
		ASSERT_TRUE(provider->RenderOverlay({}, overlay, 0.999999999));
		EXPECT_FALSE(overlay.has_visible_content);
		EXPECT_EQ(std::vector<unsigned char>(24), storage.pixels);
	}
}
}

TEST(secondary_subtitle_decoder, pgs_random_seek_and_flipped_overlay) {
	auto stream = std::make_shared<SecondarySubtitlePacketStream>();
	stream->codec_id = kSecondarySubtitleCodecHdmvPgs;
	// A single two-colour 2x2 object on a 3x2 canvas, top left alpha 128.
	unsigned char data[] = {
		22, 0, 19, 0, 3, 0, 2, 16, 0, 0, 128, 0, 0, 1, 0, 0, 0, 64, 0, 0, 0, 0,
		20, 0, 12, 0, 0, 1, 81, 240, 90, 128, 2, 145, 34, 54, 160,
		21, 0, 19, 0, 0, 0, 192, 0, 0, 12, 0, 2, 0, 2, 1, 2, 0, 0, 2, 1, 0, 0, 128, 0, 0};
	auto& packet = stream->packets.emplace_back();
	packet.pts_ns = 1000000000;
	packet.payload.assign(reinterpret_cast<char const *>(data), sizeof(data));
	CheckBitmap(stream, 128);
}

TEST(secondary_subtitle_decoder, dvd_uses_dts_and_idx_canvas) {
	auto stream = std::make_shared<SecondarySubtitlePacketStream>();
	stream->codec_id = kSecondarySubtitleCodecDvdSubtitle;
	stream->codec_private = "size: 3x2\n";
	unsigned char data[] = {0, 36, 0, 6, 0x90, 0x90, 0, 0, 0, 30, 3, 0, 16, 4, 0, 240, 5, 0, 0, 1, 0, 0, 1, 6, 0, 4, 0, 5, 1, 255, 0, 90, 0, 30, 2, 255};
	auto& packet = stream->packets.emplace_back();
	packet.dts_ns = 1000000000;
	packet.payload.assign(reinterpret_cast<char const *>(data), sizeof(data));
	CheckBitmap(stream, 255);
}

TEST(secondary_subtitle_decoder, truncated_packet_remains_a_decode_error) {
	auto stream = std::make_shared<SecondarySubtitlePacketStream>();
	stream->codec_id = kSecondarySubtitleCodecHdmvPgs;
	stream->packets.emplace_back().payload = "\x16";
	auto provider = secondary_subtitle_decoder::Create(stream);
	SubtitleOverlayStorage storage;
	storage.Reset(3, 2, false);
	auto overlay = storage.MakeView(true);
	for (int i = 0; i < 2; ++i) {
		EXPECT_THROW(provider->RenderOverlay({}, overlay, 0), agi::InternalError);
	}
}
