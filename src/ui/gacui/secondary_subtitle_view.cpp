#include "secondary_subtitle_view.h"
#include "localization.h"
#include "options.h"
#include "subtitle_document.h"

#include <GacUI.h>

#include <ranges>
#include <stdexcept>
#include <utility>

namespace aegisub::gacui {

class SecondarySubtitleView::Impl {
	public:
	vl::presentation::controls::GuiWindow *window;
	vl::presentation::controls::GuiControl& mount;
	VideoSessionSourceFactory source_factory;
	std::function<void(std::exception_ptr)> report_error;
	std::shared_ptr<const SubtitleDocument> source;
	SubtitleDocument *current_script = nullptr;
	agi::signal::Connection current_script_changed;
	std::shared_ptr<const SecondarySubtitlePacketStream> bitmap;
	agi::fs::path bitmap_path;
	VideoSessionSnapshot main;
	std::unique_ptr<CompositedVideoSurface> surface;
	std::unique_ptr<VideoSession> session;
	std::uint64_t source_revision = 0;
	agi::fs::path bound_path;
	std::uint64_t bound_generation = 0;
	std::uint64_t bound_open_revision = 0;
	std::uint64_t applied_timing_revision = 0;
	std::uint64_t uploaded_source_revision = 0;
	std::uint64_t uploaded_generation = 0;
	std::uint64_t uploaded_open_revision = 0;
	std::uint64_t uploaded_subtitle_renderer_revision = 0;
	std::uint64_t reported_open_revision = 0;
	std::string open_error;
	int uploaded_frame = -1;
	bool visible = true;
	bool force_frame = false;

	Impl(vl::presentation::controls::GuiWindow& window, vl::presentation::controls::GuiControl& mount,
		 VideoSessionSourceFactory source_factory, std::function<void(std::exception_ptr)> report_error)
		: window(&window), mount(mount), source_factory(std::move(source_factory)), report_error(std::move(report_error)) {
		mount.SetVisible(false);
		surface = std::make_unique<CompositedVideoSurface>(window, *mount.GetBoundsComposition(), this->report_error,
														   OPT_GET("Video/Renderer/Backend")->GetString());
		surface->SetFitViewport(true);
	}

	~Impl() {
		if (session)
			session->Shutdown();
		session.reset();
		surface.reset();
	}

	[[nodiscard]] SubtitleDocument const *Document() const {
		return current_script ? current_script : source.get();
	}

	void ApplySource() {
		if (!session)
			return;
		if (bitmap)
			session->SetBitmapSubtitles(bitmap);
		else
			session->SetSubtitles(Document() ? Document()->ReadOnlyFile() : nullptr);
	}

	void SourceChanged() {
		++source_revision;
		Invalidate();
		force_frame = true;
		ApplySource();
		Sync(main);
	}

	[[nodiscard]] bool MainReady() const {
		return (Document() || bitmap) && visible && main.loaded && !main.opening && main.frame_revision != 0 && main.displayed_frame >= 0;
	}

	void Invalidate() {
		surface->Clear();
		uploaded_source_revision = 0;
		uploaded_generation = 0;
		uploaded_open_revision = 0;
		uploaded_subtitle_renderer_revision = 0;
		uploaded_frame = -1;
	}

	void Retire() {
		if (session)
			session->Shutdown();
		session.reset();
		bound_generation = 0;
		bound_path.clear();
		bound_open_revision = 0;
		applied_timing_revision = 0;
		reported_open_revision = 0;
		open_error.clear();
		force_frame = false;
		Invalidate();
	}

	void StateChanged(VideoSessionSnapshot const& state) {
		if (!state.opening && state.open_revision != 0 && !state.last_open.opened &&
			state.last_open.status != media_open::OpenStatus::NotStarted && reported_open_revision != state.open_revision) {
			reported_open_revision = state.open_revision;
			open_error = state.last_open.error;
			if (open_error.empty())
				open_error = state.last_open.status == media_open::OpenStatus::Cancelled
								 ? _("Secondary video opening was cancelled.")
								 : _("Could not open video for secondary subtitles.");
			Invalidate();
			report_error(std::make_exception_ptr(std::runtime_error(open_error)));
		}
		Drive();
	}

	void Drive() {
		if (!session || !MainReady() || !session->Snapshot().loaded || session->Snapshot().opening)
			return;
		if (applied_timing_revision != main.timing_revision) {
			applied_timing_revision = main.timing_revision;
			if (!main.timecodes_file.empty())
				session->LoadTimecodes(main.timecodes_file);
			else if (!session->Snapshot().timecodes_file.empty())
				session->CloseTimecodes();
		}
		if (force_frame || session->Snapshot().requested_frame != main.displayed_frame) {
			force_frame = false;
			session->Seek(main.displayed_frame);
		}
	}

	void Sync(VideoSessionSnapshot const& state) {
		auto const changed_frame = main.displayed_frame != state.displayed_frame || main.timing_revision != state.timing_revision;
		main = state;
		mount.SetVisible((Document() || bitmap) && visible);
		if (!MainReady()) {
			if (session || uploaded_frame >= 0)
				Retire();
			return;
		}
		if (!session || bound_generation != main.source_generation || bound_open_revision != main.open_revision || bound_path != main.path) {
			Retire();
			bound_path = main.path;
			bound_generation = main.source_generation;
			bound_open_revision = main.open_revision;
			session = std::make_unique<VideoSession>(VideoSessionCallbacks{
														 .on_state_changed = [this](VideoSessionSnapshot const& state) { StateChanged(state); },
														 .on_frame_ready = [this](VideoRenderPacket const& packet, double) {
					if (!MainReady() || bound_generation != main.source_generation || bound_open_revision != main.open_revision ||
						applied_timing_revision != main.timing_revision || packet.frame_number != main.displayed_frame)
						return;
					// Producer-consumer binding: present only a frame whose subtitles come
					// from the settled installed renderer; a packet that races a pending or
					// failed replacement must not become the acknowledged current frame.
					auto const& state = session->Snapshot();
					if (state.subtitles_pending || !state.subtitles_ready || !state.subtitles_error.empty())
						return;
					auto const renderer_revision = state.subtitle_renderer_revision;
					surface->Present(packet, {});
					uploaded_source_revision = source_revision;
					uploaded_generation = bound_generation;
					uploaded_open_revision = bound_open_revision;
					uploaded_subtitle_renderer_revision = renderer_revision;
					uploaded_frame = packet.frame_number; },
														 .on_error = [this](std::string const& error) {
					Invalidate();
					report_error(std::make_exception_ptr(std::runtime_error(error))); },
														 .on_choice = [this, source_choices = main.source_choices](agi::SingleChoiceInteractionRequest const& request, std::function<void(std::optional<int>)> const& reply) {
					for (auto const& choice : std::views::reverse(source_choices)) {
						if (choice.request.request_id == request.request_id && choice.request.choices == request.choices &&
							choice.selection >= 0 && static_cast<std::size_t>(choice.selection) < request.choices.size()) {
							reply(choice.selection);
							return;
						}
					}
					reported_open_revision = session->Snapshot().open_revision;
					open_error = _("The secondary video track choices no longer match the accepted video source.");
					Invalidate();
					reply(std::nullopt);
					report_error(std::make_exception_ptr(std::runtime_error(open_error))); }},
													 source_factory, VideoSessionSubtitleProviderPolicy::SecondarySubtitles);
			ApplySource();
			session->Open(main.path, main.selected_provider);
		}
		else if (changed_frame) {
			Invalidate();
			force_frame = true;
		}
		Drive();
	}

	[[nodiscard]] SecondarySubtitleViewSnapshot Snapshot() const {
		SecondarySubtitleViewSnapshot result;
		if (session)
			result.video = session->Snapshot();
		if (!open_error.empty())
			result.video.last_open.error = open_error;
		result.source_revision = source_revision;
		result.video_source_generation = bound_generation;
		result.video_open_revision = bound_open_revision;
		result.uploaded_subtitle_renderer_revision = uploaded_subtitle_renderer_revision;
		auto const drawn = surface->DebugSnapshot();
		bool const acknowledged = uploaded_frame >= 0 && drawn.frame_number == uploaded_frame && drawn.drawn_frame_number == uploaded_frame &&
								  drawn.upload_revision == drawn.drawn_revision;
		if (acknowledged) {
			result.drawn_source_revision = uploaded_source_revision;
			result.drawn_video_source_generation = uploaded_generation;
			result.drawn_video_open_revision = uploaded_open_revision;
			result.drawn_subtitle_renderer_revision = uploaded_subtitle_renderer_revision;
		}
		// A frame is current only while the renderer that produced it is still the
		// installed one: pending, failed or superseded revisions retire the claim.
		result.current_frame_drawn = MainReady() && session && !result.video.frame_pending && result.video.displayed_frame == main.displayed_frame &&
									 drawn.visible && acknowledged && uploaded_frame == main.displayed_frame && uploaded_source_revision == source_revision &&
									 uploaded_generation == main.source_generation && uploaded_open_revision == main.open_revision &&
									 !result.video.subtitles_pending && result.video.subtitles_ready && result.video.subtitles_error.empty() &&
									 uploaded_subtitle_renderer_revision == result.video.subtitle_renderer_revision &&
									 result.drawn_subtitle_renderer_revision == result.video.subtitle_renderer_revision;
		return result;
	}
};

SecondarySubtitleView::SecondarySubtitleView(vl::presentation::controls::GuiWindow& window,
											 vl::presentation::controls::GuiControl& mount, VideoSessionSourceFactory source_factory,
											 std::function<void(std::exception_ptr)> report_error)
	: impl(std::make_unique<Impl>(window, mount, std::move(source_factory), std::move(report_error))) {}

SecondarySubtitleView::~SecondarySubtitleView() = default;

void SecondarySubtitleView::Publish(std::shared_ptr<SubtitleDocument> source) {
	impl->current_script_changed = {};
	impl->current_script = nullptr;
	impl->bitmap.reset();
	impl->bitmap_path.clear();
	impl->source = std::move(source);
	impl->SourceChanged();
}

void SecondarySubtitleView::PublishBitmap(std::shared_ptr<const SecondarySubtitlePacketStream> source, agi::fs::path path) {
	if (!source)
		throw std::invalid_argument("A bitmap subtitle source is required");
	impl->current_script_changed = {};
	impl->current_script = nullptr;
	impl->source.reset();
	impl->bitmap = std::move(source);
	impl->bitmap_path = std::move(path);
	impl->SourceChanged();
}

void SecondarySubtitleView::FollowCurrentScript(SubtitleDocument& source) {
	impl->current_script_changed = {};
	impl->source.reset();
	impl->bitmap.reset();
	impl->bitmap_path.clear();
	impl->current_script = &source;
	impl->current_script_changed = source.AddContentChangedListener([this] { impl->SourceChanged(); });
	impl->SourceChanged();
}

bool SecondarySubtitleView::IsFollowingCurrentScript() const { return impl->current_script != nullptr; }

void SecondarySubtitleView::Sync(VideoSessionSnapshot const& main) { impl->Sync(main); }

void SecondarySubtitleView::SetVisible(bool visible) {
	impl->visible = visible;
	impl->Sync(impl->main);
}

void SecondarySubtitleView::RebindWindow(vl::presentation::controls::GuiWindow& window) {
	impl->surface->RebindWindow(window);
	impl->window = &window;
	impl->Invalidate();
	impl->force_frame = true;
	impl->Drive();
}

agi::fs::path const& SecondarySubtitleView::SourcePath() const {
	static agi::fs::path const empty;
	return impl->bitmap ? impl->bitmap_path : impl->Document() ? impl->Document()->Path()
															   : empty;
}

SubtitleDocument const *SecondarySubtitleView::Document() const { return impl->Document(); }
SecondarySubtitleViewSnapshot SecondarySubtitleView::Snapshot() const { return impl->Snapshot(); }
CompositedVideoSurfaceSnapshot SecondarySubtitleView::DebugSurfaceSnapshot() const { return impl->surface->DebugSnapshot(); }
bool SecondarySubtitleView::IsCurrentFrameDrawn() const { return impl->Snapshot().current_frame_drawn; }
vl::presentation::controls::GuiWindow& SecondarySubtitleView::GetWindow() const { return *impl->window; }
vl::presentation::compositions::GuiBoundsComposition *SecondarySubtitleView::GetDisplayComposition() const { return impl->mount.GetBoundsComposition(); }
CompositedVideoFrameImage SecondarySubtitleView::CaptureFrameRgba() { return impl->surface->CaptureFrameRgba(); }

}
