#include "shift_times_dialog.h"
#include "localization.h"
#include "translation_service.h"
#include "AegisubShiftTimes.h"
#include "timing_text_input.h"
#include "keyboard_shortcuts.h"
#include <libaegisub/exception.h>
#include "options.h"
#include "shift_times_input.h"
#include <libaegisub/ass/time.h>
#include <libaegisub/cajun/reader.h>
#include <libaegisub/fs.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>
#include <libaegisub/path.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <algorithm>

namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class ShiftWindow final : public generated::ShiftTimesWindow {
	public:
#define EXPOSE(name) using generated::ShiftTimesWindow::name;
	EXPOSE(byTime)
	EXPOSE(byFrames)
	EXPOSE(timeInput)
	EXPOSE(frameInput)
	EXPOSE(forward)
	EXPOSE(backward)
	EXPOSE(all)
	EXPOSE(selected) EXPOSE(onward)
		EXPOSE(both) EXPOSE(start) EXPOSE(end) EXPOSE(history) EXPOSE(clear)
			EXPOSE(accept) EXPOSE(cancel) EXPOSE(help)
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
WString Wide(std::string const& text) { return u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size()))); }
std::string Utf8(WString const& text) {
	auto bytes = wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
std::string HistoryText(ShiftHistoryEntry const& entry) {
	auto filename = entry.filename.empty() ? _("unsaved") : entry.filename;
	auto amount = FormatShiftHistoryAmount(entry);
	if (!entry.by_time)
		amount = FormatTr("{} frames", amount);
	std::string rows = entry.mode == 0 ? _("all") : entry.mode == 1 ? _("sel ")
																	: "";
	bool first = true;
	for (auto const& [start, end] : entry.selected_blocks) {
		if (entry.mode == 2) {
			rows = FormatTr("from {} onward", start);
			break;
		}
		if (entry.mode == 1) {
			if (!first)
				rows += ';';
			first = false;
			rows += std::to_string(start);
			if (end != start)
				rows += '-' + std::to_string(end);
		}
	}
	return FormatTr("{}, {}, {}, {}, {}", filename, amount, entry.backward ? _("backward") : _("forward"),
					entry.fields == 0 ? _("s+e") : entry.fields == 1 ? _("s")
																	 : _("e"),
					rows);
}
}
ShiftTimesDialog::ShiftTimesDialog(std::function<void(ShiftTimesSettings const&, agi::vfr::Framerate const&)> apply, std::function<void()> completed, std::function<void(std::exception_ptr)> report)
	: history_filename(config::path->Decode("?user/shift_history.json")), apply(std::move(apply)), completed(std::move(completed)), report(std::move(report)) {
	window = std::make_unique<ShiftWindow>();
	notifications = CreateNotificationSink(*window, activation.GetLifetime());
	auto *layout = static_cast<ShiftWindow *>(window.get());
	BindLocalization(*layout);
	units = {layout->byTime, layout->byFrames};
	directions = {layout->forward, layout->backward};
	modes = {layout->all, layout->selected, layout->onward};
	fields = {layout->both, layout->start, layout->end};
	time = layout->timeInput;
	frames = layout->frameInput;
	history_list = layout->history;
#define MAP(name) controls.emplace(#name, layout->name);
	MAP(byTime)
	MAP(byFrames)
	MAP(timeInput)
	MAP(frameInput)
	MAP(forward)
	MAP(backward)
	MAP(all)
	MAP(selected) MAP(onward) MAP(both) MAP(start) MAP(end) MAP(history) MAP(clear) MAP(accept) MAP(cancel) MAP(help)
#undef MAP
		settings.time = static_cast<int>(agi::Time(config::GetIntOptionOrDefault("Tool/Shift Times/Time", 0)));
	time_valid = true;
	frame_value = config::GetIntOptionOrDefault("Tool/Shift Times/Frames", 0);
	settings.frames = std::to_string(*frame_value);
	settings.by_time = OPT_GET("Tool/Shift Times/ByTime")->GetBool();
	settings.backward = OPT_GET("Tool/Shift Times/Direction")->GetBool();
	settings.mode = std::clamp(config::GetIntOptionOrDefault("Tool/Shift Times/Affect", 1), 0, 2);
	settings.fields = std::clamp(config::GetIntOptionOrDefault("Tool/Shift Times/Type", 0), 0, 2);
	time->SetText(Wide(FormatShiftHistoryAmount({.amount = settings.time})));
	frames->SetText(Wide(settings.frames));
	auto bind = [this](auto const& buttons, auto setter) {
		for (std::size_t i = 0; i < buttons.size(); ++i) {
			buttons[i]->SetAutoSelection(false);
			connections.Listen(buttons[i]->Clicked, [this, i, setter](auto *, auto&) { setter(static_cast<int>(i)); Refresh(); });
		}
	};
	bind(units, [this](int i) { settings.by_time = i == 0; });
	bind(directions, [this](int i) { settings.backward = i == 1; });
	bind(modes, [this](int i) { settings.mode = i; });
	bind(fields, [this](int i) { settings.fields = i; });
	connections.Listen(time->TextChanged, [this](auto *, auto&) { if (!restoring_history) { ReadTime(); Refresh(); } });
	connections.Listen(frames->TextChanged, [this](auto *, auto&) { if (!restoring_history) { ReadFrames(); Refresh(); } });
	connections.Listen(layout->accept->Clicked, [this](auto *, auto&) { Accept(); });
	connections.Listen(layout->cancel->Clicked, [this](auto *, auto&) { Cancel(); });
	connections.Listen(layout->clear->Clicked, [this](auto *, auto&) {
		try {
			agi::fs::Remove(history_filename);
			history.clear();
			history_list->GetItems().Clear();
			history_writable = true;
		}
		catch (...) {
			if (this->report)
				this->report(std::current_exception());
		}
	});
	connections.Listen(layout->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"http://docs.aegisub.org/3.2/Shift_times/", nullptr, nullptr, SW_SHOWNORMAL); });
	connections.Listen(history_list->ItemLeftButtonDoubleClick, [this](auto *, auto&) { LoadEntry(); });
	timing_input = std::make_unique<TimingTextInput>(*time, [] { return SubtitleTimeDisplayMode::Ass; });
	keyboard = std::make_unique<KeyboardShortcuts>(*window, [this](NativeWindowKeyInfo const& info) {
		if (!info.ctrl && !info.alt && !info.shift && !info.osSuper) {
			if (info.code == VKEY::KEY_ESCAPE) {
				Cancel();
				return true;
			}
			if (info.code == VKEY::KEY_RETURN) {
				Accept();
				return true;
			}
		}
		if (window->GetGraphicsHost()->GetFocusedComposition() != time->GetFocusableComposition())
			return false;
		if (auto handled = timing_input->HandleClipboardKey(info))
			return *handled;
		return timing_input->HandleDeleteKey(info);
	});
	LoadHistory();
	Refresh();
	window->ForceCalculateSizeImmediately();
	static_cast<ShiftWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
}
void ShiftTimesDialog::ReadTime() {
	try {
		settings.time = ParseTimingText(time->GetText(), false);
		time_valid = true;
	}
	catch (agi::InvalidInputException const&) {
		time_valid = false;
	}
}
void ShiftTimesDialog::ReadFrames() {
	settings.frames = Utf8(frames->GetText());
	frame_value = ParseShiftFrames(settings.frames);
}
bool ShiftTimesDialog::Read() const {
	auto value = settings.by_time ? (time_valid ? std::optional(settings.time) : std::nullopt) : frame_value;
	return value && dialog_shift_times_detail::ApplyDirection(*value, settings.backward).has_value();
}
void ShiftTimesDialog::Refresh() {
	bool valid = Read();
	for (std::size_t i = 0; i < units.size(); ++i)
		units[i]->SetSelected((i == 0) == settings.by_time);
	for (std::size_t i = 0; i < directions.size(); ++i)
		directions[i]->SetSelected((i == 1) == settings.backward);
	for (std::size_t i = 0; i < modes.size(); ++i)
		modes[i]->SetSelected(std::cmp_equal(i, settings.mode));
	for (std::size_t i = 0; i < fields.size(); ++i)
		fields[i]->SetSelected(std::cmp_equal(i, settings.fields));
	controls.at("accept")->SetEnabled(valid);
}
void ShiftTimesDialog::UpdateContext(bool has_selection, agi::vfr::Framerate const *timecodes) {
	fps = timecodes ? *timecodes : agi::vfr::Framerate{};
	units[1]->SetEnabled(fps.IsLoaded());
	if (!fps.IsLoaded())
		settings.by_time = true;
	modes[1]->SetEnabled(has_selection);
	modes[2]->SetEnabled(has_selection);
	if (!has_selection)
		settings.mode = 0;
	Refresh();
}
void ShiftTimesDialog::LoadHistory() {
	try {
		json::UnknownElement root;
		json::Reader::Read(root, *agi::io::Open(history_filename));
		auto loaded = DecodeShiftHistory(root);
		std::vector<Ptr<list::TextItem>> items;
		for (auto const& entry : loaded)
			items.push_back(Ptr(new list::TextItem(Wide(HistoryText(entry)))));
		history = std::move(loaded);
		for (auto const& item : items)
			history_list->GetItems().Add(item);
	}
	catch (agi::fs::FileNotFound const&) {
	}
	catch (agi::fs::FileSystemError const& e) {
		history_writable = false;
		LOG_E("gacui/shift_times/history") << e.GetMessage();
	}
	catch (json::Exception const& e) {
		history_writable = false;
		LOG_E("gacui/shift_times/history") << e.what();
	}
}
void ShiftTimesDialog::LoadEntry() {
	int index = history_list->GetSelectedItemIndex();
	if (index < 0 || static_cast<std::size_t>(index) >= history.size())
		return;
	auto const& entry = history[static_cast<std::size_t>(index)];
	{
		restoring_history = true;
		auto reset = agi::make_scope_exit([this] { restoring_history = false; });
		if (entry.by_time) {
			settings.time = entry.amount;
			time_valid = true;
			time->SetText(Wide(FormatShiftHistoryAmount(entry)));
			settings.by_time = true;
		}
		else {
			frame_value = entry.amount;
			settings.frames = std::to_string(entry.amount);
			frames->SetText(Wide(settings.frames));
			if (fps.IsLoaded())
				settings.by_time = false;
		}
		settings.backward = entry.backward;
		settings.mode = entry.mode;
		settings.fields = entry.fields;
	}
	Refresh();
}
void ShiftTimesDialog::SaveHistory(std::string const& filename, ShiftTimesResult const& result) {
	if (!result.committed || !history_writable)
		return;
	history.insert(history.begin(), {.filename = filename,
									 .amount = settings.by_time ? settings.time : frame_value.value(),
									 .by_time = settings.by_time,
									 .backward = settings.backward,
									 .fields = settings.fields,
									 .mode = settings.mode,
									 .selected_blocks = result.selected_blocks});
	if (history.size() > 50)
		history.resize(50);
	try {
		WriteShiftHistory(history_filename, history);
	}
	catch (agi::fs::FileSystemError const& e) {
		LOG_E("gacui/shift_times/history") << e.GetMessage();
		notifications->ShowError(_("Shift history"), _("Subtitles were shifted, but shift history could not be saved."));
	}
}
void ShiftTimesDialog::PersistOptions() {
	OPT_SET("Tool/Shift Times/Time")->SetInt(settings.time);
	if (frame_value)
		OPT_SET("Tool/Shift Times/Frames")->SetInt(*frame_value);
	OPT_SET("Tool/Shift Times/ByTime")->SetBool(settings.by_time);
	OPT_SET("Tool/Shift Times/Direction")->SetBool(settings.backward);
	OPT_SET("Tool/Shift Times/Affect")->SetInt(settings.mode);
	OPT_SET("Tool/Shift Times/Type")->SetInt(settings.fields);
}
void ShiftTimesDialog::Accept() {
	if (!open || closing || !Read())
		return;
	try {
		if (apply)
			apply(settings, fps);
	}
	catch (...) {
		if (report)
			report(std::current_exception());
		return;
	}
	closing = true;
	window->Close();
}
void ShiftTimesDialog::Cancel() {
	if (!open || closing)
		return;
	closing = true;
	window->Close();
}
void ShiftTimesDialog::Show(GuiWindow& parent) {
	owner = &parent;
	previous_focus = parent.GetGraphicsHost()->GetFocusedComposition();
	open = true;
	auto bounds = parent.GetNativeWindow()->GetBounds();
	auto size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	window->ShowModal(&parent, [this] {
		open = false;
		PersistOptions();
		if (!activation.IsActive())
			return;
		pending = true;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { if (previous_focus) owner->GetGraphicsHost()->SetFocus(previous_focus); pending = false; if (completed) completed(); });
	});
	if (!history_writable)
		notifications->ShowWarning(_("Shift history"), _("Shift history could not be loaded. It will not be overwritten. Clear history to start a new history file."));
	time->SetFocused();
}
ShiftTimesDialog::~ShiftTimesDialog() {
	activation.Deactivate();
	keyboard.reset();
	timing_input.reset();
	apply = {};
	completed = {};
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	connections.DisconnectAll();
}
}
