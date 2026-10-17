#include "subtitle_export.h"
#include "translation_service.h"

#include "ass_file.h"
#include "automation/automation_features.h"
#include "ass_fixstyle_core.h"
#include "export_framerate_file.h"
#include "subtitle_format.h"
#include "subtitle_format_ebu3264.h"

#include <libaegisub/charset_conv.h>
#include <libaegisub/exception.h>
#include <libaegisub/split.h>
#include <libaegisub/format.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <utility>

namespace aegisub::gacui {
namespace {
constexpr char const *N_(char const *source) { return source; }

class EbuExportWriter final : public Ebu3264SubtitleFormat {
	std::function<std::optional<EbuExportSettings>()> settings;

	protected:
	[[nodiscard]] std::optional<EbuExportSettings> GetExportSettings() const override { return settings(); }

	public:
	explicit EbuExportWriter(std::function<std::optional<EbuExportSettings>()> settings) : settings(std::move(settings)) {}
};
}
std::string ExportFilterName(ExportFilter filter) {
	return filter == ExportFilter::TransformFramerate ? N_("Transform Framerate") : N_("Fix Styles");
}
std::string ExportFilterDescription(ExportFilter filter) {
	return filter == ExportFilter::TransformFramerate
			   ? _("Transform subtitle times, including those in override tags, from an input framerate to an output framerate.\n\nThis is useful for converting regular time subtitles to VFRaC time subtitles for hardsubbing.\nIt can also be used to convert subtitles to a different speed video, such as NTSC to PAL speedup.")
			   : _("Fixes styles by replacing any style that isn't available on file with Default.");
}
std::string ExportFilterName(ExportFilterSelection const& selection) {
	return selection.filter == ExportFilter::Automation ? selection.script_name : ExportFilterName(selection.filter);
}
std::string ExportFilterDescription(ExportFilterSelection const& selection) {
	return selection.filter == ExportFilter::Automation ? selection.script_description : ExportFilterDescription(selection.filter);
}
ExportSettings BuildExportSettings(AssFile const& file, agi::vfr::Framerate const& project_fps, agi::vfr::Framerate const& video_fps, std::vector<Automation4::AutomationExportFilter *> const& scripts) {
	ExportSettings result;
	result.filters = {{.filter = ExportFilter::TransformFramerate, .checked = false}, {.filter = ExportFilter::FixStyles, .checked = false}};
	result.automation_settings = file.Properties.automation_settings;
	for (auto *script : scripts)
		if (script && std::ranges::none_of(result.filters, [&](auto const& entry) { return ExportFilterName(entry) == script->Name(); }))
			result.filters.push_back({.filter = ExportFilter::Automation, .checked = false, .script = script, .script_name = script->Name(), .script_description = script->Description()});
	std::ranges::stable_sort(result.filters, [](auto const& a, auto const& b) {
		auto priority = [](auto const& entry) { return entry.script ? entry.script->Priority() : entry.filter == ExportFilter::TransformFramerate ? 1000
																																				  : -5000; };
		return priority(a) > priority(b);
	});
	for (auto token : agi::Split(file.Properties.export_filters, '|')) {
		if (token.empty())
			continue;
		auto found = std::ranges::find_if(result.filters, [&](auto const& entry) { return ExportFilterName(entry) == token; });
		if (found != result.filters.end())
			found->checked = true;
		else
			result.opaque_filters.emplace_back(token.begin(), token.end());
	}
	auto encodings = agi::charset::GetEncodingsList<std::vector<std::string>>();
	result.encoding = std::ranges::find(encodings, file.Properties.export_encoding) == encodings.end()
						  ? "Unicode (UTF-8)"
						  : file.Properties.export_encoding;
	auto input = video_fps.IsLoaded() ? video_fps : project_fps;
	result.input_rate = input.IsLoaded() ? agi::format("%.3f", input.FPS()) : "23.976";
	result.output_rate = result.input_rate;
	result.variable = project_fps.IsVFR();
	return result;
}
std::string ExportFilterPreferences(ExportSettings const& settings) {
	std::string result;
	auto append = [&](std::string const& name) { if (!result.empty()) result += '|'; result += name; };
	for (auto const& entry : settings.filters)
		if (entry.checked)
			append(ExportFilterName(entry));
	for (auto const& name : settings.opaque_filters)
		append(name);
	return result;
}
ExportFramerate ResolveExportFramerate(ExportSettings const& settings, agi::vfr::Framerate const& project_fps) {
	bool const selected = std::ranges::any_of(settings.filters, [](auto const& entry) {
		return entry.checked && entry.filter == ExportFilter::TransformFramerate;
	});
	if (!selected)
		return {};
	auto parse = [](std::string const& text) {
		double value = 0;
		auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
		if (error != std::errc{} || end != text.data() + text.size() || !std::isfinite(value) || value <= 0)
			throw agi::InvalidInputException(_("Framerate must be a finite positive number"));
		return agi::vfr::Framerate(value);
	};
	ExportFramerate result{.source = settings.variable ? project_fps : parse(settings.output_rate), .destination = parse(settings.input_rate)};
	if (!result.source.IsLoaded())
		throw agi::InvalidInputException(_("Variable output requires loaded timecodes"));
	if (settings.reverse)
		std::swap(result.source, result.destination);
	return result;
}
ExportOutput ExportSubtitleSnapshot(AssFile snapshot, agi::fs::path const& path, ExportSettings const& settings,
									agi::vfr::Framerate fps, ExportFramerate const& transform, std::shared_ptr<agi::SingleChoiceInteractionSink> choices, std::function<void(ExportFilter)> const& applied,
									std::function<std::optional<EbuExportSettings>()> const& ebu_settings,
									std::function<void(Automation4::AutomationExportFilter&, AssFile&)> const& process_script, std::function<bool()> const& cancelled) {
	auto check_cancelled = [&] {
		if (cancelled && cancelled())
			throw agi::UserCancelException("Export cancelled");
	};
	snapshot.Properties.automation_settings = settings.automation_settings;
	for (auto const& entry : settings.filters) {
		if (!entry.checked)
			continue;
		check_cancelled();
		if (entry.filter == ExportFilter::Automation) {
			if (!entry.script || !process_script)
				throw agi::InvalidInputException(_("Automation export host is unavailable"));
			process_script(*entry.script, snapshot);
		}
		else if (entry.filter == ExportFilter::FixStyles)
			aegisub::ass_fixstyle::ReplaceMissingStylesWithDefault(&snapshot);
		else {
			TransformAssFileFramerateForExport(snapshot, transform.source, transform.destination);
			fps = transform.destination;
		}
		if (applied && entry.filter != ExportFilter::Automation)
			applied(entry.filter);
	}
	check_cancelled();
	auto const *writer = SubtitleFormat::GetWriter(path);
	std::unique_ptr<EbuExportWriter> ebu_writer;
	if (ebu_settings && dynamic_cast<Ebu3264SubtitleFormat const *>(writer)) {
		ebu_writer = std::make_unique<EbuExportWriter>(ebu_settings);
		writer = ebu_writer.get();
	}
	check_cancelled();
	writer->ExportFile(&snapshot, path, fps, settings.encoding, std::move(choices));
	return {.writer = writer->GetName(), .fps = fps};
}
}
