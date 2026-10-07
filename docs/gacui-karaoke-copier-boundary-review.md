# Karaoke timing copier: source-contract and port boundary review

Status: central integration candidate. The historical wx contract below was
reviewed at `331e28637c6feab3f85f3e0f10c613247f5ba176`; subsequent exp-first
Start repairs are recorded separately below. Source-lane checks are not runtime
evidence. The central validation section identifies actual executed gates.

## Reuse boundary

The source command is `tool/time/kanji` (`src/command/tool.cpp:212-220`). It opens
`DialogKanjiTimer`, implemented in `src/dialog_kara_timing_copy.cpp`. There is no
separate `karaoke_match.*` dialog model in this tree: matching lives in
`libaegisub/common/karaoke_matcher.cpp` and its public header.

Reuse `AssKaraoke` directly, without porting its parser, normalization, or ASS
text-block logic. It is already compiled into the shared core (`CMakeLists.txt`),
and the header and implementation have no wx control dependency. Reuse
`agi::auto_match_karaoke` directly; Gac host already links Boost::locale. The Gac
runtime must never link the wx dialog implementation or import its controls.

The only new document boundary required is an atomic, revision-checked,
arbitrary-row text replacement operation. `SubtitleDocument::ReadOnlyFile()` is
borrowed until mutation (`src/ui/gacui/subtitle_document.h:182`); it does not grant
write access. `ApplyText` edits the active/selected rows, not the style-filtered
sequence, and therefore is not a suitable substitute. A lane-owned document
adapter can reuse existing `EnsureHistory`, `UpdateHistoryBookmark`, and
`RecordChange` without modifying shared history algorithms.

## Historical wx behavior at the reviewed base

| Action | Source contract and evidence |
|---|---|
| Styles | Both selectors list script styles; they start blank. Start requires nonempty and different styles. (`dialog_kara_timing_copy.cpp:481-484,573-588`) |
| Scope | Matching scans the full event stream, including comments. Grid selection is irrelevant. Initial first event is accepted by style even if its text is empty; later matches require nonempty raw text. (`573-588,690-710`) |
| Start | Resets both cursors to the first matching styles and clears staged changes. It also clears staged changes after an invalid-style error. (`573-589`) |
| Source input | `AssKaraoke(src)` means `auto_split=false, normalize=true`. A no-k-tag line becomes one syllable. (`313-329`; `ass_karaoke.h:76-80`) |
| Target input | `GetStrippedText()` concatenates only plain ASS blocks; override tags, comments, and drawing blocks are excluded. Target selection uses Boost.Locale character boundaries, not byte or UTF-16 positions. (`331-335`; `ass_dialogue.cpp:GetStrippedText`) |
| Link | Both selected ranges may be zero independently, but not simultaneously. Consumes selected source syllables and target grapheme clusters; then selects one next source syllable and one next target cluster. Auto interpolation runs after successful Link. (`391-412,591-595`) |
| Unlink | Restores the last linked group and selects exactly that group, including an empty side. Does not auto-match. (`415-434,598-601`) |
| Selection | Up/Down change source syllable count; Right/Left change target grapheme count. Both can reach zero. (`355-379,646-657`) |
| Skip source/target | Advances only the corresponding style cursor and resets all links for the current pair. (`604-612`) |
| Previous | Removes the last staged replacement, then independently finds each previous style line; it does not restore the exact earlier pairing after asymmetric skips. Null cursors cannot move backward. (`614-620,707-710`) |
| Accept line | Rejects remaining source syllables, but does not reject remaining target text. Stages a full target-text replacement, then advances both cursors. (`623-634`) |
| Output | Each linked group writes `{\k<sum of source duration in ms / 10>}` and target text. Division truncates. Output always uses `\k`, not source `\kf`, `\K`, `\ko`, or `\kt`; no target formatting survives. (`338-351`) |
| Close | Explicit Close and Escape persist interpolation and apply all staged replacements in one `COMMIT_DIAG_TEXT` commit named `kanji timing`. The in-progress, unaccepted pair is not applied. (`560-570,640-642`) |
| Enter | Links until both remaining-source and remaining-target are zero, then accepts. `GetRemainingDestination` counts the tail after the selected target range, not all unlinked target characters. Therefore Enter may accept while a final target selection remains unlinked once source is empty. (`95-96,658-663`) |
| Missing pair | If either cursor is missing, both are set null and display resets. (`669-681`) |

### Duration and ASS details

`AssKaraoke::SetLine` extends the last syllable if karaoke ends before the line
end, and truncates syllables beyond the line end (`ass_karaoke.cpp:48-89`). Tags
`\k`, `\K`, `\kf`, and `\ko` supply durations in centiseconds converted to
milliseconds. `\K` is normalized to `\kf`; `\kt` introduces an explicit
relative start. Drawings and other overrides remain in `ovr_tags`, not stripped
syllable text (`92-177`). The copier ignores those stored overrides and explicit
starts; it copies duration sums only. Thus a port that simply copies the literal
source k-tag values is not equivalent.

### Interpolation assumptions

`auto_match_karaoke` treats the first unmatched source syllable as romanized
Japanese and target as kana/kanji, but also first tries case/accent-insensitive
character collation. It consumes whitespace, consults the existing kana table,
and guesses kanji grouping from at most three target-character lookahead and up
to five source syllables per target character (`karaoke_matcher.cpp:58-215`). It
is a heuristic selection proposal, not a translation engine or an authoritative
alignment. Invoke it on pair reset and after Link only when interpolation is
selected; Unlink must retain the user's undone selection. Do not introduce NFC
normalization, replacement transliteration, or a second karaoke parser.

## Compatibility differences and accepted protection

1. **Data-loss acceptance:** the user chose confirmation protection, implemented
   first in exp commit `2aedd83a71aeac58a7c0fac5e24a4ab8180f7475`. The Gac-local
   wrapper now mirrors that commit: real Yes/No warning, default No, and only
   explicit Yes may stage a replacement that omits unlinked target text. No
   retains links, selections, pair cursors and stages and restores matching focus.
2. **Title close versus Close:** wx has explicit Close, not Cancel. No close-window
   event binding to `OnClose` is present; whether title-X discards stages is a
   source inference, not dynamically verified. The source port has no extra Cancel button. Title-X discards stages, while
   explicit Close/Escape apply; the native E2E treats these as separate paths.
3. **Start and previous:** the owner approved preserving stages on invalid Start
   and restoring actual prior pairs. Start rejects blank or identical styles before session mutation. Valid Start
   clears stages even when either selected style has no matching events, or
   the Gac backend has an empty event list; both missing cursors use the
   ordinary empty display without an extra notification. Previous stores actual source/target
   indexes and prior stage count for each skip/accept, rather than independently
   scanning style sequences. It removes the acceptance being revisited and
   resets its links for re-timing; it also works from an exhausted sequence.
4. **Empty document / one-sided groups:** wx Start dereferences `Events.begin()`
   without an empty check, and Link forms a string from `match_begin->begin()`
   even when the target iterator is at end. The Gac port must avoid undefined
   behavior while retaining legitimate one-sided groups; it must not patch the
   shared matcher or claim wx dynamic parity without a native test.

## Minimal approved implementation plan

- A Gac-local copier session owns copied source syllables, target text and its
  grapheme boundaries, group ranges, style-filtered event indexes, and staged
  row replacements. No mutable borrowed ASS pointers cross a document change.
- Snapshot document revision at opening and reject the entire commit on mismatch.
  Prepare all replacement strings before any mutation. Deduplicate staged row
  destinations, preserving final replacement semantics. Commit once, preserve
  active/selected identities and metadata, clear only an active changed text
  selection, and use shared Undo/Redo bookmarks.
- An XML/ez resource declares source/target style ComboBoxes, interpolation,
  paired source/target displays, linked-group display, navigation/selection
  controls, Start/Link/Unlink/Skip/Previous/Accept, Help left and minimum-sized
  Close button; no additional Cancel button. Different grid-track groups use nested layouts. Each
  outer row contains the opposite column and full-width cells span the group.
- The Gac adapter owns window lifetime, native controls and event detachments.
  Use existing `KeyboardShortcuts` for all side-effect keys, never `previewKey`
  (it also runs on key-up). Match-display navigation must not hijack ComboBox
  popup or ordinary control navigation. Block owner editing while open and
  restore owner enabled state on every close/error/destruction path.
- Editor registers the existing `tool/time/kanji` command; workspace menu wiring
  uses that command. No source-media state is needed: the wx copier never
  reads video/audio, and line timings come from ASS source events.

## Representative independent E2E acceptance matrix

The eventual HTTP fixture must observe real native control state and document
entries, not call session methods instead of input. Message decisions must
activate real hosted message controls; canned InteractionSink results do not
cover that contract. Each process has a finite total timeout and publishes a
reproducible result JSON, event snapshots, input transcript and captures under
an explicit artifacts directory.

1. A multiline ASS fixture has interleaved source/target/other styles, comment
   events, empty lines, `\kf`/`\ko`/`\kt`, source normalization shorter and
   longer than line length, target override tags, target drawings, combining
   `e` + U+0301, and a non-BMP emoji. Use literal expected full event strings.
2. Select unrelated rows and a noncollapsed active text range before opening.
   Accept several style pairs, including an asymmetric skip, verify no document
   mutation before Close, then exactly one Undo/Redo restores full entries,
   active/selection/bookmark and dirty/history state.
3. Link and Unlink with zero-source and zero-target groups; verify target
   graphemes are not split and that Undo group selection is retained even when
   interpolation is selected. Exercise both down/up counts and native key-up to
   prove no duplicate side effects.
4. Interpolate known romaji/kana pairs, then manually group kanji/Latin text.
   Expected output is literal, including normalized duration and always `\k`.
5. Invoke Accept with remaining source (error), then Enter with one-character
   and long unlinked tails. Verify actual default No via native Enter on the
   message, no staging/advance/implicit zero-duration links, and restored matching
   focus. Close immediately after No must not apply the refused line. Separately
   exercise explicit Yes and No followed by explicit relinking of the whole tail.
6. Stage a row then title-X using its distinct discard policy; verify
   pristine document and owner enabled state. Reopen and prove no stale stages.
7. Change document revision through a fixture-only external operation while the
   dialog is open; Close must report stale-state failure and apply nothing.
8. Empty event stream, missing selected-style rows, end-of-sequence Previous,
   invalid Start and restarts must terminate without undefined behavior.

## Actual checks and unknowns

Read-only source checks completed for the wx dialog, command, shared matcher,
shared karaoke parser, Gac document/history adapter, existing select-lines HTTP
fixture, XML layouts, keyboard manager and codegen CMake integration. Git blame
locates linked-groups-only serialization at `0492fae298`, source-only acceptance
retained by `4f3569b7d9`, Enter's completion gate at `f9e8d89059`, and the count
regression at `80c9f67ce8ea725c4fbc44719c39ba98bf6125ac`. That latter commit changes
`unmatched_destination.size()` to `distance(match_end, destination.end())` in
`aegisub/src/dialog_kara_timing_copy.cpp`, incorrectly excluding the selected but
unlinked range. The repair is exp commit
`2aedd83a71aeac58a7c0fac5e24a4ab8180f7475`; it counts from `match_begin`, requires
confirmation, and repairs Enter ordering without changing shared algorithms.
No shared runtime algorithm was modified in this Gac lane. Compile, clang-tidy,
native HTTP E2E and final visual acceptance remain outstanding. The separate exp
native/unit-test evidence is maintained by the exp session, not rerun or claimed
as verification of this Gac implementation.

## Source implementation and handoff

The Gac-local session owns an event snapshot, copied normalized syllables, original
UTF-8 target grapheme strings, count-based links, actual navigation history and
staged row replacements. Source/Target native selectable text controls show
remaining text and the selected prefix; a separate linked-groups area shows
source/target associations and duration. Side-effect shortcuts use the existing
keydown-only adapter. Popup/ComboBox navigation is not intercepted.

Action enablement is declared in XML using the generated observable properties
HasPair, HasSelection, HasLinks and HasPrevious. C++ publishes only those session
facts; the Link conjunction and the navigation/accept button rules belong to
Enabled-bind expressions. Start and Close retain their always-enabled contract,
including the real invalid-style/no-data notifications. Matching text controls
remain focusable when no pair exists.

Pair resets after Start, successful Accept, Skip Source, Skip Target and Previous
restore target matching focus, including exhausted pairs, like the wx reset
path. Non-transition Link, Unlink and selection refresh do not steal control
focus. The native scenario observes the actual focused control and immediately
sends Right/Enter/Backspace after navigation without clicking the matching field
first. A key-up sequence barrier prevents pre-release state from satisfying that
behavior check, and real action enablement is checked independently.

The event snapshot reserves its dialogue vector before copying each event via
the `AssDialogueBase const&` constructor, preserving Id, Row and all metadata.
Only after construction completes are stable matching pointers populated; that
vector never grows thereafter. It does not use the AssFile or AssDialogue copy
constructors, which allocate fresh global dialogue IDs. The discarded snapshot
must not perturb the next real new-line operation. This is a Gac-only adapter
choice; shared constructors, history and karaoke algorithms are unchanged.
The current corpus does not perform a controlled next-ID comparison, so no
runtime allocator-neutrality pass is claimed. Constructor and consumer evidence
is recorded in the source freeze instead of asserting maximum-file-ID plus one
or adding a global-counter read/reset hook.

### Exp-aligned Enter and acceptance

Remaining target characters are counted from the linked boundary, including the
currently selected range. With source syllables remaining, Enter links the
current group first and accepts only if both sides are now completely linked.
With source exhausted, Enter invokes Accept and its loss confirmation directly;
it never implicitly adds a selected tail as a `\k0` group. Explicit Link still
permits legitimate zero-source or zero-target groups. This distinguishes user
chosen zero-duration links from accidental tail consumption by Enter.

The warning uses the same title and literal message as the exp wrapper:
`Kanji timing` / `The unmatched destination text will be discarded. Accept this
line anyway?`. The Gac-local native dialog-service call supplies `DefaultSecond`
for Yes/No (No), because the existing generic interaction sink always selects
the first button. It runs in the native UI event path and owns the message with
the current copier window, not the disabled main owner. Error/no-data messages
also use the copier-owned notification sink. There is no completion message;
the main owner receives only deferred command-state/focus restoration after the
modal completion callback. Close/Escape/title-X rules are unchanged by this fix.

Explicit Close/Escape invokes the revision-guarded document adapter, then closes.
Native title-X closes without invoking it. The native modal mechanism blocks the
owner; deferred completion restores focus and command state. Interpolation is
persisted on close. The valid owner timing draft is applied before the immutable
opening snapshot; incomplete timing drafts block this command.

The native scenario now types an invalid start-after-end owner timing draft and
verifies a real attempted command remains blocked without a dialog or mutation.
It repairs that draft through native input, verifies preparation occurs before
the copier snapshot, then checks changed source timing and copied karaoke
durations using full independent event literals. Two Undo steps must distinguish
the owner timing transaction from the later copier text transaction. The
`ApplyDraft(false) == false` unchanged-valid-draft case remains a static contract
observation; the fixture does not manufacture a draft flag or external alignment
operation to cover it. Before native Enter chooses default No, the scenario also
observes the actual message-window focused control and requires its label be No.

Fixture ASS margins and every full-event literal use canonical integer fields,
matching `GetEntryData()` serialization; no assertion-side filtering or relaxed
comparison is used. Native target resolution follows the accepted Search/Spell
exact title-and-bounds tuple contract inside the existing finite state deadline,
because the HTTP tree and observation publication are asynchronous. Missing
pending tuples wait within that bound; ambiguous windows and invalid structures
still fail. Exit code zero remains success, and native Escape uses the SDK key
name Esc.

The adapter prepares deduplicated destination flyweights before mutation and
commits only changed text rows once through existing history. A changed active
row loses its old text caret; unrelated active text, selected rows, metadata and
row identities are retained. Shared parser/matcher/history/frame/grid/time code
is unchanged.

### Native E2E artifacts and reproduction

Target: `gacui-karaoke-copier-http-smoke`. CTest: `gacui_karaoke_copier_http_smoke`.
It is included only when the existing Gac automation-trial option is enabled.
The standalone supervisor is
`tests/smoke/run-gacui-karaoke-copier-http-smoke.ps1`; pass the built target via
`-Executable`, a build-local or explicit directory via `-ArtifactsRoot`, and
optionally `-CaptureDialogs`. Default trial port is 8910. The scenario deadline
is 145 seconds, supervisor waits at most 155 seconds before terminating the
process tree, and CTest has a 180-second outer limit.

The wrapper reuses the existing private inactive desktop helper. It does not use
global user input or real clipboard. Outputs include `result.json`,
`supervisor.json`, `requests.jsonl`, native control-tree HTTP responses,
immutable `state-*.json` observations, `final.ass`, profile/config, logs and
optional dialog/message captures. Every subtitle expectation is an independent
literal full event string, not generated by copier/parser output. Only the
fixture's external-mutation F9 key performs a nonproduction operation, to verify
that stale document revisions reject an entire staged commit.

### Actual source checks

- Six fresh C++ outputs generated for both copier and modified workspace XML;
  no GacGen `Errors.txt` was emitted. These are layout compilation checks, not
  a native GUI or C++ build pass.
- New C++/header sources formatted with repository clang-format; modified
  existing C++/headers formatted only at changed ranges.
- PowerShell scenario parsed successfully with no syntax errors.
- Whitespace checks completed for tracked and new source files.
- No configure, dependency/SDK initialization, native build, clang-tidy, test
  execution or visual capture occurred in the source lane.

### Patch manifest

- `CMakeLists.smoke.txt`
- `docs/gacui-karaoke-copier-boundary-review.md`
- `src/ui/gacui/CMakeLists.txt`
- `src/ui/gacui/editor_window.cpp`
- `src/ui/gacui/editor_window.h`
- `src/ui/gacui/karaoke_copier_dialog.cpp`
- `src/ui/gacui/karaoke_copier_dialog.h`
- `src/ui/gacui/resources/karaoke_copier.xml`
- `src/ui/gacui/resources/workspace.xml`
- `src/ui/gacui/subtitle_document.h`
- `src/ui/gacui/subtitle_document_karaoke_copier.cpp`
- `src/ui/gacui/workspace_layout.cpp`
- `tests/smoke/fixtures/gacui/karaoke-copier.ass.in`
- `tests/smoke/fixtures/gacui/karaoke-copier-empty.ass.in`
- `tests/smoke/gacui_karaoke_copier_http_smoke.cpp`
- `tests/smoke/run-gacui-karaoke-copier-http-smoke.ps1`

## Exp-first Start boundaries and central integration

Invalid Start formerly discarded previously accepted replacements: the
unconditional stage clear introduced by `a29fcb2d47cddb5eee110612e75d076709f468f4`
remained in the later rewrite. Exp commit
`35cb0e31202f4fa1b2c63641699b948499ecf5e4` moves it into the valid-style path,
and is imported independently. Exp commit
`b771451fb7fff2b120eaed02c444d4465f5afaa4` protects the empty Events boundary
without an extra error. Normal wx loading inserts a default dialogue; its
empty-file E2E is not a reproduction of a truly empty Events container.

The Gac session mirrors both contracts. Its immutable snapshot uses reserved
dialogue-base copies, preserving IDs without consuming the shared ID allocator.
XML owns action enablement. Pair transitions restore matching focus, while
selection and link/unlink refreshes do not steal it.

The native fixture reloads through the production Open command and loader, not
a direct document replacement. Dirty reloads use the real native discard
confirmation. Direct replacement had bypassed the editor's document projection
and left Next disabled after an empty file; this was a fixture setup violation,
not evidence of a production navigation bug.

The automation service was subsequently disabled again; the production
RelWithDebInfo `AegisubGac` target rebuilt successfully with Hunspell retained.

### Actual central gates

Final frozen `AegisubGac` and `gacui-karaoke-copier-http-smoke` build passed
in RelWithDebInfo, with Hunspell enabled and the opt-in automation service.
The freshly executed native HTTP run
`build-gacui/artifacts/gacui-karaoke-copier-http-373b1278d74940ec9fc15456f59fb35e`
passed all nine assertion groups, exited normally, and finished in 38.0 seconds.
Its supervisor records an inactive isolated desktop, no global input and no
real clipboard access. Actual matching, warning and empty-pair screenshots were
reviewed, not substituted with source-lane or older captures.

The scenario covers Unicode/one-sided groups, explicit loss confirmation and
default No, pair-transition focus, rejected Start preservation, valid unused
style reset, empty backend Start, single text transaction, Undo/Redo bookmarks,
owner timing preparation and stale revision rejection. It saves and compares
full literal ASS event oracles. Keyboard and request waits remain bounded.

Fresh related Editor, Timing and Document Ops targets were rebuilt and their
three CTests passed. After both exp imports, the local wx host and complete
`test-aegisub` target passed: 2,825 cases, 2,789 passed and 36 existing
configuration skips. Separate `build-tidy` runs covered the five changed CPPs;
no new owned modernize/performance findings were introduced. Existing warnings
in unchanged code are not reported as newly fixed.

Not covered: additional DPI settings, owner destruction while a native
confirmation is active, audible bell output, Help browser navigation, or all
possible style/ASS parser inputs. The exp empty-container protection is not
claimed to have a user-reachable wx native reproduction.
