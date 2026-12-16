#include "discord_presence_client.h"

#include <libaegisub/exception.h>
#include <libaegisub/native_library.h>
#include <libaegisub/scope_exit.h>

#include <cstdio>
#include <stdexcept>

namespace discord_presence {
namespace {
constexpr char const *N_(char const *msgid) { return msgid; }

// Private 64-bit ABI shared with DiscordExports. All text is borrowed for one call.
struct Text {
	char const *data;
	uint32_t length;

	explicit Text(std::string const& value) : data(value.data()), length(static_cast<uint32_t>(value.size())) {
		if (value.size() > UINT32_MAX) throw std::length_error("Discord field too long");
	}
};
struct Input {
	uint64_t id;
	int64_t started;
	Text name, details, state, image;
};
struct Api {
	uint32_t size = sizeof(Api), version = 0, input_size = sizeof(Input), reserved = 0;
	int32_t (*open)(char const *, uint32_t, intptr_t *);
	int32_t (*update)(intptr_t, Input const *);
	int32_t (*status)(intptr_t, int32_t *);
	int32_t (*close)(intptr_t);
};

#ifdef AEGISUB_STATIC_RUNTIME
extern "C" int32_t aegisub_discord_get_api(uint32_t, Api *);
#endif

Api LoadApi() {
#ifdef AEGISUB_STATIC_RUNTIME
	auto get = aegisub_discord_get_api;
#else
	auto library = agi::native::Library::Load("Aegisub.Runtime");
	// NativeAOT stays resident even if the export is missing or incompatible.
	auto pin = agi::make_scope_exit([&] { library.ReleaseHandle(); });
	auto get = library.ResolveSymbol<int32_t (*)(uint32_t, Api *)>("aegisub_discord_get_api");
#endif
	Api api{};
	if (get(1, &api) || api.size != sizeof(Api) || api.version != 1 || api.input_size != sizeof(Input) ||
		!api.open || !api.update || !api.status || !api.close)
		throw std::runtime_error("Incompatible Aegisub.Runtime Discord API");
	return api;
}
}

struct Client::Impl {
	Api api{};
	intptr_t handle = 0;
	bool failed = false;

	explicit Impl(std::string const& endpoint) {
		try {
			static auto const runtime = LoadApi();
			api = runtime;
			Text name(endpoint);
			failed = api.open(name.data, name.length, &handle) != 0 || !handle;
		}
		catch (agi::Exception const& e) {
			std::fprintf(stderr, "Discord IPC: %s\n", e.GetMessage().c_str());
			failed = true;
		}
		catch (std::runtime_error const& e) {
			std::fprintf(stderr, "Discord IPC: %s\n", e.what());
			failed = true;
		}
	}
	~Impl() {
		if (handle && api.close(handle)) std::fprintf(stderr, "Discord IPC shutdown failed\n");
	}
};

Client::Client(std::string const& endpoint) : impl(std::make_unique<Impl>(endpoint)) {}
Client::~Client() = default;

void Client::Update(std::optional<uint64_t> application_id, std::optional<Activity> activity) {
	if (!impl->handle) return;
	std::optional<Input> input;
	if (application_id && activity)
		input.emplace(*application_id, activity->started_at, Text(activity->name), Text(activity->details), Text(activity->state), Text(activity->large_image));
	impl->failed = impl->api.update(impl->handle, input ? &*input : nullptr) != 0;
}

std::string Client::GetStatus() const {
	static constexpr char const *messages[] = {
		N_("Connecting to Discord"), N_("Disconnected"), N_("Waiting for Discord"), N_("Connected"),
		N_("Invalid Discord response"), N_("Discord closed the connection"), N_("Discord rejected the activity or Application ID"),
		N_("Discord connection timed out"), N_("Discord update timed out")};
	int32_t code = 0;
	if (impl->failed || impl->api.status(impl->handle, &code) || code < 0 || static_cast<size_t>(code) >= std::size(messages))
		return N_("Discord IPC unavailable");
	return messages[code];
}
}
