#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "font_picker_dialog.h"
#include "localization.h"
#include "AegisubFontPicker.h"
#include "AegisubIntegerSpinner.h"
#include "numeric_spinner.h"
#include "font_family_input.h"
#include "../../font_family_catalog_cache.h"
#include "../../font_variant_policy.h"
#include "../../gdi_font_resolver.h"
#include "../../options.h"
#include "../../ui_timer.h"
#include <GacUI.Windows.h>
#undef GetMessage
#include <algorithm>
#include <set>
#include <stdexcept>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class PickerWindow final : public generated::FontPickerWindow {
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
	}

	using generated::FontPickerWindow::accept;
	using generated::FontPickerWindow::bold;
	using generated::FontPickerWindow::cancel;
	using generated::FontPickerWindow::copyInformation;
	using generated::FontPickerWindow::face;
	using generated::FontPickerWindow::families;
	using generated::FontPickerWindow::familyCombo;
	using generated::FontPickerWindow::fontGroup;
	using generated::FontPickerWindow::information;
	using generated::FontPickerWindow::informationGroup;
	using generated::FontPickerWindow::italic;
	using generated::FontPickerWindow::replaceExplicit;
	using generated::FontPickerWindow::sizeSpinner;
	using generated::FontPickerWindow::status;
	using generated::FontPickerWindow::underline;
	using generated::FontPickerWindow::variantCombo;
	using generated::FontPickerWindow::variants;
	using generated::FontPickerWindow::vertical;
};
vl::WString ToWide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}
std::string ToNarrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
vl::WString VariantLabel(FontVariantRole role) {
	switch (role) {
		case FontVariantRole::Regular: return Tr("Regular");
		case FontVariantRole::Bold: return Tr("Bold");
		case FontVariantRole::Italic: return Tr("Italic");
		case FontVariantRole::BoldItalic: return Tr("Bold Italic");
		default: return Tr("Unknown");
	}
}
vl::WString MatchLabel(FontFamilyMatchKind match) {
	switch (match) {
		case FontFamilyMatchKind::Exact: return Tr("Exact");
		case FontFamilyMatchKind::CaseInsensitiveExact: return Tr("Case-insensitive exact");
		case FontFamilyMatchKind::Ambiguous: return Tr("Ambiguous");
		default: return Tr("Not found");
	}
}
vl::WString StatusLabel(FontVariantStatus status) {
	switch (status) {
		case FontVariantStatus::Canonical: return Tr("Canonical");
		case FontVariantStatus::NonCanonical: return Tr("Noncanonical");
		case FontVariantStatus::Synthetic: return Tr("Synthetic");
		default: return Tr("Unknown");
	}
}
std::string NameKind(FontFamilyNameKind kind) {
	switch (kind) {
		case FontFamilyNameKind::Win32Family: return _("Win32 family");
		case FontFamilyNameKind::TypographicFamily: return _("Typographic family");
		case FontFamilyNameKind::FullName: return _("Full name");
		case FontFamilyNameKind::PostScript: return _("PostScript name");
		default: return _("Platform alias");
	}
}
FontFaceDialogSelection Seed(std::string face, int size) {
	FontFaceDialogSelection value;
	value.face_name = std::move(face);
	value.point_size = size;
	return value;
}
}

FontFamilySelectionModel BuildGacFontFamilySelectionModel() {
	bool const localized = config::GetBoolOptionOrDefault("Subtitle/Font/Prefer Localized Family Names", true);
	bool const compact = config::GetBoolOptionOrDefault("Subtitle/Font/Compact Vertical Font List", false);
	auto catalog = localized ? font_family_catalog_cache::GetReadySnapshot() : font_family_catalog_cache::TryGetSnapshot();
	if (!catalog)
		font_family_catalog_cache::WarmAsync();
	GdiFontResolver native;
	auto faces = native.EnumerateAllFamilies();
	auto fallback = faces.horizontal;
	if (!compact)
		fallback.insert(fallback.end(), faces.vertical.begin(), faces.vertical.end());
	std::ranges::sort(fallback);
	fallback.erase(std::ranges::unique(fallback).begin(), fallback.end());
	auto model = BuildFontFamilySelectionModel(std::move(catalog), localized, std::move(fallback));
	model.vertical_ui_mode = compact ? VerticalFontUiMode::CompactToggle : VerticalFontUiMode::SystemList;
	FillVerticalCapability(model, faces.vertical);
	if (!compact && model.catalog)
		AppendVerticalFacenameChoices(model, faces.vertical);
	return model;
}

FontPickerDialog::FontPickerDialog(std::string face, int point_size, std::function<void(std::optional<std::pair<std::string, int>>)> completed)
	: FontPickerDialog(Seed(std::move(face), point_size), BuildGacFontFamilySelectionModel(), {}, [completed = std::move(completed)](std::optional<FontFaceDialogSelection> result) {
						   if (completed)
							   completed(result ? std::make_optional(std::pair{result->face_name, result->point_size}) : std::nullopt); }, FontCatalogMode::FollowReady) {}

FontPickerDialog::FontPickerDialog(FontFaceDialogSelection initial, FontFamilySelectionModel model, FontPickerHooks hooks,
								   std::function<void(std::optional<FontFaceDialogSelection>)> completed, FontCatalogMode catalog_mode)
	: model(std::make_shared<FontFamilySelectionModel const>(std::move(model))), selection(std::move(initial)), hooks(std::move(hooks)), resolver(CreatePlatformFontVariantResolver()), completed(std::move(completed)) {
	window = std::make_unique<PickerWindow>();
	BindLocalization(*static_cast<PickerWindow *>(window.get()));
	auto *layout = static_cast<PickerWindow *>(window.get());
	font_group = layout->fontGroup;
	information_group = layout->informationGroup;
	face = layout->face;
	family_combo = layout->familyCombo;
	variant_combo = layout->variantCombo;
	size_spinner = layout->sizeSpinner;
	ConfigureNumericSpinner(*size_spinner);
	size_up = size_spinner->GetIncreaseButton();
	size_down = size_spinner->GetDecreaseButton();
	size = size_spinner->GetTextEditor();
	families = layout->families;
	variants = layout->variants;
	bold = layout->bold;
	italic = layout->italic;
	underline = layout->underline;
	vertical = layout->vertical;
	replace_explicit = layout->replaceExplicit;
	status = layout->status;
	information = layout->information;
	buttons = {layout->accept, layout->cancel, layout->copyInformation};
	auto *information_viewport = information->GetContainerComposition()->GetParent();
	connections.Listen(information_viewport->CachedBoundsChanged, [this, information_viewport](GuiGraphicsComposition *, GuiEventArgs&) {
		auto *content = information->GetContainerComposition();
		auto minimum = content->GetPreferredMinSize();
		minimum.x = information_viewport->GetCachedBounds().Width();
		content->SetPreferredMinSize(minimum);
	});
	if (selection.effective_weight == 400 && selection.bold)
		selection.effective_weight = 700;
	implicit_base_weight = selection.effective_weight;
	implicit_base_italic = selection.italic;
	initial_face_name = selection.face_name;
	committed_family = selection.face_name;
	if (!selection.selected_family_id)
		if (auto const *record = this->model->ResolveRecord(selection.face_name))
			selection.selected_family_id = record->id;
	committed_family_id = selection.selected_family_id;
	face->LoadTextAndClearUndoRedo(ToWide(selection.face_name));
	size->LoadTextAndClearUndoRedo(vl::itow(std::clamp(selection.point_size, 0, 10000)));
	bold->SetSelected(selection.bold);
	italic->SetSelected(selection.italic);
	underline->SetSelected(selection.underline);
	vertical->SetVisible(this->model->UsesCompactVerticalToggle());
	vertical->GetBoundsComposition()->GetParent()->SetMinSizeLimitation(this->model->UsesCompactVerticalToggle() ? GuiGraphicsComposition::LimitToElementAndChildren : GuiGraphicsComposition::NoLimit);
	replace_explicit->SetSelected(selection.allow_replace_explicit);
	for (auto const& choice : this->model->choices)
		families->GetItems().Add(vl::Ptr(new list::TextItem(ToWide(choice.label))));
	SyncControls(false);
	connections.Listen(face->TextChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (syncing)
			return;
		selection.face_name = ToNarrow(face->GetText());
		selection.selected_family_id.reset();
		family_combo->SetSelectedIndex(-1);
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { MatchFamilies(); });
		SyncControls(false);
		QueuePreview();
	});
	connections.Listen(face->GetFocusableComposition()->GetEventReceiver()->lostFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (syncing)
			return;
		bool changed = selection.face_name != committed_family;
		committed_family = selection.face_name;
		if (changed) {
			committed_family_id = selection.selected_family_id;
			family_changed = true;
			selection.variant_modified = false;
			selection.weight_modified = false;
			selection.italic_modified = false;
		}
		SyncControls(changed);
		QueuePreview();
	});
	connections.Listen(family_combo->SelectedIndexChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (!syncing)
			CommitFamilyChoice(family_combo->GetSelectedIndex());
	});
	connections.Listen(family_combo->AfterSubMenuOpening, [this](GuiGraphicsComposition *, GuiEventArgs&) { MatchFamilies(true); });
	connections.Listen(families->ItemLeftButtonDown, [this](GuiGraphicsComposition *, GuiItemMouseEventArgs& args) { CommitFamilyChoice(args.itemIndex); });
	connections.Listen(variant_combo->SelectedIndexChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (syncing)
			return;
		auto index = variant_combo->GetSelectedIndex();
		if (index < 0 || std::cmp_greater_equal(index, variant_choices.size()))
			return;
		auto const& choice = variant_choices[index];
		selection.effective_weight = choice.weight;
		selection.bold = choice.weight == 700;
		selection.italic = choice.italic;
		selection.variant_modified = true;
		selection.weight_modified = true;
		selection.italic_modified = true;
		selection.implicit_variant_pinned = false;
		SyncControls(false);
		QueuePreview();
	});
	for (auto *control : {bold, italic, underline, replace_explicit}) {
		connections.Listen(control->SelectedChanged, [this, control](GuiGraphicsComposition *, GuiEventArgs&) {
			if (syncing)
				return;
			if (control == bold || control == italic) {
				selection.variant_modified = true;
				selection.weight_modified |= control == bold;
				selection.italic_modified |= control == italic;
				selection.implicit_variant_pinned = false;
				if (control == bold)
					selection.effective_weight = bold->GetSelected() ? 700 : 400;
			}
			selection.bold = bold->GetSelected();
			selection.italic = italic->GetSelected();
			selection.underline = underline->GetSelected();
			selection.allow_replace_explicit = replace_explicit->GetSelected();
			SyncControls(control == replace_explicit);
			QueuePreview();
		});
	}
	connections.Listen(vertical->SelectedChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (syncing)
			return;
		selection.face_name = FontFamilyCatalog::JoinVerticalPrefix(vertical->GetSelected(), FontFamilyCatalog::SplitVerticalPrefix(selection.face_name).second);
		syncing = true;
		face->SetText(ToWide(selection.face_name));
		syncing = false;
		committed_family = selection.face_name;
		SyncControls(false);
		QueuePreview();
	});
	connections.Listen(size->TextChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { if (!syncing) { SyncControls(false); QueuePreview(); } });
	connections.Listen(GetButton(FontPickerAction::Accept)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Accept(); });
	connections.Listen(GetButton(FontPickerAction::Cancel)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Cancel(); });
	connections.Listen(GetButton(FontPickerAction::CopyInformation)->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		auto writer = GetCurrentController()->ClipboardService()->WriteClipboard();
		if (!writer)
			throw std::runtime_error(_("Clipboard writer unavailable"));
		writer->SetText(information->GetText());
		if (!writer->Submit())
			throw std::runtime_error(_("Clipboard write failed"));
	});
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
		if (args.ctrl || args.shift || args.alt || args.osSuper)
			return;
		if (args.code == VKEY::KEY_ESCAPE) {
			args.handled = true;
			if (family_combo->GetSubMenuOpening())
				family_combo->SetSubMenuOpening(false);
			else if (variant_combo->GetSubMenuOpening())
				variant_combo->SetSubMenuOpening(false);
			else
				Cancel();
		}
		else if (args.code == VKEY::KEY_RETURN) {
			args.handled = true;
			if (family_combo->GetSubMenuOpening()) {
				CommitFamilyChoice(families->GetSelectedItemIndex());
				family_combo->SetSubMenuOpening(false);
			}
			else if (variant_combo->GetSubMenuOpening()) {
				variant_combo->SetSelectedIndex(variants->GetSelectedItemIndex());
				variant_combo->SetSubMenuOpening(false);
			}
			else
				Accept();
		}
	});
	window->GetBoundsComposition()->ForceCalculateSizeImmediately();
	static_cast<PickerWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
	if (catalog_mode == FontCatalogMode::FollowReady && !this->model->catalog) {
		auto timers = GetUiTimerHost();
		if (!timers)
			throw std::logic_error("Font catalog readiness requires a UI timer host");
		catalog_timer = timers->CreateTimer([this, weak = activation.GetLifetime()] {
			if (!weak.expired())
				AdoptReadyCatalog();
		});
	}
}

void FontPickerDialog::AdoptReadyCatalog() {
	if (!open || closing || accepting || family_combo->GetSubMenuOpening())
		return;
	auto catalog = font_family_catalog_cache::GetReadySnapshot();
	if (!catalog)
		return;
	std::vector<std::string> vertical_faces;
	vertical_faces.reserve(model->vertical_capable_bare_names.size());
	for (auto const& name : model->vertical_capable_bare_names)
		vertical_faces.push_back("@" + name);
	auto ready = BuildFontFamilySelectionModel(std::move(catalog), model->prefer_localized);
	if (ready.catalog->empty())
		ready.choices = model->choices;
	ready.vertical_ui_mode = model->vertical_ui_mode;
	FillVerticalCapability(ready, vertical_faces);
	if (!ready.UsesCompactVerticalToggle())
		AppendVerticalFacenameChoices(ready, vertical_faces);
	model = std::make_shared<FontFamilySelectionModel const>(std::move(ready));
	syncing = true;
	family_changed = false;
	selection.selected_family_id.reset();
	committed_family_id.reset();
	family_combo->SetSelectedIndex(-1);
	families->GetItems().Clear();
	for (auto const& choice : model->choices)
		families->GetItems().Add(vl::Ptr(new list::TextItem(ToWide(choice.label))));
	syncing = false;
	SyncControls(false);
	catalog_timer->Stop();
}

void FontPickerDialog::MatchFamilies(bool opening) {
	if (!open || closing || syncing)
		return;
	auto const match = MatchFontFamilyInput(face->GetText(), model->choices, config::GetBoolOptionOrDefault("Subtitle/Font/Use Contains Matching", true));
	RevealFontFamilyInputMatch(*family_combo, *families, match.first_match, opening,
							   config::GetBoolOptionOrDefault("Subtitle/Font/Auto Expand List On Input", true));
}

void FontPickerDialog::CommitFamilyChoice(vl::vint index) {
	if (syncing || index < 0 || std::cmp_greater_equal(index, model->choices.size()))
		return;
	auto const& item = model->choices[static_cast<std::size_t>(index)];
	bool const want_vertical = vertical->GetSelected() && model->SupportsVerticalWriting(item.family_id, item.label);
	selection.face_name = model->UsesCompactVerticalToggle() ? FontFamilyCatalog::JoinVerticalPrefix(want_vertical, item.label) : item.label;
	selection.selected_family_id = item.family_id ? std::make_optional(item.family_id) : std::nullopt;
	auto effective_committed_id = committed_family_id;
	if (!effective_committed_id)
		if (auto const *record = model->ResolveRecord(committed_family))
			effective_committed_id = record->id;
	bool const changed = selection.face_name != committed_family || selection.selected_family_id != effective_committed_id;
	syncing = true;
	face->SetText(ToWide(selection.face_name));
	syncing = false;
	committed_family = selection.face_name;
	committed_family_id = selection.selected_family_id;
	face_selected = true;
	if (changed) {
		family_changed = true;
		selection.variant_modified = false;
		selection.weight_modified = false;
		selection.italic_modified = false;
	}
	SyncControls(changed);
	QueuePreview();
}

void FontPickerDialog::SyncControls(bool changed_family) {
	syncing = true;
	auto const *record = selection.selected_family_id ? model->ResolveChoice(*selection.selected_family_id) : model->ResolveRecord(selection.face_name);
	if (!record && model->catalog) {
		auto named = model->catalog->ResolveInformationalName(selection.face_name);
		if (named.family)
			record = model->catalog->Find(*named.family);
	}
	if (changed_family && !selection.variant_modified) {
		if (!selection.implicit_variant_pinned) {
			implicit_base_weight = selection.effective_weight;
			implicit_base_italic = selection.italic;
		}
		selection.effective_weight = implicit_base_weight;
		selection.bold = implicit_base_weight == 700;
		selection.italic = implicit_base_italic;
		selection.implicit_variant_pinned = false;
		if (record) {
			auto adjusted = AdjustFamilySelection({.weight = implicit_base_weight, .italic = implicit_base_italic, .has_explicit_bold = selection.has_explicit_weight, .has_explicit_italic = selection.has_explicit_italic},
												  record->variant_profile, {.family_changed = true, .allow_replace_explicit = selection.allow_replace_explicit});
			if (adjusted.applied_implicit_selection) {
				selection.effective_weight = adjusted.selection.weight;
				selection.bold = adjusted.selection.weight == 700;
				selection.italic = adjusted.selection.italic;
				selection.implicit_variant_pinned = true;
			}
		}
	}
	bold->SetSelected(selection.bold);
	italic->SetSelected(selection.italic);
	underline->SetSelected(selection.underline);
	auto choices = record ? BuildVariantChoices(record->variant_profile) : std::vector<FontVariantChoice>{};
	bool const changed_choices = !std::ranges::equal(choices, variant_choices, [](auto const& a, auto const& b) {
		return a.role == b.role && a.weight == b.weight && a.italic == b.italic && a.status == b.status && a.entity_token == b.entity_token;
	});
	if (changed_choices) {
		variant_choices = std::move(choices);
		variants->GetItems().Clear();
		for (auto const& choice : variant_choices)
			variants->GetItems().Add(vl::Ptr(new list::TextItem(VariantLabel(choice.role))));
	}
	vl::vint selected_variant = -1;
	for (std::size_t index = 0; index < variant_choices.size(); ++index) {
		auto const& choice = variant_choices[index];
		if (choice.weight == selection.effective_weight && choice.italic == selection.italic)
			selected_variant = static_cast<vl::vint>(index);
	}
	variant_combo->SetSelectedIndex(selected_variant);
	variant_combo->SetVisible(variant_choices.size() > 1);
	variant_combo->GetBoundsComposition()->GetParent()->SetMinSizeLimitation(variant_choices.size() > 1 ? GuiGraphicsComposition::LimitToElementAndChildren : GuiGraphicsComposition::NoLimit);
	bool const capable = model->SupportsVerticalWriting(record ? record->id : 0, selection.face_name);
	vertical->SetEnabled(capable);
	vertical->SetSelected(!FontFamilyCatalog::SplitVerticalPrefix(selection.face_name).first.empty());
	bool uncertain = record && std::ranges::any_of(record->variant_profile.outcomes, [](auto const& outcome) { return outcome.status != FontVariantStatus::Canonical; });
	status->SetText(FontFamilyCatalog::ExceedsGdiFaceNameLimit(selection.face_name) ? Tr("Exceeds GDI face limit (31)") : !record                                           ? Tr("The selected name is not a confirmed font family alias.")
																													  : !record->variant_profile.automatic_pinning_reliable ? Tr("This variant profile is report-only; automatic pinning is disabled.")
																													  : uncertain                                           ? Tr("Some requested variants are unknown, noncanonical, or synthetic.")
																																											: L"");
	if (!size_spinner->GetValid())
		status->SetText(Tr("Font size must be an integer from 0 to 10000."));
	status->SetVisible(status->GetText().Length() > 0);
	status->GetBoundsComposition()->GetParent()->SetMinSizeLimitation(status->GetVisible() ? GuiGraphicsComposition::LimitToElementAndChildren : GuiGraphicsComposition::NoLimit);
	std::string text = _("Selected ASS name: ") + selection.face_name + "\n";
	if (model->catalog) {
		auto match = selection.selected_family_id && model->ResolveChoice(*selection.selected_family_id) ? FontFamilyMatchKind::Exact : model->catalog->Resolve(selection.face_name).match;
		text += _("Catalog match: ") + ToNarrow(MatchLabel(match)) + "\n";
	}
	else
		text += _("Catalog match: Font catalog unavailable\n");
	auto display = [this](std::string const& name) { return FontFamilyCatalog::JoinVerticalPrefix(!FontFamilyCatalog::SplitVerticalPrefix(selection.face_name).first.empty(), FontFamilyCatalog::SplitVerticalPrefix(name).second); };
	if (record) {
		text += _("Localized family name: ") + display(record->localized_family_name) + _("\nEnglish Win32 family name: ") + (record->english_win32_family_name.empty() ? _("Not available") : display(record->english_win32_family_name)) + "\n";
		if (selection.effective_weight == 400 || selection.effective_weight == 700) {
			auto const& outcome = record->variant_profile.For(selection.effective_weight == 700, selection.italic);
			text += _("Variant status: ") + ToNarrow(StatusLabel(outcome.status)) + "\n";
			if (outcome.realized_weight > 0)
				text += _("Realized weight: ") + std::to_string(outcome.realized_weight) + "\n";
			if (outcome.role != FontVariantRole::Unknown)
				text += _("Physical style: ") + ToNarrow(VariantLabel(outcome.role)) + "\n";
		}
		else
			text += _("Variant status: Numeric weight preserved; automatic pinning disabled\nRequested weight: ") + std::to_string(selection.effective_weight) + "\n";
		text += _("Known font names:\n");
		std::set<std::pair<std::string, std::string>> seen;
		for (auto const& name : record->names)
			if (seen.emplace(name.value, name.locale).second) {
				text += "  " + display(name.value) + " — " + NameKind(name.kind);
				if (!name.locale.empty())
					text += " [" + name.locale + "]";
				text += "\n";
			}
	}
	information->LoadTextAndClearUndoRedo(ToWide(text));
	GetButton(FontPickerAction::Accept)->SetEnabled(ReadSelection(*model).has_value());
	syncing = false;
}

std::optional<FontFaceDialogSelection> FontPickerDialog::ReadSelection(FontFamilySelectionModel const& current_model) {
	auto value = selection;
	if (value.face_name.empty() || !size_spinner->GetValid())
		return std::nullopt;
	value.point_size = static_cast<int>(size_spinner->GetParsedValue().Value());
	value.face_modified = face_selected || value.face_name != initial_face_name;
	if (value.face_modified && current_model.catalog && !value.selected_family_id && !current_model.ResolveRecord(value.face_name)) {
		auto named = current_model.catalog->ResolveInformationalName(value.face_name);
		if (named.family && named.variant_role != FontVariantRole::Unknown) {
			auto const *record = current_model.catalog->Find(*named.family);
			if (record) {
				value.selected_family_id = record->id;
				value.effective_weight = named.variant_role == FontVariantRole::Bold || named.variant_role == FontVariantRole::BoldItalic ? 700 : 400;
				value.bold = value.effective_weight == 700;
				value.italic = named.variant_role == FontVariantRole::Italic || named.variant_role == FontVariantRole::BoldItalic;
				value.variant_modified = true;
			}
		}
	}
	if ((family_changed || value.implicit_variant_pinned) && !value.variant_modified) {
		auto const *record = value.selected_family_id ? current_model.ResolveChoice(*value.selected_family_id) : current_model.ResolveRecord(value.face_name);
		auto profile = record && resolver ? BuildFontVariantProfileForFamily(*resolver, *record, value.charset, value.point_size) : std::nullopt;
		auto adjusted = profile ? AdjustFamilySelection({.weight = implicit_base_weight, .italic = implicit_base_italic, .has_explicit_bold = value.has_explicit_weight, .has_explicit_italic = value.has_explicit_italic}, *profile, {.family_changed = true, .allow_replace_explicit = value.allow_replace_explicit}) : FontVariantAdjustment{};
		value.effective_weight = adjusted.applied_implicit_selection ? adjusted.selection.weight : implicit_base_weight;
		value.italic = adjusted.applied_implicit_selection ? adjusted.selection.italic : implicit_base_italic;
		value.bold = value.effective_weight == 700;
		value.implicit_variant_pinned = adjusted.applied_implicit_selection;
	}
	return value;
}
void FontPickerDialog::QueuePreview() {
	if (!open || closing || preview_pending || !hooks.on_preview)
		return;
	preview_pending = true;
	GetApplication()->DelayExecuteInMainThread([this, weak = activation.GetLifetime()] {
		if (weak.expired())
			return;
		preview_pending = false;
		if (!open || closing)
			return;
		auto current_model = model;
		if (auto value = ReadSelection(*current_model)) {
			auto preview = hooks.on_preview;
			preview_dirty = true;
			preview(*value, *current_model);
		}
	},
											   16);
}
void FontPickerDialog::RevertPreview() {
	auto revert = preview_dirty ? hooks.on_revert : std::function<void()>{};
	preview_dirty = false;
	if (revert)
		revert();
}
FontPickerDialog::~FontPickerDialog() {
	activation.Deactivate();
	if (catalog_timer)
		catalog_timer->Stop();
	completed = {};
	RevertPreview();
	if (open) {
		result.reset();
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	connections.DisconnectAll();
}
void FontPickerDialog::Show(GuiWindow& owner) {
	open = true;
	window->MoveToScreenCenter();
	window->ShowModal(&owner, [this] {
		auto const weak = activation.GetLifetime();
		open = false;
		if (catalog_timer)
			catalog_timer->Stop();
		if (!result)
			RevertPreview();
		if (weak.expired())
			return;
		if (!activation.IsActive())
			return;
		pending = true;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			auto finish = std::move(completed);
			auto chosen = std::move(result);
			pending = false;
			if (finish)
				finish(std::move(chosen));
		});
	});
	face->SetFocused();
	if (catalog_timer && !model->catalog)
		catalog_timer->StartRepeating(100);
}
void FontPickerDialog::Accept() {
	if (!open || closing || accepting)
		return;
	auto const weak = activation.GetLifetime();
	accepting = true;
	bool const changed = selection.face_name != committed_family;
	if (changed) {
		family_changed = true;
		selection.variant_modified = false;
		selection.weight_modified = false;
		selection.italic_modified = false;
		committed_family = selection.face_name;
		committed_family_id = selection.selected_family_id;
		SyncControls(true);
	}
	auto current_model = model;
	auto value = ReadSelection(*current_model);
	if (!value) {
		accepting = false;
		return;
	}
	auto preview = hooks.on_preview;
	auto commit = hooks.on_commit;
	if (preview) {
		preview_dirty = true;
		preview(*value, *current_model);
		if (weak.expired())
			return;
		if (!open || closing)
			return;
	}
	result = *value;
	preview_dirty = false;
	closing = true;
	accepting = false;
	if (commit) {
		commit(*value, *current_model);
		if (weak.expired())
			return;
		if (!open)
			return;
	}
	window->Close();
}
void FontPickerDialog::Cancel() {
	if (!open || closing)
		return;
	result.reset();
	closing = true;
	window->Close();
}
}
