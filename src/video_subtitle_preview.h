#pragma once

#include "ass_file.h"
#include <cstdint>

namespace aegisub::path_layout {
struct Change;
}

struct PreviewLease {
	void const *owner = nullptr;
	std::uint64_t generation = 0;
	bool operator==(PreviewLease const&) const = default;
};

// Host-thread state. Update borrows its track and rows until the next mutation.
class VideoSubtitlePreview {
	public:
	enum class Result : std::uint8_t { Updated,
									   Unchanged,
									   Busy,
									   Unavailable };
	using Changes = std::span<aegisub::path_layout::Change const>;
	struct Request {
		AssFile const *document;
		void const *owner;
		void const *interaction = nullptr;
	};
	struct [[nodiscard]] Update {
		Result result;
		AssFile const *track = nullptr;
		AssDialogueCommitSpan rows = {};
	};
	PreviewLease Lease(void const *caller) const { return caller && caller == lease.owner ? lease : PreviewLease{}; }
	[[nodiscard]] bool Busy(Request request, bool bypass = false) const;
	[[nodiscard]] AssFile const *Copy() const { return copy.get(); }
	Update Replace(Request request, std::unique_ptr<AssFile> track);
	Update Line(Request request, AssDialogue const& line, std::string const& text);
	Update Layout(Request request, Changes changes, bool split, bool retain_source, bool bypass);
	static std::unique_ptr<AssFile> LayoutCopy(AssFile const& file, Changes changes, bool split, bool retain_source);
	Update Release(AssFile const *document, PreviewLease expected);
	Update Interrupt(AssFile const *document, void const *caller);
	void Invalidate();

	private:
	enum class Kind : std::uint8_t { Full,
									 Layout,
									 Clip };
	std::unique_ptr<AssFile> copy;
	PreviewLease lease;
	Kind kind = Kind::Full;
	AssDialogue *line_row = nullptr; // Borrowed from copy for consecutive edits of one line.
	std::vector<AssDialogue const *> changed;
	Update Install(void const *caller, std::unique_ptr<AssFile> track, Kind type, AssDialogue *line = nullptr);
};
