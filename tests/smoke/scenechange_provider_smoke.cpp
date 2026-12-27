#include "include/aegisub/video_provider.h"
#include "options.h"
#include "scenechange_runtime_host.h"
#include "video_provider_manager.h"
#include "ui_services.h"

#include <libaegisub/background_runner.h>
#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/keyframe.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

class Progress final : public agi::ProgressSink {
	int64_t current = 0;
	int64_t total = 0;
	bool monotonic = true;
	int64_t cancel_at = 0;

public:
	explicit Progress(int64_t cancel_at = 0) : cancel_at(cancel_at) { }

	void SetIndeterminate() override { }
	void SetTitle(std::string const&) override { }
	void SetMessage(std::string const&) override { }
	void Log(std::string const&) override { }
	bool IsCancelled() override { return cancel_at > 0 && current >= cancel_at; }

	void SetProgress(int64_t value, int64_t maximum) override {
		monotonic = monotonic && value >= current;
		current = value;
		total = maximum;
	}

	void Validate(int expected_frames) const {
		if (!monotonic || current != expected_frames || total != expected_frames)
			throw std::runtime_error("SceneChange progress did not reach the video frame count");
	}

	void ValidateCancellation(int expected_frame, int expected_total) const {
		if (!monotonic || current != expected_frame || total != expected_total)
			throw std::runtime_error("SceneChange cancellation occurred at an unexpected progress value");
	}
};

std::vector<int> ParseExpected(std::string const& text) {
	std::vector<int> expected;
	std::istringstream stream(text);
	std::string item;
	while (std::getline(stream, item, ',')) {
		if (item.empty())
			throw std::invalid_argument("expected keyframe list contains an empty item");
		size_t consumed = 0;
		int value = std::stoi(item, &consumed);
		if (consumed != item.size() || value < 0)
			throw std::invalid_argument("expected keyframe list contains an invalid frame");
		expected.push_back(value);
	}
	return expected;
}

void PrintKeyframes(std::span<int const> keyframes) {
	std::cout << "keyframes=";
	for (size_t index = 0; index < keyframes.size(); ++index) {
		if (index)
			std::cout << ',';
		std::cout << keyframes[index];
	}
	std::cout << '\n';
}

class BackendLog final : public agi::log::Emitter {
	std::mutex mutex;
	std::vector<std::string> events;

	public:
	void log(agi::log::SinkMessage const& message) override {
		if (std::string_view(message.section) != "provider/scenechange/scanner" || !message.message.starts_with("Scanning scene changes with backend: "))
			return;
		std::scoped_lock lock(mutex);
		events.push_back(message.message);
	}

	std::vector<std::string> GetEvents() {
		std::scoped_lock lock(mutex);
		return events;
	}
};

void RunPreparedSwitch(VideoProvider& provider, agi::fs::path const& output_prefix) {
	agi::Options options("", R"json({"Provider":{"SceneChange":{"Backend":"auto"}}})json",
						 agi::Options::FLUSH_SKIP);
	agi::log::LogSink log_sink;
	config::opt = &options;
	agi::log::log = &log_sink;
	auto reset_globals = agi::make_scope_exit([] {
		config::opt = nullptr;
		agi::log::log = nullptr;
	});
	auto emitter = std::make_unique<BackendLog>();
	auto *backend_log = emitter.get();
	log_sink.Subscribe(std::move(emitter));
	auto *preference = options.Get("Provider/SceneChange/Backend");

	auto prepare = [&](std::string const& expected_token) {
		auto request = provider.PrepareSceneChangeKeyframes();
		if (!request)
			throw std::runtime_error("SceneChange keyframe preparation is unavailable");
		if (request->GetCacheToken() != expected_token)
			throw std::runtime_error("prepared SceneChange request has an unexpected cache token");
		return *request;
	};
	auto run = [&](scenechange::KeyframeRequest const& request, std::string const& expected_token,
				   std::string const& expected_backend, std::string const& label) {
		auto output_path = output_prefix;
		output_path += "." + label + ".kf.txt";
		if (agi::fs::Exists(output_path))
			throw std::runtime_error("prepared-switch requires fresh output paths");
		if (request.GetCacheToken() != expected_token)
			throw std::runtime_error("prepared SceneChange request changed its cache token");

		auto const event_count = backend_log->GetEvents().size();
		Progress progress;
		provider.GenerateSceneChangeKeyframes(request, output_path, &progress);
		progress.Validate(provider.GetFrameCount());
		auto const events = backend_log->GetEvents();
		if (events.size() != event_count + 1 || events.back() != "Scanning scene changes with backend: " + expected_backend)
			throw std::runtime_error("real SceneChange scanner did not use the prepared backend");

		auto list = agi::keyframe::Load(output_path);
		auto const keyframes = list.Frames();
		if (keyframes.empty() || keyframes.front() < 0 || keyframes.back() >= provider.GetFrameCount() || !std::ranges::is_sorted(keyframes) || std::ranges::adjacent_find(keyframes) != keyframes.end())
			throw std::runtime_error("prepared SceneChange output is not a nonempty ordered frame list");

		std::cout << "scenario=" << label << '\n';
		std::cout << "preference-at-execution=" << preference->GetString() << '\n';
		std::cout << "request-cache-token=" << request.GetCacheToken() << '\n';
		std::cout << "scanner-event=" << events.back() << '\n';
		std::cout << "frames=" << provider.GetFrameCount() << '\n';
		PrintKeyframes(keyframes);
		return list;
	};

	prepare("wwxd");
	auto const yuv_only = scenechange::SelectBackendForDimensions(
		provider.GetWidth(), provider.GetHeight(), scenechange::kInputPixelFormatYuv420p8);
	if (yuv_only.status != scenechange::BackendSelectionStatus::Selected ||
		yuv_only.selected.backend != scenechange::Api::Backend::ScxvidProvider) {
		throw std::runtime_error("auto did not fall back to scxvid for YUV420P8-only input");
	}

	preference->SetString("scxvid");
	auto const prepared_scxvid = prepare("scxvid");
	preference->SetString("wwxd");
	auto const scxvid_keyframes = run(prepared_scxvid, "scxvid", "scxvid", "scxvid-prepared");
	auto const fresh_wwxd = prepare("wwxd");
	auto const wwxd_keyframes = run(fresh_wwxd, "wwxd", "wwxd-provider", "wwxd-fresh");

	auto const prepared_wwxd = prepare("wwxd");
	preference->SetString("scxvid");
	auto const prepared_wwxd_frames = run(prepared_wwxd, "wwxd", "wwxd-provider", "wwxd-prepared");
	if (!std::ranges::equal(prepared_wwxd_frames.Frames(), wwxd_keyframes.Frames()))
		throw std::runtime_error("prepared WWXD scan differs from a fresh WWXD scan");
	auto const fresh_scxvid = prepare("scxvid");
	auto const fresh_scxvid_frames = run(fresh_scxvid, "scxvid", "scxvid", "scxvid-fresh");
	if (!std::ranges::equal(fresh_scxvid_frames.Frames(), scxvid_keyframes.Frames()))
		throw std::runtime_error("fresh scxvid scan differs from a prepared scxvid scan");
	std::cout << "prepared-switch=passed\n";
}

} // namespace

int main(int argc, char **argv) {
#ifdef WITH_LSMASNATIVE
	std::string decoder = "LsmasNative";
#else
	std::string decoder = "FFmpegSource";
#endif
	bool cached = false;
	bool native = false;
	if (argc > 1 && std::string_view(argv[1]).starts_with("--decoder=")) {
		decoder = argv[1] + std::string_view("--decoder=").size();
		cached = decoder == "ffms2-cache";
		native = decoder == "ffms2-native";
		if (native || cached || decoder == "ffms2") decoder = "FFmpegSource";
		else if (decoder == "lsmas") decoder = "LsmasNative";
		else return 2;
		--argc;
		++argv;
	}
	if (argc < 3 || argc > 6) {
		std::cerr << "usage: scenechange-provider-smoke [--decoder=lsmas|ffms2|ffms2-cache|ffms2-native] <video> <output.kf.txt> "
					 "[expected-frames] [scxvid|wwxd|wwxd-provider] [cancel-at]\n"
					 "       scenechange-provider-smoke <video> <output-prefix> --prepared-switch\n";
		return 2;
	}

	try {
		scenechange::SetBuiltinWwxdResolver(scenechange::ResolveRuntimeWwxd);
		auto cleanup = agi::make_scope_exit([] { scenechange::SetBuiltinWwxdResolver(nullptr); });
		auto video_path = agi::fs::PathFromString(argv[1]);
		auto output_path = agi::fs::PathFromString(argv[2]);
		agi::InlineBackgroundRunnerFactory runners;
		auto runner = runners.Create({}, {});
		auto provider = VideoProviderFactory::GetProviderWithPreferred(
			video_path, {}, decoder, runner.get(), {}, cached ? 16 * 1024 * 1024 : 0);
		if (!provider || provider->GetDecoderName() != decoder || provider->HasFrameCache() != cached)
			throw std::runtime_error("requested video decoder or cache mode did not open");
		std::cout << "decoder=" << decoder << " cached=" << cached << '\n';
		if (native && !provider->SetOutputMode(SourceFrameOutputMode::Native))
			throw std::runtime_error("requested native playback mode is unavailable");
		if (argc == 4 && std::string_view(argv[3]) == "--prepared-switch") {
			RunPreparedSwitch(*provider, output_path);
			return 0;
		}
		agi::Options options("", R"json({"Provider":{"SceneChange":{"Backend":"auto"}}})json", agi::Options::FLUSH_SKIP);
		config::opt = &options;
		auto reset_options = agi::make_scope_exit([] { config::opt = nullptr; });
		if (argc >= 5 && std::string_view(argv[4]) == "scxvid")
			options.Get("Provider/SceneChange/Backend")->SetString("scxvid");
		auto const request = provider->PrepareSceneChangeKeyframes();
		if (!request)
			throw std::runtime_error("SceneChange keyframe generation is unavailable");

		std::cout << "source=" << (request->GetApi().builtin ? "runtime" : "external") << '\n';
		std::string expected_backend = argc >= 5 ? argv[4] : "wwxd-provider";
		// CMake STRINGS / CLI: scxvid, wwxd-provider (alias wwxd). Reject typos
		// that would otherwise silently map to the wwxd cache token.
		if (expected_backend != "scxvid" && expected_backend != "wwxd"
			&& expected_backend != "wwxd-provider")
			throw std::invalid_argument("unknown expected backend: " + expected_backend);

		// argv is the independent source; provider token is the system under test.
		std::string const expected_cache_token =
			expected_backend == "scxvid" ? "scxvid" : "wwxd";
		std::string const cache_token = request->GetCacheToken();
		if (cache_token != expected_cache_token)
			throw std::runtime_error("selected SceneChange backend returned an incompatible cache token");

		// Display name only (token assert above is the real check).
		std::string const backend = cache_token == "scxvid"
			? scenechange::BackendName(scenechange::Api::Backend::ScxvidProvider)
			: scenechange::BackendName(scenechange::Api::Backend::WwxdProvider);

		int64_t cancel_at = argc == 6 ? std::stoll(argv[5]) : 0;
		if (cancel_at < 0 || cancel_at > provider->GetFrameCount())
			throw std::invalid_argument("cancel-at is outside the video frame range");
		VideoFrame before;
		provider->GetFrame(0, before);
		auto const color = provider->GetColorSpace();
		auto read_native = [&] {
			SourceFrame frame;
			std::shared_ptr<void> owner;
			if (!provider->GetNativeFrame(0, frame, owner) || !frame.IsValid())
				throw std::runtime_error("cannot read native playback frame");
			auto const& y = frame.planes[0];
			if (y.stride <= 0) throw std::runtime_error("unexpected native plane stride");
			return std::vector<uint8_t>(y.data, y.data + y.stride * y.height);
		};
		auto const native_before = native ? read_native() : std::vector<uint8_t>{};
		Progress progress(cancel_at);
		bool canceled = false;
		try {
			provider->GenerateSceneChangeKeyframes(*request, output_path, &progress);
		}
		catch (agi::UserCancelException const&) {
			canceled = true;
		}
		if (native && read_native() != native_before)
			throw std::runtime_error("native playback changed after SceneChange");
		VideoFrame after;
		provider->GetFrame(provider->GetFrameCount() - 1, after);
		provider->GetFrame(0, after);
		if (before.width != after.width || before.height != after.height || color != provider->GetColorSpace())
			throw std::runtime_error("playback metadata changed after SceneChange");
		for (size_t y = 0; y < before.height; ++y)
			if (std::memcmp(before.data.data() + y * before.pitch, after.data.data() + y * after.pitch, before.width * 4))
				throw std::runtime_error("playback pixels changed after SceneChange");
		if (cancel_at > 0) {
			if (!canceled)
				throw std::runtime_error("SceneChange scan ignored the requested cancellation");
			progress.ValidateCancellation(static_cast<int>(cancel_at), provider->GetFrameCount());
			// Odd dimensions must select WWXD when it is available (scxvid requires even sizes).
			auto const odd = scenechange::SelectBackendForDimensions(
				65, 49, scenechange::kAllInputPixelFormats);
			bool const odd_supported = odd.status == scenechange::BackendSelectionStatus::Selected;
			std::string const odd_backend = scenechange::BackendName(odd.selected.backend);
			if (odd_supported != (odd_backend.starts_with("wwxd-")))
				throw std::runtime_error("selected SceneChange backend returned an invalid odd-dimension capability");
			std::cout << "backend=" << backend << '\n';
			std::cout << "canceled-at=" << cancel_at << '\n';
			return 0;
		}
		if (canceled)
			throw std::runtime_error("SceneChange scan was canceled unexpectedly");
		progress.Validate(provider->GetFrameCount());

		auto list = agi::keyframe::Load(output_path);
		auto const keyframes = list.Frames();
		if (!std::ranges::is_sorted(keyframes))
			throw std::runtime_error("generated keyframes are not sorted");
		if (argc >= 4 && !std::ranges::equal(keyframes, ParseExpected(argv[3])))
			throw std::runtime_error("generated keyframes do not match the expected list");
		auto const odd = scenechange::SelectBackendForDimensions(
			65, 49, scenechange::kAllInputPixelFormats);
		bool const odd_supported = odd.status == scenechange::BackendSelectionStatus::Selected;
		std::string const odd_backend = scenechange::BackendName(odd.selected.backend);
		if (odd_supported != (odd_backend.starts_with("wwxd-")))
			throw std::runtime_error("selected SceneChange backend returned an invalid odd-dimension capability");

		std::cout << "backend=" << backend << '\n';
		std::cout << "frames=" << provider->GetFrameCount() << '\n';
		PrintKeyframes(keyframes);
		return 0;
	}
	catch (agi::Exception const& error) {
		std::cerr << "scenechange-provider-smoke: " << error.GetMessage() << '\n';
		return 1;
	}
	catch (std::exception const& error) {
		std::cerr << "scenechange-provider-smoke: " << error.what() << '\n';
		return 1;
	}
}
