# Windows keyboard input

The wxWidgets upgrade from 3.3.1 to 3.4.0 in `bd200b3a05` exposed an IME regression.
When the IME is open, [wxMSW lets the keyboard message reach the IME](https://github.com/wxWidgets/wxWidgets/commit/7b8195f5c4498022247088af2594a5fb5fffa2a5)
even after `wxEVT_CHAR_HOOK` handled it. Keep this behavior to prevent IME hangs.
The [event loop](https://github.com/wxWidgets/wxWidgets/commit/2be6b3b24cdcc60a76b555d192d7619e7b6c2e97)
must then consume the matching virtual key before translation for both
`WM_KEYDOWN` and `WM_SYSKEYDOWN`.

Missing `WM_SYSKEYDOWN` lets Alt+1 reach the menu as `WM_SYSCHAR` and leaves
`wxVKBlockedByKeyboardHook` set to `0x31`. A menu without a matching mnemonic
returns [`MNC_IGNORE`](https://learn.microsoft.com/windows/win32/menurc/wm-menuchar),
which makes Windows beep. The stale key can also swallow the next plain `1`.
Keep the fix in the [wxMSW overlay](../../cmake/vcpkg-ports/wxwidgets/msw-ime-alt-shortcuts.patch)
so all shortcut contexts benefit and unhandled menu keys still work.

An Aegisub x64 Release probe ran the same editor and video code with both
wxWidgets 3.4.0 libraries. With the IME open, all four video color shortcuts
(Alt+1 through Alt+4) reached `WM_MENUCHAR` and lost the next matching digit
with the original library. The patched library delivered each command once,
kept the digit and still forwarded Alt+F. The probe called `wxKeyboardHook`
and dispatched the resulting native messages through `wxGUIEventLoop`.
Sending only a synthetic `wxKeyEvent` bypasses both.

Before retiring the patch, test a build linked against the replacement wxWidgets.

1. Bind Alt+1 to `edit/color/primary/pick/video` in Subtitle Edit Box. The default
   opens the color dialog. Load a video, select a subtitle and focus the editor.
2. With the IME open and closed, check that Alt+1 arms the picker once without a
   menu beep, Escape restores editor focus and typing `1` inserts one digit.
3. Check Alt+Down followed by Down and Alt+Left followed by Left. The extra
   system key can be silent but still suppress the next arrow. Native tests
   need `KF_EXTENDED` for the dedicated arrow keys. Without it wxMSW reports
   the numeric keypad variants.
4. Check a handled Ctrl shortcut, an unbound menu mnemonic such as Alt+F in
   English, and IME composition.
