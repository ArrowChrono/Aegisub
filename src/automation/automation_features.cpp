#include "automation_features.h"

#include "automation_ui.h"
#include "../ass_file.h"
#include "../string_codec.h"

namespace Automation4 {
std::string AutomationExportFilter::SettingsIdentifier() const {
	return inline_string_encode(Name());
}

void AutomationExportFilter::LoadSettings(AssFile const& file, AutomationDialog& dialog) const {
	auto const& settings = file.Properties.automation_settings;
	auto const it = settings.find(SettingsIdentifier());
	if (it != settings.end() && !it->second.empty())
		dialog.Unserialise(it->second);
}

void AutomationExportFilter::SaveSettings(AssFile& file, AutomationDialog& dialog) const {
	file.Properties.automation_settings[SettingsIdentifier()] = dialog.Serialise();
}
}
