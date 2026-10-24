#pragma once

#include "gacui_owned_io.h"
#include "ass_attachment.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass_info.h"
#include "ass_style.h"
#include "options.h"
#include "ui/gacui/composited_video_surface.h"
#include "ui/gacui/single_choice_dialog.h"
#include "ui/gacui/subtitle_document.h"
#include "ui/gacui/video_window.h"
#include "ui/gacui/workspace_window.h"

#include <libaegisub/fs.h>
#include <libaegisub/path.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <functional>
#include <filesystem>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace aegisub::gacui::smoke {

inline void RecordVideoScrollGeometry(char const *file, char const *stage,
									  vl::presentation::compositions::GuiGraphicsComposition *display, vl::presentation::controls::GuiWindow& owner) {
	using namespace vl::presentation::controls;
	std::ofstream diagnostic(file, std::ios::app);
	auto write_bounds = [&](char const *name, auto bounds) {
		diagnostic << ' ' << name << '=' << bounds.x1 << ',' << bounds.y1 << ',' << bounds.x2 << ',' << bounds.y2;
	};
	diagnostic << stage;
	auto const client = owner.GetClientSize();
	auto const native_client = owner.GetNativeWindow()->GetClientSize();
	diagnostic << " owner_client=" << client.x << ',' << client.y << " native_client=" << native_client.x.value << ',' << native_client.y.value;
	if (auto *screen = owner.GetRelatedScreen())
		diagnostic << " scale=" << screen->GetScalingX() << ',' << screen->GetScalingY();
	auto const minimum = display->GetPreferredMinSize();
	diagnostic << " display_min=" << minimum.x << ',' << minimum.y;
	write_bounds("display_cached", display->GetCachedBounds());
	write_bounds("display_global", display->GetGlobalBounds());
	GuiScrollContainer *scroll = nullptr;
	for (vl::presentation::compositions::GuiGraphicsComposition *composition = display; composition && !scroll; composition = composition->GetParent())
		scroll = dynamic_cast<GuiScrollContainer *>(composition->GetRelatedControl());
	diagnostic << " scroll_found=" << (scroll != nullptr);
	if (scroll) {
		write_bounds("scroll_cached", scroll->GetBoundsComposition()->GetCachedBounds());
		write_bounds("container_cached", scroll->GetContainerComposition()->GetCachedBounds());
		write_bounds("view", scroll->GetViewBounds());
		auto const view = scroll->GetViewSize();
		diagnostic << " view_size=" << view.x << ',' << view.y;
		for (bool horizontal : {true, false}) {
			auto *bar = horizontal ? scroll->GetHorizontalScroll() : scroll->GetVerticalScroll();
			diagnostic << (horizontal ? " hscroll=" : " vscroll=");
			if (bar)
				diagnostic << bar->GetVisible() << ',' << bar->GetEnabled() << ',' << bar->GetTotalSize() << ',' << bar->GetPageSize();
			else
				diagnostic << "<missing>";
		}
	}
	diagnostic << '\n';
}

template <class Flush>
void SettleInitialDockedVideoLayout(WorkspaceWindow& workspace, vl::presentation::controls::GuiWindow& owner, Flush&& flush, std::chrono::steady_clock::time_point total_deadline = std::chrono::steady_clock::time_point::max()) {
	using namespace vl::presentation;
	using namespace vl::presentation::controls;
	auto& video = workspace.Video();
	auto *display = video.GetDisplayComposition();
	if (workspace.IsVideoDetached() || &video.GetWindow() != &owner || display->GetRelatedControlHost() != &owner)
		throw std::runtime_error("Initial docked video layout requires the actual main-window display host");
	GuiScrollContainer *scroll = nullptr;
	for (vl::presentation::compositions::GuiGraphicsComposition *composition = display; composition && !scroll; composition = composition->GetParent())
		scroll = dynamic_cast<GuiScrollContainer *>(composition->GetRelatedControl());
	if (!scroll || !owner.GetNativeWindow())
		throw std::runtime_error("Initial video layout requires its real native scroll container");
	auto observe = [&] {
		std::vector<vl::vint> geometry;
		auto bounds = [&](auto value) {
			geometry.insert(geometry.end(), {value.x1, value.y1, value.x2, value.y2});
		};
		auto const client = owner.GetClientSize();
		auto const native_client = owner.GetNativeWindow()->GetClientSize();
		auto const minimum = display->GetPreferredMinSize();
		auto const cached = display->GetCachedBounds();
		auto const global = display->GetGlobalBounds();
		auto const content = scroll->GetContainerComposition()->GetCachedBounds();
		auto const full = content.GetSize();
		auto const view = scroll->GetViewSize();
		geometry.insert(geometry.end(), {client.x, client.y, native_client.x.value, native_client.y.value, minimum.x, minimum.y, view.x, view.y});
		bounds(cached);
		bounds(global);
		bounds(content);
		bounds(scroll->GetBoundsComposition()->GetCachedBounds());
		bounds(scroll->GetViewBounds());
		bool ready = view.x > 0 && view.y > 0 && cached.Width() > 0 && cached.Height() > 0 &&
					 cached.Width() >= minimum.x && cached.Height() >= minimum.y && cached.GetSize() == full;
		auto axis = [&](GuiScroll *bar, vl::vint total, vl::vint page, bool always_visible) {
			if (!bar)
				return false;
			geometry.insert(geometry.end(), {bar->GetVisible(), bar->GetEnabled(), bar->GetPosition(),
											 bar->GetEnabled() ? bar->GetTotalSize() : 0, bar->GetEnabled() ? bar->GetPageSize() : 0});
			if (total > page)
				return bar->GetVisible() && bar->GetEnabled() && bar->GetTotalSize() == total && bar->GetPageSize() == page &&
					   bar->GetPosition() >= 0 && bar->GetPosition() <= total - page;
			return !bar->GetEnabled() && bar->GetVisible() == always_visible && bar->GetPosition() == 0;
		};
		ready = axis(scroll->GetHorizontalScroll(), full.x, view.x, scroll->GetHorizontalAlwaysVisible()) && ready;
		ready = axis(scroll->GetVerticalScroll(), full.y, view.y, scroll->GetVerticalAlwaysVisible()) && ready;
		auto const top_left = owner.GetNativeWindow()->Convert(global.LeftTop());
		auto const bottom_right = owner.GetNativeWindow()->Convert(global.RightBottom());
		auto const width = bottom_right.x.value - top_left.x.value;
		auto const height = bottom_right.y.value - top_left.y.value;
		auto const surface = video.DebugSurfaceSnapshot();
		geometry.insert(geometry.end(), {width, height, surface.width, surface.height, surface.viewport.x, surface.viewport.y, surface.viewport.width, surface.viewport.height});
		auto const& state = video.Snapshot();
		ready = ready && width > 0 && height > 0 && surface.width == width && surface.height == height &&
				surface.visible && state.loaded && !state.opening && !state.frame_pending && state.subtitles_ready && !state.subtitles_pending &&
				state.displayed_frame >= 0 && surface.drawn_frame_number == state.displayed_frame && surface.drawn_revision == surface.upload_revision && video.IsCurrentFrameDrawn();
		return std::pair{std::move(geometry), ready};
	};
	auto const deadline = std::min(total_deadline, std::chrono::steady_clock::now() + std::chrono::seconds(5));
	std::ofstream diagnostic("initial-video-layout.txt", std::ios::app);
	for (int pass = 0; pass < 32 && std::chrono::steady_clock::now() < deadline; ++pass) {
		auto const before = observe();
		owner.ForceCalculateSizeImmediately();
		FlushOwnedWindowTasks(owner, RequireIsolatedKeyDesktop, deadline);
		flush();
		owner.ForceCalculateSizeImmediately();
		GetCurrentController()->CallbackService()->Invoker()->InvokeGlobalTimer();
		FlushOwnedWindowTasks(owner, RequireIsolatedKeyDesktop, deadline);
		auto const after = observe();
		diagnostic << "pass=" << pass << " ready_before=" << before.second << " ready_after=" << after.second << " stable=" << (before.first == after.first) << " geometry=";
		for (auto value : after.first)
			diagnostic << value << ',';
		diagnostic << '\n';
		if (before.second && after.second && before.first == after.first && std::chrono::steady_clock::now() < deadline)
			return;
	}
	throw std::runtime_error("Initial video layout did not satisfy its geometry/draw contract within 32 passes and five seconds");
}

inline std::vector<std::string> VideoPropertyContent(AssFile const& file) {
	std::vector<std::string> result;
	for (auto const& info : file.Info)
		if (info.Key() != "YCbCr Matrix")
			result.push_back("info:" + info.GetEntryData());
	for (auto const& style : file.Styles)
		result.push_back("style:" + style.GetEntryData());
	for (auto const& line : file.Events)
		result.push_back("event:" + std::to_string(line.Id) + ":" + std::to_string(line.Row) + ":" + line.GetEntryData());
	for (auto const& attachment : file.Attachments)
		result.push_back("attachment:" + attachment.GetEntryData());
	for (auto const& extra : file.Extradata)
		result.push_back("extra:" + std::to_string(extra.id) + ":" + extra.key + ":" + extra.value);
	result.push_back("next-extra:" + std::to_string(file.next_extradata_id));
	return result;
}

struct VideoPropertyCancellation {
	int prompts = 0;
	bool matrix_committed = false;
};

template <class Flush>
VideoPropertyCancellation CancelVideoPropertyPrompts(WorkspaceWindow& workspace,
													 vl::presentation::controls::GuiWindow& owner, SubtitleDocument& document,
													 std::string const& expected_matrix, Flush&& flush, std::function<void(vl::presentation::controls::GuiWindow&, vl::presentation::controls::GuiControl *)> const& click = {}, std::chrono::steady_clock::time_point total_deadline = std::chrono::steady_clock::time_point::max()) {
	using namespace vl::presentation;
	using namespace vl::presentation::controls;
	auto require = [](bool condition, char const *message) {
		if (!condition)
			throw std::runtime_error(message);
	};
	require(document.HasDocument(), "Video property cancellation requires a subtitle document");
	auto const original = VideoPropertyContent(*document.ReadOnlyFile());
	auto const original_matrix = document.ReadOnlyFile()->GetScriptInfo("YCbCr Matrix");
	auto const revision = document.Revision();
	auto const can_undo = document.CanUndo(), can_redo = document.CanRedo(), modified = document.IsModified();
	auto const active = document.ActiveRow();
	auto const anchor = document.AnchorRow();
	auto const path = document.Path();
	auto const selected = document.SelectedRows();
	auto const caret = document.TextSelection();
	auto const mismatch_mode = OPT_GET("Video/Script Resolution Mismatch")->GetInt();
	auto const last_choice = OPT_GET("Video/Last Script Resolution Mismatch Choice")->GetInt();
	auto const config_path = config::path->Decode("?user/config.json");
	auto read_config = [&]() -> std::optional<std::string> {
		if (!std::filesystem::exists(config_path))
			return std::nullopt;
		std::ifstream input(config_path, std::ios::binary);
		require(input.is_open(), "Cannot read the smoke profile configuration");
		return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
	};
	auto const config_before = read_config();
	VideoPropertyCancellation result;
	auto const deadline = std::min(total_deadline, std::chrono::steady_clock::now() + std::chrono::seconds(5));
	auto drain = [&] {
		for (int pass = 0; pass < 32 && std::chrono::steady_clock::now() < deadline; ++pass) {
			FlushOwnedWindowTasks(owner, RequireIsolatedKeyDesktop, deadline);
			if (flush() == 0)
				return;
		}
		throw std::runtime_error("Video property callback queues did not settle within their finite budget");
	};
	drain();
	while (auto *dialog = workspace.GetVideoPropertyChoiceDialog()) {
		require(++result.prompts <= 2 && std::chrono::steady_clock::now() < deadline,
				"Video property prompts exceeded their finite cancellation budget");
		require(dialog->IsOpen() && !owner.GetEnabled(), "Video property prompt did not own a disabled parent");
		auto *window = dialog->GetWindow();
		require(window->GetText() == L"LayoutRes not set" || window->GetText() == L"Resolution mismatch",
				"An unexpected video property prompt replaced the expected workflow");
		auto *button = dialog->GetCancelButton();
		window->ForceCalculateSizeImmediately();
		auto bounds = button->GetBoundsComposition()->GetGlobalBounds();
		auto client = window->GetClientSize();
		require(button->GetVisuallyEnabled() && button->GetBoundsComposition()->GetEventuallyVisible() &&
					bounds.Width() > 0 && bounds.Height() > 0 && bounds.Left() >= 0 && bounds.Top() >= 0 && bounds.Right() <= client.x && bounds.Bottom() <= client.y,
				"Video property Cancel is not reachable in the owned native window");
		auto hwnd = windows::GetWindowsForm(window->GetNativeWindow())->GetWindowHandle();
		if (click)
			click(*window, button);
		else
			OwnedKeyIo(*window).Run(L"!LeftClick:" + vl::itow(bounds.Left() + bounds.Width() / 2) + L"," + vl::itow(bounds.Top() + bounds.Height() / 2));
		MSG message{};
		for (int count = 0; count < 32 && PeekMessageW(&message, hwnd, WM_CLOSE, WM_CLOSE, PM_REMOVE); ++count)
			DispatchMessageW(&message);
		require(!IsWindowVisible(hwnd), "Native Cancel did not close the video property prompt");
		drain();
	}
	require(std::chrono::steady_clock::now() < deadline && owner.GetEnabled() && owner.GetNativeWindow()->IsEnabled() &&
				IsWindowEnabled(windows::GetWindowsForm(owner.GetNativeWindow())->GetWindowHandle()),
			"Video property cancellation did not restore its owner");
	auto const actual_content = VideoPropertyContent(*document.ReadOnlyFile());
	if (actual_content != original) {
		std::ofstream diagnostic("video-property-content-failure.txt", std::ios::app);
		diagnostic << "original_size=" << original.size() << " actual_size=" << actual_content.size() << '\n';
		std::size_t first = 0;
		while (first < original.size() && first < actual_content.size() && original[first] == actual_content[first])
			++first;
		diagnostic << "first_difference=" << first << "\noriginal=" << (first < original.size() ? original[first] : "<missing>")
				   << "\nactual=" << (first < actual_content.size() ? actual_content[first] : "<missing>") << '\n';
	}
	require(actual_content == original, "Cancelled video property prompts changed non-matrix script content or line identities");
	auto const after_caret = document.TextSelection();
	require(document.ActiveRow() == active && document.AnchorRow() == anchor && document.SelectedRows() == selected &&
				std::tie(after_caret.insertion_point, after_caret.selection_start, after_caret.selection_end) == std::tie(caret.insertion_point, caret.selection_start, caret.selection_end),
			"Cancelled video property prompts changed subtitle selection or caret");
	require(document.Path() == path, "Cancelled video property prompts changed subtitle file ownership");
	result.matrix_committed = original_matrix != expected_matrix;
	require(document.ReadOnlyFile()->GetScriptInfo("YCbCr Matrix") == expected_matrix && document.Revision() == revision + (result.matrix_committed ? 1 : 0) &&
				document.CanUndo() == (result.matrix_committed || can_undo) && document.CanRedo() == (!result.matrix_committed && can_redo) && document.IsModified() == (result.matrix_committed || modified),
			"Video property cancellation did not preserve the exact independent matrix-only revision/history contract");
	require(OPT_GET("Video/Script Resolution Mismatch")->GetInt() == mismatch_mode && OPT_GET("Video/Last Script Resolution Mismatch Choice")->GetInt() == last_choice && read_config() == config_before,
			"Cancelling video property prompts changed persisted configuration or remembered choices");
	return result;
}
}
