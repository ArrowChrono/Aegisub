#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/mkv_wrap_common.h"
#include "../../src/mkv_wrap.h"
#include "../../src/ui_services.h"

#include <libaegisub/fs.h>

#include <zlib.h>

#include <array>
#include <limits>
#include <memory>
#include <stop_token>
#include <stdexcept>

namespace {
std::string CompressZlib(std::string_view input) {
	if (input.empty())
		return {};
	if (input.size() > std::numeric_limits<uInt>::max())
		throw std::runtime_error("input too large for test compressor");

	z_stream stream{};
	if (deflateInit(&stream, Z_DEFAULT_COMPRESSION) != Z_OK)
		throw std::runtime_error("deflateInit failed");

	stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.data()));
	stream.avail_in = static_cast<uInt>(input.size());

	std::string output;
	std::array<char, 256> chunk;

	for (;;) {
		stream.next_out = reinterpret_cast<Bytef *>(chunk.data());
		stream.avail_out = static_cast<uInt>(chunk.size());
		auto const code = deflate(&stream, Z_FINISH);
		if (code != Z_OK && code != Z_STREAM_END) {
			deflateEnd(&stream);
			throw std::runtime_error("deflate failed");
		}

		output.append(chunk.data(), chunk.size() - stream.avail_out);
		if (code == Z_STREAM_END)
			break;
	}

	deflateEnd(&stream);
	return output;
}

#if AEGISUB_MATROSKA_PARSING
struct BitmapCancelState {
	std::stop_source source;
	int cancel_on_progress = 0;
	int progress_calls = 0;
};

class BitmapCancelSink final : public agi::ProgressSink {
	BitmapCancelState& state;

	public:
	explicit BitmapCancelSink(BitmapCancelState& state) : state(state) {}
	void SetIndeterminate() override {}
	void SetTitle(std::string const&) override {}
	void SetMessage(std::string const&) override {}
	void Log(std::string const&) override {}
	bool IsCancelled() override { return false; }
	void SetProgress(int64_t, int64_t) override {
		if (++state.progress_calls == state.cancel_on_progress)
			state.source.request_stop();
	}
};

class BitmapCancelRunner final : public agi::BackgroundRunner {
	std::shared_ptr<BitmapCancelState> state;

	public:
	explicit BitmapCancelRunner(std::shared_ptr<BitmapCancelState> state) : state(std::move(state)) {}
	void Run(std::function<void(agi::ProgressSink *)> task) override {
		BitmapCancelSink sink(*state);
		task(&sink);
	}
};

class BitmapCancelFactory final : public agi::BackgroundRunnerFactory {
	std::shared_ptr<BitmapCancelState> state;

	public:
	explicit BitmapCancelFactory(std::shared_ptr<BitmapCancelState> state) : state(std::move(state)) {}
	std::unique_ptr<agi::BackgroundRunner> Create(std::string const&, std::string const&) override {
		return std::make_unique<BitmapCancelRunner>(state);
	}
};

agi::fs::path BitmapCancelFixture() {
	return agi::fs::PathFromString(AEGISUB_PROJECT_SOURCE_DIR) / "tests/fixtures/subtitle-intake/bitmap-cancel.mkv";
}
#endif
}

TEST(mkv_wrap_common, classify_supported_codecs) {
	EXPECT_EQ(MkvTextSubtitleCodec::Ass, ClassifyMkvTextSubtitleCodec("S_TEXT/ASS"));
	EXPECT_EQ(MkvTextSubtitleCodec::Ssa, ClassifyMkvTextSubtitleCodec("S_TEXT/SSA"));
	EXPECT_EQ(MkvTextSubtitleCodec::Utf8, ClassifyMkvTextSubtitleCodec("S_TEXT/UTF8"));
	EXPECT_EQ(MkvTextSubtitleCodec::Unsupported, ClassifyMkvTextSubtitleCodec("S_TEXT/WEBVTT"));
}

TEST(mkv_wrap_common, classify_supported_bitmap_codecs) {
	EXPECT_EQ(MkvBitmapSubtitleCodec::HdmvPgs, ClassifyMkvBitmapSubtitleCodec("S_HDMV/PGS"));
	EXPECT_EQ(MkvBitmapSubtitleCodec::VobSub, ClassifyMkvBitmapSubtitleCodec("S_VOBSUB"));
	EXPECT_TRUE(IsSupportedMkvBitmapSubtitleCodec("S_HDMV/PGS"));
	EXPECT_TRUE(IsSupportedMkvBitmapSubtitleCodec("S_VOBSUB"));
	EXPECT_FALSE(IsSupportedMkvBitmapSubtitleCodec("S_TEXT/ASS"));
}

TEST(mkv_wrap_common, maps_bitmap_codecs_to_secondary_decoder_ids) {
	EXPECT_EQ(std::string_view("hdmv-pgs"), GetSecondarySubtitleCodecId(MkvBitmapSubtitleCodec::HdmvPgs));
	EXPECT_EQ(std::string_view("dvd-subtitle"), GetSecondarySubtitleCodecId(MkvBitmapSubtitleCodec::VobSub));
	EXPECT_TRUE(GetSecondarySubtitleCodecId(MkvBitmapSubtitleCodec::Unsupported).empty());
}

TEST(mkv_wrap_common, classify_track_types) {
	EXPECT_EQ(MkvTrackType::Video, ClassifyMkvTrackType(0x1));
	EXPECT_EQ(MkvTrackType::Audio, ClassifyMkvTrackType(0x2));
	EXPECT_EQ(MkvTrackType::Subtitle, ClassifyMkvTrackType(0x11));
	EXPECT_EQ(MkvTrackType::Other, ClassifyMkvTrackType(0x20));
}

TEST(mkv_wrap_common, subtitle_track_importability_requires_supported_codec_and_encodings) {
	MkvTrackInfo track;
	track.type = MkvTrackType::Subtitle;
	track.subtitle_codec = MkvTextSubtitleCodec::Ass;
	EXPECT_TRUE(IsImportableMkvSubtitleTrack(track));

	track.subtitle_codec = MkvTextSubtitleCodec::Unsupported;
	EXPECT_FALSE(IsImportableMkvSubtitleTrack(track));

	track.subtitle_codec = MkvTextSubtitleCodec::Utf8;
	track.unsupported_content_encoding_reason = "encrypted";
	EXPECT_FALSE(IsImportableMkvSubtitleTrack(track));
}

TEST(mkv_wrap_common, preferred_language_uses_ietf_when_available) {
	MkvTrackInfo track;
	track.language = "eng";
	EXPECT_EQ("eng", GetPreferredMkvTrackLanguage(track));

	track.language_ietf = "en-US";
	EXPECT_EQ("en-US", GetPreferredMkvTrackLanguage(track));
}

TEST(mkv_wrap_common, describe_track_includes_codec_language_and_name) {
	MkvTrackInfo track;
	track.track_number = 7;
	track.codec_id = "A_OPUS";
	track.language_ietf = "es-419";
	track.name = "Spanish, Latin America";

	EXPECT_EQ("7 (A_OPUS es-419): Spanish, Latin America", DescribeMkvTrack(track));
}

TEST(mkv_wrap_common, format_audio_channel_count_formats_basic_common_cases) {
	EXPECT_EQ("", FormatMkvAudioChannelCount(std::nullopt));
	EXPECT_EQ("1 ch", FormatMkvAudioChannelCount(1));
	EXPECT_EQ("2 ch", FormatMkvAudioChannelCount(2));
	EXPECT_EQ("6 ch", FormatMkvAudioChannelCount(6));
}

TEST(mkv_wrap_common, split_codec_private_lines_on_crlf_and_lf) {
	auto const lines = SplitMkvCodecPrivateLines("[Script Info]\r\nTitle: Test\n\n[V4+ Styles]\r\n");

	ASSERT_EQ(3u, lines.size());
	EXPECT_EQ("[Script Info]", lines[0]);
	EXPECT_EQ("Title: Test", lines[1]);
	EXPECT_EQ("[V4+ Styles]", lines[2]);
}

TEST(mkv_wrap_common, parse_ass_packet_uses_read_order_and_layer) {
	auto const line = ParseMkvTextSubtitlePacket(MkvTextSubtitleCodec::Ass, "17,3,Default,,0,0,0,,Hello", 1000, 2500, 0);

	ASSERT_TRUE(line.has_value());
	EXPECT_EQ(17, line->sort_key);
	EXPECT_EQ("Dialogue: 3,0:00:01.000,0:00:02.500,Default,,0,0,0,,Hello", line->line);
}

TEST(mkv_wrap_common, parse_ass_packet_preserves_exact_millisecond_boundaries) {
	auto const line = ParseMkvTextSubtitlePacket(MkvTextSubtitleCodec::Ass, "17,3,Default,,0,0,0,,Hello", 1001, 2509, 0);

	ASSERT_TRUE(line.has_value());
	AssDialogue parsed(line->line);
	EXPECT_EQ(1001, parsed.Start.GetMillisecond());
	EXPECT_EQ(2509, parsed.End.GetMillisecond());
}

TEST(mkv_wrap_common, parse_ass_packet_rejects_bad_numeric_fields) {
	EXPECT_FALSE(ParseMkvTextSubtitlePacket(MkvTextSubtitleCodec::Ass, "bad,3,Default,,0,0,0,,Hello", 0, 1000, 0).has_value());
	EXPECT_FALSE(ParseMkvTextSubtitlePacket(MkvTextSubtitleCodec::Ass, "1,bad,Default,,0,0,0,,Hello", 0, 1000, 0).has_value());
	EXPECT_FALSE(ParseMkvTextSubtitlePacket(MkvTextSubtitleCodec::Ass, "1", 0, 1000, 0).has_value());
}

TEST(mkv_wrap_common, parse_utf8_packet_escapes_newlines) {
	auto const line = ParseMkvTextSubtitlePacket(MkvTextSubtitleCodec::Utf8, "Line 1\r\nLine 2\nLine 3", 50, 3050, 9);

	ASSERT_TRUE(line.has_value());
	EXPECT_EQ(9, line->sort_key);
	EXPECT_EQ("Dialogue: 0,0:00:00.050,0:00:03.050,Default,,0,0,0,,Line 1\\NLine 2\\NLine 3", line->line);
}

TEST(mkv_wrap_common, decode_content_encoded_data_handles_no_encodings) {
	std::string error;
	auto const decoded = DecodeMkvContentEncodedData("plain", {}, MkvContentEncodingTarget::Block, &error);

	ASSERT_TRUE(decoded.has_value());
	EXPECT_EQ("plain", *decoded);
	EXPECT_TRUE(error.empty());
}

TEST(mkv_wrap_common, decode_content_encoded_data_inflates_zlib_packets) {
	std::string error;
	std::vector<MkvContentEncoding> const encodings{
		{0, kMkvContentEncodingScopeBlock, MkvContentEncodingAlgorithm::Zlib, {}}
	};

	auto const decoded = DecodeMkvContentEncodedData(CompressZlib("Dialogue payload"), encodings, MkvContentEncodingTarget::Block, &error);

	ASSERT_TRUE(decoded.has_value());
	EXPECT_EQ("Dialogue payload", *decoded);
	EXPECT_TRUE(error.empty());
}

TEST(mkv_wrap_common, decode_content_encoded_data_restores_header_stripping) {
	std::string error;
	std::vector<MkvContentEncoding> const encodings{
		{0, kMkvContentEncodingScopeBlock, MkvContentEncodingAlgorithm::HeaderStripping, "prefix"}
	};

	auto const decoded = DecodeMkvContentEncodedData("payload", encodings, MkvContentEncodingTarget::Block, &error);

	ASSERT_TRUE(decoded.has_value());
	EXPECT_EQ("prefixpayload", *decoded);
	EXPECT_TRUE(error.empty());
}

TEST(mkv_wrap_common, decode_content_encoded_data_applies_descending_order) {
	std::string error;
	std::vector<MkvContentEncoding> const encodings{
		{0, kMkvContentEncodingScopeBlock, MkvContentEncodingAlgorithm::HeaderStripping, "prefix"},
		{1, kMkvContentEncodingScopeBlock, MkvContentEncodingAlgorithm::Zlib, {}}
	};

	auto const decoded = DecodeMkvContentEncodedData(CompressZlib("payload"), encodings, MkvContentEncodingTarget::Block, &error);

	ASSERT_TRUE(decoded.has_value());
	EXPECT_EQ("prefixpayload", *decoded);
	EXPECT_TRUE(error.empty());
}

TEST(mkv_wrap_common, decode_content_encoded_data_respects_target_scope) {
	std::string error;
	std::vector<MkvContentEncoding> const encodings{
		{0, kMkvContentEncodingScopePrivate, MkvContentEncodingAlgorithm::HeaderStripping, "prefix"}
	};

	auto const block = DecodeMkvContentEncodedData("payload", encodings, MkvContentEncodingTarget::Block, &error);
	ASSERT_TRUE(block.has_value());
	EXPECT_EQ("payload", *block);

	auto const priv = DecodeMkvContentEncodedData("payload", encodings, MkvContentEncodingTarget::Private, &error);
	ASSERT_TRUE(priv.has_value());
	EXPECT_EQ("prefixpayload", *priv);
}

TEST(mkv_wrap_common, decode_content_encoded_data_rejects_unsupported_algorithms) {
	std::string error;
	std::vector<MkvContentEncoding> const encodings{
		{0, kMkvContentEncodingScopeBlock, MkvContentEncodingAlgorithm::Unsupported, {}}
	};

	auto const decoded = DecodeMkvContentEncodedData("payload", encodings, MkvContentEncodingTarget::Block, &error);

	EXPECT_FALSE(decoded.has_value());
	EXPECT_EQ("unsupported content encoding algorithm", error);
}

TEST(matroska_bitmap_cancellation, pre_stopped_scan_does_not_open_the_input) {
	agi::fs::path const missing = "data/parser-cancel-missing.mkv";
	ASSERT_FALSE(agi::fs::FileExists(missing));
	std::stop_source source;
	source.request_stop();
	EXPECT_THROW(MatroskaWrapper::ScanTracks(missing, source.get_token()), agi::UserCancelException);
}

TEST(matroska_bitmap_cancellation, pre_stopped_request_does_not_open_the_input) {
	agi::fs::path const missing = "data/parser-cancel-missing.mkv";
	ASSERT_FALSE(agi::fs::FileExists(missing));
	std::stop_source source;
	source.request_stop();
	EXPECT_THROW(MatroskaWrapper::GetBitmapSubtitlePacketsForTrack(missing, 1, {}, source.get_token()), agi::UserCancelException);
}

#if AEGISUB_MATROSKA_PARSING
TEST(matroska_bitmap_cancellation, unstopped_request_returns_every_authored_packet) {
	auto state = std::make_shared<BitmapCancelState>();
	auto factory = std::make_shared<BitmapCancelFactory>(state);
	auto stream = MatroskaWrapper::GetBitmapSubtitlePacketsForTrack(BitmapCancelFixture(), 1, factory, state->source.get_token());
	ASSERT_EQ(3u, stream.packets.size());
	EXPECT_EQ("hdmv-pgs", stream.codec_id);
	for (size_t index = 0; index < 3; ++index) {
		EXPECT_EQ(static_cast<int64_t>(index) * 1000000000, stream.packets[index].pts_ns);
		EXPECT_EQ(82u, stream.packets[index].payload.size());
	}
	EXPECT_EQ(4, state->progress_calls);
}

TEST(matroska_bitmap_cancellation, token_requested_after_first_packet_aborts_inside_extraction) {
	auto state = std::make_shared<BitmapCancelState>();
	state->cancel_on_progress = 2;
	auto factory = std::make_shared<BitmapCancelFactory>(state);
	EXPECT_THROW(MatroskaWrapper::GetBitmapSubtitlePacketsForTrack(BitmapCancelFixture(), 1, factory, state->source.get_token()), agi::UserCancelException);
	EXPECT_EQ(2, state->progress_calls);
	EXPECT_TRUE(state->source.stop_requested());
}

TEST(matroska_bitmap_cancellation, token_requested_after_final_packet_prevents_success_publication) {
	auto state = std::make_shared<BitmapCancelState>();
	state->cancel_on_progress = 4;
	auto factory = std::make_shared<BitmapCancelFactory>(state);
	EXPECT_THROW(MatroskaWrapper::GetBitmapSubtitlePacketsForTrack(BitmapCancelFixture(), 1, factory, state->source.get_token()), agi::UserCancelException);
	EXPECT_EQ(4, state->progress_calls);
	EXPECT_TRUE(state->source.stop_requested());
}

TEST(matroska_bitmap_cancellation, invalid_track_keeps_its_original_error_without_cancellation) {
	EXPECT_THROW(MatroskaWrapper::GetBitmapSubtitlePacketsForTrack(BitmapCancelFixture(), 99), MatroskaException);
	auto const malformed = agi::fs::PathFromString(AEGISUB_PROJECT_SOURCE_DIR) / "tests/fixtures/subtitle-intake/corrupt.mks";
	EXPECT_THROW(MatroskaWrapper::GetBitmapSubtitlePacketsForTrack(malformed, 1), MatroskaException);
}
#endif
