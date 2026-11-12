# Font audit native scenario

## Current safety-entry verification (2026-10-20)

The strengthened native scenario passed all **13 exact cases** in
**19.55 seconds**, with a normal integer-zero process exit, in Windows x64
RelWithDebInfo. Accepted raw evidence is in
`build-gacui-preferences-validation/artifacts/font-audit-safety/accepted/gacui-font-audit-http-96131b83a5a04d9b8992f926579871d8/`.
The parent is `10ce06ddc`; this verification covers the subsequent isolated
Font Audit safety-entry correction, not the earlier TOOL-02/09 run.

The actual generated Gac dialog, Workspace File menu and guarded Editor commands
run on the existing private inactive desktop. HTTP native IO identifies the
actual window by title and exact control-tree bounds. No global input or system
clipboard is used. Names and Variants use fixture-only owner buttons to invoke
the production commands; All uses the actual production File menu leaf. This is
real native GUI verification in an owned fixture, not a separate launch of the
normal program entry and not a mocked font plan.

### Exact case matrix

| Case | Distinguishing checks |
| --- | --- |
| `Names_initial_shared_safe_plan` | Ten name and nine variant findings checked individually by source identity, safe, reason and selected; actual checklist, summary and each Details row |
| `Names_checklist_rejects_unsafe_and_selects_safe` | Native Space reaches the actual ItemChecked event; unsafe remains unchecked, safe can be selected; Clear/Select Safe |
| `Names_language_rebuild_preserves_safe_contract` | Localized and English target changes retain each safe/reason/selected value, actual Details and unchanged document/history |
| `Names_cancel_preserves_document` | Escape, owner restoration, exact complete document and unchanged history |
| `All_rebuild_preserves_other_selection` | Both option rebuilds use safe plans without resetting the other category's manually cleared/selected state |
| `Names_stale_apply_rejects_and_rebuilds` | A genuine external actor edit makes Apply stale; actual SDK error window, capture and OK dismissal; refreshed safe plan |
| `Names_apply_undo_redo_exact_document` | Only the three approved override names change; one audit transaction, two-level Undo/Redo distinguishes the external edit; row selection retained |
| `File_menu_all_cancel_preserves_document` | Native production File-menu route and cancellation preserve the full document |
| `Variants_permission_rebuild_shared_safe_plan` | Native unsafe variant check is rejected; default implicit pin and opt-in explicit pin checked individually; actual Details before/after permission change |
| `Variants_apply_undo_redo_exact_document` | Only the two approved span pins change; all style fields, numeric weight and transformed state remain literal-preserved; complete Undo/Redo |
| `Invalid_input_and_post_apply_reopen` | Invalid timing blocks opening; corrected input allows reopen; applied pins do not recur as safe findings |
| `Save_via_editor_command_exact_document` | Native owner button invokes actual `subtitle/save`; revision advances by exactly one saved checkpoint, committed revision and selection stay unchanged; complete disk literal and modified=false |
| `Normal_exit_private_font_lifetime` | Normal process exit, five original audit captures plus stale-error capture, successful FR_PRIVATE registration/unregistration and final saved artifact |

The runner has fixed per-finding oracles, including `current_name`,
`recommended_name`, source kind/entry/override/style/comment, safe and reason.
Actual checklist checked values are observed separately from selection data.
Details assert the literal category, source, family/current/recommended name,
status, complete Reason and exact Rule; one row cannot accidentally pass by
showing another row with the same safety reason.

### Preserved failures and regression value

The four-run primary budget was not reset; all attempts remain under
`artifacts/font-audit-safety`:

1. `diagnostic/gacui-font-audit-http-b4a74dd9e9b7484a81e342a8934b501b/`:
   unchanged production code with read-only finding observations confirmed the
   old first-open eight-selection oracle was stale, not evidence of missing Arial.
2. `red/gacui-font-audit-http-266faf25d6b746c7b14718710796878c/`:
   targeted counterfactual retained the actual old low-level rebuild while adding
   only the readable Reason mapping. Initial analysis and native unsafe-name
   rejection passed; `Names_language_rebuild_preserves_safe_contract` then failed
   exactly at finding 0: expected safe=false, observed true. Localized rebuild
   reselected eight candidates. `targeted-red.patch` records this source/test
   variant; it is not described as a pristine parent-revision run.
3. `green/gacui-font-audit-http-a7ac23a8b1114ea1b9d405c63d297f9a/`:
   unified safe-entry code passed the first eleven cases. The new Save oracle
   incorrectly expected no document revision change. Existing `SaveAs` publishes
   one saved checkpoint without a new committed edit; raw revision 12 to 13,
   unchanged entries and exact disk data confirmed that contract. Only this
   oracle was corrected to exact +1, with additional unchanged committed-revision
   and selection checks. No production Save code or content assertion was relaxed.
4. The accepted run above passed all thirteen cases. The language defect's
   distinguishing assertion is unchanged from the red run; later Save checks and
   one read-only observation were corrected before final acceptance.

## Reproduction

From the repository root, preserve the established Gac automation build's
configuration (`AEGISUB_GACUI_AUTOMATION_TRIAL=ON`):

```powershell
cmake --build build-gacui-preferences-validation --config RelWithDebInfo --target gacui-font-audit-http-smoke --parallel
ctest --test-dir build-gacui-preferences-validation -C RelWithDebInfo -R '^gacui_font_audit_http_smoke$' --output-on-failure
```

Alternatively run `tests/smoke/run-gacui-font-audit-http-smoke.ps1` with
`-Executable` and `-ArtifactsRoot` set to repository-relative build outputs.
The worker retains its immutable 105-second total deadline, five-second HTTP and
ordinary observation limits, explicit 20-second first-start/first-catalog limits,
115-second outer wait and finite shutdown waits. CTest has a 135-second total
limit. A timeout fails; no global timeout increase or retry loop masks failure.

## Actual native fonts and conservative literals

Actual Windows Arial and Courier New must resolve to their canonical names.
The existing `tests/fixtures/gdi-fonts/bold.ttf` is registered with
`AddFontResourceExW(FR_PRIVATE)` before runtime/catalog initialization and removed
with `RemoveFontResourceExW(FR_PRIVATE)` after runtime shutdown. Both results
are checked. No system-wide install/uninstall occurs, and no catalog or resolver
profile is fabricated. The existing fixture SHA256 is
`469d463d1ec240ef78606ba57fe6b89da58734fbcdb239628e25364ad07bcf2f`.

`font_audit.ass.in` has ten events and four styles, noncontiguous selection,
vertical names, Unicode, comments, drawings, font transforms, empty resets,
missing family/style, explicit variants and numeric weight. The active
`font_audit_stale_before_expected.txt`, `font_audit_stale_names_expected.txt` and
`font_audit_stale_variants_expected.txt` are complete literal style/event oracles,
not expected data generated by executing the candidate implementation.

Only the event-0 Courier New override, event-2 Arial override and comment-event-3
Courier New override are safe name changes in this environment. Default and
Vertical style names, both event-4 names, the unproven raw vertical alias and
missing names remain unchanged. The unresolved `AbsentStyle` event blocks
style-changing global preservation, including the BoldOnly style pin. The default
safe variant is the event-6 implicit span; explicit permission adds event-7's
replacement of `\b0` with `\b1`. Numeric weight and font transforms remain
report-only. These are shared-core results for this representative document,
not GUI-specific safety rules or a claim that all vertical names are unsafe.

## Raw artifacts and limits

A successful run includes thirteen `case-*.json` receipts, per-row Details
receipts, ordered `state-*.json`, `requests.jsonl` and original HTTP responses,
`fixture-result.txt`, `state.json`, saved `input.ass` and copied `final.ass`,
`font-manifest.json`, `private-font-lifetime.json`, `result.json`, `supervisor.json`,
logs, five `audit-*.png` originals and `message-1.bmp`. The integrator reviews
original pixels separately from data assertions.

The evidence index is
`build-gacui-preferences-validation/artifacts/font-audit-safety/final-validation.json`.
The older 2026-10-08 record is historical; it cannot override the imported
conservative policy or serve as current acceptance. Font install/remove during
an open dialog, deferred owner teardown, other DPI/platform configurations and
accessibility matrices remain unverified. SDK notification creation uses the
existing owned substitution, but the window is actually displayed, captured and
dismissed with native IO; no result is preprogrammed or auto-accepted.

> Evidence availability: `targeted-red.patch` has been removed from the artifact directory. See the [validation artifact index](gacui-validation-artifact-index.md) for the cleanup scope and retained evidence.
