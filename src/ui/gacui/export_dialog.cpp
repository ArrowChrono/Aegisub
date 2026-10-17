#include "export_dialog.h"
#include "localization.h"
#include "AegisubExport.h"
#include "ass_file.h"
#include "automation_parameter_dialog.h"
#include "automation/automation_ui.h"
#include "ebu_export_options_dialog.h"
#include "keyboard_shortcuts.h"
#include "single_choice_dialog.h"
#include "subtitle_format.h"
#include "ui_services.h"
#include <libaegisub/charset_conv.h>
#include <libaegisub/exception.h>
#include <libaegisub/format.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
vl::WString Wide(std::string const& text) { return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size()))); }
std::string Utf8(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
class ExportWindow final : public generated::ExportWindow {
	public:
#define EXPOSE(name) using generated::ExportWindow::name
	EXPOSE(filters);
	EXPOSE(description);
	EXPOSE(encoding);
	EXPOSE(encodings);
	EXPOSE(input);
	EXPOSE(output);
	EXPOSE(variable);
	EXPOSE(constant);
	EXPOSE(reverse);
	EXPOSE(up);
	EXPOSE(down);
	EXPOSE(all);
	EXPOSE(none);
	EXPOSE(fromVideo);
	EXPOSE(accept);
	EXPOSE(cancel);
	EXPOSE(help);
	EXPOSE(framerateGroup);
	EXPOSE(scriptGroup);
#undef EXPOSE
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
};
class ExportChoiceSink final : public agi::SingleChoiceInteractionSink {
	std::stop_token stop;
	agi::ui::WeakLifetime lifetime;
	std::function<void(agi::SingleChoiceInteractionRequest const&, std::function<void(std::optional<int>)>)> show;

	public:
	std::atomic<bool> cancelled = false;
	ExportChoiceSink(std::stop_token stop, agi::ui::WeakLifetime lifetime, decltype(show) show) : stop(std::move(stop)), lifetime(std::move(lifetime)), show(std::move(show)) {}
	std::optional<int> RequestSingleChoice(agi::SingleChoiceInteractionRequest const& request) override {
		struct Reply {
			std::mutex mutex;
			std::condition_variable_any changed;
			bool answered = false;
			std::optional<int> choice;
		};
		auto reply = std::make_shared<Reply>();
		if (stop.stop_requested()) {
			cancelled = true;
			return {};
		}
		agi::ui::MainAsyncIfAlive(lifetime, [request, reply, show = show, stop = stop] {
			if (stop.stop_requested())
				return;
			show(request, [reply, count = request.choices.size()](auto selection) {
				std::scoped_lock lock(reply->mutex);
				reply->choice = selection && *selection >= 0 && std::cmp_less(*selection, count) ? selection : std::nullopt;
				reply->answered = true;
				reply->changed.notify_all();
			});
		});
		std::unique_lock lock(reply->mutex);
		if (!reply->changed.wait(lock, stop, [&] { return reply->answered; })) {
			cancelled = true;
			return {};
		}
		if (stop.stop_requested() || !reply->choice) {
			cancelled = true;
			return {};
		}
		return reply->choice;
	}
};
std::optional<EbuExportSettings> RequestEbuSettings(std::stop_token const& stop, agi::ui::WeakLifetime lifetime,
													std::function<void(std::function<void(std::optional<EbuExportSettings>, std::exception_ptr)>)> show) {
	struct Reply {
		std::mutex mutex;
		std::condition_variable_any changed;
		bool answered = false;
		std::optional<EbuExportSettings> settings;
		std::exception_ptr error;
	};
	auto reply = std::make_shared<Reply>();
	if (stop.stop_requested())
		return {};
	agi::ui::MainAsyncIfAlive(std::move(lifetime), [show = std::move(show), reply, stop] {
		if (stop.stop_requested())
			return;
		show([reply](auto settings, std::exception_ptr const& error) {
			std::scoped_lock lock(reply->mutex);
			reply->settings = std::move(settings);
			reply->error = error;
			reply->answered = true;
			reply->changed.notify_all();
		});
	});
	std::unique_lock lock(reply->mutex);
	if (!reply->changed.wait(lock, stop, [&] { return reply->answered; }) || stop.stop_requested())
		return {};
	if (reply->error)
		std::rethrow_exception(reply->error);
	return std::move(reply->settings);
}
}
ExportDialog::ExportDialog(ExportSettings initial, agi::vfr::Framerate const& fps,
						   std::function<std::shared_ptr<AssFile>()> prepare, std::function<void(ExportSettings const&, bool)> persist, std::function<void()> completed, AutomationExportContext automation)
	: settings(std::move(initial)), accepted_automation_settings(settings.automation_settings), automation(std::move(automation)), project_fps(fps), prepare(std::move(prepare)), persist(std::move(persist)), completed(std::move(completed)) {
	auto layout = std::make_unique<ExportWindow>();
	BindLocalization(*layout);
#define MAP(name) controls.emplace(#name, layout->name)
	MAP(filters);
	MAP(description);
	MAP(encoding);
	MAP(encodings);
	MAP(input);
	MAP(output);
	MAP(variable);
	MAP(constant);
	MAP(reverse);
	MAP(up);
	MAP(down);
	MAP(all);
	MAP(none);
	MAP(fromVideo);
	MAP(accept);
	MAP(cancel);
	MAP(help);
	MAP(framerateGroup);
	MAP(scriptGroup);
#undef MAP
	for (auto const& encoding : agi::charset::GetEncodingsList<std::vector<std::string>>())
		layout->encodings->GetItems()
			.Add(vl::Ptr(new list::TextItem(Wide(encoding))));
	for (vl::vint i = 0; i < layout->encodings->GetItems().Count(); ++i)
		if (Utf8(layout->encodings->GetItems().Get(i)->GetText()) == settings.encoding)
			layout->encoding->SetSelectedIndex(i);
	layout->input->SetText(Wide(settings.input_rate));
	layout->output->SetText(Wide(settings.output_rate));
	layout->variable->SetAutoSelection(false);
	layout->constant->SetAutoSelection(false);
	layout->variable->SetEnabled(project_fps.IsVFR());
	layout->fromVideo->SetEnabled(project_fps.IsLoaded());
	layout->variable->SetSelected(settings.variable);
	layout->constant->SetSelected(!settings.variable);
	layout->reverse->SetSelected(settings.reverse);
	window = std::move(layout);
	files = CreateFileDialogService(*window, activation.GetLifetime());
	interactions = CreateInteractionSink(*window, activation.GetLifetime());
	auto *form = static_cast<ExportWindow *>(window.get());
	for (auto const& entry : settings.filters) {
		auto item = vl::Ptr(new list::TextItem(Wide(entry.filter == ExportFilter::Automation ? entry.script_name : _(ExportFilterName(entry)))));
		item->SetChecked(entry.checked);
		form->filters->GetItems().Add(item);
	}
	Listen(form->filters->ItemChecked, [this](auto *, auto&) { if(!syncing) { Read(); Refresh(); } });
	Listen(form->filters->SelectionChanged, [this](auto *, auto&) { if(!syncing) Refresh(); });
	Listen(form->up->Clicked, [this](auto *, auto&) { Move(-1); });
	Listen(form->down->Clicked, [this](auto *, auto&) { Move(1); });
	for (auto [button, value] : {std::pair{form->all, true}, std::pair{form->none, false}})
		Listen(button->Clicked, [this, value](auto *, auto&) {
			if (busy || child)
				return;
			Read();
			for (auto& entry : settings.filters)
				entry.checked = value;
			auto *form = static_cast<ExportWindow *>(window.get());
			syncing = true;
			for (std::size_t i = 0; i < settings.filters.size(); ++i)
				form->filters->GetItems().Get(i)->SetChecked(value);
			syncing = false;
			Refresh();
		});
	Listen(form->constant->Clicked, [this](auto *, auto&) { auto*f=static_cast<ExportWindow*>(window.get()); f->constant->SetSelected(true); f->variable->SetSelected(false); });
	Listen(form->variable->Clicked, [this](auto *, auto&) { auto*f=static_cast<ExportWindow*>(window.get()); f->constant->SetSelected(false); f->variable->SetSelected(true); });
	Listen(form->fromVideo->Clicked, [this](auto *, auto&) { if(project_fps.IsLoaded()) static_cast<ExportWindow*>(window.get())->input->SetText(Wide(agi::format("%g",project_fps.FPS()))); });
	Listen(form->accept->Clicked, [this](auto *, auto&) { Accept(); });
	Listen(form->cancel->Clicked, [this](auto *, auto&) { Cancel(); });
	Listen(form->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"http://docs.aegisub.org/3.2/Export/", nullptr, nullptr, SW_SHOWNORMAL); });
	Listen(window->WindowClosing, [this](auto *, GuiRequestEventArgs& args) { if(busy||child) args.cancel=true; });
	keyboard = std::make_unique<KeyboardShortcuts>(*window, [this](NativeWindowKeyInfo const& info) {
		if (info.ctrl || info.alt || info.shift || info.osSuper)
			return false;
		if (info.code == VKEY::KEY_ESCAPE) {
			Cancel();
			return true;
		}
		if (info.code == VKEY::KEY_RETURN) {
			Accept();
			return true;
		}
		return false;
	});
	Refresh();
}
ExportDialog::~ExportDialog() {
	activation.Deactivate();
	worker.request_stop();
	ebu_options.reset();
	choice.reset();
	if (worker.joinable())
		worker.join();
	script_forms.clear();
	script_models.clear();
	completed = {};
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		busy = false;
		child = false;
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	keyboard.reset();
	for (auto& detach : disconnect)
		detach();
}
void ExportDialog::PersistPreferences(bool attempted) {
	auto preferences = settings;
	preferences.automation_settings = accepted_automation_settings;
	persist(preferences, attempted);
}
void ExportDialog::Read() {
	auto *f = static_cast<ExportWindow *>(window.get());
	for (std::size_t i = 0; i < settings.filters.size(); ++i)
		settings.filters[i].checked = f->filters->GetItems().Get(i)->GetChecked();
	settings.input_rate = Utf8(f->input->GetText());
	settings.output_rate = Utf8(f->output->GetText());
	settings.variable = f->variable->GetSelected();
	settings.reverse = f->reverse->GetSelected();
	auto index = f->encoding->GetSelectedIndex();
	if (index >= 0)
		settings.encoding = Utf8(f->encodings->GetItems().Get(index)->GetText());
}
void ExportDialog::Refresh() {
	auto *f = static_cast<ExportWindow *>(window.get());
	auto index = f->filters->GetSelectedItemIndex();
	auto const description = index >= 0 ? Wide(settings.filters.at(index).filter == ExportFilter::Automation ? settings.filters.at(index).script_description : _(ExportFilterDescription(settings.filters.at(index).filter))) : vl::WString();
	if (f->description->GetText() != description) {
		f->description->LoadTextAndClearUndoRedo(description);
		f->description->SetCaret(TextPos(0, 0), TextPos(0, 0));
		f->description->EnsureTextPositionVisible(TextPos(0, 0), true);
	}
	f->up->SetEnabled(!busy && !child && index > 0);
	f->down->SetEnabled(!busy && !child && index >= 0 && index + 1 < static_cast<int>(settings.filters.size()));
	bool checked = std::ranges::any_of(settings.filters, [](auto const& e) { return e.checked && e.filter == ExportFilter::TransformFramerate; });
	f->framerateGroup->SetVisible(checked);
	RefreshScriptConfiguration();
	f->scriptGroup->SetEnabled(!busy && !child);
	f->filters->SetEnabled(!busy && !child);
	f->all->SetEnabled(!busy && !child);
	f->none->SetEnabled(!busy && !child);
	f->framerateGroup->SetEnabled(!busy && !child);
	f->encoding->SetEnabled(!busy && !child);
	f->accept->SetEnabled(!busy && !child);
	f->cancel->SetEnabled(!busy && !child);
	window->ForceCalculateSizeImmediately();
	f->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
}
void ExportDialog::CreateScriptConfiguration(Automation4::AutomationExportFilter& filter) {
	if (script_models.contains(&filter))
		return;
	if (!automation.context.host || !automation.lifetime)
		throw agi::InvalidInputException(_("Automation export session is unavailable"));
	if (!configuration_snapshot) {
		if (!automation.configuration_snapshot)
			throw agi::InvalidInputException(_("Automation export configuration snapshot is unavailable"));
		configuration_snapshot = automation.configuration_snapshot();
		if (!configuration_snapshot)
			throw agi::InvalidInputException(_("Automation export configuration snapshot is unavailable"));
		configuration_snapshot->Properties.automation_settings = settings.automation_settings;
	}
	auto context = automation.context;
	context.ass = configuration_snapshot.get();
	auto model = filter.GenerateConfigDialog(context);
	if (!model) {
		script_models.emplace(&filter, model);
		return;
	}
	filter.LoadSettings(*configuration_snapshot, *model);
	auto form = std::make_unique<AutomationParameterDialog>(*model);
	auto *container = new GuiBoundsComposition;
	container->SetMinSizeLimitation(GuiGraphicsComposition::MinSizeLimitation::LimitToElementAndChildren);
	container->SetAlignmentToParent(Margin(8, 8, 8, 8));
	container->SetVisible(false);
	static_cast<ExportWindow *>(window.get())->scriptGroup->GetContainerComposition()->AddChild(container);
	form->Embed(*window, *container);
	script_containers.emplace(&filter, container);
	script_forms.emplace(&filter, std::move(form));
	script_models.emplace(&filter, std::move(model));
}
void ExportDialog::RefreshScriptConfiguration() {
	auto *f = static_cast<ExportWindow *>(window.get());
	auto index = f->filters->GetSelectedItemIndex();
	auto *script = index >= 0 ? settings.filters.at(index).script : nullptr;
	if (script && !busy && !child) {
		try {
			CreateScriptConfiguration(*script);
		}
		catch (...) {
			Error(std::current_exception());
			script = nullptr;
		}
	}
	visible_script = script && script_forms.contains(script) ? script : nullptr;
	for (auto const& [filter, container] : script_containers)
		container->SetVisible(filter == visible_script);
	f->scriptGroup->SetVisible(visible_script != nullptr);
	if (visible_script)
		f->scriptGroup->SetText(Wide(visible_script->Name()));
}
void ExportDialog::ReadScriptConfiguration() {
	for (auto const& entry : settings.filters) {
		if (!entry.checked || !entry.script)
			continue;
		CreateScriptConfiguration(*entry.script);
		auto const& model = script_models.at(entry.script);
		if (!model)
			continue;
		if (!script_forms.at(entry.script)->ReadBack())
			throw agi::InvalidInputException(_("Automation export parameters are invalid"));
		entry.script->SaveSettings(*configuration_snapshot, *model);
	}
	if (configuration_snapshot)
		settings.automation_settings = configuration_snapshot->Properties.automation_settings;
}
void ExportDialog::Move(int direction) {
	if (busy || child)
		return;
	Read();
	auto *f = static_cast<ExportWindow *>(window.get());
	int index = static_cast<int>(f->filters->GetSelectedItemIndex());
	int target = index + direction;
	if (index < 0 || target < 0 || std::cmp_greater_equal(target, settings.filters.size()))
		return;
	std::swap(settings.filters[index], settings.filters[target]);
	syncing = true;
	f->filters->GetItems().Clear();
	for (auto const& entry : settings.filters) {
		auto item = vl::Ptr(new list::TextItem(Wide(entry.filter == ExportFilter::Automation ? entry.script_name : _(ExportFilterName(entry)))));
		item->SetChecked(entry.checked);
		f->filters->GetItems().Add(item);
	}
	f->filters->SetSelected(target, true);
	syncing = false;
	Refresh();
}
void ExportDialog::Error(std::exception_ptr const& error) {
	std::string message;
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& e) {
		message = e.GetMessage();
	}
	catch (std::exception const& e) {
		message = e.what();
	}
	catch (...) {
		message = _("Unknown error");
	}
	child = true;
	interactions->Request({.title = _("Error exporting subtitles"), .message = message, .buttons = agi::InteractionButtons::Ok, .icon = agi::InteractionIcon::Error});
	child = false;
}
void ExportDialog::Accept() {
	if (!open || busy || child)
		return;
	try {
		Read();
		ReadScriptConfiguration();
		auto transform = ResolveExportFramerate(settings, project_fps);
		child = true;
		Refresh();
		agi::fs::path path;
		try {
			path = files->RequestSaveFile({.title = _("Export subtitles file"), .wildcard = SubtitleFormat::GetWildcards(1)});
		}
		catch (...) {
			child = false;
			Refresh();
			throw;
		}
		child = false;
		Refresh();
		if (path.empty()) {
			outcome = "save-cancelled";
			return;
		}
		auto snapshot = prepare();
		PersistPreferences(true);
		if (automation.refresh_context)
			automation.context = automation.refresh_context();
		else if (std::ranges::any_of(settings.filters, [](auto const& entry) { return entry.checked && entry.filter == ExportFilter::Automation; }))
			throw agi::InvalidInputException(_("Automation export context refresh is unavailable"));
		busy = true;
		outcome = "exporting";
		Refresh();
		auto weak = activation.GetLifetime();
		auto selected = settings;
		auto fps = project_fps;
		worker = std::jthread([this, weak, snapshot, path, selected, fps, transform](std::stop_token const& stop) {
			ExportOutput output;
			std::vector<ExportFilter> applied;
			std::exception_ptr error;
			bool cancelled = false;
			auto choices = std::make_shared<ExportChoiceSink>(stop, weak, [this](auto const& request, auto reply) {
				child = true;
				choice = std::make_unique<SingleChoiceDialog>(request, [this, reply = std::move(reply)](auto selected) {child=false;reply(selected); });
				choice->Show(*window);
			});
			try {
				if (stop.stop_requested())
					throw agi::UserCancelException("Export cancelled");
				output = ExportSubtitleSnapshot(*snapshot, path, selected, fps, transform, choices, [&](ExportFilter filter) { applied.push_back(filter); }, [this, weak, stop] { return RequestEbuSettings(stop, weak, [this, stop](auto const& reply) { ShowEbuOptions(stop, reply); }); }, [this](auto& filter, auto& subs) { filter.ProcessSubs(&subs, automation.context.host, {.native_parent = window.get()}); }, [&] { return stop.stop_requested() || choices->cancelled.load(); });
				cancelled = choices->cancelled.load();
			}
			catch (agi::UserCancelException const&) {
				cancelled = true;
			}
			catch (...) {
				error = std::current_exception();
			}
			agi::ui::MainAsyncIfAlive(weak, [this, error, cancelled, stop, applied, output, selected] {
				busy = false;
				if (stop.stop_requested())
					return;
				outcome = error ? "failed" : cancelled ? "cancelled"
													   : "exported";
				if (!error && !cancelled) {
					export_output = output;
					applied_filters = applied;
					if (accepted_automation_settings != selected.automation_settings) {
						accepted_automation_settings = selected.automation_settings;
						persist(selected, true);
					}
				}
				if (error)
					Error(error);
				window->Close();
			});
		});
	}
	catch (...) {
		busy = false;
		outcome = "failed";
		Error(std::current_exception());
		Refresh();
	}
}
void ExportDialog::ShowEbuOptions(std::stop_token const& stop, std::function<void(std::optional<EbuExportSettings>, std::exception_ptr)> const& reply) {
	try {
		child = true;
		ebu_options = std::make_unique<EbuExportOptionsDialog>(EbuExportSettings("Subtitle Format/EBU STL"), [this, stop, reply](auto settings) {
			child = false;
			try {
				if (stop.stop_requested())
					settings.reset();
				if (settings)
					settings->Save();
				reply(std::move(settings), {});
			}
			catch (...) {
				reply({}, std::current_exception());
			}
		});
		ebu_options->Show(*window);
	}
	catch (...) {
		ebu_options.reset();
		child = false;
		reply({}, std::current_exception());
	}
}
void ExportDialog::Cancel() {
	if (open && !busy && !child) {
		outcome = "cancelled";
		window->Close();
	}
}
void ExportDialog::Show(GuiWindow& owner) {
	open = true;
	window->MoveToScreenCenter();
	window->ShowModal(&owner, [this, weak = activation.GetLifetime()] {
		if (weak.expired())
			return;
		open = false;
		if (!activation.IsActive())
			return;
		Read();
		PersistPreferences(false);
		if (worker.joinable())
			worker.join();
		script_forms.clear();
		script_models.clear();
		visible_script = nullptr;
		for (auto& entry : settings.filters)
			entry.script = nullptr;
		automation = {};
		pending = true;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {pending=false;auto finish=std::move(completed);if(finish)finish(); });
	});
}
}
