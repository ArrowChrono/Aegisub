#include "timing_processor_plan.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <climits>
#include <cstdint>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {
using namespace agi::vfr;
using Clock = std::chrono::steady_clock;
bool stepped = false;

template <class Operation>
void measure(std::string const& name, int repeats, int count, Operation operation) {
	// A driver can alternate two builds case by case without timing process startup.
	if (stepped && std::cin.get() != '\n') throw std::runtime_error("Expected a newline before " + name);
	auto const warm = operation();
	std::array<double, 9> samples;
	for (double& sample : samples) {
		auto const start = Clock::now();
		int64_t sum = 0;
		for (int i = 0; i < repeats; ++i) sum += operation();
		auto const elapsed = std::chrono::duration<double, std::nano>(Clock::now() - start).count();
		if (sum != repeats * warm) throw std::runtime_error("Unstable checksum for " + name);
		sample = elapsed / (repeats * count);
	}
	auto sorted = samples;
	std::ranges::sort(sorted);
	std::cout << name << ',' << sorted[sorted.size() / 2] << ',' << repeats * warm;
	for (double sample : samples) std::cout << ',' << sample;
	std::cout << '\n'
			  << std::flush;
}

void conversions(std::string const& name, Framerate const& rate, std::vector<int> const& ms,
				 std::vector<int> const& frames, int repeats) {
	for (auto const& [mode, suffix] : {std::pair{EXACT, "exact"}, {START, "start"}, {END, "end"}}) {
		measure(name + "/frame/" + suffix, repeats, static_cast<int>(ms.size()), [&] {
			int64_t sum = 0;
			for (int value : ms) sum += rate.FrameAtTime(value, mode);
			return sum;
		});
		measure(name + "/time/" + suffix, repeats, static_cast<int>(frames.size()), [&] {
			int64_t sum = 0;
			for (int value : frames) sum += rate.TimeAtFrame(value, mode);
			return sum;
		});
	}
}

void timing() {
	std::vector<aegisub::TimingProcessorLine> lines;
	std::vector<int> keys;
	for (int i = 0; i < 10000; ++i) {
		lines.push_back({.start = i * 2000 + 90, .end = i * 2000 + 1910});
		keys.push_back(i * 50);
	}
	keys.push_back(500000);
	aegisub::TimingProcessorParameters parameters;
	parameters.keyframes_enabled = true;
	parameters.key_start_after_ms = parameters.key_end_before_ms = 200;
	Framerate const rate(25.0);
	measure("timing/10000", 3, 1, [&] {
		auto const output = aegisub::PrepareTimingProcessor(lines, parameters, rate, keys);
		int64_t sum = 0;
		for (auto const& line : output) sum += line.start.GetMillisecond() + line.end.GetMillisecond();
		return sum;
	});
}
}

int main(int argc, char **argv) {
	std::cout << "case,ns,checksum,s1,s2,s3,s4,s5,s6,s7,s8,s9\n"
			  << std::flush;
	if (argc == 2 && std::string_view(argv[1]) == "--wide") {
		conversions("wide/25", Framerate(25.0), {INT_MIN, INT_MAX, 400000000},
					{INT_MIN, INT_MAX, 53687091, -53687092}, 100000);
		conversions("wide/rational", Framerate(INT64_MAX, INT64_MAX), {INT_MIN, INT_MAX, 1000},
					{INT_MIN, INT_MAX, -1, 1}, 100000);
		return 0;
	}
	stepped = argc == 2 && std::string_view(argv[1]) == "--step";
	if (argc != 1 && !stepped) return 2;
	std::mt19937 rng(0x51de);
	std::vector<int> ms(16384), frames(ms.size());
	for (bool random : {false, true}) {
		for (size_t i = 0; i < ms.size(); ++i) {
			ms[i] = random ? static_cast<int>(rng() % 12000000) : static_cast<int>(i) * 40;
			frames[i] = random ? static_cast<int>(rng() % 360000) : static_cast<int>(i);
		}
		std::string const kind = random ? "random/" : "linear/";
		std::string const cfr = "cfr/" + kind;
		for (auto const& [label, rate] : std::vector<std::pair<std::string, Framerate>>{
				 {"23.976", Framerate(23.976)}, {"24", Framerate(24.)}, {"25", Framerate(25.)}, {"60", Framerate(60.)}, {"120", Framerate(120.)}, {"24000-1001", Framerate(24000, 1001)}, {"30000-1001", Framerate(30000, 1001)}})
			conversions(cfr + label, rate, ms, frames, 128);
		for (int size : {24, 100000}) {
			std::vector<int> table;
			table.reserve(size);
			for (int i = 0; i < size; ++i) table.push_back((i - i / 11) * 40);
			for (size_t i = 0; i < ms.size(); ++i) {
				ms[i] = static_cast<int>((random ? rng() : i * 40) % table.back());
				frames[i] = static_cast<int>((random ? rng() : i) % size);
			}
			conversions("table/" + kind + std::to_string(size), Framerate(table), ms, frames, 16);
		}
	}
	conversions("edges", Framerate({0, 40, 40, 91, 125}), {-1000, -1, 0, 40, 125, 126, 320000},
				{-100, -1, 0, 1, 2, 4, 5, 10000}, 200000);
	timing();
}
