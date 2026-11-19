# GacUI audio Colors preferences

Preferences → Interface → Colors exposes five settings for both audio renderers
and one for an active Skia renderer:

| Setting | Existing option | Default |
| --- | --- | --- |
| Play cursor | `Colour/Audio Display/Play Cursor` | RGB 255,255,255 |
| Line boundary start | `Colour/Audio Display/Line boundary Start` | RGB 255,127,120 |
| Line boundary end | `Colour/Audio Display/Line boundary End` | RGB 110,173,255 |
| Inactive line boundary | `Colour/Audio Display/Line Boundary Inactive Line` | RGB 190,190,190 |
| Spectrum scheme | `Colour/Audio Display/Spectrum` | Icy Blue |
| Waveform scheme | `Colour/Audio Display/Waveform` | Green |

The GacUI defaults apply to fresh profiles and confirmed Restore Defaults.
Saved marker colors are preserved on startup. The controls use the native Gac
color picker.
Selecting a color changes only the pending Preferences model; Apply/OK commit,
and Cancel discards pending edits. The audio renderer uses opaque RGB. Alpha
editing is hidden and the stored color's alpha is preserved rather than
presented as an unsupported rendering capability.

Scheme choices come from the existing `Audio/Colour Schemes` list. An unknown
persisted scheme remains visible as stored text and survives unrelated Apply;
it is not silently replaced with a listed choice. The four marker colors and
waveform scheme are editable in both Direct2D and Skia. The spectrum scheme is
editable while the current audio window uses Skia. Confirmed Restore Defaults
immediately resets the supported values and preserves the spectrum scheme
while Direct2D is active.

Apply uses existing audio renderer option subscriptions, without reopening the
source or recreating the player. The inactive-boundary consumer introduced in
`dd245b37a` lacked the corresponding subscription; adding that key to the same
subscription set makes an already-open audio view refresh immediately too.

The seconds marker has a separate color control. Sound, timing and text
options use their own preference groups.

## Verification boundary

The unlisted-scheme scene uses the built-in Icy Blue palette with a user catalog
containing only Green. This distinguishes a retained value absent from the
current choice list from nonexistent palette data. The shared Options service
ignores keys absent from its default schema, and the existing audio palette
consumer requires its actual palette/UI parameters; this change does not add a
new custom-palette registry or a fallback for incomplete/missing palette data.

The rendering scene uses the existing controlled audio fixture, a generated WAV,
actual Skia RGBA output and a real start/stop of its controlled player. It does
not open an audio device. Expected RGB literals are checked in actual pixels for
all four marker kinds; waveform and spectrum scheme changes must alter the real
RGBA result while exact source/player factory counts and the document snapshot
remain unchanged. The interaction cursor consumes the same Play Cursor color
as playback, so its deterministic native pointer position supplies the RGB
oracle without relying on wall-clock playback timing.

The existing picker also maintains its recent colors and window position. The
scene first chooses colors and cancels Preferences, proves pending colors did
not change the renderer or persisted feature values, then uses the fixture's
existing native Config fence button solely to Flush those real picker Tool
values. Repeating the same selections/order/position gives a strict Apply fence:
only the six feature keys may differ, and Tool values must remain exactly equal.
No arbitrary picker keys are excluded from the preservation oracle.

## Reproduce

Run from the repository root with the matching `RelWithDebInfo` fixture build:

```powershell
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/audio-colors -Port 8938 -AudioColors
pwsh -NoProfile -File tests/smoke/run-gacui-preferences-http-smoke.ps1 `
  -Executable build-gacui/RelWithDebInfo/gacui-preferences-http-smoke.exe `
  -ArtifactsRoot build-gacui/artifacts/audio-colors-unlisted -Port 8939 `
  -AudioColorsUnlisted
```

Each invocation creates a private profile and desktop. The rendering scenario has
190/200/210-second worker/supervisor/CTest limits; the unlisted scenario retains
110/120/130 seconds. The generic Preferences scenario remains at 110 seconds.
Results include exact assertions, native final-composition captures, raw RGBA,
expected RGB matches, source/player construction counts and full document state.
The test-only player is a stationary silent sink until native Stop; it validates
the real provider range but opens no device and implements no copied PCM decoder
or playback clock.

The unlisted scenario waits for all six native grid rows before capturing its
complete preservation baseline. Model-load completion precedes grid realization;
capturing earlier compared an empty grid against the correctly realized final
rows. The full snapshot oracle is retained, not narrowed.

## Diagnostic limitations

Earlier diagnostic runs encountered a five-second `/Controls` response timeout
and, separately, an owned-window GPU readback timeout. Failures and bounded
non-invasive CDB observations are retained with build artifacts. Captured live stacks showed active UI work rather than a demonstrated deadlock;
they did not capture the original timeout at its failing instruction. No timeout
was increased and no application fix for those intermittent failures is claimed.
A successful later run is acceptance of that run, not proof of their root cause.


## Verification history

The integrated G1 build passed the registered audio Colors and unlisted-scheme
scenarios. Backend checks exercised Skia and Direct2D through restart, and the
Skia-OFF build ran Direct2D. The original Skia Colors delivery also recorded
these results.

- Full generic Preferences workflow: 13 assertions, 87.688 seconds, unchanged
  110-second worker limit.
- Real main-entry `gacui_entry_persistence_http_smoke`: 27 assertions,
  32.586 seconds, including fresh-process persistence and rejected CLI inputs.
- Real main-entry MRU, Undo and Save UI specialty workflows: respectively
  8/7/6 assertions, 38.054/24.024/24.696 seconds.
- Full C++ suite: 2,866 tests from 287 suites, 2,843 passed, 23 skipped,
  zero failures. The skipped tests are reported as skipped, not passed.
- All four changed C++ sources completed clang-tidy; no new changed-line
  modernize/performance/compiler findings were observed. Existing header and
  unchanged-line findings are not represented as zero total warnings.

Colors verification covers same-process reopen and actual persisted option
values. Cross-process Colors-specific rendering is not claimed; the separate
main-entry suite covers its own listed fresh-process behaviors.
- Final Colors rendering workflow: six assertions and six native captures,
  38.674 seconds. All four independent RGB expectations matched real pixels;
  source/player construction counts stayed exactly 1/1.
- Final unlisted built-in scheme workflow: one complete-preservation assertion
  and one native capture, 9.287 seconds. The unlisted spectrum remained visible
  and persisted unchanged across unrelated native Apply.
