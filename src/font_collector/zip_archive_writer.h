#pragma once

#include "../font_collector_core.h"
#include <stop_token>

// Only the application and its integration tests load the packaged runtime.
std::unique_ptr<FontCollectionArchiveWriter> OpenFontArchive(agi::fs::path const& destination, std::stop_token cancel = {});
