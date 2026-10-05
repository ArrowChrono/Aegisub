#include "color_picker_dialog.h"

#include <GacUI.Windows.h>
#undef GetMessage

#include <cctype>
#include <cstdint>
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
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

std::optional<int> HexDigit(char ch) {
	if (ch >= '0' && ch <= '9')
		return ch - '0';
	if (ch >= 'A' && ch <= 'F')
		return ch - 'A' + 10;
	return std::nullopt;
}
}

std::string FormatColorText(agi::Color color) {
	return color.GetAssStyleFormatted();
}

std::optional<agi::Color> ParseColorText(std::string const& text) {
	std::string body;
	for (auto ch : text) {
		if (ch == ' ' || ch == '\t')
			continue;
		body.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
	}
	if (body.starts_with("&H"))
		body.erase(0, 2);
	else if (body.starts_with("0X"))
		body.erase(0, 2);
	else if (body.starts_with("#"))
		body.erase(0, 1);
	if (body.ends_with("&"))
		body.pop_back();
	if (body.size() != 6 && body.size() != 8)
		return std::nullopt;
	std::uint32_t value = 0;
	for (auto ch : body) {
		auto digit = HexDigit(ch);
		if (!digit)
			return std::nullopt;
		value = value * 16u + static_cast<std::uint32_t>(*digit);
	}
	// The bytes are written blue-first, as ASS spells them; an omitted alpha byte
	// is 0, which is opaque.
	auto byte = [value](int shift) { return static_cast<unsigned char>((value >> shift) & 0xFF); };
	return agi::Color(byte(0), byte(8), byte(16), body.size() == 8 ? byte(24) : 0);
}

ColorPickerDialog::ColorPickerDialog(vl::WString title, agi::Color initial, std::function<void(std::optional<agi::Color>)> completed)
	: window(std::make_unique<GuiWindow>(theme::ThemeName::Window)), completed(std::move(completed)) {
	window->SetText(std::move(title));
	window->SetClientSize(Size(360, 130));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(360, 130));
	window->SetSizeBox(false);
	window->SetMaximizedBox(false);
	window->SetMinimizedBox(false);

	auto *hint = new GuiLabel(theme::ThemeName::Label);
	hint->SetText(L"Colour (&HAABBGGRR or &HBBGGRR):");
	hint->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 12, 12, -1));
	window->AddChild(hint);

	value = new GuiSinglelineTextBox(theme::ThemeName::SinglelineTextBox);
	value->SetAcceptTabInput(false);
	value->LoadTextAndClearUndoRedo(ToWide(FormatColorText(initial)));
	value->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 40, 12, -1));
	window->AddChild(value);

	struct ButtonSpec {
		ColorPickerAction action;
		wchar_t const *text;
		int x;
	};
	for (auto const& spec : std::array{ButtonSpec{ColorPickerAction::Accept, L"OK", 180}, ButtonSpec{ColorPickerAction::Cancel, L"Cancel", 262}}) {
		auto *button = new GuiButton(theme::ThemeName::Button);
		button->SetText(spec.text);
		button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(spec.x, 76), Size(70, 28)));
		window->AddChild(button);
		buttons.at(static_cast<std::size_t>(spec.action)) = button;
	}

	Listen(GetButton(ColorPickerAction::Accept)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Accept(); });
	Listen(GetButton(ColorPickerAction::Cancel)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Cancel(); });
	// Enter accepts the entry the same way it does in the wx colour dialog, so the
	// field is not the only way to commit a typed value.
	Listen(value->GetFocusableComposition()->GetEventReceiver()->keyDown, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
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

ColorPickerDialog::~ColorPickerDialog() {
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

void ColorPickerDialog::Show(GuiWindow& owner) {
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
			auto color = std::move(result);
			pending = false;
			if (finish)
				finish(std::move(color));
		});
	});
}

void ColorPickerDialog::Accept() {
	if (!open || closing)
		return;
	auto const color = ParseColorText(ToNarrow(value->GetText()));
	if (!color)
		return;
	result = *color;
	closing = true;
	window->Close();
}

void ColorPickerDialog::Cancel() {
	if (!open || closing)
		return;
	result.reset();
	closing = true;
	window->Close();
}

}
