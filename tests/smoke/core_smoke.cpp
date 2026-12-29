#include "../support/ass_language_cases.h"
#include "ass/document_edit.h"
#include "ass/output_export.h"
#include "ass/style_match.h"
#include "ass_io_core.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_file_app.h"
#include "ass_style.h"
#include "audio_provider_factory.h"
#include "export_framerate_transform.h"
#include "libass_runtime.h"
#include "motion_track/geometry_preview.h"
#include "options.h"
#include "presentation/subtitle_grid_query_service.h"
#include "provider_index_cache.h"
#include "include/aegisub/subtitles_provider.h"
#include "include/aegisub/video_provider.h"
#include "subtitle_format.h"
#include "ui_services.h"
#include "video_frame.h"
#include "video_session_core_ops.h"
#include "video_provider_manager.h"

#include <libaegisub/dispatch.h>
#include <libaegisub/audio/provider.h>
#include <libaegisub/fs.h>
#include <libaegisub/option.h>
#include <libaegisub/path.h>
#include <libaegisub/vfr.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <random>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>

namespace {

class ScopedFile {
	std::filesystem::path path;

public:
	explicit ScopedFile(std::filesystem::path path) : path(std::move(path)) { }
	~ScopedFile() {
		std::error_code ec;
		std::filesystem::remove(path, ec);
	}

	std::filesystem::path const& get() const { return path; }
};

std::filesystem::path MakeTempAssPath() {
	auto const stamp = std::chrono::steady_clock::now().time_since_epoch().count();
	return std::filesystem::temp_directory_path() / ("aegisub_core_smoke_" + std::to_string(stamp) + ".ass");
}

std::filesystem::path MakeTempTxtPath() {
	auto const stamp = std::chrono::steady_clock::now().time_since_epoch().count();
	return std::filesystem::temp_directory_path() / ("aegisub_core_smoke_" + std::to_string(stamp) + ".txt");
}

constexpr char kCoreSmokeOptionDefaults[] = R"({
	"Audio" : {
		"Cache" : {
			"HD" : {
				"Location" : "default"
			},
			"Type" : 0
		},
		"Provider" : "Dummy"
	},
	"Subtitle" : {
		"Default Resolution" : {
			"Auto" : true,
			"Width" : 640,
			"Height" : 480
		},
		"Provider" : "libass"
	},
	"Subtitle Format" : {
		"EBU STL" : {
			"Display Standard" : 0,
			"Inclusive End Times" : true,
			"Line Wrapping Mode" : 1,
			"Max Line Length" : 42,
			"TV Standard" : 0,
			"Text Encoding" : 0,
			"Timecode Offset" : {
				"H" : 0,
				"M" : 0,
				"S" : 0,
				"F" : 0
			},
			"Translate Alignments" : true
		},
		"TXT" : {
			"Default Style Catalog" : ""
		}
	},
	"Tool" : {
		"Import" : {
			"Text" : {
				"Actor Separator" : ":",
				"Comment Starter" : "#",
				"Include Blank" : false
			}
		}
	},
	"Timing" : {
		"Default Duration" : 2000
	},
	"Video" : {
		"Provider" : "Dummy"
	}
})";

constexpr char kCoreSmokePartialOptionDefaults[] = R"({
	"Subtitle" : {
	}
})";

class ScopedCoreSmokeOptions {
	agi::Options options;
	agi::Options *previous = nullptr;

public:
	ScopedCoreSmokeOptions()
	: options("", kCoreSmokeOptionDefaults, agi::Options::FLUSH_SKIP)
	, previous(config::opt) {
		config::opt = &options;
	}

	~ScopedCoreSmokeOptions() {
		config::opt = previous;
	}
};

class ScopedCoreSmokePartialOptions {
	agi::Options options;
	agi::Options *previous = nullptr;

public:
	ScopedCoreSmokePartialOptions()
	: options("", kCoreSmokePartialOptionDefaults, agi::Options::FLUSH_SKIP)
	, previous(config::opt) {
		config::opt = &options;
	}

	~ScopedCoreSmokePartialOptions() {
		config::opt = previous;
	}
};

class ScopedNullCoreSmokeOptions {
	agi::Options *previous = nullptr;

public:
	ScopedNullCoreSmokeOptions()
	: previous(config::opt) {
		config::opt = nullptr;
	}

	~ScopedNullCoreSmokeOptions() {
		config::opt = previous;
	}
};

class ScopedNullCoreSmokeRuntime {
	agi::Options *previous_options = nullptr;
	agi::Path *previous_path = nullptr;

public:
	ScopedNullCoreSmokeRuntime()
	: previous_options(config::opt)
	, previous_path(config::path) {
		config::opt = nullptr;
		config::path = nullptr;
	}

	~ScopedNullCoreSmokeRuntime() {
		config::opt = previous_options;
		config::path = previous_path;
	}
};

class ScopedUnresolvedCoreSmokeLocalPath {
	agi::Path path;
	agi::Path *previous_path = nullptr;

public:
	ScopedUnresolvedCoreSmokeLocalPath()
	: previous_path(config::path) {
		path.SetToken("?local", "");
		config::path = &path;
	}

	~ScopedUnresolvedCoreSmokeLocalPath() {
		config::path = previous_path;
	}
};

class ScopedCoreSmokeDispatch {
	std::thread::id main_thread_id = std::this_thread::get_id();

public:
	ScopedCoreSmokeDispatch() {
		agi::dispatch::Init(
			[](agi::dispatch::Thunk thunk) {
				if (thunk)
					thunk();
			},
			[this] {
				return std::this_thread::get_id() == main_thread_id;
			});
	}

	~ScopedCoreSmokeDispatch() {
		agi::dispatch::Shutdown();
	}
};

void WriteSmokeAss(std::filesystem::path const& path) {
	std::ofstream file(path, std::ios::binary);
	if (!file)
		throw std::runtime_error("failed to create smoke ASS file");

	file <<
		"[Script Info]\n"
		"ScriptType: v4.00+\n"
		"\n"
		"[V4+ Styles]\n"
		"Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, "
		"Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, "
		"Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
		"Style: Default,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H80000000,"
		"0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n"
		"\n"
		"[Events]\n"
		"Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
		"Dialogue: 0,0:00:01.00,0:00:02.50,Default,Actor,0000,0000,0000,,Hello core\n"
		"Comment: 1,0:00:03.00,0:00:04.00,Default,,0000,0000,0000,fx,Hidden note\n";
}

void WriteSmokeTxt(std::filesystem::path const& path) {
	std::ofstream file(path, std::ios::binary);
	if (!file)
		throw std::runtime_error("failed to create smoke TXT file");

	file <<
		"Alice: Hello from TXT\n"
		"# Internal note\n"
		"\n"
		"Bob: Second line\n";
}

size_t RunEbuTimecodeSmoke(AssFile const& source, std::filesystem::path const& artifact_directory) {
	ScopedCoreSmokeOptions options;
	AssFile file(source);
	auto& first = file.Events.front();
	first.Start = 1000;
	first.End = 2400;
	first.Text = "{\\i1}" + std::string(36, 'A') + "\\N" + std::string(36, 'B') + "\\N" + std::string(36, 'C') + "\\N" + std::string(36, 'D');
	for (auto const& times : std::array<std::array<int, 2>, 2>{{{5000, 6200}, {12000, 13600}}}) {
		auto *line = new AssDialogue(first);
		line->Start = times[0];
		line->End = times[1];
		line->Text = times[0] == 5000 ? "Second cue after rollover" : "Third cue with a distinct interval";
		file.Events.push_back(*line);
	}

	using Timecode = std::array<unsigned char, 4>;
	struct Scenario {
		char const *name;
		int standard;
		Timecode offset;
		char const *tcp;
		char const *tcf;
		char const *dfc;
		std::array<Timecode, 3> in;
		std::array<Timecode, 3> inclusive_out;
		std::array<Timecode, 3> exclusive_out;
	};
	std::array<Scenario, 2> const scenarios{{{.name = "pal25",
											  .standard = 2,
											  .offset = {1, 2, 3, 17},
											  .tcp = "01020317",
											  .tcf = "01020417",
											  .dfc = "STL25.01",
											  .in = {{{1, 2, 4, 17}, {1, 2, 8, 17}, {1, 2, 15, 17}}},
											  .inclusive_out = {{{1, 2, 6, 1}, {1, 2, 9, 21}, {1, 2, 17, 6}}},
											  .exclusive_out = {{{1, 2, 6, 2}, {1, 2, 9, 22}, {1, 2, 17, 7}}}},
											 {.name = "ntsc-drop",
											  .standard = 4,
											  .offset = {0, 9, 59, 17},
											  .tcp = "00095917",
											  .tcf = "00100016",
											  .dfc = "STL30.01",
											  .in = {{{0, 10, 0, 16}, {0, 10, 4, 16}, {0, 10, 11, 16}}},
											  .inclusive_out = {{{0, 10, 1, 27}, {0, 10, 5, 21}, {0, 10, 13, 3}}},
											  .exclusive_out = {{{0, 10, 1, 28}, {0, 10, 5, 22}, {0, 10, 13, 4}}}}}};
	std::filesystem::create_directories(artifact_directory);
	std::ofstream report(artifact_directory / "fields.txt", std::ios::trunc);
	if (!report)
		throw std::runtime_error("failed to create EBU timecode field report");
	auto write_timecode = [&](Timecode const& tc) {
		for (size_t i = 0; i < tc.size(); ++i)
			report << (i ? ":" : "") << static_cast<unsigned int>(tc[i]);
	};
	size_t total_bytes = 0;
	for (auto const& scenario : scenarios) {
		OPT_SET("Subtitle Format/EBU STL/TV Standard")->SetInt(scenario.standard);
		std::array<char const *, 4> const fields{"H", "M", "S", "F"};
		for (size_t i = 0; i < fields.size(); ++i)
			OPT_SET(std::string("Subtitle Format/EBU STL/Timecode Offset/") + fields[i])->SetInt(scenario.offset[i]);
		for (bool inclusive : {true, false}) {
			OPT_SET("Subtitle Format/EBU STL/Inclusive End Times")->SetBool(inclusive);
			auto const name = std::string(scenario.name) + (inclusive ? "-inclusive" : "-exclusive");
			auto const path = artifact_directory / (name + ".stl");
			auto const *writer = SubtitleFormat::GetWriter(path);
			if (!writer)
				throw std::runtime_error("EBU STL writer was not registered");
			writer->WriteFile(&file, path, agi::vfr::Framerate(), "");
			std::ifstream input(path, std::ios::binary);
			std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
			if (!input || bytes.size() != 1024 + 4 * 128)
				throw std::runtime_error(name + ": unexpected STL size or extension block count");
			total_bytes += bytes.size();
			auto const tcp = bytes.substr(256, 8);
			auto const tcf = bytes.substr(264, 8);
			auto const dfc = bytes.substr(3, 8);
			report << name << " bytes=" << bytes.size() << " TCP=" << tcp << " expected=" << scenario.tcp
				   << " TCF=" << tcf << " expected=" << scenario.tcf << " DFC=" << dfc << " expected=" << scenario.dfc << '\n';
			bool matches = tcp == scenario.tcp && tcf == scenario.tcf && dfc == scenario.dfc;
			std::array<size_t, 4> const cue_numbers{0, 0, 1, 2};
			std::array<unsigned char, 4> const extension_numbers{0, 255, 255, 255};
			for (size_t block = 0; block < cue_numbers.size(); ++block) {
				auto const pos = 1024 + block * 128;
				auto const cue = cue_numbers[block];
				Timecode in{}, out{};
				for (size_t i = 0; i < 4; ++i) {
					in[i] = static_cast<unsigned char>(bytes[pos + 5 + i]);
					out[i] = static_cast<unsigned char>(bytes[pos + 9 + i]);
				}
				auto const& expected_out = inclusive ? scenario.inclusive_out[cue] : scenario.exclusive_out[cue];
				report << "  block=" << block << " cue=" << cue
					   << " SN=" << (static_cast<unsigned char>(bytes[pos + 1]) + 256 * static_cast<unsigned char>(bytes[pos + 2]))
					   << " EBN=" << static_cast<unsigned int>(static_cast<unsigned char>(bytes[pos + 3])) << " TCI=";
				write_timecode(in);
				report << " expected=";
				write_timecode(scenario.in[cue]);
				report << " TCO=";
				write_timecode(out);
				report << " expected=";
				write_timecode(expected_out);
				report << '\n';
				matches = matches && in == scenario.in[cue] && out == expected_out && static_cast<unsigned char>(bytes[pos + 1]) == cue && bytes[pos + 2] == 0 && static_cast<unsigned char>(bytes[pos + 3]) == extension_numbers[block];
			}
			report.flush();
			if (!report)
				throw std::runtime_error("failed to write EBU timecode field report");
			if (!matches)
				throw std::runtime_error(name + ": STL fields differ from independent timecode expectations");
		}
	}
	return total_bytes;
}

void CheckMillisecondBoundary(SubtitlesProvider& provider) {
	AssFile script;
	script.LoadDefault();
	script.SetScriptInfo("PlayResX", "640");
	script.SetScriptInfo("PlayResY", "360");
	auto& line = script.Events.front();
	line.End = 2000;
	auto render = [&](char const *text, int ms) {
		line.Text = text;
		provider.LoadSubtitles(&script);
		VideoFrame frame{.data = std::vector<unsigned char>(640 * 360 * 4), .width = 640, .height = 360, .pitch = 640 * 4, .flipped = false};
		provider.DrawSubtitles(frame, ms / 1000.);
		return std::move(frame.data);
	};
	auto left = render(R"({\pos(80,80)}A)", 1000);
	auto right = render(R"({\pos(400,80)}A)", 1000);
	auto blank = [](auto const& pixels) { return std::ranges::none_of(pixels, [](auto byte) { return byte != 0; }); };
	if (blank(left) || blank(right) || left == right) throw std::runtime_error(provider.GetDebugName() + " indistinguishable position controls");
	for (int ms : {999, 1000, 1001}) {
		if (render(ass_cases::EqualMove, ms) != (ms <= 1000 ? left : right))
			throw std::runtime_error(provider.GetDebugName() + " wrong anchor at " + std::to_string(ms));
	}
	if (render(R"({\move(80,80,400,80,999.99999999999999999,1000)}A)", 1000) != right)
		throw std::runtime_error(provider.GetDebugName() + " rounded a move endpoint");
	std::cout << provider.GetDebugName() << " matched 999, 1000 and 1001 ms\n";
}

void CheckSerializedAliases(SubtitlesProvider& provider) {
	using namespace aegisub::ass;
	for (bool rounding : {false, true}) {
		AssFile script;
		script.LoadDefault();
		script.SetScriptInfo("ScaledBorderAndShadow", "yes");
		// A black outline disappears on the zero-filled frame.
		script.Styles.front().outline = agi::Color(0, 255, 0);
		script.Styles.front().UpdateData();
		auto& first = script.Events.front();
		first.Style = "Alt";
		first.Text = "XYZ";
		first.Start = 1000;
		first.End = 2000;
		auto row = new AssDialogue;
		row->End = 1000;
		row->Row = 1;
		script.Events.push_back(*row);
		for (int i : {0, 1}) {
			auto alt = new AssStyle;
			alt->name = "Alt";
			alt->outline_w = 5;
			alt->spacing = !rounding && !i ? -3 : 0;
			alt->fontsize = rounding && i ? 40.0001 : 40;
			alt->UpdateData();
			script.Styles.push_back(*alt);
		}
		auto render = [&] {
			provider.LoadSubtitles(&script);
			VideoFrame frame{.data = std::vector<unsigned char>(640 * 360 * 4), .width = 640, .height = 360, .pitch = 640 * 4, .flipped = false};
			provider.DrawSubtitles(frame, 0.5);
			return std::move(frame.data);
		};
		row->Text = R"({\bord2}ABC)";
		auto expected = render();
		row->Text = R"({\bord5}ABC)";
		if (expected == render()) throw std::runtime_error("indistinguishable border controls");
		row->Text = R"({\rAlt2}ABC)";
		if (render() != expected) throw std::runtime_error(provider.GetDebugName() + " unexpected Alt2 alias");
		LineVersion version{.document = 1, .revision = 1, .line = row->Id};
		ScalarRequest request{.line = row->Id, .source = row->Text.get(), .text = {.start = row->Text.get().rfind('B'), .length = 1}, .name = "bord", .argument = "4"};
		ScalarGrant grant{.version = version, .allowed = request.text, .name = "bord"};
		try {
			PlanScalars(script, version, {Target::VSFilter}, {&row->Id, 1}, {&grant, 1}, {&request, 1});
			throw std::runtime_error("authorized restoration from a missing alias");
		}
		catch (TargetFailure const& error) {
			if (std::string_view(error.what()) != "unknown_reset") throw;
		}
		version.line = first.Id;
		try {
			FontEdit edit(script, version, LanguageTargets{}.Models(), {first.Id}, "Courier New");
			throw std::runtime_error("authorized a shared edit with different style targets");
		}
		catch (std::invalid_argument const& error) {
			if (std::string_view(error.what()) != "different_styles") throw;
		}
		if (render() != expected) throw std::runtime_error("unselected text changed");
	}
	std::cout << provider.GetDebugName() << " matched both serialized alias controls\n";
}

// Count only the nominated command in a successful renderer control. A tag
// in the reference, negative or drawing setup cannot fill a missing case.
class FormCoverage {
	std::set<std::string> missing{
		"t/1", "t/2", "t/3", "t/4", "move/4", "move/6", "fad/2", "fad/7", "fade/2", "fade/7",
		"clip/1", "clip/2", "clip/4", "iclip/1", "iclip/2", "iclip/4", "pos/2", "pos/3", "org/2", "org/4", "org/6",
		"moves3/6", "moves3/8", "moves4/8", "moves4/10", "mover/8", "mover/10", "movevc/2", "movevc/4", "movevc/6",
		"jitter/4", "jitter/5", "jitter/6", "distort/6", "lua/*",
		"1img/1", "1img/3", "2img/1", "2img/3", "3img/1", "3img/3", "4img/1", "4img/3",
		"1vc/4", "2vc/4", "3vc/4", "4vc/4", "1va/4", "2va/4", "3va/4", "4va/4"};
	std::set<std::string_view> scalars{
		"blur", "bord", "alpha", "xbord", "ybord", "1a", "2a", "3a", "4a", "c", "1c", "2c", "3c", "4c",
		"r", "fs", "fn", "fe", "b", "i", "u", "s", "be", "blend", "rnd", "rndx", "rndy", "rndz", "rnds",
		"xblur", "yblur", "fshp", "fsvp", "frs", "z", "ortho", "fsp", "fscx", "fscy", "fsc", "frx", "fry",
		"frz", "fr", "fax", "fay", "shad", "xshad", "yshad", "k", "K", "kf", "ko", "kt", "p", "pbo", "q", "an", "a"};
	aegisub::ass::Target target;
	AssFile& script;
	std::ofstream report;

	void Evidence(std::string_view id, aegisub::ass::Snapshot const& tree, aegisub::ass::Operation const& op, int ms) {
		using namespace aegisub::ass;
		auto event = InspectEvent(script, script.Events.front(), tree, target);
		event.context.storage_width = 640;
		event.context.storage_height = 360;
		event.context.images.emplace_back("tests/fixtures/ass-language/tile.png", true);
		auto evaluation = event.At(ms);
		auto const& tag = tree->Tags().at(op.node);
		auto impact = evaluation.Affected(op.node);
		if (op.binding == Binding::Ignored && !impact.NoEffect()) {
			throw std::runtime_error("ignored command has impact in " + tree->Source());
		}
		if ((op.binding == Binding::Exact || op.binding == Binding::Compatible) && impact.ranges.empty()) {
			throw std::runtime_error("missing sample impact for " + std::string(id) + " in " + tree->Source());
		}
		constexpr std::string_view bindings[]{"exact", "compatible", "unknown", "ambiguous", "invalid", "unsupported", "ignored"};
		constexpr std::string_view states[]{"known", "missing_context", "unsupported", "ambiguous", "invalid"};
		constexpr std::string_view coverage[]{"static", "point", "unresolved"};
		report << id << '\t' << ms << '\t' << tag.span.start << '\t' << tag.span.length << '\t' << op.definition->name << '\t'
			<< bindings[static_cast<size_t>(op.binding)] << '\t' << tag.editable << '\t' << impact.reads << '\t' << impact.writes << '\t'
			<< states[static_cast<size_t>(impact.state)] << '\t';
		for (auto const& range : impact.ranges) {
			report << range.text.start << '+' << range.text.length << ':' << range.field << ':' << states[static_cast<size_t>(range.state)]
				<< ':' << coverage[static_cast<size_t>(range.coverage)] << ':' << range.reason << ';';
		}
		report << '\t' << tree->Source() << '\n';
	}

public:
	FormCoverage(aegisub::ass::Target target, AssFile& script, std::filesystem::path const& directory) : target(target), script(script) {
		report.exceptions(std::ios::badbit | std::ios::failbit);
		report.open(directory / "forms.tsv");
		report << "form\tms\tstart\tlength\tbound\tbinding\teditable\treads\twrites\timpact\tranges\tinput\n";
		using namespace aegisub::ass;
		auto scalar_names = scalars;
		std::set<std::string_view> names;
		for (auto const& id : missing) names.insert(std::string_view(id).substr(0, id.find('/')));
		for (auto const& def : Definitions()) {
			if (def.shape != Shape::Function && def.shape != Shape::Transform) {
				if (!scalar_names.erase(def.name)) throw std::runtime_error("unlisted scalar " + std::string(def.name));
				continue;
			}
			if (!names.erase(def.name)) throw std::runtime_error("unlisted ASS function " + std::string(def.name));
		}
		if (!scalar_names.empty() || scalars.size() != 59) throw std::runtime_error("incomplete scalar inventory");
		if (!names.empty() || missing.size() != 51) throw std::runtime_error("incomplete ASS function inventory");
	}

	void Record(std::string const& text, std::string_view selected = {}, int ms = 500, size_t start = 0) {
		using namespace aegisub::ass;
		auto tree = ParseDialogueText(text);
		for (auto const& op : Bind(*tree, target)) {
			auto const& tag = tree->Tags()[op.node];
			auto name = tree->Slice(tag.name);
			if (tag.span.start < start || tag.parent || tag.slots.empty() || (!selected.empty() && selected != name)) continue;
			auto n = tag.slots.size();
			std::string id(name);
			id.append("/").append(name == "lua" ? "*" : std::to_string(n));
			auto expected = name == "lua" ? Binding::Unsupported : Binding::Exact;
			auto bound = name;
			if (target != Target::VSFilterMod) {
				if (name.starts_with("move") && name != "move") {
					bound = "move";
					expected = n == 4 || n == 6 ? Binding::Compatible : Binding::Invalid;
				}
				else if ((name == "org" || name == "pos") && n != 2) expected = Binding::Invalid;
				else if (name == "lua" || name == "jitter" || name == "distort" || name.ends_with("img") || name.ends_with("vc") || name.ends_with("va"))
					expected = Binding::Ignored;
			}
			if (!op.definition || op.definition->name != bound || op.binding != expected || tag.editable || op.definition->Writable())
				throw std::runtime_error(std::string("unexpected binding for ").append(id).append(" in ").append(text));
			if (missing.erase(id) != 0) {
				Evidence(id, tree, op, ms);
			}
			return;
		}
		throw std::runtime_error("missing command in " + text);
	}

	void RecordScalar(std::string const& text, std::string_view name, int ms = 500) {
		using namespace aegisub::ass;
		auto tree = ParseDialogueText(text);
		auto operations = Bind(*tree, target);
		Operation const *selected = nullptr;
		for (auto const& op : operations) {
			auto const& tag = tree->Tags()[op.node];
			auto authored = tree->Slice(tag.name);
			bool random = name.starts_with("rnd");
			bool scale = name == "fsc" && authored != name;
			if (random || scale) authored = authored.substr(0, authored.find_first_of("0123456789"));
			if (authored != name) continue;
			auto bound = name;
			auto expected = random || scale ? Binding::Compatible : Binding::Exact;
			if (target != Target::VSFilterMod) {
				if (random) bound = "r";
				else if (name == "fshp" || name == "fsvp") bound = "fs";
				else if (name == "frs") bound = "fr";
				else if (name == "blend") bound = "b";
				else if (name == "z" || name == "ortho" || name == "xblur" || name == "yblur") expected = Binding::Ignored;
				if (bound != name) expected = Binding::Compatible;
			}
			if (!op.definition || op.definition->name != bound || op.binding != expected)
				throw std::runtime_error("unexpected scalar binding in " + text);
			bool editable = ass_cases::WritableScalar(name) && tag.argument.length != 0;
			if (tag.editable != editable || op.definition->Writable() != ass_cases::WritableScalar(bound)) {
				throw std::runtime_error("unexpected scalar editability in " + text);
			}
			// Reset controls exercise the final run write. Line and cursor controls use their first occurrence.
			selected = &op;
			if (op.definition->scope != Scope::Run) {
				break;
			}
		}
		if (!selected) {
			throw std::runtime_error("missing scalar command in " + text);
		}
		if (scalars.erase(name) != 0) {
			Evidence(name, tree, *selected, ms);
		}
	}

	void Verify() {
		report.close();
		if (!scalars.empty()) throw std::runtime_error("missing scalar control for " + std::string(*scalars.begin()));
		if (!missing.empty()) throw std::runtime_error("missing renderer control for " + *missing.begin());
	}
};

std::set<int> FrameTimes() {
	// Include every frame of 25 fps and alternating 33/50 ms timelines.
	std::set<int> times{0, 1, 500, 999, 1000, 1001, 1500, 1999, 2000, 2001, 2500, 2999, 3000, 3001};
	for (int ms = 0; ms < 3000; ms += 40) times.insert(ms);
	for (int ms = 0; ms < 3000; ms += 83) {
		times.insert(ms);
		if (ms + 33 < 3000) times.insert(ms + 33);
	}
	return times;
}

auto RenderControl(SubtitlesProvider& provider, AssFile& file, int ms, unsigned char background) {
	provider.LoadSubtitles(&file);
	VideoFrame frame{.data = std::vector<unsigned char>(640 * 360 * 4, background), .width = 640, .height = 360, .pitch = 640 * 4, .flipped = false};
	provider.DrawSubtitles(frame, ms / 1000.);
	// BGRX leaves the fourth byte unspecified. Compare compositing on both backgrounds.
	for (size_t i = 3; i < frame.data.size(); i += 4) {
		frame.data[i] = 0;
	}
	return std::move(frame.data);
}

std::string MotionDrawing(int x, double y) {
	return std::format(R"({{\an7\pos({},{})\p1}}m 0 0 l 80 0 80 40 0 40)", x, y);
}

void CheckMotionFrames(SubtitlesProvider& provider, AssFile& control, AssFile& saved, bool exact, std::filesystem::path const& path) {
	for (int frame = 0; frame < 8; ++frame) {
		int ms = 100 * frame;
		int x = 80 + (7 * frame);
		int y = 80 + (14 * frame);
		// Both CSRI builds distinguish 121.875 from the ideal 122 at 300 ms.
		bool truncated = !exact && frame == 3 && provider.GetDebugName() != "libass";
		double expected_y = truncated ? 121.875 : y;
		for (auto background : std::array<unsigned char, 2>{0, 255}) {
			auto actual = RenderControl(provider, saved, ms, background);
			control.Events.front().Text = MotionDrawing(x, expected_y);
			auto expected = RenderControl(provider, control, ms, background);
			if (truncated) {
				control.Events.front().Text = MotionDrawing(x, y);
				if (actual == RenderControl(provider, control, ms, background)) {
					throw std::runtime_error("indistinguishable motion grid control");
				}
			}
			control.Events.front().Text = MotionDrawing(x + 1, expected_y);
			bool invisible = expected == RenderControl(provider, control, ms, background);
			if (actual != expected || invisible) {
				throw std::runtime_error(std::format("{} {} at {} ms on {}: {}", provider.GetDebugName(), path.filename().string(), ms,
					background, invisible ? "invisible motion control" : "motion mismatch"));
			}
		}
	}
}

aegisub::motion_track::GeometryPreview CheckMotionPreview(AssFile& file, aegisub::motion_track::MotionTrackApplySource& source,
	aegisub::motion_track::ApplyPlanInput const& input, size_t compact_events) {
	using namespace aegisub::motion_track;
	auto preview = PreviewGeometry(file, source, input, {}, aegisub::ass::OutputRank::Bytes);
	if (preview.verified.size() != 2) {
		throw std::runtime_error("missing motion preview candidate");
	}
	for (auto mode : {ApplyMode::Exact, ApplyMode::Compact}) {
		auto copy = std::ranges::find(preview.verified, mode, &GeometryCopy::mode);
		bool exact = mode == ApplyMode::Exact;
		if (copy == preview.verified.end() || copy->events != (exact ? 8U : compact_events) ||
			copy->errors.size() != 2 || copy->errors.front().target != aegisub::ass::Target::Libass ||
			copy->errors.back().target != aegisub::ass::Target::VSFilter) {
			throw std::runtime_error("unexpected motion coverage");
		}
		double limit = exact ? 0.05 : input.options.compact_epsilon;
		for (auto const& error : copy->errors) {
			if (error.corners != 32 || error.frame < 0 || error.frame >= input.video_frame_count ||
				!(error.pixels >= 0 && error.pixels <= limit)) {
				throw std::runtime_error("motion preview outside grid budget");
			}
		}
	}
	return preview;
}

void CheckMotionCopies(SubtitlesProvider& provider, AssFile const& script, std::filesystem::path const& directory) {
	using namespace aegisub::motion_track;
	AssFile file(script);
	file.Styles.front().outline_w = 0;
	// A white drawing without an outline hides the shifted control on white.
	file.Styles.front().primary = agi::Color(0, 255, 0);
	file.Styles.front().UpdateData();
	auto& line = file.Events.front();
	line.Text = MotionDrawing(80, 80);
	line.End = 750;
	ApplyPlanInput input;
	input.model = TrackModel::Affine;
	input.direction_domain = input.decode_interval = {.first = 0, .last = 7};
	input.storage_width = input.script_width = 640;
	input.storage_height = input.script_height = 360;
	input.timecodes = agi::vfr::Framerate(10.0);
	input.video_frame_count = 8;
	input.origin_center_x = input.origin_center_y = 80;
	input.options.compact_epsilon = 0.075;
	for (int frame = 0; frame < input.video_frame_count; ++frame) {
		TrackSample sample;
		sample.frame = frame;
		sample.model = input.model;
		sample.status = TrackStatus::Ok;
		sample.transform.matrix[2] = 7 * frame;
		sample.transform.matrix[5] = 14 * frame;
		sample.center_x = input.origin_center_x + sample.transform.matrix[2];
		sample.center_y = input.origin_center_y + sample.transform.matrix[5];
		input.samples.push_back(sample);
	}
	MotionTrackApplySource source;
	source.Capture(file, {&line}, input.timecodes, input.video_frame_count);
	CheckMotionPreview(file, source, input, 2);
	input.options.compact_epsilon = 0.125;
	auto preview = CheckMotionPreview(file, source, input, 1);
	if (file.Events.size() != 1 || file.Events.front().Text.get() != MotionDrawing(80, 80)) {
		throw std::runtime_error("missing detached motion copies or changed source");
	}
	AssFile control(file);
	for (auto const& copy : preview.verified) {
		bool exact = copy.mode == ApplyMode::Exact;
		if (!exact && (copy.errors.back().frame != 3 || copy.errors.back().pixels != input.options.compact_epsilon)) {
			throw std::runtime_error("missing VSFilter motion grid boundary");
		}
		auto path = directory / (exact ? "exact-motion.ass" : "compact-motion.ass");
		WriteAssFileForCore(copy.document.get(), path, input.timecodes, "UTF-8", {.write_extradata = true});
		auto saved = ReadAssFileForCore(path, "UTF-8");
		if (!aegisub::ass::SameScript(*copy.document, saved)) {
			throw std::runtime_error("motion copy changed on reload");
		}
		CheckMotionFrames(provider, control, saved, exact, path);
	}
}

void CheckPresetFrames(SubtitlesProvider& provider, AssFile& original, AssFile& rounded_reference, AssFile& output, char const *name, double limit) {
	for (int ms : FrameTimes()) {
		for (auto background : std::array<unsigned char, 2>{0, 255}) {
			auto baseline = RenderControl(provider, original, ms, background);
			auto actual = RenderControl(provider, output, ms, background);
			bool rounded = limit > 0 && ms < 2000;
			if ((actual != baseline) != rounded || (rounded && actual != RenderControl(provider, rounded_reference, ms, background))) {
				throw std::runtime_error(provider.GetDebugName() + " export mismatch for " + name + " at " + std::to_string(ms));
			}
		}
	}
}

void CheckOutputPresets(SubtitlesProvider& provider, AssFile const& script, std::filesystem::path const& directory) {
	using namespace aegisub::ass;
	AssFile source(script);
	auto& first = source.Events.front();
	first.Text = ass_cases::Optimize;
	first.End = 1000;
	auto *second = new AssDialogue(first);
	source.Events.push_back(*second);
	second->Start = 1000;
	second->End = 2000;
	auto *tail = new AssDialogue(*second);
	source.Events.push_back(*tail);
	tail->Start = 2000;
	tail->End = 3000;
	tail->Text = "XYZ";
	LineVersion current{.line = first.Id};
	std::vector<int> selected{first.Id, second->Id};
	AssFile original(source);
	AssFile rounded_reference(script);
	rounded_reference.Events.front().Text = R"({\xbord3\ybord3\blur1\1c&H12ABEF&}ABC)";
	auto check_export = [&](char const *name, OutputPreset preset, char const *expected, double limit = 0) {
		ExportSettings settings{.targets = LanguageTargets{}.Models(), .preset = preset};
		if (limit > 0) {
			settings.budget = {.metric = OutputMetric::TotalBlurPixels, .limit = limit};
		}
		OutputExport plan(source, current, selected, settings);
		auto path = directory / (std::string(name) + ".ass");
		auto stale = current;
		++stale.context;
		try {
			plan.Publish(source, stale, selected, path);
			throw std::runtime_error("stale export accepted");
		}
		catch (std::invalid_argument const& error) {
			if (std::string_view(error.what()) != "stale_source" || std::filesystem::exists(path)) {
				throw;
			}
		}
		plan.Publish(source, current, selected, path);
		auto output = ReadAssFileForCore(path, "utf-8");
		bool merge = preset == OutputPreset::Consolidate;
		if (plan.Rows().size() != 2 || plan.Rows().front().error != limit || plan.Rows().back().error != limit || !SameScript(source, original) ||
			output.Events.size() != (merge ? 2u : 3u) || output.Events.front().Text.get() != expected ||
			output.Events.front().End.GetMillisecond() != (merge ? 2000 : 1000) || output.Events.back().Text.get() != "XYZ") {
			throw std::runtime_error(std::string("unexpected saved preset ") + name);
		}
		CheckPresetFrames(provider, original, rounded_reference, output, name, limit);
	};
	check_export("editable", OutputPreset::Editable, R"({\bord3\xbord3\blur0.5\c&H12ABEF&}ABC)");
	check_export("compact", OutputPreset::Compact, R"({\bord3\blur0.5\c&H12ABEF&}ABC)");
	check_export("preserve", OutputPreset::PreserveSources, R"({\bord8\bord3\xbord3\blur0.5\c&H12ABEF&}ABC)");
	check_export("rounded", OutputPreset::Compact, R"({\bord3\blur1\c&H12ABEF&}ABC)", 0.5);
	check_export("consolidate", OutputPreset::Consolidate, R"({\bord3\blur0.5\c&H12ABEF&}ABC)");
}

void CheckStaticProperties(SubtitlesProvider& provider, std::filesystem::path const& directory) {
	using namespace aegisub::ass;
	AssFile script;
	script.LoadDefault();
	script.SetScriptInfo("PlayResX", "640");
	script.SetScriptInfo("PlayResY", "360");
	script.SetScriptInfo("ScaledBorderAndShadow", "yes");
	auto& style = script.Styles.front();
	style.font = "Arial";
	style.fontsize = 40;
	style.outline_w = 2;
	style.shadow_w = 0;
	style.outline = agi::Color(0, 255, 0);
	style.secondary = agi::Color(255, 255, 0);
	style.UpdateData();
	auto& line = script.Events.front();
	line.End = 2000;
	CheckMotionCopies(provider, script, directory);
	CheckOutputPresets(provider, script, directory);
	auto render = [&](std::string const& text, int ms = 500, unsigned char background = 0) {
		line.Text = text;
		return RenderControl(provider, script, ms, background);
	};
	bool mod = provider.GetDebugName() == "CSRI/vsfiltermod_textsub";
	auto target = mod ? Target::VSFilterMod : provider.GetDebugName() == "libass" ? Target::Libass : Target::VSFilter;
	FormCoverage forms(target, script, directory);
	LineVersion version{.line = line.Id};
	auto targets = LanguageTargets{}.Models();
	auto reload = [&](AssFile& candidate, std::string const& id) {
		auto path = directory / (id + ".ass");
		auto const *writer = SubtitleFormat::GetWriter(path);
		if (writer == nullptr) {
			throw std::runtime_error("missing ASS writer");
		}
		writer->WriteFile(&candidate, path, {}, "utf-8");
		auto published = ReadAssFileForCore(path, "utf-8");
		if (!SameScript(candidate, published)) {
			throw std::runtime_error("edit changed on reload for " + id);
		}
		return published;
	};
	auto publish = [&](EditBatch const& batch, std::string const& id) {
		auto original = line.Text;
		auto stale = version;
		++stale.context;
		if (!batch.Publish(script, stale, targets, {&line.Id, 1}, "Expired edit") || line.Text != original) {
			throw std::runtime_error("expired edit published for " + id);
		}
		if (batch.Publish(script, version, targets, {&line.Id, 1}, "Edit")) {
			throw std::runtime_error("publication rejected for " + id);
		}
		return reload(script, id);
	};
	auto check_frames = [&](AssFile& published, std::string const& id, std::string const& reference, std::string const& negative, std::string const& prefix = {}) {
		for (int ms : {0, 500, 1999}) {
			for (auto background : std::array<unsigned char, 2>{0, 255}) {
				auto expected = render(reference, ms, background);
				if (RenderControl(provider, published, ms, background) != expected) {
					throw std::runtime_error(provider.GetDebugName() + " published edit mismatch for " + id + " at " + std::to_string(ms));
				}
			}
		}
		// Probe normally hidden channels only after checking the unmodified published file.
		auto input = prefix + published.Events.front().Text.get();
		auto expected = render(prefix + reference);
		if (expected == render(prefix + negative) || expected != render(input)) {
			throw std::runtime_error(provider.GetDebugName() + " static edit mismatch for " + id);
		}
		return input;
	};
	// Source edits only promise a byte range. Keep the renderer controls independent of the patched spelling.
	struct ScalarCase {
		char const *name;
		char const *source;
		double value;
		char const *written;
		char const *reference;
	};
	for (auto const& sample : std::array{
		ScalarCase{.name = "blur", .source = R"({\blur1}ABC)", .value = 3, .written = R"({\blur3}ABC)", .reference = R"({\blur3.0}ABC)"},
		ScalarCase{.name = "bord", .source = R"({\bord1}ABC)", .value = 5, .written = R"({\bord5}ABC)", .reference = R"({\xbord5\ybord5}ABC)"},
		ScalarCase{.name = "alpha", .source = R"({\alpha&H20&}ABC)", .value = 128, .written = R"({\alpha&H80&}ABC)", .reference = R"({\1a&H80&\2a&H80&\3a&H80&\4a&H80&}ABC)"}}) {
		auto tree = ParseDialogueText(sample.source);
		auto handle = FindTag(tree, {.name = sample.name}).value();
		StructuredEdit insert(ParseDialogueText("ABC"));
		insert.Prepend(sample.name, sample.value);
		StructuredEdit replace(tree);
		replace.SetValue(handle, sample.value);
		StructuredEdit remove(tree);
		remove.Remove(handle);
		auto check = [&](StructuredEdit const& edit, char const *action, char const *written, char const *reference, char const *negative) {
			auto id = std::format("source-{}-{}", sample.name, action);
			line.Text = edit.Apply();
			if (line.Text.get() != written || tree->Source() != sample.source) {
				throw std::runtime_error("unexpected source patch for " + id);
			}
			auto saved = reload(script, id);
			check_frames(saved, id, reference, negative);
		};
		check(insert, "prepend", sample.written, sample.reference, "ABC");
		check(replace, "replace", sample.written, sample.reference, sample.source);
		check(remove, "remove", "{}ABC", "ABC", sample.source);
	}
	auto verify = [&](EditBatch const& batch, std::string const& id, std::string const& reference, std::string const& negative, std::string const& prefix = {}) {
		auto published = publish(batch, id);
		return check_frames(published, id, reference, negative, prefix);
	};
	for (auto const& sample : ass_cases::Properties) {
		line.Text = "ABC";
		EditBatch batch(version, targets);
		batch.Property(script, line, ParseDialogueText(line.Text.get()), {.start = 0, .length = 3}, sample.name, sample.value);
		auto input = verify(batch, std::string("property-") + sample.name, sample.reference, "ABC", sample.probe);
		forms.RecordScalar(input, sample.name);
	}
	line.Text = "ABC";
	EditBatch local(version, targets);
	local.Property(script, line, ParseDialogueText(line.Text.get()), {.start = 1, .length = 1}, "blur", "3");
	verify(local, "local-blur", R"(A{\blur3}B{\blur0}C)", R"(A{\blur3}BC)");

	auto border = [&](BorderIntent intent, char const *id, char const *reference, char const *negative) {
		line.Text = ass_cases::StaticBorder;
		EditBatch batch(version, targets);
		batch.Border(script, line, ParseDialogueText(line.Text.get()), intent, 3);
		verify(batch, id, reference, negative);
	};
	border(BorderIntent::Source, "border-source", R"({\xbord5\ybord3}ABC)", R"({\bord3}ABC)");
	border(BorderIntent::Both, "border-both", R"({\xbord3\ybord3}ABC)", R"({\xbord3\ybord2}ABC)");
	border(BorderIntent::Horizontal, "border-x", R"({\xbord3\ybord2}ABC)", R"({\bord3}ABC)");

	for (bool adopt : {false, true}) {
		line.Text = ass_cases::S03;
		auto positions = EditBatch::Positions(script, line, ParseDialogueText(line.Text.get()), line.Text.get().rfind("pos"), version, targets);
		if (!positions) {
			throw std::runtime_error("missing position candidates");
		}
		constexpr auto right = R"({\an7\pos(500,300)}ABC)";
		if (adopt) {
			verify(positions->adopt, "adopt-position", right, ass_cases::S03);
		}
		else {
			verify(positions->keep, "keep-position", ass_cases::S03, right);
		}
	}

	line.Text = R"({\blur0\t(100,900,1,\blur4)}ABC)";
	EditBatch timed(version, targets);
	timed.BlurTransform(script, line, ParseDialogueText(line.Text.get()), "200,1000,2,8");
	auto animation = publish(timed, "blur-window");
	// Independent quadratic control, sampled on both schedules and around each endpoint.
	auto times = FrameTimes();
	times.insert({99, 100, 101, 199, 200, 201, 600, 899, 900, 901});
	for (int ms : times) {
		if (ms >= 2000) {
			break;
		}
		auto elapsed = std::clamp(ms - 200, 0, 800);
		auto radius = std::format("{:.7f}", elapsed * elapsed / 80000.0);
		for (auto background : std::array<unsigned char, 2>{0, 255}) {
			auto actual = RenderControl(provider, animation, ms, background);
			if (actual != render("{\\blur" + radius + "}ABC", ms, background)) {
				throw std::runtime_error(provider.GetDebugName() + " blur curve mismatch at " + std::to_string(ms));
			}
			if (ms == 600 && actual == render(R"({\blur4}ABC)", ms, background)) {
				throw std::runtime_error("indistinguishable linear blur control");
			}
		}
	}

	auto check = [&](char const *input, char const *reference, char const *negative, int ms = 500) {
		auto expected = render(reference, ms);
		if (expected == render(negative, ms) || render(input, ms) != expected)
			throw std::runtime_error(provider.GetDebugName() + " control mismatch at " + std::to_string(ms) + " ms for " + input);
	};
	auto scalar = [&](std::string_view name, char const *input, char const *reference, char const *negative) {
		check(input, reference, negative);
		forms.RecordScalar(input, name);
	};
	auto dialect = [&](char const *input, char const *standard, char const *extension, std::string_view name = {}) {
		check(input, mod ? extension : standard, mod ? standard : extension);
		if (!name.empty()) forms.RecordScalar(input, name);
	};
	if (!mod) {
		auto material = [&](std::string const& input, std::string const& reference, std::string const& negative) {
			check(input.c_str(), reference.c_str(), negative.c_str());
			forms.Record(input);
		};
		auto plain = [&](std::string prefix, std::string const& channel, char const *body) {
			auto reference = prefix + "}" + body;
			prefix += channel;
			auto negative = prefix + "c&H0000FF&}" + body;
			auto translucent = prefix + "a&H80&}" + body;
			material(prefix + "vc(&H0000FF&,&H0000FF&,&H0000FF&,&H0000FF&)}" + body, reference, negative);
			material(prefix + "va(&H80&,&H80&,&H80&,&H80&)}" + body, reference, translucent);
			prefix += "img(tests/fixtures/ass-language/tile.png";
			for (auto suffix : {")}", ",1,0)}"})
				material(prefix + suffix + body, reference, negative);
		};
		plain(R"({\bord0)", R"(\1)", "ABC");
		plain(R"({\k100}A{\k100)", R"(\2)", "BC");
		plain(R"({\bord6)", R"(\3)", "ABC");
		plain(R"({\shad8\4c&H00FF00&)", R"(\4)", "ABC");
	}
	else {
		// Sample opaque interiors. Mod gradient alpha loses one level even for solid red.
		auto sample = [&](std::string const& tags, int x, int y, std::array<unsigned char, 3> expected) {
			constexpr char prefix[] = R"({\an7\pos(160,120)\bord0\shad0\p1\1c&H00FF00&)";
			auto input = prefix + tags + "}m 0 0 l 80 0 80 40 0 40";
			auto pixels = render(input);
			if (!std::ranges::equal(expected, std::span(pixels).subspan((y * 640 + x) * 4, 3)))
				throw std::runtime_error("Mod gradient mismatch for " + tags);
			forms.Record(input, {}, 500, sizeof(prefix) - 1);
		};
		check(R"({\bord0\1img(tests/fixtures/ass-language/tile.png,1,1)\t(0,1000,\1img(tests/fixtures/ass-language/tile.png,11,11))}ABC)",
			R"({\bord0\1img(tests/fixtures/ass-language/tile.png,7,7)}ABC)", R"({\bord0\1img(tests/fixtures/ass-language/tile.png,8,8)}ABC)", 700);
		auto tile = std::string("img(tests/fixtures/ass-language/tile.png)");
		auto texture = [&](std::string const& prefix, std::string const& channel, int x, std::array<unsigned char, 3> original, std::array<unsigned char, 3> moved) {
			auto base = prefix + channel + tile;
			auto animated = base + R"(\t(0,1000,)" + channel + "img(tests/fixtures/ass-language/tile.png,2,0))";
			sample(prefix + channel + "img(tests/fixtures/ass-language/tile.png,1,0)", x, 140, moved);
			sample(base, x, 140, original);
			sample(animated, x, 140, moved);
		};
		texture("", R"(\1)", 200, {90, 30, 0}, {90, 60, 30});
		texture(R"(\2c&H00FF00&\k100\k100)", R"(\2)", 200, {90, 30, 0}, {90, 60, 30});
		texture(R"(\bord6\3c&H00FF00&)", R"(\3)", 156, {90, 120, 60}, {90, 120, 90});
		texture(R"(\shad6\4c&H00FF00&)", R"(\4)", 242, {90, 120, 120}, {90, 120, 150});
		auto red = "vc(&H0000FF&,&H0000FF&,&H0000FF&,&H0000FF&)";
		auto half = "va(&H80&,&H80&,&H80&,&H80&)";
		auto layer = [&](std::string const& prefix, int x, int green) {
			sample(prefix + red, x, 140, {0, 0, 254});
			sample(prefix + half, x, 140, {0, static_cast<unsigned char>(green), 0});
		};
		layer(R"(\1)", 200, 126);
		layer(R"(\2c&H00FF00&\k100\k100\2)", 200, 126);
		layer(R"(\bord6\3c&H00FF00&\3)", 156, 127);
		layer(R"(\shad6\4c&H00FF00&\4)", 242, 126);
		auto solid = std::string(R"(\1)") + red;
		sample(solid + R"(\t(0,1000,\1c&H0000FF&))", 200, 140, {126, 0, 126});
		sample(solid + R"(\1a&H80&)", 200, 140, {0, 0, 126});
		sample(solid + R"(\1c&H00FF00&)", 200, 140, {0, 0, 0});
		sample(solid + R"(\1c&H00FF00&\2c&H00FF00&)", 200, 140, {0, 255, 0});
		auto corners = R"(\1vc(&H0000FF&,&H00FF00&,&HFF0000&,&HFFFFFF&))";
		sample(corners, 160, 120, {5, 0, 247});
		sample(corners, 239, 120, {5, 244, 13});
		sample(corners, 160, 159, {241, 0, 11});
		sample(corners, 239, 159, {241, 244, 233});
		sample(corners, 200, 140, {126, 123, 126});
	}
	auto jitter = [&](char const *tag, int ms, char const *point) {
		auto draw = [&](std::string const& tags) { return render(R"({\an7\bord0\shad0\p1)" + tags + "}m 0 0 l 80 0 80 40 0 40", ms); };
		auto plain = draw(R"(\pos(160,120))");
		auto shifted = draw(point);
		if (plain == shifted || draw(std::string(R"(\pos(160,120))") + tag) != (mod ? shifted : plain))
			throw std::runtime_error(provider.GetDebugName() + " jitter mismatch at " + std::to_string(ms));
	};
	jitter(R"(\jitter(-10,20,-30,40,500,12))", 499, R"(\pos(164.625,157.875))");
	jitter(R"(\jitter(1,0,0,0,1000,12)\t(0,1000,\jitter(6,0,0,0,1000,12)))", 700, R"(\pos(155.875,120))");
	for (auto const& sample : ass_cases::JitterFrames) {
		check(sample.input, mod ? sample.reference : sample.negative, mod ? sample.negative : sample.reference, sample.ms);
		forms.Record(sample.input, "jitter", sample.ms);
	}
	jitter(R"(\jitter(10,20,30,40,0,12))", 500, R"(\pos(168.125,129.875))");
	line.Start = 1000;
	jitter(R"(\jitter(10,20,30,40,500,12))", 1500, R"(\pos(167,99.125))");
	line.Start = 0;
	auto warp = [&](std::string const& tag, std::string const& reference) {
		auto draw = [](std::string const& tags) { return R"({\an7\pos(160,120)\bord0\shad0\p1)" + tags + "}m 0 0 l 80 0 80 40 0 40"; };
		auto plain = render(draw(""));
		auto scaled = render(draw(reference));
		if (scaled == plain || render(draw(tag)) != (mod ? scaled : plain))
			throw std::runtime_error(provider.GetDebugName() + " distortion mismatch for " + tag);
		if (tag.starts_with(R"(\distort)")) forms.Record(draw(tag), "distort");
	};
	warp(R"(\distort(2,0,2,1,0,1,9)\distort())", R"(\fscx200)");
	warp(R"(\distort(1,0,1,2,0,2))", R"(\fscy200)");
	warp(R"(\t(0,1000,\distort(2,0,2,1,0,1)))", R"(\fscx150)");
	warp(R"(\distort(2,0,2,1,0,1)\t(0,1000,\distort(1,0,1,1,0,1)))", R"(\fscx150)");
	dialect(R"({\b1\blendadd}ABCDEF)", "ABCDEF", R"({\b1}ABCDEF)", "blend");
	if (mod) {
		// Black cannot distinguish ordinary compositing from addition.
		auto blend = [&](std::string const& mode, std::array<unsigned char, 3> expected) {
			auto pixels = render(R"({\an7\pos(160,120)\bord0\shad0\p1\1c&H4070A0&\blend)" + mode + "}m 0 0 l 80 0 80 40 0 40", 500, 90);
			if (!std::ranges::equal(expected, std::span(pixels).subspan((130 * 640 + 180) * 4, 3)))
				throw std::runtime_error("Mod blend mismatch for " + mode);
		};
		blend("over", {44, 78, 112});
		blend("add", {154, 202, 250});
		blend("sub", {26, 0, 0});
		blend("mult", {22, 39, 56});
		blend("scr", {132, 163, 194});
		blend("diff", {26, 22, 70});
		blend("rsub", {0, 22, 70});
		blend("isub", {0, 0, 0});
		blend("02", {154, 202, 250});
		blend("002", {64, 112, 160});
		blend("ADD", {64, 112, 160});
		blend(R"(add\t(1000,1500,\blendmult))", {22, 39, 56});
		blend(R"(add\blend)", {64, 112, 160});
	}
	check(R"({\bord2}A{\bord4}B{\blur2)", provider.GetDebugName() == "libass" ? R"({\bord2}A{\bord4}B\{\blur2)" : R"({\bord2}A{\bord4}B{<text>\blur2)",
		provider.GetDebugName() == "libass" ? R"({\bord2}A{\bord4}B{\bord2}\{\blur2)" : R"({\bord2}A{\bord4}B{\bord2}{<text>\blur2)");
	check(R"({\fs60}A{\fs20)", provider.GetDebugName() == "libass" ? R"({\fs60}A\{\fs20)" : R"({\fs60}A{<text>\fs20)", R"({\fs60}A)");
	check(R"({\fs60}A{\pos(80,80))", provider.GetDebugName() == "libass" ? R"({\fs60}A\{\pos(80,80))" : R"({\fs60}A{<text>\pos(80,80))", R"({\fs60}A{\pos(80,80)})");
	// A nonzero style alpha distinguishes a cleared channel from a style reset.
	auto old_primary = style.primary;
	style.primary = agi::Color(255, 255, 255, 64);
	style.UpdateData();
	for (std::string name : {"c", "1c", "alpha", "1a"}) {
		bool color = name.back() == 'c';
		std::string prefix = "{\\bord0\\";
		prefix.append(name).append(color ? "&HFF0000&" : "&HCC&").append("\\").append(name);
		auto zero = prefix + (color ? "&H000000&" : "&H00&") + "}ABC";
		auto reset = prefix + "}ABC";
		bool libass = provider.GetDebugName() == "libass";
		check((prefix + "&H&}ABC").c_str(), (libass ? zero : reset).c_str(), (libass ? reset : zero).c_str());
		check((prefix + (color ? "&h00FF00&" : "&h78&") + "}ABC").c_str(), zero.c_str(), reset.c_str());
	}
	check(R"({\bord0\1a&HCC&\t(0,1000,\1a&H&)}ABC)", provider.GetDebugName() == "libass" ? R"({\bord0\1a&H66&}ABC)" : R"({\bord0\1a&H40&}ABC)", R"({\bord0\1a&HCC&}ABC)");
	style.primary = old_primary;
	style.UpdateData();
	// An equal, visible alpha exposes the one-byte interpolation difference.
	constexpr auto alpha95 = R"({\bord0\1a&H5F&}ABC)";
	constexpr auto alpha96 = R"({\bord0\1a&H60&}ABC)";
	check(R"({\bord0\1a&H60&\t(0,1000,\1a&H60&)}ABC)", target == Target::Libass ? alpha95 : alpha96, target == Target::Libass ? alpha96 : alpha95, 2);
	check(R"({\q2\qbad}A\nB)", "A B", R"(A\NB)");
	check(R"({\q0\q2px}A\nB)", R"(A\NB)", "A B");
	check(R"({\b1\bbad}ABC)", "ABC", R"({\b1}ABC)");
	check(R"({\i1\ibad}ABC)", "ABC", R"({\i1}ABC)");
	check(R"({\s1\sbad}ABC)", "ABC", R"({\s1}ABC)");
	check(R"({\u1\ubad}ABC)", "ABC", R"({\u1}ABC)");
	check(R"(A\hB)", "A\xc2\xa0" "B", "AB");
	check(R"({\q2}A\nB)", R"(A\NB)", "A B");
	check(R"({\q0}A\nB)", "A B", R"(A\NB)");
	check(R"(A{note\b1}BC)", R"(A{\b1}BC)", "ABC");
	if (provider.GetDebugName() == "libass") {
		check("A\tB", "A B", "AB");
		check(R"(A\}B)", "A}B", "AB");
		check(R"(A\{x\}B)", R"(A\{x}B)", R"(A\B)");
		check(R"(A\\{x\}B)", R"(A\\{x}B)", R"(A\\B)");
	}
	else check("A\tB", "AB", "A B");
	if (provider.GetDebugName() != "libass") {
		check(R"(<!--{\pos(80,80)}-->{\pos(500,300)}ABC)", R"({\pos(500,300)}ABC)", R"({\pos(80,80)}ABC)");
		check(R"(A\{\b1}BC)", R"(A\{}{\b1}BC)", R"(A{\b1}BC)");
		check(R"(A\\{\b1}BC)", R"(A\\{}{\b1}BC)", R"(A{\b1}BC)");
		check("<font color=aqua>ABC", R"({\c&H80FF00&}ABC)", R"({\c&HFFFF00&}ABC)");
		check("<b>A<strong>B</strong>C</b>", R"({\b1}AB{\b0}C)", R"({\b1}ABC)");
		check("<font size=-5>AB</font>C", R"({\fs45}AB{\fs40}C)", R"({\fs35}AB{\fs40}C)");
		check("<font color=#000000>ABC", "ABC", R"({\c&H000000&}ABC)");
		check("<font outline-level=6>A</font>BC", R"({\bord6}ABC)", R"({\bord6}A{\bord2}BC)");
		check("<k t=1000>A<k t=1000>B", R"({\kf100}A{\kf100}B)", R"({\k100}A{\k100}B)");
	}
	// Only this trusted fixture is passed to the real renderer. Offline queries never load scripts.
	script.SetScriptInfo("Lua", "tests/fixtures/ass-language/controlled.lua");
	constexpr auto call = R"({\lua(ass_core_size)}ABC)";
	dialect(call, "ABC", R"({\fs60}ABC)");
	forms.Record(call);
	line.Start = 1000;
	line.End = 3000;
	for (auto input : {R"({\lua(ass_core_clock)}ABC)", R"({\ass_core_clock()}ABC)"}) {
		check(input, mod ? R"({\fs60}ABC)" : "ABC", R"({\fs70}ABC)", 1999);
		check(input, mod ? R"({\fs70}ABC)" : "ABC", R"({\fs60}ABC)", 2000);
	}
	line.Start = 0;
	line.End = 2000;
	dialect(R"({\ass_core_size()}ABC)", "ABC", R"({\fs60}ABC)");
	dialect(R"({\fs20}ABC)", R"({\fs20.0}ABC)", R"({\fs70}ABC)");
	dialect(R"({\pos(160,120)}ABC)", R"({\move(160,120,160,120)}ABC)", R"({\fs60}ABC)");
	if (mod) check("<font size=20>ABC", R"({\fs20.0}ABC)", R"({\fs70}ABC)");
	script.SetScriptInfo("Lua", "");
	check(R"({\fs60\lua(ass_core_absent_91265,1)}ABCDEF)", R"({\fs60}ABCDEF)", "ABCDEF");
	check(R"({\fs60\lua()}ABCDEF)", R"({\fs60}ABCDEF)", "ABCDEF");
	check(R"({\fs60\lua(ass_core_absent_91265,1)\fs20}ABCDEF)", R"({\fs20}ABCDEF)", R"({\fs60}ABCDEF)");
	dialect(R"({\fs60\rnd0}ABCDEF)", "ABCDEF", R"({\fs60}ABCDEF)", "rnd");
	dialect(R"({\fs60\rnds10}ABCDEF)", "ABCDEF", R"({\fs60}ABCDEF)", "rnds");
	if (mod) {
		check(R"({\rnds10\rnd4}ABCDEF)", R"({\rnds10\rndx4\rndy4\rndz4}ABCDEF)", "ABCDEF");
		check(R"({\rnds10\rndx1\t(0,1000,\rndx6)}ABCDEF)", R"({\rnds10\rndx4.375}ABCDEF)", R"({\rnds10\rndx4.5}ABCDEF)", 700);
		check(R"({\rnds1\rnd4\t(0,1000,\rndsB)}ABCDEF)", R"({\rnds7\rnd4}ABCDEF)", R"({\rnds8\rnd4}ABCDEF)", 700);
		check(R"({\rnds10\rnd4}ABCDEF)", R"({\rnds10\t(0,1000,\rnd8)}ABCDEF)", R"({\rnds16\rnd4}ABCDEF)");
		check(R"({\rnds10\rndx4}ABCDEF)", R"({\rnds10\rnd4\rndy0\rndz0}ABCDEF)", R"({\rnds10\rndy4}ABCDEF)");
		check(R"({\rnds10\rndz20}ABCDEF)", R"({\rnds10\rnd20\rndx0\rndy0}ABCDEF)", "ABCDEF");
		check(R"({\rndsA\rndx1.24}ABCDEF)", R"({\rnds0a\rndx1.125}ABCDEF)", R"({\rndsA\rndx1.25}ABCDEF)");
		check(R"({\rnds10\t(0,1000,\rnds13)\rnd4}ABCDEF)", R"({\rnds11\rnd4}ABCDEF)", R"({\rnds12\rnd4}ABCDEF)");
		check(R"({\rnds10\rnd4\t(1000,1500,\rnd)}ABCDEF)", "ABCDEF", R"({\rnds10\rnd4}ABCDEF)");
	}
	dialect(R"({\blur4\t(0,1000,\xblur12)}ABCDEF)", R"({\blur4}ABCDEF)", R"({\blur8}ABCDEF)");
	dialect(R"({\blur4\xblur8\t(0,1000,\blur2)}ABCDEF)", R"({\blur3}ABCDEF)", R"({\blur5}ABCDEF)");
	dialect(R"({\xblur8\yblur1}ABCDEF)", "ABCDEF", R"({\blur8}ABCDEF)", "xblur");
	dialect(R"({\xblur1\yblur8}ABCDEF)", "ABCDEF", R"({\blur8}ABCDEF)", "yblur");
	if (mod) {
		check(R"({\blur4\xblur-1}ABCDEF)", R"({\yblur4}ABCDEF)", R"({\xblur4}ABCDEF)");
		check(R"({\blur4\yblur}ABCDEF)", R"({\xblur4}ABCDEF)", R"({\blur4}ABCDEF)");
	}
	for (auto tag : {"fs-10", "fs0", "fsbad"}) {
		std::string fixed = R"({\fs60\)";
		std::string timed = R"({\fs60\t(0,1000,\)";
		check(fixed.append(tag).append("}ABC").c_str(), "ABC", R"({\fs60}ABC)");
		check(timed.append(tag).append(")}ABC").c_str(), R"({\fs30}ABC)", "ABC");
	}
	check(R"({\fs60\t(0,1000,\fs)}ABC)", "ABC", R"({\fs30}ABC)");
	check(R"({\fs60\fs20px}ABC)", R"({\fs20}ABC)", "ABC");
	check(R"({\fs60\fs+bad}ABC)", R"({\fs60}ABC)", "ABC");
	check(R"({\fs60\t(0,1000,\fs+2px)}ABC)", R"({\fs66}ABC)", R"({\fs72}ABC)");
	dialect(R"({\fs40\fs-2.5}ABCDEF)", R"({\fs30}ABCDEF)", R"({\fs32}ABCDEF)");
	dialect(R"({\fs40\fs+.5}ABCDEF)", R"({\fs42}ABCDEF)", R"({\fs40}ABCDEF)");
	dialect(R"({\fscx.5}ABCDEF)", R"({\fscx0\t(0,1000,\fscx1)}ABCDEF)", R"({\fscx0}ABCDEF)");
	dialect(R"({\fscx99.999999999999999999}ABCDEF)", R"({\fscx100}ABCDEF)", R"({\fscx99}ABCDEF)");
	dialect(R"({\fs32.5}ABCDEF)", R"({\fs32\t(0,1000,\fs33)}ABCDEF)", R"({\fs32}ABCDEF)");
	dialect(R"({\fs40\fs+2.5}ABCDEF)", R"({\fs50}ABCDEF)", R"({\fs48}ABCDEF)");
	dialect(R"({\fs40\t(0,1000,\fs+2.5)}ABCDEF)", R"({\fs45}ABCDEF)", R"({\fs44}ABCDEF)");
	dialect(R"({\fscx99.5}ABCDEF)", R"({\fscx99\t(0,1000,\fscx100)}ABCDEF)", R"({\fscx99}ABCDEF)");
	dialect(R"({\fscy99.5}ABCDEF)", R"({\fscy99\t(0,1000,\fscy100)}ABCDEF)", R"({\fscy99}ABCDEF)");
	dialect(R"({\fsc150.5}ABCDEF)", "ABCDEF", R"({\fscx150\fscy150\t(0,1000,\fscx151\fscy151)}ABCDEF)");
	dialect(R"({\fscx80\fscy120\t(0,1000,\fsc160)}ABCDEF)", "ABCDEF", R"({\fscx120\fscy140}ABCDEF)");
	for (int ms : {0, 500, 1000}) {
		check(R"({\fscx80\fscy120\t(0,1000,\fsc)}ABCDEF)", "ABCDEF", R"({\fscx80\fscy120}ABCDEF)", ms);
		check(R"({\fscx80\fscy120\t(0,1000,\fscx\fscy)}ABCDEF)", "ABCDEF", R"({\fscx80\fscy120}ABCDEF)", ms);
	}
	check(R"({\fs40\t(1000,2000,\t(0,1000,\fs80))}ABC)", R"({\fs60}ABC)", R"({\fs40}ABC)");
	check(R"({\fs40\t(0,2000,\t(0,1000,\fs80)\fs120)}ABC)", mod ? R"({\fs90}ABC)" : R"({\fs120}ABC)",
		mod ? R"({\fs120}ABC)" : R"({\fs90}ABC)");
	check(R"({\move(80,80,400,80,1500,500)}ABC)", R"({\pos(240,80)}ABC)", R"({\pos(400,80)}ABC)", 1000);
	check(R"({\fs40\t(1500,500,\fs80)}ABC)", R"({\fs40}ABC)", R"({\fs80}ABC)", 1499);
	check(R"({\fs40\t(1500,500,\fs80)}ABC)", R"({\fs80}ABC)", R"({\fs40}ABC)", 1500);
	dialect(R"({\fs60\frz60\t(0,1000,\fshp10\fsvp-20\frs60\z20)\ortho1}ABCDEF)", R"({\fs15\frz30}ABCDEF)",
		R"({\fs60\frz60\fshp5\fsvp-10\frs30\z10\ortho1}ABCDEF)");
	dialect(R"({\fs60\fshp5\fshp}ABCDEF)", "ABCDEF", R"({\fs60}ABCDEF)", "fshp");
	dialect(R"({\fs60\fsvp5\fsvp}ABCDEF)", "ABCDEF", R"({\fs60}ABCDEF)", "fsvp");
	dialect(R"({\frz60\frs15\frs}ABCDEF)", "ABCDEF", R"({\frz60}ABCDEF)", "frs");
	dialect(R"({\pos(160,120)\fshp10}ABCDEF)", R"({\pos(160,120)}ABCDEF)", R"({\pos(150,120)}ABCDEF)");
	dialect(R"({\pos(160,120)\fsvp10}ABCDEF)", R"({\pos(160,120)}ABCDEF)", R"({\pos(160,110)}ABCDEF)");
	if (mod) {
		check(R"({\z10\t(0,1000,\z30)}ABCDEF)", R"({\z20}ABCDEF)", R"({\z30}ABCDEF)");
		check(R"({\z10\t(1000,2000,\ortho1)}ABCDEF)", "ABCDEF", R"({\z10}ABCDEF)");
		check(R"({\z10\ortho1\ortho2}ABCDEF)", R"({\z10}ABCDEF)", "ABCDEF");
		check(R"({\z10\r}ABCDEF)", "ABCDEF", R"({\z10}ABCDEF)");
	}
	auto curve = [&](char const *motion, char const *point, int ms, char const *other = R"(\pos(320,100))") {
		auto draw = [](std::string const& tag) { return R"({\an7\bord0\shad0\p1)" + tag + "}m 0 0 l 32 0 32 24 0 24"; };
		auto input = draw(std::string(motion) + R"(\pos(320,100))");
		auto actual = render(input, ms);
		if (actual != render(draw(mod ? point : other), ms) || actual == render(draw(mod ? other : point), ms))
			throw std::runtime_error(provider.GetDebugName() + " motion dialect mismatch for " + motion);
		// Standard targets consume movevc as placement. Mod needs a vector path to observe displacement.
		if (!mod || !std::string_view(motion).starts_with(R"(\movevc)")) {
			forms.Record(input, {}, ms);
		}
	};
	curve(R"(\pos(160,120,10))", R"(\pos(0,0)\z10)", 500);
	curve(R"(\pos(160,120,10)\z0)", R"(\pos(0,0))", 500);
	{
		line.Text = R"({\an7\bord0\shad0\p1\pos(160,120,10)\z0\pos(320,100)}m 0 0 l 32 0 32 24 0 24)";
		Workspace workspace;
		auto source = workspace.Update(script, 1, 1, target);
		VideoFrame background{.data = std::vector<unsigned char>(640 * 360 * 4), .width = 640, .height = 360, .pitch = 640 * 4, .flipped = false};
		auto composite = background;
		provider.LoadSubtitles(&script);
		provider.DrawSubtitles(composite, 0.5);
		auto observation = workspace.ObserveFrame(source, provider.GetDebugName(), 500, background, composite);
		// The libass mask includes a one-pixel antialiasing fringe on all four sides.
		auto bounds = observation.bounds;
		int fringe = target == Target::Libass ? 1 : 0;
		auto left = mod ? 0 : 320;
		auto top = mod ? 0 : 100;
		if (!bounds || observation.changed_pixels != (target == Target::Libass ? 848u : 768u) || bounds->left != left - fringe || bounds->top != top - fringe ||
			bounds->right != left + 32 + fringe || bounds->bottom != top + 24 + fringe)
			throw std::runtime_error(provider.GetDebugName() + " position observation mismatch");
	}
	if (mod) check(R"({\pos(160,120)\pos(320,100,10)}ABC)", R"({\pos(160,120)}ABC)", R"({\pos(160,120)\z10}ABC)");
	for (auto const& sample : ass_cases::CurveFrames) curve(sample.input, sample.mod, sample.ms, sample.standard);
	curve(R"(\moves3(80,80,80,80,400,80,0,1000))", R"(\pos(80,80))", 1500);
	curve(R"(\moves4(80,80,80,80,400,240,400,80,0,1000))", R"(\pos(80,80))", 1500);
	curve(R"(\movevc(80,80,400,80))", R"(\pos(320,100))", 500, R"(\pos(160,80))");
	curve(R"(\movevc(80,80,400,80,0,1000))", R"(\pos(320,100))", 500, R"(\pos(240,80))");
	auto secondary = R"({\1c&H00FFFF&}ABC)";
	for (auto text : {R"({\kt50.59\k20}ABC)", R"({\k50.59\k20}ABC)"}) {
		check(text, secondary, "ABC", 499);
		check(text, mod ? "ABC" : secondary, mod ? secondary : "ABC", 500);
		check(text, "ABC", secondary, 505);
	}
	check(R"({\k25.09\k25.09\k20}ABC)", "ABC", secondary, 500);
	check(R"({\k50\r\k50}ABC)", secondary, "ABC", 499);
	check(R"({\kt50\kf100}office)", R"({\kt50\K100}office)", R"({\kt50\k100}office)", 1000);
	// Compare lam-alef with its presentation form and a non-joining pair.
	for (int ms : {499, 1000, 1500})
		check("{\\fs80\\kt50\\kf100}\xD9\x84\xD8\xA7", "{\\fs80\\kt50\\kf100}\xEF\xBB\xBB", "{\\fs80\\kt50\\kf100}\xD9\x84\xE2\x80\x8C\xD8\xA7", ms);
	check("{\\fs80\\kt50\\kf100}\xD9\x84\xD8\xA7", "{\\fs80\\kt50\\K100}\xD9\x84\xD8\xA7", "{\\fs80\\kt50\\k100}\xD9\x84\xD8\xA7", 1000);
	check(R"({\kt50\kf100}AB CD)", R"({\kt50\K100}AB CD)", R"({\kt50\k100}AB CD)", 1000);
	for (auto const& sample : ass_cases::OverloadFrames) {
		check(sample.input, sample.reference, sample.negative, sample.ms);
		forms.Record(sample.input, {}, sample.ms);
	}
	for (auto const& sample : ass_cases::CommonFrames) {
		std::string_view id = sample.id;
		if (id == "B03" || id == "B04" || id.starts_with('E') || id.starts_with('H') || id.starts_with('M') || id.starts_with('T') || id == "C03" || id == "O04") {
			check(sample.input, sample.reference, sample.negative, sample.ms);
			if (id == "H03") forms.RecordScalar(sample.input, "kt", sample.ms);
			if (id == "H04") forms.RecordScalar(sample.input, "k", sample.ms);
			if (id == "H05") forms.RecordScalar(sample.input, "K", sample.ms);
			if (id == "H06") forms.RecordScalar(sample.input, "ko", sample.ms);
		}
	}
	for (auto const& sample : ass_cases::LibassFrames) {
		std::string_view id = sample.id;
		if (id == "F01" || id == "F05" || id == "C01" || id == "C02" || id == "B02")
			check(sample.input, sample.reference, sample.negative, sample.ms);
	}
	check(R"({\fs40\t(999.99999999999999999,1000.99999999999999999,\fs80)}ABC)", R"({\fs40}ABC)", R"({\fs80}ABC)", 1000);
	check(R"({\fs40\t(999.99999999999999999,1000.99999999999999999,1,\fs80)}ABC)", R"({\fs80}ABC)", R"({\fs40}ABC)", 1000);
	for (int ms : {0, 500, 1000}) {
		check(R"({\1c&H0000FF&\alpha&HFF&\t(0,1000,\1c\alpha)}ABC)", "ABC", R"({\1c&H0000FF&}ABC)", ms);
		check(R"({\fs80\bord9\blur4\t(0,1000,\fs\bord\blur)}ABC)", "ABC", R"({\fs80\bord9\blur4}ABC)", ms);
	}
	scalar("fsp", R"({\fsp10\fsp}ABC)", "ABC", R"({\fsp10}ABC)");
	check(R"({\be1\t(0,1000,\be6)}ABCDEF)", target == Target::VSFilter ? R"({\be4.5}ABCDEF)" : R"({\be4}ABCDEF)", R"({\be5}ABCDEF)", 700);
	scalar("be", R"({\be2\be}ABC)", "ABC", R"({\be2}ABC)");
	check(R"({\fs+2}ABC)", R"({\fs48}ABC)", R"({\fs42}ABC)");
	scalar("r", R"({\fs60\r}ABCDEF)", "ABCDEF", R"({\fs60}ABCDEF)");
	scalar("kf", R"({\kf100}ABCDEF)", R"({\K100}ABCDEF)", R"({\k100}ABCDEF)");
	scalar("z", R"({\z10}ABCDEF)", mod ? R"({\z5\t(0,1000,\z15)}ABCDEF)" : "ABCDEF", mod ? "ABCDEF" : R"({\fs60}ABCDEF)");
	scalar("ortho", R"({\z10\ortho1}ABCDEF)", "ABCDEF", mod ? R"({\z10}ABCDEF)" : R"({\fs60}ABCDEF)");
	for (auto axis : {"rndx", "rndy", "rndz"}) {
		std::string input = R"({\fs60\)";
		dialect(input.append(axis).append("0}ABCDEF").c_str(), "ABCDEF", R"({\fs60}ABCDEF)", axis);
	}
	for (auto axis : {"frx", "fry", "fax", "fay"}) {
		std::string start = "{\\";
		start.append(axis).append(axis[1] == 'r' ? "25" : "0.3");
		auto input = start;
		input.append("\\").append(axis).append("0}ABCDEF");
		scalar(axis, input.c_str(), "ABCDEF", start.append("}ABCDEF").c_str());
	}
	scalar("shad", R"({\4c&HFFFFFF&\shad8}ABC)", R"({\4c&HFFFFFF&\xshad8\yshad8}ABC)", "ABC");
	scalar("xshad", R"({\4c&HFFFFFF&\xshad8\yshad8}ABC)", R"({\4c&HFFFFFF&\shad8}ABC)", R"({\4c&HFFFFFF&\yshad8}ABC)");
	scalar("yshad", R"({\4c&HFFFFFF&\xshad8\yshad8}ABC)", R"({\4c&HFFFFFF&\shad8}ABC)", R"({\4c&HFFFFFF&\xshad8}ABC)");
	if (provider.GetDebugName() == "libass" || mod) {
		check(R"({\be1.8}ABC)", mod ? R"({\be1}ABC)" : R"({\be2}ABC)", mod ? R"({\be2}ABC)" : R"({\be1}ABC)");
		check(R"({\be0\t(0,1000,\be3)}ABC)", R"({\be2}ABC)", R"({\be1}ABC)");
	}
	else {
		check(R"({\be0\t(0,1000,\be3)}ABC)", R"({\be1.5}ABC)", R"({\be2}ABC)");
	}
	auto scaled = R"({\fscx150\fscy150}ABC)";
	scalar("fsc", R"({\fsc150}ABC)", mod ? scaled : "ABC", mod ? "ABC" : scaled);
	// A leading RTL run exposes libass auto direction. CSRI needs a visible charset change.
	if (provider.GetDebugName() == "libass")
		scalar("fe", R"({\fe-1\fe}אבג ABC)", "אבג ABC", R"({\fe-1}אבג ABC)");
	else {
		scalar("fe", R"({\fe128\fe}ABC)", "ABC", R"({\fe128}ABC)");
		dialect(R"({\fe-1}ABC)", R"({\fe1}ABC)", R"({\fe255}ABC)");
		dialect(R"({\fe-128}ABC)", R"({\fe1}ABC)", R"({\fe128}ABC)");
	}

	scalar("q", R"({\q2}A\nB{\q0}C\nD)", R"(A\NBC D)", "A BC D");
	scalar("p", R"({\an7\pos(80,80)\p2}m 0 0 l 160 0 160 80 0 80)", R"({\an7\pos(80,80)\p1}m 0 0 l 80 0 80 40 0 40)",
		R"({\an7\pos(80,80)\p1}m 0 0 l 160 0 160 80 0 80)");
	scalar("pbo", R"({\an7\pos(80,80)\pbo20\p0\p1}m 0 0 l 80 0 80 40 0 40{\p0}ABC)",
		R"({\an7\pos(80,80)\p1\pbo20}m 0 0 l 80 0 80 40 0 40{\p0}ABC)",
		R"({\an7\pos(80,80)\p1}m 0 0 l 80 0 80 40 0 40{\p0}ABC)");
	for (std::string tag : {"a4", "a8", "a12", "an10", "a", "an"}) {
		auto input = "{\\" + tag + R"(\an3\pos(320,180)}ABC)";
		check(input.c_str(), tag == "a4" || tag == "a8" ? R"({\an7\pos(320,180)}ABC)" : R"({\an2\pos(320,180)}ABC)", R"({\an3\pos(320,180)}ABC)");
	}
	scalar("a", R"({\a6\pos(200,150)}ABC)", R"({\an8\pos(200,150)}ABC)", R"({\an7\pos(200,150)}ABC)");
	check(R"({\pos(200,150)\fax0.2\fay0.1\frx25\fry15}ABC)", R"({\pos(200,150)\fry15\frx25\fay0.1\fax0.2}ABC)",
		R"({\pos(200,150)\fax0.2\fay0.1\frx25\fry0}ABC)");
	// Compare the interior as well as both sides of an inverse clip.
	auto drawing = [](std::string const& clips) {
		return R"({\an7\pos(80,80)\bord0\shad0\p1)" + clips + "}m 0 0 l 200 0 200 80 0 80";
	};
	for (std::string tag : {"clip", "iclip"}) {
		bool xy = provider.GetDebugName() == "CSRI/pf-xy-vsfilter_textsub";
		auto actual = "\\" + tag + "(100.8,90.8,160.8,120.8)";
		auto compare = [&](std::string const& input, int x, int y, int other) {
			auto rect = [&](int left) {
				return drawing("\\" + tag + "(" + std::to_string(left) + "," + std::to_string(y) + "," + std::to_string(left + 60) + "," + std::to_string(y + 30) + ")");
			};
			check(drawing(input).c_str(), rect(x).c_str(), rect(other).c_str());
		};
		auto negative = R"(\clip(-2,80,140,110)\t(0,1000,\)" + tag + "(183,80,140,110))";
		auto left90 = drawing("\\" + tag + "(90,80,140,110)");
		auto left91 = drawing("\\" + tag + "(91,80,140,110)");
		check(drawing(negative).c_str(), (xy ? left91 : left90).c_str(), (xy ? left90 : left91).c_str());
		compare(actual, xy ? 101 : 100, xy ? 91 : 90, xy ? 100 : 101);
		compare(R"(\clip(80,80,140,110)\t(0,1000,)" + actual + ")", 90, 85, 91);
		compare(R"(\clip(81,81,141,111)\t(0,1000,)" + actual + ")", xy ? 91 : 90, xy ? 86 : 85, xy ? 90 : 91);
	}
	auto origin_motion = [&](std::string const& args, int ms, int x) {
		auto draw = [](std::string const& origins) { return R"({\an7\pos(180,180)\bord0\shad0\p1\frz90)" + origins + "}m 0 0 l 32 0 32 24 0 24"; };
		auto fixed = [&](int left) { return render(draw("\\org(" + std::to_string(left) + ",160)"), ms); };
		auto input = draw("\\org(160,160,240,160" + args + R"()\org(200,160))");
		auto actual = render(input, ms);
		if (actual != fixed(mod ? x : 200) || actual == fixed(mod ? 200 : x))
			throw std::runtime_error(provider.GetDebugName() + " moving origin mismatch at " + std::to_string(ms));
		forms.Record(input, "org", ms);
	};
	origin_motion("", 1200, 208);
	origin_motion(",100,200", 800, 160);
	origin_motion(",100,200", 1600, 240);
	origin_motion(",200,100", 1600, 240);
	origin_motion(",100,100", 1600, 160);
	auto displacement = [&](std::string const& motion, int ms, int offset) {
		auto mask = [](int x) {
			auto left = std::to_string(100 + x), right = std::to_string(140 + x);
			return "\\clip(m " + left + " 100 l " + right + " 100 " + right + " 140 " + left + " 140)";
		};
		auto input = drawing(mask(0) + motion);
		auto actual = render(input, ms);
		if (actual != render(drawing(mask(mod ? offset : 0)), ms) || actual == render(drawing(mask(mod ? 0 : offset)), ms))
			throw std::runtime_error(provider.GetDebugName() + " vector displacement mismatch for " + motion);
		forms.Record(input, "movevc", ms);
	};
	displacement(R"(\movevc(20,0))", 500, 20);
	displacement(R"(\movevc(0,0,80,0))", 500, 20);
	displacement(R"(\movevc(0,0,80,0,0,1000))", 500, 40);
	displacement(R"(\movevc(0,0,80,0,1000,0))", 500, 40);
	displacement(R"(\movevc(20,0,80,0,500,500))", 1000, 20);
	displacement(R"(\movevc(20,0)\movevc(60,0))", 500, 20);
	auto nested_mask = render(drawing(R"(\clip(80,80,120,160)\t(0,2000,\t(0,1000,\clip(80,80,200,160))))"));
	if (nested_mask != render(drawing(R"(\clip(80,80,160,160))")) || nested_mask == render(drawing(R"(\clip(80,80,140,160))")))
		throw std::runtime_error(provider.GetDebugName() + " nested mask clock mismatch");
	auto replaced = render(drawing(R"(\t(\t(\clip(80,80,100,160)))\clip(120,80,220,160))"));
	if (replaced != render(drawing(R"(\clip(120,80,220,160))")) || replaced == render(drawing("")))
		throw std::runtime_error(provider.GetDebugName() + " nested mask replacement mismatch");
	for (auto [ms, right] : {std::pair{0, 120}, {100, 120}, {500, 160}, {900, 200}, {1000, 200}}) {
		auto actual = render(drawing(R"(\clip(80,80,120,160)\t(100,900,\iclip(80,80,200,160)))"), ms);
		auto bounds = "(80,80," + std::to_string(right) + ",160)";
		if (actual != render(drawing("\\iclip" + bounds), ms) || actual == render(drawing("\\clip" + bounds), ms) ||
			actual == render(drawing(R"(\iclip(80,80,180,160))"), ms))
			throw std::runtime_error(provider.GetDebugName() + " clip mismatch at " + std::to_string(ms));
	}
	scalar("an", ass_cases::S03, R"({\an7\pos(80,80)}ABC)", R"({\an7\pos(500,300)}ABC)");
	constexpr auto rotation = R"({\an7\pos(200,150)\org(200,150)\frz30}ABC)";
	check(rotation, R"({\an7\pos(200,150)\fr30}ABC)", R"({\an7\pos(200,150)\org(240,150)\frz30}ABC)");
	forms.Record(rotation, "org");
	forms.Record(rotation, "pos");
	forms.RecordScalar(rotation, "frz");
	scalar("fr", R"({\pos(200,150)\fr30}ABC)", R"({\pos(200,150)\frz30}ABC)", R"({\pos(200,150)\frz0}ABC)");
	for (auto const& masks : {R"(\clip(80,80,220,160)\iclip(2,m 160 160 l 240 160 240 320 160 320))",
		R"(\iclip(2,m 160 160 l 240 160 240 320 160 320)\clip(80,80,220,160))"}) {
		auto actual = render(drawing(masks));
		// Mod 2.5.2.7 drops the last scanline for this particular mask pair.
		auto full = render(drawing(R"(\clip(120,80,220,160))"));
		auto short_mask = render(drawing(R"(\clip(120,80,220,159))"));
		if (full == short_mask || actual != (mod ? short_mask : full) || actual == render(drawing(R"(\clip(80,80,220,160))")) ||
			actual == render(drawing(R"(\iclip(80,80,120,160))")))
			throw std::runtime_error(provider.GetDebugName() + " combined mask mismatch for " + masks);
	}
	// A 2:1 horizontal stretch before rotation gives a different rectangle
	// from the same stretch after rotation. Compare every output pixel.
	script.SetScriptInfo("PlayResX", "320");
	script.SetScriptInfo("LayoutResX", "320");
	script.SetScriptInfo("LayoutResY", "360");
	auto rotated = render(R"({\an7\pos(100,250)\bord0\shad0\frz90\p1}m 0 0 l 80 0 80 40 0 40)");
	auto layout = render(R"({\an7\pos(100,170)\bord0\shad0\p1}m 0 0 l 40 0 40 80 0 80)");
	auto storage = render(R"({\an7\pos(100,90)\bord0\shad0\p1}m 0 0 l 20 0 20 160 0 160)");
	if (layout == storage || rotated != (provider.GetDebugName() == "CSRI/vsfiltermod_textsub" ? storage : layout))
		throw std::runtime_error(provider.GetDebugName() + " layout rotation mismatch");
	script.SetScriptInfo("PlayResX", "640");
	script.SetScriptInfo("LayoutResX", "");
	script.SetScriptInfo("LayoutResY", "");
	if (mod) {
		auto radial = R"(\mover(80,80,80,80,0,0,40,40,0,1000))";
		script.SetScriptInfo("PlayResX", "320");
		curve(radial, R"(\pos(110,80))", 500, R"(\pos(120,80))");
		curve(radial, R"(\pos(100,80))", 1000, R"(\pos(120,80))");
		script.SetScriptInfo("PlayResX", "640");
		script.SetScriptInfo("PlayResY", "180");
		curve(radial, R"(\pos(140,80))", 500, R"(\pos(120,80))");
		curve(radial, R"(\pos(160,80))", 1000, R"(\pos(120,80))");
		script.SetScriptInfo("PlayResY", "360");
	}
	// Exhaust both prefix conflicts in every order. Use the same reproducible
	// time sequence on all providers, independent of the standard library's shuffle.
	std::mt19937 sample_time(0x6c4);
	std::array order{0, 1, 2, 3};
	do {
		constexpr std::string_view commands[]{R"(\t(0,1000,\fs80))", R"(\rnd0)", R"(\movevc(80,80,400,80))", R"(\pos(320,100))"};
		std::string input = "{";
		for (int i : order) input.append(commands[i]);
		input.append("}ABC");
		auto ms = static_cast<int>(sample_time() % 3 + 1) * 250;
		bool resized = mod || std::ranges::find(order, 0) > std::ranges::find(order, 1);
		bool fixed = mod || std::ranges::find(order, 3) < std::ranges::find(order, 2);
		auto size = resized ? 40 + ms / 25 : 40;
		auto moving_x = 80 + ms * 320 / 2000;
		auto control = [&](int font, bool stationary) {
			std::string text = R"({\fs)";
			text.append(std::to_string(font)).append(R"(\pos()").append(std::to_string(stationary ? 320 : moving_x));
			text.append(stationary ? ",100)}ABC" : ",80)}ABC");
			return text;
		};
		line.Text = input;
		auto model = InspectEvent(script, line, ParseDialogueText(input), target).At(ms);
		auto expected = render(control(size, fixed), ms);
		if (model.runs.at(0).font_size.number != size || !model.position || model.position->x != (fixed ? 320 : moving_x) || model.position->y != (fixed ? 100 : 80) ||
			render(input, ms) != expected || render(control(resized ? 40 : 40 + ms / 25, fixed), ms) == expected || render(control(size, !fixed), ms) == expected)
			throw std::runtime_error(std::string(provider.GetDebugName()).append(" prefix conflict at ").append(std::to_string(ms)).append(" ms for ").append(input));
	} while (std::ranges::next_permutation(order).found);
	// Three distinct families distinguish event, named reset and previous override.
	style.font = "Courier New";
	style.UpdateData();
	script.Styles.push_back(*new AssStyle(style));
	auto& alt = script.Styles.back();
	alt.name = "Alt";
	alt.font = "Times New Roman";
	alt.UpdateData();
	auto event = render(R"({\fnCourier New}ABC)");
	auto reset = render(R"({\fnTimes New Roman}ABC)");
	auto previous = render(R"({\fnArial}ABC)");
	if (event == reset || event == previous || reset == previous)
		throw std::runtime_error("indistinguishable font controls");
	auto const& expected = provider.GetDebugName() == "libass" ? reset : event;
	for (auto arg : {"", "0", "0 ", "0\t"}) {
		if (render(std::string(R"({\rAlt\fnArial\fn)") + arg + "}ABC") != expected)
			throw std::runtime_error(provider.GetDebugName() + " wrong font reset");
	}
	{
		AssFile fonts(script);
		auto& direct = fonts.Events.front();
		direct.Text = "ABC";
		direct.End = 1000;
		auto indirect = new AssDialogue(direct);
		fonts.Events.push_back(*indirect);
		indirect->Style = "Alt";
		indirect->Text = R"({\rDefault}ABC)";
		indirect->Start = 1000;
		indirect->End = 2000;
		auto untouched = new AssDialogue(*indirect);
		fonts.Events.push_back(*untouched);
		untouched->Text = "ABC";
		untouched->Start = 2000;
		untouched->End = 3000;
		LineVersion current{.line = direct.Id};
		FontEdit incomplete(fonts, current, targets, {direct.Id}, "Arial");
		if (incomplete.Publish(fonts, current, targets, {&direct.Id, 1}, "Incomplete font") || fonts.Styles.front().font != "Courier New") {
			throw std::runtime_error("unselected font reset reference changed");
		}
		std::vector<int> selected{direct.Id, indirect->Id};
		FontEdit font(fonts, current, targets, selected, "Arial");
		auto stale = current;
		++stale.context;
		if (font.Publish(fonts, stale, targets, selected, "Expired font") || fonts.Styles.front().font != "Courier New" ||
			!font.Publish(fonts, current, targets, selected, "Shared font")) {
			throw std::runtime_error("unexpected shared font publication");
		}
		auto published = reload(fonts, "shared-font");
		for (int ms : {0, 500, 999, 1000, 1500, 1999, 2000, 2500, 2999}) {
			if (RenderControl(provider, published, ms, 0) != (ms < 2000 ? previous : reset)) {
				throw std::runtime_error(provider.GetDebugName() + " shared font mismatch at " + std::to_string(ms));
			}
		}
	}
	// Two identical opaque runs stack on the same layer and overlap on different layers.
	auto coverage = [&](char const *text) {
		auto pixels = render(text);
		return std::count_if(pixels.begin(), pixels.end(), [](unsigned char c) { return c != 0; });
	};
	auto text = R"({\an7\bord0\shad0\fnArial}ABC)";
	auto single = coverage(text);
	auto second = new AssDialogue(line);
	second->Row = 1;
	script.Events.push_back(*second);
	auto stacked = coverage(text);
	second->Layer = 1;
	if (!single || stacked != 2 * single || coverage(text) != single)
		throw std::runtime_error(provider.GetDebugName() + " layer collision mismatch");
	forms.Verify();
	std::cout << provider.GetDebugName() << " checked 59 scalar names and 51 function forms against frame controls, matched static properties, font resets, geometry and timing controls\n";
}

void CheckRestore(SubtitlesProvider& provider, std::filesystem::path const& root) {
	using namespace aegisub::ass;
	bool libass_target = provider.GetDebugName() == "libass";
	if (libass_target) std::cout << libass::runtime::GetLoadedLibrary() << " version " << std::hex << libass::runtime::GetLoadedVersion() << std::dec << '\n';
	auto directory = root / (libass_target ? "libass" : "csri");
	if (!std::filesystem::create_directories(directory)) throw std::runtime_error("restore evidence requires a fresh directory");
	auto read = [](AssFile& file, std::filesystem::path const& path) {
		auto reader = SubtitleFormat::GetReader(path, "utf-8");
		if (!reader) throw std::runtime_error("missing ASS reader");
		reader->ReadFile(&file, path, {}, "utf-8", {});
		if (file.Events.size() != 3) throw std::runtime_error("expected three restore windows");
	};
	AssFile source;
	read(source, "tests/fixtures/ass-language/restore.ass");
	AssFile candidate(source);
	auto& row = *std::next(candidate.Events.begin());
	LineVersion version{.document = 1, .revision = 1, .line = row.Id};
	auto targets = LanguageTargets{}.Models();
	EditBatch batch(version, targets);
	batch.Property(candidate, row, ParseDialogueText(row.Text.get()), {.start = 1, .length = 1}, "bord", "8");
	if (batch.Publish(candidate, version, targets, {&row.Id, 1}, "Local border")) throw std::runtime_error("restore edit rejected");
	auto path = directory / "candidate.ass";
	auto writer = SubtitleFormat::GetWriter(path);
	if (!writer) throw std::runtime_error("missing ASS writer");
	writer->WriteFile(&candidate, path, {}, "utf-8");
	AssFile published;
	read(published, path);

	// Use explicit borders, independent of the model's reset and alias resolution.
	AssFile reset(source);
	auto& first = reset.Events.front();
	LineVersion reset_version{.document = 2, .revision = 1, .line = first.Id};
	EditBatch local(reset_version, targets);
	local.Property(reset, first, ParseDialogueText(first.Text.get()), {.start = first.Text.get().find('B'), .length = 1}, "bord", "8");
	if (local.Publish(reset, reset_version, targets, {&first.Id, 1}, "Local border after reset")) {
		throw std::runtime_error("named reset edit rejected");
	}
	auto reset_path = directory / "reset.ass";
	writer->WriteFile(&reset, reset_path, {}, "utf-8");
	AssFile reloaded;
	read(reloaded, reset_path);
	AssFile reset_expected(source), reset_negative(source);
	reset_expected.Events.front().Text = libass_target ? R"({\bord5}A{\bord8}B{\bord5}C)" : R"({\bord2}A{\bord8}B{\bord2}C)";
	reset_negative.Events.front().Text = libass_target ? R"({\bord5}A{\bord8}B{\bord2}C)" : R"({\bord2}A{\bord8}B{\bord5}C)";
	AssFile expected(source), negative(source);
	expected.Events.front().Text = libass_target ? R"({\bord5}ABC)" : R"({\bord2}ABC)";
	negative.Events.front().Text = libass_target ? R"({\bord2}ABC)" : R"({\bord5}ABC)";
	std::next(expected.Events.begin())->Text = R"(A{\bord8}B{\bord2}C)";
	std::next(negative.Events.begin())->Text = R"(A{\bord8}BC)";
	expected.Events.back().Text = R"({\bord2}XYZ)";
	negative.Events.back().Text = R"({\bord5}XYZ)";
	std::ofstream report;
	report.exceptions(std::ios::badbit | std::ios::failbit);
	report.open(directory / "frames.csv");
	report << "provider,ms,background,negative_bytes,changed_bytes\n";
	auto times = FrameTimes();
	// Every event restarts at x=80 and travels one pixel per millisecond
	// for 400 ms. The independent controls use only static placement.
	AssFile moving(source), fixed(source);
	for (auto& event : moving.Events)
		event.Text = R"({\an7\move(80,80,480,80,0,400)\bord0\shad0\p1}m 0 0 l 32 0 32 24 0 24)";
	for (int ms : times) {
		for (auto background : std::array<unsigned char, 2>{0, 255}) {
			auto render = [&](AssFile& file, int time) { return RenderControl(provider, file, time, background); };
			if (!background && ms < 3000) {
				int x = 80 + std::min(ms % 1000, 400);
				// At 328/400 the VSFilter weighted sum is just below 408.
				// Truncation on the eighth-pixel grid is visible on both DLLs.
				auto position = [&](std::string const& left) {
					for (auto& event : fixed.Events)
						event.Text = "{\\an7\\pos(" + left + R"(,80)\bord0\shad0\p1}m 0 0 l 32 0 32 24 0 24)";
					return render(fixed, ms);
				};
				auto actual = render(moving, ms);
				bool subpixel = !libass_target && ms % 1000 == 328;
				if (actual != position(subpixel ? "407.875" : std::to_string(x)) || actual == position(std::to_string(x + 1)) ||
					(subpixel && actual == position("408")))
					throw std::runtime_error(provider.GetDebugName() + " motion mismatch at " + std::to_string(ms));
			}
			auto reference = render(expected, ms);
			auto original = render(source, ms);
			auto reset_pixels = render(reloaded, ms);
			if (ms < 1000) {
				if (reset_pixels == original || reset_pixels != render(reset_expected, ms) || reset_pixels == render(reset_negative, ms)) {
					throw std::runtime_error(provider.GetDebugName() + " named border restoration mismatch at " + std::to_string(ms));
				}
			}
			else if (reset_pixels != original) {
				throw std::runtime_error(provider.GetDebugName() + " named border changed unselected window at " + std::to_string(ms));
			}
			auto wrong = render(negative, ms);
			auto actual = render(published, ms);
			if (ms == 1000 && reference == render(expected, ms - 40)) throw std::runtime_error("invisible one-frame shift");
			size_t rejected = 0, changed = 0;
			for (size_t i = 0; i < reference.size(); ++i) {
				rejected += wrong[i] != reference[i];
				changed += original[i] != actual[i];
			}
			report << provider.GetDebugName() << ',' << ms << ',' << static_cast<int>(background) << ',' << rejected << ',' << changed << '\n';
			if ((rejected != 0) != (ms < 3000) || (changed != 0) != (ms >= 1000 && ms < 2000) || actual != reference) {
				report.close();
				auto save = [&](char const *name, auto const& pixels) {
					std::ofstream output;
					output.exceptions(std::ios::badbit | std::ios::failbit);
					output.open(directory / name, std::ios::binary);
					output.write(reinterpret_cast<char const *>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
					output.close();
				};
				save("expected.bgrx", reference);
				save("actual.bgrx", actual);
				save("negative.bgrx", wrong);
				save("original.bgrx", original);
				auto mismatch = std::ranges::mismatch(actual, reference);
				auto pixel = std::distance(actual.begin(), mismatch.in1) / 4;
				auto detail = mismatch.in1 == actual.end() ? "control mismatch" : "first pixel " + std::to_string(pixel % 640) + "," + std::to_string(pixel / 640);
				throw std::runtime_error(provider.GetDebugName() + " restore mismatch at " + std::to_string(ms) + " ms, " + detail);
			}
		}
	}
	report.close();
}

void MeasureRendering(SubtitlesProvider& provider, std::ostream& report) {
	using Clock = std::chrono::steady_clock;
	struct Sample {
		char const *name, *text;
	};
	static constexpr Sample cases[]{
		{.name = "marker", .text = R"({\an7\bord0\shad0\move(100,80,104,80,0,1600)\p1}m 0 0 l 40 0 40 20 0 20)"},
		{.name = "moving", .text = R"({\an7\bord0\shad0\move(80,80,84,80,0,1600)}ABC)"},
		{.name = "static", .text = R"({\an7\bord0\shad0\pos(80,80)}ABC)"},
		{.name = "sign", .text = R"({\an5\org(320,180)\move(260,180,264,180,0,1600)\frx20\fry35\frz-8\bord1}Station 42)"},
		{.name = "layout", .text = R"({\an5\pos(320,180)}Office 123 — مرحبا\N{\i1}Ångström {\b1}2026)"},
		{.name = "dialogue", .text = R"({\an2\bord2}The last train leaves at six.)"}};
	AssFile script;
	script.LoadDefault();
	script.SetScriptInfo("PlayResX", "640");
	script.SetScriptInfo("PlayResY", "360");
	script.SetScriptInfo("LayoutResX", "640");
	script.SetScriptInfo("LayoutResY", "360");
	auto& style = script.Styles.front();
	style.font = "Arial";
	style.fontsize = 32;
	style.outline_w = 2;
	style.shadow_w = 0;
	style.UpdateData();
	auto& row = script.Events.front();
	row.End = 2000;
	VideoFrame frame{.data = std::vector<unsigned char>(640 * 360 * 4), .width = 640, .height = 360, .pitch = 640 * 4, .flipped = false};
	for (auto const& sample : cases) {
		row.Text = sample.text;
		auto start = Clock::now();
		provider.LoadSubtitles(&script);
		auto load = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
		for (int pass = 0; pass < 4; ++pass) {
			for (int ms = 0; ms <= 1600; ms += 40) {
				std::ranges::fill(frame.data, 0);
				start = Clock::now();
				provider.DrawSubtitles(frame, ms / 1000.);
				auto draw = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
				// Compare visible channels only. The providers use different alpha conventions.
				std::uint64_t mass = 0, moment = 0;
				for (size_t i = 0; i < frame.data.size(); i += 4) {
					auto weight = frame.data[i] + frame.data[i + 1] + frame.data[i + 2];
					mass += weight;
					moment += weight * ((i / 4) % 640);
				}
				if (!mass) throw std::runtime_error(provider.GetDebugName() + " empty sample " + sample.name);
				report << std::quoted(provider.GetDebugName(), '"', '"') << ',' << sample.name << ',' << pass << ',' << ms << ',' << load << ',' << draw << ',' << mass << ',' << static_cast<double>(moment) / mass << '\n';
			}
		}
	}
}

#ifdef _WIN32
auto MatchDuringPlayback(SubtitlesProvider& provider, aegisub::measure::Backend backend) {
	using namespace aegisub::ass;
	AssFile file;
	file.LoadDefault();
	file.SetResolution(ScriptResolutionType::PlayRes, 640, 360);
	auto& style = file.Styles.front();
	style.font = "Arial";
	style.fontsize = 24;
	style.UpdateData();
	auto& ref = file.Events.front();
	ref.End = 2000;
	ref.Text = R"({\fs40}A)";
	auto& dst = *new AssDialogue;
	dst.End = 2000;
	dst.Text = R"({\pos(80,90)\fs24}B)";
	file.Events.push_back(dst);
	auto frame = RenderControl(provider, file, 1001, 0);
	if (std::ranges::none_of(frame, [](auto pixel) { return pixel != 0; }))
		throw std::runtime_error(provider.GetDebugName() + " empty measurement control");
	MatchRequest request{.reference = ref.Id, .targets = {dst.Id}, .fields = field::Size, .backend = backend};
	StyleMatchPreview preview(file, request);
	if (!preview.Publish(file, request, "match")) throw std::runtime_error(preview.Report());
	request.targets.clear();
	SharedStyleMatch shared(file, request, 0);
	SharedStyleMatch::MeasurementSession session;
	shared.Measure(session);
	if (!shared.Masks() || !shared.Publish(file, request, "match")) throw std::runtime_error(shared.Report());
	return std::pair{style.GetEntryData(), dst.GetEntryData()};
}
#endif

int RunSmoke(std::filesystem::path const& artifact_directory, std::string const& csri_name, bool study, bool restore) {
	ScopedCoreSmokeDispatch dispatch;
	ScopedCoreSmokeOptions options;

	ScopedFile ass_path(MakeTempAssPath());
	WriteSmokeAss(ass_path.get());

	AssFile file;
	auto const* reader = SubtitleFormat::GetReader(ass_path.get(), "utf-8");
	if (!reader)
		throw std::runtime_error("ASS reader was not registered");
	reader->ReadFile(&file, ass_path.get(), agi::vfr::Framerate(), "utf-8", {});

	aegisub::presentation::VisibleSubtitleRowsRequest request;
	request.first_row = 0;
	request.row_count = 10;

	auto window = aegisub::presentation::QueryVisibleSubtitleRows(file, request, 1);
	if (window.total_rows != 2 || window.rows.size() != 2)
		throw std::runtime_error("unexpected projected subtitle row count");
	if (window.rows[0].text != "Hello core")
		throw std::runtime_error("unexpected projected subtitle text");
	if (!window.rows[1].comment)
		throw std::runtime_error("comment dialogue did not project as comment row");

	// The unit test executable substitutes a fixed payload for this provider entry point.
	struct Capture final : SubtitlesProvider {
		std::string input;
		void LoadSubtitles(const char *data, size_t length) override { input.assign(data, length); }
		void DrawSubtitles(VideoFrame&, double) override {}
	} renderer;
	AssFile sample;
	sample.Styles.push_back(*new AssStyle("Style: *Other;Family,Example;Font,24,&H00EFEFEF,&H000000FF,&H00010203,&H00040506,0,0,0,0,101,99,-3,3,1,2,1,2,11,12,13,1"));
	renderer.SubtitlesProvider::LoadSubtitles(&sample);
	if (renderer.input.find("[V4+ Styles]\nStyle: *Other;Family,Example;Font,24,&H00EFEFEF,&H000000FF,&H00010203,&H00040506,0,0,0,0,101,99,0,3,1,2,1,2,11,12,13,1\n[Events]") == std::string::npos
		|| sample.Styles.front().spacing != -3)
		throw std::runtime_error("render input must use the serialized style and preserve live spacing");

	auto subtitle_provider_catalog = SubtitlesProviderFactory::GetCatalog("libass");
	auto subtitle_provider_names = aegisub::provider_catalog::VisibleProviderNames(subtitle_provider_catalog);
	if (std::find(subtitle_provider_names.begin(), subtitle_provider_names.end(), "libass") == subtitle_provider_names.end())
		throw std::runtime_error("libass subtitles provider was not present in the core provider catalog");

	SubtitleRenderEnvironment render_environment;
	render_environment.preferred_provider = "libass";
	auto subtitles_provider = SubtitlesProviderFactory::GetProvider(render_environment);
	if (!subtitles_provider || subtitles_provider->GetDebugName() != "libass")
		throw std::runtime_error("core subtitles provider factory did not create libass");
	if (!csri_name.empty()) {
		if (restore) CheckRestore(*subtitles_provider, artifact_directory);
		render_environment.preferred_provider = "CSRI/" + csri_name;
		auto xy = SubtitlesProviderFactory::GetProvider(render_environment);
		if (!xy || xy->GetDebugName() != render_environment.preferred_provider)
			throw std::runtime_error("requested CSRI provider unavailable: " + csri_name);
		if (restore) {
			CheckRestore(*xy, artifact_directory);
			CheckStaticProperties(*subtitles_provider, artifact_directory / "libass");
			CheckStaticProperties(*xy, artifact_directory / "csri");
			return 0;
		}
#ifdef _WIN32
		using namespace aegisub::measure;
		for (auto backend : {Backend::Libass, Backend::Kasane}) {
			if (!AssMeasurementService::Describe(backend).glyphs) continue;
			if (MatchDuringPlayback(*subtitles_provider, backend) != MatchDuringPlayback(*xy, backend))
				throw std::runtime_error("Playback provider changed measured ASS edits");
		}
#endif
		CheckMillisecondBoundary(*subtitles_provider);
		CheckMillisecondBoundary(*xy);
		CheckSerializedAliases(*subtitles_provider);
		CheckSerializedAliases(*xy);
		if (study) {
			std::filesystem::create_directories(artifact_directory);
			std::ofstream report;
			report.exceptions(std::ios::badbit | std::ios::failbit);
			report.open(artifact_directory / "render-study.csv");
			report << std::setprecision(12) << "provider,sample,pass,ms,load_us,draw_us,mass,x\n";
			MeasureRendering(*subtitles_provider, report);
			MeasureRendering(*xy, report);
			report.close();
		}
	}
	subtitles_provider->LoadSubtitles(&file, -1, nullptr);

	{
		ScopedNullCoreSmokeOptions null_options;
		SubtitleRenderEnvironment default_render_environment;
		auto default_subtitles_provider = SubtitlesProviderFactory::GetProvider(default_render_environment);
		if (!default_subtitles_provider || default_subtitles_provider->GetDebugName() != "libass")
			throw std::runtime_error("core subtitles provider factory did not default to libass without global options");
	}

	auto audio_provider_catalog = GetAudioProviderCatalog("Dummy");
	auto audio_dummy = std::find_if(audio_provider_catalog.providers.begin(), audio_provider_catalog.providers.end(), [](auto const& provider) {
		return provider.name == "Dummy" && provider.hidden && provider.available;
	});
	if (audio_dummy == audio_provider_catalog.providers.end())
		throw std::runtime_error("Dummy audio provider was not present in the core provider catalog");

	agi::Path path_helper;
	agi::NullNotificationSink notification_sink;
	auto choice_sink = std::make_shared<agi::NullSingleChoiceInteractionSink>();
	auto audio_provider = GetAudioProvider("dummy-audio:", path_helper, nullptr, notification_sink, choice_sink);
	if (!audio_provider || audio_provider->GetSampleRate() != 44100 || audio_provider->GetChannels() != 1)
		throw std::runtime_error("core audio provider manager did not create Dummy audio");

	auto video_provider_catalog = VideoProviderFactory::GetCatalog("Dummy");
	auto video_dummy = std::find_if(video_provider_catalog.providers.begin(), video_provider_catalog.providers.end(), [](auto const& provider) {
		return provider.name == "Dummy" && provider.hidden && provider.available;
	});
	if (video_dummy == video_provider_catalog.providers.end())
		throw std::runtime_error("Dummy video provider was not present in the core provider catalog");

	auto video_provider = VideoProviderFactory::GetProvider("?dummy:24:2:16:8:10:20:30:", "", nullptr, choice_sink);
	if (!video_provider || video_provider->GetDecoderName() != "Dummy Video Provider" || video_provider->GetFrameCount() != 2 || video_provider->GetWidth() != 16 || video_provider->GetHeight() != 8)
		throw std::runtime_error("core video provider manager did not create Dummy video");

	{
		ScopedNullCoreSmokeOptions null_options;
		auto audio_without_options = GetAudioProvider("dummy-audio:", path_helper, nullptr, notification_sink, choice_sink);
		if (!audio_without_options || audio_without_options->GetSampleRate() != 44100 || audio_without_options->GetChannels() != 1)
			throw std::runtime_error("core audio provider manager did not create Dummy audio without global options");

		auto video_without_options = VideoProviderFactory::GetProvider("?dummy:24:2:16:8:10:20:30:", "", nullptr, choice_sink);
		if (!video_without_options || video_without_options->GetDecoderName() != "Dummy Video Provider" || video_without_options->GetFrameCount() != 2)
			throw std::runtime_error("core video provider manager did not create Dummy video without global options");
	}

	aegisub::provider_index_cache::Description const smoke_cache{
		.directory = "?local/core-smoke-cache/", .suffix = ".idx",
		.size_option = "Provider/FFmpegSource/Cache/Size", .files_option = "Provider/FFmpegSource/Cache/Files"};
	{
		ScopedNullCoreSmokeRuntime null_runtime;
		auto cache_path = aegisub::provider_index_cache::BuildFilename(ass_path.get(), smoke_cache);
		if (cache_path.empty() || !std::filesystem::exists(cache_path.parent_path()))
			throw std::runtime_error("core provider index cache did not create a fallback cache directory without app runtime");
		aegisub::provider_index_cache::Clean(smoke_cache);
	}

	{
		ScopedUnresolvedCoreSmokeLocalPath unresolved_local_path;
		auto cache_path = aegisub::provider_index_cache::BuildFilename(ass_path.get(), smoke_cache);
		auto cache_path_text = agi::fs::PathToString(cache_path);
		if (cache_path_text.empty() || cache_path_text[0] == '?' || !std::filesystem::exists(cache_path.parent_path()))
			throw std::runtime_error("core provider index cache did not fall back when the ?local token was unresolved");
	}

	aegisub::video_session_ops::OpenedVideoMetadata video_metadata;
	video_metadata.timecodes = video_provider->GetFPS();
	video_metadata.keyframes = video_provider->GetKeyFrames();
	video_metadata.warning = video_provider->GetWarning();
	video_metadata.has_audio = true;
	auto video_summary = aegisub::video_session_ops::BuildOpenedVideoSummary(
		video_metadata,
		agi::fs::PathFromString("movie.mkv"),
		[](agi::fs::path const&) { return true; });
	auto post_open_plan = aegisub::video_session_ops::PlanPostOpen(
		video_summary,
		true,
		agi::fs::PathFromString("audio.wav"),
		agi::fs::PathFromString("movie.mkv"));
	if (!video_summary.has_subtitles || !post_open_plan.auto_load_linked_audio)
		throw std::runtime_error("core video session policy did not build expected post-open plan");

	ScopedFile txt_path(MakeTempTxtPath());
	WriteSmokeTxt(txt_path.get());

	AssFile txt_file;
	auto const* txt_reader = SubtitleFormat::GetReader(txt_path.get(), "utf-8");
	if (!txt_reader)
		throw std::runtime_error("TXT reader was not registered");
	txt_reader->ReadFile(&txt_file, txt_path.get(), agi::vfr::Framerate(), "utf-8", {});

	auto txt_window = aegisub::presentation::QueryVisibleSubtitleRows(txt_file, request, 1);
	if (txt_window.total_rows != 3 || txt_window.rows.size() != 3)
		throw std::runtime_error("unexpected TXT projected subtitle row count");
	if (txt_window.rows[0].actor != "Alice" || txt_window.rows[0].text != "Hello from TXT")
		throw std::runtime_error("TXT reader did not parse actor/text fields");
	if (!txt_window.rows[1].comment || txt_window.rows[1].text != "Internal note")
		throw std::runtime_error("TXT reader did not parse comment prefix");

	{
		ScopedCoreSmokePartialOptions partial_options;
		AssFile partial_default_file;
		LoadDefaultAssFileWithAppOptions(partial_default_file, true, GetSubtitleFormatDefaultStyleCatalog("TXT"));
		if (partial_default_file.Events.empty())
			throw std::runtime_error("default ASS file did not load with partial global options");

		AssFile partial_txt_file;
		txt_reader->ReadFile(&partial_txt_file, txt_path.get(), agi::vfr::Framerate(), "utf-8", {});
		auto partial_txt_window = aegisub::presentation::QueryVisibleSubtitleRows(partial_txt_file, request, 1);
		if (partial_txt_window.total_rows != 3 || partial_txt_window.rows[0].actor != "Alice" || !partial_txt_window.rows[1].comment)
			throw std::runtime_error("TXT reader did not use import defaults with partial global options");

		auto partial_audio = GetAudioProvider("dummy-audio:", path_helper, nullptr, notification_sink, choice_sink);
		if (!partial_audio || partial_audio->GetSampleRate() != 44100)
			throw std::runtime_error("core audio provider manager did not create Dummy audio with partial global options");

		auto partial_video = VideoProviderFactory::GetProvider("?dummy:24:2:16:8:10:20:30:", "", nullptr, choice_sink);
		if (!partial_video || partial_video->GetDecoderName() != "Dummy Video Provider")
			throw std::runtime_error("core video provider manager did not create Dummy video with partial global options");
	}

	auto const stl_bytes = RunEbuTimecodeSmoke(file, artifact_directory);

	agi::vfr::Framerate source(24.0);
	agi::vfr::Framerate destination(25.0);
	auto const transform = BuildAssFramerateTransform(source, destination, 1000, 2500);
	if (transform.new_end_ms <= transform.new_start_ms)
		throw std::runtime_error("framerate transform produced an invalid interval");

	std::cout
		<< "aegisub_core_smoke: rows=" << window.total_rows
		<< " txt_rows=" << txt_window.total_rows
		<< " stl_bytes=" << stl_bytes
		<< " subtitle_provider=\"" << subtitles_provider->GetDebugName() << "\""
		<< " audio_rate=" << audio_provider->GetSampleRate()
		<< " video_frames=" << video_provider->GetFrameCount()
		<< " first_text=\"" << window.rows[0].text << "\""
		<< " transformed=[" << transform.new_start_ms << ", " << transform.new_end_ms << "]\n";
	return 0;
}

}

int main(int argc, char** argv) {
	try {
		bool study = argc == 4 && std::string_view(argv[3]) == "--render-study";
		bool restore = argc == 4 && std::string_view(argv[3]) == "--check-restore";
		if (argc > 3 && ((!study && !restore) || !*argv[2])) throw std::invalid_argument("expected an artifact directory, CSRI provider and --render-study or --check-restore");
		return RunSmoke(argc > 1 ? std::filesystem::path(argv[1]) : std::filesystem::path("artifacts/ebu-timecode-smoke"),
						argc > 2 ? argv[2] : "", study, restore);
	}
	catch (std::exception const& err) {
		std::cerr << "aegisub_core_smoke failed: " << err.what() << '\n';
		return 1;
	}
	catch (std::string const& err) {
		std::cerr << "aegisub_core_smoke failed: " << err;
		if (!err.ends_with('\n')) {
			std::cerr << '\n';
		}
		return 1;
	}
	catch (...) {
		std::cerr << "aegisub_core_smoke failed: unknown exception\n";
		return 1;
	}
}
