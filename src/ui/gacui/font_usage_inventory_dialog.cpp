#include "font_usage_inventory_dialog.h"
#include "event_connections.h"
#include "localization.h"
#include "theme_palette.h"
#include "tooltip_label.h"
#include "ui_services.h"
#include "AegisubFontUsageInventory.h"
#include "font_family_catalog_cache.h"
#include "font_usage_inventory_watcher.h"
#include "options.h"
#include "ui_dispatch.h"
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/format.h>
#include <libaegisub/scope_exit.h>
#include <GacUI.Windows.h>
#include <CommCtrl.h>
#include <shellapi.h>
#undef GetMessage
#include <algorithm>
#include <charconv>
#include <array>
#include <cctype>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>

namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
constexpr char recursive_option[] = "Tool/Font Usage Inventory/Recursive";
constexpr char threshold_option[] = "Tool/Font Usage Inventory/Low Frequency Threshold";
WString Wide(std::string const& text) { return u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size()))); }
std::string Utf8(WString const& text) {
	auto value = wtou8(text);
	return {reinterpret_cast<char const *>(value.Buffer()), static_cast<std::size_t>(value.Length())};
}
class InventoryWindow final : public generated::FontUsageInventoryWindow {
	public:
#define EXPOSE(name) using generated::FontUsageInventoryWindow::name;
	EXPOSE(source)
	EXPOSE(choose) EXPOSE(files) EXPOSE(recursive) EXPOSE(threshold) EXPOSE(decrease) EXPOSE(increase)
		EXPOSE(records) EXPOSE(rows) EXPOSE(status) EXPOSE(statusItem) EXPOSE(copyNames) EXPOSE(copyFull) EXPOSE(close)
#undef EXPOSE
};
class InventoryRow final : public generated::FontUsageInventoryRow {
	public:
	using generated::FontUsageInventoryRow::name;
	using generated::FontUsageInventoryRow::summary;
};
class InventoryMenu final : public generated::FontUsageInventoryMenu {
	public:
#define EXPOSE(name) using generated::FontUsageInventoryMenu::name;
	EXPOSE(popup)
	EXPOSE(copy) EXPOSE(selectAll) EXPOSE(copyNames) EXPOSE(copyFull)
#undef EXPOSE
};
std::string UsageCount(uint64_t count) {
	return agi::format(_n("%llu use", "%llu uses", static_cast<unsigned long>(count)).c_str(), static_cast<unsigned long long>(count));
}
std::string ReasonText(font_usage_inventory::Reason const& reason, font_usage_inventory::Row const& row) {
	if (reason.code == "missing_font") return _("Not found");
	if (reason.code == "missing_glyphs") return agi::format(_("Missing glyphs: %s").c_str(), font_usage_inventory::FormatMissingCodepoints(row.missing_codepoints.value()));
	if (reason.code == "fake_bold") return _("Warning: synthetic bold");
	if (reason.code == "fake_italic") return _("Warning: synthetic italic");
	if (reason.code == "ambiguous_font_match") return _("Warning: ambiguous font match");
	if (reason.code == "low_usage") return _("Low usage");
	return agi::format(_("Warning: %s").c_str(), reason.code);
}
std::string RowSuffix(font_usage_inventory::Row const& row) {
	auto count = UsageCount(row.usage_count);
	if (row.display_state == "missing_font") return agi::format(_("%s · Not found").c_str(), count);
	if (row.display_state == "missing_glyphs") return agi::format(_("%s · Missing glyphs").c_str(), count);
	if (row.display_state == "warning") return agi::format(_("%s · Warning").c_str(), count);
	if (row.display_state == "low_usage") return agi::format(_("%s · Low usage").c_str(), count);
	return count;
}
std::string Join(std::set<std::string> const& values) {
	std::string text;
	for (auto const& value : values) {
		if (!text.empty()) text += _("; ");
		text += value;
	}
	return text;
}
std::string RowDetails(font_usage_inventory::Row const& row, std::string const& provider) {
	std::set<std::string> reasons, requested(row.ass_names.begin(), row.ass_names.end()), matched, weights, paths;
	std::map<std::string, std::set<int>> sources;
	for (auto const& reason : row.reasons) reasons.insert(ReasonText(reason, row));
	for (auto const& source : row.sources) sources.try_emplace(source.input);
	for (auto const& request : row.requests) {
		requested.insert(request.ass_name);
		matched.insert(request.matched_name);
		matched.insert(request.matched_full_name);
		if (request.matched_weight > 0) weights.insert(std::to_string(request.matched_weight));
		paths.insert(request.paths.begin(), request.paths.end());
		sources[request.input].insert(request.lines.begin(), request.lines.end());
	}
	requested.erase("");
	matched.erase("");
	paths.erase("");
	sources.erase("");
	auto text = row.display_name + "\n" + UsageCount(row.usage_count);
	if (!reasons.empty()) text += "\n" + agi::format(_("Reasons: %s").c_str(), Join(reasons));
	if (!requested.empty()) text += "\n" + agi::format(_("ASS requested names: %s").c_str(), Join(requested));
	if (!matched.empty()) text += "\n" + agi::format((provider == "gdi-dwrite" ? _("GDI returned/matched names: %s") : _("Matched names: %s")).c_str(), Join(matched));
	if (!weights.empty()) text += "\n" + agi::format(_("Matched font weights: %s").c_str(), Join(weights));
	if (!sources.empty()) {
		text += "\n" + _("Sources:");
		for (auto const& [input, lines] : sources) {
			text += "\n" + input;
			if (lines.empty()) continue;
			std::string numbers;
			for (auto next = lines.begin(); next != lines.end();) {
				int first = *next, last = first;
				++next;
				while (next != lines.end() && static_cast<int64_t>(*next) == static_cast<int64_t>(last) + 1) last = *next++;
				if (!numbers.empty()) numbers += _(", ");
				numbers += first == last ? std::to_string(first) : agi::format(_("%d–%d").c_str(), first, last);
			}
			text += agi::format(_n(" · Line %s", " · Lines %s", static_cast<unsigned long>(lines.size())).c_str(), numbers);
		}
	}
	if (!paths.empty()) text += "\n" + agi::format(_("Matched files: %s").c_str(), Join(paths));
	return text;
}
TextPos EndPosition(WString const& text) {
	TextPos end(0, 0);
	for (vint i = 0; i < text.Length(); ++i) {
		if (text[i] == L'\n') {
			++end.row;
			end.column = 0;
		}
		else
			++end.column;
	}
	return end;
}
}
struct FontUsageInventoryDialog::Impl {
	struct RowView {
		InventoryRow *view = nullptr;
		GuiStackItemComposition *item = nullptr;
		EventConnections connections;
		std::string key, name, summary;
		bool reliable = true;
		~RowView() {
			connections.DisconnectAll();
			SafeDeleteComposition(item);
		}
	};
	struct SelectionBookmark {
		std::string stable_identity, name, summary;
		TextPos begin, end;
		GuiGraphicsComposition *parked_focus = nullptr;
		HWND native_focus = nullptr;
		bool summary_field = false, restore_focus = false, needs_parking = true;
	};
	std::optional<SelectionBookmark> selection_bookmark;
	struct Validation {
		std::vector<agi::fs::path> accepted;
		int ignored = 0;
		bool directory = false;
	};
	struct Completion {
		std::uint64_t generation = 0, catalog = 0, source_revision = 0;
		bool is_validation = false;
		std::optional<Validation> validation;
		std::optional<font_usage_inventory::Result> result;
		std::string failure;
	};
	struct WorkerState {
		bool active = false;
		std::function<void(Completion)> publish;
	};
	std::shared_ptr<WorkerState> worker = std::make_shared<WorkerState>();
	agi::ui::Lifetime completion_lifetime = agi::ui::MakeLifetime();
	std::unique_ptr<InventoryWindow> window = std::make_unique<InventoryWindow>();
	std::unique_ptr<InventoryMenu> menu = std::make_unique<InventoryMenu>();
	FontUsageInventoryWatcher watcher;
	EventConnections connections;
	agi::ui::UiActivationScope activation;
	std::vector<agi::signal::Connection> option_connections;
	std::function<void(std::exception_ptr)> report_error;
	std::map<std::string, GuiControl *, std::less<>> controls;
	std::vector<std::unique_ptr<RowView>> rows;
	std::vector<agi::fs::path> inputs;
	std::optional<std::vector<agi::fs::path>> pending_sources;
	std::optional<font_usage_inventory::Result> result;
	GuiDocumentLabel *context_field = nullptr;
	HWND handle = nullptr;
	std::uint64_t generation = 0, publications = 0, published_generation = 0, source_revision = 0;
	int threshold = 5;
	std::string source_text, status_text, scan_error, watcher_error, input_notice, threshold_error;
	bool open = false, validating = false, dirty = false, stale = false, has_directory = false, stopped = false;

	explicit Impl(std::function<void(std::exception_ptr)> error)
		: watcher([this] { RequestScan(); }, [this](auto const& text) { watcher_error = text; RenderState(); }, CreateWinFileSystemWatcherBackend), report_error(std::move(error)) {
		BindLocalization(*window);
		controls = {{"source", window->source}, {"choose", window->choose}, {"files", window->files}, {"recursive", window->recursive}, {"threshold", window->threshold}, {"decrease", window->decrease}, {"increase", window->increase}, {"records", window->records}, {"status", window->status}, {"copyNames", window->copyNames}, {"copyFull", window->copyFull}, {"close", window->close}};
		window->recursive->SetSelected(OPT_GET(recursive_option)->GetBool());
		auto configured = OPT_GET(threshold_option)->GetInt();
		if (configured >= 0 && configured <= std::numeric_limits<int>::max()) threshold = static_cast<int>(configured);
		window->threshold->SetText(Wide(std::to_string(threshold)));
		menu->copy->SetText(Tr("Copy"));
		menu->selectAll->SetText(Tr("Select All"));
		menu->copyNames->SetText(Tr("Copy font names list"));
		menu->copyFull->SetText(Tr("Copy full list"));
		connections.Listen(menu->copy->Clicked, [this](auto *, auto&) { if (CanCopy() && context_field && context_field->CanCopy()) context_field->Copy(); menu->popup->Hide(); });
		connections.Listen(menu->selectAll->Clicked, [this](auto *, auto&) { if (CanCopy() && context_field && context_field->GetEnabled()) context_field->SelectAll(); menu->popup->Hide(); });
		for (auto *button : std::array<GuiButton *, 2>{window->copyNames, menu->copyNames}) connections.Listen(button->Clicked, [this](auto *, auto&) { CopyList(true); menu->popup->Hide(); });
		for (auto *button : std::array<GuiButton *, 2>{window->copyFull, menu->copyFull}) connections.Listen(button->Clicked, [this](auto *, auto&) { CopyList(false); menu->popup->Hide(); });
		connections.Listen(window->choose->Clicked, [this](auto *, auto&) { Browse(false); });
		connections.Listen(window->files->Clicked, [this](auto *, auto&) { Browse(true); });
		connections.Listen(window->recursive->SelectedChanged, [this](auto *, auto&) { OPT_SET(recursive_option)->SetBool(Recursive()); RestartSources(); });
		connections.Listen(window->close->Clicked, [this](auto *, auto&) { window->Close(); });
		connections.Listen(window->WindowClosed, [this](auto *, auto&) { open = false; Stop(); });
		connections.Listen(window->threshold->GetFocusableComposition()->GetEventReceiver()->lostFocus, [this](auto *, auto&) { CommitThreshold(); });
		connections.Listen(window->threshold->GetFocusableComposition()->GetEventReceiver()->keyDown, [this](auto *, GuiKeyEventArgs& args) {
			if (args.ctrl || args.alt || args.shift || args.osSuper || args.code != VKEY::KEY_RETURN) return;
			args.handled = true;
			CommitThreshold();
		});
		connections.Listen(window->decrease->Clicked, [this](auto *, auto&) { StepThreshold(-1); });
		connections.Listen(window->increase->Clicked, [this](auto *, auto&) { StepThreshold(1); });
		connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->keyDown, [this](auto *, GuiKeyEventArgs& args) {
			if (args.ctrl || args.alt || args.osSuper) return;
			if (args.code == VKEY::KEY_F5) {
				args.handled = true;
				Refresh();
			}
			else if (args.code == VKEY::KEY_ESCAPE) {
				args.handled = true;
				window->Close();
			}
		});
		connections.Listen(window->records->GetBoundsComposition()->GetEventReceiver()->mouseUp, [this](auto *sender, auto& args) { if (!args.handled) ShowMenu(sender,args,nullptr); });
		option_connections.emplace_back(OPT_SUB("Subtitle/Edit Box/Font Face", [this] { ApplyFont(); }));
		option_connections.emplace_back(OPT_SUB("Subtitle/Edit Box/Font Size", [this] { ApplyFont(); }));
		handle = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		if (!SetWindowSubclass(handle, NativeProc, reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this))) throw std::runtime_error("Could not install font inventory native notifications");
		DragAcceptFiles(handle, TRUE);
		ApplyFont();
		RenderState();
	}
	~Impl() {
		Stop();
		completion_lifetime.reset();
		if (handle) {
			DragAcceptFiles(handle, FALSE);
			RemoveWindowSubclass(handle, NativeProc, reinterpret_cast<UINT_PTR>(this));
		}
		for (auto& connection : option_connections) connection.Disconnect();
		menu->popup->Hide();
		context_field = nullptr;
		rows.clear();
		if (open) window->Close();
		connections.DisconnectAll();
	}
	static std::vector<Impl *>& OpenInventories() {
		static std::vector<Impl *> inventories;
		return inventories;
	}
	static void InvalidateCatalog() {
		font_family_catalog_cache::Invalidate();
		font_family_catalog_cache::WarmAsync();
		for (auto *inventory : OpenInventories()) inventory->SystemFontsChanged();
	}
	void Stop() {
		std::erase(OpenInventories(), this);
		selection_bookmark.reset();
		stopped = true;
		++generation;
		++source_revision;
		pending_sources.reset();
		dirty = false;
		validating = false;
		stale = true;
		worker->publish = {};
		watcher.Stop();
		activation.Deactivate();
		context_field = nullptr;
		menu->popup->Hide();
	}
	static LRESULT CALLBACK NativeProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR id, DWORD_PTR data) noexcept {
		auto *self = reinterpret_cast<Impl *>(data);
		if (message == WM_NCDESTROY) {
			RemoveWindowSubclass(hwnd, NativeProc, id);
			self->handle = nullptr;
			return DefSubclassProc(hwnd, message, wparam, lparam);
		}
		try {
			if (message == WM_DROPFILES) {
				auto drop = reinterpret_cast<HDROP>(wparam);
				auto finish = agi::make_scope_exit([&] { DragFinish(drop); });
				std::vector<agi::fs::path> paths;
				for (UINT i = 0, count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0); i < count; ++i) {
					auto size = DragQueryFileW(drop, i, nullptr, 0);
					std::wstring path(size + 1, L'\0');
					DragQueryFileW(drop, i, path.data(), size + 1);
					path.resize(size);
					paths.emplace_back(std::move(path));
				}
				self->ReplaceSources(std::move(paths));
				return 0;
			}
			if (message == WM_FONTCHANGE && self->open) {
				InvalidateCatalog();
			}
		}
		catch (...) {
			self->report_error(std::current_exception());
		}
		return DefSubclassProc(hwnd, message, wparam, lparam);
	}
	[[nodiscard]] bool Recursive() const { return has_directory && window->recursive->GetSelected(); }
	[[nodiscard]] bool CanCopy() const { return open && !stopped && !worker->active && !dirty && !pending_sources && !stale && result && !result->rows.empty() && result->catalog_generation == font_family_catalog_cache::GetGeneration(); }
	void Show(GuiWindow& owner) {
		if (!open) {
			stopped = false;
			activation.Activate();
			window->GetNativeWindow()->SetParent(owner.GetNativeWindow());
			open = true;
			worker->publish = [this](Completion completion) { Complete(std::move(completion)); };
			OpenInventories().push_back(this);
			scan_error.clear();
			watcher_error.clear();
			stale = true;
			watcher.SetSources(inputs, Recursive());
			InvalidateCatalog();
			RenderState();
		}
		window->Show();
		window->GetNativeWindow()->SetActivate();
		window->choose->SetFocused();
	}
	void Browse(bool files) {
		try {
			auto dialogs = CreateFileDialogService(*window, activation.GetLifetime());
			if (files) {
				auto paths = dialogs->RequestOpenFiles({.title = _("Choose ASS files"), .default_extension = "ass", .wildcard = _("ASS subtitles (*.ass)|*.ass")});
				if (!paths.empty()) ReplaceSources(std::move(paths));
			}
			else {
				auto path = dialogs->RequestSelectDirectory({.title = _("Choose directory")});
				if (!path.empty()) ReplaceSources({std::move(path)});
			}
		}
		catch (agi::Exception const& error) {
			CreateNotificationSink(*window, activation.GetLifetime())->ShowError(_("Font Usage List"), error.GetMessage());
		}
		catch (std::exception const& error) {
			CreateNotificationSink(*window, activation.GetLifetime())->ShowError(_("Font Usage List"), error.what());
		}
	}
	void ReplaceSources(std::vector<agi::fs::path> paths) {
		if (!open || stopped || paths.empty()) return;
		++generation;
		++source_revision;
		pending_sources = std::move(paths);
		input_notice.clear();
		StartWork();
		RenderState();
	}
	void RestartSources() {
		++generation;
		scan_error.clear();
		watcher_error.clear();
		stale = true;
		watcher.SetSources(inputs, Recursive());
		RequestScan();
	}
	void Refresh() {
		if (!open || stopped) return;
		watcher_error.clear();
		watcher.SetSources(inputs, Recursive());
		RequestScan();
	}
	void SystemFontsChanged() {
		if (inputs.empty() || stopped) return;
		++generation;
		stale = true;
		RequestScan();
	}
	void RequestScan() {
		if (stopped || inputs.empty()) return;
		++generation;
		dirty = true;
		StartWork();
		RenderState();
	}
	void StartWork() {
		if (stopped || worker->active || (!pending_sources && (!dirty || inputs.empty()))) return;
		worker->active = true;
		auto epoch = generation;
		auto request_revision = source_revision;
		auto catalog = font_family_catalog_cache::GetGeneration();
		auto lifetime = agi::ui::WeakLifetime(completion_lifetime);
		auto validation = std::move(pending_sources);
		pending_sources.reset();
		validating = validation.has_value();
		font_usage_inventory::Options options;
		options.inputs = inputs;
		options.recursive = Recursive();
		options.low_frequency_threshold = threshold;
		if (!validation) dirty = false;
		agi::dispatch::BackgroundExecutor().Post([worker = worker, lifetime, epoch, catalog, request_revision, validation = std::move(validation), options = std::move(options)]() mutable {
			Completion completion;
			completion.generation = epoch;
			completion.catalog = catalog;
			completion.source_revision = request_revision;
			completion.is_validation = validation.has_value();
			if (lifetime.expired()) return;
			try {
				if (validation) {
					completion.validation.emplace();
					std::set<agi::fs::path> accepted;
					for (auto const& path : *validation) {
						std::error_code error;
						bool directory = std::filesystem::is_directory(path, error);
						auto extension = agi::fs::PathToString(path.extension());
						std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
						if (directory || extension == ".ass") {
							if (accepted.insert(path).second) completion.validation->accepted.push_back(path);
							completion.validation->directory |= directory;
						}
						else
							++completion.validation->ignored;
					}
				}
				else
					completion.result = font_usage_inventory::Scan(options);
			}
			catch (agi::Exception const& error) {
				completion.failure = error.GetMessage();
			}
			catch (std::exception const& error) {
				completion.failure = error.what();
			}
			if (lifetime.expired()) return;
			agi::ui::MainAsyncIfAlive(lifetime, [worker, completion = std::move(completion)]() mutable {
				worker->active = false;
				if (worker->publish) worker->publish(std::move(completion));
			});
		});
	}
	void Complete(Completion completion) {
		validating = false;
		if (completion.is_validation) {
			if (completion.source_revision == source_revision) {
				if (completion.validation && !completion.validation->accepted.empty()) {
					inputs = std::move(completion.validation->accepted);
					has_directory = completion.validation->directory;
					source_text.clear();
					for (auto const& path : inputs) {
						if (!source_text.empty()) source_text += "; ";
						source_text += agi::fs::PathToString(path);
					}
					input_notice = completion.validation->ignored ? _("Unsupported dropped sources were ignored.") : "";
					result.reset();
					RenderRows();
					RestartSources();
				}
				else if (completion.validation)
					input_notice = _("No supported sources were dropped. Choose a directory or an ASS file.");
				else
					input_notice = _("Could not inspect dropped sources.") + " " + completion.failure;
			}
			StartWork();
			RenderState();
			return;
		}
		if (completion.generation != generation || completion.catalog != font_family_catalog_cache::GetGeneration()) {
			if (!pending_sources && !inputs.empty()) dirty = true;
			StartWork();
			RenderState();
			return;
		}
		if (completion.result) {
			if (completion.result->catalog_generation != completion.catalog) {
				dirty = true;
			}
			else {
				result = std::move(completion.result);
				++publications;
				published_generation = completion.generation;
				scan_error.clear();
				font_usage_inventory::RecomputeThreshold(*result, threshold);
				stale = result->result != 0 && std::ranges::none_of(result->files, [](auto const& file) { return file.status == "ok"; });
				if (watcher.UpdateDirectories(result->watch_directories)) {
					++generation;
					dirty = true;
				}
				if (watcher.IsAvailable()) watcher_error.clear();
				RenderRows();
			}
		}
		else {
			scan_error = completion.failure;
			stale = true;
		}
		StartWork();
		RenderState();
	}
	bool CommitThreshold() {
		auto text = Utf8(window->threshold->GetText());
		int parsed = -1;
		auto conversion = std::from_chars(text.data(), text.data() + text.size(), parsed);
		if (conversion.ec != std::errc{} || conversion.ptr != text.data() + text.size() || parsed < 0) {
			threshold_error = _("Enter a non-negative whole-number threshold.");
			RenderState();
			return false;
		}
		threshold_error.clear();
		if (parsed != threshold) {
			threshold = parsed;
			OPT_SET(threshold_option)->SetInt(threshold);
			if (result) {
				font_usage_inventory::RecomputeThreshold(*result, threshold);
				RenderRows();
			}
		}
		RenderState();
		return true;
	}
	void StepThreshold(int direction) {
		if (!CommitThreshold()) return;
		if ((direction < 0 && threshold == 0) || (direction > 0 && threshold == std::numeric_limits<int>::max())) return;
		window->threshold->SetText(Wide(std::to_string(threshold + direction)));
		CommitThreshold();
	}
	void ApplyFont() {
		auto font = window->GetDisplayFont();
		font.fontFamily = Wide(OPT_GET("Subtitle/Edit Box/Font Face")->GetString());
		font.size = static_cast<vint>(OPT_GET("Subtitle/Edit Box/Font Size")->GetInt());
		for (auto const& row : rows) {
			row->view->name->SetFont(font);
			row->view->summary->SetFont(font);
		}
	}
	void ShowMenu(GuiGraphicsComposition *sender, GuiMouseEventArgs& args, GuiDocumentLabel *field) {
		if (args.handled || args.button != NativeMouseButton::Right) return;
		context_field = field;
		menu->copy->SetEnabled(field && field->CanCopy() && CanCopy());
		menu->selectAll->SetEnabled(field && field->GetEnabled());
		menu->copyNames->SetEnabled(CanCopy());
		menu->copyFull->SetEnabled(CanCopy());
		auto *anchor = sender->GetRelatedControl();
		auto offset = sender->GetGlobalBounds().LeftTop() - anchor->GetBoundsComposition()->GetGlobalBounds().LeftTop();
		menu->popup->ShowPopup(anchor, Point(args.x + offset.x, args.y + offset.y));
		args.handled = true;
	}
	void CaptureSelection() {
		if (selection_bookmark || !open) return;
		auto capture = [this](RowView const& row, GuiDocumentLabel *field, bool summary) {
			selection_bookmark = SelectionBookmark{.stable_identity = row.key, .name = row.name, .summary = row.summary, .begin = field->GetCaretBegin(), .end = field->GetCaretEnd(), .native_focus = ::GetFocus(), .summary_field = summary, .restore_focus = field->GetFocused() && ::GetFocus() == handle};
		};
		for (auto const& row : rows)
			if (row->reliable) {
				if (row->view->name->GetFocused()) {
					capture(*row, row->view->name, false);
					return;
				}
				if (row->view->summary->GetFocused()) {
					capture(*row, row->view->summary, true);
					return;
				}
			}
		for (auto const& row : rows)
			if (row->reliable) {
				if (row->view->name->GetCaretBegin() != row->view->name->GetCaretEnd()) {
					capture(*row, row->view->name, false);
					return;
				}
				if (row->view->summary->GetCaretBegin() != row->view->summary->GetCaretEnd()) {
					capture(*row, row->view->summary, true);
					return;
				}
			}
	}
	void ParkSelectionFocus() {
		if (!selection_bookmark || !selection_bookmark->needs_parking) return;
		selection_bookmark->parked_focus = window->GetGraphicsHost()->GetFocusedComposition();
		selection_bookmark->needs_parking = false;
	}
	void RestoreSelection() {
		if (!selection_bookmark) return;
		auto saved = std::move(*selection_bookmark);
		selection_bookmark.reset();
		for (auto const& row : rows)
			if (row->reliable && row->key.compare(saved.stable_identity) == 0 && row->name == saved.name && row->summary == saved.summary) {
				auto *field = saved.summary_field ? row->view->summary : row->view->name;
				field->SetCaret(saved.begin, saved.end);
				if (saved.restore_focus && window->GetGraphicsHost()->GetFocusedComposition() == saved.parked_focus && ::GetFocus() == saved.native_focus) field->SetFocused();
				return;
			}
	}
	void RenderRows() {
		CaptureSelection();
		menu->popup->Hide();
		context_field = nullptr;
		window->rows->RemoveChild(window->statusItem);
		std::map<std::string, std::unique_ptr<RowView>> previous;
		for (auto& row : rows) {
			window->rows->RemoveChild(row->item);
			if (row->reliable) previous.emplace(row->key, std::move(row));
		}
		rows.clear();
		ParkSelectionFocus();
		if (result)
			for (auto const& value : result->rows) {
				auto summary = RowSuffix(value);
				std::unique_ptr<RowView> row;
				if (auto old = previous.find(value.key); old != previous.end() && value.selection_reliable && old->second->name == value.display_name && old->second->summary == summary) {
					row = std::move(old->second);
					previous.erase(old);
				}
				else {
					row = std::make_unique<RowView>();
					row->view = new InventoryRow;
					row->item = new GuiStackItemComposition;
					row->item->SetMinSizeLimitation(GuiGraphicsComposition::LimitToElementAndChildren);
					row->view->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
					row->item->AddChild(row->view->GetBoundsComposition());
					row->key = value.key;
					row->reliable = value.selection_reliable;
					row->name = value.display_name;
					row->summary = summary;
					row->view->name->LoadTextAndClearUndoRedo(Wide(value.display_name));
					row->view->summary->LoadTextAndClearUndoRedo(Wide(summary));
					auto end = EndPosition(Wide(summary));
					row->view->summary->SetParagraphAlignment(TextPos(0, 0), end, Alignment::Right);
					for (auto *field : {row->view->name, row->view->summary}) {
						row->connections.Listen(field->GetBoundsComposition()->GetEventReceiver()->mouseUp, [this, field](auto *sender, auto& args) { ShowMenu(sender, args, field); });
						row->connections.Listen(field->SelectionChanged, [this, field](auto *, auto&) {
							if (field->GetCaretBegin() == field->GetCaretEnd()) return;
							for (auto const& other : rows)
								for (auto *cell : {other->view->name, other->view->summary})
									if (cell != field) {
										auto caret = cell->GetCaretEnd();
										cell->SetCaret(caret, caret);
									}
						});
					}
				}
				auto detail = RowDetails(value, result->provider);
				auto color = value.display_state == "missing_font" || value.display_state == "missing_glyphs" ? DarkPalette().status_error : value.display_state == "warning" ? DarkPalette().status_warning
																																											  : DarkPalette().translation_active;
				for (auto *field : {row->view->name, row->view->summary}) {
					auto style = Ptr(new DocumentStyleProperties);
					style->color = value.display_state == "normal" ? field->GetDocument()->GetStyle(DocumentModel::DefaultStyleName, {}).color : color;
					field->EditStyle(TextPos(0, 0), EndPosition(field->GetText()), style);
					auto *help = field->GetTooltipControl();
					if (!help) help = new GuiLabel(theme::ThemeName::Label);
					help->SetText(Wide(detail));
					InstallTooltip(field, help);
				}
				window->rows->AddChild(row->item);
				rows.push_back(std::move(row));
			}
		window->rows->AddChild(window->statusItem);
		ApplyFont();
	}
	void RenderState() {
		window->source->SetText(source_text.empty() ? Tr("No source selected") : Wide(source_text));
		window->recursive->SetEnabled(has_directory);
		status_text.clear();
		if (pending_sources || validating)
			status_text = _("Inspecting dropped sources...");
		else if (!scan_error.empty())
			status_text = _("Scan failed; any displayed results are outdated.") + " " + scan_error;
		else if (worker->active || dirty)
			status_text = result ? _("Updating...") : _("Scanning...");
		else if (result) {
			if (!result->complete)
				status_text = stale ? _("All sources failed; results are unavailable.") : _("Results are incomplete.");
			else if (result->files.empty())
				status_text = _("No ASS files found.");
			else if (result->rows.empty())
				status_text = _("No fonts are actually used.");
		}
		if (result && !result->complete)
			for (auto const& diagnostic : result->diagnostics) {
				if (!status_text.empty()) status_text += '\n';
				status_text += diagnostic.input.empty() ? diagnostic.message : diagnostic.input + ": " + diagnostic.message;
			}
		auto append = [this](std::string const& text) { if (text.empty()) return; if (!status_text.empty()) status_text+='\n'; status_text+=text; };
		if (!watcher.IsAvailable() || !watcher_error.empty()) {
			append(_("Automatic updates are unavailable. Press F5 to retry."));
			append(watcher_error);
		}
		append(input_notice);
		append(threshold_error);
		window->status->SetText(Wide(status_text));
		auto enabled = CanCopy();
		if (!enabled) {
			CaptureSelection();
			context_field = nullptr;
			menu->popup->Hide();
		}
		window->copyNames->SetEnabled(enabled);
		window->copyFull->SetEnabled(enabled);
		for (auto const& row : rows) {
			row->view->name->SetEnabled(enabled);
			row->view->summary->SetEnabled(enabled);
		}
		if (enabled)
			RestoreSelection();
		else {
			ParkSelectionFocus();
			if (!worker->active && !dirty && !pending_sources) selection_bookmark.reset();
		}
	}
	void CopyList(bool names) {
		if (!CanCopy()) return;
		std::string text;
		for (auto const& row : result->rows) {
			if (!text.empty()) text += "\r\n";
			text += row.display_name;
			if (names) continue;
			text += '\t';
			text += UsageCount(row.usage_count);
			bool first = true;
			for (auto const& reason : row.reasons) {
				text += first ? "\t" : _("; ");
				text += ReasonText(reason, row);
				first = false;
			}
		}
		if (text.empty()) return;
		try {
			auto writer = GetCurrentController()->ClipboardService()->WriteClipboard();
			if (!writer) throw std::runtime_error(_("Clipboard writer unavailable"));
			writer->SetText(Wide(text));
			if (!writer->Submit()) throw std::runtime_error(_("Clipboard write failed"));
		}
		catch (std::exception const& error) {
			CreateNotificationSink(*window, activation.GetLifetime())->ShowError(_("Font Usage List"), error.what());
		}
	}
};
FontUsageInventoryDialog::FontUsageInventoryDialog(std::function<void(std::exception_ptr)> report_error) : impl(std::make_unique<Impl>(std::move(report_error))) {}
FontUsageInventoryDialog::~FontUsageInventoryDialog() = default;
void FontUsageInventoryDialog::Show(GuiWindow& owner) { impl->Show(owner); }
void FontUsageInventoryDialog::Close() {
	if (impl->open) impl->window->Close();
}
void FontUsageInventoryDialog::ReplaceSources(std::vector<agi::fs::path> paths) { impl->ReplaceSources(std::move(paths)); }
void FontUsageInventoryDialog::Refresh() { impl->Refresh(); }
void FontUsageInventoryDialog::NotifySystemFontsChanged() { impl->SystemFontsChanged(); }
GuiWindow *FontUsageInventoryDialog::GetWindow() const { return impl->window.get(); }
GuiControl *FontUsageInventoryDialog::GetControl(std::string_view name) const { return impl->controls.at(std::string(name)); }
GuiDocumentLabel *FontUsageInventoryDialog::GetField(std::size_t row, bool summary) const {
	auto *view = impl->rows.at(row)->view;
	return summary ? view->summary : view->name;
}
bool FontUsageInventoryDialog::IsOpen() const { return impl->open; }
bool FontUsageInventoryDialog::IsRunning() const { return impl->worker->active || impl->dirty || impl->pending_sources.has_value(); }
bool FontUsageInventoryDialog::CanCopyList() const { return impl->CanCopy(); }
std::uint64_t FontUsageInventoryDialog::Generation() const { return impl->generation; }
std::uint64_t FontUsageInventoryDialog::ScanCount() const { return impl->publications; }
std::uint64_t FontUsageInventoryDialog::PublishedGeneration() const { return impl->published_generation; }
font_usage_inventory::Result const *FontUsageInventoryDialog::Result() const { return impl->result ? &*impl->result : nullptr; }
std::string const& FontUsageInventoryDialog::SourceText() const { return impl->source_text; }
std::string const& FontUsageInventoryDialog::StatusText() const { return impl->status_text; }
}
