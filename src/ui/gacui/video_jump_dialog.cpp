#include "video_jump_dialog.h"
#include "localization.h"
#include "translation_service.h"

#include "AegisubVideoJump.h"
#include "ass_compat.h"
#include "options.h"

#include <GacUI.Windows.h>
#undef GetMessage
#include <libaegisub/ass/time.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <limits>
#include <string>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

class JumpWindow final : public generated::VideoJumpWindow {
	public:
	using generated::VideoJumpWindow::accept;
	using generated::VideoJumpWindow::cancel;
	using generated::VideoJumpWindow::frameInput;
	using generated::VideoJumpWindow::timeInput;
};

std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}

vl::WString FormatTime(int milliseconds) {
	auto text = agi::Time(milliseconds).GetAssFormatted();
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

std::optional<int> ParseTime(vl::WString const& input) {
	auto text = Narrow(input);
	if (text.empty() || !std::ranges::all_of(text, [](char c) { return (c >= '0' && c <= '9') || c == ':' || c == '.' || c == ','; }))
		return std::nullopt;
	std::ranges::replace(text, ',', '.');
	auto dot = text.find('.');
	if (dot == std::string::npos)
		text += ".000";
	else {
		if (text.find('.', dot + 1) != std::string::npos)
			return std::nullopt;
		text.resize(std::min(text.size(), dot + 4));
		while (text.size() < dot + 4)
			text += '0';
	}
	auto const colons = std::ranges::count(text, ':');
	if (colons > 2)
		return std::nullopt;
	for (auto count = colons; count < 2; ++count)
		text.insert(0, "0:");
	int milliseconds = 0;
	if (!AssCompat::ParseTime(text, milliseconds) || (milliseconds == std::numeric_limits<int>::max() && text != AssCompat::FormatTime(milliseconds, true)))
		return std::nullopt;
	return milliseconds;
}
}

VideoJumpDialog::VideoJumpDialog(int frame_count, int initial_frame, agi::vfr::Framerate const& timecodes, std::function<void(std::optional<int>)> completed)
	: timecodes(timecodes), completed(std::move(completed)), target(std::clamp(initial_frame, 0, frame_count - 1)), frame_length(static_cast<vl::vint>(std::to_string(frame_count - 1).size())) {
	auto layout = std::make_unique<JumpWindow>();
	BindLocalization(*layout);
	frame_input = layout->frameInput;
	time_input = layout->timeInput;
	accept = layout->accept;
	cancel = layout->cancel;
	window = std::move(layout);
	frame_input->SetText(vl::itow(target));
	time_input->SetText(FormatTime(this->timecodes.TimeAtFrame(target, agi::vfr::EXACT)));
	connections.Listen(frame_input->TextChanged, [this](auto *, auto&) { UpdateFrame(); });
	connections.Listen(time_input->TextChanged, [this](auto *, auto&) { UpdateTime(); });
	connections.Listen(frame_input->GetFocusableComposition()->GetEventReceiver()->previewCharInput, [this](auto *, GuiCharEventArgs& args) {
		if (args.handled || args.ctrl || args.alt || args.osSuper || args.code < L' ')
			return;
		auto const selected = std::abs(frame_input->GetCaretEnd().column - frame_input->GetCaretBegin().column);
		if (args.code < L'0' || args.code > L'9' || frame_input->GetText().Length() - selected >= frame_length)
			args.handled = true;
	});
	connections.Listen(time_input->GetFocusableComposition()->GetEventReceiver()->previewCharInput, [this](auto *, GuiCharEventArgs& args) { InputTime(args); });
	connections.Listen(time_input->GetFocusableComposition()->GetEventReceiver()->lostFocus, [this](auto *, auto&) {
		if (auto time = ParseTime(time_input->GetText())) {
			syncing = true;
			time_input->SetText(FormatTime(*time));
			syncing = false;
		}
	});
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](auto *, GuiKeyEventArgs& args) { Key(args); });
	connections.Listen(accept->Clicked, [this](auto *, auto&) { Accept(); });
	connections.Listen(cancel->Clicked, [this](auto *, auto&) { Cancel(); });
}

VideoJumpDialog::~VideoJumpDialog() {
	activation.Deactivate();
	completed = {};
	if (open) {
		result.reset();
		SendMessageW(windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	if (pending)
		owner->SetEnabled(owner_enabled);
	connections.DisconnectAll();
}

void VideoJumpDialog::UpdateFrame() {
	if (syncing)
		return;
	auto const text = Narrow(frame_input->GetText());
	int parsed = 0;
	auto const parsed_result = std::from_chars(text.data(), text.data() + text.size(), parsed);
	if (parsed_result.ec != std::errc{} || parsed_result.ptr != text.data() + text.size())
		return;
	target = parsed;
	syncing = true;
	auto restore = agi::make_scope_exit([this] { syncing = false; });
	time_input->SetText(FormatTime(timecodes.TimeAtFrame(target, agi::vfr::EXACT)));
}

void VideoJumpDialog::UpdateTime() {
	if (syncing)
		return;
	auto time = ParseTime(time_input->GetText());
	if (!time)
		return;
	auto const frame = timecodes.FrameAtTime(agi::Time(*time), agi::vfr::EXACT);
	if (frame == target)
		return;
	target = frame;
	syncing = true;
	auto restore = agi::make_scope_exit([this] { syncing = false; });
	frame_input->SetText(vl::itow(target));
}

void VideoJumpDialog::InputTime(GuiCharEventArgs& args) {
	if (args.handled || args.ctrl || args.alt || args.osSuper || args.code < L' ')
		return;
	bool const digit = args.code >= L'0' && args.code <= L'9';
	bool const punctuation = args.code == L':' || args.code == L';' || args.code == L'.' || args.code == L',';
	if (!digit && !punctuation) {
		args.handled = true;
		return;
	}
	if (!config::GetBoolOptionOrDefault("Subtitle/Time Edit/Insert Mode", true))
		return;
	args.handled = true;
	auto text = time_input->GetText();
	auto const time = ParseTime(text);
	if (!time)
		return;
	auto position = std::min(time_input->GetCaretBegin().column, time_input->GetCaretEnd().column);
	if (position >= text.Length())
		return;
	if (text[position] == L':' || text[position] == L'.')
		++position;
	if (position >= text.Length())
		return;
	if (punctuation) {
		time_input->SetCaret(TextPos(0, position), TextPos(0, position));
		return;
	}
	auto edited = std::wstring(text.Buffer(), static_cast<std::size_t>(text.Length()));
	edited[static_cast<std::size_t>(position)] = args.code;
	if (auto replacement = ParseTime(vl::WString(edited.c_str()))) {
		time_input->SetText(FormatTime(*replacement));
		UpdateTime();
	}
	position = std::min(position + 1, time_input->GetText().Length());
	time_input->SetCaret(TextPos(0, position), TextPos(0, position));
}

void VideoJumpDialog::Key(GuiKeyEventArgs& args) {
	if (args.handled || args.alt || args.osSuper)
		return;
	if (!args.ctrl && !args.shift && (args.code == VKEY::KEY_ESCAPE || args.code == VKEY::KEY_RETURN)) {
		args.handled = true;
		if (args.code == VKEY::KEY_ESCAPE)
			Cancel();
		else
			Accept();
		return;
	}
	if (window->GetGraphicsHost()->GetFocusedComposition() != time_input->GetFocusableComposition())
		return;
	if (args.ctrl && (args.code == VKEY::KEY_C || args.code == VKEY::KEY_X)) {
		args.handled = true;
		auto writer = GetCurrentController()->ClipboardService()->WriteClipboard();
		if (writer) {
			writer->SetText(time_input->GetText());
			writer->Submit();
		}
	}
	else if ((args.ctrl && args.code == VKEY::KEY_V) || (!args.ctrl && args.shift && args.code == VKEY::KEY_INSERT)) {
		args.handled = true;
		auto reader = GetCurrentController()->ClipboardService()->ReadClipboard();
		if (reader && reader->ContainsText()) {
			auto const text = reader->GetText();
			auto const time = ParseTime(text);
			if (time && FormatTime(*time) == text) {
				time_input->SetText(text);
				time_input->SetCaret(TextPos(0, 0), TextPos(0, text.Length()));
			}
		}
	}
	else if (!args.ctrl && !args.shift && config::GetBoolOptionOrDefault("Subtitle/Time Edit/Insert Mode", true) &&
			 (args.code == VKEY::KEY_BACK || args.code == VKEY::KEY_DELETE)) {
		args.handled = true;
		if (args.code == VKEY::KEY_BACK) {
			auto const position = std::max<vl::vint>(0, time_input->GetCaretEnd().column - 1);
			time_input->SetCaret(TextPos(0, position), TextPos(0, position));
		}
	}
}

void VideoJumpDialog::Show(GuiWindow& parent) {
	owner = &parent;
	owner_enabled = parent.GetEnabled();
	open = true;
	auto const bounds = parent.GetNativeWindow()->GetBounds();
	auto const size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	window->ShowModal(&parent, [this] {
		open = false;
		if (!activation.IsActive())
			return;
		pending = true;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			owner->SetEnabled(owner_enabled);
			pending = false;
			auto finish = std::move(completed);
			auto frame = result;
			if (finish)
				finish(frame);
		});
	});
	connections.Listen(window->WindowReadyToClose, [this](auto *, auto&) {
		if (pending && activation.IsActive())
			owner->SetEnabled(false);
	});
	frame_input->SetFocused();
	frame_input->SetCaret(TextPos(0, 0), TextPos(0, frame_input->GetText().Length()));
}

void VideoJumpDialog::Accept() {
	if (!open || closing)
		return;
	result = target;
	closing = true;
	window->Close();
}

void VideoJumpDialog::Cancel() {
	result.reset();
	if (!open || closing)
		return;
	closing = true;
	window->Close();
}

}
