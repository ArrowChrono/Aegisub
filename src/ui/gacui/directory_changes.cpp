#include "directory_changes.h"
#include "translation_service.h"

#include <libaegisub/dispatch.h>

#include <array>
#include <filesystem>
#include <memory>
#include <thread>
#include <utility>

#include <Windows.h>
#undef GetMessage

namespace aegisub::gacui {
namespace {
class DirectoryChanges final : public FileSystemWatcherBackend {
	struct State {
		FileSystemWatcherListener *listener = nullptr;
		std::function<agi::fs::path()> target;
		HANDLE change = INVALID_HANDLE_VALUE;
		HANDLE stop = nullptr;
		~State() {
			if (change != INVALID_HANDLE_VALUE)
				FindCloseChangeNotification(change);
			if (stop)
				CloseHandle(stop);
		}
	};
	std::shared_ptr<State> state;
	std::jthread worker;
	std::function<agi::fs::path()> target;

	public:
	explicit DirectoryChanges(std::function<agi::fs::path()> target) : target(std::move(target)) {}
	~DirectoryChanges() override { Reset(); }
	bool WatchDirectory(agi::fs::path const& directory, FileSystemWatcherListener *listener) override {
		Reset();
		auto owner = std::make_shared<State>();
		owner->target = target;
		owner->listener = listener;
		owner->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		auto native = directory.native();
		if (!native.starts_with(LR"(\\?\)") && !native.starts_with(LR"(\\.\)")) {
			native = std::filesystem::absolute(directory).lexically_normal().native();
			native = native.starts_with(LR"(\\)") ? LR"(\\?\UNC\)" + native.substr(2) : LR"(\\?\)" + native;
		}
		owner->change = FindFirstChangeNotificationW(native.c_str(), FALSE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_CREATION);
		if (!owner->stop || owner->change == INVALID_HANDLE_VALUE)
			return false;
		state = owner;
		worker = std::jthread([owner] {
			std::array<HANDLE, 2> handles{owner->stop, owner->change};
			for (;;) {
				auto const result = WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), FALSE, INFINITE);
				if (result == WAIT_OBJECT_0)
					return;
				if (result != WAIT_OBJECT_0 + 1 || !FindNextChangeNotification(owner->change)) {
					agi::dispatch::Main().Async([weak = std::weak_ptr<State>(owner)] {
						if (auto alive = weak.lock(); alive && alive->listener)
							alive->listener->OnFileSystemWatchError(_("External subtitle directory notification failed."));
					});
					return;
				}
				agi::dispatch::Main().Async([weak = std::weak_ptr<State>(owner)] {
					if (auto alive = weak.lock(); alive && alive->listener)
						alive->listener->OnFileSystemWatchEvent({.kind = FileSystemWatchEventKind::Modified, .path = alive->target(), .new_path = {}});
				});
			}
		});
		return true;
	}
	void Reset() override {
		if (state) {
			state->listener = nullptr;
			SetEvent(state->stop);
		}
		if (worker.joinable())
			worker.join();
		state.reset();
	}
};
}

std::unique_ptr<FileSystemWatcherBackend> CreateDirectoryChangesBackend(
	std::function<agi::fs::path()> target) {
	return std::make_unique<DirectoryChanges>(std::move(target));
}

}
