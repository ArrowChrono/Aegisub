#pragma once

#include "event_connections.h"

#include "ui_dispatch.h"
#include "../../font_face_dialog_types.h"
#include "../../font_family_selection_model.h"
#include "../../font_variant_resolver.h"
#include <GacUI.h>
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class UiTimer;

namespace aegisub::gacui::generated {
class NumericSpinner;
}

namespace aegisub::gacui {
class KeyboardShortcuts;

enum class FontPickerAction { Accept,
							  Cancel,
							  CopyInformation };
FontFamilySelectionModel BuildGacFontFamilySelectionModel();

enum class FontCatalogMode { Fixed, FollowReady };

struct FontPickerHooks {
	std::function<void(FontFaceDialogSelection const&, FontFamilySelectionModel const&)> on_preview;
	std::function<void(FontFaceDialogSelection const&, FontFamilySelectionModel const&)> on_commit;
	std::function<void()> on_revert;
};

class FontPickerDialog {
	generated::NumericSpinner *size_spinner = nullptr;
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiSinglelineTextBox *face = nullptr, *size = nullptr;
	vl::presentation::controls::GuiMultilineTextBox *information = nullptr;
	vl::presentation::controls::GuiComboBoxListControl *family_combo = nullptr, *variant_combo = nullptr;
	vl::presentation::controls::GuiButton *size_up = nullptr, *size_down = nullptr;
	vl::presentation::controls::GuiTextList *families = nullptr, *variants = nullptr;
	vl::presentation::controls::GuiSelectableButton *bold = nullptr, *italic = nullptr, *underline = nullptr, *vertical = nullptr, *replace_explicit = nullptr;
	vl::presentation::controls::GuiLabel *status = nullptr;
	vl::presentation::controls::GuiControl *font_group = nullptr, *information_group = nullptr;
	std::array<vl::presentation::controls::GuiButton *, 3> buttons{};
	std::shared_ptr<FontFamilySelectionModel const> model;
	FontFaceDialogSelection selection;
	FontPickerHooks hooks;
	std::unique_ptr<FontVariantResolver> resolver;
	std::unique_ptr<UiTimer> catalog_timer;
	std::vector<FontVariantChoice> variant_choices;
	EventConnections connections;
	std::unique_ptr<KeyboardShortcuts> keyboard;
	std::function<void(std::optional<FontFaceDialogSelection>)> completed;
	agi::ui::UiActivationScope activation;
	std::optional<FontFaceDialogSelection> result;
	bool open = false, closing = false, pending = false, syncing = false, preview_dirty = false, preview_pending = false, family_changed = false;
	bool accepting = false;
	bool face_selected = false;
	int implicit_base_weight = 400;
	bool implicit_base_italic = false;
	std::string initial_face_name;
	std::string committed_family;
	std::optional<FontFamilyId> committed_family_id;
	void MatchFamilies(bool opening = false);
	void AdoptReadyCatalog();
	void CommitFamilyChoice(vl::vint index);
	void SyncControls(bool changed_family);
	void QueuePreview();
	void RevertPreview();
	std::optional<FontFaceDialogSelection> ReadSelection(FontFamilySelectionModel const& current_model);
	void Accept();
	void Cancel();

	public:
	FontPickerDialog(std::string face, int point_size, std::function<void(std::optional<std::pair<std::string, int>>)> completed);
	FontPickerDialog(FontFaceDialogSelection initial, FontFamilySelectionModel model, FontPickerHooks hooks,
					 std::function<void(std::optional<FontFaceDialogSelection>)> completed, FontCatalogMode catalog_mode = FontCatalogMode::Fixed);
	~FontPickerDialog();
	FontPickerDialog(FontPickerDialog const&) = delete;
	FontPickerDialog& operator=(FontPickerDialog const&) = delete;
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetButton(FontPickerAction action) const { return buttons.at(static_cast<std::size_t>(action)); }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetFaceEditor() const { return face; }
	[[nodiscard]] vl::presentation::controls::GuiSinglelineTextBox *GetSizeEditor() const { return size; }
	[[nodiscard]] vl::presentation::controls::GuiComboBoxListControl *GetFamilyCombo() const { return family_combo; }
	[[nodiscard]] vl::presentation::controls::GuiComboBoxListControl *GetVariantCombo() const { return variant_combo; }
	[[nodiscard]] vl::presentation::controls::GuiButton *GetSizeStepButton(bool up) const { return up ? size_up : size_down; }
	[[nodiscard]] vl::presentation::controls::GuiTextList *GetFamilyList() const { return families; }
	[[nodiscard]] vl::presentation::controls::GuiTextList *GetVariantList() const { return variants; }
	[[nodiscard]] vl::presentation::controls::GuiSelectableButton *GetBoldControl() const { return bold; }
	[[nodiscard]] vl::presentation::controls::GuiSelectableButton *GetItalicControl() const { return italic; }
	[[nodiscard]] vl::presentation::controls::GuiSelectableButton *GetUnderlineControl() const { return underline; }
	[[nodiscard]] vl::presentation::controls::GuiSelectableButton *GetVerticalControl() const { return vertical; }
	[[nodiscard]] vl::presentation::controls::GuiSelectableButton *GetReplaceExplicitControl() const { return replace_explicit; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetFontGroup() const { return font_group; }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetInformationGroup() const { return information_group; }
	[[nodiscard]] vl::presentation::controls::GuiLabel *GetStatusControl() const { return status; }
	[[nodiscard]] vl::presentation::controls::GuiMultilineTextBox *GetInformationControl() const { return information; }
	[[nodiscard]] bool IsOpen() const { return open || pending; }
};
}
