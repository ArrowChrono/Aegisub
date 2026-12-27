# Text on Path

Open a video, select dialogue rows and choose **Typesetting → Text on Path**. The command name for a custom shortcut is `typesetting/text_on_path`. Calling it again focuses the existing panel. The path exists only while the tool is active.

## Draw and edit

With one row selected, the panel starts in Grapheme clusters mode. With several rows selected, it starts in Whole lines mode because splitting requires one row.

Click twice in Line mode to start a segment. Click empty space to extend it. In Line and Bicubic modes, drag any existing handle to move it. With the canvas focused, keys 1 through 7 follow the side toolbar order of Drag, Line, Bicubic, Convert, Insert point, Freehand and Freehand smooth. Drag mode supports box selection and Ctrl to add handles. Freehand replaces the current path and switches to Drag on release.

Choose Convert (4) or Insert point (5) and click successive segments. Each click is a separate undo step. Right-click a segment for the same actions without switching tools. Converting a line preserves its shape until you move a control handle. Converting a curve connects its endpoints with a straight line. Right-click a handle to remove it, or press Delete on the canvas to remove the selected handles in one step. The usual video menu remains available away from the path.

Import copies the active row once. A static clip uses its first vector path or, if absent, its last integer rectangle. Both clip polarities supply the same reference geometry. Drawing import accepts a single statically positioned drawing with known alignment, unit scale, no rotation and zero baseline offset. Unsupported commands, incomplete paths and B-splines are rejected. Import uses VSFilter D6 truncation before dividing by the drawing scale. The panel flags coordinates or `n` commands that can render differently in libass. Subsequent edits leave the imported copy independent of the source row.

The floating panel holds Import, Closed, Reverse, Clear, Apply and Cancel. Use Closed to toggle the closing edge. For imported paths with multiple contours, select a contour in the panel. Escape on the canvas, Cancel, closing the panel, switching tools or docking the video discards pending edits.

Use Undo path edit and Redo path edit by right-clicking the path, or press Ctrl+Z and Ctrl+Y with the canvas focused. Each point, drag, freehand stroke, import, closure toggle, reversal or clear is one step. Selection and layout settings do not create steps. The last 100 edits belong to the current path session. An empty path history cannot undo subtitle edits. Text fields keep their own editing shortcuts, and the subtitle editor keeps its document history. Apply commits the preview to the document in one undo step.

## Place whole lines

- Nearest point minimizes the script-space distance from each explicit anchor. Keep X and Keep Y require an intersection on that axis. A zero snap radius removes the distance limit. Missing positions, missed intersections and out-of-radius rows are skipped.
- Equal spacing follows document order along the selected contour. Open paths include both ends or center a single unit. Closed paths distribute units over one turn without duplicating the seam. Reverse changes travel and tangent direction. Reverse text order changes only the mapping of units to distances.
- Positive normal offset moves a left-to-right horizontal layout down. Tangent rotation writes an absolute Z angle in layout space. Explicit origins support translation only. [Geometry Linking](visual-tools-geometry-linking.md) moves existing clips and origins with the anchor. When linking is off, fixed masks can hide moved text. Adding an explicit position disables automatic collision placement.

Only unambiguous, static events with a known style, positive duration and empty Effect can be changed. Each candidate is checked against both libass and VSFilter semantics. Fixed-axis placement preserves the original spelling of that parameter. Review the preview and skipped rows before applying.

## Split one horizontal line

Choose Grapheme clusters for a single selected line. Combining marks and emoji sequences stay together across override blocks. Spaces occupy slots without generating blank events. Line breaks, drawings, karaoke, complex shaping, bidirectional text, independent origins, linked clips and unknown metadata prevent splitting. Separate events can change kerning, ligatures and libass spacing.

Natural spacing reads advances, ascent, descent and absolute baselines from the [core measurement service](../src/ass/measure.h). Advances include font scale and character spacing. The tool measures automatically positioned units in isolation and batches explicitly positioned units. It checks the expanded text and the sum of run advances without requesting pixel data or source ranges. Start offset and additional spacing are in script units. Justify distributes unused length between units. Fit width changes horizontal scale and measures again. When glyph advances change in steps, the closest measured width that fits can leave a gap at the end, especially when many identical characters change width together. The tool reuses measurements while you edit the path and checks the layout again when you click Apply. Layout center and Baseline center compensate for alignment and rotation. These options require reliable Kasane layout metrics on Windows with system fonts. For missing metrics, embedded fonts or temporary fonts, use equal spacing with script anchors.

Apply comments the original and inserts ordinary selected events immediately after it. Undo restores the original. If you uncomment it later, also remove or disable the generated events. Recombine and subsequent runs do not track the relationship.

## Numerical limits

The solver accepts up to 8,192 commands, absolute script coordinates up to 4,194,304, total length up to 1,000,000,000 and import levels 1–31. Import is limited to 1 MiB and signed D6 coordinates. Midpoint subdivision caps depth at 32 and visits at 1,048,576. The sum of control polygon minus chord bounds targets 0.02 script units. A separate 0.01 control-point tolerance bounds deviation from linear parameterization. Unresolved intervals fail the operation.

Projection scans segment bounds. For cubic nearest points it isolates roots of the squared-distance derivative between successive roots of its derivative, then compares local minima and endpoints. Fixed-axis queries use the same monotone-interval solver for the chosen coordinate. Candidates within 0.000001 script units of the global minimum use travel order. Coordinates use round-trippable fixed decimal notation. Linked vector coordinates use the existing 1/32 drawing grid before scale conversion. The 0.05 script-unit numerical test tolerance does not predict renderer pixel coverage.
