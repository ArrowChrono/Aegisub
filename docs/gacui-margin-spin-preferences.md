# GacUI margin spin step preferences

Interface → Edit Box now edits the shared `Subtitle/Edit Box/Margin Spin Step`
option through the native integer spinner. The inclusive range is 1..10000,
with bundled default 1. Invalid text remains visible and disables acceptance;
manual subtitle margin entry still accepts any integer in the original
-10000..10000 range, without quantizing it to a step multiple.

The editor's NumericSpinner host request, metadata edit service, selected-row
update and history pipeline remain authoritative. Each mouse-arrow or unmodified
Up/Down request reads the current shared option, so Apply, OK and confirmed
Restore affect an already-open editor immediately. The former parallel editor
key handler is removed. The fixed construction-time capture originated in
`65ecc9548`; the readonly Preferences placeholder left that consumer unreachable
from the native settings UI. No second configuration store or spin algorithm is
introduced. Layer stepping remains one.

Since the user's 2026-10-26 follow-on decision, complete integers typed in the
four editor numeric fields commit immediately without replacing raw text/caret;
empty or unparsable input stays draft. Parseable out-of-field-range integers
retain Gac's clamp rule. This does not change the Preferences spinner's staged
input/acceptance semantics or Actor/Effect's Enter contract. Full selected-row
margin tuples, explicit-step fallback, refresh and history boundaries are
specified in [numeric metadata spinners](gacui-numeric-metadata-spinners.md).

## Reproduce

Run from the repository root using a matching existing Automation-trial build:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui-preferences-validation/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/margin-spin -Port 8940 -MarginSpin
```

The scenario keeps private profiles and native desktop isolation, the original
110-second worker and 120-second supervisor deadlines, and bounded requests.
It retains invalid input, inclusive bounds, real native preference arrows and
editor Up/Down, pending complex metadata and UTF-16 caret, full document/history
state fences, exact one-key Apply scope and final saved ASS. Dialogue and Comment
selection edits use independent expected event values. Existing history is
preserved across preference-only operations; full Undo-stack replay is not
claimed by this scene.

## Historical verification

The focused run passed all 22 named assertions in 20.120 seconds, with normal
exit, a native final-composition BMP paired with its complete JSON state, all
case snapshots and an exact final ASS event oracle. The original deadlines and
all invalid-input and complete-preservation assertions remain in place.

Diagnostic attempts are retained separately. One sent a key while the native
arrow button still owned focus. Another incorrectly expected ordinary metadata
Enter to leave the visible Actor uncommitted across selected rows, then captured
the draft value before the queued commit completed. The final scene explicitly
focuses the text editor, checks the existing visible-Actor Enter contract, and
waits for the exact complete committed event sequence within the same five-second
operation bound. No production fix for these test-input/oracle errors is claimed.

The production `AegisubGac` target built successfully. The full C++ target ran
2866 tests from 287 suites: 2843 passed, 23 skipped and none failed. All four
changed C++ sources completed clang-tidy; included-header and existing
readability findings remain. The new step-provider copy finding was removed by
moving the provider into the existing key-handler closure; no new owned
modernize/performance/compiler findings remain.

Verification uses a separate `build-gacui-preferences-validation` directory,
seeded from the effective main Gac configuration with Automation trial enabled.
The existing main directory has trial disabled, while the old entry-trial cache
lacks Windows Unicode flags. Their diagnostic failures remain artifacts; their
configuration settings were not overwritten. Visual Tools are not part of this
change.

On the final Margin version, complete generic Preferences passed all 13 behavior
groups in 96.208 seconds under its unchanged 110-second worker limit. Real
main-entry persistence passed all 27 assertions in 38.477 seconds, including
two normal process exits, fresh-profile persistence and the existing rejected
CLI cases. The final production build and complete C++ test target both returned
zero again after the step-provider move.

## Numeric-spinner follow-on verification (2026-10-26)

The existing Margin Spin Preferences fixture again passed all 22 groups with
normal exit (worker 22875.9538 ms), and complete generic Preferences passed all
14 current groups (78771.6061 ms). The original bounded fixture deadlines remain.
An existing Restore oracle had not followed the now-editable 15-color editor
palette; `678a749aa` fixes only that exact comparison scope with independent
UI/disk values and retains pre-Restore sentinel checks. Its initial failure is
not discarded.

Real-entry A3 and same-session I1 then passed Apply/Cancel/OK, continued
mouse/keyboard consumption, same-profile non-reseeded restart and step-7 saved
output with complete config/hotkey oracles. See the
[final validation record](gacui-numeric-metadata-spinners.md#validation-record)
for the source/binary binding, all failures, budget and platform/DPI limits.
