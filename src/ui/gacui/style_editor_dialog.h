#pragma once

#include "ass_style.h"
#include "font_family_selection_model.h"
#include "ui_dispatch.h"

#include <GacUI.h>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class AssFile;
class TransientFontSet;
class SubtitlesProvider;
namespace agi {
class NotificationSink;
}

namespace aegisub::gacui {
class ColorPickerDialog;
namespace generated {
class ColorSwatchButton;
}

class StyleEditorDialog {
	std::unique_ptr<vl::presentation::controls::GuiWindow> window;
	vl::presentation::controls::GuiWindow *owner = nullptr;
	vl::presentation::compositions::GuiGraphicsComposition *previous_focus = nullptr;
	vl::presentation::compositions::GuiBoundsComposition *preview_bounds = nullptr;
	std::map<std::string, vl::presentation::controls::GuiControl *, std::less<>> controls;
	std::vector<std::function<void()>> disconnect;
	std::unique_ptr<ColorPickerDialog> color_dialog;
	std::array<generated::ColorSwatchButton *, 5> color_swatches{};
	std::unique_ptr<AssFile> preview_file;
	std::unique_ptr<SubtitlesProvider> renderer;
	vl::Ptr<vl::presentation::elements::GuiImageFrameElement> preview_image;
	AssStyle work;
	FontFamilySelectionModel font_model;
	std::vector<FontVariantChoice> variants;
	std::string committed_family;
	std::optional<FontFamilyId> selected_family_id;
	std::optional<FontFamilyId> committed_family_id;
	bool family_changed = false;
	bool variant_modified = false;
	bool base_bold = false;
	bool base_italic = false;
	bool syncing = false;
	bool open = false;
	bool pending = false;
	bool closing = false;
	bool preview_pending = false;
	std::function<bool(AssStyle const&)> apply;
	std::function<void()> completed;
	std::shared_ptr<agi::NotificationSink> notifications;
	bool preview_failure_notified = false;
	agi::ui::UiActivationScope activation;

	template <typename Event, typename Callback>
	void Listen(Event& event, Callback callback) {
		auto handler = event.AttachLambda(callback);
		disconnect.emplace_back([event = &event, handler] { event->Detach(handler); });
	}
	void LoadControls();
	bool ReadControls();
	void RefreshColorSwatches();
	void UpdatePreview();
	void QueuePreview();
	void UpdateFamily(bool commit);
	void MatchFamilies(bool opening);
	void CommitFamilyChoice(vl::vint index);
	void UpdateVariant();
	void PickColor(int slot);
	void Apply(bool close);
	void Close();

	public:
	StyleEditorDialog(AssStyle initial, FontFamilySelectionModel model,
					  std::shared_ptr<const TransientFontSet> transient_fonts,
					  std::function<bool(AssStyle const&)> apply, std::function<void()> completed,
					  std::shared_ptr<agi::NotificationSink> notifications = {});
	~StyleEditorDialog();
	StyleEditorDialog(StyleEditorDialog const&) = delete;
	StyleEditorDialog& operator=(StyleEditorDialog const&) = delete;
	void Show(vl::presentation::controls::GuiWindow& owner);
	[[nodiscard]] bool IsOpen() const { return open || pending; }
	[[nodiscard]] agi::ui::WeakLifetime GetLifetime() const { return activation.GetLifetime(); }
	[[nodiscard]] vl::presentation::controls::GuiWindow *GetWindow() const { return window.get(); }
	[[nodiscard]] vl::presentation::controls::GuiControl *GetControl(std::string_view name) const;
	[[nodiscard]] ColorPickerDialog *GetColorDialog() const { return color_dialog.get(); }
	[[nodiscard]] AssStyle const& Draft() const { return work; }
	[[nodiscard]] vl::presentation::compositions::GuiBoundsComposition *GetPreviewComposition() const { return preview_bounds; }
	[[nodiscard]] vl::Ptr<vl::presentation::INativeImage> GetPreviewImage() const { return preview_image->GetImage(); }
};
}
