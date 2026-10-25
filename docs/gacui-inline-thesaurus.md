# GacUI inline thesaurus implementation and bounded evidence (EDIT-13)

**Bounded Windows GUI acceptance completed on 2026-10-25.**
The user subsequently approved the minimal three-state query and UI-thread
notification contract. Its shared implementation, Gac consumer and real-dictionary
scenarios are present on top of `a492495ba6ace033c7052c5eaa837ba63cf7bbda`.
Shared/direct and full C++ tests pass. Focused **A4 passed all four stages** and
primary composition **I1 passed all five stages**, each with three normal
lifetimes. A1/A2/A3 failures remain retained below; later explicit authorization
expanded the focused limit without resetting consumed attempts. Actual usage is
**focused 4/5, composition 1/2**; A5 and I2 were not used. EDIT-13 remains
**Partial**. Commit identity is recorded in Git and the final delivery receipt;
acceptance does not imply all-platform equivalence or coverage of the excluded
causal/input boundaries. No post-commit GUI rerun is claimed.

The earlier exp-first cancellation repair is committed as
`bd705c79dc4e876f8b12d910dd611101299fd049` and integrated into Gac. Its evidence
and the initial source-only investigation below remain historical records,
not the current approval or implementation status.

## Authorized implementation and current boundary

- `Thesaurus::GetState()` exposes `Unavailable`, `Loading`, and `Ready` on the UI
  thread. The signal notifies enum changes; consumers query current state rather
  than treating notifications as an immutable history of every request edge.
  Empty language distinguishes Disable. Missing files and caught construction
  failures end at Unavailable. Ready means the current dictionary is installed,
  not that every entry has been parsed and validated.
- Success and failure publication use `MainAsyncIfAlive` with an owned,
  move-captured dictionary. Publication checks UI lifetime, cancellation and
  current token before installation. The construction catch does not swallow
  listener exceptions. Cancelling old work still precedes every language early
  return. `Path/Dictionary` only invalidates the language-list cache: **no path
  hot reload** was added.
- Gac extends the existing spelling/word menu rather than adding another editor
  or popup framework. It reuses right-click word targeting, Apps/Shift+F10,
  UTF-8/UTF-16/native caret conversion, source/revision/line/full-text/viewer and
  interaction checks. State/language changes retire old menu intent; close
  disconnects the listener and destroys the editor-owned provider.
- Replacement uses active-row-only `ApplyText`, exact bookmarks and global
  history, not selected-row-broadcast `UpdateText`. Fixed strings are localized;
  dictionary group/suggestion data retain their text. Parenthesized notes and
  phrases are preserved literally. An empty group is displayed as a disabled
  original label, not as a replacement. This intentionally differs from wx's
  annotation stripping and direct empty-group item.
- Real LF/UTF-8 US and GB idx/dat fixtures and a literal oracle cover grouped
  meanings, phrases, an empty group, accents, Chinese, non-BMP characters,
  repeated tokens, ASS tags and escapes. The scenario defines four focused
  stages, five composition stages, and three normal lifetimes per successful
  entry. A4/I1 result and lifecycle receipts below establish which stages
  actually ran; the earlier failed entries are not promoted to complete passes.

### Shared validation and retained development failures

Evidence is under `artifacts/gac-inline-thesaurus-20261025/consumer/`.

| Execution | Actual result |
| --- | --- |
| API test-first build | Expected failure before the State/GetState API existed; `api-red-build.*` retained. |
| Initial synchronous-publication draft | 22 tests: 21 passed, `retired_pending_publication_does_not_block_background_shutdown` failed before pumping the retired UI callback. `publication-red.*` and the exact source/test snapshots are retained. |
| Owned asynchronous publication | The unchanged direct tests passed **22/22**, 351 ms. This removes the new consumer's worker-join/UI-publication wait; it is not a reproduced old wx GUI shutdown bug. |
| Affected builds | `gtest-run` and wx `Aegisub` passed (20.957 s); validation `AegisubGac` passed (104.506 s), all RelWithDebInfo. wx was not runtime-tested. |
| Full C++ | **2,993 = 2,971 passed + 22 existing skipped; 0 failures/errors**, 62.920 s. |
| Independent compileDB/tidy | First editor analysis lacked generated `AegisubAssCalltip.h`. The existing resource generator supplied the matching header; editor reanalysis passed. Changed-code modernize/performance warnings: **0**. Initial failed analysis is retained, not called a source error. |

See [direct result](../artifacts/gac-inline-thesaurus-20261025/consumer/shared-focused.json),
[full C++ result](../artifacts/gac-inline-thesaurus-20261025/consumer/full-cpp.json),
[publication red](../artifacts/gac-inline-thesaurus-20261025/consumer/publication-red.json),
and [tidy summary](../artifacts/gac-inline-thesaurus-20261025/consumer/tidy-summary.json).

### GUI attempts and retained failures, without retry-budget reset

The first three entries used Windows x64 RelWithDebInfo / 120 DPI, the same frozen product
binary, private inactive desktop, real dictionaries and AutomationService/HTTP.
Worker/supervisor/CTest limits remained **300/310/325 seconds**; the outer 335-second
watchdog did not fire. No global input, real clipboard, additional native
diagnostics or CDB was used.

| Entry | Actual result and attribution |
| --- | --- |
| A1 | Failed after 9.341 s (worker 7.055 s), with only the repeated-Unicode mouse replacement/draft/exact-history stage complete. The actual input service reported Apps name `?`, round-trip false. The new scenario threw before sending Apps. This was a new test transport assumption, not a demonstrated product Apps defect. |
| A2 | Failed after 48.873 s (worker 46.788 s), again with only the first stage complete. Two authorized native Apps pairs produced fresh actual keyboard menus and subsequent single-word/phrase operations, but the second stage later timed out at `thesaurus-text-retires-menu`. No normal lifecycle completion or restart is claimed. |
| A3, separately authorized once | Failed after 56.322 s (worker 54.278 s). The first two stages completed, including the corrected character-isolation/body-reentry/exact-Undo sequence. Initial Save As succeeded, but the later `thesaurus-save-retires-menu` wait timed out: Ctrl+S was sent while the word menu remained open. No normal lifetime completion or restart is claimed. |
| A4, under subsequent bounded authorization | **Passed**, four stages and three normal lifetimes. Worker **55.937 s**, outer **58.029 s**; exit 0, no timeout. The corrected Save and native-close boundaries below ran successfully. |
| I1, after A4 | **Passed**, five stages and three normal lifetimes. Worker **59.335 s**, outer **61.269 s**; exit 0, no timeout. The same A4 source patch and product EXE were used for the primary composition. |
| A5 / I2 | Not run. Focused usage is **4/5**, composition **1/2**; unused slots are not evidence and were not consumed as automatic retries. |

For A2, the single supplemental A3, and the subsequently authorized continuation
and composition, the user authorized only targeted
`VK_APPS` down/up to the same session's verified main HWND/PID/thread. The helper
checks ownership, live/enabled state and the original deadline around one pair,
records nullable partial results, and the scenario then checks the real menu.
Other inputs remain AutomationService. This is **native-window-message input,
not physical keyboard acceptance**. Offline Add-Type compilation and independent
review passed before A2. The expected third Apps pair belongs to restart and
was not reached in A2/A3; their two successful pairs are not a complete input-report
pass. A4 and I1 each completed all three input/menu associations.

A2 request 839 sent `!Type:x` while an owned non-combo word menu was open. The
reply was `Queued`. All 107 subsequent fresh observations retained the exact
document, ASS and menu, including revision 14, caret 79 and interaction 59.
The existing `previewCharInput` boundary deliberately blocks characters from
leaking through non-activating menus to the body's retained logical focus.
That protection originates in `bd8fb264cede2ab690de952527f1a4044d071eee`; it is
**not a bug introduced by this batch**. The incorrect expectation belongs to
the new, uncommitted scenario in `a2-source.patch`. The content-change cancellation
listener was not exercised by a text edit that never happened. Source and
observations support this attribution; no native call stack was collected.

The user subsequently authorized an **offline test correction**, without more
GUI runs or a feature commit. The correction retains the failing input and
asserts complete non-penetration, then uses a real body click to retire the menu,
restores the precise caret, and performs the original edit/exact-Undo assertions.
It does **not** prove that direct text mutation while a menu remains open causes
its cancellation. That causal boundary remains uncovered; correcting the test
does not waive it or complete acceptance. No extra focused run or composition
substitute was authorized by that offline correction. The subsequent explicit
one-entry A3 authorization is retained separately and has now been consumed.

For the non-penetration check, a single fresh `Grid-Observe` follows the awaited
IO response. Its initial Controls request runs on the same FIFO UI queue after
the synchronous single-character task, and completes before the workflow
observation is requested. This is a barrier for this character path, not a
general background-job completion rule. Polling until an unchanged state appears
would risk hiding an intermediate mutation and is not used.

The correction is now present in the working tree. The four explicit boundaries
are `thesaurus-open-menu-blocks-body-character`,
`thesaurus-body-click-retires-menu`,
`thesaurus-body-edit-after-menu-retirement`, and
`thesaurus-undo-body-edit-after-menu-retirement`. PowerShell AST validation has
zero errors, scoped diff checking passes, and independent review found no
blockers. Those initial checks were **static only**. A3 subsequently executed
this corrected sequence and completed the second stage; it did not complete
the whole scenario. At that A3 checkpoint the feature remained unaccepted and
uncommitted; A4/I1 acceptance below supersedes only the outstanding status, not
the retained failure.
See the [offline static receipt](../artifacts/gac-inline-thesaurus-20261025/consumer/offline-correction-static.json).

### A3 save-shortcut attribution, stop boundary and later correction

Initial Save As completed with the exact checkpoint and revision 19. The new
scenario then opened the word menu and sent request 1204, `!KeyPress:Ctrl+S`,
expecting another save-only revision and menu retirement. All 102 subsequent
fresh observations retained the complete document, ASS and menu: revision 19,
committed revision 13, caret 74, interaction 76, and a visible menu. The response
was only `Queued`; this second Save did not occur.

The existing `EditorWindow::OnKey` handles non-combo owned popup input before
hotkey lookup. Ctrl+S is neither the Escape exit path nor the Alt exception and
is consumed without invoking Save. This protection also originates in
`bd8fb264cede2ab690de952527f1a4044d071eee`. The wrong expectation belongs to
the new scenario in `a3-source.patch`, not to a demonstrated file-saved listener
failure. Do not remove the popup guard, extend waits, or call a business command
from the observer to make the scene pass.

Work stopped after A3 under its one-entry authorization; I1/I2 were not used at
that checkpoint. The user later authorized continued work and two additional
focused entries, recorded in `a4-a5-authorization.json`. The A3 failing source
remains preserved. The correction retains the open-menu Ctrl+S input and asserts
complete shortcut isolation with one fresh observation and unchanged disk bytes.
It then clicks File, proves that interaction retired the word-menu target, and
selects the actual `Save Subtitles` item in the verified native File popup.
The save-only revision must increase, the spelling projection must match that
revision/source/line/full text, and exact document/bookmark/history and saved
bytes must remain unchanged apart from the general revision. This is Save
**after File-menu retirement**, not Save itself closing an already-closed menu.

An independent read-only review also found an unrun integration synchronization
risk in the then-current scenario: the combined spelling step waited only for replacement text before Undo.
Although the product calls menu Hide before reloading text, Windows Hide posts
WM_CLOSE; actual native hiding is asynchronous. The corrected combined step also
waits for both spelling/thesaurus menu observations to be invisible with cleared
targets before Undo, as the thesaurus replacement helper does. This was a
source-backed ordering risk, **not a reproduced composition failure** or grounds
to change the product's popup command guard. I1 subsequently exercised the
corrected combination successfully.

The three close sites now use `Thesaurus-Stop`: a fresh workflow observation and
Controls/native mapping must agree on the live, enabled main window, PID,
opaque window ID and actual HWND before `CloseOwnedWindow` posts WM_CLOSE.
Each close retains its original five-second cap and the non-resettable scenario
deadline, waits on the owned process, records normal exit, and disposes the
session. This avoids treating the old helper's nonzero opaque-ID check as proof
of its mapping to the current main HWND. No product popup/input behavior was
changed by these scenario corrections.

Source/binary/result bindings, raw failure locations and review receipts:
[A1 binding](../artifacts/gac-inline-thesaurus-20261025/consumer/a1-binding.json),
[A1 result](../artifacts/gac-inline-thesaurus-20261025/consumer/a1-result.json),
[A2 binding](../artifacts/gac-inline-thesaurus-20261025/consumer/a2-binding.json),
[A2 result](../artifacts/gac-inline-thesaurus-20261025/consumer/a2-result.json),
[A2 attribution](../artifacts/gac-inline-thesaurus-20261025/consumer/a2-attribution.json),
[partial native evidence](../artifacts/gac-inline-thesaurus-20261025/consumer/a2-partial-evidence.json),
[A3 authorization](../artifacts/gac-inline-thesaurus-20261025/consumer/a3-authorization.json),
[A3 binding](../artifacts/gac-inline-thesaurus-20261025/consumer/a3-binding.json),
[A3 result](../artifacts/gac-inline-thesaurus-20261025/consumer/a3-result.json),
[A3 partial evidence](../artifacts/gac-inline-thesaurus-20261025/consumer/a3-partial-evidence.json),
and [budget](../artifacts/gac-inline-thesaurus-20261025/consumer/budget.json).
A1 EXE/PDB, all three failed source patches, exact failed scenarios and all raw artifacts
remain available. All recorded failed-entry processes are gone. Representative
rendered menu/candidate/disabled/no-result images were inspected and readable,
but those images alone are not full workflow acceptance.

### A4 focused and I1 primary composition acceptance

Both successful entries used Windows x64 RelWithDebInfo / 120 DPI, real shared
dictionary backends, the private inactive desktop, AutomationService/HTTP and
only the authorized targeted Apps/native-window handling. The bindings identify
the same `a4-source.patch` on `a492495ba6ace033c7052c5eaa837ba63cf7bbda` and the
same EXE; there was no intervening product change. The patch SHA-256 is
`3a76227f085da7b5faaf7148300117fc692891b424a554f2bb598020332fc5f8`.

| Successful stage | A4 | I1 |
| --- | --- | --- |
| Repeated-Unicode mouse replacement, pending timing and exact text/timing history | Passed | Passed |
| Apps/Shift+F10 groups, independent languages, blocked menu character, body reentry, row/focus retirement | Passed | Passed |
| Same-session thesaurus + calltip + spelling + toolbar off/on + exact history | Not this focused entry | Passed |
| Actual File Save, rebind, normal close and same-profile restart with continued edit/Undo/Redo/save | Passed | Passed |
| Missing GB dictionary after restart, explicit unavailable UI, US recovery without reseeding | Passed | Passed |

Each entry has the exact three normal phases `thesaurus`, `thesaurus-restart`,
and `thesaurus-unavailable`, all exit code 0, with three matching owned-close
receipts. Each also has three Apps input receipts and three fresh menu
associations: two in the first lifetime and one after restart. The lifetime
proofs report `reseeded=false`, zero raw configuration changes, one preserved
dictionary-file move, unchanged original source and final saved checkpoint,
no unexpected configuration differences, and verified normal persistence.
The configuration comparison preserves spelling language independently while
thesaurus persists GB on the second close and returns to US on the third.

The accepted Save evidence records File-menu mouse-down as the retirement
trigger. A4 then saves revision **19 -> 20**, with projection revision **20**;
I1 saves **22 -> 23**, with projection revision **23**. Both explicitly record
`save_while_word_popup_open=false`. The missing-dictionary setup was preceded
by the actual executable data-directory fallback check; removing the profile's
GB dat file alone is not assumed to make all installations unavailable.

Start with [A4 binding](../artifacts/gac-inline-thesaurus-20261025/consumer/a4-binding.json),
[A4 result](../artifacts/gac-inline-thesaurus-20261025/consumer/a4-result.json),
[A4 verification](../artifacts/gac-inline-thesaurus-20261025/consumer/a4-verification.json),
[A4 preflight review](../artifacts/gac-inline-thesaurus-20261025/consumer/a4-preflight-review.json),
[fallback preflight](../artifacts/gac-inline-thesaurus-20261025/consumer/a4-dictionary-fallback-preflight.json),
[I1 binding](../artifacts/gac-inline-thesaurus-20261025/consumer/i1-binding.json),
[I1 result](../artifacts/gac-inline-thesaurus-20261025/consumer/i1-result.json),
and the [non-reset budget](../artifacts/gac-inline-thesaurus-20261025/consumer/budget.json).
The result receipts name the raw directories, whose `inline-thesaurus-lifetimes.json`,
`inline-thesaurus-native-apps.jsonl`, `inline-thesaurus-owned-close.jsonl` and
`inline-thesaurus-menu-key-and-file-save.json` retain the detailed associations.

Raw A4 is under
`build-gacui-preferences-validation/artifacts/entry-inline-thesaurus/gacui-entry-persistence-fab0444b63754af08f3c77290fc431cb-profile Ω space/`;
raw I1 is under
`build-gacui-preferences-validation/artifacts/entry-inline-thesaurus-integration/gacui-entry-persistence-c2c0a490df014ce28da805f294ef2aae-profile Ω space/`.
The three earlier failures and the API/publication/tidy development failures
remain part of this delivery, not erased by the successful entries. No automatic
GUI retry was performed. The verified source patch and unchanged product binary
are the acceptance identities; final submission uses `exp-probe-gac`, not `exp`.

### Acceptance limits and remaining exclusions

Direct text mutation while the word popup remains open, and a save event that
itself retires a still-open word popup, remain **uncovered causal boundaries**.
The accepted workflows instead prove input isolation, real body/File interaction
retirement, and subsequent editing/saving. Loading is deterministically covered
by shared tests, not by a fabricated GUI delay; the Loading GUI presentation
was not separately accepted. Other platforms/configurations, physical keyboard
or global-input equivalence, and wx runtime remain untested. Windows targeted
passes do not establish those broader claims.

No new path hot reload, replace-all, whole-document service, New Window, updater,
markers, or visual tools were added; EDIT-13 remains **Partial**. The requested
commit target is the current `exp-probe-gac` branch, not integration of the Gac
branch into `exp`. No managed worktree was created for this batch. Preserve the
six unrelated user dirty files, hot builds and original failure evidence.

### Recoverable evidence archive

The complete pre-commit evidence set is saved in
[`inline-thesaurus-evidence.zip`](../artifacts/session-closeout-20261025/inline-thesaurus-evidence.zip).
All **8,302 entries** passed CRC verification, the source inventory remained
stable during archiving, and six selected binding/result/EXE/PDB hashes matched
their originals. Entries use `primary/<original repository-relative path>` so
archived raw run directories and the A1 binary/PDB copy can be restored at their
original locations without extracting unrelated evidence.

The [archive receipt](../artifacts/session-closeout-20261025/thesaurus-archive-receipt.json)
records verification and the cleanup state, including an explicit list of any
removed duplicate paths.
Small delivery/budget/binding/result receipts remain directly available under
`artifacts/gac-inline-thesaurus-20261025/`. The archive is evidence, not an
installable distribution. Existing calltip/spelling archives, hot build outputs,
user dirty files and unrelated worktrees are not cleanup targets.

## Reconciled baseline and preserved evidence

The initial preflight inspected `exp-probe-gac` at `3b94c6c3b694210afd62cbc71d30d49efc167c4d`,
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

At the initial baseline, [Thesaurus::OnLanguageChanged](../src/thesaurus.cpp)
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

This ordering was statically confirmed, **not dynamically reproduced during the
initial preflight**. Valid A-to-valid-B transitions cancel A; valid A-to-B-to-Disable leaves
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

The local `exp` ref at the initial preflight was `38a897982a7e174e1be18174c8c188a117a795b2`.
`git diff exp HEAD -- src/thesaurus.cpp src/thesaurus.h libaegisub/common/thesaurus.cpp`
is empty, and the same path was inspected through `git show exp:src/thesaurus.cpp`.
Only the ref was inspected at that stage; the exp checkout's dirty state was not
audited or modified until the later repair authorization. This is a shared existing defect, subject to **exp-first**, not a Gac
integration defect that can be hidden by extra menu guards.

## Authorized exp-first repair and integration status

The subsequent authorization covered only the cancellation repair, not a new
readiness API or the Gac consumer. The exp repair commit is
`bd705c79dc4e876f8b12d910dd611101299fd049`, with parent
`38a897982a7e174e1be18174c8c188a117a795b2`. Its production change moves the existing
cancel-token store to the start of `OnLanguageChanged`, before `impl.reset()`
and both early returns. It preserves the wrapper lifetime, publication ownership,
lookup, path-cache and error-handling contracts. No path hot reload or load-state
API was added. The same commit also adds five real-wrapper tests, their two-line
CMake integration and a [shared lifecycle memory](../.github/Memories/thesaurus-load-lifecycle.md).

The tests in [thesaurus_loader.cpp](../tests/tests/thesaurus_loader.cpp) use real
UTF-8 idx/dat files and a controlled main publication queue, rather than a mock
dictionary or a sleep/retry success oracle:

| Exact test | Covered boundary | Original exp red result |
| --- | --- | --- |
| `ThesaurusLoaderTest.valid_load_publishes_grouped_entries` | Successful publication, ordered noun/verb groups and phrase suggestions | Pass |
| `ThesaurusLoaderTest.pending_load_does_not_publish_after_disabling` | Disable before an already constructed dictionary publishes | **Fail** |
| `ThesaurusLoaderTest.pending_load_does_not_publish_after_missing_language` | Missing language before an already constructed dictionary publishes | **Fail** |
| `ThesaurusLoaderTest.new_language_rejects_older_pending_load` | B publishes before pending A, then A is rejected | Pass |
| `ThesaurusLoaderTest.destroyed_owner_discards_pending_publication` | Owner retirement rejects the old callback while a new owner can publish | Pass |

The initial focused red run contained these five wrapper tests and the eight
parser tests: **13 total, 11 passed, 2 failed**. The two failures are the disabled
and missing-language cases above; their original source, patch, logs and XML are
retained. After the production repair, the focused run passed **13/13**. An
initial clang-tidy pass reported four new `modernize-use-scoped-lock` warnings in
the test queue. The four single-mutex `std::lock_guard` declarations were changed
to equivalent `std::scoped_lock` declarations; lock scopes, controlled ordering,
wait bounds and every assertion were unchanged. The condition-variable wait
retains `std::unique_lock`. Final exp validation after that test-only cleanup was
**13/13 focused**, and **2,841 full C++ = 2,839 passed + 2 skipped, 0 failures/errors**.
The final tidy check reported **0 new modernize/performance warnings**. The wx
`Aegisub` target built successfully; this is build compatibility, **not wx runtime
acceptance**.

Copied small exp evidence is retained under
`artifacts/gac-inline-thesaurus-20261025/exp-first/`; original exp evidence remains
under its `artifacts/thesaurus-load-invalidation-20261025/`. Start with the
[exp delivery receipt](../artifacts/gac-inline-thesaurus-20261025/exp-first/final-delivery.json),
[red XML](../artifacts/gac-inline-thesaurus-20261025/exp-first/red-tests.xml),
[final focused XML](../artifacts/gac-inline-thesaurus-20261025/exp-first/final-focused.xml),
[final full C++ XML](../artifacts/gac-inline-thesaurus-20261025/exp-first/final-full-cpp.xml)
and the [initial tidy review](../artifacts/gac-inline-thesaurus-20261025/exp-first/clang-tidy-review.json)
and [final tidy receipt](../artifacts/gac-inline-thesaurus-20261025/exp-first/final-tidy.json).
The copy contains no binaries and is not a distribution archive.

The exp commit was finalized with a documentation-only lifetime wording
correction: wrapper ownership is strong UI activation lifetime, while the worker
captures a weak lifetime. Its original validation identity `9623f1c58` and final
identity `bd705c79d` have identical product, test and CMake blobs; the
[revision receipt](../artifacts/gac-inline-thesaurus-20261025/exp-documentation-revision.json)
preserves this distinction.

### Gac post-integration validation

The repair was applied after documentation baseline `a2a23a0e8` and separately
validated on Windows x64 RelWithDebInfo. `gtest-run` and wx `Aegisub` built in the
existing `build-dir`; `AegisubGac` built in the existing
`build-gacui-preferences-validation`. No build configuration was replaced.
The direct wrapper/parser filter passed **13/13**, and the full C++ target passed
**2,984 = 2,962 passed + 22 skipped, 0 failures/errors**. The independent
`build-tidy` check found **0 new changed-code modernize/performance warnings**;
unrelated existing diagnostics remain in the logs. Neither wx nor Gac GUI
runtime acceptance is implied by these builds and unit tests.

Evidence: [direct results](../artifacts/gac-inline-thesaurus-20261025/merged-focused.xml),
[full C++ results](../artifacts/gac-inline-thesaurus-20261025/merged-full-cpp.xml),
[Gac build](../artifacts/gac-inline-thesaurus-20261025/merged-gac-build.json),
[test/wx build](../artifacts/gac-inline-thesaurus-20261025/merged-cpp-build.json),
[tidy](../artifacts/gac-inline-thesaurus-20261025/merged-tidy.json), and
[final source/binary binding](../artifacts/gac-inline-thesaurus-20261025/final-delivery.json).

Actual execution totals: exp had four build-target invocations (including two
`test-aegisub` runs), five test-process runs (one red, two focused green, two full),
one independent compileDB configuration and two tidy invocations. Gac had three
build-target invocations (including one `test-aegisub` run), two test-process runs
(focused/full), one independent compileDB configuration and one tidy invocation.
All completed within their finite bounds; the second exp full/focused runs bind
the final equivalent-lock cleanup, not an automatic retry of failed assertions.

At this cancellation-only checkpoint, no Gac thesaurus consumer, smoke scenario
or readiness API had been implemented. GUI was **0/4** (focused 0/2,
composition 0/2), with extra native diagnostics and CDB 0. The subsequently
authorized implementation, A1/A2/A3 failures and A4/I1 acceptance are recorded above.

## Readiness, paths and dictionary semantics

At preflight the [wrapper API](../src/thesaurus.h) exposed only `Lookup`,
`GetLanguageList` and `GetAsyncUiLifetime`, without a completion/state signal.
The observations below explain why the subsequently approved state API was needed.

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

## Pre-approval proposal (historical; subsequently authorized above)

1. **exp-first repair: completed and separately validated in exp and Gac.**
   The preceding sections retain the original red failures, final source
   equivalence and each checkout's own build/test results.
2. **Separate public-contract approval:** add a small UI-thread state query with
   `Unavailable`, `Loading`, `Ready` and a state-change subscription. Disabled is
   distinguished by the existing empty language option, not a second setting.
   Missing files and a caught load failure finish as Unavailable; Ready means
   the current request installed its dictionary, not that every dictionary entry
   has been validated. Only Ready plus empty Lookup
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

## Initial test gap and planned bounded acceptance (historical)

There were no tracked static `.idx`/`.dat` fixtures at initial preflight. The eight
[parser tests](../tests/tests/thesaurus.cpp) generate real LF/UTF-8 files at
runtime (28-63), covering ASCII entries, multiple parts of speech, phrases,
definition words different from the query, absent words and invalid offsets.
They did not cover the asynchronous wrapper or a Gac thesaurus workflow. The
authorized repair subsequently added the five wrapper tests above; at that
cancellation-only checkpoint they closed the cancellation regression gap, not
the Gac workflow or readiness-contract gap. Later shared/API tests and A4/I1
acceptance are recorded in the current implementation sections.

The pre-approval plan required two real language pairs and an independent literal
oracle for ordered groups/suggestions, using an ASS document with tags, escapes,
Chinese, emoji/non-BMP and repeated words. It required an explicit occurrence and
UTF-8/UTF-16 range rather than the spelling helper's unique-word assumption, with
full content, metadata, pending timing, active/selected/source IDs, selected
replacement and exact Undo/Redo/checkpoint checks. Job readiness and UI response
waits had to remain separate within one scenario deadline.

The focused plan included real right-click and Apps/Shift+F10, single-word and
phrase replacement, ready-but-no-result, disabled/unavailable states, and
representative stale/menu/focus/Save/rebind/close transitions. Composition had to
chain thesaurus, spelling, calltips, toolbar off/on, draft/history and Save/Close
in the same profile/document/session, followed by continued editing after a
same-profile restart without reseeding. A4/I1 now supply bounded execution
evidence; prior separate feature passes alone were not this composition's
acceptance. The direct still-open-popup causal gaps remain explicitly excluded
above.

The initial preflight used parallel A integration, B test-inventory and C independent
shared review, all read-only. **Builds 0; test runs 0; GUI 0/4** (focused 0/2,
composition 0/2); C GUI 0, extra native diagnostics 0, CDB 0. That stage made no
runtime failure or pass claim. For later Gac GUI acceptance, the limits remain 300/310/325
seconds per worker/supervisor/CTest and 900 seconds per build, with no automatic
rerun after failure. During that preflight, existing build configurations were
inspected, not changed.

No product/test/CMake/fixture modification, new worktree, large extraction or
cleanup was performed during that initial preflight. Its **located but unfixed**
conclusion is superseded by the authorized exp repair recorded above, not erased.
Public API approval and all thesaurus GUI acceptance were outstanding at that
checkpoint; current approval, implementation and bounded GUI acceptance are above.
Other platforms, DPI configurations and physical
input are untested. New Window, updater, markers, replace-all and whole-document
background services remain outside this batch.
