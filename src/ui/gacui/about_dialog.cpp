#include "about_dialog.h"
#include "localization.h"
#include "about_content.h"
#include "AegisubAbout.h"
#include "bitmap.h"
#include <GacUI.Windows.h>
#undef GetMessage
namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class AboutWindow final : public generated::AboutWindow {
	public:
	using generated::AboutWindow::accept;
	using generated::AboutWindow::credits;
	using generated::AboutWindow::splashMount;
};
}
AboutDialog::AboutDialog() {
	auto layout = std::make_unique<AboutWindow>();
	BindLocalization(*layout);
	auto content = AboutCredits();
	layout->SetCreditsText(vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(content.data()), static_cast<vl::vint>(content.size()))));
	credits = layout->credits;
	accept = layout->accept;
	vl::Ptr<elements::GuiImageFrameElement> image(elements::GuiImageFrameElement::Create());
	image->SetImage(GetCurrentController()->ImageService()->CreateImageFromMemory(const_cast<unsigned char *>(splash), sizeof(splash)));
	image->SetStretch(false);
	image->SetHorizontalAlignment(Alignment::Center);
	image->SetVerticalAlignment(Alignment::Center);
	layout->splashMount->SetOwnedElement(image);
	window = std::move(layout);
	connections.Listen(accept->Clicked, [this](auto *, auto&) { Close(); });
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
		if (!args.ctrl && !args.shift && !args.alt && !args.osSuper && (args.code == VKEY::KEY_ESCAPE || args.code == VKEY::KEY_RETURN)) {
			args.handled = true;
			Close();
		}
	});
}
AboutDialog::~AboutDialog() {
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	connections.DisconnectAll();
}
void AboutDialog::Show(GuiWindow& owner) {
	if (open)
		return;
	closing = false;
	open = true;
	auto bounds = owner.GetNativeWindow()->GetBounds();
	auto size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	window->ShowModal(&owner, [this] { open = false; });
	accept->SetFocused();
}
void AboutDialog::Close() {
	if (!open || closing)
		return;
	closing = true;
	window->Close();
}
}
