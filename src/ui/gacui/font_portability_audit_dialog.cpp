#include "font_portability_audit_dialog.h"
#include "localization.h"
#include "AegisubFontPortabilityAudit.h"
#include "ass_file.h"
#include "ass_dialogue.h"
#include "ass_style.h"
#include "font_family_catalog_cache.h"
#include "font_variant_resolver.h"
#include "options.h"
#include "ui_services.h"
#include <GacUI.Windows.h>
#undef GetMessage
#include <algorithm>
#include <format>
namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class AuditWindow final : public generated::FontPortabilityAuditWindow {
	public:
#define EXPOSE(name) using generated::FontPortabilityAuditWindow::name;
	EXPOSE(filter)
	EXPOSE(filterItems)
	EXPOSE(localized)
	EXPOSE(english)
	EXPOSE(allowExplicit)
	EXPOSE(findings)
	EXPOSE(summary)
	EXPOSE(details)
	EXPOSE(selectSafe)
	EXPOSE(clear)
	EXPOSE(apply)
	EXPOSE(cancel)
#undef EXPOSE
};
WString Wide(std::string const& text) { return u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size()))); }
bool Includes(FontPortabilityAuditFilter filter, bool name) {
	return filter == FontPortabilityAuditFilter::All || (name ? filter == FontPortabilityAuditFilter::Names : filter == FontPortabilityAuditFilter::Variants);
}
FontVariantAuditProfileProvider MakeLiveProfileProvider(
	FontVariantResolver& resolver,
	FontFamilyCatalog const& catalog) {
	return [&resolver, &catalog](aegisub::ass::AssFontRequest const& request)
			   -> std::optional<FontFamilyVariantProfile> {
		return BuildFontVariantProfileForRequest(resolver, catalog, request);
	};
}

std::string MatchKindText(FontFamilyMatchKind kind) {
	switch (kind) {
		case FontFamilyMatchKind::None: return _("No match");
		case FontFamilyMatchKind::Exact: return _("Exact");
		case FontFamilyMatchKind::CaseInsensitiveExact: return _("Case-insensitive exact");
		case FontFamilyMatchKind::Ambiguous: return _("Ambiguous");
	}
	return _("Unknown");
}

std::string NameKindText(FontFamilyNameKind kind) {
	switch (kind) {
		case FontFamilyNameKind::Win32Family: return _("Win32 family");
		case FontFamilyNameKind::TypographicFamily: return _("Typographic family");
		case FontFamilyNameKind::FullName: return _("Full name");
		case FontFamilyNameKind::PostScript: return _("PostScript");
		case FontFamilyNameKind::PlatformAlias: return _("Platform alias");
	}
	return _("Unknown");
}

std::string NameReasonText(std::string const& reason) {
	if (reason == "font_family_catalog_unavailable")
		return _("The installed font family catalog is unavailable.");
	if (reason == "ambiguous_family_alias")
		return _("The name matches more than one installed font family.");
	if (reason == "unrecognized_family_name")
		return _("The name is not a confirmed Win32 family name for an installed font.");
	if (reason == "english_win32_name_unavailable")
		return _("This family has no English Win32 family name.");
	if (reason == "preferred_family_name_unavailable")
		return _("The selected target name is unavailable for this family.");
	if (reason == "gdi_family_name_too_long")
		return _("The target name exceeds the GDI family-name length limit.");
	if (reason == "noncanonical_family_name_case")
		return _("The family name uses noncanonical letter case.");
	if (reason == "localized_win32_family_alias")
		return _("Replace the localized Win32 family name with its English form.");
	if (reason == "english_win32_family_alias")
		return _("Replace the English Win32 family name with its localized form.");
	if (reason == "win32_family_alias")
		return _("Replace this confirmed Win32 family alias with the selected target name.");
	if (reason == "font_state_preservation_unproven")
		return _("Font selection cannot be proven unchanged for all affected text; report only, not applied automatically.");
	return reason;
}

std::string NameSourceText(FontNameSourceLocation const& source) {
	if (source.kind == FontNameSourceKind::Style)
		return std::string(_("Style")) + std::string(" \"") + source.style + std::string("\"");

	auto text = source.comment ? std::string(_("Comment line ")) : std::string(_("Dialogue line "));
	text += std::to_string(source.line);
	text += ", \\fn #";
	text += std::to_string(source.override_index + 1);
	if (!source.style.empty())
		text += std::string(" (") + _("style") + std::string(" \"") + source.style + std::string("\")");
	return text;
}

std::string ClassificationText(FontVariantAuditClassification classification) {
	switch (classification) {
		case FontVariantAuditClassification::ImplicitBoldFallback:
			return _("Implicit Bold fallback");
		case FontVariantAuditClassification::ImplicitItalicFallback:
			return _("Implicit Italic fallback");
		case FontVariantAuditClassification::ImplicitBoldItalicFallback:
			return _("Implicit Bold Italic fallback");
		case FontVariantAuditClassification::NonCanonical:
			return _("Noncanonical variant");
		case FontVariantAuditClassification::Synthetic:
			return _("Synthetic variant");
		case FontVariantAuditClassification::Unknown:
			return _("Unknown variant");
	}
	return _("Unknown variant");
}

std::string StatusText(FontVariantStatus status) {
	switch (status) {
		case FontVariantStatus::Canonical: return _("Canonical");
		case FontVariantStatus::NonCanonical: return _("Noncanonical");
		case FontVariantStatus::Synthetic: return _("Synthetic");
		case FontVariantStatus::Unknown: return _("Unknown");
	}
	return _("Unknown");
}

std::string RoleText(FontVariantRole role) {
	switch (role) {
		case FontVariantRole::Regular: return _("Regular");
		case FontVariantRole::Bold: return _("Bold");
		case FontVariantRole::Italic: return _("Italic");
		case FontVariantRole::BoldItalic: return _("Bold Italic");
		case FontVariantRole::Unknown: return _("Unknown");
	}
	return _("Unknown");
}

std::string VariantSourceText(FontVariantAuditSource const& source) {
	if (source.kind == FontVariantAuditSourceKind::Style) {
		auto text = std::string(_("Style")) + std::string(" \"") + source.style + std::string("\"");
		if (source.line > 0)
			text += FormatTr(" (line {})", source.line);
		return text;
	}

	auto text = source.comment ? std::string(_("Comment line ")) : std::string(_("Dialogue line "));
	text += std::to_string(source.line);
	text += ", \\fn #";
	text += std::to_string(source.fn_override_index + 1);
	if (!source.style.empty())
		text += std::string(" (") + _("style") + std::string(" \"") + source.style + std::string("\")");
	return text;
}

std::string VariantReasonText(std::string const& reason) {
	if (reason == "implicit_bold_fallback")
		return _("The Normal request resolves to the family's native Bold face.");
	if (reason == "implicit_italic_fallback")
		return _("The non-Italic request resolves to the family's native Italic face.");
	if (reason == "implicit_bold_italic_fallback")
		return _("The ordinary request resolves to the family's native Bold Italic face.");
	if (reason == "explicit_variant_override_preserved")
		return _("An explicit \\b or \\i override is preserved unless replacement is enabled.");
	if (reason == "numeric_weight_report_only")
		return _("An exact numeric \\b weight cannot be verified from the RBIZ family profile.");
	if (reason == "transform_variant_report_only")
		return _("Font state originating in a transform is report-only.");
	if (reason == "synthetic_variant")
		return _("The active font backend synthesizes this requested variant.");
	if (reason == "noncanonical_variant")
		return _("The selected backend result cannot be represented safely as an RBIZ fix.");
	if (reason == "font_state_preservation_unproven")
		return _("Font selection cannot be proven unchanged for all affected text; report only, not applied automatically.");
	if (reason == "variant_profile_unavailable")
		return _("The installed family has no reliable variant profile for this request.");
	if (reason == "font_family_catalog_unavailable")
		return _("The installed font family catalog is unavailable.");
	if (reason == "ambiguous_family_alias")
		return _("The font name matches more than one installed family.");
	if (reason == "unrecognized_family_name")
		return _("The font name does not resolve to an installed family.");
	return reason;
}

}

FontPortabilityAuditDialog::FontPortabilityAuditDialog(SubtitleDocument& document, FontPortabilityAuditFilter filter, std::function<bool()> can_apply, std::function<void()> completed)
	: document(document), completed(std::move(completed)), can_apply(std::move(can_apply)) {
	auto layout = std::make_unique<AuditWindow>();
	BindLocalization(*layout);
#define MAP(name) controls.emplace(#name, layout->name);
	MAP(filter)
	MAP(filterItems)
	MAP(localized)
	MAP(english)
	MAP(allowExplicit)
	MAP(findings)
	MAP(summary)
	MAP(details)
	MAP(selectSafe)
	MAP(clear)
	MAP(apply)
	MAP(cancel)
#undef MAP
	window = std::move(layout);
	notifications = CreateNotificationSink(*window, activation.GetLifetime());
	auto *view = static_cast<AuditWindow *>(window.get());
	for (auto const& label : {Tr("All findings"), Tr("Family names"), Tr("Variants")})
		view->filterItems->GetItems().Add(Ptr(new list::TextItem(label)));
	view->filter->SetSelectedIndex(static_cast<int>(filter));
	bool localized = true;
	try {
		localized = OPT_GET("Subtitle/Font/Prefer Localized Family Names")->GetBool();
	}
	catch (...) {
	}
	view->localized->SetSelected(localized);
	view->english->SetSelected(!localized);
	Listen(view->filter->SelectedIndexChanged, [this](auto *, auto&) { if (!syncing) RebuildVisibleFindings(); });
	for (auto *button : {view->localized, view->english}) {
		button->SetAutoSelection(false);
		Listen(button->Clicked, [this, button](auto *, auto&) {
			auto *view = static_cast<AuditWindow *>(window.get());
			view->localized->SetSelected(button == view->localized);
			view->english->SetSelected(button == view->english);
			RebuildNames();
		});
	}
	Listen(view->allowExplicit->SelectedChanged, [this](auto *, auto&) { if (!syncing) RebuildVariants(); });
	Listen(view->findings->SelectionChanged, [this](auto *, auto&) { if (!syncing) UpdateDetails(); });
	Listen(view->findings->ItemChecked, [this](auto *, GuiItemEventArgs& args) {
		if (syncing || args.itemIndex < 0 || static_cast<std::size_t>(args.itemIndex) >= visible.size())
			return;
		auto *view = static_cast<AuditWindow *>(window.get());
		auto const finding = visible[static_cast<std::size_t>(args.itemIndex)];
		bool checked = view->findings->GetItems().Get(args.itemIndex)->GetChecked();
		if (finding.name)
			selection.SetNameSelected(plan.names, finding.index, checked);
		else
			selection.SetVariantSelected(plan.variants, finding.index, checked);
		syncing = true;
		view->findings->GetItems().Get(args.itemIndex)->SetChecked(finding.name ? selection.IsNameSelected(finding.index) : selection.IsVariantSelected(finding.index));
		syncing = false;
		UpdateDetails();
		UpdateSummary();
	});
	Listen(view->selectSafe->Clicked, [this](auto *, auto&) { SelectSafe(true); });
	Listen(view->clear->Clicked, [this](auto *, auto&) { SelectSafe(false); });
	Listen(view->apply->Clicked, [this](auto *, auto&) { Apply(); });
	Listen(view->cancel->Clicked, [this](auto *, auto&) { window->Close(); });
	Listen(window->GetBoundsComposition()->GetEventReceiver()->keyDown, [this](auto *, GuiKeyEventArgs& args) {
		if (args.ctrl || args.alt || args.shift || args.osSuper)
			return;
		if (args.code == VKEY::KEY_ESCAPE) {
			args.handled = true;
			window->Close();
		}
		else if (args.code == VKEY::KEY_RETURN && controls.at("apply")->GetEnabled()) {
			args.handled = true;
			Apply();
		}
	});
	BuildInitialPlan();
	window->ForceCalculateSizeImmediately();
}
FontPortabilityAuditOptions FontPortabilityAuditDialog::CurrentOptions() const {
	auto *view = static_cast<AuditWindow *>(window.get());
	FontPortabilityAuditOptions options;
	options.name_target = view->localized->GetSelected() ? FontNameNormalizationTarget::Localized : FontNameNormalizationTarget::EnglishWin32;
	options.variant.allow_replace_explicit = view->allowExplicit->GetSelected();
	return options;
}
FontPortabilityAuditFilter FontPortabilityAuditDialog::CurrentFilter() const {
	auto index = static_cast<AuditWindow *>(window.get())->filter->GetSelectedIndex();
	return index == 1 ? FontPortabilityAuditFilter::Names : index == 2 ? FontPortabilityAuditFilter::Variants
																	   : FontPortabilityAuditFilter::All;
}
FontFamilyCatalog const& FontPortabilityAuditDialog::CurrentCatalog() const {
	static FontFamilyCatalog const empty;
	return catalog ? *catalog : empty;
}
FontPortabilityAuditPlan FontPortabilityAuditDialog::BuildPlan() const {
	auto resolver = CreatePlatformFontVariantResolver();
	auto profiles = MakeLiveProfileProvider(*resolver, CurrentCatalog());
	return BuildFontPortabilityAuditPlan(*snapshot, CurrentCatalog(), CurrentOptions(), {}, profiles);
}
void FontPortabilityAuditDialog::BuildInitialPlan() {
	auto detached = std::make_shared<AssFile>();
	auto const& source = *document.ReadOnlyFile();
	for (auto const& style : source.Styles) {
		auto copy = std::make_unique<AssStyle>(style);
		detached->Styles.push_back(*copy);
		copy.release();
	}
	for (auto const& event : source.Events) {
		auto copy = std::make_unique<AssDialogue>(static_cast<AssDialogueBase const&>(event));
		detached->Events.push_back(*copy);
		copy.release();
	}
	snapshot = std::move(detached);
	expected_revision = document.Revision();
	catalog = font_family_catalog_cache::TryGetSnapshot();
	plan = BuildPlan();
	selection.Reset(plan, CurrentFilter());
	RebuildVisibleFindings();
}
void FontPortabilityAuditDialog::RebuildNames() {
	auto rebuilt = BuildPlan();
	plan.options.name_target = rebuilt.options.name_target;
	plan.names = std::move(rebuilt.names);
	selection.ResetNames(plan.names, Includes(CurrentFilter(), true));
	RebuildVisibleFindings();
}
void FontPortabilityAuditDialog::RebuildVariants() {
	auto rebuilt = BuildPlan();
	plan.options.variant = rebuilt.options.variant;
	plan.variants = std::move(rebuilt.variants);
	selection.ResetVariants(plan.variants, Includes(CurrentFilter(), false));
	RebuildVisibleFindings();
}
void FontPortabilityAuditDialog::RebuildVisibleFindings() {
	auto *view = static_cast<AuditWindow *>(window.get());
	syncing = true;
	view->SetNamesEnabled(Includes(CurrentFilter(), true));
	view->SetVariantsEnabled(Includes(CurrentFilter(), false));
	visible.clear();
	rows.clear();
	view->findings->GetItems().Clear();
	auto add = [&](bool name, std::size_t index, std::string row) {
		auto item = Ptr(new list::TextItem(Wide(row)));
		item->SetChecked(name ? selection.IsNameSelected(index) : selection.IsVariantSelected(index));
		view->findings->GetItems().Add(item);
		rows.push_back(std::move(row));
		visible.push_back({.name = name, .index = index});
	};
	if (Includes(CurrentFilter(), true))
		for (std::size_t i = 0; i < plan.names.changes.size(); ++i) {
			auto const& change = plan.names.changes[i];
			add(true, i, _("[Family name] ") + NameSourceText(change.source) + ": " + change.current_name + (change.recommended_name.empty() ? _(" [Needs review]") : " -> " + change.recommended_name));
		}
	if (Includes(CurrentFilter(), false))
		for (std::size_t i = 0; i < plan.variants.findings.size(); ++i) {
			auto const& finding = plan.variants.findings[i];
			add(false, i, _("[Variant] ") + VariantSourceText(finding.source) + ": " + finding.family + " - " + ClassificationText(finding.classification) + (finding.safe_to_apply ? "" : _(" [Review only]")));
		}
	if (!visible.empty())
		view->findings->SetSelected(0, true);
	syncing = false;
	UpdateDetails();
	UpdateSummary();
}
void FontPortabilityAuditDialog::UpdateSummary() {
	auto safe_names = std::ranges::count_if(plan.names.changes, [](auto const& c) { return c.safe_to_apply; });
	auto safe_variants = std::ranges::count_if(plan.variants.findings, [](auto const& c) { return c.safe_to_apply; });
	switch (CurrentFilter()) {
		case FontPortabilityAuditFilter::Names: summary_text = FormatTr("Scanned names: {}    Safe changes: {}    Issues: {}", plan.names.scanned_name_count, safe_names, plan.names.changes.size() - safe_names); break;
		case FontPortabilityAuditFilter::Variants: summary_text = FormatTr("Scanned styles: {}    Explicit font spans: {}    Safe fixes: {}    Review: {}", plan.variants.scanned_style_count, plan.variants.scanned_override_span_count, safe_variants, plan.variants.findings.size() - safe_variants); break;
		case FontPortabilityAuditFilter::All: summary_text = FormatTr("Font names: {} findings, {} safe    Variants: {} findings, {} safe", plan.names.changes.size(), safe_names, plan.variants.findings.size(), safe_variants); break;
	}
	summary_text += FormatTr("\nSelected fixes: {}", selection.SelectedNameCount() + selection.SelectedVariantCount());
	if (!plan.names.catalog_available || !plan.variants.catalog_available)
		summary_text += _("\nThe installed font family catalog is unavailable; changes cannot be applied.");
	auto *view = static_cast<AuditWindow *>(window.get());
	view->summary->SetText(Wide(summary_text));
	view->SetApplyEnabled(plan.names.catalog_available && plan.variants.catalog_available && selection.HasSelection());
}
void FontPortabilityAuditDialog::SelectSafe(bool selected) {
	selection.SelectSafe(plan, CurrentFilter(), selected);
	auto *view = static_cast<AuditWindow *>(window.get());
	syncing = true;
	for (std::size_t i = 0; i < visible.size(); ++i) {
		auto const finding = visible[i];
		view->findings->GetItems().Get(static_cast<vint>(i))->SetChecked(finding.name ? selection.IsNameSelected(finding.index) : selection.IsVariantSelected(finding.index));
	}
	syncing = false;
	UpdateSummary();
}
void FontPortabilityAuditDialog::Apply() {
	if (!open || !selection.HasSelection())
		return;
	if (!can_apply()) {
		notifications->ShowError(_("Audit Font Portability"), _("The subtitle editor has pending or invalid input. No fixes were applied."));
		return;
	}
	auto resolver = CreatePlatformFontVariantResolver();
	auto result = document.ApplyFontPortabilityAudit(plan, selection.SelectedNameIndices(), selection.SelectedVariantIndices(), CurrentOptions(), MakeLiveProfileProvider(*resolver, CurrentCatalog()), expected_revision);
	if (!result.success) {
		notifications->ShowError(_("Audit Font Portability"), _("The subtitles or installed font profile changed after the audit. No fixes were applied.\n\n") + result.error);
		BuildInitialPlan();
		return;
	}
	window->Close();
}
void FontPortabilityAuditDialog::UpdateDetails() {
	auto const selected = static_cast<AuditWindow *>(window.get())->findings->GetSelectedItemIndex();
	if (selected < 0 ||
		static_cast<std::size_t>(selected) >= visible.size()) {
		details_text = visible.empty() ? _("No font portability findings.") : "";
		auto *details = static_cast<AuditWindow *>(window.get())->details;
		details->LoadTextAndClearUndoRedo(Wide(details_text));
		details->SetCaret(TextPos(0, 0), TextPos(0, 0));
		details->EnsureTextPositionVisible(TextPos(0, 0), true);
		return;
	}

	auto const current = visible[static_cast<std::size_t>(selected)];
	std::string text;
	if (current.name) {
		auto const& change = plan.names.changes[current.index];
		text += _("Category: Family name\n");
		text += std::string(_("Source: ")) + NameSourceText(change.source) + std::string("\n");
		text += std::string(_("Current name: ")) + change.current_name + std::string("\n");
		text += std::string(_("Recommended name: ")) +
				(change.recommended_name.empty() ? std::string(_("Not available")) : change.recommended_name) + std::string("\n");
		text += std::string(_("Status: ")) +
				(change.safe_to_apply ? std::string(_("Safe to apply")) : std::string(_("Review only"))) + std::string("\n");
		text += std::string(_("Match: ")) + MatchKindText(change.match_kind) + std::string("\n");
		text += std::string(_("Reason: ")) + NameReasonText(change.reason_code) + std::string("\n");
		text += std::string(_("Rule: ")) + change.reason_code;

		if (catalog && !catalog->empty()) {
			auto const resolved = catalog->Resolve(change.current_name);
			if (resolved.family) {
				if (auto const *record = catalog->Find(*resolved.family)) {
					text += std::string("\n\n") + std::string(_("Installed family information")) + std::string("\n");
					text += std::string(_("Localized family name: ")) +
							std::string(record->localized_family_name) + std::string("\n");
					text += std::string(_("English Win32 family name: ")) +
							(record->english_win32_family_name.empty()
								 ? std::string(_("Not available"))
								 : std::string(record->english_win32_family_name));
					for (auto const& name : record->names) {
						text += std::string("\n") + NameKindText(name.kind);
						if (!name.locale.empty())
							text += std::string(" [") + name.locale + std::string("]");
						text += std::string(": ") + name.value;
					}
				}
			}
		}
	}
	else {
		auto const& finding = plan.variants.findings[current.index];
		text += _("Category: Variant\n");
		text += std::string(_("Source: ")) + VariantSourceText(finding.source) + std::string("\n");
		text += std::string(_("Family: ")) + finding.family + std::string("\n");
		text += std::string(_("Classification: ")) + ClassificationText(finding.classification) + std::string("\n");
		text += std::string(_("Variant profile status: ")) + StatusText(finding.status) + std::string("\n");
		text += std::string(_("Physical role: ")) + RoleText(finding.realized_role) + std::string("\n");
		text += FormatTr("ASS request: weight {}, italic {}, size {:.2f}\n",
						 finding.requested_weight, finding.requested_italic ? _("yes") : _("no"),
						 finding.height);
		if (finding.pin_bold || finding.pin_italic) {
			std::string fix;
			if (finding.pin_bold)
				fix += "\\b1";
			if (finding.pin_italic)
				fix += "\\i1";
			text += std::string(_("Suggested fix: ")) + fix + std::string("\n");
		}
		else
			text += _("Suggested fix: Report only\n");
		text += std::string(_("Status: ")) +
				(finding.safe_to_apply ? std::string(_("Safe to apply")) : std::string(_("Review only"))) + std::string("\n");
		text += std::string(_("Reason: ")) + VariantReasonText(finding.reason_code) + std::string("\n");
		text += std::string(_("Rule: ")) + finding.reason_code;
	}

	details_text = std::move(text);
	auto *details = static_cast<AuditWindow *>(window.get())->details;
	details->LoadTextAndClearUndoRedo(Wide(details_text));
	details->SetCaret(TextPos(0, 0), TextPos(0, 0));
	details->EnsureTextPositionVisible(TextPos(0, 0), true);
}

void FontPortabilityAuditDialog::Show(GuiWindow& parent) {
	owner = &parent;
	previous_focus = parent.GetGraphicsHost()->GetFocusedComposition();
	open = true;
	auto bounds = parent.GetNativeWindow()->GetBounds();
	auto size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	window->ShowModal(&parent, [this] {
		open = false;
		if (!activation.IsActive())
			return;
		pending = true;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			if (previous_focus)
				owner->GetGraphicsHost()->SetFocus(previous_focus);
			pending = false;
			if (completed)
				completed();
		});
	});
	controls.at("filter")->SetFocused();
}
FontPortabilityAuditDialog::~FontPortabilityAuditDialog() {
	activation.Deactivate();
	completed = {};
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	for (auto& detach : disconnect)
		detach();
}
}
