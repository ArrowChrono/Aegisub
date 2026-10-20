#include "font_collector_dialog.h"
#include "localization.h"
#include "AegisubFontCollector.h"
#include "ass_file.h"
#include "font_collector_unicode.h"
#include "options.h"
#include "theme_palette.h"
#include "ui_services.h"
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/path.h>
#include <GacUI.Windows.h>
#undef GetMessage
#include <shellapi.h>
#include <algorithm>
#include <format>

namespace aegisub::gacui {
namespace {
using namespace vl;
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
class CollectorWindow final : public generated::FontCollectorWindow {
	public:
#define EXPOSE(name) using generated::FontCollectorWindow::name;
	EXPOSE(mode0)
	EXPOSE(mode1)
	EXPOSE(mode2)
	EXPOSE(mode3)
	EXPOSE(matcher0)
	EXPOSE(matcher1)
	EXPOSE(destination)
	EXPOSE(destinationLabel)
	EXPOSE(log)
	EXPOSE(start)
	EXPOSE(close)
	EXPOSE(browse)
	EXPOSE(help)
#undef EXPOSE
};
WString Wide(std::string const& text) {
	return u8tow(U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vint>(text.size())));
}
std::string Utf8(WString const& text) {
	auto bytes = wtou8(text);
	return {reinterpret_cast<char const *>(bytes.Buffer()), static_cast<std::size_t>(bytes.Length())};
}
agi::fs::path Decode(std::string const& text) {
	return config::path ? config::path->Decode(text) : agi::fs::PathFromString(text);
}
std::string Encode(agi::fs::path const& path) {
	return config::path ? config::path->Encode(path) : agi::fs::PathToString(path);
}
int Severity(FontCollectorEventType type) {
	switch (type) {
		case FontCollectorEventType::AllFontsFound:
		case FontCollectorEventType::CollectionCopied:
		case FontCollectorEventType::CollectionDoneAllCopied: return 1;
		case FontCollectorEventType::FakeBold:
		case FontCollectorEventType::FakeItalic:
		case FontCollectorEventType::CollectionAlreadyExists:
		case FontCollectorEventType::FontCacheError: return 3;
		case FontCollectorEventType::StyleMissing:
		case FontCollectorEventType::FontMissing:
		case FontCollectorEventType::MissingGlyphs:
		case FontCollectorEventType::Usage:
		case FontCollectorEventType::FontsMissing:
		case FontCollectorEventType::FontsMissingGlyphs:
		case FontCollectorEventType::CollectionFailedCreateDirectory:
		case FontCollectorEventType::CollectionFailedOpen:
		case FontCollectorEventType::CollectionFailedCopy:
		case FontCollectorEventType::CollectionDoneSomeNotCopied: return 2;
		default: return 0;
	}
}
TextPos EndPosition(WString const& text) {
	TextPos result(0, 0);
	for (vint i = 0; i < text.Length(); ++i) {
		if (text[i] == L'\n') {
			++result.row;
			result.column = 0;
		}
		else
			++result.column;
	}
	return result;
}
void EnableClose(GuiWindow& window, bool enabled) {
	auto *form = windows::GetWindowsForm(window.GetNativeWindow());
	auto handle = form->GetWindowHandle();
	EnableMenuItem(GetSystemMenu(handle, FALSE), SC_CLOSE, MF_BYCOMMAND | (enabled ? MF_ENABLED : MF_GRAYED));
	DrawMenuBar(handle);
}
std::string FormatLines(std::vector<int> const& lines) {
	std::string result;
	for (int line : lines) {
		if (!result.empty())
			result += ", ";
		result += std::to_string(line);
	}
	return result;
}

std::string FormatCodepoints(std::string_view text) {
	std::string result;
	while (!text.empty()) {
		font_collector::unicode::Rune rune;
		int consumed = 0;
		font_collector::unicode::Rune::DecodeFromUtf8(text, rune, consumed);
		if (!result.empty())
			result += " ";
		result += std::format("U+{:04X}", rune.Value());
		text.remove_prefix(static_cast<std::size_t>(consumed));
	}
	return result;
}

std::string FormatEvent(FontCollectorEvent const& event) {
	switch (event.type) {
		case FontCollectorEventType::FontBackendInfo:
			return _("Font provider: ") + event.message + "\n";
		case FontCollectorEventType::UpdatingFontCache:
			return _("Updating font cache.\n");
		case FontCollectorEventType::FontCacheError:
			return _("Font cache error: ") + event.message + "\n";
		case FontCollectorEventType::ParsingFile:
			return _("Parsing file.\n");
		case FontCollectorEventType::StyleMissing:
			return _("Missing style: '") + event.style + "'" +
				   (event.lines.empty() ? "" : _(" on lines: ") + FormatLines(event.lines)) + "\n";
		case FontCollectorEventType::SearchingForFontFiles:
			return _("Searching for font files.\n");
		case FontCollectorEventType::FontMissing:
			return _("Missing font: '") + event.face + "'\n";
		case FontCollectorEventType::FontFound:
			if (event.message == "memory")
				return _("Found font: '") + event.face + _("' in memory.\n");
			return _("Found font: '") + event.face + _("' at '") + agi::fs::PathToString(event.path) + "'" +
				   (event.message.empty() ? "" : " [" + event.message + "]") + "\n";
		case FontCollectorEventType::FakeBold:
			return _("Synthetic bold required for '") + event.face + "'" +
				   (event.requested_weight ? _(" (requested weight ") + std::to_string(event.requested_weight) + ")" : "") + "\n";
		case FontCollectorEventType::FakeItalic:
			return _("Synthetic italic required for '") + event.face + "'\n";
		case FontCollectorEventType::MissingGlyphs:
			return FormatTr("Missing glyphs in '{}': {}\n  {}\n  {}\n",
							event.face, event.count, event.message, FormatCodepoints(event.message));
		case FontCollectorEventType::Usage: {
			std::string result;
			if (!event.styles.empty()) {
				result += _("Used in styles:\n");
				for (auto const& style : event.styles) {
					result += "  - ";
					result += style;
					result += '\n';
				}
			}
			if (!event.lines.empty())
				result += _("Used on lines: ") + FormatLines(event.lines) + "\n";
			return result;
		}
		case FontCollectorEventType::SearchComplete:
			return _("Search complete.\n");
		case FontCollectorEventType::AllFontsFound:
			return _("All fonts found.\n");
		case FontCollectorEventType::FontsMissing:
			return _("Fonts missing: ") + std::to_string(event.count) + "\n";
		case FontCollectorEventType::FontsMissingGlyphs:
			return _("Fonts with missing glyphs: ") + std::to_string(event.count) + "\n";
		case FontCollectorEventType::CollectionCopyingFontsToFolder: return _("Copying fonts to folder...\n");
		case FontCollectorEventType::CollectionCopyingFontsToArchive: return _("Copying fonts to archive...\n");
		case FontCollectorEventType::CollectionFailedCreateDirectory: return _("Failed to create directory '") + agi::fs::PathToString(event.path) + "': " + event.message + "\n";
		case FontCollectorEventType::CollectionFailedOpen: return _("Failed to open ") + agi::fs::PathToString(event.path) + "\n";
		case FontCollectorEventType::CollectionCopied: return _("Copied ") + agi::fs::PathToString(event.path) + "\n";
		case FontCollectorEventType::CollectionAlreadyExists: return agi::fs::PathToString(event.path.filename()) + _(" already exists on destination.\n");
		case FontCollectorEventType::CollectionFailedCopy: return _("Failed to copy ") + agi::fs::PathToString(event.path) + "\n";
		case FontCollectorEventType::CollectionDoneAllCopied: return _("Done. All fonts copied.\n");
		case FontCollectorEventType::CollectionDoneSomeNotCopied: return _("Done. Some fonts could not be copied.\n");
		case FontCollectorEventType::CollectionNewline: return "\n";
	}
	return {};
}

}

FontCollectorDialog::FontCollectorDialog(std::shared_ptr<AssFile const> snapshot, agi::fs::path script_path,
										 std::function<void()> completed)
	: snapshot(std::move(snapshot)), script_path(std::move(script_path)), completed(std::move(completed)) {
	window = std::make_unique<CollectorWindow>();
	BindLocalization(*static_cast<CollectorWindow *>(window.get()));
	auto *layout = static_cast<CollectorWindow *>(window.get());
	modes = {layout->mode0, layout->mode1, layout->mode2, layout->mode3};
	matchers = {layout->matcher0, layout->matcher1};
	destination = layout->destination;
	destination_label = layout->destinationLabel;
	log = layout->log;
	mode = static_cast<FontCollectionMode>(std::clamp<std::int64_t>(OPT_GET("Tool/Fonts Collector/Action")->GetInt(), 0, 2));
	if (mode == FontCollectionMode::CopyToScriptFolder && this->script_path.empty())
		mode = FontCollectionMode::CheckFontsOnly;
	matcher = static_cast<FontCollectorMatcher>(std::clamp<std::int64_t>(OPT_GET("Tool/Fonts Collector/Matcher")->GetInt(), 0, 1));
	destination->SetText(Wide(OPT_GET("Path/Fonts Collector Destination")->GetString()));
	controls = {{"destination", destination}, {"destinationLabel", destination_label}, {"log", log}, {"start", layout->start}, {"close", layout->close}, {"browse", layout->browse}, {"help", layout->help}};
	for (std::size_t i = 0; i < modes.size(); ++i) {
		controls.emplace("mode" + std::to_string(i), modes[i]);
		modes[i]->SetAutoSelection(false);
		connections.Listen(modes[i]->Clicked, [this, i](auto *, auto&) {
			if (running || i == 3 || (i == 2 && this->script_path.empty()))
				return;
			mode = static_cast<FontCollectionMode>(i);
			OPT_SET("Tool/Fonts Collector/Action")->SetInt(static_cast<int>(i));
			Refresh(true);
		});
	}
	for (std::size_t i = 0; i < matchers.size(); ++i) {
		controls.emplace("matcher" + std::to_string(i), matchers[i]);
		matchers[i]->SetAutoSelection(false);
		connections.Listen(matchers[i]->Clicked, [this, i](auto *, auto&) {
			if (running)
				return;
			matcher = static_cast<FontCollectorMatcher>(i);
			OPT_SET("Tool/Fonts Collector/Matcher")->SetInt(static_cast<int>(i));
			Refresh();
		});
	}
	connections.Listen(layout->start->Clicked, [this](auto *, auto&) { Start(); });
	connections.Listen(layout->browse->Clicked, [this](auto *, auto&) { Browse(); });
	connections.Listen(layout->close->Clicked, [this](auto *, auto&) { if (!running) window->Close(); });
	connections.Listen(layout->help->Clicked, [](auto *, auto&) { ShellExecuteW(nullptr, L"open", L"https://aegisub.org/docs/latest/fonts_collector/", nullptr, nullptr, SW_SHOWNORMAL); });
	connections.Listen(window->WindowClosing, [this](auto *, GuiRequestEventArgs& args) { if (running && activation.IsActive()) args.cancel = true; });
	connections.Listen(window->GetBoundsComposition()->GetEventReceiver()->keyDown, [this](auto *, GuiKeyEventArgs& args) {
		if (args.ctrl || args.alt || args.shift || args.osSuper)
			return;
		if (args.code == VKEY::KEY_ESCAPE) {
			args.handled = true;
			if (!running)
				window->Close();
		}
		else if (args.code == VKEY::KEY_RETURN && !running) {
			args.handled = true;
			Start();
		}
	});
	Refresh(true);
	window->ForceCalculateSizeImmediately();
}
void FontCollectorDialog::Refresh(bool normalize) {
	auto *layout = static_cast<CollectorWindow *>(window.get());
	layout->SetRunning(running);
	layout->SetDestinationEnabled(!running && mode == FontCollectionMode::CopyToFolder);
	layout->SetStartEnabled(!running);
	for (std::size_t i = 0; i < modes.size(); ++i)
		modes[i]->SetSelected(static_cast<int>(mode) == static_cast<int>(i));
	modes[2]->SetEnabled(!running && !script_path.empty());
	modes[3]->SetEnabled(false);
	for (std::size_t i = 0; i < matchers.size(); ++i)
		matchers[i]->SetSelected(static_cast<int>(matcher) == static_cast<int>(i));
	destination_label->SetEnabled(!running && mode == FontCollectionMode::CopyToFolder);
	destination_label->SetText(mode == FontCollectionMode::CopyToFolder ? Tr("Choose the folder where fonts will be collected. It will be created if needed.") : Tr("N/A"));
	if (normalize && mode == FontCollectionMode::CopyToFolder) {
		auto text = Utf8(destination->GetText());
		if (text.ends_with(".zip"))
			destination->SetText(Wide(agi::fs::PathToString(agi::fs::PathFromString(text).parent_path())));
	}
}
void FontCollectorDialog::Browse() {
	if (running || mode != FontCollectionMode::CopyToFolder)
		return;
	try {
		auto files = CreateFileDialogService(*window, activation.GetLifetime());
		auto selected = files->RequestSelectDirectory({.title = _("Select folder to save fonts on"), .default_path = agi::fs::PathToString(Decode(Utf8(destination->GetText())))});
		if (!selected.empty())
			destination->SetText(Wide(Encode(selected)));
	}
	catch (agi::Exception const& error) {
		CreateNotificationSink(*window, activation.GetLifetime())->ShowError(_("Fonts Collector"), error.GetMessage());
	}
	catch (std::exception const& error) {
		CreateNotificationSink(*window, activation.GetLifetime())->ShowError(_("Fonts Collector"), error.what());
	}
}
void FontCollectorDialog::Start() {
	if (!open || running)
		return;
	agi::fs::path target;
	auto text = Utf8(destination->GetText());
	try {
		if (mode == FontCollectionMode::CopyToScriptFolder)
			target = script_path.parent_path();
		else if (mode == FontCollectionMode::CopyToFolder)
			target = Decode(text);
		if (mode != FontCollectionMode::CheckFontsOnly) {
			if (mode == FontCollectionMode::CopyToScriptFolder && target.empty())
				target = std::filesystem::current_path();
			if (target.empty())
				throw std::runtime_error(_("Invalid destination."));
			auto result = PrepareFontCollectionDestination(mode, target);
			if (result.invalid_destination || result.error != FontCollectionDestinationError::None)
				throw std::runtime_error(_("Could not create destination folder."));
		}
		if (mode == FontCollectionMode::CopyToFolder)
			OPT_SET("Path/Fonts Collector Destination")->SetString(!text.empty() && text.front() == '?' ? text : Encode(target));
	}
	catch (agi::Exception const& error) {
		CreateNotificationSink(*window, activation.GetLifetime())->ShowError(_("Fonts Collector"), error.GetMessage());
		return;
	}
	catch (std::exception const& error) {
		CreateNotificationSink(*window, activation.GetLifetime())->ShowError(_("Fonts Collector"), error.what());
		return;
	}
	messages.clear();
	log_text.clear();
	log->LoadTextAndClearUndoRedo({});
	running = true;
	EnableClose(*window, false);
	Refresh();
	auto lifetime = activation.GetLifetime();
	agi::dispatch::BackgroundExecutor().Post([this, lifetime, snapshot = snapshot, target, mode = mode, matcher = matcher] {
		std::string failure;
		try {
			FontCollectorEventSink events = [this, lifetime](FontCollectorEvent const& event) {
				if (lifetime.expired())
					throw agi::UserCancelException("Fonts Collector owner closed");
				agi::ui::MainAsyncIfAlive(lifetime, [this, event] { Append(event); });
			};
			CollectFonts(snapshot.get(), target, mode, events, nullptr, {}, matcher);
		}
		catch (agi::UserCancelException const&) {
			return;
		}
		catch (agi::Exception const& error) {
			failure = error.GetMessage();
		}
		catch (std::exception const& error) {
			failure = error.what();
		}
		catch (...) {
			failure = _("Unknown collection error.");
		}
		agi::ui::MainAsyncIfAlive(lifetime, [this, failure] {
			if (!failure.empty())
				Append(_("Collection failed: ") + failure + "\n", 2);
			running = false;
			EnableClose(*window, true);
			Refresh();
		});
	});
}
void FontCollectorDialog::Append(FontCollectorEvent const& event) { Append(FormatEvent(event), Severity(event.type)); }
void FontCollectorDialog::Append(std::string const& text, int severity) {
	messages.emplace_back(text, severity);
	log_text += text;
	log->LoadTextAndClearUndoRedo(Wide(log_text));
	TextPos start(0, 0);
	for (auto const& [message, color] : messages) {
		auto content = std::string_view(message);
		if (content.ends_with('\n'))
			content.remove_suffix(1);
		auto end = EndPosition(Wide(std::string(content)));
		end.column += end.row ? 0 : start.column;
		end.row += start.row;
		if (color && !content.empty()) {
			auto style = Ptr(new DocumentStyleProperties);
			style->color = color == 1 ? DarkPalette().status_success : color == 2 ? DarkPalette().status_error
																				  : DarkPalette().status_warning;
			log->EditStyle(start, end, style);
		}
		auto next = EndPosition(Wide(message));
		next.column += next.row ? 0 : start.column;
		next.row += start.row;
		start = next;
	}
	auto document = log->GetDocument();
	auto last = document->paragraphs.Count() - 1;
	log->EnsureTextPositionVisible(TextPos(last, document->paragraphs[last]->GetTextForCaret().Length()), true);
}
void FontCollectorDialog::Show(GuiWindow& parent) {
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
	controls.at("start")->SetFocused();
}
FontCollectorDialog::~FontCollectorDialog() {
	activation.Deactivate();
	completed = {};
	if (open) {
		auto *form = windows::GetWindowsForm(window->GetNativeWindow());
		SendMessageW(form->GetWindowHandle(), WM_CLOSE, 0, 0);
	}
	connections.DisconnectAll();
}
}
