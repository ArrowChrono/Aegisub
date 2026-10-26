#include "native_entry.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

int CALLBACK WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
	return aegisub::gacui::RunNativeEntry();
}
