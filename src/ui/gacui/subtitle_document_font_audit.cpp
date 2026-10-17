#include "subtitle_document.h"
#include "translation_service.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_style.h"

namespace aegisub::gacui {
FontPortabilityAuditApplyResult SubtitleDocument::ApplyFontPortabilityAudit(
	FontPortabilityAuditPlan const& plan,
	std::span<std::size_t const> names,
	std::span<std::size_t const> variants,
	FontPortabilityAuditOptions options,
	FontVariantAuditProfileProvider const& profile_provider,
	presentation::Revision expected_revision) {
	FontPortabilityAuditApplyResult result;
	if (!file || revision != expected_revision) {
		result.error = _("Subtitle state changed after the font audit; no fixes were applied");
		return result;
	}
	if (!font_preview_lines.empty()) {
		result.error = _("A font preview is active; finish it before applying font audit fixes");
		return result;
	}
	AssFile prepared;
	for (auto const& style : file->Styles) {
		auto copy = std::make_unique<AssStyle>(style);
		prepared.Styles.push_back(*copy);
		copy.release();
	}
	for (auto const& event : file->Events) {
		auto copy = std::make_unique<AssDialogue>(static_cast<AssDialogueBase const&>(event));
		prepared.Events.push_back(*copy);
		copy.release();
	}
	result = ApplyFontPortabilityAuditChanges(prepared, plan, names, variants, options, profile_provider);
	if (!result.success || (!result.styles_changed && !result.dialogue_text_changed))
		return result;
	std::vector<AssDialogue const *> changed;
	changed.reserve(file->Events.size());
	auto staged_event = prepared.Events.begin();
	for (auto const& event : file->Events) {
		if (event.Text != staged_event->Text)
			changed.push_back(&event);
		++staged_event;
	}
	EnsureHistory();
	UpdateHistoryBookmark();
	auto staged_style = prepared.Styles.begin();
	for (auto& style : file->Styles) {
		if (style.font != staged_style->font || style.bold != staged_style->bold || style.italic != staged_style->italic || style.GetEntryData() != staged_style->GetEntryData())
			style.SwapFontState(*staged_style);
		++staged_style;
	}
	staged_event = prepared.Events.begin();
	for (auto& event : file->Events) {
		if (event.Text != staged_event->Text)
			event.Text.swap(staged_event->Text);
		++staged_event;
	}
	int type = 0;
	if (result.styles_changed)
		type |= AssFile::COMMIT_STYLES;
	if (result.dialogue_text_changed)
		type |= AssFile::COMMIT_DIAG_TEXT;
	RecordChange(changed, type, _("apply font portability audit fixes"));
	return result;
}
}
