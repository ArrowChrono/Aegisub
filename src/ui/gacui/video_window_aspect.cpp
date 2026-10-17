#include "video_window.h"
#include "translation_service.h"
#include "video_aspect_dialog.h"
#include "composited_video_surface.h"

#include <cmath>
#include <stdexcept>

namespace aegisub::gacui {
bool VideoWindow::CanSetAspectRatio() const {
	auto const& state = Snapshot();
	return state.loaded && !state.opening && state.displayed_frame >= 0 && state.source_generation == aspect_generation && !HasPresentationFailed();
}
bool VideoWindow::SetAspectRatio(VideoAspectMode mode, double ratio) {
	if (!CanSetAspectRatio())
		return false;
	switch (mode) {
		case VideoAspectMode::Default: ratio = 0.0; break;
		case VideoAspectMode::Fullscreen: ratio = 4.0 / 3.0; break;
		case VideoAspectMode::Widescreen: ratio = 16.0 / 9.0; break;
		case VideoAspectMode::Cinematic: ratio = 2.35; break;
		case VideoAspectMode::Custom:
			if (!std::isfinite(ratio) || ratio < 0.5 || ratio > 5.0)
				return false;
			break;
	}
	if (!surface->TrySetAspectRatio(ratio))
		return false;
	aspect_mode = mode;
	RefreshViewportSize();
	if (on_state_changed)
		on_state_changed();
	return true;
}

double VideoWindow::GetAspectRatio() const {
	auto const [width, height] = surface->GetSourceDisplaySize();
	if (height > 0.0)
		return width / height;
	auto const& state = Snapshot();
	return state.height > 0 ? static_cast<double>(state.width) / state.height : 0.0;
}

void VideoWindow::ShowAspectRatio(vl::presentation::controls::GuiWindow& owner) {
	auto const& state = Snapshot();
	if (!CanSetAspectRatio() || IsDialogOpen())
		return;
	aspect_dialog = std::make_unique<VideoAspectDialog>(GetAspectRatio(), [this, generation = state.source_generation](std::optional<double> ratio) {
		aspect_dialog.reset();
		RunAction([this, generation, ratio] {
			if (Snapshot().loaded && !Snapshot().opening && Snapshot().source_generation == generation) {
				if (ratio && !SetAspectRatio(VideoAspectMode::Custom, *ratio))
					throw std::runtime_error(_("Video aspect ratio exceeds the current viewport limits"));
				seek->SetFocused();
			}
			if (on_state_changed)
				on_state_changed();
		});
	});
	aspect_dialog->Show(owner);
	if (on_state_changed)
		on_state_changed();
}
}
