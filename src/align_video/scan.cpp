#include "scan.h"
#include "ramp.h"
#include "../async_video_provider.h"
#include "../align_video_fade.h"
#include "../key_point_color.h"
#include "../motion_track/gray_convert.h"
#include <libaegisub/vfr.h>
#include <algorithm>
#include <cmath>
#include <deque>
#include <optional>
#include <stdexcept>
#include <unordered_set>
#include <unordered_map>
namespace aegisub::align_video {
namespace {
struct KeyPointBounds {
	int left = 0;
	int right = 0;
	int up = 0;
	int down = 0;
};

// Retain only pixels used by alignment: the local template and the complete
// anchor row/column. The latter preserve exact bounds for strokes larger than
// the template ROI. Coordinates are normalized once to logical video rows.
struct KeyPointPixels {
	static constexpr int horizontal_radius = 48;
	static constexpr int vertical_radius = 32;
	int width;
	int height;
	int anchor_y;
	int left;
	int top;
	int roi_width;
	int roi_height;
	std::vector<unsigned char> data;

	KeyPointPixels(motion_track::RawBgraView const& source, int x, int y)
		: width(static_cast<int>(source.width)), height(static_cast<int>(source.height)), anchor_y(y), left(std::max(0, x - horizontal_radius)), top(std::max(0, y - vertical_radius)), roi_width(std::min(width - 1, x + horizontal_radius) - left + 1), roi_height(std::min(height - 1, y + vertical_radius) - top + 1), data((static_cast<size_t>(roi_width) * roi_height + width + height) * 4) {
		auto source_row = [&](int row) {
			int const physical = aegisub::motion_track::LogicalRowToPhysicalRow(row, height, source.flipped);
			return source.data + static_cast<size_t>(physical) * source.pitch;
		};
		for (int row = 0; row < roi_height; ++row)
			std::copy_n(source_row(top + row) + static_cast<size_t>(left) * 4,
						static_cast<size_t>(roi_width) * 4, data.data() + static_cast<size_t>(row) * roi_width * 4);
		auto *row_pixels = data.data() + static_cast<size_t>(roi_width) * roi_height * 4;
		std::copy_n(source_row(y), static_cast<size_t>(width) * 4, row_pixels);
		auto *column_pixels = row_pixels + static_cast<size_t>(width) * 4;
		for (int row = 0; row < height; ++row)
			std::copy_n(source_row(row) + static_cast<size_t>(x) * 4, 4, column_pixels + static_cast<size_t>(row) * 4);
	}

	[[nodiscard]] unsigned char const *Pixel(int x, int y) const {
		if (x >= left && x < left + roi_width && y >= top && y < top + roi_height)
			return data.data() + (static_cast<size_t>(y - top) * roi_width + x - left) * 4;
		auto const *row_pixels = data.data() + static_cast<size_t>(roi_width) * roi_height * 4;
		if (y == anchor_y)
			return row_pixels + static_cast<size_t>(x) * 4;
		return row_pixels + (static_cast<size_t>(width) + y) * 4;
	}
};

bool NormalizeFrameY(KeyPointPixels const& frame, int y, int& normalized_y) {
	int const height = static_cast<int>(frame.height);
	if (y < 0 || y >= height)
		return false;

	normalized_y = y;
	return normalized_y >= 0 && normalized_y < height;
}

unsigned char const *GetFramePixel(KeyPointPixels const& frame, int x, int y) {
	return frame.Pixel(x, y);
}

bool KeyPointPixelMatches(
	KeyPointPixels const& frame,
	int x,
	int y,
	aegisub::keypoint::ColorMatcher& matcher) {
	auto const *pixel = GetFramePixel(frame, x, y);
	return matcher.Matches(pixel[0], pixel[1], pixel[2]);
}

bool CalculateKeyPointBounds(
	KeyPointPixels const& frame,
	int x,
	int y,
	aegisub::keypoint::ColorMatcher& matcher,
	KeyPointBounds& bounds) {
	int const width = static_cast<int>(frame.width);
	int const height = static_cast<int>(frame.height);
	if (x < 0 || x >= width)
		return false;

	int normalized_y = 0;
	if (!NormalizeFrameY(frame, y, normalized_y))
		return false;

	if (!KeyPointPixelMatches(frame, x, normalized_y, matcher))
		return false;

	int left = x;
	while (left > 0 && KeyPointPixelMatches(frame, left - 1, normalized_y, matcher))
		--left;

	int right = x;
	while (right + 1 < width && KeyPointPixelMatches(frame, right + 1, normalized_y, matcher))
		++right;

	int up = normalized_y;
	while (up > 0 && KeyPointPixelMatches(frame, x, up - 1, matcher))
		--up;

	int down = normalized_y;
	while (down + 1 < height && KeyPointPixelMatches(frame, x, down + 1, matcher))
		++down;

	bounds = {.left = left, .right = right, .up = up, .down = down};
	return true;
}

bool MatchesKeyPointBoundsWithinTolerance(
	KeyPointPixels const& frame,
	int x,
	int y,
	aegisub::keypoint::ColorMatcher& matcher,
	KeyPointBounds const& anchor_bounds,
	int bounds_tolerance) {
	int const width = static_cast<int>(frame.width);
	int const height = static_cast<int>(frame.height);
	if (x < 0 || x >= width)
		return false;

	int normalized_y = 0;
	if (!NormalizeFrameY(frame, y, normalized_y))
		return false;

	if (!KeyPointPixelMatches(frame, x, normalized_y, matcher))
		return false;

	auto const matches = [&](int px, int py) {
		return KeyPointPixelMatches(frame, px, py, matcher);
	};

	int const min_left = std::max(0, anchor_bounds.left - bounds_tolerance);
	int const max_left = std::min(width - 1, anchor_bounds.left + bounds_tolerance);
	int left = x;
	while (left > min_left && matches(left - 1, normalized_y))
		--left;
	if (left > max_left)
		return false;
	if (left == min_left && min_left > 0 && matches(min_left - 1, normalized_y))
		return false;

	int const min_right = std::max(0, anchor_bounds.right - bounds_tolerance);
	int const max_right = std::min(width - 1, anchor_bounds.right + bounds_tolerance);
	int right = x;
	while (right < max_right && matches(right + 1, normalized_y))
		++right;
	if (right < min_right)
		return false;
	if (right == max_right && max_right + 1 < width && matches(max_right + 1, normalized_y))
		return false;

	int const min_up = std::max(0, anchor_bounds.up - bounds_tolerance);
	int const max_up = std::min(height - 1, anchor_bounds.up + bounds_tolerance);
	int up = normalized_y;
	while (up > min_up && matches(x, up - 1))
		--up;
	if (up > max_up)
		return false;
	if (up == min_up && min_up > 0 && matches(x, min_up - 1))
		return false;

	int const min_down = std::max(0, anchor_bounds.down - bounds_tolerance);
	int const max_down = std::min(height - 1, anchor_bounds.down + bounds_tolerance);
	int down = normalized_y;
	while (down < max_down && matches(x, down + 1))
		++down;
	if (down < min_down)
		return false;
	if (down == max_down && max_down + 1 < height && matches(x, max_down + 1))
		return false;

	return true;
}

struct FadeTemplateSample {
	bool operator==(FadeTemplateSample const&) const = default;
	int foreground_x = 0;
	int foreground_y = 0;
	int neighbour_x = 0;
	int neighbour_y = 0;
	std::array<double, 3> foreground{};
	double energy = 0.0;
	std::array<double, 3> outline{};
	bool paired_edges = false;
};

std::vector<FadeTemplateSample> BuildFadeTemplate(
	KeyPointPixels const& frame,
	int x,
	int y,
	aegisub::keypoint::ColorMatcher& matcher,
	double core_tolerance = 1.0, bool expanded = false) {
	int const horizontal_radius = expanded ? KeyPointPixels::horizontal_radius : 32;
	int const vertical_radius = expanded ? KeyPointPixels::vertical_radius : 20;
	constexpr size_t maximum_samples = 96;
	constexpr double minimum_energy = 64.0;

	int const width = static_cast<int>(frame.width);
	int const height = static_cast<int>(frame.height);
	int normalized_y = 0;
	if (x < 0 || x >= width || !NormalizeFrameY(frame, y, normalized_y))
		return {};

	int const left = std::max(0, x - horizontal_radius);
	int const right = std::min(width - 1, x + horizontal_radius);
	int const top = std::max(0, normalized_y - vertical_radius);
	int const bottom = std::min(height - 1, normalized_y + vertical_radius);
	int const roi_width = right - left + 1;
	int const roi_height = bottom - top + 1;
	// The user's search tolerance also accepts pale backgrounds. Build the
	// shape from the core color of the clicked stroke, not that wider palette.
	auto const *anchor = GetFramePixel(frame, x, normalized_y);
	aegisub::keypoint::ColorMatcher core_matcher(
		anchor[0], anchor[1], anchor[2], core_tolerance * core_tolerance);
	std::vector<unsigned char> matches(static_cast<size_t>(roi_width) * roi_height, 0);
	auto mask_at = [&](int px, int py) -> unsigned char& {
		return matches[static_cast<size_t>(py - top) * roi_width + (px - left)];
	};
	for (int py = top; py <= bottom; ++py) {
		for (int px = left; px <= right; ++px)
			mask_at(px, py) = KeyPointPixelMatches(frame, px, py, matcher) && KeyPointPixelMatches(frame, px, py, core_matcher);
	}
	// Restrict foreground samples to the connected stroke containing the
	// click. Other similarly colored objects in the ROI are not anchors.
	std::vector<std::array<int, 2>> connected = {{x, normalized_y}};
	mask_at(x, normalized_y) = 2;
	for (size_t i = 0; i < connected.size(); ++i) {
		auto const [px, py] = connected[i];
		if (!expanded && ((px == left && left > 0) || (py == top && top > 0) || (px == right && right + 1 < width) || (py == bottom && bottom + 1 < height)))
			return BuildFadeTemplate(frame, x, y, matcher, core_tolerance, true);
		for (int dy = -1; dy <= 1; ++dy) {
			for (int dx = -1; dx <= 1; ++dx) {
				int const nx = px + dx;
				int const ny = py + dy;
				if (nx >= left && nx <= right && ny >= top && ny <= bottom && mask_at(nx, ny) == 1) {
					mask_at(nx, ny) = 2;
					connected.push_back({nx, ny});
				}
			}
		}
	}

	constexpr std::array<std::array<int, 2>, 16> offsets = {{{{-1, 0}}, {{1, 0}}, {{0, -1}}, {{0, 1}}, {{-1, -1}}, {{1, -1}}, {{-1, 1}}, {{1, 1}}, {{-2, 0}}, {{2, 0}}, {{0, -2}}, {{0, 2}}, {{-2, -2}}, {{2, -2}}, {{-2, 2}}, {{2, 2}}}};
	std::vector<FadeTemplateSample> candidates;
	for (int py = top; py <= bottom; ++py) {
		for (int px = left; px <= right; ++px) {
			if (mask_at(px, py) != 2)
				continue;

			auto const *foreground = GetFramePixel(frame, px, py);
			FadeTemplateSample best;
			for (auto const& offset : offsets) {
				int const neighbour_x = px + offset[0];
				int const neighbour_y = py + offset[1];
				if (neighbour_x < left || neighbour_x > right || neighbour_y < top || neighbour_y > bottom || mask_at(neighbour_x, neighbour_y))
					continue;

				auto const *neighbour = GetFramePixel(frame, neighbour_x, neighbour_y);
				std::array<double, 3> difference = {
					static_cast<double>(foreground[0]) - neighbour[0],
					static_cast<double>(foreground[1]) - neighbour[1],
					static_cast<double>(foreground[2]) - neighbour[2]};
				double const energy = difference[0] * difference[0] + difference[1] * difference[1] + difference[2] * difference[2];
				if (energy > best.energy)
					best = {
						.foreground_x = px,
						.foreground_y = py,
						.neighbour_x = neighbour_x,
						.neighbour_y = neighbour_y,
						.foreground = {static_cast<double>(foreground[0]),
									   static_cast<double>(foreground[1]),
									   static_cast<double>(foreground[2])},
						.energy = energy};
			}
			if (best.energy < minimum_energy) continue;
			// A second, opposing edge separates an outline from the background.
			// Fill and outline fade together, so their difference retains the
			// sampled antialias coverage without treating the outline as scenery.
			int dx = best.neighbour_x - px, dy = best.neighbour_y - py;
			auto edge = frame.Pixel(best.neighbour_x, best.neighbour_y);
			for (int k = 0; k < 3; ++k) best.outline[k] = edge[k];
			for (int step = 2; step <= 8; ++step) {
				int bx = px + dx * step, by = py + dy * step;
				if (bx < left || bx > right || by < top || by > bottom || mask_at(bx, by)) break;
				auto background = frame.Pixel(bx, by);
				double projection = 0;
				for (int k = 0; k < 3; ++k) projection += (background[k] - edge[k]) * (foreground[k] - edge[k]);
				if (projection > .18 * best.energy && projection < .9 * best.energy) {
					best.paired_edges = true;
					break;
				}
			}
			candidates.push_back(best);
		}
	}

	std::ranges::sort(candidates, [](auto const& left, auto const& right) {
		return left.energy > right.energy;
	});
	std::vector<FadeTemplateSample> selected;
	selected.reserve(std::min(maximum_samples, candidates.size()));
	for (auto const& candidate : candidates) {
		bool const too_close = std::ranges::any_of(selected, [&](auto const& existing) {
			int const dx = existing.foreground_x - candidate.foreground_x;
			int const dy = existing.foreground_y - candidate.foreground_y;
			return dx * dx + dy * dy < 4;
		});
		if (!too_close)
			selected.push_back(candidate);
		if (selected.size() == maximum_samples)
			break;
	}
	if (selected.size() < 4) {
		selected.assign(
			candidates.begin(),
			candidates.begin() + std::min(maximum_samples, candidates.size()));
	}
	return selected;
}

struct FadeVisibility {
	double level = 0.0;
	double shape_support = 0.0;
	bool valid = false;
};

FadeVisibility FadeVisibilityScore(
	KeyPointPixels const& frame,
	std::vector<FadeTemplateSample> const& samples) {
	constexpr size_t maximum_samples = 96;
	std::array<double, maximum_samples> ratios{};
	size_t ratio_count = 0;
	for (auto const& sample : samples) {
		if (ratio_count == ratios.size())
			break;
		auto const *foreground = GetFramePixel(frame, sample.foreground_x, sample.foreground_y);
		auto const *neighbour = GetFramePixel(frame, sample.neighbour_x, sample.neighbour_y);
		std::array<double, 3> expected_difference;
		for (int k = 0; k < 3; ++k)
			expected_difference[k] = sample.foreground[k] - (sample.paired_edges ? sample.outline[k] : neighbour[k]);
		double const expected_energy =
			expected_difference[0] * expected_difference[0] + expected_difference[1] * expected_difference[1] + expected_difference[2] * expected_difference[2];
		if (expected_energy < 64.0)
			continue;
		double const dot =
			(static_cast<double>(foreground[0]) - neighbour[0]) * expected_difference[0] + (static_cast<double>(foreground[1]) - neighbour[1]) * expected_difference[1] + (static_cast<double>(foreground[2]) - neighbour[2]) * expected_difference[2];
		// Recompute the fully-visible contrast against this frame's local
		// background. This removes temporal background drift from the alpha
		// estimate: an opaque key point remains at 1.0 even when neighbouring
		// pixels fluctuate due to motion, grain, or compression noise.
		// Keep enough headroom to recognize that the user's anchor frame was
		// itself only partially visible. A later fully-visible plateau can have
		// substantially more contrast than that initial template.
		ratios[ratio_count++] = std::clamp(dot / expected_energy, -1.0, 8.0);
	}
	if (ratio_count < 4)
		return {};

	auto begin = ratios.begin();
	auto end = begin + ratio_count;
	// A few background edges can have the right contrast after the glyph is
	// gone. Continuing the range requires support from most of the stroke.
	auto const middle = begin + ratio_count / 2;
	std::nth_element(begin, middle, end);
	double result = *middle;
	if (ratio_count % 2 == 0) {
		auto const lower = std::max_element(begin, middle);
		result = (*lower + result) * 0.5;
	}
	auto const lower_quartile = begin + ratio_count / 4;
	std::nth_element(begin, lower_quartile, middle);
	return {.level = result, .shape_support = *lower_quartile, .valid = true};
}
}
KeyPointRangeScanResult Scan(AsyncVideoProvider& provider, KeyPointRangeScanRequest const& request) {
	KeyPointRangeScanResult result;
	auto cancelled = [&] { return request.cancelled && request.cancelled(); };
	auto identity = provider.GetRawVideoIdentity();
	int const fade_budget = std::min(request.max_fade_frames, identity.frame_count);
	auto run = [&] {
		int const frame_count = identity.frame_count, width = identity.width, height = identity.height;
		if (request.frame < 0 || request.frame >= frame_count || request.x < 0 || request.x >= width || request.y < 0 || request.y >= height || request.scan_step <= 0 || request.bounds_tolerance < 0 || (request.detect_fade && fade_budget < 0)) {
			result.status = KeyPointRangeScanStatus::InvalidRequest;
			return;
		}

		double const tolerance_squared =
			static_cast<double>(request.tolerance) * static_cast<double>(request.tolerance);
		aegisub::keypoint::ColorMatcher matcher(request.b, request.g, request.r, tolerance_squared);

		KeyPointPixels const *frame = nullptr;
		std::unordered_map<int, KeyPointPixels> pixel_cache;
		std::unordered_set<int> failed;
		std::deque<int> cache_order;
		size_t cached_pixel_bytes = 0;
		constexpr size_t budget = 16 * 1024 * 1024;
		size_t const bytes = (static_cast<size_t>(width) + height + 97 * 65) * 4;
		if (bytes > budget) return;
		int const block = static_cast<int>(std::min<size_t>(budget / bytes, 8));
		int read_direction = 0;
		auto load_frame = [&](int n) -> KeyPointRangeScanStatus {
			if (cancelled() || failed.contains(n)) return KeyPointRangeScanStatus::FrameUnavailable;
			if (!pixel_cache.contains(n)) {
				// Probe nearby cuts directly. Decode longer reverse runs in display order.
				int first = read_direction < 0 && request.frame - n > 3 ? std::max(0, n - block + 1) : n;
				auto batch = provider.RunRawVideoBatch(identity, [&](RawFrameAccess& access) {
					for (int pos = first; pos <= n; pos++) {
						if (cancelled()) return RawVideoBatchStatus::ProviderChanged;
						if (pixel_cache.contains(pos) || failed.contains(pos)) continue;
						motion_track::RawBgraView view;
						if (access.FetchBgra(pos, view).status != motion_track::FrameReadStatus::Ok) {
							failed.insert(pos);
							continue;
						}
						while (!cache_order.empty() && cached_pixel_bytes + bytes > budget) {
							auto oldest = pixel_cache.find(cache_order.front());
							cached_pixel_bytes -= oldest->second.data.size();
							pixel_cache.erase(oldest);
							cache_order.pop_front();
						}
						auto entry = pixel_cache.try_emplace(pos, view, request.x, request.y).first;
						cache_order.push_back(pos);
						cached_pixel_bytes += entry->second.data.size();
					}
					return RawVideoBatchStatus::Completed;
				});
				if (batch.status != RawVideoBatchStatus::Completed || failed.contains(n)) return KeyPointRangeScanStatus::FrameUnavailable;
			}
			frame = &pixel_cache.at(n);
			return KeyPointRangeScanStatus::Success;
		};

		auto probe_anchor_frame = [&](
									  int frame_number,
									  aegisub::keypoint::ColorMatcher& active_matcher,
									  KeyPointBounds& bounds) -> KeyPointRangeScanStatus {
			auto const status = load_frame(frame_number);
			if (status != KeyPointRangeScanStatus::Success)
				return status;

			return CalculateKeyPointBounds(*frame, request.x, request.y, active_matcher, bounds)
					   ? KeyPointRangeScanStatus::Success
					   : KeyPointRangeScanStatus::AnchorMismatch;
		};

		enum class ProbeResult : std::uint8_t { Match,
												Mismatch,
												Unknown,
												FrameUnavailable };
		constexpr int maximum_unknown_frames = 4;
		std::vector<FadeTemplateSample> fade_template;
		std::unordered_map<int, FadeVisibility> visibility_cache;
		std::optional<video_analysis::Reference> reference;
		std::unordered_map<int, video_analysis::Fit> fits;
		auto patch = [&] {
			video_analysis::Patch data;
			for (int y = 0; y < 64; ++y)
				for (int x = 0; x < 64; ++x) {
					auto pixel = frame->Pixel(request.x + x - 32, request.y + y - 32);
					data[y * 64 + x] = .114f * pixel[0] + .587f * pixel[1] + .299f * pixel[2];
				}
			return data;
		};
		auto measure = [&](int n) {
			auto [entry, inserted] = fits.try_emplace(n);
			if (inserted) entry->second = reference->Measure(patch());
			return entry->second;
		};
		auto observe = [&](int n) {
			auto visibility = FadeVisibilityScore(*frame, fade_template);
			if (reference) {
				auto fit = measure(n);
				// A registered, locally consistent template profiles out gain. This
				// separates falling contrast from the spread of a defocused edge.
				if (fit.failure == video_analysis::Failure::None && fit.gain <= 1.12 && fit.gain >= .1)
					return FadeVisibility{.level = fit.gain, .shape_support = fit.gain, .valid = true};
			}
			return visibility;
		};
		auto probe_frame = [&](
							   int frame_number,
							   aegisub::keypoint::ColorMatcher& active_matcher,
							   KeyPointBounds const& active_anchor_bounds) -> ProbeResult {
			auto const status = load_frame(frame_number);
			if (status != KeyPointRangeScanStatus::Success)
				return ProbeResult::FrameUnavailable;

			bool const bounds_match = MatchesKeyPointBoundsWithinTolerance(
				*frame,
				request.x,
				request.y,
				active_matcher,
				active_anchor_bounds,
				request.bounds_tolerance);
			if (reference) {
				auto fit = measure(frame_number);
				if (fit.failure == video_analysis::Failure::None && fit.gain >= .94 && fit.gain <= 1.12 && fit.width > 0) return ProbeResult::Match;
			}
			if (fade_template.size() < 4)
				return bounds_match ? ProbeResult::Match : ProbeResult::Mismatch;
			auto [it, inserted] = visibility_cache.try_emplace(frame_number);
			if (inserted) it->second = observe(frame_number);
			auto const& visibility = it->second;
			if (!visibility.valid)
				return ProbeResult::Unknown;
			double const shape_support = visibility.shape_support;
			if (bounds_match && shape_support > 0.1)
				return ProbeResult::Match;

			// A pale scene can join the foreground's horizontal/vertical color
			// runs without removing the text. Require the original stroke's
			// color and local contrast before continuing across that boundary.
			auto const matching_samples = std::count_if(
				fade_template.begin(), fade_template.end(), [&](auto const& sample) {
					return KeyPointPixelMatches(*frame, sample.foreground_x,
												sample.foreground_y, active_matcher);
				});
			if (matching_samples * 4 >= static_cast<int>(fade_template.size()) * 3 && shape_support >= 0.8)
				return ProbeResult::Match;
			return ProbeResult::Mismatch;
		};

		KeyPointBounds anchor_bounds;
		result.status = probe_anchor_frame(request.frame, matcher, anchor_bounds);
		if (result.status != KeyPointRangeScanStatus::Success)
			return;
		if (request.detect_blur && request.x >= 32 && request.y >= 32 && request.x <= width - 32 && request.y <= height - 32) {
			try {
				reference.emplace(patch());
			}
			catch (std::invalid_argument const&) {
				// A weak or ambiguous reference does not invalidate timing.
				reference.reset();
			}
		}
		// A partially transparent click includes some background color inside
		// the stroke. Allow that variation during calibration, then rebuild a
		// precise core template on the confirmed fully-visible platform.
		fade_template = request.detect_fade
							? BuildFadeTemplate(*frame, request.x, request.y, matcher, 5.0)
							: std::vector<FadeTemplateSample>{};
		auto const anchor_visibility = request.detect_fade
										   ? FadeVisibilityScore(*frame, fade_template)
										   : FadeVisibility{};

		if (request.detect_fade) {
			visibility_cache.reserve(static_cast<size_t>(fade_budget) * 2 + 1);
			visibility_cache.emplace(request.frame, anchor_visibility);
		}
		auto visibility_at = [&](int frame_number, FadeVisibility& visibility) {
			if (cancelled()) return KeyPointRangeScanStatus::Cancelled;
			auto const cached = visibility_cache.find(frame_number);
			if (cached != visibility_cache.end()) {
				visibility = cached->second;
				return KeyPointRangeScanStatus::Success;
			}
			auto const status = load_frame(frame_number);
			if (status != KeyPointRangeScanStatus::Success)
				return status;
			visibility = observe(frame_number);
			visibility_cache.emplace(frame_number, visibility);
			return KeyPointRangeScanStatus::Success;
		};

		int left = request.frame;
		int right = request.frame;
		auto scan_strict_range = [&](
									 int active_anchor_frame,
									 aegisub::keypoint::ColorMatcher& active_matcher,
									 KeyPointBounds const& active_anchor_bounds) -> KeyPointRangeScanStatus {
			// A skipped frame could hide an entire unobservable interval. Fade
			// tracking needs consecutive evidence; legacy color-only scans may
			// still use the caller's coarse step.
			int const scan_step = fade_template.size() >= 4 ? 1 : request.scan_step;
			auto scan_direction = [&](int direction, int& boundary) {
				read_direction = scan_step == 1 ? direction : 0;
				boundary = active_anchor_frame;
				int missing = direction < 0 ? -1 : frame_count;
				int unknown_frames = 0;
				for (int pos = active_anchor_frame + direction * scan_step;
					 pos >= 0 && pos < frame_count; pos += direction * scan_step) {
					auto const probe = probe_frame(pos, active_matcher, active_anchor_bounds);
					if (probe == ProbeResult::FrameUnavailable)
						return KeyPointRangeScanStatus::FrameUnavailable;
					if (probe == ProbeResult::Unknown)
						unknown_frames += scan_step;
					else
						unknown_frames = 0;
					if (probe == ProbeResult::Mismatch || unknown_frames > maximum_unknown_frames) {
						missing = pos;
						break;
					}
					if (probe == ProbeResult::Match)
						boundary = pos;
				}
				unknown_frames = 0;
				for (int pos = boundary + direction;
					 direction < 0 ? pos > missing : pos < missing; pos += direction) {
					auto const probe = probe_frame(pos, active_matcher, active_anchor_bounds);
					if (probe == ProbeResult::FrameUnavailable)
						return KeyPointRangeScanStatus::FrameUnavailable;
					if (probe == ProbeResult::Unknown)
						++unknown_frames;
					else
						unknown_frames = 0;
					if (probe == ProbeResult::Mismatch || unknown_frames > maximum_unknown_frames)
						break;
					if (probe == ProbeResult::Match)
						boundary = pos;
				}
				return KeyPointRangeScanStatus::Success;
			};
			auto const status = scan_direction(-1, left);
			return status == KeyPointRangeScanStatus::Success ? scan_direction(1, right) : status;
		};

		if (request.stage) request.stage(1);
		result.status = scan_strict_range(request.frame, matcher, anchor_bounds);
		if (result.status != KeyPointRangeScanStatus::Success)
			return;

		if (request.stage) request.stage(2);
		constexpr int plateau_samples = 4;
		std::array<double, plateau_samples> full_platform_scores{};
		aegisub::align_video_fade::PlateauReference full_platform_reference;
		if (request.detect_fade && fade_budget > 0 && fade_template.size() >= 4) {
			struct PlateauCandidate {
				bool found = false;
				int frame = -1;
				double level = 0.0;
			};
			PlateauCandidate plateau;
			std::array<int, plateau_samples> calibration_frames{};
			// Search away from the click only until the nearest supported plateau.
			for (int direction : {-1, 1}) {
				read_direction = direction;
				std::array<double, plateau_samples> window{};
				int run = 0, missing = 0;
				for (int offset = 0; offset <= fade_budget; ++offset) {
					int pos = request.frame + direction * offset;
					if (pos < 0 || pos >= frame_count) break;
					FadeVisibility v;
					result.status = visibility_at(pos, v);
					if (result.status != KeyPointRangeScanStatus::Success) return;
					if (!v.valid) {
						run = 0;
						if (++missing > maximum_unknown_frames) break;
						continue;
					}
					missing = 0;
					if (v.level <= anchor_visibility.level * .08 || v.shape_support < .025) break;
					window[run++ % plateau_samples] = v.level;
					if (run < plateau_samples) continue;
					auto sorted = window;
					std::ranges::sort(sorted);
					double level = (sorted[1] + sorted[2]) * .5;
					if (level < .1 || sorted.back() - sorted.front() > std::max(.03, level * .05)) continue;
					// Low spread alone also admits a slow ramp. Continue while
					// the two halves still show a coherent change in brightness.
					double trend = (window[(run - 1) % 4] + window[(run - 2) % 4] - window[(run - 3) % 4] - window[run % 4]) * .5;
					if (std::abs(trend) > .005 * level) continue;
					if (!plateau.found || level > plateau.level) {
						plateau = {.found = true, .frame = pos, .level = level};
						for (int k = 0; k < plateau_samples; ++k) calibration_frames[k] = pos - k * direction;
					}
					break;
				}
			}
			// Refine the initial template on the brightest stable platform. Its
			// core color no longer contains a partially visible background.
			if (plateau.found) {
				// Small score changes are edge/compression noise, not evidence
				// that a fully visible click should move to another scene.
				int const refined_anchor_frame = plateau.level > std::max(
																	 anchor_visibility.level * 1.05, anchor_visibility.level + 0.05)
													 ? plateau.frame
													 : request.frame;
				result.status = load_frame(refined_anchor_frame);
				if (result.status != KeyPointRangeScanStatus::Success)
					return;
				int normalized_y = 0;
				if (NormalizeFrameY(*frame, request.y, normalized_y)) {
					auto const *pixel = GetFramePixel(*frame, request.x, normalized_y);
					aegisub::keypoint::ColorMatcher plateau_matcher(
						pixel[0], pixel[1], pixel[2], tolerance_squared);
					KeyPointBounds plateau_bounds;
					if (CalculateKeyPointBounds(
							*frame,
							request.x,
							request.y,
							plateau_matcher,
							plateau_bounds)) {
						auto plateau_template = BuildFadeTemplate(
							*frame,
							request.x,
							request.y,
							plateau_matcher);
						if (plateau_template.size() >= 4 && (refined_anchor_frame != request.frame || plateau_template != fade_template)) {
							fade_template = std::move(plateau_template);
							visibility_cache.clear();
							result.status = scan_strict_range(
								refined_anchor_frame,
								plateau_matcher,
								plateau_bounds);
							if (result.status != KeyPointRangeScanStatus::Success)
								return;
						}
					}
				}
			}

			if (plateau.found) {
				bool platform_visible = true;
				for (int i = 0; i < plateau_samples; ++i) {
					FadeVisibility sample;
					result.status = visibility_at(calibration_frames[i], sample);
					if (result.status != KeyPointRangeScanStatus::Success)
						return;
					if (!sample.valid) {
						platform_visible = false;
						break;
					}
					full_platform_scores[i] = sample.level;
				}
				if (platform_visible)
					full_platform_reference = aegisub::align_video_fade::BuildPlateauReference(full_platform_scores);
				// A cut changes the antialiased edge's background, so its alpha
				// estimate can shift slightly even on a fully opaque stroke.
				// Still require a temporally flat run when confirming each end.
				full_platform_reference.level_band = std::max(
					full_platform_reference.level_band, full_platform_reference.level * 0.04);
			}
		}

		result.status = KeyPointRangeScanStatus::Success;
		result.left = left;
		result.right = right;
		result.strict_left = left;
		result.strict_right = right;
		result.fade_in_end = left;
		result.fade_out_start = right;

		auto detect_edges = [&] {
			if (!request.detect_fade || fade_budget == 0 || fade_template.size() < 4 || !full_platform_reference.valid)
				return;

			struct DirectionResult {
				bool detected = false;
				int outer_frame = -1;
				int inner_frame = -1;
				double confidence = 0.0;
			};
			auto scan_fade = [&](int boundary, int outward_direction) {
				read_direction = outward_direction;
				DirectionResult direction_result;
				constexpr int plateau_confirmation = plateau_samples;
				constexpr int low_signal_confirmation = 4;
				std::vector<double> inside_scores;
				std::vector<int> inside_frames;
				bool full_signal_run = false;
				// Color tolerance commonly moves the strict boundary several frames
				// into the fade. Continue inward until a real full-visibility plateau
				// is confirmed instead of treating the strict boundary as fade end.
				for (int offset = 0; offset <= fade_budget; ++offset) {
					int const pos = boundary - outward_direction * offset;
					if (pos < left || pos > right)
						break;
					FadeVisibility visibility;
					if (visibility_at(pos, visibility) != KeyPointRangeScanStatus::Success) {
						result.status = KeyPointRangeScanStatus::FrameUnavailable;
						return direction_result;
					}
					// Keep an isolated gap on the frame clock. Neither a gap nor
					// a weak shape on either side can confirm the platform.
					if (!visibility.valid && (inside_scores.empty() || inside_scores.back() < .08)) return direction_result;
					if (!inside_scores.empty() && inside_scores.back() < 0 && visibility.shape_support < .02) return direction_result;
					double const score = visibility.valid ? std::max(0., visibility.level) : -1.;
					inside_frames.push_back(pos);
					inside_scores.push_back(score);
					if (inside_scores.size() >= plateau_confirmation) {
						auto const recent = std::span<double const>(inside_scores).last(plateau_confirmation);
						full_signal_run = aegisub::align_video_fade::FindConfirmedPlateauStart(
											  recent,
											  full_platform_reference,
											  plateau_confirmation) == 0;
						if (full_signal_run)
							break;
					}
				}
				if (!full_signal_run)
					return direction_result;

				std::vector<double> sorted_plateau(
					inside_scores.end() - plateau_confirmation,
					inside_scores.end());
				auto const plateau_middle = sorted_plateau.begin() + sorted_plateau.size() / 2;
				std::nth_element(sorted_plateau.begin(), plateau_middle, sorted_plateau.end());
				double const plateau_level = *plateau_middle;

				std::vector<double> outside_scores;
				std::vector<int> outside_frames;
				int low_signal_run = 0;
				auto ms = [&](int n) { return request.clock ? request.clock->CheckedTimeAtFrame(n) : n; };
				int limit = fade_budget;
				if (request.clock) {
					auto target = static_cast<int64_t>(ms(boundary)) + outward_direction * 2000;
					auto frames = std::abs(static_cast<int64_t>(request.clock->CheckedFrameAtTime(target)) - boundary);
					limit = static_cast<int>(std::clamp<int64_t>(frames, 1, fade_budget));
				}
				int const extended_limit = static_cast<int>(std::min<int64_t>(frame_count, 2LL * limit));
				for (int offset = 1; offset <= limit; ++offset) {
					int const pos = boundary + outward_direction * offset;
					if (pos < 0 || pos >= frame_count)
						break;
					FadeVisibility visibility;
					if (visibility_at(pos, visibility) != KeyPointRangeScanStatus::Success) {
						result.status = KeyPointRangeScanStatus::FrameUnavailable;
						return direction_result;
					}
					if (!visibility.valid) {
						if (outside_scores.empty() || outside_scores.back() < .08 * plateau_level) break;
						outside_scores.push_back(-1);
						outside_frames.push_back(pos);
						low_signal_run = 0;
						continue;
					}
					if (!outside_scores.empty() && outside_scores.back() == -1 && visibility.shape_support < .02) return direction_result;
					double const score = std::max(0., visibility.level);
					outside_frames.push_back(pos);
					outside_scores.push_back(score);
					if (offset == limit && request.clock && limit >= 8 && limit < extended_limit && score > .02 && score < .85 * plateau_level && visibility.shape_support > .01 && outside_scores[offset - 6] > score + .02 && outside_scores[offset - 3] > score)
						limit += std::min(8, extended_limit - limit);
					if (score <= plateau_level * 0.08)
						++low_signal_run;
					else
						low_signal_run = 0;
					if (low_signal_run >= low_signal_confirmation) {
						// Low opacity is still part of the fade. Stop only on a flat
						// background run, not four declining samples near the tail.
						auto const recent = std::span<double const>(outside_scores).last(low_signal_confirmation);
						auto const [minimum, maximum] = std::ranges::minmax_element(recent);
						if (*maximum - *minimum <= plateau_level * 0.01)
							break;
					}
				}
				if (outside_scores.size() < 3 || outside_scores.back() < 0 || outside_scores.back() > .08 * plateau_level)
					return direction_result;

				std::ranges::reverse(outside_scores);
				std::ranges::reverse(outside_frames);
				outside_scores.insert(outside_scores.end(), inside_scores.begin(), inside_scores.end());
				outside_frames.insert(outside_frames.end(), inside_frames.begin(), inside_frames.end());
				std::vector<Observation> points;
				double origin = ms(outside_frames.front());
				for (size_t i = 0; i < outside_frames.size(); ++i) {
					auto value = outside_scores[i];
					points.push_back({.ms = (origin - ms(outside_frames[i])) * outward_direction, .level = std::max(0., value) / plateau_level, .weight = value == -1 ? 0. : 1.});
				}
				auto fit = FitRamp(points, plateau_confirmation, cancelled);
				if (fit.visible < 0) return direction_result;
				direction_result.detected = true;
				direction_result.outer_frame = outside_frames[fit.visible];
				direction_result.inner_frame = outside_frames[fit.full];
				direction_result.confidence = fit.confidence;
				return direction_result;
			};

			if (request.stage) request.stage(3);
			auto const fade_in = scan_fade(left, -1);
			if (fade_in.detected) {
				result.left = fade_in.outer_frame;
				result.fade_in_end = fade_in.inner_frame;
				result.fade_in_detected = true;
				result.fade_in_confidence = fade_in.confidence;
			}

			if (result.status != KeyPointRangeScanStatus::Success) return;
			if (request.stage) request.stage(4);
			auto const fade_out = scan_fade(right, 1);
			if (fade_out.detected) {
				result.right = fade_out.outer_frame;
				result.fade_out_start = fade_out.inner_frame;
				result.fade_out_detected = true;
				result.fade_out_confidence = fade_out.confidence;
			}
		};
		detect_edges();
		if (result.status != KeyPointRangeScanStatus::Success || !reference) return;
		if (request.stage) request.stage(5);
		read_direction = 1;
		for (int n = result.left; n <= result.right; ++n) {
			if (cancelled()) return;
			if (!fits.contains(n)) {
				result.status = load_frame(n);
				if (result.status != KeyPointRangeScanStatus::Success) return;
				measure(n);
			}
			auto fit = fits.at(n);
			if (fit.gain < .12 || fit.gain > 1.12) fit.failure = video_analysis::Failure::Mismatch;
			result.blur.push_back({.frame = n, .ms = request.clock ? request.clock->CheckedTimeAtFrame(n) : n, .fit = fit});
			if (request.progress) request.progress(n - result.left + 1, result.right - result.left + 1);
		}
	};
	run();
	if (cancelled()) result.status = KeyPointRangeScanStatus::Cancelled;
	return result;
}
}
