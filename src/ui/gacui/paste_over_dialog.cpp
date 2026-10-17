#include "paste_over_dialog.h"

#include "localization.h"

#include <GacUI.Windows.h>
#undef GetMessage

#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
}

PasteOverDialog::PasteOverDialog(std::vector<bool> const& initial,
								 std::function<void(std::optional<std::vector<bool>>)> completed)
	: window(std::make_unique<GuiWindow>(theme::ThemeName::Window)), completed(std::move(completed)) {
	window->SetText(Tr("Select Fields to Paste Over"));
	// The themed title bar is inside GacUI's client area. Leave room for it as
	// well as the field list, presets and a separate bottom action row.
	window->SetClientSize(Size(400, 500));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(400, 500));
	window->SetSizeBox(false);
	window->SetMaximizedBox(false);
	window->SetMinimizedBox(false);
	auto *label = new GuiLabel(theme::ThemeName::Label);
	label->SetText(Tr("Choose fields to replace in the target rows:"));
	label->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 12, 12, -1));
	window->AddChild(label);
	std::array names{Tr("Comment"), Tr("Layer"), Tr("Start time"), Tr("End time"), Tr("Style"), Tr("Actor"),
					 Tr("Margin left"), Tr("Margin right"), Tr("Margin vertical"), Tr("Effect"), Tr("Text")};
	for (std::size_t i = 0; i < fields.size(); ++i) {
		auto *field = new GuiSelectableButton(theme::ThemeName::CheckBox);
		field->SetText(names.at(i));
		field->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 44 + static_cast<int>(i) * 28, 12, -1));
		field->GetBoundsComposition()->SetPreferredMinSize(Size(0, 26));
		window->AddChild(field);
		fields[i] = field;
	}
	SetFields(paste_over_policy::NormalizeFields(initial));
	std::array button_names{Tr("All"), Tr("None"), Tr("Times"), Tr("Text"), Tr("Paste over"), Tr("Cancel")};
	for (std::size_t i = 0; i < buttons.size(); ++i) {
		auto *button = new GuiButton(theme::ThemeName::Button);
		button->SetText(button_names.at(i));
		button->GetBoundsComposition()->SetPreferredMinSize(Size(i < 4 ? 84 : 96, 30));
		button->GetBoundsComposition()->SetAlignmentToParent(i < 4
																 ? Margin(12 + static_cast<int>(i) * 92, 366, -1, -1)
																 : Margin(-1, -1, i == 4 ? 116 : 12, 12));
		window->AddChild(button);
		buttons[i] = button;
	}
	connections.Listen(GetButton(PasteOverAction::All)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { SetFields(paste_over_policy::BuildAllFields(true)); });
	connections.Listen(GetButton(PasteOverAction::None)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { SetFields(paste_over_policy::BuildAllFields(false)); });
	connections.Listen(GetButton(PasteOverAction::Times)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { SetFields(paste_over_policy::BuildTimesFields()); });
	connections.Listen(GetButton(PasteOverAction::Text)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { SetFields(paste_over_policy::BuildTextFields()); });
	connections.Listen(GetButton(PasteOverAction::Apply)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Accept(); });
	connections.Listen(GetButton(PasteOverAction::Cancel)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Cancel(); });
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
		if (args.code == VKEY::KEY_ESCAPE && !args.ctrl && !args.shift && !args.alt) {
			args.handled = true;
			Cancel();
		}
	});
}

PasteOverDialog::~PasteOverDialog() {
	activation.Deactivate();
	completed = {};
	if (open) {
		result.reset();
		// GacUI Close() posts WM_CLOSE. Complete only this owned window's close
		// synchronously while its owner is still alive; never pump global input.
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	connections.DisconnectAll();
}

void PasteOverDialog::SetFields(std::vector<bool> const& values) {
	for (std::size_t i = 0; i < fields.size(); ++i)
		fields[i]->SetSelected(values.at(i));
}

void PasteOverDialog::Accept() {
	if (!open || closing)
		return;
	std::vector<bool> selected;
	selected.reserve(fields.size());
	for (auto *field : fields)
		selected.push_back(field->GetSelected());
	result = std::move(selected);
	closing = true;
	window->Close();
}

void PasteOverDialog::Cancel() {
	if (!open || closing)
		return;
	result.reset();
	closing = true;
	window->Close();
}

void PasteOverDialog::Show(GuiWindow& owner) {
	open = true;
	window->MoveToScreenCenter();
	window->ShowModal(&owner, [this] {
		open = false;
		if (!activation.IsActive())
			return;
		pending = true;
		// Finish only after GacUI has restored the owner's modal state. This
		// also keeps reentrant commands from deleting a window inside its close.
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			auto finish = std::move(completed);
			auto selection = std::move(result);
			pending = false;
			if (finish)
				finish(std::move(selection));
		});
	});
}

}
