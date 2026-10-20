#include "log_viewer_dialog.h"
#include "localization.h"
#include "theme_palette.h"
#include "AegisubLogViewer.h"
#include <libaegisub/cajun/reader.h>
#include <libaegisub/fs.h>
#include <libaegisub/exception.h>
#include <libaegisub/io.h>
#include <libaegisub/scope_exit.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <dwrite.h>
#include <wrl/client.h>
#include <stdexcept>
#include <algorithm>
#include <deque>
#include <iomanip>
#include <locale>
#include <sstream>

namespace aegisub::gacui {
namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using vl::vint;
vl::WString Wide(std::string const& value) { return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(value.data()), static_cast<vint>(value.size()))); }
LogViewerEntry MakeEntry(agi::log::SinkMessage const& sm) {
	std::ostringstream formatted;
	formatted.imbue(std::locale::classic());
	formatted << agi::log::Severity_ID[sm.severity] << ' ' << std::left << std::setw(6) << std::setfill(' ') << sm.time / 1000000000 << std::right << '.' << std::setw(9) << std::setfill('0') << sm.time % 1000000000
			  << " <" << std::left << std::setw(25) << std::setfill(' ') << sm.section << std::right << "> [";
#ifdef LOG_WITH_FILE
	formatted << sm.file << ':';
#endif
	formatted << sm.func << ':' << sm.line << "]  " << sm.message;
	auto text = Wide(formatted.str());
	std::string key = std::to_string(sm.time) + "|" + std::to_string(sm.severity) + "|" + sm.section + "|";
#ifdef LOG_WITH_FILE
	key += std::string(sm.file) + "|";
#endif
	key += std::string(sm.func) + "|" + std::to_string(sm.line) + "|" + sm.message;
	return {.severity = sm.severity, .time = sm.time, .text = text, .searchable = vl::wlower(text), .key = std::move(key)};
}
class LogWindow final : public generated::LogViewerWindow {
	public:
	using generated::LogViewerWindow::close;
	using generated::LogViewerWindow::levelCombo;
	using generated::LogViewerWindow::levels;
	using generated::LogViewerWindow::listMount;
	using generated::LogViewerWindow::modeCombo;
	using generated::LogViewerWindow::modes;
	using generated::LogViewerWindow::search;
};
class LogEmitter final : public agi::log::Emitter {
	std::function<void(LogViewerEntry)> append;
	agi::ui::WeakLifetime lifetime;

	public:
	LogEmitter(std::function<void(LogViewerEntry)> append, agi::ui::WeakLifetime lifetime) : append(std::move(append)), lifetime(std::move(lifetime)) {}
	void log(agi::log::SinkMessage const& sm) override {
		auto entry = MakeEntry(sm);
		agi::ui::MainAsyncIfAlive(lifetime, [append = append, entry = std::move(entry)]() mutable { append(std::move(entry)); });
	}
};
bool Parse(std::string const& text, LogViewerEntry& entry) {
	try {
		std::istringstream stream(text);
		json::UnknownElement root;
		json::Reader::Read(root, stream);
		auto const& object = static_cast<json::Object const&>(root);
		auto number = [&](char const *name) { return static_cast<int64_t>(static_cast<json::Integer const&>(object.at(name))); };
		auto string = [&](char const *name) { return std::string(static_cast<json::String const&>(object.at(name))); };
		auto severity = number("severity");
		if (severity < agi::log::Exception || severity > agi::log::Debug)
			return false;
		auto section = string("section"), func = string("func"), message = string("message");
		agi::log::SinkMessage sm{};
		sm.section = section.c_str();
		sm.func = func.c_str();
		sm.message = std::move(message);
#ifdef LOG_WITH_FILE
		std::string file;
		if (object.find("file") != object.end()) {
			try {
				file = string("file");
			}
			catch (json::Exception const&) {
			}
		}
		sm.file = file.c_str();
#endif
		sm.severity = static_cast<agi::log::Severity>(severity);
		sm.time = number("sec") * 1000000000 + number("usec");
		sm.line = static_cast<int>(number("line"));
		entry = MakeEntry(sm);
		return true;
	}
	catch (json::Exception const&) {
		return false;
	}
	catch (std::out_of_range const&) {
		return false;
	}
}
std::vector<LogViewerEntry> History() {
	auto path = agi::log::GetSessionLogFile();
	if (path.empty() || !agi::fs::FileExists(path))
		return {};
	std::unique_ptr<std::istream> stream;
	try {
		stream = agi::io::Open(path);
	}
	catch (agi::Exception const&) {
		return {};
	}
	catch (std::exception const&) {
		return {};
	}
	std::deque<LogViewerEntry> tail;
	auto add = [&](std::string const& text) {
		LogViewerEntry entry{};
		if (!Parse(text, entry))
			return;
		if (tail.size() == 4000)
			tail.pop_front();
		tail.push_back(std::move(entry));
	};
	if (path.extension() == ".ndjson") {
		for (std::string line; std::getline(*stream, line);)
			if (!line.empty())
				add(line);
	}
	else {
		std::string object;
		int depth = 0;
		bool quoted = false, escape = false;
		for (char ch; stream->get(ch);) {
			if (!depth) {
				if (ch != '{')
					continue;
				object.clear();
				quoted = escape = false;
			}
			object.push_back(ch);
			if (quoted) {
				if (escape)
					escape = false;
				else if (ch == '\\')
					escape = true;
				else if (ch == '"')
					quoted = false;
			}
			else if (ch == '"')
				quoted = true;
			else if (ch == '{')
				++depth;
			else if (ch == '}' && !--depth)
				add(object);
		}
	}
	return {std::make_move_iterator(tail.begin()), std::make_move_iterator(tail.end())};
}
}
class LogViewerDialog::Provider final : public list::ItemProviderBase, public list::ITextItemView {
	LogViewerDialog& owner;
	vint notified = 0;

	public:
	explicit Provider(LogViewerDialog& owner) : owner(owner) {}
	vint Count() override { return static_cast<vint>(owner.visible_lines.size()); }
	vl::WString GetTextValue(vint i) override { return owner.visible_lines.at(i); }
	vl::reflection::description::Value GetBindingValue(vint) override { return {}; }
	vl::reflection::IDescriptable *RequestView(vl::WString const& name) override { return name == list::ITextItemView::Identifier ? static_cast<list::ITextItemView *>(this) : nullptr; }
	bool GetChecked(vint) override { return false; }
	void SetChecked(vint, bool) override {}
	void Append() {
		auto old = notified;
		notified = Count();
		InvokeOnItemModified(old, 0, notified - old, true);
	}
	void Refresh() {
		auto old = notified;
		notified = Count();
		InvokeOnItemModified(0, old, notified, true);
	}
};
class LogViewerDialog::Rows final : public GuiVirtualTextList {
	class Style final : public list::DefaultTextListItemTemplate {
		LogViewerDialog& owner;
		void Draw(vl::presentation::elements::GuiDirect2DElementEventArgs& args) {
			if (!args.rt || !args.factoryDWrite || GetIndex() < 0 || static_cast<std::size_t>(GetIndex()) >= owner.visible_lines.size() || owner.modes->GetSelectedItemIndex() != 1 || owner.render_failure)
				return;
			auto query = vl::wlower(owner.search->GetText());
			if (!query.Length())
				return;
			auto const& text = owner.visible_lines[GetIndex()];
			auto lower = vl::wlower(text);
			std::wstring haystack(lower.Buffer(), lower.Length()), needle(query.Buffer(), query.Length());
			if (haystack.find(needle) == std::wstring::npos)
				return;
			auto check = [](HRESULT value) { if (FAILED(value)) throw std::runtime_error(_("Could not render log search highlight")); };
			Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
			auto font = textElement->GetFont();
			check(args.factoryDWrite->CreateTextFormat(font.fontFamily.Buffer(), nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, static_cast<float>(font.size), L"", &format));
			check(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
			Microsoft::WRL::ComPtr<IDWriteTextLayout> layout;
			check(args.factoryDWrite->CreateTextLayout(text.Buffer(), static_cast<UINT32>(text.Length()), format.Get(), 1000000.0f, static_cast<float>(args.bounds.Height()), &layout));
			Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
			auto const match = DarkPalette().log_search_match;
			auto const active = DarkPalette().log_search_current;
			auto const match_color = D2D1::ColorF(match.r, match.g, match.b);
			auto const active_color = D2D1::ColorF(active.r, active.g, active.b);
			check(args.rt->CreateSolidColorBrush(match_color, &brush));
			args.rt->PushAxisAlignedClip(D2D1::RectF(static_cast<float>(args.bounds.x1), static_cast<float>(args.bounds.y1), static_cast<float>(args.bounds.x2), static_cast<float>(args.bounds.y2)), D2D1_ANTIALIAS_MODE_ALIASED);
			auto clipping = agi::make_scope_exit([&] { args.rt->PopAxisAlignedClip(); });
			for (auto pos = haystack.find(needle); pos != std::wstring::npos; pos = haystack.find(needle, pos + needle.size())) {
				if (!owner.matches.empty()) {
					auto current = owner.matches[owner.active_match];
					brush->SetColor(current.first == GetIndex() && current.second == pos ? active_color : match_color);
				}
				UINT32 count = 0;
				auto hr = layout->HitTestTextRange(static_cast<UINT32>(pos), static_cast<UINT32>(needle.size()), 0, 0, nullptr, 0, &count);
				if (hr != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER))
					check(hr);
				std::vector<DWRITE_HIT_TEST_METRICS> metrics(count);
				hr = layout->HitTestTextRange(static_cast<UINT32>(pos), static_cast<UINT32>(needle.size()), 0, 0, metrics.data(), count, &count);
				if (FAILED(hr)) {
					check(hr);
				}
				for (auto const& metric : metrics)
					args.rt->FillRectangle(D2D1::RectF(args.bounds.x1 + metric.left, static_cast<float>(args.bounds.y1), args.bounds.x1 + metric.left + metric.width, static_cast<float>(args.bounds.y2)), brush.Get());
			}
		}
		void OnInitialize() override {
			list::DefaultTextListItemTemplate::OnInitialize();
			auto *background = new GuiBoundsComposition;
			background->SetAlignmentToParent(Margin(5, 2, 0, 2));
			auto marker = vl::presentation::elements::GuiDirect2DElement::Create();
			marker->Rendering.AttachLambda([this](auto *, auto& args) {
				try {
					Draw(args);
				}
				catch (...) {
					owner.render_failure = std::current_exception();
					agi::ui::MainAsyncIfAlive(owner.activation.GetLifetime(), [callback = owner.report_error, failure = owner.render_failure] { callback(failure); });
				}
			});
			background->SetOwnedElement(vl::Ptr(marker));
			InsertChild(0, background);
		}

		public:
		explicit Style(LogViewerDialog& owner) : owner(owner) {}
	};

	public:
	explicit Rows(LogViewerDialog& owner) : GuiVirtualTextList(theme::ThemeName::TextList, new Provider(owner)) {
		SetView(TextListView::Text);
		SetItemTemplate([&owner](auto const&) { return new Style(owner); });
		auto font = GetDisplayFont();
		font.fontFamily = L"Consolas";
		font.size = 12;
		SetFont(font);
		SetMultiSelect(false);
	}
	void Refresh() { dynamic_cast<Provider *>(GetItemProvider())->Refresh(); }
	void Append() { dynamic_cast<Provider *>(GetItemProvider())->Append(); }
};
LogViewerDialog::LogViewerDialog(std::function<void(std::exception_ptr)> report_error) : report_error(std::move(report_error)) {
	window = std::make_unique<LogWindow>();
	BindLocalization(*static_cast<LogWindow *>(window.get()));
	auto *layout = static_cast<LogWindow *>(window.get());
	search = layout->search;
	level_combo = layout->levelCombo;
	mode_combo = layout->modeCombo;
	levels = layout->levels;
	modes = layout->modes;
	for (auto const& label : {Tr("All"), Tr("Debug"), Tr("Info"), Tr("Warning"), Tr("Assert"), Tr("Exception")})
		levels->GetItems().Add(vl::Ptr(new list::TextItem(label)));
	for (auto const& label : {Tr("Filter"), Tr("Find")})
		modes->GetItems().Add(vl::Ptr(new list::TextItem(label)));
	levels->SetSelected(0, true);
	modes->SetSelected(1, true);
	level_combo->SetSelectedIndex(0);
	mode_combo->SetSelectedIndex(1);
	rows = new Rows(*this);
	rows->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
	layout->listMount->GetContainerComposition()->AddChild(rows->GetBoundsComposition());
	connections.Listen(search->TextChanged, [this](auto *, auto&) { active_match = 0; Refresh(true); });
	connections.Listen(levels->SelectionChanged, [this](auto *, auto&) { active_match = 0; Refresh(true); });
	connections.Listen(modes->SelectionChanged, [this](auto *, auto&) { active_match = 0; Refresh(true); });
	connections.Listen(layout->close->Clicked, [this](auto *, auto&) { Close(); });
	connections.Listen(window->WindowClosed, [this](auto *, auto&) { open = false; Detach(); });
	connections.Listen(search->GetFocusableComposition()->GetEventReceiver()->keyDown, [this](auto *, GuiKeyEventArgs& args) {
		if (args.ctrl || args.shift || args.alt || args.osSuper || args.code != VKEY::KEY_RETURN)
			return;
		args.handled = true;
		NextMatch();
	});
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->keyUp, [this](auto *, GuiKeyEventArgs& args) {
		if (args.ctrl || args.shift || args.alt || args.osSuper)
			return;
		if (args.code == VKEY::KEY_ESCAPE) {
			args.handled = true;
			Close();
		}
	});
}
LogViewerDialog::~LogViewerDialog() {
	Detach();
	if (open)
		SendMessageW(windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle(), WM_CLOSE, 0, 0);
	connections.DisconnectAll();
}
void LogViewerDialog::Attach() {
	activation.Activate();
	sink = agi::log::log;
	if (!sink)
		return;
	auto owned = std::make_unique<LogEmitter>([this](LogViewerEntry entry) { Append(std::move(entry)); }, activation.GetLifetime());
	emitter = owned.get();
	sink->Subscribe(std::move(owned));
	for (auto& entry : History())
		if (seen.insert(entry.key).second)
			entries.push_back(std::move(entry));
	for (auto const& message : sink->GetMessages()) {
		auto entry = MakeEntry(message);
		if (seen.insert(entry.key).second)
			entries.push_back(std::move(entry));
	}
	Refresh(true);
}
void LogViewerDialog::Detach() {
	activation.Deactivate();
	if (emitter)
		sink->Unsubscribe(emitter);
	emitter = nullptr;
	sink = nullptr;
}
void LogViewerDialog::Append(LogViewerEntry entry) {
	if (!open || !seen.insert(entry.key).second)
		return;
	entries.push_back(std::move(entry));
	bool first_match = matches.empty();
	if (AppendVisible(entries.back())) {
		rows->Append();
		if (first_match && !matches.empty()) {
			active_match = 0;
			rows->SetSelected(matches.front().first, true);
			rows->EnsureItemVisible(matches.front().first);
		}
		else
			rows->EnsureItemVisible(static_cast<vint>(visible_lines.size() - 1));
	}
	UpdateStatus();
}
bool LogViewerDialog::AppendVisible(LogViewerEntry const& entry) {
	auto query = vl::wlower(search->GetText());
	auto threshold = levels->GetSelectedItemIndex();
	bool find = modes->GetSelectedItemIndex() == 1;
	if (threshold > 0 && static_cast<int>(entry.severity) > 5 - threshold)
		return false;
	auto value = std::wstring(entry.searchable.Buffer(), entry.searchable.Length());
	auto needle = std::wstring(query.Buffer(), query.Length());
	if (!find && !needle.empty() && value.find(needle) == std::wstring::npos)
		return false;
	++visible_entries;
	auto text = std::wstring(entry.text.Buffer(), entry.text.Length());
	std::size_t begin = 0;
	do {
		auto end = text.find(L'\n', begin);
		if (end == std::wstring::npos)
			end = text.size();
		auto line = text.substr(begin, end - begin);
		if (!line.empty() && line.back() == L'\r')
			line.pop_back();
		auto index = static_cast<vint>(visible_lines.size());
		visible_lines.emplace_back(line.c_str());
		if (find && !needle.empty()) {
			auto lower = vl::wlower(visible_lines.back());
			auto haystack = std::wstring(lower.Buffer(), lower.Length());
			for (auto pos = haystack.find(needle); pos != std::wstring::npos; pos = haystack.find(needle, pos + needle.size()))
				matches.emplace_back(index, pos);
		}
		if (end == text.size())
			break;
		begin = end + 1;
	} while (true);
	return true;
}
void LogViewerDialog::Refresh(bool follow) {
	visible_lines.clear();
	matches.clear();
	visible_entries = 0;
	for (auto const& entry : entries)
		AppendVisible(entry);
	rows->Refresh();
	if (!matches.empty()) {
		active_match = std::min(active_match, matches.size() - 1);
		rows->SetSelected(matches[active_match].first, true);
		rows->EnsureItemVisible(matches[active_match].first);
	}
	else if (follow && !visible_lines.empty())
		rows->EnsureItemVisible(static_cast<vint>(visible_lines.size() - 1));
	UpdateStatus();
}
void LogViewerDialog::UpdateStatus() {
	auto status = FormatTr("Showing {} of {} log entries", visible_entries, entries.size());
	if (modes->GetSelectedItemIndex() == 1 && search->GetText().Length())
		status += matches.empty() ? _(" | 0 matches") : FormatTr(" | Match {} of {}", active_match + 1, matches.size());
	static_cast<LogWindow *>(window.get())->SetStatus(vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(status.data()), static_cast<vl::vint>(status.size()))));
}
void LogViewerDialog::NextMatch() {
	if (matches.empty())
		return;
	active_match = (active_match + 1) % matches.size();
	rows->SetSelected(matches[active_match].first, true);
	rows->EnsureItemVisible(matches[active_match].first);
	UpdateStatus();
}
void LogViewerDialog::Show(GuiWindow& owner) {
	if (!open) {
		open = true;
		window->GetNativeWindow()->SetParent(owner.GetNativeWindow());
		Attach();
	}
	window->Show();
	window->GetNativeWindow()->SetActivate();
	search->SetFocused();
}
void LogViewerDialog::Close() {
	if (open)
		SendMessageW(windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle(), WM_CLOSE, 0, 0);
}
GuiSelectableListControl *LogViewerDialog::GetRows() const { return rows; }
vl::WString LogViewerDialog::StatusText() const { return static_cast<LogWindow *>(window.get())->GetStatus(); }
}
