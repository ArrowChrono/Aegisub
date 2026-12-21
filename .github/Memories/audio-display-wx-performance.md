# wx Audio Display performance

## Painting and source lifetime

- In [AudioDisplay::OnPaint](../../src/audio_display.cpp), keep audio bitmap
  updates separate for disjoint dirty rectangles. The wx paint DC clips to
  their union. Finish the audio updates first, then query and draw markers
  and labels once over the combined horizontal span plus marker feet.
  Repeating overlays per rectangle blended karaoke glyphs multiple times
  and changed the stacking order of overlapping thick markers.
- In wxMSW, drawing dotted seconds markers dominated a 120 px spectrum
  scroll. Median marker time fell from 0.798 to 0.090 ms with `PS_ALTERNATE`.
  Keep `DrawDottedMarker` limited to compatible pixel mappings and one-pixel
  vertical dots without feet. Restore the DC before deleting the pen and
  retain the wx fallback. The two paths matched across 960 heights and six
  clip positions on the tested Windows setup.
- Use the [invalidation planner](../../src/audio_display_invalidation_planner.h)
  for the full cursor height and the clamped, padded label bounds. Invalidate
  old and new areas separately. Moving the last box by the cursor delta misses
  text near either edge. Treat the previous size as a prediction and refresh
  again if the paint DC reports different bounds. Preserve the original
  `mid()` check order when the label is wider than the viewport (`6c417e7cd`).
- During source replacement, a timing controller can trigger selection
  auto-scroll before `OnAudioOpen`. `RequestAnalysis` must check that the
  project still owns the borrowed session. Submitting to the stopped session
  threw during notification and left `OnLoadTimer` with a dangling borrow.
  Let `OnAudioOpen` submit the new view (`2b33f902e`). Exercise replacement
  in both directions while decoding is still in progress.

## Experiments and reasons to revisit them

- `PolyPolyline` batching raised median marker time to 6.000 ms. A local
  offscreen audio bitmap also failed to reduce line drawing cost. Profile
  the actual stroke implementation before adding batching or buffering.
- A 128-entry timeline width cache reduced median measurements from 21 to
  one. At 32 px, waveform P50 improved 5.2% while spectrum regressed 0.8%.
  Reconsider only if measurement becomes a material end-to-end cost.
- A shifted viewport bitmap cut median timeline text draws to two, but all
  64 fine-scroll frames differed in text pixels. Verify rasterization against
  direct full paints before investing in incremental tick and label layout.
- `ScrollWindow` invalidated the entire audio area on this setup. With the
  same bare cursor and source range, allowing the shift cost 0.163 ms more
  in spectrum and 0.171 ms more in waveform than forcing a full repaint.
  Labelled shifts were therefore skipped. Recheck actual update area and
  synchronous shift cost on the target platform. The experiment required a
  bare-line saving of at least 0.10 ms that also exceeded A/A noise.
- Typical hover needed just one extra paint in 64 moves. Cross-event font
  caches, glyph atlases and global double buffering were left untested.

## Measurement context (2026-12-21)

Four alternating AB/BA pairs compared `f5c37f123` with `e6b3d9b66` on
Windows x64, MSVC RelWithDebInfo, wxWidgets 3.3.1, Skia audio disabled.
The fixture used fully decoded 48 kHz stereo FLAC, a 1112 × 219 client,
20 ms/px and a 48–52 s selection. Timing preceded the narrow-window and
source replacement fixes above. Physical DPI changes and other platforms
remain unverified.

| Pooled P50 reduction | Spectrum | Waveform |
| --- | ---: | ---: |
| 32 px scroll | 38.3% | 39.0% |
| 120 px scroll | 33.4% | 34.1% |
| 120 px labelled wheel | 19.2% | 35.9% |
| First jump | 15.0% | 18.6% |
| Immediate revisit | 44.2% | 38.6% |

Hover remained inconclusive. Both hover P95s rose within A/A variation,
and only two waveform pairs improved at P50. Hover and immediate revisits
needed zero new analysis reads.

For comparisons, match the source range, pointer, selection and cache state.
Time through paint return, an empty update region, target viewport readiness
and `GdiFlush`. Record the post-paint scheduling gap separately. Compare
pixels in independent untimed replays against forced full redraws. Include
both edges, narrow windows, fractional zoom, dense thick markers and mixed
CJK/RTL karaoke. The [geometry tests](../../tests/tests/audio_display.cpp)
cover cursor bounds. Use [GUI automation](../../tests/gui-automation/skia-audio-uia.cs)
for wheel routing and marker dragging, checking the real pointer target and
`uia.scroll.trace_validation=ok` on the wx renderer.
