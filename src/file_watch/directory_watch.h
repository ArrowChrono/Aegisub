#pragma once

#include <libaegisub/fs_fwd.h>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace file_watch {
using Paths = std::vector<agi::fs::path>;
struct Request {
	Paths files;
	Paths directories;
	Paths trees; // Explicit trusted recursion boundaries only.
	bool inventory = false;
};
struct Notice {
	uint64_t id, revision;
	bool dirty = false;
	bool unavailable = false;
	std::string diagnostic;
};
using Batch = std::vector<Notice>;
using Handler = std::function<void(Notice const&)>;
using Receive = std::function<void(Batch)>;
using Post = std::function<void(std::function<void()>)>;

class Driver {
	public:
	virtual ~Driver() = default;
	virtual bool Set(uint64_t id, uint64_t revision, Request const& request) = 0;
	virtual void Cancel(uint64_t id) noexcept = 0;
};
using Factory = std::function<std::unique_ptr<Driver>(Receive)>;
struct State;

// Tokens, service and business callbacks belong to the main thread. Only Receive
// may run on worker threads. Post must enqueue without waiting for the GUI.
class Subscription {
	std::weak_ptr<State> state;
	uint64_t id = 0;
	friend class DirectoryWatchService;

	public:
	Subscription() = default;
	Subscription(Subscription const&) = delete;
	Subscription& operator=(Subscription const&) = delete;
	Subscription(Subscription&& other) noexcept;
	Subscription& operator=(Subscription&& other) noexcept;
	~Subscription();
	void Cancel() noexcept;
	bool Update(Request request);
	explicit operator bool() const { return id && !state.expired(); }
};

class DirectoryWatchService {
	std::shared_ptr<State> state;

	public:
	DirectoryWatchService(Factory factory, Post post);
	~DirectoryWatchService();
	DirectoryWatchService(DirectoryWatchService const&) = delete;
	DirectoryWatchService& operator=(DirectoryWatchService const&) = delete;
	Subscription Subscribe(Request request, Handler handler);
};

void Install(Factory factory, Post post);
void Shutdown();
Subscription Subscribe(Request request, Handler handler);
}
