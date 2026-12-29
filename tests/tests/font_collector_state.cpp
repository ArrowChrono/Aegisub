#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_style.h"
#include "../../src/font_collector_core.h"
#include "../../src/font_collector/zip_archive_writer.h"
#include "../../src/font_file_lister.h"
#include "../../src/font_matching_libass.h"

#include <gtest/gtest.h>
#include <libaegisub/fs.h>
#include <libaegisub/io.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <wx/wfstream.h>
#include <wx/zipstrm.h>

#undef CreateDirectory

namespace {

class RecordingFontLister final : public IFontFileLister {
public:
	std::vector<aegisub::ass::AssFontRequest> requests;
	std::vector<std::vector<uint32_t>> character_requests;
	int legacy_calls = 0;
	bool return_noncanonical_bold = false;
	bool return_authoritative_noncanonical_bold = false;

	CollectionResult GetFontPaths(
		std::string const&,
		int,
		bool,
		std::vector<uint32_t> const&) override {
		++legacy_calls;
		return {};
	}

	CollectionResult GetFontPaths(
		aegisub::ass::AssFontRequest const& request,
		std::vector<uint32_t> const& characters) override {
		requests.push_back(request);
		character_requests.push_back(characters);
		CollectionResult result;
		result.requested_weight = request.effective_weight;
		result.backend_requested_weight = request.effective_weight;
		if (return_noncanonical_bold) {
			result.matched_weight = 600;
			result.matched_bold = true;
		}
		if (return_authoritative_noncanonical_bold) {
			result.matched_weight = 600;
			result.matched_bold = true;
			result.realized_status = FontVariantStatus::NonCanonical;
		}
		return result;
	}
};

class LegacyFontLister final : public IFontFileLister {
public:
	std::string family;
	int bold = 0;
	bool italic = false;

	CollectionResult GetFontPaths(
		std::string const& requested_family,
		int requested_bold,
		bool requested_italic,
		std::vector<uint32_t> const&) override {
		family = requested_family;
		bold = requested_bold;
		italic = requested_italic;
		return {};
	}
};

class RecordingFontListerProxy final : public IFontFileLister {
	IFontFileLister& inner;

	public:
	std::vector<std::vector<uint32_t>> character_requests;

	explicit RecordingFontListerProxy(IFontFileLister& inner) : inner(inner) {}

	FontFileListerMatchKey GetMatchKey(aegisub::ass::AssFontRequest const& request) const override {
		return inner.GetMatchKey(request);
	}
	CollectionResult GetFontPaths(std::string const& family, int bold, bool italic, std::vector<uint32_t> const& characters) override {
		return inner.GetFontPaths(family, bold, italic, characters);
	}
	CollectionResult GetFontPaths(aegisub::ass::AssFontRequest const& request, std::vector<uint32_t> const& characters) override {
		character_requests.push_back(characters);
		return inner.GetFontPaths(request, characters);
	}
};

class TestLibassProvider : public ILibassFontProvider {
public:
	std::vector<LibassFontFace> faces;

	TestLibassProvider() {
		LibassFontFace regular;
		regular.families.push_back("Example");
		regular.fullnames.push_back("Example Regular");
		regular.weight = 400;
		faces.push_back(std::move(regular));

		LibassFontFace bold;
		bold.families.push_back("Example");
		bold.fullnames.push_back("Example Bold");
		bold.weight = 700;
		bold.bold = true;
		faces.push_back(std::move(bold));
	}

	std::span<LibassFontFace const> GetLibassFaces() const override {
		return faces;
	}
	bool HasLibassGlyph(size_t, uint32_t) const override { return true; }
	std::vector<std::string> GetLibassSubstitutions(std::string_view) const override { return {}; }
	std::optional<std::string> GetLibassFallback(std::string_view, uint32_t) override { return std::nullopt; }
	std::string_view GetLibassProviderName() const override { return "test"; }
};

AssStyle *AddStyle(
	AssFile& file,
	std::string name,
	std::string family,
	bool bold,
	bool italic,
	int charset,
	double height) {
	auto *style = new AssStyle;
	style->name = std::move(name);
	style->font = std::move(family);
	style->bold = bold;
	style->italic = italic;
	style->encoding = charset;
	style->fontsize = height;
	style->UpdateData();
	file.Styles.push_back(*style);
	return style;
}

void AddLine(AssFile& file, std::string style, std::string text) {
	auto *line = new AssDialogue;
	line->Style = std::move(style);
	line->Text = std::move(text);
	file.Events.push_back(*line);
}

class FixedLister final : public IFontFileLister {
public:
	CollectionResult result;
	CollectionResult GetFontPaths(std::string const&, int, bool, std::vector<uint32_t> const&) override { return result; }
};

struct ExportDirectory {
	agi::fs::path path = agi::fs::UniquePath(std::filesystem::temp_directory_path() / "aegisub-font-export-%%%%%%%%");
	ExportDirectory() { agi::fs::CreateDirectory(path); }
	~ExportDirectory() { std::error_code error; std::filesystem::remove_all(path, error); }
};

using ArchiveEntries = std::map<std::string, std::string>;

std::string ReadBytes(agi::fs::path const& path) {
	auto input = agi::io::Open(path, true);
	return {std::istreambuf_iterator<char>(*input), {}};
}

class RecordingArchive final : public FontCollectionArchiveWriter {
	ArchiveEntries& entries;
	bool finish_ok;
public:
	std::function<void()> after_write;
	explicit RecordingArchive(ArchiveEntries& entries, bool finish_ok = true) : entries(entries), finish_ok(finish_ok) {}
	bool Finish() override { return finish_ok; }
	[[nodiscard]] bool IsOk() const override { return true; }
	bool AddFile(agi::fs::path const& source, agi::fs::path const& name) override {
		return entries.emplace(agi::fs::PathToString(name), ReadBytes(source)).second;
	}
	bool AddMemory(agi::fs::path const& name, std::span<char const> bytes) override {
		auto inserted = entries.emplace(agi::fs::PathToString(name), std::string(bytes.begin(), bytes.end())).second;
		if (after_write) after_write();
		return inserted;
	}
};

class FallbackMemoryProvider final : public TestLibassProvider {
public:
	std::array<std::string, 2> bytes{"b", "a"};
	FallbackMemoryProvider() {
		faces[1].families = {"主字体", "Main"};
		faces[1].fullnames = {"主字体粗体"};
		faces[1].english_family = "Main";
		faces[0].families = {"补字", "Fallback"};
		faces[0].fullnames = {"补字常规"};
		faces[0].english_family = "Fallback";
	}
	[[nodiscard]] bool HasLibassGlyph(size_t index, uint32_t cp) const override { return cp == (index ? 'A' : 'B'); }
	std::optional<std::string> GetLibassFallback(std::string_view, uint32_t) override { return "补字"; }
	[[nodiscard]] std::shared_ptr<std::vector<char> const> GetLibassFontData(size_t index) const override {
		return std::make_shared<std::vector<char> const>(bytes[index].begin(), bytes[index].end());
	}
};

} // namespace

TEST(font_collector_state, english_filenames_use_each_selected_face_without_rematching) {
	AssFile file;
	AddStyle(file, "Default", "主字体", true, false, 1, 20.0);
	AddLine(file, "Default", "AB");
	FontCollectorEventSink sink;
	LibassFontFileLister backend(sink, std::make_unique<FallbackMemoryProvider>());
	auto proxy = std::make_unique<RecordingFontListerProxy>(backend);
	auto& calls = proxy->character_requests;
	FontCollectorSession session(FontCollectorMatcher::Libass, std::move(proxy));
	for (bool english : {false, true}) {
		ArchiveEntries entries;
		calls.clear();
		CollectFonts(session, &file, std::filesystem::temp_directory_path() / "fonts.zip", FontCollectionMode::CopyToZip,
			sink, nullptr, [&](auto const&) { return std::make_unique<RecordingArchive>(entries); }, english);
		EXPECT_EQ((std::vector<std::vector<uint32_t>>{{'A', 'B'}}), calls);
		ArchiveEntries expected = english ? ArchiveEntries{{"Main Bold.ttf", "a"}, {"Fallback.ttf", "b"}}
		                                  : ArchiveEntries{{"主字体粗体.ttf", "a"}, {"补字常规.ttf", "b"}};
		EXPECT_EQ(expected, entries);
	}
}

TEST(font_collector_state, device_names_are_escaped_only_for_generated_english_names) {
	AssFile file;
	AddStyle(file, "Default", "Family", false, false, 1, 20.0);
	AddLine(file, "Default", "A");
	auto lister = std::make_unique<FixedLister>();
	auto named = std::make_shared<std::vector<char> const>(1, 'a');
	auto unnamed = std::make_shared<std::vector<char> const>(1, 'b');
	lister->result.memory_fonts = {{.facename = "NUL", .data = named}, {.facename = "LPT1", .data = unnamed}};
	lister->result.source_names.push_back({.source = named, .family = "CON"});
	FontCollectorSession session(FontCollectorMatcher::Platform, std::move(lister));
	for (bool english : {false, true}) {
		ArchiveEntries entries;
		CollectFonts(session, &file, std::filesystem::temp_directory_path() / "fonts.zip", FontCollectionMode::CopyToZip,
			{}, nullptr, [&](auto const&) { return std::make_unique<RecordingArchive>(entries); }, english);
		ArchiveEntries expected{{english ? "_CON.ttf" : "NUL.ttf", "a"}, {"LPT1.ttf", "b"}};
		EXPECT_EQ(expected, entries);
	}
}

TEST(font_collector_state, prefers_us_english_then_other_english_family_records) {
	PreferredFontName name("en-US");
	name.Consider("Local", "zh-CN");
	name.Consider("No language", "");
	EXPECT_TRUE(name.Get().empty());
	name.Consider("British", "EN-gb");
	EXPECT_EQ("British", name.Get());
	name.Consider("US family", "en_US");
	name.Consider("Other English", "en");
	EXPECT_EQ("US family", name.Get());
}

#ifdef _WIN32
TEST(font_collector_state, directwrite_name_filter_keeps_variants_and_alias_candidates) {
	auto fixtures = std::filesystem::path(AEGISUB_PROJECT_SOURCE_DIR) / "tests/fixtures/gdi-fonts";
	FontProviderOptions options;
	options.include_system_fonts = false;
	for (auto const *file : {"regular.ttf", "bold.ttf"}) {
		options.additional_font_files.push_back(agi::fs::PathToString(fixtures / file));
	}
	FontCollectorEventSink sink = [](FontCollectorEvent const& event) { ADD_FAILURE() << event.message; };
	auto family = CreateDWriteLibassFontProvider(sink, options, "aegisub gdi variant fixture");
	ASSERT_EQ(2U, family->GetLibassFaces().size());
	for (auto const *name : {"Aegisub GDI Variant Fixture Bold", "AegisubGdiVariantFixture-Bold"}) {
		auto catalog = CreateDWriteLibassFontProvider(sink, options, name);
		auto faces = catalog->GetLibassFaces();
		ASSERT_EQ(1U, faces.size()) << name;
		EXPECT_EQ(700, faces.front().weight);
		EXPECT_TRUE(catalog->HasLibassGlyph(0, 'A'));
	}
}
#endif

#if defined(_WIN32) || !defined(__APPLE__) || defined(AEGISUB_FONTCOLLECTOR_ENABLE_FONTCONFIG)
TEST(font_collector_state, english_filenames_preserve_all_four_fixture_faces_and_bytes) {
	ExportDirectory temp;
	auto fixtures = std::filesystem::path(AEGISUB_PROJECT_SOURCE_DIR) / "tests/fixtures/gdi-fonts";
	std::string const family = "Aegisub GDI Variant Fixture";
	AssFile file;
	FontProviderOptions options;
	options.include_system_fonts = false;
	ArchiveEntries expected;
	struct Variant { char const *file; char const *suffix; bool bold, italic; };
	for (auto const& variant : std::array{
		Variant{.file = "regular.ttf", .suffix = "", .bold = false, .italic = false},
		Variant{.file = "bold.ttf", .suffix = " Bold", .bold = true, .italic = false},
		Variant{.file = "italic.ttf", .suffix = " Italic", .bold = false, .italic = true},
		Variant{.file = "bold-italic.ttf", .suffix = " Bold Italic", .bold = true, .italic = true}}) {
		auto source = fixtures / variant.file;
		options.additional_font_files.push_back(agi::fs::PathToString(source));
		AddStyle(file, variant.file, family, variant.bold, variant.italic, 1, 20.0);
		AddLine(file, variant.file, "A");
		expected.emplace(family + variant.suffix + ".ttf", ReadBytes(source));
	}
	FontCollectorSession session({}, FontCollectorMatcher::Libass, options);
	ArchiveEntries archive;
	CollectFonts(session, &file, temp.path / "fonts.zip", FontCollectionMode::CopyToZip, {}, nullptr,
		[&](auto const&) { return std::make_unique<RecordingArchive>(archive); }, true);
	EXPECT_EQ(expected, archive);
	CollectFonts(session, &file, temp.path, FontCollectionMode::CopyToFolder, {}, nullptr, {}, true);
	ArchiveEntries copied;
	for (auto const& item : std::filesystem::directory_iterator(temp.path))
		copied.emplace(agi::fs::PathToString(item.path().filename()), ReadBytes(item.path()));
	EXPECT_EQ(expected, copied);

	// A synthetic bold request still exports the intrinsic regular file.
	AssFile synthetic;
	AddStyle(synthetic, "Default", family, true, false, 1, 20.0);
	AddLine(synthetic, "Default", "A");
	options.additional_font_files.resize(1);
	FontCollectorSession regular_only({}, FontCollectorMatcher::Libass, options);
	archive.clear();
	CollectFonts(regular_only, &synthetic, temp.path / "fonts.zip", FontCollectionMode::CopyToZip, {}, nullptr,
		[&](auto const&) { return std::make_unique<RecordingArchive>(archive); }, true);
	EXPECT_EQ((ArchiveEntries{{family + ".ttf", ReadBytes(fixtures / "regular.ttf")}}), archive);
}
#endif

#ifndef __APPLE__
TEST(font_collector_state, english_filenames_keep_typographic_weight_and_width) {
	FontProviderOptions options;
	options.include_system_fonts = false;
	ExportDirectory temp;
	AssFile file;
	ArchiveEntries expected;
	auto dir = std::filesystem::path(AEGISUB_PROJECT_SOURCE_DIR) / "tests/fixtures/font-collector-variants";
	for (auto const& [filename, style] : std::array<std::pair<char const *, char const *>, 3>{{
		{"semibold.ttf", "Semibold"}, {"condensed.ttf", "Condensed"}, {"condensed-bold.ttf", "Condensed Bold"}}}) {
		auto path = dir / filename;
		options.additional_font_files.push_back(agi::fs::PathToString(path));
		auto family = std::string("Aegisub Export ") + (std::string_view(style) == "Semibold" ? "Semibold" : "Condensed");
		AddStyle(file, filename, family, std::string_view(style).ends_with("Bold"), false, 1, 20.0);
		AddLine(file, filename, "A");
		expected.emplace(std::string("Aegisub Export ") + style + ".ttf", ReadBytes(path));
	}
	auto check = [&](FontCollectorSession& session) {
		ArchiveEntries entries;
		CollectFonts(session, &file, temp.path / "fonts.zip", FontCollectionMode::CopyToZip, {}, nullptr,
			[&](auto const&) { return std::make_unique<RecordingArchive>(entries); }, true);
		EXPECT_EQ(expected, entries);
	};
	FontCollectorSession libass({}, FontCollectorMatcher::Libass, options);
	check(libass);
#ifndef _WIN32
	FontCollectorEventSink sink;
	FontCollectorSession platform(FontCollectorMatcher::Platform, std::make_unique<FontConfigFontFileLister>(sink, false, options));
	check(platform);
#endif
}
#endif

TEST(font_collector_state, english_filenames_aggregate_only_selected_collection_members) {
	ExportDirectory temp;
	auto collection = temp.path / "original.ttc";
	agi::io::OpenOutputFileStream(collection, std::ios::binary) << "ttcf-data";
	AssFile file;
	AddStyle(file, "Default", "主字体", true, false, 1, 20.0);
	AddLine(file, "Default", "AB");
	FontCollectorEventSink sink;
	for (bool memory : {false, true}) {
		for (auto const& fallback_family : {"Example Condensed", "Another", ""}) {
			auto provider = std::make_unique<FallbackMemoryProvider>();
			provider->faces[1].english_family = "Example Condensed";
			provider->faces[0].english_family = fallback_family;
			for (auto& face : provider->faces)
				if (!memory) face.path = agi::fs::PathToString(collection);
			provider->bytes.fill("ttcf-data");
			auto lister = std::make_unique<LibassFontFileLister>(sink, std::move(provider));
			FontCollectorSession session(FontCollectorMatcher::Libass, std::move(lister));
			ArchiveEntries archive;
			CollectFonts(session, &file, temp.path / "fonts.zip", FontCollectionMode::CopyToZip, {}, nullptr,
				[&](auto const&) { return std::make_unique<RecordingArchive>(archive); }, true);
			auto expected = std::string_view(fallback_family) == "Example Condensed" ? "Example Condensed.ttc"
			              : memory ? "主字体粗体.ttc" : "original.ttc";
			EXPECT_EQ((ArchiveEntries{{expected, "ttcf-data"}}), archive);
		}
	}
}

TEST(font_collector_state, english_filenames_handle_existing_names_content_collisions_and_repeats) {

	ExportDirectory temp;
	AssFile file;
	AddStyle(file, "Default", "Some Alias", false, false, 1, 20.0);
	AddLine(file, "Default", "A");
	auto lister = std::make_unique<FixedLister>();
	auto& result = lister->result;
	auto add_file = [&](char const *filename, char const *data, char const *family) {
		auto path = temp.path / filename;
		agi::io::OpenOutputFileStream(path, std::ios::binary) << data;
		result.paths.push_back(path);
		result.source_names.push_back({.source = path, .family = family, .style = "Bold"});
	};
	add_file("source-1.ttf", "first", "Case Bold");
	add_file("source-2.ttf", "second", "case bold");
	add_file("unchanged.otf", "original", "");
	for (std::string bytes : {"first", "third"}) {
		auto data = std::make_shared<std::vector<char> const>(bytes.begin(), bytes.end());
		result.memory_fonts.push_back({.facename = "Memory", .data = data});
		result.source_names.push_back({.source = data, .family = "Case", .style = "Bold"});
	}
	FontCollectorSession session(FontCollectorMatcher::Platform, std::move(lister));
	ArchiveEntries archive;
	CollectFonts(session, &file, temp.path / "fonts.zip", FontCollectionMode::CopyToZip, {}, nullptr,
		[&](auto const&) { return std::make_unique<RecordingArchive>(archive); }, true);
	ArchiveEntries expected{{"Case Bold.ttf", "first"}, {"case bold-2.ttf", "second"}, {"Case Bold-3.ttf", "third"}, {"unchanged.otf", "original"}};
	EXPECT_EQ(expected, archive);
	auto folder = temp.path / "100% collected";
	agi::fs::CreateDirectory(folder);
	agi::io::OpenOutputFileStream(folder / "CASE BOLD.ttf", std::ios::binary) << "first";
	expected.erase("Case Bold.ttf");
	expected.emplace("CASE BOLD.ttf", "first");
	for (int run = 0; run < 2; ++run) {
		std::vector<std::string> copied, skipped;
		CollectFonts(session, &file, folder, FontCollectionMode::CopyToScriptFolder, [&](auto const& event) {
			if (event.type == FontCollectorEventType::CollectionCopied) copied.push_back(agi::fs::PathToString(event.path.filename()));
			if (event.type == FontCollectorEventType::CollectionAlreadyExists) skipped.push_back(agi::fs::PathToString(event.path.filename()));
		}, nullptr, {}, true);
		EXPECT_EQ(run ? 0u : 3u, copied.size());
		EXPECT_EQ(2, std::ranges::count(skipped, "CASE BOLD.ttf"));
		ArchiveEntries contents;
		for (auto const& entry : std::filesystem::directory_iterator(folder))
			contents.emplace(agi::fs::PathToString(entry.path().filename()), ReadBytes(entry.path()));
		EXPECT_EQ(expected, contents);
	}
}

TEST(font_collector_state, archive_collisions_compare_the_bytes_already_written) {
	ExportDirectory temp;
	AssFile file;
	AddStyle(file, "Default", "Family", false, false, 1, 20.0);
	AddLine(file, "Default", "A");
	auto lister = std::make_unique<FixedLister>();
	auto first = temp.path / "a.ttf";
	auto second = temp.path / "b.ttf";
	agi::io::OpenOutputFileStream(first) << "old";
	agi::io::OpenOutputFileStream(second) << "new";
	lister->result.paths = {first, second};
	for (auto const& path : lister->result.paths)
		lister->result.source_names.push_back({.source = path, .family = "Family"});
	FontCollectorSession session(FontCollectorMatcher::Platform, std::move(lister));
	ArchiveEntries entries;
	CollectFonts(session, &file, temp.path / "fonts.zip", FontCollectionMode::CopyToZip, {}, nullptr, [&](auto const&) {
		auto writer = std::make_unique<RecordingArchive>(entries);
		writer->after_write = [&] { agi::io::OpenOutputFileStream(first) << "new"; };
		return writer;
	}, true);
	EXPECT_EQ("new", ReadBytes(first));
	EXPECT_EQ((ArchiveEntries{{"Family.ttf", "old"}, {"Family-2.ttf", "new"}}), entries);
}

TEST(font_collector_state, zip_only_replaces_existing_output_after_all_entries_succeed) {
	ExportDirectory temp;
	AssFile file;
	AddStyle(file, "Default", "Family", false, false, 1, 20.0);
	AddLine(file, "Default", "A");
	auto lister = std::make_unique<FixedLister>();
	auto first = temp.path / "a.ttf";
	auto second = temp.path / "b.ttf";
	auto archive = temp.path / "fonts.zip";
	agi::io::OpenOutputFileStream(first) << "AAA";
	agi::io::OpenOutputFileStream(second) << "BBB";
	agi::io::OpenOutputFileStream(archive) << "original";
	lister->result.paths = {first, second};
	FontCollectorSession session(FontCollectorMatcher::Platform, std::move(lister));
	auto factory = [](auto const& path) { return OpenFontArchive(path); };
	CollectFonts(session, &file, archive, FontCollectionMode::CopyToZip, [&](auto const& event) {
		if (event.type == FontCollectorEventType::CollectionCopyingFontsToArchive)
			std::filesystem::remove(second);
	}, nullptr, factory);
	EXPECT_EQ("original", ReadBytes(archive));
	EXPECT_EQ(2, std::distance(std::filesystem::directory_iterator(temp.path), std::filesystem::directory_iterator{}));
	agi::io::OpenOutputFileStream(second) << "BBB";
	CollectFonts(session, &file, archive, FontCollectionMode::CopyToZip, {}, nullptr, factory);
	wxFFileInputStream input(archive.wstring());
	wxZipInputStream zip(input);
	ArchiveEntries entries;
	while (auto entry = std::unique_ptr<wxZipEntry>(zip.GetNextEntry())) {
		std::string data(3, ' ');
		ASSERT_EQ(data.size(), zip.Read(data.data(), data.size()).LastRead());
		entries.emplace(entry->GetName().ToStdString(), data);
	}
	EXPECT_EQ((ArchiveEntries{{"a.ttf", "AAA"}, {"b.ttf", "BBB"}}), entries);
}

TEST(font_collector_state, batch_zip_preserves_input_ownership_and_conflicting_bytes) {
	ExportDirectory temp;
	auto original = temp.path / "font.ttf";
	auto conflict = temp.path / "other" / "font.ttf";
	agi::fs::CreateDirectory(conflict.parent_path());
	agi::io::OpenOutputFileStream(original) << "one";
	agi::io::OpenOutputFileStream(conflict) << "two";
	std::array<FontCollectionBatchSource, 3> inputs;
	std::array<std::vector<agi::fs::path>, 3> paths{{{original}, {conflict}, {original}}};
	std::vector<std::pair<size_t, FontCollectorEventType>> successes;
	for (size_t i = 0; i < inputs.size(); ++i) {
		inputs[i].font_event_sink = [&, i](auto const& event) {
			if (event.type == FontCollectorEventType::CollectionCopied || event.type == FontCollectorEventType::CollectionAlreadyExists)
				successes.emplace_back(i, event.type);
		};
	}
	ArchiveEntries entries;
	auto factory = [&](auto const&) { return std::make_unique<RecordingArchive>(entries); };
	EXPECT_EQ(ArchiveStatus::InvalidDestination, PublishFontArchive(inputs, paths, conflict, factory).status);
	EXPECT_TRUE(entries.empty());
	EXPECT_EQ(ArchiveStatus::Published, PublishFontArchive(inputs, paths, temp.path / "fonts.zip", factory).status);
	EXPECT_EQ((ArchiveEntries{{"font.ttf", "one"}, {"font-2.ttf", "two"}}), entries);
	EXPECT_EQ((decltype(successes){{0, FontCollectorEventType::CollectionCopied}, {1, FontCollectorEventType::CollectionCopied},
	                               {2, FontCollectorEventType::CollectionAlreadyExists}}), successes);
}

TEST(font_collector_state, cancellation_before_finish_preserves_old_archive) {
	ExportDirectory temp;
	auto archive = temp.path / "fonts.zip";
	agi::io::OpenOutputFileStream(archive) << "original";
	std::stop_source cancel;
	{
		auto writer = OpenFontArchive(archive, cancel.get_token());
		ASSERT_TRUE(writer->AddMemory("font.ttf", std::string_view("partial")));
		cancel.request_stop();
		EXPECT_FALSE(writer->AddMemory("second.ttf", std::string_view("more")));
		EXPECT_FALSE(writer->Finish());
	}
	EXPECT_EQ("original", ReadBytes(archive));
	EXPECT_EQ(1, std::distance(std::filesystem::directory_iterator(temp.path), std::filesystem::directory_iterator{}));
}

TEST(font_collector_state, abort_after_missing_source_does_not_report_a_second_failure) {
	ExportDirectory temp;
	auto writer = OpenFontArchive(temp.path / "fonts.zip");
	EXPECT_THROW(writer->AddFile(temp.path / "missing.ttf", "font.ttf"), std::runtime_error);
	::testing::internal::CaptureStderr();
	writer.reset();
	EXPECT_EQ("", ::testing::internal::GetCapturedStderr());
	EXPECT_TRUE(std::filesystem::is_empty(temp.path));
}

TEST(font_collector_state, abandoned_zip_discards_staged_entries) {
	ExportDirectory temp;
	auto archive = temp.path / "fonts.zip";
	agi::io::OpenOutputFileStream(archive) << "original";
	{
		auto writer = OpenFontArchive(archive);
		ASSERT_TRUE(writer->IsOk());
		ASSERT_TRUE(writer->AddMemory("font.ttf", std::string_view("partial")));
	}
	EXPECT_EQ("original", ReadBytes(archive));
	EXPECT_EQ(1, std::distance(std::filesystem::directory_iterator(temp.path), std::filesystem::directory_iterator{}));
}

#ifdef _WIN32
TEST(font_collector_state, locked_zip_rejects_publication_and_discards_staging) {
	ExportDirectory temp;
	auto archive = temp.path / "fonts.zip";
	agi::io::OpenOutputFileStream(archive) << "original";
	{
		auto lock = CreateFileW(archive.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
		ASSERT_NE(INVALID_HANDLE_VALUE, lock);
		auto close = agi::make_scope_exit([&] { CloseHandle(lock); });
		auto writer = OpenFontArchive(archive);
		ASSERT_TRUE(writer->IsOk());
		ASSERT_TRUE(writer->AddMemory("font.ttf", std::string_view("replacement")));
		EXPECT_THROW(writer->Finish(), agi::fs::FileSystemError);
	}
	EXPECT_EQ("original", ReadBytes(archive));
	EXPECT_EQ(1, std::distance(std::filesystem::directory_iterator(temp.path), std::filesystem::directory_iterator{}));
}
#endif

TEST(font_collector_state, archive_finish_failure_prevents_success) {
	ExportDirectory temp;
	AssFile file;
	AddStyle(file, "Default", "Family", false, false, 1, 20.0);
	AddLine(file, "Default", "A");
	auto lister = std::make_unique<FixedLister>();
	auto source = temp.path / "source.ttf";
	agi::io::OpenOutputFileStream(source) << "font";
	lister->result.paths = {source};
	FontCollectorSession session(FontCollectorMatcher::Platform, std::move(lister));
	ArchiveEntries entries;
	std::vector<FontCollectorEventType> events;
	CollectFonts(session, &file, temp.path / "fonts.zip", FontCollectionMode::CopyToZip,
		[&](auto const& event) { events.push_back(event.type); }, nullptr,
		[&](auto const&) { return std::make_unique<RecordingArchive>(entries, false); });
	EXPECT_EQ((ArchiveEntries{{"source.ttf", "font"}}), entries);
	EXPECT_EQ(0, std::ranges::count(events, FontCollectorEventType::CollectionDoneAllCopied));
	EXPECT_EQ(1, std::ranges::count(events, FontCollectorEventType::CollectionDoneSomeNotCopied));
	EXPECT_EQ(1, std::ranges::count(events, FontCollectorEventType::CollectionFailedCopy));
	EXPECT_EQ(0, std::ranges::count(events, FontCollectorEventType::CollectionCopied));
}

TEST(font_collector_state, original_names_preserve_distinct_bytes_in_folders_and_archives) {
	ExportDirectory temp;
	AssFile file;
	AddStyle(file, "Default", "Family", false, false, 1, 20.0);
	AddLine(file, "Default", "A");
	auto lister = std::make_unique<FixedLister>();
	// The first difference follows a full streaming read.
	std::string prefix(64 * 1024, 'x');
	for (auto name : {"first", "second", "duplicate"}) {
		auto path = temp.path / name / "test.ttf";
		agi::fs::CreateDirectory(path.parent_path());
		agi::io::OpenOutputFileStream(path) << prefix << (std::string_view(name) == "second" ? "BBB" : "AAA");
		lister->result.paths.push_back(path);
	}
	FontCollectorSession session(FontCollectorMatcher::Platform, std::move(lister));
	ArchiveEntries expected{{"test.ttf", prefix + "AAA"}, {"test-2.ttf", prefix + "BBB"}};
	ArchiveEntries entries;
	CollectFonts(session, &file, temp.path / "fonts.zip", FontCollectionMode::CopyToZip, {}, nullptr,
		[&](auto const&) { return std::make_unique<RecordingArchive>(entries); });
	EXPECT_EQ(expected, entries);
	auto folder = temp.path / "out";
	for (int run = 0; run < 2; ++run) {
		CollectFonts(session, &file, folder, FontCollectionMode::CopyToFolder, {});
		entries.clear();
		for (auto const& entry : std::filesystem::directory_iterator(folder))
			entries.emplace(agi::fs::PathToString(entry.path().filename()), ReadBytes(entry.path()));
		EXPECT_EQ(expected, entries);
	}
}

TEST(font_collector_state, invalid_source_cannot_publish_a_successful_empty_copy) {
	ExportDirectory temp;
	auto parent = temp.path / "ordinary-file";
	agi::io::OpenOutputFileStream(parent) << "not a directory";
	AssFile file;
	AddStyle(file, "Default", "Family", false, false, 1, 20.0);
	AddLine(file, "Default", "A");
	auto lister = std::make_unique<FixedLister>();
	lister->result.paths.push_back(parent / "missing.ttf");
	FontCollectorSession session(FontCollectorMatcher::Platform, std::move(lister));
	auto folder = temp.path / "out";
	for (bool english : {false, true}) {
		int failures = 0;
		CollectFonts(session, &file, folder, FontCollectionMode::CopyToFolder, [&](auto const& event) {
			if (event.type == FontCollectorEventType::CollectionFailedCopy) ++failures;
		}, nullptr, {}, english);
		EXPECT_EQ(1, failures);
		EXPECT_TRUE(std::filesystem::is_empty(folder));
	}
}

TEST(font_collector_state, directory_collisions_include_interleaved_collectors) {
	ExportDirectory temp;
	AssFile file;
	AddStyle(file, "Default", "Family", false, false, 1, 20.0);
	AddLine(file, "Default", "A");
	auto add = [&](FixedLister& lister, std::string name, char byte) {
		auto data = std::make_shared<std::vector<char> const>(1, byte);
		lister.result.memory_fonts.push_back({.facename = name, .data = data});
		lister.result.source_names.push_back({.source = data, .family = std::move(name)});
	};
	auto first = std::make_unique<FixedLister>();
	add(*first, "Prelude", 'p');
	add(*first, "Case", 'a');
	auto other = std::make_unique<FixedLister>();
	add(*other, "case", 'b');
	FontCollectorSession outer(FontCollectorMatcher::Platform, std::move(first));
	FontCollectorSession nested(FontCollectorMatcher::Platform, std::move(other));
	CollectFonts(outer, &file, temp.path, FontCollectionMode::CopyToFolder, [&](auto const& event) {
		if (event.type == FontCollectorEventType::CollectionCopied && event.path.filename() == "Prelude.ttf")
			CollectFonts(nested, &file, temp.path, FontCollectionMode::CopyToFolder, {}, nullptr, {}, true);
	}, nullptr, {}, true);
	ArchiveEntries entries;
	for (auto const& item : std::filesystem::directory_iterator(temp.path))
		entries.emplace(agi::fs::PathToString(item.path().filename()), ReadBytes(item.path()));
	EXPECT_EQ((ArchiveEntries{{"Prelude.ttf", "p"}, {"case.ttf", "b"}, {"Case-2.ttf", "a"}}), entries);
}

#ifdef _WIN32
TEST(font_collector_state, locked_destination_leaves_a_free_suffix_available) {
	ExportDirectory temp;
	AssFile file;
	AddStyle(file, "Default", "Family", false, false, 1, 20.0);
	AddLine(file, "Default", "A");
	auto lister = std::make_unique<FixedLister>();
	auto data = std::make_shared<std::vector<char> const>(3, 'x');
	lister->result.memory_fonts.push_back({.facename = "Chosen", .data = data});
	lister->result.source_names.push_back({.source = data, .family = "Chosen"});
	FontCollectorSession session(FontCollectorMatcher::Platform, std::move(lister));
	for (bool english : {false, true}) {
		auto folder = temp.path / (english ? "english" : "original");
		agi::fs::CreateDirectory(folder);
		auto occupied = folder / "Chosen.ttf";
		agi::io::OpenOutputFileStream(occupied) << "locked";
		auto lock = CreateFileW(occupied.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
		ASSERT_NE(INVALID_HANDLE_VALUE, lock);
		auto close = agi::make_scope_exit([&] { CloseHandle(lock); });
		CollectFonts(session, &file, folder, FontCollectionMode::CopyToFolder, {}, nullptr, {}, english);
		ASSERT_TRUE(agi::fs::FileExists(folder / "Chosen-2.ttf"));
		EXPECT_EQ("xxx", ReadBytes(folder / "Chosen-2.ttf"));
	}
}
#endif

TEST(font_collector_state, parenthesized_values_keep_raw_provenance_and_effective_font) {
	AssFile file;
	AddStyle(file, "Default", "Event Family", false, false, 128, 42.0);
	AddLine(file, "Default", R"({\b0(1)\i0(1)\fs25(50)}A)");
	RecordingFontLister lister;
	FontCollector collector(FontCollectorEventSink{}, lister);
	FontCollectorDetails details;
	collector.GetFontPaths(&file, &details);
	ASSERT_EQ(1U, lister.requests.size());
	auto const& request = lister.requests.front();
	EXPECT_EQ("0(1)", request.raw_bold_tag);
	EXPECT_EQ("0(1)", request.raw_italic_tag);
	EXPECT_EQ("25(50)", request.raw_height_tag);
	EXPECT_EQ(700, request.effective_weight);
	EXPECT_EQ(1, aegisub::ass::LegacyAssBoldArgument(request));
	EXPECT_TRUE(request.italic);
	EXPECT_EQ(50., request.height);
}

TEST(font_collector_state, relative_size_uses_the_effective_slot_without_replacing_its_source) {
	AssFile file;
	AddStyle(file, "Default", "Event Family", false, false, 128, 42.0);
	AddLine(file, "Default", R"({\fs50\fs25(+2)}A)");
	RecordingFontLister lister;
	FontCollector collector(FontCollectorEventSink{}, lister);
	FontCollectorDetails details;
	collector.GetFontPaths(&file, &details);
	ASSERT_EQ(1U, lister.requests.size());
	EXPECT_EQ("25(+2)", lister.requests.front().raw_height_tag);
	EXPECT_DOUBLE_EQ(60, lister.requests.front().height);
}

TEST(font_collector_state, charset_recovery_keeps_the_authored_request) {
	AssFile file;
	AddStyle(file, "Default", "Event Family", false, false, 1, 42.0);
	std::string const text = R"({\fe(,128)note}A)";
	AddLine(file, "Default", text);
	RecordingFontLister lister;
	FontCollector collector(FontCollectorEventSink{}, lister);
	FontCollectorDetails details;
	collector.GetFontPaths(&file, &details);
	ASSERT_EQ(1U, lister.requests.size());
	EXPECT_EQ(128, lister.requests.front().charset);
	EXPECT_EQ("(,128)note", lister.requests.front().raw_charset_tag);
	EXPECT_EQ(text, file.Events.front().Text.get());
}

TEST(font_collector_state, command_padding_resets_explicit_fonts_without_changing_source_bytes) {
	AssFile file;
	AddStyle(file, "Default", "Event Family", false, false, 128, 42.0);
	AddStyle(file, "Alt", "Alt Family", false, false, 204, 24.0);
	std::string text = R"({\fnOther\ rAlt }A{\ r}B)";
	AddLine(file, "Default", text);
	RecordingFontLister lister;
	FontCollector collector(FontCollectorEventSink{}, lister);
	FontCollectorDetails details;
	collector.GetFontPaths(&file, &details);
	ASSERT_EQ(2U, lister.requests.size());
	for (size_t i = 0; i < lister.requests.size(); ++i) {
		auto const& request = lister.requests[i];
		EXPECT_FALSE(request.has_explicit_family);
		ASSERT_EQ(1U, lister.character_requests.at(i).size());
		auto ch = lister.character_requests.at(i).front();
		EXPECT_TRUE(ch == 'A' || ch == 'B');
		EXPECT_EQ(ch == 'A' ? "Alt Family" : "Event Family", request.family);
		EXPECT_EQ(ch == 'A' ? 204 : 128, request.charset);
	}
	EXPECT_EQ(text, file.Events.front().Text.get());
}
TEST(font_collector_state, rich_request_preserves_vsfilter_state_and_event_baseline) {
	AssFile file;
	AddStyle(file, "Default", "Event Family", true, true, 128, 42.0);
	AddStyle(file, "Reset", "Reset Family", false, false, 204, 24.0);
	AddLine(file, "Default",
		"{\\rReset\\b600\\i0\\fe-1\\fs30}A"
		"{\\t(0,100,\\b2\\i2\\fe)}B");

	RecordingFontLister lister;
	FontCollectorDetails details;
	FontCollector collector(FontCollectorEventSink{}, lister);
	collector.GetFontPaths(&file, &details);

	EXPECT_EQ(0, lister.legacy_calls);
	ASSERT_EQ(2u, lister.requests.size());

	auto first = std::find_if(lister.requests.begin(), lister.requests.end(),
		[](auto const& request) { return request.raw_bold_tag == "600"; });
	ASSERT_NE(lister.requests.end(), first);
	EXPECT_EQ("Reset Family", first->family);
	EXPECT_EQ(600, first->effective_weight);
	EXPECT_FALSE(first->italic);
	EXPECT_EQ(1, first->charset);
	EXPECT_DOUBLE_EQ(30.0, first->height);
	EXPECT_TRUE(first->has_explicit_bold);
	EXPECT_TRUE(first->has_explicit_italic);
	EXPECT_TRUE(first->has_explicit_charset);

	auto transformed = std::find_if(lister.requests.begin(), lister.requests.end(),
		[](auto const& request) { return request.raw_bold_tag == "2"; });
	ASSERT_NE(lister.requests.end(), transformed);
	EXPECT_EQ("Reset Family", transformed->family);
	EXPECT_EQ(700, transformed->effective_weight);
	EXPECT_TRUE(transformed->italic);
	EXPECT_EQ(128, transformed->charset);
	EXPECT_DOUBLE_EQ(30.0, transformed->height);
	EXPECT_TRUE(transformed->has_explicit_charset);
	EXPECT_TRUE(transformed->raw_charset_tag.empty());

	auto usage = std::find_if(details.fonts.begin(), details.fonts.end(),
		[](auto const& item) { return item.ass_raw_bold_tag == "2"; });
	ASSERT_NE(details.fonts.end(), usage);
	EXPECT_EQ(700, usage->ass_effective_weight);
	EXPECT_EQ(128, usage->ass_charset);
	EXPECT_EQ("Event Family", usage->baseline_facename);
	EXPECT_EQ(700, usage->baseline_weight);
	EXPECT_TRUE(usage->baseline_italic);
	EXPECT_EQ(128, usage->baseline_charset);
	EXPECT_DOUBLE_EQ(42.0, usage->baseline_height);
	ASSERT_TRUE(usage->matched.backend_requested_weight.has_value());
	EXPECT_EQ(700, *usage->matched.backend_requested_weight);
}

TEST(font_collector_state, rich_request_adapter_keeps_legacy_listers_compatible) {
	LegacyFontLister lister;
	IFontFileLister& base = lister;

	aegisub::ass::AssFontRequest request;
	request.family = "Example";
	request.effective_weight = 600;
	request.italic = true;
	std::vector<uint32_t> characters{'A'};
	auto result = base.GetFontPaths(request, characters);

	EXPECT_EQ("Example", lister.family);
	EXPECT_EQ(600, lister.bold);
	EXPECT_TRUE(lister.italic);
	ASSERT_TRUE(result.backend_requested_weight.has_value());
	EXPECT_EQ(600, *result.backend_requested_weight);

	request.effective_weight = 400;
	request.has_explicit_bold = true;
	request.raw_bold_tag = "-1";
	result = base.GetFontPaths(request, characters);
	// Generic legacy adapters consume the VSFilter-evaluated state. Libass
	// overrides this entry point and deliberately preserves the raw value.
	EXPECT_EQ(0, lister.bold);
	ASSERT_TRUE(result.backend_requested_weight.has_value());
	EXPECT_EQ(400, *result.backend_requested_weight);
}

TEST(font_collector_state, backend_equivalent_provenance_shares_one_physical_match) {
	AssFile file;
	AddStyle(file, "Default", "Example", false, false, 1, 20.0);
	AddLine(file, "Default", "A{\\b0}B");

	RecordingFontLister lister;
	lister.return_noncanonical_bold = true;
	FontCollectorDetails details;
	FontCollector collector(FontCollectorEventSink{}, lister);
	collector.GetFontPaths(&file, &details);

	ASSERT_EQ(1u, lister.requests.size());
	ASSERT_EQ(1u, lister.character_requests.size());
	EXPECT_EQ((std::vector<uint32_t>{'A', 'B'}), lister.character_requests.front());

	ASSERT_EQ(2u, details.fonts.size());
	auto implicit = std::find_if(details.fonts.begin(), details.fonts.end(),
		[](auto const& usage) { return !usage.ass_has_explicit_bold; });
	auto explicit_regular = std::find_if(details.fonts.begin(), details.fonts.end(),
		[](auto const& usage) {
			return usage.ass_has_explicit_bold && usage.ass_raw_bold_tag == "0";
		});
	ASSERT_NE(details.fonts.end(), implicit);
	ASSERT_NE(details.fonts.end(), explicit_regular);
	EXPECT_EQ((std::vector<uint32_t>{'A'}), implicit->codepoints);
	EXPECT_EQ((std::vector<uint32_t>{'B'}), explicit_regular->codepoints);
	EXPECT_TRUE(implicit->matched.implicit_variant_fallback);
	EXPECT_FALSE(explicit_regular->matched.implicit_variant_fallback);
}

TEST(font_collector_state, legacy_match_key_ignores_unconsumed_ass_font_size) {
	AssFile file;
	AddStyle(file, "Default", "Example", false, false, 1, 20.0);
	AddLine(file, "Default", "{\\fs20}A{\\fs30}B");

	RecordingFontLister lister;
	FontCollector collector(FontCollectorEventSink{}, lister);
	collector.GetFontPaths(&file);

	// The recording lister uses the legacy adapter, which intentionally does not
	// consume height. Platform-specific listers may opt into it when their native
	// selector treats size as a physical-selection input (the Windows GDI lister
	// does so).
	ASSERT_EQ(1u, lister.requests.size());
	EXPECT_EQ(1u, lister.character_requests.size());
	EXPECT_EQ((std::vector<uint32_t>{'A', 'B'}), lister.character_requests.front());
}

TEST(font_collector_state, libass_equivalent_raw_weights_share_one_physical_match) {
	AssFile file;
	AddStyle(file, "Default", "Example", false, false, 1, 20.0);
	AddLine(file, "Default", "{\\b-1}A{\\b1}B");

	FontCollectorEventSink sink;
	LibassFontFileLister backend(sink, std::make_unique<TestLibassProvider>());
	RecordingFontListerProxy lister(backend);
	FontCollectorDetails details;
	FontCollector collector(FontCollectorEventSink{}, lister);
	collector.GetFontPaths(&file, &details);

	ASSERT_EQ(1u, lister.character_requests.size());
	EXPECT_EQ((std::vector<uint32_t>{'A', 'B'}), lister.character_requests.front());
	ASSERT_EQ(2u, details.fonts.size());
	for (auto const& usage : details.fonts) {
		ASSERT_TRUE(usage.matched.backend_requested_weight.has_value());
		EXPECT_EQ(700, *usage.matched.backend_requested_weight);
	}
}

TEST(font_collector_state, libass_semantically_distinct_raw_weights_do_not_merge) {
	AssFile file;
	AddStyle(file, "Default", "Example", false, false, 1, 20.0);
	AddLine(file, "Default", "{\\b-1}A{\\b2}B");

	FontCollectorEventSink sink;
	LibassFontFileLister backend(sink, std::make_unique<TestLibassProvider>());
	RecordingFontListerProxy lister(backend);
	FontCollectorDetails details;
	FontCollector collector(FontCollectorEventSink{}, lister);
	collector.GetFontPaths(&file, &details);

	ASSERT_EQ(2u, lister.character_requests.size());
	std::ranges::sort(lister.character_requests);
	EXPECT_EQ((std::vector<std::vector<uint32_t>>{{'A'}, {'B'}}), lister.character_requests);
	ASSERT_EQ(2u, details.fonts.size());
	auto minus_one = std::find_if(details.fonts.begin(), details.fonts.end(),
		[](auto const& usage) { return usage.ass_raw_bold_tag == "-1"; });
	auto two = std::find_if(details.fonts.begin(), details.fonts.end(),
		[](auto const& usage) { return usage.ass_raw_bold_tag == "2"; });
	ASSERT_NE(details.fonts.end(), minus_one);
	ASSERT_NE(details.fonts.end(), two);
	ASSERT_TRUE(minus_one->matched.backend_requested_weight.has_value());
	ASSERT_TRUE(two->matched.backend_requested_weight.has_value());
	EXPECT_EQ(700, *minus_one->matched.backend_requested_weight);
	EXPECT_EQ(2, *two->matched.backend_requested_weight);
}

TEST(font_collector_state, libass_overload_normalizes_raw_weight_independently) {
	FontCollectorEventSink sink;
	LibassFontFileLister lister(sink, std::make_unique<TestLibassProvider>());

	aegisub::ass::AssFontRequest request;
	request.family = "Example";
	request.effective_weight = 400;
	request.has_explicit_bold = true;
	request.raw_bold_tag = "-1";
	std::vector<uint32_t> characters{'A'};

	auto result = lister.GetFontPaths(request, characters);
	ASSERT_TRUE(result.backend_requested_weight.has_value());
	EXPECT_EQ(700, *result.backend_requested_weight);
	EXPECT_EQ(700, result.matched_weight);

	request.raw_bold_tag = "2";
	result = lister.GetFontPaths(request, characters);
	ASSERT_TRUE(result.backend_requested_weight.has_value());
	EXPECT_EQ(2, *result.backend_requested_weight);
	EXPECT_EQ(400, result.matched_weight);
}

TEST(font_collector_state, libass_lister_reports_canonical_bold_metadata) {
	FontCollectorEventSink sink;
	LibassFontFileLister lister(sink, std::make_unique<TestLibassProvider>());

	aegisub::ass::AssFontRequest request;
	request.family = "Example";
	request.effective_weight = 700;
	auto result = lister.GetFontPaths(request, {'A'});

	EXPECT_EQ(700, result.matched_weight);
	EXPECT_TRUE(result.matched_bold);
	EXPECT_FALSE(result.matched_italic);
	ASSERT_TRUE(result.realized_role.has_value());
	EXPECT_EQ(FontVariantRole::Bold, *result.realized_role);
	ASSERT_TRUE(result.realized_status.has_value());
	EXPECT_EQ(FontVariantStatus::Canonical, *result.realized_status);
	EXPECT_FALSE(result.noncanonical_variant);
}

TEST(font_collector_state, libass_lister_does_not_guess_noncanonical_bold) {
	FontCollectorEventSink sink;

	std::array<std::pair<int, bool>, 2> const metadata_cases{
		std::pair{800, true},
		std::pair{700, false}};
	for (auto const& face_metadata : metadata_cases) {
		auto provider = std::make_unique<TestLibassProvider>();
		provider->faces.clear();
		LibassFontFace face;
		face.families.push_back("Example");
		face.fullnames.push_back("Example Variant");
		face.weight = face_metadata.first;
		face.bold = face_metadata.second;
		provider->faces.push_back(std::move(face));

		LibassFontFileLister lister(sink, std::move(provider));
		aegisub::ass::AssFontRequest request;
		request.family = "Example";
		request.effective_weight = 400;
		auto result = lister.GetFontPaths(request, {'A'});

		EXPECT_FALSE(result.matched_bold);
		ASSERT_TRUE(result.realized_status.has_value());
		EXPECT_EQ(FontVariantStatus::NonCanonical, *result.realized_status);
		EXPECT_FALSE(result.realized_role.has_value());
		EXPECT_TRUE(result.noncanonical_variant);
		EXPECT_FALSE(result.implicit_variant_fallback);
	}
}

TEST(font_collector_state, libass_lister_null_provider_is_safe) {
	std::vector<FontCollectorEvent> events;
	FontCollectorEventSink sink = [&](FontCollectorEvent event) {
		events.push_back(std::move(event));
	};
	LibassFontFileLister lister(
		sink, std::unique_ptr<ILibassFontProvider>{});

	aegisub::ass::AssFontRequest request;
	request.family = "Example";
	request.effective_weight = 700;
	auto result = lister.GetFontPaths(request, {'A'});

	EXPECT_EQ(700, result.requested_weight);
	ASSERT_TRUE(result.backend_requested_weight.has_value());
	EXPECT_EQ(700, *result.backend_requested_weight);
	EXPECT_TRUE(result.paths.empty());
	EXPECT_TRUE(result.memory_fonts.empty());
	ASSERT_FALSE(events.empty());
	EXPECT_EQ(FontCollectorEventType::FontBackendInfo, events.front().type);
}

TEST(font_collector_state, reports_implicit_and_noncanonical_variant_risks) {
	AssFile file;
	AddStyle(file, "Default", "Example", false, false, 1, 20.0);
	AddLine(file, "Default", "A");

	RecordingFontLister lister;
	lister.return_noncanonical_bold = true;
	FontCollectorDetails details;
	FontCollector collector(FontCollectorEventSink{}, lister);
	collector.GetFontPaths(&file, &details);

	ASSERT_EQ(1u, details.fonts.size());
	EXPECT_TRUE(details.fonts.front().matched.implicit_variant_fallback);
	EXPECT_TRUE(details.fonts.front().matched.noncanonical_variant);
}

TEST(font_collector_state, authoritative_noncanonical_result_is_not_implicit_bold) {
	AssFile file;
	AddStyle(file, "Default", "Example", false, false, 1, 20.0);
	AddLine(file, "Default", "A");

	RecordingFontLister lister;
	lister.return_authoritative_noncanonical_bold = true;
	FontCollectorDetails details;
	FontCollector collector(FontCollectorEventSink{}, lister);
	collector.GetFontPaths(&file, &details);

	ASSERT_EQ(1u, details.fonts.size());
	EXPECT_FALSE(details.fonts.front().matched.implicit_variant_fallback);
	EXPECT_TRUE(details.fonts.front().matched.noncanonical_variant);
}

TEST(font_collector_state, drawing_and_wrap_controls_follow_the_effective_slot) {
	AssFile file;
	AddStyle(file, "Default", "Example", false, false, 1, 20.0);
	file.SetScriptInfo("WrapStyle", "0");
	AddLine(file, "Default", R"({\ p1}SHAPE{\ p0}A)");
	AddLine(file, "Default", R"({\p0(1)}VECTOR{\p1(0)}B)");
	AddLine(file, "Default", R"({\ q2}C\nD{\q0(2)}E\nF)");
	AddLine(file, "Default", R"({\rMissing\t(\p1\q2)\r}MASK{\p0}G\nH)");
	AddLine(file, "Default", R"({\pos(10,20)\pbo3}I)");
	AddLine(file, "Default", R"({\t(0,100,\p(1))}SHAPE{\t(0,100,\p1(0))}J)");
	AddLine(file, "Default", R"({\p1\t(0,1,2,3,\pos(100,100)\p0)}K)");

	RecordingFontLister lister;
	FontCollectorDetails details;
	FontCollector collector(FontCollectorEventSink{}, lister);
	collector.GetFontPaths(&file, &details);
	ASSERT_EQ(1U, details.fonts.size());
	auto const& points = details.fonts.front().codepoints;
	EXPECT_EQ((std::vector<uint32_t>{'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K'}), points);
}

TEST(font_collector_state, transform_controls_preserve_drawing_and_wrap_semantics) {
	AssFile file;
	AddStyle(file, "Default", "Example", false, false, 1, 20.0);
	AddLine(file, "Default", "{\\t(0,100,\\p1)}SHAPE");
	AddLine(file, "Default", "{\\p1\\t(0,100,\\p0)}A");
	AddLine(file, "Default", "{\\t(0,100,\\q2)}C\\nD");

	RecordingFontLister lister;
	FontCollectorDetails details;
	FontCollector collector(FontCollectorEventSink{}, lister);
	collector.GetFontPaths(&file, &details);

	ASSERT_EQ(1u, details.fonts.size());
	auto const& codepoints = details.fonts.front().codepoints;
	EXPECT_NE(codepoints.end(), std::find(codepoints.begin(), codepoints.end(), static_cast<uint32_t>('A')));
	EXPECT_NE(codepoints.end(), std::find(codepoints.begin(), codepoints.end(), static_cast<uint32_t>('C')));
	EXPECT_NE(codepoints.end(), std::find(codepoints.begin(), codepoints.end(), static_cast<uint32_t>('D')));
	EXPECT_EQ(codepoints.end(), std::find(codepoints.begin(), codepoints.end(), static_cast<uint32_t>('S')));
	EXPECT_EQ(codepoints.end(), std::find(codepoints.begin(), codepoints.end(), static_cast<uint32_t>(' ')));
}
