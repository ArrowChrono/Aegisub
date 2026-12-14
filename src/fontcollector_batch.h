#pragma once

#include "font_collector_core.h"
#include <aegisub/fontcollector/fontcollector.h>

// Internal host policy. No ZIP mode, callbacks or result fields cross the SDK ABI.
struct FontArchiveRequest {
	agi::fs::path destination;
	FontCollectionArchiveFactory factory;
	bool strict;
	ArchiveResult result;
};

inline bool HasStrictFindings(AegisubFontCollectorSummary const& summary) {
	return summary.missing_style_count || summary.missing_font_count || summary.missing_glyph_font_count || summary.collection_failure_count;
}

int CollectFontBatch(AegisubFontCollectorSession *session, AegisubFontCollectorBatchItem *items, size_t count,
					 char *error, size_t error_size, FontArchiveRequest *archive);
