#include "text_selection_controller.h"

#include <wx/app.h>
#include <wx/frame.h>
#include <wx/textctrl.h>
#include <wx/weakref.h>

#include <iostream>
#include <stdexcept>

class TextSelectionApp final : public wxApp {
	public:
	bool OnInit() override { return true; }
};

wxIMPLEMENT_APP_NO_MAIN(TextSelectionApp);

namespace {
void Require(bool condition, char const *message) {
	if (!condition)
		throw std::runtime_error(message);
}

void NativeSelection() {
	TextSelectionController selection;
	wxWeakRef<wxFrame> frame(new wxFrame(nullptr, wxID_ANY, wxString{}, wxPoint(-32000, -32000), wxSize(600, 200), wxFRAME_NO_TASKBAR));
	auto *text = new wxTextCtrl(frame, wxID_ANY, wxString{}, wxDefaultPosition, wxDefaultSize, wxTE_MULTILINE);
	frame->ShowWithoutActivating();
	selection.SetControl(text);
	text->ChangeValue(wxString::FromUTF8("A\nB"));
	selection.SetSelection(2, 3);
	Require(text->GetStringSelection() == wxS("B"), "selection split the native CRLF");
	text->ChangeValue(wxS("xyz"));
	selection.SetSelection(2, 3);
	Require(text->GetStringSelection() == wxS("z"), "repeated selection used offsets from the previous text");
	selection.SetSelection(1, 100);
	Require(text->GetStringSelection() == wxS("yz"), "selection did not clamp to end of text");

	text->ChangeValue(wxString::FromUTF8("A\xE4\xB8\xAD\xF0\x9F\x98\x80"
										 "e\xCC\x81!"));
	selection.SetInsertionPoint(8);
	Require(text->GetInsertionPoint() == 4, "caret must follow both UTF-16 units of the emoji");
	selection.SetSelection(1, 8);
	Require(text->GetStringSelection() == wxString::FromUTF8("\xE4\xB8\xAD\xF0\x9F\x98\x80"), "wrong CJK/emoji selection");
	selection.SetSelection(11, 8);
	Require(text->GetStringSelection() == wxString::FromUTF8("e\xCC\x81"), "wrong reversed combining selection");
	selection.SetInsertionPoint(12);
	Require(text->GetInsertionPoint() == text->GetLastPosition(), "caret missed end of line");

	text->SetSelection(2, 4);
	wxKeyEvent key(wxEVT_KEY_UP);
	text->GetEventHandler()->ProcessEvent(key);
	Require(selection.GetSelectionStart() == 4 && selection.GetSelectionEnd() == 8, "native selection lost UTF-8 byte offsets");
	selection.SetControl(nullptr);
	text->SetInsertionPoint(0);
	wxMouseEvent mouse(wxEVT_LEFT_UP);
	text->GetEventHandler()->ProcessEvent(mouse);
	Require(selection.GetSelectionStart() == 4 && selection.GetSelectionEnd() == 8, "detached control changed selection");
	Require(frame->Close(), "failed to close native editor");
	wxTheApp->Yield();
	Require(!frame, "native editor survived close");
}
}

int main(int argc, char **argv) {
	wxInitializer wx(argc, argv);
	if (!wx.IsOk() || !wxTheApp->CallOnInit())
		return 1;
	try {
		std::cerr << "RUN unbound destruction\n";
		{
			TextSelectionController unbound;
		}
		std::cerr << "RUN native selection and teardown\n";
		NativeSelection();
	}
	catch (std::exception const& error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
	return wxTheApp->OnExit();
}
