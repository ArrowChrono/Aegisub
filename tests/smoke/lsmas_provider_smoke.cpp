// Exercise the application provider boundary, including real decode and random seeks.
#include "audio_provider_factory.h"
#include "include/aegisub/video_provider.h"
#include "lsmas_native_api.h"
#include "video_frame.h"
#include "video_provider_manager.h"
#include <libaegisub/audio/provider.h>
#include <libaegisub/fs.h>
#include <algorithm>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

int main(int argc, char **argv) {
	bool const check_bgr24 = argc == 3 && std::string_view(argv[1]) == "--bgr24";
	if (argc != 2 && !check_bgr24) {
		std::cerr << "usage: lsmas-provider-smoke <video-with-audio> | --bgr24 <untagged-bgr24-video>\n";
		return 2;
	}
	try {
		auto path = agi::fs::PathFromString(argv[check_bgr24 ? 2 : 1]);
		auto video = VideoProviderFactory::GetProviderWithPreferred(path, {}, "LsmasNative", nullptr, {}, size_t{0});
		if (!video || video->GetDecoderName() != "LsmasNative" || video->GetFrameCount() < 2)
			throw std::runtime_error("LsmasNative video was not selected or has no frames");
		if (check_bgr24) {
			SourceFrame native;
			std::shared_ptr<void> owner;
			if (!video->GetNativeFrame(0, native, owner) || !native.IsValid()
				|| native.native_format.format_namespace != SourceFrameNativeFormatNamespace::FFmpegAVPixelFormat
				|| native.native_format.format_id != 3) { // AV_PIX_FMT_BGR24
				throw std::runtime_error("expected a native BGR24 frame");
			}
			if (video->GetColorMetadata().range != SourceFrameColorRange::Full
				|| native.color.range != SourceFrameColorRange::Full) {
				throw std::runtime_error("untagged BGR24 must report full range in stream and frame metadata");
			}
			std::cout << "native BGR24 range=full\n";
			return 0;
		}
		auto const source_range = video->GetRealColorMetadata().range;
		for (auto mode : {SourceFrameOutputMode::Native, SourceFrameOutputMode::Bgra8, SourceFrameOutputMode::Native}) {
			if (!video->SetOutputMode(mode)) {
				throw std::runtime_error("could not switch LsmasNative output mode");
			}
			auto const expected = mode == SourceFrameOutputMode::Bgra8 ? SourceFrameColorRange::Full : source_range;
			if (video->GetColorMetadata().range != expected || video->GetRealColorMetadata().range != source_range) {
				throw std::runtime_error("incorrect render or source range after LsmasNative output mode switch");
			}
		}
		VideoFrame first, last, again;
		video->GetFrame(0, first);
		video->GetFrame(video->GetFrameCount() - 1, last);
		video->GetFrame(0, again);
		if (first.data.empty() || last.data.empty() || first.width != static_cast<size_t>(video->GetWidth()) || first.height != static_cast<size_t>(video->GetHeight()))
			throw std::runtime_error("video decode returned invalid frame storage");
		if (first.data != again.data)
			throw std::runtime_error("random video seek changed decoded frame zero");
		auto audio = GetAudioProviderWithPreferred(path, "LsmasNative", nullptr, {});
		if (!audio || GetLastAudioProviderSelectionReport().selected_provider != "LsmasNative")
			throw std::runtime_error("audio silently selected a different provider");
		if (audio->GetChannels() < 1 || audio->GetSampleRate() < 1 || audio->GetNumSamples() < 4096)
			throw std::runtime_error("audio decode returned invalid properties");
		constexpr int count = 1024;
		std::vector<int16_t> start(count), tail(count), repeat(count);
		audio->GetInt16MonoAudioChecked(start.data(), 0, count);
		audio->GetInt16MonoAudioChecked(tail.data(), audio->GetNumSamples() - count, count);
		audio->GetInt16MonoAudioChecked(repeat.data(), 0, count);
		if (std::ranges::all_of(start, [](auto x) { return x == 0; }) || std::ranges::all_of(tail, [](auto x) { return x == 0; }))
			throw std::runtime_error("fixture audio is unexpectedly silent");
		if (start != repeat)
			throw std::runtime_error("random audio seek changed decoded starting samples");
		std::cout << "runtime=" << lsmas::GetLoadedLibrary() << '\n'
				  << "video=" << video->GetWidth() << 'x' << video->GetHeight() << " frames=" << video->GetFrameCount() << '\n'
				  << "audio=" << audio->GetSampleRate() << "Hz channels=" << audio->GetChannels() << " samples=" << audio->GetNumSamples() << '\n'
				  << "decode-and-random-seek=passed\n";
	}
	catch (std::exception const& error) {
		std::cerr << "lsmas-provider-smoke: " << error.what() << '\n';
		return 1;
	}
}
