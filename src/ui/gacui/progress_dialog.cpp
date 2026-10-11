#include "progress_dialog.h"

#include "runtime_host.h"
#include "../../ui_services.h"

#include <libaegisub/exception.h>
#include <libaegisub/scope_exit.h>

#include <GacUI.Windows.h>
#undef GetMessage

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

vl::WString ToGac(std::string const& value) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(value.data()), static_cast<vl::vint>(value.size())));
}

void VerifyUiThread() {
	if (!GetCurrentController()->AsyncService()->IsInMainThread(nullptr))
		throw std::logic_error("Progress dialog requires the UI thread");
}

struct ProgressState {
	std::mutex mutex;
	std::condition_variable changed;
	std::atomic<bool> cancelled{false};
	std::string title, message, pending_log;
	std::optional<int> position;
	bool dirty = true;
	bool done = false;
	bool task_cancelled = false;
	std::exception_ptr error;
};

class ProgressSink final : public agi::ProgressSink {
	ProgressState& state;

	public:
	explicit ProgressSink(ProgressState& state) : state(state) {}
	void SetTitle(std::string const& title) override {
		std::scoped_lock lock(state.mutex);
		state.title = title;
		state.dirty = true;
	}
	void SetMessage(std::string const& message) override {
		std::scoped_lock lock(state.mutex);
		state.message = message;
		state.dirty = true;
	}
	void SetIndeterminate() override {
		std::scoped_lock lock(state.mutex);
		state.position.reset();
		state.dirty = true;
	}
	void SetProgress(int64_t current, int64_t total) override {
		std::optional<int> position;
		if (total > 0)
			position = static_cast<int>(std::clamp(static_cast<double>(current) / static_cast<double>(total), 0.0, 1.0) * 1000.0);
		std::scoped_lock lock(state.mutex);
		state.position = position;
		state.dirty = true;
	}
	void Log(std::string const& text) override {
		std::scoped_lock lock(state.mutex);
		state.pending_log += text;
	}
	bool IsCancelled() override { return state.cancelled.load(); }
};
}

class ProgressDialog::Impl {
	GuiWindow& owner;
	agi::ui::WeakLifetime owner_lifetime;
	std::string initial_title, initial_message;
	std::shared_ptr<UiTimerHost> timers;
	std::unique_ptr<UiTimer> timer;
	std::shared_ptr<ProgressState> state;
	std::jthread worker;
	std::vector<std::function<void()>> disconnect;
	std::string log;
	std::exception_ptr ui_error;
	bool running = false;
	bool joined = false;
	bool modal_started = false;
	bool closed = true;
	bool allow_close = false;
	bool shutdown = false;
	bool abandoned = false;

	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}

	void Cancel() {
		if (!state)
			return;
		state->cancelled = true;
		cancel->SetEnabled(false);
		cancel->SetText(L"Cancelling...");
	}

	void Close() {
		allow_close = true;
		window->Close();
	}

	void Update() {
		if (!running || closed)
			return;
		if (owner_lifetime.expired()) {
			state->cancelled = true;
			abandoned = true;
			return;
		}
		std::string new_title, new_message, new_log;
		std::optional<int> position;
		bool dirty, done, task_cancelled, failed;
		{
			std::scoped_lock lock(state->mutex);
			dirty = std::exchange(state->dirty, false);
			if (dirty) {
				new_title = state->title;
				new_message = state->message;
				position = state->position;
			}
			new_log.swap(state->pending_log);
			done = state->done;
			task_cancelled = state->task_cancelled;
			failed = static_cast<bool>(state->error);
		}
		if (dirty) {
			title->SetText(ToGac(new_title));
			window->SetText(ToGac(new_title));
			message->SetText(ToGac(new_message));
			progress->SetVisible(position.has_value());
			progress_label->SetVisible(!position.has_value());
			if (position)
				progress->SetPosition(*position);
		}
		if (!new_log.empty()) {
			log += new_log;
			log_editor->LoadTextAndClearUndoRedo(ToGac(log));
		}
		if (done && !joined) {
			worker.join();
			joined = true;
			timer->Stop();
			cancel->SetText(L"Close");
			cancel->SetEnabled(true);
			progress_label->SetText(failed ? L"Failed" : L"Finished");
			if (task_cancelled || state->cancelled || log.empty())
				Close();
		}
	}

	void JoinAfterAbort(SharedAsyncService& service) {
		state->cancelled = true;
		// A cooperative task may be waiting for an already accepted MainInvoke.
		// Drain the framework queue, not a second Win32 message pump, until it
		// finishes. There is deliberately no claim of bounded cancellation.
		while (worker.joinable()) {
			{
				std::unique_lock lock(state->mutex);
				if (state->done)
					break;
			}
			try {
				service.ExecuteAsyncTasks();
			}
			catch (...) {
				if (!ui_error)
					ui_error = std::current_exception();
			}
			std::unique_lock lock(state->mutex);
			state->changed.wait_for(lock, std::chrono::milliseconds(10), [&] { return state->done; });
		}
		if (worker.joinable())
			worker.join();
		joined = true;
	}

	void FinishModal(SharedAsyncService& service) {
		if (!modal_started || closed)
			return;
		allow_close = true;
		if (auto *native = window->GetNativeWindow()) {
			// Complete only this owned modal close, after joining. The callback
			// finishes owner restoration before SendMessage returns.
			auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
			SendMessageW(handle, WM_CLOSE, 0, 0);
			// ShowModal detaches its close handler asynchronously. Finish that
			// already accepted cleanup before this same dialog can be reused.
			bool cleanup_complete = false;
			try {
				service.InvokeInMainThread(nullptr, [&] { cleanup_complete = true; });
			}
			catch (...) {
				// Do not unwind with possibly accepted framework cleanup and an
				// untracked borrowed completion state after an allocation failure.
				std::terminate();
			}
			while (!cleanup_complete) {
				try {
					service.ExecuteAsyncTasks();
				}
				catch (...) {
					if (!ui_error)
						ui_error = std::current_exception();
				}
			}
		}
		else {
			// Terminal native shutdown may already have destroyed all HWNDs.
			closed = true;
		}
	}

	public:
	std::unique_ptr<GuiWindow> window;
	GuiButton *cancel = nullptr;
	GuiMultilineTextBox *log_editor = nullptr;
	GuiScroll *progress = nullptr;
	GuiLabel *progress_label = nullptr;
	GuiLabel *title = nullptr;
	GuiLabel *message = nullptr;

	Impl(GuiWindow& owner, agi::ui::WeakLifetime lifetime, std::string title, std::string message)
		: owner(owner), owner_lifetime(std::move(lifetime)), initial_title(std::move(title)), initial_message(std::move(message)) {
		VerifyUiThread();
		window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
		window->SetText(ToGac(initial_title));
		window->SetClientSize(Size(640, 460));
		window->GetBoundsComposition()->SetPreferredMinSize(Size(640, 460));
		window->SetMaximizedBox(false);
		window->SetMinimizedBox(false);
		auto add_label = [&](int top, int height) {
			auto *label = new GuiLabel(theme::ThemeName::Label);
			label->GetBoundsComposition()->SetAlignmentToParent(Margin(12, top, 12, -1));
			label->GetBoundsComposition()->SetPreferredMinSize(Size(0, height));
			window->AddChild(label);
			return label;
		};
		this->title = add_label(12, 28);
		this->message = add_label(48, 36);
		progress_label = add_label(92, 24);
		progress_label->SetText(L"Working...");
		progress = new GuiScroll(theme::ThemeName::ProgressBar);
		progress->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 92, 12, -1));
		progress->GetBoundsComposition()->SetPreferredMinSize(Size(0, 24));
		progress->SetTotalSize(1000);
		progress->SetPageSize(0);
		progress->SetAutoFocus(false);
		window->AddChild(progress);
		log_editor = new GuiMultilineTextBox(theme::ThemeName::MultilineTextBox);
		log_editor->SetEditMode(GuiDocumentEditMode::Selectable);
		log_editor->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 128, 12, 56));
		window->AddChild(log_editor);
		cancel = new GuiButton(theme::ThemeName::Button);
		cancel->SetText(L"Cancel");
		cancel->GetBoundsComposition()->SetAlignmentToParent(Margin(-1, -1, 12, 12));
		cancel->GetBoundsComposition()->SetPreferredMinSize(Size(110, 32));
		window->AddChild(cancel);
		Listen(cancel->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) {
			if (joined)
				Close();
			else
				Cancel();
		});
		Listen(window->WindowClosing, [this](GuiGraphicsComposition *, GuiRequestEventArgs& args) {
			if (running && !joined && !allow_close) {
				args.cancel = true;
				Cancel();
			}
		});
		Listen(window->GetBoundsComposition()->GetEventReceiver()->keyDown, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
			if (args.code == VKEY::KEY_ESCAPE && !args.ctrl && !args.shift && !args.alt && !args.osSuper) {
				args.handled = true;
				if (joined)
					Close();
				else
					Cancel();
			}
		});
		timers = CreateUiTimerHost([this](std::exception_ptr const& error) {
			if (!ui_error)
				ui_error = error;
			if (state)
				state->cancelled = true;
		});
		timer = timers->CreateTimer([this] { Update(); });
	}

	~Impl() {
		timer->Stop();
		for (auto const& detach : disconnect)
			detach();
	}

	void Run(std::function<void(agi::ProgressSink *)> task) {
		VerifyUiThread();
		if (running)
			throw std::logic_error("A progress dialog is already running");
		if (owner_lifetime.expired() || !owner.GetEnabled())
			throw agi::UserCancelException("Progress owner is unavailable");
		auto *service = dynamic_cast<SharedAsyncService *>(windows::GetWindowsNativeController()->AsyncService());
		if (!service)
			throw std::logic_error("Progress shutdown requires the native async service");
		state = std::make_shared<ProgressState>();
		state->title = initial_title;
		state->message = initial_message;
		log.clear();
		log_editor->LoadTextAndClearUndoRedo({});
		cancel->SetText(L"Cancel");
		cancel->SetEnabled(true);
		progress_label->SetText(L"Working...");
		progress->SetPosition(0);
		ui_error = {};
		joined = modal_started = allow_close = shutdown = abandoned = false;
		closed = false;
		auto owner_close = owner.WindowClosing.AttachLambda([](GuiGraphicsComposition *, GuiRequestEventArgs& args) { args.cancel = true; });
		running = true;
		auto finish = agi::make_scope_exit([&] {
			timer->Stop();
			owner.WindowClosing.Detach(owner_close);
			running = false;
			if (shutdown)
				PostQuitMessage(0);
		});
		try {
			Update();
			window->MoveToScreenCenter();
			modal_started = true;
			window->ShowModal(&owner, [this] { closed = true; });
			timer->StartRepeating(40);
			worker = std::jthread([state = state, task = std::move(task)]() mutable {
				ProgressSink sink(*state);
				std::exception_ptr error;
				bool cancelled = false;
				try {
					if (state->cancelled)
						cancelled = true;
					else
						task(&sink);
				}
				catch (agi::UserCancelException const&) {
					cancelled = true;
				}
				catch (...) {
					error = std::current_exception();
				}
				// Captured-resource finalizers may use MainInvoke too. Release them
				// while the UI still pumps, before done allows the UI to join.
				task = {};
				{
					std::scoped_lock lock(state->mutex);
					state->error = error;
					state->task_cancelled = cancelled;
					state->done = true;
				}
				state->changed.notify_all();
			});
			// Match GacUI's own synchronous fake-dialog service: never nest Run(),
			// which would change the native main-window identity.
			while (!closed && !ui_error && !abandoned) {
				if (owner_lifetime.expired()) {
					state->cancelled = true;
					abandoned = true;
					break;
				}
				if (!GetApplication()->RunOneCycle()) {
					shutdown = true;
					break;
				}
			}
		}
		catch (...) {
			ui_error = std::current_exception();
		}
		timer->Stop();
		if (worker.joinable())
			JoinAfterAbort(*service);
		FinishModal(*service);
		// Worker errors retain their identity and win over a simultaneous cancel.
		if (state->error)
			std::rethrow_exception(state->error);
		if (ui_error)
			std::rethrow_exception(ui_error);
		if (state->cancelled || state->task_cancelled || shutdown || abandoned)
			throw agi::UserCancelException("Background task cancelled");
	}
};

ProgressDialog::ProgressDialog(GuiWindow& owner, agi::ui::WeakLifetime lifetime, std::string title, std::string message)
	: impl(std::make_unique<Impl>(owner, std::move(lifetime), std::move(title), std::move(message))) {}
ProgressDialog::~ProgressDialog() = default;
void ProgressDialog::Run(std::function<void(agi::ProgressSink *)> task) { impl->Run(std::move(task)); }
GuiWindow *ProgressDialog::GetWindow() const { return impl->window.get(); }
GuiButton *ProgressDialog::GetCancelButton() const { return impl->cancel; }
GuiMultilineTextBox *ProgressDialog::GetLogEditor() const { return impl->log_editor; }
GuiScroll *ProgressDialog::GetProgress() const { return impl->progress; }
GuiLabel *ProgressDialog::GetProgressLabel() const { return impl->progress_label; }
GuiLabel *ProgressDialog::GetTitleLabel() const { return impl->title; }
GuiLabel *ProgressDialog::GetMessageLabel() const { return impl->message; }

namespace {
class BackgroundRunner final : public agi::BackgroundRunner {
	GuiWindow& owner;
	agi::ui::WeakLifetime lifetime;
	ProgressWindowObserver observer;
	std::string title, message;
	std::atomic<bool> running{false};

	public:
	BackgroundRunner(GuiWindow& owner, agi::ui::WeakLifetime lifetime, ProgressWindowObserver observer,
					 std::string title, std::string message)
		: owner(owner), lifetime(std::move(lifetime)), observer(std::move(observer)), title(std::move(title)), message(std::move(message)) {}
	void Run(std::function<void(agi::ProgressSink *)> task) override {
		if (lifetime.expired())
			throw agi::UserCancelException("Progress owner is unavailable");
		if (running.exchange(true))
			throw std::logic_error("A background runner is already running");
		auto reset = agi::make_scope_exit([&] { running = false; });
		agi::ui::MainInvoke([this, task = std::move(task)]() mutable {
			if (lifetime.expired() || !owner.GetEnabled())
				throw agi::UserCancelException("Progress owner is unavailable");
			ProgressDialog dialog(owner, lifetime, title, message);
			agi::ui::UiActivationScope activation;
			auto clear_progress = agi::make_scope_exit([&] {
				if (observer)
					observer(nullptr, {});
			});
			if (observer)
				observer(dialog.GetWindow(), activation.GetLifetime());
			dialog.Run(std::move(task));
		});
	}
};

class BackgroundRunnerFactory final : public agi::BackgroundRunnerFactory {
	GuiWindow& owner;
	agi::ui::WeakLifetime lifetime;
	ProgressWindowObserver observer;

	public:
	BackgroundRunnerFactory(GuiWindow& owner, agi::ui::WeakLifetime lifetime, ProgressWindowObserver observer)
		: owner(owner), lifetime(std::move(lifetime)), observer(std::move(observer)) {}
	std::unique_ptr<agi::BackgroundRunner> Create(std::string const& title, std::string const& message) override {
		return std::make_unique<BackgroundRunner>(owner, lifetime, observer, title, message);
	}
};
}

std::shared_ptr<agi::BackgroundRunnerFactory> CreateBackgroundRunnerFactory(GuiWindow& owner, agi::ui::WeakLifetime lifetime,
																	ProgressWindowObserver observer) {
	return std::make_shared<BackgroundRunnerFactory>(owner, std::move(lifetime), std::move(observer));
}

}
