// Copyright (c) 2011, Thomas Goyne <plorkyeran@aegisub.org>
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

/// @file keyframe.cpp
/// @see keyframe.h
/// @ingroup libaegisub
///

#include "libaegisub/keyframe.h"

#include "libaegisub/io.h"
#include "libaegisub/line_iterator.h"
#include "libaegisub/scope_exit.h"
#include "libaegisub/string_utils.h"

#include <algorithm>
#include <functional>
#include <stdexcept>
#include <utility>

namespace {
std::vector<int> agi_keyframes(std::istream &file) {
	double fps;
	std::string fps_str;
	if (!(file >> fps_str >> fps) || fps_str != "fps")
		throw agi::keyframe::Error("Invalid keyframe frame rate");

	std::vector<int> frames;
	for (auto const& line : agi::line_iterator<std::string>(file)) {
		auto text = agi::util::strings::trim_copy(line);
		if (text.empty()) continue;
		int frame;
		if (!agi::util::strings::parse_integer(text, frame))
			throw agi::keyframe::Error("Expected nonnegative keyframes in ascending order");
		if (frames.empty() || frame != frames.back())
			frames.push_back(frame);
	}
	return frames;
}

std::vector<int> other_keyframes(std::istream &file, char (*func)(std::string const&)) {
	int count = 0;
	std::vector<int> ret;
	agi::line_iterator<std::string> end;
	for (auto line : agi::line_iterator<std::string>(file)) {
		char c = tolower(func(line));
		if (c == 'i')
			ret.push_back(count++);
		else if (c == 'p' || c == 'b')
			++count;
	}
	return ret;
}

char xvid(std::string const& line) {
	return line.empty() ? 0 : line[0];
}

char divx(std::string const& line) {
	char chrs[] = "IPB";
	for (int i = 0; i < 3; ++i) {
		std::string::size_type pos = line.find(chrs[i]);
		if (pos != line.npos)
			return line[pos];
	}
	return 0;
}

char x264(std::string const& line) {
	std::string::size_type pos = line.find("type:");
	if (pos == line.npos || pos + 5 >= line.size()) return 0;
	return line[pos + 5];
}
}

namespace agi { namespace keyframe {
List::List(std::vector<int> values) : frames(std::move(values)) {
	if ((!frames.empty() && frames.front() < 0) ||
		std::ranges::adjacent_find(frames, std::greater_equal<>()) != frames.end())
		throw std::invalid_argument("Expected nonnegative keyframes in strictly ascending order");
}

void Save(agi::fs::path const& filename, List const& keyframes) {
	io::Save file(filename);
	auto cancel = agi::make_scope_exit([&] { file.Cancel(); });
	std::ostream& of = file.Get();
	of << "# keyframe format v1" << std::endl;
	of << "fps " << 0 << std::endl;
	std::ranges::copy(keyframes.Frames(), std::ostream_iterator<int>(of, "\n"));
	file.Close();
	cancel.release();
}

static std::vector<int> parse(std::istream& is) {
	std::string header;
	getline(is, header);

	if (header == "# keyframe format v1") return agi_keyframes(is);
	if (agi::util::strings::starts_with(header, "# XviD 2pass stat file")) return other_keyframes(is, xvid);
	if (agi::util::strings::starts_with(header, "# ffmpeg 2-pass log file, using xvid codec")) return other_keyframes(is, xvid);
	if (agi::util::strings::starts_with(header, "# avconv 2-pass log file, using xvid codec")) return other_keyframes(is, xvid);
	if (agi::util::strings::starts_with(header, "##map version")) return other_keyframes(is, divx);
	if (agi::util::strings::starts_with(header, "#options:")) return other_keyframes(is, x264);

	throw Error("Unknown keyframe format");
}

List Load(agi::fs::path const& filename) {
	auto file = io::Open(filename);
	file->exceptions(std::ios::badbit);
	try {
		return List(parse(*file));
	}
	catch (std::invalid_argument const& error) {
		throw Error(error.what());
	}
	catch (std::ios_base::failure const& error) {
		throw io::IOError(error.what());
	}
}
} }
