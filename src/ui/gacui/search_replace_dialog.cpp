#include "search_replace_dialog.h"
#include "localization.h"
#include "translation_service.h"
#include "search_results_dialog.h"
#include "AegisubSearchReplace.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "options.h"
#include "text_offsets.h"
#include "ui_services.h"
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <algorithm>
#include <utility>
#include <set>
#include <tuple>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
class SearchWindow final : public generated::SearchReplaceWindow {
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
	using generated::SearchReplaceWindow::actorField;
	using generated::SearchReplaceWindow::allRows;
	using generated::SearchReplaceWindow::cancel;
	using generated::SearchReplaceWindow::effectField;
	using generated::SearchReplaceWindow::findAll;
	using generated::SearchReplaceWindow::findCombo;
	using generated::SearchReplaceWindow::findItems;
	using generated::SearchReplaceWindow::findNext;
	using generated::SearchReplaceWindow::findText;
	using generated::SearchReplaceWindow::help;
	using generated::SearchReplaceWindow::matchCase;
	using generated::SearchReplaceWindow::regex;
	using generated::SearchReplaceWindow::replaceAll;
	using generated::SearchReplaceWindow::replaceCombo;
	using generated::SearchReplaceWindow::replaceItems;
	using generated::SearchReplaceWindow::replaceLabel;
	using generated::SearchReplaceWindow::replaceNext;
	using generated::SearchReplaceWindow::replaceText;
	using generated::SearchReplaceWindow::selectedRows;
	using generated::SearchReplaceWindow::skipComments;
	using generated::SearchReplaceWindow::skipTags;
	using generated::SearchReplaceWindow::styleAll;
	using generated::SearchReplaceWindow::styleField;
	using generated::SearchReplaceWindow::styleNone;
	using generated::SearchReplaceWindow::styles;
	using generated::SearchReplaceWindow::textField;
	using generated::SearchReplaceWindow::unicodeEscapes;
};
vl::WString Wide(std::string const& text) { return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size()))); }
std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
}
SearchReplaceDialog::SearchReplaceDialog(SubtitleDocument& document, std::shared_ptr<agi::NotificationSink> notifications, std::function<void()> applied, std::function<bool()> prepare)
	: document(document), notifications(std::move(notifications)), applied(std::move(applied)), prepare(std::move(prepare)) {
	auto layout = std::make_unique<SearchWindow>();
	BindLocalization(*layout);
	find_text = layout->findText;
	replace_text = layout->replaceText;
	find_items = layout->findItems;
	replace_items = layout->replaceItems;
	find_combo = layout->findCombo;
	replace_combo = layout->replaceCombo;
	replace_label = layout->replaceLabel;
	style_list = layout->styles;
	buttons = {{"matchCase", layout->matchCase}, {"regex", layout->regex}, {"unicodeEscapes", layout->unicodeEscapes}, {"skipComments", layout->skipComments}, {"skipTags", layout->skipTags}, {"findNext", layout->findNext}, {"findAll", layout->findAll}, {"replaceNext", layout->replaceNext}, {"replaceAll", layout->replaceAll}, {"cancel", layout->cancel}, {"help", layout->help}, {"styleAll", layout->styleAll}, {"styleNone", layout->styleNone}, {"textField", layout->textField}, {"styleField", layout->styleField}, {"actorField", layout->actorField}, {"effectField", layout->effectField}, {"allRows", layout->allRows}, {"selectedRows", layout->selectedRows}};
	groups = {std::vector<GuiSelectableButton *>{layout->textField, layout->styleField, layout->actorField, layout->effectField}, {layout->allRows, layout->selectedRows}};
	std::array group_keys{"Field", "Affect"};
	for (std::size_t g = 0; g < groups.size(); ++g) {
		auto selected = std::clamp(static_cast<int>(OPT_GET(std::string("Tool/Search Replace/") + group_keys[g])->GetInt()), 0, static_cast<int>(groups[g].size()) - 1);
		for (std::size_t i = 0; i < groups[g].size(); ++i) {
			groups[g][i]->SetSelected(std::cmp_equal(i, selected));
			Listen(groups[g][i]->Clicked, [this, g, i](auto *, auto&) { for (std::size_t n = 0; n < groups[g].size(); ++n) groups[g][n]->SetSelected(n == i); });
		}
	}
	for (auto const& [name, key] : std::array{std::pair{"matchCase", "Match Case"}, std::pair{"regex", "RegExp"}, std::pair{"unicodeEscapes", "Unicode Escapes"}, std::pair{"skipComments", "Skip Comments"}, std::pair{"skipTags", "Skip Tags"}})
		static_cast<GuiSelectableButton *>(buttons.at(name))->SetSelected(OPT_GET(std::string("Tool/Search Replace/") + key)->GetBool());
	UpdateHistory();
	if (find_items->GetItems().Count())
		find_text->LoadTextAndClearUndoRedo(find_items->GetItems().Get(0)->GetText());
	if (replace_items->GetItems().Count())
		replace_text->LoadTextAndClearUndoRedo(replace_items->GetItems().Get(0)->GetText());
	for (auto const& [combo, text, items] : std::array{std::tuple{find_combo, find_text, find_items}, std::tuple{replace_combo, replace_text, replace_items}}) {
		Listen(combo->SelectedIndexChanged, [combo, text, items](auto *, auto&) {
			auto index = combo->GetSelectedIndex();
			if (index >= 0 && index < items->GetItems().Count())
				text->SetText(items->GetItems().Get(index)->GetText());
		});
		Listen(items->ItemLeftButtonDown, [combo, text, items](auto *, auto& args) { text->SetText(items->GetItems().Get(args.itemIndex)->GetText()); combo->SetSubMenuOpening(false); text->SetFocused(); });
	}
	for (auto const& [name, operation] : std::array{std::pair{"findNext", SearchOperation::FindNext}, std::pair{"findAll", SearchOperation::FindAll}, std::pair{"replaceNext", SearchOperation::ReplaceNext}, std::pair{"replaceAll", SearchOperation::ReplaceAll}})
		Listen(buttons.at(name)->Clicked, [this, operation](auto *, auto&) { Process(operation); });
	for (auto const& [name, checked] : std::array{std::pair{"styleAll", true}, std::pair{"styleNone", false}})
		Listen(buttons.at(name)->Clicked, [this, checked](auto *, auto&) { for (vl::vint i = 0; i < style_list->GetItems().Count(); ++i) style_list->GetItems().Get(i)->SetChecked(checked); });
	Listen(layout->cancel->Clicked, [this](auto *, auto&) { Close(); });
	Listen(layout->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"https://aegisub.org/docs/latest/search-and-replace/", nullptr, nullptr, SW_SHOWNORMAL); });
	window = std::move(layout);
	Listen(window->WindowClosed, [this](auto *, auto&) { Persist(); open = false; closing = true; });
	keyboard = std::make_unique<KeyboardShortcuts>(*window, [this](NativeWindowKeyInfo const& info) {
		if (!open || closing || !window->GetEnabled() || info.ctrl || info.alt || info.shift || info.osSuper)
			return false;
		if (info.code == VKEY::KEY_ESCAPE) {
			if (GetOwnedPopup(*window))
				return false;
			Close();
			return true;
		}
		if (info.code != VKEY::KEY_RETURN)
			return false;
		if (auto *popup = GetOwnedPopup(*window); popup && IsFocusedComboPopup(*window, popup))
			return false;

		if (has_replace && IsBodyEditorFocused(*window, replace_text)) {
			Process(SearchOperation::ReplaceNext);
			return true;
		}
		for (auto const *name : {"findNext", "findAll", "replaceNext", "replaceAll", "cancel", "help", "styleAll", "styleNone"})
			if (IsBodyEditorFocused(*window, buttons.at(name)))
				return false;
		Process(SearchOperation::FindNext);
		return true;
	});
	document_connection = document.AddContentChangedListener([this] { cursor = {}; PopulateStyles(); });
	selection_connection = document.AddTextSelectionChangedListener([this] { cursor = {}; });
	PopulateStyles();
}
SearchReplaceDialog::~SearchReplaceDialog() {
	activation.Deactivate();
	document_connection.Disconnect();
	selection_connection.Disconnect();
	results.reset();
	keyboard.reset();
	Persist();
	if (open)
		window->Close();
	for (auto& detach : disconnect)
		detach();
}
SearchReplaceSettings SearchReplaceDialog::Settings() const {
	SearchReplaceSettings settings{};
	settings.find = Narrow(find_text->GetText());
	settings.replace_with = Narrow(replace_text->GetText());
	auto selected = [this](std::size_t g) { auto const& group = groups[g]; return static_cast<int>(std::distance(group.begin(), std::ranges::find_if(group, [](auto *b) { return b->GetSelected(); }))); };
	settings.field = static_cast<SearchReplaceSettings::Field>(selected(0));
	settings.limit_to = static_cast<SearchReplaceSettings::Limit>(selected(1));
	auto checked = [this](char const *name) { return static_cast<GuiSelectableButton *>(buttons.at(name))->GetSelected(); };
	settings.match_case = checked("matchCase");
	settings.use_regex = checked("regex");
	settings.use_unicode_escapes = checked("unicodeEscapes");
	settings.ignore_comments = checked("skipComments");
	settings.skip_tags = checked("skipTags");
	for (std::size_t i = 0; i < styles.size(); ++i)
		if (style_list->GetItems().Get(static_cast<vl::vint>(i))->GetChecked())
			settings.match_styles.push_back(styles[i]);
	return settings;
}
void SearchReplaceDialog::Persist() {
	auto settings = Settings();
	OPT_SET("Tool/Search Replace/Field")->SetInt(static_cast<int>(settings.field));
	OPT_SET("Tool/Search Replace/Affect")->SetInt(static_cast<int>(settings.limit_to));
	OPT_SET("Tool/Search Replace/Match Case")->SetBool(settings.match_case);
	OPT_SET("Tool/Search Replace/RegExp")->SetBool(settings.use_regex);
	OPT_SET("Tool/Search Replace/Unicode Escapes")->SetBool(settings.use_unicode_escapes);
	OPT_SET("Tool/Search Replace/Skip Comments")->SetBool(settings.ignore_comments);
	OPT_SET("Tool/Search Replace/Skip Tags")->SetBool(settings.skip_tags);
}
void SearchReplaceDialog::PopulateStyles() {
	std::set<std::string> checked;
	for (std::size_t i = 0; i < styles.size(); ++i)
		if (style_list->GetItems().Get(static_cast<vl::vint>(i))->GetChecked())
			checked.insert(styles[i]);
	styles = document.ReadOnlyFile() ? document.ReadOnlyFile()->GetStyles() : std::vector<std::string>{};
	style_list->GetItems().Clear();
	for (auto const& name : styles) {
		auto item = vl::Ptr(new list::TextItem(Wide(name)));
		item->SetChecked(checked.contains(name));
		style_list->GetItems().Add(item);
	}
}
void SearchReplaceDialog::UpdateHistory() {
	for (auto const& [items, key] : std::array{std::pair{find_items, "Find"}, std::pair{replace_items, "Replace"}}) {
		items->GetItems().Clear();
		if (config::mru)
			for (auto const& value : *config::mru->Get(key))
				items->GetItems().Add(vl::Ptr(new list::TextItem(Wide(agi::fs::PathToString(value)))));
	}
}
void SearchReplaceDialog::Process(SearchOperation operation, bool last) {
	if ((closing && !last) || !window->GetEnabled())
		return;
	auto settings = last ? *last_settings : Settings();
	if (settings.find.empty())
		return;
	auto const revision_before = document.Revision();
	bool refreshed = false;
	auto refresh = [&] {
		if (!refreshed && applied) {
			refreshed = true;
			applied();
		}
	};
	try {
		if (prepare && !prepare())
			return;
		last_settings = settings;
		auto outcome = document.SearchReplace(settings, operation, cursor);
		if (config::mru) {
			config::mru->Add("Find", settings.find);
			if (has_replace)
				config::mru->Add("Replace", settings.replace_with);
		}
		Persist();
		UpdateHistory();
		bool const all = operation == SearchOperation::FindAll || operation == SearchOperation::ReplaceAll;
		refresh();
		if (all) {
			results.reset();
			if (!outcome.matches.empty() || !outcome.replaced.empty())
				results = std::make_unique<SearchResultsDialog>(document, *owner, notifications, settings, std::move(outcome), operation == SearchOperation::ReplaceAll, applied, prepare, [this] {
					Focus();
					agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { if (results && !results->IsOpen()) results.reset(); });
				});
			else
				notifications->ShowInfo(_("Find and Replace"), _("No matches found."));
		}
		if (open && (!all || !results))
			find_text->SetFocused();
	}
	catch (agi::Exception const& e) {
		if (document.Revision() != revision_before)
			refresh();
		notifications->ShowError(_("Find and Replace"), e.GetMessage());
	}
	catch (std::exception const& e) {
		if (document.Revision() != revision_before)
			refresh();
		notifications->ShowError(_("Find and Replace"), e.what());
	}
}
void SearchReplaceDialog::Focus() {
	if (open) {
		window->GetNativeWindow()->SetActivate();
		find_text->SetFocused();
	}
}
bool SearchReplaceDialog::ExecuteLast(SearchOperation operation) {
	if (!last_settings)
		return false;
	Process(operation, true);
	return true;
}
void SearchReplaceDialog::Close() {
	if (!open || closing)
		return;
	closing = true;
	window->Close();
}
void SearchReplaceDialog::Show(GuiWindow& parent, bool replace) {
	if (!owner) {
		owner = &parent;
		Listen(owner->EnabledChanged, [this](auto *, auto&) { if (open && !closing) window->SetEnabled(owner->GetEnabled()); });
	}
	has_replace = replace;
	window->SetText(replace ? Tr("Replace") : Tr("Find"));
	for (auto *control : {static_cast<GuiControl *>(replace_combo), static_cast<GuiControl *>(replace_label), static_cast<GuiControl *>(buttons.at("replaceNext")), static_cast<GuiControl *>(buttons.at("replaceAll"))})
		control->SetVisible(replace);
	auto selected = document.SelectedText();
	if (!selected.empty())
		find_text->SetText(Wide(selected));
	if (!open) {
		closing = false;
		window->ForceCalculateSizeImmediately();
		static_cast<SearchWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
		window->GetNativeWindow()->SetParent(parent.GetNativeWindow());
		auto bounds = parent.GetNativeWindow()->GetBounds();
		auto size = window->GetNativeWindow()->GetBounds().GetSize();
		window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	}
	open = true;
	window->Show();
	window->GetNativeWindow()->SetActivate();
	find_text->SetFocused();
	find_text->SetCaret(TextPos(0, 0), TextPos(0, find_text->GetText().Length()));
}
}
