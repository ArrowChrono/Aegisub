#pragma once

#include <memory>
#include <mutex>
#include <thread>

namespace aegisub::gacui {
class SubtitleDocument;

class SaveEveryChange final {
	struct State;
	std::shared_ptr<State> state;
	std::jthread worker;
	static void ApplyCompleted(std::shared_ptr<State> const& state, bool notify = true);

	public:
	explicit SaveEveryChange(SubtitleDocument& document);
	~SaveEveryChange();
	SaveEveryChange(SaveEveryChange const&) = delete;
	SaveEveryChange& operator=(SaveEveryChange const&) = delete;
	class PreparedRevision {
		friend class SaveEveryChange;
		State *state;
		std::unique_lock<std::mutex> lock;
		explicit PreparedRevision(State& state);

		public:
		PreparedRevision(PreparedRevision&&) noexcept = default;
		void Install() noexcept;
	};
	[[nodiscard]] PreparedRevision PrepareRevision();
	void BeginRevision();
	void ApplyCompletedWrites();
	void Queue();
};
}
