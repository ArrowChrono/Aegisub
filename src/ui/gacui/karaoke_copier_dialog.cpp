#include "karaoke_copier_dialog.h"
#include "localization.h"
#include "AegisubKaraokeCopier.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_karaoke.h"
#include "keyboard_shortcuts.h"
#include "options.h"
#include "ui_services.h"
#include <libaegisub/exception.h>
#include <libaegisub/karaoke_matcher.h>
#include <boost/locale/boundary.hpp>
#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <algorithm>
#include <cstdint>

namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
WString Wide(std::string const& text) { return u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size()))); }
class CopierWindow final : public generated::KaraokeCopierWindow {
	public:
#define EXPOSE(name) using generated::KaraokeCopierWindow::name;
	EXPOSE(sourceText)
	EXPOSE(targetText)
	EXPOSE(linkedText)
	EXPOSE(sourceStyle)
	EXPOSE(targetStyle)
	EXPOSE(sourceStyleItems)
	EXPOSE(targetStyleItems)
	EXPOSE(interpolate)
	EXPOSE(start)
	EXPOSE(link)
	EXPOSE(unlink)
	EXPOSE(skipSource)
	EXPOSE(skipTarget)
	EXPOSE(previous)
	EXPOSE(accept)
	EXPOSE(help)
	EXPOSE(close)
#undef EXPOSE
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
};
}
class KaraokeCopierDialog::Session {
	struct Group {
		std::size_t source_count, target_count;
		std::int64_t duration;
		std::string source, target;
	};
	struct Position {
		int source, target;
		std::size_t stage_count;
	};
	std::vector<AssDialogue> line_storage;
	std::vector<AssDialogue const *> lines;
	std::string source_style, target_style;
	int source_row = -1, target_row = -1;
	std::vector<AssKaraoke::Syllable> syllables;
	std::vector<std::string> characters;
	std::size_t source_begin = 0, target_begin = 0, source_selected = 0, target_selected = 0;
	std::vector<Group> groups;
	std::vector<Position> previous;
	std::vector<std::pair<int, std::string>> stages;
	[[nodiscard]] int FindNext(int after, std::string const& style) const {
		for (auto i = static_cast<std::size_t>(after + 1); i < lines.size(); ++i)
			if (lines[i]->Style == style && !lines[i]->Text.get().empty())
				return static_cast<int>(i);
		return -1;
	}
	[[nodiscard]] int FindFirst(std::string const& style) const {
		if (!lines.empty() && lines.front()->Style == style)
			return 0;
		return FindNext(-1, style);
	}
	void Reset(bool interpolate) {
		syllables.clear();
		characters.clear();
		groups.clear();
		source_begin = target_begin = source_selected = target_selected = 0;
		if (source_row < 0 || target_row < 0) {
			source_row = target_row = -1;
			return;
		}
		AssKaraoke karaoke(lines[static_cast<std::size_t>(source_row)]);
		syllables.assign(karaoke.begin(), karaoke.end());
		auto text = lines[static_cast<std::size_t>(target_row)]->GetStrippedText();
		boost::locale::boundary::ssegment_index clusters(boost::locale::boundary::character, text.begin(), text.end());
		for (auto const& cluster : clusters)
			characters.push_back(cluster.str());
		source_selected = std::min<std::size_t>(1, syllables.size());
		target_selected = std::min<std::size_t>(1, characters.size());
		if (interpolate)
			AutoMatch();
	}
	void AutoMatch() {
		if (!HasPair())
			return;
		std::vector<std::string> source;
		for (std::size_t i = source_begin; i < syllables.size(); ++i)
			source.push_back(syllables[i].text);
		std::string target;
		for (std::size_t i = target_begin; i < characters.size(); ++i)
			target += characters[i];
		auto result = agi::auto_match_karaoke(source, target);
		source_selected = std::min(result.source_length, syllables.size() - source_begin);
		target_selected = std::min(result.destination_length, characters.size() - target_begin);
	}

	public:
	explicit Session(AssFile const& file) {
		line_storage.reserve(file.Events.size());
		for (auto const& line : file.Events)
			line_storage.emplace_back(static_cast<AssDialogueBase const&>(line));
		lines.reserve(line_storage.size());
		for (auto const& line : line_storage)
			lines.push_back(&line);
	}
	[[nodiscard]] bool HasPair() const { return source_row >= 0 && target_row >= 0; }
	[[nodiscard]] bool CanPrevious() const { return !previous.empty(); }
	[[nodiscard]] bool CanUnlink() const { return !groups.empty(); }
	[[nodiscard]] auto const& Stages() const { return stages; }
	void Start(std::string const& source, std::string const& target, bool interpolate) {
		auto new_source = FindFirst(source), new_target = FindFirst(target);
		source_style = source;
		target_style = target;
		source_row = new_source;
		target_row = new_target;
		stages.clear();
		previous.clear();
		Reset(interpolate);
	}
	void Select(bool source, int delta) {
		auto& count = source ? source_selected : target_selected;
		auto remaining = source ? syllables.size() - source_begin : characters.size() - target_begin;
		if (delta > 0)
			count = std::min(count + 1, remaining);
		else if (count)
			--count;
	}
	bool Link(bool interpolate) {
		if (!HasPair() || (!source_selected && !target_selected))
			return false;
		Group group{.source_count = source_selected, .target_count = target_selected, .duration = 0, .source = {}, .target = {}};
		for (std::size_t i = 0; i < source_selected; ++i) {
			auto const& syllable = syllables[source_begin + i];
			group.duration += syllable.duration;
			group.source += syllable.text;
		}
		for (std::size_t i = 0; i < target_selected; ++i)
			group.target += characters[target_begin + i];
		groups.push_back(std::move(group));
		source_begin += source_selected;
		target_begin += target_selected;
		source_selected = std::min<std::size_t>(1, syllables.size() - source_begin);
		target_selected = std::min<std::size_t>(1, characters.size() - target_begin);
		if (interpolate)
			AutoMatch();
		return true;
	}
	void Unlink() {
		if (groups.empty())
			return;
		auto const& group = groups.back();
		source_begin -= group.source_count;
		target_begin -= group.target_count;
		source_selected = group.source_count;
		target_selected = group.target_count;
		groups.pop_back();
	}
	void Next(bool source, bool target, bool interpolate, bool accept = false) {
		if (!HasPair())
			return;
		previous.push_back({.source = source_row, .target = target_row, .stage_count = stages.size()});
		if (accept)
			stages.emplace_back(target_row, Output());
		if (source)
			source_row = FindNext(source_row, source_style);
		if (target)
			target_row = FindNext(target_row, target_style);
		Reset(interpolate);
	}
	void Previous(bool interpolate) {
		if (previous.empty())
			return;
		auto position = previous.back();
		previous.pop_back();
		source_row = position.source;
		target_row = position.target;
		stages.resize(position.stage_count);
		Reset(interpolate);
	}
	[[nodiscard]] std::string Output() const {
		std::string text;
		for (auto const& group : groups)
			text += "{\\k" + std::to_string(group.duration / 10) + "}" + group.target;
		return text;
	}
	[[nodiscard]] std::string LinkedText() const {
		std::string text;
		for (auto const& group : groups) {
			if (!text.empty())
				text += '\n';
			text += (group.source.empty() ? _("(empty)") : group.source) + "  ->  " + (group.target.empty() ? _("(empty)") : group.target) + "  [" + std::to_string(group.duration) + _(" ms]");
		}
		return text;
	}
	[[nodiscard]] std::pair<std::string, std::string> SourceDisplay() const {
		std::string text, selected;
		for (std::size_t i = source_begin; i < syllables.size(); ++i) {
			if (i > source_begin)
				text += " | ";
			text += syllables[i].text.empty() ? _("(empty)") : syllables[i].text;
			if (i - source_begin + 1 == source_selected)
				selected = text;
		}
		return {text, selected};
	}
	[[nodiscard]] std::pair<std::string, std::string> TargetDisplay() const {
		std::string text, selected;
		for (std::size_t i = target_begin; i < characters.size(); ++i) {
			text += characters[i];
			if (i - target_begin + 1 == target_selected)
				selected = text;
		}
		return {text, selected};
	}
	[[nodiscard]] Observation Observe() const { return {.source_row = source_row, .target_row = target_row, .source_remaining = syllables.size() - source_begin, .target_remaining = characters.size() - target_begin, .source_selected = source_selected, .target_selected = target_selected, .groups = groups.size(), .stages = stages.size(), .output = Output()}; }
};
KaraokeCopierDialog::KaraokeCopierDialog(AssFile const& file,
										 std::function<void(std::vector<std::pair<int, std::string>> const&)> apply,
										 std::function<void()> completed) : session(std::make_unique<Session>(file)), apply(std::move(apply)), completed(std::move(completed)) {
	auto layout = std::make_unique<CopierWindow>();
	BindLocalization(*layout);
#define MAP(name) controls.emplace(#name, layout->name);
	MAP(sourceText)
	MAP(targetText)
	MAP(linkedText)
	MAP(sourceStyle)
	MAP(targetStyle)
	MAP(interpolate)
	MAP(start)
	MAP(link)
	MAP(unlink)
	MAP(skipSource)
	MAP(skipTarget)
	MAP(previous)
	MAP(accept)
	MAP(help)
	MAP(close)
#undef MAP
	for (auto const& style : file.GetStyles()) {
		layout->sourceStyleItems->GetItems().Add(Ptr(new list::TextItem(Wide(style))));
		layout->targetStyleItems->GetItems().Add(Ptr(new list::TextItem(Wide(style))));
	}
	layout->interpolate->SetSelected(OPT_GET("Tool/Kanji Timer/Interpolation")->GetBool());
	Listen(layout->start->Clicked, [this](auto *, auto&) { Run([this] { Start(); }); });
	Listen(layout->link->Clicked, [this](auto *, auto&) { Run([this] { Link(); }); });
	Listen(layout->unlink->Clicked, [this](auto *, auto&) { Run([this] { session->Unlink(); Refresh(); }); });
	Listen(layout->skipSource->Clicked, [this](auto *, auto&) { Run([this] { session->Next(true, false, Interpolate()); RefreshPair(); }); });
	Listen(layout->skipTarget->Clicked, [this](auto *, auto&) { Run([this] { session->Next(false, true, Interpolate()); RefreshPair(); }); });
	Listen(layout->previous->Clicked, [this](auto *, auto&) { Run([this] { session->Previous(Interpolate()); RefreshPair(); }); });
	Listen(layout->accept->Clicked, [this](auto *, auto&) { Run([this] { Accept(); }); });
	Listen(layout->close->Clicked, [this](auto *, auto&) { Run([this] { Close(); }); });
	Listen(layout->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"http://docs.aegisub.org/3.2/Kanji_Timer/", nullptr, nullptr, SW_SHOWNORMAL); });
	window = std::move(layout);
	notifications = CreateNotificationSink(*window, activation.GetLifetime());
	keyboard = std::make_unique<KeyboardShortcuts>(*window, [this](auto const& info) { return OnKey(info); });
	Refresh();
}
KaraokeCopierDialog::~KaraokeCopierDialog() {
	activation.Deactivate();
	keyboard.reset();
	apply = {};
	completed = {};
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	for (auto& detach : disconnect)
		detach();
}
bool KaraokeCopierDialog::Interpolate() const { return static_cast<GuiSelectableButton *>(controls.at("interpolate"))->GetSelected(); }
KaraokeCopierDialog::Observation KaraokeCopierDialog::Observe() const { return session->Observe(); }
void KaraokeCopierDialog::Run(std::function<void()> const& action) {
	if (!open || closing)
		return;
	try {
		action();
	}
	catch (agi::Exception const& error) {
		notifications->ShowError(_("Kanji timing"), error.GetMessage());
	}
	catch (std::exception const& error) {
		notifications->ShowError(_("Kanji timing"), error.what());
	}
}
void KaraokeCopierDialog::Refresh() {
	auto source = session->SourceDisplay(), target = session->TargetDisplay();
	for (auto const& [name, value] : {std::pair{"sourceText", source}, {"targetText", target}}) {
		auto *text = static_cast<GuiSinglelineTextBox *>(controls.at(name));
		text->LoadTextAndClearUndoRedo(Wide(value.first));
		text->SetCaret(TextPos(0, 0), TextPos(0, Wide(value.second).Length()));
	}
	static_cast<GuiMultilineTextBox *>(controls.at("linkedText"))->LoadTextAndClearUndoRedo(Wide(session->LinkedText()));
	auto state = session->Observe();
	auto *layout = static_cast<CopierWindow *>(window.get());
	layout->SetHasPair(session->HasPair());
	layout->SetHasSelection(state.source_selected || state.target_selected);
	layout->SetHasLinks(session->CanUnlink());
	layout->SetHasPrevious(session->CanPrevious());
}
void KaraokeCopierDialog::RefreshPair() {
	Refresh();
	controls.at("targetText")->SetFocused();
}
void KaraokeCopierDialog::Start() {
	auto *layout = static_cast<CopierWindow *>(window.get());
	auto source = layout->sourceStyle->GetSelectedIndex(), target = layout->targetStyle->GetSelectedIndex();
	std::string source_name, target_name;
	auto narrow = [](WString const& value) { auto bytes = wtou8(value); return std::string(reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())); };
	if (source >= 0)
		source_name = narrow(layout->sourceStyleItems->GetItems().Get(source)->GetText());
	if (target >= 0)
		target_name = narrow(layout->targetStyleItems->GetItems().Get(target)->GetText());
	if (source_name.empty() || target_name.empty()) {
		notifications->ShowWarning(_("Error"), _("Select source and destination styles first."));
		return;
	}
	if (source_name == target_name) {
		notifications->ShowWarning(_("Error"), _("The source and destination styles must be different."));
		return;
	}
	session->Start(source_name, target_name, Interpolate());
	RefreshPair();
}
void KaraokeCopierDialog::Link() {
	if (!session->Link(Interpolate()))
		notifications->ShowInfo(_("Kanji timing"), _("Select source syllables or target characters to link."));
	Refresh();
}
void KaraokeCopierDialog::Accept() {
	if (!session->HasPair())
		return;
	auto state = session->Observe();
	if (state.source_remaining) {
		notifications->ShowError(_("Kanji timing"), _("Group all of the source text."));
		return;
	}
	if (state.target_remaining) {
		auto answer = GetCurrentController()->DialogService()->ShowMessageBox(
			window->GetNativeWindow(), Tr("The unmatched destination text will be discarded. Accept this line anyway?"),
			Tr("Kanji timing"), INativeDialogService::DisplayYesNo, INativeDialogService::DefaultSecond, INativeDialogService::IconWarning);
		if (answer != INativeDialogService::SelectYes) {
			controls.at("targetText")->SetFocused();
			return;
		}
	}
	session->Next(true, true, Interpolate(), true);
	RefreshPair();
}
void KaraokeCopierDialog::Close() {
	if (apply)
		apply(session->Stages());
	closing = true;
	window->Close();
}
bool KaraokeCopierDialog::OnKey(NativeWindowKeyInfo const& info) {
	if (!open || closing || info.ctrl || info.alt || info.shift || info.osSuper || GetOwnedPopup(*window))
		return false;
	if (info.code == VKEY::KEY_ESCAPE) {
		Run([this] { Close(); });
		return true;
	}
	if (!IsBodyEditorFocused(*window, controls.at("sourceText")) && !IsBodyEditorFocused(*window, controls.at("targetText")))
		return false;
	switch (info.code) {
		case VKEY::KEY_UP: session->Select(true, 1); break;
		case VKEY::KEY_DOWN: session->Select(true, -1); break;
		case VKEY::KEY_RIGHT: session->Select(false, 1); break;
		case VKEY::KEY_LEFT: session->Select(false, -1); break;
		case VKEY::KEY_BACK: session->Unlink(); break;
		case VKEY::KEY_RETURN:
			Run([this] {
				if (!session->Observe().source_remaining)
					Accept();
				else {
					Link();
					auto state = session->Observe();
					if (!state.source_remaining && !state.target_remaining)
						Accept();
				}
			});
			return true;
		default: return false;
	}
	Refresh();
	return true;
}
void KaraokeCopierDialog::Show(GuiWindow& parent) {
	owner = &parent;
	previous_focus = parent.GetGraphicsHost()->GetFocusedComposition();
	open = true;
	window->ForceCalculateSizeImmediately();
	static_cast<CopierWindow *>(window.get())->FitClientSize(window->GetBoundsComposition()->GetCachedMinSize());
	auto bounds = parent.GetNativeWindow()->GetBounds();
	auto size = window->GetNativeWindow()->GetBounds().GetSize();
	window->SetLocation(NativePoint(bounds.Left() + (bounds.Width() - size.x) / 2, bounds.Top() + (bounds.Height() - size.y) / 2));
	window->ShowModal(&parent, [this] {
		open = false;
		if (!activation.IsActive())
			return;
		OPT_SET("Tool/Kanji Timer/Interpolation")->SetBool(Interpolate());
		pending = true;
		agi::ui::MainAsyncIfAlive(activation.GetLifetime(), [this] {
			if (previous_focus)
				owner->GetGraphicsHost()->SetFocus(previous_focus);
			pending = false;
			if (completed)
				completed();
		});
	});
	controls.at("sourceStyle")->SetFocused();
}
}
