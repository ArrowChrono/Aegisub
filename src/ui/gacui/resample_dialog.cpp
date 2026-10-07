#include "resample_dialog.h"
#include "AegisubResample.h"
#include "ass_style.h"

#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <algorithm>
#include <charconv>
#include <limits>

namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class ResampleWindow final : public generated::ResampleWindow {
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
#define EXPOSE(name) using generated::ResampleWindow::name;
	EXPOSE(sourceX)
	EXPOSE(sourceY)
	EXPOSE(destX)
	EXPOSE(destY)
	EXPOSE(marginLeft)
	EXPOSE(marginRight) EXPOSE(marginTop) EXPOSE(marginBottom)
		EXPOSE(up0) EXPOSE(up1) EXPOSE(up2) EXPOSE(up3) EXPOSE(up4) EXPOSE(up5) EXPOSE(up6) EXPOSE(up7)
			EXPOSE(down0) EXPOSE(down1) EXPOSE(down2) EXPOSE(down3) EXPOSE(down4) EXPOSE(down5) EXPOSE(down6) EXPOSE(down7)
				EXPOSE(sourceMatrix) EXPOSE(destMatrix) EXPOSE(sourceMatrixItems) EXPOSE(destMatrixItems)
					EXPOSE(stretch) EXPOSE(addBorder) EXPOSE(removeBorder) EXPOSE(manual) EXPOSE(symmetrical)
						EXPOSE(fromScript) EXPOSE(fromVideo) EXPOSE(accept) EXPOSE(cancel) EXPOSE(help)
#undef EXPOSE
};
WString Wide(std::string const& text) { return u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size()))); }
std::string Utf8(WString const& text) {
	auto bytes = wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
std::optional<int> Number(GuiSinglelineTextBox *field, int minimum, int maximum) {
	auto value = Utf8(field->GetText());
	int number = 0;
	auto parsed = std::from_chars(value.data(), value.data() + value.size(), number);
	if (value.empty() || parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || number < minimum || number > maximum)
		return {};
	return number;
}
}

ResampleDialog::ResampleDialog(ResampleDialogReference reference, std::function<void(std::optional<ResampleSettings>)> completed)
	: reference(reference), completed(std::move(completed)) {
	InitializeResampleSettings(settings, reference);
	auto layout = std::make_unique<ResampleWindow>();
	numbers = {layout->sourceX, layout->sourceY, layout->destX, layout->destY, layout->marginLeft, layout->marginRight, layout->marginTop, layout->marginBottom};
	up = {layout->up0, layout->up1, layout->up2, layout->up3, layout->up4, layout->up5, layout->up6, layout->up7};
	down = {layout->down0, layout->down1, layout->down2, layout->down3, layout->down4, layout->down5, layout->down6, layout->down7};
	matrices = {layout->sourceMatrix, layout->destMatrix};
	modes = {layout->stretch, layout->addBorder, layout->removeBorder, layout->manual};
	symmetrical = layout->symmetrical;
#define MAP(name) controls.emplace(#name, layout->name);
	MAP(sourceX)
	MAP(sourceY)
	MAP(destX)
	MAP(destY)
	MAP(marginLeft) MAP(marginRight) MAP(marginTop) MAP(marginBottom)
		MAP(sourceMatrix) MAP(destMatrix) MAP(stretch) MAP(addBorder) MAP(removeBorder) MAP(manual) MAP(symmetrical)
			MAP(fromScript) MAP(fromVideo) MAP(accept) MAP(cancel) MAP(help)
#undef MAP
				for (std::size_t i = 0; i < numbers.size(); ++i) {
		controls.emplace("up" + std::to_string(i), up[i]);
		controls.emplace("down" + std::to_string(i), down[i]);
		numbers[i]->SetText(itow(i == 0 ? settings.source_x : i == 1 ? settings.source_y
														  : i == 2   ? settings.dest_x
														  : i == 3   ? settings.dest_y
																	 : settings.margin[i - 4]));
		Listen(numbers[i]->TextChanged, [this, i](auto *, auto&) {
			if (syncing)
				return;
			if (symmetrical->GetSelected() && (i == 4 || i == 6)) {
				syncing = true;
				numbers[i + 1]->SetText(numbers[i]->GetText());
				syncing = false;
			}
			Refresh();
		});
		Listen(up[i]->Clicked, [this, i](auto *, auto&) { Step(i, 1); });
		Listen(down[i]->Clicked, [this, i](auto *, auto&) { Step(i, -1); });
		Listen(numbers[i]->GetFocusableComposition()->GetEventReceiver()->keyDown, [this, i](auto *, GuiKeyEventArgs& args) {
			if (args.ctrl || args.alt || args.shift || args.osSuper)
				return;
			if (args.code == VKEY::KEY_UP || args.code == VKEY::KEY_DOWN) {
				args.handled = true;
				Step(i, args.code == VKEY::KEY_UP ? 1 : -1);
			}
		});
	}
	std::array<GuiTextList *, 2> lists{layout->sourceMatrixItems, layout->destMatrixItems};
	for (std::size_t i = 0; i < lists.size(); ++i) {
		for (auto const& name : MatrixNames())
			lists[i]->GetItems().Add(Ptr(new list::TextItem(Wide(name))));
		matrices[i]->SetSelectedIndex(static_cast<int>(i == 0 ? settings.source_matrix : settings.dest_matrix));
		Listen(matrices[i]->SelectedIndexChanged, [this](auto *, auto&) { if (!syncing) Refresh(); });
	}
	modes[0]->SetSelected(true);
	for (std::size_t i = 0; i < modes.size(); ++i) {
		modes[i]->SetAutoSelection(false);
		Listen(modes[i]->Clicked, [this, i](auto *, auto&) {
			if (syncing)
				return;
			syncing = true;
			for (std::size_t j = 0; j < modes.size(); ++j)
				modes[j]->SetSelected(i == j);
			settings.ar_mode = static_cast<ResampleARMode>(i);
			syncing = false;
			Refresh();
		});
	}
	symmetrical->SetSelected(true);
	Listen(symmetrical->SelectedChanged, [this](auto *, auto&) {
		if (syncing)
			return;
		if (symmetrical->GetSelected()) {
			syncing = true;
			numbers[5]->SetText(numbers[4]->GetText());
			numbers[7]->SetText(numbers[6]->GetText());
			syncing = false;
		}
		Refresh();
	});
	Listen(layout->fromScript->Clicked, [this](auto *, auto&) { SourceFromScript(); });
	Listen(layout->fromVideo->Clicked, [this](auto *, auto&) { DestinationFromVideo(); });
	Listen(layout->accept->Clicked, [this](auto *, auto&) { Accept(); });
	Listen(layout->cancel->Clicked, [this](auto *, auto&) { Cancel(); });
	Listen(layout->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"http://docs.aegisub.org/3.2/Resample_resolution/", nullptr, nullptr, SW_SHOWNORMAL); });
	window = std::move(layout);
	Listen(window->GetBoundsComposition()->GetEventReceiver()->keyDown, [this](auto *, GuiKeyEventArgs& args) {
		if (args.ctrl || args.alt || args.shift || args.osSuper || args.handled)
			return;
		if (args.code == VKEY::KEY_ESCAPE) {
			args.handled = true;
			Cancel();
		}
		else if (args.code == VKEY::KEY_RETURN) {
			args.handled = true;
			Accept();
		}
	});
	Refresh();
	window->ForceCalculateSizeImmediately();
	static_cast<ResampleWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
}

bool ResampleDialog::ReadNumbers() {
	std::array<int, 8> values{};
	for (std::size_t i = 0; i < values.size(); ++i) {
		auto value = Number(numbers[i], i < 4 ? 1 : AssStyle::MinMargin, i < 4 ? std::numeric_limits<int>::max() : AssStyle::MaxMargin);
		if (!value)
			return false;
		values[i] = *value;
	}
	settings.source_x = values[0];
	settings.source_y = values[1];
	settings.dest_x = values[2];
	settings.dest_y = values[3];
	for (std::size_t i = 0; i < 4; ++i)
		settings.margin[i] = values[i + 4];
	settings.source_matrix = static_cast<YCbCrMatrix>(matrices[0]->GetSelectedIndex());
	settings.dest_matrix = static_cast<YCbCrMatrix>(matrices[1]->GetSelectedIndex());
	return true;
}
void ResampleDialog::Refresh() {
	bool const valid = ReadNumbers();
	controls.at("accept")->SetEnabled(valid);
	auto state = BuildResampleDialogButtonState(reference, settings, symmetrical->GetSelected());
	controls.at("fromScript")->SetEnabled(state.from_script_enabled);
	controls.at("fromVideo")->SetEnabled(state.from_video_enabled);
	for (auto *mode : modes)
		mode->SetEnabled(state.ar_mode_enabled);
	symmetrical->SetEnabled(state.symmetrical_enabled);
	std::array enabled{state.margin_left_enabled, state.margin_right_enabled, state.margin_top_enabled, state.margin_bottom_enabled};
	for (std::size_t i = 0; i < enabled.size(); ++i) {
		numbers[i + 4]->SetEnabled(enabled[i]);
		up[i + 4]->SetEnabled(enabled[i]);
		down[i + 4]->SetEnabled(enabled[i]);
	}
}
void ResampleDialog::Step(std::size_t index, int direction) {
	if (!numbers[index]->GetEnabled())
		return;
	int const minimum = index < 4 ? 1 : AssStyle::MinMargin;
	int const maximum = index < 4 ? std::numeric_limits<int>::max() : AssStyle::MaxMargin;
	auto value = Number(numbers[index], minimum, maximum);
	if (!value)
		return;
	auto stepped = std::clamp(static_cast<std::int64_t>(*value) + direction, static_cast<std::int64_t>(minimum), static_cast<std::int64_t>(maximum));
	numbers[index]->SetText(itow(static_cast<int>(stepped)));
}
void ResampleDialog::SourceFromScript() {
	syncing = true;
	numbers[0]->SetText(itow(reference.script_w));
	numbers[1]->SetText(itow(reference.script_h));
	matrices[0]->SetSelectedIndex(static_cast<int>(reference.script_matrix));
	syncing = false;
	Refresh();
}
void ResampleDialog::DestinationFromVideo() {
	if (!reference.has_video)
		return;
	syncing = true;
	numbers[2]->SetText(itow(reference.video_w));
	numbers[3]->SetText(itow(reference.video_h));
	matrices[1]->SetSelectedIndex(static_cast<int>(reference.video_matrix));
	syncing = false;
	Refresh();
}
void ResampleDialog::Accept() {
	if (!open || closing || !ReadNumbers())
		return;
	result = settings;
	closing = true;
	window->Close();
}
void ResampleDialog::Cancel() {
	if (!open || closing)
		return;
	result.reset();
	closing = true;
	window->Close();
}
void ResampleDialog::Show(GuiWindow& parent) {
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
				finish(result);
		});
	});
	numbers[0]->SetFocused();
}
ResampleDialog::~ResampleDialog() {
	activation.Deactivate();
	completed = {};
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	for (auto& detach : disconnect)
		detach();
}
}
