#ifdef WITH_LIBPLACEBO

#include "../../src/video_renderer_placebo_runtime.h"

#include <iostream>

int main() {
	if (!placebo::runtime::IsAvailable()) {
		std::cerr << "libplacebo runtime unavailable: " << placebo::runtime::GetLoadError() << std::endl;
		return 1;
	}

	auto const& api = placebo::runtime::GetApi();
#ifdef _WIN32
	bool const supported = api.HasD3D11() || api.HasOpenGL();
#else
	bool const supported = api.HasOpenGL();
#endif
	if (!api.log_create || !supported || !api.renderer_create || !api.upload_plane
		|| !api.plane_data_align || !api.frame_set_chroma_location) {
		std::cerr << "libplacebo runtime loaded but required symbols are missing." << std::endl;
		return 2;
	}

	if (placebo::runtime::GetLoadedLibrary().empty() || placebo::runtime::GetLoadedVersion().empty()) {
		std::cerr << "Missing libplacebo runtime path or version.\n";
		return 3;
	}

	std::cout
		<< "loaded_library=" << placebo::runtime::GetLoadedLibrary() << "\n"
		<< "loaded_version=" << placebo::runtime::GetLoadedVersion() << "\n"
		<< "loaded_fix_version=" << placebo::runtime::GetLoadedFixVersion() << std::endl;
	return 0;
}

#else

int main() {
	return 0;
}

#endif
