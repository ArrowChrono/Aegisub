#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_io_core.h"
#include "../../src/subtitle_format_ssa.h"
#include "../../src/subtitle_format.h"

#include <libaegisub/scope_exit.h>
#include <libaegisub/vfr.h>
#include "../../src/ass_file_app.h"
#include "../../src/ass_style.h"
#include "../../src/ass_style_storage.h"
#include "../../src/ass_style_resolution.h"
#include "../../src/options.h"
#include "../../src/secondary_subtitle_reload_policy.h"

#include <libaegisub/fs.h>
#include <libaegisub/make_unique.h>
#include <libaegisub/path.h>

#include <chrono>
#include <filesystem>
#include <fstream>

#ifdef _WIN32
#include <Windows.h>
#undef CreateDirectory
#endif

namespace {
std::string CatalogBytes(agi::fs::path const& path) {
	std::ifstream input(path, std::ios::binary);
	return {std::istreambuf_iterator<char>(input), {}};
}

class ScopedCatalogRoot {
	agi::Path path_tokens;
	agi::Path *previous_path = nullptr;

public:
	agi::fs::path root;

	ScopedCatalogRoot()
	: previous_path(config::path) {
		root = agi::fs::UniquePath(
			std::filesystem::temp_directory_path() / "aegisub-style-catalog-%%%%%%%%");
		agi::fs::CreateDirectory(root);
		path_tokens.SetToken("?user", root);
		config::path = &path_tokens;
	}

	~ScopedCatalogRoot() {
		config::path = previous_path;
		std::error_code error;
		std::filesystem::remove_all(root, error);
	}
};

void SaveCatalogStyle(
	std::string const& catalog_name,
	std::string const& style_name,
	std::string const& font_name) {
	AssStyleStorage storage;
	auto path = AssStyleStorage::GetCatalogPath(catalog_name);
	if (agi::fs::FileExists(path)) storage.Load(path);
	storage.clear();
	auto style = agi::make_unique<AssStyle>();
	style->name = style_name;
	style->font = font_name;
	style->UpdateData();
	storage.push_back(std::move(style));
	if (storage.CanSave()) storage.Save();
	else storage.SaveNew(path);
}
}

TEST(ass_file_app, style_output_matches_catalog_while_ssa_projects_its_own_fields) {
	ScopedCatalogRoot root;
	AssFile file;
	file.Styles.push_back(*new AssStyle("Style: OtherFamily,Arial,24,&H00EFEFEF,&H000000FF,&H00010203,&H00040506,0,0,0,0,101,99,-3,3,1,2,1,2,11,12,13,1"));
	auto& style = file.Styles.front();
	style.name = "*Other,Family";
	style.font = "Example,Font";
	style.UpdateData();
	auto original = style;
	std::string const row = "Style: *Other;Family,Example;Font,24,&H00EFEFEF,&H000000FF,&H00010203,&H00040506,0,0,0,0,101,99,0,3,1,2,1,2,11,12,13,1";
	ASSERT_EQ(row, style.GetEntryData());
	ASSERT_EQ(-3, style.spacing);

	auto ass = root.root / "sample.ass";
	WriteAssFileForCore(&file, ass, {}, "UTF-8", {});
	EXPECT_NE(std::string::npos, CatalogBytes(ass).find(row + AssStorageLineBreak()));
	auto reopened = ReadAssFileForCore(ass, "UTF-8");
	ASSERT_EQ(1u, reopened.Styles.size());
	EXPECT_EQ(0, reopened.Styles.front().spacing);
	EXPECT_EQ(row, reopened.Styles.front().GetEntryData());

	auto path = root.root / "sample.sty";
	AssStyleStorage storage;
	storage.push_back(std::make_unique<AssStyle>(style));
	storage.SaveNew(path);
	storage.Load(path);
	ASSERT_EQ(1u, storage.size());
	EXPECT_EQ(reopened.Styles.front(), *storage[0]);
	EXPECT_EQ(row, storage[0]->GetEntryData());

	auto ssa = root.root / "sample.ssa";
	SsaSubtitleFormat().WriteFile(&file, ssa, {}, "UTF-8", {});
	EXPECT_NE(std::string::npos, CatalogBytes(ssa).find("Style: *Other;Family,Example;Font,24,15724527,255,0,263430,0,0,1,2,1,2,11,12,13,0,1"));
	EXPECT_EQ(original, style);
	EXPECT_EQ(row, style.GetEntryData());
}

TEST(ass_file_app, catalog_rejects_stale_copy_even_for_same_length_change) {
	ScopedCatalogRoot root;
	SaveCatalogStyle("Shared", "Default", "First");
	auto path = AssStyleStorage::GetCatalogPath("Shared");
	auto initial = CatalogBytes(path);
	AssStyleStorage first, second;
	first.Load(path);
	second.Load(path);
	auto pending = second;
	first[0]->font = "Later";
	first[0]->UpdateData();
	first.Save();
	auto saved = CatalogBytes(path);
	ASSERT_EQ(initial.size(), saved.size());
	ASSERT_NE(initial, saved);
	pending.clear();
	EXPECT_THROW(pending.Save(), agi::fs::FileSystemError);
	EXPECT_EQ(saved, CatalogBytes(path));
	std::filesystem::remove(path);
	EXPECT_THROW(first.Save(), agi::fs::FileSystemError);
	first.clear();
	EXPECT_THROW(first.Save(), agi::fs::FileSystemError);
	EXPECT_FALSE(std::filesystem::exists(path));
}

TEST(ass_file_app, catalog_creation_refuses_newly_occupied_path) {
	ScopedCatalogRoot root;
	auto path = root.root / "New.sty";
	AssStyleStorage pending;
	EXPECT_THROW(pending.Load(path), agi::fs::FileNotFound);
	std::ofstream(path, std::ios::binary) << "external";
	EXPECT_THROW(pending.SaveNew(path), agi::fs::FileSystemError);
	EXPECT_EQ("external", CatalogBytes(path));
}

TEST(ass_file_app, unchanged_catalog_preserves_bytes_and_timestamp) {
	ScopedCatalogRoot root;
	auto path = root.root / "Original.sty";
	auto row = AssStyle().GetEntryData();
	auto mixed = row;
	mixed.append("\r\n\n").append(row).append("\n");
	for (auto const& bytes : std::vector<std::string>{"", "\xEF\xBB\xBF", row, mixed}) {
		SCOPED_TRACE(bytes.size());
		std::ofstream(path, std::ios::binary) << bytes;
		std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() - std::chrono::hours(1));
		auto stamp = std::filesystem::last_write_time(path);
		AssStyleStorage storage;
		storage.Load(path);
		ASSERT_TRUE(storage.CanSave());
		auto pending = storage;
		pending.Save();
		pending.Save();
		EXPECT_EQ(stamp, std::filesystem::last_write_time(path));
		EXPECT_EQ(bytes, CatalogBytes(path));
	}
}

TEST(ass_file_app, catalog_preserves_last_publish_and_retries_failed_edit) {
	ScopedCatalogRoot root;
	SaveCatalogStyle("Retry", "Default", "Original");
	auto path = AssStyleStorage::GetCatalogPath("Retry");
	AssStyleStorage storage;
	storage.Load(path);
	storage[0]->font = "Applied";
	storage[0]->UpdateData();
	storage.Save();
	auto first = CatalogBytes(path);
	ASSERT_NE(std::string::npos, first.find(",Applied,"));
#ifdef _WIN32
	EXPECT_THROW(storage.Load("data/file_access_denied"), agi::fs::ReadDenied);
	ASSERT_EQ(1u, storage.size());
	EXPECT_EQ("Applied", storage[0]->font);
#endif
	storage[0]->font = "Retried";
	storage[0]->UpdateData();
#ifdef _WIN32
	{
		auto lock = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
		ASSERT_NE(INVALID_HANDLE_VALUE, lock);
		auto release = agi::make_scope_exit([&] { CloseHandle(lock); });
		EXPECT_THROW(storage.Load(path), agi::Exception);
		EXPECT_THROW(storage.Save(), agi::Exception);
	}
	EXPECT_EQ(first, CatalogBytes(path));
#endif
	std::ofstream(path, std::ios::binary) << "different";
	EXPECT_THROW(storage.Save(), agi::fs::FileSystemError);
	EXPECT_EQ("different", CatalogBytes(path));
	std::ofstream(path, std::ios::binary) << first;
	storage.Save();
	storage.Load(path);
	ASSERT_EQ(1u, storage.size());
	EXPECT_EQ("Retried", storage[0]->font);
	for (auto const& entry : std::filesystem::directory_iterator(path.parent_path()))
		EXPECT_EQ(path, entry.path());
}

TEST(ass_file_app, catalog_delete_checks_disk_and_save_as_rebinds_edits) {
	ScopedCatalogRoot root;
	auto original = root.root / "Empty.sty";
	auto copy = root.root / "Copy.sty";
	AssStyleStorage storage;
	storage.SaveNew(original);
	EXPECT_EQ("\xEF\xBB\xBF", CatalogBytes(original));
	std::ofstream(original, std::ios::binary).close();
	EXPECT_THROW(storage.RemoveCatalog(), AssStyleStorage::Conflict);
	EXPECT_TRUE(std::filesystem::exists(original));
	storage.push_back(std::make_unique<AssStyle>());
	storage.SaveNew(copy);
	storage[0]->font = "Second";
	storage[0]->UpdateData();
	storage.Save();
	EXPECT_NE(std::string::npos, CatalogBytes(copy).find(",Second,"));
	EXPECT_EQ("", CatalogBytes(original));
	storage.RemoveCatalog();
	EXPECT_FALSE(std::filesystem::exists(copy));
	EXPECT_TRUE(std::filesystem::exists(original));
}

TEST(ass_file_app, mixed_catalog_recovers_only_valid_rows_in_order) {
	ScopedCatalogRoot root;
	auto path = root.root / "Mixed.sty";
	auto copy = root.root / "Recovered.sty";
	auto first = AssStyle().GetEntryData();
	auto last = AssStyle();
	last.name = "Last";
	last.UpdateData();
	auto bytes = first + "\r\n; note\nUnknown:" + first.substr(6) + "\nStyle: broken\n" + last.GetEntryData();
	std::ofstream(path, std::ios::binary) << bytes;
	AssStyleStorage source, dest;
	source.Load(path);
	ASSERT_TRUE(source.IsPartial());
	EXPECT_THROW(source.RemoveCatalog(), agi::fs::WriteDenied);
	for (auto const& row : source) dest.push_back(std::make_unique<AssStyle>(*row));
	dest.SaveNew(copy);
	dest.Load(copy);
	EXPECT_EQ((std::vector<std::string>{"Default", "Last"}), dest.GetNames());
	EXPECT_EQ(bytes, CatalogBytes(path));
}

TEST(ass_file_app, partial_catalog_can_be_read_but_not_overwritten) {
	ScopedCatalogRoot catalog_root;
	auto path = catalog_root.root / "Partial.sty";
	auto contents = AssStyle().GetEntryData() + "\n; comment\nStyle: broken\n";
	std::ofstream(path, std::ios::binary) << contents;
	AssStyleStorage storage;
	storage.Load(path);
	ASSERT_EQ(1u, storage.size());
	storage.clear();
	EXPECT_THROW(storage.Save(), agi::fs::WriteDenied);
	std::ifstream input(path, std::ios::binary);
	EXPECT_EQ(contents, std::string(std::istreambuf_iterator<char>(input), {}));
}

TEST(ass_file_app, failed_catalog_publish_reports_error_and_removes_staging_file) {
	ScopedCatalogRoot catalog_root;
	auto path = catalog_root.root / "Blocked.sty";
	AssStyleStorage storage;
	storage.push_back(agi::make_unique<AssStyle>());
	std::filesystem::create_directory(path);
	EXPECT_THROW(storage.SaveNew(path), agi::fs::FileSystemError);
	EXPECT_TRUE(std::filesystem::is_directory(path));
	for (auto const& entry : std::filesystem::directory_iterator(catalog_root.root))
		EXPECT_EQ(path, entry.path());
	std::filesystem::remove(path);
	storage.SaveNew(path);
	storage.Load(path);
	EXPECT_EQ(1u, storage.size());
}

TEST(ass_file_app, catalog_preserves_strict_default_and_physical_conflicts) {
	ScopedCatalogRoot root;
	SaveCatalogStyle("Variants", "default", "Strict");
	AssFile file;
	LoadDefaultAssFileWithAppOptions(file, true, "Variants");
	ASSERT_NE(nullptr, file.GetStyle("Default"));
	EXPECT_EQ("Arial", file.GetStyle("default")->font);
	auto *reset = aegisub::ass_style_resolution::ResolveResetStyle(file, "default");
	ASSERT_NE(nullptr, reset);
	EXPECT_EQ("Strict", reset->font);

	AssStyleStorage storage;
	storage.LoadCatalog("Variants");
	for (auto name : {"Foo", "*Foo", "Default", "Default"}) {
		auto style = agi::make_unique<AssStyle>();
		style->name = name;
		style->UpdateData();
		storage.push_back(std::move(style));
	}
	storage.Save();
	AssFile fresh;
	LoadDefaultAssFileWithAppOptions(fresh, true, "Variants");
	EXPECT_EQ((std::vector<std::string>{"default", "Foo", "*Foo", "Default", "Default"}), fresh.GetStyles());
}

TEST(ass_file_app, default_style_catalog_is_reloaded_from_disk) {
	ScopedCatalogRoot catalog_root;
	SaveCatalogStyle("HotReload", "Default", "Before Reload");

	AssFile before;
	LoadDefaultAssFileWithAppOptions(before, false, "HotReload");
	ASSERT_NE(nullptr, before.GetStyle("Default"));
	EXPECT_EQ("Before Reload", before.GetStyle("Default")->font);

	SaveCatalogStyle("HotReload", "Default", "After Reload");
	AssFile after;
	LoadDefaultAssFileWithAppOptions(after, false, "HotReload");
	ASSERT_NE(nullptr, after.GetStyle("Default"));
	EXPECT_EQ("After Reload", after.GetStyle("Default")->font);
	EXPECT_EQ("Before Reload", before.GetStyle("Default")->font);
}

TEST(ass_file_app, non_default_catalog_styles_are_imported_without_replacing_builtin_default) {
	ScopedCatalogRoot catalog_root;
	SaveCatalogStyle("AlternateOnly", "Alternate", "Alternate Font");

	AssFile file;
	LoadDefaultAssFileWithAppOptions(file, false, "AlternateOnly");
	ASSERT_NE(nullptr, file.GetStyle("Default"));
	ASSERT_NE(nullptr, file.GetStyle("Alternate"));
	EXPECT_EQ("Arial", file.GetStyle("Default")->font);
	EXPECT_EQ("Alternate Font", file.GetStyle("Alternate")->font);
}

TEST(ass_file_app, srt_reload_preserves_default_and_exports_the_effective_format) {
	ScopedCatalogRoot root;
	agi::Options options("", R"({"Subtitle Format":{"SRT":{"Default Style Catalog":"Watched"}}})", agi::Options::FLUSH_SKIP);
	auto *previous = config::opt;
	auto restore = agi::make_scope_exit([&] { config::opt = previous; });
	config::opt = &options;
	auto input = root.root / "in.srt";
	auto output = root.root / "out.srt";
	std::ofstream(input) << "1\n00:00:00,000 --> 00:00:01,000\nText\n\n";
	SaveCatalogStyle("Watched", "default", "Reset");
	auto const *reader = SubtitleFormat::GetReader(input, "UTF-8");
	AssFile before;
	reader->ReadFile(&before, input, {}, "UTF-8", {});
	EXPECT_EQ((std::vector<std::string>{"Default", "default"}), before.GetStyles());
	AssStyleStorage catalog;
	catalog.Load(ResolveSecondarySubtitleStyleCatalogWatchPath(true, true, "Watched"));
	auto normal = std::make_unique<AssStyle>();
	normal->bold = normal->italic = true;
	normal->UpdateData();
	catalog.push_back(std::move(normal));
	catalog.Save();
	AssFile after;
	reader->ReadFile(&after, input, {}, "UTF-8", {});
	EXPECT_EQ((std::vector<std::string>{"default", "Default"}), after.GetStyles());
	SubtitleFormat::GetWriter(output)->WriteFile(&after, output, {}, "UTF-8");
	std::ifstream result(output);
	std::string bytes(std::istreambuf_iterator<char>(result), {});
	EXPECT_NE(std::string::npos, bytes.find("<b><i>Text</i></b>"));
}

TEST(ass_file_app, unrelated_ass_save_keeps_definition_order_and_original_references) {
	ScopedCatalogRoot root;
	AssFile file;
	file.LoadDefault(true);
	for (auto const* name : {"Foo", "*Foo", "foo", "default", "*Title"}) {
		auto item = std::make_unique<AssStyle>();
		item->name = name;
		item->fontsize += file.Styles.size();
		item->UpdateData();
		file.Styles.push_back(*item.release());
	}
	file.Events.front().Style = "**Foo";
	file.Events.front().Text = R"({\rFoo2}A{\r}B{\rdefault}C)";
	auto graph = aegisub::ass_style_resolution::BuildStyleResolutionGraph(file);
	EXPECT_TRUE(graph.HasIssues());
	auto path = root.root / "saved.ass";
	SubtitleFormat::GetWriter(path)->WriteFile(&file, path, {}, "UTF-8");
	AssFile loaded;
	SubtitleFormat::GetReader(path, "UTF-8")->ReadFile(&loaded, path, {}, "UTF-8", {});
	EXPECT_EQ((std::vector<std::string>{"Default", "Foo", "*Foo", "foo", "default", "*Title"}), loaded.GetStyles());
	ASSERT_EQ(1u, loaded.Events.size());
	EXPECT_EQ("**Foo", loaded.Events.front().Style.get());
	EXPECT_EQ(file.Events.front().Text, loaded.Events.front().Text);
	auto saved = aegisub::ass_style_resolution::BuildStyleResolutionGraph(loaded);
	EXPECT_TRUE(aegisub::ass_style_resolution::CompareReferences(graph, saved, {0, 1, 2, 3, 4, 5}).empty());
}

TEST(ass_file_app, secondary_srt_style_watch_uses_the_catalog_loader_path) {
	ScopedCatalogRoot catalog_root;
	auto const catalog_path = AssStyleStorage::GetCatalogPath("Watched");

	EXPECT_TRUE(ResolveSecondarySubtitleStyleCatalogWatchPath(false, true, "Watched").empty());
	EXPECT_TRUE(ResolveSecondarySubtitleStyleCatalogWatchPath(true, false, "Watched").empty());
	EXPECT_EQ(
		catalog_path,
		ResolveSecondarySubtitleStyleCatalogWatchPath(true, true, "Watched"));
}
