#pragma once

#include "../../ebu_export_settings.h"
#include <libaegisub/vfr.h>
#include <libaegisub/fs_fwd.h>

#include <functional>
#include <memory>
#include <map>
#include <optional>
#include <string>
#include <vector>

class AssFile;
namespace Automation4 {
class AutomationExportFilter;
}
namespace agi {
class SingleChoiceInteractionSink;
}
namespace aegisub::gacui {
enum class ExportFilter { TransformFramerate,
						  FixStyles,
						  Automation };
struct ExportFilterSelection {
	ExportFilter filter;
	bool checked = false;
	Automation4::AutomationExportFilter *script = nullptr;
	std::string script_name;
	std::string script_description;
};
struct ExportSettings {
	std::vector<ExportFilterSelection> filters;
	std::vector<std::string> opaque_filters;
	std::map<std::string, std::string> automation_settings;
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
std::string ExportFilterName(ExportFilterSelection const& selection);
std::string ExportFilterDescription(ExportFilterSelection const& selection);
std::string ExportFilterDescription(ExportFilter filter);
ExportSettings BuildExportSettings(AssFile const& file, agi::vfr::Framerate const& project_fps, agi::vfr::Framerate const& video_fps, std::vector<Automation4::AutomationExportFilter *> const& scripts = {});
std::string ExportFilterPreferences(ExportSettings const& settings);
ExportFramerate ResolveExportFramerate(ExportSettings const& settings, agi::vfr::Framerate const& project_fps);
struct ExportOutput {
	std::string writer;
	agi::vfr::Framerate fps;
};
ExportOutput ExportSubtitleSnapshot(AssFile snapshot, agi::fs::path const& path, ExportSettings const& settings,
									agi::vfr::Framerate fps, ExportFramerate const& transform, std::shared_ptr<agi::SingleChoiceInteractionSink> choices, std::function<void(ExportFilter)> const& applied = {},
									std::function<std::optional<EbuExportSettings>()> const& ebu_settings = {},
									std::function<void(Automation4::AutomationExportFilter&, AssFile&)> const& process_script = {}, std::function<bool()> const& cancelled = {});
}
