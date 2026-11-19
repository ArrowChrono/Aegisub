#pragma once

#include "ui_dispatch.h"
#include <libaegisub/color.h>
#include <GacUI.h>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace aegisub::gacui {

enum class ColorPickerAction { Accept,
							   Cancel,
							   Help };
enum class ColorPickerSpace { RGB,
							  HSL,
							  HSV };
std::string FormatColorText(agi::Color color);
std::optional<agi::Color> ParseColorText(std::string const& text);

class ColorPickerScreenSource {
	public:
	virtual ~ColorPickerScreenSource() = default;
	virtual std::vector<agi::Color> ReadRegion(int screen_x, int screen_y, int extent) = 0;
	virtual void Cancel() = 0;
};

class ColorPickerDialog {
	class Impl;
	std::unique_ptr<Impl> impl;

	public:
	ColorPickerDialog(vl::WString title, agi::Color initial, std::function<void(std::optional<agi::Color>)> completed);
	~ColorPickerDialog();
	ColorPickerDialog(ColorPickerDialog const&) = delete;
	ColorPickerDialog& operator=(ColorPickerDialog const&) = delete;
	void Show(vl::presentation::controls::GuiWindow& owner);
	void SetPreviewCallback(std::function<void(agi::Color)> preview);
	void SetAlphaEnabled(bool enabled);
	void SetRememberState(bool remember);
	void SetScreenSource(std::shared_ptr<ColorPickerScreenSource> source);
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const;
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(ColorPickerAction action) const;
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetValueEditor() const;
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetHtmlEditor() const;
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetAlphaEditor(bool hexadecimal = false) const;
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetChannelEditor(ColorPickerSpace space, int channel) const;
	[[nodiscard]] vl::presentation::controls::GuiComboBoxListControl *GetModeControl() const;
	[[nodiscard]] vl::presentation::controls::GuiControl *GetSpectrumControl(int axis = 0) const;
	[[nodiscard]] vl::presentation::controls::GuiControl *GetRecentControl() const;
	[[nodiscard]] vl::presentation::controls::GuiControl *GetDropperControl(bool grid = false) const;
	[[nodiscard]] agi::Color GetColor() const;
	[[nodiscard]] bool IsOpen() const;
};
}
