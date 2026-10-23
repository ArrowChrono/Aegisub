#include "audio_window.h"
#include "localization.h"
#include "single_choice_dialog.h"

#include "audio_waveform.h"
#include "audio_spectrum_options.h"
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
#include "audio_skia_view.h"
#endif

#include "audio_provider_factory.h"
#include "audio_playback_section.h"
#include "options.h"
#include "tooltip_label.h"
#include "native_bitmaps.h"
#include "libresrc/bitmap.h"

#include <libaegisub/fs.h>
#include <libaegisub/exception.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <utility>

namespace aegisub::gacui {
namespace {

using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

std::int64_t SampleTime(std::int64_t samples, int rate, bool round_up) {
	if (samples < 0 || rate <= 0)
		throw agi::InvalidInputException(_("Audio time requires nonnegative samples and a positive sample rate"));
	// A truncated Wave64 can declare far more samples than it contains. Avoid
	// multiplying that declared extent by 1000 before dividing by the rate.
	auto seconds = samples / rate;
	auto remainder = ((samples % rate) * 1000 + (round_up ? rate - 1 : 0)) / rate;
	if (seconds > (std::numeric_limits<std::int64_t>::max() - remainder) / 1000)
		throw agi::InvalidInputException(_("The audio duration cannot be represented in milliseconds"));
	return seconds * 1000 + remainder;
}
}

AudioWindow::AudioWindow(GuiWindow& window, std::shared_ptr<agi::FileDialogService> files,
						 std::function<void(std::exception_ptr)> report_error, GuiControl *container,
						 AudioSessionSourceFactory source_factory, AudioSessionPlayerFactory player_factory, AudioDisplayBackend backend, bool compact_layout, AudioPanelView view)
	: window(&window), container(container ? *container : window), compact_layout(compact_layout), xml_panel(view.display != nullptr), files(std::move(files)), report_error(std::move(report_error)) {
	bool use_skia = false;
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	use_skia = backend == AudioDisplayBackend::Configured && OPT_GET("Audio/Display/Skia/Enabled")->GetBool();
#else
	static_cast<void>(backend);
#endif
	GuiTextList *provider_items = nullptr;
	if (view.display) {
		buttons = view.buttons;
		auto const images = std::array{AEGISUB_NATIVE_BITMAP(button_prev), AEGISUB_NATIVE_BITMAP(button_next), AEGISUB_NATIVE_BITMAP(button_playsel), AEGISUB_NATIVE_BITMAP(button_playline), AEGISUB_NATIVE_BITMAP(button_stop), AEGISUB_NATIVE_BITMAP(button_playfivehbefore), AEGISUB_NATIVE_BITMAP(button_playfivehafter), AEGISUB_NATIVE_BITMAP(button_playfirstfiveh), AEGISUB_NATIVE_BITMAP(button_playlastfiveh), AEGISUB_NATIVE_BITMAP(button_playtoend), AEGISUB_NATIVE_BITMAP(button_leadin), AEGISUB_NATIVE_BITMAP(button_leadout), AEGISUB_NATIVE_BITMAP(button_audio_commit), AEGISUB_NATIVE_BITMAP(button_audio_goto), AEGISUB_NATIVE_BITMAP(toggle_audio_autocommit), AEGISUB_NATIVE_BITMAP(toggle_audio_nextcommit), AEGISUB_NATIVE_BITMAP(toggle_audio_autoscroll), AEGISUB_NATIVE_BITMAP(toggle_audio_spectrum), AEGISUB_NATIVE_BITMAP(toggle_audio_medusa), AEGISUB_NATIVE_BITMAP(kara_mode), AEGISUB_NATIVE_BITMAP(toggle_audio_link)};
		for (std::size_t index = 0; index < images.size(); ++index)
			SetBitmapImage(*view.images[index], images[index], 16);
		tracks = view.tracks;
		track_items = view.track_items;
		status = view.status;
		activity = view.activity;
		volume = view.volume;
		amplitude = view.amplitude;
		horizontal_zoom = view.horizontal_zoom;
		scrollbar = view.scrollbar;
		for (auto *button : buttons)
			if (auto *help = button->GetTooltipControl())
				InstallTooltip(button, help);
		for (auto *slider : {volume, amplitude, horizontal_zoom})
			InstallTooltip(slider, slider->GetTooltipControl());
		InstallTooltip(view.display, view.display->GetTooltipControl());
	}
	else {
		struct ButtonSpec {
			AudioAction action;
			vl::WString text;
			int x;
			int width;
			bool waveform = false;
		};
		for (auto const& spec : std::array{
				 ButtonSpec{.action = AudioAction::Open, .text = Tr("Open audio..."), .x = 12, .width = 105},
				 ButtonSpec{.action = AudioAction::PlayLine, .text = Tr("Play applied line"), .x = 299, .width = 135},
				 ButtonSpec{.action = AudioAction::Stop, .text = Tr("Stop"), .x = 442, .width = 60},
				 ButtonSpec{.action = AudioAction::Close, .text = Tr("Close audio"), .x = 510, .width = 95},
				 ButtonSpec{.action = AudioAction::CancelOpen, .text = Tr("Cancel"), .x = 613, .width = 70},
				 ButtonSpec{.action = AudioAction::ChooseTrack, .text = Tr("Use track"), .x = 510, .width = 95},
				 ButtonSpec{.action = AudioAction::ZoomIn, .text = Tr("Zoom +"), .x = 12, .width = 70, .waveform = true},
				 ButtonSpec{.action = AudioAction::ZoomOut, .text = Tr("Zoom -"), .x = 90, .width = 70, .waveform = true},
				 ButtonSpec{.action = AudioAction::FitLine, .text = Tr("Fit line"), .x = 168, .width = 90, .waveform = true},
				 ButtonSpec{.action = AudioAction::PlaySelection, .text = Tr("Play selection"), .x = 266, .width = 130, .waveform = true},
				 ButtonSpec{.action = AudioAction::PanLeft, .text = Tr("Pan <"), .x = 404, .width = 70, .waveform = true},
				 ButtonSpec{.action = AudioAction::PanRight, .text = Tr("Pan >"), .x = 482, .width = 70, .waveform = true},
				 ButtonSpec{.action = AudioAction::ToggleSpectrum, .text = Tr("Spectrum"), .x = 560, .width = 102, .waveform = true}}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(spec.text);
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(spec.x, spec.action == AudioAction::ChooseTrack ? 73 : 8), Size(spec.width, 30)));
			if (spec.waveform) {
				button->GetBoundsComposition()->SetAlignmentToParent(Margin(spec.x, -1, -1, 8));
				button->GetBoundsComposition()->SetPreferredMinSize(Size(spec.width, 28));
			}
			this->container.AddChild(button);
			buttons.at(static_cast<std::size_t>(spec.action)) = button;
		}
		provider_items = new GuiTextList(theme::ThemeName::TextList);
		providers = new GuiComboBoxListControl(theme::ThemeName::ComboBox, provider_items);
		providers->GetBoundsComposition()->SetExpectedBounds(Rect(Point(125, 8), Size(166, 30)));
		this->container.AddChild(providers);
		volume = new GuiScroll(theme::ThemeName::HTracker);
		volume->GetBoundsComposition()->SetExpectedBounds(Rect(Point(691, 18), Size(105, 24)));
		volume->SetPageSize(0);
		volume->SetTotalSize(100);
		volume->SetSmallMove(1);
		volume->SetBigMove(10);
		volume->SetPosition(100);
		this->container.AddChild(volume);
		status = new GuiLabel(theme::ThemeName::Label);
		status->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 47, 12, -1));
		this->container.AddChild(status);
		activity = new GuiLabel(theme::ThemeName::Label);
		activity->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 79, 12, -1));
		this->container.AddChild(activity);
		track_items = new GuiTextList(theme::ThemeName::TextList);
		tracks = new GuiComboBoxListControl(theme::ThemeName::ComboBox, track_items);
		tracks->GetBoundsComposition()->SetExpectedBounds(Rect(Point(12, 73), Size(490, 30)));
		this->container.AddChild(tracks);
	}
	if (!xml_panel) {
		provider_items->GetItems().Add(vl::Ptr(new list::TextItem(Tr("Auto provider"))));
		provider_names.emplace_back();
		for (auto const& provider : GetAudioProviderCatalog().providers) {
			if (provider.hidden) {
				continue;
			}
			auto label = aegisub::provider_catalog::DisplayName(provider);
			if (!provider.available) {
				label = FormatTr("{} (unavailable)", label);
			}
			provider_items->GetItems().Add(vl::Ptr(new list::TextItem(ToGac(label))));
			provider_names.push_back(provider.name);
		}
		providers->SetSelectedIndex(0);
	}
	session = std::make_unique<AudioSession>(AudioSessionCallbacks{
												 .on_state_changed = [this](auto const& state) {
			auto const completed = opening && !state.opening;
			opening = state.opening;
			if (state.opening)
				opening_path = state.opening_path;
			if (completed && config::mru) {
				if (state.last_open.opened)
					config::mru->Add("Audio", state.path);
				else {
					switch (state.last_open.status) {
					case media_open::OpenStatus::FileNotFound:
					case media_open::OpenStatus::NoMedia:
					case media_open::OpenStatus::NotSupported:
					case media_open::OpenStatus::FileSystemError:
					case media_open::OpenStatus::Error:
						config::mru->Remove("Audio", opening_path);
						break;
					case media_open::OpenStatus::NotStarted:
					case media_open::OpenStatus::Cancelled:
					case media_open::OpenStatus::Opened:
						break;
					}
				}
			}
			if (completed)
				opening_path.clear();
			Refresh(state); },
												 .on_error = [this](std::string const&) { Refresh(session->Snapshot()); },
												 .on_choice = [this](auto const& request, auto reply) { RequestChoice(request, std::move(reply)); },
												 .on_waveform_changed = [this](auto const& state) { RefreshWaveform(state); },
												 .on_content_changed = [this](auto const& state) { RunAction([&] { RefreshContent(state); }); },
												 .on_clip_export_changed = [this](auto const&) { Refresh(session->Snapshot()); }},
											 std::move(source_factory), std::move(player_factory));
	AudioWaveformCallbacks waveform_callbacks;
	waveform_callbacks.on_viewport_changed = [this](auto first, auto last, int width) {
		RunAction([&] { RequestWaveform(first, last, width); });
	};
	waveform_callbacks.on_visual_changed = [this] { RunAction([this] { RefreshSkiaView(); RefreshViewControls(); }); };
	waveform_callbacks.on_amplitude_zoom = [this](int delta) {
		RunAction([this, delta] {
			auto const position = std::clamp<std::int64_t>(OPT_GET("Audio/Zoom/Vertical")->GetInt(), 1, 100);
			SetAmplitude(static_cast<int>(position) + delta);
		});
	};
	waveform_callbacks.on_video_seek = [this](std::int64_t milliseconds) { RunAction([&] { if (seek) seek(milliseconds); }); };
	waveform_callbacks.on_timing_edit = [this](AudioTimingEdit const& edit) {
		auto const first = edit.start, last = edit.end;
		RunAction([&] {
			try {
				if (stage_audio_timing ? stage_audio_timing(edit) : stage_timing && stage_timing(first, last)) {
					if (!stage_audio_timing && OPT_GET("Audio/Auto/Commit")->GetBool())
						DispatchCommand("audio/commit/stay");
					RefreshTimingRange();
				}
				else
					// With no editable subtitle, retain an audio-only audition range.
					RefreshRangeState();
			}
			catch (...) {
				RefreshTimingRange();
				throw;
			}
		});
	};
	waveform = std::make_unique<AudioWaveform>(window, view.display ? *view.display : this->container, std::move(waveform_callbacks), this->report_error, use_skia);
	waveform->GetComposition()->SetAlignmentToParent(view.display ? Margin(0, 0, 0, 0) : Margin(12, 110, 12, 44));
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (use_skia) {
		skia_view = std::make_unique<AudioSkiaView>(window, *waveform->GetComposition(), [this](AudioContentRequest request) { return session->RequestContent(std::move(request)); }, [this] { session->CancelContent(); }, [this](std::string const& error) {
				if (waveform_view_error != error) {
					waveform_view_error = error;
					Refresh(session->Snapshot());
				} });
	}
#endif
	GetButton(AudioAction::ToggleSpectrum)->SetVisible(use_skia || xml_panel);
	if (!view.display) {
		auto *volume_label = new GuiLabel(theme::ThemeName::Label);
		this->container.AddChild(volume_label);
		auto *waveform_help = new GuiLabel(theme::ThemeName::Label);
		waveform_help->SetText(Tr("Drag: timing draft | Apply to commit"));
		waveform_help->GetBoundsComposition()->SetAlignmentToParent(Margin(use_skia ? 670 : 560, -1, 12, 15));
		this->container.AddChild(waveform_help);
		if (compact_layout) {
			// Keep the waveform usable at the workspace's 210-pixel audio height.
			auto place = [](GuiControl *control, Size size, Margin alignment) {
				auto *bounds = control->GetBoundsComposition();
				bounds->SetExpectedBounds(Rect(Point(0, 0), size));
				bounds->SetPreferredMinSize(size);
				bounds->SetAlignmentToParent(alignment);
			};
			GetButton(AudioAction::Open)->SetText(Tr("Open audio"));
			GetButton(AudioAction::Close)->SetText(Tr("Close"));
			place(GetButton(AudioAction::Open), Size(86, 28), Margin(8, 6, -1, -1));
			providers->GetBoundsComposition()->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
			place(providers, Size(150, 28), Margin(100, 6, -1, -1));
			place(GetButton(AudioAction::Close), Size(62, 28), Margin(256, 6, -1, -1));
			place(GetButton(AudioAction::CancelOpen), Size(64, 28), Margin(324, 6, -1, -1));
			place(GetButton(AudioAction::PlayLine), Size(132, 28), Margin(394, 6, -1, -1));
			place(GetButton(AudioAction::Stop), Size(56, 28), Margin(532, 6, -1, -1));
			for (auto *label : {status, activity, volume_label, waveform_help})
				label->GetBoundsComposition()->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
			place(status, Size(0, 18), Margin(8, 38, 8, -1));
			place(activity, Size(0, 20), Margin(8, 62, 8, -1));
			tracks->GetBoundsComposition()->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
			place(tracks, Size(0, 28), Margin(8, 58, 104, -1));
			place(GetButton(AudioAction::ChooseTrack), Size(90, 28), Margin(-1, 58, 8, -1));
			place(GetButton(AudioAction::ZoomIn), Size(64, 28), Margin(8, -1, -1, 6));
			place(GetButton(AudioAction::ZoomOut), Size(64, 28), Margin(76, -1, -1, 6));
			GetButton(AudioAction::FitLine)->SetText(Tr("Fit"));
			place(GetButton(AudioAction::FitLine), Size(44, 28), Margin(144, -1, -1, 6));
			GetButton(AudioAction::PlaySelection)->SetText(Tr("Play range"));
			place(GetButton(AudioAction::PlaySelection), Size(88, 28), Margin(192, -1, -1, 6));
			place(GetButton(AudioAction::PanLeft), Size(56, 28), Margin(284, -1, -1, 6));
			place(GetButton(AudioAction::PanRight), Size(56, 28), Margin(344, -1, -1, 6));
			place(GetButton(AudioAction::ToggleSpectrum), Size(90, 28), Margin(404, -1, -1, 6));
			volume_label->SetText(Tr("Vol"));
			place(volume_label, Size(30, 18), Margin(502, -1, -1, 11));
			place(volume, Size(70, 24), Margin(536, -1, -1, 8));
			waveform_help->SetVisible(false);
			place(waveform_help, Size(0, 0), Margin(0, 0, 0, 0));
			waveform->GetComposition()->SetAlignmentToParent(Margin(8, 92, 8, 40));
		}
		struct ExtraButton {
			AudioAction action;
			vl::WString text;
			vl::WString help;
		};
		for (auto const& spec : std::array{
				 ExtraButton{.action = AudioAction::Previous, .text = L"|<", .help = Tr("Previous line (Z / Left)")},
				 ExtraButton{.action = AudioAction::Next, .text = L">|", .help = Tr("Next line (X / Right)")},
				 ExtraButton{.action = AudioAction::PlayBefore, .text = L"[<", .help = Tr("Play before selection (Q)")},
				 ExtraButton{.action = AudioAction::PlayAfter, .text = L">]", .help = Tr("Play after selection (W)")},
				 ExtraButton{.action = AudioAction::PlayBegin, .text = L"[>", .help = Tr("Play beginning of selection (E)")},
				 ExtraButton{.action = AudioAction::PlayEnd, .text = L"<]", .help = Tr("Play end of selection (D)")},
				 ExtraButton{.action = AudioAction::PlayToEnd, .text = L">...", .help = Tr("Play selection start to end of file (T)")},
				 ExtraButton{.action = AudioAction::LeadIn, .text = Tr("+In"), .help = Tr("Add lead in (C)")},
				 ExtraButton{.action = AudioAction::LeadOut, .text = Tr("+Out"), .help = Tr("Add lead out (V)")},
				 ExtraButton{.action = AudioAction::Commit, .text = Tr("Commit"), .help = Tr("Commit audio timing (G / Enter)")},
				 ExtraButton{.action = AudioAction::ToggleAutoCommit, .text = Tr("Auto"), .help = Tr("Automatically commit timing edits")},
				 ExtraButton{.action = AudioAction::ToggleAutoNext, .text = Tr("Next"), .help = Tr("Move to next line after Commit")},
				 ExtraButton{.action = AudioAction::ToggleAutoScroll, .text = Tr("Scroll"), .help = Tr("Automatically follow active line")},
				 ExtraButton{.action = AudioAction::ToggleLink, .text = Tr("Link"), .help = Tr("Link vertical zoom and playback volume")},
				 ExtraButton{.action = AudioAction::SpectrumOptions, .text = Tr("CH"), .help = Tr("Spectrum channel and analysis options")},
				 ExtraButton{.action = AudioAction::ToggleMedusa, .text = Tr("Keys"), .help = Tr("Use audio timing hotkeys outside the Audio Box")}}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(spec.text);
			auto *help = new GuiLabel(theme::ThemeName::Label);
			help->SetText(spec.help);
			InstallTooltip(button, help);
			this->container.AddChild(button);
			buttons.at(static_cast<std::size_t>(spec.action)) = button;
		}
		auto *toolbar = new GuiFlowComposition;
		toolbar->SetAlignmentToParent(Margin(8, -1, 8, 4));
		toolbar->SetPreferredMinSize(Size(0, 56));
		toolbar->SetRowPadding(2);
		toolbar->SetColumnPadding(2);
		this->container.GetContainerComposition()->AddChild(toolbar);
		for (auto const& [action, caption, help] : std::array{
				 ExtraButton{.action = AudioAction::Previous, .text = L"|<", .help = Tr("Previous line (Z / Left)")},
				 ExtraButton{.action = AudioAction::Next, .text = L">|", .help = Tr("Next line (X / Right)")},
				 ExtraButton{.action = AudioAction::PlaySelection, .text = L">", .help = Tr("Play selection (S / Space)")},
				 ExtraButton{.action = AudioAction::PlayLine, .text = L"R", .help = Tr("Play current line (R)")},
				 ExtraButton{.action = AudioAction::Stop, .text = L"[]", .help = Tr("Stop (H)")},
				 ExtraButton{.action = AudioAction::PlayBefore, .text = L"[<", .help = Tr("Play before selection (Q)")},
				 ExtraButton{.action = AudioAction::PlayAfter, .text = L">]", .help = Tr("Play after selection (W)")},
				 ExtraButton{.action = AudioAction::PlayBegin, .text = L"[>", .help = Tr("Play beginning (E)")},
				 ExtraButton{.action = AudioAction::PlayEnd, .text = L"<]", .help = Tr("Play end (D)")},
				 ExtraButton{.action = AudioAction::PlayToEnd, .text = L">...", .help = Tr("Play to end (T)")},
				 ExtraButton{.action = AudioAction::LeadIn, .text = Tr("+In"), .help = Tr("Add lead in (C)")},
				 ExtraButton{.action = AudioAction::LeadOut, .text = Tr("+Out"), .help = Tr("Add lead out (V)")},
				 ExtraButton{.action = AudioAction::Commit, .text = Tr("Commit"), .help = Tr("Commit timing (G / Enter)")},
				 ExtraButton{.action = AudioAction::FitLine, .text = Tr("Sel"), .help = Tr("Scroll to selection without changing zoom")},
				 ExtraButton{.action = AudioAction::ZoomIn, .text = L"+", .help = Tr("Horizontal zoom in")},
				 ExtraButton{.action = AudioAction::ZoomOut, .text = L"-", .help = Tr("Horizontal zoom out")},
				 ExtraButton{.action = AudioAction::PanLeft, .text = L"<", .help = Tr("Scroll left (A)")},
				 ExtraButton{.action = AudioAction::PanRight, .text = L">", .help = Tr("Scroll right (F)")},
				 ExtraButton{.action = AudioAction::ToggleSpectrum, .text = Tr("Spec"), .help = Tr("Switch waveform / spectrum")},
				 ExtraButton{.action = AudioAction::ToggleAutoCommit, .text = Tr("Auto"), .help = Tr("Automatically commit timing edits")},
				 ExtraButton{.action = AudioAction::ToggleAutoNext, .text = Tr("Next"), .help = Tr("Move to next line after Commit")},
				 ExtraButton{.action = AudioAction::ToggleAutoScroll, .text = Tr("Scroll"), .help = Tr("Follow active line / playback")},
				 ExtraButton{.action = AudioAction::ToggleLink, .text = Tr("Link"), .help = Tr("Link vertical zoom and playback volume")},
				 ExtraButton{.action = AudioAction::SpectrumOptions, .text = Tr("CH"), .help = Tr("Spectrum channel and analysis options")},
				 ExtraButton{.action = AudioAction::ToggleMedusa, .text = Tr("Keys"), .help = Tr("Use audio timing hotkeys outside the Audio Box")}}) {
			auto *button = GetButton(action);
			button->SetText(caption);
			if (!button->GetTooltipControl()) {
				auto *label = new GuiLabel(theme::ThemeName::Label);
				label->SetText(help);
				InstallTooltip(button, label);
			}
			auto *bounds = button->GetBoundsComposition();
			bounds->GetParent()->RemoveChild(bounds);
			bounds->SetExpectedBounds(Rect());
			bounds->SetPreferredMinSize(Size(28, 26));
			bounds->SetAlignmentToParent(Margin(0, 0, 0, 0));
			auto *item = new GuiFlowItemComposition;
			item->SetMinSizeLimitation(GuiGraphicsComposition::LimitToElementAndChildren);
			item->AddChild(bounds);
			toolbar->AddChild(item);
		}
		waveform_help->SetVisible(false);
		volume_label->SetVisible(false);
		auto make_slider = [this](vl::WString const& help, int right, int total) {
			auto *slider = new GuiScroll(theme::ThemeName::VTracker);
			slider->SetTotalSize(total);
			slider->SetPageSize(0);
			slider->SetSmallMove(1);
			slider->SetBigMove(10);
			auto *label = new GuiLabel(theme::ThemeName::Label);
			label->SetText(help);
			InstallTooltip(slider, label);
			slider->GetBoundsComposition()->SetPreferredMinSize(Size(22, 0));
			slider->GetBoundsComposition()->SetAlignmentToParent(Margin(-1, this->compact_layout ? 58 : 110, right, 78));
			this->container.AddChild(slider);
			return slider;
		};
		horizontal_zoom = make_slider(Tr("Horizontal zoom"), 60, 80);
		amplitude = make_slider(Tr("Vertical zoom"), 34, 100);
		// Replace the former horizontal volume control with the native vertical tracker.
		auto *old_volume = volume;
		old_volume->GetBoundsComposition()->GetParent()->RemoveChild(old_volume->GetBoundsComposition());
		delete old_volume;
		volume = make_slider(Tr("Playback volume (50 = unity)"), 8, 100);
		scrollbar = new GuiScroll(theme::ThemeName::HScroll);
		scrollbar->GetBoundsComposition()->SetPreferredMinSize(Size(0, 14));
		scrollbar->GetBoundsComposition()->SetAlignmentToParent(Margin(8, -1, 88, 62));
		this->container.AddChild(scrollbar);
		waveform->GetComposition()->SetAlignmentToParent(Margin(8, compact_layout ? 58 : 110, 88, 78));
		if (compact_layout) {
			// Opening/progress/errors share one compact status row above the display.
			activity->GetBoundsComposition()->SetAlignmentToParent(Margin(8, 36, 8, -1));
			activity->GetBoundsComposition()->SetPreferredMinSize(Size(0, 18));
			status->SetVisible(false);
			tracks->GetBoundsComposition()->SetAlignmentToParent(Margin(8, 6, 104, -1));
			GetButton(AudioAction::ChooseTrack)->GetBoundsComposition()->SetAlignmentToParent(Margin(-1, 6, 8, -1));
		}
	}
	amplitude->SetPosition(100 - std::clamp<int>(static_cast<int>(OPT_GET("Audio/Zoom/Vertical")->GetInt()), 1, 100));
	volume->SetPosition(100 - std::clamp<int>(static_cast<int>(OPT_GET("Audio/Volume")->GetInt()), 1, 100));
	horizontal_zoom->SetPosition(50 - std::clamp<int>(static_cast<int>(OPT_GET("Audio/Zoom/Horizontal")->GetInt()), -30, 50));
	spectrum_options = std::make_unique<AudioSpectrumOptions>(window, this->report_error);
	auto button_action = [this](AudioAction action, auto callback) {
		Listen(GetButton(action)->Clicked, [this, action, callback](GuiGraphicsComposition *, GuiEventArgs&) {
			RunAction([&] {
				callback();
				// wx toolbars do not take keyboard focus. Keep subsequent S/H/R
				// in Audio context, without stealing a chooser or CH popup's focus.
				if (action != AudioAction::Open && action != AudioAction::Close && action != AudioAction::CancelOpen &&
					action != AudioAction::ChooseTrack && action != AudioAction::SpectrumOptions && waveform->Snapshot().enabled)
					if (auto *host = waveform->GetComposition()->GetRelatedGraphicsHost())
						host->SetFocus(waveform->GetComposition());
			});
		});
	};
	button_action(AudioAction::Open, [this] { Open(); });
	button_action(AudioAction::PlayLine, [this] { PlaySelection(false); });
	button_action(AudioAction::Stop, [this] { Stop(); });
	button_action(AudioAction::Close, [this] { Close(); });
	button_action(AudioAction::CancelOpen, [this] { CancelOpen(); });
	button_action(AudioAction::ZoomIn, [this] { ZoomWaveform(0.5); });
	button_action(AudioAction::ZoomOut, [this] { ZoomWaveform(2.0); });
	button_action(AudioAction::FitLine, [this] { ScrollTimingRangeIntoView(); });
	button_action(AudioAction::PlaySelection, [this] { PlaySelection(); });
	button_action(AudioAction::PanLeft, [this] { ScrollWaveform(-128); });
	button_action(AudioAction::PanRight, [this] { ScrollWaveform(128); });
	button_action(AudioAction::ToggleSpectrum, [this] { SetSpectrum(!IsSpectrum()); });
	button_action(AudioAction::ToggleMedusa, [this] { DispatchCommand("app/toggle/global_hotkeys"); RefreshOptionButtons(); });
	button_action(AudioAction::SpectrumOptions, [this] { spectrum_options->Show(GetButton(AudioAction::SpectrumOptions)); });
	button_action(AudioAction::Previous, [this] { DispatchCommand("time/prev"); });
	button_action(AudioAction::Next, [this] { DispatchCommand("time/next"); });
	button_action(AudioAction::LeadIn, [this] { DispatchCommand("time/lead/in"); });
	button_action(AudioAction::LeadOut, [this] { DispatchCommand("time/lead/out"); });
	button_action(AudioAction::Commit, [this] { DispatchCommand("audio/commit"); });
	button_action(AudioAction::PlayBefore, [this] { PlaySection(AudioPlaybackSection::Before); });
	button_action(AudioAction::PlayAfter, [this] { PlaySection(AudioPlaybackSection::After); });
	button_action(AudioAction::PlayBegin, [this] { PlaySection(AudioPlaybackSection::Begin); });
	button_action(AudioAction::PlayEnd, [this] { PlaySection(AudioPlaybackSection::End); });
	button_action(AudioAction::PlayToEnd, [this] { PlayToEnd(); });
	button_action(AudioAction::ToggleAutoCommit, [this] { SetAutoCommit(!OPT_GET("Audio/Auto/Commit")->GetBool()); });
	button_action(AudioAction::ToggleAutoNext, [this] { SetAutoNext(!OPT_GET("Audio/Next Line on Commit")->GetBool()); });
	button_action(AudioAction::ToggleAutoScroll, [this] { SetAutoScroll(!OPT_GET("Audio/Auto/Scroll")->GetBool()); });
	button_action(AudioAction::ToggleLink, [this] { SetVolumeLinked(!OPT_GET("Audio/Link")->GetBool()); });
	button_action(AudioAction::ChooseTrack, [this] {
		if (!choice_reply || tracks->GetSelectedIndex() < 0) {
			return;
		}
		auto reply = std::move(choice_reply);
		auto selected = static_cast<int>(tracks->GetSelectedIndex());
		DismissChoice();
		reply(selected);
	});
	Listen(volume->PositionChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (!updating_volume) {
			RunAction([this] { SetVolume(100 - static_cast<int>(volume->GetPosition())); });
		}
	});
	Listen(amplitude->PositionChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (!updating_volume)
			RunAction([this] { SetAmplitude(100 - static_cast<int>(amplitude->GetPosition())); });
	});
	Listen(horizontal_zoom->PositionChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (!updating_scroll)
			RunAction([this] { SetHorizontalZoom(50 - static_cast<int>(horizontal_zoom->GetPosition())); });
	});
	Listen(scrollbar->PositionChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (!updating_scroll)
			RunAction([this] {
				auto span = waveform->Snapshot().viewport_end_ms - waveform->Snapshot().viewport_start_ms;
				auto first = static_cast<std::int64_t>(scrollbar->GetPosition());
				waveform->SetViewport(first, first + span);
			});
	});
	if (!OPT_GET("Audio/Link")->GetBool())
		session->SetVolume(std::pow(std::clamp<std::int64_t>(OPT_GET("Audio/Volume")->GetInt(), 1, 100) / 50.0, 3));
	SetVolumeLinked(OPT_GET("Audio/Link")->GetBool());
	DismissChoice();
	Refresh(session->Snapshot());
}

AudioWindow::~AudioWindow() {
	DismissChoice();
	for (auto const& detach : disconnect) {
		detach();
	}
	session->Shutdown();
}

void AudioWindow::RunAction(std::function<void()> const& action) {
	try {
		action();
	}
	catch (...) {
		report_error(std::current_exception());
	}
}

void AudioWindow::DismissChoice() {
	auto reply = std::move(choice_reply);
	choice_dialog.reset();
	if (reply)
		reply(std::nullopt);
	tracks->SetVisible(false);
	GetButton(AudioAction::ChooseTrack)->SetVisible(false);
	activity->SetVisible(true);
	if (compact_layout && !xml_panel) {
		for (auto action : {AudioAction::Open, AudioAction::Close, AudioAction::CancelOpen})
			GetButton(action)->SetVisible(true);
		providers->SetVisible(true);
	}
}

void AudioWindow::RequestChoice(agi::SingleChoiceInteractionRequest const& request,
								std::function<void(std::optional<int>)> reply) {
	DismissChoice();
	if (request.choices.empty()) {
		reply(std::nullopt);
		return;
	}
	choice_reply = std::move(reply);
	choice_dialog = std::make_unique<SingleChoiceDialog>(request, [this](std::optional<int> selected) {
		auto finish = std::move(choice_reply);
		choice_dialog.reset();
		if (finish)
			finish(selected);
	});
	choice_dialog->Show(*window);
}

void AudioWindow::Refresh(AudioSessionSnapshot const& state) {
	if (waveform_source != state.source_generation || !state.loaded) {
		waveform_source = state.source_generation;
		// The Skia adapter owns display-error recovery, including terminal
		// graphics failures before a source is loaded or after it is replaced.
		if (!UsesSkiaAudio())
			waveform_view_error.clear();
		waveform->CancelInteraction();
		waveform->SetData({}, 0, 1);
		waveform->SetDuration(state.loaded && state.sample_rate > 0 ? SampleTime(state.total_samples, state.sample_rate, true) : 0);
	}
	waveform->SetEnabled(state.loaded && !state.opening);
	if (state.playing || state.starting || waveform->Snapshot().playback_cursor)
		waveform->SetCursor(state.loaded && state.sample_rate > 0 && (state.playing || state.starting) ? std::optional(SampleTime(state.current_sample, state.sample_rate, false)) : std::nullopt, state.playing || state.starting);
	if (state.playing && OPT_GET("Audio/Lock Scroll on Cursor")->GetBool() && !waveform->Snapshot().dragging) {
		auto const& view = waveform->Snapshot();
		if (view.cursor_ms) {
			auto const span = view.viewport_end_ms - view.viewport_start_ms;
			auto const edge = span / 20;
			if (view.viewport_start_ms > 0 && *view.cursor_ms < view.viewport_start_ms + edge) {
				auto const first = std::max<std::int64_t>(0, *view.cursor_ms - edge);
				waveform->SetViewport(first, first + span);
			}
			else if (view.viewport_end_ms < std::min(view.duration_ms, *view.cursor_ms + edge)) {
				auto const first = std::max<std::int64_t>(0, *view.cursor_ms - span + edge);
				waveform->SetViewport(first, first + span);
			}
		}
	}
	if (!UsesSkiaAudio() && state.loaded && !state.opening && !state.starting && !state.stopping && waveform_view_error.empty() && session->WaveformSnapshot().request_id == 0) {
		auto const& view = waveform->Snapshot();
		RequestWaveform(view.viewport_start_ms, view.viewport_end_ms, view.width);
	}
	RefreshSkiaView();
	if (!state.opening) {
		DismissChoice();
	}
	GetButton(AudioAction::Close)->SetEnabled(state.loaded || state.opening);
	GetButton(AudioAction::CancelOpen)->SetEnabled(state.opening);
	GetButton(AudioAction::Stop)->SetEnabled(state.starting || state.playing || state.stopping);
	GetButton(AudioAction::ToggleSpectrum)->SetEnabled(UsesSkiaAudio() && state.loaded && !state.opening);
	GetButton(AudioAction::SpectrumOptions)->SetEnabled(UsesSkiaAudio() && IsSpectrum() && state.loaded && !state.opening);
	if (!xml_panel)
		GetButton(AudioAction::ToggleSpectrum)->SetText(IsSpectrum() ? Tr("Wave") : Tr("Spec"));
	updating_volume = true;
	auto reset = agi::make_scope_exit([&] { updating_volume = false; });
	volume->SetPosition(100 - static_cast<int>(std::lround(std::cbrt(state.volume) * 50.0)));
	RefreshRangeState();
	if (state.loaded) {
		auto phase = state.stopping ? _("Stopping") : state.starting ? _("Starting")
												  : state.playing    ? _("Playing")
												  : state.completed  ? _("Finished")
																	 : _("Stopped");
		status->SetText(ToGac(compact_layout ? FormatTr("{} | {:.3f} / {:.3f} s | {} Hz | {}", phase,
														state.sample_rate > 0 ? static_cast<double>(state.current_sample) / state.sample_rate : 0.0,
														state.sample_rate > 0 ? static_cast<double>(state.total_samples) / state.sample_rate : 0.0,
														state.sample_rate, state.selected_provider)
											 : FormatTr("Audio: {} | {} | {:.3f} / {:.3f} s | {} Hz | {} / {}",
														agi::fs::PathToString(state.path.filename()), phase,
														state.sample_rate > 0 ? static_cast<double>(state.current_sample) / state.sample_rate : 0.0,
														state.sample_rate > 0 ? static_cast<double>(state.total_samples) / state.sample_rate : 0.0,
														state.sample_rate, state.selected_provider, state.storage_kind)));
	}
	else {
		status->SetText(compact_layout ? Tr("No audio") : Tr("Audio: no source | Open audio or a video containing an audio track"));
	}
	std::string message;
	if (state.opening) {
		message = FormatTr("Opening {}", agi::fs::PathToString(state.opening_path.filename()));
		if (state.progress.fraction) {
			message += std::format(" ({:.0f}%)", *state.progress.fraction * 100.0);
		}
		if (!state.progress.message.empty()) {
			message += " | " + state.progress.message;
		}
	}
	else if (session->ClipExportSnapshot().status == AudioClipExportStatus::Running) {
		message = FormatTr("Saving audio clip: {}", agi::fs::PathToString(session->ClipExportSnapshot().path.filename()));
	}
	else if (session->ClipExportSnapshot().status == AudioClipExportStatus::Failed) {
		message = FormatTr("Audio clip: {}", session->ClipExportSnapshot().error);
	}
	else if (!state.error.empty()) {
		message = state.error;
	}
	else if (!state.last_open.error.empty()) {
		message = state.last_open.error;
	}
	else if (!waveform_view_error.empty()) {
		message = waveform_view_error;
	}
	else if (!session->WaveformSnapshot().error.empty()) {
		message = FormatTr("Waveform: {}", session->WaveformSnapshot().error);
	}
	else if (session->ClipExportSnapshot().status == AudioClipExportStatus::Completed) {
		message = FormatTr("Audio clip saved: {}", agi::fs::PathToString(session->ClipExportSnapshot().path.filename()));
	}
	else if (state.last_open.status == media_open::OpenStatus::Cancelled) {
		message = _("Audio open cancelled; previous source retained");
	}
	else if (state.loaded && state.decoded_samples < state.total_samples) {
		message = FormatTr("Caching audio: {:.1f}% | Only fully cached ranges can be auditioned",
						   state.total_samples > 0 ? 100.0 * static_cast<double>(state.decoded_samples) / static_cast<double>(state.total_samples) : 0.0);
	}
	else {
		message = compact_layout ? "" : _("Audio timing is a draft until Commit (G / Enter), unless Auto commit is enabled.");
	}
	activity->SetText(ToGac(message));
	activity->SetVisible(!choice_reply && !message.empty());
	RefreshOptionButtons();
	RefreshViewControls();
	if (on_state_changed)
		on_state_changed();
}

void AudioWindow::Open() {
	agi::OpenFileDialogRequest request;
	request.title = _("Open audio");
	request.option_name = "Path/Last/Audio";
	request.wildcard = _("Audio and video files") + "|*.wav;*.flac;*.mp3;*.ogg;*.opus;*.m4a;*.aac;*.mkv;*.mp4;*.avi;*.mov;*.webm|" + _("All files") + "|*.*";
	auto path = files->RequestOpenFile(request);
	if (path.empty()) {
		return;
	}
	auto preferred = config::GetStringOptionOrDefault("Audio/Provider", {});
	if (providers) {
		auto index = providers->GetSelectedIndex();
		preferred = index < 0 ? std::string{} : provider_names.at(static_cast<std::size_t>(index));
	}
	Open(std::move(path), std::move(preferred));
}

void AudioWindow::Open(agi::fs::path path, std::string preferred_provider) {
	if (before_command) {
		before_command();
	}
	DismissChoice();
	session->Open(std::move(path), std::move(preferred_provider));
}

void AudioWindow::SaveClip(std::int64_t start_ms, std::int64_t end_ms) {
	auto const generation = session->Snapshot().source_generation;
	agi::SaveFileDialogRequest request;
	request.title = _("Save audio clip");
	request.default_extension = "wav";
	request.wildcard = _("Wave files") + "|*.wav|" + _("All files") + "|*.*";
	auto path = files->RequestSaveFile(request);
	if (path.empty())
		return;
	auto const& state = session->Snapshot();
	if (!state.loaded || state.opening || state.source_generation != generation)
		return;
	session->SaveClip(std::move(path), start_ms, end_ms);
}

AudioClipExportSnapshot const& AudioWindow::ClipExportSnapshot() const { return session->ClipExportSnapshot(); }

void AudioWindow::Close() {
	if (before_command) {
		before_command();
	}
	DismissChoice();
	session->Close();
}

void AudioWindow::CancelOpen() {
	DismissChoice();
	session->CancelOpen();
}

void AudioWindow::PlayLine() {
	dynamic_playback = 0;
	if (before_command) {
		before_command();
	}
	auto range = line_range ? line_range() : std::nullopt;
	if (range) {
		session->PlayRange(range->first, range->second);
	}
}

void AudioWindow::Stop() {
	dynamic_playback = 0;
	if (before_command) {
		before_command();
	}
	session->Stop();
}

std::uint64_t AudioWindow::PlayRangeForVideo(int start_ms, int end_ms) {
	dynamic_playback = 0;
	return session->PlayRange(start_ms, end_ms);
}
void AudioWindow::StopForVideo() { session->Stop(); }
void AudioWindow::SetBeforeCommandCallback(std::function<void()> callback) { before_command = std::move(callback); }
void AudioWindow::SetStateChangedCallback(std::function<void()> callback) { on_state_changed = std::move(callback); }

void AudioWindow::SetRangeCallback(std::function<std::optional<std::pair<std::int64_t, std::int64_t>>()> callback) {
	line_range = std::move(callback);
	RefreshRangeState();
}

void AudioWindow::RefreshRangeState() {
	auto range = line_range ? line_range() : std::nullopt;
	auto const& state = session->Snapshot();
	GetButton(AudioAction::PlayLine)->SetEnabled(state.loaded && !state.opening && range && range->first >= 0 && range->second > range->first);
	auto selected = waveform->Snapshot().range;
	GetButton(AudioAction::PlaySelection)->SetEnabled(state.loaded && !state.opening && selected && selected->second > selected->first);
	for (auto action : {AudioAction::ZoomIn, AudioAction::ZoomOut, AudioAction::PanLeft, AudioAction::PanRight})
		GetButton(action)->SetEnabled(state.loaded && !state.opening);
	GetButton(AudioAction::FitLine)->SetEnabled(state.loaded && !state.opening && selected.has_value());
	for (auto action : {AudioAction::PlayBefore, AudioAction::PlayAfter, AudioAction::PlayBegin, AudioAction::PlayEnd, AudioAction::PlayToEnd})
		GetButton(action)->SetEnabled(state.loaded && !state.opening && selected && selected->second > selected->first);
	for (auto action : {AudioAction::Previous, AudioAction::Next, AudioAction::LeadIn, AudioAction::LeadOut, AudioAction::Commit})
		GetButton(action)->SetEnabled(static_cast<bool>(command) && timing_range && timing_range().has_value());
}

void AudioWindow::RequestWaveform(std::int64_t start_ms, std::int64_t end_ms, int width) {
	if (UsesSkiaAudio()) {
		RefreshSkiaView();
		return;
	}
	auto const& state = session->Snapshot();
	if (!state.loaded || state.opening || width <= 0 || end_ms <= start_ms || state.sample_rate <= 0)
		return;
	auto resolution = std::min(width, 8191);
	auto columns = resolution + 1; // Cover the leading partial global column too.
	auto step = std::max(static_cast<double>(end_ms - start_ms) / resolution, 1000.0 / state.sample_rate);
	auto first = std::floor(static_cast<double>(start_ms) / step);
	if (!std::isfinite(first) || first < 0 || first > std::numeric_limits<int>::max() - columns) {
		// The global cache-column contract is finite. Report this viewport once
		// and let an explicit zoom/pan recover; audio clock ticks must not retry it.
		waveform_view_error = _("Waveform position exceeds the column range; zoom out to continue");
		session->CancelWaveform();
		waveform->SetData({}, 0, 1);
		return;
	}
	waveform_view_error.clear();
	auto const& current = session->WaveformSnapshot();
	if (current.request_id != 0 && current.first_column == first && current.column_count == columns && current.milliseconds_per_column == step)
		return;
	session->RequestWaveform(static_cast<int>(first), columns, step);
}

void AudioWindow::RefreshWaveform(AudioWaveformDataSnapshot const& state) {
	if (!waveform || UsesSkiaAudio())
		return;
	waveform->SetData(waveform_view_error.empty() ? state.columns : nullptr,
					  state.first_column * state.milliseconds_per_column, state.milliseconds_per_column > 0 ? state.milliseconds_per_column : 1);
	// Refresh the shared activity line on recovery too, not only on failure.
	Refresh(session->Snapshot());
}

void AudioWindow::SetTimingCallbacks(std::function<std::optional<WaveformRange>()> range,
									 std::function<bool(std::int64_t, std::int64_t)> stage) {
	timing_range = std::move(range);
	stage_timing = std::move(stage);
	RefreshTimingRange();
}

void AudioWindow::RefreshTimingRange() {
	if (!waveform->Snapshot().publishing_timing)
		waveform->CancelInteraction();
	auto previous = waveform->Snapshot().range;
	auto range = timing_range ? timing_range() : std::nullopt;
	waveform->SetRange(range);
	if (range && dynamic_playback != 0 && range->second != dynamic_end && dynamic_playback == session->Snapshot().playback_id) {
		dynamic_end = range->second;
		session->UpdatePlaybackEnd(dynamic_playback, dynamic_end);
	}
	if (range && previous != range && !waveform->Snapshot().publishing_timing && OPT_GET("Audio/Auto/Scroll")->GetBool()) {
		auto const& view = waveform->Snapshot();
		auto span = view.viewport_end_ms - view.viewport_start_ms;
		if (range->first < view.viewport_start_ms || range->second > view.viewport_end_ms) {
			auto start = std::max<std::int64_t>(0, range->first - span / 20);
			waveform->SetViewport(start, start + span);
		}
	}
	RefreshRangeState();
}

void AudioWindow::PlaySelection(bool dynamic) {
	auto range = waveform->Snapshot().range;
	if (!range || range->second <= range->first)
		return;
	if (before_command)
		before_command();
	dynamic_end = range->second;
	auto id = session->PlayRange(range->first, range->second);
	dynamic_playback = dynamic ? id : 0;
}

void AudioWindow::SetTimingEditCallback(std::function<bool(AudioTimingEdit const&)> callback) { stage_audio_timing = std::move(callback); }
void AudioWindow::SetVideoPosition(std::optional<std::int64_t> position) { waveform->SetVideoPosition(position); }
void AudioWindow::SetKeyframes(std::vector<std::int64_t> positions) { waveform->SetKeyframes(std::move(positions)); }
void AudioWindow::SetContextRanges(std::vector<AudioWaveformContextRange> ranges) { waveform->SetContextRanges(std::move(ranges)); }
void AudioWindow::SetSnapPoints(std::vector<std::int64_t> points) { waveform->SetSnapPoints(std::move(points)); }
void AudioWindow::SetSeekCallback(std::function<void(std::int64_t)> callback) { seek = std::move(callback); }
void AudioWindow::DispatchCommand(std::string_view name) {
	if (command)
		command(name);
}
void AudioWindow::SetCommandCallback(std::function<void(std::string_view)> callback) {
	command = std::move(callback);
	RefreshRangeState();
}
void AudioWindow::SetAutoCommit(bool enabled) {
	OPT_SET("Audio/Auto/Commit")->SetBool(enabled);
	RefreshOptionButtons();
}
void AudioWindow::SetAutoNext(bool enabled) {
	OPT_SET("Audio/Next Line on Commit")->SetBool(enabled);
	RefreshOptionButtons();
}
void AudioWindow::SetAutoScroll(bool enabled) {
	OPT_SET("Audio/Auto/Scroll")->SetBool(enabled);
	RefreshOptionButtons();
}
void AudioWindow::RefreshOptionButtons() {
	if (xml_panel) {
		for (auto const& [action, selected] : std::array{
				 std::pair{AudioAction::ToggleMedusa, OPT_GET("Audio/Medusa Timing Hotkeys")->GetBool()},
				 std::pair{AudioAction::ToggleAutoCommit, OPT_GET("Audio/Auto/Commit")->GetBool()},
				 std::pair{AudioAction::ToggleAutoNext, OPT_GET("Audio/Next Line on Commit")->GetBool()},
				 std::pair{AudioAction::ToggleAutoScroll, OPT_GET("Audio/Auto/Scroll")->GetBool()},
				 std::pair{AudioAction::ToggleLink, OPT_GET("Audio/Link")->GetBool()},
				 std::pair{AudioAction::ToggleSpectrum, IsSpectrum()}})
			static_cast<GuiSelectableButton *>(GetButton(action))->SetSelected(selected);
		return;
	}

	GetButton(AudioAction::ToggleMedusa)->SetText(OPT_GET("Audio/Medusa Timing Hotkeys")->GetBool() ? Tr("Keys+") : Tr("Keys"));
	GetButton(AudioAction::ToggleAutoCommit)->SetText(OPT_GET("Audio/Auto/Commit")->GetBool() ? Tr("Auto+") : Tr("Auto"));
	GetButton(AudioAction::ToggleAutoNext)->SetText(OPT_GET("Audio/Next Line on Commit")->GetBool() ? Tr("Next+") : Tr("Next"));
	GetButton(AudioAction::ToggleAutoScroll)->SetText(OPT_GET("Audio/Auto/Scroll")->GetBool() ? Tr("Scroll+") : Tr("Scroll"));
	GetButton(AudioAction::ToggleLink)->SetText(OPT_GET("Audio/Link")->GetBool() ? Tr("Link+") : Tr("Link"));
}
void AudioWindow::RefreshViewControls() {
	if (!waveform || !scrollbar)
		return;
	auto const& view = waveform->Snapshot();
	updating_scroll = true;
	auto reset = agi::make_scope_exit([&] { updating_scroll = false; });
	auto span = view.viewport_end_ms - view.viewport_start_ms;
	scrollbar->SetTotalSize(static_cast<vl::vint>(std::max<std::int64_t>(1, view.duration_ms)));
	scrollbar->SetPageSize(static_cast<vl::vint>(span));
	scrollbar->SetSmallMove(static_cast<vl::vint>(std::max<std::int64_t>(1, span / 20)));
	scrollbar->SetBigMove(static_cast<vl::vint>(span));
	scrollbar->SetPosition(static_cast<vl::vint>(view.viewport_start_ms));
	scrollbar->SetEnabled(view.enabled && span < view.duration_ms);
	horizontal_zoom->SetPosition(50 - view.zoom_level);
	horizontal_zoom->SetEnabled(view.enabled);
	amplitude->SetEnabled(view.enabled);
	volume->SetEnabled(view.enabled && !OPT_GET("Audio/Link")->GetBool());
}
void AudioWindow::SetVolume(int position) {
	position = std::clamp(position, 1, 100);
	OPT_SET("Audio/Volume")->SetInt(position);
	session->SetVolume(std::pow(position / 50.0, 3));
}
void AudioWindow::SetAmplitude(int position) {
	position = std::clamp(position, 1, 100);
	OPT_SET("Audio/Zoom/Vertical")->SetInt(position);
	updating_volume = true;
	amplitude->SetPosition(100 - position);
	updating_volume = false;
	if (OPT_GET("Audio/Link")->GetBool())
		session->SetVolume(std::pow(position / 50.0, 3));
	RefreshSkiaView();
	if (auto *host = waveform->GetComposition()->GetRelatedGraphicsHost())
		host->RequestRender();
}
void AudioWindow::SetVolumeLinked(bool linked) {
	OPT_SET("Audio/Link")->SetBool(linked);
	if (linked) {
		auto const position = OPT_GET("Audio/Zoom/Vertical")->GetInt();
		session->SetVolume(std::pow(std::clamp<std::int64_t>(position, 1, 100) / 50.0, 3));
	}
	RefreshViewControls();
	RefreshOptionButtons();
}
void AudioWindow::SetHorizontalZoom(int level) { waveform->SetZoomLevel(level); }

void AudioWindow::ScrollWaveform(int pixels) {
	auto const& view = waveform->Snapshot();
	auto span = view.viewport_end_ms - view.viewport_start_ms;
	auto first = std::max<std::int64_t>(0, view.viewport_start_ms + std::llround(static_cast<double>(pixels) * span / std::max(1, view.width)));
	waveform->SetViewport(first, first + span);
}
void AudioWindow::PlaySection(AudioPlaybackSection section) {
	auto selection = waveform->Snapshot().range;
	if (!selection || selection->second <= selection->first || selection->second > std::numeric_limits<int>::max())
		return;
	int const start = static_cast<int>(selection->first), end = static_cast<int>(selection->second);
	namespace sections = aegisub::audio_playback_section;
	auto duration = [](char const *option) { return static_cast<int>(std::clamp<std::int64_t>(OPT_GET(option)->GetInt(), 0, sections::MaximumDurationMs)); };
	sections::Range range{};
	switch (section) {
		case AudioPlaybackSection::Before: range = sections::Before(start, duration(sections::BeforeOption)); break;
		case AudioPlaybackSection::After: range = sections::After(end, duration(sections::AfterOption)); break;
		case AudioPlaybackSection::Begin: range = sections::Begin(start, end, duration(sections::BeginOption)); break;
		case AudioPlaybackSection::End: range = sections::End(start, end, duration(sections::EndOption)); break;
	}
	auto first = std::max(0, range.begin);
	auto last = std::min<std::int64_t>(waveform->Snapshot().duration_ms, range.end);
	if (last <= first)
		return;
	if (before_command)
		before_command();
	auto id = session->PlayRange(first, last);
	dynamic_playback = section == AudioPlaybackSection::End ? id : 0;
	dynamic_end = last;
}
void AudioWindow::PlayToEnd() {
	auto range = waveform->Snapshot().range;
	if (!range || range->first >= waveform->Snapshot().duration_ms)
		return;
	if (before_command)
		before_command();
	dynamic_playback = 0;
	session->PlayRange(range->first, waveform->Snapshot().duration_ms);
}
void AudioWindow::TogglePlayback() {
	auto const& state = session->Snapshot();
	if (state.playing || state.starting)
		Stop();
	else
		PlaySelection();
}

void AudioWindow::ZoomWaveform(double factor) {
	auto const& view = waveform->Snapshot();
	auto span = std::max<std::int64_t>(1, static_cast<std::int64_t>((view.viewport_end_ms - view.viewport_start_ms) * factor));
	auto first = std::max<std::int64_t>(0, (view.viewport_start_ms + view.viewport_end_ms - span) / 2);
	waveform->SetViewport(first, first + span);
}

void AudioWindow::PanWaveform(int direction) {
	auto const& view = waveform->Snapshot();
	auto span = view.viewport_end_ms - view.viewport_start_ms;
	auto first = std::max<std::int64_t>(0, view.viewport_start_ms + direction * (span / 2));
	waveform->SetViewport(first, first + span);
}

void AudioWindow::ScrollTimingRangeIntoView() {
	auto const& view = waveform->Snapshot();
	if (!view.range)
		return;
	auto span = view.viewport_end_ms - view.viewport_start_ms;
	auto margin = span / 20;
	auto inner = span * 9 / 10;
	auto left = view.viewport_start_ms + margin;
	auto first = view.range->first, last = view.range->second;
	if (first >= left && last <= left + inner)
		return;
	std::int64_t start;
	if (last - first < inner)
		start = first - (inner - (last - first)) / 2 - margin;
	else if (first < left && last > left + inner)
		return;
	else if (last >= left && last < left + inner)
		start = last - inner - margin;
	else
		start = first - margin;
	start = std::max<std::int64_t>(0, start);
	waveform->SetViewport(start, start + span);
}

void AudioWindow::FitTimingRange() {
	if (auto range = waveform->Snapshot().range) {
		auto margin = std::max<std::int64_t>(250, (range->second - range->first) / 4);
		waveform->SetViewport(std::max<std::int64_t>(0, range->first - margin), range->second + margin);
	}
}

AudioWaveformDataSnapshot const& AudioWindow::WaveformData() const { return session->WaveformSnapshot(); }

void AudioWindow::RefreshSkiaView() {
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (skia_view && waveform)
		skia_view->Refresh(waveform->Snapshot(), session->Snapshot());
#endif
}

void AudioWindow::RefreshContent(AudioContentDataSnapshot const& state) {
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (skia_view) {
		skia_view->SetContent(state);
		Refresh(session->Snapshot());
	}
#else
	static_cast<void>(state);
#endif
}

bool AudioWindow::UsesSkiaAudio() const { return SkiaView() != nullptr; }
AudioSkiaView *AudioWindow::SkiaView() const {
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	return skia_view.get();
#else
	return nullptr;
#endif
}

bool AudioWindow::IsSpectrum() const { return UsesSkiaAudio() && OPT_GET("Audio/Spectrum")->GetBool(); }

void AudioWindow::SetSpectrum(bool spectrum) {
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (skia_view) {
		waveform->CancelInteraction();
		OPT_SET("Audio/Spectrum")->SetBool(spectrum);
		skia_view->RefreshSettings();
		Refresh(session->Snapshot());
	}
#else
	static_cast<void>(spectrum);
#endif
}

AudioContentDataSnapshot const& AudioWindow::ContentData() const { return session->ContentSnapshot(); }

AudioSessionSnapshot const& AudioWindow::Snapshot() const { return session->Snapshot(); }

}
