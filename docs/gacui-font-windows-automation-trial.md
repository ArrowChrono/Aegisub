# Custom font picker Windows HTTP E2E

This opt-in process scenario exercises the production custom chooser through the
real `EditorWindow` Font button and `PickFont`, not a directly constructed picker
or `GetDialog()->Show`. The owner uses the production interaction sink with its
active lifetime. It never opens the system font dialog or injects a synthetic
font catalog.

## Prerequisites and independent oracles

Startup explicitly requests the actual platform font catalog snapshot, records
its warm-up elapsed time, and requires real Arial and Courier New records. This
preparation is inside the bounded process budget. It does not claim coverage of
the supported cold-catalog/fallback UI path.

The runner supplies three complete ASS events with independent Unicode text,
timing and metadata. Rows zero and one are selected; row two must remain exactly
unchanged. The active caret is UTF-16 offset three, after a BMP character and a
surrogate-pair emoji. Expected event strings, inserted font tags and bookmark
positions are calculated from fixed scene inputs, never from mutated output.

The owner stages start time 1.75 seconds against the committed 1.00-second
baseline before opening the chooser. Live preview, Cancel and Accept must retain
that draft and the complete original actor/effect/end fields. This is not an
assertion about untested audio timing drafts or incomplete metadata input. After
Accept, the existing production Discard command must only clear the timing draft.
Its legacy button is hidden, so the fixture explicitly binds that command to
Ctrl+Shift+D in Default and Subtitle Edit Box contexts and exercises the real
owner keyboard dispatcher. This is a test binding, not a claimed default
production shortcut; no hidden control is made visible. The real
owner Undo and Redo then exercise the existing history restoration contract,
which reloads the edit panel, against all complete events and UTF-16 bookmarks.

## Representative scene

The preview/Cancel boundary first edits Courier New and checks both selected
events, clean history, staged timing and untouched third event. Before any
screenshot, the first naturally laid-out observation must report information
height at least 130 DIP, preferred minimum 130, cached minimum at least 130 and a
native client fitting its cached minimum. No fixture layout calculation,
additional rendering or observer flush is used to obtain that result.

The full scene commits an actual family popup choice, edits size 31, clicks the
native increment arrow and presses Down to return from 32 to 31. Bold, italic,
underline and replace-explicit state produce independently expected complete ASS
events. An unknown long Unicode face produces an independently specified
information string ending in a fixed suffix; its complete text and natural
overflowing document viewport are checked. Native End moves the horizontal scroll
and a subsequent native F10 screenshot permits original-bitmap suffix inspection,
selection plus Ctrl+C copies only the selected first line, and Copy All copies
the entire specified information text through `FakeClipboardService`. Repeated
short/long/short transitions must remove stale overflow while preserving complete
information text.

Cancel restores all original events and offset-three bookmark without history
or dirty changes, while preserving the staged timing. Reopening and accepting
Courier New, size 36, bold/italic/underline creates one real font transaction.
The existing-command timing Discard hotkey does not change its events, revision or bookmark; one owner Undo
restores the complete pristine document and clean checkpoint, and owner Redo
restores the complete committed document. A final Undo permits clean normal
shutdown without a save prompt.

## Transport, capture and evidence

HTTP uses explicit UTF-8 bytes, `UseProxy=false`, five-second request and state
deadlines, and the existing 90-second supervised process ceiling. IO is sent
serially through `WindowsAutomationService` on an isolated inactive desktop.
The observer only reads state and layout into immutable numbered JSON snapshots.
Screenshots are initiated by actual HTTP F10 IO and a dedicated key-up handler;
the runner waits for the next `captureDone` observation before further IO. No
real desktop input or real clipboard is used.

Run from the repository root with the built font automation executable:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-windows-automation-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-font-windows-automation-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts -Scenario font -Transport http
```

`-DecisionProbe` limits the same scenario to the production preview/Cancel draft
boundary. The registered opt-in CTest is `gacui_font_windows_http_automation`.
The supervisor, requests JSONL, raw HTTP responses, immutable state snapshots,
BMP captures, catalog prerequisite timing and result JSON provide repeatable
behavioral evidence. Failed binary/PDB/source versions are preserved in verified
chunk-SHA archives before they are overwritten.

## Validation status

The original real HTTP boundary run exposed a production defect: preview
refreshed the owner through `LoadEditor`, discarding the staged 1.75-second timing
draft. Its failed source/binary/PDB and complete requests/snapshots remain
preserved. The original draft-preservation oracle was not relaxed.

Against the frozen production fix, the exact final formatted fixture passed both
the preview/Cancel pilot and the full HTTP scene with normal exit. The full scene
issued 130 serial HTTP requests and produced four real F10 BMP captures. Strict
JSON validation rejected duplicate keys/nonfinite values and successfully parsed
all final state/report JSON, requests JSONL and Controls responses. All 160
production/SDK/adapter/runtime/resource import identities matched after execution.
The fixture's clang-tidy run returned zero with no new own modernize/performance
warnings. C++20 compilation used read-only direct producer libraries and objects,
not a duplicated SDK or core build.

Primary visual acceptance inspected all four original full-scene BMPs: the long
Unicode independent suffix was visible after native End scrolling, the short
unknown face restored its complete second information line, and Courier New
Bold Italic 36 retained the expected checkbox and group/footer geometry. A final
equivalent designated-initializer cleanup was rebuilt and rerun; all four final
BMPs were byte-identical to the visually accepted full run.

Normal repository RelWithDebInfo integration built all four automation targets
and passed all six registered scenes: Font HTTP, Color HTTP/direct, Style HTTP,
Manager pilot and Manager full. The normal Font run also produced four fresh
BMPs; primary visual acceptance confirmed the Unicode end suffix and selected
Courier New Bold Italic state. All six successful runs passed strict JSON parsing
with duplicate-key and nonfinite-value rejection. The complete C++ gate passed
2825 cases with no failures/errors and 36 existing skips. Both changed C++ sources
completed separate-database clang-tidy without new own modernize/performance
warnings. Production draft preservation is committed separately as `63cb7d55d`.

The first normal Font run exposed an input-preparation difference: an actual
tooltip appeared before the family dropdown opened. The runner now moves the
actual native pointer away from the tooltip owner and observes Controls until
the tooltip closes, then clicks the original arrow once. It preserves the same
popup/selection assertions without programmatic hiding, repeated clicks, sleeps
or production changes. The tooltip poll has a five-second deadline and each
in-flight HTTP request retains its own bounded timeout. The failed run and its
exact binary/symbol/source identities remain retained alongside the successful
normal run. The ordinary application does not start HTTP automation, and the
temporary automation build option is restored to its disabled state.
