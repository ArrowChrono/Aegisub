#pragma once

#include <libaegisub/fs_fwd.h>

namespace agi {
struct Context;
}

namespace cmd {
void open_subtitles(agi::Context *c, agi::fs::path const& path);
}
