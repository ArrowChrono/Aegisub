#pragma once

#include <GacUI.h>
#include <functional>
#include <memory>
#include <string>

namespace Automation4 {
class AutomationDialog;
}
namespace aegisub::gacui {
class ColorPickerDialog;
class AutomationParameterDialog {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	AutomationParameterDialog(Automation4::AutomationDialog& model, std::function<void()> completed = {});
	~AutomationParameterDialog();
	AutomationParameterDialog(AutomationParameterDialog const&) = delete;
	AutomationParameterDialog& operator=(AutomationParameterDialog const&) = delete;
	void Show(vl::presentation::controls::GuiWindow& owner);
	void Embed(vl::presentation::controls::GuiWindow& owner, vl::presentation::compositions::GuiGraphicsComposition& container);
	void Cancel();
	bool ReadBack();
	[[nodiscard]] bool IsOpen() const;
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const;
	[[nodiscard]] vl::presentation::controls::GuiControl *GetControl(size_t index) const;
	[[nodiscard]] vl::presentation::controls::GuiControl *GetControl(std::string const& name) const;
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(size_t index) const;
	[[nodiscard]] ColorPickerDialog *GetColorDialog() const;
};
}
