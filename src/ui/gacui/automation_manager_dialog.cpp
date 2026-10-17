#include "automation_manager_dialog.h"
#include "localization.h"
#include "AegisubAutomationManager.h"
#include "keyboard_shortcuts.h"
#include <GacUI.Windows.h>
#undef GetMessage
#include <libaegisub/exception.h>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class ManagerWindow final : public generated::AutomationManagerWindow {
	public:
	using generated::AutomationManagerWindow::add;
	using generated::AutomationManagerWindow::close;
	using generated::AutomationManagerWindow::help;
	using generated::AutomationManagerWindow::info;
	using generated::AutomationManagerWindow::reload;
	using generated::AutomationManagerWindow::remove;
	using generated::AutomationManagerWindow::rescan;
	using generated::AutomationManagerWindow::scripts;
	using generated::AutomationManagerWindow::status;
};
class InfoWindow final : public generated::AutomationManagerInfoWindow {
	public:
	using generated::AutomationManagerInfoWindow::close;
	using generated::AutomationManagerInfoWindow::copy;
	using generated::AutomationManagerInfoWindow::infoTextEditor;
};
vl::WString Wide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}
void Center(GuiWindow& window, GuiWindow& owner) {
	window.ForceCalculateSizeImmediately();
	window.SetClientSize(window.GetBoundsComposition()->GetCachedMinSize());
	auto bounds = owner.GetNativeWindow()->GetBounds();
	auto size = window.GetNativeWindow()->GetBounds().GetSize();
	window.SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
}
}
AutomationManagerDialog::AutomationManagerDialog(AutomationManagerActions callbacks, std::function<void()> done)
	: actions(std::move(callbacks)), completed(std::move(done)) {
	auto layout = std::make_unique<ManagerWindow>();
	BindLocalization(*layout);
	list = layout->scripts;
	controls = {{"scripts", list}, {"add", layout->add}, {"remove", layout->remove}, {"reload", layout->reload}, {"info", layout->info}, {"rescan", layout->rescan}, {"help", layout->help}, {"close", layout->close}, {"status", layout->status}};
	window = std::move(layout);
	auto details = std::make_unique<InfoWindow>();
	BindLocalization(*details);
	info_text = details->infoTextEditor;
	controls.emplace("infoText", info_text);
	controls.emplace("infoCopy", details->copy);
	controls.emplace("infoClose", details->close);
	info_window = std::move(details);
	notifications = CreateNotificationSink(*window, activation.GetLifetime());
	Listen(list->SelectionChanged, [this](auto *, auto&) { if (!syncing) UpdateDisplay(); });
	auto button = [&](char const *name, auto callback) { Listen(static_cast<GuiButton *>(controls.at(name))->Clicked, callback); };
	button("add", [this](auto *, auto&) { Run(actions.add); });
	button("rescan", [this](auto *, auto&) { Run(actions.rescan); });
	button("remove", [this](auto *, auto&) { if (auto row = Selected(); row && !row->is_global && actions.remove) { auto id = row->id; Run([this, id] { actions.remove(id); }); } });
	button("reload", [this](auto *, auto&) { if (auto row = Selected(); row && actions.reload) { auto id = row->id; Run([this, id] { actions.reload(id); }); } });
	button("info", [this](auto *, auto&) { if (open && !closing && !running && !state.busy) ShowInfo(); });
	button("help", [this](auto *, auto&) { Run(actions.help); });
	button("close", [this](auto *, auto&) { Close(); });
	button("infoCopy", [this](auto *, auto&) { CopyInfo(); });
	button("infoClose", [this](auto *, auto&) { info_window->Close(); });
	Listen(window->WindowClosing, [this](auto *, GuiRequestEventArgs& args) {
		if (activation.IsActive() && (running || state.busy || info_open)) {
			args.cancel = true;
			return;
		}
		closing = true;
		activation.Deactivate();
	});
	keyboard = std::make_unique<KeyboardShortcuts>(*window, [this](NativeWindowKeyInfo const& key) {
		if (!open || !window->GetEnabled() || key.ctrl || key.alt || key.shift || key.osSuper)
			return false;
		if (key.code == VKEY::KEY_ESCAPE || key.code == VKEY::KEY_RETURN) {
			Close();
			return true;
		}
		return false;
	});
	info_keyboard = std::make_unique<KeyboardShortcuts>(*info_window, [this](NativeWindowKeyInfo const& key) {
		if (!info_open || key.alt || key.shift || key.osSuper)
			return false;
		if (!key.ctrl && key.code == VKEY::KEY_ESCAPE) {
			info_window->Close();
			return true;
		}
		if (key.ctrl && key.code == VKEY::KEY_A) {
			info_text->SelectAll();
			return true;
		}
		return false;
	});
	Refresh();
}
AutomationManagerDialog::~AutomationManagerDialog() {
	activation.Deactivate();
	completion_activation.Deactivate();
	completed = {};
	keyboard.reset();
	info_keyboard.reset();
	for (auto target : {info_window.get(), window.get()})
		if (auto native = target->GetNativeWindow(); native && native->IsVisible()) {
			auto form = windows::GetWindowsForm(native);
			SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
		}
	Detach();
}
void AutomationManagerDialog::Detach() {
	for (auto& detach : disconnect)
		detach();
	disconnect.clear();
}
AutomationManagerRow const *AutomationManagerDialog::Selected() const {
	if (list->GetSelectedItems().Count() != 1)
		return nullptr;
	auto index = list->GetSelectedItems()[0];
	return index >= 0 && static_cast<std::size_t>(index) < state.rows.size() ? &state.rows[static_cast<std::size_t>(index)] : nullptr;
}
void AutomationManagerDialog::UpdateDisplay() {
	auto layout = static_cast<ManagerWindow *>(window.get());
	auto row = Selected();
	bool ready = !closing && !running && !state.busy && !info_open;
	layout->SetCanAdd(ready && static_cast<bool>(actions.add));
	layout->SetCanRemove(ready && row && !row->is_global && static_cast<bool>(actions.remove));
	layout->SetCanReload(ready && row && static_cast<bool>(actions.reload));
	layout->SetCanInfo(ready);
	layout->SetCanRescan(ready && static_cast<bool>(actions.rescan));
	layout->SetCanHelp(ready && static_cast<bool>(actions.help));
	layout->SetCanClose(ready);
	layout->SetFailedSelection(row && !row->loaded);
	std::string status = state.status;
	if (row && !row->loaded)
		status = _("Failed to load: ") + row->description.substr(0, row->description.find_first_of("\r\n"));
	else if (running || state.busy)
		status = _("Automation operation in progress");
	layout->SetStatusText(Wide(status));
}
void AutomationManagerDialog::SetSnapshot(AutomationManagerSnapshot snapshot) {
	if (closing)
		return;
	std::string selected;
	if (auto row = Selected())
		selected = row->id;
	syncing = true;
	state = std::move(snapshot);
	list->GetItems().Clear();
	vl::vint select = -1;
	for (auto const& row : state.rows) {
		auto item = vl::Ptr(new list::ListViewItem);
		item->SetText(row.is_global ? Tr("Global") : Tr("Local"));
		item->GetSubItems().Add(Wide(row.loaded ? row.name : _("[Failed] ") + row.name));
		item->GetSubItems().Add(Wide(row.filename));
		item->GetSubItems().Add(Wide(row.description.substr(0, row.description.find_first_of("\r\n"))));
		auto index = list->GetItems().Add(item);
		if (!selected.empty() && selected == row.id)
			select = index;
	}
	if (select >= 0)
		list->SetSelected(select, true);
	syncing = false;
	UpdateDisplay();
}
void AutomationManagerDialog::Refresh() {
	if (!closing && actions.snapshot)
		SetSnapshot(actions.snapshot());
}
void AutomationManagerDialog::Run(std::function<void()> const& action) {
	if (!open || closing || running || state.busy || info_open || !action)
		return;
	running = true;
	UpdateDisplay();
	try {
		action();
	}
	catch (agi::Exception const& error) {
		notifications->ShowError(_("Automation Manager"), error.GetMessage());
	}
	catch (std::exception const& error) {
		notifications->ShowError(_("Automation Manager"), error.what());
	}
	try {
		Refresh();
	}
	catch (agi::Exception const& error) {
		notifications->ShowError(_("Automation Manager"), error.GetMessage());
	}
	catch (std::exception const& error) {
		notifications->ShowError(_("Automation Manager"), error.what());
	}
	running = false;
	UpdateDisplay();
}
void AutomationManagerDialog::ShowInfo() {
	if (info_open)
		return;
	std::string text = state.info;
	if (auto row = Selected()) {
		if (!text.empty())
			text += "\n\n";
		text += row->info;
	}
	info_text->LoadTextAndClearUndoRedo(Wide(text));
	info_text->SetCaret(TextPos(0, 0), TextPos(0, 0));
	info_open = true;
	UpdateDisplay();
	Center(*info_window, *window);
	info_window->ShowModal(window.get(), [this] { info_open = false; if (activation.IsActive()) UpdateDisplay(); });
	info_text->SetFocused();
}
void AutomationManagerDialog::CopyInfo() {
	if (!info_open)
		return;
	info_text->SelectAll();
	auto writer = GetCurrentController()->ClipboardService()->WriteClipboard();
	if (writer)
		writer->SetText(info_text->GetText());
	if (!writer || !writer->Submit()) {
		notifications->ShowError(_("Automation Script Info"), _("Could not copy script information to the clipboard."));
	}
}
void AutomationManagerDialog::Show(GuiWindow& owner) {
	if (open || pending || closing)
		return;
	open = true;
	Center(*window, owner);
	window->ShowModal(&owner, [this] {
		open = false;
		if (!completion_activation.IsActive())
			return;
		pending = true;
		agi::ui::MainAsyncIfAlive(completion_activation.GetLifetime(), [this] {
			Detach();
			pending = false;
			auto done = completed;
			if (done)
				done();
		});
	});
	list->SetFocused();
}
void AutomationManagerDialog::Close() {
	if (!open || closing || running || state.busy || info_open)
		return;
	activation.Deactivate();
	closing = true;
	window->Close();
}
}
