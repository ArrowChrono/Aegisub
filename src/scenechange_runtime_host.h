#pragma once

#include "scenechange_native_api.h"

#include <libaegisub/native_library.h>
#include <libaegisub/scope_exit.h>

namespace scenechange {
inline scenechange_provider_get_api_fn ResolveRuntimeWwxd() {
#ifdef AEGISUB_STATIC_RUNTIME
	return scenechange_provider_get_api;
#else
	static auto const entry = [] {
		auto library = agi::native::Library::Load("Aegisub.Runtime");
		// NativeAOT must remain resident even if the export is missing.
		auto pin = agi::make_scope_exit([&] { library.ReleaseHandle(); });
		return library.ResolveSymbol<scenechange_provider_get_api_fn>("scenechange_provider_get_api");
	}();
	return entry;
#endif
}
}
