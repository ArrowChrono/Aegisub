#pragma once
#include "subtitle_export.h"
#include "automation/automation_features.h"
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
class AutomationParameterDialog;
struct AutomationExportContext {
	Automation4::AutomationMacroContext context;
	std::shared_ptr<void> lifetime;
	std::vector<Automation4::AutomationExportFilter *> filters;
	std::function<Automation4::AutomationMacroContext()> refresh_context;
	std::function<std::shared_ptr<AssFile>()> configuration_snapshot;
};
class ExportDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	std::unique_ptr<KeyboardShortcuts> keyboard;
	std::unique_ptr<SingleChoiceDialog> choice;
	std::unique_ptr<EbuExportOptionsDialog> ebu_options;
	std::shared_ptr<agi::FileDialogService> files;
	std::shared_ptr<agi::InteractionSink> interactions;
	ExportSettings settings;
	std::map<std::string, std::string> accepted_automation_settings;
	AutomationExportContext automation;
	std::shared_ptr<AssFile> configuration_snapshot;
	std::map<Automation4::AutomationExportFilter *, vl::presentation::compositions::GuiBoundsComposition *> script_containers;
	std::map<Automation4::AutomationExportFilter *, std::shared_ptr<Automation4::AutomationDialog>> script_models;
	std::map<Automation4::AutomationExportFilter *, std::unique_ptr<AutomationParameterDialog>> script_forms;
	Automation4::AutomationExportFilter *visible_script = nullptr;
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
	void PersistPreferences(bool attempted);
	void Refresh();
	void RefreshScriptConfiguration();
	void ReadScriptConfiguration();
	void CreateScriptConfiguration(Automation4::AutomationExportFilter& filter);
	void Move(int direction);
	void Accept();
	void ShowEbuOptions(std::stop_token const& stop, std::function<void(std::optional<EbuExportSettings>, std::exception_ptr)> const& reply);
	void Cancel();
	void Error(std::exception_ptr const& error);

	public:
	ExportDialog(ExportSettings initial, agi::vfr::Framerate const& fps,
				 std::function<std::shared_ptr<AssFile>()> prepare,
				 std::function<void(ExportSettings const&, bool)> persist, std::function<void()> completed, AutomationExportContext automation = {});
	~ExportDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	bool IsOpen() const { return open || pending; }
	[[nodiscard]] bool IsBusy() const { return busy; }
	auto *GetWindow() const { return window.get(); }
	auto GetLifetime() const { return activation.GetLifetime(); }
	auto *GetControl(std::string const& name) const { return controls.at(name); }
	auto *GetChoiceDialog() const { return choice.get(); }
	auto *GetScriptConfiguration() const { return visible_script ? script_forms.at(visible_script).get() : nullptr; }
	auto *GetEbuOptionsDialog() const { return ebu_options.get(); }
	ExportSettings const& Settings() const { return settings; }
	std::string const& Outcome() const { return outcome; }
	auto const& Output() const { return export_output; }
	auto const& AppliedFilters() const { return applied_filters; }
};
}
