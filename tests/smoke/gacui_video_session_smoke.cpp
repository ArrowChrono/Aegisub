#include "gacui_owned_io.h"
#include "gacui_window_capture.h"
#include "ui/gacui/preferences_dialog.h"
#include "ui/gacui/preferences_options.h"
#include "app_runtime.h"
#include "options.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "visual_text_edit.h"
#include "visual_tool_render_snapshot.h"
#include "include/aegisub/video_provider.h"
#include "scenechange_keyframe_cache.h"
#include "secondary_subtitle_packet_stream.h"
#include "secondary_subtitle_decoder.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/secondary_subtitle_view.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/video_session.h"
#include "ui/gacui/video_window.h"
#include "video_provider_manager.h"

#include <libaegisub/background_runner.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/keyframe.h>
#include <libaegisub/json.h>
#include <libaegisub/scope_exit.h>

#include <GacUI.h>
#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using aegisub::gacui::VideoSession;
using aegisub::gacui::VideoSessionCallbacks;
using aegisub::gacui::VideoSessionSnapshot;
using aegisub::media_open::MediaOpenRequest;
using aegisub::media_open::OpenStatus;
using Clock = std::chrono::steady_clock;

void Require(bool condition, std::string_view message) {
	if (!condition)
		throw std::runtime_error(std::string(message));
}

class ManualMainQueue {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> pending;
	std::thread::id owner = std::this_thread::get_id();

	public:
	AppRuntimeMainQueueHooks Hooks() {
		return {
			.invoke_main = [this](agi::dispatch::Thunk task) {
				{
					std::scoped_lock lock(mutex);
					pending.push_back(std::move(task));
				}
				changed.notify_all(); },
			.is_main_thread = [this] { return std::this_thread::get_id() == owner; },
			.flush_main_jobs = [this] { return Flush(); }};
	}

	std::size_t Flush() {
		std::deque<agi::dispatch::Thunk> ready;
		{
			std::scoped_lock lock(mutex);
			ready.swap(pending);
		}
		for (auto& task : ready)
			task();
		return ready.size();
	}

	void WaitForPost() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(5), [&] { return !pending.empty(); }),
				"The worker did not queue its UI completion before the deadline");
	}

	template <class Predicate>
	void Until(Predicate&& done) {
		auto deadline = Clock::now() + std::chrono::seconds(10);
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				Require(changed.wait_until(lock, deadline, [&] { return !pending.empty(); }),
						"The video session did not reach its expected state before the deadline");
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
			Require(Clock::now() < deadline, "Video session callbacks exceeded the total wait deadline");
		}
	}
};

// Gates establish ordering, not a race-dependent delay. Both sides have finite
// deadlines, and each test releases its gates even while unwinding a failure.
class Gate {
	std::mutex mutex;
	std::condition_variable changed;
	bool entered = false;
	bool released = false;

	public:
	void Enter() {
		std::unique_lock lock(mutex);
		entered = true;
		changed.notify_all();
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return released; }),
				"A controlled worker gate was not released before the deadline");
	}
	void WaitEntered() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(5), [&] { return entered; }),
				"The controlled worker did not enter its gate before the deadline");
	}
	void Release() {
		{
			std::scoped_lock lock(mutex);
			released = true;
		}
		changed.notify_all();
	}
};

struct DecodeControl {
	std::mutex mutex;
	std::vector<int> decoded;
	std::shared_ptr<Gate> gate;
	int gated_frame = -1;
	int failing_frame = -1;
	std::thread::id ui_thread = std::this_thread::get_id();

	std::vector<int> Decoded() {
		std::scoped_lock lock(mutex);
		return decoded;
	}
};

class ScriptedProvider : public VideoProvider {
	std::shared_ptr<DecodeControl> control;
	unsigned char identity;

	public:
	ScriptedProvider(std::shared_ptr<DecodeControl> control, unsigned char identity = 29)
		: control(std::move(control)), identity(identity) {}
	void GetFrame(int index, VideoFrame& frame) override {
		Require(std::this_thread::get_id() != control->ui_thread, "Decoding blocked the UI thread");
		{
			std::scoped_lock lock(control->mutex);
			control->decoded.push_back(index);
		}
		if (index == control->gated_frame)
			control->gate->Enter();
		if (index == control->failing_frame)
			throw VideoDecodeError("scripted frame decode failure");
		Require(index >= 0 && index < 8, "The session sent an out-of-range frame to the decoder");
		frame.width = 8;
		frame.height = 4;
		frame.pitch = 32;
		frame.flipped = false;
		frame.data.resize(frame.pitch * frame.height);
		for (std::size_t i = 0; i < frame.data.size(); i += 4) {
			frame.data[i] = static_cast<unsigned char>(index);
			frame.data[i + 1] = identity;
			frame.data[i + 2] = 71;
			frame.data[i + 3] = 255;
		}
	}
	void SetColorSpace(std::string const&) override {}
	[[nodiscard]] int GetFrameCount() const override { return 8; }
	[[nodiscard]] int GetWidth() const override { return 8; }
	[[nodiscard]] int GetHeight() const override { return 4; }
	[[nodiscard]] double GetDAR() const override { return 2.0; }
	[[nodiscard]] agi::vfr::Framerate GetFPS() const override { return agi::vfr::Framerate(25.0); }
	[[nodiscard]] std::vector<int> GetKeyFrames() const override { return {0, 4}; }
	[[nodiscard]] std::string GetColorSpace() const override { return "None"; }
	[[nodiscard]] std::string GetDecoderName() const override { return "ScriptedDecoder"; }
	[[nodiscard]] std::string GetWarning() const override { return "scripted metadata warning"; }
	[[nodiscard]] bool HasAudio() const override { return true; }
};

#ifdef WITH_SCENECHANGE
struct SceneChangeControl {
	std::shared_ptr<Gate> gate;
	std::atomic<int> prepared = 0;
	std::atomic<int> scans = 0;
	std::atomic<bool> alternate_backend = false;
	std::atomic<bool> cancelled = false;
	std::atomic<bool> wait_for_cancellation = false;
	std::thread::id ui_thread = std::this_thread::get_id();
	std::string generated_token;
	agi::fs::path generated_path;
};

class SceneChangeProvider final : public ScriptedProvider {
	std::shared_ptr<SceneChangeControl> control;

	public:
	SceneChangeProvider(std::shared_ptr<DecodeControl> decode, std::shared_ptr<SceneChangeControl> control)
		: ScriptedProvider(std::move(decode)), control(std::move(control)) {}
	[[nodiscard]] std::optional<scenechange::KeyframeRequest> PrepareSceneChangeKeyframes() const override {
		Require(std::this_thread::get_id() != control->ui_thread, "SceneChange capability probing blocked the UI thread");
		++control->prepared;
		scenechange::Api api;
		api.backend = control->alternate_backend ? scenechange::Api::Backend::ScxvidProvider : scenechange::Api::Backend::WwxdProvider;
		return scenechange::KeyframeRequest(api);
	}
	void GenerateSceneChangeKeyframes(scenechange::KeyframeRequest const& request, agi::fs::path const& output, agi::ProgressSink *progress) override {
		Require(std::this_thread::get_id() != control->ui_thread, "SceneChange scanning blocked the UI thread");
		control->generated_token = request.GetCacheToken();
		control->generated_path = output;
		++control->scans;
		progress->SetTitle("Controlled scene scan");
		progress->SetMessage("Scanning eight frames");
		for (int value = 1; value <= 4096; ++value)
			progress->SetProgress(value, 4096);
		if (control->wait_for_cancellation) {
			auto deadline = Clock::now() + std::chrono::seconds(10);
			while (!progress->IsCancelled() && Clock::now() < deadline)
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			Require(progress->IsCancelled(), "The owned scanner did not receive cancellation before its deadline");
		}
		if (control->gate)
			control->gate->Enter();
		if (progress->IsCancelled()) {
			control->cancelled = true;
			throw agi::UserCancelException("controlled SceneChange cancellation");
		}
		agi::keyframe::Save(output, {0, 2, 5, 7});
	}
};

#endif

struct Observer {
	std::thread::id ui_thread = std::this_thread::get_id();
	std::vector<VideoSessionSnapshot> states;
	std::vector<VideoRenderPacket> frames;
	std::vector<double> times;
	std::vector<std::string> errors;
	std::vector<agi::SingleChoiceInteractionRequest> choices;
	std::function<void(std::optional<int>)> choice_reply;
	std::vector<bool> scenechange_confirmations;
	std::function<void(bool)> scenechange_reply;

	void CheckThread() const {
		Require(std::this_thread::get_id() == ui_thread && agi::dispatch::IsMainThread(),
				"A session callback ran outside the configured UI thread");
	}
	VideoSessionCallbacks Callbacks() {
		return {
			.on_state_changed = [this](VideoSessionSnapshot const& snapshot) { CheckThread(); states.push_back(snapshot); },
			.on_frame_ready = [this](VideoRenderPacket packet, double time) { CheckThread(); frames.push_back(std::move(packet)); times.push_back(time); },
			.on_error = [this](std::string const& error) { CheckThread(); errors.push_back(error); },
			.on_choice = [this](agi::SingleChoiceInteractionRequest const& request, std::function<void(std::optional<int>)> reply) {
				CheckThread();
				choices.push_back(request);
				choice_reply = std::move(reply); },
			.on_scenechange_confirmation = [this](bool cache_exists, std::function<void(bool)> reply) {
				CheckThread();
				scenechange_confirmations.push_back(cache_exists);
				scenechange_reply = std::move(reply); }};
	}
};

using Bytes = std::vector<unsigned char>;

void U32(Bytes& bytes, std::uint32_t value) {
	for (int shift = 0; shift < 32; shift += 8)
		bytes.push_back(static_cast<unsigned char>(value >> shift));
}

void U16(Bytes& bytes, std::uint16_t value) {
	bytes.push_back(static_cast<unsigned char>(value));
	bytes.push_back(static_cast<unsigned char>(value >> 8));
}

void Text(Bytes& bytes, std::string_view value) {
	bytes.insert(bytes.end(), value.begin(), value.end());
}

void Chunk(Bytes& target, std::string_view name, Bytes const& payload) {
	Text(target, name);
	U32(target, static_cast<std::uint32_t>(payload.size()));
	target.insert(target.end(), payload.begin(), payload.end());
	if (payload.size() % 2)
		target.push_back(0);
}

void WriteFixtures() {
#ifdef WITH_SCENECHANGE
	for (auto const *path : {"scenechange-owned.fake", "scenechange-retire.fake", "scenechange-replacement.fake",
							 "scenechange-shutdown.fake", "scenechange-scanning.fake", "scenechange-after-scan.fake"}) {
		std::ofstream source(path, std::ios::binary);
		source << "Controlled eight-frame SceneChange source\n";
		Require(static_cast<bool>(source), "Could not write the generated SceneChange source fixture");
	}
#endif
	{
		std::ofstream out("session.y4m", std::ios::binary);
		out << "YUV4MPEG2 W8 H4 F25:1 Ip A1:1 C420jpeg\n";
		for (int frame = 0; frame < 2; ++frame) {
			out << "FRAME\n";
			for (int i = 0; i < 32; ++i)
				out.put(frame ? static_cast<char>(235) : 16);
			for (int i = 0; i < 16; ++i)
				out.put(static_cast<char>(128));
		}
		Require(static_cast<bool>(out), "Could not write the generated Y4M fixture");
	}
	// Three 8x4, 24-bit BI_RGB frames in a minimal indexed AVI. Generate the
	// real container here so the smoke requires neither ffmpeg nor binary data.
	Bytes avih;
	for (auto field : std::array<std::uint32_t, 14>{40000, 2400, 0, 16, 3, 0, 1, 96, 8, 4, 0, 0, 0, 0})
		U32(avih, field);
	Bytes strh;
	Text(strh, "vidsDIB ");
	U32(strh, 0);
	U16(strh, 0);
	U16(strh, 0);
	for (auto field : std::array<std::uint32_t, 8>{0, 1, 25, 0, 3, 96, 0xffffffff, 0})
		U32(strh, field);
	for (auto edge : std::array<std::uint16_t, 4>{0, 0, 8, 4})
		U16(strh, edge);
	Bytes strf;
	U32(strf, 40);
	U32(strf, 8);
	U32(strf, 4);
	U16(strf, 1);
	U16(strf, 24);
	for (auto field : std::array<std::uint32_t, 6>{0, 96, 0, 0, 0, 0})
		U32(strf, field);
	Bytes strl;
	Text(strl, "strl");
	Chunk(strl, "strh", strh);
	Chunk(strl, "strf", strf);
	Bytes hdrl;
	Text(hdrl, "hdrl");
	Chunk(hdrl, "avih", avih);
	Chunk(hdrl, "LIST", strl);
	Bytes movi;
	Text(movi, "movi");
	Bytes index;
	for (int frame = 0; frame < 3; ++frame) {
		Text(index, "00db");
		U32(index, 16);
		U32(index, static_cast<std::uint32_t>(movi.size()));
		U32(index, 96);
		Bytes pixels;
		for (int pixel = 0; pixel < 32; ++pixel) {
			pixels.push_back(frame ? 255 : 0);
			pixels.push_back(frame == 1 ? 255 : 0);
			pixels.push_back(frame == 1 ? 255 : 0);
		}
		Chunk(movi, "00db", pixels);
	}
	Bytes avi;
	Text(avi, "AVI ");
	Chunk(avi, "LIST", hdrl);
	Chunk(avi, "LIST", movi);
	Chunk(avi, "idx1", index);
	Bytes file;
	Chunk(file, "RIFF", avi);
	std::ofstream out("session.avi", std::ios::binary);
	out.write(reinterpret_cast<char const *>(file.data()), static_cast<std::streamsize>(file.size()));
	Require(static_cast<bool>(out), "Could not write the generated AVI fixture");
}

void RequireFramePixels(VideoFrame const& frame, std::array<int, 3> expected) {
	Require(frame.width == 8 && frame.height == 4 && frame.pitch >= 32,
			"The decoded frame lost its storage or dimensions");
	for (std::size_t y = 0; y < frame.height; ++y) {
		for (std::size_t x = 0; x < frame.width; ++x) {
			for (std::size_t channel = 0; channel < expected.size(); ++channel) {
				auto actual = frame.data[y * frame.pitch + x * 4 + channel];
				Require(std::abs(static_cast<int>(actual) - expected[channel]) <= 1,
						"The decoded fixture frame has unexpected BGR pixels");
			}
		}
	}
}

void RequirePixels(VideoRenderPacket const& packet, std::array<int, 3> expected) {
	auto frame = packet.DisplayFrame();
	Require(frame != nullptr, "The delivered packet carried no display frame");
	RequireFramePixels(*frame, expected);
}

class SessionSmoke {
	std::ofstream report{"video-session-result.txt"};
	ManualMainQueue queue;
	AppRuntime runtime;

	void Pass(char const *name) {
		report << "PASS " << name << '\n'
			   << std::flush;
	}

	void WaitOpened(VideoSession& session, agi::fs::path const& path) {
		queue.Until([&] { return !session.Snapshot().opening && (session.Snapshot().displayed_frame == 0 || !session.Snapshot().last_open.opened); });
		auto const& state = session.Snapshot();
		Require(state.loaded && state.path == path && state.last_open.opened && state.displayed_frame == 0,
				"Opening did not install the requested video and its first frame: " + state.last_open.error);
	}

	void VisualPreviewTransactions() {
		class Snapshot final : public VisualToolRenderSnapshot {
			public:
			Snapshot() : VisualToolRenderSnapshot(std::make_shared<VisualToolRenderContext>()) {}
			void Draw(VideoOverlayDrawContext&) const override {}
		};
		auto drawing = [](char const *color) { return std::string(R"({\an7\pos(0,0)\bord0\shad0\1c&H)") + color + "&\\p1}m 0 0 l 8 0 8 4 0 4"; };
		AssFile document;
		document.LoadDefault();
		document.SetScriptInfo("PlayResX", "8");
		document.SetScriptInfo("PlayResY", "4");
		auto& line = document.Events.front();
		line.Row = 0;
		line.Text = drawing("FF0000");
		Observer observer;
		auto decode = std::make_shared<DecodeControl>();
		VideoSession session(observer.Callbacks(), [decode](auto const&, auto, auto const&) {
			return std::make_unique<ScriptedProvider>(decode);
		});
		session.SetSubtitles(&document);
		session.Open("visual-preview.scripted");
		WaitOpened(session, "visual-preview.scripted");
		Require(session.Snapshot().subtitles_ready && observer.errors.empty(), "The visual-preview subtitle renderer did not initialize");
		auto pixels = [&] { return BakePacketForCpuReadback(observer.frames.back())->data; };
		auto const initial = pixels();
		auto const decoded = decode->Decoded();
		auto snapshot = std::make_shared<Snapshot>();
		std::vector<VisualTextEdit> edits{{.id = line.Id, .row = 0, .original_text = line.Text.get(), .text = drawing("00FF00")}};
		Require(session.BeginVisualPreview(&document, 101), "A valid visual preview did not begin");
		Require(!session.BeginVisualPreview(&document, 102), "A second visual interaction replaced an active preview");
		Require(session.UpdateVisualPreview(edits, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleIntermediate, .visual_interaction_id = 101, .visual_tool_snapshot = snapshot}), "A valid visual preview was rejected");
		queue.Until([&] { return observer.frames.back().visual_interaction_id == 101; });
		Require(observer.frames.back().delivery_class == VideoRenderDeliveryClass::VisualSubtitleIntermediate && observer.frames.back().visual_tool_snapshot == snapshot, "The preview packet lost its tool snapshot or interaction identity");
		auto const preview = pixels();
		Require(initial != preview && line.Text.get() == edits[0].original_text, "The visual preview did not change rendered pixels without changing the document");
		line.Text = edits[0].text;
		AssDialogue const *changed[] = {&line};
		session.UpdateSubtitles(&document, {.type = AssFile::COMMIT_DIAG_TEXT, .single_line = &line, .changed_lines = changed});
		session.EndVisualPreview(&document, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleFinal, .visual_interaction_id = 101, .visual_tool_snapshot = snapshot});
		queue.Until([&] { return observer.frames.back().delivery_class == VideoRenderDeliveryClass::VisualSubtitleFinal; });
		Require(observer.frames.back().visual_interaction_id == 101 && observer.frames.back().visual_tool_snapshot == snapshot && pixels() == preview, "The committed final frame lost its matching preview geometry or pixels");
		Require(decode->Decoded() == decoded, "Subtitle-only visual updates decoded the unchanged source frame again");
		Pass("VideoSessionVisualPreviewCommitsFinalSnapshotWithoutSourceRedecode");

		auto const committed = pixels();
		edits[0].original_text = line.Text.get();
		edits[0].text = drawing("0000FF");
		Require(session.BeginVisualPreview(&document, 103) && session.UpdateVisualPreview(edits, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleIntermediate, .visual_interaction_id = 103}), "The cancellation preview did not start");
		queue.Until([&] { return observer.frames.back().visual_interaction_id == 103; });
		Require(pixels() != committed, "The cancellation preview never rendered its draft");
		session.EndVisualPreview(&document, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleFinal, .visual_interaction_id = 103});
		queue.Until([&] { return observer.frames.back().visual_interaction_id == 103 && observer.frames.back().delivery_class == VideoRenderDeliveryClass::VisualSubtitleFinal; });
		Require(pixels() == committed && line.Text.get() == edits[0].original_text, "Cancelling the preview did not restore the current committed document");
		Pass("VideoSessionVisualPreviewCancellationRestoresCommittedPixels");

		Require(session.BeginVisualPreview(&document, 104) && session.UpdateVisualPreview(edits, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleIntermediate, .visual_interaction_id = 104}), "The stale preview did not start");
		line.Text = drawing("FFFFFF");
		session.UpdateSubtitles(&document, {.type = AssFile::COMMIT_DIAG_TEXT, .single_line = &line, .changed_lines = changed});
		Require(!session.UpdateVisualPreview(edits, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleIntermediate, .visual_interaction_id = 104}), "A stale visual edit overwrote a newer committed line");
		session.EndVisualPreview(&document, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleFinal, .visual_interaction_id = 104});
		queue.Until([&] { return observer.frames.back().visual_interaction_id == 104 && observer.frames.back().delivery_class == VideoRenderDeliveryClass::VisualSubtitleFinal; });
		auto const after_external = pixels();
		Require(after_external != committed && line.Text.get() == drawing("FFFFFF"), "Ending a stale preview restored an obsolete original text");
		auto const accepted = observer.frames.size();
		session.SetSubtitles(&document);
		queue.Until([&] { return observer.frames.size() > accepted; });
		Require(pixels() == after_external && observer.errors.empty(), "The stale preview final frame differs from a fresh render of the current document");
		Pass("VideoSessionVisualPreviewStaleEditPreservesNewerCommittedPixels");
		Require(session.BeginVisualPreview(&document, 105), "The structural replacement preview did not start");
		auto const full_syncs = session.Snapshot().subtitle_full_sync_count;
		{
			AssFile replacement(document);
			replacement.Events.front().Text = drawing("FFFF00");
			document.swap(replacement);
		}
		session.EndVisualPreview(&document, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleFinal, .visual_interaction_id = 105});
		queue.Until([&] { return observer.frames.back().visual_interaction_id == 105; });
		Require(pixels() != after_external && session.Snapshot().subtitle_full_sync_count == full_syncs + 1, "Ending a preview after structural replacement did not reload the current document");
		Pass("VideoSessionVisualPreviewStructuralReplacementRestoresCurrentRows");
		auto const before_clear = observer.frames.size();
		session.SetSubtitles(nullptr);
		queue.Until([&] { return observer.frames.size() > before_clear; });
		Require(!session.Snapshot().subtitles_ready, "Clearing subtitles retained a ready document preview");
		auto const before_restore = observer.frames.size();
		session.SetSubtitles(&document);
		queue.Until([&] { return observer.frames.size() > before_restore; });
		Require(session.Snapshot().subtitles_ready && session.BeginVisualPreview(&document, 106), "Reusing the installed renderer after clearing subtitles did not restore visual tools");
		session.EndVisualPreview(&document, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleFinal, .visual_interaction_id = 106});
		queue.Until([&] { return observer.frames.back().visual_interaction_id == 106; });
		Pass("VideoSessionVisualPreviewResumesAfterClearingSubtitles");
		auto half_drawing = [](char const *color, int x) { return std::string("{\\an7\\pos(") + std::to_string(x) + R"(,0)\bord0\shad0\1c&H)" + color + "&\\p1}m 0 0 l 4 0 4 4 0 4"; };
		auto& first = document.Events.front();
		first.Text = half_drawing("FF0000", 0);
		auto added = std::make_unique<AssDialogue>();
		added->Row = 1;
		added->Text = half_drawing("00FF00", 4);
		document.Events.push_back(*added.release());
		auto& second = document.Events.back();
		auto const before_pair = observer.frames.size();
		session.UpdateSubtitles(&document, {.type = AssFile::COMMIT_DIAG_ADDREM, .single_line = nullptr, .changed_lines = {}});
		queue.Until([&] { return observer.frames.size() > before_pair; });
		auto const pair_baseline = pixels();
		auto region = [](Bytes const& bytes, int from, int to) {
			Bytes result;
			for (int y = 0; y < 4; ++y)
				result.insert(result.end(), bytes.begin() + y * 32 + from * 4, bytes.begin() + y * 32 + to * 4);
			return result;
		};
		std::vector<VisualTextEdit> pair{
			{.id = first.Id, .row = first.Row, .original_text = first.Text.get(), .text = half_drawing("0000FF", 0)},
			{.id = second.Id, .row = second.Row, .original_text = second.Text.get(), .text = half_drawing("FFFFFF", 4)}};
		Require(session.BeginVisualPreview(&document, 107), "The cumulative multi-row preview did not start");
		auto publish_pair = [&](std::span<VisualTextEdit const> cumulative) {
			auto const before = observer.frames.size();
			Require(session.UpdateVisualPreview(cumulative, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleIntermediate, .visual_interaction_id = 107, .visual_tool_snapshot = snapshot}), "A valid cumulative preview batch was rejected");
			queue.Until([&] { return observer.frames.size() > before; });
			Require(observer.frames.back().visual_interaction_id == 107 && observer.frames.back().visual_tool_snapshot == snapshot, "The cumulative preview lost its packet identity");
		};
		publish_pair(pair);
		auto const both = pixels();
		Require(region(both, 0, 4) != region(pair_baseline, 0, 4) && region(both, 4, 8) != region(pair_baseline, 4, 8), "The two-row preview did not change both visible subtitle regions");
		auto invalid = pair;
		invalid.front().text = half_drawing("00FFFF", 0);
		++invalid.back().id;
		auto const submissions = session.Snapshot().subtitle_incremental_sync_count;
		Require(!session.UpdateVisualPreview(invalid, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleIntermediate, .visual_interaction_id = 107}), "An invalid final target accepted the first row of a preview batch");
		invalid = pair;
		invalid.front().text = half_drawing("00FFFF", 0);
		invalid.push_back(pair.back());
		bool duplicate_rejected = false;
		try {
			session.UpdateVisualPreview(invalid, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleIntermediate, .visual_interaction_id = 107});
		}
		catch (std::invalid_argument const&) {
			duplicate_rejected = true;
		}
		Require(duplicate_rejected && !session.UpdateVisualPreview(pair, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleIntermediate, .visual_interaction_id = 999}), "A duplicate target or foreign interaction identity was accepted");
		Require(session.Snapshot().subtitle_incremental_sync_count == submissions, "A rejected preview batch published partially validated rows");
		session.Seek(1);
		queue.Until([&] { return session.Snapshot().displayed_frame == 1; });
		Require(pixels() == both && first.Text.get() == pair[0].original_text && second.Text.get() == pair[1].original_text, "A rejected preview batch changed rendered or committed subtitles");
		Pass("VideoSessionVisualPreviewRejectsInvalidBatchAtomically");
		publish_pair(std::span<VisualTextEdit const>(pair).subspan(1));
		auto const only_second = pixels();
		AssFile expected(document);
		expected.Events.back().Text = pair[1].text;
		Observer reference_observer;
		auto reference_decode = std::make_shared<DecodeControl>();
		VideoSession reference(reference_observer.Callbacks(), [reference_decode](auto const&, auto, auto const&) {
			return std::make_unique<ScriptedProvider>(reference_decode);
		});
		reference.SetSubtitles(&expected);
		reference.Open("visual-preview-full-reference.scripted");
		WaitOpened(reference, "visual-preview-full-reference.scripted");
		reference.Seek(session.Snapshot().displayed_frame);
		queue.Until([&] { return reference.Snapshot().displayed_frame == session.Snapshot().displayed_frame; });
		auto const only_second_reference = BakePacketForCpuReadback(reference_observer.frames.back())->data;
		auto const before_committed_reference = reference_observer.frames.size();
		reference.SetSubtitles(&document);
		queue.Until([&] { return reference_observer.frames.size() > before_committed_reference; });
		auto const committed_reference = BakePacketForCpuReadback(reference_observer.frames.back())->data;
		Require(reference_observer.errors.empty(), "The independent full-render reference reported an error");
		reference.Shutdown();
		queue.Flush();
		Require(only_second == only_second_reference, "Removing one cumulative draft row differs from an independent full render of the remaining draft");
		Require(only_second != committed_reference && only_second != both && first.Text.get() == pair[0].original_text && second.Text.get() == pair[1].original_text, "Removing one cumulative draft row lost the remaining draft or changed committed subtitles");
		publish_pair({});
		Require(pixels() == committed_reference && first.Text.get() == pair[0].original_text && second.Text.get() == pair[1].original_text, "An empty cumulative draft did not restore all committed pixels without modifying the document");
		session.EndVisualPreview(&document, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleFinal, .visual_interaction_id = 107, .visual_tool_snapshot = snapshot});
		queue.Until([&] { return observer.frames.back().visual_interaction_id == 107 && observer.frames.back().delivery_class == VideoRenderDeliveryClass::VisualSubtitleFinal; });
		Require(pixels() == committed_reference && observer.errors.empty(), "The empty cumulative draft did not finalize the committed frame");
		Pass("VideoSessionVisualPreviewCumulativeOmissionsRestoreCommittedPixels");
		auto owned_document = std::make_unique<AssFile>(document);
		auto const before_owned = observer.frames.size();
		session.SetSubtitles(owned_document.get());
		queue.Until([&] { return observer.frames.size() > before_owned; });
		auto begin_lifecycle_draft = [&](AssFile const *source, std::uint64_t id) {
			auto const& target = source->Events.front();
			std::vector<VisualTextEdit> draft{{.id = target.Id, .row = target.Row, .original_text = target.Text.get(), .text = half_drawing("0000FF", 0)}};
			Require(session.BeginVisualPreview(source, id) && session.UpdateVisualPreview(draft, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleIntermediate, .visual_interaction_id = id}), "A lifecycle preview could not start with a fresh interaction identity");
			queue.Until([&] { return observer.frames.back().visual_interaction_id == id; });
			Require(pixels() != pair_baseline, "The lifecycle scenario did not present its draft before retiring the provider");
		};
		begin_lifecycle_draft(owned_document.get(), 201);
		session.Close();
		session.Open("visual-preview-reopened.scripted");
		WaitOpened(session, "visual-preview-reopened.scripted");
		Require(pixels() == pair_baseline && observer.frames.back().visual_interaction_id == 0, "Close and reopen retained draft pixels or the retired interaction identity");
		begin_lifecycle_draft(owned_document.get(), 202);
		owned_document.reset();
		session.Close();
		session.Open("visual-preview-owned-baseline.scripted");
		WaitOpened(session, "visual-preview-owned-baseline.scripted");
		Require(pixels() == pair_baseline && observer.frames.back().visual_interaction_id == 0, "Closing after the source document was destroyed did not restore the session-owned committed baseline");
		auto const before_rebind = observer.frames.size();
		session.SetSubtitles(&document);
		queue.Until([&] { return observer.frames.size() > before_rebind; });
		begin_lifecycle_draft(&document, 203);
		session.Open("visual-preview-direct-replacement.scripted");
		WaitOpened(session, "visual-preview-direct-replacement.scripted");
		Require(pixels() == pair_baseline && session.BeginVisualPreview(&document, 204), "Replacing video without Close retained the prior draft or active interaction");
		session.EndVisualPreview(&document, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleFinal, .visual_interaction_id = 204});
		queue.Until([&] { return observer.frames.back().visual_interaction_id == 204; });
		Pass("VideoSessionVisualPreviewRetiresDraftOnCloseAndReplacement");
		auto discarded_document = std::make_unique<AssFile>(document);
		auto const before_discard_bind = observer.frames.size();
		session.SetSubtitles(discarded_document.get());
		queue.Until([&] { return observer.frames.size() > before_discard_bind; });
		begin_lifecycle_draft(discarded_document.get(), 205);
		queue.Flush();
		auto const& queued_target = discarded_document->Events.front();
		std::vector<VisualTextEdit> queued_draft{{.id = queued_target.Id, .row = queued_target.Row, .original_text = queued_target.Text.get(), .text = half_drawing("FFFFFF", 0)}};
		Require(session.UpdateVisualPreview(queued_draft, {.delivery_class = VideoRenderDeliveryClass::VisualSubtitleIntermediate, .visual_interaction_id = 205, .visual_tool_snapshot = snapshot}),
				"Could not queue the undelivered terminal-preview completion");
		queue.WaitForPost();
		auto const before_discard = session.Snapshot();
		auto const before_discard_frames = observer.frames.size();
		auto const before_discard_decode = decode->Decoded();
		discarded_document.reset();
		session.CancelVisualPreview();
		session.CancelVisualPreview();
		queue.Flush();
		auto const discarded = session.Snapshot();
		Require(observer.frames.size() == before_discard_frames && discarded.frame_revision == before_discard.frame_revision &&
					!discarded.frame_pending && !discarded.playback_request_pending && discarded.desired_playback_frame == -1 &&
					discarded.subtitle_full_sync_count == before_discard.subtitle_full_sync_count &&
					discarded.subtitle_incremental_sync_count == before_discard.subtitle_incremental_sync_count &&
					discarded.subtitle_incremental_row_count == before_discard.subtitle_incremental_row_count && decode->Decoded() == before_discard_decode,
				"Terminal preview discard submitted rendering, synchronization, or publication while retiring its destroyed source");
		session.Seek(1);
		queue.Until([&] { return session.Snapshot().displayed_frame == 1 && observer.frames.size() > before_discard_frames; });
		Require(pixels() == pair_baseline && observer.frames.back().visual_interaction_id == 0 && !observer.frames.back().visual_tool_snapshot &&
					session.Snapshot().subtitle_full_sync_count == before_discard.subtitle_full_sync_count + 1 &&
					session.Snapshot().subtitle_incremental_sync_count == before_discard.subtitle_incremental_sync_count,
				"An explicit Seek after terminal discard did not resynchronize the owned committed baseline without retired preview identity");
		session.Open("visual-preview-discard-replacement.scripted");
		WaitOpened(session, "visual-preview-discard-replacement.scripted");
		Require(pixels() == pair_baseline && observer.frames.back().visual_interaction_id == 0 && !observer.frames.back().visual_tool_snapshot && observer.errors.empty(),
				"Replacing video after terminal discard retained draft pixels, snapshot, or the retired interaction identity");
		auto const before_discard_rebind = observer.frames.size();
		session.SetSubtitles(&document);
		queue.Until([&] { return observer.frames.size() > before_discard_rebind; });
		Require(session.BeginVisualPreview(&document, 206), "Terminal discard left an interaction active after explicit source replacement");
		session.CancelVisualPreview();
		session.Shutdown();
		queue.Flush();
		Pass("VideoSessionVisualPreviewTerminalDiscardRestoresOwnedBaselineWithoutPublication");
	}
	void BitmapSubtitleRendererTransitions(bool secondary_policy = false) {
		auto const previous_main = OPT_GET("Subtitle/Provider")->GetString();
		auto const previous_secondary = OPT_GET("Video/Secondary Subtitles/Provider")->GetString();
		auto restore_preferences = agi::make_scope_exit([&] {
			if (!secondary_policy) return;
			OPT_SET("Subtitle/Provider")->SetString(previous_main);
			OPT_SET("Video/Secondary Subtitles/Provider")->SetString(previous_secondary);
		});
		if (secondary_policy) {
			OPT_SET("Subtitle/Provider")->SetString("libass");
			OPT_SET("Video/Secondary Subtitles/Provider")->SetString("");
		}
		AssFile document;
		document.LoadDefault();
		document.SetScriptInfo("PlayResX", "8");
		document.SetScriptInfo("PlayResY", "4");
		document.Events.front().Text = R"({\an7\pos(0,0)\bord0\shad0\1c&HFF0000&\p1}m 0 0 l 8 0 8 4 0 4)";
		Observer observer;
		auto decode = std::make_shared<DecodeControl>();
		VideoSession session(observer.Callbacks(), [decode](auto const&, auto, auto const&) { return std::make_unique<ScriptedProvider>(decode); }, secondary_policy ? aegisub::gacui::VideoSessionSubtitleProviderPolicy::SecondarySubtitles : aegisub::gacui::VideoSessionSubtitleProviderPolicy::Main);
		session.SetSubtitles(&document);
		session.Open("bitmap-transitions.scripted");
		WaitOpened(session, "bitmap-transitions.scripted");
		if (secondary_policy) {
			Require(session.Snapshot().subtitles_ready && session.Snapshot().subtitles_provider == "libass", "Empty secondary preference did not follow the main preference");
			OPT_SET("Video/Secondary Subtitles/Provider")->SetString("unregistered-secondary-provider");
			queue.Until([&] { return !session.Snapshot().subtitles_pending; });
			Require(!session.Snapshot().subtitles_ready && session.Snapshot().subtitles_error.find("unregistered-secondary-provider") != std::string::npos && observer.errors.size() == 1 && OPT_GET("Subtitle/Provider")->GetString() == "libass", "Secondary strict failure did not surface independently of the main preference");
			std::ofstream expected_error("secondary-provider-expected-error.txt");
			expected_error << observer.errors.front();
			expected_error.flush();
			Require(static_cast<bool>(expected_error), "Could not retain the expected strict provider error");
			auto frames = observer.frames.size();
			OPT_SET("Video/Secondary Subtitles/Provider")->SetString("libass");
			queue.Until([&] { return !session.Snapshot().subtitles_pending && observer.frames.size() > frames; });
			Require(session.Snapshot().subtitles_ready && session.Snapshot().subtitles_provider == "libass" && session.Snapshot().subtitles_error.empty(), "Explicit secondary provider did not recover from a strict failure");
			OPT_SET("Video/Secondary Subtitles/Provider")->SetString("");
			queue.Until([&] { return !session.Snapshot().subtitles_pending; });
			frames = observer.frames.size();
			OPT_SET("Subtitle/Provider")->SetString("unregistered-main-preference");
			queue.Until([&] { return !session.Snapshot().subtitles_pending && observer.frames.size() > frames; });
			Require(session.Snapshot().subtitles_ready && !session.Snapshot().subtitles_provider.empty() && session.Snapshot().subtitles_error.empty(), "Empty secondary preference lost the main legacy fallback policy");
			frames = observer.frames.size();
			OPT_SET("Subtitle/Provider")->SetString("libass");
			queue.Until([&] { return !session.Snapshot().subtitles_pending && observer.frames.size() > frames; });
			Pass("VideoSessionSecondaryPreferenceFollowsAndRequiresExplicitProvider");
		}
		auto const errors_before_bitmap = observer.errors.size();
		auto const text_revision = session.Snapshot().subtitle_renderer_revision;
		auto const text_pixels = BakePacketForCpuReadback(observer.frames.back())->data;
		auto frame_count = observer.frames.size();
		auto unsupported = std::make_shared<SecondarySubtitlePacketStream>();
		unsupported->codec_id = "unsupported-smoke-codec";
		session.SetBitmapSubtitles(unsupported);
		queue.Until([&] { return !session.Snapshot().subtitles_pending && observer.frames.size() > frame_count; });
		Require(!session.Snapshot().subtitles_ready && !session.Snapshot().subtitles_error.empty() && session.Snapshot().subtitle_renderer_revision > text_revision && observer.errors.size() == errors_before_bitmap + 1,
				"An unsupported bitmap renderer did not retire the text renderer and report its failure");
		Require(BakePacketForCpuReadback(observer.frames.back())->data != text_pixels,
				"A failed bitmap decoder left the previous text overlay visible");
		frame_count = observer.frames.size();
		session.SetSubtitles(&document);
		queue.Until([&] { return !session.Snapshot().subtitles_pending && observer.frames.size() > frame_count; });
		Require(session.Snapshot().subtitles_ready && session.Snapshot().subtitles_error.empty(),
				"Text rendering did not recover after a bitmap decoder failure");
		Require(BakePacketForCpuReadback(observer.frames.back())->data == text_pixels,
				"Recovering text rendering did not restore the text overlay pixels");
		session.SetBitmapSubtitles(unsupported);
		frame_count = observer.frames.size();
		session.SetSubtitles(&document);
		queue.Until([&] { return !session.Snapshot().subtitles_pending && observer.frames.size() > frame_count; });
		Require(session.Snapshot().subtitles_ready && session.Snapshot().subtitles_error.empty(),
				"A superseded bitmap initialization replaced the latest text renderer");
		frame_count = observer.frames.size();
		session.SetBitmapSubtitles(nullptr);
		queue.Until([&] { return !session.Snapshot().subtitles_pending && observer.frames.size() > frame_count; });
		Require(!session.Snapshot().subtitles_ready && session.Snapshot().subtitles_error.empty(),
				"Clearing bitmap subtitles left an active subtitle source");
		Pass("VideoSessionBitmapSubtitleRendererTransitions");
		if (!secondary_subtitle_decoder::IsAvailable(kSecondarySubtitleCodecHdmvPgs)) {
			report << "CONFIG PGS decoder unavailable; repeated bitmap clear not exercised\n";
			return;
		}
		auto bitmap = std::make_shared<SecondarySubtitlePacketStream>();
		bitmap->codec_id = kSecondarySubtitleCodecHdmvPgs;
		bitmap->fallback_canvas_width = 8;
		bitmap->fallback_canvas_height = 4;
		auto append = [&](unsigned char type, std::initializer_list<unsigned char> bytes) {
			SecondarySubtitlePacket packet;
			packet.pts_ns = 0;
			packet.payload.push_back(static_cast<char>(type));
			packet.payload.push_back(static_cast<char>(bytes.size() >> 8));
			packet.payload.push_back(static_cast<char>(bytes.size()));
			for (auto byte : bytes)
				packet.payload.push_back(static_cast<char>(byte));
			bitmap->packets.push_back(std::move(packet));
		};
		append(0x16, {0, 8, 0, 4, 0x10, 0, 0, 0x80, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0});
		append(0x17, {1, 0, 0, 0, 0, 0, 0, 8, 0, 4});
		append(0x14, {0, 0, 1, 81, 240, 90, 255});
		append(0x15, {0, 0, 0, 0xc0, 0, 0, 24, 0, 8, 0, 4,
					  0, 0x88, 1, 0, 0, 0, 0x88, 1, 0, 0,
					  0, 0x88, 1, 0, 0, 0, 0x88, 1, 0, 0});
		append(0x80, {});
		frame_count = observer.frames.size();
		session.SetBitmapSubtitles(bitmap);
		queue.Until([&] { return !session.Snapshot().subtitles_pending && observer.frames.size() > frame_count; });
		Require(session.Snapshot().subtitles_ready && session.Snapshot().subtitles_error.empty(),
				"The valid PGS bitmap renderer did not initialize");
		auto const bitmap_pixels = BakePacketForCpuReadback(observer.frames.back())->data;
		Require(bitmap_pixels != session.RawFrame(0)->data, "The valid PGS fixture did not draw its bitmap");
		if (secondary_policy) {
			auto const bitmap_revision = session.Snapshot().subtitle_renderer_revision;
			auto const bitmap_provider = session.Snapshot().subtitles_provider;
			OPT_SET("Video/Secondary Subtitles/Provider")->SetString("ignored-for-bitmap");
			Require(!session.Snapshot().subtitles_pending && session.Snapshot().subtitle_renderer_revision == bitmap_revision && session.Snapshot().subtitles_provider == bitmap_provider, "Bitmap secondary source consumed a text provider preference");
			OPT_SET("Subtitle/Provider")->SetString("ignored-main-for-bitmap");
			Require(!session.Snapshot().subtitles_pending && session.Snapshot().subtitle_renderer_revision == bitmap_revision, "Bitmap secondary source restarted for the main text provider preference");
			session.Shutdown();
			OPT_SET("Video/Secondary Subtitles/Provider")->SetString("retired-provider");
			queue.Flush();
			Require(!session.Snapshot().loaded && !session.Snapshot().subtitles_pending, "A retired secondary session processed a later preference");
			Pass("VideoSessionSecondaryBitmapIgnoresTextPreferenceAndRetires");
			return;
		}
		auto gate = std::make_shared<Gate>();
		auto release = agi::make_scope_exit([&] { gate->Release(); });
		decode->gate = gate;
		decode->gated_frame = 1;
		session.Seek(1);
		gate->WaitEntered();
		session.SetBitmapSubtitles(nullptr);
		session.SetBitmapSubtitles(nullptr);
		Require(session.Snapshot().subtitles_pending, "Repeated clear cancelled the only bitmap renderer retirement");
		gate->Release();
		queue.Until([&] { return !session.Snapshot().subtitles_pending && session.Snapshot().displayed_frame == 1 && !session.Snapshot().frame_pending; });
		Require(!session.Snapshot().subtitles_ready && session.Snapshot().subtitles_error.empty(),
				"Repeated clear left an active bitmap source");
		Require(BakePacketForCpuReadback(observer.frames.back())->data == session.RawFrame(1)->data,
				"Repeated clear retained pixels from the retired bitmap provider");
		Pass("VideoSessionBitmapRepeatedClearRetiresInstalledProvider");
	}

	// Producer-consumer contract: a frame actually drawn by an old subtitle
	// renderer must stop being reported as current the moment the secondary
	// provider preference supersedes it, a strict failure must retire the drawn
	// identity, and recovery must re-acknowledge the new renderer revision on
	// the shipping surface. Every wait is bounded inside the 60 second scenario
	// deadline; the receipts bind window, source, renderer and draw identities.
	void SecondaryProviderPreferencesContract() {
		using namespace vl::presentation;
		using namespace vl::presentation::controls;
		using aegisub::gacui::ReadPreferencesOptions;
		using aegisub::gacui::WritePreferencesOptions;
		auto const deadline = Clock::now() + std::chrono::seconds(90);
		auto baseline = ReadPreferencesOptions();
		baseline.subtitle_provider = "libass";
		baseline.secondary_subtitle_provider.clear();
		WritePreferencesOptions(baseline);
		config::opt->Flush();
		auto config_bytes = [] {
			std::ifstream file("profile/user/config.json", std::ios::binary);
			Require(static_cast<bool>(file), "Native Preferences config artifact is unavailable");
			auto bytes = std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
			Require(!file.bad(), "Native Preferences config artifact read failed");
			return bytes;
		};
		auto saved_provider = [] {
			std::ifstream file("profile/user/config.json", std::ios::binary);
			Require(static_cast<bool>(file), "Native Preferences applied config is unavailable");
			auto value = agi::json_util::parse(file);
			auto const& root = static_cast<json::Object const&>(value);
			auto const& video = static_cast<json::Object const&>(root.at("Video"));
			auto const& secondary = static_cast<json::Object const&>(video.at("Secondary Subtitles"));
			return static_cast<json::String const&>(secondary.at("Provider"));
		};
		GuiWindow owner(theme::ThemeName::Window);
		owner.SetText(L"AegisubGac native secondary Preferences smoke");
		owner.SetClientSize(Size(480, 320));
		owner.ShowDeactivated();
		int applied = 0;
		aegisub::gacui::PreferencesDialog preferences(false, [&] { ++applied; });
		auto *host = preferences.GetWindow();
		aegisub::gacui::smoke::OwnedKeyIo input(*host);
		std::ofstream actions("secondary-preferences-native.tsv");
		actions << "action\twidget_index\toption\tapplied_callbacks\n";
		auto pump = [&] {
			Require(Clock::now() < deadline, "Native secondary Preferences exceeded its immutable 90-second deadline");
			queue.Flush();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(owner, aegisub::gacui::smoke::RequireIsolatedKeyDesktop, deadline);
			if (preferences.IsOpen()) host->ForceCalculateSizeImmediately();
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		};
		auto wait = [&](auto&& ready) {
			while (!ready()) {
				pump();
				std::this_thread::sleep_for(std::chrono::milliseconds(5));
			}
		};
		auto click = [&](GuiControl *control) {
			pump();
			Require(control && control->GetRelatedControlHost() == host && control->GetVisuallyEnabled() && control->GetVisible(),
					"Native Preferences target lost its visible enabled owner");
			auto const bounds = control->GetBoundsComposition()->GetGlobalBounds();
			auto *native = host->GetNativeWindow();
			Require(native && native->IsVisible(), "Native Preferences target host is not visible");
			auto const first = native->Convert(Point(bounds.x1, bounds.y1));
			auto const last = native->Convert(Point(bounds.x2, bounds.y2));
			auto const size = native->GetClientSize();
			Require(bounds.Width() > 0 && bounds.Height() > 0 && first.x.value >= 0 && first.y.value >= 0 && last.x.value <= size.x.value && last.y.value <= size.y.value,
					"Native Preferences target is clipped by its actual native client");
			for (auto *parent = control->GetBoundsComposition()->GetParent(); parent; parent = parent->GetParent()) {
				auto const area = parent->GetGlobalBounds();
				Require(bounds.x1 >= area.x1 && bounds.y1 >= area.y1 && bounds.x2 <= area.x2 && bounds.y2 <= area.y2,
						"Native Preferences target is clipped by an ancestor");
			}
			input.Run(vl::WString(L"!LeftClick:") + vl::itow((bounds.x1 + bounds.x2) / 2) + L"," + vl::itow((bounds.y1 + bounds.y2) / 2));
		};
		auto drain = [&](GuiWindow& target) {
			auto *native = target.GetNativeWindow();
			Require(native != nullptr, "Native Preferences close lost its owned window");
			auto handle = windows::GetWindowsForm(native)->GetWindowHandle();
			DWORD pid = 0;
			Require(IsWindow(handle) && GetWindowThreadProcessId(handle, &pid) == GetCurrentThreadId() && pid == GetCurrentProcessId(),
					"Native Preferences close escaped this process/UI thread");
			MSG message{};
			for (int count = 0; count < 32 && PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count) {
				Require(Clock::now() < deadline, "Native Preferences close exceeded its scenario deadline");
				DispatchMessageW(&message);
			}
			Require(!PeekMessageW(&message, handle, WM_CLOSE, WM_CLOSE, PM_NOREMOVE), "Native Preferences close exceeded its finite message bound");
		};
		auto *combo = dynamic_cast<GuiComboBoxListControl *>(preferences.GetControl("secondarySubtitleProvider"));
		Require(combo != nullptr, "Native secondary provider is not the actual Preferences combobox");
		auto open = [&] {
			preferences.Show(owner);
			wait([&] { return preferences.IsOpen() && !owner.GetEnabled(); });
			click(preferences.GetPageTree());
			input.Run(L"!KeyPress:End");
			pump();
			Require(preferences.SelectedPage() == 14, "Native tree navigation did not select Advanced Video");
			auto *scroll = dynamic_cast<GuiScrollContainer *>(preferences.GetControl("page:advancedVideo"));
			Require(scroll != nullptr, "Advanced Video has no owning scroll viewport");
			for (int attempt = 0; attempt < 32; ++attempt) {
				auto const target = combo->GetBoundsComposition()->GetGlobalBounds();
				auto const viewport = scroll->GetBoundsComposition()->GetGlobalBounds();
				if (target.y1 >= viewport.y1 && target.y2 <= viewport.y2) break;
				Require(attempt != 31 && target.Height() <= viewport.Height(), "Native secondary provider could not be completely revealed");
				auto const previous = scroll->GetViewPosition();
				input.Run(vl::WString(L"!MouseMove:") + vl::itow((viewport.x1 + viewport.x2) / 2) + L"," + vl::itow((viewport.y1 + viewport.y2) / 2));
				input.Run(target.y2 > viewport.y2 ? L"!MouseWheelDown:1" : L"!MouseWheelUp:1");
				pump();
				Require(scroll->GetViewPosition() != previous, "Native wheel did not move Advanced Video's owning viewport");
			}
		};
		auto select = [&](vl::vint index) {
			Require(index >= 0 && index < combo->GetContainedListControl()->GetItemProvider()->Count(), "Requested secondary provider is not a real registered choice");
			click(combo);
			auto *popup = combo->GetSubMenu();
			Require(combo->GetSubMenuOpening() && popup && popup->GetNativeWindow() && popup->GetNativeWindow()->IsVisible(), "Native provider combobox popup did not open");
			aegisub::gacui::smoke::LeaveOwnedPopupParent(*host, *popup, deadline);
			// The non-activating dropdown receives keys through its focused owner combo.
			input.Run(L"!KeyPress:Home");
			Require(combo->GetContainedListControl()->GetSelectedItemIndex() == 0, "Native provider Home did not reach the owner combo list");
			for (vl::vint step = 0; step < index; ++step) input.Run(L"!KeyPress:Down");
			Require(combo->GetContainedListControl()->GetSelectedItemIndex() == index, "Native provider Down did not reach the requested list item");
			input.Run(L"!KeyPress:Enter");
			drain(*popup);
			pump();
			std::ofstream popup_state("secondary-preferences-popup.tsv", std::ios::app);
			popup_state << index << '\t' << combo->GetSelectedIndex() << '\t' << combo->GetContainedListControl()->GetSelectedItemIndex() << '\t' << combo->GetSubMenuOpening() << '\n'
						<< std::flush;
			Require(static_cast<bool>(popup_state), "Cannot retain native provider popup selection receipts");
			Require(!combo->GetSubMenuOpening() && combo->GetSelectedIndex() == index, "Native provider popup did not publish its selected choice");
		};
		auto record = [&](char const *action) {
			actions << action << '\t' << combo->GetSelectedIndex() << '\t' << OPT_GET("Video/Secondary Subtitles/Provider")->GetString() << '\t' << applied << '\n'
					<< std::flush;
			Require(static_cast<bool>(actions), "Cannot retain native Preferences action receipts");
		};
		auto cancel = [&] { click(preferences.GetControl("cancel")); drain(*host); wait([&] { return !preferences.IsOpen() && owner.GetEnabled(); }); };

		open();
		baseline = ReadPreferencesOptions();
		Require(baseline.secondary_subtitle_provider.empty() && baseline.subtitle_provider == "libass" && combo->GetSelectedIndex() == 0 && !preferences.GetControl("apply")->GetEnabled(),
				"Native secondary provider baseline is not Follow Main");
		vl::vint libass = -1;
		auto const count = combo->GetContainedListControl()->GetItemProvider()->Count();
		for (vl::vint index = 0; index < count; ++index) {
			if (combo->GetContainedListControl()->GetItemProvider()->GetTextValue(index) == L"libass") {
				Require(libass < 0, "Native provider list duplicated libass");
				libass = index;
			}
		}
		Require(count >= 2 && libass > 0, "Native provider list lacks Follow Main and registered libass");
		config::opt->Flush();
		auto const before = config_bytes();
		select(libass);
		record("draft-libass");
		Require(ReadPreferencesOptions() == baseline && config_bytes() == before && applied == 0 && preferences.GetControl("apply")->GetEnabled(), "Native combobox DraftChanged did not enable Apply without mutating options, disk or notifications");
		aegisub::gacui::smoke::CaptureWindow(*host, "secondary-preferences-draft.bmp");
		cancel();
		Require(ReadPreferencesOptions() == baseline && config_bytes() == before && applied == 0, "Native Cancel committed the secondary provider draft");
		Pass("SecondaryPreferencesNativeDraftAndCancelPreserveConfiguration");

		open();
		Require(combo->GetSelectedIndex() == 0, "Reopening Preferences retained a cancelled provider draft");
		select(libass);
		click(preferences.GetControl("apply"));
		pump();
		auto expected = baseline;
		expected.secondary_subtitle_provider = "libass";
		Require(preferences.IsOpen() && !owner.GetEnabled() && !preferences.GetControl("apply")->GetEnabled() && ReadPreferencesOptions() == expected && saved_provider() == "libass" && applied == 1,
				"Native DraftChanged/Apply did not commit exactly the secondary provider while keeping the dialog open");
		auto const after_apply = config_bytes();
		record("applied-libass");
		aegisub::gacui::smoke::CaptureWindow(*host, "secondary-preferences-applied.bmp");
		select(0);
		Require(ReadPreferencesOptions() == expected && config_bytes() == after_apply && preferences.GetControl("apply")->GetEnabled(), "A post-Apply native draft did not enable Apply or changed the committed provider");
		cancel();
		Require(ReadPreferencesOptions() == expected && config_bytes() == after_apply && applied == 1, "Cancel after Apply reverted or recommitted the applied provider");
		Pass("SecondaryPreferencesNativeApplyAndLaterCancelKeepAppliedBaseline");

		open();
		Require(combo->GetSelectedIndex() == libass, "Native reopen did not load the applied provider");
		select(0);
		click(preferences.GetControl("accept"));
		drain(*host);
		wait([&] { return !preferences.IsOpen() && owner.GetEnabled(); });
		Require(ReadPreferencesOptions() == baseline && saved_provider().empty() && applied == 2,
				"Native Accept did not persist Follow Main independently of the primary provider");
		record("accepted-follow-main");
		Require(Clock::now() < deadline, "Native secondary Preferences missed its final deadline");
		owner.Hide();
		Pass("SecondaryPreferencesNativeReopenAndAcceptRestoreFollowMain");
	}

	void SecondaryProviderRenderedContract() {
		using namespace vl::presentation;
		using namespace vl::presentation::controls;
		auto const scenario_deadline = Clock::now() + std::chrono::seconds(60);
		auto const previous_main = OPT_GET("Subtitle/Provider")->GetString();
		auto const previous_secondary = OPT_GET("Video/Secondary Subtitles/Provider")->GetString();
		auto restore_preferences = agi::make_scope_exit([&] {
			OPT_SET("Subtitle/Provider")->SetString(previous_main);
			OPT_SET("Video/Secondary Subtitles/Provider")->SetString(previous_secondary);
		});
		OPT_SET("Subtitle/Provider")->SetString("libass");
		OPT_SET("Video/Secondary Subtitles/Provider")->SetString("");

		{
			std::ofstream fixture("provider-rendered.ass", std::ios::binary);
			fixture << "[Script Info]\nPlayResX: 8\nPlayResY: 4\n\n"
					   "[V4+ Styles]\nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding\n"
					   "Style: Default,Arial,4,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1\n\n"
					   "[Events]\nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\n"
					   "Dialogue: 0,0:00:00.00,0:00:10.00,Default,,0,0,0,,{\\an7\\pos(0,0)\\bord0\\shad0\\1c&HFF0000&\\p1}m 0 0 l 8 0 8 4 0 4\n";
			fixture.flush();
			Require(static_cast<bool>(fixture), "Could not write the provider-rendered ASS fixture");
		}
		auto document = std::make_shared<aegisub::gacui::SubtitleDocument>();
		document->Load("provider-rendered.ass");

		Observer main_observer;
		auto decode = std::make_shared<DecodeControl>();
		auto factory = [decode](auto const&, auto, auto const&) { return std::make_unique<ScriptedProvider>(decode); };
		VideoSession main_session(main_observer.Callbacks(), factory);
		main_session.Open("provider-rendered.scripted");
		WaitOpened(main_session, "provider-rendered.scripted");

		GuiWindow window(theme::ThemeName::Window);
		window.SetText(L"AegisubGac secondary provider rendered smoke");
		window.SetClientSize(Size(360, 240));
		auto *panel = new GuiCustomControl(theme::ThemeName::CustomControl);
		panel->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
		Require(window.AddChild(panel), "Could not mount the provider-rendered surface owner");
		window.ShowDeactivated();
		window.ForceCalculateSizeImmediately();
		{
			auto *native = window.GetNativeWindow();
			auto *form = native ? windows::GetWindowsForm(native) : nullptr;
			Require(form, "The rendered contract window had no native form");
			auto hwnd = form->GetWindowHandle();
			DWORD pid = 0;
			auto const thread = GetWindowThreadProcessId(hwnd, &pid);
			auto const owner = GetWindow(hwnd, GW_OWNER);
			DWORD owner_pid = 0;
			auto const owner_thread = owner ? GetWindowThreadProcessId(owner, &owner_pid) : 0;
			Require(IsWindow(hwnd) && (!owner || (IsWindow(owner) && owner_pid == pid && owner_thread == thread)), "The rendered contract window lost its native owner identity");
			std::ofstream receipt("provider-rendered-window-identity.tsv");
			receipt << "pid\tthread\thwnd\towner\n"
					<< pid << '\t' << thread << '\t' << reinterpret_cast<std::uintptr_t>(hwnd) << '\t' << reinterpret_cast<std::uintptr_t>(owner) << '\n';
			receipt.flush();
			Require(static_cast<bool>(receipt) && pid == GetCurrentProcessId() && thread == GetCurrentThreadId(),
					"The rendered contract window does not belong to this process and UI thread");
			aegisub::gacui::smoke::FlushOwnedWindowTasks(window);
		}
		std::vector<std::string> view_errors;
		auto view = std::make_unique<aegisub::gacui::SecondarySubtitleView>(
			window, *panel, factory, [&view_errors](std::exception_ptr const& error) {
				try {
					if (error)
						std::rethrow_exception(error);
				}
				catch (std::exception const& exception) {
					view_errors.emplace_back(exception.what());
				}
				catch (...) {
					view_errors.emplace_back("Unknown secondary view error");
				}
			});
		auto pump = [&] {
			queue.Flush();
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		};
		auto pump_until = [&](auto const& done, std::chrono::seconds limit, char const *what) {
			auto const deadline = std::min(Clock::now() + limit, scenario_deadline);
			while (Clock::now() < deadline) {
				pump();
				if (done())
					return;
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
			}
			pump();
			Require(done(), what);
		};
		std::ofstream identities("provider-rendered-identities.tsv");
		Require(static_cast<bool>(identities), "Could not record provider-rendered identities");
		identities << "phase\tsource_path\tvideo_source_generation\tvideo_open_revision\tprovider\trenderer_revision\tsubtitles_pending\tsubtitles_ready\thas_error\tuploaded_renderer_revision\tdrawn_renderer_revision\tcurrent_frame_drawn\tsurface_frame\tsurface_drawn_frame\tsurface_upload_revision\tsurface_drawn_revision\tsurface_present_count\tcenter_r\tcenter_g\tcenter_b\n";
		auto record_identity = [&](char const *phase) {
			auto snapshot = view->Snapshot();
			auto surface = view->DebugSurfaceSnapshot();
			std::array<int, 3> center{-1, -1, -1};
			// Clear() explicitly retires the upload; other capture failures must remain visible.
			if (surface.frame_number >= 0) {
				auto const image = view->CaptureFrameRgba();
				Require(image.width > 0 && image.height > 0 && image.rgba.size() == static_cast<std::size_t>(image.width) * image.height * 4, "Uploaded provider frame has invalid capture geometry");
				auto const offset = (static_cast<std::size_t>(image.height / 2) * image.width + image.width / 2) * 4;
				center = {image.rgba[offset], image.rgba[offset + 1], image.rgba[offset + 2]};
			}
			identities << phase << '\t' << agi::fs::PathToString(view->SourcePath()) << '\t' << snapshot.video_source_generation << '\t'
					   << snapshot.video_open_revision << '\t' << snapshot.video.subtitles_provider << '\t' << snapshot.video.subtitle_renderer_revision << '\t'
					   << snapshot.video.subtitles_pending << '\t' << snapshot.video.subtitles_ready << '\t' << (!snapshot.video.subtitles_error.empty()) << '\t'
					   << snapshot.uploaded_subtitle_renderer_revision << '\t' << snapshot.drawn_subtitle_renderer_revision << '\t' << snapshot.current_frame_drawn << '\t'
					   << surface.frame_number << '\t' << surface.drawn_frame_number << '\t' << surface.upload_revision << '\t' << surface.drawn_revision << '\t'
					   << surface.present_count << '\t' << center[0] << '\t' << center[1] << '\t' << center[2] << '\n';
			identities.flush();
			Require(static_cast<bool>(identities), "Could not retain the provider-rendered identity receipt");
		};

		view->Publish(document);
		view->SetVisible(true);
		view->Sync(main_session.Snapshot());
		queue.Until([&] {
			auto snapshot = view->Snapshot();
			return snapshot.video.loaded && !snapshot.video.subtitles_pending && snapshot.video.subtitles_ready && snapshot.video.displayed_frame == 0;
		});
		pump_until([&] { return view->IsCurrentFrameDrawn(); }, std::chrono::seconds(15),
				   "The shipping secondary view never acknowledged a drawn baseline frame");
		auto baseline = view->Snapshot();
		auto const revision_r1 = baseline.video.subtitle_renderer_revision;
		Require(revision_r1 != 0 && baseline.video.subtitles_provider == "libass" && baseline.video.subtitles_error.empty(),
				"The drawn baseline did not identify its installed libass renderer");
		Require(baseline.drawn_source_revision == baseline.source_revision &&
					baseline.drawn_video_source_generation == main_session.Snapshot().source_generation &&
					baseline.drawn_video_open_revision == main_session.Snapshot().open_revision,
				"The drawn baseline lost its source or video identity");
		auto const baseline_pixels = view->CaptureFrameRgba();
		Require(baseline_pixels.width > 0 && baseline_pixels.height > 0 &&
					baseline_pixels.rgba.size() == static_cast<std::size_t>(baseline_pixels.width) * baseline_pixels.height * 4,
				"The drawn baseline produced no surface image");
		auto const baseline_center = (static_cast<std::size_t>(baseline_pixels.height / 2) * baseline_pixels.width + baseline_pixels.width / 2) * 4;
		Require(baseline_pixels.rgba[baseline_center + 2] > 160 && baseline_pixels.rgba[baseline_center] < 96,
				"The drawn baseline center pixel did not carry the blue ASS overlay");
		record_identity("baseline-drawn");

		// An explicit strict selection of the same registered renderer changes
		// only the requirement identity, so the installed renderer is superseded
		// and the old drawn frame must stop being current immediately.
		OPT_SET("Video/Secondary Subtitles/Provider")->SetString("libass");
		auto changed = view->Snapshot();
		record_identity("preference-changed");
		Require(changed.video.subtitles_pending && changed.video.subtitle_renderer_revision == revision_r1,
				"The explicit secondary preference did not supersede the installed renderer");
		Require(!changed.current_frame_drawn,
				"SecondaryProviderRenderedDrawnFrameIsNotCurrentForNewRenderer: the stale drawn frame was still reported as current for the superseding renderer");
		queue.Until([&] {
			auto snapshot = view->Snapshot();
			return !snapshot.video.subtitles_pending && snapshot.video.subtitles_ready && snapshot.video.subtitle_renderer_revision != revision_r1;
		});
		auto const revision_r2 = view->Snapshot().video.subtitle_renderer_revision;
		Require(revision_r2 > revision_r1 && view->Snapshot().video.subtitles_provider == "libass" && view->Snapshot().video.subtitles_error.empty(),
				"The superseding renderer did not install with a newer revision");
		pump_until([&] { return view->IsCurrentFrameDrawn(); }, std::chrono::seconds(15),
				   "The superseding renderer never reached an acknowledged drawn frame");
		auto redrawn = view->Snapshot();
		record_identity("explicit-redrawn");
		Require(redrawn.uploaded_subtitle_renderer_revision == revision_r2 && redrawn.drawn_subtitle_renderer_revision == revision_r2 &&
					redrawn.video.subtitle_renderer_revision == revision_r2,
				"The redrawn frame did not acknowledge the superseding renderer revision");
		Require(view->CaptureFrameRgba().rgba == baseline_pixels.rgba,
				"The superseding renderer changed the identical deterministic overlay pixels");
		Pass("SecondaryProviderRenderedDrawnFrameIsNotCurrentForNewRenderer");

		// A strict failure retires the drawn identity and reports the requested
		// provider through the view error channel without touching the main
		// preference; clearing back to empty recovers with a fresh revision.
		OPT_SET("Video/Secondary Subtitles/Provider")->SetString("unregistered-rendered-provider");
		queue.Until([&] {
			auto snapshot = view->Snapshot();
			return !snapshot.video.subtitles_pending && !snapshot.video.subtitles_ready;
		});
		auto failed = view->Snapshot();
		record_identity("strict-failed");
		Require(!failed.current_frame_drawn && failed.video.subtitles_error.find("unregistered-rendered-provider") != std::string::npos &&
					failed.uploaded_subtitle_renderer_revision == 0 && failed.drawn_subtitle_renderer_revision == 0,
				"A strict provider failure kept the previous drawn frame acknowledged");
		Require(!view_errors.empty() && view_errors.back().find("unregistered-rendered-provider") != std::string::npos,
				"A strict provider failure did not report its requested provider through the view error channel");
		Require(OPT_GET("Subtitle/Provider")->GetString() == "libass" && main_session.Snapshot().subtitles_error.empty(),
				"A secondary strict failure disturbed the main provider preference");

		OPT_SET("Video/Secondary Subtitles/Provider")->SetString("");
		queue.Until([&] {
			auto snapshot = view->Snapshot();
			return !snapshot.video.subtitles_pending && snapshot.video.subtitles_ready && snapshot.video.subtitles_error.empty();
		});
		auto const revision_r4 = view->Snapshot().video.subtitle_renderer_revision;
		Require(revision_r4 > revision_r2 && view->Snapshot().video.subtitles_provider == "libass",
				"Recovery did not install a fresh renderer revision");
		pump_until([&] { return view->IsCurrentFrameDrawn(); }, std::chrono::seconds(15),
				   "Recovery never reached an acknowledged drawn frame");
		auto recovered = view->Snapshot();
		record_identity("recovered-drawn");
		Require(recovered.uploaded_subtitle_renderer_revision == revision_r4 && recovered.drawn_subtitle_renderer_revision == revision_r4 &&
					recovered.video.subtitle_renderer_revision == revision_r4 && recovered.current_frame_drawn,
				"The recovered frame did not acknowledge the current renderer revision");
		Require(view->CaptureFrameRgba().rgba == baseline_pixels.rgba,
				"Recovery did not redraw the identical deterministic overlay");
		Pass("SecondaryProviderRenderedStrictFailureRetiresDrawnIdentityAndRecovers");

		main_session.Shutdown();
		view.reset();
		queue.Flush();
		pump();
		Require(Clock::now() < scenario_deadline, "The rendered contract exceeded its 60 second scenario deadline");
		// The window-count leak check runs in the mode gate after this scope
		// destroyed the owned window.
	}

	// Sampling a colour out of the video reads the frame the provider decoded, not
	// the one the surface holds, so the session has to hand out storage geometry
	// and an on-demand raw BGRA frame for any frame number.
	void RawFramesFeedColorPicking() {
		WriteFixtures();
		Observer observer;
		VideoSession session(observer.Callbacks());
		Require(!session.FrameGeometry() && !session.RawFrame(0),
				"A session with no video invented storage geometry or a frame");
		session.Open("session.y4m", "y4m");
		WaitOpened(session, "session.y4m");
		auto const geometry = session.FrameGeometry();
		Require(geometry && geometry->storage_width == 8 && geometry->storage_height == 4,
				"The provider's storage geometry did not reach the session");
		auto const raw = session.RawFrame(1);
		Require(raw && session.Snapshot().displayed_frame == 0,
				"A raw frame request did not answer while a different frame was displayed");
		RequireFramePixels(*raw, {255, 255, 255});
		RequireFramePixels(*session.RawFrame(0), {0, 0, 0});
		Require(!session.RawFrame(-1), "A negative frame number produced a frame");
		Pass("VideoSessionRawFramesFeedColorPicking");
	}

	void RealFactoryFormats() {
		WriteFixtures();
		Observer observer;
		VideoSession session(observer.Callbacks());
		session.Open("session.y4m", "y4m");
		WaitOpened(session, "session.y4m");
		auto state = session.Snapshot();
		Require(state.frame_count == 2 && state.width == 8 && state.height == 4 && state.decoder_name == "YU4MPEG",
				"The Y4M factory metadata did not reach the session");
		Require(state.selected_provider == "YUV4MPEG" && state.last_open.provider_report.preferred_provider == "YUV4MPEG" && state.last_open.provider_report.selected_provider == "YUV4MPEG",
				"The worker-local factory selection report or alias was lost");
		RequirePixels(observer.frames.back(), {0, 0, 0});
		session.Seek(1);
		queue.Until([&] { return session.Snapshot().displayed_frame == 1; });
		RequirePixels(observer.frames.back(), {255, 255, 255});
		Require(std::abs(observer.times.back() - 40.0) < 0.000001, "Y4M seek did not use the shared session millisecond timecodes");
		Pass("VideoSessionSelectsRealY4MFactoryAndSeeksDecodedPixels");

		session.Open("session.avi", "ffms2");
		WaitOpened(session, "session.avi");
		state = session.Snapshot();
		Require(state.frame_count == 3 && state.decoder_name == "FFmpegSource" && state.selected_provider == "FFmpegSource",
				"The actual AVI was not decoded by the explicitly requested FFmpegSource provider");
		Require(state.last_open.provider_report.preferred_provider == "FFmpegSource" && state.last_open.provider_report.selected_provider == "FFmpegSource" && std::ranges::any_of(state.last_open.provider_report.attempts, [](auto const& attempt) {
					return attempt.provider_name == "FFmpegSource" && attempt.outcome == "opened";
				}),
				"The real-container factory selection report omitted its successful decoder");
		RequirePixels(observer.frames.back(), {0, 0, 0});
		session.Seek(2);
		queue.Until([&] { return session.Snapshot().displayed_frame == 2; });
		RequirePixels(observer.frames.back(), {255, 0, 0});
		session.Seek(1);
		queue.Until([&] { return session.Snapshot().displayed_frame == 1; });
		RequirePixels(observer.frames.back(), {255, 255, 255});
		Require(observer.errors.empty(), "A real provider decode emitted a session error");
		Pass("VideoSessionSelectsFFmpegSourceAndSeeksRealAviContainer");

		session.Open("session.avi", "lsmas");
		WaitOpened(session, "session.avi");
		state = session.Snapshot();
		Require(state.frame_count == 3 && state.decoder_name == "LsmasNative" && state.selected_provider == "LsmasNative" && state.last_open.provider_report.preferred_provider == "LsmasNative" && state.last_open.provider_report.selected_provider == "LsmasNative" && std::ranges::any_of(state.last_open.provider_report.attempts, [](auto const& attempt) {
					return attempt.provider_name == "LsmasNative" && attempt.outcome == "opened";
				}),
				"The real AVI did not use the explicitly selected LsmasNative provider");
		RequirePixels(observer.frames.back(), {0, 0, 0});
		session.Seek(2);
		queue.Until([&] { return session.Snapshot().displayed_frame == 2; });
		RequirePixels(observer.frames.back(), {255, 0, 0});
		session.Seek(1);
		queue.Until([&] { return session.Snapshot().displayed_frame == 1; });
		RequirePixels(observer.frames.back(), {255, 255, 255});
		Require(observer.errors.empty(), "LsmasNative emitted a session decode error");
		Pass("VideoSessionSelectsLsmasNativeAndSeeksRealAviContainer");
	}

	void ProgressCancellationAndFailure() {
		Observer observer;
		auto decode = std::make_shared<DecodeControl>();
		auto gate = std::make_shared<Gate>();
		std::atomic<bool> cancellation_seen = false;
		VideoSession session(observer.Callbacks(), [&, decode, gate](MediaOpenRequest const& request, agi::BackgroundRunner *runner, auto const&) -> std::unique_ptr<VideoProvider> {
			Require(std::this_thread::get_id() != observer.ui_thread, "Provider opening ran on the UI thread");
			if (request.path == "progress.fake") {
				runner->Run([&](agi::ProgressSink *sink) {
					sink->SetTitle("Indexing scripted video");
					sink->SetMessage("Index entry 3 of 8");
					sink->SetProgress(3, 8);
					gate->Enter();
					cancellation_seen.store(sink->IsCancelled());
					throw agi::UserCancelException("scripted cancellation");
				});
			}
			if (request.path == "failure.fake")
				throw VideoOpenError("scripted open failure");
			return std::make_unique<ScriptedProvider>(decode);
		});
		auto release = agi::make_scope_exit([&] { gate->Release(); });
		session.Open("accepted.fake");
		WaitOpened(session, "accepted.fake");
		auto initial = observer.frames.back();
		auto initial_count = observer.frames.size();
		auto const& summary = session.Snapshot().summary;
		Require(summary.keyframes == std::vector<int>({0, 4}) && summary.has_audio && summary.warning == "scripted metadata warning" && summary.display_aspect_ratio_override == 2.0 && std::abs(summary.timecodes.FPS() - 25.0) < 0.000001,
				"The shared video-session summary lost provider metadata");
		session.Open("progress.fake");
		gate->WaitEntered();
		queue.Until([&] { return session.Snapshot().progress.fraction == 0.375; });
		Require(session.Snapshot().loaded && session.Snapshot().path == "accepted.fake" && session.Snapshot().opening_path == "progress.fake" && session.Snapshot().progress.title == "Indexing scripted video" && session.Snapshot().progress.message == "Index entry 3 of 8",
				"Asynchronous progress replaced the accepted session or lost its title/message");
		session.CancelOpen();
		gate->Release();
		queue.Until([&] { return !session.Snapshot().opening; });
		Require(session.Snapshot().last_open.status == OpenStatus::Cancelled && session.Snapshot().path == "accepted.fake" && session.Snapshot().displayed_frame == 0 && observer.frames.size() == initial_count && observer.errors.empty(),
				"Cancelling open replaced the old video or reported an error");
		RequirePixels(initial, {0, 29, 71});
		session.Open("failure.fake");
		queue.Until([&] { return !session.Snapshot().opening; });
		Require(cancellation_seen.load(), "CancelOpen did not reach the active provider progress sink");
		Require(!session.Snapshot().last_open.opened && session.Snapshot().last_open.error.find("scripted open failure") != std::string::npos && session.Snapshot().path == "accepted.fake" && session.Snapshot().displayed_frame == 0 && observer.frames.size() == initial_count && observer.errors.empty(),
				"Failed opening lost the accepted video or failed to report the actual error");
		session.Seek(3);
		queue.Until([&] { return session.Snapshot().displayed_frame == 3; });
		RequirePixels(observer.frames.back(), {3, 29, 71});
		Pass("VideoSessionReportsProgressAndPreservesAcceptedVideoOnCancelOrFailure");
	}

	void SupersedingOpenAndQueuedCancellation() {
		Observer observer;
		auto decode = std::make_shared<DecodeControl>();
		auto gate = std::make_shared<Gate>();
		auto callbacks = observer.Callbacks();
		callbacks.on_choice = [&](auto const& request, auto const& reply) {
			observer.CheckThread();
			observer.choices.push_back(request);
			reply(request.default_choice);
		};
		VideoSession session(std::move(callbacks), [decode, gate](MediaOpenRequest const& request, auto, auto const& sink) {
			if (request.path != "cancel-queued.fake") {
				agi::SingleChoiceInteractionRequest track;
				track.request_id = "source-track." + agi::fs::PathToString(request.path);
				track.title = "Select a video track";
				track.choices = {"Track 0", "Track 1"};
				track.default_choice = request.path == "latest.fake" ? 0 : 1;
				auto const choice = sink->RequestSingleChoice(track);
				if (!choice)
					throw agi::UserCancelException("superseded track choice cancelled");
				Require(*choice == track.default_choice, "Superseding source did not receive its selected video track");
				track.request_id = "mutated factory request";
				track.choices.assign(1, "mutated factory label");
			}
			if (request.path == "superseded.fake")
				gate->Enter();
			return std::make_unique<ScriptedProvider>(decode, request.path == "latest.fake" ? 83 : 29);
		});
		auto release = agi::make_scope_exit([&] { gate->Release(); });
		session.Open("accepted.fake");
		WaitOpened(session, "accepted.fake");
		Require(session.Snapshot().source_choices.size() == 1 && session.Snapshot().source_choices.front().request.request_id == "source-track.accepted.fake" &&
					session.Snapshot().source_choices.front().request.choices == std::vector<std::string>({"Track 0", "Track 1"}) &&
					session.Snapshot().source_choices.front().selection == 1,
				"Accepted provider did not own its successful track receipt independently of factory request mutation");
		session.Open("superseded.fake");
		queue.Until([&] { return observer.choices.size() == 2; });
		gate->WaitEntered();
		session.Open("latest.fake");
		Require(session.Snapshot().opening_path == "latest.fake" && session.Snapshot().path == "accepted.fake" &&
					session.Snapshot().source_choices.size() == 1 && session.Snapshot().source_choices.front().request.request_id == "source-track.accepted.fake",
				"A superseding open did not remain asynchronous or discarded the accepted session early");
		gate->Release();
		WaitOpened(session, "latest.fake");
		Require(session.Snapshot().source_choices.size() == 1 && session.Snapshot().source_choices.front().request.request_id == "source-track.latest.fake" &&
					session.Snapshot().source_choices.front().selection == 0 &&
					std::ranges::none_of(observer.states, [](auto const& state) {
						return std::ranges::any_of(state.source_choices, [](auto const& choice) { return choice.request.request_id == "source-track.superseded.fake"; });
					}),
				"Superseded operation leaked its accepted answer or replaced the latest provider's matching receipt");
		RequirePixels(observer.frames.back(), {0, 83, 71});
		Require(std::ranges::none_of(observer.states, [](auto const& state) { return state.loaded && state.path == "superseded.fake"; }),
				"A superseded open was briefly published on the UI thread");
		queue.Flush();
		session.Open("cancel-queued.fake");
		queue.WaitForPost();
		session.CancelOpen();
		queue.Until([&] { return !session.Snapshot().opening; });
		queue.Flush();
		Require(session.Snapshot().last_open.status == OpenStatus::Cancelled && session.Snapshot().path == "latest.fake" &&
					session.Snapshot().source_choices.size() == 1 && session.Snapshot().source_choices.front().request.request_id == "source-track.latest.fake" &&
					session.Snapshot().source_choices.front().selection == 0,
				"Cancellation lost to a successful open completion already queued for the UI");
		Require(observer.errors.empty(), "Superseding or cancelling an open emitted a spurious error");
		Pass("VideoSessionSupersedesOpenAndCancelsAlreadyQueuedCompletion");
	}

	void LatestSeekAndFailure() {
		Observer observer;
		auto decode = std::make_shared<DecodeControl>();
		decode->gate = std::make_shared<Gate>();
		decode->gated_frame = 1;
		decode->failing_frame = 7;
		VideoSession session(observer.Callbacks(), [decode](auto const&, auto, auto const&) {
			return std::make_unique<ScriptedProvider>(decode);
		});
		auto release = agi::make_scope_exit([&] { decode->gate->Release(); });
		session.Open("seek.fake");
		WaitOpened(session, "seek.fake");
		observer.frames.clear();
		session.Seek(1);
		decode->gate->WaitEntered();
		for (int frame : {2, 3, 4})
			session.Seek(frame);
		Require(session.Snapshot().requested_frame == 4 && session.Snapshot().displayed_frame == 0,
				"Seek blocked on decoding or updated the displayed frame before delivery");
		decode->gate->Release();
		queue.Until([&] { return session.Snapshot().displayed_frame == 4; });
		Require(observer.frames.size() == 1 && observer.frames.front().frame_number == 4 && decode->Decoded() == std::vector<int>({0, 1, 4}),
				"Burst seeks decoded obsolete pending work or delivered an in-flight stale frame");
		RequirePixels(observer.frames.back(), {4, 29, 71});
		Pass("VideoSessionCoalescesBurstSeeksAndRejectsInFlightStaleFrame");

		queue.Flush();
		observer.frames.clear();
		session.Seek(2);
		queue.WaitForPost();
		session.Seek(5);
		queue.Until([&] { return session.Snapshot().displayed_frame == 5; });
		Require(observer.frames.size() == 1 && observer.frames.front().frame_number == 5,
				"An already queued older frame replaced a newer seek target");
		RequirePixels(observer.frames.back(), {5, 29, 71});
		Pass("VideoSessionRejectsStaleFrameAlreadyQueuedOnUiThread");

		session.Seek(7);
		queue.Until([&] { return !observer.errors.empty(); });
		Require(observer.errors.size() == 1 && observer.errors.front().find("scripted frame decode failure") != std::string::npos && session.Snapshot().displayed_frame == 5 && session.Snapshot().loaded,
				"Decode failure replaced the retained frame or lost its error details");
		session.Seek(6);
		queue.Until([&] { return session.Snapshot().displayed_frame == 6; });
		RequirePixels(observer.frames.back(), {6, 29, 71});
		Pass("VideoSessionRetainsImageAfterDecodeFailureAndRecoversOnSeek");
	}

	void ChoiceCancellationAndLateReply() {
		Observer observer;
		auto decode = std::make_shared<DecodeControl>();
		VideoSession session(observer.Callbacks(), [decode](auto const& open, auto, std::shared_ptr<agi::SingleChoiceInteractionSink> const& sink) {
			agi::SingleChoiceInteractionRequest request;
			request.request_id = "video-track." + agi::fs::PathToString(open.path);
			request.title = "Select a video track";
			request.message = "Select the owned video stream Ω😀";
			request.choices = {"Track 0", "Track 1"};
			request.default_choice = 1;
			auto choice = sink->RequestSingleChoice(request);
			if (!choice)
				throw agi::UserCancelException("track choice cancelled");
			Require(*choice == 1, "The UI track selection did not reach the provider");
			request.request_id = "mutated source request";
			request.title.clear();
			request.message.clear();
			request.choices.assign(1, "mutated source label");
			request.default_choice = 0;
			if (open.path == "failed-choice.fake")
				throw VideoOpenError("source failed after selecting its track");
			return std::make_unique<ScriptedProvider>(decode);
		});
		session.Open("choice.fake");
		queue.Until([&] { return observer.choices.size() == 1; });
		Require(observer.choices.front().choices == std::vector<std::string>({"Track 0", "Track 1"}) && observer.choices.front().default_choice == 1 && session.Snapshot().opening,
				"Nonmodal track choice lost its options or prematurely completed opening");
		auto reply = observer.choice_reply;
		reply(1);
		WaitOpened(session, "choice.fake");
		auto require_accepted_receipt = [&] {
			auto const& receipts = session.Snapshot().source_choices;
			Require(receipts.size() == 1 && receipts.front().request.request_id == "video-track.choice.fake" &&
						receipts.front().request.title == "Select a video track" && receipts.front().request.message == "Select the owned video stream Ω😀" &&
						receipts.front().request.choices == std::vector<std::string>({"Track 0", "Track 1"}) && receipts.front().request.default_choice == 1 &&
						receipts.front().selection == 1,
					"Accepted source did not preserve its complete owned request and validated selected-index receipt");
		};
		observer.choices.front().request_id.clear();
		observer.choices.front().choices.clear();
		require_accepted_receipt();
		auto const accepted_generation = session.Snapshot().source_generation;
		session.Open("failed-choice.fake");
		queue.Until([&] { return observer.choices.size() == 2; });
		observer.choice_reply(1);
		queue.Until([&] { return !session.Snapshot().opening; });
		Require(session.Snapshot().path == "choice.fake" && session.Snapshot().source_generation == accepted_generation &&
					session.Snapshot().last_open.status == OpenStatus::Error &&
					session.Snapshot().last_open.error.find("source failed after selecting its track") != std::string::npos,
				"A source failing after its track answer replaced the accepted provider or lost its opening error");
		require_accepted_receipt();
		session.Open("cancel-choice.fake");
		queue.Until([&] { return observer.choices.size() == 3; });
		auto late_reply = observer.choice_reply;
		session.CancelOpen();
		queue.Until([&] { return !session.Snapshot().opening; });
		Require(session.Snapshot().last_open.status == OpenStatus::Cancelled && session.Snapshot().path == "choice.fake",
				"Cancellation waited for a UI track-choice reply or replaced the accepted session");
		require_accepted_receipt();
		late_reply(0);
		late_reply(1);
		reply(0);
		queue.Flush();
		Require(session.Snapshot().last_open.status == OpenStatus::Cancelled && session.Snapshot().path == "choice.fake" && observer.errors.empty(), "A late or duplicate track reply revived a cancelled open");
		require_accepted_receipt();
		session.Open("shutdown-choice.fake");
		queue.Until([&] { return observer.choices.size() == 4; });
		auto unanswered = observer.choice_reply;
		auto callbacks_before_shutdown = observer.states.size() + observer.frames.size() + observer.errors.size() + observer.choices.size();
		// Shutdown must release the provider's unanswered choice wait itself;
		// there is deliberately no reply or UI-queue pumping during the join.
		session.Shutdown();
		queue.Flush();
		unanswered(1);
		queue.Flush();
		Require(!session.Snapshot().loaded && !session.Snapshot().opening && session.Snapshot().source_choices.empty() && observer.states.size() + observer.frames.size() + observer.errors.size() + observer.choices.size() == callbacks_before_shutdown,
				"Shutdown required a track reply or allowed a late choice callback to revive the session");
		Pass("VideoSessionMarshalsTrackChoiceAndCancelsWithoutWaitingForReply");
	}

	void CloseReopenAndDestruction() {
		Observer observer;
		auto decode = std::make_shared<DecodeControl>();
		auto factory = [decode](MediaOpenRequest const& request, auto, auto const&) {
			return std::make_unique<ScriptedProvider>(decode, request.path == "reopened.fake" ? 83 : 29);
		};
		auto session = std::make_unique<VideoSession>(observer.Callbacks(), factory);
		session->Open("closed.fake");
		WaitOpened(*session, "closed.fake");
		queue.Flush();
		session->Seek(3);
		queue.WaitForPost();
		session->Close();
		Require(!session->Snapshot().loaded && !session->Snapshot().opening && session->Snapshot().path.empty() && session->Snapshot().displayed_frame == -1, "Close did not reset the public session state immediately");
		observer.frames.clear();
		session->Open("reopened.fake");
		WaitOpened(*session, "reopened.fake");
		Require(observer.frames.size() == 1 && observer.frames.front().frame_number == 0,
				"A queued old-provider frame survived close and reopen");
		RequirePixels(observer.frames.back(), {0, 83, 71});
		queue.Flush();
		session->Seek(5);
		queue.WaitForPost();
		auto calls = observer.frames.size() + observer.states.size() + observer.errors.size();
		session.reset();
		queue.Flush();
		Require(observer.frames.size() + observer.states.size() + observer.errors.size() == calls,
				"Destruction allowed a queued provider callback to access its former host");

		auto unopened = std::make_unique<VideoSession>(observer.Callbacks(), factory);
		unopened->Open("destroy-open.fake");
		queue.WaitForPost();
		calls = observer.frames.size() + observer.states.size() + observer.errors.size();
		unopened.reset();
		queue.Flush();
		Require(observer.frames.size() + observer.states.size() + observer.errors.size() == calls,
				"Destruction delivered an already queued open completion");
		Pass("VideoSessionCloseReopenAndDestructionRejectOldProviderCallbacks");
	}

	void ConsumerAcceptanceAndReentry() {
		Observer observer;
		auto decode = std::make_shared<DecodeControl>();
		auto callbacks = observer.Callbacks();
		VideoSession *active = nullptr;
		auto accept = callbacks.on_frame_ready;
		callbacks.on_frame_ready = [&](VideoRenderPacket packet, double time) {
			if (packet.frame_number == 1)
				throw std::runtime_error("scripted consumer rejection");
			if (packet.frame_number == 2) {
				active->Close();
				return;
			}
			accept(std::move(packet), time);
		};
		VideoSession session(std::move(callbacks), [decode](auto const&, auto, auto const&) { return std::make_unique<ScriptedProvider>(decode); });
		active = &session;
		session.Open("consumer.fake");
		WaitOpened(session, "consumer.fake");
		session.Seek(1);
		bool rejected = false;
		try {
			queue.Until([&] { return session.Snapshot().displayed_frame == 1; });
		}
		catch (std::runtime_error const& error) {
			rejected = std::string_view(error.what()) == "scripted consumer rejection";
		}
		Require(rejected && session.Snapshot().displayed_frame == 0 && observer.frames.size() == 1,
				"A rejected frame was claimed as displayed before the consumer accepted it");
		session.Seek(3);
		queue.Until([&] { return session.Snapshot().displayed_frame == 3; });
		RequirePixels(observer.frames.back(), {3, 29, 71});
		session.Seek(-1);
		queue.Until([&] { return session.Snapshot().displayed_frame == 0; });
		Require(session.Snapshot().requested_frame == 0, "A negative seek did not clamp to the first frame");
		session.Seek(8);
		queue.Until([&] { return session.Snapshot().displayed_frame == 7; });
		Require(session.Snapshot().requested_frame == 7, "A seek beyond the end did not clamp to the last frame");
		session.Seek(2);
		queue.Until([&] { return !session.Snapshot().loaded; });
		Require(session.Snapshot().displayed_frame == -1 && session.Snapshot().path.empty(),
				"Consumer reentrant Close was overwritten by the just-delivered frame");
		Pass("VideoSessionHonorsConsumerAcceptanceSeekBoundsAndReentrantClose");
	}

#ifdef WITH_SCENECHANGE
	void SceneChangePublicationAndManualOwnership() {
		using aegisub::gacui::SceneChangeOutcome;
		Observer observer;
		auto decode = std::make_shared<DecodeControl>();
		auto control = std::make_shared<SceneChangeControl>();
		VideoSession session(observer.Callbacks(), [decode, control](auto const&, auto, auto const&) {
			return std::make_unique<SceneChangeProvider>(decode, control);
		});
		session.Open("scenechange-owned.fake");
		WaitOpened(session, "scenechange-owned.fake");
		Require(session.Snapshot().scenechange_available && control->prepared == 1,
				"The accepted provider did not publish its worker-probed SceneChange capability");
		auto cache = scenechange::cache::GetFilename("scenechange-owned.fake", "wwxd");
		agi::keyframe::Save(cache, {0, 3, 6});
		queue.Flush();
		session.GenerateSceneChangeKeyframes(true);
		queue.WaitForPost();
		session.CancelSceneChangeKeyframes();
		queue.Until([&] { return !session.Snapshot().scenechange_pending; });
		Require(session.Snapshot().scenechange_outcome == SceneChangeOutcome::Cancelled && control->scans == 0 &&
					session.Snapshot().keyframes_file.empty() && session.Snapshot().summary.keyframes == std::vector<int>({0, 4}) &&
					agi::keyframe::Load(cache) == std::vector<int>({0, 3, 6}),
				"Cancellation lost to queued cache adoption or misreported its final outcome");
		session.GenerateSceneChangeKeyframes(true);
		queue.Until([&] { return !session.Snapshot().scenechange_pending; });
		Require(session.Snapshot().scenechange_outcome == SceneChangeOutcome::CacheLoaded && control->scans == 0 &&
					session.Snapshot().keyframes_file == cache && session.Snapshot().summary.keyframes == std::vector<int>({0, 3, 6}),
				"Reusing the formal cache scanned again or did not adopt its parsed keyframes");

		control->gate = std::make_shared<Gate>();
		auto release = agi::make_scope_exit([&] { if (control->gate) control->gate->Release(); });
		session.GenerateSceneChangeKeyframes();
		queue.Until([&] { return observer.scenechange_confirmations.size() == 1; });
		Require(observer.scenechange_confirmations.back(), "Regeneration did not report its existing formal cache");
		auto prepared_before_reply = control->prepared.load();
		control->alternate_backend = true;
		observer.scenechange_reply(true);
		control->gate->WaitEntered();
		Require(control->generated_token == "wwxd" && control->generated_path != cache && control->prepared == prepared_before_reply,
				"The scan reselected mutable backend state or wrote directly to the formal cache");
		auto states_before_progress = observer.states.size();
		queue.Until([&] { return session.Snapshot().scenechange_progress.fraction == 1.0; });
		Require(observer.states.size() - states_before_progress < 32,
				"A burst of scanner progress flooded the UI with one callback per update");
		auto access_started = Clock::now();
		auto details = session.Details();
		auto raw = session.RawFrame(2);
		Require(session.Snapshot().scenechange_pending && details && !raw && Clock::now() - access_started < std::chrono::seconds(1),
				"Pending scene scanning blocked raw-frame access or hid immutable video details");
		Require(agi::keyframe::Load(cache) == std::vector<int>({0, 3, 6}), "An unfinished scan overwrote the formal cache");
		control->gate->Release();
		queue.Until([&] { return !session.Snapshot().scenechange_pending; });
		Require(session.Snapshot().scenechange_outcome == SceneChangeOutcome::Generated &&
					session.Snapshot().summary.keyframes == std::vector<int>({0, 2, 5, 7}) &&
					agi::keyframe::Load(cache) == session.Snapshot().summary.keyframes && !agi::fs::Exists(control->generated_path),
				"A completed scan did not publish and adopt its staging file atomically");
		session.GenerateSceneChangeKeyframes(true);
		queue.Until([&] { return observer.scenechange_confirmations.size() == 2; });
		Require(!observer.scenechange_confirmations.back(), "A new request did not observe the changed backend preference");
		observer.scenechange_reply(true);
		queue.Until([&] { return !session.Snapshot().scenechange_pending; });
		auto alternate_cache = scenechange::cache::GetFilename("scenechange-owned.fake", "scxvid");
		Require(control->generated_token == "scxvid" && session.Snapshot().keyframes_file == alternate_cache,
				"A new scene scan reused the preceding operation's frozen backend");
		control->alternate_backend = false;
		session.LoadKeyframes(cache);
		Pass("VideoSessionSceneChangeFrozenRequestStagingProgressAndCacheReuse");

		for (bool close : {false, true}) {
			control->gate = std::make_shared<Gate>();
			control->cancelled = false;
			auto confirmations = observer.scenechange_confirmations.size();
			session.GenerateSceneChangeKeyframes();
			queue.Until([&] { return observer.scenechange_confirmations.size() > confirmations; });
			observer.scenechange_reply(true);
			control->gate->WaitEntered();
			if (close)
				session.CloseKeyframes();
			else {
				agi::keyframe::Save(cache, {0, 1, 6});
				session.LoadKeyframes(cache);
			}
			control->gate->Release();
			queue.Until([&] { return !session.Snapshot().scenechange_pending; });
			queue.Flush();
			Require(control->cancelled && agi::keyframe::Load(cache) == std::vector<int>({0, 1, 6}) &&
						session.Snapshot().summary.keyframes == (close ? std::vector<int>({0, 4}) : std::vector<int>({0, 1, 6})) &&
						(close ? session.Snapshot().keyframes_file.empty() : session.Snapshot().keyframes_file == cache),
					"An obsolete scan replaced manual same-path reload or closed keyframe ownership");
		}
		control->gate.reset();
		auto locked_cache = CreateFileW(cache.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		Require(locked_cache != INVALID_HANDLE_VALUE, "Could not lock the old formal cache against replacement");
		auto unlock = agi::make_scope_exit([&] { CloseHandle(locked_cache); });
		auto confirmations = observer.scenechange_confirmations.size();
		session.GenerateSceneChangeKeyframes();
		queue.Until([&] { return observer.scenechange_confirmations.size() > confirmations; });
		observer.scenechange_reply(true);
		queue.Until([&] { return !session.Snapshot().scenechange_pending; });
		Require(session.Snapshot().scenechange_outcome == SceneChangeOutcome::Failed && !session.Snapshot().scenechange_error.empty() &&
					agi::keyframe::Load(cache) == std::vector<int>({0, 1, 6}) && session.Snapshot().keyframes_file.empty() &&
					session.Snapshot().summary.keyframes == std::vector<int>({0, 4}) && !agi::fs::Exists(control->generated_path),
				"Publication failure destroyed the old cache, adopted failed work or leaked staging output");
		Pass("VideoSessionSceneChangeCancellationManualOwnershipAndPublicationFailurePreserveCache");
	}

	void SceneChangeConfirmationRetirement() {
		using aegisub::gacui::SceneChangeOutcome;
		Observer observer;
		auto decode = std::make_shared<DecodeControl>();
		auto control = std::make_shared<SceneChangeControl>();
		VideoSession session(observer.Callbacks(), [decode, control](auto const&, auto, auto const&) {
			return std::make_unique<SceneChangeProvider>(decode, control);
		});
		session.Open("scenechange-retire.fake");
		WaitOpened(session, "scenechange-retire.fake");
		auto cache = scenechange::cache::GetFilename("scenechange-retire.fake", "wwxd");
		agi::keyframe::Save(cache, {0, 3, 7});
		session.GenerateSceneChangeKeyframes();
		queue.Until([&] { return observer.scenechange_confirmations.size() == 1; });
		auto cancelled_reply = observer.scenechange_reply;
		session.CancelSceneChangeKeyframes();
		queue.Until([&] { return !session.Snapshot().scenechange_pending; });
		Require(session.Snapshot().scenechange_outcome == SceneChangeOutcome::Cancelled && control->scans == 0 &&
					agi::keyframe::Load(cache) == std::vector<int>({0, 3, 7}),
				"Cancelling an unanswered confirmation scanned or changed the existing cache");
		cancelled_reply(true);
		cancelled_reply(false);
		queue.Flush();
		session.GenerateSceneChangeKeyframes();
		queue.Until([&] { return observer.scenechange_confirmations.size() == 2; });
		auto replaced_reply = observer.scenechange_reply;
		session.Open("scenechange-replacement.fake");
		WaitOpened(session, "scenechange-replacement.fake");
		replaced_reply(true);
		queue.Flush();
		Require(control->scans == 0 && session.Snapshot().keyframes_file.empty() &&
					session.Snapshot().summary.keyframes == std::vector<int>({0, 4}),
				"Source replacement required an unanswered confirmation or adopted the old source's keys");
		session.GenerateSceneChangeKeyframes();
		queue.Until([&] { return observer.scenechange_confirmations.size() == 3; });
		auto closed_reply = observer.scenechange_reply;
		session.Close();
		closed_reply(true);
		queue.Flush();
		Require(!session.Snapshot().loaded && !session.Snapshot().scenechange_pending && control->scans == 0,
				"Closing the source retained an unanswered SceneChange operation");
		session.Open("scenechange-shutdown.fake");
		WaitOpened(session, "scenechange-shutdown.fake");
		session.GenerateSceneChangeKeyframes();
		queue.Until([&] { return observer.scenechange_confirmations.size() == 4; });
		auto shutdown_reply = observer.scenechange_reply;
		auto states = observer.states.size();
		session.Shutdown();
		shutdown_reply(true);
		queue.Flush();
		Require(!session.Snapshot().loaded && !session.Snapshot().scenechange_pending && control->scans == 0 && observer.states.size() == states,
				"Shutdown needed a confirmation reply or delivered a late SceneChange callback");
		Pass("VideoSessionSceneChangeConfirmationCancelReplacementShutdownAndLateReplies");

		Observer scan_observer;
		auto scan_control = std::make_shared<SceneChangeControl>();
		scan_control->gate = std::make_shared<Gate>();
		VideoSession scanning(scan_observer.Callbacks(), [decode, scan_control](auto const&, auto, auto const&) {
			return std::make_unique<SceneChangeProvider>(decode, scan_control);
		});
		auto release_scan = agi::make_scope_exit([&] { if (scan_control->gate) scan_control->gate->Release(); });
		scanning.Open("scenechange-scanning.fake");
		WaitOpened(scanning, "scenechange-scanning.fake");
		auto scan_cache = scenechange::cache::GetFilename("scenechange-scanning.fake", "wwxd");
		agi::keyframe::Save(scan_cache, {0, 6});
		scanning.GenerateSceneChangeKeyframes();
		queue.Until([&] { return scan_observer.scenechange_confirmations.size() == 1; });
		scan_observer.scenechange_reply(true);
		scan_control->gate->WaitEntered();
		scanning.Open("scenechange-after-scan.fake");
		scan_control->gate->Release();
		WaitOpened(scanning, "scenechange-after-scan.fake");
		Require(scan_control->cancelled && agi::keyframe::Load(scan_cache) == std::vector<int>({0, 6}) &&
					scanning.Snapshot().keyframes_file.empty(),
				"Replacing a scanning source published its cancelled staging result");
		scan_control->gate.reset();
		scan_control->cancelled = false;
		scan_control->wait_for_cancellation = true;
		scanning.GenerateSceneChangeKeyframes();
		queue.Until([&] { return scan_observer.scenechange_confirmations.size() == 2; });
		scan_observer.scenechange_reply(true);
		queue.Until([&] { return scanning.Snapshot().scenechange_progress.fraction == 1.0; });
		auto scan_states = scan_observer.states.size();
		scanning.Shutdown();
		queue.Flush();
		Require(scan_control->cancelled && scan_observer.states.size() == scan_states && !scanning.Snapshot().loaded &&
					!agi::fs::Exists(scan_control->generated_path),
				"Shutdown did not cancel/join a running scanner or leaked its staging file");
		Pass("VideoSessionSceneChangeSourceReplacementAndShutdownWhileScanning");
	}

#endif

	void TinyVisualRail(aegisub::gacui::VideoWindow& video, vl::presentation::controls::GuiWindow& window, aegisub::gacui::smoke::OwnedKeyIo& io) {
		using namespace vl::presentation;
		using namespace vl::presentation::controls;
		auto const& panel = video.DebugPanelView();
		auto *first = panel.visual_tools[0];
		auto *parent = first->GetParent();
		for (; parent && !dynamic_cast<GuiScrollContainer *>(parent); parent = parent->GetParent()) {}
		auto *rail = dynamic_cast<GuiScrollContainer *>(parent);
		Require(rail && rail->GetRelatedControlHost() == &window && !panel.visual_vector_toolbar->GetVisible() && !panel.visual_measure_toolbar->GetVisible(),
				"Tiny rail check did not start in the native single-column video toolbar");
		auto const original_client = window.GetClientSize();
		auto *option = OPT_SET("App/Toolbar Icon Size");
		auto const original_size = option->GetInt();
		auto restore = agi::make_scope_exit([&] {
			window.SetClientSize(original_client);
			option->SetInt(original_size);
		});
		option->SetInt(8);
		auto settle = [&] {
			window.ForceCalculateSizeImmediately();
			aegisub::gacui::smoke::FlushOwnedWindowTasks(window);
			window.ForceCalculateSizeImmediately();
		};
		settle();
		auto *vertical = rail->GetVerticalScroll();
		auto *horizontal = rail->GetHorizontalScroll();
		auto const width = [&] { return rail->GetBoundsComposition()->GetGlobalBounds().Width(); };
		auto const tall_width = width();
		auto const tall_display_left = panel.display->GetBoundsComposition()->GetGlobalBounds().x1;
		Require(!vertical->GetVisible() && first->GetBoundsComposition()->GetGlobalBounds().Width() == 16,
				"The tall client did not fit the requested eight-DIP single rail without scrolling");
		window.SetClientSize(Size(original_client.x, 196));
		settle();
		auto const client = window.GetClientSize();
		auto const viewport = rail->TypedControlTemplateObject(true)->GetContainerComposition()->GetGlobalBounds();
		auto const view = rail->GetViewSize();
		auto const button = first->GetBoundsComposition()->GetGlobalBounds();
		auto const short_display_left = panel.display->GetBoundsComposition()->GetGlobalBounds().x1;
		auto const hwnd = windows::GetWindowsForm(window.GetNativeWindow())->GetWindowHandle();
		std::ofstream geometry("video-session-tiny-rail.tsv");
		geometry << "actual_os_dpi\tclient_width\tclient_height\ttall_width\tshort_width\tview_width\tview_height\tvertical\thorizontal\ttall_display_x\tshort_display_x\n"
				 << GetDpiForWindow(hwnd) << '\t' << client.x << '\t' << client.y << '\t' << tall_width << '\t' << width() << '\t' << view.x << '\t' << view.y
				 << '\t' << vertical->GetVisible() << '\t' << horizontal->GetVisible() << '\t' << tall_display_left << '\t' << short_display_left << '\n' << std::flush;
		Require(client.y < original_client.y && vertical->GetVisible() && vertical->GetTotalSize() > vertical->GetPageSize(),
				"The short native client did not activate vertical scrolling in the tiny rail");
		Require(view.x == viewport.Width() && button.Width() == 16 && button.x1 >= viewport.x1 && button.x2 <= viewport.x2 &&
					button.y1 >= viewport.y1 && button.y2 <= viewport.y2 && !horizontal->GetVisible(),
				"Vertical scrolling clipped the eight-DIP rail or introduced horizontal overflow");
		Require(width() == tall_width && short_display_left == tall_display_left,
				"Activating the vertical scrollbar changed the reserved rail width or shifted the video canvas");
		for (compositions::GuiGraphicsComposition *ancestor = rail->GetBoundsComposition(); ancestor; ancestor = ancestor->GetParent()) {
			auto const area = ancestor->GetGlobalBounds();
			auto const margin = ancestor->GetInternalMargin();
			Require(ancestor->GetEventuallyVisible() && viewport.x1 >= area.x1 + margin.left && viewport.y1 >= area.y1 + margin.top &&
						viewport.x2 <= area.x2 - margin.right && viewport.y2 <= area.y2 - margin.bottom,
					"The tiny rail viewport was clipped by an ancestor");
		}
		auto *native = window.GetNativeWindow();
		auto const device_client = native->GetClientSize();
		auto const top_left = native->Convert(viewport.LeftTop());
		auto const bottom_right = native->Convert(viewport.RightBottom());
		Require(top_left.x.value >= 0 && top_left.y.value >= 0 && bottom_right.x.value <= device_client.x.value && bottom_right.y.value <= device_client.y.value,
				"The tiny rail viewport escaped its actual native client");
		auto const before = rail->GetViewPosition();
		io.Run(vl::WString(L"!MouseMove:") + vl::itow((viewport.x1 + viewport.x2) / 2) + L"," + vl::itow((viewport.y1 + viewport.y2) / 2));
		io.Run(L"!MouseWheelDown:1");
		settle();
		auto const after = rail->GetViewPosition();
		geometry << "wheel_position\t" << before.x << ',' << before.y << '\t' << after.x << ',' << after.y << '\n' << std::flush;
		Require(geometry && after.x == before.x && after.y > before.y, "Owned wheel input did not scroll the tiny rail vertically");
		window.SetClientSize(original_client);
		settle();
		Require(!vertical->GetVisible() && rail->GetViewPosition() == Point(0, 0) && width() == tall_width &&
					panel.display->GetBoundsComposition()->GetGlobalBounds().x1 == tall_display_left,
				"Restoring the tall client changed the rail allocation or kept a scroll offset");
	}

	void WindowControlsRealMedia() {
		using namespace vl::presentation;
		using namespace vl::presentation::controls;
		using aegisub::gacui::VideoAction;
		class Dialogs final : public agi::FileDialogService {
			public:
			agi::fs::path path = "session.avi";
			int requests = 0;
			agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const& request) override {
				Require(request.must_exist, "Video open allowed a nonexistent input file");
				++requests;
				return path;
			}
			std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override {
				throw std::runtime_error("Unexpected video multi-open dialog");
			}
			agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override {
				throw std::runtime_error("Unexpected video save dialog");
			}
			agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override {
				throw std::runtime_error("Unexpected video directory dialog");
			}
		};
		auto dialogs = std::make_shared<Dialogs>();
		GuiWindow window(theme::ThemeName::Window);
		window.SetClientSize(Size(850, 540));
		std::exception_ptr error;
		aegisub::gacui::VideoWindow video(window, dialogs, [&](auto const& exception) { error = exception; });
		window.ShowDeactivated();
		window.ForceCalculateSizeImmediately();
		auto click = [&](VideoAction action) {
			auto *button = video.GetButton(action);
			Require(button->GetEnabled(), "The video action was unexpectedly disabled");
			compositions::GuiEventArgs args(button->GetBoundsComposition());
			button->Clicked.Execute(args);
			if (error)
				std::rethrow_exception(error);
		};
		int provider_index = 1;
		bool found = false;
		for (auto const& provider : VideoProviderFactory::GetCatalog().providers) {
			if (provider.hidden)
				continue;
			if (provider.name == "FFmpegSource") {
				found = true;
				break;
			}
			++provider_index;
		}
		Require(found, "The real video controls did not expose FFmpegSource selection");
		video.GetProviderChoice()->SetSelectedIndex(provider_index);
		click(VideoAction::Open);
		queue.Until([&] { return video.Snapshot().displayed_frame == 0; });
		Require(dialogs->requests == 1 && video.Snapshot().selected_provider == "FFmpegSource" && !video.GetButton(VideoAction::Previous)->GetEnabled() && video.GetButton(VideoAction::Next)->GetEnabled() && video.GetSeekBar()->GetEnabled(), "Opening through the actual video controls lost provider selection or enabled state");
		aegisub::gacui::smoke::OwnedKeyIo io(window);
		aegisub::gacui::smoke::FlushOwnedWindowTasks(window);
		window.ForceCalculateSizeImmediately();
		auto *seek = video.GetSeekBar();
		auto track = seek->GetBoundsComposition()->GetGlobalBounds();
		auto mouse = [&](wchar_t const *action, vl::vint x, vl::vint y) {
			io.Run(vl::WString(action) + vl::itow(x) + L"," + vl::itow(y));
			if (error)
				std::rethrow_exception(error);
		};
		auto require_frame = [&](int frame, std::array<int, 3> rgb) {
			Require(video.Snapshot().requested_frame == frame, "Native seek input did not request the expected frame");
			queue.Until([&] { return video.Snapshot().displayed_frame == frame; });
			aegisub::gacui::smoke::FlushOwnedWindowTasks(window);
			window.ForceCalculateSizeImmediately();
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			if (error)
				std::rethrow_exception(error);
			auto surface = video.DebugSurfaceSnapshot();
			auto pixels = video.CaptureRgba();
			Require(surface.width > 0 && surface.height > 0 && surface.drawn_frame_number == frame &&
						pixels.size() == static_cast<std::size_t>(surface.width) * surface.height * 4,
					"Native seek input did not draw its real decoded frame");
			auto center = (static_cast<std::size_t>(surface.height / 2) * surface.width + surface.width / 2) * 4;
			for (std::size_t channel = 0; channel < rgb.size(); ++channel)
				Require(std::abs(static_cast<int>(pixels[center + channel]) - rgb[channel]) <= 1,
						"Native seek input displayed pixels from the wrong frame");
		};
		Require(track.Width() > 4 && track.Height() > 0, "The native seek track has no clickable bounds");
		auto middle_y = (track.y1 + track.y2) / 2;
		mouse(L"!LeftClick:", (track.x1 + track.x2) / 2, middle_y);
		require_frame(1, {255, 255, 255});
		io.Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_HOME));
		require_frame(0, {0, 0, 0});
		mouse(L"!LeftClick:", track.x2 - 2, middle_y);
		require_frame(2, {0, 0, 255});
		mouse(L"!RightClick:", track.x1 + 1, middle_y);
		require_frame(2, {0, 0, 255});
		mouse(L"!LeftClick:", track.x1 + 1, middle_y);
		require_frame(0, {0, 0, 0});
		video.GetSeekBar()->SetPosition(2);
		queue.Until([&] { return video.Snapshot().displayed_frame == 2; });
		Require(!video.GetButton(VideoAction::Next)->GetEnabled() && video.GetButton(VideoAction::Previous)->GetEnabled(),
				"The real seek-bar event did not update last-frame navigation state");
		click(VideoAction::Previous);
		queue.Until([&] { return video.Snapshot().displayed_frame == 1; });
		Require(video.GetSeekBar()->GetPosition() == 1, "The Previous action did not synchronize the seek bar");
		std::function<GuiButton *(compositions::GuiGraphicsComposition *)> find_thumb = [&](auto *composition) -> GuiButton * {
			if (auto *button = dynamic_cast<GuiButton *>(composition->GetAssociatedControl()))
				return button;
			for (vl::vint i = 0; i < composition->Children().Count(); ++i) {
				if (auto *button = find_thumb(composition->Children().Get(i)))
					return button;
			}
			return nullptr;
		};
		window.ForceCalculateSizeImmediately();
		auto *thumb = find_thumb(seek->GetBoundsComposition());
		Require(thumb, "The native seek tracker did not expose its draggable handle");
		auto handle = thumb->GetBoundsComposition()->GetGlobalBounds();
		mouse(L"!LeftDown:", (handle.x1 + handle.x2) / 2, (handle.y1 + handle.y2) / 2);
		Require(video.Snapshot().requested_frame == 1, "Pressing the native thumb was treated as a track seek");
		mouse(L"!MouseMove:", track.x2 - 2, middle_y);
		mouse(L"!LeftUp:", track.x2 - 2, middle_y);
		require_frame(2, {0, 0, 255});
		TinyVisualRail(video, window, io);
		click(VideoAction::Close);
		Require(!video.Snapshot().loaded && !video.GetSeekBar()->GetEnabled() && !video.GetButton(VideoAction::Close)->GetEnabled(), "Closing through the controls retained an active media session");
		if (error)
			std::rethrow_exception(error);
		window.Hide();
		Pass("VideoWindowControlsOpenSelectProviderSeekAndCloseRealMedia");
	}

	public:
	~SessionSmoke() {
		queue.Flush();
		runtime.Shutdown();
	}

	void Run() {
		Require(static_cast<bool>(report), "Could not create the video-session smoke report");
		auto profile = std::filesystem::current_path() / "profile";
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
		Require(runtime.Initialize(std::move(options), error), "Could not initialize the isolated video-session runtime: " + error);
		if (auto mode = std::getenv("AEGISUB_GACUI_SECONDARY_PROVIDER_ONLY"); mode && std::string_view(mode) == "1") {
			aegisub::gacui::smoke::RequireIsolatedKeyDesktop();
			auto const windows = vl::presentation::controls::GetApplication()->GetWindows().Count();
			BitmapSubtitleRendererTransitions(true);
			Require(vl::presentation::controls::GetApplication()->GetWindows().Count() == windows, "Secondary provider policy checks created a GUI window");
			report << "STATUS passed\n"
				   << std::flush;
			return;
		}
		if (auto mode = std::getenv("AEGISUB_GACUI_SECONDARY_PROVIDER_PREFERENCES_ONLY"); mode && std::string_view(mode) == "1") {
			aegisub::gacui::smoke::RequireIsolatedKeyDesktop();
			auto const windows = vl::presentation::controls::GetApplication()->GetWindows().Count();
			SecondaryProviderPreferencesContract();
			Require(vl::presentation::controls::GetApplication()->GetWindows().Count() == windows, "Secondary Preferences contract leaked a GUI window");
			report << "STATUS passed\n" << std::flush;
			return;
		}
		if (auto mode = std::getenv("AEGISUB_GACUI_SECONDARY_PROVIDER_RENDERED_ONLY"); mode && std::string_view(mode) == "1") {
			aegisub::gacui::smoke::RequireIsolatedKeyDesktop();
			auto const windows = vl::presentation::controls::GetApplication()->GetWindows().Count();
			SecondaryProviderRenderedContract();
			Require(vl::presentation::controls::GetApplication()->GetWindows().Count() == windows, "Secondary provider rendered contract leaked a GUI window");
			report << "STATUS passed\n"
				   << std::flush;
			return;
		}
		VisualPreviewTransactions();
		BitmapSubtitleRendererTransitions();
		RawFramesFeedColorPicking();
		RealFactoryFormats();
		ProgressCancellationAndFailure();
		SupersedingOpenAndQueuedCancellation();
		LatestSeekAndFailure();
		ChoiceCancellationAndLateReply();
		CloseReopenAndDestruction();
		ConsumerAcceptanceAndReentry();
#ifdef WITH_SCENECHANGE
		SceneChangePublicationAndManualOwnership();
		SceneChangeConfirmationRetirement();
#endif
		WindowControlsRealMedia();
		report << "STATUS passed\n"
			   << std::flush;
	}
};

}

void GuiMain() {
	try {
		vl::presentation::FakeClipboardService clipboard;
		vl::presentation::GetNativeServiceSubstitution()->Substitute(&clipboard, false);
		auto unsubstitute = agi::make_scope_exit([&] { vl::presentation::GetNativeServiceSubstitution()->Unsubstitute(&clipboard); });
		SessionSmoke smoke;
		smoke.Run();
	}
	catch (agi::Exception const& error) {
		std::ofstream("video-session-result.txt", std::ios::app) << "STATUS failed\n"
																 << error.GetMessage() << '\n';
	}
	catch (std::exception const& error) {
		std::ofstream("video-session-result.txt", std::ios::app) << "STATUS failed\n"
																 << error.what() << '\n';
	}
	catch (...) {
		std::ofstream("video-session-result.txt", std::ios::app) << "STATUS failed\nUnexpected non-standard video-session smoke exception\n";
	}
}
