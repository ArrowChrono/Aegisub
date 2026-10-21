#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "style_manager_dialog.h"
#include "localization.h"
#include "translation_service.h"
#include <libaegisub/format.h>
#include "style_editor_dialog.h"
#include "native_bitmaps.h"
#include "libresrc/bitmap.h"
#include "options.h"
#include "AegisubStyleManager.h"
#include "ass_file.h"
#include "ass_style_storage.h"
#include "ass_dialogue.h"
#include "ass_style.h"
#include "ass_style_resolution.h"
#include "ass_io_core.h"
#include "ass_compat.h"
#include "charset_detect.h"
#include "subtitle_format.h"
#include "subtitle_format_txt.h"
#include "single_choice_dialog.h"
#include "text_import_options_dialog.h"
#include "progress_dialog.h"
#include <libaegisub/vfr.h>
#include <condition_variable>
#include <mutex>
#include <libaegisub/string_utils.h>
#include <libaegisub/fs.h>
#include <libaegisub/exception.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <Shellapi.h>
#include <algorithm>
#include <numeric>
#include <ranges>
#include <sstream>
#include <stdexcept>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class ImportChoiceSink final : public agi::SingleChoiceInteractionSink {
	std::stop_token stop;
	agi::ui::WeakLifetime lifetime;
	std::function<void(agi::SingleChoiceInteractionRequest const&, std::function<void(std::optional<int>)>)> show;

	public:
	ImportChoiceSink(std::stop_token stop, agi::ui::WeakLifetime lifetime, decltype(show) show)
		: stop(std::move(stop)), lifetime(std::move(lifetime)), show(std::move(show)) {}
	std::optional<int> RequestSingleChoice(agi::SingleChoiceInteractionRequest const& request) override {
		struct Reply {
			std::mutex mutex;
			std::condition_variable_any changed;
			bool answered = false;
			std::optional<int> choice;
		};
		if (stop.stop_requested())
			return {};
		auto reply = std::make_shared<Reply>();
		agi::ui::MainAsyncIfAlive(lifetime, [request, reply, show = show, stop = stop] {
			if (stop.stop_requested())
				return;
			show(request, [reply, count = request.choices.size()](std::optional<int> choice) {
				std::scoped_lock lock(reply->mutex);
				reply->choice = choice && *choice >= 0 && std::cmp_less(*choice, count) ? choice : std::nullopt;
				reply->answered = true;
				reply->changed.notify_all();
			});
		});
		std::unique_lock lock(reply->mutex);
		if (!reply->changed.wait(lock, stop, [&] { return reply->answered; }))
			return {};
		return stop.stop_requested() ? std::nullopt : reply->choice;
	}
};
class ManagerWindow final : public generated::StyleManagerWindow {
	bool remember_position = false;

	public:
	void FitClientSize(Size client_size) {
		auto *native = GetNativeWindow();
		if (!native)
			return;
		auto target = native->Convert(client_size);
		auto const rounded = native->Convert(target);
		if (rounded.x < client_size.x)
			++target.x.value;
		if (rounded.y < client_size.y)
			++target.y.value;
		if (native->GetClientSize() != target)
			native->SetClientSize(target);
	}
	void UpdateClientSizeAfterRendering(Size, Size client_size) override { FitClientSize(client_size); }
	void Moved() override {
		GuiWindow::Moved();
		auto const minimum = GetGraphicsHost()->GetMainComposition()->GetCachedMinSize();
		auto const current = GetClientSize();
		if (current.x < minimum.x || current.y < minimum.y)
			FitClientSize(Size(std::max(current.x, minimum.x), std::max(current.y, minimum.y)));
		if (remember_position && config::opt) {
			auto const position = GetNativeWindow()->GetBounds().LeftTop();
			OPT_SET("Tool/Style Manager/Last/X")->SetInt(position.x.value);
			OPT_SET("Tool/Style Manager/Last/Y")->SetInt(position.y.value);
		}
	}
	void RestorePosition(GuiWindow& owner) {
		remember_position = false;
		auto *native = GetNativeWindow();
		auto const owner_bounds = owner.GetNativeWindow()->GetBounds();
		auto const size = native->GetBounds().GetSize();
		auto center = [&] { SetLocation(NativePoint(owner_bounds.x1.value + (owner_bounds.Width().value - size.x.value) / 2, owner_bounds.y1.value + (owner_bounds.Height().value - size.y.value) / 2)); };
		auto x = static_cast<vl::vint>(config::GetIntOptionOrDefault("Tool/Style Manager/Last/X", -1));
		auto y = static_cast<vl::vint>(config::GetIntOptionOrDefault("Tool/Style Manager/Last/Y", -1));
		if (x == -1 && y == -1)
			center();
		else {
			SetLocation(NativePoint(x, y));
			auto *screens = GetCurrentController()->ScreenService();
			auto *screen = screens->GetScreen(native);
			if (!screen) {
				center();
				screen = screens->GetScreen(native);
			}
			if (!screen)
				return;
			auto const area = screen->GetClientBounds();
			x = std::max(x, area.x1.value);
			y = std::max(y, area.y1.value);
			if (x + size.x.value > area.x2.value - 1)
				x = std::max(area.x1.value, area.x2.value - 1 - size.x.value);
			if (y + size.y.value > area.y2.value - 1)
				y = std::max(area.y1.value, area.y2.value - 1 - size.y.value);
			SetLocation(NativePoint(x, y));
		}
		remember_position = true;
	}
#define EXPOSE(name) using generated::StyleManagerWindow::name;
	EXPOSE(catalog)
	EXPOSE(catalogItems)
	EXPOSE(catalogNew)
	EXPOSE(catalogDelete)
	EXPOSE(storageList)
	EXPOSE(currentList)
	EXPOSE(storageTransfer)
	EXPOSE(currentTransfer)
	EXPOSE(storageNew)
	EXPOSE(storageEdit)
	EXPOSE(storageCopy)
	EXPOSE(storageDelete)
	EXPOSE(currentNew)
	EXPOSE(currentEdit)
	EXPOSE(currentCopy)
	EXPOSE(currentDelete) EXPOSE(currentImport) EXPOSE(currentClean)
		EXPOSE(storageUp) EXPOSE(storageDown) EXPOSE(storageTop) EXPOSE(storageBottom) EXPOSE(storageSort)
			EXPOSE(currentUp) EXPOSE(currentDown) EXPOSE(currentTop) EXPOSE(currentBottom) EXPOSE(currentSort)
				EXPOSE(close) EXPOSE(help) EXPOSE(issueTooltip) EXPOSE(cleanTooltip)
#undef EXPOSE
};
class PromptWindow final : public generated::StyleManagerPromptWindow {
	public:
#define EXPOSE(name) using generated::StyleManagerPromptWindow::name;
	EXPOSE(message)
	EXPOSE(entry)
	EXPOSE(choices)
	EXPOSE(preview)
	EXPOSE(accept)
	EXPOSE(cancel)
	EXPOSE(messageCell)
	EXPOSE(entryCell)
#undef EXPOSE
};
vl::WString Wide(std::string const& text) { return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size()))); }
std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
std::vector<int> Selected(GuiTextList *list) {
	std::vector<int> result;
	for (vl::vint i = 0; i < list->GetItems().Count(); ++i)
		if (list->GetSelected(i))
			result.push_back(static_cast<int>(i));
	return result;
}
std::string Unique(std::function<bool(std::string const&)> const& exists, std::string const& source) {
	if (!exists(source))
		return source;
	auto name = source + " - Copy";
	for (int i = 2; exists(name); ++i)
		name = source + " - Copy (" + std::to_string(i) + ")";
	return name;
}
int Find(std::vector<AssStyle> const& styles, std::string const& name) {
	for (std::size_t i = styles.size(); i > 0; --i)
		if (AssCompat::StyleNamesMatch(styles[i - 1].name, name))
			return static_cast<int>(i - 1);
	return -1;
}
template <typename Container>
void Reorder(Container& styles, int action, int& first, int& last) {
	auto begin = styles.begin();
	if (action == 0) {
		std::rotate(begin + first - 1, begin + first, begin + last + 1);
		--first;
		--last;
	}
	else if (action == 1) {
		std::rotate(begin, begin + first, begin + last + 1);
		last -= first;
		first = 0;
	}
	else if (action == 2) {
		std::rotate(begin + first, begin + last + 1, begin + last + 2);
		++first;
		++last;
	}
	else if (action == 3) {
		std::rotate(begin + first, begin + last + 1, styles.end());
		first = static_cast<int>(styles.size()) - (last - first + 1);
		last = static_cast<int>(styles.size()) - 1;
	}
	else {
		std::sort(begin, styles.end(), [](auto const& a, auto const& b) {
			if constexpr (std::is_same_v<std::remove_cvref_t<decltype(a)>, AssStyle>)
				return a.name < b.name;
			else
				return a->name < b->name;
		});
		first = last = 0;
	}
}
}
StyleManagerDialog::StyleManagerDialog(SubtitleDocument& document, FontFamilySelectionModel model,
									   std::shared_ptr<agi::FileDialogService> files, std::shared_ptr<agi::InteractionSink> interactions,
									   std::shared_ptr<agi::NotificationSink> notifications, std::function<void()> completed, std::function<void()> show_help)
	: document(document), font_model(std::move(model)), storage(std::make_unique<AssStyleStorage>()), interactions(std::move(interactions)), notifications(std::move(notifications)), files(std::move(files)), completed(std::move(completed)), show_help(std::move(show_help)) {
	auto layout = std::make_unique<ManagerWindow>();
	BindLocalization(*layout);
	catalog = layout->catalog;
	catalog_items = layout->catalogItems;
	storage_list = layout->storageList;
	current_list = layout->currentList;
#define B(name) buttons.emplace(#name, layout->name);
	B(catalogNew)
	B(catalogDelete)
	B(storageTransfer)
	B(currentTransfer)
	B(storageNew)
	B(storageEdit)
	B(storageCopy)
	B(storageDelete)
	B(currentNew)
	B(currentEdit)
	B(currentCopy)
	B(currentDelete)
	B(currentImport)
	B(currentClean)
	B(storageUp)
	B(storageDown) B(storageTop) B(storageBottom) B(storageSort) B(currentUp) B(currentDown) B(currentTop) B(currentBottom) B(currentSort) B(close) B(help)
#undef B
		issue_tooltip = layout->issueTooltip;
	clean_tooltip = layout->cleanTooltip;
	for (auto const *prefix : {"storage", "current"}) {
		SetControlBitmap(*GetButton(std::string(prefix) + "Up"), AEGISUB_NATIVE_BITMAP(arrow_up), 4);
		SetControlBitmap(*GetButton(std::string(prefix) + "Down"), AEGISUB_NATIVE_BITMAP(arrow_down), 4);
		SetControlBitmap(*GetButton(std::string(prefix) + "Top"), AEGISUB_NATIVE_BITMAP(arrow_up_stop), 4);
		SetControlBitmap(*GetButton(std::string(prefix) + "Bottom"), AEGISUB_NATIVE_BITMAP(arrow_down_stop), 4);
		SetControlBitmap(*GetButton(std::string(prefix) + "Sort"), AEGISUB_NATIVE_BITMAP(arrow_sort), 4);
	}
	window = std::move(layout);
	if (!this->show_help)
		this->show_help = [] { ShellExecuteW(nullptr, L"open", L"http://docs.aegisub.org/3.2/Styles/", nullptr, nullptr, SW_SHOWNORMAL); };
	if (!this->interactions)
		this->interactions = CreateInteractionSink(*window, activation.GetLifetime());
	if (!this->notifications)
		this->notifications = CreateNotificationSink(*window, activation.GetLifetime());
	if (!this->files)
		this->files = CreateFileDialogService(*window, activation.GetLifetime());
	auto secondary = std::make_unique<PromptWindow>();
	BindLocalization(*secondary);
	prompt_entry = secondary->entry;
	prompt_choices = secondary->choices;
	prompt_preview = secondary->preview;
	prompt_accept = secondary->accept;
	prompt_cancel = secondary->cancel;
	prompt_message = secondary->message;
	prompt_message_cell = secondary->messageCell;
	prompt_entry_cell = secondary->entryCell;
	prompt = std::move(secondary);
	connections.Listen(prompt_accept->Clicked, [this](auto *, auto&) { Run([this] { ClosePrompt(true); }); });
	connections.Listen(prompt_cancel->Clicked, [this](auto *, auto&) { ClosePrompt(false); });
	connections.Listen(prompt->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](auto *, GuiKeyEventArgs& args) {
		if (args.code == VKEY::KEY_ESCAPE && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
			args.handled = true;
			ClosePrompt(false);
		}
	});
	connections.Listen(catalog->SelectedIndexChanged, [this](auto *, auto&) { if (!syncing) Run([this] { ChangeCatalog(); }); });
	for (bool stored : {true, false}) {
		auto prefix = stored ? "storage" : "current";
		auto *list = stored ? storage_list : current_list;
		connections.Listen(list->SelectionChanged, [this](auto *, auto&) { if (!syncing) UpdateButtons(); });
		connections.Listen(list->ItemLeftButtonDoubleClick, [this, stored](auto *, auto&) { Run([this, stored] { Edit(stored, false, false); }); });
		connections.Listen(list->GetFocusableComposition()->GetEventReceiver()->keyDown, [this, stored](auto *, GuiKeyEventArgs& args) {
			if (args.code == VKEY::KEY_DELETE && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
				args.handled = true;
				Run([this, stored] { Delete(stored); });
			}
			else if (args.ctrl && !args.alt && !args.shift && !args.osSuper && (args.code == VKEY::KEY_C || args.code == VKEY::KEY_V)) {
				args.handled = true;
				Run([this, stored, paste = args.code == VKEY::KEY_V] { Clipboard(stored, paste); });
			}
		});
		for (auto const& [name, copy, fresh] : std::array{std::tuple{"New", false, true}, std::tuple{"Edit", false, false}, std::tuple{"Copy", true, false}})
			connections.Listen(GetButton(std::string(prefix) + name)->Clicked, [this, stored, copy, fresh](auto *, auto&) { Run([this, stored, copy, fresh] { Edit(stored, copy, fresh); }); });
		connections.Listen(GetButton(std::string(prefix) + "Delete")->Clicked, [this, stored](auto *, auto&) { Run([this, stored] { Delete(stored); }); });
		for (auto const& [name, action] : std::array{std::pair{"Up", 0}, std::pair{"Down", 2}, std::pair{"Top", 1}, std::pair{"Bottom", 3}, std::pair{"Sort", 4}})
			connections.Listen(GetButton(std::string(prefix) + name)->Clicked, [this, stored, action](auto *, auto&) { Run([this, stored, action] { Move(stored, action); }); });
	}
	for (auto const& [name, action] : std::array{std::pair{"catalogNew", &StyleManagerDialog::NewCatalog}, std::pair{"catalogDelete", &StyleManagerDialog::DeleteCatalog}, std::pair{"currentImport", &StyleManagerDialog::Import}, std::pair{"currentClean", &StyleManagerDialog::Clean}})
		connections.Listen(GetButton(name)->Clicked, [this, action](auto *, auto&) { Run([this, action] { (this->*action)(); }); });
	connections.Listen(GetButton("storageTransfer")->Clicked, [this](auto *, auto&) { Run([this] { Transfer(false); }); });
	connections.Listen(GetButton("currentTransfer")->Clicked, [this](auto *, auto&) { Run([this] { Transfer(true); }); });
	connections.Listen(GetButton("close")->Clicked, [this](auto *, auto&) { closing = true; window->Close(); });
	connections.Listen(window->WindowClosed, [this](auto *, auto&) {
		open = false;
		closing = true;
		import_worker.request_stop();
		import_activation.Deactivate();
		text_import_options.reset();
		ChildActive(false);
		if (!activation.IsActive())
			return;
		pending = true;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { pending = false; auto finish = std::move(this->completed); if (finish) finish(); });
	});
	connections.Listen(GetButton("help")->Clicked, [this](auto *, auto&) { this->show_help(); });
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](auto *, GuiKeyEventArgs& args) {
		if (args.code == VKEY::KEY_ESCAPE && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
			args.handled = true;
			closing = true;
			window->Close();
		}
	});
	activation.AddConnection(document.AddContentChangedListener([this] {
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			if (!open || closing)
				return;
			bool replaced = observed_file != this->document.ReadOnlyFile();
			if (replaced)
				ObserveScript();
			int type = pending_commit_type;
			bool select_active = replaced || pending_new_file || (type & AssFile::COMMIT_DIAG_META);
			bool reload_styles = replaced || pending_new_file || (type & AssFile::COMMIT_STYLES);
			auto selection = reload_styles ? std::vector<int>{} : Selected(current_list);
			Reload(false, selection);
			if (select_active)
				SelectActiveStyle();
		});
	}));
	activation.AddConnection(document.AddActiveLineChangedListener([this] {
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { if (open && !closing) SelectActiveStyle(); });
	}));
	connections.Listen(current_list->ItemMouseMove, [this](auto *, GuiItemMouseEventArgs& args) { issue_tooltip->SetText(args.itemIndex >= 0 && std::cmp_less(args.itemIndex, issues.size()) ? Wide(issues[args.itemIndex]) : vl::WString{}); });
	LoadCatalogs();
	ObserveScript();
	Reload(false);
	if (auto *active = document.ActiveLine()) {
		auto index = Find(current, active->Style.get());
		if (index >= 0)
			current_list->SetSelected(index, true);
	}
	UpdateButtons();
}
void StyleManagerDialog::Run(std::function<void()> const& action) {
	try {
		action();
	}
	catch (agi::Exception const& e) {
		notifications->ShowError(_("Styles Manager"), e.GetMessage());
	}
	catch (std::exception const& e) {
		notifications->ShowError(_("Styles Manager"), e.what());
	}
}
void StyleManagerDialog::LoadCatalogs() {
	catalogs = AssStyleStorage::GetCatalogs();
	if (catalogs.empty()) {
		storage->LoadCatalog("Default");
		storage->push_back(std::make_unique<AssStyle>());
		storage->Save();
		catalogs.emplace_back("Default");
	}
	auto selected = document.StyleManagerCatalog();
	if (selected.empty())
		selected = "Default";
	syncing = true;
	catalog_items->GetItems().Clear();
	int index = 0;
	for (std::size_t i = 0; i < catalogs.size(); ++i) {
		catalog_items->GetItems().Add(vl::Ptr(new list::TextItem(Wide(catalogs[i]))));
		if (agi::util::strings::iequals(catalogs[i], selected))
			index = static_cast<int>(i);
	}
	catalog->SetSelectedIndex(index);
	syncing = false;
	ChangeCatalog();
}
void StyleManagerDialog::ChangeCatalog() {
	auto index = catalog->GetSelectedIndex();
	if (index < 0 || std::cmp_greater_equal(index, catalogs.size()))
		return;
	document.SetStyleManagerCatalog(catalogs[index]);
	storage->LoadCatalog(catalogs[index]);
	storage->Save();
	Reload(true);
}
void StyleManagerDialog::Reload(bool stored, std::vector<int> const& selected) {
	syncing = true;
	auto *list = stored ? storage_list : current_list;
	list->GetItems().Clear();
	if (stored)
		for (auto const& style : *storage)
			list->GetItems().Add(vl::Ptr(new list::TextItem(Wide(style->name))));
	else {
		current = document.StyleManagerStyles();
		current_revision = document.Revision();
		pending_commit_type = 0;
		pending_new_file = false;
		auto *file = const_cast<AssFile *>(document.ReadOnlyFile());
		auto graph = ass_style_resolution::BuildStyleResolutionGraph(*file);
		auto plan = ass_style_resolution::BuildStyleCleanPlan(graph);
		clean_preview = plan.empty() ? std::string{} : ass_style_resolution::BuildStyleCleanPreview(plan);
		issues.clear();
		for (std::size_t i = 0; i < current.size(); ++i) {
			auto issue = ass_style_resolution::BuildStyleIssueTooltip(graph, static_cast<int>(i));
			issues.push_back(issue);
			list->GetItems().Add(vl::Ptr(new list::TextItem(Wide((issue.empty() ? "" : "⚠ ") + current[i].name))));
		}
	}
	for (auto index : selected)
		if (index >= 0 && index < list->GetItems().Count())
			list->SetSelected(index, true);
	syncing = false;
	UpdateButtons();
}
void StyleManagerDialog::UpdateButtons() {
	for (auto name : {"catalogNew", "storageNew", "currentNew", "currentImport"})
		GetButton(name)->SetEnabled(true);
	GetButton("catalogDelete")->SetEnabled(catalogs.size() > 1);
	for (bool stored : {true, false}) {
		auto prefix = stored ? "storage" : "current";
		auto *list = stored ? storage_list : current_list;
		auto selection = Selected(list);
		GetButton(std::string(prefix) + "Edit")->SetEnabled(selection.size() == 1);
		GetButton(std::string(prefix) + "Copy")->SetEnabled(selection.size() == 1);
		GetButton(std::string(prefix) + "Delete")->SetEnabled(!selection.empty());
		GetButton(std::string(prefix) + "Transfer")->SetEnabled(!selection.empty());
		bool contiguous = !selection.empty();
		for (std::size_t i = 1; i < selection.size(); ++i)
			contiguous &= selection[i] == selection[i - 1] + 1;
		bool up = contiguous && selection.front() > 0, down = contiguous && selection.back() + 1 < list->GetItems().Count();
		for (auto name : {"Up", "Top"})
			GetButton(std::string(prefix) + name)->SetEnabled(up);
		for (auto name : {"Down", "Bottom"})
			GetButton(std::string(prefix) + name)->SetEnabled(down);
		GetButton(std::string(prefix) + "Sort")->SetEnabled(list->GetItems().Count() > 1);
	}
	GetButton("currentClean")->SetEnabled(!clean_preview.empty());
	clean_tooltip->SetText(Wide(clean_preview.empty() ? _("No style conflicts can be cleaned automatically.") : clean_preview));
	if (importing) {
		catalog->SetEnabled(false);
		for (auto const& [name, button] : buttons)
			if (name != "close" && name != "help")
				button->SetEnabled(false);
	}
	else
		catalog->SetEnabled(true);
}
void StyleManagerDialog::Transfer(bool to_storage) {
	CheckCurrent();
	auto selected = Selected(to_storage ? current_list : storage_list);
	std::vector<int> copied;
	auto styles = document.StyleManagerStyles();
	for (int index : selected) {
		AssStyle source = to_storage ? current[index] : *(*storage)[index];
		int destination = -1;
		if (to_storage) {
			for (std::size_t i = 0; i < storage->size(); ++i)
				if ((*storage)[i] == storage->GetStyle(source.name)) {
					destination = static_cast<int>(i);
					break;
				}
		}
		else
			destination = Find(styles, source.name);
		if (destination >= 0 && interactions->Request({.title = _("Style name collision"), .message = to_storage ? FormatTr("There is already a style with the name \"{}\" in the current storage. Overwrite?", source.name) : FormatTr("There is already a style with the name \"{}\" in the current script. Overwrite?", source.name), .buttons = agi::InteractionButtons::YesNo, .icon = agi::InteractionIcon::Question}) != agi::InteractionResult::Yes)
			continue;
		if (to_storage) {
			if (destination >= 0)
				*(*storage)[destination] = source;
			else {
				destination = static_cast<int>(storage->size());
				storage->push_back(std::make_unique<AssStyle>(source));
			}
		}
		else {
			if (destination >= 0)
				styles[destination] = source;
			else {
				destination = static_cast<int>(styles.size());
				styles.push_back(source);
			}
		}
		copied.push_back(destination);
	}
	if (to_storage) {
		storage->Save();
		Reload(true, copied);
	}
	else {
		document.ApplyStyleManagerStyles(std::move(styles), _("style copy"));
		Reload(false, copied);
	}
}
void StyleManagerDialog::Delete(bool stored) {
	if (!stored)
		CheckCurrent();
	auto selected = Selected(stored ? storage_list : current_list);
	if (selected.empty())
		return;
	if (interactions->Request({.title = stored ? _("Confirm delete from storage") : _("Confirm delete from current"), .message = agi::format(_n("Are you sure you want to delete this style?", "Are you sure you want to delete these %d styles?", static_cast<unsigned long>(selected.size())).c_str(), selected.size()), .buttons = agi::InteractionButtons::YesNo, .icon = agi::InteractionIcon::Warning}) != agi::InteractionResult::Yes)
		return;
	if (stored) {
		for (auto index : selected | std::views::reverse)
			storage->Delete(index);
		storage->Save();
		Reload(true);
	}
	else {
		auto styles = document.StyleManagerStyles();
		for (auto index : selected | std::views::reverse)
			styles.erase(styles.begin() + index);
		document.ApplyStyleManagerStyles(std::move(styles), _("style delete"));
		Reload(false);
	}
}
void StyleManagerDialog::Move(bool stored, int action) {
	if (!stored)
		CheckCurrent();
	auto selected = Selected(stored ? storage_list : current_list);
	if (selected.empty() && action != 4)
		return;
	if (stored && action == 4 && interactions->Request({.title = _("Sort styles"), .message = _("Are you sure? This cannot be undone!"), .buttons = agi::InteractionButtons::YesNo, .icon = agi::InteractionIcon::Warning}) != agi::InteractionResult::Yes)
		return;
	int first = selected.empty() ? 0 : selected.front(), last = selected.empty() ? 0 : selected.back();
	if (stored) {
		Reorder(*storage, action, first, last);
		storage->Save();
	}
	else {
		auto styles = document.StyleManagerStyles();
		Reorder(styles, action, first, last);
		document.ApplyStyleManagerStyles(std::move(styles), _("style move"));
	}
	selected.resize(static_cast<std::size_t>(last - first + 1));
	std::iota(selected.begin(), selected.end(), first);
	Reload(stored, selected);
}
void StyleManagerDialog::Clipboard(bool stored, bool paste) {
	if (!stored)
		CheckCurrent();
	auto *service = GetCurrentController()->ClipboardService();
	if (!paste) {
		std::string text;
		for (int index : Selected(stored ? storage_list : current_list)) {
			if (!text.empty())
				text += "\r\n";
			auto style = stored ? *(*storage)[index] : current[index];
			style.UpdateData();
			text += style.GetEntryData();
		}
		auto writer = service->WriteClipboard();
		if (!writer)
			throw std::runtime_error(_("Clipboard writer unavailable"));
		writer->SetText(Wide(text));
		if (!writer->Submit())
			throw std::runtime_error(_("Clipboard write failed"));
		return;
	}
	auto reader = service->ReadClipboard();
	if (!reader || !reader->ContainsText())
		return;
	auto styles = document.StyleManagerStyles();
	std::istringstream input(Narrow(reader->GetText()));
	std::string line;
	int failed = 0;
	while (std::getline(input, line)) {
		line = agi::util::strings::trim_copy(line);
		if (line.empty())
			continue;
		try {
			AssStyle style(line);
			style.name = Unique([&](auto const& name) { return stored ? storage->GetStyle(name) != nullptr : Find(styles, name) >= 0; }, style.name);
			style.UpdateData();
			if (stored)
				storage->push_back(std::make_unique<AssStyle>(style));
			else
				styles.push_back(style);
		}
		catch (std::exception const&) {
			++failed;
		}
		catch (agi::Exception const&) {
			++failed;
		}
	}
	if (failed)
		notifications->ShowWarning(_("Could not parse style"), _("Could not parse style"));
	if (stored) {
		storage->Save();
		Reload(true, storage->size() ? std::vector<int>{static_cast<int>(storage->size()) - 1} : std::vector<int>{});
	}
	else {
		document.ApplyStyleManagerStyles(std::move(styles), _("style paste"));
		Reload(false);
	}
}
void StyleManagerDialog::ShowPrompt(int mode, std::string const& title, std::string const& message, std::vector<std::string> const& choices, std::function<void()> commit) {
	if (prompt_open || (editor && editor->IsOpen()))
		return;
	prompt_commit = std::move(commit);
	prompt_open = true;
	prompt->SetText(Wide(title));
	prompt_message->SetText(Wide(message));
	prompt_entry->SetVisible(mode == 0);
	prompt_choices->SetVisible(mode == 1);
	prompt_preview->SetVisible(mode == 2);
	prompt_message_cell->SetMinSizeLimitation(mode == 2 ? GuiGraphicsComposition::NoLimit : GuiGraphicsComposition::LimitToElementAndChildren);
	prompt_entry_cell->SetMinSizeLimitation(mode == 0 ? GuiGraphicsComposition::LimitToElementAndChildren : GuiGraphicsComposition::NoLimit);
	prompt_entry->LoadTextAndClearUndoRedo(L"");
	prompt_choices->GetItems().Clear();
	for (auto const& choice : choices)
		prompt_choices->GetItems().Add(vl::Ptr(new list::TextItem(Wide(choice))));
	prompt_accept->SetText(mode == 2 ? Tr("Clean") : Tr("OK"));
	prompt->SetClientSize(mode == 0 ? Size(440, 150) : Size(680, 430));
	prompt->MoveToScreenCenter();
	ChildActive(true);
	prompt->ShowModal(window.get(), [this] { prompt_open = false; prompt_commit = {}; ChildActive(false); });
}
void StyleManagerDialog::ClosePrompt(bool accept) {
	if (!prompt_open)
		return;
	if (accept) {
		auto action = prompt_commit;
		if (action)
			action();
	}
	prompt->Close();
}
void StyleManagerDialog::NewCatalog() {
	ShowPrompt(0, _("New catalog entry"), _("New storage name:"), {}, [this] {
		auto name = Narrow(prompt_entry->GetText());
		if (name.empty())
			return;
		bool invalid = false;
		for (auto& c : name)
			if (static_cast<unsigned char>(c) < 32 || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos) {
				c = '_';
				invalid = true;
			}
		if (std::ranges::any_of(catalogs, [&](auto const& existing) { return agi::util::strings::iequals(existing, name); })) {
			notifications->ShowError(_("Catalog name conflict"), _("A catalog with that name already exists."));
			return;
		}
		if (invalid)
			notifications->ShowWarning(_("Invalid characters"), FormatTr("The specified catalog name contains one or more illegal characters. They have been replaced with underscores instead.\nThe catalog has been renamed to \"{}\".", name));
		document.SetStyleManagerCatalog(name);
		storage->LoadCatalog(name);
		storage->Save();
		LoadCatalogs();
	});
}
void StyleManagerDialog::DeleteCatalog() {
	if (catalogs.size() < 2)
		return;
	auto name = catalogs[catalog->GetSelectedIndex()];
	if (interactions->Request({.title = _("Confirm delete"), .message = FormatTr("Are you sure you want to delete the storage \"{}\" from the catalog?", name), .buttons = agi::InteractionButtons::YesNo, .icon = agi::InteractionIcon::Warning}) != agi::InteractionResult::Yes)
		return;
	agi::fs::Remove(AssStyleStorage::GetCatalogPath(name));
	catalogs.erase(catalogs.begin() + catalog->GetSelectedIndex());
	document.SetStyleManagerCatalog(catalogs.front());
	LoadCatalogs();
}
void StyleManagerDialog::Import() {
	if (importing || IsBlockingOwner() || prompt_open || (editor && editor->IsOpen()))
		return;
	auto path = files->RequestOpenFile({.title = _("Open subtitles file"), .option_name = "Path/Last/Subtitles", .default_filename = "", .default_extension = "", .wildcard = SubtitleFormat::GetWildcards(0)});
	if (path.empty())
		return;
	auto revision = document.Revision();
	if (agi::fs::HasExtension(path, "txt")) {
		auto weak = activation.GetLifetime();
		text_import_options = std::make_unique<TextImportOptionsDialog>([this, weak, path, revision](bool accepted) {
			agi::ui::MainAsyncIfAlive(weak, [this, path, revision, accepted] {
				ChildActive(false);
				if (!open || closing || !accepted)
					return;
				Run([this, path, revision] { BeginImport(path, revision); });
			});
		});
		ChildActive(true);
		text_import_options->Show(*window);
		return;
	}
	BeginImport(path, revision);
}
void StyleManagerDialog::BeginImport(agi::fs::path const& path, presentation::Revision revision) {
	auto text_import = agi::fs::HasExtension(path, "txt") ? std::optional{CaptureTXTImportSettings()} : std::nullopt;
	import_activation.Activate();
	auto runners = CreateBackgroundRunnerFactory(*window, import_activation.GetLifetime());
	auto weak = import_activation.GetLifetime();
	import_worker = std::jthread([this, path, revision, runners, weak, text_import = std::move(text_import)](std::stop_token const& stop) {
		auto styles = std::make_shared<std::vector<AssStyle>>();
		std::exception_ptr error;
		bool cancelled = false;
		try {
			auto choices = std::make_shared<ImportChoiceSink>(stop, weak, [this](agi::SingleChoiceInteractionRequest const& request, auto reply) {
				ChildActive(true);
				import_choice = std::make_unique<SingleChoiceDialog>(request, [this, reply = std::move(reply)](auto choice) { ChildActive(false); reply(choice); });
				import_choice->Show(*window);
			});
			auto encoding = CharSetDetect::GetEncoding(path, choices);
			if (stop.stop_requested())
				throw agi::UserCancelException("Style import cancelled");
			auto *reader = SubtitleFormat::GetReader(path, encoding);
			if (!reader)
				throw std::runtime_error(_("Unsupported subtitle format"));
			AssFile imported;
			if (text_import)
				TXTSubtitleFormat().ReadFile(&imported, path, encoding, *text_import, stop);
			else
				reader->ReadFile(&imported, path, {}, encoding, choices, runners);
			for (auto const& style : imported.Styles)
				styles->push_back(style);
		}
		catch (agi::UserCancelException const&) {
			cancelled = true;
		}
		catch (...) {
			error = std::current_exception();
		}
		agi::ui::MainAsyncIfAlive(weak, [this, styles, revision, stop, error, cancelled] {
			importing = false;
			UpdateButtons();
			if (!open || closing || stop.stop_requested() || cancelled)
				return;
			if (error) {
				Run([&] { std::rethrow_exception(error); });
				return;
			}
			if (styles->empty()) {
				notifications->ShowError(_("Error Importing Styles"), _("The selected file has no available styles."));
				return;
			}
			ChooseImportedStyles(styles, revision);
		});
	});
	importing = true;
	UpdateButtons();
}
void StyleManagerDialog::ChooseImportedStyles(std::shared_ptr<std::vector<AssStyle>> const& styles, presentation::Revision revision) {
	std::vector<std::string> names;
	for (auto const& style : *styles)
		names.push_back(style.name);
	ShowPrompt(1, _("Import Styles"), _("Choose styles to import:"), names, [this, styles, revision] {
		if (document.Revision() != revision)
			throw std::runtime_error(_("The script changed while styles were being chosen."));
		auto next = document.StyleManagerStyles();
		for (int index : Selected(prompt_choices)) {
			auto const& style = styles->at(Find(*styles, styles->at(index).name));
			int destination = Find(next, style.name);
			if (destination >= 0 && interactions->Request({.title = _("Style name collision"), .message = FormatTr("There is already a style with the name \"{}\" in the current script. Overwrite?", style.name), .buttons = agi::InteractionButtons::YesNo, .icon = agi::InteractionIcon::Question}) != agi::InteractionResult::Yes)
				continue;
			if (destination >= 0)
				next[destination] = style;
			else
				next.push_back(style);
		}
		if (document.Revision() != revision)
			throw std::runtime_error(_("The script changed while styles were being chosen."));
		document.ApplyStyleManagerStyles(std::move(next), _("style import"));
		Reload(false);
	});
}
void StyleManagerDialog::Clean() {
	auto preview = document.StyleManagerCleanPreview();
	if (preview.empty()) {
		notifications->ShowWarning(_("Clean styles"), _("No style conflicts can be cleaned automatically."));
		return;
	}
	auto revision = document.Revision();
	ShowPrompt(2, _("Clean styles"), "", {}, [this, revision] { document.CleanStyleManagerStyles(revision); SelectActiveStyle(); });
	prompt->ForceCalculateSizeImmediately();
	prompt_preview->LoadTextAndClearUndoRedo(Wide(preview));
	prompt_preview->SetCaret(TextPos(0, 0), TextPos(0, 0));
}
void StyleManagerDialog::Edit(bool stored, bool copy, bool fresh) {
	if (!stored)
		CheckCurrent();
	if (prompt_open || (editor && editor->IsOpen()))
		return;
	auto selected = Selected(stored ? storage_list : current_list);
	if (!fresh && selected.size() != 1)
		return;
	auto index = std::make_shared<int>(fresh ? -1 : selected.front());
	AssStyle seed = fresh ? AssStyle{} : stored ? *(*storage)[*index]
												: current[*index];
	if (copy) {
		seed.name = Unique([&](auto const& name) { return stored ? storage->GetStyle(name) != nullptr : Find(current, name) >= 0; }, seed.name);
		*index = -1;
	}
	auto revision = std::make_shared<presentation::Revision>(document.Revision());
	auto catalog_name = document.StyleManagerCatalog();
	editor = std::make_unique<StyleEditorDialog>(seed, font_model, document.ReadOnlyFile()->GetTransientFonts(), [this, stored, index, revision, catalog_name](AssStyle const& edited) {
            if (stored) {
				if (document.StyleManagerCatalog() != catalog_name)
					throw std::runtime_error(_("The storage being edited changed."));
				auto *original = *index < 0 ? nullptr : (*storage)[*index];
				auto *existing = storage->GetStyle(edited.name);
				if (existing && existing != original)
					throw std::runtime_error(_("There is already a style with this name. Please choose another name."));
				if (original)
					*original = edited;
				else {
					*index = static_cast<int>(storage->size());
					storage->push_back(std::make_unique<AssStyle>(edited));
				}
				(*storage)[*index]->UpdateData(); storage->Save(); Reload(true, {*index}); return true;
            }
			if (document.Revision() != *revision)
				throw std::runtime_error(_("The script changed while the style was being edited."));
			auto styles = document.StyleManagerStyles();
			int const conflict = Find(styles, edited.name);
			if (conflict >= 0 && conflict != *index)
				throw std::runtime_error(_("There is already a style with this name. Please choose another name."));
			bool rename = false;
			if (*index >= 0 && styles.at(*index).name != edited.name && document.HasStyleReferences(styles[*index].name)) {
				auto answer = interactions->Request({.title = _("Update script?"), .message = _("Do you want to change all instances of this style in the script to this new name?"), .buttons = agi::InteractionButtons::YesNoCancel, .icon = agi::InteractionIcon::Question});
				if (answer == agi::InteractionResult::Cancel)
					return false;
				rename = answer == agi::InteractionResult::Yes;
            }
            int const inserted = static_cast<int>(styles.size());
            document.ApplyManagedStyle(*index, edited, rename);
            if (*index < 0) *index = inserted;
            *revision = document.Revision(); Reload(false, {*index}); return true; }, [this] { ChildActive(false); UpdateButtons(); }, notifications);
	ChildActive(true);
	editor->Show(*window);
}
void StyleManagerDialog::ChildActive(bool active) {
	if (!owner || child_active == active)
		return;
	if (active)
		owner_enabled = owner->GetEnabled();
	child_active = active;
	if (owner->GetNativeWindow())
		owner->SetEnabled(active ? false : owner_enabled);
}
void StyleManagerDialog::CheckCurrent() const {
	if (document.Revision() != current_revision)
		throw std::runtime_error(_("The current script changed. Wait for the style list to refresh before editing."));
}
void StyleManagerDialog::ObserveScript() {
	observed_file = document.ReadOnlyFile();
	auto *file = const_cast<AssFile *>(observed_file);
	commit_connection = file ? file->AddCommitListener([this](int type, AssDialogue const *) {
		if (type == AssFile::COMMIT_NEW)
			pending_new_file = true;
		else
			pending_commit_type |= type;
	})
							 : agi::signal::Connection{};
}
void StyleManagerDialog::SelectActiveStyle() {
	auto *active = document.ActiveLine();
	if (!active)
		return;
	auto styles = document.StyleManagerStyles();
	int index = Find(styles, active->Style.get());
	Reload(false, index >= 0 ? std::vector<int>{index} : std::vector<int>{});
}
void StyleManagerDialog::Show(GuiWindow& parent) {
	if (!open) {
		if (!owner) {
			owner = &parent;
			connections.Listen(owner->EnabledChanged, [this](auto *, auto&) { if (open && !closing && !child_active) window->SetEnabled(owner->GetEnabled()); });
		}
		window->ForceCalculateSizeImmediately();
		static_cast<ManagerWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
		window->GetNativeWindow()->SetParent(parent.GetNativeWindow());
		static_cast<ManagerWindow *>(window.get())->RestorePosition(parent);
	}
	open = true;
	window->Show();
	window->GetNativeWindow()->SetActivate();
}
StyleManagerDialog::~StyleManagerDialog() {
	activation.Deactivate();
	ChildActive(false);
	import_activation.Deactivate();
	import_worker.request_stop();
	text_import_options.reset();
	import_choice.reset();
	if (import_worker.joinable())
		import_worker.join();
	completed = {};
	editor.reset();
	for (auto *target : {prompt.get(), window.get()})
		if (auto *native = target ? target->GetNativeWindow() : nullptr; native && native->IsVisible()) {
			auto *form = windows::GetWindowsForm(native);
			SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
		}
	connections.DisconnectAll();
}
}
