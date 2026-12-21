#include "resample_dialog_policy.h"

#include "ass/tag_definition.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "async_video_provider.h"

#include <libaegisub/ass/command.h>
#include <libaegisub/ass/text.h>

#include <cstring>
#include <string_view>

ResampleDialogReference BuildResampleDialogReference(AssFile const& file, AsyncVideoProvider const* provider) {
	ResampleDialogReference reference;
	file.GetResolution(ScriptResolutionType::PlayRes, reference.script_w, reference.script_h);
	reference.script_matrix = MatrixFromString(file.GetScriptInfo("YCbCr Matrix"));

	if (provider) {
		reference.has_video = true;
		reference.video_w = provider->GetWidth();
		reference.video_h = provider->GetHeight();
		reference.video_matrix = MatrixFromString(provider->GetRealColorSpace());
	}
	else {
		reference.video_w = reference.script_w;
		reference.video_h = reference.script_h;
		reference.video_matrix = YCbCrMatrix::rgb;
	}

	return reference;
}

void InitializeResampleSettings(ResampleSettings& settings, ResampleDialogReference const& reference) {
	std::memset(&settings, 0, sizeof(settings));
	settings.source_x = reference.script_w;
	settings.source_y = reference.script_h;
	settings.source_matrix = reference.script_matrix;
	settings.dest_x = reference.video_w;
	settings.dest_y = reference.video_h;
	settings.dest_matrix = reference.has_video ? reference.video_matrix : reference.script_matrix;
}

ResampleDialogButtonState BuildResampleDialogButtonState(ResampleDialogReference const& reference,
                                                         ResampleSettings const& settings,
                                                         bool symmetrical) {
	ResampleDialogButtonState state;
	state.from_video_enabled = reference.has_video
		&& (settings.dest_x != reference.video_w || settings.dest_y != reference.video_h);
	state.from_script_enabled = settings.source_x != reference.script_w || settings.source_y != reference.script_h;
	state.ar_mode_enabled = ResampleAspectRatioChanged(settings.source_x, settings.source_y, settings.dest_x, settings.dest_y);

	bool const margins = state.ar_mode_enabled && settings.ar_mode == ResampleARMode::Manual;
	state.symmetrical_enabled = margins;
	state.margin_left_enabled = margins;
	state.margin_top_enabled = margins;
	state.margin_right_enabled = margins && !symmetrical;
	state.margin_bottom_enabled = margins && !symmetrical;
	return state;
}

bool HasLayoutResSensitiveTags(AssFile const& file) {
	for (auto const& line : file.Events) {
		if (line.Comment)
			continue;

		// Keep disputed opening braces and malformed or nested commands in the warning scope.
		std::string_view text = line.Text.get();
		for (size_t offset = 0; offset < text.size();) {
			auto [open, close] = agi::ass::NextBraceBlock(text, offset, agi::ass::BraceMode::Raw);
			if (open == std::string_view::npos) {
				break;
			}
			auto body = text.substr(open + 1, close - open - 1);
			for (auto slash = body.find('\\'); slash != std::string_view::npos; slash = body.find('\\', slash + 1)) {
				auto command = body.substr(slash + 1);
				command.remove_prefix(agi::ass::CommandPadding(command));
				auto const *def = aegisub::ass::RecognizeEditorPrefix(command);
				if (def != nullptr && (def->name == "frx" || def->name == "fry" || def->name == "be")) {
					return true;
				}
			}
			if (close == std::string_view::npos) {
				break;
			}
			offset = close + 1;
		}
	}
	return false;
}
