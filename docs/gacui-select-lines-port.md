# GacUI Select Lines port

The unmerged [UI-07 candidate](gacui-default-tool-menus.md) now adds the default
menu entry through the existing command/owner. Its focused Windows GUI cases pass;
the older entry-scope evidence below is not reused as a candidate pass.

The production `tool/line/select` command opens a single modeless Select window.
The owner remains editable; invoking the command again raises the same window.
This follows `DialogManager::Show` in `src/dialog_manager.h`, not the modal
dialog pattern used by Script Properties or Resample.

At source `a69b80fc5`, that registration is reachable through configured command
dispatch/Commands Bar, but there is no default Subtitle-menu mount, main-toolbar
slot or default chord for it. Dialog implementation is not default wx menu
parity. This remaining affordance is tracked in the
[migration ledger](gacui-migration-ledger.md#workspace-commands-and-window-behavior).
The native evidence below retains its original fixture/entry scope.

## Shared behavior and boundaries

`src/ui/gacui/subtitle_document_selection.cpp` calls `MakeSubtitleMatcher` directly.
`SearchReplaceEngine::GetMatcher` is an inline forwarding wrapper around this
same matcher. The host does not depend on the wx search engine or copy its regex,
case folding, NFC normalization, exact-match, or field-access semantics.

Text, Style, Actor and Effect searches support Exact, Contains and Regular
Expression modes, match case, inverted matching, and dialogue/comment eligibility.
Turning off the last eligibility checkbox selects the other checkbox, as in wx.
The four selection actions are Set, Add, Subtract and Intersect.

Matching and set construction finish before the existing document selection
transaction applies the plan. Empty selections keep the active line. A nonempty
selection excluding the active line chooses the first dialogue in wx's pointer
identity ordering rather than assuming the first current grid row. Selection
updates preserve document content, dirty state and edit history; their bookmark
changes go through `SubtitleDocument::ApplySelection`.

Apply leaves the window open. OK applies and then closes. Cancel, Escape, native
close and destruction persist all eight existing `Tool/Select Lines` options,
without applying the unapplied query. Apply/OK read the current document, including
edits made through the modeless owner, rather than rejecting a stale revision.
An unchanged active line refreshes grid/state without reloading body, metadata or
staged timing. A changed active line follows normal editor selection refresh.

The shared matcher throws a standard Boost regex exception for invalid patterns.
Apply and OK show the host notification and retain the Select window. The legacy
wx `Process` handler's separate `agi::Exception` branch silently returns, closing
only for OK; the port preserves that branch. The zero-count informational message
and nonzero selection status use the wx action-specific wording.

## Repeatable HTTP E2E

Configure the existing GacUI build with `WITH_SMOKE` and
`AEGISUB_GACUI_AUTOMATION_TRIAL` enabled, then build the
`gacui-select-lines-http-smoke` target. From the repository root:

```powershell
tests/smoke/run-gacui-select-lines-http-smoke.ps1 `
    -Executable build-gacui/RelWithDebInfo/gacui-select-lines-http-smoke.exe `
    -ArtifactsRoot build-gacui/artifacts -Port 8896 -CaptureDialogs
```

The runner uses the existing private inactive desktop helper, the actual HTTP
WindowsAutomationService, native window/control IDs and observed control bounds.
It drives the production EditorWindow command and production dialog. There is no
global input or real clipboard dependency. The supervisor has a 90-second total
budget (worker termination begins at 85 seconds), the scenario has a 75-second
deadline, and each HTTP request/state wait has a five-second bound.

`tests/smoke/fixtures/gacui/select-lines.ass.in` provides eight independent event
literals with noncontiguous selection, comments, mixed case, Unicode fields and
distinct metadata. The scenario supplies explicit expected row sets for all four
fields/actions, regex and inverted queries, eligibility fallback and empty sets.
Active-line expectations use an independently observed identity ordering. Full
events, history/dirty state, bookmarks, final saved ASS and all persisted options
are checked; the script does not call the production matcher to derive an oracle.
The owner timing input/body caret scenario checks that selection-only expansion
and contraction retain the actual staged timing, caret and unchanged Text, Actor
and Effect fields. This is real owner timing-box/body-caret keyboard input, not
coverage of staged body or metadata drafts. The separate external fixture button
calls the real document `SelectMouse` and `ApplyMetadata` methods; it verifies
current-row matching after document changes, not actor-editor keyboard entry.

Invalid-regex checks observe the actual SDK view-model title, full text, error
icon, request-active flag, created/returned counters and selected-result button.
The stock hosted OK control has a passive Clicked listener. Native geometry-based
OK input must generate exactly one such event, return `SelectOK` from the real
dialog service and leave the view model with the matching result. The runner
checks the installed Boost unmatched-parenthesis diagnostic rather than accepting
any transient notification window. Native-close checks preserve complete events,
selection, active/bookmark, revision and history while persisting all eight
independently specified options.

The timer observer only reads state, cached geometry and controls, then publishes
JSON snapshots. It does not flush dispatch, force layout or capture screenshots.
Screenshots are taken only by an explicit unmodified F10 key handler, and their
completion count advances after capture succeeds. `-CaptureDialogs` requests a
capture through that native input path; the default run does not capture.

Every run emits a unique artifacts directory with `supervisor.json`, `result.json`,
HTTP request/response trace, numbered state snapshots, stdout/stderr, final ASS,
the isolated profile/config, and `fixture-result.txt`. Explicit captures add BMPs.

## Source-lane verification

The resource was generated in a private build-local directory with
`cmake/RunGacuiCodegen.cmake`; fresh generated outputs and the codegen stamp were
validated. New C++ sources were formatted with the repository `.clang-format`.
The runner parsed successfully with the PowerShell AST parser.

The final ez layout was checked against the current SDK
`vendor/gacui/Import/GacUI.cpp` BuildLayout preparation rules: outer rows contain
direct opposite-axis columns, single-span shared columns use a consistent
Percentage option, and independently sized horizontal groups are isolated in
nested payload layouts. No SDK or tool cache was initialized or modified.

These checks validate source generation and static structure only. They do not
claim a successful runtime layout, target build, clang-tidy analysis, C++ unit
test run or HTTP E2E execution. The integrated checks below provide acceptance for the covered merged behavior.

The HTTP scenario does not cover destructor teardown, asynchronous close/reopen
races, Enter activation or Help navigation. It does not establish body/metadata
draft behavior merely from the callback's active-changed flag.

## Integrated acceptance

The merged normal RelWithDebInfo AegisubGac, Select Lines HTTP producer, Editor
and Document Ops producers build successfully. The Gac host compiles the existing
shared subtitle matcher and declares its Boost.Locale dependency explicitly;
the shared matcher implementation and time arithmetic are unchanged.

The captured representative HTTP scene passes through real hosted input, including
all four fields/actions, noncontiguous selection, Unicode NFC, regex/case/inversion,
dialogue/comment eligibility, empty results, actual SDK error message decisions,
modeless timing draft/caret preservation and persisted options. The complete saved
ASS oracle permits only the explicit external owner actor edit. The actual form
bitmap was reviewed for complete, unclipped controls. Fresh captured evidence is
under build-gacui/artifacts/gacui-select-lines-http-c5a72dffa77f4e4783197feed2924a4f;
114 JSON files and 376 request records passed strict parsing.

The registered Select Lines HTTP, Editor and Document Ops cases pass (3/3). A fresh
bounded inactive-desktop full C++ gate reports 2825 cases, 2789 passes, 36 existing
skips and no failures/errors. All four changed CPP files ran separate-database
clang-tidy; generated resource headers were supplied from the accepted build.
New modernize/performance findings were corrected without suppressions.

These results do not remove the coverage limits above. In particular, open-dialog
owner destruction, asynchronous close/reopen races, Enter and Help remain outside
the representative scenario. Source-lane generation evidence is separately
retained as a hash-verified archive, not presented as runtime proof.

## Visual alignment correction

The initial port commit 635a6c66e incorrectly placed the four In Field choices
in separate ez rows, despite wx using its default horizontal radio-box layout.
Its percentage-sized button columns and oversized preferred input width also
expanded the standard button row and window unnecessarily.

The form now places Text/Style/Actor/Effect in one row and uses minimum-sized
standard buttons with Help on the left and OK/Cancel/Apply on the right. The
preferred window width is 380 DIP rather than 510; matching and selection
semantics are unchanged. Fresh native captures are 475 by 593 pixels on the
validation desktop, compared with the previous 637 by 697 capture. The actual
bitmap was reviewed for group arrangement, button order, spacing and text fit.
The representative HTTP scene now also verifies one nonoverlapping field row
and compact button geometry without asserting fixed pixel coordinates.

Captured evidence: build-gacui/artifacts/gacui-select-lines-http-5e704d1493924790ac632262982aa7ed.
The registered HTTP layout gate also passes with the added geometry checks;
latest trace: build-gacui/artifacts/gacui-select-lines-http-da9c20d0475a4646b7d160dbd611ddad.
