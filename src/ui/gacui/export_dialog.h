#pragma once
#include "subtitle_export.h"
#include "ui_dispatch.h"
#include <GacUI.h>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <stop_token>
#include <thread>

namespace agi {
class FileDialogService;
class InteractionSink;
}
namespace aegisub::gacui {
class KeyboardShortcuts;
class SingleChoiceDialog;
class EbuExportOptionsDialog;
class ExportDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::unique_ptr<KeyboardShortcuts> keyboard;
	std::unique_ptr<SingleChoiceDialog> choice;
	std::unique_ptr<EbuExportOptionsDialog> ebu_options;
	std::shared_ptr<agi::FileDialogService> files;
	std::shared_ptr<agi::InteractionSink> interactions;
	ExportSettings settings;
	agi::vfr::Framerate project_fps;
	std::function<std::shared_ptr<AssFile>()> prepare;
	std::function<void(ExportSettings const&, bool)> persist;
	std::function<void()> completed;
	std::map<std::string, vl::presentation::controls::GuiControl *, std::less<>> controls;
	std::vector<std::function<void()>> disconnect;
	agi::ui::UiActivationScope activation;
	std::jthread worker;
	bool open = false, pending = false, busy = false, child = false, syncing = false;
	std::string outcome;
	ExportOutput export_output;
	std::vector<ExportFilter> applied_filters;
	template <class Event, class Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void Read();
	void Refresh();
	void Move(int direction);
	void Accept();
	void ShowEbuOptions(std::stop_token const& stop, std::function<void(std::optional<EbuExportSettings>, std::exception_ptr)> const& reply);
	void Cancel();
	void Error(std::exception_ptr const& error);

	public:
	ExportDialog(ExportSettings initial, agi::vfr::Framerate const& fps,
				 std::function<std::shared_ptr<AssFile>()> prepare,
				 std::function<void(ExportSettings const&, bool)> persist, std::function<void()> completed);
	~ExportDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	bool IsOpen() const { return open || pending; }
	auto *GetWindow() const { return window.get(); }
	auto *GetControl(std::string const& name) const { return controls.at(name); }
	auto *GetChoiceDialog() const { return choice.get(); }
	auto *GetEbuOptionsDialog() const { return ebu_options.get(); }
	ExportSettings const& Settings() const { return settings; }
	std::string const& Outcome() const { return outcome; }
	auto const& Output() const { return export_output; }
	auto const& AppliedFilters() const { return applied_filters; }
};
}
