#pragma once

#include <memory>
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
	void BeginRevision();
	void ApplyCompletedWrites();
	void Queue();
};
}
