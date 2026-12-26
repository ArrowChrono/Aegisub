#include "kasane_runtime.h"

#ifdef WITH_KASANE
#include <libaegisub/exception.h>
#include <libaegisub/native_library.h>

#include <utility>

namespace aegisub::kasane {
namespace {
// The ABI returns the largest complete prefix fitting both the host SDK
// and the DLL. Newer DLLs can therefore serve hosts built with older SDKs.
struct Module {
	kasane_api api{};
	agi::native::CachedLibrary library{
		"csri/kasane.dll", "Kasane", "subtitle/kasane", [this](agi::native::Library& dll) {
			auto get_api = dll.ResolveSymbol<decltype(&kasane_get_api)>("kasane_get_api");
			if (get_api(KASANE_ABI_VERSION, sizeof(api), &api) != KASANE_OK || api.major != KASANE_ABI_VERSION ||
				api.size > sizeof(api) ||
				(api.size != 192 && api.size != 232 && api.size != 288 && api.size != 304 && api.size != 344))
				throw agi::EnvironmentError("Kasane returned an incompatible API table.");
		}};
};

bool CanRender(kasane_api const& api) {
	return api.major == KASANE_ABI_VERSION && api.size >= KASANE_API_BASE_SIZE && api.library_init && api.library_done &&
		   api.renderer_init && api.renderer_done && api.track_free && api.render_frame && api.frame_release;
}
}

Runtime Load() {
	static auto const module = std::make_shared<Module>();
	if (!module->library.IsAvailable()) return {};
	return Runtime(module, &module->api);
}

bool HasBitmap(kasane_api const& api) {
	return api.size >= 288 && CanRender(api) && (api.capabilities & KASANE_CAP_BITMAP) &&
		   (api.capabilities & KASANE_CAP_PIXELS) && api.codec_supported && api.stream_begin && api.stream_push &&
		   api.stream_finish && api.stream_free && api.frame_info && api.write_bgra;
}

bool HasLayout(kasane_api const& api) {
	return api.size >= 232 && CanRender(api) && (api.capabilities & KASANE_CAP_TEXT) &&
		   (api.capabilities & KASANE_CAP_LAYOUT) && api.read_memory && api.track_info && api.layout_info && api.node_at &&
		   api.event_layout && api.span_at;
}

bool HasPaths(kasane_api const& api) { return HasLayout(api) && (api.capabilities & KASANE_CAP_PATHS) && api.command_at; }

#ifdef KASANE_CAP_EFFECTIVE
bool HasEffective(kasane_api const& api) {
	return api.size >= 344 && HasLayout(api) && (api.capabilities & KASANE_CAP_EFFECTIVE) && api.event_effective &&
		   api.run_effective;
}
bool HasEventSource(kasane_api const& api) {
	return api.size >= 344 && api.major == KASANE_ABI_VERSION && (api.capabilities & KASANE_CAP_EVENT_SOURCE) &&
		   api.event_source;
}
bool HasCoverage(kasane_api const& api) {
	return api.size >= 344 && CanRender(api) && (api.capabilities & KASANE_CAP_PIXELS) &&
		   (api.capabilities & KASANE_CAP_EVENT_COVERAGE) && api.render_frame_with_coverage && api.event_coverage;
}
#endif

Session::Session(Runtime module) : runtime(std::move(module)), api(*runtime) {}
Session::~Session() {
	api.track_free(track);
	api.renderer_done(renderer);
	api.library_done(library);
}
int32_t Session::Initialize(kasane_config const *config) {
	auto status = api.library_init(config, &library, nullptr);
	if (status != KASANE_OK) return status;
	return api.renderer_init(library, nullptr, &renderer, nullptr);
}
}
#endif
