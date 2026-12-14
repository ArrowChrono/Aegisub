// Independent Windows comparison for the directory watch acceptance tests.
#include "directory_watch_win.h"

#include <libaegisub/scope_exit.h>
#include <boost/asio/executor_work_guard.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/post.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/windows/overlapped_ptr.hpp>
#include <boost/asio/windows/stream_handle.hpp>
#include <windows.h>
#include <shlobj.h>
#include <knownfolders.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <future>
#include <map>
#include <ranges>
#include <set>
#include <thread>
#include <utility>

namespace file_watch {
namespace {
namespace asio = boost::asio;
using namespace std::chrono_literals;
using Path = agi::fs::path;
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
constexpr auto never = Time::max();
constexpr std::array delays{100ms, 400ms, 1600ms};

int Compare(std::wstring_view a, std::wstring_view b) {
	return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE);
}
struct Less {
	bool operator()(Path const& a, Path const& b) const { return Compare(a.native(), b.native()) == CSTR_LESS_THAN; }
};
using Directories = std::set<Path, Less>;

bool Same(Path const& a, Path const& b) { return Compare(a.native(), b.native()) == CSTR_EQUAL; }

bool Below(Path const& path, Path const& parent) {
	std::wstring_view child = path.native();
	std::wstring_view prefix = parent.native();
	return child.size() >= prefix.size() && Compare(child.substr(0, prefix.size()), prefix) == CSTR_EQUAL &&
		   (child.size() == prefix.size() || prefix.back() == L'\\' || child[prefix.size()] == L'\\');
}

// std::filesystem treats the server alone as the root name of a UNC path.
Path Root(Path const& path) {
	auto root = path.root_path();
	if (root.native().starts_with(L"\\\\") && path.has_relative_path()) root /= *path.relative_path().begin();
	return root;
}

std::wstring Device(Path const& root) {
	auto name = root.root_name().native();
	if (root.native().starts_with(LR"(\\?\)") && root.native().size() >= 6) name = root.native().substr(4, 2);
	if (name.size() != 2 || name.back() != L':') return {};
	std::wstring result(512, L'\0');
	while (!QueryDosDeviceW(name.c_str(), result.data(), static_cast<DWORD>(result.size()))) {
		auto error = GetLastError();
		if (error == ERROR_FILE_NOT_FOUND) return {};
		if (error != ERROR_INSUFFICIENT_BUFFER || result.size() >= 32768)
			throw std::system_error(error, std::system_category(), "QueryDosDeviceW");
		result.resize(result.size() * 2);
	}
	result.resize(result.find(L'\0'));
	return result;
}

struct Group {
	uint64_t revision;
	Request request;
	Directories targets, coverage;
	Time due = never, deadline = never, retry = never;
	size_t attempts = 0;
	std::string failure, diagnostic;

	void Dirty() {
		auto now = Clock::now();
		if (request.inventory && deadline == never) deadline = now + 1s;
		due = std::min(deadline, now + 150ms);
	}
	[[nodiscard]] bool Matches(Path const& path) const {
		for (auto const& file : request.files)
			if (Same(file, path)) return true;
		for (auto const& dir : request.directories)
			if (Same(dir, path.parent_path())) return true;
		if (request.inventory)
			for (auto const& tree : request.trees)
				if (Below(path, tree)) return true;
		return false;
	}
};

Group MakeGroup(uint64_t revision, Request const& request) {
	Group next{.revision = revision, .request = request};
	for (auto *paths : {&next.request.files, &next.request.directories, &next.request.trees})
		for (auto& path : *paths) {
			if (path != path.root_path() && !path.has_filename()) path = path.parent_path();
			if (paths == &next.request.files && Same(path, Root(path))) throw std::invalid_argument("Watch file has no parent directory");
			next.targets.insert(paths == &next.request.files ? path.parent_path() : path);
		}
	if (next.targets.empty()) throw std::invalid_argument("Empty watch request");
	if (!next.request.trees.empty()) {
		wchar_t *home = nullptr;
		auto free = agi::make_scope_exit([&] { CoTaskMemFree(home); });
		if (FAILED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &home))) throw std::runtime_error("Cannot determine user profile");
		std::erase_if(next.request.trees, [&](auto const& tree) {
			if (!Same(tree, Root(tree)) && !Same(tree, home)) return false;
			next.request.directories.push_back(tree);
			return true;
		});
	}
	return next;
}

struct Buffer {
	alignas(DWORD) std::array<std::byte, 8192> bytes;
};
struct Binding {
	asio::windows::stream_handle handle;
	bool tree;
	std::wstring device;
	// The outstanding completion owns its buffer until drained. Its identity
	// also excludes stale completions after a same-path replacement.
	std::shared_ptr<Buffer> buffer = std::make_shared<Buffer>();
};

class WindowsComparison final : public Driver {
	Receive receive;
	asio::io_context io{1};
	asio::executor_work_guard<asio::io_context::executor_type> work{io.get_executor()};
	asio::steady_timer timer{io, never};
	std::map<uint64_t, Group> groups;
	Directories trees;
	std::map<Path, Binding, Less> live;
	std::jthread worker;

	// All state, including handle closure and publication, runs on one IOCP
	// worker. Receive only enqueues, so a GUI cancellation can wait for it.
	template <class F>
	auto Invoke(F action) {
		std::packaged_task<std::invoke_result_t<F>()> task(std::move(action));
		auto result = task.get_future();
		asio::post(io, std::move(task));
		return result.get();
	}

	DWORD Read(Path const& directory, Binding& binding) {
		asio::windows::overlapped_ptr op(io, [this, directory, buffer = binding.buffer](boost::system::error_code error, size_t size) {
			auto it = live.find(directory);
			if (it == live.end() || it->second.buffer != buffer) return;
			DWORD code = error.value();
			if (!code && size && !Parse(directory, *buffer, size)) code = ERROR_INVALID_DATA;
			if (!code || code == ERROR_NOTIFY_ENUM_DIR) {
				if (!size || code) Invalidate(directory, false);
				it = live.find(directory);
				if (it == live.end() || it->second.buffer != buffer) return;
				code = Read(directory, it->second);
			}
			if (code) {
				it = live.find(directory);
				if (it == live.end() || it->second.buffer != buffer) return;
				FILE_STANDARD_INFO info{};
				bool removed = GetFileInformationByHandleEx(it->second.handle.native_handle(), FileStandardInfo, &info, sizeof info) && info.DeletePending;
				Invalidate(directory, true, removed ? 0 : code);
			}
		});
		constexpr DWORD flags = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE;
		auto& bytes = binding.buffer->bytes;
		if (!ReadDirectoryChangesW(binding.handle.native_handle(), bytes.data(), static_cast<DWORD>(bytes.size()), binding.tree, flags, nullptr, op.get(), nullptr))
			return GetLastError();
		op.release();
		return ERROR_SUCCESS;
	}

	bool Parse(Path const& directory, Buffer const& buffer, size_t remaining) {
		constexpr size_t header = offsetof(FILE_NOTIFY_INFORMATION, FileName);
		if (remaining > buffer.bytes.size()) return false;
		auto const *data = buffer.bytes.data();
		while (remaining >= header) {
			auto const *record = reinterpret_cast<FILE_NOTIFY_INFORMATION const *>(data);
			auto length = record->FileNameLength;
			auto next = record->NextEntryOffset;
			if (!length || length % sizeof(wchar_t) || length > remaining - header ||
				(next && (next < header + length || next >= remaining || next % alignof(DWORD)))) return false;
			if (record->Action < FILE_ACTION_ADDED || record->Action > FILE_ACTION_RENAMED_NEW_NAME) return false;
			// Both rename halves are independent hints, even across buffers.
			auto path = directory / std::wstring_view(record->FileName, length / sizeof(wchar_t));
			bool structural = record->Action != FILE_ACTION_MODIFIED;
			bool rebind = false;
			for (auto& [id, group] : groups) {
				if (!group.coverage.contains(directory)) continue;
				bool ancestor = structural && std::ranges::any_of(group.targets, [&](auto const& target) { return Below(target, path); });
				if (ancestor || group.Matches(path)) group.Dirty();
				rebind |= ancestor;
			}
			if (rebind) {
				std::erase_if(live, [&](auto const& item) { return Below(item.first, path); });
				Reconcile();
			}
			if (!next) {
				Arm();
				return true;
			}
			remaining -= next;
			data += next;
		}
		return false;
	}

	void Invalidate(Path const& directory, bool replace, DWORD error = 0) {
		for (auto& [id, group] : groups) {
			if (!group.coverage.contains(directory)) continue;
			group.Dirty();
			if (error) group.diagnostic = agi::fs::PathToString(directory) + ": " + std::system_category().message(error);
		}
		// Healthy overflow loses evidence of child replacement, not the
		// reporting handle itself. A failed read loses both.
		std::erase_if(live, [&](auto const& item) { return Below(item.first, directory) && (replace || !Same(item.first, directory)); });
		Reconcile();
	}

	void Open(Path const& path, bool tree, bool root) {
		Binding next{.handle = asio::windows::stream_handle(io), .tree = tree, .device = root ? Device(path) : std::wstring{}};
		auto *handle = CreateFileW(path.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
								   nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED, nullptr);
		if (handle == INVALID_HANDLE_VALUE) throw std::system_error(GetLastError(), std::system_category(), "CreateFileW");
		auto close = agi::make_scope_exit([&] { CloseHandle(handle); });
		boost::system::error_code ec;
		next.handle.assign(handle, ec);
		if (ec) throw std::system_error(ec, "Associate directory with IOCP");
		close.release();
		if (auto error = Read(path, next)) throw std::system_error(error, std::system_category(), "ReadDirectoryChangesW");
		live.insert_or_assign(path, std::move(next));
	}

	// A missing child is covered by its parent. An inaccessible directory
	// needs a diagnostic and a bounded retry, even if deeper paths work.
	enum class Scope : uint8_t { Missing,
								 Local,
								 Tree };
	Scope Ensure(Path const& path, bool root) {
		bool tree = trees.contains(path);
		auto existing = live.find(path);
		if (existing == live.end() || tree) {
			auto attributes = GetFileAttributesW(path.c_str());
			if (attributes == INVALID_FILE_ATTRIBUTES) {
				auto error = GetLastError();
				if (!root && (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)) return Scope::Missing;
				throw std::system_error(error, std::system_category(), "GetFileAttributesW");
			}
			if (!(attributes & FILE_ATTRIBUTE_DIRECTORY)) return Scope::Missing;
			tree &= !(attributes & FILE_ATTRIBUTE_REPARSE_POINT);
		}
		if (existing == live.end() || existing->second.tree != tree) Open(path, tree, root);
		return tree ? Scope::Tree : Scope::Local;
	}

	Directories Cover(Directories const& targets, std::map<Path, std::string, Less>& failures, Directories& failed) {
		Directories coverage;
		for (auto const& target : targets) {
			auto root = Root(target);
			Paths chain;
			for (auto dir = target; !Same(dir, root); dir = dir.parent_path()) {
				if (dir == dir.parent_path()) throw std::invalid_argument("Invalid directory root");
				chain.push_back(dir);
			}
			chain.push_back(root);
			for (auto const& path : chain | std::views::reverse) {
				if (failures.contains(path)) {
					failed.insert(path);
					continue;
				}
				Scope scope;
				try {
					scope = Ensure(path, Same(path, root));
				}
				catch (std::system_error const& e) {
					failures[path] = agi::fs::PathToString(path) + ": " + e.what();
					failed.insert(path);
					continue;
				}
				if (scope == Scope::Missing) break;
				coverage.insert(path);
				if (scope == Scope::Tree) break;
			}
		}

		return coverage;
	}

	void Reconcile(uint64_t changed = 0) {
		Directories wanted;
		Directories keep;
		for (auto const& [id, group] : groups)
			wanted.insert(group.request.trees.begin(), group.request.trees.end());
		bool layout = !std::ranges::equal(wanted, trees, Same);
		trees = std::move(wanted);
		std::map<Path, std::string, Less> failures;
		for (auto& [id, group] : groups) {
			if (changed && id != changed && !layout) {
				keep.insert(group.coverage.begin(), group.coverage.end());
				continue;
			}
			Directories failed;
			auto coverage = Cover(group.targets, failures, failed);
			keep.insert(coverage.begin(), coverage.end());
			if (layout && id != changed && !std::ranges::equal(coverage, group.coverage, Same)) group.Dirty();
			group.coverage = std::move(coverage);
			std::string failure;
			for (auto const& path : failed) failure += failures.at(path) + "\n";
			if (failure.empty()) {
				if (!group.failure.empty()) group.Dirty();
				group.attempts = 0;
				group.retry = never;
			}
			else {
				if (changed == id || failure != group.failure) group.diagnostic = failure;
				if (group.retry == never && group.attempts < delays.size()) group.retry = Clock::now() + delays[group.attempts++];
			}
			group.failure = std::move(failure);
		}
		std::erase_if(live, [&](auto const& item) { return !keep.contains(item.first); });
		Arm();
	}

	void Flush() {
		timer.expires_at(never);
		auto now = Clock::now();
		Batch batch;
		bool retry = false;
		for (auto& [id, group] : groups) {
			if (group.retry <= now) {
				group.retry = never;
				retry = true;
			}
			bool dirty = group.due <= now;
			if (!dirty && group.diagnostic.empty()) continue;
			batch.push_back({.id = id, .revision = group.revision, .dirty = dirty, .unavailable = !group.failure.empty(), .diagnostic = std::exchange(group.diagnostic, {})});
			if (dirty) group.due = group.deadline = never;
		}
		if (retry)
			Reconcile();
		else
			Arm();
		if (!batch.empty()) receive(std::move(batch));
	}

	void Arm() {
		auto due = never;
		for (auto const& [id, group] : groups)
			due = std::min(due, group.diagnostic.empty() ? std::min(group.retry, group.due) : Time{});
		if (due == timer.expiry()) return;
		timer.expires_at(due);
		if (due == never) return;
		timer.async_wait([this](boost::system::error_code error) {
			if (error == asio::error::operation_aborted) return;
			if (error) throw boost::system::system_error(error);
			Flush();
		});
	}

	public:
	explicit WindowsComparison(Receive receive) : receive(std::move(receive)), worker([this] { io.run(); }) {}
	~WindowsComparison() override {
		Invoke([this] {
			groups.clear();
			timer.cancel();
			live.clear();
			work.reset();
		});
		// Don't stop the context. All cancelled reads must complete before join.
		worker.join();
	}
	void Cancel(uint64_t id) noexcept override {
		Invoke([&] {
			groups.erase(id);
			Reconcile(id);
		});
	}
	bool Set(uint64_t id, uint64_t revision, Request const& request) override {
		return Invoke([&] {
			Group next = MakeGroup(revision, request);
			Directories roots;
			for (auto const& target : next.targets) roots.insert(Root(target));
			for (auto const& root : roots) {
				auto bound = live.find(root);
				if (bound == live.end()) continue;
				try {
					if (bound->second.device == Device(root)) continue;
				}
				catch (std::system_error const& error) {
					Invalidate(root, true, error.code().value());
					continue;
				}
				Invalidate(root, true);
			}
			auto previous = groups.find(id);
			Directories old;
			if (previous != groups.end()) {
				auto& group = previous->second;
				old = std::move(group.coverage);
				auto const& prior = group.request;
				if (std::ranges::equal(prior.files, next.request.files, Same) && std::ranges::equal(prior.trees, next.request.trees, Same) &&
					(request.inventory || std::ranges::equal(prior.directories, next.request.directories, Same))) {
					next.due = group.due;
					next.deadline = group.deadline;
					next.failure = std::move(group.failure);
				}
			}
			groups.insert_or_assign(id, std::move(next));
			Reconcile(id);
			return !std::ranges::equal(old, groups.at(id).coverage, Same);
		});
	}
};
}

std::unique_ptr<Driver> OpenWindowsComparison(Receive receive) {
	return std::make_unique<WindowsComparison>(std::move(receive));
}
}
