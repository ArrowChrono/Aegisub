#include "font_check.h"
#include "translation_service.h"

#include "font_collector_core.h"
#include "font_collector_unicode.h"

#include <libaegisub/background_runner.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/format.h>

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
			return agi::format(_("Font provider: %s\n").c_str(), event.message);
		case FontCollectorEventType::UpdatingFontCache:
			return _("Updating font cache.\n");
		case FontCollectorEventType::FontCacheError:
			return agi::format(_("Font cache error: %s\n").c_str(), event.message);
		case FontCollectorEventType::ParsingFile:
			return _("Parsing file.\n");
		case FontCollectorEventType::StyleMissing:
			return event.lines.empty() ? agi::format(_("Missing style: '%s'\n").c_str(), event.style)
									   : agi::format(_("Missing style: '%s' on lines: %s\n").c_str(), event.style, FormatLines(event.lines));
		case FontCollectorEventType::SearchingForFontFiles:
			return _("Searching for font files.\n");
		case FontCollectorEventType::FontMissing:
			return agi::format(_("Missing font: '%s'\n").c_str(), event.face);
		case FontCollectorEventType::FontFound:
			if (event.message == "memory")
				return agi::format(_("Found font: '%s' in memory.\n").c_str(), event.face);
			return agi::format(_("Found font: '%s' at '%s'%s\n").c_str(), event.face, agi::fs::PathToString(event.path),
							   event.message.empty() ? "" : " [" + event.message + "]");
		case FontCollectorEventType::FakeBold:
			return event.requested_weight ? agi::format(_("Synthetic bold required for '%s' (requested weight %d)\n").c_str(), event.face, event.requested_weight)
										  : agi::format(_("Synthetic bold required for '%s'\n").c_str(), event.face);
		case FontCollectorEventType::FakeItalic:
			return agi::format(_("Synthetic italic required for '%s'\n").c_str(), event.face);
		case FontCollectorEventType::MissingGlyphs:
			// Codepoints also identify whitespace and other invisible characters.
			return agi::format(_("Missing glyphs in '%s': %d\n  %s\n  %s\n").c_str(),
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
				result += agi::format(_("Used on lines: %s\n").c_str(), FormatLines(event.lines));
			return result;
		}
		case FontCollectorEventType::SearchComplete:
			return _("Search complete.\n");
		case FontCollectorEventType::AllFontsFound:
			return _("All fonts found.\n");
		case FontCollectorEventType::FontsMissing:
			return agi::format(_("Fonts missing: %d\n").c_str(), event.count);
		case FontCollectorEventType::FontsMissingGlyphs:
			return agi::format(_("Fonts with missing glyphs: %d\n").c_str(), event.count);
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
	sink.SetTitle(_("Check fonts"));
	sink.SetMessage(_("Checking the current subtitle snapshot (read-only)."));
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
	sink.SetMessage(_("Font check complete."));
}

}
