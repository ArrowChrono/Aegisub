#include "text_import_options_dialog.h"
#include "localization.h"
#include "translation_service.h"
#include "AegisubTextImportOptions.h"
#include "ass_file_app.h"
#include "options.h"
#include <GacUI.Windows.h>
#undef GetMessage
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class OptionsWindow final : public generated::TextImportOptionsWindow {
	public:
	using generated::TextImportOptionsWindow::accept;
	using generated::TextImportOptionsWindow::actorSeparator;
	using generated::TextImportOptionsWindow::cancel;
	using generated::TextImportOptionsWindow::commentStarter;
	using generated::TextImportOptionsWindow::includeBlank;
};
vl::WString Wide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}
std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
}
TextImportOptionsDialog::TextImportOptionsDialog(std::function<void(bool)> completed)
	: completed(std::move(completed)) {
	auto layout = std::make_unique<OptionsWindow>();
	BindLocalization(*layout);
	actor_separator = layout->actorSeparator;
	comment_starter = layout->commentStarter;
	include_blank = layout->includeBlank;
	accept = layout->accept;
	cancel = layout->cancel;
	window = std::move(layout);
	actor_separator->LoadTextAndClearUndoRedo(Wide(GetTextImportActorSeparator()));
	comment_starter->LoadTextAndClearUndoRedo(Wide(GetTextImportCommentStarter()));
	include_blank->SetSelected(GetTextImportIncludeBlank());
	connections.Listen(accept->Clicked, [this](auto *, auto&) { Close(true); });
	connections.Listen(cancel->Clicked, [this](auto *, auto&) { Close(false); });
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](auto *, GuiKeyEventArgs& args) {
		if (args.ctrl || args.alt || args.shift || args.osSuper)
			return;
		if (args.code == VKEY::KEY_ESCAPE || args.code == VKEY::KEY_RETURN) {
			args.handled = true;
			Close(args.code == VKEY::KEY_RETURN);
		}
	});
}
TextImportOptionsDialog::~TextImportOptionsDialog() {
	activation.Deactivate();
	completed = {};
	bool const restore_focus = open || pending;
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	if (restore_focus && previous_focus)
		owner->GetGraphicsHost()->SetFocus(previous_focus);
	connections.DisconnectAll();
}
void TextImportOptionsDialog::Show(GuiWindow& parent) {
	owner = &parent;
	previous_focus = owner->GetGraphicsHost()->GetFocusedComposition();
	open = true;
	window->ForceCalculateSizeImmediately();
	window->SetClientSize(window->GetBoundsComposition()->GetCachedMinSize());
	auto bounds = owner->GetNativeWindow()->GetBounds();
	auto size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	window->ShowModal(owner, [this] {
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
				finish(accepted);
		});
	});
	actor_separator->SetFocused();
}
void TextImportOptionsDialog::Close(bool accept_settings) {
	if (!open || closing)
		return;
	if (accept_settings) {
		OPT_SET("Tool/Import/Text/Actor Separator")->SetString(Narrow(actor_separator->GetText()));
		OPT_SET("Tool/Import/Text/Comment Starter")->SetString(Narrow(comment_starter->GetText()));
		OPT_SET("Tool/Import/Text/Include Blank")->SetBool(include_blank->GetSelected());
	}
	accepted = accept_settings;
	closing = true;
	window->Close();
}
}
