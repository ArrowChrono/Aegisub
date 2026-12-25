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

#include "util.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

namespace util {
bool test_flag(char const* name) {
#ifdef _MSC_VER
	char value[2]{};
	std::size_t size = 0;
	return getenv_s(&size, value, sizeof value, name) == 0 && value[0] == '1';
#else
	auto const* value = std::getenv(name);
	return value && value[0] == '1' && value[1] == '\0';
#endif
}

std::string read_default_config(char const* file) {
	std::ifstream stream;
	stream.exceptions(std::ios::failbit | std::ios::badbit);
	stream.open(std::filesystem::path(AEGISUB_PROJECT_SOURCE_DIR) / "src/libresrc" / file, std::ios::binary);
	return {std::istreambuf_iterator<char>(stream), {}};
}

bool compare(const std::string &file1, const std::string &file2) {
	std::stringstream ss1, ss2;
	std::ifstream if1(file1.c_str(), std::ios::binary), if2(file2.c_str(), std::ios::binary);
	ss1 << if1.rdbuf();
	ss2 << if2.rdbuf();
	return ss1.str() == ss2.str();
}

int write_rand(const char *path) {
	int value = rand();
	std::ofstream of(path);
	of << value;
	return value;
}

int read_written_rand(const char *path) {
	int value;
	std::ifstream i(path);
	i >> value;
	return value;
}

}
