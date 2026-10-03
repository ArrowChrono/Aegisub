#include "font_picker_dialog.h"

#include <GacUI.Windows.h>
#undef GetMessage

#include <cctype>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

vl::WString ToWide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

std::string ToNarrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return { reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length()) };
}
}

FontPickerDialog::FontPickerDialog(std::string face, int point_size, std::function<void(std::optional<std::pair<std::string, int>>)> completed)
	: window(std::make_unique<GuiWindow>(theme::ThemeName::Window)), completed(std::move(completed)) {
	window->SetText(L"Select Font Face and Size");
	window->SetClientSize(Size(380, 168));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(380, 168));
	window->SetSizeBox(false);
	window->SetMaximizedBox(false);
	window->SetMinimizedBox(false);

	auto make_entry = [this](wchar_t const *caption, int y, vl::WString const& initial, int field_width) {
		auto *label = new GuiLabel(theme::ThemeName::Label);
		label->SetText(caption);
		label->GetBoundsComposition()->SetExpectedBounds(Rect(Point(12, y), Size(52, 24)));
		window->AddChild(label);
		auto *control = new GuiSinglelineTextBox(theme::ThemeName::SinglelineTextBox);
		control->SetAcceptTabInput(false);
		control->LoadTextAndClearUndoRedo(initial);
		control->GetBoundsComposition()->SetExpectedBounds(Rect(Point(68, y), Size(field_width, 24)));
		window->AddChild(control);
		return control;
	};
	this->face = make_entry(L"Face:", 12, ToWide(face), 300);
	this->size = make_entry(L"Size:", 40, vl::itow(point_size), 80);

	struct ButtonSpec {
		FontPickerAction action;
		wchar_t const *text;
		int x;
	};
	for (auto const& spec : std::array{ ButtonSpec{ FontPickerAction::Accept, L"OK", 200 }, ButtonSpec{ FontPickerAction::Cancel, L"Cancel", 282 } }) {
		auto *button = new GuiButton(theme::ThemeName::Button);
		button->SetText(spec.text);
		button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(spec.x, 114), Size(70, 28)));
		window->AddChild(button);
		buttons.at(static_cast<std::size_t>(spec.action)) = button;
	}

	Listen(GetButton(FontPickerAction::Accept)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Accept(); });
	Listen(GetButton(FontPickerAction::Cancel)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Cancel(); });
	for (auto *control : { this->face, this->size })
		Listen(control->GetFocusableComposition()->GetEventReceiver()->keyDown, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
			if (args.code == VKEY::KEY_RETURN && !args.ctrl && !args.shift && !args.alt) {
				args.handled = true;
				Accept();
			}
		});
	Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
		if (args.code == VKEY::KEY_ESCAPE && !args.ctrl && !args.shift && !args.alt) {
			args.handled = true;
			Cancel();
		}
	});
}

FontPickerDialog::~FontPickerDialog() {
	activation.Deactivate();
	completed = {};
	if (open) {
		result.reset();
		// GacUI Close() posts WM_CLOSE. Complete only this owned window's close
		// synchronously while its owner is still alive; never pump global input.
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	for (auto& detach : disconnect)
		detach();
}

void FontPickerDialog::Show(GuiWindow& owner) {
	open = true;
	window->MoveToScreenCenter();
	window->ShowModal(&owner, [this] {
		open = false;
		if (!activation.IsActive())
			return;
		pending = true;
		// Finish only after GacUI has restored the owner's modal state, so the
		// document edit cannot delete a window inside its own close.
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			auto finish = std::move(completed);
			auto selection = std::move(result);
			pending = false;
			if (finish)
				finish(std::move(selection));
		});
	});
}

void FontPickerDialog::Accept() {
	if (!open || closing)
		return;
	auto const face_name = ToNarrow(face->GetText());
	if (face_name.empty())
		return;
	auto const text = ToNarrow(size->GetText());
	std::size_t consumed = 0;
	int point_size = 0;
	try {
		point_size = std::stoi(text, &consumed);
	}
	catch (std::exception const&) {
		return;
	}
	// Trailing text is refused rather than ignored, so a half-typed size cannot
	// silently rewrite the row.
	if (consumed != text.size() || point_size <= 0)
		return;
	result = std::pair{ face_name, point_size };
	closing = true;
	window->Close();
}

void FontPickerDialog::Cancel() {
	if (!open || closing)
		return;
	result.reset();
	closing = true;
	window->Close();
}

}
