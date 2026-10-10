#pragma once

#include <functional>
#include <vector>

namespace aegisub::gacui {
class EventConnections {
	std::vector<std::function<void()>> disconnect;

	public:
	EventConnections() = default;
	~EventConnections() { DisconnectAll(); }
	EventConnections(EventConnections const&) = delete;
	EventConnections& operator=(EventConnections const&) = delete;

	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		try {
			disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
		}
		catch (...) {
			event.Detach(handler);
			throw;
		}
	}

	void DisconnectAll() {
		for (auto& detach : disconnect)
			detach();
		disconnect.clear();
	}
};
}
