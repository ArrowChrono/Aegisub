# GacUI secondary subtitle sources

## Scope

This document records the secondary-source and bitmap-rendering increment under VIDEO-05. It extends the ordinary-text secondary intake described in [project input](gacui-project-input.md); it does not make the VIDEO-05 family complete. The implementation is integrated, but VIDEO-05 and end-to-end GUI acceptance remain partial.

The secondary strip can use the current script, an external text subtitle, a PGS SUP file, a VobSub IDX/SUB pair, or a Matroska source with an explicitly selected subtitle track. VobSub and Matroska track choice is request-owned; cancellation leaves the previously published source active. Embedded Matroska results are tied to the accepted video identity and are discarded if that video identity changes before publication.

Bitmap subtitles use an independent packet decoder/render path. Readiness requires the active secondary source, video source generation and open revision, and the main displayed frame to agree with the bitmap upload and actual draw acknowledgement. A loaded packet, cleared pending flag, or historical frame is not evidence that the current bitmap was drawn.

## Source following, reload, and isolation

Use Current Script switches the strip to the active primary document as a read-only presentation source. Loading or reloading an external or embedded secondary source does not adopt it as the primary document and does not modify primary content, dirty state, history, backup, or subtitle MRU.

External file watching covers the selected source and, for VobSub, its companion file. A changed source is fingerprinted off the UI thread; reload waits until secondary input is ready and the strip is enabled. While a scan is busy, later notifications coalesce into a pending scan. Replacing the selected source or clearing the watcher invalidates stale generations. A cancelled or failed load retains the prior published source.

Arming a new source unconditionally marks one initial reconciliation pending. The watcher first scans the source and companion to establish a successful baseline fingerprint; only then may it consume that pending reconciliation and request one reload. This does not depend on a filesystem notification arriving before the baseline. The reload establishes the active content against the watched baseline and does not loop. This conservative ordering can cause one extra read, but avoids a change racing with watcher setup and leaving loaded content out of sync with the watch baseline. Re-publishing the same path does not re-arm the watcher.

The bitmap packet parser does not currently observe the stop token throughout its internal parse. Cancellation during a large parse may therefore be delayed; the maximum delay is unknown.

## Remaining VIDEO-05 work and verification

The following parity remains outside this increment: wx-style quick switching among previously loaded sources; secondary provider preference following/selection; style-catalog directory watching; persistence of embedded-source selections; legacy-specific embedded track selection parity; and non-Windows acceptance. The migration ledger remains **Partial**.

The post-CSRI-fix full C++ unit run reports 3,223 total tests, 3,201 passed, 22 skipped, and 0 failures/errors. Its result artifact is `build-dir/tests-runtime/secondary-sources-completion-results.xml`.

GUI acceptance remains partial. Round 1 passed 1 of 6 suites; actual PGS decode and frame-draw assertions passed, while later video/compatibility and workspace shutdown stages exposed a shared CSRI lifetime defect. CDB evidence from `secondary-video-debug-3` showed two independent VideoSession retirement threads concurrently calling `csri_close`; the CSRI provider destructor released its lock before its owned members finished destruction. The shared fix was made exp-first in `7a61f1d65` and merged into Gac as `afbc588a9`. Round 2 and round 5 each had clean passes for loader, session, video-default and video-compat. This is bounded evidence for the identified lock-lifetime fix, not a general memory-safety certification.

The workspace scenario produced six new secondary-source receipts in round 5, and its later preference-route checks passed. The full workspace suite still failed at the existing `RequireVisualRail` contract: after commit `34407e833ad5` changed icon size and scroll ownership, the untouched smoke assertion still expects a minimum rail width of 26 px and the former pane origin/order, while the current `16 + 8` allocation is 24 px. This task did not expand scope to rewrite that existing geometry acceptance; the failure does not establish full workspace-suite success. Round 4 had exposed `WorkspaceSecondaryBusyReloadPreservesNewerHiddenPreference` as a true red regression. The reload-enable propagation fix makes that case and all six new secondary receipts pass in round 5, preserving a newer user-hidden preference during reload.

Round 6 media evidence is retained under `build-gacui/artifacts/gacui-media-commands-20463d99f2a1462dbc76aa1b122574ae`. The new secondary-source menu receipt and `MediaMenusUseXmlLeavesAndNativeViewState` passed. Multiple existing video-sizing, detached-window and context-menu checks also passed. The cross-native leave correction passed the targeted media-menu stage. The complete media suite still failed later at the XML editor-menu inventory: the assertion introduced by `7e3d1384ae` expects 100 entries, while current HEAD and worktree both contain 101. The unique additional `app/language` → `appLanguage` entry, added by `d905d29fc5` for next-start language selection, is not a worktree-only change; all five secondary commands are in `media_items`. This is a stale inventory assertion, not evidence of an extra secondary command. The assertion was not corrected and the media suite was not rerun. Final media tidy exited 0 with no modernize or performance findings.

Uncovered scenarios remain: advanced-load busy/hidden combinations; embedded failed-open behavior; controlled races during initial baseline reconciliation; non-Windows acceptance; and bounded cancellation latency while the bitmap packet parser is in its non-stop-aware parse. These limits, together with the partial GUI result, keep VIDEO-05 Partial.
