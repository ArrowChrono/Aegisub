#include "subtitle_document.h"
#include "translation_service.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style.h"
#include "resolution_resampler.h"
#include "video_property_update.h"

#include <libaegisub/exception.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <type_traits>

namespace aegisub::gacui {
namespace {
void ValidateSettings(ResampleSettings const& settings) {
	if (settings.source_x <= 0 || settings.source_y <= 0 || settings.dest_x <= 0 || settings.dest_y <= 0)
		throw agi::InvalidInputException(_("Resample dimensions must be positive integers"));
	if (settings.ar_mode < ResampleARMode::Stretch || settings.ar_mode > ResampleARMode::Manual ||
		settings.source_matrix < YCbCrMatrix::rgb || settings.source_matrix > YCbCrMatrix::pc_240m ||
		settings.dest_matrix < YCbCrMatrix::rgb || settings.dest_matrix > YCbCrMatrix::pc_240m)
		throw agi::InvalidInputException(_("Invalid resample aspect ratio or matrix selection"));
	std::array<std::int64_t, 4> margins;
	for (std::size_t i = 0; i < margins.size(); ++i) {
		if (settings.margin[i] < AssStyle::MinMargin || settings.margin[i] > AssStyle::MaxMargin)
			throw agi::InvalidInputException(_("Resample margin is outside the supported range"));
		margins[i] = settings.margin[i];
	}
	double const old_ar = static_cast<double>(settings.source_x) / settings.source_y;
	double const new_ar = static_cast<double>(settings.dest_x) / settings.dest_y;
	if (std::abs(old_ar - new_ar) / new_ar > .01 &&
		(settings.ar_mode == ResampleARMode::AddBorder || settings.ar_mode == ResampleARMode::RemoveBorder)) {
		bool const horizontal = (new_ar > old_ar) != (settings.ar_mode == ResampleARMode::RemoveBorder);
		double const border = horizontal ? (settings.source_y * new_ar - settings.source_x) / 2 : (settings.source_x / new_ar - settings.source_y) / 2;
		if (!std::isfinite(border) || border < std::numeric_limits<int>::min() || border > std::numeric_limits<int>::max())
			throw agi::InvalidInputException(_("Resample borders exceed the supported integer range"));
		auto const offset = static_cast<int>(border);
		if (horizontal)
			margins[0] = margins[1] = offset;
		else
			margins[2] = margins[3] = offset;
	}
	auto const width = settings.source_x + margins[0] + margins[1];
	auto const height = settings.source_y + margins[2] + margins[3];
	if (width <= 0 || height <= 0 || width > std::numeric_limits<int>::max() || height > std::numeric_limits<int>::max())
		throw agi::InvalidInputException(_("Margin-adjusted source dimensions must fit the positive integer range"));
}
}

bool SubtitleDocument::ResampleResolution(ResampleSettings const& settings, presentation::Revision expected_revision) {
	if (!file || revision != expected_revision)
		throw agi::InvalidInputException(_("Subtitle state changed while choosing resample settings; no subtitles were changed"));
	ValidateSettings(settings);
	RetireFontPreview();
	AssFile prepared(*file);
	::ResampleResolution(&prepared, settings);
	return PublishResolutionChange(prepared, AssFile::COMMIT_SCRIPTINFO | AssFile::COMMIT_STYLES | AssFile::COMMIT_DIAG_FULL, _("resolution resampling"));
}

bool SubtitleDocument::ApplyVideoProperties(VideoPropertyUpdateInput const& input, VideoPropertyUpdatePlan const& plan, presentation::Revision expected_revision) {
	if (!file || revision != expected_revision)
		throw agi::InvalidInputException(_("Subtitle state changed while choosing video properties; no subtitles were changed"));
	if (!plan.ShouldCommit())
		return false;
	if (plan.resample_mode)
		ValidateSettings({.margin = {0, 0, 0, 0}, .source_x = input.script_width, .source_y = input.script_height, .dest_x = input.video_width, .dest_y = input.video_height, .ar_mode = *plan.resample_mode, .source_matrix = YCbCrMatrix::rgb, .dest_matrix = YCbCrMatrix::rgb});
	RetireFontPreview();
	AssFile prepared(*file);
	ApplyVideoPropertyUpdatePlan(&prepared, input, plan);
	int const type = AssFile::COMMIT_SCRIPTINFO | (plan.resample_mode ? AssFile::COMMIT_STYLES | AssFile::COMMIT_DIAG_FULL : 0);
	return PublishResolutionChange(prepared, type, _("change script resolution"));
}

bool SubtitleDocument::PublishResolutionChange(AssFile& prepared, int type, std::string const& description) {
	auto original = file->Events.begin();
	for (auto& line : prepared.Events) {
		line.Id = original->Id;
		line.Row = original->Row;
		++original;
	}
	auto const same_entries = [](auto const& a, auto const& b) {
		return std::ranges::equal(a, b, [](auto const& first, auto const& second) { return first.GetEntryData() == second.GetEntryData(); });
	};
	if (same_entries(file->Info, prepared.Info) && same_entries(file->Styles, prepared.Styles) && same_entries(file->Events, prepared.Events))
		return false;
	EnsureHistory();
	UpdateHistoryBookmark();
	file->Info.swap(prepared.Info);
	file->Styles.swap(prepared.Styles);
	static_assert(std::is_nothrow_swappable_v<AssDialogueBase>);
	original = file->Events.begin();
	for (auto& line : prepared.Events) {
		std::swap(static_cast<AssDialogueBase&>(*original), static_cast<AssDialogueBase&>(line));
		++original;
	}
	RecordChange({}, type, description);
	return true;
}
}
