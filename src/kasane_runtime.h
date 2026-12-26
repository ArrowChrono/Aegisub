#pragma once

#ifdef WITH_KASANE
#include <kasane/kasane_c.h>
#include <memory>
#include <stop_token>
#include <vector>

struct SerializedDialogue;

namespace aegisub::kasane {
// The aliasing shared pointer keeps the app-local DLL loaded through the
// final API call, including destruction of sessions owned by other modules.
using Runtime = std::shared_ptr<kasane_api const>;
Runtime Load();
bool HasBitmap(kasane_api const& api);
bool HasLayout(kasane_api const& api);
bool HasPaths(kasane_api const& api);
#ifdef KASANE_CAP_EFFECTIVE
bool HasEffective(kasane_api const& api);
bool HasEventSource(kasane_api const& api);
bool HasCoverage(kasane_api const& api);
#endif

class Session {
	Runtime runtime;

	public:
	kasane_api const& api;
	kasane_library *library = nullptr;
	kasane_renderer *renderer = nullptr;
	kasane_track *track = nullptr;
	explicit Session(Runtime module);
	Session(Session const&) = delete;
	Session& operator=(Session const&) = delete;
	~Session();
	int32_t Initialize(kasane_config const *config = nullptr);
};
bool MatchesTrack(Session const& session, std::vector<char> const& bytes,
				  std::vector<SerializedDialogue> const& rows, std::stop_token const& stop = {});
bool MatchesFrame(kasane_api const& api, kasane_frame *frame, kasane_track_info const& track, kasane_request const& request);
}
#endif
