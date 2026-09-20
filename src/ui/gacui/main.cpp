#include "runtime_host.h"
#include "subtitle_document.h"
#include "subtitle_grid.h"
#include "subtitle_loader.h"
#include "ui_services.h"

#include "app_runtime.h"
#include "automation_runtime_profile.h"
#include "ui_dispatch.h"
#include "version.h"

#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>

#include <GacUI.h>

#include <exception>
#include <memory>
#include <string>

namespace {

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

std::string DescribeException(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& exception) {
		return exception.GetMessage();
	}
	catch (std::exception const& exception) {
		return exception.what();
	}
	catch (std::string const& message) {
		return message;
	}
	catch (...) {
		return "Unhandled application error";
	}
}

}

void GuiMain() {
	using vl::presentation::Margin;
	using vl::presentation::Point;
	using vl::presentation::Rect;
	using vl::presentation::Size;
	using vl::presentation::compositions::GuiEventArgs;
	using vl::presentation::compositions::GuiGraphicsComposition;
	using vl::presentation::controls::GuiButton;
	using vl::presentation::controls::GuiLabel;
	using vl::presentation::controls::GuiMultilineTextBox;
	using vl::presentation::controls::GuiWindow;
	using vl::presentation::theme::ThemeName;

	// The document outlives all native row compositions which reference it.
	aegisub::gacui::SubtitleDocument document;
	auto window = std::make_unique<GuiWindow>(ThemeName::Window);
	window->SetText(L"AegisubGac | Core " + vl::atow(GetAegisubShortVersionString()));
	window->SetClientSize(Size(960, 640));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(640, 420));
	window->SetSizeBox(true);
	window->MoveToScreenCenter();

	agi::ui::UiActivationScope activation;
	auto notifications = aegisub::gacui::CreateNotificationSink(*window, activation.GetLifetime());
	auto interactions = aegisub::gacui::CreateInteractionSink(*window, activation.GetLifetime());
	auto report_error = [&](std::exception_ptr const& error) {
		notifications->ShowError("AegisubGac", DescribeException(error));
	};
	aegisub::gacui::MainQueue main_queue(report_error);
	auto timer_host = aegisub::gacui::CreateUiTimerHost(report_error);
	std::string error;
	auto profile = AutomationRuntimeProfile::Create({}, error);
	if (!error.empty()) {
		notifications->ShowError("Could not create temporary profile", error);
		return;
	}

	AppRuntime runtime;
	aegisub::gacui::SubtitleLoader loader;
	bool succeeded = false;
	auto cleanup = agi::make_scope_exit([&] {
		activation.Deactivate();
		loader.CancelAndWait();
		main_queue.Flush();
		runtime.Shutdown();
		main_queue.Close();
		profile.Complete(succeeded);
	});

	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.path_overrides = profile.PathOverrides();
	options.main_queue_hooks = main_queue.Hooks();
	options.ui_timer_host = timer_host;
	options.bootstrap_ui_host = {.notification_sink = notifications.get(), .interaction_sink = interactions.get(), .single_choice_sink = {}};
	// These wx editor capabilities are not yet exposed by the GacUI probe.
	options.initialize_commands = false;
	options.register_automation_script_factory = false;
	options.register_export_filters = false;
	options.warm_subtitles_provider_font_cache = false;
	options.install_png_handler = false;
	if (!runtime.Initialize(std::move(options), error)) {
		notifications->ShowError("Could not initialize runtime", error);
		return;
	}

	try {
		auto files = aegisub::gacui::CreateFileDialogService(*window, activation.GetLifetime());
		auto open = new GuiButton(ThemeName::Button);
		open->SetText(L"Open ASS / SSA...");
		open->GetBoundsComposition()->SetExpectedBounds(Rect(Point(12, 12), Size(170, 34)));
		window->AddChild(open);

		auto cancel = new GuiButton(ThemeName::Button);
		cancel->SetText(L"Cancel load");
		cancel->SetEnabled(false);
		cancel->GetBoundsComposition()->SetExpectedBounds(Rect(Point(194, 12), Size(110, 34)));
		window->AddChild(cancel);

		auto status = new GuiLabel(ThemeName::Label);
		status->SetText(L"Read-only | UTF-8 | Temporary profile");
		status->GetBoundsComposition()->SetAlignmentToParent(Margin(320, 21, 12, -1));
		window->AddChild(status);

		auto summary = new GuiLabel(ThemeName::Label);
		summary->GetBoundsComposition()->SetAlignmentToParent(Margin(12, -1, 12, 12));
		window->AddChild(summary);

		auto preview = new GuiMultilineTextBox(ThemeName::MultilineTextBox);
		preview->SetEditMode(vl::presentation::controls::GuiDocumentEditMode::Selectable);
		preview->GetBoundsComposition()->SetAlignmentToParent(Margin(12, -1, 12, 40));
		preview->GetBoundsComposition()->SetPreferredMinSize(Size(0, 104));
		window->AddChild(preview);

		auto update_selection = [&document, summary, preview] {
			summary->SetText(L"Read-only | Rows: " + vl::itow(document.RowCount()) + L" | Active: " + vl::itow(document.ActiveRow() + 1) + L" | Selected: " + vl::itow(static_cast<vl::vint>(document.SelectedRows().size())));
			auto rows = document.QueryRows(document.ActiveRow(), document.ActiveRow() < 0 ? 0 : 1);
			preview->LoadTextAndClearUndoRedo(rows.rows.empty() ? L"Open an ASS subtitle file to begin." : ToGac(rows.rows.front().text));
		};
		auto grid = new aegisub::gacui::SubtitleGrid(document, update_selection);
		grid->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 58, 12, 156));
		window->AddChild(grid);
		update_selection();

		cancel->Clicked.AttachLambda([&loader, cancel, status](GuiGraphicsComposition *, GuiEventArgs&) {
			loader.Cancel();
			cancel->SetEnabled(false);
			status->SetText(L"Cancelling load...");
		});
		open->Clicked.AttachLambda([&loader, &document, files, open, cancel, status, grid, owner = window.get(), lifetime = activation.GetLifetime(), report_error](GuiGraphicsComposition *, GuiEventArgs&) {
			try {
				agi::OpenFileDialogRequest request;
				request.title = "Open a subtitle file (read-only)";
				request.wildcard = "ASS / SSA subtitles (*.ass;*.ssa)|*.ass;*.ssa";
				auto path = files->RequestOpenFile(request);
				if (path.empty())
					return;
				loader.Start(path, [&document, open, cancel, status, grid, owner, lifetime, report_error, name = path.filename().wstring()](aegisub::gacui::SubtitleLoadResult const& result) {
					if (lifetime.expired())
						return;
					open->SetEnabled(true);
					cancel->SetEnabled(false);
					if (result.cancelled) {
						status->SetText(L"Load cancelled; document unchanged.");
						return;
					}
					if (result.error) {
						status->SetText(L"Load failed; document unchanged.");
						report_error(result.error);
						return;
					}
					document.Adopt(std::move(*result.document));
					grid->RefreshDocument();
					owner->SetText(L"AegisubGac | " + vl::WString(name.c_str()) + L" | Read-only");
					status->SetText(L"UTF-8 | Text preview limited to 4096 bytes");
				});
				open->SetEnabled(false);
				cancel->SetEnabled(true);
				status->SetText(L"Loading... (previous document remains available)");
			}
			catch (...) {
				report_error(std::current_exception());
			}
		});
		vl::presentation::controls::GetApplication()->Run(window.get());
		succeeded = true;
	}
	catch (...) {
		report_error(std::current_exception());
	}
}
