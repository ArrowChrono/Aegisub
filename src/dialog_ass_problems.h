#pragma once

#include "ass_diagnostics.h"
#include "ass_dialogue.h"
#include "ass_file.h"
#include "ass/workspace.h"
#include <wx/dialog.h>
#include <wx/timer.h>
#include <chrono>

class SelectionController;
class AssLanguageActions;
class TextSelectionController;
class wxChoice;
class wxStaticText;
class wxTextCtrl;

class AssProblemsDialog : public wxDialog {
	struct Line {
		int id, row;
		std::string start, end, source;
		std::vector<aegisub::ass::Diagnostic> problems;
		std::optional<uint64_t> buffer;
		Line(AssDialogue const& line, std::string source, std::vector<aegisub::ass::Diagnostic> problems, std::optional<uint64_t> buffer = {});
	};
	struct Item {
		int id;
		aegisub::ass::Diagnostic problem;
		bool operator==(Item const&) const = default;
	};
	struct Scan {
		EntryList<AssDialogue>::iterator next;
		aegisub::ass::EventCapture capture;
		std::vector<Line> rows;
	};
	enum class State { Waiting,
					   Scanning,
					   Complete,
					   Cancelled,
					   Failed,
					   Closed };
	AssFile& file;
	SelectionController& selection;
	TextSelectionController& text;
	AssLanguageActions& editor;
	std::vector<agi::signal::Connection> connections;
	wxTimer debounce{this};
	uint64_t request = 0, document = 0;
	int64_t revision = 0;
	std::vector<aegisub::ass::Target> targets;
	State state = State::Waiting;
	std::optional<Scan> scan;
	size_t processed = 0;
	std::vector<Line> rows;
	std::optional<Line> overlay;
	bool dirty = false;
	int pending = 0;
	std::optional<Item> selected;
	long index = -1;
	class List;
	List *list;
	wxChoice *scope, *level, *target;
	wxButton *previous, *next, *go, *related, *fix, *video, *cancel;
	wxStaticText *status;
	wxTextCtrl *details;
	bool Current(uint64_t token) const;
	void Restart(bool defer, bool retain = false);
	std::vector<aegisub::ass::Diagnostic> Analyze(AssDialogue const& line, aegisub::ass::EventCapture& capture) const;
	bool CanNavigate(long item) const;
	void Batch(uint64_t token);
	void BufferChanged();
	void RefreshList();
	void ShowDetails();
	void Navigate(long item, bool origin);
	void ReviewProblem(bool in_video);
	void Stop(State reason);

	public:
	AssProblemsDialog(wxWindow *parent, AssFile& file, SelectionController& selection, TextSelectionController& text, AssLanguageActions& editor);
	~AssProblemsDialog() override;
	bool Destroy() override;
	void Reload();
	void Step(int direction);
};
