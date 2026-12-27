#include "scenechange_native_api.h"

#include "options.h"

#include <libaegisub/exception.h>
#include <libaegisub/log.h>
#include <libaegisub/native_library.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>

#include <atomic>
#include <string>

namespace scenechange {
namespace {

constexpr char kLogTag[] = "provider/scenechange/runtime";
constexpr char kScxvidLibraryName[] = "scenechange_xvid";
constexpr char kWwxdLibraryName[] = "scenechange_wwxd";

std::atomic<WwxdResolver> builtin_resolver{};

void ResolveProvider(scenechange_provider_get_api_fn get_api, int32_t expected_backend, Api& loaded) {
	scenechange_provider_api provider {};
	provider.struct_size = SCENECHANGE_PROVIDER_API_V1_SIZE;
	char error[1024] = {};
	std::int32_t const rc = get_api(
		SCENECHANGE_PROVIDER_API_VERSION,
		&provider,
		error,
		sizeof(error));
	if (rc != 0)
		throw agi::EnvironmentError(error[0] ? error : "SceneChange provider API negotiation failed.");
	if (provider.struct_size != SCENECHANGE_PROVIDER_API_V1_SIZE)
		throw agi::EnvironmentError("SceneChange provider returned a truncated function table.");
	if (provider.api_version != SCENECHANGE_PROVIDER_API_VERSION)
		throw agi::EnvironmentError("SceneChange provider returned an incompatible API version.");
	if (provider.backend != expected_backend)
		throw agi::EnvironmentError("SceneChange provider returned an unexpected backend.");
	int32_t const expected_pixel_format = expected_backend == SCENECHANGE_PROVIDER_BACKEND_SCXVID
		? SCENECHANGE_PROVIDER_PIXEL_FORMAT_YUV420P8
		: SCENECHANGE_PROVIDER_PIXEL_FORMAT_GRAY8_PADDED16;
	if (provider.input_pixel_format != expected_pixel_format)
		throw agi::EnvironmentError("SceneChange provider returned an incompatible input pixel format.");
	constexpr std::uint32_t required_capabilities =
		SCENECHANGE_PROVIDER_CAPABILITY_OWNED_WRITE_FRAME |
		SCENECHANGE_PROVIDER_CAPABILITY_RESET |
		SCENECHANGE_PROVIDER_CAPABILITY_PROGRESS_CALLBACK;
	if ((provider.capabilities & required_capabilities) != required_capabilities)
		throw agi::EnvironmentError("SceneChange provider does not expose the required capabilities.");
	if (!provider.create || !provider.destroy || !provider.reset ||
		!provider.set_progress_callback || !provider.get_write_frame ||
		!provider.commit_written_frame)
		throw agi::EnvironmentError("SceneChange provider returned an incomplete function table.");
	loaded.provider = provider;
	loaded.backend = expected_backend == SCENECHANGE_PROVIDER_BACKEND_SCXVID
		? Api::Backend::ScxvidProvider
		: Api::Backend::WwxdProvider;
}

Api ExternalProvider(char const *name, int32_t backend) {
	std::string source = name;
	try {
		auto const options = agi::native::DefaultAppLocalLoadOptions();
		for (auto const& path : agi::native::BuildLibraryLoadProbes(name, options)) {
			if (!agi::fs::FileExists(agi::fs::PathFromString(path))) continue;
			source = path;
			auto library = agi::native::Library::Load(path, options);
			auto pin = agi::make_scope_exit([&] { library.ReleaseHandle(); });
			Api api;
			ResolveProvider(library.ResolveSymbol<scenechange_provider_get_api_fn>("scenechange_provider_get_api"), backend, api);
			LOG_I(kLogTag) << "Loaded " << BackendName(api.backend) << " from " << path;
			return api;
		}
	}
	catch (agi::Exception const& e) {
		LOG_W(kLogTag) << source << ": " << e.GetMessage();
	}
	return {};
}

Api WwxdProvider() {
	static auto const external = ExternalProvider(kWwxdLibraryName, SCENECHANGE_PROVIDER_BACKEND_WWXD);
	if (external.backend != Api::Backend::None) return external;
	if (auto resolve = builtin_resolver.load()) {
		try {
			Api api;
			ResolveProvider(resolve(), SCENECHANGE_PROVIDER_BACKEND_WWXD, api);
			api.builtin = true;
			return api;
		}
		catch (agi::Exception const& e) {
			LOG_W(kLogTag) << "Aegisub.Runtime: " << e.GetMessage();
		}
	}
	return {};
}

Api ScxvidProvider() {
	static auto const external = ExternalProvider(kScxvidLibraryName, SCENECHANGE_PROVIDER_BACKEND_SCXVID);
	return external;
}
} // namespace

void SetBuiltinWwxdResolver(WwxdResolver resolver) {
	builtin_resolver.store(resolver);
}

BackendSelection SelectBackendForDimensions(
	int32_t width, int32_t height, InputPixelFormatMask supported_input_formats, bool log_fallback) {
	BackendSelection result;
	if (width <= 0 || height <= 0) return result;

	auto const prefer_scxvid = config::GetStringOptionOrDefault("Provider/SceneChange/Backend", "auto") == "scxvid";
	for (bool scxvid : {prefer_scxvid, !prefer_scxvid}) {
		if (scxvid && ((width | height) & 1)) continue;
		auto const candidate = scxvid ? ScxvidProvider() : WwxdProvider();
		if (candidate.backend == Api::Backend::None) continue;
		if (!SupportsInputPixelFormat(supported_input_formats, candidate.provider.input_pixel_format)) {
			result.status = BackendSelectionStatus::Unsupported;
			continue;
		}
		if (log_fallback)
			LOG_I(kLogTag) << "Selected " << BackendName(candidate.backend)
				<< (candidate.builtin ? " from Aegisub.Runtime" : " from external library");
		return {.status = BackendSelectionStatus::Selected, .selected = candidate};
	}
	return result;
}

} // namespace scenechange
