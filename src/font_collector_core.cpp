// Copyright (c) 2026, Aegisub Project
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

#include "font_collector_core.h"

#include "font_file_lister.h"
#include "font_matching_libass.h"

#include <libaegisub/exception.h>
#include <libaegisub/io.h>
#include <libaegisub/fs.h>
#include <libaegisub/fs_native.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/string_utils.h>

#include <unicode/unistr.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace {
enum class FileCollectionResult {
	Failed,
	Copied,
	AlreadyExists
};

void Emit(FontCollectorEventSink const& event_sink, FontCollectorEvent event) {
	if (event_sink)
		event_sink(event);
}

void Emit(FontCollectorEventSink const& event_sink, FontCollectorEventType type) {
	FontCollectorEvent event;
	event.type = type;
	Emit(event_sink, std::move(event));
}

std::unique_ptr<IFontFileLister> CreateFontFileLister(FontCollectorMatcher matcher,
                                                       FontCollectorEventSink& event_sink,
                                                       FontProviderOptions const& provider_options) {
	if (matcher == FontCollectorMatcher::Libass) {
		if (!provider_options.include_system_fonts && provider_options.additional_font_files.empty())
			throw std::runtime_error(
				"libass private catalog requires additional font files (include_system_fonts is false)");
#ifdef _WIN32
		return std::make_unique<LibassFontFileLister>(
			event_sink,
			CreateDWriteLibassFontProvider(event_sink, provider_options),
			provider_options.collect_match_candidates);
#elif defined(AEGISUB_FONTCOLLECTOR_ENABLE_FONTCONFIG) || !defined(__APPLE__)
		// Linux: Fontconfig is the platform provider and the libass catalog.
		// macOS: Fontconfig is optional and only used for the libass matcher;
		// platform matching stays on CoreText.
		return std::make_unique<LibassFontFileLister>(
			event_sink,
			std::make_unique<FontConfigFontFileLister>(event_sink, true, provider_options),
			provider_options.collect_match_candidates);
#else
		throw std::runtime_error(
			"libass matcher requires Fontconfig on this platform (not linked in this build)");
#endif
	}

	return std::make_unique<FontFileLister>(event_sink);
}

std::string_view FontDataExtension(std::span<char const> data) {
	if (data.size() < 4)
		return ".ttf";
	auto const *sig = reinterpret_cast<unsigned char const *>(data.data());
	if (sig[0] == 't' && sig[1] == 't' && sig[2] == 'c' && sig[3] == 'f')
		return ".ttc";
	if (sig[0] == 'O' && sig[1] == 'T' && sig[2] == 'T' && sig[3] == 'O')
		return ".otf";
	if (sig[0] == 'w' && sig[1] == 'O' && sig[2] == 'F' && sig[3] == 'F')
		return ".woff";
	if (sig[0] == 'w' && sig[1] == 'O' && sig[2] == 'F' && sig[3] == '2')
		return ".woff2";
	if (sig[0] == 0x80 && (sig[1] == 0x01 || sig[1] == 0x02))
		return ".pfb";
	if (sig[0] == '%' && sig[1] == '!' && sig[2] == 'P' && sig[3] == 'S')
		return ".pfa";
	if ((sig[0] == 1 || sig[0] == 2) && sig[1] == 0 && sig[2] >= 4)
		return ".cff";
	return ".ttf";
}

std::string SanitizeFontFileStem(std::string_view facename) {
	std::string result;
	result.reserve(facename.size());
	for (auto value : facename) {
		auto ch = static_cast<unsigned char>(value);
		if (ch < 0x20 || value == '<' || value == '>' || value == ':' || value == '"' ||
		    value == '/' || value == '\\' || value == '|' || value == '?' || value == '*')
			result.push_back('_');
		else
			result.push_back(value);
	}
	while (!result.empty() && (result.back() == ' ' || result.back() == '.'))
		result.pop_back();
	return result.empty() ? "memory-font" : result;
}

// A collection (or a variable font) can supply several selected faces from
// the same bytes. Only the parts of the name common to all of them survive.
struct FontCopy {
	CollectedFontSource source;
	agi::fs::path original_name;
	std::optional<std::string> family;
	std::string style;

	void Observe(CollectedFontSource const& selected, std::vector<FontSourceName> const& names) {
		bool found = false;
		for (auto const& name : names) {
			if (name.source != selected) continue;
			found = true;
			if (!family) {
				family = name.family;
				style = name.style;
			}
			else if (*family != name.family) family->clear();
			else if (style != name.style) style.clear();
		}
		if (!found) family = "";
	}

	[[nodiscard]] agi::fs::path Name() const {
		if (!family || family->empty()) return original_name;
		auto stem = *family;
		auto words = agi::util::strings::split_any(stem, " -_");
		agi::util::strings::for_each_split_any(style, " ", [&](std::string_view word) {
			if (!word.empty() && std::ranges::none_of(words, [&](auto const& existing) {
				return agi::util::strings::iequals(existing, word);
			})) {
				stem += ' ';
				stem += word;
				words.emplace_back(word);
			}
		});
		stem = SanitizeFontFileStem(stem);
		auto device = agi::util::strings::to_lower_copy(std::string_view(stem).substr(0, stem.find('.')));
		bool numbered = device.size() == 4 && (device.starts_with("com") || device.starts_with("lpt")) &&
		                device[3] >= '1' && device[3] <= '9';
		if (numbered || device == "con" || device == "prn" || device == "aux" || device == "nul")
			stem.insert(0, "_");
		auto name = agi::fs::PathFromString(stem);
		name += original_name.extension();
		return name;
	}
};

std::vector<FontCopy> FontsToCopy(std::vector<agi::fs::path> const& paths, FontCollectorDetails const *details, bool english) {
	std::vector<FontCopy> files;
	std::map<agi::fs::path, size_t> by_path;
	for (auto const& path : paths) {
		if (english) by_path.emplace(path, files.size());
		files.push_back({.source = path, .original_name = path.filename()});
	}
	if (!details) return files;
	for (auto const& usage : details->fonts) {
		auto const& match = usage.matched;
		if (english) {
			for (auto const& path : match.paths) {
				auto it = by_path.find(path);
				if (it != by_path.end()) files[it->second].Observe(path, match.source_names);
			}
		}
		for (auto const& font : match.memory_fonts) {
			if (!font.data || font.data->empty()) continue;
			auto it = std::find_if(files.begin() + paths.size(), files.end(), [&](FontCopy const& copy) {
				auto const& data = std::get<FontDataRef>(copy.source);
				return data == font.data || *data == *font.data;
			});
			if (it == files.end()) {
				auto name = SanitizeFontFileStem(font.facename);
				name += FontDataExtension(*font.data);
				files.push_back({.source = font.data, .original_name = agi::fs::PathFromString(name)});
				it = std::prev(files.end());
			}
			if (english) it->Observe(font.data, match.source_names);
		}
	}
	return files;
}

// A disk source may be changed while collecting. A short read must fail the
// copy before publication, and reading through a stream tolerates truncation.
class FontBytes {
	std::ifstream file;
	agi::fs::path path;
	std::vector<char> buffer;
	std::span<char const> memory;
	uint64_t size = 0;
	uint64_t offset = 0;
public:
	explicit FontBytes(CollectedFontSource const& source) {
		if (auto data = std::get_if<FontDataRef>(&source)) {
			memory = **data;
			size = memory.size();
		}
		else {
			path = std::get<agi::fs::path>(source);
			file = agi::io::OpenInputFileStream(path, std::ios::binary | std::ios::ate);
			auto end = file.tellg();
			if (end < 0 || !file.seekg(0)) throw agi::fs::ReadDenied(path);
			size = static_cast<uint64_t>(end);
			buffer.resize(static_cast<size_t>(std::min<uint64_t>(64 * 1024, size)));
		}
	}
	[[nodiscard]] uint64_t Size() const { return size; }
	std::span<char const> Next() {
		auto count = static_cast<size_t>(std::min<uint64_t>(64 * 1024, size - offset));
		if (!count) return {};
		offset += count;
		if (!file.is_open()) return memory.subspan(static_cast<size_t>(offset - count), count);
		if (!file.read(buffer.data(), static_cast<std::streamsize>(count))) throw agi::fs::ReadDenied(path);
		return {buffer.data(), count};
	}
};

bool SameContents(CollectedFontSource const& a, CollectedFontSource const& b) {
	if (a == b) return true;
	FontBytes left(a), right(b);
	if (left.Size() != right.Size()) return false;
	for (auto bytes = left.Next(); !bytes.empty(); bytes = left.Next())
		if (!std::ranges::equal(bytes, right.Next())) return false;
	return true;
}

// Publish complete bytes exclusively. Another collector can compare a winning
// file immediately, even when both picked the same destination concurrently.
std::error_code PublishFont(agi::fs::path const& temporary, agi::fs::path const& target) {
#ifdef _WIN32
	if (MoveFileExW(temporary.c_str(), target.c_str(), 0)) return {};
	return {static_cast<int>(GetLastError()), std::system_category()};
#elif defined(__linux__) && defined(RENAME_NOREPLACE)
	if (renameat2(AT_FDCWD, temporary.c_str(), AT_FDCWD, target.c_str(), RENAME_NOREPLACE) == 0) return {};
	return {errno, std::generic_category()};
#elif defined(__APPLE__) && defined(RENAME_EXCL)
	if (renamex_np(temporary.c_str(), target.c_str(), RENAME_EXCL) == 0) return {};
	return {errno, std::generic_category()};
#else
	std::error_code error;
	std::filesystem::create_hard_link(temporary, target, error);
	return error;
#endif
}

FileCollectionResult WriteNewFile(CollectedFontSource const& source, agi::fs::path target) {
	FontBytes input(source);
	auto temporary = target.parent_path() / agi::fs::UniquePath(".aegisub-font-%%%%%%%%%%%%%%%%.tmp");
#ifdef _WIN32
	std::error_code error;
	target = agi::fs::detail::NativePath(target, error);
	if (error) return FileCollectionResult::Failed;
	temporary = agi::fs::detail::NativePath(temporary, error);
	if (error) return FileCollectionResult::Failed;
	auto *output = _wfopen(temporary.c_str(), L"wbx");
#else
	auto *output = std::fopen(temporary.c_str(), "wbx");
#endif
	if (!output) return FileCollectionResult::Failed;
	auto cleanup = agi::make_scope_exit([&] {
		if (output) std::fclose(output);
		std::error_code ignored;
		std::filesystem::remove(temporary, ignored);
	});
	for (auto bytes = input.Next(); !bytes.empty(); bytes = input.Next())
		if (std::fwrite(bytes.data(), 1, bytes.size(), output) != bytes.size()) return FileCollectionResult::Failed;
	if (std::fclose(std::exchange(output, nullptr)) != 0) return FileCollectionResult::Failed;
	auto status = PublishFont(temporary, target);
	if (status == std::errc::file_exists) return FileCollectionResult::AlreadyExists;
	return status ? FileCollectionResult::Failed : FileCollectionResult::Copied;
}

struct OccupiedName {
	agi::fs::path name;
	CollectedFontSource source;
};
using ArchiveNames = std::map<std::string, OccupiedName>;
using DirectoryNames = std::multimap<std::string, agi::fs::path>;

std::string NameKey(agi::fs::path const& name, bool english) {
	auto text = agi::fs::PathToString(name);
	if (!english) return text;
	std::string key;
	icu::UnicodeString::fromUTF8(text).foldCase().toUTF8String(key);
	return key;
}

agi::fs::path NumberedName(agi::fs::path const& base, size_t suffix) {
	if (suffix == 1) return base;
	auto name = base.stem();
	name += "-" + std::to_string(suffix);
	name += base.extension();
	return name;
}

// Reserving names as if every source were distinct covers every name which
// could collide after deduplication. Only these ZIP entries need a snapshot.
std::set<std::string> ArchiveCollisions(std::vector<FontCopy> const& files) {
	std::set<std::string> reserved, collisions;
	for (auto const& font : files) {
		auto base = font.Name();
		for (size_t suffix = 1; ; ++suffix) {
			auto key = NameKey(NumberedName(base, suffix), true);
			if (reserved.insert(key).second) break;
			collisions.insert(std::move(key));
		}
	}
	return collisions;
}

FontDataRef Snapshot(agi::fs::path const& path) {
	FontBytes input(path);
	auto data = std::make_shared<std::vector<char>>();
	if (input.Size() > data->max_size()) throw agi::fs::ReadDenied(path);
	data->reserve(static_cast<size_t>(input.Size()));
	for (auto bytes = input.Next(); !bytes.empty(); bytes = input.Next())
		data->insert(data->end(), bytes.begin(), bytes.end());
	return data;
}

FileCollectionResult CopyToArchive(FontCopy const& font, FontCollectionArchiveWriter& archive,
                                   ArchiveNames& occupied, std::set<std::string> const& collisions, agi::fs::path& name) {
	auto base = font.Name();
	auto disk = std::get_if<agi::fs::path>(&font.source);
	for (size_t suffix = 1; ; ++suffix) {
		name = NumberedName(base, suffix);
		auto key = NameKey(name, true);
		auto it = occupied.find(key);
		if (it != occupied.end()) {
			if (SameContents(font.source, it->second.source)) {
				name = it->second.name;
				return FileCollectionResult::AlreadyExists;
			}
			continue;
		}
		auto written = font.source;
		if (disk && collisions.contains(key)) written = Snapshot(*disk);
		auto data = std::get_if<FontDataRef>(&written);
		bool added = data ? archive.AddMemory(name, **data) : archive.AddFile(*disk, name);
		if (!added) return FileCollectionResult::Failed;
		occupied.emplace(std::move(key), OccupiedName{.name = name, .source = std::move(written)});
		return FileCollectionResult::Copied;
	}
}

bool SameAsExistingFile(CollectedFontSource const& source, agi::fs::path const& target) {
	auto disk = std::get_if<agi::fs::path>(&source);
	auto size = disk ? agi::fs::Size(*disk) : std::get<FontDataRef>(source)->size();
	try {
		return size == agi::fs::Size(target) && SameContents(source, target);
	}
	catch (agi::fs::FileSystemError const&) {
		// An unreadable destination reserves its name. The next suffix can still be used.
		return false;
	}
}

FileCollectionResult CopyToFolder(FontCopy const& font, agi::fs::path const& destination, bool english,
                                  DirectoryNames& occupied, agi::fs::path& target) {
	auto base = font.Name();
	for (size_t suffix = 1; ;) {
		auto name = NumberedName(base, suffix);
		target = destination / name;
		auto key = NameKey(name, english);
		auto [first, last] = occupied.equal_range(key);
		if (first == last && agi::fs::Exists(target))
			first = occupied.emplace_hint(last, key, target);
		if (first != last) {
			for (auto it = first; it != last; ++it) {
				auto const& prior = it->second;
				if (agi::fs::FileExists(prior) && SameAsExistingFile(font.source, prior)) {
					target = prior;
					return FileCollectionResult::AlreadyExists;
				}
			}
			++suffix;
			continue;
		}
		auto result = WriteNewFile(font.source, target);
		if (result == FileCollectionResult::Failed) return result;
		occupied.emplace(std::move(key), target);
		if (result == FileCollectionResult::Copied) return result;
	}
}

// The filesystem can create two case variants exclusively. Serialize the
// directory scan and publication across collectors, including other processes.
auto LockFontDirectory(agi::fs::path const& directory) {
#ifdef _WIN32
	std::error_code error;
	auto native = agi::fs::detail::NativePath(directory, error);
	if (error) throw agi::fs::ReadDenied(directory);
	auto dir = CreateFileW(native.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
	                       nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
	if (dir == INVALID_HANDLE_VALUE) throw agi::fs::ReadDenied(directory);
	auto close_dir = agi::make_scope_exit([dir] { CloseHandle(dir); });
	BY_HANDLE_FILE_INFORMATION info{};
	if (!GetFileInformationByHandle(dir, &info)) throw agi::fs::ReadDenied(directory);
	auto name = L"Local\\Aegisub.FontCollector." + std::to_wstring(info.dwVolumeSerialNumber) + L"." +
	            std::to_wstring(info.nFileIndexHigh) + L"." + std::to_wstring(info.nFileIndexLow);
	auto mutex = CreateMutexW(nullptr, FALSE, name.c_str());
	if (!mutex) throw agi::fs::WriteDenied(directory);
	auto wait = WaitForSingleObject(mutex, INFINITE);
	if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) {
		CloseHandle(mutex);
		throw agi::fs::WriteDenied(directory);
	}
	return agi::make_scope_exit([mutex] { ReleaseMutex(mutex); CloseHandle(mutex); });
#else
	int fd = open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (fd < 0) throw agi::fs::ReadDenied(directory);
	auto close_dir = agi::make_scope_exit([fd] { close(fd); });
	while (flock(fd, LOCK_EX) < 0)
		if (errno != EINTR) throw agi::fs::WriteDenied(directory);
	return close_dir;
#endif
}

FileCollectionResult CopyToEnglishNamedFolder(FontCopy const& font, agi::fs::path const& destination, agi::fs::path& target) {
	target = destination / font.Name();
	auto lock = LockFontDirectory(destination);
	DirectoryNames occupied;
	std::error_code error;
	for (std::filesystem::directory_iterator it(destination, error), end; !error && it != end; it.increment(error)) {
		auto name = it->path().filename();
		occupied.emplace(NameKey(name, true), it->path());
	}
	if (error) return FileCollectionResult::Failed;
	return CopyToFolder(font, destination, true, occupied, target);
}

void CopyResolvedFonts(std::vector<agi::fs::path> const& paths, FontCollectorDetails const *details,
                       agi::fs::path const& directory, FontCollectorEventSink const& font_event_sink,
                       bool use_english_filenames, DirectoryNames& occupied) {
	auto files = FontsToCopy(paths, details, use_english_filenames);
	if (!files.empty()) Emit(font_event_sink, FontCollectorEventType::CollectionCopyingFontsToFolder);
	try {
		if (!directory.empty()) agi::fs::CreateDirectory(directory);
	}
	catch (agi::fs::FileSystemError const& e) {
		FontCollectorEvent event;
		event.type = FontCollectorEventType::CollectionFailedCreateDirectory;
		event.path = directory;
		event.message = e.GetMessage();
		Emit(font_event_sink, std::move(event));
		return;
	}

	if (files.empty()) return;
	bool all_ok = true;
	auto report_result = [&](FileCollectionResult result, agi::fs::path const& path, std::string message = {}) {
		FontCollectorEvent event;
		event.message = std::move(message);
		event.path = path;
		switch (result) {
			case FileCollectionResult::Copied:
				event.type = FontCollectorEventType::CollectionCopied;
				break;
			case FileCollectionResult::AlreadyExists:
				event.type = FontCollectorEventType::CollectionAlreadyExists;
				break;
			case FileCollectionResult::Failed:
				event.type = FontCollectorEventType::CollectionFailedCopy;
				all_ok = false;
				break;
		}
		Emit(font_event_sink, std::move(event));
	};

	for (auto const& font : files) {
		agi::fs::path target;
		try {
			auto result = use_english_filenames ? CopyToEnglishNamedFolder(font, directory, target)
			                                    : CopyToFolder(font, directory, false, occupied, target);
			report_result(result, target);
		}
		catch (agi::Exception const& e) {
			report_result(FileCollectionResult::Failed, target, e.GetMessage());
		}
	}

	if (all_ok)
		Emit(font_event_sink, FontCollectorEventType::CollectionDoneAllCopied);
	else
		Emit(font_event_sink, FontCollectorEventType::CollectionDoneSomeNotCopied);

	Emit(font_event_sink, FontCollectorEventType::CollectionNewline);
}
}

static agi::fs::path ArchivePath(agi::fs::path const& path) {
#ifdef _WIN32
	std::error_code error;
	auto native = agi::fs::detail::NativePath(path, error);
	if (error) throw agi::fs::ReadDenied(path);
	return native;
#else
	return path;
#endif
}

bool ArchiveAliasesFile(agi::fs::path const& destination, agi::fs::path const& source) {
	if (source.empty() || destination.empty()) return false;
	auto target = ArchivePath(destination);
	if (!std::filesystem::exists(target)) return false;
	auto input = ArchivePath(source);
	return std::filesystem::exists(input) && std::filesystem::equivalent(target, input);
}

ArchiveResult PublishFontArchive(std::span<FontCollectionBatchSource const> sources,
                                 std::span<std::vector<agi::fs::path> const> paths,
                                 agi::fs::path const& destination, FontCollectionArchiveFactory const& factory,
                                 bool english, std::string abort_reason) {
	if (paths.size() != sources.size()) throw std::logic_error("font analysis result count mismatch");
	std::vector<FontCopy> files;
	std::vector<size_t> owners;
	std::vector<FontCollectorEvent> pending;
	size_t current = 0;
	auto failed = [&](std::string message) {
		FontCollectorEvent event;
		event.type = FontCollectorEventType::CollectionFailedCopy;
		event.path = destination;
		event.message = message;
		if (current < sources.size()) {
			Emit(sources[current].font_event_sink, event);
			Emit(sources[current].font_event_sink, FontCollectorEventType::CollectionDoneSomeNotCopied);
		}
		return ArchiveResult{.status = ArchiveStatus::Failed, .error = std::move(message)};
	};
	try {
		if (ValidateFontCollectionDestination(FontCollectionMode::CopyToZip, destination) != FontCollectionDestinationError::None)
			return {.status = ArchiveStatus::InvalidDestination, .error = "Invalid ZIP destination"};
		for (size_t i = 0; i < sources.size(); ++i) {
			for (auto const& source : paths[i])
				if (ArchiveAliasesFile(destination, source))
					return {.status = ArchiveStatus::InvalidDestination, .error = "ZIP destination is a source font"};
		}
		if (!abort_reason.empty()) return {.status = ArchiveStatus::Aborted, .error = std::move(abort_reason)};
		for (size_t i = 0; i < sources.size(); ++i) {
			for (auto& file : FontsToCopy(paths[i], sources[i].details, english)) {
				files.push_back(std::move(file));
				owners.push_back(i);
			}
		}
		if (files.empty()) return {.status = ArchiveStatus::Empty, .error = {}};
		if (!destination.parent_path().empty()) agi::fs::CreateDirectory(ArchivePath(destination.parent_path()));
		auto writer = factory ? factory(destination) : nullptr;
		if (!writer || !writer->IsOk()) return failed("Cannot open ZIP archive");
		auto collisions = ArchiveCollisions(files);
		ArchiveNames names;
		pending.reserve(files.size());
		for (size_t i = 0; i < files.size(); ++i) {
			current = owners[i];
			if (!i || current != owners[i - 1])
				Emit(sources[current].font_event_sink, FontCollectorEventType::CollectionCopyingFontsToArchive);
			auto& event = pending.emplace_back();
			auto result = CopyToArchive(files[i], *writer, names, collisions, event.path);
			if (result == FileCollectionResult::Failed) return failed("ZIP entry failed");
			event.type = result == FileCollectionResult::Copied ? FontCollectorEventType::CollectionCopied
			                                                   : FontCollectorEventType::CollectionAlreadyExists;
		}
		if (!writer->Finish()) return failed("ZIP publication failed");
	}
	catch (agi::Exception const& e) { return failed(e.GetMessage()); }
	catch (std::exception const& e) { return failed(e.what()); }

	// Only published entries count as successes, including in the GUI log.
	for (size_t i = 0; i < pending.size(); ++i) {
		auto const& sink = sources[owners[i]].font_event_sink;
		Emit(sink, std::move(pending[i]));
		if (i + 1 == pending.size() || owners[i + 1] != owners[i]) {
			Emit(sink, FontCollectorEventType::CollectionDoneAllCopied);
			Emit(sink, FontCollectorEventType::CollectionNewline);
		}
	}
	return {.status = ArchiveStatus::Published, .error = {}};
}

FontCollectionDestinationError ValidateFontCollectionDestination(FontCollectionMode mode, agi::fs::path const& destination) {
	using Error = FontCollectionDestinationError;
	if (mode == FontCollectionMode::CheckFontsOnly) return Error::None;
	if (mode == FontCollectionMode::CopyToZip)
		return destination.filename().empty() || agi::fs::DirectoryExists(destination) ? Error::InvalidArchivePath : Error::None;
	return destination.empty() || agi::fs::FileExists(destination) ? Error::InvalidFolder : Error::None;
}

FontCollectorSession::FontCollectorSession(FontCollectorEventSink font_event_sink,
                                           FontCollectorMatcher matcher,
                                           FontProviderOptions provider_options)
: matcher(matcher)
, init_event_sink(std::move(font_event_sink))
, lister(CreateFontFileLister(matcher, init_event_sink, provider_options))
{
}

FontCollectorSession::FontCollectorSession(FontCollectorMatcher matcher, std::unique_ptr<IFontFileLister> lister)
: matcher(matcher), lister(std::move(lister)) {
	if (!this->lister) throw std::invalid_argument("font collector requires a font lister");
}

FontCollectorSession::~FontCollectorSession() = default;

std::vector<agi::fs::path> FontCollectorSession::GetFontPaths(AssFile const *subs,
                                                              FontCollectorEventSink font_event_sink,
                                                              FontCollectorDetails *details) {
	FontCollector collector(font_event_sink, *lister);
	return collector.GetFontPaths(subs, details);
}

std::vector<std::vector<agi::fs::path>> FontCollectorSession::CollectBatch(std::span<FontCollectionBatchSource const> sources, FontCollectionMode mode) {
	if (mode == FontCollectionMode::CopyToZip)
		throw std::invalid_argument("batch collection requires a directory or check mode");

	FontCollector collector(init_event_sink, *lister);
	std::vector<FontCollectorBatchSource> inputs;
	inputs.reserve(sources.size());
	for (auto const& source : sources) {
		// Copying needs the matched in-memory fonts even without a usage callback.
		if (!source.details && mode != FontCollectionMode::CheckFontsOnly)
			throw std::invalid_argument("font collection requires match details");
		inputs.push_back({.file = source.subs, .event_sink = source.font_event_sink, .details = source.details});
	}

	auto paths = collector.GetFontPaths(inputs);
	if (paths.size() != sources.size()) throw std::logic_error("font analysis result count mismatch");
	if (mode == FontCollectionMode::CheckFontsOnly) return paths;

	std::map<agi::fs::path, DirectoryNames> folder_names;
	for (size_t i = 0; i < sources.size(); ++i) {
		auto const& source = sources[i];
		CopyResolvedFonts(paths[i], source.details, source.destination, source.font_event_sink,
		                  false, folder_names[source.destination]);
	}
	return {};
}

void CollectFonts(AssFile const *subs,
                  agi::fs::path const& destination,
                  FontCollectionMode mode,
                  FontCollectorEventSink font_event_sink,
                  FontCollectorDetails *details,
                  FontCollectionArchiveFactory const& archive_factory,
                  FontCollectorMatcher matcher, bool use_english_filenames) {
	FontCollectorSession session(font_event_sink, matcher);
	CollectFonts(session, subs, destination, mode, std::move(font_event_sink), details, archive_factory, use_english_filenames);
}

void CollectFonts(FontCollectorSession& session,
                  AssFile const *subs,
                  agi::fs::path const& destination,
                  FontCollectionMode mode,
                  FontCollectorEventSink font_event_sink,
                  FontCollectorDetails *details,
                  FontCollectionArchiveFactory const& archive_factory,
                  bool use_english_filenames) {
	FontCollectorDetails local_details;
	auto *effective_details = details;
	if (!effective_details && mode != FontCollectionMode::CheckFontsOnly)
		effective_details = &local_details;
	auto paths = session.GetFontPaths(subs, font_event_sink, effective_details);
	if (mode == FontCollectionMode::CheckFontsOnly) return;
	if (mode == FontCollectionMode::CopyToZip) {
		FontCollectionBatchSource source{.subs = subs, .font_event_sink = font_event_sink, .details = effective_details};
		auto result = PublishFontArchive({&source, 1}, {&paths, 1}, destination, archive_factory, use_english_filenames);
		if (result.status == ArchiveStatus::InvalidDestination) throw std::invalid_argument(result.error);
		return;
	}
	DirectoryNames names;
	CopyResolvedFonts(paths, effective_details, destination, font_event_sink, use_english_filenames, names);
}
