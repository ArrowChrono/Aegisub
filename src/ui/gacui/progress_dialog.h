#pragma once

#include "ui_dispatch.h"

#include <GacUI.h>
#include <libaegisub/background_runner.h>

#include <functional>
#include <memory>
#include <stop_token>
#include <string>

namespace agi {
class BackgroundRunnerFactory;
}

namespace aegisub::gacui {

using ProgressWindowObserver = std::function<void(vl::presentation::controls::GuiWindow *, agi::ui::WeakLifetime)>;

// Construct, run and destroy on the UI thread. The owner and this controller
// must outlive an active Run. Cancellation is cooperative: Run never detaches
// the worker or returns while it can still access the progress sink.
class ProgressDialog {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	ProgressDialog(vl::presentation::controls::GuiWindow& owner, agi::ui::WeakLifetime lifetime,
				   std::string title, std::string message);
	~ProgressDialog();
	ProgressDialog(ProgressDialog const&) = delete;
	ProgressDialog& operator=(ProgressDialog const&) = delete;
	void Run(std::function<void(agi::ProgressSink *)> task);

	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const;
	[[nodiscard]] vl::presentation::controls::GuiButton *GetCancelButton() const;
	[[nodiscard]] vl::presentation::controls::GuiMultilineTextBox *GetLogEditor() const;
	[[nodiscard]] vl::presentation::controls::GuiScroll *GetProgress() const;
	[[nodiscard]] vl::presentation::controls::GuiLabel *GetProgressLabel() const;
	[[nodiscard]] vl::presentation::controls::GuiLabel *GetTitleLabel() const;
	[[nodiscard]] vl::presentation::controls::GuiLabel *GetMessageLabel() const;
};

// Runners marshal UI or worker callers through the installed MainQueue.
// Expired/disabled owners cancel instead of silently running without progress.
[[nodiscard]] std::shared_ptr<agi::BackgroundRunnerFactory> CreateBackgroundRunnerFactory(
	vl::presentation::controls::GuiWindow& owner, agi::ui::WeakLifetime lifetime, ProgressWindowObserver observer = {});

[[nodiscard]] std::shared_ptr<agi::BackgroundRunnerFactory> CreateWorkerBackgroundRunnerFactory(
	std::shared_ptr<agi::BackgroundRunnerFactory> inner, std::stop_token stop, agi::ui::WeakLifetime lifetime);
}
