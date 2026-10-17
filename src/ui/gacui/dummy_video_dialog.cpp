#include "dummy_video_dialog.h"
#include "localization.h"

#include "AegisubDummyVideo.h"
#include "AegisubColorSwatch.h"
#include "color_picker_dialog.h"
#include "numeric_spinner.h"
#include "options.h"
#include "video_provider_dummy.h"

#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <libaegisub/ass/time.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class DummyWindow final : public generated::DummyVideoWindow {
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
#define EXPOSE(name) using generated::DummyVideoWindow::name;
	EXPOSE(width)
	EXPOSE(height)
	EXPOSE(fps)
	EXPOSE(frames)
	EXPOSE(resolution)
	EXPOSE(resolutionItems) EXPOSE(color) EXPOSE(pattern) EXPOSE(duration)
		EXPOSE(accept) EXPOSE(cancel) EXPOSE(help)
#undef EXPOSE
};
struct Resolution {
	WString name;
	int width, height;
};
auto ResolutionPresets() {
	return std::array{
		Resolution{.name = Tr("640x480 (SD fullscreen)"), .width = 640, .height = 480},
		Resolution{.name = Tr("704x480 (SD anamorphic)"), .width = 704, .height = 480},
		Resolution{.name = Tr("640x360 (SD widescreen)"), .width = 640, .height = 360},
		Resolution{.name = Tr("704x396 (SD widescreen)"), .width = 704, .height = 396},
		Resolution{.name = Tr("640x352 (SD widescreen MOD16)"), .width = 640, .height = 352},
		Resolution{.name = Tr("704x400 (SD widescreen MOD16)"), .width = 704, .height = 400},
		Resolution{.name = Tr("1024x576 (SuperPAL widescreen)"), .width = 1024, .height = 576},
		Resolution{.name = Tr("1280x720 (HD 720p)"), .width = 1280, .height = 720},
		Resolution{.name = Tr("1920x1080 (FHD 1080p)"), .width = 1920, .height = 1080},
		Resolution{.name = Tr("2560x1440 (QHD 1440p)"), .width = 2560, .height = 1440},
		Resolution{.name = Tr("3840x2160 (4K UHD 2160p)"), .width = 3840, .height = 2160}};
}
WString Wide(std::string const& text) {
	return u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size())));
}
WString FrameRateText(double value) {
	std::array<char, 64> buffer{};
	auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value, std::chars_format::fixed);
	if (result.ec != std::errc{})
		return {};
	return Wide(std::string(buffer.data(), result.ptr));
}
}

DummyVideoDialog::DummyVideoDialog(std::function<void(std::optional<std::string>)> completed, std::function<void(std::exception_ptr)> report)
	: completed(std::move(completed)), report(std::move(report)), color(OPT_GET("Colour/Video Dummy/Last Colour")->GetColor()) {
	window = std::make_unique<DummyWindow>();
	BindLocalization(*static_cast<DummyWindow *>(window.get()));
	auto *layout = static_cast<DummyWindow *>(window.get());
	numbers = {layout->width, layout->height, layout->fps, layout->frames};
	color_swatch = layout->color;
	resolution = layout->resolution;
	pattern = layout->pattern;
	std::array names{"width", "height", "fps", "frames"};
	std::array seeds{static_cast<double>(OPT_GET("Video/Dummy/Last/Width")->GetInt()),
					 static_cast<double>(OPT_GET("Video/Dummy/Last/Height")->GetInt()), OPT_GET("Video/Dummy/FPS")->GetDouble(),
					 static_cast<double>(OPT_GET("Video/Dummy/Last/Length")->GetInt())};
	for (std::size_t i = 0; i < numbers.size(); ++i) {
		auto *field = numbers[i];
		ConfigureNumericSpinner(*field);
		field->SetMinimum(i == 2 ? 0.1 : i == 3 ? 2
												: 1);
		field->SetMaximum(i == 2 ? 1000 : i == 3 ? std::numeric_limits<int>::max()
												 : 10000);
		field->SetDecimalPlaces(i == 2 ? 6 : 0);
		field->SetStepValue(i == 2 ? 0.1 : 1);
		field->SetDefaultValue(seeds[i]);
		field->SetText(i == 2 ? FrameRateText(seeds[i]) : itow(static_cast<vint>(seeds[i])));
		controls.emplace(names[i], field->GetTextEditor());
		controls.emplace(std::string(names[i]) + "Up", field->GetIncreaseButton());
		controls.emplace(std::string(names[i]) + "Down", field->GetDecreaseButton());
		connections.Listen(field->TextChanged, [this](auto *, auto&) { if (!syncing) Refresh(); });
	}
	auto presets = ResolutionPresets();
	for (std::size_t i = 0; i < presets.size(); ++i) {
		layout->resolutionItems->GetItems().Add(Ptr(new list::TextItem(presets[i].name)));
		if (seeds[0] == presets[i].width && seeds[1] == presets[i].height)
			resolution->SetSelectedIndex(static_cast<vint>(i));
	}
	connections.Listen(resolution->SelectedIndexChanged, [this, presets](auto *, auto&) {
		auto index = resolution->GetSelectedIndex();
		if (index < 0 || std::cmp_greater_equal(index, presets.size()))
			return;
		syncing = true;
		numbers[0]->SetText(itow(presets[static_cast<std::size_t>(index)].width));
		numbers[1]->SetText(itow(presets[static_cast<std::size_t>(index)].height));
		syncing = false;
		Refresh();
	});
	pattern->SetSelected(OPT_GET("Video/Dummy/Pattern")->GetBool());
#define MAP(name) controls.emplace(#name, layout->name);
	MAP(resolution)
	controls.emplace("color", layout->color->GetButton());
	MAP(pattern)
	MAP(duration)
	MAP(accept)
	MAP(cancel)
	MAP(help)
#undef MAP
		connections.Listen(layout->color->GetButton()->Clicked, [this](auto *, auto&) { PickColor(); });
	connections.Listen(layout->accept->Clicked, [this](auto *, auto&) { Accept(); });
	connections.Listen(layout->cancel->Clicked, [this](auto *, auto&) { Cancel(); });
	connections.Listen(layout->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"http://docs.aegisub.org/3.2/Dummy_video/", nullptr, nullptr, SW_SHOWNORMAL); });
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->keyDown, [this](auto *, GuiKeyEventArgs& args) {
		if (args.handled || args.ctrl || args.alt || args.shift || args.osSuper)
			return;
		if (args.code == VKEY::KEY_ESCAPE || args.code == VKEY::KEY_RETURN) {
			args.handled = true;
			if (args.code == VKEY::KEY_ESCAPE)
				Cancel();
			else
				Accept();
		}
	});
	RefreshColor();
	Refresh();
	window->ForceCalculateSizeImmediately();
	static_cast<DummyWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
}

GuiControl *DummyVideoDialog::GetControl(std::string_view name) const {
	auto item = controls.find(name);
	return item == controls.end() ? nullptr : item->second;
}
void DummyVideoDialog::Refresh() {
	bool const valid = std::ranges::all_of(numbers, [](auto *field) { return field->GetValid(); });
	controls.at("accept")->SetEnabled(valid);
	auto fps = numbers[2]->GetParsedValue();
	auto frames = numbers[3]->GetParsedValue();
	if (!numbers[2]->GetValid() || !numbers[3]->GetValid()) {
		controls.at("duration")->SetText(Tr("Resulting duration: —"));
		return;
	}
	double const milliseconds = frames.Value() / fps.Value() * 1000.0;
	int const duration = static_cast<int>(std::min(milliseconds, static_cast<double>(std::numeric_limits<int>::max())));
	controls.at("duration")->SetText(Wide(FormatTr("Resulting duration: {}", agi::Time(duration).GetAssFormatted(true))));
}
void DummyVideoDialog::RefreshColor() {
	color_swatch->SetSwatchColor(Color(color.r, color.g, color.b));
}
void DummyVideoDialog::PickColor() {
	if (!open || closing || (color_dialog && color_dialog->IsOpen()))
		return;
	try {
		color_dialog = std::make_unique<ColorPickerDialog>(Tr("Select Color"), color, [this, weak = activation.GetLifetime()](std::optional<agi::Color> picked) {
			if (weak.expired())
				return;
			if (picked) {
				color = *picked;
				RefreshColor();
			}
			agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { color_dialog.reset(); });
		});
		color_dialog->SetAlphaEnabled(false);
		color_dialog->Show(*window);
	}
	catch (...) {
		if (report)
			report(std::current_exception());
	}
}
void DummyVideoDialog::Accept() {
	if (!open || closing || (color_dialog && color_dialog->IsOpen()) || !std::ranges::all_of(numbers, [](auto *field) { return field->GetValid(); }))
		return;
	try {
		auto const width = static_cast<int>(numbers[0]->GetParsedValue().Value());
		auto const height = static_cast<int>(numbers[1]->GetParsedValue().Value());
		auto const fps = numbers[2]->GetParsedValue().Value();
		auto const frames = static_cast<int>(numbers[3]->GetParsedValue().Value());
		bool const checkerboard = pattern->GetSelected();
		auto filename = DummyVideoProvider::MakeFilename(fps, frames, width, height, color, checkerboard);
		OPT_SET("Video/Dummy/FPS")->SetDouble(fps);
		OPT_SET("Video/Dummy/Last/Width")->SetInt(width);
		OPT_SET("Video/Dummy/Last/Height")->SetInt(height);
		OPT_SET("Video/Dummy/Last/Length")->SetInt(frames);
		OPT_SET("Colour/Video Dummy/Last Colour")->SetColor(color);
		OPT_SET("Video/Dummy/Pattern")->SetBool(checkerboard);
		result = std::move(filename);
		closing = true;
		window->Close();
	}
	catch (...) {
		if (report)
			report(std::current_exception());
	}
}
void DummyVideoDialog::Cancel() {
	if (!open || closing || (color_dialog && color_dialog->IsOpen()))
		return;
	result.reset();
	closing = true;
	window->Close();
}
void DummyVideoDialog::Show(GuiWindow& parent) {
	owner = &parent;
	owner_enabled = parent.GetEnabled();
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
			owner->SetEnabled(owner_enabled);
			if (previous_focus)
				owner->GetGraphicsHost()->SetFocus(previous_focus);
			pending = false;
			auto finish = std::move(completed);
			auto filename = std::move(result);
			if (finish)
				finish(std::move(filename));
		});
	});
	connections.Listen(window->WindowReadyToClose, [this](auto *, auto&) { if (pending && activation.IsActive()) owner->SetEnabled(false); });
	numbers[0]->GetTextEditor()->SetFocused();
}
DummyVideoDialog::~DummyVideoDialog() {
	activation.Deactivate();
	completed = {};
	color_dialog.reset();
	if (open)
		SendMessageW(windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle(), WM_CLOSE, 0, 0);
	if (pending)
		owner->SetEnabled(owner_enabled);
	connections.DisconnectAll();
}
}
