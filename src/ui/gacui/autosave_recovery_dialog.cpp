#include "autosave_recovery_dialog.h"
#include "localization.h"

#include "AegisubAutosaveRecovery.h"

#include <libaegisub/format.h>
#include <libaegisub/util.h>

#include <GacUI.Windows.h>
#undef GetMessage

#include <ctime>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

namespace autosave_recovery_dialog_detail {
class RecoveryWindow final : public generated::AutosaveRecoveryWindow {
	public:
	using generated::AutosaveRecoveryWindow::accept;
	using generated::AutosaveRecoveryWindow::cancel;
	using generated::AutosaveRecoveryWindow::files;
	using generated::AutosaveRecoveryWindow::versions;
};

vl::WString Wide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

vl::WString VersionText(autosave_recovery::Version const& version) {
	auto const *local = std::localtime(&version.time);
	if (!local)
		throw std::out_of_range(_("Unable to format autosave timestamp."));
	auto display = agi::util::strftime("%Y-%m-%d %H:%M:%S", local);
	if (version.kind == autosave_recovery::Kind::OriginalBackup)
		display = agi::format(_("%s [ORIGINAL BACKUP]").c_str(), display);
	else if (version.kind == autosave_recovery::Kind::Recovered)
		display = agi::format(_("%s [RECOVERED]").c_str(), display);
	return Wide(display + " — " + agi::fs::PathToString(version.path.filename()));
}
}

AutosaveRecoveryDialog::AutosaveRecoveryDialog(std::vector<autosave_recovery::File> files, std::function<void(std::optional<agi::fs::path>)> completed)
	: catalog(std::move(files)), completed(std::move(completed)) {
	auto layout = std::make_unique<autosave_recovery_dialog_detail::RecoveryWindow>();
	BindLocalization(*layout);
	this->files = layout->files;
	versions = layout->versions;
	accept = layout->accept;
	cancel = layout->cancel;
	window = std::move(layout);
	for (auto const& file : catalog)
		this->files->GetItems().Add(vl::Ptr(new list::TextItem(autosave_recovery_dialog_detail::Wide(file.name))));
	if (!catalog.empty())
		this->files->SetSelected(0, true);
	SyncFile();
	SyncSelection();

	connections.Listen(this->files->SelectionChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { QueueFileSync(); });
	connections.Listen(versions->SelectionChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { SyncSelection(); });
	connections.Listen(versions->ItemLeftButtonDoubleClick, [this](GuiGraphicsComposition *, GuiItemMouseEventArgs&) { Accept(); });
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

AutosaveRecoveryDialog::~AutosaveRecoveryDialog() {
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

void AutosaveRecoveryDialog::QueueFileSync() {
	accept->SetEnabled(false);
	agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { SyncFile(); });
}

void AutosaveRecoveryDialog::SyncFile() {
	auto const selected = files->GetSelectedItemIndex();
	if (displayed_file == selected) {
		SyncSelection();
		return;
	}
	displayed_file = -1;
	versions->GetItems().Clear();
	if (selected >= 0 && std::cmp_less(selected, catalog.size())) {
		for (auto const& version : catalog[selected].versions)
			versions->GetItems().Add(vl::Ptr(new list::TextItem(autosave_recovery_dialog_detail::VersionText(version))));
		displayed_file = selected;
		if (versions->GetItems().Count() > 0)
			versions->SetSelected(0, true);
	}
	SyncSelection();
}

void AutosaveRecoveryDialog::SyncSelection() {
	auto const selected_file = files->GetSelectedItemIndex();
	auto const selected_version = versions->GetSelectedItemIndex();
	accept->SetEnabled(selected_file >= 0 && selected_file == displayed_file && std::cmp_less(selected_file, catalog.size()) && selected_version >= 0 && std::cmp_less(selected_version, catalog[selected_file].versions.size()));
}

void AutosaveRecoveryDialog::Show(GuiWindow& owner) {
	modal_owner = &owner;
	previous_focus = owner.GetGraphicsHost()->GetFocusedComposition();
	open = true;
	window->ForceCalculateSizeImmediately();
	window->SetClientSize(window->GetBoundsComposition()->GetCachedMinSize());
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
			auto selection = std::move(result);
			pending = false;
			if (finish)
				finish(std::move(selection));
		});
	});
	if (files->GetSelectedItemIndex() >= 0)
		files->EnsureItemVisible(files->GetSelectedItemIndex());
	files->SetFocused();
}

void AutosaveRecoveryDialog::Accept() {
	if (!open || closing)
		return;
	auto const selected_file = files->GetSelectedItemIndex();
	auto const selected_version = versions->GetSelectedItemIndex();
	if (selected_file < 0 || selected_file != displayed_file || !std::cmp_less(selected_file, catalog.size()) || selected_version < 0 || !std::cmp_less(selected_version, catalog[selected_file].versions.size()))
		return;
	result = catalog[selected_file].versions[selected_version].path;
	closing = true;
	window->Close();
}

void AutosaveRecoveryDialog::Cancel() {
	if (!open || closing)
		return;
	result.reset();
	closing = true;
	window->Close();
}

}
