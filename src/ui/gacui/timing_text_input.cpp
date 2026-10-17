#include "timing_text_input.h"
#include "translation_service.h"
#include "ass_compat.h"
#include "options.h"
#include <libaegisub/exception.h>
#include <algorithm>
#include <cstdint>
#include <string>
#include <limits>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
std::string ToUtf8(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}
std::optional<std::int64_t> ParseOverwriteTime(vl::WString const& text, bool exact) {
	auto const fractional_digits = exact ? 3 : 2;
	auto const hours = text.Length() - 7 - fractional_digits;
	if (hours < 1 || hours > 3)
		return std::nullopt;
	std::int64_t milliseconds = 0;
	std::int64_t component = 0;
	for (vl::vint i = 0; i < text.Length(); ++i) {
		if (i == hours || i == hours + 3 || i == hours + 6) {
			if (text[i] != (i == hours + 6 ? L'.' : L':'))
				return std::nullopt;
			milliseconds = milliseconds * 60 + component;
			component = 0;
		}
		else {
			if (text[i] < L'0' || text[i] > L'9')
				return std::nullopt;
			component = component * 10 + text[i] - L'0';
		}
	}
	return milliseconds * 1000 + component * (exact ? 1 : 10);
}

}
int ParseTimingText(vl::WString const& value, bool exact) {
	auto text = ToUtf8(value);
	int milliseconds = 0;
	auto const digits = exact ? 3 : 2;

	if (text.size() < 8 + digits || text.size() > 10 + digits || text[text.size() - digits - 1] != '.' ||
		!AssCompat::ParseTime(text, milliseconds) || AssCompat::FormatTime(milliseconds, exact) != text)
		throw agi::InvalidInputException(exact ? _("Use h:mm:ss.mmm timing between 0:00:00.000 and 596:31:23.647")
											   : _("Use h:mm:ss.cs timing between 0:00:00.00 and 596:31:23.64"));
	return milliseconds;
}

namespace {
void HandleTimingCharacter(GuiSinglelineTextBox *control, GuiCharEventArgs& args, SubtitleTimeDisplayMode mode) {
	if (args.handled || args.ctrl || args.alt || args.osSuper || args.code < L' ' ||
		mode == SubtitleTimeDisplayMode::Frame ||
		!config::GetBoolOptionOrDefault("Subtitle/Time Edit/Insert Mode", true))
		return;
	auto const text = control->GetText();
	bool const exact = mode != SubtitleTimeDisplayMode::Ass;
	auto const existing = ParseOverwriteTime(text, exact);
	if (!existing || *existing > std::numeric_limits<int>::max())
		return;
	args.handled = true;
	bool const digit = args.code >= L'0' && args.code <= L'9';
	bool const punctuation = args.code == L':' || args.code == L';' || args.code == L'.' || args.code == L',';
	if (!digit && !punctuation)
		return;
	auto position = std::min(control->GetCaretBegin().column, control->GetCaretEnd().column);
	if (position >= text.Length())
		return;
	if (text[position] == L':' || text[position] == L'.')
		++position;
	if (punctuation) {
		control->SetCaret(vl::presentation::TextPos(0, position), vl::presentation::TextPos(0, position));
		return;
	}
	if (text[position] != args.code) {
		auto edited = std::wstring(text.Buffer(), static_cast<std::size_t>(text.Length()));
		edited[static_cast<std::size_t>(position)] = args.code;
		auto const milliseconds = ParseOverwriteTime(vl::WString(edited.c_str()), exact);
		if (!milliseconds || *milliseconds > std::numeric_limits<int>::max())
			return;
		control->SetText(ToGac(FormatTimeForDisplay(static_cast<int>(*milliseconds), mode)));
	}
	position = std::min(position + 1, control->GetText().Length());
	control->SetCaret(vl::presentation::TextPos(0, position), vl::presentation::TextPos(0, position));
}
std::optional<bool> HandleTimingClipboard(GuiSinglelineTextBox *control, NativeWindowKeyInfo const& info, SubtitleTimeDisplayMode mode) {
	if (info.alt || info.osSuper)
		return std::nullopt;
	bool const copy = info.ctrl && (info.code == VKEY::KEY_C || info.code == VKEY::KEY_X);
	bool const paste = (info.ctrl && info.code == VKEY::KEY_V) || (!info.ctrl && info.shift && info.code == VKEY::KEY_INSERT);
	if (!copy && !paste)
		return std::nullopt;
	if (paste && mode == SubtitleTimeDisplayMode::Frame)
		return false;
	auto *clipboard_service = GetCurrentController()->ClipboardService();
	if (copy) {
		if (auto writer = clipboard_service->WriteClipboard()) {
			writer->SetText(control->GetText());
			writer->Submit();
		}
	}
	else if (auto reader = clipboard_service->ReadClipboard(); reader && reader->ContainsText()) {
		auto const text = reader->GetText();
		try {
			ParseTimingText(text, mode != SubtitleTimeDisplayMode::Ass);
		}
		catch (agi::InvalidInputException const&) {
			return true;
		}
		control->SetText(text);
		control->SetCaret(TextPos(0, 0), TextPos(0, text.Length()));
	}

	return true;
}
bool HandleTimingDelete(GuiSinglelineTextBox *control, NativeWindowKeyInfo const& info, SubtitleTimeDisplayMode mode) {
	if (info.ctrl || info.alt || info.osSuper || mode == SubtitleTimeDisplayMode::Frame ||
		!config::GetBoolOptionOrDefault("Subtitle/Time Edit/Insert Mode", true) || (info.code != VKEY::KEY_BACK && info.code != VKEY::KEY_DELETE))
		return false;
	auto const value = ParseOverwriteTime(control->GetText(), mode != SubtitleTimeDisplayMode::Ass);
	if (!value || *value > std::numeric_limits<int>::max())
		return false;
	if (info.code == VKEY::KEY_BACK) {
		auto const position = std::max<vl::vint>(0, control->GetCaretEnd().column - 1);
		control->SetCaret(vl::presentation::TextPos(0, position), vl::presentation::TextPos(0, position));
	}

	return true;
}
}

TimingTextInput::TimingTextInput(GuiSinglelineTextBox& control, std::function<SubtitleTimeDisplayMode()> mode,
								 std::function<bool()> character_allowed)
	: control(control), mode(std::move(mode)), character_allowed(std::move(character_allowed)),
	  character_event(control.GetFocusableComposition()->GetEventReceiver()->previewCharInput) {
	handler = character_event.AttachLambda([this](GuiGraphicsComposition *, GuiCharEventArgs& args) {
		if (!this->character_allowed || this->character_allowed())
			HandleTimingCharacter(&this->control, args, this->mode());
	});
}

TimingTextInput::~TimingTextInput() { character_event.Detach(handler); }

std::optional<bool> TimingTextInput::HandleClipboardKey(NativeWindowKeyInfo const& info) {
	return HandleTimingClipboard(&control, info, mode());
}

bool TimingTextInput::HandleDeleteKey(NativeWindowKeyInfo const& info) {
	return HandleTimingDelete(&control, info, mode());
}

}
