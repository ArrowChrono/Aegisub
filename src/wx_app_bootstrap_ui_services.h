#pragma once

#include "wx_message_box_ui_services.h"
#include "wx_single_choice_dialog.h"

namespace agi {

// Bootstrap notifications and language selection precede the project context.

inline NotificationSink& AppBootstrapNotificationSink() {
	static WxMessageBoxNotificationSink sink(nullptr);
	return sink;
}

inline std::shared_ptr<SingleChoiceInteractionSink> MakeAppBootstrapSingleChoiceInteractionSink() {
	return MakeWindowSingleChoiceInteractionSink();
}

}
