#include "video_color_zoom.h"
#include "translation_service.h"

#include "ass_compat.h"
#include "video_color_pick.h"
#include "video_frame.h"

#include <GacUI.Windows.h>
#include <GacUI.h>

#include <wrl/client.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace aegisub::gacui {

using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::compositions;
using namespace vl::presentation::controls;
using namespace vl::presentation::elements;

namespace {

// wx's magnifier geometry: seventeen squared source pixels at eight device
// independent pixels a side, floating clear of the pointer.
constexpr vint ZoomRadius = 8;
constexpr vint ZoomExtent = 2 * ZoomRadius + 1;
constexpr vint ZoomCell = 8;
constexpr vint ZoomGridSize = ZoomExtent * ZoomCell;
constexpr vint ZoomOffset = 24;
constexpr vint ZoomMargin = 2;
constexpr vint ZoomBadgeHeight = 16;
// Both colours and the playback note are reserved so a changing pixel never
// resizes a window that is being moved under the pointer.
constexpr vint ZoomBadgeWidth = 200;
// Where the magnifier waits between pointers. One screen edge is not far enough:
// a second monitor at a negative origin would show it.
constexpr vint ZoomParked = -32000;

WString ToGac(std::string const& text) {
	return u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size())));
}

INativeScreen *ScreenAt(NativePoint point) {
	auto *service = GetCurrentController()->ScreenService();
	for (auto index = 0; index < service->GetScreenCount(); ++index) {
		auto *screen = service->GetScreen(index);
		auto const bounds = screen->GetBounds();
		if (point.x >= bounds.x1 && point.x < bounds.x2 && point.y >= bounds.y1 && point.y < bounds.y2)
			return screen;
	}
	return nullptr;
}

}

class VideoColorZoom::Impl {
	std::function<void(std::exception_ptr)> report_error;
	std::unique_ptr<GuiWindow> window;
	Ptr<GuiDirect2DElement> element;
	GuiLabel *badge = nullptr;
	std::shared_ptr<VideoFrame> frame;
	std::vector<agi::Color> grid;
	std::optional<agi::Color> picked;
	std::string badge_text;
	bool frozen = false;
	std::vector<std::function<void()>> disconnect;

	void Draw(GuiDirect2DElementEventArgs& args) {
		auto *target = args.rt;
		if (!target || args.bounds.Width() <= 0 || args.bounds.Height() <= 0)
			return;
		Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
		if (FAILED(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::Black), &brush)) || !brush)
			throw std::runtime_error("Could not create the color pick magnifier brush");
		// The dark ground is what keeps the white badge readable over any content.
		brush->SetColor(D2D1::ColorF(0, 0, 0));
		target->FillRectangle(D2D1::RectF(static_cast<float>(args.bounds.x1), static_cast<float>(args.bounds.y1),
										  static_cast<float>(args.bounds.x2), static_cast<float>(args.bounds.y2)),
							  brush.Get());
		if (grid.empty())
			return;
		// Columns stretch to the full width so a badge-widened window shows colour
		// everywhere instead of a dead strip beside the grid; rows stay at the cell
		// size, which keeps the pixels square in the direction that matters.
		auto const cell_width = static_cast<double>(args.bounds.x2 - args.bounds.x1) / ZoomExtent;
		auto const column = [left = args.bounds.x1, cell_width](vint index) {
			return left + static_cast<vint>(index * cell_width + 0.5);
		};
		for (auto row = 0; row < ZoomExtent; ++row) {
			auto const top = args.bounds.y1 + row * ZoomCell;
			for (auto column_index = 0; column_index < ZoomExtent; ++column_index) {
				auto const& color = grid[static_cast<std::size_t>(row) * ZoomExtent + static_cast<std::size_t>(column_index)];
				brush->SetColor(D2D1::ColorF(color.r / 255.0f, color.g / 255.0f, color.b / 255.0f));
				target->FillRectangle(D2D1::RectF(static_cast<float>(column(column_index)), static_cast<float>(top),
												  static_cast<float>(column(column_index + 1)), static_cast<float>(top + ZoomCell)),
									  brush.Get());
			}
		}
		// Ring the centre cell white outside and black inside, so it reads on any
		// content and names the pixel the badge reports.
		auto const centre_left = column(ZoomRadius);
		auto const centre_top = args.bounds.y1 + ZoomRadius * ZoomCell;
		auto const centre_right = column(ZoomRadius + 1);
		auto ring = [&](float inset, D2D1::ColorF const& color) {
			brush->SetColor(color);
			target->DrawRectangle(D2D1::RectF(static_cast<float>(centre_left - inset), static_cast<float>(centre_top - inset),
											  static_cast<float>(centre_right + inset), static_cast<float>(centre_top + ZoomCell + inset)),
								  brush.Get(), 1.0f);
		};
		ring(2.0f, D2D1::ColorF(1, 1, 1));
		ring(1.0f, D2D1::ColorF(0, 0, 0));
	}

	void EnsureWindow() {
		if (window)
			return;
		window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		// A tool window, not a document: no title, no task bar entry, nothing to
		// activate, and it stays above the video it describes.
		window->SetBorder(false);
		window->SetTitleBar(false);
		window->SetShowInTaskBar(false);
		window->SetMinimizedBox(false);
		window->SetMaximizedBox(false);
		window->SetSizeBox(false);
		window->SetIconVisible(false);
		window->SetTopMost(true);
		auto *pane = new GuiCustomControl(theme::ThemeName::CustomControl);
		pane->GetBoundsComposition()->SetAlignmentToParent(Margin(ZoomMargin, ZoomMargin, ZoomMargin, ZoomMargin + ZoomBadgeHeight + ZoomMargin));
		pane->GetBoundsComposition()->SetPreferredMinSize(Size(ZoomGridSize, ZoomGridSize));
		element = Ptr(GuiDirect2DElement::Create());
		auto render = element->Rendering.AttachLambda([this](GuiGraphicsComposition *, GuiDirect2DElementEventArgs& args) {
			try {
				Draw(args);
			}
			catch (...) {
				if (report_error)
					report_error(std::current_exception());
			}
		});
		disconnect.emplace_back([this, render] { element->Rendering.Detach(render); });
		pane->GetBoundsComposition()->SetOwnedElement(element);
		badge = new GuiLabel(theme::ThemeName::Label);
		badge->GetBoundsComposition()->SetAlignmentToParent(Margin(ZoomMargin, -1, ZoomMargin, ZoomMargin));
		badge->GetBoundsComposition()->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
		badge->GetBoundsComposition()->SetPreferredMinSize(Size(ZoomBadgeWidth, ZoomBadgeHeight));
		auto font = GetCurrentController()->ResourceService()->GetDefaultFont();
		font.fontFamily = L"Consolas";
		font.size = std::max<vint>(6, font.size - 2);
		badge->SetFont(font);
		badge->SetTextColor(Color(255, 255, 255));
		window->AddChild(pane);
		window->AddChild(badge);
		window->SetClientSize(Size(std::max(ZoomGridSize, ZoomBadgeWidth) + 2 * ZoomMargin, ZoomGridSize + ZoomBadgeHeight + 3 * ZoomMargin));
	}

	public:
	explicit Impl(std::function<void(std::exception_ptr)> report_error)
		: report_error(std::move(report_error)) {}

	~Impl() {
		for (auto const& detach : disconnect)
			detach();
		window.reset();
	}

	void SetFrame(std::shared_ptr<VideoFrame> next) { frame = std::move(next); }

	void ShowAt(VideoColorZoomTarget const& target, bool next_frozen) {
		EnsureWindow();
		frozen = next_frozen;
		grid.clear();
		picked.reset();
		if (frame && !frame->data.empty()) {
			grid = color_pick::ExtractZoomRegion(*frame, target.x, target.y, ZoomRadius);
			auto const pick = color_pick::PickColor(*frame, target.x, target.y, {});
			if (pick.pixels)
				picked = pick.color;
		}
		badge_text.clear();
		if (!grid.empty()) {
			badge_text = AssCompat::FormatOverrideColor(grid[static_cast<std::size_t>(ZoomRadius) * ZoomExtent + ZoomRadius]);
			if (picked)
				badge_text += " -> " + AssCompat::FormatOverrideColor(*picked);
			if (frozen)
				badge_text += _(" (frozen)");
		}
		badge->SetText(ToGac(badge_text));
		auto *native = window->GetNativeWindow();
		if (!native || !native->IsVisible()) {
			// The keyboard stays with the video pane: Escape still cancels the pick
			// and the sampling click still lands on the canvas.
			window->SetEnabledActivate(false);
			window->ShowDeactivated();
			native = window->GetNativeWindow();
		}
		if (!native)
			return;
		auto const bounds = native->GetBounds();
		auto const width = bounds.Width().value;
		auto const height = bounds.Height().value;
		auto position = NativePoint(target.screen_x + ZoomOffset, target.screen_y + ZoomOffset);
		if (auto *screen = ScreenAt(NativePoint(target.screen_x, target.screen_y))) {
			auto const area = screen->GetClientBounds();
			if (position.x.value + width > area.x2.value)
				position.x = target.screen_x - ZoomOffset - width;
			if (position.y.value + height > area.y2.value)
				position.y = target.screen_y - ZoomOffset - height;
			position.x = std::clamp(position.x.value, area.x1.value, std::max(area.x1.value, area.x2.value - width));
			position.y = std::clamp(position.y.value, area.y1.value, std::max(area.y1.value, area.y2.value - height));
		}
		if (window->GetLocation() != position)
			window->SetLocation(position);
		window->GetGraphicsHost()->RequestRender();
	}

	void Hide() {
		if (!window)
			return;
		// Nothing is left to draw, so a screenshot or a probe of the grid reads the
		// same way the screen does.
		grid.clear();
		picked.reset();
		badge_text.clear();
		badge->SetText(WString());
		// The native window cannot be hidden and reopened: the framework's Hide is a
		// posted WM_CLOSE, and a closed window never gets another native window. Park
		// it beyond every monitor instead, which takes effect on the spot.
		window->SetLocation(NativePoint(ZoomParked, ZoomParked));
	}

	[[nodiscard]] GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] std::string const& BadgeText() const { return badge_text; }
	[[nodiscard]] std::vector<agi::Color> const& Grid() const { return grid; }
};

VideoColorZoom::VideoColorZoom(std::function<void(std::exception_ptr)> report_error)
	: impl(std::make_unique<Impl>(std::move(report_error))) {}

VideoColorZoom::~VideoColorZoom() = default;

void VideoColorZoom::SetFrame(std::shared_ptr<VideoFrame> frame) { impl->SetFrame(std::move(frame)); }

void VideoColorZoom::ShowAt(VideoColorZoomTarget const& target, bool frozen) { impl->ShowAt(target, frozen); }

void VideoColorZoom::Hide() { impl->Hide(); }

GuiWindow *VideoColorZoom::GetWindow() const { return impl->GetWindow(); }

std::string VideoColorZoom::DebugBadgeText() const { return impl->BadgeText(); }

std::vector<agi::Color> const& VideoColorZoom::DebugGrid() const { return impl->Grid(); }

}
