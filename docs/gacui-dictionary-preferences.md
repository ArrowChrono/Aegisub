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
GacUI-specific enabled-state defect introduced in `1f481f5e44` and retained
evidence. That same-process workspace batch is recorded in `c0e1ea1cc`; it does
not replace the separate restart tests above.

`run-gacui-entry-persistence-http-smoke.ps1 -VisualWorkflow` adds a different
acceptance boundary: two actual `AegisubGac` processes reuse one isolated profile
across Preferences, native Drag, Save As and continued Unicode editing. In
process A, Apply preserves the old native spell-check window and pending
replacement; Ignore must still visit `typo` and the second `wrng` at independent
UTF-16 positions. After normal exit, process B opens the saved ASS and a fresh
session must skip `wrng` and select `typo` from the persisted literal Unicode
directory, without changing the clean document/history/source. Cancel preserves
the selection before the same process reopens the ASS and continues editing.
The cancellation/retry batch in `d0a91339a` also changes the native Save As
filename, cancels without changing the unsaved visual state, appends ` Ж😀` and
checks Undo/Redo before retrying Save As. Process B must retain that text and the
same applied dictionary/renderer preferences before adding its ` Ω😀` suffix.
The fifteen-case batch in `c70abcdd7` retains that sequence and adds an accepted
Save As whose final destination replacement is genuinely blocked by a handle
without delete sharing. After the owned application error, process A appends
` 界😀`, checks Undo/Redo, releases the handle and retries the same destination.
Process B must retain both ` Ж😀 界😀` edits and the persisted dictionary/renderer
before its own ` Ω😀` edit. The required evidence ties one real Rename sharing
violation to the native error and failed/successful staging writes. The final
fifteen-case run passed that contract in 41.386 seconds with two distinct
zero-exit entry processes. This validates the replacement-sharing-violation
boundary, not every write failure or an uncommitted-draft Apply failure matrix.
The twenty-case batch at `e795cbcde` additionally retains local ` Δ😀` while
declining a real external reload and overwrite, then rechecks an independently
changed external file during close/save. After refusing that raced save and
cancelling a further close, it appends ` Λ😀` and recovers through Save As to
`recovered-visual.ass`, keeping the external author's second version. Process B
must reopen all local edits from that recovered file and still consume the
persisted dictionary and renderer before adding ` Ω😀`. The canonical
twenty-case direct run passed in 51.031 seconds with two distinct zero-exit
processes; a preceding diagnostic run passed in 48.273 seconds. Six final native
captures and the three-staging-write proof were inspected. Earlier fixture and Controls
timeout attempts remain failed, and a separate existing ExternalChanges
`File.Replace` failure repeated in its single bounded diagnostic replay. That
completed investigation did not identify the owner/root cause and is not a fix
or pass; later successful runs do not resolve the unknown failures.
The current twenty-four-case extension adds a genuine End-time draft without
Enter, close/save application followed by real replacement failure, independent
timing/text Undo/Redo, ` Ψ😀` continuation and unlocked Ctrl+S retry before
process B starts. Its fresh spell-check session must still consume the persisted
directory while the reopened body and End/Duration `.87` survive. Metadata and
Duration fields remain Enter-committed; this timing-only scenario does not change
their semantics or Hunspell reload policy. After integration onto `4db8ba7d9`,
the canonical script run from the original checkout against rebuilt clean
isolated binaries passed all twenty-four cases in 69.778 seconds. Six native
compositions confirmed timing/body persistence. Integrated regressions passed
5/5 CTest targets in 111.435 seconds (116 exact ordered native cases, 31 exact
ordered baseline assertions and 13 expected CLI rejection records), and
independent raw review found no actionable issue. The integrated canonical
scenario ran once and passed; neither it nor those regressions validates
unrelated dirty product changes in the original checkout. The prior isolated
`e795cbcde` canonical run passed
all twenty-four cases in 53.881 seconds, after a deployment-only correction for
missing ignored libass runtime files; the first 23.512-second zero-case failure
is retained. Six native compositions and the five-stage/two-Rename-error proof
were inspected and bound in that prior canonical verified summary. Its isolated
regressions passed 5/5 CTest targets in 166.642 seconds, covering 116 exact
ordered native cases and 31 exact ordered baseline assertions with 13 expected
CLI rejection records. They are not a full C++ unit gate or validation of
another checkout's product edits. The separate finite File.Replace investigation
finished with a repeated failure, diagnostic-startup failure and a later
instrumented pass; its owner/root cause remains unknown, not repaired by that
timing-changing pass.
This is composition acceptance, not a new Hunspell reload-policy fix or a claim
that an existing engine reloads automatically. The initial batch in `2471fe711`
passed eleven cases in 42.150 seconds. The first `d0a91339a` follow-up run passed
thirteen exact ordered cases in 40.876 seconds with two distinct zero-exit
processes. After the review-driven readback change, the final thirteen-case run
passed in 39.787 seconds; the real-entry baseline and native runtime/editor/workspace
regressions also passed. Before the final fifteen-case pass, the first
harness failure preceded the writer, while two later failures came from a
guessed error-button ID despite a real owned error dialog and unchanged sentinel;
a fourth counted a nonclient title-bar button as another acknowledgement.
All four are retained, not classified as product defects. Independent native
and HTTP regressions for that batch passed. The twenty-case batch's native regressions passed
116 cases and the real-entry baseline passed 31 assertions; the independent
ExternalChanges failure is reported separately. See
[real-entry persistence](gacui-entry-persistence.md) for the prior batch's retained
failed attempts, reproduction, build gates and the distinct offscreen-frame/native-capture
evidence boundaries. The existing validation build's optional libplacebo smoke
gate remains OFF, so this scene is invoked directly rather than counted as a
registered CTest pass.

`gacui_preferences_dictionary_process_e2e` exercises the actual headless runtime
and option projection in fresh processes. It checks immediate persistence,
lossless Unicode/token paths, the empty-string boundary, reset to the original
default and preservation of unrelated configuration.

These tests generate configuration, request/state and result artifacts beneath
the configured build directory. They do not establish other platforms,
no-Hunspell runtime behavior or automatic reloading of an already-open session.
