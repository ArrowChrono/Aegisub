#pragma once

class AssFile;
namespace agi {
class ProgressSink;
}

namespace aegisub::gacui {

// Run on the background runner's task thread with a snapshot captured by the
// UI caller. Reports diagnostics without changing subtitles or collecting files.
// Cancellation is cooperative at event boundaries; native font probes and
// individual analysis phases must finish before cancellation can be observed.
void RunFontCheck(AssFile const& snapshot, agi::ProgressSink& sink);

}
