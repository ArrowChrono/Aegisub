#include "attachment_manager_dialog.h"
#include "localization.h"
#include "AegisubAttachmentManager.h"
#include "ass_attachment.h"
#include "ass_file.h"
#include "keyboard_shortcuts.h"
#include "options.h"
#include "subtitle_document.h"
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/path.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <Shellapi.h>
#include <array>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <utility>
namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class AttachmentWindow final : public generated::AttachmentManagerWindow {
	public:
	using generated::AttachmentManagerWindow::attachFont;
	using generated::AttachmentManagerWindow::attachGraphics;
	using generated::AttachmentManagerWindow::attachments;
	using generated::AttachmentManagerWindow::close;
	using generated::AttachmentManagerWindow::extract;
	using generated::AttachmentManagerWindow::help;
	using generated::AttachmentManagerWindow::remove;
};
vl::WString ToWide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}
std::string Destination() {
	return agi::fs::PathToString(config::path->Decode(OPT_GET("Path/Fonts Collector Destination")->GetString()));
}
std::string PrettyAttachmentSize(std::size_t bytes) {
	static constexpr std::array suffix{"", "kB", "MB", "GB", "TB", "PB", "EB", "ZB", "YB"};
	std::size_t index = 0;
	auto size = static_cast<double>(bytes);
	while (size > 1024 && index + 1 < suffix.size()) {
		size /= 1024;
		++index;
	}
	std::ostringstream result;
	result << std::fixed << std::setprecision(size < 10 ? 2 : 0) << size << ' ' << suffix[index];
	return result.str();
}
}
AttachmentManagerDialog::AttachmentManagerDialog(SubtitleDocument& document, std::function<void()> completed, std::function<void(bool)> restore_history)
	: document(document), completed(std::move(completed)), restore_history(std::move(restore_history)) {
	auto layout = std::make_unique<AttachmentWindow>();
	BindLocalization(*layout);
	list = layout->attachments;
	buttons = {{"attachFont", layout->attachFont}, {"attachGraphics", layout->attachGraphics}, {"extract", layout->extract}, {"delete", layout->remove}, {"help", layout->help}, {"close", layout->close}};
	window = std::move(layout);
	files = CreateFileDialogService(*window, activation.GetLifetime());
	notifications = CreateNotificationSink(*window, activation.GetLifetime());
	list->GetColumns().Add(vl::Ptr(new list::ListViewColumn(Tr("Attachment name"), 300)));
	list->GetColumns().Add(vl::Ptr(new list::ListViewColumn(Tr("Size"), 100)));
	list->GetColumns().Add(vl::Ptr(new list::ListViewColumn(Tr("Group"), 100)));
	connections.Listen(list->SelectionChanged, [this](auto *, auto&) { UpdateButtons(); });
	connections.Listen(buttons.at("attachFont")->Clicked, [this](auto *, auto&) { Run([this] { Attach(true); }); });
	connections.Listen(buttons.at("attachGraphics")->Clicked, [this](auto *, auto&) { Run([this] { Attach(false); }); });
	connections.Listen(buttons.at("extract")->Clicked, [this](auto *, auto&) { Run([this] { Extract(); }); });
	connections.Listen(buttons.at("delete")->Clicked, [this](auto *, auto&) { Run([this] { Delete(); }); });
	connections.Listen(buttons.at("close")->Clicked, [this](auto *, auto&) { Close(); });
	connections.Listen(buttons.at("help")->Clicked, [this](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"https://aegisub.org/docs/latest/attachment_manager/", nullptr, nullptr, SW_SHOWNORMAL); });
	keyboard = std::make_unique<KeyboardShortcuts>(*window, [this](NativeWindowKeyInfo const& info) {
		if (!open || closing || !window->GetEnabled() || info.alt || info.shift || info.osSuper)
			return false;
		if (!info.ctrl && info.code == VKEY::KEY_ESCAPE) {
			Close();
			return true;
		}
		if (!info.ctrl && info.code == VKEY::KEY_DELETE) {
			Run([this] { Delete(); });
			return true;
		}
		if (info.ctrl && (info.code == VKEY::KEY_Z || info.code == VKEY::KEY_Y)) {
			Run([&] { this->restore_history(info.code == VKEY::KEY_Y); });
			return true;
		}
		return false;
	});
	content_connection = document.AddContentChangedListener([this] { Refresh(); });
	Refresh();
}
AttachmentManagerDialog::~AttachmentManagerDialog() {
	activation.Deactivate();
	content_connection.Disconnect();
	completed = {};
	keyboard.reset();
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	connections.DisconnectAll();
}
void AttachmentManagerDialog::Run(std::function<void()> const& action) {
	if (!open || closing)
		return;
	try {
		action();
	}
	catch (agi::Exception const& error) {
		notifications->ShowError(_("Attachment Manager"), error.GetMessage());
	}
	catch (std::exception const& error) {
		notifications->ShowError(_("Attachment Manager"), error.what());
	}
}
std::vector<int> AttachmentManagerDialog::Selection() const {
	std::vector<int> selected;
	selected.reserve(static_cast<std::size_t>(list->GetSelectedItems().Count()));
	for (vl::vint i = 0; i < list->GetSelectedItems().Count(); ++i)
		selected.push_back(static_cast<int>(list->GetSelectedItems()[i]));
	return selected;
}
void AttachmentManagerDialog::UpdateButtons() {
	static_cast<AttachmentWindow *>(window.get())->SetHasSelection(list->GetSelectedItems().Count() != 0);
}
void AttachmentManagerDialog::Refresh() {
	list->GetItems().Clear();
	if (auto const *file = document.ReadOnlyFile())
		for (auto const& attachment : file->Attachments) {
			auto item = vl::Ptr(new list::ListViewItem);
			item->SetText(ToWide(attachment.GetFileName(true)));
			item->GetSubItems().Add(ToWide(PrettyAttachmentSize(attachment.GetSize())));
			item->GetSubItems().Add(ToWide(attachment.GroupHeader()));
			list->GetItems().Add(item);
		}
	UpdateButtons();
}
void AttachmentManagerDialog::Attach(bool font) {
	auto const revision = document.Revision();
	auto paths = files->RequestOpenFiles({.title = _("Choose file to be attached"), .wildcard = font ? _("Font Files (*.ttf)|*.ttf") : _("Graphic Files (*.bmp, *.gif, *.jpg, *.ico, *.wmf)|*.bmp;*.gif;*.jpg;*.ico;*.wmf"), .default_path = font ? Destination() : std::string{}});
	if (paths.empty())
		return;
	if (document.Revision() != revision)
		throw std::runtime_error(_("Subtitle state changed while selecting attachments; no files were attached"));
	document.AttachFiles(paths, font ? _("attach font file") : _("attach graphics file"));
}
void AttachmentManagerDialog::Extract() {
	auto selected = Selection();
	if (selected.empty())
		return;
	auto const revision = document.Revision();
	auto const *file = document.ReadOnlyFile();
	auto const single = selected.size() == 1;
	auto target = single ? files->RequestSaveFile({.title = _("Select the path to save the file to:"), .default_filename = file->Attachments.at(selected.front()).GetFileName(), .default_extension = ".ttf", .wildcard = _("Font Files (*.ttf)|*.ttf"), .default_path = Destination()}) : files->RequestSelectDirectory({.title = _("Select the path to save the files to:"), .default_path = Destination()});
	if (target.empty())
		return;
	if (document.Revision() != revision)
		throw std::runtime_error(_("Subtitle state changed while selecting a destination; no files were extracted"));
	OPT_SET("Path/Fonts Collector Destination")->SetString(config::path->Encode(single ? target.parent_path() : target));
	for (auto index : selected) {
		auto const& attachment = file->Attachments.at(index);
		attachment.Extract(single ? target : target / attachment.GetFileName());
	}
}
void AttachmentManagerDialog::Delete() { document.DeleteAttachments(Selection()); }
void AttachmentManagerDialog::Close() {
	if (!open || closing)
		return;
	closing = true;
	window->Close();
}
void AttachmentManagerDialog::Show(GuiWindow& owner) {
	open = true;
	closing = false;
	window->ForceCalculateSizeImmediately();
	window->SetClientSize(window->GetBoundsComposition()->GetCachedMinSize());
	auto bounds = owner.GetNativeWindow()->GetBounds();
	auto size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	window->ShowModal(&owner, [this] {
		open = false;
		if (!activation.IsActive())
			return;
		pending = true;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			pending = false;
			if (completed)
				completed();
		});
	});
	list->SetFocused();
}
}
