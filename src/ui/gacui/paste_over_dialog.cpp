#include "paste_over_dialog.h"

#include "localization.h"

#include "AegisubPasteOver.h"

#include <GacUI.Windows.h>
#undef GetMessage

#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

class PasteWindow final : public generated::PasteOverWindow {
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
	using generated::PasteOverWindow::allPreset;
	using generated::PasteOverWindow::apply;
	using generated::PasteOverWindow::cancel;
	using generated::PasteOverWindow::fieldActor;
	using generated::PasteOverWindow::fieldComment;
	using generated::PasteOverWindow::fieldEffect;
	using generated::PasteOverWindow::fieldEnd;
	using generated::PasteOverWindow::fieldLayer;
	using generated::PasteOverWindow::fieldMarginLeft;
	using generated::PasteOverWindow::fieldMarginRight;
	using generated::PasteOverWindow::fieldMarginVertical;
	using generated::PasteOverWindow::fieldStart;
	using generated::PasteOverWindow::fieldStyle;
	using generated::PasteOverWindow::fieldText;
	using generated::PasteOverWindow::nonePreset;
	using generated::PasteOverWindow::textPreset;
	using generated::PasteOverWindow::timesPreset;
};
}

PasteOverDialog::PasteOverDialog(std::vector<bool> const& initial,
								 std::function<void(std::optional<std::vector<bool>>)> completed)
	: completed(std::move(completed)) {
	auto layout = std::make_unique<PasteWindow>();
	BindLocalization(*layout);
	fields = {layout->fieldComment, layout->fieldLayer, layout->fieldStart, layout->fieldEnd, layout->fieldStyle, layout->fieldActor,
			  layout->fieldMarginLeft, layout->fieldMarginRight, layout->fieldMarginVertical, layout->fieldEffect, layout->fieldText};
	buttons = {layout->allPreset, layout->nonePreset, layout->timesPreset, layout->textPreset, layout->apply, layout->cancel};
	window = std::move(layout);
	SetFields(paste_over_policy::NormalizeFields(initial));
	connections.Listen(GetButton(PasteOverAction::All)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { SetFields(paste_over_policy::BuildAllFields(true)); });
	connections.Listen(GetButton(PasteOverAction::None)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { SetFields(paste_over_policy::BuildAllFields(false)); });
	connections.Listen(GetButton(PasteOverAction::Times)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { SetFields(paste_over_policy::BuildTimesFields()); });
	connections.Listen(GetButton(PasteOverAction::Text)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { SetFields(paste_over_policy::BuildTextFields()); });
	connections.Listen(GetButton(PasteOverAction::Apply)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Accept(); });
	connections.Listen(GetButton(PasteOverAction::Cancel)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Cancel(); });
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
		if (args.code == VKEY::KEY_ESCAPE && !args.ctrl && !args.shift && !args.alt) {
			args.handled = true;
			Cancel();
		}
	});
	window->ForceCalculateSizeImmediately();
	static_cast<PasteWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
}

PasteOverDialog::~PasteOverDialog() {
	activation.Deactivate();
	completed = {};
	if (open) {
		result.reset();
		// GacUI Close() posts WM_CLOSE. Complete only this owned window's close
		// synchronously while its owner is still alive; never pump global input.
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	connections.DisconnectAll();
}

void PasteOverDialog::SetFields(std::vector<bool> const& values) {
	for (std::size_t i = 0; i < fields.size(); ++i)
		fields[i]->SetSelected(values.at(i));
}

void PasteOverDialog::Accept() {
	if (!open || closing)
		return;
	std::vector<bool> selected;
	selected.reserve(fields.size());
	for (auto *field : fields)
		selected.push_back(field->GetSelected());
	result = std::move(selected);
	closing = true;
	window->Close();
}

void PasteOverDialog::Cancel() {
	if (!open || closing)
		return;
	result.reset();
	closing = true;
	window->Close();
}

void PasteOverDialog::Show(GuiWindow& owner) {
	open = true;
	window->MoveToScreenCenter();
	window->ShowModal(&owner, [this] {
		open = false;
		if (!activation.IsActive())
			return;
		pending = true;
		// Finish only after GacUI has restored the owner's modal state. This
		// also keeps reentrant commands from deleting a window inside its close.
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			auto finish = std::move(completed);
			auto selection = std::move(result);
			pending = false;
			if (finish)
				finish(std::move(selection));
		});
	});
}

}
