#include "font_check.h"

#include "font_collector_core.h"
#include "font_collector_unicode.h"

#include <libaegisub/background_runner.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>

#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace aegisub::gacui {
namespace {

void CheckCancellation(agi::ProgressSink& sink) {
	if (sink.IsCancelled())
		throw agi::UserCancelException("Font check cancelled");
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
			return "Font provider: " + event.message + "\n";
		case FontCollectorEventType::UpdatingFontCache:
			return "Updating font cache.\n";
		case FontCollectorEventType::FontCacheError:
			return "Font cache error: " + event.message + "\n";
		case FontCollectorEventType::ParsingFile:
			return "Parsing file.\n";
		case FontCollectorEventType::StyleMissing:
			return "Missing style: '" + event.style + "'" +
				   (event.lines.empty() ? "" : " on lines: " + FormatLines(event.lines)) + "\n";
		case FontCollectorEventType::SearchingForFontFiles:
			return "Searching for font files.\n";
		case FontCollectorEventType::FontMissing:
			return "Missing font: '" + event.face + "'\n";
		case FontCollectorEventType::FontFound:
			if (event.message == "memory")
				return "Found font: '" + event.face + "' in memory.\n";
			return "Found font: '" + event.face + "' at '" + agi::fs::PathToString(event.path) + "'" +
				   (event.message.empty() ? "" : " [" + event.message + "]") + "\n";
		case FontCollectorEventType::FakeBold:
			return "Synthetic bold required for '" + event.face + "'" +
				   (event.requested_weight ? " (requested weight " + std::to_string(event.requested_weight) + ")" : "") + "\n";
		case FontCollectorEventType::FakeItalic:
			return "Synthetic italic required for '" + event.face + "'\n";
		case FontCollectorEventType::MissingGlyphs:
			// Codepoints also identify whitespace and other invisible characters.
			return std::format("Missing glyphs in '{}': {}\n  {}\n  {}\n",
							   event.face, event.count, event.message, FormatCodepoints(event.message));
		case FontCollectorEventType::Usage: {
			std::string result;
			if (!event.styles.empty()) {
				result += "Used in styles:\n";
				for (auto const& style : event.styles) {
					result += "  - ";
					result += style;
					result += '\n';
				}
			}
			if (!event.lines.empty())
				result += "Used on lines: " + FormatLines(event.lines) + "\n";
			return result;
		}
		case FontCollectorEventType::SearchComplete:
			return "Search complete.\n";
		case FontCollectorEventType::AllFontsFound:
			return "All fonts found.\n";
		case FontCollectorEventType::FontsMissing:
			return "Fonts missing: " + std::to_string(event.count) + "\n";
		case FontCollectorEventType::FontsMissingGlyphs:
			return "Fonts with missing glyphs: " + std::to_string(event.count) + "\n";
		case FontCollectorEventType::CollectionCopyingFontsToFolder:
		case FontCollectorEventType::CollectionCopyingFontsToArchive:
		case FontCollectorEventType::CollectionFailedCreateDirectory:
		case FontCollectorEventType::CollectionFailedOpen:
		case FontCollectorEventType::CollectionCopied:
		case FontCollectorEventType::CollectionAlreadyExists:
		case FontCollectorEventType::CollectionFailedCopy:
		case FontCollectorEventType::CollectionDoneAllCopied:
		case FontCollectorEventType::CollectionDoneSomeNotCopied:
		case FontCollectorEventType::CollectionNewline:
			// GetFontPaths never performs file collection.
			return {};
	}
	return {};
}

}

void RunFontCheck(AssFile const& snapshot, agi::ProgressSink& sink) {
	CheckCancellation(sink);
	sink.SetTitle("Check fonts");
	sink.SetMessage("Checking the current subtitle snapshot (read-only).");
	sink.SetIndeterminate();
	FontCollectorEventSink events = [&sink](FontCollectorEvent const& event) {
		CheckCancellation(sink);
		auto message = FormatEvent(event);
		if (!message.empty())
			sink.Log(message);
	};
	// The session owns native font resources and its event sink for this run only.
	FontCollectorSession session(events, FontCollectorMatcher::Platform);
	session.GetFontPaths(&snapshot, events);
	CheckCancellation(sink);
	sink.SetMessage("Font check complete.");
}

}
