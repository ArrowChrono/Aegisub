#include "subtitle_recovery.h"
#include "ass_file.h"

#include <libaegisub/file_mapping.h>
#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>

#include <charconv>
#include <utility>

namespace subtitle_recovery {
namespace {
constexpr std::string_view original = ".ORIGINAL";
std::string_view suffix(Kind kind) {
	return kind == Kind::Periodic ? ".AUTOSAVE.ass" : ".ass";
}
}

std::function<void()> PeriodicSave::Prepare(uint64_t generation, int current, AssFile const& source, std::function<bool(AssFile&)> write) {
	struct Request {
		AssFile snapshot;
		std::shared_ptr<std::atomic<Result>> result = std::make_shared<std::atomic<Result>>(Result::Writing);
		explicit Request(AssFile const& source) : snapshot(source) {}
		~Request() {
			// A rejected or discarded thunk must not block the next timer tick.
			if (result->load() == Result::Writing) result->store(Result::Failed);
		}
	};
	auto request = std::make_shared<Request>(source);
	document = generation;
	revision = current;
	pending = request->result;
	return [request, write = std::move(write)] {
		request->result->store(write(request->snapshot) ? Result::Written : Result::Failed);
	};
}

agi::fs::path Directory(agi::fs::path configured, agi::fs::path const& source) {
	if (!configured.empty()) return configured;
	return source.has_parent_path() ? source.parent_path() : agi::fs::PathFromString(".");
}

agi::fs::path OriginalName(agi::fs::path const& source) {
	return agi::fs::PathFromString(agi::fs::PathToString(source.stem()) + std::string(original) + agi::fs::PathToString(source.extension()));
}

std::optional<Version> Parse(std::string filename, Kind kind) {
	if (kind == Kind::Original) {
		auto ext = filename.rfind('.');
		if (ext == std::string::npos || !std::string_view(filename).substr(0, ext).ends_with(original)) return {};
		filename.erase(ext - original.size(), original.size());
		return Version{.name = std::move(filename)};
	}
	if (!filename.ends_with(suffix(kind))) return {};
	filename.resize(filename.size() - suffix(kind).size());
	auto dot = filename.rfind('.');
	if (dot == std::string::npos) return Version{.name = std::move(filename)};
	auto stamp = filename.substr(dot + 1);
	constexpr std::string_view pattern = "0000-00-00-00-00-00";
	auto valid = stamp.size() >= pattern.size();
	for (size_t i = 0; valid && i < pattern.size(); ++i)
		valid = pattern[i] == '-' ? stamp[i] == '-' : stamp[i] >= '0' && stamp[i] <= '9';
	unsigned sequence = 0;
	if (valid && stamp.size() > pattern.size()) {
		auto end = stamp.data() + stamp.size();
		auto parsed = std::from_chars(stamp.data() + pattern.size() + 1, end, sequence);
		valid = stamp[pattern.size()] == '-' && parsed.ec == std::errc{} && parsed.ptr == end;
	}
	if (!valid) return Version{.name = std::move(filename)};
	return Version{.name = filename.substr(0, dot), .timestamp = stamp.substr(0, pattern.size()), .sequence = sequence};
}

agi::fs::path WriteCopy(agi::fs::path const& directory, agi::fs::path const& source, Kind kind, std::string const& timestamp, std::function<void(agi::fs::path const&)> const& write) {
	agi::fs::CreateDirectory(directory);
	auto stage = directory / agi::fs::UniquePath(agi::fs::PathFromString(".aegisub-%%%%%%%%%%%%%%%%.tmp"));
	auto cleanup = agi::make_scope_exit([&] {
		std::error_code ec;
		std::filesystem::remove(stage, ec);
		if (ec) LOG_W("autosave") << ec.message();
	});
	// The ASS writer replaces its target. Publish the finished bytes exclusively so
	// competing windows cannot replace each other between a name check and rename.
	write(stage);
	agi::read_file_mapping file(stage);
	auto name = source.has_filename() ? agi::fs::PathToString(source.filename()) : "Untitled";
	auto base = name + "." + timestamp;
	for (unsigned sequence = 0;; ++sequence) {
		auto candidate = base;
		if (sequence != 0) candidate += "-" + std::to_string(sequence);
		candidate += suffix(kind);
		auto target = directory / agi::fs::PathFromString(candidate);
		std::span<const char> bytes(file.read(), file.size());
		auto result = agi::io::PublishNew(target, [&] { return std::exchange(bytes, {}); });
		if (result.already_exists) continue;
		if (result.error) throw std::filesystem::filesystem_error("Publish recovery copy", target, result.error);
		return target;
	}
}
}
