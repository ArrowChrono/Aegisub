#include <aegisub/fontcollector/fontcollector.h>

#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace {

bool Contains(char const *text, char const *needle) {
	return text && needle && std::strstr(text, needle);
}

} // namespace

int main() {
	static_assert(AEGISUB_FONTCOLLECTOR_MATCH_MEMORY_ONLY == 2);
	static_assert(AEGISUB_FONTCOLLECTOR_SESSION_OPTIONS_V1_SIZE <=
	              sizeof(AegisubFontCollectorSessionOptions));
	static_assert(AEGISUB_FONT_NAME_NORMALIZATION_REQUEST_V1_SIZE <=
	              sizeof(AegisubFontNameNormalizationRequest));
	static_assert(AEGISUB_FONT_NAME_NORMALIZATION_CHANGE_V1_SIZE <=
	              sizeof(AegisubFontNameNormalizationChange));
	static_assert(AEGISUB_FONT_NAME_NORMALIZATION_SUMMARY_V1_SIZE <=
	              sizeof(AegisubFontNameNormalizationSummary));
	static_assert(AEGISUB_FONT_NAME_NORMALIZATION_BATCH_ITEM_V1_SIZE <=
	              sizeof(AegisubFontNameNormalizationBatchItem));

	AegisubFontNameNormalizationRequest request = {};
	request.struct_size = AEGISUB_FONT_NAME_NORMALIZATION_REQUEST_V1_SIZE;
	request.input_path = "unused.ass";
	request.target = static_cast<AegisubFontNameNormalizationTarget>(99);

	AegisubFontNameNormalizationSummary summary = {};
	summary.struct_size = AEGISUB_FONT_NAME_NORMALIZATION_SUMMARY_V1_SIZE;
	std::array<char, 256> error = {};
	auto result = aegisub_fontcollector_build_normalization_plan(
		&request, nullptr, nullptr, &summary, error.data(), error.size());
	if (result != AEGISUB_FONTCOLLECTOR_INVALID_ARGUMENT ||
	    !Contains(error.data(), "invalid font-name normalization target"))
		return 1;
	if (summary.struct_size != AEGISUB_FONT_NAME_NORMALIZATION_SUMMARY_V1_SIZE)
		return 2;

	AegisubFontNameNormalizationBatchItem item = {};
	item.struct_size = AEGISUB_FONT_NAME_NORMALIZATION_BATCH_ITEM_V1_SIZE;
	item.request = &request;
	item.summary = &summary;
	item.error_buffer = error.data();
	item.error_buffer_size = error.size();
	AegisubFontNameNormalizationBatchItem *item_pointer = &item;
	std::array<char, 256> batch_error = {};
	result = aegisub_fontcollector_build_normalization_plan_batch(
		&item_pointer, 1, batch_error.data(), batch_error.size());
	if (result != AEGISUB_FONTCOLLECTOR_OK)
		return 3;
	if (item.result != AEGISUB_FONTCOLLECTOR_INVALID_ARGUMENT ||
	    !Contains(error.data(), "invalid font-name normalization target"))
		return 4;

	AegisubFontCollectorSessionOptions session_options = {};
	session_options.struct_size = sizeof(session_options);
	session_options.matcher = AEGISUB_FONTCOLLECTOR_MATCHER_PLATFORM;
	session_options.include_system_fonts = 0;
	AegisubFontCollectorSession *session = nullptr;
	result = aegisub_fontcollector_session_create_with_options(
		&session_options,
		nullptr,
		nullptr,
		&session,
		error.data(),
		error.size());
	if (result != AEGISUB_FONTCOLLECTOR_INVALID_ARGUMENT || session ||
	    !Contains(error.data(), "private font options require the libass matcher"))
		return 5;

	// Zero-init leaves include_system_fonts = 0; empty private libass catalog must fail closed.
	session_options = {};
	session_options.struct_size = sizeof(session_options);
	session_options.matcher = AEGISUB_FONTCOLLECTOR_MATCHER_LIBASS;
	session_options.include_system_fonts = 0;
	session = nullptr;
	error = {};
	result = aegisub_fontcollector_session_create_with_options(
		&session_options,
		nullptr,
		nullptr,
		&session,
		error.data(),
		error.size());
	if (result != AEGISUB_FONTCOLLECTOR_INVALID_ARGUMENT || session ||
	    !Contains(error.data(), "libass private catalog requires additional font files"))
		return 6;

	// Exercise the platform provider and the successful batch path with a
	// self-contained fixture. The file lives under the OS temporary directory so
	// the smoke does not depend on a checked-in machine-specific path.
	std::error_code fs_error;
	auto fixture_root = std::filesystem::temp_directory_path(fs_error);
	if (fs_error)
		return 7;
	fixture_root /= "aegisub-fontcollector-api-smoke-"
		+ std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
	if (!std::filesystem::create_directory(fixture_root, fs_error) || fs_error)
		return 8;
	struct FixtureCleanup {
		std::filesystem::path root;
		~FixtureCleanup() {
			std::error_code ignored;
			std::filesystem::remove_all(root, ignored);
		}
	} cleanup{fixture_root};

	auto const input_path = fixture_root / "input.ass";
	{
		std::ofstream output(input_path, std::ios::binary);
		if (!output)
			return 9;
		output << "[Script Info]\n"
			          "ScriptType: v4.00+\n\n"
			          "[V4+ Styles]\n"
			          "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
			          "Style: Default,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n\n"
			          "[Events]\n"
			          "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
			          "Dialogue: 0,0:00:00.00,0:00:01.00,Default,,0,0,0,,API smoke\n";
	}
	auto encode = [](std::filesystem::path const& path) {
		auto bytes = path.generic_u8string();
		return std::string(bytes.begin(), bytes.end());
	};
	auto encoded_path = encode(input_path);

	auto const mixed_path = fixture_root / "mixed.ssa";
	{
		std::ofstream mixed(mixed_path, std::ios::binary);
		mixed << "[Script Info]\nTitle: Source lines\n\n"
		         "[Aegisub Project Garbage]\nVideo Position: 12\n"
		         "[V4 Styles]\n"
		         "Style: Dup,MissingR18A,20,16777215,0,0,0,0,0,1,2,2,2,10,10,10,0,1\n"
		         "[Events]\n; ignored\n"
		         "Comment: 0,0:00:00.00,0:00:01.00,Dup,,0,0,0,,{\\fnMissingR18B}comment\n"
		         "[V4+ Styles]\n\n"
		         "Style: Dup,MissingR18C,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\n"
		         "[Other]\nDialogue: ignored\nStyle: ignored\n[Events]\n"
		         "Dialogue: 0,0:00:00.00,0:00:01.00,Dup,,0,0,0,,{\\fnMissingR18D}text\n";
		mixed.close();
		if (!mixed)
			return 19;
	}
	auto const mixed_input = encode(mixed_path);
	request.input_path = mixed_input.c_str();
	request.encoding = "UTF-8";
	request.target = AEGISUB_FONT_NAME_TARGET_ENGLISH_WIN32;
	struct Locations {
		std::array<int, 2> styles{};
		int comment = 0;
		int dialogue = 0;
	} locations;
	auto record = [](AegisubFontNameNormalizationChange const *change, void *data) {
		auto& lines = *static_cast<Locations *>(data);
		if (change->source_kind == AEGISUB_FONT_NAME_SOURCE_STYLE) {
			if (Contains(change->current_name, "MissingR18A")) lines.styles[0] = change->line;
			if (Contains(change->current_name, "MissingR18C")) lines.styles[1] = change->line;
		}
		else if (change->comment)
			lines.comment = change->line;
		else
			lines.dialogue = change->line;
	};
	result = aegisub_fontcollector_build_normalization_plan(
		&request, record, &locations, &summary, error.data(), error.size());
	if (result != AEGISUB_FONTCOLLECTOR_OK || summary.finding_count != 4 ||
	    locations.styles != std::array{7, 13} || locations.comment != 10 || locations.dialogue != 18)
		return 20;

	session_options = {};
	session_options.struct_size = sizeof(session_options);
	session_options.matcher = AEGISUB_FONTCOLLECTOR_MATCHER_PLATFORM;
	session_options.include_system_fonts = 1;
	session = nullptr;
	error = {};
	result = aegisub_fontcollector_session_create_with_options(
		&session_options,
		nullptr,
		nullptr,
		&session,
		error.data(),
		error.size());
	if (result != AEGISUB_FONTCOLLECTOR_OK || !session)
		return 10;
	struct SessionCleanup {
		AegisubFontCollectorSession *session = nullptr;
		~SessionCleanup() {
			aegisub_fontcollector_session_destroy(session);
		}
	} session_cleanup{session};

	AegisubFontCollectorRequest collect_request = {};
	collect_request.input_path = encoded_path.c_str();
	collect_request.encoding = "UTF-8";
	collect_request.mode = AEGISUB_FONTCOLLECTOR_MODE_CHECK;
	AegisubFontCollectorSummary collect_summary = {};
	AegisubFontCollectorBatchItem collect_item = {};
	collect_item.request = collect_request;
	collect_item.summary = &collect_summary;
	std::array<char, 256> collect_error = {};
	collect_item.error_buffer = collect_error.data();
	collect_item.error_buffer_size = collect_error.size();
	std::array batch{collect_item, collect_item};
	batch[1].request.input_path = mixed_input.c_str();
	batch[1].summary = nullptr;
	std::array<int, 2> usage_lines{};
	for (size_t i = 0; i < batch.size(); ++i) {
		batch[i].usage_user_data = &usage_lines[i];
		batch[i].usage_callback = [](AegisubFontCollectorFontUsage const *usage, void *data) {
			if (usage->line_count == 1)
				*static_cast<int *>(data) = usage->lines[0];
		};
	}
	result = aegisub_fontcollector_session_collect_batch(
		session,
		batch.data(),
		batch.size(),
		collect_error.data(),
		collect_error.size());
	if (result != AEGISUB_FONTCOLLECTOR_OK ||
	    batch[0].result != AEGISUB_FONTCOLLECTOR_OK || batch[1].result != AEGISUB_FONTCOLLECTOR_OK ||
	    usage_lines != std::array{10, 18})
		return 11;

	struct Counts {
		int copied = 0;
		int present = 0;
	} counts;
	auto collect_to = [&](std::filesystem::path const& input, std::filesystem::path const& destination) {
		auto source = encode(input);
		auto target = encode(destination);
		AegisubFontCollectorBatchItem item = {};
		item.request.mode = AEGISUB_FONTCOLLECTOR_MODE_COPY_TO_FOLDER;
		item.request.encoding = "UTF-8";
		item.request.input_path = source.c_str();
		item.request.destination_path = target.c_str();
		counts = {};
		item.summary = &collect_summary;
		item.event_user_data = &counts;
		item.event_callback = [](AegisubFontCollectorEvent const *event, void *data) {
			auto& result = *static_cast<Counts *>(data);
			if (event->type == AEGISUB_FONTCOLLECTOR_EVENT_COLLECTION_COPIED) ++result.copied;
			if (event->type == AEGISUB_FONTCOLLECTOR_EVENT_COLLECTION_ALREADY_EXISTS) ++result.present;
		};
		auto status = aegisub_fontcollector_session_collect_batch(session, &item, 1, error.data(), error.size());
		return status == AEGISUB_FONTCOLLECTOR_OK ? item.result : -1;
	};
	auto output = fixture_root / "not-created";
	if (collect_to(fixture_root / "absent.ass", output) != AEGISUB_FONTCOLLECTOR_COLLECT_FAILED ||
	    std::filesystem::exists(output))
		return 12;
	if (collect_to(input_path, input_path) != AEGISUB_FONTCOLLECTOR_INVALID_DESTINATION ||
	    collect_to(input_path, input_path / "subfolder") != AEGISUB_FONTCOLLECTOR_INVALID_DESTINATION)
		return 13;
	if (collect_summary.copied_font_count || counts.copied || counts.present)
		return 14;
#ifdef _WIN32
	if (collect_to(input_path, output) || counts.copied != 1 || counts.present || collect_summary.copied_font_count != 1)
		return 15;
	auto const font = output / "arial.ttf";
	auto const original = fixture_root / "original.ttf";
	std::filesystem::copy_file(font, original);
	if (collect_to(input_path, output) || counts.copied || counts.present != 1 || collect_summary.copied_font_count != 1)
		return 16;
	std::ofstream(font, std::ios::binary) << "reserved";
	if (collect_to(input_path, output) || counts.copied != 1 || counts.present || collect_summary.copied_font_count != 1)
		return 17;
	auto bytes = [](std::filesystem::path const& path) {
		std::ifstream stream(path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(stream), {});
	};
	if (bytes(font) != "reserved" || bytes(original).empty() || bytes(original) != bytes(output / "arial-2.ttf"))
		return 18;
#endif

	return 0;
}
