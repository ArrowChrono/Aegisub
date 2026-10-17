#include "align_to_video_dialog.h"
#include "localization.h"

#include "AegisubAlignToVideo.h"
#include "AegisubColorSwatch.h"
#include "AegisubIntegerSpinner.h"
#include "color_picker_dialog.h"
#include "event_connections.h"
#include "numeric_spinner.h"
#include "options.h"
#include "scenechange_progress_dialog.h"
#include "ui_services.h"
#include "video_frame.h"

#include <GacUI.Windows.h>
#undef GetMessage
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace vl::presentation::elements;
class AlignWindow final : public generated::AlignToVideoWindow {
	public:
	using generated::AlignToVideoWindow::accept;
	using generated::AlignToVideoWindow::cancel;
	using generated::AlignToVideoWindow::color;
	using generated::AlignToVideoWindow::detectFade;
	using generated::AlignToVideoWindow::imageBounds;
	using generated::AlignToVideoWindow::previewSite;
	using generated::AlignToVideoWindow::roundFadeTimes;
	using generated::AlignToVideoWindow::tolerance;
	using generated::AlignToVideoWindow::x;
	using generated::AlignToVideoWindow::y;
};
Ptr<INativeImage> PreviewImage(VideoFrame const& frame) {
	auto limit = static_cast<std::size_t>(std::numeric_limits<int>::max());
	if (!frame.width || !frame.height || frame.width > limit || frame.height > limit ||
		frame.width > std::numeric_limits<std::size_t>::max() / 4 || frame.pitch < frame.width * 4 ||
		frame.height > frame.data.size() / frame.pitch)
		throw std::invalid_argument(_("Could not retrieve a BGRA preview frame for key-point alignment."));
	BITMAPINFO info{};
	info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
	info.bmiHeader.biWidth = static_cast<LONG>(frame.width);
	info.bmiHeader.biHeight = -static_cast<LONG>(frame.height);
	info.bmiHeader.biPlanes = 1;
	info.bmiHeader.biBitCount = 32;
	info.bmiHeader.biCompression = BI_RGB;
	void *pixels = nullptr;
	auto bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
	if (!bitmap)
		throw std::runtime_error(_("Could not create the key-point preview bitmap."));
	for (std::size_t y = 0; y < frame.height; ++y) {
		auto row = frame.flipped ? frame.height - y - 1 : y;
		auto *destination = static_cast<unsigned char *>(pixels) + y * frame.width * 4;
		std::memcpy(destination, frame.data.data() + row * frame.pitch, frame.width * 4);
		for (std::size_t x = 0; x < frame.width; ++x)
			destination[x * 4 + 3] = 255;
	}
	Ptr<INativeImage> image;
	try {
		image = windows::CreateImageFromHBITMAP(bitmap);
	}
	catch (...) {
		DeleteObject(bitmap);
		throw;
	}
	DeleteObject(bitmap);
	if (!image)
		throw std::runtime_error(_("Could not load the key-point preview bitmap."));
	return image;
}
}
class AlignToVideoDialog::Impl {
	public:
	std::shared_ptr<VideoFrame> frame;
	std::unique_ptr<AlignWindow> window;
	std::unique_ptr<ColorPickerDialog> color_dialog;
	std::unique_ptr<SceneChangeProgressDialog> scan_progress;
	std::shared_ptr<agi::NotificationSink> notifications;
	Ptr<INativeImage> native_image;
	Ptr<GuiImageFrameElement> image;
	std::array<generated::NumericSpinner *, 3> numbers{};
	std::map<std::string, GuiControl *, std::less<>> controls;
	std::function<bool(AlignToVideoParameters const&)> accept;
	std::function<void()> closed;
	std::function<void(std::exception_ptr)> report;
	EventConnections connections;
	agi::ui::UiActivationScope activation;
	GuiWindow *owner = nullptr;
	GuiGraphicsComposition *previous_focus = nullptr;
	agi::Color color{255, 255, 255};
	Rect image_rect;
	bool open = false, pending = false, closing = false, syncing = false, dragging = false;
	bool owner_enabled = true;

	Impl(std::shared_ptr<VideoFrame> preview, std::function<bool(AlignToVideoParameters const&)> accept,
		 std::function<void()> closed, std::function<void(std::exception_ptr)> report)
		: frame(std::move(preview)), accept(std::move(accept)), closed(std::move(closed)), report(std::move(report)) {
		if (!frame)
			throw std::invalid_argument(_("No preview frame is available for key-point alignment."));
		native_image = PreviewImage(*frame);
		window = std::make_unique<AlignWindow>();
		BindLocalization(*window);
		notifications = CreateNotificationSink(*window, activation.GetLifetime());
		numbers = {window->x, window->y, window->tolerance};
		std::array names{"x", "y", "tolerance"};
		std::array maximums{static_cast<int>(frame->width) - 1, static_cast<int>(frame->height) - 1, 255};
		for (std::size_t i = 0; i < numbers.size(); ++i) {
			auto *field = numbers[i];
			ConfigureNumericSpinner(*field);
			field->SetMinimum(0);
			field->SetMaximum(maximums[i]);
			field->SetDecimalPlaces(0);
			field->SetStepValue(1);
			auto seed = i == 2 ? OPT_GET("Tool/Align to Video/Tolerance")->GetInt() : 0;
			field->SetDefaultValue(static_cast<double>(seed));
			field->SetText(itow(static_cast<vint>(seed)));
			controls.emplace(names[i], field->GetTextEditor());
			controls.emplace(std::string(names[i]) + "Up", field->GetIncreaseButton());
			controls.emplace(std::string(names[i]) + "Down", field->GetDecreaseButton());
			connections.Listen(field->TextChanged, [this, i](auto *, auto&) {
				if (syncing)
					return;
				if (i < 2 && numbers[0]->GetValid() && numbers[1]->GetValid())
					Sample(static_cast<int>(numbers[0]->GetParsedValue().Value()), static_cast<int>(numbers[1]->GetParsedValue().Value()));
				Refresh();
			});
		}
		window->detectFade->SetSelected(OPT_GET("Tool/Align to Video/Detect Fade")->GetBool());
		window->roundFadeTimes->SetSelected(OPT_GET("Tool/Align to Video/Round Fade Times")->GetBool());
		controls.emplace("color", window->color->GetButton());
		controls.emplace("detectFade", window->detectFade);
		controls.emplace("roundFadeTimes", window->roundFadeTimes);
		controls.emplace("accept", window->accept);
		controls.emplace("cancel", window->cancel);
		image = Ptr(GuiImageFrameElement::Create());
		image->SetImage(native_image);
		image->SetStretch(true);
		window->imageBounds->SetOwnedElement(image);
		connections.Listen(window->previewSite->CachedBoundsChanged, [this](auto *, auto&) { FitPreview(); });
		connections.Listen(window->detectFade->SelectedChanged, [this](auto *, auto&) { Refresh(); });
		connections.Listen(window->color->GetButton()->Clicked, [this](auto *, auto&) { PickColor(); });
		connections.Listen(window->accept->Clicked, [this](auto *, auto&) { Accept(); });
		connections.Listen(window->cancel->Clicked, [this](auto *, auto&) { Close(); });
		connections.Listen(window->WindowClosing, [this](auto *, GuiRequestEventArgs& args) {
			if (activation.IsActive() && (window->GetScanning() || (color_dialog && color_dialog->IsOpen())))
				args.cancel = true;
		});
		auto *receiver = window->previewSite->GetEventReceiver();
		connections.Listen(receiver->mouseDown, [this](auto *, GuiMouseEventArgs& args) {
			if (args.button != NativeMouseButton::Left || window->GetScanning())
				return;
			dragging = true;
			PickPoint(args.x, args.y);
			args.handled = true;
		});
		connections.Listen(receiver->mouseMove, [this](auto *, GuiMouseEventArgs& args) {
			if (dragging && args.left && !window->GetScanning()) {
				PickPoint(args.x, args.y);
				args.handled = true;
			}
		});
		connections.Listen(receiver->mouseUp, [this](auto *, GuiMouseEventArgs& args) {
			if (args.button != NativeMouseButton::Left)
				return;
			if (dragging && !window->GetScanning())
				PickPoint(args.x, args.y);
			dragging = false;
			args.handled = true;
		});
		connections.Listen(receiver->mouseDoubleClick, [this](auto *, GuiMouseEventArgs& args) {
			if (args.button == NativeMouseButton::Left && Inside(args.x, args.y)) {
				args.handled = true;
				Accept();
			}
		});
		connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](auto *, GuiKeyEventArgs& args) {
			if (args.ctrl || args.alt || args.shift || args.osSuper)
				return;
			if (args.code == VKEY::KEY_ESCAPE || args.code == VKEY::KEY_RETURN) {
				args.handled = true;
				if (args.code == VKEY::KEY_ESCAPE)
					Close();
				else
					Accept();
			}
		});
		RefreshColor();
		Refresh();
	}
	[[nodiscard]] bool Valid() const {
		return std::ranges::all_of(numbers, [](auto *field) { return field->GetValid(); });
	}
	[[nodiscard]] bool ChildOpen() const { return color_dialog && color_dialog->IsOpen(); }
	void Refresh() { window->SetCanAccept(Valid()); }
	void RefreshColor() { window->color->SetSwatchColor(Color(color.r, color.g, color.b)); }
	void Sample(int x, int y) {
		auto row = frame->flipped ? frame->height - static_cast<std::size_t>(y) - 1 : static_cast<std::size_t>(y);
		auto *pixel = frame->data.data() + row * frame->pitch + static_cast<std::size_t>(x) * 4;
		color = agi::Color(pixel[2], pixel[1], pixel[0]);
		RefreshColor();
	}
	void FitPreview() {
		auto size = window->previewSite->GetCachedBounds().GetSize();
		Rect fitted;
		if (size.x > 0 && size.y > 0) {
			auto scale = std::min(static_cast<double>(size.x) / static_cast<double>(frame->width), static_cast<double>(size.y) / static_cast<double>(frame->height));
			auto width = std::max<vint>(1, static_cast<vint>(static_cast<double>(frame->width) * scale));
			auto height = std::max<vint>(1, static_cast<vint>(static_cast<double>(frame->height) * scale));
			fitted = Rect(Point((size.x - width) / 2, (size.y - height) / 2), Size(width, height));
		}
		image_rect = fitted;
		if (window->imageBounds->GetExpectedBounds() == fitted)
			return;
		window->imageBounds->SetExpectedBounds(fitted);
		window->imageBounds->ForceCalculateSizeImmediately();
	}
	[[nodiscard]] bool Inside(vint x, vint y) const { return image_rect.Width() > 0 && image_rect.Height() > 0 && x >= image_rect.x1 && y >= image_rect.y1 && x < image_rect.x2 && y < image_rect.y2; }
	void PickPoint(vint x, vint y) {
		if (!Inside(x, y) || ChildOpen())
			return;
		auto source_x = static_cast<int>(static_cast<double>(x - image_rect.x1) * static_cast<double>(frame->width) / static_cast<double>(image_rect.Width()));
		auto source_y = static_cast<int>(static_cast<double>(y - image_rect.y1) * static_cast<double>(frame->height) / static_cast<double>(image_rect.Height()));
		syncing = true;
		numbers[0]->SetText(itow(source_x));
		numbers[1]->SetText(itow(source_y));
		syncing = false;
		Sample(source_x, source_y);
		Refresh();
	}
	void PickColor() {
		if (!open || closing || window->GetScanning() || ChildOpen())
			return;
		try {
			color_dialog = std::make_unique<ColorPickerDialog>(Tr("Select Color"), color, [this, weak = activation.GetLifetime()](std::optional<agi::Color> picked) {
				if (weak.expired())
					return;
				if (picked) {
					color = agi::Color(picked->r, picked->g, picked->b);
					RefreshColor();
				}
				agi::ui::MainAsyncIfAlive(weak, [this] { color_dialog.reset(); });
			});
			color_dialog->SetAlphaEnabled(false);
			color_dialog->Show(*window);
		}
		catch (...) {
			if (report)
				report(std::current_exception());
		}
	}
	void SetScanning(bool value) {
		if (window->GetScanning() == value)
			return;
		if (!value && scan_progress) {
			scan_progress->Close();
			scan_progress.reset();
		}
		window->SetScanning(value);
		dragging = false;
		Refresh();
		if (value && open) {
			scan_progress = std::make_unique<SceneChangeProgressDialog>(std::function<void()>{}, false,
																		_("Align subtitle to video"), _("Scanning for the key point range..."));
			scan_progress->Show(*window);
		}
	}
	void Accept() {
		if (!open || closing || window->GetScanning() || ChildOpen() || !Valid())
			return;
		AlignToVideoParameters params;
		params.x = static_cast<int>(numbers[0]->GetParsedValue().Value());
		params.y = static_cast<int>(numbers[1]->GetParsedValue().Value());
		params.tolerance = static_cast<int>(numbers[2]->GetParsedValue().Value());
		params.color = color;
		params.detect_fade = window->detectFade->GetSelected();
		params.round_fade_times = window->roundFadeTimes->GetSelected();
		try {
			SetScanning(true);
			if (!accept || !accept(params))
				SetScanning(false);
		}
		catch (...) {
			SetScanning(false);
			if (report)
				report(std::current_exception());
		}
	}
	void SaveOptions() {
		OPT_SET("Tool/Align to Video/Detect Fade")->SetBool(window->detectFade->GetSelected());
		OPT_SET("Tool/Align to Video/Round Fade Times")->SetBool(window->roundFadeTimes->GetSelected());
		if (numbers[2]->GetValid())
			OPT_SET("Tool/Align to Video/Tolerance")->SetInt(static_cast<int>(numbers[2]->GetParsedValue().Value()));
	}
	void Close() {
		if (!open || closing || window->GetScanning() || ChildOpen())
			return;
		closing = true;
		window->Close();
	}
	void Show(GuiWindow& parent) {
		if (open || pending)
			return;
		owner = &parent;
		owner_enabled = parent.GetEnabled();
		previous_focus = parent.GetGraphicsHost()->GetFocusedComposition();
		open = true;
		closing = false;
		auto bounds = parent.GetNativeWindow()->GetBounds();
		auto size = window->GetNativeWindow()->GetBounds().GetSize();
		window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
		window->ShowModal(&parent, [this] {
			open = false;
			if (!activation.IsActive())
				return;
			try {
				SaveOptions();
			}
			catch (...) {
				if (report)
					report(std::current_exception());
			}
			pending = true;
			agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
				owner->SetEnabled(owner_enabled);
				if (previous_focus)
					owner->GetGraphicsHost()->SetFocus(previous_focus);
				pending = false;
				auto finish = std::move(closed);
				if (finish)
					finish();
			});
		});
		connections.Listen(window->WindowReadyToClose, [this](auto *, auto&) {if(pending && activation.IsActive())owner->SetEnabled(false); });
		if (OPT_GET("Tool/Align to Video/Maximized")->GetBool())
			window->ShowMaximized();
		window->ForceCalculateSizeImmediately();
		FitPreview();
		numbers[0]->GetTextEditor()->SetFocused();
	}
	~Impl() {
		activation.Deactivate();
		scan_progress.reset();
		closed = {};
		color_dialog.reset();
		if (open) {
			try {
				SaveOptions();
			}
			catch (...) {
				if (report)
					report(std::current_exception());
			}
			SendMessageW(windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle(), WM_CLOSE, 0, 0);
		}
		if (pending && owner)
			owner->SetEnabled(owner_enabled);
		connections.DisconnectAll();
	}
};
AlignToVideoDialog::AlignToVideoDialog(std::shared_ptr<VideoFrame> preview, std::function<bool(AlignToVideoParameters const&)> accept, std::function<void()> closed, std::function<void(std::exception_ptr)> report)
	: impl(std::make_unique<Impl>(std::move(preview), std::move(accept), std::move(closed), std::move(report))) {}
AlignToVideoDialog::~AlignToVideoDialog() = default;
void AlignToVideoDialog::Show(GuiWindow& owner) { impl->Show(owner); }
void AlignToVideoDialog::SetScanning(bool scanning) { impl->SetScanning(scanning); }
void AlignToVideoDialog::Finish(std::string const& error) {
	impl->SetScanning(false);
	if (error.empty())
		impl->Close();
	else
		impl->notifications->ShowError(_("Align subtitle to video"), error);
}
void AlignToVideoDialog::Close() { impl->Close(); }
bool AlignToVideoDialog::IsOpen() const { return impl->open || impl->pending; }
GuiWindow *AlignToVideoDialog::GetWindow() const { return impl->window.get(); }
GuiControl *AlignToVideoDialog::GetControl(std::string_view name) const {
	auto found = impl->controls.find(name);
	return found == impl->controls.end() ? nullptr : found->second;
}
GuiGraphicsComposition *AlignToVideoDialog::GetPreviewComposition() const { return impl->window->previewSite; }
ColorPickerDialog *AlignToVideoDialog::GetColorDialog() const { return impl->color_dialog.get(); }
SceneChangeProgressDialog *AlignToVideoDialog::GetScanProgressDialog() const { return impl->scan_progress.get(); }
}
