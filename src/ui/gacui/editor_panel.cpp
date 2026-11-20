#include "editor_panel.h"

#include "editor_window.h"
#include "localization.h"

#include <memory>

namespace aegisub::gacui {
using namespace vl::presentation::compositions;

EditorPanel *EditorPanel::Mount(GuiGraphicsComposition& host) {
	auto panel = std::unique_ptr<EditorPanel, decltype(&SafeDeleteControl)>(new EditorPanel, SafeDeleteControl);
	if (!host.AddChild(panel->GetBoundsComposition()))
		throw vl::Error(L"Editor panel must attach to its host.");
	return panel.release();
}

EditorPanel::EditorPanel() { BindLocalization(*this); }

void EditorPanel::PopulateMounts(EditorMounts& mounts) const {
	mounts.buttons[static_cast<std::size_t>(EditorAction::Apply)] = editApply;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Discard)] = editDiscard;
	mounts.panel = {
		.body = editBody,
		.start = editStart,
		.end = editEnd,
		.duration = editDuration,
		.comment = editComment,
		.style = editStyle,
		.style_items = editStyleItems,
		.style_edit = editStyleEdit,
		.actor_combo = editActorCombo,
		.actor_items = editActorItems,
		.actor = editActor,
		.effect_combo = editEffectCombo,
		.effect_items = editEffectItems,
		.effect = editEffect,
		.layer = editLayer,
		.margins = {editMargin0, editMargin1, editMargin2},
		.char_count = editCharCount,
		.button_images = {editImage0.Obj(), editImage1.Obj(), editImage2.Obj(), editImage3.Obj(), editImage4.Obj(), editImage5.Obj(), editImage6.Obj(), editImage7.Obj(), editImage8.Obj(), editImage9.Obj()},
		.modes = {editModeAss, editModeExact, editModeFrame},
		.show_original = editShowOriginal,
		.original = editOriginal,
		.original_row = editOriginalRow,
		.table = editTable};
	mounts.buttons[static_cast<std::size_t>(EditorAction::Bold)] = editBold;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Italic)] = editItalic;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Underline)] = editUnderline;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Strikeout)] = editStrikeout;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Font)] = editFont;
	mounts.buttons[static_cast<std::size_t>(EditorAction::ColorPrimary)] = editColorPrimary;
	mounts.buttons[static_cast<std::size_t>(EditorAction::ColorSecondary)] = editColorSecondary;
	mounts.buttons[static_cast<std::size_t>(EditorAction::ColorOutline)] = editColorOutline;
	mounts.buttons[static_cast<std::size_t>(EditorAction::ColorShadow)] = editColorShadow;
	mounts.buttons[static_cast<std::size_t>(EditorAction::NextLine)] = editNextLine;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Revert)] = editRevert;
	mounts.buttons[static_cast<std::size_t>(EditorAction::Clear)] = editClear;
	mounts.buttons[static_cast<std::size_t>(EditorAction::ClearText)] = editClearText;
	mounts.buttons[static_cast<std::size_t>(EditorAction::InsertOriginal)] = editInsertOriginal;
}

}
