# GacUI dictionary directory Preferences

## Draft and persistence boundary

Interface → Dictionaries path edits the existing `Path/Dictionary` option when
Hunspell is available. The original control name and preview index are retained;
the value is now an XML draft property, not a disabled preview or a second
imperative form reader. The Interface page captures it into `PreferencesOptions`
through the same per-page draft and baseline boundary as the other controls.

The string is kept verbatim, including path tokens, spaces and Unicode. Editing
does not create directories or load a dictionary. Apply persists the path and
establishes a new baseline without closing Preferences. Cancel discards only
unapplied edits; it does not undo an earlier Apply. Reopening loads the persisted
baseline. Confirmed Restore follows the existing immediate-persistence contract
and restores the default `?user/dictionaries` path. Without Hunspell the control
is disabled and the dictionary option is not written or reset by this bridge.

## Existing and future spell-checking sessions

Apply does not rebuild an open modeless spell checker. Its native window,
current dictionary, pending replacement, current word and UTF-16 bookmark stay
intact. Subsequent traversal in that session still uses its original engine.
The next newly opened session constructs its engine from the new directory.

This preserves the shared Hunspell behavior: a path change invalidates the
available-language cache, not the active dictionary engine. Language switching
continues to use the existing backend behavior. No backend reload policy, custom
word storage, document transaction or vendor implementation is changed.

## Reproducible checks

`gacui_dictionary_preferences_http_smoke` uses the production Preferences and
spell-checking commands with real native HTTP controls on an isolated desktop.
Two repository dictionaries deliberately disagree about `wrng`; independent
UTF-16 word positions distinguish an old live session from a new one using the
same language code. The scene also checks raw draft isolation, Apply/Cancel,
whole-configuration changes, native ownership, pending replacement and document
history, then restarts the fixture process against its saved profile.

`gacui_workspace_smoke` joins those same real dictionaries to the combined
Preferences Apply, native visual drag, Save As, ASS reopen and continued Unicode
editing/save workflow. It proves old-session traversal after Apply and new-session
consumption after reopen and continued Save, rather than only persisting a path.
It also guards metadata drafts while modal Preferences disables/re-enables an
owner with a live spell checker, and checks each spell-checker Cancel bookmark
before explicitly repositioning the native caret. See
[workflow acceptance](gacui-workflow-acceptance.md) for exact cases, the
GacUI-specific enabled-state defect and retained evidence. This same-process
workspace chain does not replace the separate restart tests above.

`gacui_preferences_dictionary_process_e2e` exercises the actual headless runtime
and option projection in fresh processes. It checks immediate persistence,
lossless Unicode/token paths, the empty-string boundary, reset to the original
default and preservation of unrelated configuration.

These tests generate configuration, request/state and result artifacts beneath
the configured build directory. They do not establish other platforms,
no-Hunspell runtime behavior or automatic reloading of an already-open session.
