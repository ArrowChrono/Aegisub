#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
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

#include <filesystem>
#include <fstream>

namespace {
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
	storage.LoadCatalog(catalog_name);
	storage.clear();
	auto style = agi::make_unique<AssStyle>();
	style->name = style_name;
	style->font = font_name;
	style->UpdateData();
	storage.push_back(std::move(style));
	storage.Save();
}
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
	storage.Load(path);
	storage.push_back(agi::make_unique<AssStyle>());
	std::filesystem::create_directory(path);
	EXPECT_THROW(storage.Save(), agi::fs::FileSystemError);
	EXPECT_TRUE(std::filesystem::is_directory(path));
	for (auto const& entry : std::filesystem::directory_iterator(catalog_root.root))
		EXPECT_EQ(path, entry.path());
	std::filesystem::remove(path);
	storage.Save();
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
