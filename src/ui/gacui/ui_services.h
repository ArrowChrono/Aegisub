#pragma once

#include "ui_dispatch.h"
#include "../../ui_services.h"

#include <memory>

namespace vl::presentation::controls {
class GuiWindow;
}

namespace aegisub::gacui {

class RowClipboard;

// The owner deactivates the lifetime before destroying the window. Bootstrap
// calls on the UI thread also work before or after AppRuntime installs dispatch.
std::shared_ptr<agi::NotificationSink> CreateNotificationSink(
	vl::presentation::controls::GuiWindow& window, agi::ui::WeakLifetime lifetime);
std::shared_ptr<agi::InteractionSink> CreateInteractionSink(
	vl::presentation::controls::GuiWindow& window, agi::ui::WeakLifetime lifetime);
std::shared_ptr<agi::FileDialogService> CreateFileDialogService(
	vl::presentation::controls::GuiWindow& window, agi::ui::WeakLifetime lifetime);
std::shared_ptr<RowClipboard> CreateRowClipboard(
	vl::presentation::controls::GuiWindow& window, agi::ui::WeakLifetime lifetime);
}
