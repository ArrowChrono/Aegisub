# GacUI inline thesaurus preflight (EDIT-13)

**Implementation paused at the shared prerequisite on 2026-10-25.** The
current-line ordinary ASS thesaurus consumer is still missing. A source-proven
shared stale-publication defect and a missing public readiness contract require
explicit authorization before implementation. EDIT-13 remains **Partial**.
This is a source/history investigation, not a runtime reproduction or repair.

## Reconciled baseline and preserved evidence

The checkout is `exp-probe-gac` at `3b94c6c3b694210afd62cbc71d30d49efc167c4d`,
with product baseline `4d0fb1010e2e3a217835b5a00e049ca1df1bcbbf` and preceding
independent documentation commit `98d2ba6d1`. Stock viewer/ASS Phase 1,
syntax/theme restore, ordinary calltips and current-line spelling are delivered;
their retained failures and bounded Windows acceptance are not reopened.

The six user-owned dirty files match the prior preservation receipt. None is
part of this change: `docs/gacui-editor-colors.md`,
`docs/gacui-shared-editor-evidence-archive.md`, `docs/gacui-host-probe.md`,
`docs/gacui-shared-editor-design.md`, `docs/wx-ui-reference-report.md`, and
`tests/smoke/gacui_entry_request_rename_http_scenario.ps1`.
The old receipt asserts preservation but contains no hashes; this investigation
records its own start/end byte fingerprints, not a fabricated historical match.

`agent/gac-ass-calltips` still points to `650ed1c0`; it is not an ancestor of
this HEAD and no managed checkout is attached. Its feature is already integrated
in the current architecture. No merge or worktree recreation was performed.

Both evidence ZIP central directories are readable: 4,155 calltip entries and
7,311 spelling entries. Four retained spelling JSON results match the selected
hashes in the prior archive receipt. No full CRC recheck or extraction was
performed; the earlier full CRC result remains the earlier receipt's claim.
The archives remain at `artifacts/gac-calltips-20261025/evidence.zip` and
`artifacts/session-closeout-20261025/inline-spelling-evidence.zip`.
Current preflight receipts are under `artifacts/gac-inline-thesaurus-20261025/`.

## Shared stale publication and attribution

At this baseline, [Thesaurus::OnLanguageChanged](../src/thesaurus.cpp)
(lines 87-123) resets `impl` at line 88, then returns for an empty language at
line 91 or absent complete dictionary pair at lines 98-99. Cancellation of the
previous load is only at lines 104-105, after both returns.

The source permits this ordering:

1. Select valid language A; load A captures `cancel-A == false`, resolved paths
   and the wrapper's weak UI lifetime.
2. Select Disable or language B without a complete dictionary pair. The option
   notification synchronously resets `impl`, then returns without cancelling A.
3. A finishes constructing its real `agi::Thesaurus` and enters the main-thread
   publication callback. The object is alive and `cancel-A` is still false.
4. Lines 113-116 publish A and reset the current cancel pointer, while the option
   remains disabled or B. Subsequent Lookup can use A under the wrong setting.

This ordering is statically confirmed, **not dynamically reproduced in this
batch**. Valid A-to-valid-B transitions cancel A; valid A-to-B-to-Disable leaves
B eligible to publish. The wrapper's normal UI-thread destruction deactivates
its lifetime and cancels the token, so the disabled-language defect is not a
newly established use-after-free.

The ownership chain is option signal -> wrapper -> background-owned core
dictionary -> `MainSyncIfAlive` -> wrapper `impl`. The worker owns its result
with `unique_ptr`; `this` is borrowed. The synchronous main dispatch keeps the
worker's referenced local result alive until the callback returns. The weak
lifetime checks object retirement, not language/request invalidation. Sources:
[options](../src/options.h), [option values](../libaegisub/include/libaegisub/option_value.h),
[signals](../libaegisub/include/libaegisub/signal.h),
[UI dispatch](../src/ui_dispatch.h) (146-157),
[dispatch](../libaegisub/common/dispatch.cpp) (239-269), and
[wx main hook](../src/gui_wx_runtime_entry_host.cpp) (20-30).

| Commit | Effect on the defect |
| --- | --- |
| `dbf5af1d49144799fd6761769cd59bdee49af09f` | Original introduction: replaces synchronous dictionary construction with background construction/main publication, retaining the early returns. The historical file is `aegisub/src/thesaurus.cpp`. Its parent has no previous asynchronous load to publish later. |
| `548fbd814bdd77c8e537adf8745e5168533871c2` | Adds cancellation for destruction and valid reloads, but after path validation; does not repair the early-return cases. |
| `61ef27848f14e6f2cc5dc194650b7ee8135ef4df` | Adds shared atomic cancellation and weak UI lifetime, preserving the problematic order. This is not the original introduction. |

The local `exp` ref is `38a897982a7e174e1be18174c8c188a117a795b2`.
`git diff exp HEAD -- src/thesaurus.cpp src/thesaurus.h libaegisub/common/thesaurus.cpp`
is empty, and the same path was inspected through `git show exp:src/thesaurus.cpp`.
Only the ref was inspected; the exp checkout's dirty state was not audited or
modified. This is a shared existing defect, subject to **exp-first**, not a Gac
integration defect that can be hidden by extra menu guards.

## Readiness, paths and dictionary semantics

The [wrapper API](../src/thesaurus.h) (49-63) exposes only `Lookup`,
`GetLanguageList` and `GetAsyncUiLifetime`. It has no completion/state signal.

| Observation | What it does not prove |
| --- | --- |
| Empty Lookup | Cannot distinguish disabled, missing files, loading, load failure or a loaded dictionary with no matching entry. |
| Language in GetLanguageList | The list intersects idx/dat names after merging user/data directories separately. It does not even prove a complete pair in one directory, which the loader requires. It proves neither parsing success nor load completion. |
| Non-null internal cancel pointer | A caught `agi::Exception` only logs and leaves the pointer set; it is not a loading-state contract. |
| Live UI lifetime | The wrapper still exists, not that the result belongs to the current language. |

Construction and language changes resolve a complete pair first in
`Path/Dictionary`, then in `?data/dictionaries/`. `OnPathChanged` only clears the
language-list cache; it does not cancel or reload a dictionary. This existing
boundary is retained: **no new path hot reload** is proposed. Thesaurus uses
`Tool/Thesaurus/Language`, independently of `Tool/Spell Checker/Language`.

The [core parser](../libaegisub/common/thesaurus.cpp) (31-103) reads idx encoding,
uses byte offsets into dat and returns ordered meaning groups. A group label is
optional part of speech plus definition word; suggestions preserve their data
and order, including phrases. The wrapper's current lowercasing is ASCII-only
([string_utils.h](../libaegisub/include/libaegisub/string_utils.h), 144-150), not
Unicode case folding. Unicode exact matching and text-range conversion must not
be confused with broader case-folding support.

The [wx menu](../src/subs_edit_ctrl_stc.cpp) (1619-1705) omits the thesaurus
section entirely without a word. Otherwise it shows meaning submenus, or a
direct item for a group without suggestions, plus an independent language menu.
Empty results produce a disabled no-suggestions item, without distinguishing
readiness. Its replacement handler strips leading part-of-speech and trailing
parenthesized notes. Group display, dictionary payload and replacement text are
distinct concepts; copying this normalization must not silently change the
requested dictionary-data semantics or expand the shared parser contract.

## Minimum proposal awaiting authorization

1. **exp-first repair:** retire/cancel the previous request at the beginning of
   every language transition, before either early return. Preserve the existing
   lifetime and token ownership. First add a bounded regression that controls
   actual wrapper publication ordering and uses real idx/dat input; no sleep or
   repeated retry as an oracle. Recheck exp's own instructions/dirty before
   authorized edits, commit there, then integrate only that change into Gac.
2. **Separate public-contract approval:** add a small UI-thread state query with
   `Unavailable`, `Loading`, `Ready` and a state-change subscription. Disabled is
   distinguished by the existing empty language option, not a second setting.
   Missing files and a caught load failure finish as Unavailable; Ready means
   the current request installed its dictionary. Only Ready plus empty Lookup
   means no suggestions. Current-token/lifetime checks must govern success and
   failure publication, and failure must not leave an indefinite Loading state.
   A public generation service, polling loop and dictionary manager are not
   required by this proposal. SpellChecker's prior API approval does not apply.
3. **Then resume the bounded Gac consumer:** reuse the existing word target,
   stock menu, independent language option and document/history owner. Share
   one word-menu interaction with spelling, preserving meaning groups. Retire
   old intent on language/state changes as well as document/source/revision,
   focus-family, Save, main-menu switch, rebind and close transitions. Shared
   publication correctness remains the shared wrapper's responsibility.

The existing [EditorWindow](../src/ui/gacui/editor_window.cpp) provides precise
word targeting (1177-1215), stale validation (1146-1151), owned popup focus-family
and cancellation (1104-1137), keyboard entry (1440-1450, 5170-5189), and rendered
right-click hit testing (1519-1535). Body-only reload and guarded grid refresh
preserve pending drafts (1157-1174); no second editor or generic popup rewrite is
needed.

For active-line-only replacement, reuse
[SubtitleDocument::ApplyText](../src/ui/gacui/subtitle_document.cpp) (662-663,
723-760) with exact before/after bookmarks after validating the captured full
text and target. Without timing arguments it only modifies active-line text.
Do not use `UpdateText` (686-716), which applies body text to selected rows, or
mislabel the operation through the spelling-specific history/error API.

## Test gap and bounded acceptance after the gate

There are no tracked static `.idx`/`.dat` fixtures. The eight existing
[parser tests](../tests/tests/thesaurus.cpp) generate real LF/UTF-8 files at
runtime (28-63), covering ASCII entries, multiple parts of speech, phrases,
definition words different from the query, absent words and invalid offsets.
They do not cover the asynchronous wrapper or a Gac thesaurus workflow.

After authorization, the smoke fixture needs two real language pairs and an
independent literal oracle for ordered groups/suggestions. Use an ASS document
with tags, escapes, Chinese, emoji/non-BMP and repeated words; target an explicit
occurrence and verify its UTF-8/UTF-16 range, rather than reusing the spelling
helper's unique-word assumption. Verify full content, metadata, pending timing,
active/selected/source IDs, selected replacement and exact Undo/Redo/checkpoint.
Keep job readiness separate from UI response waits under one scenario deadline.

Focused coverage must include real right-click and Apps/Shift+F10, a single word
and phrase replacement, ready-but-no-result, disabled/unavailable states, and
representative stale/menu/focus/Save/rebind/close transitions. Composition must
chain thesaurus, spelling, calltips, toolbar off/on, draft/history and Save/Close
in the same profile/document/session, followed by continued editing after a
same-profile restart without reseeding. Prior separate passes are not this
composition's acceptance.

This preflight used parallel A integration, B test-inventory and C independent
shared review, all read-only. **Builds 0; test runs 0; GUI 0/4** (focused 0/2,
composition 0/2); C GUI 0, extra native diagnostics 0, CDB 0. No new runtime
failure or pass is claimed. If resumed, the existing limits remain 300/310/325
seconds per worker/supervisor/CTest and 900 seconds per build, with no automatic
rerun after failure. Existing build configurations were inspected, not changed.

No product/test/CMake/fixture modification, new worktree, large extraction or
cleanup was performed. The shared defect is **located but unfixed**; runtime
reproduction, repair validation, public API approval and all thesaurus GUI
acceptance remain outstanding. Other platforms, DPI configurations and physical
input are untested. New Window, updater, markers, replace-all and whole-document
background services remain outside this batch.
