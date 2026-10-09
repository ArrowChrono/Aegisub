#include "video_window.h"
#include "dummy_video_dialog.h"
#include "video_aspect_dialog.h"
#include "video_details_dialog.h"

#include "options.h"
#include <libaegisub/fs.h>

namespace aegisub::gacui {
void VideoWindow::ShowDummyVideo(vl::presentation::controls::GuiWindow& owner) {
	if (IsDialogOpen() || Snapshot().opening)
		return;
	dummy_dialog = std::make_unique<DummyVideoDialog>([this](std::optional<std::string> filename) {
		dummy_dialog.reset();
		RunAction([this, &filename] {
			if (filename) {
				details_dialog.reset();
				CancelJump();
				CancelColorPick();
				if (before_source_change)
					before_source_change();
				video_error.clear();
				DismissChoice();
				session->Open(agi::fs::PathFromString(*filename), OPT_GET("Video/Provider")->GetString());
			}
			if (on_state_changed)
				on_state_changed();
		});
	},
													  report_error);
	dummy_dialog->Show(owner);
	if (on_state_changed)
		on_state_changed();
}

bool VideoWindow::IsDialogOpen() const {
	return (aspect_dialog && aspect_dialog->IsOpen()) || IsJumpDialogOpen() || (dummy_dialog && dummy_dialog->IsOpen()) || (details_dialog && details_dialog->IsOpen());
}
}
