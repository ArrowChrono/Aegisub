#include "audio_spectrum_options.h"
#include "localization.h"

#include "options.h"
#include "ui_dispatch.h"

#include <GacUI.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

constexpr std::array OptionNames{
	"Audio/Renderer/Spectrum/Input Format",
	"Audio/Renderer/Spectrum/Mono Mix Mode",
	"Audio/Renderer/Spectrum/Computation Mode",
	"Audio/Renderer/Spectrum/FreqCurve"};
}

class AudioSpectrumOptions::Impl final {
	agi::ui::UiActivationScope activation;
	std::function<void(std::exception_ptr)> report_error;
	std::unique_ptr<GuiToolstripMenu> menu;
	std::array<GuiToolstripButton *, 4> groups{};
	std::array<std::vector<GuiToolstripButton *>, 4> choices;
	std::vector<std::function<void()>> disconnect;

	void AddGroup(int group, char const *name, std::initializer_list<vl::WString> labels) {
		auto *button = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
		button->SetText(Tr(name));
		button->CreateToolstripSubMenu({});
		menu->GetToolstripItems().Add(button);
		groups[group] = button;
		int value = 0;
		for (auto const& label : labels) {
			auto *choice = new GuiToolstripButton(theme::ThemeName::MenuItemButton);
			choice->SetText(label);
			choice->SetAutoSelection(false);
			button->GetToolstripSubMenu()->GetToolstripItems().Add(choice);
			choices[group].push_back(choice);
			auto clicked = choice->Clicked.AttachLambda([this, group, value](GuiGraphicsComposition *, GuiEventArgs&) {
				// Like wx CallAfter, change analysis configuration after the native
				// menu transaction. Retiring the host cancels pending option writes.
				agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this, group, value] {
					try {
						OPT_SET(OptionNames[group])->SetInt(value);
					}
					catch (...) {
						report_error(std::current_exception());
					}
				});
			});
			disconnect.emplace_back([choice, clicked] { choice->Clicked.Detach(clicked); });
			++value;
		}
	}

	public:
	Impl(GuiWindow& owner, std::function<void(std::exception_ptr)> report_error)
		: report_error(std::move(report_error)), menu(std::make_unique<GuiToolstripMenu>(theme::ThemeName::Menu, &owner)) {
		AddGroup(0, N_("Input format"), {Tr("s16 mono"), L"float32"});
		AddGroup(1, N_("Mono mix method"), {Tr("Time-domain downmix"), Tr("Strongest channel per frequency bin"), Tr("Average channel energy per frequency bin")});
		AddGroup(2, N_("Spectrum computation mode"), {Tr("Legacy linear"), Tr("Frequency curve")});
		AddGroup(3, N_("Spectrum frequency mapping"), {Tr("Linear"), Tr("Extended"), Tr("Medium"), Tr("Compressed"), Tr("Logarithmic")});
	}

	~Impl() {
		activation.Deactivate();
		menu->Hide();
		for (auto const& detach : disconnect)
			detach();
	}

	void Show(GuiControl *anchor) {
		std::array<std::int64_t, 4> values{};
		for (std::size_t group = 0; group < groups.size(); ++group)
			values[group] = std::clamp<std::int64_t>(OPT_GET(OptionNames[group])->GetInt(), 0, static_cast<std::int64_t>(choices[group].size()) - 1);
		// s16 is already a mono downmix; do not overwrite the saved float mode.
		if (values[0] == 0)
			values[1] = 0;
		for (std::size_t group = 0; group < groups.size(); ++group)
			for (std::size_t value = 0; value < choices[group].size(); ++value) {
				choices[group][value]->SetSelected(std::cmp_equal(value, values[group]));
				choices[group][value]->SetEnabled(group != 1 || value == 0 || values[0] == 1);
			}
		groups[3]->SetEnabled(values[2] == 1);
		menu->ShowPopup(anchor, true);
	}
};

AudioSpectrumOptions::AudioSpectrumOptions(GuiWindow& owner, std::function<void(std::exception_ptr)> report_error)
	: impl(std::make_unique<Impl>(owner, std::move(report_error))) {}
AudioSpectrumOptions::~AudioSpectrumOptions() = default;
void AudioSpectrumOptions::Show(GuiControl *anchor) { impl->Show(anchor); }

}
