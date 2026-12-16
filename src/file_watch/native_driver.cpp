#include "native_driver.h"
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/native_library.h>
#include <libaegisub/scope_exit.h>
#include <stdexcept>
#include <utility>

namespace file_watch {
static WatchApi NegotiateWatchApi(GetWatchApi get) {
	WatchApi api{};
	if (get(1, &api) || api.version != 1 || api.size != sizeof(api) || api.input_size != sizeof(WatchInput) ||
		api.output_size != sizeof(WatchOutput) || !api.create || !api.set || !api.cancel || !api.close)
		throw std::runtime_error("Incompatible directory watch runtime");
	return api;
}

WatchApi LoadWatchApi(std::string_view name) {
	try {
		auto library = agi::native::Library::Load(name);
		// NativeAOT has no unload protocol, including on negotiation failure.
		auto pin = agi::make_scope_exit([&] { library.ReleaseHandle(); });
		return NegotiateWatchApi(library.ResolveSymbol<GetWatchApi>("aegisub_watch_get_api"));
	}
	catch (agi::Exception const& e) {
		throw std::runtime_error(e.GetMessage());
	}
}

namespace {
class NativeDriver final : public Driver {
	WatchApi api;
	Receive receive;
	void *service = nullptr;

	static void AGI_WATCH_CALL Copy(void *self, WatchOutput const *events, uint32_t count, char const *bytes) noexcept {
		Batch batch;
		batch.reserve(count);
		for (uint32_t i = 0; i < count; ++i) {
			auto const& e = events[i];
			batch.push_back({.id = e.id, .revision = e.revision, .dirty = e.dirty != 0, .unavailable = e.unavailable != 0, .diagnostic = e.length ? std::string(bytes + e.offset, e.length) : std::string{}});
		}
		static_cast<NativeDriver *>(self)->receive(std::move(batch));
	}

	public:
	NativeDriver(WatchApi api, Receive receive) : api(api), receive(std::move(receive)) {
		if (api.create(Copy, this, &service) || !service) throw std::runtime_error("Cannot initialize directory watch runtime");
	}
	~NativeDriver() override {
		if (api.close(service)) std::terminate(); // Cannot release a possibly live callback target.
	}
	void Cancel(uint64_t id) noexcept override {
		if (api.cancel(service, id)) std::terminate();
	}
	bool Set(uint64_t id, uint64_t revision, Request const& request) override {
		std::vector<std::string> storage;
		storage.reserve(request.files.size() + request.directories.size() + request.trees.size());
		std::vector<WatchInput> items;
		auto append = [&](Paths const& paths, uint32_t kind) {
			for (auto const& path : paths) {
				auto const& text = storage.emplace_back(agi::fs::PathToString(path));
				if (text.size() > UINT32_MAX) throw std::length_error("Watch path too long");
				items.push_back({.data = text.data(), .length = static_cast<uint32_t>(text.size()), .kind = kind});
			}
		};
		append(request.files, 0);
		append(request.directories, 1);
		append(request.trees, 2);
		uint32_t changed = 0;
		int rc = api.set(service, id, revision, items.data(), static_cast<uint32_t>(items.size()), request.inventory, &changed);
		if (rc == 1) throw std::invalid_argument("Invalid directory watch request or non-UTF-8 path");
		if (rc) throw std::runtime_error("Directory watch registration failed");
		return changed != 0;
	}
};
}
std::unique_ptr<Driver> OpenNative(Receive receive) {
#ifdef AEGISUB_STATIC_RUNTIME
	static auto const api = NegotiateWatchApi(aegisub_watch_get_api);
#else
	static auto const api = LoadWatchApi("Aegisub.Runtime");
#endif
	return std::make_unique<NativeDriver>(api, std::move(receive));
}
}
