#include "app_runtime.h"
#include "options.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/ui_services.h"
#include "ui_dispatch.h"
#include "ui_timer.h"

#include <libaegisub/log.h>
#include <libaegisub/path.h>

#include <GacUI.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

void Require(bool condition, std::string_view message) {
	if (!condition)
		throw std::runtime_error(std::string(message));
}

class RuntimeSmoke {

	std::ofstream report{"runtime-result.txt"};
	std::filesystem::path profile = std::filesystem::current_path() / "profile";
	std::thread::id main_thread = std::this_thread::get_id();
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	aegisub::gacui::MainQueue queue{[this](std::exception_ptr const& error) { OnException(error); }};
	std::shared_ptr<UiTimerHost> timer_host = aegisub::gacui::CreateUiTimerHost(
		[this](std::exception_ptr const& error) { OnException(error); });
	AppRuntime runtime;
	agi::ui::UiActivationScope activation;
	agi::ui::Lifetime test_lifetime = agi::ui::MakeLifetime();
	std::unique_ptr<UiTimer> stopped_timer;
	std::unique_ptr<UiTimer> restarted_timer;
	std::unique_ptr<UiTimer> destroyed_timer;
	std::unique_ptr<UiTimer> once_timer;
	std::unique_ptr<UiTimer> repeating_timer;
	std::unique_ptr<UiTimer> throwing_timer;
	std::vector<int> queue_order;
	std::vector<std::string> exceptions;
	int stopped_calls = 0;
	int restarted_calls = 0;
	int destroyed_calls = 0;
	int once_calls = 0;
	int repeating_calls = 0;
	int rejected_successors = 0;
	bool worker_was_main = true;
	bool restart_boundary_reached = false;
	bool finishing = false;
	bool completed = false;
	bool cleaning_up = false;
	std::string failure;

	void Pass(char const *name) {
		report << "PASS " << name << '\n'
			   << std::flush;
	}

	void VerifyMainThread() const {
		Require(std::this_thread::get_id() == main_thread, "A host callback ran off the GUI thread");
		Require(agi::dispatch::IsMainThread(), "The installed dispatcher did not recognize the GUI thread");
	}

	[[nodiscard]] AppRuntimeInitOptions Options() const {
		AppRuntimeInitOptions options;
		options.shell_mode = RuntimeShellMode::Gui;
		options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
		options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
		options.path_overrides.allow_portable_config = false;
		options.main_queue_hooks = queue.Hooks();
		options.ui_timer_host = timer_host;
		options.initialize_commands = false;
		options.initialize_ui_locale = false;
		options.register_automation_script_factory = false;
		options.warm_subtitles_provider_font_cache = false;
		options.register_export_filters = false;
		options.install_png_handler = false;
		return options;
	}

	void VerifyReset() const {
		Require(!runtime.IsInitialized(), "Runtime remained initialized after cleanup");
		Require(GetRuntimeShellMode() == RuntimeShellMode::Unknown, "Runtime shell mode was not reset");
		Require(!config::opt && !config::mru, "Configuration objects survived runtime cleanup");
		Require(!config::global_scripts && !config::automation_debug_service, "Application services survived cleanup");
		Require(!GetUiTimerHost(), "The timer host remained globally installed");
		Require(!agi::log::log, "The process logger survived runtime cleanup");
		Require(!agi::dispatch::IsMainThread(), "The dispatcher retained its GUI-thread hook");
	}

	void InitializeRuntime() {
		std::filesystem::create_directories(profile / "user");
		std::filesystem::create_directories(profile / "local");
		{
			std::ofstream config_file(profile / "user" / "config.json");
			config_file << R"({"App":{"First Start":false,"Language":"en_US"},"Audio":{"Volume":37}})";
			Require(static_cast<bool>(config_file), "Could not seed the isolated configuration");
		}

		std::string error;
		for (bool request_commands : {true, false}) {
			auto missing_hook_options = Options();
			missing_hook_options.initialize_commands = request_commands;
			missing_hook_options.register_automation_script_factory = !request_commands;
			Require(!runtime.Initialize(std::move(missing_hook_options), error), "A requested capability was silently disabled instead of rejecting missing hooks");
			auto const expected = request_commands
									  ? "AppRuntime requested commands without initialization and cleanup host hooks."
									  : "AppRuntime requested an automation script factory without a host hook.";
			Require(error == expected, "Missing host capability failed for an unexpected reason: " + error);
			VerifyReset();
		}
		Pass("RuntimeRejectsRequestedCapabilitiesWithoutHostHooks");

		auto failing_options = Options();
		failing_options.install_png_handler = true;
		bool reached_late_hook = false;
		failing_options.optional_facility_host.install_png_image_handler = [&] {
			Require(config::opt && config::mru && agi::log::log, "Failure injection ran before configuration and logging existed");
			Require(GetUiTimerHost() == timer_host, "Failure injection ran before the timer host was installed");
			reached_late_hook = true;
			throw std::runtime_error("intentional late initialization failure");
		};
		Require(!runtime.Initialize(std::move(failing_options), error), "The injected startup failure was ignored");
		Require(reached_late_hook && error == "intentional late initialization failure", "Startup failed for an unexpected reason: " + error);
		VerifyReset();

		error.clear();
		auto initialized = runtime.Initialize(Options(), error);
		Require(initialized, "The same runtime could not initialize after rollback: " + error);
		Require(runtime.IsInitialized() && IsGuiRuntimeShell(), "The real GUI runtime did not initialize");
		Require(config::opt && config::mru && agi::log::log, "Real runtime services were not created");
		Require(GetUiTimerHost() == timer_host, "The real runtime did not install the GacUI timer host");
		Pass("RuntimeFailureRollsBackAndReinitializes");

		Require(config::path->Decode("?user") == profile / "user", "The runtime used a different user profile");
		Require(config::path->Decode("?local") == profile / "local", "The runtime used a different local profile");
		Require(OPT_GET("Audio/Volume")->GetInt() == 37, "The runtime did not read the isolated sentinel configuration");
		Pass("RuntimeUsesIsolatedProfile");

		auto *original_options = config::opt;
		auto duplicate_options = Options();
		duplicate_options.shell_mode = RuntimeShellMode::Headless;
		Require(!runtime.Initialize(std::move(duplicate_options), error), "Duplicate initialization was accepted");
		Require(error == "AppRuntime is already initialized", "Duplicate initialization failed for an unexpected reason");
		Require(runtime.IsInitialized() && IsGuiRuntimeShell() && config::opt == original_options,
				"Duplicate initialization changed the active runtime");
		runtime.Shutdown();
		VerifyReset();
		Require(runtime.Initialize(Options(), error), "A successfully shut-down runtime could not restart");
		Require(OPT_GET("Audio/Volume")->GetInt() == 37, "Restart did not retain the isolated configuration");
		Pass("RuntimeRejectsDuplicateInitializationAndRestartsAfterShutdown");
	}

	void OnException(std::exception_ptr const& error) {
		if (cleaning_up)
			return;
		try {
			std::rethrow_exception(error);
		}
		catch (std::exception const& exception) {
			std::string message = exception.what();
			if (finishing && message == "GacUI main queue is closed") {
				++rejected_successors;
				return;
			}
			if (message == "queue failure" || message == "timer failure") {
				exceptions.push_back(std::move(message));
				queue.Hooks().invoke_main([this] { TryFinish(); });
				return;
			}
			failure = std::move(message);
		}
		catch (...) {
			failure = "An unexpected non-standard callback exception reached the host";
		}
		window->Close();
	}

	void QueueCallbacks() {
		auto hooks = queue.Hooks();
		std::thread worker([&, hooks] {
			worker_was_main = hooks.is_main_thread();
			hooks.invoke_main([this] {
				VerifyMainThread();
				queue_order.push_back(1);
			});
			hooks.invoke_main([] { throw std::runtime_error("queue failure"); });
			hooks.invoke_main([this] {
				VerifyMainThread();
				queue_order.push_back(2);
			});
		});
		worker.join();
	}

	void CheckNativeAsyncNestedDrains() {
		using vl::presentation::INativeDelay;
		using vl::presentation::SharedAsyncService;
		VerifyMainThread();
		{
			SharedAsyncService service;
			std::vector<int> order;
			int ordinary_calls = 0;
			int delayed_calls = 0;
			auto delayed = service.DelayExecuteInMainThread([&] {
				Require(++delayed_calls == 1, "A due timer was claimed more than once by nested drains");
				order.push_back(2);
			},
															0);
			service.InvokeInMainThread(nullptr, [&] {
				Require(++ordinary_calls == 1, "The ordinary callback reentered itself during a nested drain");
				order.push_back(1);
				Require(delayed->GetStatus() == INativeDelay::Pending, "Snapshotting a due timer prematurely claimed it before an ordinary callback");
				service.ExecuteAsyncTasks();
				Require(delayed_calls == 1, "An ordinary callback's nested drain could not execute an already-due timer");
				Require(delayed->GetStatus() == INativeDelay::Executed, "The nested drain left its completed timer pending or executing");
				order.push_back(3);
			});
			service.ExecuteAsyncTasks();
			Require(order == std::vector<int>({1, 2, 3}), "An already-due timer was postponed until after its nested ordinary caller returned");
			service.ExecuteAsyncTasks();
			Require(ordinary_calls == 1 && delayed_calls == 1 && order == std::vector<int>({1, 2, 3}),
					"An outer or later drain repeated work already completed by the nested drain");
		}
		{
			SharedAsyncService service;
			std::vector<int> order;
			int first_calls = 0;
			int second_calls = 0;
			auto first = service.DelayExecuteInMainThread([&] {
				Require(++first_calls == 1, "The first due timer ran more than once");
				order.push_back(2);
			},
														  0);
			vl::Ptr<INativeDelay> second;
			second = service.DelayExecuteInMainThread([&] {
				Require(++second_calls == 1, "A delayed callback's nested drain reentered the currently executing timer");
				order.push_back(1);
				Require(second->GetStatus() == INativeDelay::Executing, "A running delayed callback was not marked executing");
				Require(first->GetStatus() == INativeDelay::Pending, "Another due timer was removed before the current delayed callback could drain it");
				service.ExecuteAsyncTasks();
				Require(first_calls == 1 && first->GetStatus() == INativeDelay::Executed,
						"A delayed callback's nested drain could not claim another already-due timer");
				order.push_back(3);
			},
													  0);
			service.ExecuteAsyncTasks();
			Require(order == std::vector<int>({1, 2, 3}), "Due timers lost their reverse-registration order or nested execution order");
			Require(first->GetStatus() == INativeDelay::Executed && second->GetStatus() == INativeDelay::Executed,
					"Nested delayed callbacks did not both reach the executed state");
			service.ExecuteAsyncTasks();
			Require(first_calls == 1 && second_calls == 1 && order == std::vector<int>({1, 2, 3}),
					"A previously claimed due timer survived into a later drain");
		}
		Pass("NativeAsyncNestedDrainsExecuteDueTimersExactlyOnce");
	}

	void CheckNativeAsyncPendingDelays() {
		using vl::presentation::INativeDelay;
		using vl::presentation::SharedAsyncService;
		{
			SharedAsyncService service;
			int ordinary_calls = 0;
			int cancelled_calls = 0;
			int postponed_calls = 0;
			auto cancelled = service.DelayExecuteInMainThread([&] { ++cancelled_calls; }, 0);
			auto postponed = service.DelayExecuteInMainThread([&] { ++postponed_calls; }, 0);
			service.InvokeInMainThread(nullptr, [&] {
				++ordinary_calls;
				Require(cancelled->Cancel(), "An ordinary callback could not cancel a due timer before its actual claim");
				Require(postponed->Delay(60000), "An ordinary callback could not postpone a due timer before its actual claim");
			});
			service.ExecuteAsyncTasks();
			Require(ordinary_calls == 1 && cancelled_calls == 0 && postponed_calls == 0,
					"A cancelled or postponed timer still ran from the outer due snapshot");
			Require(cancelled->GetStatus() == INativeDelay::Canceled && postponed->GetStatus() == INativeDelay::Pending,
					"Cancellation or postponement did not preserve the correct timer status");
			service.ExecuteAsyncTasks();
			Require(cancelled_calls == 0 && postponed_calls == 0, "A later immediate drain ignored the new future deadline");
			Require(postponed->Cancel(), "The postponed pending timer could not be cancelled for cleanup");
			Require(postponed->GetStatus() == INativeDelay::Canceled, "The postponed timer remained pending after cancellation");
			service.ExecuteAsyncTasks();
			Require(cancelled_calls == 0 && postponed_calls == 0, "A cancelled timer was delivered during final cleanup");
		}
		// Cover successors posted from both ordinary and delayed callbacks. A
		// newly due timer belongs to the next entry snapshot unless the callback
		// explicitly enters a nested drain; no wall-clock waiting is required.
		for (bool ordinary_parent : {false, true}) {
			for (bool nested : {false, true}) {
				SharedAsyncService service;
				std::vector<int> order;
				int parent_calls = 0;
				int child_calls = 0;
				vl::Ptr<INativeDelay> child;
				auto create_child = [&] {
					Require(++parent_calls == 1, "A timer-producing callback reentered or repeated");
					order.push_back(1);
					child = service.DelayExecuteInMainThread([&] {
						Require(++child_calls == 1, "A newly-created due timer ran more than once");
						order.push_back(2);
					},
															 0);
					if (nested)
						service.ExecuteAsyncTasks();
					Require(child_calls == (nested ? 1 : 0), "A new due timer did not follow explicit nested-drain semantics");
					order.push_back(3);
				};
				vl::Ptr<INativeDelay> parent;
				if (ordinary_parent)
					service.InvokeInMainThread(nullptr, create_child);
				else
					parent = service.DelayExecuteInMainThread(create_child, 0);
				service.ExecuteAsyncTasks();
				Require(parent_calls == 1, "The timer-producing callback did not execute");
				Require(child_calls == (nested ? 1 : 0), "The outer drain chased a newly-created timer beyond its entry snapshot");
				Require(order == (nested ? std::vector<int>({1, 2, 3}) : std::vector<int>({1, 3})),
						"The new timer executed on the wrong side of its parent's return");
				Require(child->GetStatus() == (nested ? INativeDelay::Executed : INativeDelay::Pending),
						"The newly-created timer has an incorrect state after the outer drain");
				service.ExecuteAsyncTasks();
				Require(parent_calls == 1 && child_calls == 1 && child->GetStatus() == INativeDelay::Executed,
						"The next drain failed to execute the pending child exactly once");
				Require(order == (nested ? std::vector<int>({1, 2, 3}) : std::vector<int>({1, 3, 2})),
						"The next drain lost or repeated a new timer callback");
				service.ExecuteAsyncTasks();
				Require(parent_calls == 1 && child_calls == 1, "Completed successor work remained queued after two drains");
			}
		}
		Pass("NativeAsyncPendingDelaysRespectCancellationRescheduleAndEntrySnapshot");
	}

	void ScheduleTimers() {
		stopped_timer = timer_host->CreateTimer([this] { ++stopped_calls; });
		restarted_timer = timer_host->CreateTimer([this] {
			VerifyMainThread();
			Require(restart_boundary_reached, "The expired timer callback ran before the replacement generation reached a new event-loop turn");
			++restarted_calls;
			Require(!restarted_timer->IsRunning(), "A completed one-shot timer was still running");
			TryFinish();
		});
		destroyed_timer = timer_host->CreateTimer([this] { ++destroyed_calls; });
		stopped_timer->StartOnce(0);
		restarted_timer->StartOnce(0);
		destroyed_timer->StartOnce(0);

		// These zero-delay callbacks are already due when the main job cancels
		// them. Native pending-state checks and the host's generation/lifetime
		// guards must both prevent delivery of the old callbacks.
		queue.Hooks().invoke_main([this] {
			stopped_timer->Stop();
			Require(!stopped_timer->IsRunning(), "Stop did not disarm the timer");
			restarted_timer->StartOnce(25);
			Require(restarted_timer->IsRunning(), "Restart did not arm the replacement timer");
			destroyed_timer.reset();
			queue.Hooks().invoke_main([this] { restart_boundary_reached = true; });
		});

		once_timer = timer_host->CreateTimer([this] {
			VerifyMainThread();
			++once_calls;
			Require(!once_timer->IsRunning(), "One-shot callback observed a still-running timer");
			TryFinish();
		});
		once_timer->StartOnce(10);
		repeating_timer = timer_host->CreateTimer([this] {
			VerifyMainThread();
			Require(repeating_timer->IsRunning(), "A repeating timer disarmed before Stop");
			if (++repeating_calls == 3) {
				repeating_timer->Stop();
				Require(!repeating_timer->IsRunning(), "Repeating timer Stop did not disarm it");
			}
			TryFinish();
		});
		repeating_timer->StartRepeating(10);
		throwing_timer = timer_host->CreateTimer([] { throw std::runtime_error("timer failure"); });
		throwing_timer->StartOnce(10);
	}

	void TryFinish() {
		if (cleaning_up || !failure.empty() || finishing || restarted_calls == 0 || once_calls == 0 || repeating_calls < 3 || exceptions.size() < 2)
			return;
		finishing = true;
		VerifyMainThread();
		Require(!worker_was_main, "The host misidentified the worker as the GUI thread");
		Require(queue_order == std::vector<int>({1, 2}), "Main queue order or exception recovery was incorrect");
		Require(exceptions == std::vector<std::string>({"queue failure", "timer failure"}), "Host exceptions were lost, duplicated, or reordered");
		Pass("MainQueueDispatchesAndContainsExceptions");
		Require(once_calls == 1 && repeating_calls == 3, "One-shot or repeating callbacks ran an incorrect number of times");
		Pass("UiTimersRunOnMainThreadAndContainExceptions");
		Require(stopped_calls == 0 && destroyed_calls == 0 && restarted_calls == 1, "An invalidated native timer callback was delivered");
		Pass("UiTimerStopRestartAndDestructionRejectExpiredCallbacks");

		int inactive_calls = 0;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [&] { ++inactive_calls; });
		activation.Deactivate();
		queue.Flush();
		Require(inactive_calls == 0, "A deactivated UI received a late callback");
		Pass("DeactivatedUiRejectsQueuedCallbacks");
		CheckInactiveDialogServices();

		stopped_timer.reset();
		restarted_timer.reset();
		once_timer.reset();
		repeating_timer.reset();
		throwing_timer.reset();
		OPT_SET("Audio/Volume")->SetInt(73);
		runtime.Shutdown();
		VerifyReset();
		agi::Options saved(profile / "user" / "config.json", R"({"Audio":{"Volume":0}})", agi::Options::FLUSH_SKIP);
		saved.ConfigUser();
		Require(saved.Get("Audio/Volume")->GetInt() == 73, "Shutdown did not persist the isolated configuration");
		Pass("RuntimeShutdownPersistsAndResets");

		int drained_calls = 0;
		int successor_calls = 0;
		auto hooks = queue.Hooks();
		hooks.invoke_main([&] { hooks.invoke_main([&] { ++successor_calls; }); });
		hooks.invoke_main([&] { ++drained_calls; });
		queue.Close();
		Require(drained_calls == 1, "Closing the queue did not drain already accepted work");
		Require(rejected_successors == 1 && successor_calls == 0, "Closing the queue accepted a successor or abandoned accepted work");
		queue.Close();
		bool rejected = false;
		try {
			hooks.invoke_main([] {});
		}
		catch (std::logic_error const&) {
			rejected = true;
		}
		Require(rejected, "The closed queue silently accepted a new callback");
		vl::presentation::controls::GetApplication()->InvokeInMainThread(window.get(), [this, lifetime = agi::ui::WeakLifetime(test_lifetime)] {
			if (lifetime.expired())
				return;
			// Previously queued native wakeups have now run against the closed
			// host, while the window and framework are still alive.
			Pass("ShutdownOrderDrainsThenClosesQueue");
			completed = true;
			window->Close();
		});
	}

	void CheckInactiveDialogServices() {
		agi::ui::UiActivationScope lifetime;
		auto owner = std::make_unique<vl::presentation::controls::GuiWindow>(vl::presentation::theme::ThemeName::Window);
		auto notifications = aegisub::gacui::CreateNotificationSink(*owner, lifetime.GetLifetime());
		auto interactions = aegisub::gacui::CreateInteractionSink(*owner, lifetime.GetLifetime());
		auto files = aegisub::gacui::CreateFileDialogService(*owner, lifetime.GetLifetime());
		lifetime.Deactivate();
		owner.reset();
		auto const original_directory = std::filesystem::current_path();
		OPT_SET("Path/Last/Video")->SetString("unchanged-dialog-directory");
		notifications->ShowInfo("Inactive", "Do not display");
		notifications->ShowWarning("Inactive", "Do not display");
		notifications->ShowError("Inactive", "Do not display");
		for (auto const& [buttons, expected] : {
				 std::pair{agi::InteractionButtons::Ok, agi::InteractionResult::Ok},
				 std::pair{agi::InteractionButtons::OkCancel, agi::InteractionResult::Cancel},
				 std::pair{agi::InteractionButtons::YesNo, agi::InteractionResult::No},
				 std::pair{agi::InteractionButtons::YesNoCancel, agi::InteractionResult::Cancel}}) {
			Require(interactions->Request({.buttons = buttons}) == expected, "An inactive interaction returned an unsafe default");
		}
		Require(files->RequestOpenFile({.option_name = "Path/Last/Video"}).empty(), "An inactive open dialog returned a file");
		Require(files->RequestOpenFiles({.option_name = "Path/Last/Video"}).empty(), "An inactive multi-open dialog returned files");
		Require(files->RequestSaveFile({.option_name = "Path/Last/Video"}).empty(), "An inactive save dialog returned a file");
		Require(files->RequestSelectDirectory({}).empty(), "An inactive directory dialog returned a directory");
		Require(OPT_GET("Path/Last/Video")->GetString() == "unchanged-dialog-directory", "An inactive dialog changed the directory option");
		Require(std::filesystem::current_path() == original_directory, "An inactive dialog changed the working directory");
		Pass("InactiveDialogServicesDoNotUseDestroyedOwnerOrMutateState");
	}

	public:
	~RuntimeSmoke() {
		// Failure paths also drain while all callback captures are still alive.
		// The worker has been joined; pending test work cannot advance completion.
		cleaning_up = true;
		test_lifetime.reset();
		activation.Deactivate();
		queue.Close();
	}

	void Run() {
		Require(static_cast<bool>(report), "Could not create the smoke result report");
		window = std::make_unique<vl::presentation::controls::GuiWindow>(vl::presentation::theme::ThemeName::Window);
		window->SetText(L"AegisubGac runtime smoke");
		window->SetClientSize(vl::presentation::Size(480, 320));
		InitializeRuntime();
		CheckNativeAsyncNestedDrains();
		CheckNativeAsyncPendingDelays();
		QueueCallbacks();
		ScheduleTimers();
		vl::presentation::controls::GetApplication()->Run(window.get());
		Require(failure.empty(), failure);
		Require(completed, "The event loop exited before the runtime checks completed");
		report << "STATUS passed\n"
			   << std::flush;
	}
};

}

void GuiMain() {
	try {
		RuntimeSmoke smoke;
		smoke.Run();
	}
	catch (std::exception const& error) {
		std::ofstream report("runtime-result.txt", std::ios::app);
		report << "STATUS failed\n"
			   << error.what() << '\n';
	}
	catch (...) {
		std::ofstream report("runtime-result.txt", std::ios::app);
		report << "STATUS failed\nUnexpected non-standard smoke exception\n";
	}
}
