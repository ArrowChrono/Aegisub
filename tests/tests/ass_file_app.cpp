#include <main.h>

#include "../../src/ass_dialogue.h"
#include "../../src/ass_file.h"
#include "../../src/ass_io_core.h"
#include "../../src/ass/document_edit.h"
#include "../../src/ass/output_export.h"
#include "../../src/subtitle_history.h"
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

TEST(ass_file_app, language_host_binds_scalar_requests_to_selected_sources) {
	using namespace aegisub::ass;
	AssFile file;
	file.LoadDefault();
	auto& first = file.Events.front();
	first.Text = "ABC";
	auto second = new AssDialogue;
	second->Text = "DEF";
	file.Events.push_back(*second);
	LineVersion version{.document = 42, .revision = 3, .line = first.Id, .context = 9};
	auto targets = LanguageTargets{}.Models();
	std::vector<int> selected{first.Id, second->Id};
	std::vector<ScalarRequest> requests{
		{.line = first.Id, .source = "ABC", .text = {.start = 1, .length = 1}, .name = "blur", .argument = "3"},
		{.line = second->Id, .source = "DEF", .text = {.start = 1, .length = 1}, .name = "blur", .argument = "4"}};
	std::vector<ScalarGrant> grants;
	for (auto const& request : requests) {
		auto id = version;
		id.line = request.line;
		grants.push_back({.version = id, .allowed = request.text, .name = "blur"});
	}
	auto plan = [&] { return PlanScalars(file, version, targets, selected, grants, requests); };
	auto batch = plan();
	EXPECT_EQ(R"(A{\blur3}B{\blur0}C)", batch.Text(0));
	requests.back().name = "2c";
	requests.back().argument = "&H123456&";
	EXPECT_THROW(plan(), std::invalid_argument);
	requests.back().name = "blur";
	requests.back().argument = "4";
	requests.back().text.start = 0;
	EXPECT_THROW(plan(), std::invalid_argument);
	requests.back().text.start = 1;
	requests.back().source = "stale";
	EXPECT_THROW(plan(), std::invalid_argument);
	requests.back().source = "DEF";
	selected.pop_back();
	EXPECT_THROW(plan(), std::invalid_argument);
	EXPECT_TRUE(batch.Publish(file, version, targets, selected, "scalar"));
	EXPECT_EQ("ABC", first.Text.get());
	EXPECT_EQ("DEF", second->Text.get());
	selected.push_back(second->Id);
	EXPECT_FALSE(batch.Publish(file, version, targets, selected, "scalar"));
	EXPECT_EQ(R"(A{\blur3}B{\blur0}C)", first.Text.get());
	EXPECT_EQ(R"(D{\blur4}E{\blur0}F)", second->Text.get());
}

TEST(ass_file_app, review_serialized_aliases_protect_unselected_text_and_rows) {
	using namespace aegisub::ass;
	for (bool rounding : {false, true}) {
		SCOPED_TRACE(rounding);
		AssFile file;
		file.LoadDefault();
		file.SetScriptInfo("ScaledBorderAndShadow", "yes");
		auto& first = file.Events.front();
		first.Style = "Alt";
		first.Text = "XYZ";
		auto second = new AssDialogue;
		second->Text = R"({\rAlt2}ABC)";
		second->Row = 1;
		second->End = 2000;
		file.Events.push_back(*second);
		auto alt = new AssStyle;
		alt->name = "Alt";
		alt->outline_w = 5;
		alt->fontsize = 40;
		auto copy = new AssStyle(*alt);
		if (rounding) copy->fontsize = 40.0001;
		else alt->spacing = -3;
		for (auto style : {alt, copy}) {
			style->UpdateData();
			file.Styles.push_back(*style);
		}
		ASSERT_EQ(alt->GetEntryData(), copy->GetEntryData());
		LineVersion version{.document = 1, .revision = 1, .line = first.Id};
		EXPECT_THROW(FontEdit(file, version, LanguageTargets{}.Models(), {first.Id}, "Courier New"), std::invalid_argument);
		EXPECT_THROW(FontEdit(file, version, {Target::VSFilter}, {first.Id}, "Courier New"), std::invalid_argument);
		version.line = second->Id;
		auto tree = ParseDialogueText(second->Text.get());
		auto snapshot = InspectEvent(file, *second, tree, Target::VSFilter);
		EXPECT_EQ(-1, snapshot.resets.at("Alt2"));
		EXPECT_EQ(2, snapshot.At(500).runs.at(0).x.number);
		EditBatch batch(version, {Target::VSFilter});
		EXPECT_THROW(batch.Property(file, *second, tree, {tree->Source().rfind('B'), 1}, "bord", "4"), TargetFailure);
		EXPECT_EQ(R"({\rAlt2}ABC)", second->Text.get());
	}
}

TEST(ass_file_app, review_trailing_font_space_preserves_alias_order) {
	using namespace aegisub::ass;
	AssFile file;
	file.LoadDefault();
	file.SetScriptInfo("ScaledBorderAndShadow", "yes");
	for (auto [font, border] : {std::pair{"Arial", 5}, {"Arial ", 5}, {"Arial", 9}, {"Arial", 7}}) {
		auto style = new AssStyle;
		style->name = "Alt";
		style->font = font;
		style->outline_w = border;
		style->UpdateData();
		file.Styles.push_back(*style);
	}
	auto& row = file.Events.front();
	row.Text = R"({\rAlt3}ABC)";
	LineVersion version{.document = 1, .revision = 1, .line = row.Id};
	std::vector<Target> targets{Target::VSFilter};
	std::vector<int> ids{row.Id};
	EditBatch batch(version, targets);
	batch.Property(file, row, ParseDialogueText(row.Text.get()), {.start = row.Text.get().rfind('B'), .length = 1}, "bord", "4");
	ASSERT_FALSE(batch.Publish(file, version, targets, ids, "border"));
	EXPECT_EQ(R"({\rAlt3}A{\bord4}B{\xbord5\ybord5}C)", row.Text.get());
	row.Style = "Alt3";
	row.Text = "XYZ";
	auto other = new AssDialogue;
	other->Row = 1;
	other->Text = R"({\rAlt4}ABC)";
	file.Events.push_back(*other);
	FontEdit edit(file, version, targets, ids, "Courier New");
	ASSERT_TRUE(edit.Publish(file, version, targets, ids, "font"));
	EXPECT_EQ("Courier New", std::next(file.Styles.begin(), 2)->font);
	EXPECT_EQ("Arial", std::next(file.Styles.begin(), 3)->font);
}

TEST(ass_file_app, font_reset_tracks_the_target_baseline_and_previous_family) {
	using namespace aegisub::ass;
	AssFile file;
	file.LoadDefault();
	file.Styles.front().font = "Courier New";
	file.Styles.front().UpdateData();
	file.Styles.push_back(*new AssStyle);
	auto& alt = file.Styles.back();
	alt.name = "Alt";
	alt.font = "Times New Roman";
	alt.UpdateData();
	auto tree = ParseDialogueText(R"({\rAlt\fnArial}A{\fn0}B{\r}C)");
	for (auto target : {Target::Libass, Target::VSFilter, Target::VSFilterMod}) {
		auto line = InspectEvent(file, file.Events.front(), tree, target).At(500);
		ASSERT_EQ(3u, line.runs.size());
		auto const& font = line.runs[1].font;
		EXPECT_EQ(target == Target::Libass ? alt.font : file.Styles.front().font, font.family);
		ASSERT_TRUE(font.history);
		auto const& write = line.writes.at(*font.history);
		EXPECT_EQ("Arial", write.before.family);
		EXPECT_FALSE(write.reads_previous);
		EXPECT_EQ(target == Target::Libass, write.style_source.has_value());
		EXPECT_EQ("Courier New", line.runs[2].font.family);
	}
}

TEST(ass_file_app, review_unrepresentable_alias_is_not_a_missing_style) {
	using namespace aegisub::ass;
	AssFile file;
	file.LoadDefault();
	for (auto border : {5, 9}) {
		auto style = new AssStyle;
		style->name = "Sign9999999999999";
		style->outline_w = border;
		style->UpdateData();
		file.Styles.push_back(*style);
	}
	auto tree = ParseDialogueText(R"({\rSign9999999999999}A{\rMissing}B)");
	auto inspect = [&](Target target) { return InspectEvent(file, file.Events.front(), tree, target).At(500); };
	auto xy = inspect(Target::VSFilter);
	EXPECT_FALSE(xy.issues.empty());
	EXPECT_FALSE(xy.runs.at(0).x.number);
	EXPECT_EQ(2, xy.runs.at(1).x.number);
	EXPECT_EQ(9, inspect(Target::Libass).runs.at(0).x.number);
}

TEST(ass_file_app, language_batch_requires_history_message_before_swapping_text_or_style) {
	using namespace aegisub::ass;
	auto check = [](bool font, bool empty) {
		SCOPED_TRACE(font);
		SCOPED_TRACE(empty);
		AssFile file;
		file.LoadDefault();
		auto& row = file.Events.front();
		row.Text = "ABC";
		SubtitleHistory history;
		agi::signal::Connection commits = file.AddUndoManager([&](AssFileCommit commit) {
			history.Record(file, commit, [] { return SubtitleHistoryBookmark{}; }, 10);
		});
		file.Commit("initial", AssFile::COMMIT_NEW);
		auto revision = history.CurrentRevision();
		history.MarkSaved(revision);
		auto original = file.Styles.front().GetEntryData();
		LineVersion version{.document = 1, .revision = revision, .line = row.Id};
		auto targets = LanguageTargets{}.Models();
		std::vector<int> ids{row.Id};
		auto publish = [&](std::string const& label) {
			if (font) {
				FontEdit plan(file, version, targets, ids, "Courier New");
				return plan.Publish(file, version, targets, ids, label);
			}
			EditBatch batch(version, targets);
			batch.Property(file, row, ParseDialogueText(row.Text.get()), {.start = 1, .length = 1}, "4c", "&H112233&");
			return !batch.Publish(file, version, targets, ids, label);
		};
		if (empty) {
			EXPECT_THROW(publish(""), std::invalid_argument);
			EXPECT_EQ(revision, history.CurrentRevision());
			EXPECT_FALSE(history.IsModified());
			EXPECT_FALSE(history.CanUndo());
			EXPECT_EQ("ABC", row.Text.get());
			EXPECT_EQ(original, file.Styles.front().GetEntryData());
			return;
		}
		ASSERT_TRUE(publish("edit"));
		EXPECT_NE(revision, history.CurrentRevision());
		EXPECT_TRUE(history.IsModified());
		EXPECT_EQ("edit", history.UndoDescription());
		ASSERT_TRUE(history.Undo(file, [](SubtitleHistoryBookmark const&) {}));
		EXPECT_FALSE(history.IsModified());
		EXPECT_EQ("ABC", file.Events.front().Text.get());
		EXPECT_EQ(original, file.Styles.front().GetEntryData());
	};
	for (bool font : {false, true}) {
		check(font, true);
		check(font, false);
	}
}

TEST(ass_file_app, language_batch_rechecks_selection_targets_and_context_before_one_commit) {
	using namespace aegisub::ass;
	AssFile file;
	file.LoadDefault();
	auto& first = file.Events.front();
	first.Text = "ABC";
	auto second = new AssDialogue;
	second->Text = "DEF";
	file.Events.push_back(*second);
	LineVersion version{.document = 42, .revision = 1, .line = first.Id, .context = 4};
	auto targets = LanguageTargets{}.Models();
	EditBatch batch(version, targets);
	for (auto& row : file.Events) {
		auto preview = batch.Property(file, row, ParseDialogueText(row.Text.get()), {.start = 1, .length = 1}, "4c", "&H112233&");
		ASSERT_EQ(2U, preview.originals.size());
		EXPECT_EQ(Target::VSFilter, preview.originals.back().target);
	}
	EXPECT_EQ(R"(A{\4c&H112233&}B{\4c&H000000&}C)", batch.Text(0));
	int commits = 0;
	agi::signal::Connection observer = file.AddCommitDetailsListener([&](AssFileCommitDetails details) {
		++commits;
		EXPECT_EQ(2U, details.changed_lines.size());
		EXPECT_EQ(AssFile::COMMIT_DIAG_TEXT, details.type);
	});
	std::vector<int> ids{first.Id, second->Id};
	auto publish = [&] { return batch.Publish(file, version, targets, ids, "color"); };
	++version.context;
	EXPECT_TRUE(publish());
	--version.context;
	targets.pop_back();
	EXPECT_TRUE(publish());
	targets.push_back(Target::VSFilter);
	std::swap(ids[0], ids[1]);
	EXPECT_TRUE(publish());
	std::swap(ids[0], ids[1]);
	second->Start = 1;
	auto conflict = publish();
	ASSERT_TRUE(conflict);
	ASSERT_TRUE(conflict->live);
	EXPECT_EQ(1, conflict->live->start);
	EXPECT_EQ(0, commits);
	EXPECT_EQ("ABC", first.Text.get());
	EXPECT_EQ("DEF", second->Text.get());
	second->Start = 0;
	EXPECT_FALSE(publish());
	EXPECT_EQ(1, commits);
	EXPECT_EQ(batch.Text(0), first.Text.get());
	EXPECT_EQ(R"(D{\4c&H112233&}E{\4c&H000000&}F)", second->Text.get());
	EXPECT_TRUE(publish());
	EXPECT_EQ(1, commits);
}

TEST(ass_file_app, local_border_replays_the_reset_for_each_target) {
	using namespace aegisub::ass;
	AssFile file;
	file.LoadDefault();
	file.SetScriptInfo("ScaledBorderAndShadow", "yes");
	file.Styles.front().outline_w = 2;
	file.Styles.front().UpdateData();
	auto alt = new AssStyle;
	alt->name = "Alt";
	alt->outline_w = 5;
	alt->UpdateData();
	file.Styles.push_back(*alt);
	auto& row = file.Events.front();
	constexpr auto source = R"({\rAlt\bord9\bord}ABC)";
	row.Text = source;
	auto other = new AssDialogue;
	other->Text = R"({\rAlt}XYZ)";
	file.Events.push_back(*other);
	SubtitleHistory history;
	agi::signal::Connection commits = file.AddUndoManager([&](AssFileCommit commit) {
		history.Record(file, commit, [] { return SubtitleHistoryBookmark{}; }, 10);
	});
	file.Commit("initial", AssFile::COMMIT_NEW);
	LineVersion version{.document = 1, .revision = history.CurrentRevision(), .line = row.Id, .context = 3};
	auto targets = LanguageTargets{}.Models();
	auto tree = ParseDialogueText(source);
	TextSpan text{.start = tree->Source().find('B'), .length = 1};
	EditBatch batch(version, targets);
	batch.Property(file, row, tree, text, "bord", "8");
	EXPECT_EQ(R"({\rAlt\bord9\bord}A{\bord8}B{\bord}C)", batch.Text(0));
	auto stale = version;
	++stale.context;
	ASSERT_TRUE(batch.Publish(file, stale, targets, {&row.Id, 1}, "stale"));
	EXPECT_EQ(source, row.Text.get());
	EXPECT_FALSE(history.CanUndo());
	ASSERT_FALSE(batch.Publish(file, version, targets, {&row.Id, 1}, "border"));
	for (auto target : targets) {
		auto line = InspectEvent(file, row, ParseDialogueText(row.Text.get()), target).At(500);
		ASSERT_EQ(3u, line.runs.size());
		for (size_t i = 0; i < 3; ++i) {
			int width = i == 1 ? 8 : target == Target::Libass ? 5 : 2;
			EXPECT_EQ(width, line.runs[i].x.number);
			EXPECT_EQ(width, line.runs[i].y.number);
		}
	}
	EXPECT_EQ(R"({\rAlt}XYZ)", other->Text.get());
	ASSERT_TRUE(history.Undo(file, [](SubtitleHistoryBookmark const&) {}));
	EXPECT_EQ(source, file.Events.front().Text.get());
	EXPECT_EQ(R"({\rAlt}XYZ)", file.Events.back().Text.get());
	EXPECT_FALSE(history.CanUndo());
}

TEST(ass_file_app, language_batch_does_not_publish_the_valid_prefix_of_a_failed_request) {
	using namespace aegisub::ass;
	AssFile file;
	file.LoadDefault();
	auto& row = file.Events.front();
	row.Text = "ABC";
	LineVersion version{.line = row.Id};
	auto targets = LanguageTargets{}.Models();
	EditBatch batch(version, targets);
	auto tree = ParseDialogueText("ABC");
	auto span = tree->Blocks().front().span;
	batch.Property(file, row, tree, span, "blur", "2");
	EXPECT_THROW(batch.Property(file, row, tree, span, "blur", "-1"), std::invalid_argument);
	EXPECT_TRUE(batch.Publish(file, version, targets, std::array{row.Id}, "invalid"));
	EXPECT_EQ("ABC", row.Text.get());
}

TEST(ass_file_app, optimized_export_verifies_selected_rows_and_never_replaces_files) {
	using namespace aegisub::ass;
	ScopedCatalogRoot root;
	AssFile file;
	file.LoadDefault();
	auto& first = file.Events.front();
	first.Text = R"({\blur2.0\blur3.0}A{\alpha&Haa&}B)";
	first.Actor = "Actor";
	first.Layer = 3;
	first.ExtradataIds = std::vector<uint32_t>{file.AddExtradata("role", "hero")};
	auto animated = new AssDialogue;
	animated->Text = R"({\t(\blur2)}X)";
	file.Events.push_back(*animated);
	auto other = new AssDialogue;
	other->Text = R"({\bord3.00}untouched)";
	file.Events.push_back(*other);
	LineVersion version{.document = 42, .revision = 5, .line = first.Id, .context = 1};
	std::vector<int> selected{first.Id, animated->Id};
	ExportSettings settings{.targets = {Target::Libass, Target::VSFilter}, .preset = OutputPreset::Compact};
	auto original = first.Text;
	OutputExport plan(file, version, selected, settings);
	ASSERT_EQ(2u, plan.Rows().size());
	EXPECT_EQ(OutputStatus::Changed, plan.Rows()[0].status);
	EXPECT_EQ(OutputStatus::Animation, plan.Rows()[1].status);
	EXPECT_GT(plan.Rows()[0].candidates, 1u);
	EXPECT_EQ(0u, plan.Rows()[1].candidates);
	auto output = root.root / "副本.ass";
	std::stop_source cancel;
	cancel.request_stop();
	EXPECT_THROW(plan.Publish(file, version, selected, output, cancel.get_token()), std::runtime_error);
	EXPECT_THROW(plan.Publish(file, {}, selected, output), std::invalid_argument);
	EXPECT_THROW(plan.Publish(file, version, {}, output), std::invalid_argument);
	other->Actor = "new";
	EXPECT_THROW(plan.Publish(file, version, selected, output), std::invalid_argument);
	other->Actor = "";
	++file.Styles.front().fontsize;
	EXPECT_THROW(plan.Publish(file, version, selected, output), std::invalid_argument);
	--file.Styles.front().fontsize;
	EXPECT_FALSE(std::filesystem::exists(output));
	EXPECT_THROW(plan.Publish(file, version, selected, root.root / "missing" / "copy.ass"), std::filesystem::filesystem_error);
	plan.Publish(file, version, selected, output);
	auto loaded = ReadAssFileForCore(output, "UTF-8");
	ASSERT_EQ(3u, loaded.Events.size());
	EXPECT_EQ(R"({\blur3}A{\alpha&HAA&}B)", loaded.Events.front().Text.get());
	EXPECT_EQ(3, loaded.Events.front().Layer);
	EXPECT_EQ(first.ExtradataIds.get(), loaded.Events.front().ExtradataIds.get());
	ASSERT_EQ(1u, loaded.Extradata.size());
	EXPECT_EQ("hero", loaded.Extradata.front().value);
	EXPECT_EQ(animated->Text, std::next(loaded.Events.begin())->Text);
	EXPECT_EQ(other->Text, loaded.Events.back().Text);
	EXPECT_EQ(original, first.Text);
	auto bytes = CatalogBytes(output);
	EXPECT_THROW(plan.Publish(file, version, selected, output), std::system_error);
	EXPECT_EQ(bytes, CatalogBytes(output));
	other->Start = 1234;
	OutputExport lossy(file, version, selected, settings);
	auto bad = root.root / "rounded.ass";
	EXPECT_THROW(lossy.Publish(file, version, selected, bad), std::runtime_error);
	EXPECT_FALSE(std::filesystem::exists(bad));
	EXPECT_EQ(1, std::distance(std::filesystem::directory_iterator(root.root), std::filesystem::directory_iterator{}));
}

TEST(ass_file_app, optimized_consolidation_merges_only_selected_isolated_static_neighbors) {
	using namespace aegisub::ass;
	ScopedCatalogRoot root;
	AssFile file;
	file.LoadDefault(false);
	std::vector<int> ids;
	auto add = [&](int start, char const *text) -> AssDialogue& {
		auto row = new AssDialogue;
		row->Start = start;
		row->End = start + 100;
		row->Text = text;
		file.Events.push_back(*row);
		ids.push_back(row->Id);
		return *row;
	};
	auto& first = add(0, R"({\blur1}A{\blur1}B)");
	auto& next = add(100, R"({\blur1.0}A{}B)");
	add(200, R"({\blur1}A{}B)");
	add(300, "untouched");
	auto& tail = add(400, "untouched");
	ids.pop_back();
	ExportSettings policy{.targets = {Target::Libass, Target::VSFilter}, .preset = OutputPreset::Consolidate};
	auto plan = [&] { return OutputExport(file, {}, ids, policy); };
	auto merged = plan();
	ASSERT_EQ(4U, merged.Rows().size());
	EXPECT_EQ(OutputStatus::Merged, merged.Rows()[1].status);
	EXPECT_EQ(OutputStatus::Merged, merged.Rows()[2].status);
	auto path = root.root / "merged.ass";
	merged.Publish(file, {}, ids, path);
	auto loaded = ReadAssFileForCore(path, "UTF-8");
	ASSERT_EQ(3U, loaded.Events.size());
	EXPECT_EQ(0, loaded.Events.front().Start.GetMillisecond());
	EXPECT_EQ(300, loaded.Events.front().End.GetMillisecond());
	EXPECT_EQ(R"({\blur1}A{}B)", loaded.Events.front().Text.get());
	EXPECT_EQ(tail.GetEntryData(), loaded.Events.back().GetEntryData());
	EXPECT_EQ(5U, file.Events.size());
	EXPECT_EQ(100, first.End.GetMillisecond());
	policy.preset = OutputPreset::Compact;
	EXPECT_NE(OutputStatus::Merged, plan().Rows()[1].status);
	policy.preset = OutputPreset::Consolidate;
	auto refused = [&] { EXPECT_NE(OutputStatus::Merged, plan().Rows()[1].status); };
	next.Layer = 1;
	refused();
	next.Layer = 0;
	next.Actor = "different";
	refused();
	next.Actor = "";
	next.Start = 101;
	refused();
	next.Start = 100;
	tail.Start = 90;
	refused();
	EXPECT_THROW(merged.Publish(file, {}, ids, root.root / "stale.ass"), std::invalid_argument);
	tail.Start = 400;
	policy.protected_sources = field::Blur;
	refused();
	policy.protected_sources = 0;
	first.Text = next.Text = R"({\fad(30,0)}A)";
	refused();
	first.Text = next.Text = R"({\k5}A)";
	refused();
	first.Text = next.Text = R"({\move(0,0,80,80)}A)";
	refused();
	first.Text = next.Text = std::next(file.Events.begin(), 2)->Text = "ABC";
	auto timing = plan();
	EXPECT_EQ(OutputStatus::Changed, timing.Rows().front().status);
	EXPECT_EQ(OutputStatus::Merged, timing.Rows()[1].status);
	EXPECT_EQ(OutputStatus::Merged, timing.Rows()[2].status);
	EXPECT_EQ(100, timing.Rows().front().end_ms);
	EXPECT_EQ(300, timing.Rows().front().output_end_ms);
	EXPECT_EQ(1U, timing.Rows()[2].merged_into);
	auto plain = root.root / "plain.ass";
	timing.Publish(file, {}, ids, plain);
	auto reloaded = ReadAssFileForCore(plain, "UTF-8");
	EXPECT_EQ(300, reloaded.Events.front().End.GetMillisecond());
	next.ExtradataIds = std::vector<uint32_t>{file.AddExtradata("role", "hero")};
	refused();
	policy.targets.push_back(Target::VSFilterMod);
	EXPECT_THROW(plan(), TargetFailure);
}

TEST(ass_file_app, optimized_export_keeps_timed_events_and_collision_order) {
	using namespace aegisub::ass;
	ScopedCatalogRoot root;
	AssFile file;
	file.LoadDefault(false);
	std::vector<int> ids;
	auto add = [&](int start, int layer, char const *text) -> AssDialogue& {
		auto row = new AssDialogue;
		row->Start = start;
		row->End = start + 40;
		row->Layer = layer;
		row->Text = text;
		file.Events.push_back(*row);
		ids.push_back(row->Id);
		return *row;
	};
	add(0, 0, R"({\t(0,40,\blur2)}A)");
	add(0, 0, R"({\fad(10,10)}A)");
	add(0, 1, R"({\k4}A)");
	add(40, 1, "A").Effect = "scroll up;0;10;2";
	add(80, 1, R"({\pos(10,10)}A)");
	add(120, 1, R"({\pos(11,10)}A)");
	add(160, 1, "A").Actor = "one";
	add(200, 1, "A").Actor = "two";
	OutputExport plan(file, {}, ids, {.targets = {Target::Libass, Target::VSFilter}, .preset = OutputPreset::Compact});
	ASSERT_EQ(ids.size(), plan.Rows().size());
	EXPECT_EQ(OutputStatus::Animation, plan.Rows()[0].status);
	EXPECT_EQ(OutputStatus::Animation, plan.Rows()[1].status);
	EXPECT_EQ(OutputStatus::Karaoke, plan.Rows()[2].status);
	EXPECT_EQ(OutputStatus::Effect, plan.Rows()[3].status);
	EXPECT_EQ(OutputStatus::Unsupported, plan.Rows()[4].status);
	for (auto const& row : plan.Rows()) EXPECT_EQ(0u, row.candidates) << row.before;
	auto path = root.root / "timing.ass";
	plan.Publish(file, {}, ids, path);
	auto result = ReadAssFileForCore(path, "UTF-8");
	ASSERT_EQ(ids.size(), result.Events.size());
	auto original = file.Events.begin();
	for (auto const& row : result.Events) {
		EXPECT_EQ(original->GetEntryData(), row.GetEntryData());
		++original;
	}
}

TEST(ass_file_app, optimized_export_distinguishes_target_rejections_from_unsupported_tags) {
	using namespace aegisub::ass;
	AssFile file;
	file.LoadDefault();
	auto& first = file.Events.front();
	first.Text = R"({\blur2.00}A<i>B</i>)";
	auto *second = new AssDialogue;
	second->Text = R"({\pos(10,10)}A)";
	file.Events.push_back(*second);
	OutputExport plan(file, {}, {first.Id, second->Id}, {.targets = LanguageTargets{}.Models()});
	ASSERT_EQ(2U, plan.Rows().size());
	auto const& rejected = plan.Rows().front();
	ASSERT_TRUE(rejected.failure);
	EXPECT_EQ(Target::VSFilter, rejected.failure->target);
	EXPECT_STREQ("unmodeled_markup", rejected.failure->what());
	EXPECT_FALSE(rejected.failure->original);
	EXPECT_FALSE(rejected.failure->candidate);
	EXPECT_EQ(first.Text.get(), rejected.after);
	EXPECT_EQ(0U, rejected.candidates);
	EXPECT_EQ(OutputStatus::Unsupported, plan.Rows().back().status);
	EXPECT_FALSE(plan.Rows().back().failure);
	EXPECT_EQ(second->Text.get(), plan.Rows().back().after);
}

TEST(ass_file_app, optimized_libass_preserves_escaped_braces_as_literal_text) {
	using namespace aegisub::ass;
	ScopedCatalogRoot root;
	AssFile file;
	file.LoadDefault();
	auto& line = file.Events.front();
	line.Text = R"(A\\{\blur1.00}B)";
	std::vector<int> ids{line.Id};
	OutputExport plan(file, {}, ids, {.targets = {Target::Libass}, .preset = OutputPreset::Compact});
	EXPECT_EQ(OutputStatus::Unsupported, plan.Rows().front().status);
	EXPECT_EQ(0u, plan.Rows().front().candidates);
	auto path = root.root / "literal.ass";
	plan.Publish(file, {}, ids, path);
	auto loaded = ReadAssFileForCore(path, "UTF-8");
	EXPECT_EQ(line.Text.get(), loaded.Events.front().Text.get());
}

TEST(ass_file_app, optimized_presets_protect_sources_and_refuse_conflicts) {
	using namespace aegisub::ass;
	AssFile file;
	file.LoadDefault();
	auto& line = file.Events.front();
	line.Text = R"({\blur1\blur2.00\bord3\xbord3}ABC)";
	std::vector<int> ids{line.Id};
	ExportSettings settings{.targets = {Target::Libass}, .preset = OutputPreset::PreserveSources};
	auto plan = [&] { return OutputExport(file, {}, ids, settings); };
	EXPECT_EQ(R"({\blur1\blur2\bord3\xbord3}ABC)", plan().Rows().front().after);
	settings.preset = OutputPreset::Editable;
	EXPECT_EQ(R"({\blur2\bord3\xbord3}ABC)", plan().Rows().front().after);
	settings.preset = OutputPreset::Compact;
	EXPECT_EQ(R"({\blur2\bord3}ABC)", plan().Rows().front().after);
	settings.protected_sources = field::Blur;
	EXPECT_EQ(R"({\blur1\blur2.00\bord3}ABC)", plan().Rows().front().after);
	settings.budget = {.metric = OutputMetric::TotalBlurPixels, .limit = 1};
	EXPECT_THROW(plan(), std::invalid_argument);
	line.Text = "plain";
	EXPECT_THROW(plan(), std::invalid_argument);
	settings.budget = {};
	settings.targets.clear();
	EXPECT_THROW(plan(), std::invalid_argument);
	settings.targets = {Target::VSFilter, Target::VSFilter};
	EXPECT_THROW(plan(), std::invalid_argument);
	settings.targets = {Target::VSFilterMod};
	EXPECT_THROW(plan(), std::invalid_argument);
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
