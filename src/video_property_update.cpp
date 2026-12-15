#include "video_property_update.h"

#include "ass_file.h"
#include "async_video_provider.h"
#include "resolution_resampler.h"
#include "translation_service.h"

VideoPropertyUpdateInput BuildVideoPropertyUpdateInput(AssFile const* file,
                                                       AsyncVideoProvider const* provider,
                                                       VideoResolutionMismatchMode mismatch_mode) {
	int sx, sy;
	return {
		provider->ShouldSetVideoProperties(),
		file->GetScriptInfo("YCbCr Matrix"),
		provider->GetColorSpace(),
		file->GetResolutionType(ScriptResolutionType::PlayRes, sx, sy),
		sx,
		sy,
		provider->GetWidth(),
		provider->GetHeight(),
		file->GetScriptInfoAsInt("LayoutResX"),
		file->GetScriptInfoAsInt("LayoutResY"),
		mismatch_mode
	};
}

void ApplyVideoPropertyUpdatePlan(AssFile *file, VideoPropertyUpdateInput const& input, VideoPropertyUpdatePlan const& plan) {
	if (!plan.ShouldCommit()) return;

	int changes = 0;
	if (plan.resample_mode) {
		changes = ApplyResample(*file, {
			.source_x = input.script_width, .source_y = input.script_height,
			.dest_x = input.video_width, .dest_y = input.video_height,
			.ar_mode = *plan.resample_mode
		});
	}
	else if (plan.set_resolution) {
		changes = ApplyScriptResolution(*file, input.video_width, input.video_height);
	}
	else if (plan.set_layout_res) {
		auto x = std::to_string(input.video_width);
		auto y = std::to_string(input.video_height);
		if (file->GetScriptInfo("LayoutResX") != x || file->GetScriptInfo("LayoutResY") != y) {
			file->SetScriptInfo("LayoutResX", x);
			file->SetScriptInfo("LayoutResY", y);
			changes |= AssFile::COMMIT_SCRIPTINFO;
		}
	}

	if (plan.update_matrix && file->GetScriptInfo("YCbCr Matrix") != input.provider_matrix) {
		file->SetScriptInfo("YCbCr Matrix", input.provider_matrix);
		changes |= AssFile::COMMIT_SCRIPTINFO;
	}
	if (changes)
		file->Commit(_("change script resolution"), changes);
}
