#include "video_window.h"
#include "localization.h"
#include "theme_palette.h"
#include "video_slider_keyframes.h"
#include "workspace_layout.h"
#include <GacUI.Windows.h>
#include <ShlObj.h>
#include "ass_file.h"
#include "video_snapshot_ops.h"
#include "video_navigation_ops.h"
#include "video_zoom.h"
#include "vector2d.h"
#include <libaegisub/path.h>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <limits>
#include "single_choice_dialog.h"
#include "video_details_dialog.h"
#include "dummy_video_dialog.h"
#include "video_aspect_dialog.h"
#include "video_jump_dialog.h"
#include "scenechange_progress_dialog.h"
#include "motion_track_dialog.h"

#include "composited_video_surface.h"
#include "options.h"
#include <libaegisub/ass/time.h>
#include "tooltip_label.h"
#include "native_bitmaps.h"
#include "libresrc/bitmap.h"
#include "resize_repaint.h"
#include "video_color_pick.h"
#include "video_provider_manager.h"

#include "source_frame.h"
#include "video_frame.h"

#include <libaegisub/exception.h>
#include <libaegisub/fs.h>
#include <libaegisub/scope_exit.h>

#include <algorithm>
#include <utility>
#include <charconv>
#include <format>
#include <cmath>
#include <stdexcept>

namespace aegisub::gacui {
class VideoBlankCursor final {
	vl::presentation::windows::WindowsCursor cursor{static_cast<HCURSOR>(nullptr)};

	public:
	vl::presentation::INativeCursor *Get() { return &cursor; }
};

namespace {

using namespace vl::presentation;
using namespace vl::presentation::controls;
using namespace vl::presentation::compositions;

vl::WString ToGac(std::string const& text) {
	return vl::u8tow(vl::U8String::CopyFrom(reinterpret_cast<char8_t const *>(text.data()), static_cast<vl::vint>(text.size())));
}

bool HasFrameInputFocus(GuiWindow& window, GuiSinglelineTextBox& input) {
	for (auto *composition = window.GetGraphicsHost()->GetFocusedComposition(); composition; composition = composition->GetParent())
		if (composition == input.GetBoundsComposition())
			return true;
	return false;
}

std::string WrapSceneChangeError(std::string const& text) {
	std::string wrapped;
	wrapped.reserve(text.size());
	std::size_t column = 0;
	for (auto byte : text) {
		if (byte == '\n' || byte == '\r') {
			column = 0;
		}
		else if ((static_cast<unsigned char>(byte) & 0xc0) != 0x80) {
			if (column == 72) {
				wrapped += '\n';
				column = 0;
			}
			++column;
		}
		wrapped += byte;
	}
	return wrapped;
}

std::optional<double> ParseZoom(vl::WString const& input) {
	auto text = vl::wtoa(input);
	std::string_view number(text.Buffer(), static_cast<std::size_t>(text.Length()));
	if (!number.empty() && number.back() == '%')
		number.remove_suffix(1);
	while (!number.empty() && (number.front() == ' ' || number.front() == '\t'))
		number.remove_prefix(1);
	while (!number.empty() && (number.back() == ' ' || number.back() == '\t'))
		number.remove_suffix(1);
	if (!number.empty() && number.front() == '+')
		number.remove_prefix(1);
	double percent = 0.0;
	auto result = std::from_chars(number.data(), number.data() + number.size(), percent);
	if (result.ec != std::errc{} || result.ptr != number.data() + number.size() || !std::isfinite(percent) || percent == 0.0)
		return {};
	return std::max(.125, percent / 100.0);
}

// The picker's viewport is measured in device pixels while GacUI reports pointer
// positions in 96-dpi units, so the rectangle is compared in the pointer's space.
// Outside the image yields nothing: a click on the letterbox leaves the pick
// waiting rather than sampling a colour the user never pointed at.
std::optional<std::pair<double, double>> MapDisplayPoint(GuiGraphicsComposition& display, CompositedVideoSurfaceSnapshot const& surface, vl::vint pointer_x, vl::vint pointer_y, double target_width, double target_height) {
	auto const area = display.GetCachedClientArea();
	auto const logical_width = static_cast<double>(std::max<vl::vint>(1, area.Width()));
	auto const logical_height = static_cast<double>(std::max<vl::vint>(1, area.Height()));
	if (surface.width <= 0 || surface.height <= 0 || surface.viewport.width <= 0 || surface.viewport.height <= 0 || target_width <= 0.0 || target_height <= 0.0)
		return {};
	auto const scale_x = logical_width / surface.width;
	auto const scale_y = logical_height / surface.height;
	auto const left = static_cast<double>(surface.viewport.x) * scale_x;
	auto const top = static_cast<double>(surface.height - surface.viewport.y - surface.viewport.height) * scale_y;
	auto const width = static_cast<double>(surface.viewport.width) * scale_x;
	auto const height = static_cast<double>(surface.viewport.height) * scale_y;
	auto const x = static_cast<double>(pointer_x);
	auto const y = static_cast<double>(pointer_y);
	if (x < left || y < top || x > left + width || y > top + height)
		return {};
	return std::pair{((x - left) * target_width) / width, ((y - top) * target_height) / height};
}

}

namespace {
vl::Ptr<INativeImage> CreateFrameImage(CompositedVideoFrameImage const& frame) {
	if (frame.width <= 0 || frame.height <= 0 || frame.rgba.size() != static_cast<std::size_t>(frame.width) * frame.height * 4)
		throw std::runtime_error(_("No video frame is available for export"));
	auto const offset = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
	if (frame.rgba.size() > std::numeric_limits<DWORD>::max() - offset)
		throw std::runtime_error(_("Video snapshot is too large"));
	std::vector<unsigned char> bmp(offset + frame.rgba.size());
	BITMAPFILEHEADER file{};
	file.bfType = 0x4d42;
	file.bfSize = static_cast<DWORD>(bmp.size());
	file.bfOffBits = static_cast<DWORD>(offset);
	BITMAPINFOHEADER info{};
	info.biSize = sizeof(info);
	info.biWidth = frame.width;
	info.biHeight = -frame.height;
	info.biPlanes = 1;
	info.biBitCount = 32;
	info.biCompression = BI_RGB;
	std::memcpy(bmp.data(), &file, sizeof(file));
	std::memcpy(bmp.data() + sizeof(file), &info, sizeof(info));
	for (std::size_t i = 0; i < frame.rgba.size(); i += 4) {
		bmp[offset + i] = frame.rgba[i + 2];
		bmp[offset + i + 1] = frame.rgba[i + 1];
		bmp[offset + i + 2] = frame.rgba[i];
		bmp[offset + i + 3] = 255;
	}
	auto image = GetCurrentController()->ImageService()->CreateImageFromMemory(bmp.data(), static_cast<vl::vint>(bmp.size()));
	if (!image || image->GetFrameCount() != 1 || !image->GetFrame(0) || !windows::GetWICBitmap(image->GetFrame(0)) || image->GetFrame(0)->GetSize() != Size(frame.width, frame.height))
		throw std::runtime_error(_("Could not create video snapshot image"));
	return image;
}
}

class VideoWindow::DpiListener final : public INativeWindowListener {
	INativeWindow *native = nullptr;
	VideoWindow& video;

	public:
	DpiListener(GuiWindow& window, VideoWindow& video) : native(window.GetNativeWindow()), video(video) {
		if (!native || !native->InstallListener(this))
			throw std::runtime_error(_("Could not observe video host DPI changes"));
	}
	~DpiListener() override {
		if (native)
			native->UninstallListener(this);
	}
	void DpiChanged(bool preparing) override {
		if (!preparing)
			video.RefreshZoom();
	}
	void LostFocus() override {
		video.EndPanDrag();
		video.RunAction([this] { video.FinishVisualInteraction(); });
	}
	void Destroying() override {
		video.ClearSeekFocus();
		video.EndPanDrag();
		video.motion_track_activation.Deactivate();
		video.RunAction([this] { if (video.visual_tools) video.visual_tools->HostDestroying(); });
	}
	void Destroyed() override { native = nullptr; }
};

VideoWindow::VideoWindow(GuiWindow& window, std::shared_ptr<agi::FileDialogService> files,
						 std::function<void(std::exception_ptr)> report_error, GuiControl *container,
						 VideoSessionSourceFactory source_factory, bool compact_layout, VideoPanelView panel)
	: window(&window), container(container ? *container : window), manages_title(!container), compact_layout(compact_layout), panel(panel), files(std::move(files)), report_error(std::move(report_error)) {
	if (panel.display) {
		buttons = panel.buttons;
		tracks = panel.tracks;
		track_items = panel.track_items;
		status = panel.status;
		activity = panel.activity;
		transport_status = panel.transport_status;
		seek = panel.seek;
		display = panel.display->GetBoundsComposition();
		panel.display->SetFocusableComposition(display);
		auto const images = std::array{AEGISUB_NATIVE_BITMAP(button_play), AEGISUB_NATIVE_BITMAP(button_playline), AEGISUB_NATIVE_BITMAP(button_pause), AEGISUB_NATIVE_BITMAP(toggle_video_autoscroll), AEGISUB_NATIVE_BITMAP(toggle_video_secondary_subtitles)};
		for (std::size_t i = 0; i < images.size(); ++i)
			RegisterToolbarBitmap(*std::array<GuiControl *, 5>{panel.play, panel.play_line, panel.stop, panel.autoscroll, panel.secondary_subtitles}[i], *panel.images[i], images[i]);
		for (auto *control : std::array<GuiControl *, 10>{panel.play, panel.play_line, panel.stop, panel.autoscroll, panel.secondary_subtitles, panel.seek, panel.frame_number, panel.frame_time, panel.relative_time, panel.zoom})
			InstallTooltip(control, control->GetTooltipControl());
		auto const visual_images = std::array{AEGISUB_NATIVE_BITMAP(visual_standard), AEGISUB_NATIVE_BITMAP(visual_move), AEGISUB_NATIVE_BITMAP(visual_clip), AEGISUB_NATIVE_BITMAP(visual_rotatez), AEGISUB_NATIVE_BITMAP(visual_rotatexy), AEGISUB_NATIVE_BITMAP(visual_scale), AEGISUB_NATIVE_BITMAP(visual_move_conv_move), AEGISUB_NATIVE_BITMAP(visual_scale_x_100), AEGISUB_NATIVE_BITMAP(visual_scale_y_100), AEGISUB_NATIVE_BITMAP(visual_shear), AEGISUB_NATIVE_BITMAP(visual_vector_clip), AEGISUB_NATIVE_BITMAP(visual_measure)};
		auto const visual_text = std::array{_("Standard"), _("Drag subtitles"), _("Clip subtitles to a rectangle"), _("Rotate Z"), _("Rotate XY"), _("Scale"), _("Toggle between \\move and \\pos"), _("Normalize X scale to 100%"), _("Normalize Y scale to 100%"), _("Shear subtitles on X and Y axes"), _("Clip subtitles to a vectorial area"), _("Measure distances with temporary guides")};
		auto const visual_buttons = std::array{panel.visual_tools[0], panel.visual_tools[1], panel.visual_tools[2],
											   panel.visual_tools[3], panel.visual_tools[4], panel.visual_tools[5],
											   panel.visual_move, panel.visual_normalize[0], panel.visual_normalize[1], panel.visual_tools[6], panel.visual_tools[7], panel.visual_tools[8]};
		for (std::size_t i = 0; i < visual_images.size(); ++i) {
			RegisterToolbarBitmap(*visual_buttons[i], *panel.visual_images[i], visual_images[i]);
			panel.visual_labels[i]->SetText(ToGac(visual_text[i]));
			auto button = visual_buttons[i];
			InstallTooltip(button, button->GetTooltipControl());
			windows::SetWindowsUIAutomationLabel(button, panel.visual_labels[i]);
			Listen(button->Clicked, [this, i](GuiGraphicsComposition *, GuiEventArgs&) {
				RunAction([this, i] {
					if (i < 6)
						SetVisualTool(VideoVisualToolbarModes[i]);
					else if (i == 9)
						SetVisualTool(VideoVisualTool::Shear);
					else if (i == 10)
						SetVisualTool(VideoVisualTool::VectorClip);
					else if (i == 11)
						SetVisualTool(VideoVisualTool::Measure);
					else if (i == 6)
						ToggleVisualMove();
					else
						NormalizeVisualScale(i == 7 ? visual_tool_scale_policy::Axis::X : visual_tool_scale_policy::Axis::Y);
				});
			});
		}
		if (panel.geometry_linking) {
			RegisterToolbarBitmap(*panel.geometry_linking, *panel.geometry_linking_image, AEGISUB_NATIVE_BITMAP(toggle_audio_link));
			panel.geometry_linking_label->SetText(Tr("Geometry Linking"));
			InstallTooltip(panel.geometry_linking, panel.geometry_linking->GetTooltipControl());
			windows::SetWindowsUIAutomationLabel(panel.geometry_linking, panel.geometry_linking_label);
			Listen(panel.geometry_linking->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) {
				RunAction([this] { ToggleGeometryLinking(); });
			});
		}
		if (panel.motion_track) {
			RegisterToolbarBitmap(*panel.motion_track, *panel.motion_track_image, AEGISUB_NATIVE_BITMAP(motion_track_button));
			panel.motion_track_label->SetText(Tr("Motion Track"));
			InstallTooltip(panel.motion_track, panel.motion_track->GetTooltipControl());
			windows::SetWindowsUIAutomationLabel(panel.motion_track, panel.motion_track_label);
			Listen(panel.motion_track->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) {
				RunAction([this] { ShowMotionTrack(); });
			});
		}
		auto const vector_images = std::array{
			AEGISUB_NATIVE_BITMAP(visual_vector_clip_drag), AEGISUB_NATIVE_BITMAP(visual_vector_clip_line),
			AEGISUB_NATIVE_BITMAP(visual_vector_clip_bicubic), AEGISUB_NATIVE_BITMAP(visual_vector_clip_convert),
			AEGISUB_NATIVE_BITMAP(visual_vector_clip_insert), AEGISUB_NATIVE_BITMAP(visual_vector_clip_remove),
			AEGISUB_NATIVE_BITMAP(visual_vector_clip_freehand), AEGISUB_NATIVE_BITMAP(visual_vector_clip_freehand_smooth),
			AEGISUB_NATIVE_BITMAP(visual_vector_clip_move)};
		auto const vector_text = std::array{
			_("Drag control points"), _("Appends a line"), _("Appends a bezier bicubic curve"),
			_("Converts a segment between line and bicubic"), _("Inserts a control point"),
			_("Removes a control point"), _("Draws a freehand shape"), _("Draws a smoothed freehand shape"),
			_("Appends a move point")};
		for (std::size_t i = 0; i < vector_images.size(); ++i) {
			RegisterToolbarBitmap(*panel.visual_vector_modes[i], *panel.visual_vector_images[i], vector_images[i]);
			panel.visual_vector_labels[i]->SetText(ToGac(vector_text[i]));
			auto *button = panel.visual_vector_modes[i];
			InstallTooltip(button, button->GetTooltipControl());
			windows::SetWindowsUIAutomationLabel(button, panel.visual_vector_labels[i]);
			Listen(button->Clicked, [this, i](GuiGraphicsComposition *, GuiEventArgs&) {
				RunAction([this, i] { SetVisualVectorClipMode(static_cast<visual_vector_clip::Mode>(i)); });
			});
		}
		auto const measure_images = std::array{
			AEGISUB_NATIVE_BITMAP(visual_vector_clip_line), AEGISUB_NATIVE_BITMAP(visual_vector_clip_drag),
			AEGISUB_NATIVE_BITMAP(delete_button), AEGISUB_NATIVE_BITMAP(undo_button),
			AEGISUB_NATIVE_BITMAP(visual_scale), AEGISUB_NATIVE_BITMAP(visual_rotatexy),
			AEGISUB_NATIVE_BITMAP(visual_rotatez), AEGISUB_NATIVE_BITMAP(button_audio_commit),
			AEGISUB_NATIVE_BITMAP(delete_button)};
		auto const measure_text = std::array{
			_("Measure a line segment"), _("Draw a target quadrilateral for the active subtitle"),
			_("Remove all visual guides"), _("Initialize the target from the current subtitle geometry"),
			_("Scale text to fit the target; off matches the shape at the current font size"),
			_("Choose the best geometric fit without reducing tags. Only Fit Text and Decimal Places apply; "
			  "Fax + Frz Only, Shape Tolerance, and held edges are ignored without changing their saved values."),
			_("Allow position and scale changes, but restrict Perspective to fax and frz"),
			_("Apply Perspective tags"), _("Discard the target quadrilateral")};
		for (std::size_t i = 0; i < measure_images.size(); ++i) {
			panel.visual_measure_labels[i]->SetText(ToGac(measure_text[i]));
			auto *button = i < panel.visual_measure_modes.size() ? panel.visual_measure_modes[i] : panel.visual_measure_actions[i - panel.visual_measure_modes.size()];
			RegisterToolbarBitmap(*button, *panel.visual_measure_images[i], measure_images[i]);
			InstallTooltip(button, button->GetTooltipControl());
			windows::SetWindowsUIAutomationLabel(button, panel.visual_measure_labels[i]);
			Listen(button->Clicked, [this, i](GuiGraphicsComposition *, GuiEventArgs&) {
				RunAction([this, i] {
					if (i < this->panel.visual_measure_modes.size())
						SetMeasureMode(static_cast<MeasureMode>(i));
					else
						ExecuteMeasureAction(static_cast<MeasureAction>(i - this->panel.visual_measure_modes.size()));
				});
			});
		}
		panel.zoom->SetSelectedIndex(std::clamp<std::int64_t>(OPT_GET("Video/Default Zoom")->GetInt(), 0, 23));
		zoom_value = (panel.zoom->GetSelectedIndex() + 1) * .125;
		panel.zoom_editor->SetText(panel.zoom->GetText());
		InstallTooltip(panel.zoom_editor, panel.zoom_editor->GetTooltipControl());
	}
	else {
		struct ButtonSpec {
			VideoAction action;
			vl::WString text;
			int x;
			int width;
			bool transport = false;
		};
		for (auto const& spec : std::array{
				 ButtonSpec{.action = VideoAction::Open, .text = Tr("Open video..."), .x = 12, .width = 120},
				 ButtonSpec{.action = VideoAction::Previous, .text = Tr("Previous"), .x = 370, .width = 90},
				 ButtonSpec{.action = VideoAction::Next, .text = Tr("Next"), .x = 468, .width = 80},
				 ButtonSpec{.action = VideoAction::Close, .text = Tr("Close video"), .x = 556, .width = 100},
				 ButtonSpec{.action = VideoAction::CancelOpen, .text = Tr("Cancel open"), .x = 664, .width = 110},
				 ButtonSpec{.action = VideoAction::ChooseTrack, .text = Tr("Use track"), .x = 664, .width = 110},
				 ButtonSpec{.action = VideoAction::Play, .text = Tr("Play"), .x = 12, .width = 80, .transport = true},
				 ButtonSpec{.action = VideoAction::PlayLine, .text = Tr("Play applied line"), .x = 100, .width = 145, .transport = true},
				 ButtonSpec{.action = VideoAction::Stop, .text = Tr("Stop"), .x = 253, .width = 80, .transport = true}}) {
			auto *button = new GuiButton(theme::ThemeName::Button);
			button->SetText(spec.text);
			button->GetBoundsComposition()->SetExpectedBounds(Rect(Point(spec.x, spec.action == VideoAction::ChooseTrack ? 52 : 12), Size(spec.width, 32)));
			if (spec.transport) {
				button->GetBoundsComposition()->SetAlignmentToParent(Margin(spec.x, -1, -1, 76));
				button->GetBoundsComposition()->SetPreferredMinSize(Size(spec.width, 32));
				button->SetVisible(false);
				button->SetEnabled(false);
			}
			this->container.AddChild(button);
			buttons.at(static_cast<std::size_t>(spec.action)) = button;
		}
		// Provider overrides belong to the standalone diagnostic preview. The
		// workspace follows the shared preference, like wx's normal video box.
		if (!compact_layout) {
			auto *provider_items = new GuiTextList(theme::ThemeName::TextList);
			providers = new GuiComboBoxListControl(theme::ThemeName::ComboBox, provider_items);
			providers->GetBoundsComposition()->SetExpectedBounds(Rect(Point(140, 12), Size(222, 32)));
			this->container.AddChild(providers);
			provider_items->GetItems().Add(vl::Ptr(new list::TextItem(Tr("Auto provider"))));
			provider_names.emplace_back();
			for (auto const& provider : VideoProviderFactory::GetCatalog().providers) {
				if (provider.hidden)
					continue;
				auto label = aegisub::provider_catalog::DisplayName(provider);
				if (!provider.available)
					label = FormatTr("{} (unavailable)", label);
				provider_items->GetItems().Add(vl::Ptr(new list::TextItem(ToGac(label))));
				provider_names.push_back(provider.name);
			}
			providers->SetSelectedIndex(0);
		}
		track_items = new GuiTextList(theme::ThemeName::TextList);
		tracks = new GuiComboBoxListControl(theme::ThemeName::ComboBox, track_items);
		tracks->GetBoundsComposition()->SetExpectedBounds(Rect(Point(12, 52), Size(644, 32)));
		this->container.AddChild(tracks);
		activity = new GuiLabel(theme::ThemeName::Label);
		activity->GetBoundsComposition()->SetAlignmentToParent(Margin(12, 58, 12, -1));
		this->container.AddChild(activity);
		status = new GuiLabel(theme::ThemeName::Label);
		status->GetBoundsComposition()->SetAlignmentToParent(Margin(12, -1, 12, 12));
		this->container.AddChild(status);
		seek = new GuiScroll(theme::ThemeName::HTracker);
		seek->GetBoundsComposition()->SetAlignmentToParent(Margin(12, -1, 12, 40));
		seek->GetBoundsComposition()->SetPreferredMinSize(Size(0, 24));
		seek->SetPageSize(0);
		seek->SetSmallMove(1);
		this->container.AddChild(seek);
		transport_status = new GuiLabel(theme::ThemeName::Label);
		transport_status->GetBoundsComposition()->SetAlignmentToParent(Margin(350, -1, 12, 82));
		transport_status->SetVisible(false);
		this->container.AddChild(transport_status);
		auto *pane = new GuiCustomControl(theme::ThemeName::CustomControl);
		display = pane->GetBoundsComposition();
		display->SetAlignmentToParent(Margin(12, 92, 12, 116));
		pane->SetFocusableComposition(display);
		this->container.AddChild(pane);
	}
	slider_keyframes = std::make_unique<VideoSliderKeyframes>(*seek, this->report_error);
	surface = std::make_unique<CompositedVideoSurface>(window, *display, [this](std::exception_ptr const& error) {
		if (visual_tools)
			visual_tools->PresentationFailed();
		this->report_error(error); }, OPT_GET("Video/Renderer/Backend")->GetString());
	RefreshOverscanMask();
	overscan_connection = OPT_SUB("Video/Overscan Mask", &VideoWindow::RefreshOverscanMask, this);
	session = std::make_unique<VideoSession>(VideoSessionCallbacks{
												 .on_state_changed = [this](auto const& state) {
			auto const completed = opening && !state.opening;
			auto const opened = completed && state.last_open.opened;
			opening = state.opening;
			if (state.opening)
				opening_path = state.opening_path;
			if (config::mru && completed) {
				if (opened)
					config::mru->Add("Video", state.path);
				else if (state.last_open.status == media_open::OpenStatus::FileNotFound || state.last_open.status == media_open::OpenStatus::FileSystemError)
					config::mru->Remove("Video", opening_path);
			}
			if (completed)
				opening_path.clear();
			Refresh(state);
			if (opened && on_opened) on_opened(); },
												 .on_frame_ready = [this](VideoRenderPacket const& packet, double) {
			// Packet ownership lasts through the synchronous GL upload. Only this
			// UI-thread consumer touches graphics; the parent still owns presentation.
			auto const previous_size = surface->GetSourceDisplaySize();
			if (visual_tools) visual_tools->Present(packet); else surface->Present(packet, {});
			if (auto generation = session->Snapshot().source_generation; generation != aspect_generation) {
				EndPanDrag();
				surface->ResetContentTransform();
				surface->SetAspectRatio(0.0);
				aspect_mode = VideoAspectMode::Default;
				aspect_generation = generation;
            }
            ++accepted_frames;
			video_error.clear();
			if (previous_size != surface->GetSourceDisplaySize()) RefreshViewportSize(); },
												 .on_error = [this](std::string const& message) {
			video_error = message;
			if (visual_tools) visual_tools->PresentationFailed();
			Refresh(session->Snapshot()); },
												 .on_choice = [this](auto const& request, auto reply) { RequestChoice(request, std::move(reply)); },
												 .on_timecodes_changing = [this] { InvalidateMotionTrack(); if (visual_tools) visual_tools->SourceChanged(); if (before_timecodes_change) before_timecodes_change(); },
												 .on_scenechange_confirmation = [this](bool cache_exists, auto const& reply) { RequestSceneChangeConfirmation(cache_exists, reply); },
											 },
											 std::move(source_factory));
	repaint = std::make_unique<ResizeRepaint>(window, this->report_error);
	dpi_listener = std::make_unique<DpiListener>(window, *this);
	color_zoom = std::make_unique<VideoColorZoom>(this->report_error);
	context_menu = std::make_unique<VideoContextMenu>();
	Listen(context_menu->GetMenu()->WindowOpened, [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshVisualCursor(); });
	Listen(context_menu->GetMenu()->WindowClosed, [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshVisualCursor(); });
	auto items = context_menu->GetButtons();
	for (std::size_t index = 0; index < items.size(); ++index) {
		std::string name = ContextCommandNames[index];
		Listen(items[index]->Clicked, [this, name](GuiGraphicsComposition *, GuiEventArgs&) {
			RunAction([this, &name] {
				if (execute_context_command)
					execute_context_command(name);
				else
					ExecuteContextCommand(name);
			});
		});
	}
	if (panel.display) {
		Listen(display->CachedBoundsChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshDetachedZoom(); if (visual_tools) visual_tools->InvalidateViewport(); });
		RefreshToolbarOptions();
		toolbar_icon_size_connection = OPT_SUB("App/Toolbar Icon Size", &VideoWindow::RefreshToolbarOptions, this);
		RefreshAutoscroll();
		autoscroll_connection = OPT_SUB("Video/Subtitle Sync", &VideoWindow::RefreshAutoscroll, this);
		Listen(panel.autoscroll->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) {
			RunAction([] { OPT_SET("Video/Subtitle Sync")->SetBool(!OPT_GET("Video/Subtitle Sync")->GetBool()); });
		});
		RefreshZoom();
		scale_connection = OPT_SUB("Video/Scale with DPI", &VideoWindow::RefreshZoom, this);
		Listen(panel.zoom->SelectedIndexChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshPresetZoom(); });
		Listen(panel.zoom->TextChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) { RefreshPresetZoom(); });
		Listen(panel.zoom->AfterSubMenuOpening, [this](GuiGraphicsComposition *, GuiEventArgs&) {
			this->window->GetGraphicsHost()->SetFocus(this->panel.zoom->GetFocusableComposition());
		});
		Listen(panel.zoom_editor->GetBoundsComposition()->GetEventReceiver()->keyDown, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
			if (args.code != VKEY::KEY_RETURN || args.ctrl || args.alt || args.shift || args.osSuper)
				return;
			args.handled = true;
			RunAction([this] { CommitZoomInput(); });
		});
		Listen(panel.frame_up->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { RunAction([this] { JumpToInputFrame(1); }); });
		Listen(panel.frame_down->Clicked, [this](GuiGraphicsComposition *, GuiEventArgs&) { RunAction([this] { JumpToInputFrame(-1); }); });
		Listen(panel.frame_number->GetBoundsComposition()->GetEventReceiver()->keyDown, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
			if (args.ctrl || args.alt || args.shift || args.osSuper || !Snapshot().loaded || Snapshot().opening)
				return;
			if (args.code != VKEY::KEY_RETURN && args.code != VKEY::KEY_UP && args.code != VKEY::KEY_DOWN)
				return;
			args.handled = true;
			RunAction([this, code = args.code] { JumpToInputFrame(code == VKEY::KEY_UP ? 1 : code == VKEY::KEY_DOWN ? -1
																													: 0); });
		});
		Listen(panel.frame_number->GetBoundsComposition()->GetEventReceiver()->lostFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) {
			this->panel.frame_number->SetText(vl::itow(std::max(0, Snapshot().displayed_frame)));
		});
	}

	Listen(display->GetEventReceiver()->lostFocus, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		RunAction([this] { FinishVisualInteraction(); });
	});
	Listen(display->GetEventReceiver()->mouseEnter, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		visual_pointer_inside = true;
		if (visual_tools)
			RunAction([this] { visual_tools->Enter(); });
		RefreshVisualCursor();
	});
	Listen(display->GetEventReceiver()->mouseDown, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
		UpdateVisualPointer(Point(args.x, args.y));
		if (args.button == NativeMouseButton::Middle && !args.handled && !color_pick &&
			Snapshot().loaded && !Snapshot().opening && !IsDialogOpen() && !choice_reply) {
			FinishVisualInteraction();
			pan_drag_position = Point(args.x, args.y);
			RefreshVisualCursor();
			this->window->GetGraphicsHost()->SetFocus(display);
			args.handled = true;
			return;
		}
		if (args.button == NativeMouseButton::Right) {
			// A context menu has no meaning behind a waiting pick, and the usual way
			// out of a mode is the button that would otherwise open one.
			if (color_pick) {
				FinishColorPick({});
				args.handled = true;
			}
			else {
				RunAction([this, x = args.x, y = args.y] { ShowContextMenu(x, y); });
				args.handled = true;
			}
			return;
		}
		if (args.button != NativeMouseButton::Left)
			return;
		this->window->GetGraphicsHost()->SetFocus(display);
		// The pick reads the pressed point, not the released one: a press that
		// lands on a pixel answers with that pixel even if the finger drifts.
		if (color_pick)
			RunAction([this, x = args.x, y = args.y] { SampleColorPick(x, y); });
		else if (visual_tools)
			RunAction([this, &args] { visual_tools->Pointer(visual_edit::PointerPhase::Press, args); });
		args.handled = true;
	});
	Listen(display->GetEventReceiver()->mouseMove, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
		UpdateVisualPointer(Point(args.x, args.y));
		RefreshVisualCursor();
		if (pan_drag_position) {
			auto native = this->window->GetNativeWindow();
			if (!args.middle || !native || !native->IsCapturing() || Snapshot().opening || IsDialogOpen() || color_pick)
				EndPanDrag();
			else {
				auto delta = Point(args.x - pan_drag_position->x, args.y - pan_drag_position->y);
				pan_drag_position = Point(args.x, args.y);
				RunAction([this, delta] { surface->PanContent(delta.x, delta.y); if (visual_tools) visual_tools->InvalidateViewport(); });
				args.handled = true;
				return;
			}
		}
		// The magnifier is only ever the pick's companion: outside the armed mode the
		// pointer belongs to the transport controls and nothing is drawn.
		if (!color_pick) {
			if (visual_tools)
				RunAction([this, &args] { visual_tools->Pointer(visual_edit::PointerPhase::Move, args); });
			return;
		}
		RunAction([this, x = args.x, y = args.y] { ShowColorZoom(x, y); });
	});
	Listen(display->GetEventReceiver()->mouseUp, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
		UpdateVisualPointer(Point(args.x, args.y));
		if (args.button == NativeMouseButton::Middle)
			EndPanDrag();
		else if (args.button == NativeMouseButton::Left && !color_pick && visual_tools)
			RunAction([this, &args] { visual_tools->Pointer(visual_edit::PointerPhase::Release, args); });
	});
	Listen(display->GetEventReceiver()->mouseDoubleClick, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) {
		UpdateVisualPointer(Point(args.x, args.y));
		if (args.button == NativeMouseButton::Left && !color_pick && visual_tools)
			RunAction([this, &args] { visual_tools->Pointer(visual_edit::PointerPhase::DoubleClick, args); });
	});
	Listen(display->GetEventReceiver()->verticalWheel, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) { HandleWheel(args, false); });
	Listen(display->GetEventReceiver()->horizontalWheel, [this](GuiGraphicsComposition *, GuiMouseEventArgs& args) { HandleWheel(args, true); });
	Listen(display->GetEventReceiver()->mouseLeave, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		visual_pointer_inside = false;
		RefreshVisualCursor();
		if (auto native = this->window->GetNativeWindow(); !native || !native->IsCapturing())
			EndPanDrag();
		if (color_pick)
			color_zoom->Hide();
		else if (visual_tools)
			RunAction([this] { visual_tools->Leave(); });
	});
	Listen(display->GetEventReceiver()->keyDown, [this](GuiGraphicsComposition *, GuiKeyEventArgs& args) {
		if (args.code != VKEY::KEY_ESCAPE || args.ctrl || args.alt || args.shift || args.osSuper)
			return;
		if (!color_pick)
			return;
		// Arming took the focus precisely so this key has somewhere to be answered.
		args.handled = true;
		FinishColorPick({});
	});
	auto listen_button = [this](VideoAction action, auto callback) {
		Listen(GetButton(action)->Clicked, [this, callback](GuiGraphicsComposition *, GuiEventArgs&) { RunAction(callback); });
	};
	listen_button(VideoAction::Open, [this] { Open(); });
	listen_button(VideoAction::Previous, [this] { if (execute_context_command) execute_context_command("video/frame/prev"); else Seek(Snapshot().requested_frame - 1); });
	listen_button(VideoAction::Next, [this] { if (execute_context_command) execute_context_command("video/frame/next"); else Seek(Snapshot().requested_frame + 1); });
	listen_button(VideoAction::Close, [this] { Close(); });
	listen_button(VideoAction::CancelOpen, [this] { CancelOpen(); });
	listen_button(VideoAction::Play, [this] { FinishVisualInteraction(); if (on_play && !Snapshot().scenechange_pending && !Snapshot().motion_track_pending) on_play(); });
	listen_button(VideoAction::PlayLine, [this] { FinishVisualInteraction(); if (on_play_line && !Snapshot().scenechange_pending && !Snapshot().motion_track_pending) on_play_line(); });
	listen_button(VideoAction::Stop, [this] { if (on_stop) on_stop(); });
	listen_button(VideoAction::ChooseTrack, [this] {
		if (!choice_reply || tracks->GetSelectedIndex() < 0)
			return;
		auto reply = std::move(choice_reply);
		auto selected = static_cast<int>(tracks->GetSelectedIndex());
		DismissChoice();
		reply(selected);
	});
	Listen(seek->PositionChanged, [this](GuiGraphicsComposition *, GuiEventArgs&) {
		if (!updating_seek)
			RunAction([this] { Seek(static_cast<int>(seek->GetPosition())); });
	});
	Listen(seek->GetBoundsComposition()->GetEventReceiver()->mouseDown, [this](GuiGraphicsComposition *sender, GuiMouseEventArgs& args) {
		if (args.handled || args.button != NativeMouseButton::Left || !seek->GetVisuallyEnabled())
			return;
		// Tracker skins own thumb dragging; a track click instead seeks directly.
		for (auto *control = args.eventSource ? args.eventSource->GetRelatedControl() : nullptr;
			 control && control != seek; control = control->GetParent()) {
			if (dynamic_cast<GuiButton *>(control))
				return;
		}
		auto width = sender->GetCachedBounds().Width();
		auto maximum = seek->GetTotalSize() - seek->GetPageSize();
		if (width <= 1 || maximum <= 0)
			return;
		auto x = std::clamp<vl::vint>(args.x, 0, width - 1);
		auto position = (x * maximum + (width - 1) / 2) / (width - 1);
		args.handled = true;
		RunAction([this, position] { seek->SetPosition(position); });
	});
	DismissChoice();
	Refresh(session->Snapshot());
}

void VideoWindow::RegisterToolbarBitmap(GuiControl& button, elements::GuiImageFrameElement& image, NativeBitmapFrames const& frames) {
	auto *button_bounds = button.GetBoundsComposition();
	auto *image_bounds = dynamic_cast<GuiBoundsComposition *>(image.GetOwnerComposition());
	if (!image_bounds)
		throw std::logic_error("Video toolbar bitmap must be owned by a bounds composition");
	if (image_bounds == button.GetContainerComposition()) {
		vl::Ptr<elements::GuiImageFrameElement> retained(&image);
		image_bounds->SetOwnedElement(nullptr);
		image_bounds = new GuiBoundsComposition;
		image_bounds->SetOwnedElement(retained);
		button_bounds->AddChild(image_bounds);
	}
	else if (image_bounds->GetParent() != button_bounds) {
		image_bounds->GetParent()->RemoveChild(image_bounds);
		button_bounds->AddChild(image_bounds);
	}
	image_bounds->SetTransparentToMouse(true);
	image_bounds->SetAlignmentToParent(Margin(4, 4, 4, 4));
	image_bounds->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
	button_bounds->SetMinSizeLimitation(GuiGraphicsComposition::NoLimit);
	toolbar_bitmaps.push_back({.button = &button, .image = &image, .frames = frames});
	ApplyToolbarBitmap(button, image, frames);
}

void VideoWindow::UpdateToolbarBitmap(elements::GuiImageFrameElement& image, NativeBitmapFrames const& frames) {
	auto const entry = std::ranges::find_if(toolbar_bitmaps, [&image](auto const& bitmap) { return bitmap.image == &image; });
	if (entry == toolbar_bitmaps.end())
		throw std::logic_error("Unregistered video toolbar bitmap");
	entry->frames = frames;
	ApplyToolbarBitmap(*entry->button, image, frames);
}

void VideoWindow::RefreshToolbarOptions() {
	for (auto const& bitmap : toolbar_bitmaps)
		ApplyToolbarBitmap(*bitmap.button, *bitmap.image, bitmap.frames);
	container.GetBoundsComposition()->ForceCalculateSizeImmediately();
}

VideoWindow::~VideoWindow() {
	toolbar_icon_size_connection.Disconnect();
	ClearSeekFocus();
	motion_track_activation.Deactivate();
	RunAction([this] { FinishVisualInteraction(); });
	if (motion_track_dialog)
		motion_track_dialog->Close();
	session->Shutdown();
	motion_track_dialog.reset();
	visual_tools.reset();
	visual_pointer_inside = false;
	RefreshVisualCursor();
	scenechange_activation.Deactivate();
	scenechange_dialog.reset();
	EndPanDrag();
	overscan_connection.Disconnect();
	aspect_dialog.reset();
	dummy_dialog.reset();
	details_dialog.reset();
	jump_dialog.reset();
	context_menu->GetMenu()->Hide();
	dpi_listener.reset();
	DismissChoice();
	for (auto const& detach : disconnect)
		detach();
}

void VideoWindow::RebindWindow(GuiWindow& owner) {
	ClearSeekFocus();
	FinishVisualInteraction();
	EndPanDrag();
	aspect_dialog.reset();
	details_dialog.reset();
	context_menu->GetMenu()->Hide();
	if (window == &owner)
		return;
	visual_pointer_inside = false;
	RefreshVisualCursor();
	if (visual_tools)
		visual_tools->Leave();
	CancelJump();
	DismissChoice();
	auto next_repaint = std::make_unique<ResizeRepaint>(owner, report_error);
	auto next_dpi_listener = std::make_unique<DpiListener>(owner, *this);
	surface->RebindWindow(owner);
	repaint = std::move(next_repaint);
	dpi_listener = std::move(next_dpi_listener);
	window = &owner;
	if (motion_track_dialog && motion_track_dialog->IsOpen())
		motion_track_dialog->RebindOwner(owner);
	RefreshZoom();
}

GuiToolstripMenu *VideoWindow::GetContextMenu() const { return context_menu->GetMenu(); }
GuiMenuButton *VideoWindow::GetContextButton(std::size_t index) const { return context_menu->GetButtons().at(index); }

void VideoWindow::SetContextCommandCallbacks(std::function<bool(std::string const&)> execute, std::function<bool(std::string_view)> query) {
	execute_context_command = std::move(execute);
	query_context_command = std::move(query);
	RefreshContextCommands();
}

void VideoWindow::RefreshContextCommands() {
	auto items = context_menu->GetButtons();
	for (std::size_t index = 0; index < items.size(); ++index) {
		auto name = ContextCommandNames[index];
		items[index]->SetEnabled(query_context_command ? query_context_command(name) : ContextCommandEnabled(name));
	}
}

bool VideoWindow::ContextCommandEnabled(std::string_view name) const {
	auto const& state = Snapshot();
	return std::ranges::find(ContextCommandNames, name) != ContextCommandNames.end() &&
		   state.loaded && !state.opening && !state.scenechange_pending && state.displayed_frame >= 0 && !HasPresentationFailed();
}

bool VideoWindow::ExecuteContextCommand(std::string_view name) {
	if (std::ranges::find(ContextCommandNames, name) == ContextCommandNames.end())
		return false;
	if (!ContextCommandEnabled(name))
		return true;
	if (name == "video/frame/save")
		SaveFrame(false);
	else if (name == "video/frame/copy")
		CopyFrame(false);
	else if (name == "video/frame/save/raw")
		SaveFrame(true);
	else if (name == "video/frame/copy/raw")
		CopyFrame(true);
	else if (name == "video/copy_coordinates")
		CopyCoordinates();
	else
		ResetPan();
	return true;
}

void VideoWindow::ResetPan() {
	FinishVisualInteraction();
	EndPanDrag();
	surface->ResetContentTransform();
	if (visual_tools)
		visual_tools->InvalidateViewport();
}

void VideoWindow::EndPanDrag() {
	if (!pan_drag_position)
		return;
	pan_drag_position.reset();
	if (auto native = window->GetNativeWindow(); native && native->IsCapturing())
		native->ReleaseCapture();
	RefreshVisualCursor();
}

void VideoWindow::UpdateVisualPointer(Point point) {
	mouse_position = point;
	auto const area = display->GetCachedClientArea();
	bool const inside = point.x >= 0 && point.y >= 0 && point.x < area.Width() && point.y < area.Height();
	if (visual_pointer_inside == inside)
		return;
	visual_pointer_inside = inside;
	if (visual_tools)
		RunAction([this, inside] {
			if (inside)
				visual_tools->Enter();
			else
				visual_tools->Leave();
		});
	RefreshVisualCursor();
}

void VideoWindow::RefreshVisualCursor() {
	auto *resources = GetCurrentController()->ResourceService();
	INativeCursor *cursor = nullptr;
	if (color_pick)
		cursor = resources->GetSystemCursor(INativeCursor::Cross);
	else if (GetVisualTool() == VideoVisualTool::Cross && visual_pointer_inside && Snapshot().loaded &&
			 !Snapshot().opening && !pan_drag_position && !IsDialogOpen() && (!context_menu || !context_menu->GetMenu()->GetOpening())) {
		if (!blank_cursor)
			blank_cursor = std::make_unique<VideoBlankCursor>();
		cursor = blank_cursor->Get();
	}
	display->SetAssociatedCursor(cursor);
	if (auto native = window->GetNativeWindow())
		if (visual_pointer_inside || (blank_cursor && native->GetWindowCursor() == blank_cursor->Get()))
			native->SetWindowCursor(cursor ? cursor : resources->GetDefaultSystemCursor());
}

void VideoWindow::HandleWheel(GuiMouseEventArgs& args, bool horizontal) {
	if (args.handled || args.wheel == 0 || color_pick || !Snapshot().loaded || Snapshot().opening || IsDialogOpen() || choice_reply)
		return;
	int const steps = static_cast<int>(args.wheel / 120);
	if (!steps)
		return;
	args.handled = true;
	RunAction([this, &args, horizontal, steps] {
		FinishVisualInteraction();
		if (detached_viewport) {
			if (!SetZoom(AdvanceDetachedVideoZoomByWheel(zoom_value, steps, 24)))
				throw std::invalid_argument(_("Video zoom exceeds the current OpenGL viewport limits"));
			return;
		}
		int const action = ResolveVideoDisplayScrollAction(args.ctrl, args.shift,
														   static_cast<int>(OPT_GET("Video/Scroll Action")->GetInt()),
														   static_cast<int>(OPT_GET("Video/Ctrl Scroll Action")->GetInt()),
														   static_cast<int>(OPT_GET("Video/Shift Scroll Action")->GetInt()));
		int const direction = action == SCALE_VIDEO_REV || action == ZOOM_VIDEO_REV ? -1 : 1;
		switch (action) {
			case SCALE_VIDEO_REV:
			case SCALE_VIDEO:
				if (!SetZoom(std::max(kVideoZoomStep, zoom_value + direction * kVideoZoomStep * steps)))
					throw std::invalid_argument(_("Video zoom exceeds the current OpenGL viewport limits"));
				break;
			case ZOOM_VIDEO_REV:
			case ZOOM_VIDEO:
				surface->ZoomContent(surface->DebugSnapshot().content_transform.zoom * (1 + direction * kVideoZoomStep * steps), args.x, args.y);
				if (visual_tools)
					visual_tools->InvalidateViewport();
				break;
			case PAN_VIDEO:
			case PAN_VIDEO_SWAP: {
				double const distance = 5.0 * steps;
				double const x = horizontal ? -distance : 0.0;
				double const y = horizontal ? 0.0 : distance;
				surface->PanContent(action == PAN_VIDEO_SWAP ? y : x, action == PAN_VIDEO_SWAP ? x : y);
				if (visual_tools)
					visual_tools->InvalidateViewport();
				break;
			}
			default: break;
		}
	});
}

void VideoWindow::ShowContextMenu(vl::vint x, vl::vint y) {
	FinishVisualInteraction();
	if (!Snapshot().loaded)
		return;
	mouse_position = Point(x, y);
	RefreshContextCommands();
	auto *control = display->GetRelatedControl();
	context_menu->GetMenu()->ShowPopup(control, Point(x, y));
}

CompositedVideoFrameImage VideoWindow::CaptureFrameRgba(bool raw) {
	if (Snapshot().scenechange_pending)
		throw std::runtime_error(_("Keyframe generation is in progress"));
	if (!Snapshot().loaded)
		throw std::runtime_error(_("No video is loaded"));
	if (!raw)
		return surface->CaptureFrameRgba();
	auto frame = session->RawFrame(Snapshot().requested_frame);
	if (!frame || !frame->width || !frame->height || frame->pitch < frame->width * 4 || frame->data.size() < frame->pitch * frame->height)
		throw std::runtime_error(_("Could not decode the raw snapshot frame"));
	CompositedVideoFrameImage image;
	auto geometry = session->FrameGeometry();
	auto visible = GetSourceFrameVisibleRect(geometry.value_or(SourceFrameGeometry{}), static_cast<int>(frame->width), static_cast<int>(frame->height));
	image.width = visible.width;
	image.height = visible.height;
	image.rgba.resize(static_cast<std::size_t>(image.width) * image.height * 4);
	for (int y = 0; y < image.height; ++y) {
		auto source_y = static_cast<std::size_t>(y + visible.y);
		auto const *row = frame->data.data() + (frame->flipped ? frame->height - 1 - source_y : source_y) * frame->pitch + static_cast<std::size_t>(visible.x) * 4;
		for (int x = 0; x < image.width; ++x) {
			auto *pixel = image.rgba.data() + (static_cast<std::size_t>(y) * image.width + x) * 4;
			pixel[0] = row[x * 4 + 2];
			pixel[1] = row[x * 4 + 1];
			pixel[2] = row[x * 4];
			pixel[3] = 255;
		}
	}
	return image;
}

void VideoWindow::CopyFrame(bool raw) {
	if (!Snapshot().loaded)
		return;
	auto image = CreateFrameImage(CaptureFrameRgba(raw));
	auto writer = GetCurrentController()->ClipboardService()->WriteClipboard();
	writer->SetImage(image);
	if (!writer->Submit())
		throw std::runtime_error(_("Could not copy video snapshot to Clipboard"));
}

void VideoWindow::CopyCoordinates() {
	if (!Snapshot().loaded)
		return;
	std::string text = Vector2D().Str();
	if (mouse_position) {
		auto surface_state = surface->DebugSnapshot();
		auto const area = display->GetCachedClientArea();
		if (area.Width() <= 0 || area.Height() <= 0 || surface_state.width <= 0 || surface_state.height <= 0 || surface_state.viewport.width <= 0 || surface_state.viewport.height <= 0)
			throw std::runtime_error(_("No video viewport is available"));
		auto x = (static_cast<double>(mouse_position->x) * surface_state.width / area.Width() - surface_state.viewport.x) * script_width / surface_state.viewport.width;
		auto const top = surface_state.height - surface_state.viewport.y - surface_state.viewport.height;
		auto y = (static_cast<double>(mouse_position->y) * surface_state.height / area.Height() - top) * script_height / surface_state.viewport.height;
		text = Vector2D(static_cast<float>(x), static_cast<float>(y)).Str();
	}
	auto writer = GetCurrentController()->ClipboardService()->WriteClipboard();
	writer->SetText(ToGac(text));
	if (!writer->Submit())
		throw std::runtime_error(_("Could not copy video coordinates to Clipboard"));
}

void VideoWindow::SaveFrame(bool raw) {
	if (!Snapshot().loaded)
		return;
	auto const& state = Snapshot();
	bool dummy = agi::fs::PathToString(state.path).starts_with("?dummy");
	auto option = OPT_GET("Path/Screenshot")->GetString();
	agi::Path paths = *config::path;
	paths.SetToken("?video", dummy ? agi::fs::path{} : std::filesystem::absolute(state.path).parent_path());
	paths.SetToken("?script", script_path ? script_path() : agi::fs::path{});
	auto directory = video_snapshot_ops::UsesPathToken(option)
						 ? paths.Decode(video_snapshot_ops::ResolvePathToken(option, dummy))
						 : paths.MakeAbsolute(option, "?user/");
	if (video_snapshot_ops::UsesPathToken(agi::fs::PathToString(directory)))
		directory.clear();
	directory = video_snapshot_ops::NormalizeRootDirectory(directory, {});
	if (directory.empty()) {
		std::array<wchar_t, MAX_PATH> home{};
		if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PROFILE, nullptr, SHGFP_TYPE_CURRENT, home.data())))
			throw std::runtime_error(_("Could not resolve the snapshot home directory"));
		directory = agi::fs::path{std::wstring(home.data())};
	}
	auto base = video_snapshot_ops::BuildSnapshotBasePath(directory, state.path, dummy);
	auto proposed = video_snapshot_ops::BuildNextSnapshotPath(base, state.requested_frame, [](auto const& path) { return agi::fs::FileExists(path); });
	auto path = files->RequestSaveFile({.title = raw ? _("Save PNG snapshot (no subtitles)") : _("Save PNG snapshot"), .option_name = "", .default_filename = agi::fs::PathToString(proposed.filename()), .default_extension = ".png", .wildcard = _("PNG images (*.png)") + "|*.png", .default_path = agi::fs::PathToString(proposed.parent_path())});
	if (path.empty())
		return;
	if (path.extension().empty())
		path += ".png";
	auto image = CreateFrameImage(CaptureFrameRgba(raw));
	vl::stream::MemoryStream encoded;
	image->SaveToStream(encoded, INativeImage::Png);
	std::vector<unsigned char> bytes(static_cast<std::size_t>(encoded.Size()));
	encoded.SeekFromBegin(0);
	if (encoded.Read(bytes.data(), static_cast<vl::vint>(bytes.size())) != static_cast<vl::vint>(bytes.size()) || bytes.size() < 20 || std::memcmp(bytes.data(), "\x89PNG\r\n\x1a\n", 8) != 0 || std::memcmp(bytes.data() + bytes.size() - 12, "\0\0\0\0IEND\xae\x42\x60\x82", 12) != 0)
		throw std::runtime_error(_("Could not encode video snapshot as PNG"));
	auto verified = GetCurrentController()->ImageService()->CreateImageFromMemory(bytes.data(), static_cast<vl::vint>(bytes.size()));
	if (!verified || verified->GetFrameCount() != 1 || !verified->GetFrame(0) || !windows::GetWICBitmap(verified->GetFrame(0)) || verified->GetFrame(0)->GetSize() != image->GetFrame(0)->GetSize())
		throw std::runtime_error(_("Could not decode the encoded PNG snapshot"));
	auto *bitmap = windows::GetWICBitmap(verified->GetFrame(0));
	std::vector<unsigned char> decoded(static_cast<std::size_t>(bitmap ? image->GetFrame(0)->GetSize().x * 4 : 0) * image->GetFrame(0)->GetSize().y);
	if (!bitmap || FAILED(bitmap->CopyPixels(nullptr, static_cast<UINT>(image->GetFrame(0)->GetSize().x * 4), static_cast<UINT>(decoded.size()), decoded.data())))
		throw std::runtime_error(_("Could not decode all PNG snapshot pixels"));
	std::ofstream output(path, std::ios::binary | std::ios::trunc);
	output.write(reinterpret_cast<char const *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	output.close();
	if (!output)
		throw std::runtime_error(_("Could not save video snapshot"));
}

void VideoWindow::RunAction(std::function<void()> const& action) {
	try {
		action();
	}
	catch (...) {
		report_error(std::current_exception());
	}
}

void VideoWindow::DismissChoice() {
	auto reply = std::move(choice_reply);
	choice_dialog.reset();
	if (reply)
		reply(std::nullopt);
	tracks->SetVisible(false);
	GetButton(VideoAction::ChooseTrack)->SetVisible(false);
}

void VideoWindow::GenerateSceneChangeKeyframes(bool reuse_cache) {
	FinishVisualInteraction();
	auto const& state = Snapshot();
	if (!state.loaded || state.opening || !state.scenechange_available || state.scenechange_pending || IsDialogOpen())
		return;
	if (on_stop)
		on_stop();
	CancelColorPick();
	EndPanDrag();
	++scenechange_generation;
	scenechange_error_reported = false;
	scenechange_cancelling = false;
	scenechange_dialog.reset();
	session->GenerateSceneChangeKeyframes(reuse_cache);
}

void VideoWindow::CancelSceneChangeKeyframes() {
	if (!Snapshot().scenechange_pending || scenechange_cancelling)
		return;
	scenechange_cancelling = true;
	session->CancelSceneChangeKeyframes();
}

void VideoWindow::RequestSceneChangeConfirmation(bool cache_exists, std::function<void(bool)> const& reply) {
	auto const weak = scenechange_activation.GetLifetime();
	auto const generation = scenechange_generation;
	auto const source_generation = Snapshot().source_generation;
	auto interactions = CreateInteractionSink(*window, weak);
	auto on_error = report_error;
	scenechange_confirmation = true;
	if (on_state_changed)
		on_state_changed();
	bool accepted = false;
	try {
		accepted = interactions->Request({.title = _("Generate keyframes?"),
										  .message =
											  cache_exists
												  ? _("A cached SceneChange keyframe file already exists for this video.\n\nRegenerating it may use a lot of CPU and take a long time. Regenerate it now?")
												  : _("No cached SceneChange keyframe file was found for this video.\n\nGenerating it may use a lot of CPU and take a long time. Generate it now?"),
										  .buttons = agi::InteractionButtons::YesNo,
										  .icon = agi::InteractionIcon::Question}) == agi::InteractionResult::Yes;
	}
	catch (...) {
		auto error = std::current_exception();
		reply(false);
		if (!weak.expired()) {
			scenechange_confirmation = false;
			if (on_state_changed)
				on_state_changed();
		}
		if (on_error)
			on_error(error);
		return;
	}
	if (weak.expired()) {
		reply(false);
		return;
	}
	scenechange_confirmation = false;
	if (generation != scenechange_generation || source_generation != Snapshot().source_generation || !Snapshot().scenechange_pending)
		accepted = false;
	if (accepted) {
		try {
			scenechange_dialog = std::make_unique<SceneChangeProgressDialog>([this] { CancelSceneChangeKeyframes(); });
			scenechange_dialog->Update(Snapshot().scenechange_progress);
			scenechange_dialog->Show(*window);
		}
		catch (...) {
			auto error = std::current_exception();
			scenechange_dialog.reset();
			reply(false);
			if (on_error)
				on_error(error);
			return;
		}
	}
	reply(accepted);
	if (on_state_changed)
		on_state_changed();
}

bool VideoWindow::IsDialogOpen() const {
	return scenechange_confirmation || Snapshot().scenechange_pending || Snapshot().keypoint_pending ||
		   Snapshot().motion_track_pending || (motion_track_dialog && motion_track_dialog->IsModal()) ||
		   (aspect_dialog && aspect_dialog->IsOpen()) || IsJumpDialogOpen() ||
		   (dummy_dialog && dummy_dialog->IsOpen()) || (details_dialog && details_dialog->IsOpen());
}

std::shared_ptr<VideoFrame> VideoWindow::AlignmentPreviewFrame(int frame) {
	return session->RawFrame(frame);
}

bool VideoWindow::FindKeyPointRange(KeyPointRangeScanRequest request, VideoKeyPointScanCallback callback) {
	CancelColorPick();
	return session->FindKeyPointRange(request, std::move(callback));
}

void VideoWindow::CancelKeyPointRange() {
	session->CancelKeyPointRange();
}

void VideoWindow::RequestChoice(agi::SingleChoiceInteractionRequest const& request,
								std::function<void(std::optional<int>)> reply) {
	DismissChoice();
	if (request.choices.empty()) {
		reply(std::nullopt);
		return;
	}
	choice_reply = std::move(reply);
	choice_dialog = std::make_unique<SingleChoiceDialog>(request, [this](std::optional<int> selected) {
		auto finish = std::move(choice_reply);
		choice_dialog.reset();
		if (finish)
			finish(selected);
	});
	choice_dialog->Show(*window);
}

void VideoWindow::Refresh(VideoSessionSnapshot const& state) {
	if (!state.scenechange_pending) {
		if (scenechange_dialog)
			scenechange_dialog->Close();
		scenechange_cancelling = false;
	}
	else if (scenechange_dialog) {
		scenechange_dialog->Update(state.scenechange_progress, scenechange_cancelling);
	}
	if (!state.loaded || state.opening)
		EndPanDrag();
	RefreshVisualCursor();
	if (aspect_dialog && (!state.loaded || state.opening || state.source_generation != aspect_generation))
		aspect_dialog->Cancel();

	if (jump_dialog && (!state.loaded || state.opening || state.source_generation != jump_generation))
		CancelJump();
	// A pick belongs to the video it was armed against, so a replaced source ends
	// it rather than sampling a frame nobody pointed at.
	if (color_pick && state.source_generation != color_pick_generation)
		FinishColorPick({});
	// A waiting pick follows the frame on screen: keyboard stepping steps the
	// magnifier even while the pointer stays parked.
	RefreshColorZoomFrame();
	if (!state.opening)
		DismissChoice();
	GetButton(VideoAction::Previous)->SetEnabled(state.loaded && !state.scenechange_pending && state.requested_frame > 0);
	GetButton(VideoAction::Next)->SetEnabled(state.loaded && !state.scenechange_pending && state.requested_frame + 1 < state.frame_count);
	GetButton(VideoAction::Close)->SetEnabled(state.loaded || state.opening);
	GetButton(VideoAction::CancelOpen)->SetEnabled(state.opening);
	RefreshTransport();
	seek->SetEnabled(state.loaded && !state.scenechange_pending && state.frame_count > 1);
	updating_seek = true;
	auto reset = agi::make_scope_exit([&] { updating_seek = false; });
	seek->SetTotalSize(std::max(1, state.frame_count - 1));
	seek->SetBigMove(std::max(1, state.frame_count / 20));
	seek->SetPosition(std::max(0, state.requested_frame));
	slider_keyframes->Update(state);
	if (state.loaded) {
		if (manages_title)
			window->SetText(ToGac(FormatTr("AegisubGac Video Preview | {}", agi::fs::PathToString(state.path.filename()))));
		auto text = ToGac(FormatTr("Frame {} / {} | {} x {}", state.displayed_frame + 1, state.frame_count, state.width, state.height));
		if (!compact_layout)
			text += L" | " + ToGac(state.selected_provider) + L" / " + ToGac(state.decoder_name);
		if (state.requested_frame != state.displayed_frame)
			text += ToGac(FormatTr(" | Seeking {}", state.requested_frame + 1));
		status->SetText(text);
	}
	else {
		if (manages_title)
			window->SetText(Tr("AegisubGac Video Preview"));
		status->SetText(compact_layout ? Tr("No video") : Tr("Composited OpenGL | Select a preferred provider, then open a video"));
	}
	std::string message;
	if (state.opening) {
		message = FormatTr("Opening {}", agi::fs::PathToString(state.opening_path.filename()));
		if (state.progress.fraction)
			message += " (" + std::to_string(static_cast<int>(*state.progress.fraction * 100)) + "%)";
		if (!state.progress.message.empty())
			message += " | " + state.progress.message;
	}
	else if (state.subtitles_pending)
		message = _("Preparing subtitle preview and fonts...");
	else if (!state.subtitles_error.empty())
		message = state.subtitles_error;
	else if (!video_error.empty())
		message = video_error;
	else if (!state.last_open.error.empty())
		message = state.last_open.error;
	else if (state.last_open.status == media_open::OpenStatus::Cancelled)
		message = _("Open cancelled; previous video retained");
	else if (!state.last_open.warning.empty())
		message = state.last_open.warning;
	else if (!GeometryLinkingError().empty() && !DebugVisualInteractionPending())
		message = GeometryLinkingError();
	else if (state.loaded)
		message = compact_layout ? "" : FormatTr("Loaded {} | {}", agi::fs::PathToString(state.path.filename()), state.selected_provider);
	else
		message = compact_layout ? "" : _("Provider selection uses the shared preference/fallback policy. Seeking is asynchronous.");
	activity->SetText(ToGac(message));
	if (panel.display)
		activity->SetVisible(!message.empty() && !choice_reply);
	if (compact_layout && !panel.display) {
		activity->SetVisible(!message.empty());
		display->SetAlignmentToParent(Margin(8, choice_reply ? 42 : message.empty() ? 8
																					: 38,
											 8, 114));
	}
	RefreshTimeFields();
	RefreshMotionTrack();
	RefreshVisualToolState();
	updating_seek = false;
	reset.release();
	auto error = !state.scenechange_pending && !scenechange_error_reported ? state.scenechange_error : std::string{};
	if (!error.empty())
		scenechange_error_reported = true;
	auto const weak = scenechange_activation.GetLifetime();
	auto const changed = on_state_changed;
	auto notifications = error.empty() ? std::shared_ptr<agi::NotificationSink>{} : CreateNotificationSink(*window, weak);
	if (changed)
		changed();
	if (!error.empty()) {
		notifications->ShowError(_("Error generating keyframes"), WrapSceneChangeError(error));
		if (changed)
			agi::ui::MainAsyncIfAlive(weak, changed);
	}
}

void VideoWindow::Open() {
	agi::OpenFileDialogRequest request;
	request.title = _("Open video");
	request.option_name = "Path/Last/Video";
	request.wildcard = _("Video files") + "|*.mkv;*.mp4;*.avi;*.mov;*.webm;*.m2ts;*.ts;*.y4m|" + _("All files") + "|*.*";
	auto path = files->RequestOpenFile(request);
	if (path.empty())
		return;
	auto preferred_provider = OPT_GET("Video/Provider")->GetString();
	if (providers) {
		auto index = providers->GetSelectedIndex();
		preferred_provider = index < 0 ? std::string{} : provider_names.at(static_cast<std::size_t>(index));
	}
	Open(std::move(path), std::move(preferred_provider));
}

void VideoWindow::Open(agi::fs::path path, std::string preferred_provider) {
	FinishVisualInteraction();
	InvalidateMotionTrack();
	++scenechange_generation;
	if (scenechange_dialog)
		scenechange_dialog->Close();
	details_dialog.reset();
	// A second source replaces the image a waiting pick was aimed at.
	CancelJump();
	CancelColorPick();
	if (before_source_change)
		before_source_change();
	video_error.clear();
	DismissChoice();
	session->Open(std::move(path), std::move(preferred_provider));
}

void VideoWindow::Close() {
	ClearSeekFocus();
	InvalidateMotionTrack();
	if (visual_tools)
		visual_tools->SourceChanged(true);
	++scenechange_generation;
	if (scenechange_dialog)
		scenechange_dialog->Close();
	EndPanDrag();
	details_dialog.reset();
	CancelJump();
	context_menu->GetMenu()->Hide();
	// A pick waits for a frame that is about to stop existing.
	CancelColorPick();
	if (before_source_change)
		before_source_change();
	DismissChoice();
	video_error.clear();
	session->Close();
	surface->Clear();
	RefreshViewportSize();
}

void VideoWindow::CancelOpen() {
	details_dialog.reset();
	DismissChoice();
	session->CancelOpen();
}

std::optional<VideoSessionDetails> VideoWindow::Details() const { return session->Details(); }

void VideoWindow::ShowDetails(GuiWindow& owner) {
	if (details_dialog && details_dialog->IsOpen())
		return;
	auto details = session->Details();
	if (!details)
		return;
	details_dialog = std::make_unique<VideoDetailsDialog>(Snapshot(), *details);
	details_dialog->Show(owner);
}

bool VideoWindow::IsJumpDialogOpen() const { return jump_dialog && jump_dialog->IsOpen(); }

void VideoWindow::CancelJump() {
	if (jump_dialog)
		jump_dialog->Cancel();
}

void VideoWindow::ShowJumpTo(GuiWindow& owner) {
	auto const& state = Snapshot();
	if (!state.loaded || state.opening || state.scenechange_pending || !state.summary.timecodes.IsLoaded() || IsJumpDialogOpen())
		return;
	CancelColorPick();
	jump_generation = state.source_generation;
	jump_dialog = std::make_unique<VideoJumpDialog>(state.frame_count, state.requested_frame, state.summary.timecodes, [this, generation = jump_generation](std::optional<int> frame) {
		jump_dialog.reset();
		RunAction([this, generation, frame] {
			auto const& state = Snapshot();
			if (state.loaded && !state.opening && state.source_generation == generation) {
				if (frame)
					Seek(*frame);
				seek->SetFocused();
			}
			if (on_state_changed)
				on_state_changed();
		});
	});
	jump_dialog->Show(owner);
	if (on_state_changed)
		on_state_changed();
}

void VideoWindow::Seek(int frame) {
	FinishVisualInteraction();
	if (Snapshot().scenechange_pending || Snapshot().motion_track_pending)
		return;
	video_error.clear();
	if (on_seek)
		on_seek(frame);
	else
		session->Seek(frame);
}

void VideoWindow::SeekForPlayback(int frame) {
	FinishVisualInteraction();
	if (Snapshot().scenechange_pending || Snapshot().motion_track_pending)
		return;
	video_error.clear();
	session->Seek(frame);
}

void VideoWindow::RequestPlaybackFrame(int frame) {
	if (!Snapshot().scenechange_pending && !Snapshot().motion_track_pending)
		session->RequestPlaybackFrame(frame);
}
void VideoWindow::CancelPlaybackFrames() { session->CancelPlaybackFrames(); }

VideoSessionSnapshot const& VideoWindow::Snapshot() const { return session->Snapshot(); }
VideoSliderKeyframesSnapshot const& VideoWindow::DebugSliderKeyframesSnapshot() const { return slider_keyframes->Snapshot(); }

void VideoWindow::SeekTime(int milliseconds) {
	if (Snapshot().loaded)
		Seek(Snapshot().summary.timecodes.FrameAtTime(milliseconds, agi::vfr::START));
}

void VideoWindow::JumpToLineBoundary(agi::vfr::Time mode) {
	if (!Snapshot().loaded || Snapshot().opening)
		return;
	auto const range = active_line_range ? active_line_range() : std::nullopt;
	auto const target = video_navigation_ops::PlanLineBoundaryJump(
		range ? std::optional<int>(mode == agi::vfr::END ? range->second : range->first) : std::nullopt, mode);
	if (target.kind == video_navigation_ops::JumpTargetKind::Time)
		Seek(Snapshot().summary.timecodes.FrameAtTime(target.value, target.time_mode));
}

void VideoWindow::SetSubtitles(AssFile const *file) {
	if (visual_tools)
		visual_tools->SourceChanged();
	if (file)
		file->GetResolution(ScriptResolutionType::PlayRes, script_width, script_height);
	if (before_source_change)
		before_source_change();
	session->SetSubtitles(file);
}

void VideoWindow::BindVisualTools(SubtitleDocument& document) {
	FinishVisualInteraction();
	if (motion_track_dialog) {
		motion_track_dialog->Close();
		motion_track_dialog.reset();
		motion_track_activation.Deactivate();
	}
	visual_tools = std::make_unique<VideoVisualTools>(*this, document);
	InitializeMotionTrack(document);
	RefreshVisualToolState();
}

void VideoWindow::SetVisualEditCallbacks(std::function<bool()> allowed, std::function<void(bool)> applied) {
	FinishVisualInteraction();
	visual_edit_allowed = std::move(allowed);
	visual_edit_applied = std::move(applied);
	RefreshVisualToolState();
}

void VideoWindow::RefreshVisualToolState() {
	if (visual_tools)
		visual_tools->RefreshToolbar();
}
bool VideoWindow::CanSetVisualTool() const {
	auto const& state = Snapshot();
	return visual_tools && state.loaded && !state.opening && !state.scenechange_pending && !state.keypoint_pending && !state.motion_track_pending &&
		   !HasPresentationFailed() && window->GetOpening() && window->GetEnabled() && display->GetEventuallyVisible();
}
void VideoWindow::SetVisualTool(VideoVisualTool tool) {
	if (visual_tools)
		visual_tools->SetMode(tool);
}

VideoVisualTool VideoWindow::GetVisualTool() const {
	return visual_tools ? visual_tools->GetMode() : VideoVisualTool::None;
}

void VideoWindow::ToggleVisualMove() {
	if (visual_tools)
		visual_tools->ToggleMove();
}

bool VideoWindow::CanToggleGeometryLinking() const {
	return visual_tools && !color_pick && !pan_drag_position && visual_tools->CanToggleGeometryLinking();
}

void VideoWindow::ToggleGeometryLinking() {
	if (CanToggleGeometryLinking())
		visual_tools->ToggleGeometryLinking();
}

bool VideoWindow::GeometryLinkingEnabled() const {
	return visual_tools && visual_tools->GeometryLinkingEnabled();
}

std::string_view VideoWindow::GeometryLinkingError() const {
	return visual_tools ? visual_tools->GeometryLinkingError() : std::string_view{};
}

char const *VideoWindow::VisualToolKeyboardContext() const {
	switch (GetVisualTool()) {
		case VideoVisualTool::RotateZ: return "Visual Rotate Z";
		case VideoVisualTool::RotateXY: return "Visual Rotate XY";
		case VideoVisualTool::Scale: return "Visual Scale";
		case VideoVisualTool::Shear: return "Visual Shear";
		case VideoVisualTool::VectorClip: return "Visual Vector Clip";
		case VideoVisualTool::Measure: return GetMeasureMode() == MeasureMode::PerspectiveQuad ? "Visual Measure" : "Video";
		default: return "Video";
	}
}

bool VideoWindow::CanNudgeVisualTool() const {
	return visual_tools && !color_pick && !pan_drag_position && visual_tools->CanNudge();
}

void VideoWindow::NudgeVisualTool(Vector2D direction, bool large) {
	if (visual_tools && !color_pick && !pan_drag_position)
		visual_tools->Nudge(direction, large);
}

bool VideoWindow::CanNormalizeVisualScale(visual_tool_scale_policy::Axis axis) const {
	return visual_tools && !color_pick && !pan_drag_position && visual_tools->CanNormalizeScale(axis);
}

void VideoWindow::NormalizeVisualScale(visual_tool_scale_policy::Axis axis) {
	if (visual_tools && !color_pick && !pan_drag_position)
		visual_tools->NormalizeScale(axis);
}

bool VideoWindow::CanResetVisualShear(visual_shear::Axis axis) const {
	return visual_tools && !color_pick && !pan_drag_position && visual_tools->CanResetShear(axis);
}

void VideoWindow::ResetVisualShear(visual_shear::Axis axis) {
	if (visual_tools && !color_pick && !pan_drag_position)
		visual_tools->ResetShear(axis);
}

bool VideoWindow::CanSetVisualVectorClipMode(visual_vector_clip::Mode mode) const {
	return visual_tools && !color_pick && !pan_drag_position && visual_tools->CanSetVectorClipMode(mode);
}

void VideoWindow::SetVisualVectorClipMode(visual_vector_clip::Mode mode) {
	if (visual_tools && !color_pick && !pan_drag_position)
		visual_tools->SetVectorClipMode(mode);
}

visual_vector_clip::Mode VideoWindow::GetVisualVectorClipMode() const {
	return visual_tools ? visual_tools->GetVectorClipMode() : visual_vector_clip::Mode::Drag;
}

bool VideoWindow::CanSetMeasureMode(MeasureMode mode) const {
	return visual_tools && !color_pick && !pan_drag_position && visual_tools->CanSetMeasureMode(mode);
}

void VideoWindow::SetMeasureMode(MeasureMode mode) {
	if (visual_tools && !color_pick && !pan_drag_position)
		visual_tools->SetMeasureMode(mode);
}

MeasureMode VideoWindow::GetMeasureMode() const {
	return visual_tools ? visual_tools->GetMeasureMode() : MeasureMode::Segment;
}

bool VideoWindow::CanMeasureAction(MeasureAction action) const {
	return visual_tools && !color_pick && !pan_drag_position && visual_tools->CanMeasureAction(action);
}

void VideoWindow::ExecuteMeasureAction(MeasureAction action) {
	if (visual_tools && !color_pick && !pan_drag_position)
		visual_tools->ExecuteMeasureAction(action);
}

bool VideoWindow::MeasureActionChecked(MeasureAction action) const {
	return visual_tools && visual_tools->MeasureActionChecked(action);
}

VideoMeasureSnapshot VideoWindow::MeasureSnapshot() const {
	return visual_tools ? visual_tools->MeasureSnapshot() : VideoMeasureSnapshot{};
}

VisualGuideSnapshot VideoWindow::GuideSnapshot() const {
	return visual_tools ? visual_tools->GuideSnapshot() : VisualGuideSnapshot{};
}

bool VideoWindow::CancelMeasureInteraction() {
	return visual_tools && !color_pick && !pan_drag_position && visual_tools->CancelMeasureInteraction();
}

bool VideoWindow::HandleMeasureKey(NativeWindowKeyInfo const& info) {
	if (!window || window->GetGraphicsHost()->GetFocusedComposition() != display ||
		info.ctrl || info.alt || info.shift || info.osSuper || IsDialogOpen() ||
		GetVisualTool() != VideoVisualTool::Measure || color_pick || pan_drag_position)
		return false;
	if (info.code == VKEY::KEY_ESCAPE)
		return CancelMeasureInteraction();
	if (info.code == VKEY::KEY_DELETE && CanMeasureAction(MeasureAction::DeleteGuide)) {
		if (!info.autoRepeatKeyDown)
			ExecuteMeasureAction(MeasureAction::DeleteGuide);
		return true;
	}
	return false;
}

void VideoWindow::FinishVisualInteraction() {
	if (visual_tools)
		visual_tools->Finish();
}

bool VideoWindow::IsVisualSelectionUpdate() const {
	return visual_tools && visual_tools->IsSelectionUpdate();
}
bool VideoWindow::DebugVisualInteractionPending() const {
	return visual_tools && visual_tools->IsPresentationPending();
}

VideoVisualInteractionSnapshot VideoWindow::DebugVisualInteractionSnapshot() const noexcept {
	return visual_tools ? visual_tools->DebugInteractionSnapshot() : VideoVisualInteractionSnapshot{};
}

bool VideoWindow::BeginColorPick(VideoColorPickCallback on_result) {
	FinishVisualInteraction();
	EndPanDrag();
	auto const& state = Snapshot();
	auto const surface = DebugSurfaceSnapshot();
	// A pick needs more than a loaded video: the frame the user can see has to be
	// the frame that gets read, and the letterbox it was drawn in has to be known.
	if (!on_result || !state.loaded || state.opening || state.scenechange_pending || state.displayed_frame < 0 || !session->FrameGeometry() ||
		surface.frame_number != state.displayed_frame)
		return false;
	// Replacing a waiting pick ends the old one as cancelled, so its owner can hand
	// back whatever focus and cursor the armed mode took.
	FinishColorPick({});
	color_pick = std::move(on_result);
	color_pick_generation = state.source_generation;
	RefreshVisualCursor();
	// The escape hatch belongs to the pane, so the pane keeps the keyboard.
	this->window->GetGraphicsHost()->SetFocus(display);
	// Read the magnifier's cache now rather than under the first mouse move, so the
	// grid is on screen as soon as the pointer reaches the video.
	RefreshColorZoomFrame();
	return true;
}

void VideoWindow::CancelColorPick() {
	FinishColorPick({});
}

void VideoWindow::FinishColorPick(VideoColorPickResult const& result) {
	if (!color_pick)
		return;
	auto callback = std::move(color_pick);
	RefreshVisualCursor();
	color_zoom->Hide();
	color_zoom_target.reset();
	color_zoom_frame.reset();
	color_zoom_frame_number = -1;
	color_zoom_read_attempt = -1;
	callback(result);
}

void VideoWindow::RefreshColorZoomFrame() {
	if (!color_pick)
		return;
	auto const& state = Snapshot();
	if (!state.loaded || state.scenechange_pending || state.displayed_frame < 0)
		return;
	// A playing video is not worth a synchronous readback per presented frame: the
	// grid stays on the frame it holds and the badge says it is frozen.
	if (playback_active) {
		if (color_zoom_target)
			color_zoom->ShowAt(*color_zoom_target, true);
		return;
	}
	if (state.displayed_frame == color_zoom_frame_number || color_zoom_read_attempt == state.displayed_frame)
		return;
	color_zoom_read_attempt = state.displayed_frame;
	std::shared_ptr<VideoFrame> frame;
	try {
		frame = session->RawFrame(state.displayed_frame);
	}
	// A frame that cannot be read back leaves the pick armed and answering clicks,
	// where the failure is worth reporting; a magnifier that cannot be drawn is not.
	catch (agi::Exception const&) {
	}
	catch (std::exception const&) {
	}
	if (!frame || frame->data.empty()) {
		color_zoom->Hide();
		return;
	}
	color_zoom_frame = std::move(frame);
	color_zoom_frame_number = state.displayed_frame;
	color_zoom->SetFrame(color_zoom_frame);
	if (color_zoom_target)
		color_zoom->ShowAt(*color_zoom_target, false);
}

void VideoWindow::ShowColorZoom(vl::vint x, vl::vint y) {
	auto const& state = Snapshot();
	auto const geometry = session->FrameGeometry();
	auto const point = MapDisplayPoint(*display, DebugSurfaceSnapshot(), x, y, state.width, state.height);
	if (!geometry || !point) {
		color_zoom->Hide();
		return;
	}
	auto const storage = color_pick::MapDisplayPointToStorage(*geometry, point->first, point->second);
	if (storage.first < 0 || storage.second < 0) {
		color_zoom->Hide();
		return;
	}
	if (!color_zoom_frame) {
		RefreshColorZoomFrame();
		if (!color_zoom_frame)
			return;
	}
	auto const pixel_x = std::clamp(storage.first, 0, static_cast<int>(color_zoom_frame->width) - 1);
	auto const pixel_y = std::clamp(storage.second, 0, static_cast<int>(color_zoom_frame->height) - 1);
	auto *native = window->GetNativeWindow();
	if (!native)
		return;
	// The magnifier floats in screen space beside the pointer, in the same device
	// pixels the native window is placed with.
	auto const client = display->GetGlobalBounds().LeftTop();
	auto const device = native->Convert(Point(client.x + x, client.y + y));
	auto const origin = native->GetClientBoundsInScreen().LeftTop();
	color_zoom_target = VideoColorZoomTarget{
		.x = pixel_x,
		.y = pixel_y,
		.screen_x = static_cast<int>(origin.x.value + device.x.value),
		.screen_y = static_cast<int>(origin.y.value + device.y.value),
	};
	color_zoom->ShowAt(*color_zoom_target, playback_active);
}

void VideoWindow::SampleColorPick(vl::vint x, vl::vint y) {
	auto const& state = Snapshot();
	auto const geometry = session->FrameGeometry();
	auto const point = MapDisplayPoint(*display, DebugSurfaceSnapshot(), x, y, state.width, state.height);
	if (!geometry || !point) {
		FinishColorPick({.message = _("Could not sample a colour at the clicked point.")});
		return;
	}
	// The clicked point names the provider's displayed image; a raw frame still
	// carries any clean-aperture margin around it.
	auto const storage = color_pick::MapDisplayPointToStorage(*geometry, point->first, point->second);
	if (storage.first < 0 || storage.second < 0) {
		FinishColorPick({.message = _("Could not sample a colour at the clicked point.")});
		return;
	}
	std::shared_ptr<VideoFrame> frame;
	try {
		frame = session->RawFrame(state.displayed_frame);
	}
	// agi::Exception deliberately does not derive from std::exception; uncaught, an
	// ordinary decode failure would reach the application handler as a crash.
	catch (agi::Exception const& error) {
		FinishColorPick({.message = FormatTr("Could not read the video frame for color picking: {}", error.GetMessage())});
		return;
	}
	catch (std::exception const& error) {
		FinishColorPick({.message = FormatTr("Could not read the video frame for color picking: {}", error.what())});
		return;
	}
	if (!frame || frame->data.empty()) {
		FinishColorPick({.message = _("Could not read the video frame for color picking.")});
		return;
	}
	auto const pixel_x = std::clamp(storage.first, 0, static_cast<int>(frame->width) - 1);
	auto const pixel_y = std::clamp(storage.second, 0, static_cast<int>(frame->height) - 1);
	auto const picked = color_pick::PickColor(*frame, pixel_x, pixel_y, {});
	if (!picked.pixels) {
		FinishColorPick({.message = _("Could not sample a colour at the clicked point.")});
		return;
	}
	VideoColorPickResult result;
	result.sample = VideoColorSample{
		.color = agi::Color{picked.color.r, picked.color.g, picked.color.b, 0},
		.frame = state.displayed_frame,
		.x = pixel_x,
		.y = pixel_y,
		.pixels = picked.pixels,
		.region_width = picked.bbox_w,
		.region_height = picked.bbox_h,
		.confidence = picked.confidence,
		.edge_snapped = picked.edge_snapped,
		.fallback = picked.fallback,
		.capped = picked.capped,
	};
	FinishColorPick(result);
}

void VideoWindow::RefreshAutoscroll() {
	panel.autoscroll->SetSelected(OPT_GET("Video/Subtitle Sync")->GetBool());
}

void VideoWindow::RefreshZoom() {
	FinishVisualInteraction();
	RunAction([this] {
		surface->SetZoom(zoom_value, OPT_GET("Video/Scale with DPI")->GetBool());
		RefreshViewportSize();
	});
}

void VideoWindow::RefreshOverscanMask() {
	surface->SetOverscanMask(OPT_GET("Video/Overscan Mask")->GetBool());
}

void VideoWindow::RefreshPresetZoom() {
	if (updating_zoom)
		return;
	if (auto value = ParseZoom(panel.zoom->GetText()))
		SetZoom(*value);
}

void VideoWindow::CommitZoomInput() {
	if (auto value = ParseZoom(panel.zoom_editor->GetText()))
		SetZoom(*value);
}

bool VideoWindow::SetZoom(double zoom) {
	FinishVisualInteraction();
	if (!Snapshot().loaded || Snapshot().opening || !std::isfinite(zoom) || zoom <= 0.0 ||
		!surface->TrySetZoom(zoom, OPT_GET("Video/Scale with DPI")->GetBool()))
		return false;
	zoom_value = zoom;
	RefreshZoomText();
	RefreshViewportSize();
	if (on_state_changed)
		on_state_changed();
	return true;
}

double VideoWindow::GetHostScale() const {
	auto native = window->GetNativeWindow();
	return native ? static_cast<double>(native->Convert(Size(9600, 9600)).y.value) / 9600.0 : 1.0;
}

Size VideoWindow::GetRequestedViewportSize() const {
	auto const [width, height] = surface->GetSourceDisplaySize();
	if (width <= 0.0 || height <= 0.0)
		return {};
	auto const host_scale = GetHostScale();
	auto const scale = OPT_GET("Video/Scale with DPI")->GetBool() ? host_scale : 1.0;
	return Size(static_cast<vl::vint>(std::ceil(std::max(1.0, std::round(width * zoom_value * scale)) / host_scale)),
				static_cast<vl::vint>(std::ceil(std::max(1.0, std::round(height * zoom_value * scale)) / host_scale)));
}

void VideoWindow::RefreshZoomText() {
	if (panel.zoom) {
		updating_zoom = true;
		auto reset = agi::make_scope_exit([this] { updating_zoom = false; });
		auto const preset = zoom_value / .125;
		panel.zoom->SetSelectedIndex(zoom_value <= 3.0 && preset == std::floor(preset) ? static_cast<vl::vint>(preset) - 1 : -1);
		auto text = ToGac(std::format("{:.6g}%", zoom_value * 100.0));
		panel.zoom->SetText(text);
		panel.zoom_editor->SetText(text);
	}
}

void VideoWindow::RefreshViewportSize() {
	if (visual_tools)
		visual_tools->InvalidateViewport();
	RefreshCanvasSize();
	if (on_viewport_size_changed)
		on_viewport_size_changed();
	RefreshDetachedZoom();
}

VideoScrollContainer::VideoScrollContainer() : GuiScrollContainer(theme::ThemeName::ScrollView) {
	auto element = std::unique_ptr<GuiCustomControl, decltype(&SafeDeleteControl)>(new GuiCustomControl(theme::ThemeName::CustomControl), SafeDeleteControl);
	element->GetBoundsComposition()->SetAlignmentToParent(Margin(0, 0, 0, 0));
	if (!AddChild(element.get()))
		throw vl::Error(L"Video canvas must belong to its scrolling container.");
	canvas = element.release();
	SetHorizontalAlwaysVisible(false);
	SetVerticalAlwaysVisible(false);
}

Size VideoScrollContainer::QueryFullSize() {
	return canvas_minimum;
}

void VideoScrollContainer::UpdateView(Rect view_bounds) {
	GetContainerComposition()->SetPreferredMinSize(Size(std::max(canvas_minimum.x, view_bounds.Width()),
														std::max(canvas_minimum.y, view_bounds.Height())));
	GuiScrollContainer::UpdateView(view_bounds);
}

void VideoScrollContainer::SetCanvasMinimum(Size size) {
	if (size.x < 0 || size.y < 0)
		throw vl::Error(L"Video canvas minimum must be nonnegative.");
	if (canvas_minimum == size)
		return;
	canvas_minimum = size;
	CalculateView();
}

void VideoWindow::RefreshCanvasSize() {
	if (!panel.image_scroll)
		return;
	if (detached_viewport) {
		display->SetPreferredMinSize(Size());
		panel.image_scroll->SetCanvasMinimum(Size());
		return;
	}
	auto size = GetRequestedViewportSize();
	if (size.x > 0 && size.y > 0) {
		++size.x;
		++size.y;
	}
	display->SetPreferredMinSize(size);
	panel.image_scroll->SetCanvasMinimum(size);
}

void VideoWindow::RefreshDetachedZoom() {
	if (!detached_viewport)
		return;
	auto const [width, height] = surface->GetSourceDisplaySize();
	auto native = window->GetNativeWindow();
	if (width <= 0.0 || height <= 0.0 || !native)
		return;
	auto const bounds = display->GetGlobalBounds();
	auto const top_left = native->Convert(bounds.LeftTop());
	auto const bottom_right = native->Convert(bounds.RightBottom());
	auto const physical_width = bottom_right.x.value - top_left.x.value;
	auto const physical_height = bottom_right.y.value - top_left.y.value;
	if (physical_width <= 0 || physical_height <= 0)
		return;
	auto const aspect = width / height;
	auto const viewport_height = std::min(physical_height, static_cast<vl::vint>(std::max(1.0, std::round(physical_width / aspect))));
	auto const dpi = OPT_GET("Video/Scale with DPI")->GetBool() ? GetHostScale() : 1.0;
	zoom_value = viewport_height / (height * dpi);
	RefreshZoomText();
}

void VideoWindow::SetDetachedViewport(bool detached) {
	FinishVisualInteraction();
	EndPanDrag();
	if (detached_viewport == detached)
		return;
	if (detached)
		docked_zoom = zoom_value;
	else
		zoom_value = docked_zoom;
	detached_viewport = detached;
	if (panel.image_scroll) {
		panel.image_scroll->SetExtendToFullWidth(detached);
		panel.image_scroll->SetExtendToFullHeight(detached);
	}
	surface->SetFitViewport(detached);
	if (detached)
		zoom_value = docked_zoom;
	RefreshZoomText();
	RefreshZoom();
}

void VideoWindow::SetViewportSizeChangedCallback(std::function<void()> callback) {
	on_viewport_size_changed = std::move(callback);
}

void VideoWindow::JumpToInputFrame(int step) {
	auto const& state = Snapshot();
	if (!state.loaded || state.opening)
		return;
	int frame = state.requested_frame;
	if (step == 0 || playback_active || HasFrameInputFocus(*window, *panel.frame_number)) {
		auto text = vl::wtoa(panel.frame_number->GetText());
		auto result = std::from_chars(text.Buffer(), text.Buffer() + text.Length(), frame);
		if (result.ec != std::errc{} || result.ptr != text.Buffer() + text.Length())
			frame = std::max(0, state.displayed_frame);
	}
	frame = std::clamp(frame, 0, state.frame_count - 1);
	if (step > 0 && frame + 1 < state.frame_count)
		++frame;
	if (step < 0 && frame > 0)
		--frame;
	panel.frame_number->SetText(vl::itow(frame));
	if (on_stop)
		on_stop();
	Seek(frame);
}

void VideoWindow::SetActiveLineRangeCallback(std::function<std::optional<std::pair<int, int>>()> callback) {
	active_line_range = std::move(callback);
	RefreshTimeFields();
}

bool VideoWindow::CanToggleSeekFocus() const {
	auto const& state = Snapshot();
	return state.loaded && !state.opening && !state.scenechange_pending && !state.keypoint_pending && !IsDialogOpen() &&
		   !HasPresentationFailed() && window->GetOpening() && window->GetEnabled() && seek->GetVisuallyEnabled() &&
		   seek->GetFocusableComposition()->GetEventuallyVisible();
}

void VideoWindow::ClearSeekFocus() {
	previous_seek_focus = nullptr;
	previous_seek_focus_lifetime = nullptr;
	previous_seek_focus_host = nullptr;
}

void VideoWindow::ToggleSeekFocus(GuiWindow& workspace) {
	if (!CanToggleSeekFocus())
		return;
	auto *current_host = window != &workspace && window->GetFocused() ? window : &workspace;
	auto *focused = current_host->GetGraphicsHost()->GetFocusedComposition();
	bool on_slider = false;
	for (auto *composition = focused; composition; composition = composition->GetParent())
		if (composition == seek->GetBoundsComposition())
			on_slider = true;
	if (on_slider) {
		auto *previous = previous_seek_focus;
		auto lifetime = previous_seek_focus_lifetime;
		auto *expected_host = previous_seek_focus_host;
		ClearSeekFocus();
		if (!lifetime || lifetime->IsDisposed())
			return;
		auto *host = previous->GetRelatedControlHost();
		auto *composition = previous->GetFocusableComposition();
		if (host != expected_host || (host != &workspace && host != window) || !host->GetOpening() || !host->GetEnabled() ||
			!previous->GetVisuallyEnabled() || !composition || !composition->GetEventuallyVisible())
			return;
		host->SetFocused();
		previous->SetFocused();
		return;
	}
	ClearSeekFocus();
	if (auto *control = focused ? focused->GetRelatedControl() : nullptr) {
		if (control->GetFocusableComposition()) {
			previous_seek_focus = control;
			previous_seek_focus_lifetime = control->GetDisposedFlag();
			previous_seek_focus_host = current_host;
		}
	}
	window->SetFocused();
	seek->SetFocused();
}
void VideoWindow::RefreshTimeFields() {
	if (!panel.display)
		return;
	auto const& state = Snapshot();
	panel.frame_number->SetEnabled(state.loaded && !state.opening && !state.scenechange_pending);
	panel.frame_up->SetEnabled(state.loaded && !state.opening && !state.scenechange_pending);
	panel.frame_down->SetEnabled(state.loaded && !state.opening && !state.scenechange_pending);
	panel.zoom->SetEnabled(state.loaded && !state.opening && !state.scenechange_pending);
	panel.frame_time->SetEnabled(state.loaded);
	panel.relative_time->SetEnabled(state.loaded);
	if (!HasFrameInputFocus(*window, *panel.frame_number) || panel.frame_number->GetText() == vl::itow(std::max(0, last_displayed_frame)))
		panel.frame_number->SetText(vl::itow(std::max(0, state.displayed_frame)));
	last_displayed_frame = state.displayed_frame;
	if (!state.loaded || state.displayed_frame < 0) {
		panel.frame_time->SetText(L"");
		panel.relative_time->SetText(L"");
		return;
	}
	auto time = state.summary.timecodes.TimeAtFrame(state.displayed_frame, agi::vfr::EXACT);
	panel.frame_time->SetText(ToGac(agi::Time(time).GetAssFormatted(true)));
	auto model = panel.frame_time->GetDocument();
	auto style = vl::Ptr(new DocumentStyleProperties);
	auto const marker = DarkPalette().video_keyframe;
	bool const keyframe = state.displayed_frame < state.frame_count &&
						  std::ranges::find(state.summary.keyframes, state.displayed_frame) != state.summary.keyframes.end();
	style->color = keyframe ? Color(static_cast<unsigned char>(marker.r * 255), static_cast<unsigned char>(marker.g * 255), static_cast<unsigned char>(marker.b * 255))
							: model->GetStyle(DocumentModel::DefaultStyleName, {}).color;
	if (!model->EditStyle(TextPos(0, 0), TextPos(0, panel.frame_time->GetText().Length()), style))
		throw std::logic_error("Could not project video current-time keyframe style");
	panel.frame_time->NotifyParagraphUpdated(0, model->paragraphs.Count(), model->paragraphs.Count(), false, true);
	if (auto range = active_line_range ? active_line_range() : std::nullopt)
		panel.relative_time->SetText(ToGac(std::format("{:+}ms; {:+}ms; {}ms", time - range->first, time - range->second, range->second - range->first)));
	else
		panel.relative_time->SetText(L"");
}

std::optional<VideoPropertyUpdateInput> VideoWindow::PropertyUpdateInput(AssFile const *file, VideoResolutionMismatchMode mode) const {
	return session->PropertyUpdateInput(file, mode);
}

void VideoWindow::SetOpenedCallback(std::function<void()> callback) { on_opened = std::move(callback); }
void VideoWindow::SetStateChangedCallback(std::function<void()> callback) { on_state_changed = std::move(callback); }
void VideoWindow::SetSeekCallback(std::function<void(int)> callback) { on_seek = std::move(callback); }
void VideoWindow::SetBeforeSourceChangeCallback(std::function<void()> callback) { before_source_change = std::move(callback); }

void VideoWindow::SetTransportCallbacks(std::function<void()> play, std::function<void()> play_line,
										std::function<void()> stop) {
	on_play = std::move(play);
	on_play_line = std::move(play_line);
	on_stop = std::move(stop);
	RefreshTransport();
}

void VideoWindow::SetPlaybackStatus(std::string const& text, bool active, bool has_range) {
	if (active && !playback_active)
		FinishVisualInteraction();
	transport_status->SetText(ToGac(text));
	playback_active = active;
	playback_has_range = has_range;
	RefreshTransport();
}

void VideoWindow::RefreshTransport() {
	auto const& state = Snapshot();
	GetButton(VideoAction::Play)->SetVisible(static_cast<bool>(on_play));
	GetButton(VideoAction::PlayLine)->SetVisible(static_cast<bool>(on_play_line));
	GetButton(VideoAction::Stop)->SetVisible(static_cast<bool>(on_stop));
	GetButton(VideoAction::Play)->SetEnabled(on_play && state.loaded && !state.opening && !state.scenechange_pending && !state.motion_track_pending);
	GetButton(VideoAction::PlayLine)->SetEnabled(on_play_line && state.loaded && !state.opening && !state.scenechange_pending && !state.motion_track_pending && playback_has_range);
	GetButton(VideoAction::Stop)->SetEnabled(on_stop && playback_active);
	transport_status->SetVisible(!panel.display && (on_play || on_play_line || on_stop));
}

bool VideoWindow::IsCurrentFrameDrawn() const {
	auto const& state = Snapshot();
	auto drawn = surface->DebugSnapshot();
	return !state.frame_pending && state.displayed_frame >= 0 && drawn.visible &&
		   drawn.frame_number == state.displayed_frame && drawn.drawn_frame_number == state.displayed_frame &&
		   drawn.upload_revision == drawn.drawn_revision;
}

bool VideoWindow::HasPresentationFailed() const { return surface->DebugSnapshot().failed; }

void VideoWindow::SetSessionDeliveryObserver(std::function<void(VideoSessionDeliveryEvent const&)> observer) { session->SetDeliveryObserver(std::move(observer)); }
void VideoWindow::SetSurfaceDeliveryObserver(std::function<void(CompositedVideoDeliveryEvent const&)> observer) { surface->SetDeliveryObserver(std::move(observer)); }

CompositedVideoSurfaceSnapshot VideoWindow::DebugSurfaceSnapshot() const { return surface->DebugSnapshot(); }

std::vector<unsigned char> VideoWindow::CaptureRgba() { return surface->CaptureRgba(); }

GuiWindow *VideoWindow::DebugColorZoomWindow() const { return color_zoom ? color_zoom->GetWindow() : nullptr; }

std::string VideoWindow::DebugColorZoomBadge() const { return color_zoom ? color_zoom->DebugBadgeText() : std::string{}; }

std::vector<agi::Color> VideoWindow::DebugColorZoomGrid() const { return color_zoom ? color_zoom->DebugGrid() : std::vector<agi::Color>{}; }
}
