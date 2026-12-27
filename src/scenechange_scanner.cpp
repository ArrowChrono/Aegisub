#include "scenechange_scanner.h"
#include "include/aegisub/video_provider.h"

#include <libaegisub/background_runner.h>
#include <libaegisub/fs.h>
#include <libaegisub/keyframe.h>
#include <libaegisub/log.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <exception>
#include <limits>
#include <vector>

namespace scenechange {
namespace {
constexpr char log_tag[] = "provider/scenechange/scanner";
struct Progress {
	agi::ProgressSink *sink;
	int frames;
	std::exception_ptr error;
};

int32_t SCENECHANGE_PROVIDER_CALL OnProgress(void *user, int32_t processed, int32_t) noexcept {
	auto& progress = *static_cast<Progress *>(user);
	try {
		if (!progress.sink->IsCancelled())
			progress.sink->SetProgress(std::min(processed, progress.frames), progress.frames);
		return progress.sink->IsCancelled() ? SCENECHANGE_PROVIDER_CANCELED : SCENECHANGE_PROVIDER_OK;
	}
	catch (...) {
		// Never unwind through the native provider callback.
		progress.error = std::current_exception();
		return SCENECHANGE_PROVIDER_CANCELED;
	}
}

void ValidateFrame(scenechange_provider_frame_buffer const& frame, int format, int width, int height) {
	bool const gray = format == SCENECHANGE_PROVIDER_PIXEL_FORMAT_GRAY8_PADDED16;
	if (frame.struct_size != SCENECHANGE_PROVIDER_FRAME_BUFFER_V1_SIZE || frame.pixel_format != format ||
		frame.plane_count != (gray ? 1 : 3) || !frame.data)
		throw VideoProviderError("Invalid SceneChange frame buffer.");

	if (gray) {
		width = (width + 15) & ~15;
		height = (height + 15) & ~15;
	}
	size_t offset = 0;
	for (int i = 0; i < frame.plane_count; ++i) {
		auto const& plane = frame.planes[i];
		int const w = i == 0 ? width : width / 2;
		int const h = i == 0 ? height : height / 2;
		if (plane.width != w || plane.height != h || plane.stride < w ||
			plane.data != frame.data + offset || static_cast<size_t>(plane.stride) > (frame.data_size - offset) / h)
			throw VideoProviderError("Invalid SceneChange plane layout or capacity.");
		offset += static_cast<size_t>(plane.stride) * h;
	}
	if (offset != frame.data_size)
		throw VideoProviderError("Invalid SceneChange frame size.");
}

agi::keyframe::List Scan(Api const& api, int width, int height, int frames, agi::ProgressSink *sink, FillFrame const& fill) {
	auto const& provider = api.provider;
	auto const format = provider.input_pixel_format;
	constexpr int limit = std::numeric_limits<int>::max() - 15;
	if (width <= 0 || height <= 0 || frames <= 0 || width > limit || height > limit ||
		!SupportsInputPixelFormat(kAllInputPixelFormats, format) ||
		(format == SCENECHANGE_PROVIDER_PIXEL_FORMAT_YUV420P8 && ((width | height) & 1)))
		throw VideoProviderError("Unsupported SceneChange format or video dimensions.");

	Progress progress{.sink = sink, .frames = frames, .error = {}};
	if (sink) {
		sink->SetTitle("Generating keyframes");
		sink->SetMessage("Scanning scene changes");
		sink->SetProgress(0, frames);
	}
	LOG_I(log_tag) << "Scanning scene changes with backend: " << BackendName(api.backend);
	char error[4096]{};
	auto *ctx = provider.create(width, height, nullptr, 0, error, sizeof(error));
	if (!ctx) throw VideoProviderError(error[0] ? error : "Failed to create SceneChange detector.");
	auto destroy = agi::make_scope_exit([&] { provider.destroy(ctx); });
	if (sink && provider.set_progress_callback(ctx, OnProgress, &progress, error, sizeof(error)) != 0)
		throw VideoProviderError(error[0] ? error : "Failed to set SceneChange progress callback.");

	std::vector<int> cuts;
	for (int i = 0; i < frames; ++i) {
		if (sink && sink->IsCancelled())
			throw agi::UserCancelException("SceneChange keyframe generation canceled by user.");
		scenechange_provider_frame_buffer frame{};
		frame.struct_size = SCENECHANGE_PROVIDER_FRAME_BUFFER_V1_SIZE;
		if (provider.get_write_frame(ctx, &frame, error, sizeof(error)) != SCENECHANGE_PROVIDER_OK)
			throw VideoProviderError(error[0] ? error : "Failed to acquire SceneChange buffer.");
		ValidateFrame(frame, format, width, height);
		fill(i, frame);

		scenechange_provider_result result{};
		result.struct_size = SCENECHANGE_PROVIDER_RESULT_V1_SIZE;
		auto const rc = provider.commit_written_frame(ctx, &result, error, sizeof(error));
		if (progress.error) std::rethrow_exception(progress.error);
		if (rc == SCENECHANGE_PROVIDER_CANCELED)
			throw agi::UserCancelException("SceneChange keyframe generation canceled by user.");
		if (rc != SCENECHANGE_PROVIDER_OK)
			throw VideoProviderError(error[0] ? error : "Failed to analyze SceneChange frame.");
		if (result.struct_size != SCENECHANGE_PROVIDER_RESULT_V1_SIZE || result.frame_index != i ||
			(result.is_scene_change != 0 && result.is_scene_change != 1))
			throw VideoProviderError("SceneChange provider returned an invalid frame result.");
		if (result.is_scene_change) cuts.push_back(i);
	}
	return agi::keyframe::List(std::move(cuts));
}
}

void Generate(KeyframeRequest const& request, int width, int height, int frames,
			  agi::fs::path const& output, agi::ProgressSink *progress,
			  FillFrame const& fill, std::function<void()> const& restore) {
	if (output.empty()) throw VideoProviderError("SceneChange keyframe output path is empty.");
	agi::keyframe::List cuts;
	try {
		cuts = Scan(request.GetApi(), width, height, frames, progress, fill);
	}
	catch (agi::UserCancelException const&) {
		restore();
		throw;
	}
	catch (...) {
		// Preserve a decode or provider error if decoder recovery fails too.
		try {
			restore();
		}
		catch (VideoProviderError const& error) {
			LOG_E(log_tag) << error.GetMessage();
		}
		throw;
	}
	restore();
	if (progress && progress->IsCancelled())
		throw agi::UserCancelException("SceneChange keyframe generation canceled by user.");
	agi::keyframe::Save(output, cuts);
	LOG_I(log_tag) << "Generated " << cuts.Frames().size() << " SceneChange keyframes: " << agi::fs::PathToString(output);
}
}
