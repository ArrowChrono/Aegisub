#include "single_choice_dialog.h"
#include "localization.h"
#include "translation_service.h"

#include "AegisubSingleChoice.h"
#include "single_choice_layout.h"

#include <GacUI.Windows.h>
#undef GetMessage

#include <algorithm>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

class WorkerSingleChoiceSink final : public agi::SingleChoiceInteractionSink {
	std::stop_token stop;
	agi::ui::WeakLifetime lifetime;
	SingleChoiceRequestHandler show;

	public:
	WorkerSingleChoiceSink(std::stop_token stop, agi::ui::WeakLifetime lifetime, SingleChoiceRequestHandler show)
		: stop(std::move(stop)), lifetime(std::move(lifetime)), show(std::move(show)) {}

	std::optional<int> RequestSingleChoice(agi::SingleChoiceInteractionRequest const& request) override {
		struct Reply {
			std::mutex mutex;
			std::condition_variable_any changed;
			bool answered = false;
			std::optional<int> choice;
			std::exception_ptr error;
		};
		if (stop.stop_requested() || lifetime.expired())
			return {};
		auto reply = std::make_shared<Reply>();
		auto settle = [reply](std::optional<int> choice, std::exception_ptr const& error) {
			std::scoped_lock lock(reply->mutex);
			if (reply->answered)
				return false;
			reply->choice = choice;
			reply->error = error;
			reply->answered = true;
			reply->changed.notify_all();
			return true;
		};
		agi::dispatch::Main().Async([request, settle, stop = stop, lifetime = lifetime, show = show] {
			if (stop.stop_requested() || lifetime.expired()) {
				settle({}, {});
				return;
			}
			try {
				show(request, [settle, count = request.choices.size()](std::optional<int> choice) {
					settle(choice && *choice >= 0 && std::cmp_less(*choice, count) ? choice : std::nullopt, {});
				});
			}
			catch (...) {
				if (!settle({}, std::current_exception()))
					throw;
			}
		});
		std::unique_lock lock(reply->mutex);
		if (!reply->changed.wait(lock, stop, [&] { return reply->answered; })) {
			reply->answered = true;
			reply->choice.reset();
		}
		if (reply->error)
			std::rethrow_exception(reply->error);
		return stop.stop_requested() ? std::nullopt : reply->choice;
	}
};

class ChoiceWindow final : public generated::SingleChoiceWindow {
	public:
	using generated::SingleChoiceWindow::accept;
	using generated::SingleChoiceWindow::cancel;
	using generated::SingleChoiceWindow::listChoices;
	using generated::SingleChoiceWindow::message;
	using generated::SingleChoiceWindow::radioChoices;
};

vl::WString ToWide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}
}

std::shared_ptr<agi::SingleChoiceInteractionSink> CreateWorkerSingleChoiceSink(std::stop_token stop, agi::ui::WeakLifetime lifetime, SingleChoiceRequestHandler show) {
	return std::make_shared<WorkerSingleChoiceSink>(std::move(stop), std::move(lifetime), std::move(show));
}

SingleChoiceDialog::SingleChoiceDialog(agi::SingleChoiceInteractionRequest const& request, std::function<void(std::optional<int>)> completed)
	: completed(std::move(completed)) {
	auto layout = std::make_unique<ChoiceWindow>();
	BindLocalization(*layout);
	bool const charset_prompt = request.request_id == "charset_choice.detected_charsets";
	auto const plan = single_choice_layout::PlanLayout(request.choices.size());
	scrollable = plan.presentation == single_choice_layout::Presentation::ScrollableList;
	choices = scrollable ? layout->listChoices : layout->radioChoices;
	layout->radioChoices->SetVisible(!scrollable);
	layout->listChoices->SetVisible(scrollable);
	layout->message->SetText(ToWide(charset_prompt ? _(request.message) : request.message));
	accept = layout->accept;
	cancel = layout->cancel;
	window = std::move(layout);
	window->SetText(ToWide(charset_prompt ? _(request.title) : request.title));
	window->SetSizeBox(scrollable);

	for (auto const& item : request.choices)
		choices->GetItems().Add(vl::Ptr(new list::TextItem(ToWide(item))));
	if (!request.choices.empty())
		choices->SetSelected(std::clamp(request.default_choice, 0, static_cast<int>(request.choices.size()) - 1), true);
	SyncSelection();

	auto *bounds = window->GetBoundsComposition();
	bounds->SetPreferredMinSize(Size(420, 0));
	bounds->ForceCalculateSizeImmediately();
	auto const count = choices->GetItems().Count();
	auto const rows = scrollable ? plan.visible_rows : count;
	auto const total_height = choices->GetArranger()->GetTotalSize().y;
	auto const inset = choices->GetBoundsComposition()->GetCachedBounds().Height() - choices->GetViewSize().y;
	auto const list_height = count > 0 ? (total_height * rows + count - 1) / count : 0;
	choices->GetBoundsComposition()->SetPreferredMinSize(Size(0, list_height + inset));
	bounds->ForceCalculateSizeImmediately();
	window->SetClientSize(bounds->GetCachedMinSize());

	connections.Listen(choices->SelectionChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { QueueSelectionSync(); });
	if (!scrollable)
		connections.Listen(choices->ItemChecked, [this](GuiGraphicsComposition *, GuiItemEventArgs& args) {
			if (syncing)
				return;
			choices->SetSelected(args.itemIndex, true);
			QueueSelectionSync();
		});
	else
		connections.Listen(choices->ItemLeftButtonDoubleClick, [this](GuiGraphicsComposition *, GuiItemMouseEventArgs&) { Accept(); });
	connections.Listen(accept->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Accept(); });
	connections.Listen(cancel->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Cancel(); });
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
		if (args.ctrl || args.shift || args.alt || args.osSuper)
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
}

SingleChoiceDialog::~SingleChoiceDialog() {
	activation.Deactivate();
	completed = {};
	bool const restore_focus = open || pending;
	if (open) {
		result.reset();
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	if (restore_focus && previous_focus)
		modal_owner->GetGraphicsHost()->SetFocus(previous_focus);
	connections.DisconnectAll();
}

void SingleChoiceDialog::QueueSelectionSync() {
	auto const selection = choices->GetSelectedItemIndex();
	accept->SetEnabled(selection >= 0 && selection < choices->GetItems().Count());
	agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { SyncSelection(); });
}

void SingleChoiceDialog::SyncSelection() {
	if (syncing)
		return;
	syncing = true;
	auto const selection = choices->GetSelectedItemIndex();
	if (!scrollable)
		for (vl::vint index = 0; index < choices->GetItems().Count(); ++index)
			choices->GetItems().Get(index)->SetChecked(index == selection);
	accept->SetEnabled(selection >= 0 && selection < choices->GetItems().Count());
	syncing = false;
}

void SingleChoiceDialog::Show(GuiWindow& owner) {
	modal_owner = &owner;
	previous_focus = owner.GetGraphicsHost()->GetFocusedComposition();
	open = true;
	auto const owner_bounds = owner.GetNativeWindow()->GetBounds();
	auto const size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(owner_bounds.Left() + (owner_bounds.Width() - size.x) / 2, owner_bounds.Top() + (owner_bounds.Height() - size.y) / 2));
	window->ShowModal(&owner, [this] {
		open = false;
		if (!activation.IsActive())
			return;
		pending = true;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			if (previous_focus)
				modal_owner->GetGraphicsHost()->SetFocus(previous_focus);
			auto finish = std::move(completed);
			auto selection = result;
			pending = false;
			if (finish)
				finish(selection);
		});
	});
	agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
		if (!open || closing)
			return;
		window->ForceCalculateSizeImmediately();
		if (!scrollable) {
			auto const gap = choices->GetArranger()->GetTotalSize().y - choices->GetViewSize().y;
			if (gap > 0) {
				auto size = window->GetClientSize();
				size.y += gap;
				window->SetClientSize(size);
				window->ForceCalculateSizeImmediately();
			}
		}
	});
	if (choices->GetSelectedItemIndex() >= 0)
		choices->EnsureItemVisible(choices->GetSelectedItemIndex());
	choices->SetFocused();
}

void SingleChoiceDialog::Accept() {
	if (!open || closing)
		return;
	auto const selected = choices->GetSelectedItemIndex();
	if (selected < 0 || selected >= choices->GetItems().Count())
		return;
	result = static_cast<int>(selected);
	closing = true;
	window->Close();
}

void SingleChoiceDialog::Cancel() {
	if (!open || closing)
		return;
	result.reset();
	closing = true;
	window->Close();
}

}
