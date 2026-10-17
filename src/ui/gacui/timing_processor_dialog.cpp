#include "timing_processor_dialog.h"
#include "localization.h"
#include "translation_service.h"
#include "AegisubTimingProcessor.h"
#include "options.h"
#include "timing_processor_preferences.h"
#include "ui_services.h"
#include <libaegisub/exception.h>
#include <stdexcept>
#include "keyboard_shortcuts.h"
#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <algorithm>
#include <charconv>
namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class TimingWindow final : public generated::TimingProcessorWindow {
	public:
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
#define EXPOSE(name) using generated::TimingProcessorWindow::name;
	EXPOSE(leadIn)
	EXPOSE(leadOut)
	EXPOSE(gap)
	EXPOSE(overlap)
	EXPOSE(startBefore)
	EXPOSE(startAfter)
	EXPOSE(endBefore)
	EXPOSE(endAfter)
	EXPOSE(onlySelection)
	EXPOSE(addLeadIn)
	EXPOSE(addLeadOut)
	EXPOSE(adjacent)
	EXPOSE(keyframes)
	EXPOSE(bias)
	EXPOSE(styles)
	EXPOSE(all)
	EXPOSE(none)
	EXPOSE(accept)
	EXPOSE(cancel)
	EXPOSE(help)
#undef EXPOSE
};
WString Wide(std::string const& text) { return u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size()))); }
std::string Narrow(WString const& text) {
	auto bytes = wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
}
TimingProcessorDialog::TimingProcessorDialog(std::vector<std::string> const& style_names, TimingProcessorReference reference, std::function<void(TimingProcessorSettings const&)> apply, std::function<void()> completed)
	: reference(std::move(reference)), apply(std::move(apply)), completed(std::move(completed)) {
	window = std::make_unique<TimingWindow>();
	error_notifications = CreateNotificationSink(*window, activation.GetLifetime());
	auto *layout = static_cast<TimingWindow *>(window.get());
	BindLocalization(*layout);
	layout->SetKeyframesAvailable(this->reference.KeysAvailable());
	numbers = {layout->leadIn, layout->leadOut, layout->gap, layout->overlap, layout->startBefore, layout->startAfter, layout->endBefore, layout->endAfter};
	checks = {layout->addLeadIn, layout->addLeadOut, layout->adjacent, layout->keyframes, layout->onlySelection};
	bias = layout->bias;
	styles = layout->styles;
#define MAP(name) controls.emplace(#name, layout->name);
	MAP(leadIn)
	MAP(leadOut)
	MAP(gap)
	MAP(overlap)
	MAP(startBefore)
	MAP(startAfter)
	MAP(endBefore)
	MAP(endAfter)
	MAP(addLeadIn)
	MAP(addLeadOut)
	MAP(adjacent)
	MAP(keyframes)
	MAP(onlySelection)
	MAP(bias)
	MAP(styles)
	MAP(all)
	MAP(none)
	MAP(accept)
	MAP(cancel)
	MAP(help)
#undef MAP
	auto const preferences = LoadTimingProcessorPreferences(*config::opt);
	std::array<int, 8> const initial_numbers{preferences.lead_in_ms, preferences.lead_out_ms, preferences.adjacent_gap_ms,
		preferences.adjacent_overlap_ms, preferences.key_start_before_ms, preferences.key_start_after_ms,
		preferences.key_end_before_ms, preferences.key_end_after_ms};
	std::array<bool, 5> const initial_checks{preferences.lead_in_enabled, preferences.lead_out_enabled,
											 preferences.adjacent_enabled, preferences.keyframes_enabled, preferences.only_selection};
	for (std::size_t i = 0; i < numbers.size(); ++i) {
		numbers[i]->SetText(itow(initial_numbers[i]));
		connections.Listen(numbers[i]->TextChanged, [this](auto *, auto&) { Refresh(); });
	}
	for (std::size_t i = 0; i < checks.size(); ++i) {
		checks[i]->SetSelected(initial_checks[i]);
		connections.Listen(checks[i]->SelectedChanged, [this](auto *, auto&) { Refresh(); });
	}
	if (!this->reference.KeysAvailable()) {
		checks[3]->SetSelected(false);
	}
	bias->SetPosition(std::clamp(static_cast<int>(preferences.adjacent_bias * 100), 0, 100));
	for (auto const& name : style_names) {
		auto item = Ptr(new list::TextItem(Wide(name)));
		item->SetChecked(true);
		styles->GetItems().Add(item);
	}
	connections.Listen(styles->ItemChecked, [this](auto *, auto&) { Refresh(); });
	connections.Listen(bias->PositionChanged, [this](auto *, auto&) { Refresh(); });
	connections.Listen(layout->all->Clicked, [this](auto *, auto&) { CheckAll(true); });
	connections.Listen(layout->none->Clicked, [this](auto *, auto&) { CheckAll(false); });
	connections.Listen(layout->accept->Clicked, [this](auto *, auto&) { Accept(); });
	connections.Listen(layout->cancel->Clicked, [this](auto *, auto&) { Cancel(); });
	connections.Listen(layout->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"http://docs.aegisub.org/3.2/Timing_Post-Processor/", nullptr, nullptr, SW_SHOWNORMAL); });
	keyboard = std::make_unique<KeyboardShortcuts>(*window, [this](NativeWindowKeyInfo const& info) {
		if (!open || closing || info.ctrl || info.alt || info.shift || info.osSuper)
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
	window->ForceCalculateSizeImmediately();
	static_cast<TimingWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
}
bool TimingProcessorDialog::ReadNumbers() {
	std::array<int, 8> values{};
	for (std::size_t i = 0; i < numbers.size(); ++i) {
		auto text = Narrow(numbers[i]->GetText());
		auto parsed = std::from_chars(text.data(), text.data() + text.size(), values[i]);
		if (text.empty() || parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || values[i] < 0)
			return false;
	}
	settings.milliseconds = values;
	settings.lead_in = checks[0]->GetSelected();
	settings.lead_out = checks[1]->GetSelected();
	settings.adjacent = checks[2]->GetSelected();
	settings.keyframes = checks[3]->GetSelected();
	settings.only_selection = checks[4]->GetSelected();
	settings.bias = static_cast<int>(bias->GetPosition());
	settings.styles.clear();
	for (vint i = 0; i < styles->GetItems().Count(); ++i)
		if (styles->GetItems().Get(i)->GetChecked())
			settings.styles.push_back(Narrow(styles->GetItems().Get(i)->GetText()));
	return true;
}
void TimingProcessorDialog::Refresh() {
	bool valid = ReadNumbers();
	auto *layout = static_cast<TimingWindow *>(window.get());
	layout->SetKeyframesAvailable(reference.KeysAvailable());
	layout->SetAcceptable(valid && !settings.styles.empty() && (settings.lead_in || settings.lead_out || settings.adjacent || settings.keyframes));
}
void TimingProcessorDialog::CheckAll(bool checked) {
	for (vint i = 0; i < styles->GetItems().Count(); ++i)
		styles->GetItems().Get(i)->SetChecked(checked);
	Refresh();
}
void TimingProcessorDialog::Accept() {
	if (!open || closing || !ReadNumbers() || !controls.at("accept")->GetEnabled())
		return;
	SaveTimingProcessorPreferences(*config::opt,
								   {.lead_in_ms = settings.milliseconds[0],
									.lead_out_ms = settings.milliseconds[1],
									.key_start_before_ms = settings.milliseconds[4],
									.key_start_after_ms = settings.milliseconds[5],
									.key_end_before_ms = settings.milliseconds[6],
									.key_end_after_ms = settings.milliseconds[7],
									.adjacent_gap_ms = settings.milliseconds[2],
									.adjacent_overlap_ms = settings.milliseconds[3],
									.adjacent_bias = settings.bias / 100.0,
									.lead_in_enabled = settings.lead_in,
									.lead_out_enabled = settings.lead_out,
									.keyframes_enabled = settings.keyframes,
									.adjacent_enabled = settings.adjacent,
									.only_selection = settings.only_selection},
								   checks[3]->GetEnabled());
	try {
		apply(settings);
	}
	catch (std::overflow_error const&) {
		error_notifications->ShowError(_("Invalid timing"), _("Adding lead-in/out would produce a time outside the supported range. No subtitles were changed."));
		return;
	}
	catch (agi::Exception const& error) {
		error_notifications->ShowError(_("Invalid timing"), error.GetMessage());
		return;
	}
	catch (std::exception const& error) {
		error_notifications->ShowError(_("Invalid timing"), error.what());
		return;
	}
	closing = true;
	window->Close();
}
void TimingProcessorDialog::Cancel() {
	if (!open || closing)
		return;
	closing = true;
	window->Close();
}
void TimingProcessorDialog::Show(GuiWindow& parent) {
	owner = &parent;
	previous_focus = parent.GetGraphicsHost()->GetFocusedComposition();
	open = true;
	auto bounds = parent.GetNativeWindow()->GetBounds();
	auto size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	window->ShowModal(&parent, [this] {
		open = false;
		if (!activation.IsActive())
			return;
		pending = true;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			if (previous_focus)
				owner->GetGraphicsHost()->SetFocus(previous_focus);
			pending = false;
			auto finish = std::move(completed);
			if (finish)
				finish();
		});
	});
	styles->SetFocused();
}
TimingProcessorDialog::~TimingProcessorDialog() {
	keyboard.reset();
	activation.Deactivate();
	completed = {};
	apply = {};
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	connections.DisconnectAll();
}
}
