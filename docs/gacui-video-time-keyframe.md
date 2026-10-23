# Current video time keyframe hint

The current-time field uses the adopted video's `displayed_frame` and current
keyframe map. Only a displayed frame in the valid video range that is present in
the map receives the existing video-keyframe palette color. A requested or
pending frame does not change the hint early. Replacing/closing an external map
updates the hint immediately; closing the map restores provider keyframes, and
closing the video clears the time field.

This GacUI hint uses the existing `DarkPalette().video_keyframe` foreground.
It does not claim pixel or preference parity with wx's time boxes, which use
configured grid-selection foreground and background colors. No new preference
is introduced.

The plain-text single-line control's public document model receives a foreground
projection followed by `NotifyParagraphUpdated`. This avoids the rich-text
control editing API, which is disabled for plain-text controls, and does not add
an undo transaction. Non-keyframes use the existing document baseline foreground.
The separate frame-number input keeps its existing focused-draft preservation;
the slider's marks, visibility option, playback, and frame presentation pipeline
are unchanged.

## Verification

`MediaVideoTimeKeyframeHintTracksDisplayedFramesMapsAndInputDraft` in
`gacui_media_commands_smoke` checks provider and external maps, empty maps,
out-of-range map entries, both directions of pending-frame transitions, displayed
and drawn frame agreement after completion, map closure, source closure and
replacement, and a focused frame-number draft across refreshes. Its
`video-time-keyframes.tsv` artifact records actual resolved document foreground,
text, requested/displayed/drawn frames, map revision, and frame input. The
`video-time-keyframe.bmp` and `video-time-nonkeyframe.bmp` captures retain the
actual native field appearance for readability review.

The test was authored before implementation and passed in the first authorized
candidate run recorded in [slider-focus verification](gacui-video-focus.md#verification).
All 10 style trace rows matched the expected actual displayed frame/map. Pending
requests retained the old displayed-frame color; the frame-4 keyframe retained
the user's frame-number draft `6`. External-map replacement, provider-map
restoration, empty maps, and source replacement produced the expected colors.

The native captures show the time field `0:00:00.160` in the existing gold
foreground (RGB 255,191,63), and `0:00:00.040` in the normal white foreground
(RGB 255,255,255), both readable without truncation in this configuration. The
assertions inspect actual resolved document style, not an observer's calculated
expected field. Pixel-perfect wx parity, physical display scan-out, alternate
DPI, and non-Windows hosts remain unverified. No historical video result
establishes this new presentation hint or a later merged combination.
