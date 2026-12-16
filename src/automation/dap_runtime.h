#pragma once
#include "automation_debug_service.h"
#include <libaegisub/exception.h>
#include <libaegisub/log.h>
#include <libaegisub/native_library.h>
#include <libaegisub/scope_exit.h>
#include <stdexcept>

namespace dap_runtime {
struct Api {
	uint32_t size = sizeof(Api), version = 0;
	int (*listen)(uint16_t, uint16_t *, void **);
	int (*accept)(void *, void **);
	int (*read)(void *, char const **, int *);
	int (*write)(void *, char const *, int);
	int (*cancel)(void *);
	int (*release)(void *);
};
extern "C" int aegisub_dap_get_api(uint32_t, Api *);
inline Api Load() try {
#ifdef AEGISUB_STATIC_RUNTIME
	auto get = aegisub_dap_get_api;
#else
	auto library = agi::native::Library::Load("Aegisub.Runtime");
	// NativeAOT must stay resident even when negotiation fails.
	auto pin = agi::make_scope_exit([&] { library.ReleaseHandle(); });
	auto get = library.ResolveSymbol<decltype(&aegisub_dap_get_api)>("aegisub_dap_get_api");
#endif
	Api api{};
	if (get(1, &api) || api.version != 1 || api.size != sizeof(Api) || !api.listen || !api.accept || !api.read || !api.write || !api.cancel || !api.release)
		throw std::runtime_error("Incompatible DAP runtime");
	return api;
}
catch (agi::Exception const& e) {
	throw std::runtime_error("Aegisub.Runtime (aegisub_dap_get_api): " + e.GetMessage());
}
inline void ReportError(char const *operation, int code) {
	if (code != 4)
		LOG_W("automation/dap") << operation << " failed (runtime status " << code << ")";
}
struct Handle {
	Api const& api;
	void *value = nullptr;
	explicit Handle(Api const& api) : api(api) {}
	Handle(Handle const&) = delete;
	Handle& operator=(Handle const&) = delete;
	~Handle() {
		if (value && api.release(value)) std::terminate();
	}
	void Cancel() const {
		if (api.cancel(value)) std::terminate();
	}
};
class Connection final : public Automation4::AutomationDebugAdapterConnection {
	Handle peer;
	std::mutex writer;

	public:
	explicit Connection(Api const& api) : peer(api) {}
	friend class Listener;
	bool ReadProtocolMessage(std::string& payload, std::string& error) override {
		char const *data = nullptr;
		int size = 0;
		if (int rc = peer.api.read(peer.value, &data, &size)) {
			ReportError("read", rc);
			error = "DAP read: " + std::to_string(rc);
			return false;
		}
		payload.assign(data, static_cast<size_t>(size));
		return true;
	}
	bool WriteProtocolMessage(std::string const& payload, std::string& error) override {
		std::scoped_lock lock(writer);
		if (int rc = peer.api.write(peer.value, payload.data(), static_cast<int>(payload.size()))) {
			ReportError("write", rc);
			error = "DAP write: " + std::to_string(rc);
			return false;
		}
		return true;
	}
	void Close() override { peer.Cancel(); }
};
class Listener final : public Automation4::DebugListener {
	Handle listener;

	public:
	explicit Listener(Api const& api) : listener(api) {}
	bool Start(uint16_t& port) {
		if (int rc = listener.api.listen(port, &port, &listener.value)) {
			ReportError("listen", rc);
			return false;
		}
		return true;
	}
	std::unique_ptr<Automation4::AutomationDebugAdapterConnection> Accept() override {
		auto connection = std::make_unique<Connection>(listener.api);
		if (int rc = listener.api.accept(listener.value, &connection->peer.value)) {
			ReportError("accept", rc);
			return {};
		}
		return connection;
	}
	void Cancel() override { listener.Cancel(); }
};
inline std::unique_ptr<Automation4::DebugListener> Listen(uint16_t& port) {
	static auto const api = Load();
	auto listener = std::make_unique<Listener>(api);
	if (!listener->Start(port)) return {};
	return listener;
}
}
