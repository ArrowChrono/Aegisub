#include "video_slider_keyframes.h"

#include "options.h"
#include "theme_palette.h"
#include "video_session.h"

#include <GacUI.Windows.h>
#include <libaegisub/signal.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace aegisub::gacui {
using namespace vl::presentation;
using namespace vl::presentation::compositions;
using namespace vl::presentation::controls;

class VideoSliderKeyframes::Impl {
	GuiScroll& slider;
	GuiPartialViewComposition *handle;
	GuiBoundsComposition *composition;
	vl::Ptr<elements::GuiDirect2DElement> element;
	Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
	ID2D1RenderTarget *brush_target = nullptr;
	agi::signal::Connection option_connection;
	std::vector<vl::Ptr<IGuiGraphicsEventHandler>> handlers;
	std::vector<int> frames;
	std::function<void(std::exception_ptr)> report_error;
	VideoSliderKeyframesSnapshot snapshot;
	bool loaded = false;

	void Invalidate() {
		++snapshot.content_revision;
		if (auto *host = composition->GetRelatedGraphicsHost())
			host->RequestRender();
	}
	void RefreshVisibility() {
		snapshot.visible = loaded && OPT_GET("Video/Slider/Show Keyframes")->GetBool();
		Invalidate();
	}
	void Draw(elements::GuiDirect2DElementEventArgs const& args) {
		if (!args.rt || args.bounds.Width() <= 0 || args.bounds.Height() <= 0)
			return;
		snapshot.bounds = args.bounds;
		snapshot.handle = handle->GetGlobalBounds();
		snapshot.handle_ratio = handle->GetWidthRatio();
		snapshot.painted_position = static_cast<int>(std::lround(snapshot.handle_ratio * slider.GetTotalSize()));
		float dpi_x = 96.0f, dpi_y = 96.0f;
		args.rt->GetDpi(&dpi_x, &dpi_y);
		snapshot.scale_x = dpi_x / 96.0;
		snapshot.scale_y = dpi_y / 96.0;
		snapshot.marker_pixels.clear();
		snapshot.pixel_top = static_cast<int>(std::ceil((args.bounds.y1 + 2) * snapshot.scale_y));
		snapshot.pixel_bottom = static_cast<int>(std::floor((args.bounds.y1 + args.bounds.Height() / 2 - 2) * snapshot.scale_y));
		auto const travel = std::max<vl::vint>(0, args.bounds.Width() - handle->GetCachedBounds().Width());
		auto const maximum = slider.GetTotalSize();
		if (snapshot.visible && maximum > 0 && travel > 0 && snapshot.pixel_bottom > snapshot.pixel_top) {
			if (brush_target != args.rt) {
				brush.Reset();
				auto const color = DarkPalette().video_keyframe;
				auto const result = args.rt->CreateSolidColorBrush(D2D1::ColorF(color.r, color.g, color.b), brush.GetAddressOf());
				if (FAILED(result))
					throw std::runtime_error("Could not create video slider keyframe brush");
				brush_target = args.rt;
			}
			auto const previous_antialias = args.rt->GetAntialiasMode();
			args.rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
			for (auto frame : frames) {
				if (frame < 0 || frame >= snapshot.frame_count)
					continue;
				// DarkSkin binds the frame/total double ratio to the partial-view
				// handle; its layout multiplies by travel before truncating. Keep
				// that operation order, including its half-thumb inset.
				auto const offset = static_cast<vl::vint>((static_cast<double>(frame) / maximum) * travel);
				auto const x = args.bounds.x1 + handle->GetCachedBounds().Width() / 2 + offset;
				auto const pixel = static_cast<int>(std::floor(x * snapshot.scale_x));
				if (!snapshot.marker_pixels.empty() && snapshot.marker_pixels.back() == pixel)
					continue;
				snapshot.marker_pixels.push_back(pixel);
				args.rt->FillRectangle(D2D1::RectF(static_cast<float>(pixel / snapshot.scale_x), static_cast<float>(snapshot.pixel_top / snapshot.scale_y),
												   static_cast<float>((pixel + 1) / snapshot.scale_x), static_cast<float>(snapshot.pixel_bottom / snapshot.scale_y)),
									   brush.Get());
			}
			args.rt->SetAntialiasMode(previous_antialias);
		}
		snapshot.drawn_revision = snapshot.content_revision;
		++snapshot.paint_count;
	}

	public:
	Impl(GuiScroll& slider, std::function<void(std::exception_ptr)> report_error)
		: slider(slider), handle(TryFindObjectByName<GuiPartialViewComposition>(slider.TypedControlTemplateObject(true), L"handle")),
		  composition(new GuiBoundsComposition), report_error(std::move(report_error)) {
		if (!handle || !handle->GetParent())
			throw std::runtime_error("Video slider template has no tracker handle");
		composition->SetAlignmentToParent(Margin(0, 0, 0, 0));
		composition->SetTransparentToMouse(true);
		element = vl::Ptr(elements::GuiDirect2DElement::Create());
		composition->SetOwnedElement(element);
		auto *parent = handle->GetParent();
		parent->InsertChild(parent->Children().IndexOf(handle), composition);
		handlers.push_back(element->BeforeRenderTargetChanged.AttachLambda([this](auto *, auto&) { brush.Reset(); brush_target = nullptr; }));
		handlers.push_back(element->Rendering.AttachLambda([this](auto *, elements::GuiDirect2DElementEventArgs& args) {
			try {
				Draw(args);
			}
			catch (...) {
				if (this->report_error)
					this->report_error(std::current_exception());
			}
		}));
		option_connection = OPT_SUB("Video/Slider/Show Keyframes", &Impl::RefreshVisibility, this);
	}
	~Impl() {
		option_connection.Disconnect();
		element->BeforeRenderTargetChanged.Detach(handlers[0]);
		element->Rendering.Detach(handlers[1]);
		composition->GetParent()->RemoveChild(composition);
		SafeDeleteComposition(composition);
	}
	void Update(VideoSessionSnapshot const& state) {
		if (snapshot.source_generation == state.source_generation && snapshot.keyframe_revision == state.keyframe_revision &&
			snapshot.frame_count == state.frame_count && loaded == state.loaded)
			return;
		snapshot.source_generation = state.source_generation;
		snapshot.keyframe_revision = state.keyframe_revision;
		snapshot.frame_count = state.frame_count;
		loaded = state.loaded;
		frames = state.summary.keyframes;
		RefreshVisibility();
	}
	[[nodiscard]] VideoSliderKeyframesSnapshot const& Snapshot() const { return snapshot; }
};
VideoSliderKeyframes::VideoSliderKeyframes(GuiScroll& slider, std::function<void(std::exception_ptr)> report_error)
	: impl(std::make_unique<Impl>(slider, std::move(report_error))) {}
VideoSliderKeyframes::~VideoSliderKeyframes() = default;
void VideoSliderKeyframes::Update(VideoSessionSnapshot const& state) { impl->Update(state); }
VideoSliderKeyframesSnapshot const& VideoSliderKeyframes::Snapshot() const { return impl->Snapshot(); }
}
