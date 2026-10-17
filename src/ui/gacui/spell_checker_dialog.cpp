#include "spell_checker_dialog.h"
#include "localization.h"
#include "translation_service.h"
#include "AegisubSpellChecker.h"
#include "ass_dialogue.h"
#include "include/aegisub/spellchecker.h"
#include "options.h"
#include <libaegisub/ass/dialogue_parser.h>
#include <libaegisub/exception.h>
#include "ui_services.h"
#include <libaegisub/scope_exit.h>
#include <boost/locale/conversion.hpp>
#include <unicode/locid.h>
#include <unicode/unistr.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <algorithm>
namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class SpellWindow final : public generated::SpellCheckerWindow {
	public:
	using generated::SpellCheckerWindow::add;
	using generated::SpellCheckerWindow::cancel;
	using generated::SpellCheckerWindow::help;
	using generated::SpellCheckerWindow::ignore;
	using generated::SpellCheckerWindow::ignoreAll;
	using generated::SpellCheckerWindow::language;
	using generated::SpellCheckerWindow::languages;
	using generated::SpellCheckerWindow::original;
	using generated::SpellCheckerWindow::remove;
	using generated::SpellCheckerWindow::replace;
	using generated::SpellCheckerWindow::replaceAll;
	using generated::SpellCheckerWindow::replacement;
	using generated::SpellCheckerWindow::skipComments;
	using generated::SpellCheckerWindow::skipUppercase;
	using generated::SpellCheckerWindow::suggestions;
};
WString Wide(std::string const& text) {
	return u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size())));
}
std::string Narrow(WString const& text) {
	auto bytes = wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
WString LanguageLabel(std::string const& code) {
	auto locale = icu::Locale::createCanonical(code.c_str());
	if (locale.isBogus() || !*locale.getISO3Language() || (*locale.getCountry() && !*locale.getISO3Country()))
		return Wide(code);
	if (*locale.getScript()) {
		icu::UnicodeString script;
		locale.getDisplayScript(icu::Locale::getEnglish(), script);
		if (script.isEmpty() || script == icu::UnicodeString::fromUTF8(locale.getScript()))
			return Wide(code);
	}
	if (*locale.getVariant()) {
		icu::UnicodeString variant;
		locale.getDisplayVariant(icu::Locale::getEnglish(), variant);
		if (variant.isEmpty() || variant == icu::UnicodeString::fromUTF8(locale.getVariant()))
			return Wide(code);
	}
	icu::UnicodeString label;
	locale.getDisplayName(icu::Locale::getEnglish(), label);
	std::string utf8;
	label.toUTF8String(utf8);
	return Wide(utf8.empty() ? code : utf8);
}
int Utf16Offset(std::string const& text, std::size_t byte) { return static_cast<int>(Wide(text.substr(0, byte)).Length()); }
std::size_t ByteOffset(std::string const& text, int utf16) {
	std::size_t byte = 0;
	int units = 0;
	while (byte < text.size() && units < utf16) {
		auto first = static_cast<unsigned char>(text[byte]);
		std::size_t length = first < 0x80 ? 1 : first < 0xE0 ? 2
											: first < 0xF0   ? 3
															 : 4;
		units += length == 4 ? 2 : 1;
		byte = std::min(text.size(), byte + length);
	}
	return byte;
}
}
SpellCheckerDialog::SpellCheckerDialog(SubtitleDocument& document, std::shared_ptr<agi::NotificationSink> notifications, std::function<bool()> prepare, std::function<void(bool)> changed)
	: document(document), notifications(std::move(notifications)), prepare(std::move(prepare)), changed(std::move(changed)) {
	auto layout = std::make_unique<SpellWindow>();
	BindLocalization(*layout);
	controls = {{"original", layout->original}, {"replacement", layout->replacement}, {"suggestions", layout->suggestions}, {"language", layout->language}, {"languages", layout->languages}, {"skipComments", layout->skipComments}, {"skipUppercase", layout->skipUppercase}, {"replace", layout->replace}, {"replaceAll", layout->replaceAll}, {"ignore", layout->ignore}, {"ignoreAll", layout->ignoreAll}, {"add", layout->add}, {"remove", layout->remove}, {"help", layout->help}, {"cancel", layout->cancel}};
	layout->skipComments->SetSelected(OPT_GET("Tool/Spell Checker/Skip Comments")->GetBool());
	layout->skipUppercase->SetSelected(OPT_GET("Tool/Spell Checker/Skip Uppercase")->GetBool());
	for (auto const& [name, option] : std::vector<std::pair<std::string, std::string>>{
			 {"skipComments", "Tool/Spell Checker/Skip Comments"}, {"skipUppercase", "Tool/Spell Checker/Skip Uppercase"}}) {
		auto *button = static_cast<GuiSelectableButton *>(controls.at(name));
		Listen(button->SelectedChanged, [this, button, option](auto *, auto&) { Run([button, option] { OPT_SET(option)->SetBool(button->GetSelected()); }); });
	}
	Listen(layout->replace->Clicked, [this](auto *, auto&) { Run([this] { Replace(false); }); });
	Listen(layout->replaceAll->Clicked, [this](auto *, auto&) { Run([this] { Replace(true); }); });
	Listen(layout->ignore->Clicked, [this](auto *, auto&) { Run([this] { FindNext(); }); });
	Listen(layout->ignoreAll->Clicked, [this](auto *, auto&) { Run([this] { ignored.insert(current_word); FindNext(); }); });
	Listen(layout->add->Clicked, [this](auto *, auto&) { Run([this] { engine->AddWord(current_word); FindNext(); }); });
	Listen(layout->remove->Clicked, [this](auto *, auto&) { Run([this] {
																engine->RemoveWord(Narrow(controls.at("replacement")->GetText()));
																Display(current_word);
															}); });
	Listen(layout->replacement->TextChanged, [this](auto *, auto&) { if (!syncing) Run([this] { RefreshDictionaryButtons(); }, false); });
	Listen(layout->suggestions->SelectionChanged, [this](auto *, auto&) {
		if (syncing)
			return;
		auto *list = static_cast<GuiTextList *>(controls.at("suggestions"));
		if (list->GetSelectedItemIndex() >= 0)
			controls.at("replacement")->SetText(list->GetSelectedItemText());
	});
	Listen(layout->suggestions->ItemLeftButtonDoubleClick, [this](auto *, auto&) { Run([this] { Replace(false); }); });
	Listen(layout->language->SelectedIndexChanged, [this](auto *, auto&) {
		if (syncing)
			return;
		Run([this] {
			auto index = static_cast<GuiComboBoxListControl *>(controls.at("language"))->GetSelectedIndex();
			if (index >= 0 && static_cast<std::size_t>(index) < language_codes.size()) {
				OPT_SET("Tool/Spell Checker/Language")->SetString(language_codes[index]);
				if (!engine->CanAddWord("a"))
					throw agi::InvalidInputException(_("The selected spellchecker dictionary is unavailable."));
				FindNext();
			}
		});
	});
	Listen(layout->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"https://aegisub.org/docs/latest/spell_checker/", nullptr, nullptr, SW_SHOWNORMAL); });
	Listen(layout->cancel->Clicked, [this](auto *, auto&) { Close(); });
	window = std::move(layout);
	Listen(window->WindowClosed, [this](auto *, auto&) { open = false; closing = true; });
	Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](auto *, GuiKeyEventArgs& args) {
		if (args.code == VKEY::KEY_ESCAPE && !args.ctrl && !args.alt && !args.shift && !args.osSuper) {
			args.handled = true;
			Close();
		}
	});
	content_connection = document.AddContentChangedListener([this] { Observe(); });
	active_connection = document.AddActiveLineChangedListener([this] { Observe(); });
}
SpellCheckerDialog::~SpellCheckerDialog() {
	content_connection.Disconnect();
	active_connection.Disconnect();
	if (window->GetOpening()) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	for (auto& detach : disconnect)
		detach();
}
void SpellCheckerDialog::Run(std::function<void()> const& action, bool prepare_owner) {
	if (!open || closing || local)
		return;
	local = true;
	auto restore = agi::make_scope_exit([this] { local = false; });
	try {
		if (prepare_owner && prepare && !prepare())
			return;
		if (prepare_owner && engine && had_word && (stale || revision != document.Revision())) {
			auto const *line = document.ActiveLine();
			stale = false;
			if (!line || document.ActiveRow() != row || line->Id != line_id || line->Text.get() != checked_text) {
				if (changed)
					changed(true);
				Reset();
				FindNext();
				return;
			}
			revision = document.Revision();
		}
		action();
	}
	catch (agi::Exception const& e) {
		Close();
		notifications->ShowError(_("Spell Checker"), e.GetMessage());
	}
	catch (std::exception const& e) {
		Close();
		notifications->ShowError(_("Spell Checker"), e.what());
	}
}
void SpellCheckerDialog::Reset() {
	row = document.ActiveRow();
	start_row = row;
	wrapped = false;
	cursor = document.ActiveLine() ? ByteOffset(document.ActiveText(), document.TextSelection().insertion_point) : 0;
	revision = document.Revision();
	automatic_commit = -1;
}
void SpellCheckerDialog::Observe() {
	if (!open || closing || local)
		return;
	stale = true;
}
void SpellCheckerDialog::RefreshDictionaryButtons() {
	auto *layout = static_cast<SpellWindow *>(window.get());
	layout->SetCanAdd(!current_word.empty() && engine->CanAddWord(current_word));
	layout->SetCanRemove(engine->CanRemoveWord(Narrow(controls.at("replacement")->GetText())));
}
void SpellCheckerDialog::Display(std::string const& word) {
	syncing = true;
	auto restore = agi::make_scope_exit([this] { syncing = false; });
	current_word = word;
	had_word = true;
	static_cast<GuiDocumentViewer *>(controls.at("original"))->LoadTextAndClearUndoRedo(Wide(word));
	auto suggestions = engine->GetSuggestions(word);
	controls.at("replacement")->SetText(Wide(suggestions.empty() ? word : suggestions.front()));
	auto *list = static_cast<GuiTextList *>(controls.at("suggestions"));
	list->GetItems().Clear();
	for (auto const& suggestion : suggestions)
		list->GetItems().Add(Ptr(new list::TextItem(Wide(suggestion))));
	auto *layout = static_cast<SpellWindow *>(window.get());
	layout->SetHasWord(true);
	RefreshDictionaryButtons();
	int first = Utf16Offset(checked_text, word_start), last = Utf16Offset(checked_text, word_start + word_length);
	document.SetTextSelection({.insertion_point = last, .selection_start = first, .selection_end = last});
	if (changed)
		changed(false);
}
void SpellCheckerDialog::FindNext() {
	automatic_commit = -1;
	if (revision != document.Revision() || document.ActiveRow() != row)
		Reset();
	else if (document.ActiveLine())
		cursor = ByteOffset(document.ActiveText(), document.TextSelection().insertion_point);
	while (auto const *line = document.SpellCheckLine(row)) {
		bool skip = line->Comment && OPT_GET("Tool/Spell Checker/Skip Comments")->GetBool();
		checked_text = line->Text.get();
		line_id = line->Id;
		if (!skip) {
			auto tokens = agi::ass::TokenizeDialogueBody(checked_text);
			agi::ass::SplitWords(checked_text, tokens);
			std::size_t offset = 0;
			bool replaced = false;
			for (auto const& token : tokens) {
				std::size_t begin = offset;
				offset += token.length;
				if (token.type != agi::ass::DialogueTokenType::WORD || begin < cursor)
					continue;
				auto word = checked_text.substr(begin, token.length);
				if (ignored.count(word) || engine->CheckWord(word) ||
					(OPT_GET("Tool/Spell Checker/Skip Uppercase")->GetBool() && word == boost::locale::to_upper(word)))
					continue;
				word_start = begin;
				word_length = token.length;
				cursor = offset;
				bool navigated = document.ActiveRow() != row;
				document.SelectKeyboard(row);
				revision = document.Revision();
				if (navigated && changed)
					changed(true);
				auto found = replacements.find(word);
				if (found == replacements.end()) {
					Display(word);
					return;
				}
				auto text = checked_text;
				text.replace(begin, token.length, found->second);
				int end = Utf16Offset(text, begin + found->second.size());
				bool mutated = document.ApplySpellCheckReplacement(revision, line_id, checked_text, begin, token.length, found->second, {.insertion_point = end, .selection_start = end, .selection_end = end}, &automatic_commit);
				if (changed)
					changed(mutated);
				revision = document.Revision();
				cursor = begin + found->second.size();
				replaced = true;
				break;
			}
			if (replaced)
				continue;
		}
		if (wrapped && row == start_row)
			break;
		if (++row == document.RowCount()) {
			row = 0;
			wrapped = true;
		}
		cursor = 0;
	}
	Close();
	notifications->ShowInfo(_("Spell checking complete."), had_word ? _("Aegisub has finished checking spelling of this script.") : _("Aegisub has found no spelling mistakes in this script."));
}
void SpellCheckerDialog::Replace(bool all) {
	auto const *line = document.ActiveLine();
	if (!line || document.Revision() != revision || line->Id != line_id || line->Text.get() != checked_text) {
		Reset();
		FindNext();
		return;
	}
	auto replacement = Narrow(controls.at("replacement")->GetText());
	if (all)
		replacements[current_word] = replacement;
	auto text = checked_text;
	text.replace(word_start, word_length, replacement);
	int end = Utf16Offset(text, word_start + replacement.size());
	bool mutated = document.ApplySpellCheckReplacement(revision, line_id, checked_text, word_start, word_length, replacement, {.insertion_point = end, .selection_start = end, .selection_end = end});
	if (changed)
		changed(mutated);
	revision = document.Revision();
	cursor = word_start + replacement.size();
	FindNext();
}
void SpellCheckerDialog::SetOwnerReady(bool ready) {
	static_cast<SpellWindow *>(window.get())->SetOwnerReady(ready);
}
void SpellCheckerDialog::Close() {
	if (!open || closing)
		return;
	closing = true;
	open = false;
	window->Close();
}
void SpellCheckerDialog::Show(GuiWindow& owner) {
	if (open) {
		window->GetNativeWindow()->SetActivate();
		return;
	}
	if (closing)
		return;
	open = true;
	window->GetNativeWindow()->SetParent(owner.GetNativeWindow());
	Listen(owner.EnabledChanged, [this, &owner](auto *, auto&) { if (open) window->SetEnabled(owner.GetEnabled()); });
	Run([this] {
		engine = SpellCheckerFactory::GetSpellChecker();
		if (!engine)
			throw agi::InvalidInputException(_("No spellchecker available."));
		language_codes = engine->GetLanguageList();
		if (language_codes.empty())
			throw agi::InvalidInputException(_("No spellchecker dictionaries available."));
		syncing = true;
		auto restore = agi::make_scope_exit([this] { syncing = false; });
		auto *items = static_cast<GuiTextList *>(controls.at("languages"));
		for (auto const& code : language_codes)
			items->GetItems().Add(Ptr(new list::TextItem(LanguageLabel(code))));
		auto selected = std::ranges::find(language_codes, OPT_GET("Tool/Spell Checker/Language")->GetString());
		for (auto const& fallback : {"en", "en_US"})
			if (selected == language_codes.end())
				selected = std::ranges::find(language_codes, fallback);
		if (selected == language_codes.end())
			selected = language_codes.begin();
		static_cast<GuiComboBoxListControl *>(controls.at("language"))->SetSelectedIndex(std::distance(language_codes.begin(), selected));
		OPT_SET("Tool/Spell Checker/Language")->SetString(*selected);
		if (!engine->CanAddWord("a"))
			throw agi::InvalidInputException(_("The selected spellchecker dictionary is unavailable."));
		Reset();
		FindNext();
	});
	if (!open)
		return;
	window->ForceCalculateSizeImmediately();
	auto bounds = owner.GetNativeWindow()->GetBounds(), size = window->GetNativeWindow()->GetBounds();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.Width()) / 2, bounds.Top() + (bounds.Height() - size.Height()) / 2));
	window->Show();
	window->GetNativeWindow()->SetActivate();
	controls.at("replacement")->SetFocused();
}
}
