#include "style_editor_dialog.h"

#include "AegisubStyleEditor.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "color_picker_dialog.h"
#include "font_variant_policy.h"
#include "font_variant_resolver.h"
#include "include/aegisub/subtitles_provider.h"
#include "options.h"
#include "ui_services.h"
#include "video_frame.h"

#include <libaegisub/exception.h>

#include <GacUI.Windows.h>
#undef GetMessage
#include <Shellapi.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <format>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class StyleWindow final : public generated::StyleEditorWindow {
	bool persist_location = false;

	public:
	void FitClientSize(Size client_size) {
		auto *native = GetNativeWindow();
		if (!native)
			return;
		auto current = native->GetClientSize();
		auto logical = native->Convert(current);
		auto requested = native->Convert(client_size);
		auto rounded = native->Convert(requested);
		if (rounded.x < client_size.x)
			++requested.x.value;
		if (rounded.y < client_size.y)
			++requested.y.value;
		if (logical.x < client_size.x)
			current.x = requested.x;
		if (logical.y < client_size.y)
			current.y = requested.y;
		if (native->GetClientSize() != current)
			native->SetClientSize(current);
	}
	void UpdateClientSizeAfterRendering(Size, Size client_size) override { FitClientSize(client_size); }
	void Moved() override {
		GuiWindow::Moved();
		auto minimum = GetGraphicsHost()->GetMainComposition()->GetCachedMinSize();
		auto current = GetClientSize();
		if (current.x < minimum.x || current.y < minimum.y)
			FitClientSize(Size(std::max(current.x, minimum.x), std::max(current.y, minimum.y)));
		if (!persist_location || !config::opt)
			return;
		auto bounds = GetNativeWindow()->GetBounds();
		OPT_SET("Tool/Style Editor/Last/X")->SetInt(bounds.x1.value);
		OPT_SET("Tool/Style Editor/Last/Y")->SetInt(bounds.y1.value);
		OPT_SET("Tool/Style Editor/Last/Width")->SetInt(bounds.Width().value);
		OPT_SET("Tool/Style Editor/Last/Height")->SetInt(bounds.Height().value);
		OPT_SET("Tool/Style Editor/Maximized")->SetBool(GetNativeWindow()->GetSizeState() == INativeWindow::Maximized);
	}
	void RestoreLocation(GuiWindow& owner) {
		persist_location = false;
		auto *native = GetNativeWindow();
		auto owner_bounds = owner.GetNativeWindow()->GetBounds();
		auto center = [&] {
			auto size = native->GetBounds().GetSize();
			SetLocation(NativePoint(owner_bounds.x1.value + (owner_bounds.Width().value - size.x.value) / 2, owner_bounds.y1.value + (owner_bounds.Height().value - size.y.value) / 2));
		};
		auto x = static_cast<vl::vint>(config::GetIntOptionOrDefault("Tool/Style Editor/Last/X", -1));
		auto y = static_cast<vl::vint>(config::GetIntOptionOrDefault("Tool/Style Editor/Last/Y", -1));
		if (x == -1 && y == -1)
			center();
		else {
			SetLocation(NativePoint(x, y));
			auto w = config::GetIntOptionOrDefault("Tool/Style Editor/Last/Width", -1);
			auto h = config::GetIntOptionOrDefault("Tool/Style Editor/Last/Height", -1);
			if (w > 0 && h > 0)
				native->SetBounds(NativeRect(NativePoint(x, y), NativeSize(w, h)));
			auto minimum = GetBoundsComposition()->GetCachedMinSize();
			auto current = GetClientSize();
			if (current.x < minimum.x || current.y < minimum.y)
				FitClientSize(minimum);
			auto *screens = GetCurrentController()->ScreenService();
			auto *screen = screens->GetScreen(native);
			if (!screen) {
				center();
				screen = screens->GetScreen(native);
			}
			if (!screen)
				return;
			auto area = screen->GetClientBounds();
			auto size = native->GetBounds().GetSize();
			x = std::max(x, area.x1.value);
			y = std::max(y, area.y1.value);
			if (x + size.x.value > area.x2.value - 1)
				x = std::max(area.x1.value, area.x2.value - 1 - size.x.value);
			if (y + size.y.value > area.y2.value - 1)
				y = std::max(area.y1.value, area.y2.value - 1 - size.y.value);
			SetLocation(NativePoint(x, y));
		}
		persist_location = true;
		if (native->GetMaximizedBox() && config::GetBoolOptionOrDefault("Tool/Style Editor/Maximized", false))
			ShowMaximized();
	}

#define EXPOSE(name) using generated::StyleEditorWindow::name
	EXPOSE(name);
	EXPOSE(family);
	EXPOSE(familyCombo);
	EXPOSE(familyItems);
	EXPOSE(variant);
	EXPOSE(variantItems);
	EXPOSE(fontsize);
	EXPOSE(bold);
	EXPOSE(italic);
	EXPOSE(underline);
	EXPOSE(strikeout);
	EXPOSE(vertical);
	EXPOSE(fontInfo);
	EXPOSE(color0);
	EXPOSE(color1);
	EXPOSE(color2);
	EXPOSE(color3);
	EXPOSE(margin0);
	EXPOSE(margin1);
	EXPOSE(margin2);
	EXPOSE(align1);
	EXPOSE(align2);
	EXPOSE(align3);
	EXPOSE(align4);
	EXPOSE(align5);
	EXPOSE(align6);
	EXPOSE(align7);
	EXPOSE(align8);
	EXPOSE(align9);
	EXPOSE(outlineWidth);
	EXPOSE(shadowWidth);
	EXPOSE(opaque);
	EXPOSE(scalex);
	EXPOSE(scaley);
	EXPOSE(angle);
	EXPOSE(spacing);
	EXPOSE(encoding);
	EXPOSE(encodingItems);
	EXPOSE(previewText);
	EXPOSE(previewColor);
	EXPOSE(previewBox);
	EXPOSE(previewImage);
	EXPOSE(accept);
	EXPOSE(cancel);
	EXPOSE(apply);
	EXPOSE(help);
	EXPOSE(numericUp0);
	EXPOSE(numericDown0);
	EXPOSE(numericUp1);
	EXPOSE(numericDown1);
	EXPOSE(numericUp2);
	EXPOSE(numericDown2);
	EXPOSE(numericUp3);
	EXPOSE(numericDown3);
	EXPOSE(numericUp4);
	EXPOSE(numericDown4);
	EXPOSE(numericUp5);
	EXPOSE(numericDown5);
	EXPOSE(numericUp6);
	EXPOSE(numericDown6);
	EXPOSE(numericUp7);
	EXPOSE(numericDown7);
	EXPOSE(numericUp8);
	EXPOSE(numericDown8);
	EXPOSE(numericUp9);
	EXPOSE(numericDown9);
#undef EXPOSE
};
vl::WString Wide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}
std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
constexpr int Encodings[] = {0, 1, 2, 77, 128, 129, 130, 134, 136, 161, 162, 163, 177, 178, 186, 204, 222, 238, 255};
constexpr wchar_t const *EncodingLabels[] = {L"0 - ANSI", L"1 - Default", L"2 - Symbol", L"77 - Mac", L"128 - Shift_JIS", L"129 - Hangeul", L"130 - Johab", L"134 - GB2312", L"136 - Chinese BIG5", L"161 - Greek", L"162 - Turkish", L"163 - Vietnamese", L"177 - Hebrew", L"178 - Arabic", L"186 - Baltic", L"204 - Russian", L"222 - Thai", L"238 - East European", L"255 - OEM"};
std::string Number(double value) { return std::format("{:g}", value); }
GuiSinglelineTextBox *Text(StyleEditorDialog const& dialog, std::string_view name) { return dynamic_cast<GuiSinglelineTextBox *>(dialog.GetControl(name)); }
GuiSelectableButton *Check(StyleEditorDialog const& dialog, std::string_view name) { return dynamic_cast<GuiSelectableButton *>(dialog.GetControl(name)); }
GuiComboBoxListControl *Combo(StyleEditorDialog const& dialog, std::string_view name) { return dynamic_cast<GuiComboBoxListControl *>(dialog.GetControl(name)); }
GuiLabel *Label(StyleEditorDialog const& dialog, std::string_view name) { return dynamic_cast<GuiLabel *>(dialog.GetControl(name)); }
}

StyleEditorDialog::StyleEditorDialog(AssStyle initial, FontFamilySelectionModel model,
									 std::shared_ptr<const TransientFontSet> fonts, std::function<bool(AssStyle const&)> apply, std::function<void()> completed,
									 std::shared_ptr<agi::NotificationSink> notifications)
	: preview_file(std::make_unique<AssFile>()), work(std::move(initial)), font_model(std::move(model)), apply(std::move(apply)), completed(std::move(completed)), notifications(std::move(notifications)) {
	auto layout = std::make_unique<StyleWindow>();
#define MAP(name) controls.emplace(#name, layout->name)
	MAP(name);
	MAP(family);
	MAP(familyCombo);
	MAP(familyItems);
	MAP(variant);
	MAP(variantItems);
	MAP(fontsize);
	MAP(bold);
	MAP(italic);
	MAP(underline);
	MAP(strikeout);
	MAP(vertical);
	MAP(fontInfo);
	MAP(color0);
	MAP(color1);
	MAP(color2);
	MAP(color3);
	MAP(margin0);
	MAP(margin1);
	MAP(margin2);
	MAP(align1);
	MAP(align2);
	MAP(align3);
	MAP(align4);
	MAP(align5);
	MAP(align6);
	MAP(align7);
	MAP(align8);
	MAP(align9);
	MAP(outlineWidth);
	MAP(shadowWidth);
	MAP(opaque);
	MAP(scalex);
	MAP(scaley);
	MAP(angle);
	MAP(spacing);
	MAP(encoding);
	MAP(encodingItems);
	MAP(previewText);
	MAP(previewColor);
	MAP(accept);
	MAP(cancel);
	MAP(apply);
	MAP(help);
	MAP(numericUp0);
	MAP(numericDown0);
	MAP(numericUp1);
	MAP(numericDown1);
	MAP(numericUp2);
	MAP(numericDown2);
	MAP(numericUp3);
	MAP(numericDown3);
	MAP(numericUp4);
	MAP(numericDown4);
	MAP(numericUp5);
	MAP(numericDown5);
	MAP(numericUp6);
	MAP(numericDown6);
	MAP(numericUp7);
	MAP(numericDown7);
	MAP(numericUp8);
	MAP(numericDown8);
	MAP(numericUp9);
	MAP(numericDown9);
#undef MAP
	preview_image = vl::Ptr(layout->previewImage);
	preview_bounds = layout->previewBox;
	Listen(preview_bounds->CachedBoundsChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { QueuePreview(); });
	window = std::move(layout);
	if (!this->notifications)
		this->notifications = CreateNotificationSink(*window, activation.GetLifetime());
	preview_file->LoadDefault(false);
	preview_file->SetTransientFonts(std::move(fonts));

	auto *line = new AssDialogue;
	line->End = 1000;
	preview_file->Events.push_back(*line);
	for (auto const& choice : font_model.choices)
		dynamic_cast<GuiTextList *>(GetControl("familyItems"))->GetItems().Add(vl::Ptr(new list::TextItem(Wide(choice.label))));
	for (auto *encoding : EncodingLabels)
		dynamic_cast<GuiTextList *>(GetControl("encodingItems"))->GetItems().Add(vl::Ptr(new list::TextItem(encoding)));
	LoadControls();
	constexpr char const *numeric_fields[] = {"fontsize", "margin0", "margin1", "margin2", "outlineWidth", "shadowWidth", "scalex", "scaley", "angle", "spacing"};
	for (int index = 0; index < 10; ++index) {
		for (int direction : {-1, 1}) {
			auto *button = dynamic_cast<GuiButton *>(GetControl(std::string(direction == 1 ? "numericUp" : "numericDown") + std::to_string(index)));
			Listen(button->Clicked, [this, index, direction](GuiGraphicsComposition *, GuiEventArgs&) { StepNumber(index, direction); });
		}
		auto *field = Text(*this, numeric_fields[index]);
		Listen(field->GetFocusableComposition()->GetEventReceiver()->keyDown, [this, index](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
			if (!args.ctrl && !args.alt && !args.shift && (args.code == VKEY::KEY_UP || args.code == VKEY::KEY_DOWN)) {
				args.handled = true;
				StepNumber(index, args.code == VKEY::KEY_UP ? 1 : -1);
			}
		});
		Listen(field->GetFocusableComposition()->GetEventReceiver()->lostFocus, [this, index](GuiGraphicsComposition *, GuiEventArgs&) { StepNumber(index, 0); });
	}
	for (auto const& [name, control] : controls) {
		if (auto *text = dynamic_cast<GuiSinglelineTextBox *>(control)) {
			Listen(text->TextChanged, [this, name](GuiGraphicsComposition *, GuiEventArgs&) {
				if (syncing)
					return;
				if (name == "family") {
					selected_family_id.reset();
					Combo(*this, "familyCombo")->SetSelectedIndex(-1);
					agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { MatchFamilies(false); });
				}
				UpdatePreview();
			});
			if (name == "family")
				Listen(text->GetFocusableComposition()->GetEventReceiver()->lostFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) { if (!syncing) UpdateFamily(false); });
		}
		if (auto *check = dynamic_cast<GuiSelectableButton *>(control))
			Listen(check->SelectedChanged, [this, name](GuiGraphicsComposition *, GuiEventArgs&) {
				if (syncing)
					return;
				if (name == "bold" || name == "italic") {
					variant_modified = true;
					UpdateVariant();
				}
				if (name == "vertical") {
					auto current = Narrow(Text(*this, "family")->GetText());
					auto bare = FontFamilyCatalog::SplitVerticalPrefix(current).second;
					Text(*this, "family")->SetText(Wide(FontFamilyCatalog::JoinVerticalPrefix(Check(*this, "vertical")->GetSelected(), bare)));
					UpdateFamily(false);
				}
				if (name.starts_with("align") && Check(*this, name)->GetSelected()) {
					syncing = true;
					for (int n = 1; n <= 9; ++n)
						if (name != "align" + std::to_string(n))
							Check(*this, "align" + std::to_string(n))->SetSelected(false);
					syncing = false;
				}
				UpdatePreview();
			});
	}
	Listen(Combo(*this, "familyCombo")->SelectedIndexChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (syncing)
			return;
		CommitFamilyChoice(Combo(*this, "familyCombo")->GetSelectedIndex());
	});
	Listen(Combo(*this, "familyCombo")->AfterSubMenuOpening, [this](GuiGraphicsComposition *, GuiEventArgs&) { MatchFamilies(true); });
	Listen(dynamic_cast<GuiTextList *>(GetControl("familyItems"))->ItemLeftButtonDown,
		   [this](GuiGraphicsComposition *, GuiItemMouseEventArgs& args) { CommitFamilyChoice(args.itemIndex); });
	Listen(Combo(*this, "variant")->SelectedIndexChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (syncing)
			return;
		auto index = Combo(*this, "variant")->GetSelectedIndex();
		if (index < 0 || std::cmp_greater_equal(index, variants.size()))
			return;
		variant_modified = true;
		syncing = true;
		Check(*this, "bold")->SetSelected(variants[static_cast<std::size_t>(index)].weight == 700);
		Check(*this, "italic")->SetSelected(variants[static_cast<std::size_t>(index)].italic);
		syncing = false;
		UpdatePreview();
	});
	Listen(Combo(*this, "encoding")->SelectedIndexChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { if(!syncing) UpdatePreview(); });
	for (int slot = 0; slot < 5; ++slot) {
		auto *button = dynamic_cast<GuiButton *>(GetControl(slot == 4 ? "previewColor" : "color" + std::to_string(slot)));
		Listen(button->Clicked, [this, slot](GuiGraphicsComposition *, GuiEventArgs&) { PickColor(slot); });
	}
	Listen(dynamic_cast<GuiButton *>(GetControl("accept"))->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Apply(true); });
	Listen(dynamic_cast<GuiButton *>(GetControl("apply"))->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Apply(false); });
	Listen(dynamic_cast<GuiButton *>(GetControl("cancel"))->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { Close(); });
	Listen(dynamic_cast<GuiButton *>(GetControl("help"))->Clicked, [](GuiGraphicsComposition *, GuiEventArgs&) { ShellExecuteW(nullptr, L"open", L"https://aegisub.org/docs/latest/styles/", nullptr, nullptr, SW_SHOWNORMAL); });
	Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
		if (args.ctrl || args.alt || args.shift || args.osSuper)
			return;
		if (args.code == VKEY::KEY_ESCAPE) {
			args.handled = true;
			if (Combo(*this, "familyCombo")->GetSubMenuOpening())
				Combo(*this, "familyCombo")->SetSubMenuOpening(false);
			else
				Close();
		}
		else if (args.code == VKEY::KEY_RETURN) {
			args.handled = true;
			if (Combo(*this, "familyCombo")->GetSubMenuOpening()) {
				CommitFamilyChoice(dynamic_cast<GuiTextList *>(GetControl("familyItems"))->GetSelectedItemIndex());
				Combo(*this, "familyCombo")->SetSubMenuOpening(false);
			}
			else {
				UpdateFamily(false);
				Apply(true);
			}
		}
	});
	window->GetBoundsComposition()->ForceCalculateSizeImmediately();
	static_cast<StyleWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
}

StyleEditorDialog::~StyleEditorDialog() {
	activation.Deactivate();
	completed = {};
	color_dialog.reset();
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	if ((open || pending) && owner && previous_focus)
		owner->GetGraphicsHost()->SetFocus(previous_focus);
	for (auto& detach : disconnect)
		detach();
}
GuiControl *StyleEditorDialog::GetControl(std::string_view name) const {
	auto item = controls.find(name);
	return item == controls.end() ? nullptr : item->second;
}
void StyleEditorDialog::StepNumber(int field, int direction) {
	constexpr char const *names[] = {"fontsize", "margin0", "margin1", "margin2", "outlineWidth", "shadowWidth", "scalex", "scaley", "angle", "spacing"};
	constexpr double defaults[] = {48, 0, 0, 0, 0, 0, 100, 100, 0, 0};
	constexpr double minima[] = {0, -10000, -10000, -10000, 0, 0, 0, 0, -360, 0};
	constexpr double maxima[] = {10000, 10000, 10000, 10000, 1000, 1000, 10000, 10000, 360, 1000};
	if (syncing || field < 0 || field >= 10)
		return;
	auto *control = Text(*this, names[field]);
	auto input = Narrow(control->GetText());
	double value = defaults[field];
	if (input.find_first_not_of(" \t\r\n") != std::string::npos) {
		if (direction == 0)
			return;
		auto [end, error] = std::from_chars(input.data(), input.data() + input.size(), value);
		if (error != std::errc{} || end != input.data() + input.size() || !std::isfinite(value))
			return;
	}
	value = std::clamp(value + direction * (field <= 3 ? 1.0 : 0.1), minima[field], maxima[field]);
	control->SetText(Wide(Number(value)));
}

void StyleEditorDialog::LoadControls() {
	syncing = true;
	Text(*this, "name")->SetText(Wide(work.name));
	Text(*this, "family")->SetText(Wide(font_model.PreferredName(work.font)));
	committed_family = Narrow(Text(*this, "family")->GetText());
	if (auto const *record = font_model.ResolveRecord(committed_family))
		selected_family_id = record->id;
	committed_family_id = selected_family_id;
	for (auto const& [name, value] : std::initializer_list<std::pair<char const *, double>>{{"fontsize", work.fontsize}, {"outlineWidth", work.outline_w}, {"shadowWidth", work.shadow_w}, {"scalex", work.scalex}, {"scaley", work.scaley}, {"angle", work.angle}, {"spacing", work.spacing}})
		Text(*this, name)->SetText(Wide(Number(value)));
	for (int i = 0; i < 3; ++i)
		Text(*this, "margin" + std::to_string(i))->SetText(vl::itow(work.Margin[static_cast<std::size_t>(i)]));
	Check(*this, "bold")->SetSelected(work.bold);
	Check(*this, "italic")->SetSelected(work.italic);
	Check(*this, "underline")->SetSelected(work.underline);
	Check(*this, "strikeout")->SetSelected(work.strikeout);
	Check(*this, "opaque")->SetSelected(work.borderstyle == 3);
	Check(*this, "align" + std::to_string(std::clamp(work.alignment, 1, 9)))->SetSelected(true);
	Check(*this, "vertical")->SetVisible(font_model.UsesCompactVerticalToggle());
	Check(*this, "vertical")->GetBoundsComposition()->GetParent()->SetMinSizeLimitation(font_model.UsesCompactVerticalToggle() ? GuiGraphicsComposition::LimitToElementAndChildren : GuiGraphicsComposition::NoLimit);
	Check(*this, "vertical")->SetSelected(!FontFamilyCatalog::SplitVerticalPrefix(work.font).first.empty());
	Check(*this, "vertical")->SetEnabled(font_model.SupportsVerticalWriting(selected_family_id.value_or(0), work.font));
	int encoding_index = 0;
	for (std::size_t i = 0; i < std::size(Encodings); ++i)
		if (Encodings[i] == work.encoding)
			encoding_index = static_cast<int>(i);
	Combo(*this, "encoding")->SetSelectedIndex(encoding_index);
	Text(*this, "previewText")->SetText(Wide(OPT_GET("Tool/Style Editor/Preview Text")->GetString()));
	base_bold = work.bold;
	base_italic = work.italic;
	syncing = false;
	UpdateVariant();
}

bool StyleEditorDialog::ReadControls() {
	auto number = [this](char const *name, double& value, double low, double high, double fallback) {
		auto input = Narrow(Text(*this, name)->GetText());
		if (input.find_first_not_of(" \t\r\n") == std::string::npos) {
			value = fallback;
			return;
		}
		double parsed = 0;
		auto [end, error] = std::from_chars(input.data(), input.data() + input.size(), parsed);
		if (error != std::errc{} || end != input.data() + input.size() || !std::isfinite(parsed) || parsed < low || parsed > high)
			throw std::runtime_error(std::string(name) + ": value outside allowed range");
		value = parsed;
	};
	try {
		AssStyle draft(work);
		draft.name = Narrow(Text(*this, "name")->GetText());
		std::ranges::replace(draft.name, ',', ';');
		draft.font = Narrow(Text(*this, "family")->GetText());
		number("fontsize", draft.fontsize, 0, 10000, AssStyle::DefaultFontSize);
		number("outlineWidth", draft.outline_w, 0, 1000, 0);
		number("shadowWidth", draft.shadow_w, 0, 1000, 0);
		number("scalex", draft.scalex, 0, 10000, 100);
		number("scaley", draft.scaley, 0, 10000, 100);
		number("spacing", draft.spacing, 0, 1000, 0);
		number("angle", draft.angle, -360, 360, 0);
		for (int i = 0; i < 3; ++i) {
			double margin = 0;
			auto field = "margin" + std::to_string(i);
			number(field.c_str(), margin, AssStyle::MinMargin, AssStyle::MaxMargin, 0);
			if (std::trunc(margin) != margin)
				throw std::runtime_error("Margins must be whole pixels");
			draft.Margin[static_cast<std::size_t>(i)] = static_cast<int>(margin);
		}
		draft.bold = Check(*this, "bold")->GetSelected();
		draft.italic = Check(*this, "italic")->GetSelected();
		draft.underline = Check(*this, "underline")->GetSelected();
		draft.strikeout = Check(*this, "strikeout")->GetSelected();
		draft.borderstyle = Check(*this, "opaque")->GetSelected() ? 3 : 1;
		for (int i = 1; i <= 9; ++i)
			if (Check(*this, "align" + std::to_string(i))->GetSelected())
				draft.alignment = i;
		auto index = Combo(*this, "encoding")->GetSelectedIndex();
		draft.encoding = index >= 0 && std::cmp_less(index, std::size(Encodings)) ? Encodings[index] : 0;
		work = draft;
		GetControl("accept")->SetEnabled(true);
		GetControl("apply")->SetEnabled(true);
		return true;
	}
	catch (std::exception const&) {
		GetControl("accept")->SetEnabled(false);
		GetControl("apply")->SetEnabled(false);
		return false;
	}
}

void StyleEditorDialog::CommitFamilyChoice(vl::vint index) {
	if (syncing || index < 0 || std::cmp_greater_equal(index, font_model.choices.size()))
		return;
	auto const& choice = font_model.choices[static_cast<std::size_t>(index)];
	selected_family_id = choice.family_id;
	syncing = true;
	Text(*this, "family")->SetText(Wide(choice.label));
	syncing = false;
	UpdateFamily(true);
}

void StyleEditorDialog::MatchFamilies(bool opening) {
	if (!open || closing || syncing)
		return;
	auto query = vl::wlower(Text(*this, "family")->GetText());
	if (query.Length() == 0)
		return;
	bool contains = OPT_GET("Subtitle/Font/Use Contains Matching")->GetBool();
	bool expand = OPT_GET("Subtitle/Font/Auto Expand List On Input")->GetBool();
	std::wstring needle(query.Buffer(), static_cast<std::size_t>(query.Length()));
	vl::vint match = -1;
	for (std::size_t index = 0; index < font_model.choices.size(); ++index) {
		auto folded = vl::wlower(Wide(font_model.choices[index].label));
		std::wstring label(folded.Buffer(), static_cast<std::size_t>(folded.Length()));
		if (label == needle && !selected_family_id)
			selected_family_id = font_model.choices[index].family_id;
		if (match < 0 && (contains ? label.find(needle) != std::wstring::npos : label.starts_with(needle)))
			match = static_cast<vl::vint>(index);
	}
	if (match < 0)
		return;
	auto *combo = Combo(*this, "familyCombo");
	if (expand && !opening && !combo->GetSubMenuOpening())
		combo->SetSubMenuOpening(true);
	if (!combo->GetSubMenuOpening())
		return;
	auto *list = dynamic_cast<GuiTextList *>(GetControl("familyItems"));
	list->SetSelected(match, true);
	list->EnsureItemVisible(match);
}

void StyleEditorDialog::UpdateFamily(bool commit) {
	auto face = Narrow(Text(*this, "family")->GetText());
	auto const *record = selected_family_id ? font_model.ResolveChoice(*selected_family_id) : font_model.ResolveRecord(face);
	bool vertical = UpdateVerticalWritingIntent(Check(*this, "vertical")->GetSelected(), face, commit);
	bool supported = font_model.SupportsVerticalWriting(record ? record->id : 0, face);
	syncing = true;
	Check(*this, "vertical")->SetEnabled(supported);
	Check(*this, "vertical")->SetSelected(vertical);
	if (font_model.UsesCompactVerticalToggle() && commit) {
		face = FontFamilyCatalog::JoinVerticalPrefix(vertical && supported, FontFamilyCatalog::SplitVerticalPrefix(face).second);
		Text(*this, "family")->SetText(Wide(face));
	}
	syncing = false;
	if (face != committed_family || selected_family_id != committed_family_id) {
		if (!variant_modified) {
			syncing = true;
			Check(*this, "bold")->SetSelected(base_bold);
			Check(*this, "italic")->SetSelected(base_italic);
			syncing = false;
		}
		base_bold = Check(*this, "bold")->GetSelected();
		base_italic = Check(*this, "italic")->GetSelected();
		variant_modified = false;
		family_changed = true;
		committed_family = face;
		committed_family_id = selected_family_id;
		if (record) {
			auto adjusted = AdjustFamilySelection({.weight = base_bold ? 700 : 400, .italic = base_italic}, record->variant_profile, {.family_changed = true});
			if (adjusted.applied_implicit_selection) {
				syncing = true;
				Check(*this, "bold")->SetSelected(adjusted.selection.weight == 700);
				Check(*this, "italic")->SetSelected(adjusted.selection.italic);
				syncing = false;
			}
		}
	}
	UpdateVariant();
	UpdatePreview();
}
void StyleEditorDialog::UpdateVariant() {
	syncing = true;
	auto *list = dynamic_cast<GuiTextList *>(GetControl("variantItems"));
	list->GetItems().Clear();
	variants.clear();
	auto face = Narrow(Text(*this, "family")->GetText());
	auto const *record = selected_family_id ? font_model.ResolveChoice(*selected_family_id) : font_model.ResolveRecord(face);
	if (record)
		variants = BuildVariantChoices(record->variant_profile);
	int selected = -1;
	for (std::size_t i = 0; i < variants.size(); ++i) {
		auto const& variant = variants[i];
		auto label = variant.weight == 700 ? (variant.italic ? L"Bold Italic" : L"Bold") : (variant.italic ? L"Italic" : L"Regular");
		list->GetItems().Add(vl::Ptr(new list::TextItem(label)));
		if (variant.weight == (Check(*this, "bold")->GetSelected() ? 700 : 400) && variant.italic == Check(*this, "italic")->GetSelected())
			selected = static_cast<int>(i);
	}
	Combo(*this, "variant")->SetSelectedIndex(selected);
	Combo(*this, "variant")->SetVisible(variants.size() > 1);
	Combo(*this, "variant")->GetBoundsComposition()->GetParent()->SetMinSizeLimitation(variants.size() > 1 ? GuiGraphicsComposition::LimitToElementAndChildren : GuiGraphicsComposition::NoLimit);
	auto const *warning = L"";
	if (FontFamilyCatalog::ExceedsGdiFaceNameLimit(face))
		warning = L"Exceeds GDI face limit (31)";
	else if (record && !record->variant_profile.automatic_pinning_reliable)
		warning = L"This variant profile is report-only; automatic pinning is disabled.";
	else if (record && std::ranges::any_of(record->variant_profile.outcomes, [](FontVariantOutcome const& outcome) {
				 return outcome.status == FontVariantStatus::Unknown || outcome.status == FontVariantStatus::NonCanonical || outcome.status == FontVariantStatus::Synthetic;
			 }))
		warning = L"Some font variants cannot be pinned safely.";
	Label(*this, "fontInfo")->SetText(warning);
	Label(*this, "fontInfo")->SetVisible(warning[0] != 0);
	Label(*this, "fontInfo")->GetBoundsComposition()->GetParent()->SetMinSizeLimitation(warning[0] != 0 ? GuiGraphicsComposition::LimitToElementAndChildren : GuiGraphicsComposition::NoLimit);
	syncing = false;
}

void StyleEditorDialog::QueuePreview() {
	if (!open || closing || preview_pending)
		return;
	preview_pending = true;
	agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
		preview_pending = false;
		if (open && !closing)
			UpdatePreview();
	});
}

void StyleEditorDialog::UpdatePreview() {
	if (syncing || !ReadControls())
		return;
	if (!renderer) {
		try {
			renderer = SubtitlesProviderFactory::GetProvider({.transient_fonts = preview_file->GetTransientFonts(), .preferred_provider = "libass"});
			if (!renderer)
				throw std::runtime_error("No ASS preview renderer available");
			renderer->OnActivated();
			preview_failure_notified = false;
		}
		catch (...) {
			renderer.reset();
			if (!preview_failure_notified) {
				preview_failure_notified = true;
				auto weak = activation.GetLifetime();
				auto sink = notifications;
				sink->ShowError("No subtitles provider",
								"Could not get any subtitles provider for the preview box. Make sure that you have a provider installed.");
				if (weak.expired())
					return;
				if (!open || closing || !window->GetOpening())
					return;
			}
		}
	}
	try {
		auto& style = preview_file->Styles.front();
		if (renderer && style.font != work.font)
			renderer->Reinitialize();
		style = work;
		style.name = "Default";
		style.alignment = 5;
		std::ranges::fill(style.Margin, 0);
		style.UpdateData();
		preview_file->Events.front().Text = "{\\q2}" + Narrow(Text(*this, "previewText")->GetText());
		auto const bounds = preview_bounds->GetCachedBounds();
		int width = static_cast<int>(std::max<vl::vint>(1, bounds.Width()));
		int height = static_cast<int>(std::max<vl::vint>(1, bounds.Height()));
		preview_file->SetScriptInfo("PlayResX", std::to_string(width));
		preview_file->SetScriptInfo("PlayResY", std::to_string(height));
		preview_file->SetScriptInfo("LayoutResX", std::to_string(width));
		preview_file->SetScriptInfo("LayoutResY", std::to_string(height));
		VideoFrame frame;
		frame.width = width;
		frame.height = height;
		frame.pitch = width * 4;
		frame.flipped = false;
		frame.data.resize(width * height * 4);
		auto background = OPT_GET("Colour/Style Editor/Background/Preview")->GetColor();
		for (std::size_t i = 0; i < frame.data.size(); i += 4) {
			frame.data[i] = background.b;
			frame.data[i + 1] = background.g;
			frame.data[i + 2] = background.r;
			frame.data[i + 3] = 255;
		}
		if (renderer) {
			try {
				renderer->LoadSubtitles(preview_file.get());
				renderer->DrawSubtitles(frame, 0.1);
			}
			catch (...) {
			}
		}
		BITMAPFILEHEADER header{};
		BITMAPINFOHEADER info{};
		header.bfType = 0x4d42;
		header.bfOffBits = sizeof(header) + sizeof(info);
		header.bfSize = header.bfOffBits + static_cast<DWORD>(frame.data.size());
		info.biSize = sizeof(info);
		info.biWidth = width;
		info.biHeight = frame.flipped ? height : -height;
		info.biPlanes = 1;
		info.biBitCount = 32;
		info.biCompression = BI_RGB;
		std::vector<unsigned char> bitmap(header.bfSize);
		std::memcpy(bitmap.data(), &header, sizeof(header));
		std::memcpy(bitmap.data() + sizeof(header), &info, sizeof(info));
		std::memcpy(bitmap.data() + header.bfOffBits, frame.data.data(), frame.data.size());
		preview_image->SetImage(GetCurrentController()->ImageService()->CreateImageFromMemory(bitmap.data(), static_cast<vl::vint>(bitmap.size())));
		auto colors = std::array{work.primary, work.secondary, work.outline, work.shadow, background};
		for (std::size_t i = 0; i < colors.size(); ++i) {
			auto *button = GetControl(i == 4 ? "previewColor" : "color" + std::to_string(i));
			auto *swatch = button->GetContainerComposition();
			auto fill = vl::Ptr(elements::GuiSolidBackgroundElement::Create());
			fill->SetColor(Color(colors[i].r, colors[i].g, colors[i].b));
			swatch->SetOwnedElement(fill);
		}
	}
	catch (...) {
	}
}
void StyleEditorDialog::PickColor(int slot) {
	if (color_dialog && color_dialog->IsOpen())
		return;
	auto colors = std::array{work.primary, work.secondary, work.outline, work.shadow, OPT_GET("Colour/Style Editor/Background/Preview")->GetColor()};
	color_dialog = std::make_unique<ColorPickerDialog>(L"Select Color", colors[static_cast<std::size_t>(slot)], [this, slot, weak = activation.GetLifetime()](std::optional<agi::Color> color) {
		if (weak.expired())
			return;
		if (color) {
			switch (slot) {
				case 0: work.primary = *color; break;
				case 1: work.secondary = *color; break;
				case 2: work.outline = *color; break;
				case 3: work.shadow = *color; break;
				default: OPT_SET("Colour/Style Editor/Background/Preview")->SetColor(*color); break;
			}
			UpdatePreview();
		}
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { color_dialog.reset(); });
	});
	color_dialog->SetAlphaEnabled(slot != 4);
	color_dialog->SetPreviewCallback([this, slot, weak = activation.GetLifetime()](agi::Color color) {
		if (weak.expired())
			return;
		switch (slot) {
			case 0: work.primary = color; break;
			case 1: work.secondary = color; break;
			case 2: work.outline = color; break;
			case 3: work.shadow = color; break;
			default: OPT_SET("Colour/Style Editor/Background/Preview")->SetColor(color); break;
		}
		UpdatePreview();
	});
	color_dialog->Show(*window);
}
void StyleEditorDialog::Apply(bool close) {
	if (!open || closing || !ReadControls())
		return;
	UpdateFamily(false);
	if (family_changed && !variant_modified) {
		auto const *record = selected_family_id ? font_model.ResolveChoice(*selected_family_id) : font_model.ResolveRecord(work.font);
		if (record) {
			auto resolver = CreatePlatformFontVariantResolver();
			auto profile = BuildFontVariantProfileForFamily(*resolver, *record, work.encoding, work.fontsize);
			auto adjusted = profile ? AdjustFamilySelection({.weight = base_bold ? 700 : 400, .italic = base_italic}, *profile, {.family_changed = true}) : FontVariantAdjustment{.selection = {.weight = base_bold ? 700 : 400, .italic = base_italic}};
			work.bold = adjusted.selection.weight == 700;
			work.italic = adjusted.selection.italic;
		}
	}
	auto weak = activation.GetLifetime();
	auto publish = apply;
	AssStyle accepted(work);
	auto sink = notifications;
	try {
		bool published = publish(accepted);
		if (weak.expired())
			return;
		if (!open || closing || !window->GetOpening())
			return;
		if (!published)
			return;
	}
	catch (std::exception const& e) {
		auto message = std::string(e.what());
		auto const *title = message == "There is already a style with this name. Please choose another name." ? "Style name conflict" : "Style Editor";
		sink->ShowError(title, message);
		return;
	}
	catch (agi::Exception const& e) {
		sink->ShowError("Style Editor", e.GetMessage());
		return;
	}
	family_changed = false;
	variant_modified = false;
	base_bold = work.bold;
	base_italic = work.italic;
	syncing = true;
	Check(*this, "bold")->SetSelected(work.bold);
	Check(*this, "italic")->SetSelected(work.italic);
	Text(*this, "name")->SetText(Wide(work.name));
	syncing = false;
	if (close)
		Close();
	else
		UpdatePreview();
}
void StyleEditorDialog::Close() {
	if (!open || closing)
		return;
	OPT_SET("Tool/Style Editor/Preview Text")->SetString(Narrow(Text(*this, "previewText")->GetText()));
	closing = true;
	window->Close();
}
void StyleEditorDialog::Show(GuiWindow& modal_owner) {
	owner = &modal_owner;
	previous_focus = owner->GetGraphicsHost()->GetFocusedComposition();
	open = true;
	static_cast<StyleWindow *>(window.get())->RestoreLocation(*owner);
	window->ShowModal(owner, [this] { open=false; if(!activation.IsActive()) return; pending=true; agi::ui::MainAsyncIfAlive(activation.GetLifetime(),[this] { if(previous_focus) owner->GetGraphicsHost()->SetFocus(previous_focus); pending=false; auto finish=std::move(completed); if(finish) finish(); }); });
	agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] { if(open&&!closing) { UpdatePreview(); Text(*this,"name")->SetFocused(); } });
}
}
