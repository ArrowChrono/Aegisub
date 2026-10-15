# Remaining GacUI Preferences: runtime-first inventory

## Selection rule and baseline

This inventory is anchored at `6ee51ef3c`, after the Margin spin step and Grid
in-frame background closures. A candidate needs both an existing C++ consumer
reachable from GacUI and an observable Apply-to-runtime operation. A shared wx
consumer alone is not evidence that the GacUI operation exists. Controls remain
readonly when enabling them would promise an incomplete behavior.

The descriptor inventory contains 213 entries. A descriptor-mapped preview-control scan of the baseline XML
finds 120 controls with literal `Enabled="false"`: General 3, Audio 5, Video 6,
Visual Tools 15, Interface 33, Colors 39, Hotkeys 1, Automation 8, Advanced 1,
Advanced Audio 4 and Advanced Video 5. These are **static control counts**, not
120 independently unimplemented options: status/structural controls and notices
are included, while capability-dependent `Enabled-bind` controls are not counted.
The translation checkbox closure removes one literal-disabled control; it does
not imply that an entire page is complete.

## Selected: Translation Assistant whitespace navigation

`Tool/Translation Assistant/Skip Whitespace` already has a direct consumer in
`TranslationAssistantDialog::BadBlock` (`translation_assistant_dialog.cpp`).
Navigation consults the live option when deciding whether a PLAIN block containing
only whitespace is translatable. Subtitle → Translation Assistant is a real
GacUI menu command. The Preferences placeholder was introduced in `293d3617e`;
the modal assistant consumer was introduced in `c30d284b6`.

The native checkbox, shared option projection and Apply/OK/Restore path now reuse
that consumer without a second navigation implementation. See
[the focused closure](gacui-translation-preferences.md) for executable runtime
oracles, complete-owner preservation and bounded isolated-profile evidence.

## Reviewed groups and remaining gaps

| Group | Existing evidence | Why it is not enabled by this closure |
| --- | --- | --- |
| Video script resolution — now closed | Existing default-ASS creation plus shared video-property policy, request builders and resampler. | The real accepted-video workflow now binds to the initiating document and commits through the existing Gac document/history chain before enabling Auto, width/height and mismatch Preferences. Apply only changes options; see [Script Resolution closure](gacui-script-resolution-preferences.md). The missing-entry description was the inventory baseline, not the current state. |
| Video fast-jump step — now closed | Shared relative-frame helper plus the existing GacUI Seek/playback chain. | Native GacUI large-jump menu/dispatcher entries and the Preferences spinner now complete this chain. See [Fast jump closure](gacui-fast-jump-preferences.md); the missing-entry finding above describes the original inventory baseline, not the current implementation. |
| Remaining Grid palette | wx `BaseGrid` reads and subscribes to the palette. GacUI `SubtitleGrid` consumes the already-ported in-frame highlight. | Other background/text/border/line keys have no corresponding GacUI grid drawing consumer in the inspected chain. Merely saving a color would not prove visible application. |
| Interface STC markers, call tips, styling and related edit controls | wx `subs_edit_ctrl_stc.cpp` consumes marker/error-highlighting settings; descriptors identify wx/STC capability conditions. | GacUI’s editor is not the wx STC control. A matching GacUI behavior/rendering consumer is absent from the inspected chain. Margin spin, Grid font and already-projected options are not remaining candidates. |
| Visual Tools | The descriptor inventory contains a dedicated group including Skia tool settings. | Explicitly excluded by the requested scope and the current project policy. No new Visual Tools work or consumer audit is claimed. |

This is a directed runtime-readiness review, not a claim that every disabled
control or all possible keyboard mappings have been exhaustively exercised.
Remaining work should first add a coherent GacUI operation or consumer where one
is missing, then expose its Preferences control and validate the actual runtime
transition. Do not substitute config persistence for that acceptance criterion.

The subsequent [Fast jump closure](gacui-fast-jump-preferences.md) adds the formerly
missing GacUI operation before exposing its control. The baseline counts above
remain historical; Translation and Fast jump each remove one literal-disabled
Preferences control. Remaining palette/STC settings and Visual Tools retain their documented boundaries.
The subsequent [Script Resolution closure](gacui-script-resolution-preferences.md)
adds the real video-open workflow and enables its four controls.

After Translation and Fast jump the count was 118. After Script Resolution, the
same descriptor-mapped preview-control scan finds 114 literal-disabled controls
in the current Preferences XML. This remains a control count, not an option
completion percentage.
