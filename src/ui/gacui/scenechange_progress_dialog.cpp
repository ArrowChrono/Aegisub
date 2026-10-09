#include "scenechange_progress_dialog.h"

#include "AegisubSceneChangeProgress.h"
#include "video_session.h"

#include <GacUI.Windows.h>
#undef GetMessage
#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

class ProgressWindow final : public generated::SceneChangeProgressWindow {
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
	using generated::SceneChangeProgressWindow::cancel;
	using generated::SceneChangeProgressWindow::message;
	using generated::SceneChangeProgressWindow::progress;
	using generated::SceneChangeProgressWindow::progressLabel;
};

vl::WString ToWide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}
}

SceneChangeProgressDialog::SceneChangeProgressDialog(std::function<void()> cancel_callback)
	: request_cancel(std::move(cancel_callback)) {
	auto layout = std::make_unique<ProgressWindow>();
	cancel = layout->cancel;
	message = layout->message;
	progress = layout->progress;
	progress_label = layout->progressLabel;
	window = std::move(layout);
	Listen(cancel->Clicked, [this](auto *, auto&) { RequestCancel(); });
	Listen(window->WindowClosing, [this](auto *, GuiRequestEventArgs& args) {
		if (!allow_close) {
			args.cancel = true;
			RequestCancel();
		}
	});
	Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](auto *, GuiKeyEventArgs& args) {
		if (!args.handled && !args.ctrl && !args.shift && !args.alt && !args.osSuper && args.code == VKEY::KEY_ESCAPE) {
			args.handled = true;
			RequestCancel();
		}
	});
	Update({});
	window->ForceCalculateSizeImmediately();
	static_cast<ProgressWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
}

SceneChangeProgressDialog::~SceneChangeProgressDialog() {
	request_cancel = {};
	Close();
	for (auto const& detach : disconnect)
		detach();
}

void SceneChangeProgressDialog::Show(GuiWindow& owner) {
	if (open)
		return;
	allow_close = false;
	open = true;
	auto bounds = owner.GetNativeWindow()->GetBounds();
	auto size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	window->ShowModal(&owner, [this] { open = false; });
	cancel->SetFocused();
}

void SceneChangeProgressDialog::Update(VideoOpenProgress const& state, bool is_cancelling) {
	cancelling = cancelling || is_cancelling;
	cancel->SetEnabled(!cancelling);
	message->SetText(cancelling ? L"Cancelling..." : ToWide(state.message.empty() ? "Generating keyframes..." : state.message));
	bool determinate = state.fraction && std::isfinite(*state.fraction);
	progress->SetVisible(determinate);
	if (determinate) {
		auto fraction = std::clamp(*state.fraction, 0.0, 1.0);
		progress->SetPosition(static_cast<vl::vint>(std::lround(fraction * 1000)));
		progress_label->SetText(vl::WString((std::to_wstring(static_cast<int>(std::lround(fraction * 100))) + L"%").c_str()));
	}
	else
		progress_label->SetText(cancelling ? L"Waiting for cancellation..." : L"Working...");
}

void SceneChangeProgressDialog::RequestCancel() {
	if (!open || cancelling || allow_close)
		return;
	cancelling = true;
	cancel->SetEnabled(false);
	message->SetText(L"Cancelling...");
	if (request_cancel)
		request_cancel();
}

void SceneChangeProgressDialog::Close() {
	if (!open || allow_close)
		return;
	allow_close = true;
	auto *native = window->GetNativeWindow();
	if (native)
		SendMessageW(windows::GetWindowsForm(native)->GetWindowHandle(), WM_CLOSE, 0, 0);
	else
		open = false;
}
}
