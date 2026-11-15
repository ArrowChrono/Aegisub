#pragma once

#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/io.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <stop_token>
#include <string>
#include <string_view>

namespace secondary_subtitle_packet_io {

inline uint16_t ReadBigEndian16(std::string_view data, size_t offset) {
	return static_cast<uint16_t>(
		(static_cast<uint16_t>(static_cast<unsigned char>(data[offset])) << 8)
		| static_cast<uint16_t>(static_cast<unsigned char>(data[offset + 1])));
}

inline uint32_t ReadBigEndian32(std::string_view data, size_t offset) {
	return (static_cast<uint32_t>(static_cast<unsigned char>(data[offset])) << 24)
		| (static_cast<uint32_t>(static_cast<unsigned char>(data[offset + 1])) << 16)
		| (static_cast<uint32_t>(static_cast<unsigned char>(data[offset + 2])) << 8)
		| static_cast<uint32_t>(static_cast<unsigned char>(data[offset + 3]));
}

inline void CheckCancelled(std::stop_token const& stop) {
	if (stop.stop_requested())
		throw agi::UserCancelException("Secondary subtitle input cancelled");
}

inline std::string ReadStream(std::istream& input, agi::fs::path const& filename, std::stop_token const& stop = {}) {
	std::array<char, 65536> chunk;
	std::string data;
	for (;;) {
		CheckCancelled(stop);
		input.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
		CheckCancelled(stop);
		if (input.bad() || (input.fail() && !input.eof()))
			throw agi::io::IOFatal("Failed while reading " + agi::fs::PathToString(filename));
		data.append(chunk.data(), static_cast<size_t>(input.gcount()));
		if (input.eof()) {
			CheckCancelled(stop);
			return data;
		}
	}
}

inline std::string ReadFile(agi::fs::path const& filename, std::stop_token const& stop = {}) {
	CheckCancelled(stop);
	auto input = agi::io::Open(filename, true);
	return ReadStream(*input, filename, stop);
}

} // namespace secondary_subtitle_packet_io
