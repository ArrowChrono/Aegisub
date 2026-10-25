# GacUI current-line ASS inline spelling (EDIT-13)

**Focused A5 and primary composition I2 passed on 2026-10-25.** These are
spelling-batch identifiers, not the earlier calltip attempts. The three-stage
focused workflow and four-stage composition each completed three normal
process lifetimes on Windows x64 RelWithDebInfo at 120 DPI. This closes the
bounded current-line spelling workflow, not all of EDIT-13.

## Product and shared capability contract

The ordinary body remains the stock `GuiDocumentViewer`. The adapter uses
shared `TokenizeDialogueBody`, `SplitWords` and `SyntaxHighlight` with the
existing checker. Only `WORD` tokens are checked; overrides, drawings and ASS
escapes retain shared-parser exclusion semantics. UTF-8 byte ranges, fixed
UTF-16 bookmarks and native carets use the existing conversion boundaries.

`SPELLING = 32` is a special style, not a palette index or a syntax bit flag.
It projects as the normal foreground plus stock underline. Other syntax
foregrounds remain intact. No squiggle renderer, overlay, parser or dictionary
backend is added. Syntax OFF suppresses decoration, not the suggestion menu.
The wx menu is likewise independent of Syntax; its disabled-highlighting
branch does not explicitly clear old spelling indicators, so this is not a
claim of wx pixel equivalence on that transition.

The explicitly approved shared `SpellChecker::IsAvailable()` query reports
current backend capability without treating Hunspell's unchecked `CheckWord`
success as a loaded dictionary. Hunspell publishes availability after its
existing initialization completes; reset, disabled language and missing
dictionary pairs are unavailable. Cocoa checks the system checker and selected
language membership. Factory absence, empty language and unavailable dictionary
remain distinct from checked words. This is not comprehensive validation of
arbitrarily corrupted/unreadable Hunspell dictionaries; Cocoa was not executed.

`Tool/Spell Checker/Language` and `Path/Dictionary` remain the only settings.
Language notifications schedule rechecking after option emission, without
depending on subscriber order. Path changes only invalidate the provider's
language list, as before. New checker construction and the existing language
reload boundary resolve the then-current path; there is no new path hot reload,
second language value or consumer-side flush. The existing standalone Spell
Checker's draft-commit policy is unchanged.

## Interaction, transaction and lifetime

Mouse hit-testing and Apps/Shift+F10 at the caret open a stock dynamic menu.
The accepted keyboard path opens at the caret and chooses with targeted mouse
input; keyboard-only item navigation is not claimed. Word lookup keeps the
existing wx half-open token policy. UI labels use localization; dictionary
codes and suggested words remain data.

A menu target binds source, revision, line ID, complete expected text, byte and
bookmark ranges, language and interaction identity. Application additionally
checks the live viewer text, readiness and the actual owned focus family.
Cancellation, edits, row/rebind changes and shutdown revoke old intent.
Native activation can move from the main window into its own spelling menu or
language submenu; that is not external focus departure. Deferred loss checks
retain lifetime/interaction guards, while main-window mouse interaction retires
the menu before the new action continues. No SDK or native-input bypass is used.

One suggestion uses `ApplySpellCheckReplacement` for one text transaction and
body-only reload; grid refresh is guarded against selection-driven full reload.
Pending timing, other fields and selected/active rows are retained. Replacement
selects the corrected word; history restores the exact before/after bookmarks.
Pure projection updates create no history or dirty state. Successful saves emit
`file_saved`, not `content_changed`; the consumer listens to that boundary and
performs a real queued projection refresh for the new general revision.

The history scenario first proves pending timing is unchanged by replacement,
then explicitly commits timing as a separate action. It performs exactly Undo
timing, Undo spelling, Redo spelling, Redo timing. It does not change or promise
new generic Undo-with-pending-draft behavior.

Implementation: `src/ui/gacui/editor_window.cpp/.h`,
`src/ui/gacui/ass_syntax_style.cpp/.h`, and the shared checker interface/backends.
The checker is editor-owned and synchronous, limited to the current line.

## Actual acceptance and reproducible evidence

Both entries use `tests/smoke/run-gacui-entry-persistence-http-smoke.ps1` and
`gacui_entry_inline_spelling_http_scenario.ps1`, with real Hunspell dictionaries
under `tests/smoke/fixtures/gacui/inline-spelling-dictionaries*`. No mock spelling
result establishes GUI acceptance. The new observer is read-only and does not
invoke checking, move carets, open menus or choose suggestions.

| Exact stage | Verified boundary |
| --- | --- |
| `EntryInlineSpellingRenderedUnicodeMouseReplacementPreservesDraftAndExactHistory` | Visible underline/foreground, Chinese/emoji offsets, tag/drawing/escape exclusion, real mouse choice, pending timing and exact complete-ASS history |
| `EntryInlineSpellingRealInputKeyboardMenuLanguagesAndRetirementUseOneDocument` | Caret menu, cancel/body-control-focus/row retirement, no suggestions, actual insertion/deletion on a 713-character line, shared Disable/en_US/en_GB changes |
| `EntryInlineSpellingCalltipSmartInputToolbarAndStandaloneLanguageCompose` | I2 only: actual calltip highlight and toolbar layout changes, smart pair/delete, standalone Spell Checker language writeback without immediate config flush |
| `EntryInlineSpellingSaveRestartHiddenMarksAndFreshDictionarySession` | Real File-menu retirement and rebind, old-session dictionary behavior, Save/Close, same-profile restart, syntax-off replacement, unavailable language, new-session/language-reload path and final normal exit |

Syntax OFF is an explicit, exactly checked stopped-process config delta before
the second lifetime, not a promoted Preferences preview. The third lifetime's
new-path acceptance includes an explicit unavailable-to-en_US language reload;
the provider unit test separately proves fresh-construction path behavior.

Evidence index: `artifacts/gac-inline-spelling-20261025/`. Start with
`a5-acceptance-summary.json`, `integration-02-acceptance-summary.json`,
`a5-binding.json`, `integration-02-binding.json`, and the cleanup readbacks.
The actual runtime source is parent `98d2ba6d1` plus the recorded feature patch
and new-source snapshots. I2 uses the identical A5 product binary and only the
reviewed scenario initialization correction. Final delivery records source
equivalence rather than claiming a post-commit runtime rerun.

Raw A5: `build-gacui-preferences-validation/artifacts/entry-inline-spelling/`
`gacui-entry-persistence-f5616f2c5ca84660acc6bacf46e40587-profile Ω space/`.
Raw I2: `build-gacui-preferences-validation/artifacts/entry-inline-spelling-integration/`
`gacui-entry-persistence-6c4c07e0d9b446ecabc1715b1780a9a5-profile Ω space/`.
Both retain raw Controls/IO, complete document/draft/history snapshots,
source/caret/range identities, native owner/client/DPI mappings, screenshots,
normal launch receipts and exact config/source/saved-byte comparisons.

A5 worker: 46,320 ms; I2 worker: 52,191 ms. Each has three exit-code-zero launches,
no reseeding, no unexpected config change and zero remaining recorded processes
or listeners. Root visual review covered A5 images 1/56/73 and I2 calltip
editor/popup 49 plus image 60 after standalone language writeback. I2's real
insertion-to-fresh-observation measurement was 172 ms on 713 characters; this
includes observation overhead and is not a rendering-latency or scheduling SLA.

## Preserved failures, attribution and budgets

| Attempt | Actual result | Owning boundary and retained attribution |
| --- | --- | --- |
| A1 | Failed; zero complete stages | Observer used following-character affinity at a half-open word end. Adjacent emoji metrics differed. Fixed to start(false)/end(true), matching SDK/UIA; exact geometry assertions unchanged. `a1-attribution.md`, `a1-correction-review.md` |
| A2 | Failed; zero complete stages | Targeted popup activation caused main-window focus loss to revoke the new consumer's own menu. Fixed owned-focus-family classification. `a2-source-attribution.md`, `a2-input-audit.md`, `a2-correction-review.md` |
| A3 | Failed; two stages | Save-only revision lacked a current-projection refresh; source/text/menu were otherwise current. Added the existing file-saved subscription. `a3-source-attribution.md`, `a3-correction-review.md` |
| A4 | Failed; two stages | Real File menu opened while spelling stayed visible. Native `ClosePopupsOf` is not part of direct IO listener dispatch; the consumer now retires its own intent at main routed mouse input. `a4-source-attribution.md`, `a4-correction-review.md` |
| A5 | Passed all three focused stages and normal lifetimes | No earlier failure is retroactively accepted |
| I1 | Failed; two stages | Reused calltip oracle's table was initialized only by its replaced scenario. Added one initialization per new scenario, not per assertion. `integration-01-attribution.md`, `integration-01-correction-review.md` |
| I2 | Passed all four composition stages and normal lifetimes | Same accepted product; all failed scenarios/evidence retained |

These omissions originated in this batch's uncommitted consumer/observer/scenario,
with introductions retained in the per-attempt source snapshots, not an existing
shared-provider or saved-calltip commit. A2/A4 attribution combines actual input
and state with traced source; it is not a fabricated native callback trace.
Failure binaries/PDBs are retained; I1/I2 share the A5 binary snapshot.

Original allowance: focused 2 and composition 2. The user separately authorized
one extra focused entry three times, after each exhausted allowance. Actual use:
focused A1-A5 = 2 original + 3 supplemental; composition I1-I2 = 2. C used zero.
Every entry kept worker/supervisor/CTest deadlines of 300/310/325 seconds, with
no wrapper rerun loop. Builds were serial with 900 seconds per invocation.
No CDB, extra native diagnostic entry, global input or real clipboard was used.

## Build/test scope and exclusions

`AegisubGac` and the affected wx `Aegisub` target compiled/linked in their existing
RelWithDebInfo configurations. `test-aegisub` completed 2,979 cases: 2,957 passed,
22 existing skips, zero failures/errors (`full-cpp-05.xml` and its summary).
The three real-Hunspell availability tests were written before the API; the
missing-method red build is retained. Their focused run plus 16 existing
`lagi_syntax.*` cases and setup passed 20/20.

Clang-tidy used the independent `build-tidy` database and verified actual
generated-header precedence. Full default-rule checks were retained across the
changed translation units and observer-consuming main; subsequent tiny listener
deltas were checked with the repository's modernize/performance subset and its
existing exclusions. No new changed-line modernize/performance warning remains.

Not covered: macOS/Cocoa or other platforms, other DPI/rendering configurations,
physical keyboard/IME/clipboard, arbitrary corrupt dictionary diagnostics,
keyboard-only menu selection, or full replay of retired callbacks. Stale action
guards have source review; actual GUI retirement covers reachable user paths.
No thesaurus, replace-all, background/full-document service, new user-dictionary
UI, autocomplete, markers/swatches, Lua/code-mode or drag parity is added.

## Evidence closeout (2026-10-25)

The raw spelling evidence is retained in
`artifacts/session-closeout-20261025/inline-spelling-evidence.zip`, with entries
under `primary/<original repository-relative path>`. The adjacent
`archive-receipt.json` records all 7,311 entries, complete CRC verification,
stable source inventory and selected binary/result hashes. A1-A4/I1 failures,
A5/I2 acceptance, source snapshots and static-analysis outputs remain included.
Only the verified archived directory copies were removed; small root-level
delivery, binding and result receipts remain directly readable at their original
artifact location. Restore only the required entries to their original relative
paths when following an earlier raw-evidence reference. This is not a standalone
distributable package and cleanup adds no runtime acceptance.

The completed calltip checkout was removed after clean/ignored/submodule checks;
its `agent/gac-ass-calltips` branch and `650ed1c0` commit remain available, as does
`artifacts/gac-calltips-20261025/evidence.zip`. Current build trees, unrelated
worktrees and user changes were retained. The closeout directory also contains
`worktree-cleanup.json`, `migration-progress.txt` and `next-session-prompt.txt`.
The latter is a proposed new-session request, not work executed by this closeout.
