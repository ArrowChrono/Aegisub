#pragma once

#include "../../src/file_watch/directory_watch.h"

namespace file_watch {
// Test-only Windows comparison. Never selected by the GUI host.
std::unique_ptr<Driver> OpenWindowsComparison(Receive receive);
}
