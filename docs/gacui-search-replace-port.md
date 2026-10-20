# GacUI Find and Replace port

## Production boundary

`subtitle/find`, `edit/find_replace`, `subtitle/find/next` and
`subtitle/find/all` are wired to the actual EditorWindow command registry and
existing Edit menu controls. Opening stops video playback. Find and Replace share
one owner-local modeless window; repeated commands raise it and change its shape
without disabling the editor. Find starts from the active body's actual selected
UTF-16 range, including supplementary characters. Replace-only controls are hidden
in Find mode. Closing retains the last attempted nonempty query for the
production Find Next/All commands. Find All reopens the result surface when needed.

Native Return in the find editor invokes Find Next; Return in the replacement
editor invokes Replace Next. Native button activation is left to the controls.
Escape closes the window. Application side effects run through KeyboardShortcuts,
which dispatches only key-down before the control default; no previewKey command
handler is installed. Combo list activation retains normal popup selection input.

The form comes from `src/ui/gacui/resources/search_replace.xml`. Differently sized
column grids are nested, and outer rows carry columns rather than sharing tracks
with unrelated inner layouts. Field choices and row-scope choices each occupy their
own horizontal row. Search and replacement input pairs are above the vertical
options; operation buttons retain their vertical wx order. Field/scope groups are
stacked beside the checked-style list. Help is left aligned and all standard
buttons have compact minimum widths.

## Shared algorithms and host-local transactions

`SubtitleDocument::SearchReplace` calls MakeSubtitleMatcher,
MakeSubtitleMatchEnumerator, FindInLine and ReplaceInLine directly. It does not
link the wx engine or rewrite the shared NFC, ICU/Boost regex, tag mapping,
replacement expansion, time formatting, exact matching, grid selection or history
algorithms. `text_offsets.h` extracts the existing GacUI ByteOffsetOf/TextOffsetOf
implementation unchanged, so matcher byte ranges and editor/history UTF-16
bookmarks use the same conversions as the existing tag editor.

Text, Style, Actor and Effect retain the shared case, regex, Unicode-escape,
comment, checked-style and override-tag semantics. Empty checked styles search
all styles. All actions read current document contents, not a stale dialog-entry
snapshot. Invalid patterns reach the actual host error notification.

Find Next starts at the end of the active body selection; non-text fields search
from the next row. It traverses at most one circular row pass, retaining wx's
exclusion of the original active-row prefix. Selected-only Next retains the full
selected set only when it contains more than one row. The singleton relaxation is
intentional wx behavior from `0a34a5fc94`, rather than an accidental matcher
change. FindAll and ReplaceAll always apply selected-only scope, including a singleton or
an empty selected set.

Replace Next only replaces an already selected body match; an unselected body
match is selected first. Non-text replacements apply to the first match on the
active eligible row. A replacement is one history transaction, never a coalesced
live body edit. A changed replacement publishes its file commit, revision, history
and CommitDetails exactly once immediately after the field write, before any
subsequent matcher call. The new entry initially bookmarks the inserted Text range;
the pre-edit entry retains the selected original range. A later-row regex runtime
exception therefore cannot leave an untracked field mutation. The query refreshes
the owner once if an error follows a real revision change, then shows the original
SDK diagnostic. The subsequent match updates the history entry's post-edit row and
UTF-16 bookmark, while Undo restores the pre-edit selection. If no later hit
exists, the inserted range remains selected. Replace All prepares replacement
copies and reports for every eligible row, including aggregation and range validation,
before publishing any field mutation,
then records one transaction for all changed rows. Identity, order and starting
selected rows are retained. Matching replacements that do not change field bytes
do not manufacture a dirty/history entry.

Before a dialog action the editor validates its current input and commits any
valid staged timing draft via its existing ApplyDraft path. Invalid/incomplete
owner input or another modal operation blocks the action. The owner and dialog
remain independent modeless input surfaces. The query and successful replacements
are not implicitly reapplied on close.

## Imported exp-first search fixes

The three independent wx fixes were validated on exp and imported before
accepting this port: `da1342a03` checks comment/style eligibility before an
active ReplaceNext write, `7785cffac` prepares all ReplaceAll fields before
publishing live changes, and `a001a9634` continues FindNext after a zero-width
regex match. Their commit messages retain the root causes and introducer chains.

Gac FindNext uses the shared narrow matcher overload with the preceding empty
match's `search_end`, in searchable NFC/tagless byte coordinates. The original
field `end` separately validates current UTF-16 caret continuity. A same-position
nonempty alternative remains eligible; a new row restores the ordinary matcher.
The operation still returns at its first hit rather than enumerating an entire
line, so an unrelated later regex runtime error cannot invalidate that hit.
Content, active/selected-row revision, actual body selection and query changes
invalidate continuity. A text-selection signal handles moving away and back
between search requests, not just comparing the final caret position.

ReplaceNext deliberately keeps wx's existing zero-width positioning rather than
using this FindNext continuation or advancing a codepoint. Gac no-op replacement
still does not manufacture a dirty/history entry. wx already commits a changed
active replacement before subsequent matching: Gac's immediate RecordChange
ports that existing contract, not a missing wx Undo/Commit fix.

The active-outside-selected engine authority gap remains outside these verified
wx fixes; supported UI reachability was not established. Find's intentional
singleton relaxation from `0a34a5fc94` remains unchanged.

## Independent Search Results parity

**TOOL-02 frontend boundary:** replacement reports now aggregate by subtitle line,
matching wx `436c44b40`. `AggregateReplacementLines` in the shared report module
owns ordered fragment joining, complete final-field construction and original/final
UTF-8 ranges. Both wx and Gac consume it; the Gac frontend does not introduce a
second replacement engine or a copy of the aggregation algorithm. Find reports
remain one row per hit. The [migration ledger](gacui-migration-ledger.md#tools-dialogs-scripts-and-export)
tracks the feature and its current integration evidence separately.

The Gac regression was introduced by `6543ba553`, whose report constructor
ported the earlier per-hit `c53971b9b` / `38aae62dc` design and called
`ReplacedLineText` for every replacement. That shape duplicated one subtitle's
context and showed isolated substitutions even though `ReplaceInLine` had already
produced the correct combined field. The existing wx correction `436c44b40` kept
its aggregation in the wx dialog; extracting that knowledge to the shared report
module lets the Gac frontend use the same report contract.

Find All and Replace All open a separate owner-local, resizable modeless Search
results / Replace results window. A new nonempty All report replaces the old one;
an empty All dismisses it. Closing the query does not close the report. Closing
the report detaches its document listener and returns focus only to a still-visible
query, then releases the closed report on the owned main queue after its native
close event unwinds. The cleanup is bound to the query lifetime and cannot delete
a newer open report. Last-query Find All can show a report while the query remains closed.

The XML `search_results.xml` mounts a virtual Detail list. Find columns are Line
number, Start, Style, Match and Context; Replace adds Replacement and Replaced
line. Headers resize individual columns; report order remains fixed. The wx source
uses only COL_RESIZABLE, not SORTABLE, so no new sorting is introduced. Row and
column rules and multi-selection use the native list. Context highlights the
original ranges in orange; Replaced line highlights all final replacement ranges
in green, against the complete final field. Match and Replacement retain ordered
fragments separated by ` | `. Status counts actual replacements, not report rows;
the re-edited suffix counts subtitle rows.
Background markers are painted before the existing ellipsized text, with clipped
ranges and a three-pixel zero-width marker. Matcher byte ranges use the existing
UTF-16 conversion before DirectWrite glyph-range measurement. Only visible styles
are realized; no per-hit control tree is materialized for the complete report.

DisplayHit freezes original field text and original ranges independently of mutable
live Context/ranges. Find reports use shared RecomputeLineHits against their frozen
query, by captured hit appearance order: missing matches remain as individually
greyed rows, extra newly matching occurrences do not grow the report. Metadata and
Context are refreshed even on grey rows. A later ordinary edit can recover an
orphaned hit. Unreported changed lines are ignored. Replace reports never re-run
substitution; they retain historical joined match/replacement/complete-after data,
refresh live Context and metadata, and grey only the edited subtitle row.

A Gac-only post-publication CommitDetails notice carries the existing commit type
and exact changed-line span. RecordChange publishes after file/history/rows are
ready; Load, Adopt and RestoreHistory publish COMMIT_NEW after rebinding/restoring
rows and bookmarks. The three direct font-preview commit paths also publish their
exact affected lines. EnsureHistory's internal baseline commit does not publish a
reset. This does not change shared AssFile or SubtitleHistory, and avoids listening
to the shared reset emitted before Gac's restore_bookmark callback. The changed
span is synchronous and never retained by the report.

Find COMMIT_NEW reconciles stable line IDs and rematches only the original report
lines. Replace COMMIT_NEW becomes usable only when every captured original field
is restored, returning jump ranges to the frozen original coordinates. It then
states matches found rather than replacements applied. Redo restoring replaced
fields becomes globally stale again, matching wx's intentionally historical
reconcile path rather than inventing a new post-replacement reconciliation rule.
ADDREM/ORDER, missing IDs and unknown dialogue-change scope make the report stale;
pure script-info/style-list/attachment commits do not invalidate it. Stale reports
remain scrollable but cannot navigate or copy. Rematch/reconcile exceptions are
contained within the results observer and fuse the enumerator; they cannot truncate
the existing document/UI notification chain. Reset reconciliation can rebuild it.

Double-click/Return selects the live subtitle by line ID. Text reports use current
jump ranges converted to UTF-16; other fields do not overwrite the body caret.
Copy selected lines and Ctrl+C use the SDK plain-text ClipboardService, not
RowClipboard's ASS formats: each selected usable hit contributes its searched
field Context text with LF separators. Find retains intentional per-hit duplicates;
Replace contributes each selected subtitle line once. Greyed
hits are skipped, globally stale reports disable copying, and all-grey selection
signals refusal. Empty selection is a no-op. The HTTP fixture substitutes the same
SDK clipboard with an owned fake, so copy checks never use the real clipboard.
The existing boolean/field/scope options persist on close, Escape, destruction and
successful search. Successful searches use the shared Find/Replace MRU lists;
unapplied drafts do not enter those histories. Checked styles remain local to the
window, as in wx.

## Repeatable native HTTP E2E

Enable the existing `WITH_SMOKE` and `AEGISUB_GACUI_AUTOMATION_TRIAL` settings and
build `gacui-search-replace-http-smoke` in the central GacUI build. Run from the
repository root:

```powershell
tests/smoke/run-gacui-search-replace-http-smoke.ps1 `
    -Executable build-gacui/RelWithDebInfo/gacui-search-replace-http-smoke.exe `
    -ArtifactsRoot build-gacui/artifacts -Port 8901 -CaptureDialogs
```

The fixture uses the existing actual Windows HTTP AutomationService, private
inactive desktop launcher and owned fake clipboard substitution. Geometry and
native window IDs are checked against the actual Controls response before every
IO command. No global input, interactive desktop or real clipboard is used.
The observer only publishes current document/control/SDK request state; it does
not manufacture decisions or run commands. Native F10 explicitly requests captures
of the actual rendered owner, Find/Replace window and SDK message window.

The runner has separate full and continuation coverage runs, each with a
75-second scenario deadline, an 85-second supervisor worker wait
and five-second request/state bounds. CTest adds a 105-second outer bound. It checks
complete independent ASS event literals, not production-computed expected edits:
noncontiguous selected rows; supplementary seeded selection and UTF-16 ranges;
exactly one Return-triggered ReplaceNext with Undo/Redo bookmarks; selected tagless
six-hit atomic ReplaceAll; initial comment and changed-style protection; all four
fields and case; regex capture expansion; zero-width 0/1/2/4 UTF-16 traversal and
four Unicode insertions; zero-width no-op ReplaceNext positioning without dirty/history; decomposed NFC plus Unicode escapes; row wrap; actual
no-match/invalid-regex SDK title, diagnostic, icon, request and clicked OK result;
Escape/native close; and final saved full ASS restoration. Results scenes additionally cover native header resizing, duplicate multi-hit plain-text copy, targeted shift/orphan/recovery without report growth, unaffected context, pure script-info commits, structural delete/Undo reconcile, a 45-hit End/Home viewport traversal, an empty-actor zero-width report, and replacement historical/live separation with partial Undo, full Undo and Redo staleness.

Artifacts include request/response logs, immutable sequence snapshots, result and
supervisor JSON, runtime profile/config, final ASS, fixture status and optional
rendered BMP captures. The complete source fixture is
`tests/smoke/fixtures/gacui/search-replace.ass.in`.

## Later-row regex runtime-failure boundary

The ReplaceNext transaction boundary is intentionally earlier than its subsequent
Find step, matching wx's immediate Commit after Replace. Delaying RecordChange
until finding a later match or normal exhaustion allowed a later legal regex
complexity/recursion exception to escape after a field write but before revision,
history, content notification and CommitDetails publication. That defect was in
this uncommitted Gac source candidate, not a shared matcher or History change.
The adapter now records the changed replacement exactly once before traversal;
normal successful navigation still updates that new entry's selection/bookmark.

The authored native HTTP segment uses the independent
`search-replace-runtime-error.ass.in` two-row template, expanded by the runner into
its owned artifacts directory with a 2048-character `a` field followed by `!`.
A safe literal predecessor report observes the first Effect `fx-a`. The legal
pattern `fx-a|(?:a|aa)+$` replaces that first field with `safe`, then scans the
ambiguous later field. The scene strictly requires an actual SDK runtime
complexity/recursion/stack diagnostic, one revision increment, dirty/Undo state,
the refreshed owner field, an exact-scope predecessor report update, complete
literal ASS preservation, and Undo/Redo of exactly that transaction. It uses no
fault injection or canned failure decision. The owned document reload buttons
use the real document Load boundary before and after the isolated runtime fixture.

This lane has not executed that regex on the central Boost build. Whether this
particular legal ambiguous pattern/haystack triggers the runtime limit within
the existing five-second state bound is an explicit validation gap, not a claimed
reproduction. If it does not, the scene fails within the existing finite budgets;
it must not be weakened into accepting ordinary completion or compile failure.
## Previous port integration verification (before TOOL-02)

The central candidate builds `AegisubGac` and
`gacui-search-replace-http-smoke` in RelWithDebInfo. The full `test-aegisub`
gate ran 2825 cases: 2789 passed and 36 skipped. Separate compile-database
clang-tidy ran on all changed C++ sources; new owned modernize/performance
findings were corrected without suppressing checks.

A fresh private-desktop native HTTP run completed normally with complete saved
ASS verification. It covers real grid navigation and metadata Enter commits,
query/replace keyboard routing, independent complete-field Undo/Redo, actual
results double-click, virtual End/Home scrolling, rematch/orphan/recovery,
historical replacement reports and a real later-row Boost runtime diagnostic.
The fixture command surface occupies a separate container region from the
production editor; observed geometry is not allowed to substitute for content
oracles. State/tree publication is reconciled with exact title, unique window
identity and exact bounds within existing finite deadlines, not fuzzy matching.

Fresh rendered captures were inspected: field/scope radio choices remain single
rows, Cancel has compact height, style All/None have equal compact widths, and
Find report markers align with actual matched text in the captured Unicode/tag
sample. This does not establish all DPI, bidi or clipping cases.

The imported exp fixes passed the central wx build and all three owned
private-desktop wx scenarios (31 filter, 14 atomicity and 58 zero-width checks).
Both Gac CTest entries passed with complete saved-ASS oracles. Owner invalid/incomplete draft and
simultaneous two-window shutdown paths are statically reviewed, not yet claimed
as native E2E coverage. Build logs and fresh run evidence remain under the
central build directory; historical source generation checks do not replace
current native acceptance.

## TOOL-02 aggregation contract and focused acceptance

`ReplacementLine` owns its first `MatchHit` so the source identity, field,
report-time metadata and first original range remain available without duplicating
all metadata or changing the match-substring contract. Its separate `matched` and
`replacement` strings contain the ordered display
fragments, `replaced_line` is the complete final field, and `original_ranges` /
`replacement_ranges` retain every half-open UTF-8 byte range, including zero-width
ranges. First appearance determines line order; hit order within a line remains
source order. Invalid original ranges, overlap, source-field disagreement or
inconsistent final coordinates throw `agi::InternalError` rather than clamp or
silently build a misleading report. Aggregation reads immutable replacement
records and never mutates the document. The Gac document adapter and wx search
engine aggregate prepared copies before any live field write. Their result owners
retain the prepared grouped lines directly, so constructing the result window does
not discover report invariant failures after the transaction was already published.

The UI's first final range remains the jump target while replacements apply.
Successful all-original Undo reconciliation restores the first original jump but
retains all joined fragments and both historical range lists. A targeted live edit
refreshes Context/metadata and greys one grouped row without recomputing
substitution. Partial Undo and Redo of the replaced snapshot remain globally stale,
matching the existing historical contract. Query/report close and owner lifetime
boundaries are unchanged.

The focused native coverage is a separate finite-deadline run:

```powershell
tests/smoke/run-gacui-search-replace-http-smoke.ps1 `
    -Executable build-gacui/RelWithDebInfo/gacui-search-replace-http-smoke.exe `
    -ArtifactsRoot build-gacui/artifacts -Coverage grouped -Port 8901 -CaptureDialogs
```

`GroupedUnicodeReplacementPreservesFiveFragmentsTwoLinesCompleteFieldsRangesCopyFirstJumpAndHistoricalUndoRedo`
uses two real editor body edits with override text, supplementary Unicode and
unequal-width UTF-8 replacements. It independently requires five ordered hits in
two rows, exact complete original/final fields, every literal byte range, one copy
per subtitle row, first-hit UTF-16 navigation, unaffected-row preservation and
historical partial/full Undo/Redo behavior.

`GroupedSelectedDeletionAndZeroWidthReportsPreserveTerminalMarkersAndNoOpHistory`
uses selected-only replacement on a real Unicode subtitle. It requires two
zero-width deletion ranges including the terminal final-field position, two
zero-width original insertion ranges, complete inserted fields and a no-op
replacement report without dirty/history mutation. Optional rendered captures
accompany `grouped-unicode.json`, `grouped-deletions.json`,
`grouped-zero-width.json` and `grouped-zero-width-noop.json`. Existing full,
continuation and Chinese-status lanes remain regression gates; full-report
expectations now distinguish replacement counts from grouped subtitle counts.

The shared tests were authored before the implementation:

- `subtitle_match_report.aggregate_replacements_preserves_line_order_and_complete_unicode_fields`
- `subtitle_match_report.aggregate_replacements_retains_deletion_and_terminal_zero_width_ranges`
- `subtitle_match_report.aggregate_replacements_rejects_inconsistent_reports`
- `subtitle_match_report.aggregate_replacements_rejects_overlapping_normalized_source_spans`

A separately owned existing NFC-mapping defect is preserved as an explicit negative
witness, not repaired by this frontend change. For original `U+0065 U+0301 U+0327`,
case-insensitive regex `.` produces overlapping source envelopes `0..5` and `1..3`.
The grouped report rejects them before the Gac or wx live mutation boundary.
`GroupedAggregationPreflightRejectsOverlappingNormalizedReportWithoutPublishingDocumentHistoryOrReplacingFindReport`
requires the real SDK diagnostic, unchanged complete source events, revision,
modified/Undo/Redo state and usable predecessor Find report. It retains
`grouped-normalized-preflight-error.json`. This establishes transaction safety when
report construction fails; it does not claim correct overlapping normalized
replacement support or a shared matcher repair.

### Original central TOOL-02 verification

The actual `b56552069` baseline was built and its original full native search
scenario passed before the frontend change. It retained the old per-hit reports;
the corrected candidate then passed the full and dedicated grouped native lanes.
Continuation and Chinese-status regressions also passed. These runs use
RelWithDebInfo binaries, the existing private inactive desktop and native HTTP
AutomationService, with complete saved-ASS checks rather than a report-count-only
success condition.

| Gate | Actual result | Raw evidence |
| --- | --- | --- |
| `b56552069` full native baseline | Passed | `build-gacui-preferences-validation/artifacts/tool02-tool09/baseline-search.log`; `build-gacui-preferences-validation/artifacts/gacui-search-replace-full-http-912295a88544442b91bbe8846948076c/` |
| Corrected full search regression | Passed, including complete saved ASS | `build-gacui-preferences-validation/artifacts/tool02-tool09/search-corrected.log`; `build-gacui-preferences-validation/artifacts/gacui-search-replace-full-http-c36360c689a44015a179e8cd582cca7c/` |
| Grouped native report acceptance | All three named grouped cases passed, including normalized preflight rejection; complete saved ASS passed | `build-gacui-preferences-validation/artifacts/tool02-tool09/search-corrected.log`; `build-gacui-preferences-validation/artifacts/gacui-search-replace-grouped-http-e7199bfff6144a8a8479a9a339a89dfe/` |
| Empty/nonempty Find continuation | Passed | `build-gacui-preferences-validation/artifacts/tool02-tool09/search-regressions-first.log`; `build-gacui-preferences-validation/artifacts/gacui-search-replace-continuation-http-d64f24acea0c4cc7add06a06dc5ff284/` |
| Chinese result status regression | Passed | `build-gacui-preferences-validation/artifacts/tool02-tool09/search-regressions-first.log`; `build-gacui-preferences-validation/artifacts/gacui-search-replace-localized-http-a1caddad0f2a4dadac194c62ef1905a4/` |
| Focused shared C++ tests | 7 passed, no failures or skips | `build-dir/artifacts/tool02-tool09/focused-cpp.xml` and `focused-cpp.log` |
| Full C++ regression | 2933 cases: 2911 passed, 22 skipped, no failures | `build-dir/artifacts/tool02-tool09/full-cpp.xml`, `full-cpp.log` and `full-cpp-result.json` |

The native directories retain the request/response log, immutable sequence states,
`result.json`, supervisor result, full saved ASS and the requested rendered
captures. The successful grouped directory additionally retains the four named
report snapshots and `grouped-normalized-preflight-error.json`. A result marked
passed does not by itself establish visual correctness for every font, DPI,
bidirectional layout or clipping boundary.

All observed failures remain available; they were not discarded or relabeled:

- `build-gacui-preferences-validation/artifacts/gacui-search-replace-grouped-http-1c73ea85325249a985c319b5eef03766/`:
  the scenario referenced an unpublished `row7` target. The source edit had
  succeeded; the missing target caused `Resolve-Target` to time out. Navigation
  now uses the existing real `row6` target and native Down input, without adding a
  fixture-only control or coordinate workaround.
- `build-gacui-preferences-validation/artifacts/gacui-search-replace-full-http-0d8123d09fad40e3b3eb735ba6f53f4f/`:
  the Actor replacement wait accepted the previous grouped Text report because
  both had two rows. The wait now requires this operation's applied state and
  Actor/context/replacement identity before evaluating the unchanged full-ASS
  oracle.
- `build-gacui-preferences-validation/artifacts/gacui-search-replace-grouped-http-cef717bb46ff413690d518e587898b1f/`:
  the no-op wait similarly read the preceding undone one-row report. The next
  immutable state already contained the correct no-op report. The wait now checks
  this operation's applied state and replacement identity; the original final
  ranges and history checks are unchanged.

No timeout, retry budget or behavior oracle was relaxed for these corrections.
The successful full/grouped rerun is separate evidence from those failed runs.

The [current-source completion recheck](gacui-tools-workflow.md#current-source-completion-recheck-2026-10-20)
subsequently rebuilt the integrated entry and search producer from `358e628a8`.
The unchanged 12-case real-entry TOOL-02/09 combination and all eight related GUI
targets passed serially, including all four search lanes and the independently
corrected Font Audit. Both original tool worktrees are clean and fully integrated;
no replacement-report implementation change or new test was needed. That current
producer binding does not replace the historical failures, NFC-overlap rejection
boundary, original search baseline or platform/visual limits recorded here.

The frontend root-cause chain remains `6543ba553` importing the per-hit
`c53971b9b` / `38aae62dc` shape without the wx `436c44b40` aggregation. The separately
owned normalized-overlap mapping defect also originated in `c53971b9b`. This change
only preflights the resulting report before either host publishes live fields; it
does not repair NFC match spans or claim support for the overlapping replacement.
The Gac failure path has the dynamic native evidence above. The wx path has shared
unit-test and static transaction-order evidence, not a wx native error-scenario run.

The final integrated four-lane search rerun passed: full 49.05 seconds,
continuation 10.59 seconds, Chinese-status 14.85 seconds and grouped 17.90 seconds.
The original CTest report is
`build-gacui-preferences-validation/artifacts/tool02-tool09/final-related-gui.xml`.
That report also contains three passing collector/workspace/editor regressions
and one failed, pre-baseline font-audit safety/oracle regression; it is not an
eight-test all-green report.

The separate actual-entry tools composition passed all 12 ordered cases in
110.83 seconds, with two distinct processes exiting normally. Raw evidence is
`build-gacui-preferences-validation/artifacts/entry-tools-workflow/gacui-entry-persistence-6b9bde9976ee404b97fc68954e0e3260-profile Ω space/`.
It covers grouped reporting through unsaved edits, normal Save, watched disk
inventory, copy/navigation, Undo/Redo staleness, document rebind, busy close/reopen
and same-profile restart. The earlier six composition failures remain retained;
the original attempt budget and total deadline were not reset.

The final common-code gate contains 2936 cases: 2914 passed and 22 skipped after
the shared native-watcher coverage was added. Its configured target report is
`build-dir/artifacts/tool02-tool09/full-cpp-final-configured.xml`. Changed C++
translation units were analyzed using the separate tidy database. Original
multi-range, deletion and terminal-marker pixels were inspected by the integrator;
data assertions are not treated as automatic pixel verification. Final producer
fingerprints, configurations, source commits, raw failure inventory and explicit
platform/clipboard/font limitations are bound in the integration receipt
`build-gacui-preferences-validation/artifacts/tool02-tool09/final-validation.json`.
