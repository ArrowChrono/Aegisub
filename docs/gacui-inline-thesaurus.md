# GacUI inline thesaurus preflight and shared repair (EDIT-13)

**Gac consumer implementation remains paused on 2026-10-25.** The authorized
exp-first cancellation repair was committed as
`bd705c79dc4e876f8b12d910dd611101299fd049` and has been integrated and validated
in the Gac checkout. The current-line ordinary ASS
thesaurus consumer is still missing, and the separate public readiness contract
still requires approval. EDIT-13 remains **Partial**, with thesaurus GUI **0/4**.
The initial source-only investigation below is retained as history; the later
real-wrapper reproduction and repair evidence are recorded separately.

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

No Gac thesaurus consumer, smoke scenario or readiness API has been implemented.
GUI remains **0/4** (focused 0/2, composition 0/2); extra native diagnostics and
CDB remain 0. No GUI or HTTP acceptance entry was launched.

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

## Remaining proposal awaiting authorization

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

## Test gap and bounded acceptance after the gate

There are no tracked static `.idx`/`.dat` fixtures. At initial preflight, the eight
[parser tests](../tests/tests/thesaurus.cpp) generate real LF/UTF-8 files at
runtime (28-63), covering ASCII entries, multiple parts of speech, phrases,
definition words different from the query, absent words and invalid offsets.
They did not cover the asynchronous wrapper or a Gac thesaurus workflow. The
authorized repair subsequently added the five wrapper tests above; they close
the cancellation regression gap, not the Gac workflow or readiness-contract gap.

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
Public API approval and all thesaurus GUI acceptance remain outstanding.
Other platforms, DPI configurations and physical
input are untested. New Window, updater, markers, replace-all and whole-document
background services remain outside this batch.
