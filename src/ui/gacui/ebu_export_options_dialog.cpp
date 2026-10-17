#include "ebu_export_options_dialog.h"
#include "localization.h"
#include "AegisubEbuExportOptions.h"
#include "keyboard_shortcuts.h"
#include "numeric_spinner.h"
#include <GacUI.Windows.h>
#undef GetMessage
#include <algorithm>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class OptionsWindow final : public generated::EbuExportOptionsWindow {
	public:
#define EXPOSE(name) using generated::EbuExportOptionsWindow::name
	EXPOSE(tv0);
	EXPOSE(tv1);
	EXPOSE(tv2);
	EXPOSE(tv3);
	EXPOSE(tv4);
	EXPOSE(tv5);
	EXPOSE(encoding0);
	EXPOSE(encoding1);
	EXPOSE(encoding2);
	EXPOSE(encoding3);
	EXPOSE(encoding4);
	EXPOSE(encoding5);
	EXPOSE(wrap0);
	EXPOSE(wrap1);
	EXPOSE(wrap2);
	EXPOSE(wrap3);
	EXPOSE(display0);
	EXPOSE(display1);
	EXPOSE(display2);
	EXPOSE(timecode);
	EXPOSE(maxLineLength);
	EXPOSE(inclusive);
	EXPOSE(alignments);
	EXPOSE(status);
	EXPOSE(accept);
	EXPOSE(cancel);
#undef EXPOSE
	void FitClientSize(Size size) {
		auto *native = GetNativeWindow();
		if (!native)
			return;
		auto target = native->Convert(size);
		auto rounded = native->Convert(target);
		if (rounded.x < size.x)
			++target.x.value;
		if (rounded.y < size.y)
			++target.y.value;
		if (native->GetClientSize() != target)
			native->SetClientSize(target);
	}
	void UpdateClientSizeAfterRendering(Size, Size size) override { FitClientSize(size); }
};
vl::WString TimecodeText(EbuTimecode value) {
	auto group = [](uint8_t component) {
		auto text = vl::itow(component);
		return component < 10 ? L"0" + text : text;
	};
	return group(value.h) + L":" + group(value.m) + L":" + group(value.s) + L":" + group(value.f);
}
std::optional<EbuTimecode> ParseTimecode(vl::WString const& text) {
	if (text.Length() != 11)
		return {};
	std::array<uint8_t, 4> groups{};
	for (std::size_t i = 0; i < groups.size(); ++i) {
		auto offset = static_cast<vl::vint>(i * 3);
		if (text[offset] < L'0' || text[offset] > L'9' || text[offset + 1] < L'0' || text[offset + 1] > L'9')
			return {};
		if (i < 3 && text[offset + 2] != L':')
			return {};
		groups[i] = static_cast<uint8_t>((text[offset] - L'0') * 10 + text[offset + 1] - L'0');
	}
	return EbuTimecode{.h = groups[0], .m = groups[1], .s = groups[2], .f = groups[3]};
}
}
EbuExportOptionsDialog::EbuExportOptionsDialog(EbuExportSettings initial, std::function<void(std::optional<EbuExportSettings>)> completed)
	: initial(std::move(initial)), completed(std::move(completed)) {
	auto layout = std::make_unique<OptionsWindow>();
	BindLocalization(*layout);
	tv = {layout->tv0, layout->tv1, layout->tv2, layout->tv3, layout->tv4, layout->tv5};
	encoding = {layout->encoding0, layout->encoding1, layout->encoding2, layout->encoding3, layout->encoding4, layout->encoding5};
	wrapping = {layout->wrap0, layout->wrap1, layout->wrap2, layout->wrap3};
	display = {layout->display0, layout->display1, layout->display2};
	buttons = {layout->accept, layout->cancel};
	timecode = layout->timecode;
	max_line_length = layout->maxLineLength;
	inclusive = layout->inclusive;
	alignments = layout->alignments;
	status = layout->status;
	ConfigureNumericSpinner(*max_line_length);
	max_line_length->GetTextEditor()->LoadTextAndClearUndoRedo(vl::itow(std::clamp(this->initial.max_line_length, 10, 99)));
	timecode->LoadTextAndClearUndoRedo(TimecodeText(this->initial.timecode_offset));
	inclusive->SetSelected(this->initial.inclusive_end_times);
	alignments->SetSelected(this->initial.translate_alignments);
	layout->SetTvIndex(this->initial.tv_standard);
	layout->SetEncodingIndex(this->initial.text_encoding);
	layout->SetWrappingIndex(this->initial.line_wrapping_mode);
	layout->SetDisplayIndex(this->initial.display_standard);
	window = std::move(layout);
	auto *form = static_cast<OptionsWindow *>(window.get());
	for (std::size_t i = 0; i < tv.size(); ++i)
		Listen(tv[i]->Clicked, [this, form, i](auto *, auto&) { form->SetTvIndex(static_cast<int>(i)); Refresh(); });
	for (std::size_t i = 0; i < encoding.size(); ++i)
		Listen(encoding[i]->Clicked, [this, form, i](auto *, auto&) { form->SetEncodingIndex(static_cast<int>(i)); Refresh(); });
	for (std::size_t i = 0; i < wrapping.size(); ++i)
		Listen(wrapping[i]->Clicked, [this, form, i](auto *, auto&) { form->SetWrappingIndex(static_cast<int>(i)); Refresh(); });
	for (std::size_t i = 0; i < display.size(); ++i)
		Listen(display[i]->Clicked, [this, form, i](auto *, auto&) { form->SetDisplayIndex(static_cast<int>(i)); Refresh(); });
	Listen(timecode->TextChanged, [this](auto *, auto&) { Refresh(); });
	Listen(max_line_length->GetTextEditor()->TextChanged, [this](auto *, auto&) { Refresh(); });
	Listen(buttons[0]->Clicked, [this](auto *, auto&) { Accept(); });
	Listen(buttons[1]->Clicked, [this](auto *, auto&) { Cancel(); });
	keyboard = std::make_unique<KeyboardShortcuts>(*window, [this](NativeWindowKeyInfo const& info) {
		if (info.ctrl || info.alt || info.shift || info.osSuper)
			return false;
		if (info.code == VKEY::KEY_ESCAPE) {
			Cancel();
			return true;
		}
		if (info.code == VKEY::KEY_RETURN) {
			Accept();
			return true;
		}
		return false;
	});
	Refresh();
}
EbuExportOptionsDialog::~EbuExportOptionsDialog() {
	activation.Deactivate();
	completed = {};
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	keyboard.reset();
	for (auto& detach : disconnect)
		detach();
}
std::optional<EbuExportSettings> EbuExportOptionsDialog::Read() const {
	auto offset = ParseTimecode(timecode->GetText());
	if (!offset || !max_line_length->GetValid())
		return {};
	auto *form = static_cast<OptionsWindow *>(window.get());
	if (form->GetTvIndex() < 0 || form->GetTvIndex() >= 6 ||
		form->GetEncodingIndex() < 0 || form->GetEncodingIndex() >= 6 ||
		form->GetWrappingIndex() < 0 || form->GetWrappingIndex() >= 4 ||
		form->GetDisplayIndex() < 0 || form->GetDisplayIndex() >= 3)
		return {};
	auto value = initial;
	value.tv_standard = static_cast<EbuExportSettings::TvStandard>(form->GetTvIndex());
	value.text_encoding = static_cast<EbuExportSettings::TextEncoding>(form->GetEncodingIndex());
	value.line_wrapping_mode = static_cast<EbuExportSettings::LineWrappingMode>(form->GetWrappingIndex());
	value.display_standard = static_cast<EbuExportSettings::DisplayStandard>(form->GetDisplayIndex());
	value.timecode_offset = *offset;
	value.max_line_length = static_cast<int>(max_line_length->GetParsedValue().Value());
	value.inclusive_end_times = inclusive->GetSelected();
	value.translate_alignments = alignments->GetSelected();
	return value;
}
void EbuExportOptionsDialog::Refresh() {
	auto *form = static_cast<OptionsWindow *>(window.get());
	bool const valid_timecode = ParseTimecode(timecode->GetText()).has_value();
	bool const valid_length = max_line_length->GetValid() || max_line_length->GetTextEditor()->GetText().Length() == 0;
	bool const valid_choices = form->GetTvIndex() >= 0 && form->GetTvIndex() < 6 &&
							   form->GetEncodingIndex() >= 0 && form->GetEncodingIndex() < 6 &&
							   form->GetWrappingIndex() >= 0 && form->GetWrappingIndex() < 4 &&
							   form->GetDisplayIndex() >= 0 && form->GetDisplayIndex() < 3;
	form->SetOptionsValid(valid_timecode && valid_length && valid_choices);
	vl::WString message;
	if (!valid_timecode)
		message = Tr("Time code offset must be four groups of two digits separated by colons.");
	else if (!valid_length)
		message = Tr("Max. line length must be an integer from 10 to 99.");
	else if (!valid_choices)
		message = Tr("Select a TV standard, text encoding, wrapping mode and display standard.");
	form->SetValidationMessage(message);
}
void EbuExportOptionsDialog::Show(GuiWindow& owner) {
	if (IsOpen() || closing)
		return;
	open = true;
	window->ForceCalculateSizeImmediately();
	static_cast<OptionsWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
	auto bounds = owner.GetNativeWindow()->GetBounds();
	auto size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	window->ShowModal(&owner, [this, weak = activation.GetLifetime()] {
		if (weak.expired())
			return;
		open = false;
		pending = true;
		agi::ui::MainAsyncIfAlive(weak, [this] {
			auto finish = std::move(completed);
			auto chosen = std::move(result);
			pending = false;
			if (finish)
				finish(std::move(chosen));
		});
	});
	timecode->SetFocused();
}
void EbuExportOptionsDialog::Accept() {
	if (!open || closing)
		return;
	max_line_length->CommitEmpty();
	auto chosen = Read();
	if (!chosen) {
		Refresh();
		return;
	}
	result = std::move(chosen);
	closing = true;
	window->Close();
}
void EbuExportOptionsDialog::Cancel() {
	if (!open || closing)
		return;
	result.reset();
	closing = true;
	window->Close();
}
}
