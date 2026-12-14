#pragma once

#include "../../src/file_watch/directory_watch.h"

#include <deque>
#include <map>
#include <utility>

class ControlledDirectoryWatch {
	struct Driver final : file_watch::Driver {
		ControlledDirectoryWatch& owner;
		explicit Driver(ControlledDirectoryWatch& owner) : owner(owner) {}
		bool Set(uint64_t id, uint64_t revision, file_watch::Request const& request) override {
			owner.active[id] = request;
			owner.revisions[id] = revision;
			return owner.coverage_changed;
		}
		void Cancel(uint64_t id) noexcept override {
			owner.active.erase(id);
			owner.revisions.erase(id);
		}
	};

	public:
	std::map<uint64_t, file_watch::Request> active;
	std::map<uint64_t, uint64_t> revisions;
	std::deque<std::function<void()>> queue;
	file_watch::Receive receive;
	bool coverage_changed = false;

	ControlledDirectoryWatch() {
		file_watch::Install([this](auto send) {
			receive = std::move(send);
			return std::make_unique<Driver>(*this); }, [this](auto task) { queue.push_back(std::move(task)); });
	}
	ControlledDirectoryWatch(ControlledDirectoryWatch const&) = delete;
	ControlledDirectoryWatch& operator=(ControlledDirectoryWatch const&) = delete;
	~ControlledDirectoryWatch() { file_watch::Shutdown(); }
	void Deliver() {
		auto task = std::move(queue.at(0));
		queue.pop_front();
		task();
	}
};
