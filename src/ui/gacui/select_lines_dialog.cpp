#include "select_lines_dialog.h"
#include "localization.h"
#include "translation_service.h"
#include <libaegisub/format.h>
#include "AegisubSelectLines.h"
#include "options.h"
#include "subtitle_matcher.h"
#include "ui_services.h"
#include <libaegisub/exception.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <algorithm>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class SelectWindow final : public generated::SelectLinesWindow {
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
	using generated::SelectLinesWindow::accept;
	using generated::SelectLinesWindow::actorField;
	using generated::SelectLinesWindow::add;
	using generated::SelectLinesWindow::apply;
	using generated::SelectLinesWindow::cancel;
	using generated::SelectLinesWindow::caseSensitive;
	using generated::SelectLinesWindow::comments;
	using generated::SelectLinesWindow::contains;
	using generated::SelectLinesWindow::dialogue;
	using generated::SelectLinesWindow::effectField;
	using generated::SelectLinesWindow::exact;
	using generated::SelectLinesWindow::help;
	using generated::SelectLinesWindow::intersect;
	using generated::SelectLinesWindow::matches;
	using generated::SelectLinesWindow::matchText;
	using generated::SelectLinesWindow::regex;
	using generated::SelectLinesWindow::set;
	using generated::SelectLinesWindow::styleField;
	using generated::SelectLinesWindow::subtract;
	using generated::SelectLinesWindow::textField;
	using generated::SelectLinesWindow::unmatching;
};
vl::WString Wide(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}
std::string Narrow(vl::WString const& text) {
	auto bytes = vl::wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
}
SelectLinesDialog::SelectLinesDialog(SubtitleDocument& document, std::shared_ptr<agi::NotificationSink> notifications, std::function<void(std::string const&, bool)> applied)
	: document(document), notifications(std::move(notifications)), applied(std::move(applied)) {
	auto layout = std::make_unique<SelectWindow>();
	BindLocalization(*layout);
	match_text = layout->matchText;
	buttons = {{"matches", layout->matches}, {"unmatching", layout->unmatching}, {"caseSensitive", layout->caseSensitive}, {"exact", layout->exact}, {"contains", layout->contains}, {"regex", layout->regex}, {"textField", layout->textField}, {"styleField", layout->styleField}, {"actorField", layout->actorField}, {"effectField", layout->effectField}, {"dialogue", layout->dialogue}, {"comments", layout->comments}, {"set", layout->set}, {"add", layout->add}, {"subtract", layout->subtract}, {"intersect", layout->intersect}, {"accept", layout->accept}, {"cancel", layout->cancel}, {"apply", layout->apply}, {"help", layout->help}};
	groups = {std::vector<GuiSelectableButton *>{layout->matches, layout->unmatching}, {layout->exact, layout->contains, layout->regex}, {layout->textField, layout->styleField, layout->actorField, layout->effectField}, {layout->set, layout->add, layout->subtract, layout->intersect}};
	std::array keys{"Condition", "Mode", "Field", "Action"};
	for (std::size_t g = 0; g < groups.size(); ++g) {
		auto selected = static_cast<std::size_t>(std::clamp(static_cast<int>(OPT_GET(std::string("Tool/Select Lines/") + keys[g])->GetInt()), 0, static_cast<int>(groups[g].size()) - 1));
		for (std::size_t i = 0; i < groups[g].size(); ++i) {
			groups[g][i]->SetSelected(i == selected);
			Listen(groups[g][i]->Clicked, [this, g, i](auto *, auto&) {
				for (std::size_t n = 0; n < groups[g].size(); ++n)
					groups[g][n]->SetSelected(n == i);
			});
		}
	}
	match_text->LoadTextAndClearUndoRedo(Wide(OPT_GET("Tool/Select Lines/Text")->GetString()));
	layout->caseSensitive->SetSelected(OPT_GET("Tool/Select Lines/Match/Case")->GetBool());
	layout->dialogue->SetSelected(OPT_GET("Tool/Select Lines/Match/Dialogue")->GetBool());
	layout->comments->SetSelected(OPT_GET("Tool/Select Lines/Match/Comment")->GetBool());
	for (auto name : {"dialogue", "comments"})
		Listen(static_cast<GuiSelectableButton *>(buttons.at(name))->SelectedChanged, [this, name](auto *, auto&) {
			if (!Checked("dialogue") && !Checked("comments"))
				static_cast<GuiSelectableButton *>(buttons.at(std::string(name) == "dialogue" ? "comments" : "dialogue"))->SetSelected(true);
		});
	Listen(layout->accept->Clicked, [this](auto *, auto&) { Process(true); });
	Listen(layout->apply->Clicked, [this](auto *, auto&) { Process(false); });
	Listen(layout->cancel->Clicked, [this](auto *, auto&) { Close(); });
	Listen(layout->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"http://docs.aegisub.org/3.2/Select_Lines/", nullptr, nullptr, SW_SHOWNORMAL); });
	window = std::move(layout);
	Listen(window->WindowClosed, [this](auto *, auto&) { Persist(); open = false; closing = true; });
	Listen(window->GetBoundsComposition()->GetEventReceiver()->previewKey, [this](auto *, GuiKeyEventArgs& args) {
		if (args.ctrl || args.shift || args.alt || args.osSuper)
			return;
		if (args.code == VKEY::KEY_ESCAPE || args.code == VKEY::KEY_RETURN) {
			args.handled = true;
			if (args.code == VKEY::KEY_ESCAPE)
				Close();
			else
				Process(true);
		}
	});
}
SelectLinesDialog::~SelectLinesDialog() {
	Persist();
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	for (auto& detach : disconnect)
		detach();
}
int SelectLinesDialog::Selected(std::size_t group) const {
	auto const& values = groups.at(group);
	return static_cast<int>(std::distance(values.begin(), std::ranges::find_if(values, [](auto *button) { return button->GetSelected(); })));
}
bool SelectLinesDialog::Checked(char const *name) const { return static_cast<GuiSelectableButton *>(buttons.at(name))->GetSelected(); }
void SelectLinesDialog::Persist() {
	OPT_SET("Tool/Select Lines/Text")->SetString(Narrow(match_text->GetText()));
	std::array keys{"Condition", "Mode", "Field", "Action"};
	for (std::size_t g = 0; g < groups.size(); ++g)
		OPT_SET(std::string("Tool/Select Lines/") + keys[g])->SetInt(Selected(g));
	OPT_SET("Tool/Select Lines/Match/Case")->SetBool(Checked("caseSensitive"));
	OPT_SET("Tool/Select Lines/Match/Dialogue")->SetBool(Checked("dialogue"));
	OPT_SET("Tool/Select Lines/Match/Comment")->SetBool(Checked("comments"));
}
void SelectLinesDialog::Process(bool accept) {
	if (!open || closing)
		return;
	SearchReplaceSettings settings{};
	settings.find = Narrow(match_text->GetText());
	settings.field = static_cast<SearchReplaceSettings::Field>(Selected(2));
	settings.limit_to = SearchReplaceSettings::Limit::ALL;
	settings.match_case = Checked("caseSensitive");
	settings.use_regex = Selected(1) == 2;
	settings.exact_match = Selected(1) == 0;
	auto const previous_active = document.ActiveRow();
	std::size_t count;
	try {
		count = document.SelectLines(settings, Selected(0) != 0, Checked("dialogue"), Checked("comments"), static_cast<SelectLinesAction>(Selected(3)));
	}
	catch (agi::Exception const&) {
		if (accept)
			Close();
		return;
	}
	catch (std::exception const& e) {
		notifications->ShowError(_("Select Lines"), e.what());
		return;
	}
	std::string message;
	if (Selected(3) == 0)
		message = count == 0 ? _("Selection was set to no lines") : agi::format(_n("Selection was set to one line", "Selection was set to %u lines", static_cast<unsigned long>(count)).c_str(), count);
	else if (Selected(3) == 1)
		message = count == 0 ? _("No lines were added to selection") : agi::format(_n("One line was added to selection", "%u lines were added to selection", static_cast<unsigned long>(count)).c_str(), count);
	else
		message = count == 0 ? _("No lines were removed from selection") : agi::format(_n("One line was removed from selection", "%u lines were removed from selection", static_cast<unsigned long>(count)).c_str(), count);
	if (applied)
		applied(message, previous_active != document.ActiveRow());
	if (count == 0)
		notifications->ShowInfo(_("Selection"), message);
	if (accept)
		Close();
}
void SelectLinesDialog::Close() {
	if (!open || closing)
		return;
	closing = true;
	window->Close();
}
void SelectLinesDialog::Show(GuiWindow& parent) {
	if (!open) {
		owner = &parent;
		Listen(owner->EnabledChanged, [this](auto *, auto&) { if (open && !closing) window->SetEnabled(owner->GetEnabled()); });
		window->ForceCalculateSizeImmediately();
		static_cast<SelectWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
		window->GetNativeWindow()->SetParent(parent.GetNativeWindow());
		auto bounds = parent.GetNativeWindow()->GetBounds();
		auto size = window->GetNativeWindow()->GetBounds().GetSize();
		window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	}
	open = true;
	window->Show();
	window->GetNativeWindow()->SetActivate();
	match_text->SetFocused();
}
}
