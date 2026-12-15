#pragma once

#include <libaegisub/fs_fwd.h>

#include <string>

struct ProjectProperties;
namespace agi {
class Path;
}

namespace aegisub {

bool IsScriptMediaReference(std::string const& reference);

void RelocateScriptMedia(ProjectProperties& properties,
						 agi::fs::path const& source_directory,
						 agi::fs::path const& destination_directory);

void RelocateProjectReferences(ProjectProperties& properties,
							   agi::Path const& source_paths,
							   agi::fs::path const& destination_directory);

}
