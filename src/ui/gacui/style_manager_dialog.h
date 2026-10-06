#pragma once
#include "ass_style.h"
#include "font_family_selection_model.h"
#include "subtitle_document.h"
#include "ui_dispatch.h"
#include "ui_services.h"
#include <GacUI.h>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <thread>
class AssStyleStorage;
namespace aegisub::gacui {
class StyleEditorDialog;
class SingleChoiceDialog;
class TextImportOptionsDialog;
class StyleManagerDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window, prompt;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	std::unique_ptr<StyleEditorDialog> editor;
	std::unique_ptr<SingleChoiceDialog> import_choice;
	std::unique_ptr<TextImportOptionsDialog> text_import_options;
	std::jthread import_worker;
	vl::presentation::controls::GuiComboBoxListControl *catalog = nullptr;
	vl::presentation::controls::GuiTextList *catalog_items = nullptr, *storage_list = nullptr, *current_list = nullptr, *prompt_choices = nullptr;
	vl::presentation::controls::GuiSinglelineTextBox *prompt_entry = nullptr;
	vl::presentation::controls::GuiMultilineTextBox *prompt_preview = nullptr;
	vl::presentation::controls::GuiButton *prompt_accept = nullptr, *prompt_cancel = nullptr;
	vl::presentation::controls::GuiLabel *prompt_message = nullptr;
	vl::presentation::compositions::GuiCellComposition *prompt_message_cell = nullptr, *prompt_entry_cell = nullptr;
	std::map<std::string, vl::presentation::controls::GuiButton *, std::less<>> buttons;
	SubtitleDocument& document;
	FontFamilySelectionModel font_model;
	std::unique_ptr<AssStyleStorage> storage;
	std::vector<AssStyle> current;
	std::vector<std::string> catalogs, issues;
	std::string clean_preview;
	vl::presentation::controls::GuiLabel *issue_tooltip = nullptr, *clean_tooltip = nullptr;
	std::shared_ptr<agi::InteractionSink> interactions;
	std::shared_ptr<agi::NotificationSink> notifications;
	std::shared_ptr<agi::FileDialogService> files;
	std::function<void()> completed, prompt_commit, show_help;
	std::vector<std::function<void()>> disconnect;
	agi::ui::UiActivationScope activation, import_activation;
	bool open = false, closing = false, pending = false, syncing = false, prompt_open = false, importing = false;
	bool child_active = false, owner_enabled = true;
	presentation::Revision current_revision = 0;
	AssFile const *observed_file = nullptr;
	agi::signal::Connection commit_connection;
	int pending_commit_type = 0;
	bool pending_new_file = false;
	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void Run(std::function<void()> const& action);
	void LoadCatalogs();
	void ChangeCatalog();
	void Reload(bool stored, std::vector<int> const& selected = {});
	void UpdateButtons();
	void Edit(bool stored, bool copy, bool fresh);
	void Transfer(bool to_storage);
	void Delete(bool stored);
	void Move(bool stored, int action);
	void Clipboard(bool stored, bool paste);
	void Import();
	void BeginImport(agi::fs::path const& path, presentation::Revision revision);
	void Clean();
	void NewCatalog();
	void DeleteCatalog();
	void ShowPrompt(int mode, std::string const& title, std::string const& message, std::vector<std::string> const& choices, std::function<void()> commit);
	void ClosePrompt(bool accept);
	void ChildActive(bool active);
	void SelectActiveStyle();
	void CheckCurrent() const;
	void ObserveScript();
	void ChooseImportedStyles(std::shared_ptr<std::vector<AssStyle>> const& styles, presentation::Revision revision);

	public:
	StyleManagerDialog(SubtitleDocument& document, FontFamilySelectionModel model,
					   std::shared_ptr<agi::FileDialogService> files, std::shared_ptr<agi::InteractionSink> interactions,
					   std::shared_ptr<agi::NotificationSink> notifications, std::function<void()> completed, std::function<void()> show_help = {});
	~StyleManagerDialog();
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetPromptWindow() const { return prompt_open ? prompt.get() : nullptr; }
	[[nodiscard]] StyleEditorDialog *GetStyleEditor() const { return editor.get(); }
	[[nodiscard]] SingleChoiceDialog *GetImportChoiceDialog() const { return import_choice.get(); }
	[[nodiscard]] TextImportOptionsDialog *GetTextImportOptionsDialog() const { return text_import_options.get(); }
	[[nodiscard]] bool IsImporting() const { return importing; }
	[[nodiscard]] agi::ui::WeakLifetime GetLifetime() const { return activation.GetLifetime(); }
	[[nodiscard]] vl::presentation::controls::GuiMultilineTextBox *GetCleanPreview() const { return prompt_preview; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(std::string_view name) const { return buttons.at(std::string(name)); }
	[[nodiscard]] vl::presentation::controls::GuiTextList *GetStorageList() const { return storage_list; }
	[[nodiscard]] vl::presentation::controls::GuiTextList *GetCurrentList() const { return current_list; }
	[[nodiscard]] vl::presentation::controls::GuiComboBoxListControl *GetCatalogControl() const { return catalog; }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetCatalogNameEditor() const { return prompt_entry; }
	[[nodiscard]] vl::presentation::controls::GuiTextList *GetImportList() const { return prompt_choices; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetPromptAcceptButton() const { return prompt_accept; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetPromptCancelButton() const { return prompt_cancel; }
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] bool IsBlockingOwner() const { return child_active || pending; }
};
}
