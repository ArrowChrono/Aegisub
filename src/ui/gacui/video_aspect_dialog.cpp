#include "video_aspect_dialog.h"
#include "localization.h"
#include "translation_service.h"

#include "AegisubVideoAspect.h"
#include "video_aspect_ratio_ops.h"

#include <GacUI.Windows.h>
#undef GetMessage
#include <libaegisub/scope_exit.h>

#include <string>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

class AspectWindow final : public generated::VideoAspectWindow {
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
	using generated::VideoAspectWindow::accept;
	using generated::VideoAspectWindow::aspectInput;
	using generated::VideoAspectWindow::cancel;
};

std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
}

VideoAspectDialog::VideoAspectDialog(double initial, std::function<void(std::optional<double>)> completed)
	: completed(std::move(completed)) {
	auto layout = std::make_unique<AspectWindow>();
	BindLocalization(*layout);
	aspect_input = layout->aspectInput;
	accept = layout->accept;
	cancel = layout->cancel;
	window = std::move(layout);
	aspect_input->SetText(vl::WString(std::to_wstring(initial).c_str()));
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](auto *, GuiKeyEventArgs& args) { Key(args); });
	connections.Listen(accept->Clicked, [this](auto *, auto&) { Accept(); });
	connections.Listen(cancel->Clicked, [this](auto *, auto&) { Cancel(); });
	window->ForceCalculateSizeImmediately();
	static_cast<AspectWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
}

VideoAspectDialog::~VideoAspectDialog() {
	activation.Deactivate();
	completed = {};
	if (open) {
		result.reset();
		SendMessageW(windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	if (pending)
		owner->SetEnabled(owner_enabled);
	connections.DisconnectAll();
}

void VideoAspectDialog::Key(GuiKeyEventArgs& args) {
	if (args.handled || args.ctrl || args.shift || args.alt || args.osSuper)
		return;
	if (args.code == VKEY::KEY_ESCAPE || args.code == VKEY::KEY_RETURN) {
		args.handled = true;
		if (args.code == VKEY::KEY_ESCAPE)
			Cancel();
		else
			Accept();
	}
}

void VideoAspectDialog::Show(GuiWindow& parent) {
	owner = &parent;
	owner_enabled = parent.GetEnabled();
	open = true;
	auto const bounds = parent.GetNativeWindow()->GetBounds();
	auto const size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	window->ShowModal(&parent, [this] {
		open = false;
		if (!activation.IsActive())
			return;
		pending = true;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			owner->SetEnabled(owner_enabled);
			pending = false;
			auto finish = std::move(completed);
			auto ratio = result;
			if (finish)
				finish(ratio);
		});
	});
	connections.Listen(window->WindowReadyToClose, [this](auto *, auto&) {
		if (pending && activation.IsActive())
			owner->SetEnabled(false);
	});
	aspect_input->SetFocused();
	aspect_input->SetCaret(TextPos(0, 0), TextPos(0, aspect_input->GetText().Length()));
}

void VideoAspectDialog::Accept() {
	if (!open || closing || showing_error)
		return;
	auto const input = Narrow(aspect_input->GetText());
	if (input.empty()) {
		Cancel();
		return;
	}
	auto parsed = video_aspect_ratio_ops::ParseCustomAspectRatio(input);
	if (!parsed) {
		showing_error = true;
		auto weak = activation.GetLifetime();
		auto restore = agi::make_scope_exit([this, weak] {
			if (!weak.expired())
				showing_error = false;
		});
		GetCurrentController()->DialogService()->ShowMessageBox(
			window->GetNativeWindow(), Tr("Invalid value! Aspect ratio must be between 0.5 and 5.0."),
			Tr("Invalid Aspect Ratio"), INativeDialogService::DisplayOK, INativeDialogService::DefaultFirst, INativeDialogService::IconError);
		if (!weak.expired())
			aspect_input->SetFocused();
		return;
	}
	result = parsed.value;
	closing = true;
	window->Close();
}

void VideoAspectDialog::Cancel() {
	if (!open || closing || showing_error)
		return;
	result.reset();
	closing = true;
	window->Close();
}

GuiControl *VideoAspectDialog::GetControl(std::string const& name) const {
	if (name == "aspectInput")
		return aspect_input;
	if (name == "accept")
		return accept;
	if (name == "cancel")
		return cancel;
	return nullptr;
}

}
