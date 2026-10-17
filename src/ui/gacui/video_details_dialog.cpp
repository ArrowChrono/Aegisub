#include "video_details_dialog.h"
#include "localization.h"
#include "translation_service.h"
#include "subtitle_fps_choice.h"
#include <libaegisub/format.h>
#include "AegisubVideoDetails.h"

#include <GacUI.Windows.h>
#undef GetMessage
#include <libaegisub/ass/time.h>
#include <libaegisub/math_utils.h>
#include <string>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

class DetailsWindow final : public generated::VideoDetailsWindow {
	public:
	using generated::VideoDetailsWindow::accept;
	[[nodiscard]] std::array<GuiLabel *, 11> Labels() const { return {label0, label1, label2, label3, label4, label5, label6, label7, label8, label9, label10}; }
	[[nodiscard]] std::array<GuiSinglelineTextBox *, 11> Values() const { return {value0, value1, value2, value3, value4, value5, value6, value7, value8, value9, value10}; }
	void HideOptional(std::size_t index) {
		auto labelCells = std::array{labelCell0, labelCell1, labelCell2, labelCell3, labelCell4, labelCell5, labelCell6, labelCell7, labelCell8, labelCell9, labelCell10};
		auto valueCells = std::array{valueCell0, valueCell1, valueCell2, valueCell3, valueCell4, valueCell5, valueCell6, valueCell7, valueCell8, valueCell9, valueCell10};
		labelCells.at(index)->SetVisible(false);
		valueCells.at(index)->SetVisible(false);
		fields->SetRowOption(static_cast<vl::vint>(index), GuiCellOption::AbsoluteOption(0));
	}
};

vl::WString ToWide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}
std::string FormatColor(SourceFrameColorMetadata const& color) {
	auto known = [](std::string const& value) { return value.empty() ? _("Unknown") : value; };
	auto range = color.range == SourceFrameColorRange::Limited ? _("Limited") : color.range == SourceFrameColorRange::Full ? _("Full")
																														   : _("Unknown");
	return "matrix=" + known(color.matrix) + ",primaries=" + known(color.primaries) + ",transfer=" + known(color.transfer) + ",range=" + range;
}
}

VideoDetailsDialog::VideoDetailsDialog(VideoSessionSnapshot const& state, VideoSessionDetails const& details) {
	auto layout = std::make_unique<DetailsWindow>();
	BindLocalization(*layout);
	labels = layout->Labels();
	values = layout->Values();
	accept = layout->accept;
	auto [ar_width, ar_height] = agi::util::reduce_ratio(state.width, state.height);
	std::array<std::string, 11> text{
		std::string{}, FormatVideoFpsDescription(details.fps), std::to_string(state.width) + "x" + std::to_string(state.height) + " (" + std::to_string(ar_width) + ":" + std::to_string(ar_height) + ")", agi::format(_n("1 frame", "%d frames (%s)", state.frame_count).c_str(), state.frame_count, agi::Time(details.fps.TimeAtFrame(state.frame_count - 1)).GetAssFormatted(true)), state.decoder_name, SourceFrameOutputModeName(details.output_mode), details.native_format.empty() ? _("Unavailable") : details.native_format, FormatColor(details.render_color), FormatColor(details.source_color), details.source_matrix + " -> " + details.render_matrix, details.warning};
	values[0]->LoadTextAndClearUndoRedo(vl::WString(state.path.wstring().c_str()));
	for (std::size_t index = 1; index < text.size(); ++index)
		values[index]->LoadTextAndClearUndoRedo(ToWide(text[index]));
	if (details.source_matrix == details.render_matrix)
		layout->HideOptional(9);
	if (details.warning.empty())
		layout->HideOptional(10);
	window = std::move(layout);
	auto *bounds = window->GetBoundsComposition();
	bounds->SetPreferredMinSize(Size(650, 0));
	bounds->ForceCalculateSizeImmediately();
	window->SetClientSize(bounds->GetCachedMinSize());
	Listen(accept->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Accept(); });
	Listen(bounds->GetEventReceiver()->previewKey, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
		if (!args.ctrl && !args.shift && !args.alt && !args.osSuper && (args.code == VKEY::KEY_ESCAPE || args.code == VKEY::KEY_RETURN)) {
			args.handled = true;
			Accept();
		}
	});
}

VideoDetailsDialog::~VideoDetailsDialog() {
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	for (auto& detach : disconnect)
		detach();
}

void VideoDetailsDialog::Show(GuiWindow& owner) {
	open = true;
	auto owner_bounds = owner.GetNativeWindow()->GetBounds();
	auto size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(owner_bounds.Left() + (owner_bounds.Width() - size.x) / 2, owner_bounds.Top() + (owner_bounds.Height() - size.y) / 2));
	window->ShowModal(&owner, [this] { open = false; });
	accept->SetFocused();
}

void VideoDetailsDialog::Accept() {
	if (!open || closing)
		return;
	closing = true;
	window->Close();
}
}
