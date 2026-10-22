#include "project_input_plan.h"

#include <libaegisub/charset_conv.h>
#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/line_iterator.h>
#include <libaegisub/string_utils.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace aegisub::project_input {

namespace detail {

enum class MediaKind : std::uint8_t { None,
									  Video,
									  Audio };

MediaKind ClassifyMedia(std::string_view extension) {
	static constexpr std::array<std::string_view, 21> video_extensions{
		".asf", ".avi", ".avs", ".d2v", ".h264", ".hevc", ".m2ts", ".m4v", ".mkv", ".mov", ".mp4", ".mpeg", ".mpg", ".ogm", ".rm", ".rmvb", ".ts", ".webm", ".wmv", ".y4m", ".yuv"};
	static constexpr std::array<std::string_view, 14> audio_extensions{
		".aac", ".ac3", ".ape", ".dts", ".eac3", ".flac", ".m4a", ".mka", ".mp3", ".ogg", ".opus", ".w64", ".wav", ".wma"};
	if (std::ranges::binary_search(video_extensions, extension))
		return MediaKind::Video;
	if (std::ranges::binary_search(audio_extensions, extension))
		return MediaKind::Audio;
	return MediaKind::None;
}

enum class TimelineKind : std::uint8_t { None,
										 Timecodes,
										 Keyframes };

TimelineKind ProbeTimeline(agi::fs::path const& path) {
	auto stream = agi::io::OpenInputFileStream(path, std::ios::binary);
	if (!stream)
		return TimelineKind::None;
	std::array<char, 4096> buffer{};
	stream.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
	if (stream.bad())
		return TimelineKind::None;
	std::string_view bytes(buffer.data(), static_cast<std::size_t>(stream.gcount()));
	char const *encoding = "utf-8";
	if (bytes.starts_with(std::string_view("\x00\x00\xFE\xFF", 4))) {
		encoding = "utf-32be";
		bytes.remove_prefix(4);
	}
	else if (bytes.starts_with(std::string_view("\xFF\xFE\x00\x00", 4))) {
		encoding = "utf-32le";
		bytes.remove_prefix(4);
	}
	else if (bytes.starts_with("\xEF\xBB\xBF"))
		bytes.remove_prefix(3);
	else if (bytes.starts_with("\xFE\xFF")) {
		encoding = "utf-16be";
		bytes.remove_prefix(2);
	}
	else if (bytes.starts_with("\xFF\xFE")) {
		encoding = "utf-16le";
		bytes.remove_prefix(2);
	}
	std::string header;
	try {
		std::istringstream prefix{std::string(bytes)};
		header = *agi::line_iterator<std::string>(prefix, encoding);
		header = agi::charset::IconvWrapper("utf-8", "utf-8", false).Convert(header);
	}
	catch (agi::charset::BadInput const&) {
		return TimelineKind::None;
	}
	if (header.find('\0') != std::string::npos)
		return TimelineKind::None;
	if (header == "# timecode format v1" || header == "# timecode format v2" || header.starts_with("Assume "))
		return TimelineKind::Timecodes;
	if (header == "# keyframe format v1" ||
		header.starts_with("# XviD 2pass stat file") ||
		header.starts_with("# ffmpeg 2-pass log file, using xvid codec") ||
		header.starts_with("# avconv 2-pass log file, using xvid codec") ||
		header.starts_with("##map version") || header.starts_with("#options:"))
		return TimelineKind::Keyframes;
	return TimelineKind::None;
}
}

bool IsStandaloneMediaStartup(agi::fs::path const& path, bool explicit_media) {
	auto extension = agi::fs::PathToString(path.extension());
	agi::util::strings::to_lower_inplace(extension);
	return (explicit_media || (extension != ".mkv" && extension != ".mka")) && detail::ClassifyMedia(extension) != detail::MediaKind::None;
}

Plan Build(std::vector<agi::fs::path> paths) {
	for (auto& path : paths) {
		if (path.empty())
			throw std::invalid_argument("Project input path must be nonempty");
		path = std::filesystem::absolute(path).lexically_normal();
	}
	Plan plan;
	plan.subtitles.reserve(paths.size());
	for (auto& path : paths) {
		auto extension = agi::fs::PathToString(path.extension());
		agi::util::strings::to_lower_inplace(extension);
		auto const media = detail::ClassifyMedia(extension);
		if (media == detail::MediaKind::Video) {
			if (!plan.video)
				plan.video = std::move(path);
			continue;
		}
		if (media == detail::MediaKind::Audio) {
			if (!plan.audio)
				plan.audio = std::move(path);
			continue;
		}
		if (extension == ".txt" || extension == ".log") {
			auto const kind = detail::ProbeTimeline(path);
			if (kind == detail::TimelineKind::Timecodes) {
				if (!plan.timecodes)
					plan.timecodes = std::move(path);
				continue;
			}
			if (kind == detail::TimelineKind::Keyframes) {
				if (!plan.keyframes)
					plan.keyframes = std::move(path);
				continue;
			}
		}
		plan.subtitles.push_back(std::move(path));
	}
	return plan;
}

}
