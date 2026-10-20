# Font audit native scenario

Central native verification passed on 2026-10-08 in RelWithDebInfo x64.
Fresh evidence is in
`build-gacui/artifacts/gacui-font-audit-http-98716f7ae23e48f48e16c5e63e744868`.
The result records four representative scenario groups and normal integer-zero
process exit. Original generated-dialog captures were reviewed by the integrator;
parser/diff checks were not used as substitutes for native or visual evidence.

## Reproduction after integration

From the repository root, configure the established Gac automation build with
`AEGISUB_GACUI_AUTOMATION_TRIAL=ON` without changing the existing configuration.
Build `gacui-font-audit-http-smoke`, then run the CTest test
`gacui_font_audit_http_smoke`, or run
`tests/smoke/run-gacui-font-audit-http-smoke.ps1` with `-Executable` and
`-ArtifactsRoot` set to repository-relative build output directories.

The supervisor uses the existing private, inactive desktop helper. It never
uses global input or the real clipboard. The worker deadline is 105 seconds;
ordinary observations and HTTP requests have five-second deadlines; the first
startup and first full catalog scan have explicit 20-second deadlines. The
outer process has a 115-second wait and finite three-second shutdown waits;
CTest has a 135-second total timeout. A timeout fails, not retries indefinitely.
These source budgets account for fresh installed-font enumeration, several
live four-role profile scans, target changes, stale rescan, explicit-option
rescan, a real nested notification loop and full multilevel Undo/Redo. They
are not measurements or adjustments made to conceal an observed failure.

## Actual native fonts, without system installation

Actual Windows Arial and Courier New must resolve to their canonical names.
Their complete installed RBIZ families do not reliably produce a safe implicit
variant fix. Variant mutation therefore uses the existing real repository
`tests/fixtures/gdi-fonts/bold.ttf` as an enumerated process-private font, not
an injected catalog or fabricated resolver profile. Only its Bold face is
registered with `AddFontResourceExW(FR_PRIVATE)` before AppRuntime/catalog
initialization. It is removed with `RemoveFontResourceExW(FR_PRIVATE)` after
runtime shutdown; failed registration/unregistration fails the trial. A RAII
fallback removes it on exceptional fixture teardown, and process termination
also retires private registration. No system-wide install/uninstall occurs.

The fixture SHA256 is
`469d463d1ec240ef78606ba57fe6b89da58734fbcdb239628e25364ad07bcf2f`.
The runner copies and verifies these exact bytes and emits `font-manifest.json`.
Successful native completion must emit `private-font-lifetime.json` confirming
registration and unregistration. Safe fixes must arise from the production
catalog and observed GDI resolver; absent prerequisites fail explicitly.

## Native coverage

The ten-event, four-style ASS fixture includes noncontiguous selection,
vertical names, Unicode, comments, drawings, nested transform font tags,
empty font resets, missing families/style, explicit bold/italic, numeric weight,
and complete unrelated timing/metadata/color/geometry style fields.

Native HTTP input operates generated dialog controls. Fixture-only owner
buttons invoke the guarded Normalize and Variants production commands. All
uses native clicks on the actual production Workspace File menu and its audit
popup item; popup/message targets are verified against the real HTTP control
tree using native title plus exact composition bounds, not guessed IDs.

Names covers safe checklist toggling, Clear/Select Safe, Localized/English
rebuild, Escape/cancel/reopen and atomic style/override application. A native
F9 gesture intentionally performs one fixture-only external actor transaction on the three selected rows
while the audit is open. Native Apply must display the production stale error
through the actual SDK-created notification window. The runner captures that
window, clicks its actual OK control, requires notification return and plan
refresh, then applies again successfully. Full literal two-level Undo/Redo
separates the external actor edit from the font transaction.

Variants requires exactly two default safe pins (a BoldOnly style and an
implicit explicit-font span). An explicit `\b0` span remains review-only until
Allow replacing explicit overrides is checked; it then supplies the third safe
pin. Native Apply must set the style Bold field, insert a local `\b1` block,
and replace the eligible explicit `\b0` with `\b1`. Numeric `\b550` and a
transformed font span remain report-only and byte-preserved. Full literal
Undo/Redo verifies the entire document, not only changed text. Reopen confirms
already-applied fixes do not recur. Invalid owner timing blocks opening audit.

`font_audit.ass.in` is the complete input. The checked-in names/variants and
stale-before/stale-names/stale-variants expected files are independent complete
style/event literal oracles. Their entries follow the existing shared wx audit
contract: variant style pins serialize Bold as `-1`; a missing explicit bit
is inserted in its own override block immediately before the selected plain
span; an eligible explicit bit after the target font is replaced in place.
They were not obtained by executing the candidate implementation or its output.
The saved final ASS must exactly match the stale-variants literal oracle.

Successful native runs must produce five `audit-*.png` dialog captures, an
actual `message-1.bmp` stale-error capture, ordered `state-*.json` observations,
`requests.jsonl` and HTTP response files, `fixture-result.txt`, `state.json`,
`final.ass`, `font-manifest.json`, `private-font-lifetime.json`, `result.json`,
`supervisor.json`, and process logs in a fresh build/artifacts run directory.
Only a completed native run with these artifacts supports a behavioral pass.

## Still unverified boundaries

The original source-lane checkpoint had not yet been compiled or run. It is
superseded by the dated central verification at this document's opening and
the [font-audit validation record](gacui-font-audit.md); it is not a current
blanket absence of compiler/static/native-visual evidence. Font-install/remove
mid-dialog revalidation and owner teardown while deferred modal completion is
queued remain unverified. The [migration ledger](gacui-migration-ledger.md#tools-dialogs-scripts-and-export)
does not renew those runs for a new source/configuration. SDK
notification windows are the existing process-owned trial substitution for
message-box creation, still actually displayed and dismissed with native IO;
no notification result is preprogrammed or auto-accepted. These limits must
remain distinct from completed integrated native evidence.
