#pragma once

#include "runtime_optional_facility_host.h"
#include "runtime_process_host.h"

// Facilities shared by the wx executable's GUI and plain-process CLI modes.
// These builders do not initialize wxApp or install GUI-only services.
RuntimeProcessHost BuildWxRuntimeProcessHost();
RuntimeOptionalFacilityHost BuildWxRuntimeOptionalFacilityHost();
