#include "shift_times_dialog.h"
#include "AegisubShiftTimes.h"
#include "timing_text_input.h"
#include "keyboard_shortcuts.h"
#include <libaegisub/exception.h>
#include "options.h"
#include "shift_times_input.h"
#include <libaegisub/ass/time.h>
#include <libaegisub/cajun/reader.h>
#include <libaegisub/cajun/writer.h>
#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/log.h>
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
std::string HistoryText(json::Object& entry) {
	std::string filename = entry["filename"];
	std::string amount = entry["amount"];
	if (filename.empty())
		filename = "unsaved";
	if (!static_cast<bool>(entry["is by time"]))
		amount += " frames";
	int mode = static_cast<int64_t>(entry["mode"]), fields = static_cast<int64_t>(entry["fields"]);
	std::string rows = mode == 0 ? "all" : mode == 1 ? "sel "
													 : "";
	json::Array& selection = entry["selection"];
	for (auto& value : selection) {
		json::Object& block = value;
		int begin = static_cast<int64_t>(block["start"]), end = static_cast<int64_t>(block["end"]);
		if (mode == 2) {
			rows = "from " + std::to_string(begin) + " onward";
			break;
		}
		if (mode == 1) {
			if (rows != "sel ")
				rows += ';';
			rows += std::to_string(begin);
			if (end != begin)
				rows += '-' + std::to_string(end);
		}
	}
	return filename + ", " + amount + (static_cast<bool>(entry["is backward"]) ? " backward, " : " forward, ") + (fields == 0 ? "s+e, " : fields == 1 ? "s, "
																																					  : "e, ") +
		   rows;
}
}
ShiftTimesDialog::ShiftTimesDialog(std::function<void(ShiftTimesSettings const&, agi::vfr::Framerate const&)> apply, std::function<void()> completed, std::function<void(std::exception_ptr)> report)
	: history_filename(config::path->Decode("?user/shift_history.json")), apply(std::move(apply)), completed(std::move(completed)), report(std::move(report)) {
	auto layout = std::make_unique<ShiftWindow>();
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
		settings.time = config::GetIntOptionOrDefault("Tool/Shift Times/Time", 0);
	settings.frames = std::to_string(config::GetIntOptionOrDefault("Tool/Shift Times/Frames", 0));
	settings.by_time = OPT_GET("Tool/Shift Times/ByTime")->GetBool();
	settings.backward = OPT_GET("Tool/Shift Times/Direction")->GetBool();
	settings.mode = std::clamp(config::GetIntOptionOrDefault("Tool/Shift Times/Affect", 1), 0, 2);
	settings.fields = std::clamp(config::GetIntOptionOrDefault("Tool/Shift Times/Type", 0), 0, 2);
	time->SetText(Wide(agi::Time(settings.time).GetAssFormatted()));
	frames->SetText(Wide(settings.frames));
	auto bind = [this](auto const& buttons, auto setter) {
		for (std::size_t i = 0; i < buttons.size(); ++i) {
			buttons[i]->SetAutoSelection(false);
			Listen(buttons[i]->Clicked, [this, i, setter](auto *, auto&) { setter(static_cast<int>(i)); Refresh(); });
		}
	};
	bind(units, [this](int i) { settings.by_time = i == 0; });
	bind(directions, [this](int i) { settings.backward = i == 1; });
	bind(modes, [this](int i) { settings.mode = i; });
	bind(fields, [this](int i) { settings.fields = i; });
	Listen(time->GetFocusableComposition()->GetEventReceiver()->previewCharInput, [this](auto *, GuiCharEventArgs& args) {
		HandleTimingCharacter(time, args, SubtitleTimeDisplayMode::Ass);
	});
	Listen(time->TextChanged, [this](auto *, auto&) { Refresh(); });
	Listen(frames->TextChanged, [this](auto *, auto&) { Refresh(); });
	Listen(layout->accept->Clicked, [this](auto *, auto&) { Accept(); });
	Listen(layout->cancel->Clicked, [this](auto *, auto&) { Cancel(); });
	Listen(layout->clear->Clicked, [this](auto *, auto&) {
		try {
			agi::fs::Remove(history_filename);
			history.clear();
			history_list->GetItems().Clear();
		}
		catch (...) {
			if (this->report)
				this->report(std::current_exception());
		}
	});
	Listen(layout->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"http://docs.aegisub.org/3.2/Shift_times/", nullptr, nullptr, SW_SHOWNORMAL); });
	Listen(history_list->ItemLeftButtonDoubleClick, [this](auto *, auto&) { LoadEntry(); });
	window = std::move(layout);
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
		if (auto handled = HandleTimingClipboard(time, info, SubtitleTimeDisplayMode::Ass))
			return *handled;
		return HandleTimingDelete(time, info, SubtitleTimeDisplayMode::Ass);
	});
	LoadHistory();
	Refresh();
	window->ForceCalculateSizeImmediately();
	static_cast<ShiftWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
}
bool ShiftTimesDialog::Read() {
	bool valid_time = true;
	try {
		settings.time = ParseTimingText(time->GetText(), false);
	}
	catch (agi::InvalidInputException const&) {
		valid_time = false;
	}
	settings.frames = Utf8(frames->GetText());
	auto frame = ParseShiftFrames(settings.frames);
	auto value = settings.by_time ? (valid_time ? std::optional(settings.time) : std::nullopt) : frame;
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
	history_list->GetItems().Clear();
	try {
		json::UnknownElement root;
		json::Reader::Read(root, *agi::io::Open(history_filename));
		history = std::move(static_cast<json::Array&>(root));
		for (auto& entry : history)
			history_list->GetItems().Add(Ptr(new list::TextItem(Wide(HistoryText(entry)))));
	}
	catch (agi::fs::FileSystemError const& e) {
		LOG_D("gacui/shift_times/history") << e.GetMessage();
	}
	catch (json::Exception const& e) {
		history.clear();
		history_list->GetItems().Clear();
		LOG_D("gacui/shift_times/history") << e.what();
	}
}
void ShiftTimesDialog::LoadEntry() {
	int index = history_list->GetSelectedItemIndex();
	if (index < 0 || static_cast<std::size_t>(index) >= history.size())
		return;
	json::Object& entry = history[static_cast<std::size_t>(index)];
	if (static_cast<bool>(entry["is by time"])) {
		auto const amount = Wide(static_cast<std::string>(entry["amount"]));
		try {
			time->SetText(Wide(agi::Time(ParseTimingText(amount, false)).GetAssFormatted()));
		}
		catch (agi::InvalidInputException const&) {
			return;
		}
		settings.by_time = true;
	}
	else {
		frames->SetText(Wide(static_cast<std::string>(entry["amount"])));
		if (fps.IsLoaded())
			settings.by_time = false;
	}
	settings.backward = entry["is backward"];
	settings.mode = static_cast<int64_t>(entry["mode"]);
	settings.fields = static_cast<int64_t>(entry["fields"]);
	Refresh();
}
void ShiftTimesDialog::SaveHistory(std::string const& filename, ShiftTimesResult const& result) {
	if (!result.committed)
		return;
	json::Object entry;
	entry["filename"] = filename;
	entry["amount"] = settings.by_time ? agi::Time(settings.time).GetAssFormatted() : settings.frames;
	entry["is by time"] = settings.by_time;
	entry["is backward"] = settings.backward;
	entry["fields"] = settings.fields;
	entry["mode"] = settings.mode;
	json::Array selection;
	for (auto const& [start, end] : result.selected_blocks) {
		json::Object block;
		block["start"] = start;
		block["end"] = end;
		selection.emplace_back(std::move(block));
	}
	entry["selection"] = std::move(selection);
	history.insert(history.begin(), std::move(entry));
	if (history.size() > 50)
		history.resize(50);
	try {
		agi::JsonWriter::Write(history, agi::io::Save(history_filename).Get());
	}
	catch (agi::fs::FileSystemError const& e) {
		LOG_E("gacui/shift_times/history") << e.GetMessage();
	}
}
void ShiftTimesDialog::PersistOptions() {
	Read();
	OPT_SET("Tool/Shift Times/Time")->SetInt(settings.time);
	if (auto amount = ParseShiftFrames(settings.frames))
		OPT_SET("Tool/Shift Times/Frames")->SetInt(*amount);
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
	PersistOptions();
	window->Close();
}
void ShiftTimesDialog::Cancel() {
	if (!open || closing)
		return;
	closing = true;
	PersistOptions();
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
	time->SetFocused();
}
ShiftTimesDialog::~ShiftTimesDialog() {
	activation.Deactivate();
	keyboard.reset();
	apply = {};
	completed = {};
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	for (auto& detach : disconnect)
		detach();
}
}
