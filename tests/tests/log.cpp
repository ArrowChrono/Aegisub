#include <libaegisub/log.h>
#include <main.h>
#include <algorithm>
#include <string>
#include <string_view>

namespace {
std::string LastMessage(char const *section) {
	auto messages = agi::log::log->GetMessages();
	auto found = std::find_if(messages.rbegin(), messages.rend(), [=](auto const& message) {
		return std::string_view(message.section) == section;
	});
	EXPECT_NE(found, messages.rend());
	return found == messages.rend() ? std::string() : found->message;
}
}

TEST(lagi_log, snapshot_and_live_delivery_partition_history) {
	struct Recorder final : agi::log::Emitter {
		std::vector<int> lines;
		void log(agi::log::SinkMessage const& sm) override { lines.push_back(sm.line); }
	};
	agi::log::LogSink sink;
	agi::log::SinkMessage message{};
	message.severity = agi::log::Debug;
	for (int i = 0; i < 251; ++i) {
		message.line = i;
		sink.Log(message);
	}
	auto recorder = std::make_unique<Recorder>();
	auto* live = recorder.get();
	auto history = sink.SubscribeWithSnapshot(std::move(recorder));
	message.severity = agi::log::Info;
	message.line = 251;
	sink.Log(message);
	ASSERT_EQ(250u, history.size());
	for (int i = 0; i < 250; ++i)
		EXPECT_EQ(i + 1, history[i].line);
	EXPECT_EQ((std::vector<int>{251}), live->lines);
}

TEST(lagi_log, oversized_message_is_safely_truncated) {
	ASSERT_NE(nullptr, agi::log::log);
	LOG_W("tests/log/oversized") << std::string(8192, 'x');
	EXPECT_EQ(std::string(2048, 'x'), LastMessage("tests/log/oversized"));
}

TEST(lagi_log, exact_capacity_message_is_preserved) {
	ASSERT_NE(nullptr, agi::log::log);
	LOG_W("tests/log/exact") << std::string(2048, 'y');
	EXPECT_EQ(std::string(2048, 'y'), LastMessage("tests/log/exact"));
}

TEST(lagi_log, empty_message_is_preserved) {
	ASSERT_NE(nullptr, agi::log::log);
	LOG_W("tests/log/empty") << "";
	EXPECT_EQ("", LastMessage("tests/log/empty"));
}
