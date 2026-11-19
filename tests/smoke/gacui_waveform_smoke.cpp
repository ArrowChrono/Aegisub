#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "app_runtime.h"
#include "gacui_owned_io.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "audio_waveform_summary_cache.h"
#include "options.h"
#include "ui_timer.h"
#include "include/aegisub/audio_player.h"
#include "ui/gacui/audio_session.h"
#include "ui/gacui/audio_waveform.h"
#include "ui/gacui/audio_window.h"
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
#include "ui/gacui/audio_skia_view.h"
#include "skia/audio/skia_audio_presenter.h"
#endif
#include "ui/gacui/editor_window.h"
#include "ui/gacui/preferences_options.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/subtitle_grid.h"
#include "ui/gacui/subtitle_loader.h"
#include "ui/gacui/runtime_host.h"
#include "ui/gacui/workspace_window.h"

#include <libaegisub/audio/provider.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>
#include <d2d1_1.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <GacUI.h>
#include <GacUI.Windows.h>
#undef GetMessage

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;
using namespace aegisub::gacui;
using aegisub::media_open::MediaOpenRequest;
using Microsoft::WRL::ComPtr;
using Pixels = std::vector<unsigned char>;
void Require(bool condition, std::string_view message) {
	if (!condition) {
		throw std::runtime_error(std::string(message));
	}
}

std::string Describe(std::exception_ptr const& error) {
	try {
		std::rethrow_exception(error);
	}
	catch (agi::Exception const& exception) {
		return exception.GetMessage();
	}
	catch (std::exception const& exception) {
		return exception.what();
	}
	catch (...) {
		return "Unexpected audio smoke exception";
	}
}

template <class Action>
void RequireInvalid(Action&& action) {
	bool rejected = false;
	try {
		action();
	}
	catch (agi::InvalidInputException const&) {
		rejected = true;
	}
	Require(rejected, "An invalid audio request was not rejected before worker playback");
}

class MainQueue {
	std::mutex mutex;
	std::condition_variable changed;
	std::deque<agi::dispatch::Thunk> pending;
	std::thread::id ui_thread = std::this_thread::get_id();

	public:
	AppRuntimeMainQueueHooks Hooks() {
		return {
			.invoke_main = [this](agi::dispatch::Thunk task) {
				{
					std::scoped_lock lock(mutex);
					pending.push_back(std::move(task));
				}
				changed.notify_all(); },
			.is_main_thread = [this] { return std::this_thread::get_id() == ui_thread; },
			.flush_main_jobs = [this] { return Flush(); }};
	}
	std::size_t Flush() {
		std::deque<agi::dispatch::Thunk> ready;
		{
			std::scoped_lock lock(mutex);
			ready.swap(pending);
		}
		for (auto& task : ready) {
			task();
		}
		return ready.size();
	}
	void WaitForPost() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return !pending.empty(); }),
				"The audio worker did not post before the deadline");
	}
	template <class Predicate>
	void Until(Predicate&& done) {
		auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
		while (!done()) {
			agi::dispatch::Thunk task;
			{
				std::unique_lock lock(mutex);
				Require(changed.wait_until(lock, deadline, [&] { return !pending.empty(); }), "Timed out waiting for an audio state transition");
				task = std::move(pending.front());
				pending.pop_front();
			}
			task();
			Require(std::chrono::steady_clock::now() < deadline, "Audio callbacks exceeded their total wait deadline");
		}
	}
};

class Gate {
	std::mutex mutex;
	std::condition_variable_any changed;
	bool entered = false;
	bool released = false;

	public:
	void Enter(std::stop_token const& stop = {}) {
		std::unique_lock lock(mutex);
		entered = true;
		changed.notify_all();
		bool ready = changed.wait_until(lock, stop, std::chrono::steady_clock::now() + std::chrono::seconds(10), [&] { return released; });
		Require(ready || stop.stop_requested(), "The controlled audio gate exceeded its finite deadline");
	}
	void WaitEntered() {
		std::unique_lock lock(mutex);
		Require(changed.wait_for(lock, std::chrono::seconds(10), [&] { return entered; }), "Audio work did not enter its controlled gate");
	}
	void Release() {
		{
			std::scoped_lock lock(mutex);
			released = true;
		}
		changed.notify_all();
	}
};

int16_t Signal(int64_t sample) {
	if (sample == 350) {
		return 32767;
	}
	if (sample == 370) {
		return -32768;
	}
	if (sample >= 160 && sample < 320) {
		return (sample % 2) != 0 ? 8192 : -8192;
	}
	if (sample >= 640 && sample < 960) {
		return (sample % 2) != 0 ? 16384 : -16384;
	}
	if (sample >= 1280) {
		return -4096;
	}
	return 0;
}
struct SourceControl {
	std::mutex mutex;
	std::vector<std::pair<int64_t, int64_t>> reads;
	std::shared_ptr<Gate> gate;
	std::atomic<std::atomic<int64_t> *> decoded = nullptr;
	std::atomic<bool> fail = false;
	std::atomic<bool> wrong_thread = false;
	std::thread::id ui_thread = std::this_thread::get_id();
	int rate = 1000;
	int64_t total_samples = 1300;
	int64_t initial_ready = 1300;
	std::optional<int16_t> constant;
	std::shared_ptr<Gate> Block() {
		std::scoped_lock lock(mutex);
		gate = std::make_shared<Gate>();
		return gate;
	}
	std::vector<std::pair<int64_t, int64_t>> Reads() {
		std::scoped_lock lock(mutex);
		return reads;
	}
	void Ready(int64_t value) {
		auto *target = decoded.load();
		Require(target != nullptr, "Waveform source was already destroyed");
		target->store(value);
	}
};
class SignalSource final : public agi::AudioProvider {
	std::shared_ptr<SourceControl> control;
	void FillBuffer(void *destination, int64_t start, int64_t count) const override {
		if (std::this_thread::get_id() == control->ui_thread) {
			control->wrong_thread = true;
		}
		std::shared_ptr<Gate> gate;
		{
			std::scoped_lock lock(control->mutex);
			control->reads.emplace_back(start, count);
			gate = std::exchange(control->gate, {});
		}
		if (gate) {
			gate->Enter();
		}
		if (control->fail) {
			throw agi::AudioDecodeError("controlled waveform decode failure");
		}
		Require(start >= 0 && start + count <= decoded_samples, "Waveform read incomplete decoded audio as silence");
		auto *samples = static_cast<int16_t *>(destination);
		for (int64_t i = 0; i < count; ++i) {
			samples[i] = control->constant.value_or(Signal(start + i));
		}
	}

	public:
	explicit SignalSource(std::shared_ptr<SourceControl> control) : control(std::move(control)) {
		channels = 1;
		sample_rate = this->control->rate;
		bytes_per_sample = 2;
		num_samples = this->control->total_samples;
		decoded_samples = this->control->initial_ready;
		this->control->decoded = &decoded_samples;
		if (std::this_thread::get_id() == this->control->ui_thread) {
			this->control->wrong_thread = true;
		}
	}
	~SignalSource() override {
		if (std::this_thread::get_id() == control->ui_thread) {
			control->wrong_thread = true;
		}
		control->decoded = nullptr;
	}
};
struct PlayerControl {
	std::mutex mutex;
	std::vector<std::pair<int64_t, int64_t>> starts;
	std::atomic<int64_t> position = 0;
	std::atomic<bool> wrong_thread = false;
	std::thread::id ui_thread = std::this_thread::get_id();
	int created = 0, destroyed = 0;
	std::vector<std::pair<int64_t, int64_t>> Starts() {
		std::scoped_lock lock(mutex);
		return starts;
	}
};
class SilentPlayer final : public AudioPlayer {
	std::shared_ptr<PlayerControl> control;
	std::thread::id owner = std::this_thread::get_id();
	bool playing = false;
	int64_t end = 0;
	void Thread() {
		if (std::this_thread::get_id() != owner || owner == control->ui_thread) {
			control->wrong_thread = true;
		}
	}

	public:
	SilentPlayer(agi::AudioProvider *source, std::shared_ptr<PlayerControl> control) : AudioPlayer(source), control(std::move(control)) {
		Thread();
		std::scoped_lock lock(this->control->mutex);
		++this->control->created;
	}
	~SilentPlayer() override {
		Thread();
		std::scoped_lock lock(control->mutex);
		++control->destroyed;
	}
	void Play(int64_t, int64_t) override { throw std::runtime_error("Waveform audition used uncancellable playback"); }
	void PlayWithCancellation(int64_t start, int64_t count, std::stop_token const& stop) override {
		Thread();
		if (stop.stop_requested()) {
			return;
		}
		end = start + count;
		control->position = start;
		playing = true;
		std::scoped_lock lock(control->mutex);
		control->starts.emplace_back(start, count);
	}
	void Stop() override {
		Thread();
		playing = false;
	}
	bool IsPlaying() override {
		Thread();
		return playing;
	}
	int64_t GetCurrentPosition() override {
		Thread();
		return control->position;
	}
	int64_t GetEndPosition() override {
		Thread();
		return end;
	}
	void SetEndPosition(int64_t value) override {
		Thread();
		end = value;
	}
	void SetVolume(double) override { Thread(); }
};
AudioSessionPlayerFactory PlayerFactory(std::shared_ptr<PlayerControl> control) {
	return [control = std::move(control)](agi::AudioProvider *source) { return std::make_unique<SilentPlayer>(source, control); };
}
struct Observer {
	std::vector<AudioWaveformDataSnapshot> waves;
	std::vector<std::string> errors;
	AudioSessionCallbacks Callbacks() {
		return {.on_state_changed = {}, .on_error = [this](std::string const& error) { errors.push_back(error); }, .on_choice = {}, .on_waveform_changed = [this](AudioWaveformDataSnapshot const& state) {
                Require(agi::dispatch::IsMainThread(),"Waveform result callback ran outside UI dispatch");
                Require((state.columns ? state.columns->size() : 0)==static_cast<std::size_t>(state.ready_columns),"Unknown waveform columns were padded as known silence");
                waves.push_back(state); }};
	}
};
void Near(float actual, float expected, std::string_view reason) { Require(std::abs(actual - expected) < 0.0000001F, reason); }
void CheckSignals(std::vector<AudioWaveformSummary> const& values) {
	auto const& silence = values.at(0);
	Require(silence.peak_min == 0 && silence.peak_max == 0 && silence.avg_min == 0 && silence.avg_max == 0, "Decoded silence was not a valid zero summary");
	auto const& tone = values.at(16);
	Near(tone.peak_min, -0.25F, "Negative tone amplitude lost");
	Near(tone.peak_max, 0.25F, "Positive tone amplitude lost");
	Near(tone.avg_min, -0.125F, "Negative average did not divide all column samples");
	Near(tone.avg_max, 0.125F, "Positive average did not divide all column samples");
	auto const& positive = values.at(35);
	auto const& negative = values.at(37);
	Near(positive.peak_max, 0.999969482421875F, "Narrow positive transient was averaged away");
	Near(positive.avg_max, 0.0999969482421875F, "Positive transient average was incorrect");
	Near(negative.peak_min, -1.0F, "Full-scale negative transient was clipped or lost");
	Near(negative.avg_min, -0.1F, "Negative transient average was incorrect");
}
void U16(std::ostream& out, uint16_t value) {
	out.put(static_cast<char>(value));
	out.put(static_cast<char>(value >> 8));
}
void U32(std::ostream& out, uint32_t value) {
	U16(out, static_cast<uint16_t>(value));
	U16(out, static_cast<uint16_t>(value >> 16));
}
void Fixtures() {
	std::ofstream wave("waveform.wav", std::ios::binary);
	wave << "RIFF";
	U32(wave, 124836);
	wave << "WAVEfmt ";
	U32(wave, 16);
	U16(wave, 1);
	U16(wave, 1);
	U32(wave, 48000);
	U32(wave, 96000);
	U16(wave, 2);
	U16(wave, 16);
	wave << "data";
	U32(wave, 124800);
	for (int i = 0; i < 62400; ++i) {
		U16(wave, static_cast<uint16_t>(Signal(i / 48)));
	}
	Require(static_cast<bool>(wave), "Could not write waveform PCM fixture");
	std::ofstream ass("waveform.ass", std::ios::binary);
	ass << "[Script Info]\nScriptType: v4.00+\n[Aegisub Project Garbage]\nAudio File: waveform.wav\n[Events]\nDialogue: 0,0:00:00.10,0:00:00.20,Default,,0,0,0,,committed\nDialogue: 0,0:00:00.40,0:00:00.50,Default,,0,0,0,,second\n";
	Require(static_cast<bool>(ass), "Could not write waveform timing fixture");
}
class Dialogs final : public agi::FileDialogService, public agi::InteractionSink {
	public:
	agi::fs::path path;
	agi::fs::path RequestOpenFile(agi::OpenFileDialogRequest const&) override { return path; }
	std::vector<agi::fs::path> RequestOpenFiles(agi::OpenFilesDialogRequest const&) override { throw std::runtime_error("Unexpected waveform multi-open"); }
	agi::fs::path RequestSaveFile(agi::SaveFileDialogRequest const&) override { throw std::runtime_error("Unexpected waveform save"); }
	agi::fs::path RequestSelectDirectory(agi::SelectDirectoryDialogRequest const&) override { throw std::runtime_error("Unexpected waveform directory dialog"); }
	agi::InteractionResult Request(agi::InteractionRequest const&) override { throw std::runtime_error("Unexpected waveform discard prompt"); }
};
void Hr(HRESULT value, std::string_view operation) { Require(SUCCEEDED(value), operation); }
Pixels Capture(AudioWaveform& wave, GuiWindow& window) {
	Rect bounds(0, 0, 320, 160);
	Rect clip_bounds = bounds;
	float dpi = 96;
	auto *provider2d = elements_windows_d2d::GetWindowsDirect2DObjectProvider();
	auto *parent_rt = provider2d->GetNativeWindowDirect2DRenderTarget(window.GetNativeWindow());
	Require(parent_rt != nullptr, "Gac parent had no actual D2D render target");
	ComPtr<ID2D1Device> device2d;
	ComPtr<ID3D11Device> device3d;
	{
		ComPtr<ID2D1DeviceContext> parent_context;
		Hr(parent_rt->QueryInterface(IID_PPV_ARGS(&parent_context)), "Query parent D2D context");
		parent_context->GetDevice(&device2d);
		ComPtr<ID2D1Image> image;
		parent_context->GetTarget(&image);
		Require(image != nullptr, "Actual parent D2D context had no target");
		ComPtr<ID2D1Bitmap1> bitmap;
		Hr(image.As(&bitmap), "Query actual parent target bitmap");
		ComPtr<IDXGISurface> dxgi;
		Hr(bitmap->GetSurface(&dxgi), "Query actual parent target surface");
		Hr(dxgi->GetDevice(IID_PPV_ARGS(&device3d)), "Query actual parent D3D device");
	}
	// All parent swapchain target references have now been released.
	ComPtr<ID2D1DeviceContext> context2d;
	Hr(device2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &context2d), "Create independent D2D context");
	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = 320;
	desc.Height = 160;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
	ComPtr<ID3D11Texture2D> texture;
	Hr(device3d->CreateTexture2D(&desc, nullptr, &texture), "Create independent composition texture");
	ComPtr<IDXGISurface> dxgi;
	Hr(texture.As(&dxgi), "Query independent composition surface");
	auto properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
											  D2D1::PixelFormat(desc.Format, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
	ComPtr<ID2D1Bitmap1> target;
	Hr(context2d->CreateBitmapFromDxgiSurface(dxgi.Get(), &properties, &target), "Create independent D2D target");
	context2d->SetTarget(target.Get());
	context2d->SetDpi(dpi, dpi);
	context2d->SetTransform(D2D1::Matrix3x2F::Identity());
	context2d->BeginDraw();
	context2d->Clear(D2D1::ColorF(17.0F / 255, 31.0F / 255, 47.0F / 255, 1));
	context2d->PushAxisAlignedClip(D2D1::RectF(static_cast<float>(clip_bounds.x1), static_cast<float>(clip_bounds.y1),
											   static_cast<float>(clip_bounds.x2), static_cast<float>(clip_bounds.y2)),
								   D2D1_ANTIALIAS_MODE_ALIASED);
	auto element = wave.GetComposition()->GetOwnedElement().Cast<elements::GuiDirect2DElement>();
	Require(element != nullptr, "Composited pane did not own the expected D2D element");
	elements::GuiDirect2DElementEventArgs args(element.Obj(), context2d.Get(), provider2d->GetDirectWriteFactory(),
											   provider2d->GetDirect2DFactory(), bounds);
	auto before = wave.Snapshot().draw_count;
	element->Rendering.Execute(args);
	context2d->PopAxisAlignedClip();
	Hr(context2d->EndDraw(), "Finish independent D2D composition");

	Require(wave.Snapshot().draw_count > before, "Waveform callback did not complete actual D2D drawing");
	D2D1_MATRIX_3X2_F transform{};
	context2d->GetTransform(&transform);
	Require(transform._11 == 1 && transform._22 == 1 && transform._12 == 0 && transform._21 == 0 &&
				transform._31 == 0 && transform._32 == 0,
			"Video composition leaked its orientation transform to the parent");
	context2d->SetTarget(nullptr);
	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	ComPtr<ID3D11Texture2D> staging;
	Hr(device3d->CreateTexture2D(&desc, nullptr, &staging), "Create diagnostic staging texture");
	ComPtr<ID3D11DeviceContext> context3d;
	device3d->GetImmediateContext(&context3d);
	context3d->CopyResource(staging.Get(), texture.Get());
	D3D11_MAPPED_SUBRESOURCE mapped{};
	Hr(context3d->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Read actual D2D-composited pixels");
	auto unmap = agi::make_scope_exit([&] { context3d->Unmap(staging.Get(), 0); });
	std::vector<unsigned char> pixels(320 * 160 * 4);
	for (std::size_t y = 0; y < 160; ++y) {
		auto *row = static_cast<unsigned char const *>(mapped.pData) + y * mapped.RowPitch;
		for (std::size_t x = 0; x < 320; ++x) {
			auto offset = (y * 320 + x) * 4;
			pixels[offset] = row[x * 4 + 2];
			pixels[offset + 1] = row[x * 4 + 1];
			pixels[offset + 2] = row[x * 4];
			pixels[offset + 3] = row[x * 4 + 3];
		}
	}
	return pixels;
}

using Rgb = std::array<int, 3>;

Rgb ReadRgb(Pixels const& image, int x, int y) {
	auto const offset = static_cast<std::size_t>((y * 320 + x) * 4);
	return {image.at(offset), image.at(offset + 1), image.at(offset + 2)};
}

void RequireRgb(Rgb actual, Rgb expected, std::string_view role) {
	for (std::size_t channel = 0; channel < actual.size(); ++channel) {
		Require(std::abs(actual[channel] - expected[channel]) <= 2,
				std::format("{} channel {} was {}, expected {}", role, channel, actual[channel], expected[channel]));
	}
}

Rgb Over(Rgb const& foreground, Rgb background, double coverage) {
	for (std::size_t i = 0; i < background.size(); ++i)
		background[i] = static_cast<int>(std::lround(background[i] + coverage * (foreground[i] - background[i])));
	return background;
}

void SaveCapture(std::string_view name, Pixels const& image) {
	std::ofstream file(std::string(name) + ".rgba", std::ios::binary);
	file.write(reinterpret_cast<char const *>(image.data()), static_cast<std::streamsize>(image.size()));
	file.close();
	Require(static_cast<bool>(file), "Could not write waveform capture");
}

void RequireNativeRepaint(AudioWaveform const& wave, std::uint64_t previous_draw, std::string_view setting) {
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	Require(wave.Snapshot().draw_count > previous_draw, std::string(setting) + " did not schedule a native waveform repaint");
}

struct EdgeTimerState {
	std::function<void()> callback;
	bool running = false;
};
class EdgeTimer final : public UiTimer {
	std::shared_ptr<EdgeTimerState> state;

	public:
	explicit EdgeTimer(std::shared_ptr<EdgeTimerState> value) : state(std::move(value)) {}
	~EdgeTimer() override { state->running = false; }
	void StartOnce(int delay) override {
		Require(delay > 0, "Invalid edge timer delay");
		state->running = true;
	}
	void StartRepeating(int delay) override {
		Require(delay == 50, "Unexpected edge scroll cadence");
		state->running = true;
	}
	void Stop() override { state->running = false; }
	[[nodiscard]] bool IsRunning() const override { return state->running; }
};
class EdgeTimers final : public UiTimerHost {
	public:
	std::vector<std::shared_ptr<EdgeTimerState>> states;
	std::unique_ptr<UiTimer> CreateTimer(std::function<void()> callback) override {
		auto state = std::make_shared<EdgeTimerState>();
		state->callback = std::move(callback);
		states.push_back(state);
		return std::make_unique<EdgeTimer>(state);
	}
};

class WaveformSmoke {
	std::ofstream report{"waveform-result.txt"};
	MainQueue queue;
	AppRuntime runtime;
	SubtitleDocument document;
	SubtitleLoader loader;
	std::shared_ptr<Dialogs> dialogs = std::make_shared<Dialogs>();
	std::shared_ptr<SourceControl> source;
	std::shared_ptr<PlayerControl> player;
	std::unique_ptr<GuiWindow> window;
	std::unique_ptr<WorkspaceWindow> workspace;
	std::vector<std::string> errors;
	std::string failure;
	bool completed = false;
	void Pass(char const *name) { report << "PASS " << name << '\n'
										 << std::flush; }
	void Open(AudioSession& session, agi::fs::path const& path) {
		session.Open(path);
		queue.Until([&] { return !session.Snapshot().opening; });
		Require(session.Snapshot().loaded && session.Snapshot().path == path, "Waveform source failed to open: " + session.Snapshot().error);
	}
	void WaitWave(AudioSession& session, uint64_t id, int ready, bool pending = false) {
		queue.Until([&] { auto const& wave=session.WaveformSnapshot(); return wave.request_id==id && ((!wave.error.empty()) || (wave.ready_columns==ready && wave.pending==pending)); });
		Require(session.WaveformSnapshot().error.empty(), "Unexpected waveform analysis error: " + session.WaveformSnapshot().error);
	}
	void SessionSignals();
	void SessionReadiness();
	void SessionCancellation();
	void WindowNumericLimits();
	void ControlPixelsAndInput();
	void DraftHistoryAndAudition();
	void WheelAmplitudeAndCompatibility();
	void PlaybackInterference();
	void WaitDisplay(AudioWindow& audio, std::uint64_t previous_request = 0) {
		queue.Until([&] {
			GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
			if (audio.UsesSkiaAudio()) {
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
				auto const state = audio.SkiaView()->DebugSnapshot();
				auto const& content = audio.ContentData();
				Require(content.error.empty() && state.error.empty() && !state.surface.failed, "Skia waveform display failed: " + content.error + state.error);
				return content.request_id != 0 && content.request_id != previous_request && !content.pending && !content.tiles.empty() &&
					   state.request_id == content.request_id && state.source_generation == audio.Snapshot().source_generation && !state.pending &&
					   state.frame && !state.frame->tiles.empty() && state.surface.present_count > 0 && state.surface.drawn_revision == state.surface.content_revision;
#else
				throw std::runtime_error("Skia waveform smoke requires Skia audio support");
#endif
			}
			auto const& data = audio.WaveformData();
			Require(data.error.empty(), "Waveform display failed: " + data.error);
			return data.request_id != 0 && data.request_id != previous_request && !data.pending && data.columns;
		});
	}
	void OpenWorkspace();
	void Click(GuiButton *button) {
		Require(button->GetEnabled(), "Expected waveform action was disabled");
		GuiEventArgs args(button->GetBoundsComposition());
		button->Clicked.Execute(args);
	}
	void Mouse(AudioWaveform& wave, int kind, int x, int y = 40) {
		GuiMouseEventArgs args(wave.GetComposition());
		args.x = x;
		args.y = y;
		args.left = kind != 2;
		args.button = NativeMouseButton::Left;
		auto *events = wave.GetComposition()->GetEventReceiver();
		if (kind == 0) {
			events->mouseDown.Execute(args);
		}
		else if (kind == 1) {
			events->mouseMove.Execute(args);
		}
		else {
			events->mouseUp.Execute(args);
		}
	}

	public:
	~WaveformSmoke() {
		loader.CancelAndWait();
		workspace.reset();
		queue.Flush();
		window.reset();
		runtime.Shutdown();
	}
	void Run();
};

void WaveformSmoke::SessionSignals() {
	Observer observer;
	auto player = std::make_shared<PlayerControl>();
	AudioSession session(observer.Callbacks(), {}, PlayerFactory(player));
	RequireInvalid([&] { session.RequestWaveform(0, 32, 10); });
	session.Open("waveform.wav", "PCM");
	queue.Until([&] { return !session.Snapshot().opening; });
	Require(session.Snapshot().loaded && session.Snapshot().selected_provider == "PCM" && session.Snapshot().sample_rate == 48000, "Real PCM provider was not selected for waveform analysis");
	auto id = session.RequestWaveform(0, 160, 10);
	WaitWave(session, id, 130);
	CheckSignals(*session.WaveformSnapshot().columns);
	Near(session.WaveformSnapshot().columns->at(129).peak_min, -0.125F, "Final completed partial cache block was clipped incorrectly");
	auto subset = session.RequestWaveform(16, 32, 10);
	WaitWave(session, subset, 32);
	Near(session.WaveformSnapshot().columns->front().peak_max, 0.25F, "Nonzero waveform viewport used wrong global columns");
	Near(session.WaveformSnapshot().columns->at(19).peak_max, 0.999969482421875F, "Viewport remapping lost transient position");
	auto zoom = session.RequestWaveform(0, 64, 20);
	WaitWave(session, zoom, 64);
	Near(session.WaveformSnapshot().columns->at(17).peak_max, 0.999969482421875F, "Zoomed waveform dropped a one-sample transient");
	auto maximum = session.RequestWaveform(0, 8192, 1000);
	WaitWave(session, maximum, 2);
	auto accepted = session.WaveformSnapshot().request_id;
	for (auto [first, count, step] : std::array<std::tuple<int, int, double>, 7>{{{-1, 32, 10}, {0, 0, 10}, {0, 8193, 10}, {std::numeric_limits<int>::max(), 2, 10}, {0, 32, 0.001}, {0, 32, 1001}, {0, 32, std::numeric_limits<double>::quiet_NaN()}}}) {
		RequireInvalid([&] { session.RequestWaveform(first, count, step); });
		Require(session.WaveformSnapshot().request_id == accepted, "An invalid waveform viewport replaced accepted data");
	}
	auto beyond = session.RequestWaveform(500, 32, 10);
	WaitWave(session, beyond, 0);
	Require(!session.WaveformSnapshot().columns && observer.errors.empty() && player->Starts().empty(), "Beyond-EOF waveform synthesized audio or fake-zero columns");
	session.Shutdown();
	Pass("WaveformSessionUsesSharedSummariesForRealPcmSignals");
}

void WaveformSmoke::SessionReadiness() {
	Observer observer;
	auto control = std::make_shared<SourceControl>();
	control->initial_ready = 319;
	auto player = std::make_shared<PlayerControl>();
	AudioSession session(observer.Callbacks(), [control](auto const&, auto, auto&, auto const&) { return std::make_unique<SignalSource>(control); }, PlayerFactory(player));
	Open(session, "partial.audio");
	auto before = observer.waves.size();
	auto id = session.RequestWaveform(0, 160, 10);
	queue.Until([&] { return observer.waves.size() > before + 1; });
	queue.Until([&] { return session.WaveformSnapshot().decoded_samples == 319; });
	Require(session.WaveformSnapshot().ready_columns == 0 && !session.WaveformSnapshot().columns && control->Reads().empty(), "Incomplete first cache block was read or exposed as silence");
	control->Ready(320);
	WaitWave(session, id, 32, true);
	Near(session.WaveformSnapshot().columns->at(16).peak_max, 0.25F, "Exactly complete first cache block remained unavailable");
	control->Ready(325);
	queue.Until([&] { return session.WaveformSnapshot().decoded_samples == 325; });
	Require(session.WaveformSnapshot().ready_columns == 32, "A partially decoded second block was published");
	for (auto [start, count] : control->Reads()) {
		Require(start + count <= 320, "Summary cache read beyond the last completely decoded block");
	}
	control->Ready(640);
	WaitWave(session, id, 64, true);
	CheckSignals(*session.WaveformSnapshot().columns);
	control->Ready(1300);
	WaitWave(session, id, 130);
	Near(session.WaveformSnapshot().columns->at(129).peak_min, -0.125F, "Completed final tail did not replace unknown data");
	session.Shutdown();
	Require(!control->wrong_thread && control->decoded == nullptr, "Waveform read or source retirement ran on UI thread");
	Pass("WaveformSessionSeparatesReadyBlocksFromUnknownAudio");
}

void WaveformSmoke::SessionCancellation() {
	Observer observer;
	auto old = std::make_shared<SourceControl>();
	auto replacement = std::make_shared<SourceControl>();
	replacement->constant = 16384;
	auto player = std::make_shared<PlayerControl>();
	AudioSession session(observer.Callbacks(), [old, replacement](MediaOpenRequest const& request, auto, auto&, auto const&) { return std::make_unique<SignalSource>(request.path == "replacement.audio" ? replacement : old); }, PlayerFactory(player));
	Open(session, "old.audio");
	auto generation = session.Snapshot().source_generation;
	auto gate = old->Block();
	auto release = agi::make_scope_exit([&] { gate->Release(); });
	auto first = session.RequestWaveform(0, 64, 10);
	gate->WaitEntered();
	queue.Flush();
	auto mark = observer.waves.size();
	auto latest = session.RequestWaveform(64, 32, 10);
	gate->Release();
	WaitWave(session, latest, 32);
	Require(std::none_of(observer.waves.begin() + static_cast<std::ptrdiff_t>(mark), observer.waves.end(), [&](auto const& state) { return state.request_id == first && state.ready_columns > 0; }), "A superseded waveform request reached the UI");
	Near(session.WaveformSnapshot().columns->front().peak_max, 0.5F, "Latest waveform request has old viewport signal");
	auto retained = session.WaveformSnapshot().columns;
	session.CancelWaveform();
	Require(session.WaveformSnapshot().request_id == 0 && !session.WaveformSnapshot().pending && session.WaveformSnapshot().columns == retained, "Cancel discarded the ready prefix or kept query authority");

	gate = old->Block();
	session.RequestWaveform(0, 32, 11);
	gate->WaitEntered();
	queue.Flush();
	gate->Release();
	queue.WaitForPost();
	session.CancelWaveform();
	auto count = observer.waves.size();
	queue.Flush();
	Require(observer.waves.size() == count && session.WaveformSnapshot().request_id == 0, "An already queued waveform result defeated cancellation");

	gate = old->Block();
	session.RequestWaveform(0, 32, 12);
	gate->WaitEntered();
	session.Open("replacement.audio");
	Require(!session.WaveformSnapshot().columns && session.WaveformSnapshot().request_id == 0, "New source retained old waveform data");
	gate->Release();
	queue.Until([&] { return !session.Snapshot().opening; });
	Require(session.Snapshot().source_generation != generation, "Replacement audio retained old source identity");
	auto fresh = session.RequestWaveform(0, 32, 10);
	WaitWave(session, fresh, 32);
	Near(session.WaveformSnapshot().columns->front().peak_max, 0.5F, "Replacement waveform reused old provider summaries");
	Require(session.WaveformSnapshot().source_generation == session.Snapshot().source_generation, "Waveform result did not belong to accepted source");

	replacement->fail = true;
	auto failed = session.RequestWaveform(32, 32, 11);
	queue.Until([&] { return session.WaveformSnapshot().request_id == failed && !session.WaveformSnapshot().pending; });
	Require(session.WaveformSnapshot().error.find("controlled waveform decode failure") != std::string::npos && session.Snapshot().error.empty() && session.Snapshot().loaded && observer.errors.empty(), "Waveform analysis failure was hidden or corrupted the audio session");
	replacement->fail = false;
	fresh = session.RequestWaveform(32, 32, 11);
	WaitWave(session, fresh, 32);
	gate = replacement->Block();
	session.RequestWaveform(0, 32, 13);
	gate->WaitEntered();
	queue.Flush();
	gate->Release();
	queue.WaitForPost();
	session.Shutdown();
	count = observer.waves.size();
	queue.Flush();
	Require(observer.waves.size() == count && !old->wrong_thread && !replacement->wrong_thread, "Destroyed waveform session delivered late data or accessed source on UI");
	Pass("WaveformSessionRejectsStaleRequestsSourcesAndDestroyedCallbacks");
}
void WaveformSmoke::WindowNumericLimits() {
	auto source = std::make_shared<SourceControl>();
	source->rate = 48000;
	source->total_samples = std::numeric_limits<int64_t>::max();
	source->initial_ready = 0;
	auto player = std::make_shared<PlayerControl>();
	auto files = std::make_shared<Dialogs>();
	files->path = "declared-extent.audio";
	auto on_error = [&](std::exception_ptr const& error) { errors.push_back(Describe(error)); };
	{
		// Model the declared extent accepted by a truncated Wave64, without a
		// physical enormous fixture or layout that could allocate a global cache.
		GuiWindow unlaid_out(theme::ThemeName::Window);
		AudioWindow audio(unlaid_out, files, on_error, nullptr, [source](auto const&, auto, auto&, auto const&) { return std::make_unique<SignalSource>(source); }, PlayerFactory(player), AudioDisplayBackend::Legacy);
		audio.Open();
		queue.Until([&] { return !audio.Snapshot().opening; });
		Require(audio.Snapshot().loaded && audio.Waveform().Snapshot().duration_ms == 192153584101141163LL,
				"Declared 64-bit sample extent overflowed the rounded-up duration");
		Require(audio.Waveform().Snapshot().width == 0 && audio.WaveformData().request_id == 0 && source->Reads().empty(),
				"Unlaid-out metadata fixture unexpectedly started waveform cache allocation");
	}
	queue.Flush();
	Require(source->decoded == nullptr && !source->wrong_thread && errors.empty(), "Huge declared metadata failed or retired on the UI thread");
	source = std::make_shared<SourceControl>();
	source->rate = 48000;
	source->total_samples = 2246400000LL; // Thirteen hours at 48 kHz.
	source->initial_ready = 0;
	files->path = "long-undecoded.audio";
	{
		GuiWindow visual(theme::ThemeName::Window);
		visual.SetClientSize(Size(1100, 400));
		AudioWindow audio(visual, files, on_error, nullptr, [source](auto const&, auto, auto&, auto const&) { return std::make_unique<SignalSource>(source); }, PlayerFactory(player), AudioDisplayBackend::Legacy);
		visual.ShowDeactivated();
		visual.ForceCalculateSizeImmediately();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		audio.Open();
		queue.Until([&] { return !audio.Snapshot().opening; });
		auto& wave = audio.Waveform();
		auto const& initial = audio.WaveformData();
		Require(audio.Snapshot().loaded && wave.Snapshot().duration_ms == 46800000 && wave.Snapshot().width >= 960 &&
					wave.Snapshot().viewport_start_ms == 0 && wave.Snapshot().viewport_end_ms == 20000 && initial.request_id != 0,
				"Long-recording fixture did not start at the ordinary bounded viewport");
		// Fixture budget, not a claim to measure resident memory. The cache uses
		// one shared handle and one touch counter per global 32-column block.
		auto blocks = GetAudioDisplayBlockCount(source->total_samples, source->rate, initial.milliseconds_per_column, AudioWaveformSummaryBlock::width);
		Require(blocks * (sizeof(AudioWaveformSummaryCache::BlockHandle) + sizeof(uint64_t)) < 2 * 1024 * 1024,
				"Numeric regression fixture would allocate excessive global cache metadata");
		auto initial_request = initial.request_id;
		wave.SetViewport(46799980, 46800000);
		constexpr auto message = L"Waveform position exceeds the column range; zoom out to continue";
		auto *activity = TryFindControlByText<GuiLabel>(&visual, message);
		Require(activity && activity->GetVisible() && activity->GetBoundsComposition()->GetGlobalBounds().Height() > 0 &&
					audio.WaveformData().request_id == 0 && !audio.WaveformData().pending && !audio.WaveformData().columns && wave.Snapshot().ready_columns == 0,
				"Unrepresentable long-recording viewport was not visibly rejected and cleared");
		audio.SetVolumeLinked(false);
		for (auto volume : {25, 50, 75}) {
			audio.GetVolumeBar()->SetPosition(100 - volume);
			Require(std::abs(audio.Snapshot().volume - std::pow(volume / 50.0, 3)) < .000001 && audio.WaveformData().request_id == 0 && activity->GetText() == message,
					"Volume refresh recursively retried an unsupported waveform viewport");
		}
		audio.Stop();
		queue.Until([&] { return !audio.Snapshot().stopping; });
		Require(audio.WaveformData().request_id == 0 && activity->GetVisible() && activity->GetText() == message && errors.empty(),
				"Playback state refresh retried or flooded an unsupported waveform viewport");
		wave.SetViewport(0, 20000);
		Require(audio.WaveformData().request_id > initial_request && audio.WaveformData().first_column == 0 &&
					audio.WaveformData().error.empty() && activity->GetText() != message && source->Reads().empty(),
				"Explicit ordinary viewport did not recover or read undecoded audio");
		visual.Hide();
	}
	queue.Flush();
	Require(source->decoded == nullptr && !source->wrong_thread && player->created == player->destroyed && errors.empty(),
			"Numeric waveform limits violated provider lifetime or emitted unexpected errors");
	Pass("WaveformWindowBoundsLongRecordingQueriesAndRecoversExplicitly");
}

void WaveformSmoke::ControlPixelsAndInput() {
	Observer observer;
	auto source = std::make_shared<SourceControl>();
	auto player = std::make_shared<PlayerControl>();
	AudioSession session(observer.Callbacks(), [source](auto const&, auto, auto&, auto const&) { return std::make_unique<SignalSource>(source); }, PlayerFactory(player));
	Open(session, "pixels.audio");
	auto id = session.RequestWaveform(0, 64, 10);
	WaitWave(session, id, 64);
	GuiWindow visual(theme::ThemeName::Window);
	visual.SetClientSize(Size(352, 208));
	int previews = 0, commits = 0, cancels = 0;
	std::optional<WaveformRange> last;
	auto edge_timers = std::make_shared<EdgeTimers>();
	AudioWaveform wave(visual, visual, {.on_viewport_changed = {}, .on_range_preview = [&](auto, auto) { ++previews; }, .on_range_commit = [&](auto first, auto end) { ++commits; last=WaveformRange{first,end}; }, .on_range_cancel = [&] { ++cancels; }}, [&](std::exception_ptr const& error) { errors.push_back(Describe(error)); }, false, edge_timers);
	wave.GetComposition()->SetExpectedBounds(Rect(0, 0, 320, 160));
	wave.SetDuration(1300);
	wave.SetViewport(0, 960);
	wave.SetData(session.WaveformSnapshot().columns, 0, 10);
	int sibling_moves = 0, sibling_wheels = 0;
	auto *sibling = new GuiCustomControl(theme::ThemeName::CustomControl);
	sibling->GetBoundsComposition()->SetExpectedBounds(Rect(0, 170, 320, 200));
	visual.AddChild(sibling);
	auto *sibling_events = sibling->GetBoundsComposition()->GetEventReceiver();
	auto move_handler = sibling_events->mouseMove.AttachLambda([&](auto *, auto&) { ++sibling_moves; });
	auto wheel_handler = sibling_events->verticalWheel.AttachLambda([&](auto *, auto&) { ++sibling_wheels; });
	auto detach_sibling = agi::make_scope_exit([&] {
		sibling_events->mouseMove.Detach(move_handler);
		sibling_events->verticalWheel.Detach(wheel_handler);
	});
	visual.ShowDeactivated();
	visual.ForceCalculateSizeImmediately();
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	Require(wave.Snapshot().width == 320 && wave.Snapshot().height == 160, "Waveform fixture did not establish exact logical dimensions");
	// Fixed quantized samples from the built-in Green and Icy Blue palettes.
	auto pixels = Capture(wave, visual);
	SaveCapture("d2d-green-normal", pixels);
	auto signal_count = [](Pixels const& image, int x) {
		int count = 0;
		for (int y = 25; y < 155; ++y) {
			auto const pixel = ReadRgb(image, x, y);
			if (pixel == Rgb{0, 156, 0} || pixel == Rgb{19, 255, 19})
				++count;
		}
		return count;
	};
	RequireRgb(ReadRgb(pixels, 20, 50), {0, 0, 0}, "Green normal background");
	Require(signal_count(pixels, 20) == 0 && signal_count(pixels, 60) > 10 && signal_count(pixels, 117) > 40,
			"Actual waveform pixels did not distinguish silence, amplitude and narrow transient");
	RequireRgb(ReadRgb(pixels, 20, 90), {73, 128, 73}, "Green silence zero line at 50% coverage");
	RequireRgb(ReadRgb(pixels, 117, 87), {19, 255, 19}, "Green transient average");
	auto const unknown = ReadRgb(pixels, 240, 50);
	Require(unknown != ReadRgb(pixels, 20, 50) && ReadRgb(pixels, 240, 90) != ReadRgb(pixels, 20, 90),
			"Unknown suffix rendered as decoded silent waveform");

	wave.SetContextRanges({{.range = {150, 255}}, {.range = {195, 570}, .selected = true}});
	wave.SetRange(WaveformRange{300, 810});
	auto selected = Capture(wave, visual);
	Require(ReadRgb(selected, 30, 50) == ReadRgb(pixels, 30, 50) && ReadRgb(selected, 130, 50) != ReadRgb(pixels, 130, 50),
			"Selection did not change its own timeline interval exclusively");
	Require(ReadRgb(selected, 240, 50) == unknown && ReadRgb(selected, 240, 90) == ReadRgb(pixels, 240, 90),
			"A selected unknown column lost its unavailable rendering");
	wave.SetCursor(450);
	wave.SetVideoPosition(555);
	GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
	auto const marked = Capture(wave, visual);
	SaveCapture("d2d-green-markers-before", marked);
	struct MarkerCase {
		char const *key;
		Rgb before;
		Rgb after;
		int x;
		double coverage;
	};
	constexpr MarkerCase markers[]{
		{.key = "Colour/Audio Display/Line boundary Start", .before = {255, 127, 120}, .after = {17, 221, 91}, .x = 100, .coverage = 1.0},
		{.key = "Colour/Audio Display/Line boundary End", .before = {110, 173, 255}, .after = {231, 87, 35}, .x = 270, .coverage = 1.0},
		{.key = "Colour/Audio Display/Line Boundary Inactive Line", .before = {190, 190, 190}, .after = {31, 103, 243}, .x = 50, .coverage = 1.0},
		{.key = "Colour/Audio Display/Play Cursor", .before = {255, 255, 255}, .after = {198, 53, 173}, .x = 150, .coverage = 0.75},
	};
	auto restore_markers = agi::make_scope_exit([&] {
		for (auto const& marker : markers)
			OPT_SET(marker.key)->SetColor(agi::Color(marker.before[0], marker.before[1], marker.before[2]));
	});
	// The integer-centered cursor and video strokes cover each adjacent pixel
	// by 75% and 50%, respectively. Capture their backdrop separately.
	RequireRgb(ReadRgb(marked, 185, 50), Over({255, 255, 255}, ReadRgb(selected, 185, 50), 0.5), "Video position before change");
	for (auto const& marker : markers) {
		auto const backdrop = ReadRgb(selected, marker.x, 50);
		RequireRgb(ReadRgb(marked, marker.x, 50), Over(marker.before, backdrop, marker.coverage), marker.key);
		auto const draw = wave.Snapshot().draw_count;
		OPT_SET(marker.key)->SetColor(agi::Color(marker.after[0], marker.after[1], marker.after[2]));
		RequireNativeRepaint(wave, draw, marker.key);
		RequireRgb(ReadRgb(Capture(wave, visual), marker.x, 50), Over(marker.after, backdrop, marker.coverage), marker.key);
	}
	auto const recolored = Capture(wave, visual);
	SaveCapture("d2d-green-markers-after", recolored);
	RequireRgb(ReadRgb(recolored, 185, 50), Over(markers[3].after, ReadRgb(selected, 185, 50), 0.5), "Video position after change");
	Require(ReadRgb(recolored, 148, 50) == ReadRgb(selected, 148, 50) && ReadRgb(recolored, 152, 50) == ReadRgb(selected, 152, 50),
			"Cursor stroke moved outside the requested timeline column");

	auto *scheme = OPT_SET("Colour/Audio Display/Waveform");
	auto *choices = OPT_SET("Audio/Colour Schemes");
	auto const saved_choices = choices->GetListString();
	auto restore_scheme = agi::make_scope_exit([&] {
		scheme->SetString("Green");
		choices->SetListString(saved_choices);
	});
	choices->SetListString({"Green"});
	auto draw = wave.Snapshot().draw_count;
	scheme->SetString("Icy Blue");
	RequireNativeRepaint(wave, draw, "Unlisted Icy Blue waveform scheme");
	auto icy = Capture(wave, visual);
	SaveCapture("d2d-icy-blue", icy);
	RequireRgb(ReadRgb(icy, 319, 0), {8, 4, 13}, "Icy Blue ruler background");
	RequireRgb(ReadRgb(icy, 58, 50), {31, 24, 39}, "Icy Blue inactive background");
	RequireRgb(ReadRgb(icy, 75, 50), {31, 16, 47}, "Icy Blue selected background over inactive");
	RequireRgb(ReadRgb(icy, 130, 50), {63, 32, 95}, "Icy Blue primary background over selected");
	RequireRgb(ReadRgb(icy, 58, 80), {49, 128, 164}, "Icy Blue inactive peak");
	RequireRgb(ReadRgb(icy, 75, 80), {32, 134, 181}, "Icy Blue selected peak over inactive");
	RequireRgb(ReadRgb(icy, 117, 50), {58, 168, 219}, "Icy Blue primary transient over selected");
	Require(ReadRgb(icy, 240, 50) == unknown, "Scheme change discarded the unknown-data background");
	RequireRgb(ReadRgb(icy, 200, 20), Over({89, 145, 220}, {8, 4, 13}, 0.5), "Icy Blue unfocused ruler tick");
	draw = wave.Snapshot().draw_count;
	visual.GetGraphicsHost()->SetFocus(wave.GetComposition());
	RequireNativeRepaint(wave, draw, "Waveform focus");
	RequireRgb(ReadRgb(Capture(wave, visual), 200, 20), Over({205, 240, 226}, {8, 4, 13}, 0.5), "Icy Blue focused ruler tick");
	draw = wave.Snapshot().draw_count;
	visual.GetGraphicsHost()->ClearFocus();
	RequireNativeRepaint(wave, draw, "Waveform focus loss");

	scheme->SetString("Fixture missing palette");
	Require(errors.size() == 1 && errors.back().find("Colour/Audio Display/Waveform") != std::string::npos &&
				errors.back().find("Fixture missing palette") != std::string::npos && scheme->GetString() == "Fixture missing palette",
			"Missing palette did not report the failing waveform selection or rewrote it");
	errors.pop_back();
	Require(Capture(wave, visual) == icy, "Missing palette replaced the last valid waveform colors");
	scheme->SetString("Green");
	wave.SetContextRanges({});
	wave.SetRange({});
	wave.SetVideoPosition({});
	wave.SetCursor({});
	id = session.RequestWaveform(0, 1300, 1);
	WaitWave(session, id, 1300);
	wave.SetData(session.WaveformSnapshot().columns, 0, 1);
	wave.SetViewport(0, 1280);
	auto const zoomed = Capture(wave, visual);
	SaveCapture("d2d-green-zoomed", zoomed);
	Require(signal_count(zoomed, 87) > 40, "Zoomed-out rendering dropped a transient between detailed cached columns");
	RequireRgb(ReadRgb(zoomed, 87, 50), {19, 255, 19}, "Average stroke of the transient aggregated from one-millisecond columns");

	{
		auto *draw_seconds = OPT_SET("Audio/Display/Draw/Seconds");
		auto *seconds_color = OPT_SET("Colour/Audio Display/Seconds Line");
		auto const saved_seconds = draw_seconds->GetBool();
		auto const saved_color = seconds_color->GetColor();
		auto restore_seconds = agi::make_scope_exit([&] {
			draw_seconds->SetBool(saved_seconds);
			seconds_color->SetColor(saved_color);
		});
		draw = wave.Snapshot().draw_count;
		seconds_color->SetColor(agi::Color(212, 81, 149));
		RequireNativeRepaint(wave, draw, "Seconds Line");
		auto const dotted = Capture(wave, visual);
		int dots = 0;
		for (int y = 60; y < 80; ++y) {
			auto const pixel = ReadRgb(dotted, 250, y); // 1000 ms in a 1280 ms span.
			if (pixel == Rgb{212, 81, 149})
				++dots;
			else
				Require(pixel == Rgb{0, 0, 0}, "Seconds line dot gap did not show its waveform background");
		}
		Require(dots == 10, "Seconds line did not draw one-device-pixel dots with equal gaps");
		draw = wave.Snapshot().draw_count;
		draw_seconds->SetBool(false);
		RequireNativeRepaint(wave, draw, "Draw Seconds toggle");
		auto const hidden = Capture(wave, visual);
		for (int y = 60; y < 80; ++y)
			Require(ReadRgb(hidden, 250, y) == Rgb{0, 0, 0}, "Seconds line survived disabling its draw toggle");
		draw_seconds->SetBool(true);
		wave.SetRange(WaveformRange{1000, 1200});
		auto const over_seconds = Capture(wave, visual);
		for (int y = 60; y < 80; ++y)
			RequireRgb(ReadRgb(over_seconds, 250, y), {17, 221, 91}, "Primary start over coincident Seconds Line");
		wave.SetRange({});
	}

	Mouse(wave, 0, 200);
	Mouse(wave, 1, 50);
	Require(commits == 0 && previews >= 2 && wave.Snapshot().dragging, "Drag preview committed timing prematurely");
	Mouse(wave, 2, 50);
	Require(commits == 1 && last == WaveformRange{200, 800} && !wave.Snapshot().dragging, "Reverse drag did not commit exactly one ordered range");
	auto original = wave.Snapshot().range;
	Mouse(wave, 0, 260);
	Mouse(wave, 1, 310);
	GuiKeyEventArgs escape(wave.GetComposition());
	escape.code = VKEY::KEY_ESCAPE;
	wave.GetComposition()->GetEventReceiver()->keyDown.Execute(escape);
	Require(!wave.Snapshot().dragging && wave.Snapshot().range == original && commits == 1 && cancels == 1, "Escape did not cancel the visual-only range preview");
	auto *native = windows::GetWindowsForm(visual.GetNativeWindow())->GetWindowHandle();
	auto send = [&](UINT message, int x, int y, WPARAM flags) {
		auto origin = wave.GetComposition()->GetGlobalBounds().LeftTop();
		auto point = visual.GetNativeWindow()->Convert(Point(origin.x + x, origin.y + y));
		SendMessageW(native, message, flags, MAKELPARAM(static_cast<int>(point.x.value), static_cast<int>(point.y.value)));
		// Native coordinates are integer physical pixels; GacUI converts them
		// back to logical coordinates before routing to this composition.
		return visual.GetNativeWindow()->Convert(point).x - origin.x;
	};
	wave.SetRange({});
	send(WM_LBUTTONDOWN, 80, 60, MK_LBUTTON);
	send(WM_MOUSEMOVE, 160, 60, MK_LBUTTON);
	Require(wave.Snapshot().dragging && visual.GetNativeWindow()->IsCapturing(), "Native waveform input did not use framework mouse capture");
	Require(ReleaseCapture() != 0, "Could not release the isolated waveform's mouse capture");
	queue.Flush();
	Require(!wave.Snapshot().dragging && !wave.Snapshot().range && commits == 1 && cancels == 2, "Capture loss committed or retained a waveform preview without another move");
	auto view_start = wave.Snapshot().viewport_start_ms;
	auto view_end = wave.Snapshot().viewport_end_ms;
	auto sibling_point = visual.GetNativeWindow()->Convert(sibling->GetBoundsComposition()->GetGlobalBounds().LeftTop() + Size(100, 10));
	SendMessageW(native, WM_MOUSEMOVE, 0, MAKELPARAM(static_cast<int>(sibling_point.x.value), static_cast<int>(sibling_point.y.value)));
	POINT screen_point{.x = static_cast<LONG>(sibling_point.x.value), .y = static_cast<LONG>(sibling_point.y.value)};
	Require(ClientToScreen(native, &screen_point) != 0, "Could not map the isolated sibling's wheel coordinates");
	SendMessageW(native, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(screen_point.x, screen_point.y));
	Require(sibling_moves == 1 && sibling_wheels == 1 && wave.Snapshot().viewport_start_ms == view_start && wave.Snapshot().viewport_end_ms == view_end,
			"Native capture loss left GacUI routing sibling movement or wheel input into the old waveform");
	send(WM_LBUTTONUP, 160, 60, 0);
	Require(commits == 1, "Late button-up committed a cancelled native drag");
	auto native_start = send(WM_LBUTTONDOWN, 40, 60, MK_LBUTTON);
	send(WM_MOUSEMOVE, 100, 60, MK_LBUTTON);
	auto native_end = send(WM_LBUTTONUP, 100, 60, 0);
	Require(commits == 2 && last == WaveformRange{native_start * 4, native_end * 4} && !wave.Snapshot().dragging && !visual.GetNativeWindow()->IsCapturing(), "Normal native button-up failed: commits=" + std::to_string(commits) + " cancels=" + std::to_string(cancels) + " start=" + std::to_string(last ? last->first : -1) + " end=" + std::to_string(last ? last->second : -1) + " dragging=" + std::to_string(wave.Snapshot().dragging) + " captured=" + std::to_string(visual.GetNativeWindow()->IsCapturing()));
	auto before_loss_range = wave.Snapshot().range;
	auto before_loss_cancels = cancels;
	send(WM_LBUTTONDOWN, 200, 60, MK_LBUTTON);
	send(WM_MOUSEMOVE, 250, 60, MK_LBUTTON);
	Require(wave.Snapshot().dragging && visual.GetNativeWindow()->IsCapturing(), "Loss-before-up fixture did not establish a real native drag");
	Require(visual.GetNativeWindow()->ReleaseCapture(), "Could not release capture before the next native dispatch");
	// Deliberately do not pump the cancellation queue before the later physical
	// button-up. It must not turn an already lost interaction into a commit.
	send(WM_LBUTTONUP, 250, 60, 0);
	Require(commits == 2 && cancels == before_loss_cancels + 1 && !wave.Snapshot().dragging && !visual.GetNativeWindow()->IsCapturing() && wave.Snapshot().range == before_loss_range,
			"Native button-up committed a lost drag before its queued cancellation ran");
	queue.Flush();
	Require(commits == 2 && cancels == before_loss_cancels + 1 && wave.Snapshot().range == before_loss_range,
			"Queued capture cancellation ran twice or changed the restored range");
	wave.SetViewport(0, 1000);
	wave.SetZoomLevel(20);
	GuiMouseEventArgs wheel(wave.GetComposition());
	wheel.x = 160;
	wheel.wheel = 120;
	wheel.ctrl = true;
	wave.GetComposition()->GetEventReceiver()->verticalWheel.Execute(wheel);
	Require(wave.Snapshot().viewport_start_ms == 22 && wave.Snapshot().viewport_end_ms == 1046, "Pointer-centered wheel zoom lost its time anchor");
	auto const ownerless_amplitude = OPT_GET("Audio/Zoom/Vertical")->GetInt();
	wheel.ctrl = false;
	wheel.shift = true;
	wheel.wheel = -120;
	wheel.handled = false;
	wave.GetComposition()->GetEventReceiver()->verticalWheel.Execute(wheel);
	Require(wheel.handled && OPT_GET("Audio/Zoom/Vertical")->GetInt() == ownerless_amplitude && wave.Snapshot().viewport_start_ms == 22 && wave.Snapshot().viewport_end_ms == 1046 && wave.Snapshot().zoom_level == 21,
			"Ownerless Shift-wheel panned or zoomed instead of consuming the amplitude gesture");
	wheel.ctrl = true;
	wheel.handled = false;
	wave.GetComposition()->GetEventReceiver()->verticalWheel.Execute(wheel);
	Require(wheel.handled && OPT_GET("Audio/Zoom/Vertical")->GetInt() == ownerless_amplitude && wave.Snapshot().viewport_start_ms == 22 && wave.Snapshot().viewport_end_ms == 1046 && wave.Snapshot().zoom_level == 21,
			"Ctrl overrode the ownerless Shift-wheel amplitude gesture");
	Pass("WaveformShiftWheelWithoutAmplitudeOwnerDoesNotPan");
	wheel.ctrl = false;
	wheel.shift = false;
	wave.GetComposition()->GetEventReceiver()->verticalWheel.Execute(wheel);
	Require(wave.Snapshot().viewport_start_ms == 276 && wave.Snapshot().viewport_end_ms == 1300, "Plain wheel did not scroll by native wheel pixels");
	wheel.shift = true;
	wave.GetComposition()->GetEventReceiver()->horizontalWheel.Execute(wheel);
	Require(wave.Snapshot().viewport_start_ms == 0 && wave.Snapshot().viewport_end_ms == 1024,
			"Shift-horizontal wheel no longer preserved horizontal panning");
	wave.SetEnabled(false);
	Mouse(wave, 0, 30);
	Require(!wave.Snapshot().dragging && commits == 2, "Disabled waveform accepted a timing drag");
	wave.SetEnabled(true);
	wave.SetViewport(0, 320);
	wave.SetRange(WaveformRange{100, 200});
	wave.SetContextRanges({{.range = {200, 300}, .selected = false}});
	wave.SetSnapPoints({});
	OPT_SET("Audio/Snap/Enable")->SetBool(true);
	smoke::OwnedKeyIo owned(visual);
	auto owned_mouse = [&](wchar_t const *action, int x, wchar_t const *modifier) {
		auto origin = wave.GetComposition()->GetGlobalBounds().LeftTop();
		owned.Run(vl::WString(action) + vl::itow(origin.x + x) + L"," + vl::itow(origin.y + 40) + L"," + modifier);
		queue.Flush();
	};
	auto routed = [&](int x) {
		auto origin = wave.GetComposition()->GetGlobalBounds().LeftTop();
		return visual.GetNativeWindow()->Convert(visual.GetNativeWindow()->Convert(Point(origin.x + x, origin.y + 40))).x - origin.x;
	};
	owned_mouse(L"!LeftDown:", 200, L"Ctrl");
	owned_mouse(L"!MouseMove:", 206, L"Ctrl");
	owned_mouse(L"!LeftUp:", 206, L"Ctrl");
	Require(wave.Snapshot().range == WaveformRange{100, routed(206)}, "Ctrl coincidence group snapped back to one of its own moving endpoints");
	wave.SetRange(WaveformRange{100, 200});
	wave.SetContextRanges({{.range = {300, 400}, .selected = true}});
	wave.SetSnapPoints({409});
	owned_mouse(L"!LeftDown:", 150, L"Alt");
	owned_mouse(L"!MouseMove:", 156, L"Alt");
	owned_mouse(L"!LeftUp:", 156, L"Alt");
	Require(wave.Snapshot().range == WaveformRange{109, 209}, "Alt group snap used pointer time instead of the translated selected endpoint");
	wave.SetContextRanges({});
	wave.SetSnapPoints({});
	OPT_SET("Audio/Snap/Enable")->SetBool(false);
	OPT_SET("Audio/Auto/Scroll")->SetBool(true);
	wave.SetDuration(5000);
	auto edge_state = edge_timers->states.at(0);
	auto begin_edge = [&] {
		wave.SetViewport(0, 320);
		wave.SetRange(WaveformRange{100, 200});
		owned_mouse(L"!RightDown:", 200, L"Ctrl");
		owned_mouse(L"!MouseMove:", 350, L"Ctrl");
		Require(edge_state->running && wave.Snapshot().dragging && wave.Snapshot().range->second > 320,
				"Captured pointer outside the waveform was clamped to the visible range or did not arm auto scroll");
	};
	begin_edge();
	for (int tick = 0; tick < 3; ++tick)
		edge_state->callback();
	Require(wave.Snapshot().viewport_start_ms == 48 && wave.Snapshot().viewport_end_ms == 368 && wave.Snapshot().range->second == 48 + routed(350),
			"Stationary captured pointer did not scroll/extend timing through the existing UI timer");
	owned_mouse(L"!RightUp:", 350, L"Ctrl");
	Require(!edge_state->running && !wave.Snapshot().dragging && wave.Snapshot().viewport_start_ms == 154,
			"Release failed to stop the timer or apply wx outer-five-percent one-third-page pan");
	auto stopped_view = wave.Snapshot().viewport_start_ms;
	edge_state->callback();
	Require(wave.Snapshot().viewport_start_ms == stopped_view, "A queued edge tick scrolled after release");
	begin_edge();
	owned.Run(vl::WString(L"!KeyPress:") + GetCurrentController()->InputService()->GetKeyName(VKEY::KEY_ESCAPE));
	Require(!edge_state->running && !wave.Snapshot().dragging && wave.Snapshot().range == WaveformRange{100, 200}, "Escape left an armed edge timer or committed manual preview");
	owned_mouse(L"!RightUp:", 350, L"Ctrl");
	begin_edge();
	Require(visual.GetNativeWindow()->ReleaseCapture(), "Could not revoke captured edge-scroll gesture");
	queue.Flush();
	Require(!edge_state->running && !wave.Snapshot().dragging, "Capture loss left the edge timer alive");
	owned_mouse(L"!RightUp:", 350, L"Ctrl");
	begin_edge();
	wave.SetDuration(6000);
	Require(!edge_state->running && !wave.Snapshot().dragging, "Source-duration replacement retained an old edge-scroll gesture");
	owned_mouse(L"!RightUp:", 350, L"Ctrl");
	begin_edge();
	wave.SetEnabled(false);
	Require(!edge_state->running && !wave.Snapshot().dragging, "Disabled display retained edge-scroll input authority");
	owned_mouse(L"!RightUp:", 350, L"Ctrl");
	wave.SetEnabled(true);
	sibling->SetFocusableComposition(sibling->GetBoundsComposition());
	auto *host = wave.GetComposition()->GetRelatedGraphicsHost();
	auto leave = [&] {
		auto point = sibling->GetBoundsComposition()->GetGlobalBounds().LeftTop() + Size(20, 10);
		owned.Run(vl::WString(L"!MouseMove:") + vl::itow(point.x) + L"," + vl::itow(point.y));
	};
	OPT_SET("Audio/Auto/Focus")->SetBool(false);
	host->SetFocus(sibling->GetBoundsComposition());
	leave();
	owned_mouse(L"!MouseMove:", 120, L"Ctrl");
	Require(host->GetFocusedComposition() == sibling->GetBoundsComposition(), "Audio hover stole focus with Auto Focus disabled");
	OPT_SET("Audio/Auto/Focus")->SetBool(true);
	leave();
	owned_mouse(L"!MouseMove:", 120, L"Ctrl");
	Require(host->GetFocusedComposition() == wave.GetComposition(), "Enabled Auto Focus did not focus the waveform on native mouse entry");
	OPT_SET("Audio/Auto/Focus")->SetBool(false);
	{
		GuiWindow dying_window(theme::ThemeName::Window);
		dying_window.SetClientSize(Size(360, 180));
		auto dying = std::make_unique<AudioWaveform>(dying_window, dying_window, AudioWaveformCallbacks{},
													 std::function<void(std::exception_ptr)>{}, false, edge_timers);
		dying->GetComposition()->SetExpectedBounds(Rect(0, 0, 320, 160));
		dying->SetDuration(5000);
		dying->SetViewport(0, 320);
		dying->SetRange(WaveformRange{100, 200});
		dying_window.ShowDeactivated();
		dying_window.ForceCalculateSizeImmediately();
		smoke::OwnedKeyIo dying_io(dying_window);
		auto origin = dying->GetComposition()->GetGlobalBounds().LeftTop();
		dying_io.Run(vl::WString(L"!RightDown:") + vl::itow(origin.x + 200) + L"," + vl::itow(origin.y + 40));
		dying_io.Run(vl::WString(L"!MouseMove:") + vl::itow(origin.x + 350) + L"," + vl::itow(origin.y + 40));
		auto retired = edge_timers->states.back();
		Require(retired->running, "Destruction fixture never armed its edge timer");
		dying.reset();
		Require(!retired->running, "Destroyed waveform kept its UI timer running");
		retired->callback(); // Already posted native callbacks must observe expired lifetime.
		queue.Flush();
		dying_io.Run(vl::WString(L"!RightUp:") + vl::itow(origin.x + 350) + L"," + vl::itow(origin.y + 40));
	}

	session.Shutdown();
	visual.Hide();
	Require(errors.empty() && !source->wrong_thread, "Waveform D2D/input path failed or read audio on UI thread");
	Pass("WaveformControlDrawsSignalSilenceUnknownAndTimelineMarkers");
}

void WaveformSmoke::OpenWorkspace() {
	source = std::make_shared<SourceControl>();
	player = std::make_shared<PlayerControl>();
	window = std::make_unique<GuiWindow>(theme::ThemeName::Window);
	window->SetClientSize(Size(1100, 1040));
	window->GetBoundsComposition()->SetPreferredMinSize(Size(820, 840));
	auto const *requested_backend = std::getenv("AEGISUB_GACUI_TEST_AUDIO_BACKEND");
	auto const backend_name = requested_backend ? std::string_view(requested_backend) : std::string_view("legacy");
	Require(backend_name == "legacy" || backend_name == "skia" || backend_name == "explicit-legacy", "Unknown waveform smoke backend");
	auto const use_skia = backend_name == "skia";
	auto const backend = backend_name == "explicit-legacy" ? AudioDisplayBackend::Legacy : AudioDisplayBackend::Configured;
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	auto const stored_skia = backend_name != "legacy";
#else
	Require(!use_skia, "Skia waveform smoke requires Skia audio support");
	auto const stored_skia = true;
#endif
	OPT_SET("Audio/Display/Skia/Enabled")->SetBool(stored_skia);
	OPT_SET("Audio/Spectrum")->SetBool(false);
	workspace = std::make_unique<WorkspaceWindow>(*window, document, loader, dialogs, dialogs, [this](std::exception_ptr const& error) { errors.push_back(Describe(error)); }, [control = source](auto const&, auto, auto&, auto const&) { return std::make_unique<SignalSource>(control); }, PlayerFactory(player), VideoSessionSourceFactory{}, PlaybackClock{}, std::shared_ptr<UiTimerHost>{}, std::shared_ptr<RowClipboard>{}, std::shared_ptr<agi::hotkey::Hotkey>{}, std::shared_ptr<agi::BackgroundRunnerFactory>{}, backend);
	Require(workspace->Audio().UsesSkiaAudio() == use_skia, "Waveform smoke silently selected a different audio backend");
	window->ShowDeactivated();
	window->ForceCalculateSizeImmediately();
	dialogs->path = std::filesystem::absolute("waveform.wav").lexically_normal();
	Require(std::filesystem::is_regular_file(dialogs->path), "Waveform workspace audio fixture does not exist");
	auto& audio = workspace->Audio();
	auto& free_wave = audio.Waveform();
	std::uint64_t drawn_request = 0;
	std::uint64_t draw_count = free_wave.Snapshot().draw_count;
	std::chrono::steady_clock::time_point first_frame{};
	vl::Ptr<elements::GuiDirect2DElement> element;
	vl::Ptr<IGuiGraphicsEventHandler> on_draw;
	if (!use_skia) {
		element = free_wave.GetComposition()->GetOwnedElement().Cast<elements::GuiDirect2DElement>();
		Require(element != nullptr, "Direct2D waveform did not own its native element");
		on_draw = element->Rendering.AttachLambda([&](auto *, auto&) {
			auto const& data = audio.WaveformData();
			auto const count = free_wave.Snapshot().draw_count;
			if (count > draw_count && drawn_request != data.request_id && data.columns && !data.pending &&
				data.source_generation == audio.Snapshot().source_generation) {
				drawn_request = data.request_id;
				first_frame = std::chrono::steady_clock::now();
			}
			draw_count = count;
		});
	}
	auto detach_draw = agi::make_scope_exit([&] { if (element) element->Rendering.Detach(on_draw); });
	auto const opened = std::chrono::steady_clock::now();
	Click(audio.GetButton(AudioAction::Open));
	queue.Until([&] { return audio.Snapshot().loaded; });
	WaitDisplay(audio);
	if (use_skia)
		first_frame = std::chrono::steady_clock::now();
	else
		Require(drawn_request == audio.WaveformData().request_id && first_frame >= opened, "Native D2D never drew the current waveform request");
	auto const spectrum_available = audio.GetButton(AudioAction::ToggleSpectrum)->GetEnabled();
	Require(spectrum_available == use_skia && !audio.IsSpectrum(), "Effective waveform renderer reported the wrong spectrum capability");
	auto const request = use_skia ? audio.ContentData().request_id : audio.WaveformData().request_id;
	auto const hwnd = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
	std::ofstream backend_report("waveform-backend.tsv");
	backend_report << "requested\tstored_skia\tuses_skia\tsource_generation\trequest\tdpi\tfirst_waveform_ms\tspectrum_available\n"
				   << (backend == AudioDisplayBackend::Legacy ? "Legacy" : "Configured") << '\t' << stored_skia << '\t' << audio.UsesSkiaAudio() << '\t'
				   << audio.Snapshot().source_generation << '\t' << request << '\t' << GetDpiForWindow(hwnd) << '\t'
				   << std::chrono::duration<double, std::milli>(first_frame - opened).count() << '\t' << spectrum_available << '\n';
	backend_report.close();
	Require(static_cast<bool>(backend_report), "Could not save the effective waveform backend receipt");
	auto untouched = document.Revision();
	Require(!document.HasDocument(), "Audio-only fixture unexpectedly loaded subtitles");
	free_wave.SetViewport(0, free_wave.Snapshot().width);
	Mouse(free_wave, 0, 300);
	Mouse(free_wave, 1, 600);
	Mouse(free_wave, 2, 600);
	Require(free_wave.Snapshot().range == WaveformRange{300, 600} && workspace->Audio().GetButton(AudioAction::PlaySelection)->GetEnabled(), "Audio-only free range was discarded because there was no subtitle document");
	Click(workspace->Audio().GetButton(AudioAction::PlaySelection));
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	Require(player->Starts().back() == std::pair<int64_t, int64_t>{300, 300} && !document.HasDocument() && document.Revision() == untouched, "Audio-only selection audition synthesized or changed a subtitle document");
	Click(workspace->Audio().GetButton(AudioAction::Stop));
	queue.Until([&] { return !workspace->Audio().Snapshot().stopping; });
	dialogs->path = "waveform.ass";
	Click(workspace->Editor().GetButton(EditorAction::Open));
	queue.Until([&] { return !loader.IsLoading(); });
	Require(document.GetMediaFileReferences().audio == workspace->Audio().Snapshot().path,
			"Waveform subtitle and already-open audio fixture do not identify the same linked file");
}

void WaveformSmoke::DraftHistoryAndAudition() {
	OpenWorkspace();
	auto& editor = workspace->Editor();
	auto& wave = workspace->Audio().Waveform();
	auto *body = editor.GetTextEditor();
	body->SelectAll();
	body->SetSelectionText(L"unapplied body text");
	body->SetCaret(TextPos(0, 2), TextPos(0, 9));
	auto caret_begin = body->GetCaretBegin(), caret_end = body->GetCaretEnd();
	auto revision = document.Revision();
	auto width = wave.Snapshot().width;
	Require(width > 0, "Integrated waveform has no interaction geometry");
	wave.SetViewport(0, width); // One logical pixel is exactly one millisecond.
	Mouse(wave, 0, 250);
	Mouse(wave, 1, 650);
	Require(document.Revision() == revision && editor.GetTimingRange() == WaveformRange{100, 200} && body->GetText() == L"unapplied body text", "Waveform preview mutated the editor or shared history");
	Mouse(wave, 2, 650);
	Require(editor.GetTimingRange() == WaveformRange{250, 650} && editor.HasDraft() && document.Revision() == revision && document.ActiveLine()->Start.GetMillisecond() == 100 && body->GetText() == L"unapplied body text" && body->GetCaretBegin() == caret_begin && body->GetCaretEnd() == caret_end,
			"Waveform release lost unsaved body/caret or committed timing before Apply");
	Click(workspace->Audio().GetButton(AudioAction::PlaySelection));
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	Require(player->Starts().back() == std::pair<int64_t, int64_t>{250, 400} && document.Revision() == revision && editor.HasDraft(), "Selection audition did not use the unapplied range or committed it");
	Click(workspace->Audio().GetButton(AudioAction::Stop));
	queue.Until([&] { return !workspace->Audio().Snapshot().stopping; });
	Click(workspace->Audio().GetButton(AudioAction::PlayLine));
	queue.Until([&] { return workspace->Audio().Snapshot().playing; });
	Require(player->Starts().back() == std::pair<int64_t, int64_t>{250, 400}, "Current-line R audition ignored the staged timing");
	Click(workspace->Audio().GetButton(AudioAction::Stop));
	queue.Until([&] { return !workspace->Audio().Snapshot().stopping; });
	editor.CommitTiming(false);
	Require(document.Revision() == revision + 1 && document.ActiveLine()->Start.GetMillisecond() == 250 && document.ActiveLine()->End.GetMillisecond() == 650 && document.ActiveText() == "unapplied body text" && !editor.HasDraft(), "Apply did not record text and waveform timing as one history transaction");
	Click(editor.GetButton(EditorAction::Undo));
	Require(document.ActiveText() == "unapplied body text" && document.ActiveLine()->Start.GetMillisecond() == 100 && document.ActiveLine()->End.GetMillisecond() == 200 && document.IsModified() && wave.Snapshot().range == WaveformRange{100, 200}, "Timing Undo did not preserve the independently committed live body");
	Click(editor.GetButton(EditorAction::Redo));
	Require(document.ActiveText() == "unapplied body text" && wave.Snapshot().range == WaveformRange{250, 650}, "Shared Redo did not restore waveform edit markers");
	body->SetText(L"new unsaved body");
	body->SetCaret(TextPos(0, 1), TextPos(0, 5));
	editor.GetStartEditor()->SetText(L"invalid timing draft");
	auto end_text = editor.GetEndEditor()->GetText();
	revision = document.Revision();
	Require(!editor.GetTimingRange() && !wave.Snapshot().range, "Invalid typed timing was represented as a valid selection");
	Mouse(wave, 0, 300);
	Mouse(wave, 1, 700);
	GuiKeyEventArgs escape(wave.GetComposition());
	escape.code = VKEY::KEY_ESCAPE;
	wave.GetComposition()->GetEventReceiver()->keyDown.Execute(escape);
	Require(editor.GetStartEditor()->GetText() == L"invalid timing draft" && editor.GetEndEditor()->GetText() == end_text && body->GetText() == L"new unsaved body" && body->GetCaretBegin() == TextPos(0, 1) && body->GetCaretEnd() == TextPos(0, 5) && document.Revision() == revision,
			"Cancelling a waveform preview replaced an existing invalid text/timing draft");
	auto *owner = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
	auto native_mouse = [&](UINT message, int x, WPARAM flags) {
		auto origin = wave.GetComposition()->GetGlobalBounds().LeftTop();
		auto point = window->GetNativeWindow()->Convert(Point(origin.x + x, origin.y + 40));
		SendMessageW(owner, message, flags, MAKELPARAM(static_cast<int>(point.x.value), static_cast<int>(point.y.value)));
	};
	native_mouse(WM_LBUTTONDOWN, 300, MK_LBUTTON);
	native_mouse(WM_MOUSEMOVE, 700, MK_LBUTTON);
	Require(wave.Snapshot().dragging && window->GetNativeWindow()->IsCapturing(), "Integrated draft drag did not establish native capture");
	Require(ReleaseCapture() != 0, "Could not release integrated waveform capture");
	queue.Flush();
	Require(!wave.Snapshot().dragging && editor.GetStartEditor()->GetText() == L"invalid timing draft" && editor.GetEndEditor()->GetText() == end_text && body->GetText() == L"new unsaved body" && document.Revision() == revision,
			"Native capture loss changed an existing invalid editor draft or shared history");
	native_mouse(WM_LBUTTONUP, 700, 0);
	editor.GetStartEditor()->SetText(L"0:00:00.30");
	editor.GetEndEditor()->SetText(L"0:00:00.70");
	Require(wave.Snapshot().range == WaveformRange{300, 700}, "Typed valid timing did not update waveform markers");
	editor.DiscardTiming();
	Require(!editor.HasDraft() && wave.Snapshot().range == WaveformRange{250, 650} && document.Revision() == revision, "Discard did not restore committed waveform timing without new history");
	Require(!editor.GetStartEditor()->CanUndo() && !editor.GetTextEditor()->CanUndo(), "Waveform staging created a second native undo authority");
	Pass("WaveformPointerStagesPreservedDraftAndCommitsOneSharedHistoryEntry");
}

void WaveformSmoke::WheelAmplitudeAndCompatibility() {
	auto& audio = workspace->Audio();
	auto& wave = audio.Waveform();
	auto& editor = workspace->Editor();
	auto *body = editor.GetTextEditor();
	Require(editor.SetTimingDraft(300, 700), "Could not stage timing for the amplitude wheel workflow");
	body->SetCaret(TextPos(0, 1), TextPos(0, 5));
	auto const start_text = editor.GetStartEditor()->GetText(), end_text = editor.GetEndEditor()->GetText();
	auto const body_text = body->GetText();
	auto const revision = document.Revision();
	auto const committed = WaveformRange{document.ActiveLine()->Start.GetMillisecond(), document.ActiveLine()->End.GetMillisecond()};
	auto const session = audio.Snapshot();
	auto const saved_link = OPT_GET("Audio/Link")->GetBool();
	auto const saved_amplitude = static_cast<int>(OPT_GET("Audio/Zoom/Vertical")->GetInt());
	auto const saved_volume = static_cast<int>(OPT_GET("Audio/Volume")->GetInt());
	auto const saved_default = OPT_GET("Audio/Wheel Default to Zoom")->GetBool();
	OPT_SET("Audio/Wheel Default to Zoom")->SetBool(false);
	audio.SetVolumeLinked(false);
	audio.SetVolume(25);
	audio.SetAmplitude(50);
	wave.SetViewport(0, wave.Snapshot().width);
	WaitDisplay(audio);
	auto data = audio.WaveformData();
	auto content_data = audio.ContentData();
	auto view = wave.Snapshot();
	Require((audio.UsesSkiaAudio() ? content_data.request_id != 0 && !content_data.tiles.empty() : data.request_id != 0 && data.columns) && view.width > 0 && view.height > 40 && editor.HasDraft(),
			"Amplitude wheel workflow lacks a ready waveform, usable geometry or timing draft");
	std::ofstream wheel_events("waveform-wheel-events.tsv");
	Require(static_cast<bool>(wheel_events), "Could not create amplitude wheel event artifact");
	wheel_events << "phase\tsequence\tdelta\tmodifiers\tmessage\texpected_amplitude\tamplitude\tamplitude_bar\tvolume\tlinked\tvolume_bar\tviewport_start\tviewport_end\tzoom\trequest\tsource\tdocument_revision\tdraft\trange_present\trange_start\trange_end\tdraw_count\tpresent_count\tcontent_revision\tdrawn_revision\tframe_amplitude\n";
	int wheel_sequence = 0, last_delta = 0;
	WPARAM last_modifiers = 0;
	UINT last_message = WM_MOUSEWHEEL;
	auto record = [&](char const *phase, int expected = -1) {
		auto const& current = wave.Snapshot();
		wheel_events << phase << '\t' << wheel_sequence << '\t' << last_delta << '\t' << last_modifiers << '\t' << last_message << '\t' << expected << '\t'
					 << OPT_GET("Audio/Zoom/Vertical")->GetInt() << '\t' << audio.GetAmplitudeBar()->GetPosition() << '\t' << audio.Snapshot().volume << '\t'
					 << OPT_GET("Audio/Link")->GetBool() << '\t' << audio.GetVolumeBar()->GetPosition() << '\t' << current.viewport_start_ms << '\t'
					 << current.viewport_end_ms << '\t' << current.zoom_level << '\t' << (audio.UsesSkiaAudio() ? audio.ContentData().request_id : audio.WaveformData().request_id) << '\t'
					 << audio.Snapshot().source_generation << '\t' << document.Revision() << '\t' << editor.HasDraft() << '\t' << current.range.has_value() << '\t'
					 << (current.range ? current.range->first : -1) << '\t' << (current.range ? current.range->second : -1) << '\t' << current.draw_count;
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
		if (audio.UsesSkiaAudio()) {
			auto const rendered = audio.SkiaView()->DebugSnapshot();
			wheel_events << '\t' << rendered.surface.present_count << '\t' << rendered.surface.content_revision << '\t' << rendered.surface.drawn_revision << '\t'
						 << (rendered.frame ? rendered.frame->amplitude : -1);
		}
		else
#endif
			wheel_events << "\t0\t0\t0\t-1";
		wheel_events << '\n'
					 << std::flush;
		Require(static_cast<bool>(wheel_events), "Could not write amplitude wheel event artifact");
	};
	auto *native = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
	auto wheel = [&](int delta, WPARAM modifiers, UINT message = WM_MOUSEWHEEL) {
		auto const bounds = wave.GetComposition()->GetGlobalBounds();
		auto const logical = bounds.LeftTop() + Size(view.width / 2, 40);
		auto *root = window->GetGraphicsHost()->GetMainComposition();
		auto const root_bounds = root->GetGlobalBounds();
		auto *hit = root->FindVisibleComposition(Point(logical.x - root_bounds.x1, logical.y - root_bounds.y1), true);
		bool hits_waveform = false;
		for (auto *node = hit; node; node = node->GetParent())
			hits_waveform = hits_waveform || node == wave.GetComposition();
		Require(hits_waveform && wave.GetControl()->GetEnabled() && wave.GetComposition()->GetEventuallyVisible() && wave.GetControl()->GetRelatedControlHost() == window.get(),
				"Amplitude wheel point does not hit the enabled waveform in its actual host");
		for (GuiGraphicsComposition *node = wave.GetComposition(); node; node = node->GetParent()) {
			auto const global = node->GetGlobalBounds(), cached = node->GetCachedBounds(), client = node->GetCachedClientArea();
			auto const offset = Size(global.x1 - cached.x1, global.y1 - cached.y1);
			Require(Rect(client.LeftTop() + offset, client.GetSize()).Contains(logical), "Amplitude wheel point is clipped by an ancestor client area");
		}
		auto const point = window->GetNativeWindow()->Convert(logical);
		POINT screen{.x = static_cast<LONG>(point.x.value), .y = static_cast<LONG>(point.y.value)};
		auto const top_left = window->GetNativeWindow()->Convert(bounds.LeftTop());
		auto const bottom_right = window->GetNativeWindow()->Convert(bounds.RightBottom());
		RECT client{};
		Require(GetClientRect(native, &client) && bounds.Width() == view.width && bounds.Height() == view.height &&
					top_left.x.value >= client.left && top_left.y.value >= client.top && bottom_right.x.value <= client.right && bottom_right.y.value <= client.bottom &&
					PtInRect(&client, screen) && ClientToScreen(native, &screen),
				"Amplitude wheel geometry is not fully contained by its native client");
		++wheel_sequence;
		last_delta = delta;
		last_modifiers = modifiers;
		last_message = message;
		record("before");
		SendMessageW(native, message, MAKEWPARAM(modifiers, static_cast<short>(delta)), MAKELPARAM(screen.x, screen.y));
		record("dispatched");
	};
	auto amplitude = [&](int expected, double gain, bool linked) {
		WaitDisplay(audio);
		record("settled", expected);
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
		if (audio.UsesSkiaAudio())
			Require(std::abs(audio.SkiaView()->DebugSnapshot().frame->amplitude - std::pow(expected / 50.0, 3)) < .000001, "Shift-wheel amplitude did not reach the current drawn Skia frame");
#endif
		Require(OPT_GET("Audio/Zoom/Vertical")->GetInt() == expected && audio.GetAmplitudeBar()->GetPosition() == 100 - expected,
				"Shift-wheel amplitude direction, step or slider position is incorrect");
		Require(std::abs(audio.Snapshot().volume - gain) < .000001 && OPT_GET("Audio/Volume")->GetInt() == 25 &&
					OPT_GET("Audio/Link")->GetBool() == linked && audio.GetVolumeBar()->GetEnabled() == !linked,
				"Shift-wheel bypassed the linked-volume contract or rewrote independent volume options");
		Require(wave.Snapshot().viewport_start_ms == view.viewport_start_ms && wave.Snapshot().viewport_end_ms == view.viewport_end_ms &&
					wave.Snapshot().zoom_level == view.zoom_level && (audio.UsesSkiaAudio() ? audio.ContentData() == content_data : audio.WaveformData() == data),
				"Amplitude-only wheel changed the viewport or replaced its analysis request");
	};
	wheel(60, MK_SHIFT);
	amplitude(50, .125, false);
	auto const before_amplitude_draw = wave.Snapshot().draw_count;
	wheel(60, MK_SHIFT);
	amplitude(53, .125, false);
	Require(audio.UsesSkiaAudio() || wave.Snapshot().draw_count > before_amplitude_draw, "Amplitude change did not naturally redraw the native waveform");
	wheel(-120, MK_SHIFT);
	amplitude(50, .125, false);
	wheel(240, MK_SHIFT);
	amplitude(56, .125, false);
	wheel(120, MK_SHIFT | MK_CONTROL);
	amplitude(59, .125, false);
	audio.SetAmplitude(99);
	wheel(120, MK_SHIFT);
	amplitude(100, .125, false);
	wheel(120, MK_SHIFT);
	amplitude(100, .125, false);
	audio.SetAmplitude(2);
	wheel(-120, MK_SHIFT);
	amplitude(1, .125, false);
	wheel(-120, MK_SHIFT);
	amplitude(1, .125, false);
	wheel(120, MK_SHIFT);
	amplitude(4, .125, false);
	Click(audio.GetButton(AudioAction::ToggleLink));
	amplitude(4, .000512, true);
	wheel(120, MK_SHIFT);
	amplitude(7, .002744, true);
	Require(audio.GetVolumeBar()->GetPosition() == 93, "Linked Shift-wheel did not refresh the playback volume slider");
	Click(audio.GetButton(AudioAction::ToggleLink));
	wheel(-120, MK_SHIFT);
	amplitude(4, .002744, false);
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (audio.UsesSkiaAudio()) {
		auto const was_spectrum = audio.IsSpectrum();
		Click(audio.GetButton(AudioAction::ToggleSpectrum));
		WaitDisplay(audio, content_data.request_id);
		content_data = audio.ContentData();
		wheel(120, MK_SHIFT);
		amplitude(7, .002744, false);
		Require(audio.IsSpectrum() != was_spectrum && audio.SkiaView()->DebugSnapshot().frame->kind ==
														  (was_spectrum ? aegisub::skia::audio::ContentKind::Waveform : aegisub::skia::audio::ContentKind::Spectrum),
				"Amplitude wheel cross-mode workflow did not draw the alternate content kind");
		wheel(-120, MK_SHIFT);
		amplitude(4, .002744, false);
		Click(audio.GetButton(AudioAction::ToggleSpectrum));
		WaitDisplay(audio, content_data.request_id);
		content_data = audio.ContentData();
	}
#endif
	Require(editor.HasDraft() && editor.GetStartEditor()->GetText() == start_text && editor.GetEndEditor()->GetText() == end_text &&
				body->GetText() == body_text && body->GetCaretBegin() == TextPos(0, 1) && body->GetCaretEnd() == TextPos(0, 5) &&
				editor.GetTimingRange() == WaveformRange{300, 700} && wave.Snapshot().range == WaveformRange{300, 700} && document.Revision() == revision &&
				WaveformRange{document.ActiveLine()->Start.GetMillisecond(), document.ActiveLine()->End.GetMillisecond()} == committed &&
				audio.Snapshot().path == session.path && audio.Snapshot().source_generation == session.source_generation &&
				audio.Snapshot().open_revision == session.open_revision && audio.Snapshot().playback_id == session.playback_id && errors.empty(),
			"Amplitude wheel changed the pending timing draft, subtitle history or source authority");
	Pass("WaveformNativeShiftWheelUsesAmplitudeOwnerAndPreservesDraftAndSource");

	for (auto const message : {WM_MOUSEWHEEL, WM_MOUSEHWHEEL}) {
		audio.SetAmplitude(50);
		wave.SetViewport(300, 940);
		WaitDisplay(audio);
		view = wave.Snapshot();
		data = audio.WaveformData();
		content_data = audio.ContentData();
		wheel(60, MK_SHIFT);
		wheel(120, 0, message);
		auto const first = std::llround(300.0 + (message == WM_MOUSEHWHEEL ? 1 : -1) * 120.0 * 640 / view.width);
		Require(wave.Snapshot().viewport_start_ms == first && wave.Snapshot().viewport_end_ms == first + 640 &&
					wave.Snapshot().zoom_level == view.zoom_level && OPT_GET("Audio/Zoom/Vertical")->GetInt() == 50,
				"Plain or horizontal wheel no longer pans independently of partial amplitude input");
		wave.SetViewport(300, 940);
		WaitDisplay(audio);
		data = audio.WaveformData();
		content_data = audio.ContentData();
		wheel(60, MK_SHIFT);
		amplitude(50, .002744, false);
		wheel(60, MK_SHIFT);
		amplitude(53, .002744, false);
	}
	audio.SetAmplitude(50);
	wave.SetZoomLevel(wave.Snapshot().zoom_level);
	WaitDisplay(audio);
	view = wave.Snapshot();
	data = audio.WaveformData();
	content_data = audio.ContentData();
	wheel(60, MK_SHIFT);
	wheel(60, MK_CONTROL);
	wheel(60, MK_SHIFT);
	amplitude(50, .002744, false);
	wheel(60, MK_SHIFT);
	amplitude(53, .002744, false);
	wheel(60, MK_CONTROL);
	amplitude(53, .002744, false);
	wheel(60, MK_CONTROL);
	Require(wave.Snapshot().zoom_level == view.zoom_level + 1 && OPT_GET("Audio/Zoom/Vertical")->GetInt() == 53,
			"Ctrl wheel failed to zoom independently after switching from partial amplitude input");
	wave.SetViewport(view.viewport_start_ms, view.viewport_end_ms);
	OPT_SET("Audio/Wheel Default to Zoom")->SetBool(true);
	wheel(120, MK_SHIFT);
	Require(OPT_GET("Audio/Zoom/Vertical")->GetInt() == 56 && wave.Snapshot().viewport_start_ms == view.viewport_start_ms && wave.Snapshot().viewport_end_ms == view.viewport_end_ms,
			"Default wheel zoom overrode Shift amplitude adjustment");
	auto const zoom = wave.Snapshot().zoom_level;
	wheel(120, 0);
	Require(wave.Snapshot().zoom_level == zoom + 1 && OPT_GET("Audio/Zoom/Vertical")->GetInt() == 56,
			"Default wheel zoom compatibility changed amplitude or lost its zoom step");
	Pass("WaveformWheelModifiersKeepAmplitudeAndHorizontalZoomRemaindersSeparate");
	OPT_SET("Audio/Wheel Default to Zoom")->SetBool(saved_default);
	audio.SetAmplitude(saved_amplitude);
	audio.SetVolume(saved_volume);
	audio.SetVolumeLinked(saved_link);
	editor.DiscardTiming();
	record("complete");
	wheel_events.close();
	Require(static_cast<bool>(wheel_events), "Could not finish amplitude wheel event artifact");
}

void WaveformSmoke::PlaybackInterference() {
	auto& audio = workspace->Audio();
	auto& wave = audio.Waveform();
	Click(audio.GetButton(AudioAction::PlayLine));
	queue.Until([&] { return audio.Snapshot().playing; });
	auto identity = audio.Snapshot().playback_id;
	auto starts = player->Starts().size();
	wave.SetViewport(0, 960);
	WaitDisplay(audio);
	auto request = audio.UsesSkiaAudio() ? audio.ContentData().request_id : audio.WaveformData().request_id;
	Click(audio.GetButton(AudioAction::ZoomIn));
	Click(audio.GetButton(AudioAction::PanRight));
	WaitDisplay(audio, request);
	player->position = 350;
	queue.Until([&] { return audio.Snapshot().current_sample == 350; });
	Require(audio.Snapshot().playback_id == identity && audio.Snapshot().playing && player->Starts().size() == starts && wave.Snapshot().cursor_ms == 350 && !source->wrong_thread,
			"Waveform viewport/cache/cursor updates restarted playback or used UI provider reads");
#ifdef AEGISUB_WITH_GACUI_SKIA_AUDIO
	if (audio.UsesSkiaAudio()) {
		auto const before = audio.SkiaView()->DebugSnapshot().surface.present_count;
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		Require(audio.SkiaView()->DebugSnapshot().surface.present_count > before, "Playing cursor did not cause real Skia waveform drawing");
	}
	else
#endif
	{
		auto const before = wave.Snapshot().draw_count;
		RequireNativeRepaint(wave, before, "Playing cursor");
		auto const state = [&] {
			auto const& view = wave.Snapshot();
			return std::tuple{audio.Snapshot().source_generation, audio.WaveformData(), audio.Snapshot().playback_id,
							  audio.Snapshot().current_sample, audio.Snapshot().playing, player->created, player->Starts(),
							  document.Revision(), document.CommittedRevision(), document.CanUndo(), document.CanRedo(),
							  view.viewport_start_ms, view.viewport_end_ms, view.range, view.cursor_ms};
		};
		auto const previous = state();
		auto *cursor_color = OPT_SET("Colour/Audio Display/Play Cursor");
		auto const saved_color = cursor_color->GetColor();
		auto restore_cursor = agi::make_scope_exit([&] { cursor_color->SetColor(saved_color); });
		auto draw = wave.Snapshot().draw_count;
		cursor_color->SetColor(agi::Color(49, 173, 229));
		RequireNativeRepaint(wave, draw, "Play Cursor during playback");
		Require(state() == previous, "Color-only waveform repaint changed playback, content, viewport, timing or subtitle history");
	}
	Click(audio.GetButton(AudioAction::FitLine));
	Require(wave.Snapshot().viewport_start_ms <= 250 && wave.Snapshot().viewport_end_ms >= 650 && audio.Snapshot().playback_id == identity, "Fit selection omitted the applied range or interfered with playback");
	Click(audio.GetButton(AudioAction::ZoomOut));
	Click(audio.GetButton(AudioAction::PanLeft));
	Require(audio.Snapshot().playback_id == identity, "Waveform zoom-out/pan changed audio clock identity");
	auto revision = document.Revision();
	Require(workspace->Editor().SetTimingDraft(300, 700), "Could not stage timing while playing");
	Require(audio.Snapshot().playback_id == identity && document.Revision() == revision, "Staging timing stopped audio or committed document content");
	Click(workspace->Editor().GetButton(EditorAction::Apply));
	Require(audio.Snapshot().playback_id == 0 && document.Revision() == revision + 1, "Applying committed timing failed to revoke the old playback clock");
	queue.Until([&] { return !audio.Snapshot().playing && !audio.Snapshot().stopping; });
	auto const closed_generation = audio.Snapshot().source_generation;
	auto const audio_path = audio.Snapshot().path;
	Click(audio.GetButton(AudioAction::Close));
	Require(!audio.Snapshot().loaded && !audio.WaveformData().columns && audio.ContentData().tiles.empty() && !wave.Snapshot().enabled && !audio.GetButton(AudioAction::PlaySelection)->GetEnabled(), "Closing audio left old waveform data or audition enabled");
	if (!audio.UsesSkiaAudio()) {
		auto *scheme = OPT_SET("Colour/Audio Display/Waveform");
		scheme->SetString("Icy Blue");
		dialogs->path = audio_path;
		Click(audio.GetButton(AudioAction::Open));
		queue.Until([&] { return audio.Snapshot().loaded; });
		WaitDisplay(audio);
		auto const reopened_generation = audio.Snapshot().source_generation;
		Require(reopened_generation != closed_generation && audio.WaveformData().source_generation == reopened_generation,
				"Reopen did not publish data from the new source generation");
		RequireRgb(ReadRgb(Capture(wave, *window), 319, 0), {8, 4, 13}, "Waveform scheme set while closed");
		auto const draw = wave.Snapshot().draw_count;
		scheme->SetString("Green");
		RequireNativeRepaint(wave, draw, "Waveform scheme after reopening");
		RequireRgb(ReadRgb(Capture(wave, *window), 319, 0), {0, 10, 0}, "Live ruler recolor after reopen");
		Click(audio.GetButton(AudioAction::Close));
	}
	loader.CancelAndWait();
	workspace.reset();
	queue.Flush();
	Require(!source->wrong_thread && source->decoded == nullptr && player->created == player->destroyed && !player->wrong_thread && errors.empty(), "Waveform integration violated thread/lifetime ownership or emitted unexpected errors");
	Pass("WaveformRefreshPreservesPlaybackAuthorityAndAppliedAudition");
}

void WaveformSmoke::Run() {
	Require(static_cast<bool>(report), "Could not create waveform smoke report");
	Fixtures();
	auto profile = std::filesystem::current_path() / "profile";
	std::filesystem::create_directories(profile / "user");
	std::filesystem::create_directories(profile / "local");
	AppRuntimeInitOptions options;
	options.shell_mode = RuntimeShellMode::Gui;
	options.config_defaults = aegisub::gacui::GacColorDefaultsConfig();
	options.path_overrides.user_directory = std::make_shared<agi::fs::path>(profile / "user");
	options.path_overrides.local_directory = std::make_shared<agi::fs::path>(profile / "local");
	options.path_overrides.allow_portable_config = false;
	options.main_queue_hooks = queue.Hooks();
	options.ui_timer_host = aegisub::gacui::CreateUiTimerHost([this](std::exception_ptr const& error) { errors.push_back(Describe(error)); });
	options.initialize_commands = false;
	options.initialize_ui_locale = false;
	options.register_automation_script_factory = false;
	options.warm_subtitles_provider_font_cache = false;
	options.register_export_filters = false;
	options.install_png_handler = false;
	std::string error;
	Require(runtime.Initialize(std::move(options), error), "Could not initialize waveform runtime: " + error);
	GuiWindow driver(theme::ThemeName::Window);
	driver.SetClientSize(Size(160, 100));
	GetApplication()->DelayExecuteInMainThread([this, &driver] {
		try {
			SessionSignals();
			SessionReadiness();
			SessionCancellation();
			WindowNumericLimits();
			ControlPixelsAndInput();
			DraftHistoryAndAudition();
			WheelAmplitudeAndCompatibility();
			PlaybackInterference();
			completed = true;
		}
		catch (...) {
			failure = Describe(std::current_exception());
			loader.CancelAndWait();
			workspace.reset();
		}
		driver.Close();
	},
											   0);
	GetApplication()->Run(&driver);
	Require(failure.empty(), failure);
	Require(completed, "Waveform smoke stopped before completing checks");
	report << "STATUS passed\n"
		   << std::flush;
}
} // namespace
void GuiMain() {
	try {
		WaveformSmoke smoke;
		smoke.Run();
	}
	catch (...) {
		std::ofstream("waveform-result.txt", std::ios::app) << "STATUS failed\n"
															<< Describe(std::current_exception()) << '\n';
	}
}
