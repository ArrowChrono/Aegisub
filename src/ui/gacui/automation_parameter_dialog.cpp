#include "automation_parameter_dialog.h"
#include "localization.h"

#include "AegisubAutomationParameter.h"
#include "AegisubIntegerSpinner.h"
#include "AegisubColorSwatch.h"
#include "automation/automation_ui.h"
#include "color_picker_dialog.h"
#include "event_connections.h"
#include "numeric_spinner.h"
#include "ui_dispatch.h"

#include <GacUI.Windows.h>
#undef GetMessage
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace Automation4;
class ParameterWindow final : public generated::AutomationParameterWindow {
	public:
	using generated::AutomationParameterWindow::fields;
	using generated::AutomationParameterWindow::footer;
	using generated::AutomationParameterWindow::formBody;
};
vl::WString Wide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}
std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<size_t>(bytes.Length())};
}
vl::Nullable<double> ParseFloat(vl::WString const& text, vl::vint) {
	auto ascii = Narrow(text);
	double value = 0;
	auto begin = ascii.data();
	if (!ascii.empty() && ascii.front() == '+')
		++begin;
	auto parsed = std::from_chars(begin, ascii.data() + ascii.size(), value, std::chars_format::general);
	if (parsed.ec != std::errc{} || parsed.ptr != ascii.data() + ascii.size() || !std::isfinite(value))
		return {};
	return vl::Nullable<double>(value);
}
vl::WString FormatFloat(double value, vl::vint) {
	std::array<char, 64> buffer;
	auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value, std::chars_format::general);
	if (result.ec != std::errc{})
		return {};
	return Wide(std::string(buffer.data(), result.ptr));
}
int DecimalPlaces(double value) {
	auto text = Narrow(FormatFloat(value, 0));
	auto exponent_at = text.find_first_of("eE");
	int exponent = 0;
	if (exponent_at != std::string::npos) {
		auto start = text.data() + exponent_at + 1;
		if (*start == '+')
			++start;
		std::from_chars(start, text.data() + text.size(), exponent);
	}
	auto end = exponent_at == std::string::npos ? text.size() : exponent_at;
	auto point = text.find('.');
	auto fractional = point == std::string::npos ? 0 : static_cast<int>(end - point - 1);
	return std::max(0, fractional - exponent);
}
double NormalizeFloatStep(double current, double step, double candidate) {
	if (!std::isfinite(candidate))
		return candidate;
	auto places = std::max(DecimalPlaces(current), DecimalPlaces(step));
	std::array<char, 1500> buffer;
	auto formatted = std::to_chars(buffer.data(), buffer.data() + buffer.size(), candidate, std::chars_format::fixed, places);
	if (formatted.ec != std::errc{})
		return candidate;
	double rounded = candidate;
	auto parsed = std::from_chars(buffer.data(), formatted.ptr, rounded, std::chars_format::fixed);
	return parsed.ec == std::errc{} && parsed.ptr == formatted.ptr && std::isfinite(rounded) ? rounded : candidate;
}
void AddCell(GuiTableComposition& table, GuiControl& control, int row, int column, int rows = 1, int columns = 1) {
	auto *cell = new GuiCellComposition;
	table.AddChild(cell);
	cell->SetSite(row, column, rows, columns);
	cell->AddChild(control.GetBoundsComposition());
}
bool Affirmative(AutomationDialogButtonRole role) {
	return role == AutomationDialogButtonRole::Ok || role == AutomationDialogButtonRole::Yes || role == AutomationDialogButtonRole::Save;
}
}

class AutomationParameterDialog::Impl {
	public:
	AutomationDialog& model;
	std::unique_ptr<ParameterWindow> window;
	std::vector<GuiControl *> controls;
	std::vector<GuiButton *> buttons;
	std::vector<generated::AutomationButton *> button_layouts;
	std::unique_ptr<ColorPickerDialog> color_dialog;
	std::function<void()> completed;
	EventConnections connections;
	agi::ui::UiActivationScope activation;
	GuiWindow *owner = nullptr;
	GuiGraphicsComposition *original_body_parent = nullptr;
	bool embedded = false;
	bool picker_owner_enabled = true;
	GuiGraphicsComposition *previous_focus = nullptr;
	bool open = false;
	bool pending = false;
	bool closing = false;
	bool owner_enabled = true;
	int affirmative = -1;
	int escape = -1;

	Impl(AutomationDialog& model, std::function<void()> completed) : model(model), window(std::make_unique<ParameterWindow>()), completed(std::move(completed)) {
		BindLocalization(*window);
		model.button_pushed = -1;
		original_body_parent = window->formBody->GetParent();
		window->SetHasButtons(model.use_buttons);
		int rows = 1, columns = 1;
		for (auto const& field : model.controls) {
			rows = std::max(rows, field.y + field.height);
			columns = std::max(columns, field.x + field.width);
		}
		window->fields->SetRowsAndColumns(rows, columns);
		for (int row = 0; row < rows; ++row)
			window->fields->SetRowOption(row, GuiCellOption::MinSizeOption());
		for (auto const& field : model.controls) {
			if (field.height > 1) {
				for (int row = field.y; row < field.y + field.height; ++row)
					window->fields->SetRowOption(row, GuiCellOption::PercentageOption(1));
			}
		}
		for (int column = 0; column < columns; ++column)
			window->fields->SetColumnOption(column, GuiCellOption::MinSizeOption());
		for (size_t index = 0; index < model.controls.size(); ++index) {
			auto const& field = model.controls[index];
			GuiControl *layout_control = nullptr;
			GuiControl *control = std::visit([&](auto const& data) -> GuiControl * {
				using T = std::decay_t<decltype(data)>;
				if constexpr (std::is_same_v<T, AutomationDialogLabel>) {
					auto *layout = new generated::AutomationLabel;
					layout_control = layout;
					auto *label = layout->GetFieldControl();
					label->SetText(Wide(data.label));
					return label;
				}
				else if constexpr (std::is_same_v<T, AutomationDialogEdit>) {
					GuiControl *edit;
					if (data.multiline) {
						auto *layout = new generated::AutomationMultiline;
						layout_control = layout;
						edit = layout->GetFieldControl();
					}
					else {
						auto *layout = new generated::AutomationEdit;
						layout_control = layout;
						edit = layout->GetFieldControl();
					}
					edit->SetText(Wide(data.value));
					return edit;
				}
				else if constexpr (std::is_same_v<T, AutomationDialogColor>) {
					auto *button = new generated::AutomationColor;
					button->SetText(Wide(data.value.GetHexFormatted(data.alpha)));
					button->SetSwatchColor(Color(data.value.r, data.value.g, data.value.b));
					connections.Listen(button->GetButton()->Clicked, [this, index](auto *, auto&) { PickColor(index); });
					return button;
				}
				else if constexpr (std::is_same_v<T, AutomationDialogIntEdit> || std::is_same_v<T, AutomationDialogFloatEdit>) {
					if constexpr (std::is_same_v<T, AutomationDialogFloatEdit>) {
						if (data.step <= 0) {
							auto *layout = new generated::AutomationEdit;
							layout_control = layout;
							auto *edit = layout->GetFieldControl();
							edit->SetText(FormatFloat(data.value, 0));
							return edit;
						}
					}
					auto *spinner = new generated::AutomationNumber;
					ConfigureNumericSpinner(*spinner);
					spinner->SetMinimum(data.min);
					spinner->SetMaximum(data.max);
					spinner->SetDefaultValue(data.value);
					if constexpr (std::is_same_v<T, AutomationDialogFloatEdit>) {
						spinner->SetStepValue(data.step);
						auto normalize = spinner->GetNormalizeStep();
						spinner->SetNormalizeStep(decltype(normalize){NormalizeFloatStep});
						auto parse = spinner->GetParseText();
						spinner->SetParseText(decltype(parse){ParseFloat});
						auto format = spinner->GetFormatValue();
						spinner->SetFormatValue(decltype(format){FormatFloat});
						spinner->SetText(FormatFloat(data.value, 0));
					}
					else
						spinner->SetText(vl::itow(data.value));
					return spinner;
				}
				else if constexpr (std::is_same_v<T, AutomationDialogDropdown>) {
					auto *layout = new generated::AutomationDropdown;
					layout_control = layout;
					auto *combo = layout->GetFieldControl();
					auto *items = layout->GetItemsControl();
					int selected = -1;
					for (auto const& item : data.items) {
						if (selected == -1 && item == data.value)
							selected = static_cast<int>(items->GetItems().Count());
						items->GetItems().Add(vl::Ptr(new list::TextItem(Wide(item))));
					}
					combo->SetSelectedIndex(selected);
					combo->SetText(Wide(data.value));
					return combo;
				}
				else {
					auto *layout = new generated::AutomationCheckbox;
					layout_control = layout;
					auto *check = layout->GetFieldControl();
					check->SetText(Wide(data.label));
					check->SetSelected(data.value);
					return check;
				}
			},
											 field.value);
			if (!field.hint.empty()) {
				auto *hint = new generated::AutomationLabel;
				hint->GetFieldControl()->SetText(Wide(field.hint));
				control->SetTooltipControl(hint);
			}
			controls.push_back(control);
			if (std::holds_alternative<AutomationDialogIntEdit>(field.value) || std::holds_alternative<AutomationDialogFloatEdit>(field.value))
				connections.Listen(control->TextChanged, [this](auto *, auto&) { RefreshValidation(); });
			AddCell(*window->fields, *(layout_control ? layout_control : control), field.y, field.x, field.height, field.width);
		}
		if (model.use_buttons && model.buttons.empty()) {
			model.buttons.push_back({.role = AutomationDialogButtonRole::Ok, .label = ""});
			model.buttons.push_back({.role = AutomationDialogButtonRole::Cancel, .label = ""});
		}
		window->footer->SetRowsAndColumns(1, static_cast<vl::vint>(model.buttons.size() + 1));
		window->footer->SetRowOption(0, GuiCellOption::MinSizeOption());
		window->footer->SetColumnOption(0, GuiCellOption::PercentageOption(1));
		for (size_t index = 0; model.use_buttons && index < model.buttons.size(); ++index) {
			auto *layout = new generated::AutomationButton;
			auto *button = layout->GetFieldControl();
			button_layouts.push_back(layout);
			auto label = model.buttons[index].label;
			if (label.empty()) {
				switch (model.buttons[index].role) {
					case AutomationDialogButtonRole::Ok: label = _("OK"); break;
					case AutomationDialogButtonRole::Yes: label = _("Yes"); break;
					case AutomationDialogButtonRole::Save: label = _("Save"); break;
					case AutomationDialogButtonRole::Apply: label = _("Apply"); break;
					case AutomationDialogButtonRole::Close: label = _("Close"); break;
					case AutomationDialogButtonRole::No: label = _("No"); break;
					case AutomationDialogButtonRole::Cancel: label = _("Cancel"); break;
					case AutomationDialogButtonRole::Help: label = _("Help"); break;
					case AutomationDialogButtonRole::ContextHelp: label = "?"; break;
					default: break;
				}
			}
			button->SetText(Wide(label));
			layout->SetIsCancel(model.buttons[index].role == AutomationDialogButtonRole::Cancel);
			buttons.push_back(button);
			window->footer->SetColumnOption(static_cast<vl::vint>(index + 1), GuiCellOption::MinSizeOption());
			AddCell(*window->footer, *layout, 0, static_cast<int>(index + 1));
			auto role = model.buttons[index].role;
			if (Affirmative(role))
				affirmative = static_cast<int>(index);
			if (role == AutomationDialogButtonRole::Close || role == AutomationDialogButtonRole::No)
				escape = static_cast<int>(index);
			connections.Listen(button->Clicked, [this, index](auto *, auto&) { Finish(static_cast<int>(index)); });
		}
		if (escape == -1) {
			for (size_t index = 0; index < model.buttons.size(); ++index)
				if (model.buttons[index].role == AutomationDialogButtonRole::Cancel)
					escape = static_cast<int>(index);
		}
		connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](auto *, GuiKeyEventArgs& args) {
			if (args.handled || args.ctrl || args.shift || args.alt || args.osSuper)
				return;
			if (args.code == VKEY::KEY_ESCAPE) {
				args.handled = true;
				Finish(RefreshValidation() ? escape : -1);
			}
			else if (args.code == VKEY::KEY_RETURN && affirmative >= 0) {
				auto *focused = window->GetGraphicsHost()->GetFocusedComposition();
				for (auto *control : controls) {
					auto *multiline = dynamic_cast<GuiMultilineTextBox *>(control);
					if (multiline && focused == multiline->GetFocusableComposition())
						return;
				}
				args.handled = true;
				Finish(affirmative);
			}
		});
		RefreshValidation();
		window->GetBoundsComposition()->ForceCalculateSizeImmediately();
		window->SetClientSize(window->GetBoundsComposition()->GetCachedMinSize());
	}

	~Impl() {
		activation.Deactivate();
		completed = {};
		auto restore_picker_owner = color_dialog && color_dialog->IsOpen();
		auto *picker_owner = embedded ? owner : window.get();
		color_dialog.reset();
		if (restore_picker_owner && picker_owner)
			picker_owner->SetEnabled(picker_owner_enabled);
		if (open)
			SendMessageW(windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle(), WM_CLOSE, 0, 0);
		if (pending && owner)
			owner->SetEnabled(owner_enabled);
		if (previous_focus)
			owner->GetGraphicsHost()->SetFocus(previous_focus);
		connections.DisconnectAll();
		if (embedded) {
			auto *body = window->formBody;
			if (auto *parent = body->GetParent())
				parent->RemoveChild(body);
			original_body_parent->AddChild(body);
		}
	}

	bool RefreshValidation() {
		bool invalid = false;
		for (size_t index = 0; index < controls.size(); ++index) {
			std::visit([&](auto const& data) {
				using T = std::decay_t<decltype(data)>;
				if constexpr (std::is_same_v<T, AutomationDialogIntEdit>) {
					auto text = Narrow(controls[index]->GetText());
					int number = 0;
					auto parsed = std::from_chars(text.data(), text.data() + text.size(), number);
					invalid |= parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || number < data.min || number > data.max;
				}
				else if constexpr (std::is_same_v<T, AutomationDialogFloatEdit>) {
					auto number = ParseFloat(controls[index]->GetText(), 0);
					invalid |= !number || number.Value() < data.min || number.Value() > data.max;
				}
			},
					   model.controls[index].value);
		}
		window->SetInvalid(invalid);
		for (auto *layout : button_layouts)
			layout->SetValid(!invalid);
		return !invalid;
	}

	bool ReadBack() {
		bool valid = true;
		for (size_t index = 0; index < controls.size(); ++index) {
			auto *control = controls[index];
			std::visit([&](auto& data) {
				using T = std::decay_t<decltype(data)>;
				if constexpr (std::is_same_v<T, AutomationDialogEdit> || std::is_same_v<T, AutomationDialogDropdown>)
					data.value = Narrow(control->GetText());
				else if constexpr (std::is_same_v<T, AutomationDialogCheckbox>)
					data.value = static_cast<GuiSelectableButton *>(control)->GetSelected();
				else if constexpr (std::is_same_v<T, AutomationDialogIntEdit>) {
					auto text = Narrow(control->GetText());
					int number = 0;
					auto parsed = std::from_chars(text.data(), text.data() + text.size(), number);
					if (parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() && number >= data.min && number <= data.max)
						data.value = number;
					else
						valid = false;
				}
				else if constexpr (std::is_same_v<T, AutomationDialogFloatEdit>) {
					auto number = ParseFloat(control->GetText(), 0);
					if (number && number.Value() >= data.min && number.Value() <= data.max)
						data.value = number.Value();
					else
						valid = false;
				}
			},
					   model.controls[index].value);
		}
		window->SetInvalid(!valid);
		return valid;
	}

	void PickColor(size_t index) {
		if (color_dialog && color_dialog->IsOpen())
			return;
		auto& value = std::get<AutomationDialogColor>(model.controls[index].value);
		color_dialog = std::make_unique<ColorPickerDialog>(Tr("Color"), value.value, [this, index](std::optional<agi::Color> color) {
			if (!color)
				return;
			auto& data = std::get<AutomationDialogColor>(model.controls[index].value);
			data.value = *color;
			controls[index]->SetText(Wide(data.value.GetHexFormatted(data.alpha)));
			static_cast<generated::AutomationColor *>(controls[index])->SetSwatchColor(Color(data.value.r, data.value.g, data.value.b));
		});
		color_dialog->SetAlphaEnabled(value.alpha);
		auto *picker_owner = embedded ? owner : window.get();
		picker_owner_enabled = picker_owner->GetEnabled();
		color_dialog->Show(*picker_owner);
	}

	void Finish(int index) {
		if (!open || closing)
			return;
		auto valid = ReadBack();
		if (!valid && index >= 0 && model.buttons[static_cast<size_t>(index)].role != AutomationDialogButtonRole::Cancel)
			return;
		model.button_pushed = index;
		closing = true;
		window->Close();
	}

	void Embed(GuiWindow& parent, GuiGraphicsComposition& container) {
		if (model.use_buttons || open || pending)
			throw std::logic_error("Only inactive buttonless automation forms can be embedded");
		owner = &parent;
		auto *body = window->formBody;
		if (auto *previous = body->GetParent())
			previous->RemoveChild(body);
		body->SetAlignmentToParent(Margin(0, 0, 0, 0));
		container.AddChild(body);
		embedded = true;
	}

	void Show(GuiWindow& parent) {
		owner = &parent;
		owner_enabled = parent.GetEnabled();
		previous_focus = parent.GetGraphicsHost()->GetFocusedComposition();
		open = true;
		auto bounds = parent.GetNativeWindow()->GetBounds();
		auto size = window->GetNativeWindow()->GetBounds().GetSize();
		window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
		window->ShowModal(&parent, [this] {
			ReadBack();
			open = false;
			if (!activation.IsActive())
				return;
			pending = true;
			agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
				owner->SetEnabled(owner_enabled);
				if (previous_focus)
					owner->GetGraphicsHost()->SetFocus(previous_focus);
				pending = false;
				auto finish = std::move(completed);
				if (finish)
					finish();
			});
		});
		connections.Listen(window->WindowReadyToClose, [this](auto *, auto&) {
			if (pending && activation.IsActive())
				owner->SetEnabled(false);
		});
	}
};
AutomationParameterDialog::AutomationParameterDialog(AutomationDialog& model, std::function<void()> completed) : impl(std::make_unique<Impl>(model, std::move(completed))) {}
AutomationParameterDialog::~AutomationParameterDialog() = default;
void AutomationParameterDialog::Show(GuiWindow& owner) { impl->Show(owner); }
void AutomationParameterDialog::Embed(GuiWindow& owner, GuiGraphicsComposition& container) { impl->Embed(owner, container); }
void AutomationParameterDialog::Cancel() { impl->Finish(-1); }
bool AutomationParameterDialog::ReadBack() { return impl->ReadBack(); }
bool AutomationParameterDialog::IsOpen() const { return impl->open || impl->pending; }
GuiWindow *AutomationParameterDialog::GetWindow() const { return impl->window.get(); }
GuiControl *AutomationParameterDialog::GetControl(size_t index) const { return index < impl->controls.size() ? impl->controls[index] : nullptr; }
GuiControl *AutomationParameterDialog::GetControl(std::string const& name) const {
	for (size_t index = 0; index < impl->model.controls.size(); ++index)
		if (impl->model.controls[index].name == name)
			return GetControl(index);
	return nullptr;
}
GuiButton *AutomationParameterDialog::GetButton(size_t index) const { return index < impl->buttons.size() ? impl->buttons[index] : nullptr; }
ColorPickerDialog *AutomationParameterDialog::GetColorDialog() const { return impl->color_dialog.get(); }
}
