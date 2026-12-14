#include "directory_watch.h"
#include <libaegisub/fs.h>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <utility>

namespace file_watch {
namespace {
std::unique_ptr<DirectoryWatchService> current;
}

struct State {
	struct Entry {
		Handler handler;
		uint64_t revision = 0;
	};
	uint64_t next = 1;
	std::map<uint64_t, Entry> entries;
	Factory factory;
	Receive receive;
	std::unique_ptr<Driver> driver;
};

DirectoryWatchService::DirectoryWatchService(Factory factory, Post post) : state(std::make_shared<State>()) {
	state->factory = std::move(factory);
	state->receive = [weak = std::weak_ptr(state), post = std::move(post)](Batch batch) {
		post([weak, batch = std::move(batch)] {
			for (auto const& event : batch) {
				auto owner = weak.lock();
				if (!owner) return;
				auto it = owner->entries.find(event.id);
				if (it == owner->entries.end() || it->second.revision != event.revision) continue;
				// A modal handler may cancel itself, close another window or shut down the service.
				auto handler = it->second.handler;
				handler(event);
			}
		});
	};
}

DirectoryWatchService::~DirectoryWatchService() {
	state->entries.clear();
	state->driver.reset();
}

Subscription DirectoryWatchService::Subscribe(Request request, Handler handler) {
	if (!state->driver) state->driver = state->factory(state->receive);
	Subscription token;
	token.state = state;
	token.id = state->next++;
	state->entries.emplace(token.id, State::Entry{.handler = std::move(handler)});
	token.Update(std::move(request));
	return token;
}

Subscription::Subscription(Subscription&& other) noexcept : state(std::move(other.state)), id(std::exchange(other.id, 0)) {}
Subscription& Subscription::operator=(Subscription&& other) noexcept {
	if (this != &other) {
		Cancel();
		state = std::move(other.state);
		id = std::exchange(other.id, 0);
	}
	return *this;
}
Subscription::~Subscription() { Cancel(); }
void Subscription::Cancel() noexcept {
	auto owner = state.lock();
	if (owner && owner->entries.erase(id)) owner->driver->Cancel(id);
	id = 0;
}

bool Subscription::Update(Request request) {
	auto owner = state.lock();
	if (!owner || !id) throw std::logic_error("Inactive watch subscription");
	for (auto paths : {&request.files, &request.directories, &request.trees}) {
		for (auto& path : *paths) {
			if (path.empty()) throw std::invalid_argument("Empty watch path");
			path = std::filesystem::absolute(path).lexically_normal();
		}
	}
	auto& entry = owner->entries.at(id);
	bool changed = owner->driver->Set(id, entry.revision + 1, request);
	++entry.revision;
	return changed;
}

void Install(Factory factory, Post post) {
	current = std::make_unique<DirectoryWatchService>(std::move(factory), std::move(post));
}
void Shutdown() { current.reset(); }
Subscription Subscribe(Request request, Handler handler) {
	if (!current) throw std::runtime_error("Directory watch service unavailable");
	return current->Subscribe(std::move(request), std::move(handler));
}
}
