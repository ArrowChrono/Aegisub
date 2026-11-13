#include "app_runtime.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "secondary_subtitle_decoder.h"
#include "ui/gacui/secondary_subtitle_loader.h"
#include "ui_services.h"

#include <libaegisub/exception.h>
#include <GacUI.h>

#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>

namespace {
using namespace aegisub::gacui;

void Require(bool condition, char const *message) {
	if (!condition)
		throw std::runtime_error(message);
}

class Queue {
	std::mutex mutex;
	std::condition_variable ready;
	std::deque<agi::dispatch::Thunk> pending;
	std::thread::id owner = std::this_thread::get_id();

	public:
	AppRuntimeMainQueueHooks Hooks() {
		return {.invoke_main = [this](auto task) {
					std::scoped_lock lock(mutex);
					pending.push_back(std::move(task));
					ready.notify_all(); },
				.is_main_thread = [this] { return std::this_thread::get_id() == owner; },
				.flush_main_jobs = [this] { return Flush(); }};
	}
	std::size_t Flush() {
		std::deque<agi::dispatch::Thunk> tasks;
		{
			std::scoped_lock lock(mutex);
			tasks.swap(pending);
		}
		for (auto& task : tasks)
			task();
		return tasks.size();
	}
	void AwaitPublication() {
		std::unique_lock lock(mutex);
		Require(ready.wait_for(lock, std::chrono::seconds(20), [this] { return !pending.empty(); }), "Loader publication exceeded the scenario deadline");
	}
};

class Choice final : public agi::SingleChoiceInteractionSink {
	public:
	std::optional<int> answer;
	int calls = 0;
	std::vector<std::string> labels;
	explicit Choice(std::optional<int> answer) : answer(answer) {}
	std::optional<int> RequestSingleChoice(agi::SingleChoiceInteractionRequest const& request) override {
		++calls;
		labels = request.choices;
		return answer;
	}
};

SecondarySubtitleLoadResult Load(Queue& queue, agi::fs::path path, std::shared_ptr<Choice> choices, SecondarySubtitleSelection selection = {}) {
	SecondarySubtitleLoader loader;
	std::optional<SecondarySubtitleLoadResult> result;
	loader.Start(std::move(path), [&](auto value) { result = std::move(value); }, {}, [choices](auto const&) { return choices; }, {}, selection);
	queue.AwaitPublication();
	queue.Flush();
	Require(result.has_value() && !loader.IsLoading(), "Completion did not release the loader busy state");
	return std::move(*result);
}

void MatroskaSelectionAndReplay(Queue& queue, std::ofstream& report) {
	auto choice = std::make_shared<Choice>(1);
	auto result = Load(queue, "fixtures/multi-ass-utf8.mkv", choice);
	if (result.error)
		std::rethrow_exception(result.error);
	Require(result.document && !result.bitmap && !result.cancelled, "Text selection did not publish exclusively owned text");
	Require(choice->calls == 1 && choice->labels.size() == 2, "Matroska candidates did not share one explicit selection");
	Require(result.track_number == 2 && result.track_label == "2 (S_TEXT/UTF8 eng): UTF8 notes", "Selected container track identity was lost");
	auto snapshot = result.document->CreateSaveSnapshot();
	Require(snapshot->Events.size() == 4 && snapshot->Events.front().Text == "UTF8 first Ω\\N日本語 😀", "Selected UTF8 track content was not preserved");
	Require(snapshot->Events.front().Start.GetMillisecond() == 125 && snapshot->Events.front().End.GetMillisecond() == 1875, "Selected text track lost exact packet times");
	auto replay_choices = std::make_shared<Choice>(std::nullopt);
	auto replay = Load(queue, "fixtures/multi-ass-utf8.mkv", replay_choices, {.track_number = 2});
	Require(replay.document && !replay.error && !replay.cancelled && replay_choices->calls == 0, "Reload did not replay the explicitly selected track");
	auto unavailable = Load(queue, "fixtures/multi-ass-utf8.mkv", replay_choices, {.track_number = 99});
	Require(unavailable.error && !unavailable.document && !unavailable.bitmap && replay_choices->calls == 0, "Unavailable replay silently selected another track");
	auto cancel = Load(queue, "fixtures/multi-ass-utf8.mkv", std::make_shared<Choice>(std::nullopt));
	Require(cancel.cancelled && !cancel.document && !cancel.bitmap && !cancel.error, "Track cancellation leaked a source");
	report << "PASS MatroskaSelectionAndReplay\n";
}

void CancellationWinsBeforePublication(Queue& queue, std::ofstream& report) {
	SecondarySubtitleLoader loader;
	std::optional<SecondarySubtitleLoadResult> result;
	loader.Start("fixtures/multi-ass-utf8.mkv", [&](auto value) { result = std::move(value); }, {}, [](auto const&) { return std::make_shared<Choice>(0); });
	queue.AwaitPublication();
	Require(loader.IsLoading(), "Busy ended before main-thread publication");
	loader.CancelAndWait();
	queue.Flush();
	Require(result && result->cancelled && !result->document && !result->bitmap, "Cancellation after parsing published an owned source");
	bool called = false;
	{
		SecondarySubtitleLoader destroyed;
		destroyed.Start("fixtures/multi-ass-utf8.mkv", [&](auto const&) { called = true; }, {}, [](auto const&) { return std::make_shared<Choice>(0); });
		queue.AwaitPublication();
	}
	queue.Flush();
	Require(!called, "Destroyed loader invoked its pending UI completion");
	report << "PASS CancellationWinsBeforePublication\n";
}

void PgsRemainsBitmap(Queue& queue, std::ofstream& report) {
	std::ofstream("source.sup", std::ios::binary).write("PG\0\1\x5f\x90\0\0\0\0\x80\0\0", 13);
	auto result = Load(queue, "source.sup", {});
	if (secondary_subtitle_decoder::IsAvailable(kSecondarySubtitleCodecHdmvPgs)) {
		if (result.error)
			std::rethrow_exception(result.error);
		Require(result.bitmap && !result.document && result.bitmap->packets.size() == 1, "PGS was not published exclusively as bitmap packets");
		Require(result.bitmap->packets.front().pts_ns == 1000000000, "PGS timestamps changed in the loader");
	}
	else {
		Require(result.error && !result.bitmap && !result.document, "Unavailable PGS decoder did not fail without a source");
		report << "CONFIG PGS decoder unavailable; availability rejection verified\n";
	}
	report << "PASS PgsRemainsBitmap\n";
}

std::string VobSubSector(unsigned char stream_id, unsigned char pixel) {
	std::string spu("\x00\x24\x00\x06\x90\x90\x00\x00\x00\x1e\x03\x00\x10\x04\x00\xf0\x05\x00\x00\x01\x00\x00\x01\x06\x00\x04\x00\x05\x01\xff\x00\x5a\x00\x1e\x02\xff", 36);
	spu[4] = static_cast<char>(pixel);
	std::string sector("\0\0\1\xba\x44\0\0\0\0\0\0\0\0\0\0\0\1\xbd\0\x28\x80\0\0", 23);
	sector.push_back(static_cast<char>(stream_id));
	sector += spu;
	auto const padding = 2048 - sector.size() - 6;
	sector.append("\0\0\1\xbe", 4);
	sector.push_back(static_cast<char>(padding >> 8));
	sector.push_back(static_cast<char>(padding));
	sector.append(padding, static_cast<char>(0xff));
	return sector;
}

void VobSubSelectsAndReplaysNonDefaultTrack(Queue& queue, std::ofstream& report) {
	std::ofstream("paired.idx") << "# VobSub index file, v7 (do not modify this line!)\nsize: 720x480\npalette: 000000, ff0000, 00ff00, 0000ff, ffffff, 808080, 800000, 008000, 000080, 808000, 800080, 008080, c0c0c0, ff8080, 80ff80, 8080ff\nlangidx: 2\nid: en, index: 2\ntimestamp: 00:00:01:000, filepos: 000000000\nid: fr, index: 7\ntimestamp: 00:00:02:000, filepos: 000000800\n";
	auto packets = VobSubSector(0x22, 0x90) + VobSubSector(0x27, 0x91);
	std::ofstream("paired.sub", std::ios::binary).write(packets.data(), static_cast<std::streamsize>(packets.size()));
	auto choices = std::make_shared<Choice>(1);
	auto result = Load(queue, "paired.idx", choices);
	if (secondary_subtitle_decoder::IsAvailable(kSecondarySubtitleCodecDvdSubtitle)) {
		if (result.error)
			std::rethrow_exception(result.error);
		Require(result.bitmap && !result.document && result.vobsub_track_index == 7 && choices->calls == 1 && choices->labels.size() == 2, "VobSub non-default language selection lost its identity");
		Require(result.bitmap->packets.size() == 1 && result.bitmap->packets.front().pts_ns == 2000000000 && static_cast<unsigned char>(result.bitmap->packets.front().payload[4]) == 0x91, "VobSub selected another language's packet stream");
		auto replay_choices = std::make_shared<Choice>(std::nullopt);
		auto replay = Load(queue, "paired.idx", replay_choices, {.vobsub_track_index = 7});
		Require(replay.bitmap && !replay.error && replay.vobsub_track_index == 7 && replay_choices->calls == 0, "VobSub reload reprompted or changed language");
		Require(std::filesystem::remove("paired.sub"), "Could not remove the owned VobSub companion fixture");
		auto missing = Load(queue, "paired.idx", replay_choices, {.vobsub_track_index = 7});
		Require(missing.error && !missing.document && !missing.bitmap, "Missing VobSub companion did not reject the source");
	}
	else {
		Require(result.error && !result.bitmap && !result.document && choices->calls == 0, "Unavailable VobSub decoder did not fail before track interaction");
		report << "CONFIG VobSub decoder unavailable; availability rejection verified\n";
	}
	report << "PASS VobSubSelectsAndReplaysNonDefaultTrack\n";
}

void Run() {
	std::ofstream report("secondary-loader-result.txt", std::ios::trunc);
	Queue queue;
	AppRuntime runtime;
	auto profile = std::filesystem::current_path() / "secondary-loader-profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.main_queue_hooks = queue.Hooks();
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), error.c_str());
	MatroskaSelectionAndReplay(queue, report);
	CancellationWinsBeforePublication(queue, report);
	PgsRemainsBitmap(queue, report);
	VobSubSelectsAndReplaysNonDefaultTrack(queue, report);
	runtime.Shutdown();
	report << "STATUS passed\n";
}
}

void GuiMain() {
	try {
		Run();
	}
	catch (agi::Exception const& error) {
		std::ofstream("secondary-loader-result.txt", std::ios::app) << "STATUS failed\n"
																	<< error.GetMessage() << '\n';
	}
	catch (std::exception const& error) {
		std::ofstream("secondary-loader-result.txt", std::ios::app) << "STATUS failed\n"
																	<< error.what() << '\n';
	}
}
