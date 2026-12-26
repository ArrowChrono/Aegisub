# ASS quick-fix and video fixture

See the [interaction contract](ass-language.md#quick-fix-and-video-sources) and [historical Windows results](ass-archive.md#reproduce-the-desktop-checks).

## Try the editor and video together

Start with the [four events and timecodes](#reproduce-the-desktop-checks) below. Append this fifth event for completion and style navigation.

```ass
Dialogue: 0,0:00:03.00,0:00:04.00,Default,,0,0,0,,{}甲😀{\rAlt}乙{\rAlt}丙
```

1. Enable the [styled editor and ASS hints](ass-language.md#choosing-language-checks), keep libass and VSFilter selected and disable video subtitle sync. Pause on frame 12 at 500 ms.
2. On line 5 type `\bo` between the empty braces. Press Ctrl+Space or use the completion command in the context menu. Accept `\bord`, then type `2`. Right-click `Alt` in a reset to open the referenced style. Cancel without changing it.
3. Open **Subtitle → ASS Problems** with the whole document and all filters selected. Expect four results. Activate the second result on line 1. Check that the dotted warning selects the ignored position, and that the details show both position tags. Open **Quick fix**. Compare the [two position choices](ass-language.md#quick-fix-and-video-sources) using **Sample paused frame**. Cancel first. Reopen, explicitly confirm the second position and check that the count falls to three. One undo should restore both positions and leave line 5 unchanged.
4. With the original line restored, open **Video → Find subtitle sources** at the same frame. Enter `(240, 80)`. Expect six candidates across the two targets, with `Moving` nearest for each. Select it and use **Go to source** to visit `\move`. The results describe possible sources, including transparent events.
5. Repeat step 4 with a matching libass overlay and Kasane ABI 1.4. Before jumping, choose **Kasane layout**. Expect 500 ms, event 1, a single line and an unmeasured point. Choose **Check point and show mask** and compare the output pixel with a mouse pick at the same position. Check the cropped mask and raw alpha separately. Select the transparent line and verify that the previous preview disappears and a new query reports an empty mask. Change the threshold, zoom, seek or close during a request and check that stale results do not appear. Repeat with an older layout-only runtime and with Kasane absent. Original navigation and libass sampling must still work.

## Verify the modeless inspector

On line 1 choose **View in video**. Check the original cross and sample the paused frame. Keep the window open and edit the line. Check that the cross disappears, then undo. On line 4 at frame 12, check that the inspector shows static sources until **Jump to event start**. Check the presented time against the output interval. Repeat after visiting the destination to exercise cached delivery. Repeat with an immediate second seek, edit or close. No old cross should appear. With video closed or uncommitted text, check that the source explanation remains available without a sample. The reverse lookup list shows target, line, evidence and text.

## Verify source window focus

Open ASS Problems, focus **Find subtitle sources...** and activate it. Close the source window using the title bar, Alt+F4 and Cancel in separate runs. Each time, check that the original button regains keyboard focus. Repeat with Problems closed while the source window stays open. After the frame is presented, search at (80, 80) and use **Go to source** on a candidate. The editor should receive focus and select the source text.

## Reproduce the desktop checks

Use a disposable copy of [S03](../tests/support/ass_language_cases.h) with PlayRes 640 by 360, Arial 20, alignment 2, outline and shadow 2, margins 10, empty Effect and an event from 0 to 2,000 ms. Set the Alt outline to 5. Open a 100-frame dummy video at 25 fps with RGB (40, 50, 60). Attach v2 timecodes beginning with 0, 47, 83, 130, 167, 213, 250 and 297 ms. Use the generator below to write the full timecode file. Select frame 12, turn on ASS language hints, keep both standard targets enabled and disable subtitle sync. Use these three overlapping events and one later event.

```text
Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,A{\an7\pos(80,80)}B{\an3\pos(500,300)}C
Dialogue: 1,0:00:00.00,0:00:02.00,Alt,,0,0,0,,{\move(80,80,400,80,0,1000)\clip(80,50,510,320)}Moving
Dialogue: 0,0:00:00.00,0:00:02.00,Default,,0,0,0,,{\pos(80,80)\alpha&HFF&}Hidden
Dialogue: 0,0:00:02.00,0:00:03.00,Default,,0,0,0,,{\movevc(80,80,400,80)\pos(320,100)}ABC
```

```python
print("# timecode format v2")
for frame in range(100):
    print(round(frame * 1000 / 24) + 5 * (frame % 2))
```
