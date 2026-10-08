#pragma once

#include "../../ebu_export_settings.h"
#include <libaegisub/vfr.h>
#include <libaegisub/fs_fwd.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class AssFile;
namespace agi {
class SingleChoiceInteractionSink;
}
namespace aegisub::gacui {
enum class ExportFilter { TransformFramerate,
						  FixStyles };
struct ExportFilterSelection {
	ExportFilter filter;
	bool checked = false;
};
struct ExportSettings {
	std::vector<ExportFilterSelection> filters;
	std::vector<std::string> opaque_filters;
	std::string encoding;
	std::string input_rate;
	std::string output_rate;
	bool variable = false;
	bool reverse = false;
};
struct ExportFramerate {
	agi::vfr::Framerate source;
	agi::vfr::Framerate destination;
};
std::string ExportFilterName(ExportFilter filter);
std::string ExportFilterDescription(ExportFilter filter);
ExportSettings BuildExportSettings(AssFile const& file, agi::vfr::Framerate const& project_fps, agi::vfr::Framerate const& video_fps);
std::string ExportFilterPreferences(ExportSettings const& settings);
ExportFramerate ResolveExportFramerate(ExportSettings const& settings, agi::vfr::Framerate const& project_fps);
struct ExportOutput {
	std::string writer;
	agi::vfr::Framerate fps;
};
ExportOutput ExportSubtitleSnapshot(AssFile snapshot, agi::fs::path const& path, ExportSettings const& settings,
									agi::vfr::Framerate fps, ExportFramerate const& transform, std::shared_ptr<agi::SingleChoiceInteractionSink> choices, std::function<void(ExportFilter)> const& applied = {},
									std::function<std::optional<EbuExportSettings>()> const& ebu_settings = {});
}
