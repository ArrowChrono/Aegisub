// Copyright (c) 2014, Thomas Goyne <plorkyeran@aegisub.org>
//
// Permission to use, copy, modify, and distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
// WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
// MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
// ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
// WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
// ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
// OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
//
// Aegisub Project http://www.aegisub.org/

#pragma once

#include <memory>

#include <libaegisub/signal.h>

class AudioBox;
class AudioKaraoke;
class BaseGrid;
class DialogManager;
class FrameMain;
class SecondarySubtitleSession;
class SubsEditBox;
class VideoDisplay;
class VisualGuideController;
class PlaneEditingSession;
class wxWindow;

namespace agi {

struct ContextUiState {
	wxWindow *parent = nullptr;
	wxWindow *previousFocus = nullptr;
	wxWindow *videoSlider = nullptr;
	AudioBox *audioBox = nullptr;
	AudioKaraoke *karaoke = nullptr;
	BaseGrid *subsGrid = nullptr;
	SubsEditBox *subsEditBox = nullptr;
	std::unique_ptr<DialogManager> dialog;
	FrameMain *frame = nullptr;
	VideoDisplay *videoDisplay = nullptr;
	std::shared_ptr<SecondarySubtitleSession> secondarySubtitleSession;
	std::shared_ptr<VisualGuideController> visualGuideController;
	std::unique_ptr<PlaneEditingSession> planeEditor;

	ContextUiState();
	~ContextUiState();
};

struct ContextUiSession {
	wxWindow *&parent;
	wxWindow *&previousFocus;
	wxWindow *&videoSlider;
	AudioBox *&audioBox;
	AudioKaraoke *&karaoke;
	BaseGrid *&subsGrid;
	SubsEditBox *&subsEditBox;
	std::unique_ptr<DialogManager>& dialog;
	FrameMain *&frame;
	VideoDisplay *&videoDisplay;
	std::shared_ptr<SecondarySubtitleSession>& secondarySubtitleSession;
	std::shared_ptr<VisualGuideController>& visualGuideController;
	std::unique_ptr<PlaneEditingSession>& planeEditor;

	explicit ContextUiSession(ContextUiState& state);
};

struct ConstContextUiSession {
	wxWindow *const& parent;
	wxWindow *const& previousFocus;
	wxWindow *const& videoSlider;
	AudioBox *const& audioBox;
	AudioKaraoke *const& karaoke;
	BaseGrid *const& subsGrid;
	SubsEditBox *const& subsEditBox;
	std::unique_ptr<DialogManager> const& dialog;
	FrameMain *const& frame;
	VideoDisplay *const& videoDisplay;
	std::shared_ptr<SecondarySubtitleSession> const& secondarySubtitleSession;
	std::shared_ptr<VisualGuideController> const& visualGuideController;
	std::unique_ptr<PlaneEditingSession> const& planeEditor;

	explicit ConstContextUiSession(ContextUiState const& state);
};

}
