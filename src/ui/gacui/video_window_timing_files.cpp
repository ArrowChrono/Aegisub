#include "video_window.h"
#include "localization.h"

#include "options.h"

#include <libaegisub/fs.h>
#include <libaegisub/keyframe.h>
#include <libaegisub/vfr.h>

#include <stdexcept>

namespace aegisub::gacui {

void VideoWindow::OpenTimecodes() {
	RunAction([this] {
		agi::OpenFileDialogRequest request;
		request.title = _("Open Timecodes File");
		request.option_name = "Path/Last/Timecodes";
		request.wildcard = _("All Supported Formats (*.txt)") + "|*.txt|" + _("All Files (*.*)") + "|*.*";
		auto path = files->RequestOpenFile(request);
		if (path.empty())
			return;
		LoadTimecodesFile(path);
	});
}

void VideoWindow::LoadTimecodes(agi::fs::path const& path) {
	RunAction([this, &path] { LoadTimecodesFile(path); });
}

void VideoWindow::LoadTimecodesFile(agi::fs::path const& path) {
	if (before_source_change)
		before_source_change();
	try {
		session->LoadTimecodes(path);
	}
	catch (agi::fs::FileSystemError const&) {
		if (config::mru)
			config::mru->Remove("Timecodes", path);
		throw;
	}
	catch (agi::vfr::Error const& error) {
		if (config::mru)
			config::mru->Remove("Timecodes", path);
		throw std::runtime_error(FormatTr("Failed to parse timecodes file: {}", error.GetMessage()));
	}
	if (config::mru)
		config::mru->Add("Timecodes", path);
}

void VideoWindow::SaveTimecodes() {
	RunAction([this] {
		agi::SaveFileDialogRequest request;
		request.title = _("Save Timecodes File");
		request.option_name = "Path/Last/Timecodes";
		request.wildcard = _("All Supported Formats (*.txt)") + "|*.txt|" + _("All Files (*.*)") + "|*.*";
		auto path = files->RequestSaveFile(request);
		if (path.empty())
			return;
		session->SaveTimecodes(path);
		if (config::mru)
			config::mru->Add("Timecodes", path);
	});
}

void VideoWindow::CloseTimecodes() {
	RunAction([this] {
		if (before_source_change)
			before_source_change();
		session->CloseTimecodes();
	});
}

void VideoWindow::OpenKeyframes() {
	RunAction([this] {
		agi::OpenFileDialogRequest request;
		request.title = _("Open keyframes file");
		request.option_name = "Path/Last/Keyframes";
		request.default_extension = "txt";
		request.wildcard = _("All Supported Formats (*.txt, *.pass, *.stats, *.log)") + "|*.txt;*.pass;*.stats;*.log|" + _("All Files (*.*)") + "|*.*";
		auto path = files->RequestOpenFile(request);
		if (path.empty())
			return;
		LoadKeyframesFile(path);
	});
}

void VideoWindow::LoadKeyframes(agi::fs::path const& path) {
	RunAction([this, &path] { LoadKeyframesFile(path); });
}

void VideoWindow::LoadKeyframesFile(agi::fs::path const& path) {
	if (before_source_change)
		before_source_change();
	try {
		session->LoadKeyframes(path);
	}
	catch (agi::fs::FileSystemError const&) {
		if (config::mru)
			config::mru->Remove("Keyframes", path);
		throw;
	}
	catch (agi::keyframe::Error const& error) {
		if (config::mru)
			config::mru->Remove("Keyframes", path);
		throw std::runtime_error(FormatTr("Failed to parse keyframes file: {}", error.GetMessage()));
	}
	if (config::mru)
		config::mru->Add("Keyframes", path);
}

void VideoWindow::SaveKeyframes() {
	RunAction([this] {
		agi::SaveFileDialogRequest request;
		request.title = _("Save keyframes file");
		request.option_name = "Path/Last/Keyframes";
		request.default_extension = "key.txt";
		request.wildcard = _("Text files (*.txt)") + "|*.txt";
		auto path = files->RequestSaveFile(request);
		if (path.empty())
			return;
		session->SaveKeyframes(path);
		if (config::mru)
			config::mru->Add("Keyframes", path);
	});
}

void VideoWindow::CloseKeyframes() {
	RunAction([this] {
		if (before_source_change)
			before_source_change();
		session->CloseKeyframes();
	});
}

}
