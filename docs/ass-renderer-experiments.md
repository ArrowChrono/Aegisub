# ASS renderer experiments

Historical observations apply to the named binaries, fixtures and sample times. For production decisions use the [renderer boundaries](../.github/Memories/ass-renderer-boundaries.md) and [language contract](ass-language.md). See the [verification index](ass-language-acceptance.md) for the other records.

## Fade quantization and clipping

The [fade study](../tests/README.md#render-studies) uses Arial 40 with a 4 px shadow and no border. Output, storage, PlayRes and LayoutRes are all 640 × 360. Kasane Inspector ABI 1.4.344.927 reported DLL SHA-256 `352066d1606195c288775b97660e1743a3c87821f26a8fd121429e50cbacc9ea`. The original two-second event uses 400 ms ramps. Both spellings yielded transparency 128, 127, 126 and 127 at 199, 200, 201 and 1800 ms. Primary and shadow paint opacities were 127, 128, 129 and 128.

For the event clipped to [200, 1800) ms, translating the original knots by −200 ms preserved transparency, paint opacity, A8 and premultiplied BGRA at absolute times 200, 201, 300, 400, 1000, 1600, 1700 and 1799 ms. Align's nearest-integer endpoints first differed at 200 ms. The maximum differences were 1 for transparency and opacity, 2 for A8 and 2 for a BGRA channel. The libass 0.17.5 composite and pinterf 3.2.0.810 BGR matched their respective constant-fade controls, including the distinct fitted endpoint. These samples establish the rounding distinction without proving equivalence between samples.

## Renderer observations

[Shared input and controls](../tests/support/ass_language_cases.h) specify exact event text, header, style, time, static reference and contrasting frame. The language fixture uses 640 × 360, WrapStyle 2, scaled borders, YCbCr Matrix None, Arial 40, alignment 7, no shadow, Default outline 2 and Alt outline 5. [libass](../tests/tests/perspective_libass_render.cpp) compares bitmap coverage and ordered image RGBA values before compositing. The Windows run recorded DirectWrite with GDI and ArialMT face 0. [CSRI](../tests/tests/perspective_vsfilter_render.cpp) compares BGR pixels on black, ignoring padding. It requests Arial without observing the selected face. Each reference and negative control must have coverage and differ. Only visible channels are tested. In particular O02 alone cannot establish secondary or shadow alpha. Reproduce with the [renderer commands](../tests/README.md#perspective-renderers).

| IDs | Independent expectation and observation |
| --- | --- |
| B01, B02, O04 | Both renderers matched border 5 versus explicit axes, X 8 and Y 6 at 500 ms, and ordered borders 7 then 6 at 1000 ms. B02 starts X at xbord 6 and Y at bord 2. |
| R02 | Empty bord after rAlt matched 5 in libass and 2 in pinterf. An intervening 9 remains overwritten history in the model. |
| B03, B04 | All three builds matched `\bord(8)` to border 8 and `\bord()` to style border 2. Both differed from border 0. The first nonempty argument takes precedence over the command suffix. For example, `\bord8(4)` gives 4 and `\bord8()` gives 8. Queries preserve the original diagnostic and deny scalar editing. Nested and unclosed lists remain outside these controls. |
| E01, E02, E04, E10, S03 | In libass, `\an0\an5` matched style alignment 7 and differed from alignment 5. Both renderers matched (320,100) after empty pos, (0,60) for a bad coordinate, (80,100) with an empty slot and the first (80,80) across ABC. Separate libass preview tests verify keep and adopt. |
| Legacy alignment | All three builds place `\a4` and `\a8` like `\an7` in the tested text and positioned samples. The VSFilter formula gives internal code 10 for `\a4`. Never write `\an10` to represent it. An empty or out-of-range integer uses the style and takes the first alignment slot. |
| Hex prefixes | `&h78&` has lexical byte 120. All three renderers read zero because lowercase `h` stops hexadecimal conversion. `&H&` yields zero in libass and a style reset on both VSFilter builds, even within a transform. Keep lexical replacement separate from the rendered value. |
| Switch prefixes | On all three targets, a nonempty alphabetic argument clears bold, italic, underline, strikeout or wrap mode. A decimal prefix in `\q2px` selects mode 2. A bare switch restores its default. Recovered values keep diagnostics and grant no editing permission. |
| E03, E05, E08 | All three builds accepted a later position after a three-argument move and a later fade after a single-argument fad. A transform ending at zero used the event duration and reached size 60 halfway from 40 to 80. |
| E07, E13–E16 | All three builds matched borders 8, 0 and 2 for a numeric prefix, alphabetic argument and reset. From border 6, animating to bordabc reached 3 halfway. For E13, the host controls confirm a literal unclosed tail with the preceding style and positioning. The editing snapshot retains the missing brace diagnostic. libass matched scale 100 for fsc150, size 40 after fs60 and rnd0, and (3,4) for moves3 at 500 ms. All ambiguous source names stay intact. |
| C04 | At 3 ms the unchanged red component matched 254 in libass and 255 in pinterf. xy skips interpolation for equal components. At 2 ms with both primary alpha endpoints set to 96, the visible text matched 95 on libass and 96 on pinterf and Mod. Each build distinguished the two static controls. |
| O02, C01–C03 | Both matched the visible parts of alpha 32/128/128/128. At 500 ms the primary BGR and alpha were 7F7F7F/7F, accelerated 3F00BF/3F, and outline 202080/22. Explicit endpoints interpolate each byte separately with truncation. The Mod smoke also compares intermediate primary and outline colors, opacity and acceleration. |
| O05, O12 | Both matched sizes 20 and 50, and X scale 200 after the first close. Mod models a balanced outer close and scale 150. |
| E11, E12 | All three builds matched X 80, 240 and 400 at video times 20500, 21000 and 21500 ms for reversed times. With equal times they matched X 80, 80 and 400 at 22999, 23000 and 23001 ms. |
| M01, M02, T01, T02 | Both matched X 80, 80, 400 at 999, 1000, 1001 ms for equal endpoints and X 240 halfway through a 2 s move. The fractional 999.9–1000.9 windows reached size 80 and X 400 at 1000 ms. CSRI truncates seconds to 100 ns ticks, so the harness corrects a double just below the requested tick. |
| E09 | For both rectangle modes, pinterf reads (100.8,90.8) as (101,91). libass and Mod read (100,90). From (81,81) at 500 of 1000 ms the results are (91,86) and (90,85) respectively. See the restore smoke for a negative starting edge. |
| L01–L03 | libass matched rectangle right edges 8, 16, 24 at 0, 500, 1000 ms. Vector clip and inverse clip matched their rectangle controls at 500 ms. The model reports the sampled script coordinates. The restore smoke also compares opposite clip modes and a displaced edge at five times. |
| F01–F05 | libass matched fade alpha 127 at 500 ms, 0 at 999/1000/1001 ms, and long fade alpha 0/100/199/200/200 at 1000/1250/1499/1500/1501 ms. At 500 ms a fade between A and B matched plain AB in libass and whole-line fade in pinterf. Changing B to size 60 made libass apply the fade to B. |

G01 uses a future syllable to expose secondary color. G02 and G03 use a visible shadow control and compare a shared distance with two axis writes. G04 and G05 compare rotation and alignment aliases. G06 sets mode 0 before requesting mode 2, so dropping the second write gives the negative control even though the script defaults to mode 2. G07 and G08 compare cancelling edge blur and Y shear with a plain control and a visible nonzero value. G09 compares a scale-2 inverse path with a 16 by 80 inverse rectangle. G10 and G11 compare an empty origin and a three-argument clip followed by valid replacements with the replacements alone. G12 checks the starting clip before a malformed animation begins. G13 checks an occupied vector path followed by a truncated line command. G14 compares scale `1.99999999999999999` with levels 1 and 2. Both binaries match 1. Each reference differs from the negative control in both tested binaries.

H01 checks half-transparent text during a fade. H02 checks the second ramp of a seven-argument fade. H03 and H04 straddle an absolute syllable onset at 499 and 500 ms. H05 compares the sweep aliases at their midpoint against a step. H06 checks outline suppression before `ko` starts. H07 checks two overlapping size transforms in source order. These observations cover the specified frames in both tested binaries. In H08, libass alone was tested with a missing closing parenthesis in `\fad(1000,0`. Its frame matched transparency 127 at 500 ms. The model reports an invalid sample with the tag as an input when no earlier fade occupies the slot.

## Version-specific controls

- The Effect column depends on the target, entry path and current Text (manual 11, libass ass_parse.c 923, pinterf RTS.cpp 1916 and STS.cpp 1951, Mod RTS.cpp 2113 and STS.cpp 1973). At 640×360, 500 and 1500 ms, `banner;10` scrolls with initial `q2` on pinterf 3.2.0.810 and Mod 2.5.2.7 only. `Banner;bad` does so on libass 0.17.5 only. `Banner`, `Banner ;10` and `BannerFoo` are static. With `Banner;10` and Text `Banner`, both CSRI readers give a static frame, while prefixing `{\blur0}` restores motion. With the same Text and a leading tab on the effect, pinterf scrolls and Mod stays static. Rebind candidates from original bytes. Do not infer write permission from inactive effects.

- Compare the serialized columns when explaining file input. An in-memory `Banner,10` reaches the reader as `Banner;10`. With Text `Banner` the VSFilter readers clear the latter, but `{=1}Banner` scrolls. Toggle only Extradata presence in both directions. Reuse the source tree, refresh the event and STC hints, and keep byte zero at the author's first character. Direct event input does not perform file conversion. See [workspace controls](../tests/tests/ass_workspace.cpp#L74).

- At 640×360 and 0, 500, 1250 and 1750 ms, libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 let \an, \a, \pos, \move and \org in a delayed transform take the first available slot. A move from (100,100) to (120,120) over 0–1000 ms reached (110,110) at 500 ms even inside a 1000–1500 ms transform. Only Mod accepted four or six origin arguments and matched the same moving origin outside a transform. See manual 02 line 69 and 04 lines 30–33, libass ass_parse.c 489–531 and 660–722, and pinterf RTS.cpp 2201–2203 and 2552–2606.

- At 500 ms, after a rejected transform reaches the first closing parenthesis of `\pos(100,100)`, libass and pinterf still apply a following `\p0` inside the authored list. Mod keeps the preceding drawing mode. A rejected nested list cannot take ownership of its siblings. Both `\move(100,100,120,120,0,1000)` and `\org(70,80)` in the same delayed transform matched the direct position (110,110) with that origin on all three builds. A later movement that loses the slot to a static position or origin contributes no clock to that property. Readable coordinates do not authorize rewriting a disputed scope.

- Four nonempty numbers before the modifier list exceed the transform limit. The ignored body takes no slots. In \t(0,1,2,3,\pos(100,100)\an7)\an3\pos(300,100), all three builds chose (300,100). Libass and pinterf resumed at the first closing parenthesis and used 7. Mod consumed the balanced list and used 3. Empty slots do not count toward the limit. These observations concern command execution only. A rejected movement in the original text still needs write protection.

- Pinterf 3.2.0.810 and Mod 2.5.2.7 recognize inline markup before dispatching content to polygon or text parsing. At 640×360 and 0, 1250 and 1750 ms, both <font face="@Arial"> and <b> affected ABCDE after `\p1\t(1000,1500,\p0)`. Opening either tag in drawing mode before a direct `\p0` also matched the styled text and differed from the unstyled control. Courier New did not distinguish the controls. See manual 02 line 15 and pinterf RTS.cpp 2937–2970. Only the effective drawing level determines whether the content itself counts as vertical text.

- With WrapStyle 0, the modifiers `\i1`, `\u1`, `\s1`, `\q2`, `\p1` and `\pbo12` inside `\t(1000,1500,…)` matched the corresponding direct commands at 0, 500, 1250 and 1750 ms on libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7. Each differed from its zero control, and a following zero overrode it. The baseline control used a rectangle next to a 90-unit letter. With no explicit transform window, `\q1\t(\q2)`, `\pbo1\t(\pbo2)` and `\i0\t(\i1)` matched the second value alone at 0, 500, 1000 and 1750 ms. The earlier value contributes no input to the resulting property. See manual 02 line 32, libass ass_parse.c 831 and 882–909, and pinterf RTS.cpp 2504, 2587, 2606, 2612, 2639 and 2679.

- In Courier New at 640×360, 500 ms and WrapStyle 2, separating one to four backslashes from `N`, `n` or `h` by `{comment}` never matched concatenating the two sides. Libass 0.17.5 matched a literal comment with the closing brace explicitly escaped. Pinterf 3.2.0.810 and Mod 2.5.2.7 matched an empty block. See libass ass_parse.c 1116–1150. Decode each source block before joining text for measurement. Source block parity cannot establish agreement between targets.

- The font inventory keeps the entire `\fe` parameter in one string slot. `\fe(128)note` and `\fe(128,255)` both request 128, but removing their delimiters and tail loses the distinction. Perspective checks the original integer and closing delimiter before normalization. `\fe(128` and `\fe(1e2)` remain preview-only even with a named reset in Compact.

- With Arial and `ABC` at 500 ms, `\fe1(128)` and `\fe(,128)` matched only 128 among 1, 128, 177, 178, 255 and −1 on both VSFilter builds. For `\fe1(-1)` pinterf matched 1, 177, 178 and −1 while Mod matched 255 and −1. Libass distinguished −1 only with the Hebrew-first mixed-direction control in this probe. See manual 01 line 57 and 02 line 38, libass ass_parse.c 910–916, pinterf RTS.cpp 2415 and the Mod `fe` branch. Pinterf maps negatives to DEFAULT_CHARSET and Mod keeps the integer. Inside `\t(1000,1500,…)` the charset was already effective at 0 ms and remained effective at 500, 1250 and 1750 ms. Both displaced forms matched the direct argument on all three builds. An explicit `\fe1` after the transform restored the control. A pixel match alone does not identify the selected font.

- At 640×360 and 500 ms, a rectangle alone failed to distinguish drawing baselines 0, 3, 12 and 13. Put a 20-unit rectangle next to a 90-unit letter. On libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7, `\pbo3(12)`, `\pbo(,12)` and `\pbo(12)note` then matched only 12. In the doubled examples `\pbo3(24)`, `\pbo12(24)` and `\pbo(, -8)note` matched their inner values and differed from the leading value or zero. `\p(1)note` starts a drawing and `\p1(0)note` restores text. In the same setup `\p1(-1)` matched `\p0` and differed from `\p1`. Empty lists in `\pbo12 ()`, `\pbo24 ()` and `\pbo -12 (,)` preserved the signed prefix. Scale just its digits and sign, preserving the padding. See manual 02 line 81, libass ass_parse.c 898–910 and pinterf RTS.cpp 2587–2589. A matching frame for 12.5 and 12 does not establish equal parsing. Libass reads a real baseline and pinterf reads an integer.

- For resampling, distinguish scalar shadow distance from signed X and Y offsets. At 640×360 and 500 ms on the same builds, −5 matched zero for combined and per-axis borders, combined shadow, both scale axes, `\be` and `\blur`. It differed from zero for `\xshad`, `\yshad` and `\fsp`. A fully opaque red shadow distinguished all positive controls. Black on black failed the shadow controls on both VSFilter builds. See manual 02 lines 42 and 57, libass ass_parse.c 373, 425, 436, 812 and 869 and pinterf RTS.cpp 2291, 2312, 2454, 2626 and 2696. These static comparisons do not determine when animated values clamp.

- Count the modifier list as the final argument of `\t`. One or two arguments use the whole event, three or four supply a time pair, and two or four supply acceleration. At 500 ms of a two-second event, changing the border from 2 to 18 gave the same frames as explicit windows and powers on libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7. With no prefix, `2,`, `0,1000,` and `0,1000,2,` the expected widths are 6, 3, 10 and 6. Each wrong-window or wrong-power control differed. See manual 02 line 79, libass ass_parse.c 670 and pinterf RTS.cpp 2201 and 2647. Perspective accepts zero power for preview only. Motion splitting requires positive finite acceleration.

- A later `\bord` or `\shad` sets both axes, replacing an earlier single-axis value. With a 2× similarity transform, `\xbord9\bord3` and `\yshad8\shad4` require uniform 6 and 8. Reversing each pair requires (18,6) and (8,16). Equal negative shadows must stay separate because scalar shadow clamps to zero. Compare manual 02 and 06, libass ass_parse.c 477–488 and 869–881, pinterf RTS.cpp 2299–2309 and 2626–2636. At 640×360 on libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 the actual writes matched references at 0, 500 and 1900 ms. Use a contrasting shadow. Black on black hid the incorrect Y offset in both CSRI outputs. A line-wide position can follow the first letter, but scale and outline must precede it.

- At 640×360 and 500 ms, libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 displayed both `\pos(50,,80)` and `\pos(50junk,80)` at (50,80). With an empty field before the two times, `\move(50,80,200,80,,0,1000)` matched (125,80). None matched the following position (250,80). With 30 degrees of rotation, `\org(20,,30)` and `\org(20junk,30)` matched (20,30) and differed from the later origin (240,130). See manual 09 E10 and 02 on origin, libass ass_parse.c 46–60, 489–523 and 657, and pinterf RTS.cpp 2552–2601. Dropping empty arguments and reading numeric prefixes can claim the first slot. Preserve this distinction when authorizing writes.

- At 640×360 and 500 ms, libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 all matched zero for `+-50` in the first coordinate of `\pos`, `\move` and `\org`, for `\fax+-0.5`, and for the time `+-200` at the start of a move, fade transition or transform. The corresponding single plus matched the positive reference. See libass ass_parse.c 46–50 and 489–523 and pinterf RTS.cpp 2552–2561. Style fields differ. Both CSRI readers returned null on opening a script with `+-50` for Angle or ScaleY. On libass Angle matched 0 and differed from -50. ScaleY could not distinguish 0 from -50. Compare manual 01 on error recovery, libass ass.c 708, 723 and 736, pinterf STS.cpp 1730–1738 and 1993–1995, and Mod STS.cpp 1263–1271 and 1870–1872.

- At 640×360 and 500 ms, vector clip levels 0, -1 and +0 matched level 1 in pinterf 3.2.0.810 and Mod 2.5.2.7. In libass 0.17.5 none matched the level 1, 2 or 3 references. Compare manual 09 on malformed inputs, libass ass_parse.c 214–227 (argtoi32) and pinterf RTS.cpp 2338–2344 (minimum 1). A fallback display scale must never grant write access. On all three builds, moving `m0-5l30-5` by (10,10) requires a separator in `m10+5l40+5`. Removing the plus signs changed coverage against the spaced reference.

- At 500 ms, libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 rendered `\frz20\fr45` as 45, `\frx10(50)` as 50 and `\fax5e-1` as 0.5. In the seven-axis fixture the result matched (50, 65, 45) degrees, (150, 160) percent and (0.5, 0.5) shear. Removing any one axis changed the frame. For `\fscx1.5e2` and `\fscy1.6e2`, libass and pinterf read 150 and 160. Mod matched the integer prefix 1 on both axes. See manual 02 lines 42–45, libass ass_parse.c argtod, pinterf RTS.cpp 2401–2469 and Mod RTS.cpp wcstol for axis scales versus wcstod for rotation and shear. Losing a finite `\fax3e38` in the static preview can let a later overflowing drag pass batch validation.
- At 500 ms on a 640×360 drawing, the left edge in `\clip(1.99999999999999999,2,30,40)` matched 1 on libass 0.17.5 and Mod 2.5.2.7 but 2 on pinterf 3.2.0.810. Compare libass ass_parse.c argtoi32, Mod RTS.cpp wcstol and pinterf RTS.cpp 2345–2353 (wcstod plus 0.5 before truncation). The empty slots in `1,,2,30,40` and `1, ,2,30,40` matched 1 on all three. Only use integral rectangle inputs and complete argument lists for linked transforms. Negative integers still have target-specific rasterization.
- In the same builds, vector levels `+2`, `2.0`, `2.0000000000000000001`, `2.5` and `2junk` matched level 2 and differed from 1 and 3. Only integer tokens authorize level edits. With one or two backslashes immediately before the opening brace in `A\{\clip(10,10,500,250)}B`, moving the left edge from 10 to 20 changed the literal text on libass alone. Moving it to 490 changed all three frames. Reject these ambiguous geometry blocks. See manual 09 on argument recovery and manual 02 on masks.
- Keep the authored vector level during linkage. On a white drawing at 640×360 and 500 ms, a 45×70 rectangular path at four positions in both polarities differed from level 1 by 328 pixels at levels 5 and 6 on libass 0.17.5. Pinterf 3.2.0.810 matched throughout. Mod 2.5.2.7 differed by 2,033–4,455 pixels at level 6. With 1920×1080 PlayRes and 640×360 output even level 2 differed from level 1 on libass at (120,100). See libass ass_render.c 700–728 (quantize_transform), pinterf RTS.cpp 765–771 and 2343 and Mod RTS.cpp 2969–2971. The measured differences concern these builds and grids. No universal safe level follows from a same-size comparison.
- Static masks have independent directions. On libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 at 500 ms, the first vector path and the last rectangle won in both orders of `\clip` and `\iclip`. On a 640×360 canvas, cutting x = 130–140 out of a path spanning x = 110–155 differed from either mask alone. Moving the cut or the left path edge changed the frame. Compare within each renderer. See manual 02 lines 72–73 and 09 on path occupancy, libass ass_parse.c 420–423 and 744–747, pinterf RTS.cpp 2328–2359 and Mod RTS.cpp at the m_pClipper checks. A path can claim the slot before drawing validation.

- At 500 ms, adding a leading zero to the first argument of `\pos(120,80)`, `\move(100,80,140,80)` or `\fad(500,0)` inside a block preceded by one or two backslashes changed the frame on libass 0.17.5. Both pinterf 3.2.0.810 and Mod 2.5.2.7 matched the original, while changing the actual value changed all three frames. See libass ass_parse.c 1139–1142 and manual 09. Motion splitting cannot safely retime these blocks. At 100, 500 and 900 ms, `\moves3(100,80,140,80,100,900)` and `\movevc(100,80,140,80)` took the placement slot on both standard builds. Prepending `\pos(220,120)` matched the intended anchor. Mod treated `\movevc` separately. Compare manual 04, libass ass_parse.c 489–523 and pinterf RTS.cpp 2552–2561.
- In a manual visual position edit, an earlier `\t(\pos(10,20))` or `\ pos(10,20)` still beats a later `\pos(30,40)` at 100, 500 and 900 ms on libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7. Putting the new position first matched (30,40) on all three. A preserved `\movevc(10,20,30,40)` also took the first placement slot on libass and pinterf. Mod kept that command separate.
- Motion Track uses the ASS event clock. Internal times of 5 and 1005 ms serialize to 10 and 1010 ms through `agi::Time::operator int()`. At 510 ms, `\move(50,80,250,80)` on the serialized event matched (150,80) and differed from (151,80) on libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7. The latter corresponds to sampling the unrounded start. At 10 and 910 ms the respective anchors were (50,80) and (230,80).
- At 100, 500 and 900 ms, libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 placed `\move(50,80,150,80,900,100)` at x = 50, 100 and 150. Only the times swap. After converting a position to `{\b1\move(20,30,20,30,-5,36)}A{\pos(8,9)}`, the later block remains in the source but both handles belong at (20,30). A preceding `\pos(1)` left the slot free. Both `\pos(80,,100)` and `\pos(bad,80)` took the slot before a later `\pos(250,80)`, at (80,100) and (0,80) respectively. A five-argument move left the slot free. A move starting at bad matched a zero start. Preserve conversion errors for strict geometry tools. See manual 09 E02–04 and E10–12, libass ass_parse.c 493–523 and pinterf RTS.cpp 2552 and 3175–3189.
- At 500 ms on a 640×360 canvas, libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 distinguished all nine keypad anchors. With style alignment 7, `\a5\an2` matched 7, `\an2\a5` matched 2 and `\anbad\an3` kept 7. `\alpha&H00&\an3` matched 3. `\an5(2)` matched 2, while `\an(5`, `\anbad(5)` and `\an(5)junk` all matched 5. The first nonempty parenthesized argument takes precedence, even if the closing delimiter is missing. See manual 02 and 09 E01, libass ass_parse.c 310–348 and 567–605, and pinterf RTS.cpp 2081–2116 and 2277–2290.
- The Auto4 `\-name` inline effect belongs to Karaoke Templater. At 100, 300 and 500 ms, `{\k20\-first\-last}A{\k20}B` matched the unmarked line on libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7. Appending `{note}B\-literal` in place of B changed all three frames. A preceding brace does not turn the following literal bytes into a marker.

- A cross-row edit after the first text grapheme in `{\p1}m 0 0 l 20 0 20 20{\p0}AB` belongs at UTF-8 byte 29. The byte coordinate with raw brace blocks removed is 19. Treating that grapheme ordinal as a byte coordinate sent the edit to byte 6 inside the drawing. At 500 ms libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 all distinguished italic B alone from both italic AB and unchanged AB. See manual 02, libass ass_parse.c 901–904 and pinterf RTS.cpp 2606–2610.

- At 640×360 with a two-second event, libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 matched `\fad(200,300)` against `\fade(255,0,255,0,200,1700,2000)` at seven samples. A stale preceding `\fad(10,20)` changed both ramps but was invisible on the plateau. An animated `\alpha&h80&` matched `\alpha&H00&` and differed from `\alpha&H80&` at 100, 200 and 400 ms. Keep ordinary channel reads separate from lexical values and Mod corner arguments. See manual 02, libass ass_parse.c 231–240 and 622–650, pinterf RTS.cpp 2267–2276 and 2372–2400.

- At 110, 800 and 1810 ms on the same builds, `\fad(220,380,,,,,)`, `\fade(220,380)note`, `\fad(255,0,255,-1,220,380,-1)note` and `\fade( ,220, ,380,)400` matched the two-duration fade. The old 200/400 durations differed on both ramps. Count nonempty slots inside the parentheses only. Preserve separators and the entire suffix during export.

- Frame-rate export must preserve padding around a six-argument move. At 640×360 on libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7, `\move(100, 80,180,80, 20, 60)  ` matched static X positions 100, 140 and 180 at 20, 40 and 60 ms. Leaving the old interval (0,40) was detectable only at the first two samples. See manual 02 line 69, libass ass_parse.c 489–506 and pinterf RTS.cpp 2552–2573.

- Resampling drawings and vector masks must retain command boundaries, adjacent signs and incomplete tails. In the same 640×360 fixture, compact `m0 0l100 0`, tab-separated coordinates, adjacent `100+0`, doubled spaces and a trailing unmatched number matched the spaced rectangle on all three builds. See manual 02, libass ass_drawing.c 61–87, pinterf RTS.cpp 765–805 and Mod RTS.cpp 862–874. A level-2 mask needs twice the script margin in its coordinates. Offsets (20,40) matched a level-1 mask at (10,20) and differed from the unscaled control on all three builds. See libass ass_parse.c 212–227, pinterf RTS.cpp 2343 and Mod RTS.cpp 2969–2971.
- Drawing level recovery at 640×360 and 500 ms on libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 matched level 1 for `\p0(1)`, `\p1()`, `\p+1` and `\p1.5`. Level 2 matched `\p1(2)`, `\p(,2,1)`, `\ p2` and `\p2junk`. Both `\p-1` and `\p2(0)` restored text. Compare manual 02 on time and drawing cursors, libass ass_parse.c 901–904, pinterf RTS.cpp 2606–2610 and Mod RTS.cpp 3547. A recovered mode does not authorize a rewrite. These probes used a flat command followed by a rectangle and an explicit return to text.
- Clean Tags must distinguish text such as `A\pos(9,8)` from a placement in a later override. Keep nested transform commands inside the parent. In manual 09 E10, `\pos(80,,100)` has three source slots but occupies the position before a following `\pos(320,100)`. All three tested builds distinguish the second position alone. See libass ass_parse.c 489 and 606 and pinterf RTS.cpp 2554 and 2594. Preserve uncertain groups instead of picking a winner by raw slot count.
- Strip tags uses source blocks. Preserve `\{literal\}`, `{}` and malformed blocks. Removing `\p` still leaves the drawing payload as text. Search hiding uses raw braces and has a separate contract.

- In the optional core smoke study, libass 0.17.5 and pinterf 3.2.0.810
  both held the BGR centroid for 8 of 40 steps on a 4 px linear move of
  ABC or a rectangle. For the projected sign the counts were 0 and 8.
  Compare linear displacement only on unprojected samples. A fixed origin
  and perspective rotation change how the glyph centroid moves. See
  docs/ass-language.md for conditions and the limits of these observations.

- Workspace reset dependencies follow the target view. At 640×360 and 500 ms, changing only Alt outline from 5 to 11 changed `A\{\rAlt}ABC` and `A\\{\rAlt}ABC` on both VSFilter builds only. `<!--{\rAlt}-->ABC` changed on libass only. All three changed for `{\rAlt}ABC` and stayed equal for `ABC`. Validate every authored reset before shared font publication. Compare only target-visible reset offsets with the reverse index, even when hidden and visible references share a line. Comparing every raw reference incorrectly reports `stale_reference` on an unchanged document. See the brace and comment controls below.

- Auto4 host queries sample the pending dialogue, header and style definitions.
  R02 at 500 ms with Default outline 2 and Alt outline 5 gives xbord 5 in
  the libass model (empty bord and named reset) and 2 in the VSFilter model
  (empty bord alone). The Workspace and Lua checks use the same input as
  the STC comparison. This is a source attribution check, not pixel evidence.
  Reading untouched headers must not call InitScriptInfoIfNeeded. That path
  populates info_entries, so a read-only query followed by cancellation would
  report pending deletions. Keep the zero-count journal regression and the
  staged WrapStyle check together.
- Manual 07 R02, libass 4a05d812 ass_parse.c 477–488 and pinterf
  053d9321 RTS.cpp 2299–2310 use different baselines for a bare bord.
  In the restore fixture a B-only edit after a named reset must replay
  the shared bare bord before C. A literal 2 loses the libass baseline
  and a literal 5 loses the pinterf baseline. Do not replay a two-axis
  reset over an intervening one-axis write. The candidate still needs
  separate comparison against each target's original values.
- Auto4 coroutine errors must use the invoking lua_State. The exception
  wrapper reads the message from the top of the invoking stack. Pushing
  onto the stored state instead returned the final argument (fad or libass)
  on bounds failures and libass on read-only preview rejection. Keep the
  coroutine controls in Cycles/Semantic and lua_assfile.

- Perspective compares the language model at the absolute capture time. The
  live event clock uses GetMillisecond() at both boundaries. Implicit integer
  conversion rounds 18497–20499 ms to 18500–20500 ms. Use the reloaded
  event clock only when checking serialized ASS. Keep PlayRes, LayoutRes,
  video storage and output mapping distinct. A matching transform on shared
  bounds cannot certify glyph layout or clip coverage. The independent drawing
  reader in motion_track_apply_source.cpp checks saved geometry against the raw
  matrices, including VFR gaps. Do not replace it with the production projector.
  In pinterf 3.2.0.810 an 80 by 40 drawing clipped to its left half matches
  the 40 by 40 control (1600 covered pixels), despite the same placement
  and transform as the unclipped 3200-pixel drawing.
- The motion planner needs an actual event style. A missing style can fail
  before model comparison even if a renderer would fall back to Default.
  With differing duplicate definitions of Sign9999999999999, the xy model
  cannot allocate a representable suffix and marks resolution unknown. The
  libass model still selects the last definition. This is a model boundary,
  not an observation of binary alias allocation. Reject a dual-target copy
  even when the libass-only preview passes. The captured frame range can be
  a proper subinterval of the video. Check absolute frame numbers and the
  saved event clocks, including the untouched rows. Keep raw milliseconds
  in Analyze and post-Apply fingerprints. A 4 ms edit can leave the same
  serialized clock but must invalidate Continue, Prepare and preview.
  The geometry writer can omit an7 when the style supplies alignment 7.
  Check the effective alignment after reload for each selected model.
- In the G01–G09 controls, libass 0.17.5 and pinterf 3.2.0.810
  distinguish a future syllable's secondary color, shadow color and axis
  offsets, fr/frz and a6/an8 aliases, q2 soft breaks, cancellation of be and
  fay, and a scale-2 inverse path matching a 16 by 80 inverse rectangle.
  The negative controls change actual pixels. These samples do not establish
  arbitrary path equivalence. Keep authored clip coordinates separate from
  raster bounds. The language model checks path tokens, preserves the source
  span and limits scale to 1–31 as in the vector clip editor. Invalid clip
  arguments cannot establish a known mask. A later malformed origin cannot
  displace an already occupied origin in the model.
- G10–G14 on both binaries show that an empty origin or a three-argument
  clip leaves room for a valid replacement. A malformed animation target
  does not erase the rectangle before the animation starts. A later truncated
  vector path does not erase the first path. Scale 1.99999999999999999 matches
  level 1, while binary64 conversion rounds it to 2. Only accept integer
  tokens for trusted levels. The drawing highlighter alone does not flag a
  command with no coordinates. G06 starts with q0 so that removing q2 is
  observable even with script WrapStyle 2.
- H01–H07 on libass 0.17.5, pinterf 3.2.0.810 and Mod 2.5.2.7 agree on the sampled
  fade, karaoke and overlap controls. At 500 ms a 1000 ms fade-in gives
  ASS transparency 127. Combining with 128 gives 191 after rounding the
  product. Interpolate the ramp before combining each channel. A late fade
  still depends on bitmap grouping in libass (F03/F04). Keep this unresolved.
  At 499/500 ms kt50 followed by k50 switches from secondary to primary.
  K and kf are sweeps. A future ko suppresses the outline. A syllable's
  time fraction cannot locate a glyph boundary. Two simultaneous size
  transforms from 20 toward 60 then 80 give 60 at halfway, not 50.
- Host publication of text or shared font edits requires a nonempty undo
  description. SubtitleHistory::PrepareRecord skips an empty message after
  the baseline. Reject it before PrepareCommit or any state swap. Leave
  the empty initial history record and internal restoration paths intact.
- Secondary and shadow color edits need visible controls. Both tested
  binaries show the secondary color on a future syllable and shadow color
  with an explicit nonzero distance. These prefixes are renderer probes.
  They do not authorize editing a karaoke event. Reject a local color edit
  when one restoration would change the other target's following run.
- H08 is libass 0.17.5 only. At 500 ms, {\fad(1000,0}A matches
  {\alpha&H7F&}A and differs from plain A. An unclosed fade can consume
  the rest of the block. Preserve the uncertainty and source unless a
  prior fade already owns the slot. When a transform contributes to both
  alpha and fade, list its source once even for unresolved samples.
- The model requires duration for two-argument fades even at a known
  relative time. Both parsers also treat -1 in both outer time slots of
  a seven-argument fade as a duration-based window. A double sign such
  as +-20 is invalid for the model. These are separate from H01–H07.

- Use VSFilter for common xy and pinterf checks. For negative \fe, leave
  encoding ambiguous without discarding other fields. Mod consumes balanced
  parentheses in O12 (scale 150 at 1000 ms versus 200 for libass and VSFilter).
  Its partial color interpolation remains unsupported. These are model
  boundaries. The restore fixture does not test interpolation or O12.
- In the [restore fixture](../tests/fixtures/ass-language/restore.ass),
  VSFilterMod 2.5.2.7 (vsfiltermod_textsub) and pinterf 3.2.0.810 match
  explicit border 2 after the named reset and empty border. libass 0.17.5
  matches 5. All three match 2 for the missing Alt2 alias. Check the B-only
  edit against an explicit restoration on C over black and white. The spare
  BGRX byte is undefined. Mod observes a candidate authorized for the default
  pair and gains no write permission. These runs make no claim about the original Cyberbeing binary.
- At 1000 ms, `\move(80,80,400,80,999.9,1000.9)` gives X = 400
  for all three providers. Mod 7a00567e RTS.cpp 3462 reads integer time
  prefixes too. Resolve compatible fsc150 through the bound operation. Treat
  negative zero as zero and malformed fe as invalid before comparing builds.
- The ASS implementation manual sections 02 (font tags) and 07 (event and active
  style baselines) use Cyberbeing as their xy reference. Cross-check the actual
  branches in [libass](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L556-L564),
  [pinterf](https://github.com/pinterf/xy-VSFilter/blob/053d9321541f73ffe2fe3900a7e356517fd44c03/src/subtitles/RTS.cpp#L2415-L2431)
  and [Mod](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L3096-L3107).
  The pinterf branch maps negative encoding to DEFAULT_CHARSET. Keep the
  family-wide query ambiguous when the actual build is unspecified.
  With Arial ABC, pinterf 3.2.0.810 matches fe1 for fe-1 and fe-128.
  Mod 2.5.2.7 matches fe255 and fe128 respectively. These pairs have
  distinct frames here. Other encodings can select identical glyphs.
  The comparisons do not identify the exact Windows font face.
- For font resets, use three distinguishable families. With Courier New as
  event font, Times New Roman in Alt and Arial as the previous override,
  `\rAlt\fnArial\fn0` restores Times New Roman on libass 0.17.5 and Courier New
  on pinterf 3.2.0.810 and VSFilterMod 2.5.2.7. Empty, zero and zero followed
  by a space or tab agree in this sample. Keep the explicit tag index, but
  exclude the reset from family normalization and variant repairs.
  Perspective measures the event font for A{\fnArial\fn0}B on both runs.
  Treating zero as a family produced a false mixed-geometry error. Named
  resets stay preview-only. See manual 07, libass ass_parse.c 556–564 and
  pinterf RTS.cpp 2424–2430.
- With `@MS Gothic` as the event family, all three builds render `\fnArial(@MS Gothic)`, `\fn @MS Gothic`, `\fn(,@MS Gothic)` and `\fn(0)` like the vertical style. `\fn 0` matches the Arial control on this machine and differs from `\fn0`. The zero test precedes leading-space removal. A space or tab after `\fn(,@MS Gothic)` leaves the family intact. Preserve the original list when serializing its empty first slot would erase the later font. This does not identify the actual fallback face. See manual 07, libass ass_parse.c 556–564 and pinterf RTS.cpp 2424–2430. Retain the vertical restriction for linked scale edits even when only a later text run restores the vertical font.
- On libass 0.17.5, pinterf 3.2.0.810 and VSFilterMod 2.5.2.7, `\fnArial\t(1000,1500,\fn0)` and an explicit vertical family inside the same transform match the vertical event font at 0, 500 and 1900 ms. A later Arial override restores horizontal text. See manual 02 and 06, libass ass_parse.c 556–564 and 718, pinterf RTS.cpp 2424–2430 and 2674. The two VSFilter builds also render `<font face="@MS Gothic">字幕工具</font>` like vertical ASS text on an MS Gothic event. Libass differs from both bare horizontal and vertical controls. Keep target selection in the caller and project font direction from evaluated runs.
- At 500 ms the three renderers accept the numeric prefixes of fscx150junk,
  frz30junk and fax0.1junk. Each matches the clean value and differs from
  the default. Check complete axis arguments before Perspective Apply and
  direct rewriting.
- Manual 02 and 04, libass ass_parse.c 436–457 and pinterf RTS.cpp 2454–2475
  distinguish axis prefixes from the combined scale reset. On both standard
  builds, `\fsc` and `\fsc150` inside a 1000–1500 ms transform restore both
  axes even at 0 ms. After `\rAlt` libass restores the active style and xy
  restores the event scale. A new X override must follow the reset. At 0 ms
  the suffixes ` 150`, `-25`, `+140`, `.5`, `(150)`, `junk` and `150junk`
  all matched the two-axis style control and differed from X=80, Y=70.
  At 0, 500, 1250 and 1900 ms an X animation before the combined reset
  disappears. In the opposite order, X follows 120, 120, 160 and 200
  while Y stays at 95. An editor cannot insert a static value between
  those two commands without changing the transform.
- Check the transform argument count before applying a scale reset. At 0,
  500, 1000 and 1500 ms, libass and pinterf both preserve the inherited X
  animation on B in `{\t(0,1000,\fscx200)}A{\t(0,1,2,3,\fsc150)}B`.
  Appending a static X=135 changes B. In all four supported transform forms,
  bare `\fscx` and `\fscy` immediately restore only their own axis. A new
  value must follow the enclosing transform. Check manual 03 and 07,
  libass ass_parse.c 436–453 and 670–715 and pinterf RTS.cpp 2201–2204
  and 2454–2469. An ignored transform cannot authorize an overwrite.
- Mod 7a00567e RTS.cpp (fscx, fscy and fsc branches) reads individual
  axes as integers and interpolates the combined real value. On 2.5.2.7,
  `\rAlt\fscx80\fsc150.5\fscx135` differs from the single-axis Y=150.5
  spelling. It matches X=135 and Y animated from 150 to 151 at 500 of
  1000 ms. Keep this negative control. The 0, 500, 1250 and 1900 ms
  comparisons are observations of the edited samples only.
- With an explicit position and rectangle at 500 ms on libass and pinterf,
  `\frz30\frzbad` matches zero rotation and `\fscx80\fscxbad` matches zero X scale.
  Both differ from omitting the last command. The pair `\fr15\frz45` matches
  45 degrees and differs from 15. A recovered prefix or duplicate channel
  cannot establish one unambiguous source for a linked clip transform.
- Linked editing checks authored geometry separately from renderer recovery.
  In `\r\fsc\frz30`, the leading style reset already wrote the rotation
  channel. Keep the duplicate-channel diagnostic ahead of the combined
  scale diagnostic. With only an origin attached, report a static pose
  conflict before the general endpoint restriction. A trailing drawing
  reset splits the pose only if another nonempty run follows. These are
  editor compatibility rules, not conclusions about rendered pixels.
- Manual 08 distinguishes the first vector mask from the most recent
  rectangle. [libass](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L405-L423),
  [pinterf](https://github.com/pinterf/xy-VSFilter/blob/053d9321541f73ffe2fe3900a7e356517fd44c03/src/subtitles/RTS.cpp#L2328-L2359)
  and [Mod](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2953-L3000)
  set rectangle polarity separately from coordinate interpolation. A transform
  to inverse clipping from 100 to 900 ms already excludes the interior at
  0 ms on all three tested providers. Compare the interior and a displaced
  edge. Bounds alone miss the hole. Keep script coordinates separate from
  scaled and rounded provider coordinates.
- In the 640 × 360 geometry smoke, both orders of a rectangle ending at
  (220,160) and a scale-2 inverse path excluding x < 120 within the drawing
  produce x = 120…219. The last covered row is 159 on libass 0.17.5 and
  pinterf 3.2.0.810, but 158 on Mod 2.5.2.7. This is a fixture-specific
  raster result. Never subtract a row from the script coordinates. A known
  vector path cannot supply missing timing for a simultaneous rectangle.
- Manual 03 sections 4–5, libass 4a05d812 ass_render.c 2374–2379 and
  3405–3409, pinterf 053d9321 RTS.cpp 3259–3267 and Mod 7a00567e RTS.cpp
  4532–4538 distinguish the default rotation anchor from an authored origin
  and group collisions by layer. A line-only transform cannot establish
  visibility in a multi-event scene.
- Manual 03, libass 4a05d812 ass_render.c 1008–1016 and 3078–3085,
  pinterf 053d9321 RTS.cpp 3365–3368, and Mod 7a00567e STS.cpp 1700–1719
  and RTS.cpp 3955–3961 give different layout inputs. With PlayRes and
  LayoutRes both 320 × 360 on a 640 × 360 surface, rotating the 80 × 40
  drawing by 90 degrees at (100,250) gives an 80 × 80 rectangle on libass
  and pinterf and a 40 × 160 rectangle on Mod 2.5.2.7. Never reuse measured
  text bounds across different layouts without recomputing glyph metrics.
- Preserve the provider's UTF-8 BOM when reproducing CSRI input. An isolated
  LF-only buffer without BOM containing both LayoutRes headers raised C++
  exception 0xe06d7363 in Mod 2.5.2.7 during csri_open_mem. BOM + LF and
  CRLF controls loaded. Only export symbols were available. The internal
  cause and behavior on other inputs remain unknown.
- For the 640 × 360 drawing at 1000 ms in a two-second event, Mod 2.5.2.7
  follows the quadratic and cubic paths in the motion controls. Both stop
  at the first point if the first two points coincide, even past the end.
  For the 0 to 180 degree radial control with radii 40 and 80 the DLL
  matches (240, 100.125) and differs from (240, 100). The latter is the
  script-space result. Mod scales the initial radius by X and the final
  radius by Y before interpolation. For a fixed center (80,80), zero
  angle, both radii 40 and storage 640 × 360, the midpoint X matches
  110 at PlayRes 320 × 360 and 140 at 640 × 180. Both differ from 120.
  At 90 degrees a quarter of the way through the event, the corresponding
  Y controls are 10.125 and 55.0625. The continuous model gives 10 and 55.
  See manual 04 and Mod 7a00567e RTS.cpp 3334–3434 and 4234–4378.
  libass and pinterf consume the six-argument quadratic spelling as a
  linear move and leave the placement slot free for the eight-argument
  spelling. Four- and six-argument movevc take the placement slot there but
  leave it free in Mod. With endpoints (80,80) and (400,80) at 500 ms,
  libass and pinterf match X=160 over two seconds and X=240 with times
  0–1000. Mod uses the later pos(320,100) in both samples. Putting pos
  first hides this distinction. Test Mod displacement separately with a
  vector path. See manual 04, libass ass_parse.c 489–530, pinterf RTS.cpp
  2552–2573 and Mod RTS.cpp 3414–3434 and 4492–4526.
- A four- or six-argument org claims the origin slot on Mod 2.5.2.7.
  Both other targets accept the later two-argument origin. Unlike movevc,
  Mod multiplies the two times by the respective display scales and by 8
  before ordering them. At 640 × 360 with matching PlayRes, 100–200 means
  800–1600 ms. At PlayRes 320 × 360 the same inputs coincide and the
  origin stays at its first point. See manual 04, libass ass_parse.c
  657–664, pinterf RTS.cpp 2574–2586, Mod RTS.cpp 3471–3492 and 4390–4424.
- Mod 2.5.2.7 moves the vector mask independently of a rectangle. The
  first valid movevc wins, including before the path. The same offsets
  work on inverse and scale-2 paths. With a 640 × 360 surface, the window
  500–1000 ms becomes 1000–1000 at PlayRes 320 × 360, so even 1500 ms
  keeps the first offset. At PlayRes 640 × 180 it becomes 500–2000.
  A horizontal sweep from 0 to 80 then lands at 13, 26 and 53 pixels at
  750, 1000 and 1500 ms. See manual 04 and Mod RTS.cpp 3414–3434,
  3955–3961 and 4492–4526. Do not substitute LayoutRes for the surface.
- In the 640 × 360 motion smoke at 1328 ms, the second event is 328 ms
  into a 400 ms move from x = 80 to 480. The script anchor is 408. The
  VSFilter weighted sum is 407.99999999999994 before grid truncation.
  Both CSRI builds match static 407.875 and differ from 408. See pinterf
  RTS.cpp 2558–2561 and 3188–3190, Mod RTS.cpp 4266–4268. Keep the
  renderer grid out of script-space queries.
- For manual 02 placement, pinterf 053d9321 RTS.cpp 2558–2561,
  2594–2601 and 3184–3191 truncate both endpoints to storage eighths,
  then truncate the weighted sum unless both points coincide. With
  `\move(80,80,129,178,0,700)` at 640 × 360, 300 ms gives a script Y of
  122. Both CSRI builds match 121.875 and differ from 122. libass 0.17.5
  matches 122. The detached Compact preview must exclude this candidate
  at 0.075 px for the default pair. At 0.125 px its worst frame is 3.
  At PlayRes 960 × 360 and storage 1920 × 1080, pinterf also distinguishes
  the 450 to 492 storage trajectory from Y = 468 at 300 ms. A static
  script Y of 155.9791666667 lands in the matching 467.875 storage cell.
  White fill on white hid the one-pixel control, so the regression uses
  green fill on both backgrounds. Mod remains observation-only.
- For integer fade inputs and explicit channel endpoints, compare manual
  02 and 06 with libass 4a05d812 ass_parse.c 142–207, pinterf 053d9321
  RTS.cpp 2234–2275 and 3209–3229, and Mod 7a00567e RTS.cpp 2683–2718,
  3860–3875 and 4426–4452. H01 checks the composed value.
  libass ass_parse.c 635–649 and pinterf RTS.cpp 3215 expand a long fade
  only when both outer times are -1. A lone -1 remains a literal time.
  In a 2000 ms event, \fade(255,0,255,-1,200,400,-1) matched the explicit
  times 0,200,1600,2000 and \fad(200,400) on all three tested binaries at
  100, 800 and 1800 ms. Constant alpha 64 differed at each sample. Without
  duration the paired form cannot supply a complete envelope.
  The 25 fps export of a 1000–3000 ms event aligns it to 980–2980 ms.
  Preserve paired -1 slots and map durations 200,400 to 220,380. The old
  output -20,220,420,-20 differed at 110, 800 and 1810 ms on all three
  binaries. Both spellings with two or seven arguments matched the expected
  0,220,1620,2000 envelope at those samples. A lone initial -1 maps as an
  instant to frame 24 at 960 ms, or -20 relative to the new start.
  Each color component interpolates separately. VSFilter variants preserve
  equal components while libass can lose one unit to floating-point rounding.
  For a 1000 ms transform from primary alpha 96 to 96, libass matched
  95 at 2 ms and both VSFilter builds matched 96. Use visible fill with
  no outline so that a fully transparent reference cannot hide a blank frame.
- Preserve the order of the two weighted terms before narrowing. At 700 ms
  in a 1000 ms transform from 1 to 6, be matches 4 on libass and Mod,
  and 4.5 on pinterf. Mod rndx matches 4.375. A left jitter limit of 35
  eighths with seed 12 and period 1000 moves X from 160 to 155.875.
  At 600 ms both competing jitter limits yield the same offset, so that
  sample cannot detect the difference. From 1 to 11, both image offsets
  and the random path seed (hex 1 to B) truncate to 7 at 700 ms.
  See manual 03–04, libass ass_parse.c 812–822, pinterf RTS.cpp 2312–2319
  and 2856–2871, and Mod RTS.cpp CalcAnimation and the be, img, jitter,
  rndx and rnds branches.
- A rectangular path does not guarantee the same edge coverage as a
  rectangular clip. With Arial 40, alignment 7, ABC at (200,150) and
  a cut at x=205, libass 0.17.5 returned 121 and 54 nonzero bitmap
  pixels for the path versus 98 and 42 for the rectangle. Reversing
  the path and multiplying coordinates by four at scale 3 preserved
  coverage. Both VSFilter builds matched the rectangle in this sample.
- The editor coalesces adjacent \N, \n and \h pairs into a single
  LINE_BREAK token. Each pair still affects counting. With q2, all three
  builds at 500 ms match AB followed by U+00A0, a hard break, two U+00A0
  characters and C for both AB\h\N\h\hC and AB\h\n\h\hC. Omitting the second
  leading space on line two changes the frame. See manual 02 §5, libass
  ass_parse.c 1116–1154 and pinterf RTS.cpp 1965–1971. Editor length
  metrics treat either break as a boundary without a wrap context.
  Renderer queries, font collection and EBU STL resolve a soft break at
  its text span. At 500 ms all three builds matched A\nB to a space with
  q1 and a hard break with q2. Switching from q1 to q2 between B and C
  in A\nBC\nD matched A BC\ND. See libass ass_parse.c 905–909 and
  pinterf RTS.cpp 2612–2618 for restoring the script mode with empty q.
  STL emits 0x8A for a row break and an ordinary space without a word
  boundary for each hard space. A composed source starts in script mode.
- Keep the source event when composing formatted cues. With an italic
  event at 500 ms, all three builds match B then italic C for
  `{\i0}B{\r}C`, including variants with `\rMissing` or empty `\i` in place of
  the reset. Both letters upright differ. See ass-format 07 section 2,
  libass ass_parse.c 805–812 and pinterf RTS.cpp 2620–2625. After a named
  reset an empty switch can instead read the named style in libass.
  Static export uses the event baseline. Injecting initial switches before
  concatenation loses that baseline at the next reset.
- Pair each opening with a closing byte after it. At 500 ms all three
  builds render `A}B{note}C` like `A}BC` and distinguish `A}BBC`. Searching
  from the start of the preceding plain run counted B twice in the editor.
  An unfinished opening remains visible to character counting. The grid's
  explicit Hide and Replace views suppress the unfinished tail by design.
  The source reader skips openings preceded by an odd backslash run. Raw
  caret and grid offsets still recognize all openings. Keep both distinct
  from the target-specific escape rules.
- In Karaoke Templater mode a matched pair of exclamation marks hides
  both braces inside the expression from the editor block scanner. In
  `A!{x}!{\b1!'}'!z}B{\i1` the final unfinished command remains visible
  to caret operations and becomes ordinary text for display. This is an
  editor contract. Do not apply it to the source tree or renderer inputs.
- Use distinct X and Y factors for resampling tests. At 2× horizontal and
  3× vertical scale, \xbord3 becomes 6 and an animated \xshad-6 becomes
  -12. On all three builds, a visible red shadow distinguishes -12 from
  -18 at 250, 500 and 750 ms of the 0–500 ms transform. At 0 ms the two
  shadows coincide. Borders 6 and 9 are distinct at all four times. See
  manual 02 lines 56–57, libass ass_parse.c 355–382 and pinterf RTS.cpp
  2687–2705. These controls compare destination values on one canvas.
- Mutable dialogue blocks use the longest registered standard prefix even
  before a letter. For example, `\blend(add)` starts with `\b` in this
  adapter, and `\movevc` starts with `\move`. The source tree retains the
  full name. Do not use a prefix match as a target-specific edit grant.
- In mutable signatures, the eight-bit presence mask counts raw
  slots, including empty ones. A shift by 32 or more is undefined in C++.
  On Windows x64, 33, 34 and 65 slots used to bind the first two position
  parameters again. Keep excess slots outside the mask. At 500 ms all
  three builds rendered `\pos(100,80)` with trailing empty slots (9, 32,
  33, 34 or 65 total) like the two-coordinate form and differently from
  x=101 and default placement. The target reader drops empty arguments.
- With style outline 2 at 500 ms, `\t(0,1000,\clip(0,0,640,360)\bord8)`
  matches static 8 on libass and pinterf, and 5 on Mod. A missing final
  parenthesis in `\t(0,1000,\bord8` matches 5 on all three. Keep the source
  diagnostic and edit guard. See manual 02 §3 and 09, libass ass_parse.c
  310–348 and pinterf RTS.cpp 2081–2116.
- An unmatched final opening brace leaves a literal tail in all three
  tested renderers. Keep its source error and refuse semantic edits.
  Preserve the preceding run style and line slots for inspection. See
  manual 09 E13, libass ass_render.c 2066–2082, pinterf RTS.cpp 2929–2956
  and Mod RTS.cpp 3991–4020. A closed malformed override has different
  recovery rules.
- A nonempty alphabetic argument to \b, \i, \u, \s or \q reads as zero
  in the three tested builds. An empty argument restores the style or
  script default. Keep the malformed span and diagnostic even when the
  renderer reads a prefix such as 2 in \q2px. Check longer names first
  (notably \iclip and \shad). See manual 09 E07, libass argtoi32 and
  pinterf RTS.cpp 2320, 2504, 2612, 2639 and 2679.
- For rectangular clip and iclip, pinterf converts each endpoint by adding
  0.5 and truncating. Starting at -2 and moving to 183 puts the left edge
  at 91 halfway through, versus 90 on libass and Mod. Starting at -1.8
  yields 91 on all three. Keep script values separate from this 1:1 grid.
  See manual 09 E09, libass ass_parse.c 409–417 and 729–746, pinterf
  RTS.cpp 2344–2359 and Mod RTS.cpp 2973–2999.
- Black shadow on a black frame cannot expose a change in shadow alpha.
  Use green for the fourth-layer control and a future karaoke syllable
  for the second. Compare each ignored extension with the ordinary layer
  and a visible change to that same channel.
- Mod jitter with four arguments and no prior state uses a one-tick
  period and zero seed. At video time 500 ms, offsets for (10,20,30,40)
  were (-1.75,-3), versus (5.625,-18) with a fifth argument of 500 and
  (15.375,-5.125) with seed 12 as the sixth. A later short form inherits
  omitted components. See manual 04 and Mod RTS.cpp 3215–3240.
- Legacy alignment is a placement query. In manual 09 section 4, libass
  ass_parse.c 584–605 maps a4 and a8 to old code 5. The VSFilter formula
  (pinterf RTS.cpp 2283–2289 and the Mod a branch) gives 10 and 7.
  The tested text matches keypad 7 with and without an explicit position.
  Never serialize internal 10 as an10. Use a style other than 7 to expose
  empty and out-of-range fallback. The first tag still blocks a later an3.
- For ordinary color and alpha, uppercase H and ampersands are stripped.
  A nonempty token left without digits (such as &H&) resets to the style
  on both VSFilter builds but writes zero on libass. In an animation this
  reset is immediate. Lowercase h stops conversion on all three, even
  with valid digits. Preserve the lexical digits in source edits. See
  manual 09 section 4, libass ass_parse.c 231–252, pinterf RTS.cpp
  2181–2191 and 2234–2274, and Mod RTS.cpp 2466–2894.
- The wrap query returns decoded run text before shaping. In Arial 40,
  a tab in A followed by B matches a space on libass and no gap on both
  VSFilter builds. ParseString still preserves the tab in the latter pair.
  A hard space decodes to U+00A0. Keep source spans in UTF-8 bytes, even
  when escape expansion changes the byte count. Drawings have no decoded
  text. See manual 02, libass ass_parse.c 1116–1158 and pinterf RTS.cpp
  ParseString near 1965.
- Both VSFilter builds consume an HTML comment up to the first greater-than
  sign. A position in that comment does not occupy the slot. A backslash
  in an ordinary brace comment can still start a command. One or two
  backslashes before an opening brace do not stop VSFilter from executing
  the block. In libass the last backslash escapes the opening brace in
  both cases. Keep the editing snapshot separate from renderer node IDs.
- Inline HTML is literal in libass. Both tested VSFilter builds accept
  b/strong, i/em, u, s/strike/del, text, font, k and comments. Closing
  a toggle restores the event style even inside a nested pair. Closing
  font restores the family, size and colors but leaves outline and shadow
  levels alone. With size 40, size=-5 produces 45. Numeric #000000 becomes
  white, named black stays black and aqua is RGB 00FF80. The 138 names in
  the two STS.cpp palettes match, including comflowerblue and paleturqoise.
  At 500 ms, two k elements with t=1000 match two kf100 syllables, with
  ordinary k100 as a negative control. See manual 02, pinterf RTS.cpp
  2752–2856, Mod RTS.cpp 3743–3854 and libass ass_parse.c 1116–1158.
- Explicit Mod lua calls are opaque to offline queries. Manual 04 and
  Mod RTS.cpp 2466–2523 and 3273–3331 show that a Lua build can dispatch
  a same-named global before built-ins and consume a returned table.
  An empty call, an absent synthetic function and a later size override
  match the corresponding no-call controls on all three tested binaries.
  In Mod 2.5.2.7 both direct and explicit calls receive event-relative
  time and duration in milliseconds. For an event from 1000 to 3000 ms,
  the test script checks length 2000 and switches from size 60 to 70 at
  relative time 1000. Video times 1999 and 2000 distinguish the two.
  A seek back to 1500 restores size 60 on the same CSRI instance.
  The Mod 2.5.2.7 control with a Lua header and a constant-return function
  matches size 60 for explicit and direct calls. The global named fs20
  changes the size to 70, while fs alone does not intercept fs20. A global
  named pos replaces the entire positioned command. Mod STS.cpp 1739–1747
  loads the header and RTS.cpp 2419–2523 tests the complete command before
  splitting scalar arguments. Treat dispatch as unknown in offline queries
  when the header is present. HTML uses ParseHtmlTag separately. With
  globals named font and fs20, <font size=20> still produces size 20.
  Never open the script to resolve a query.
- Mod img loads or reuses a PNG only outside transforms. A failed load
  can still move the earlier texture. The second argument alone is
  insufficient. With three or more arguments only the first two offsets
  count. On the 8×8 fixture, horizontal offsets 1 and 9 match. Inside a
  transform the filename is not loaded and the existing image moves.
  Ordinary static color and gradient tags can replace texture mode. See
  manual 04, RTS.cpp 2744–2806, STS.cpp 3910–4035 and 4154–4178. The
  language core never opens those paths and needs explicit load results.
- Mod vc and va read four corners in top-left, top-right, bottom-left,
  bottom-right order on the tested surface. Internal y increases upward.
  The rasterizer normalizes over the overlay, so a visible boundary pixel
  need not equal the authored corner. On black, solid red via vc produced
  BGR (0,0,254) where ordinary red gave (0,0,255). After primary vc,
  ordinary 1c clears only the primary mode. The secondary mode still
  selects gradient rendering and the tested primary region was black
  until 2c was also written. Ordinary 1a changes corner transparency
  without clearing that mode. An animated ordinary color skips the red
  and blue swap used by vc. Halfway from red vc to ordinary red the
  center was (126,0,126). See manual 04, Mod RTS.cpp 2676–2743 and
  2809–2894, STS.cpp 1916–1923 and 4131–4154, Rasterizer.cpp 1020–1031.
- Mod jitter samples absolute video time. The animation that changes its
  parameters still uses event time. With (10,20,30,40,500,12), the offset
  at 1500 ms is (7,-20.875) output pixels whether the event starts at
  zero or 1000 ms. Halving PlayResX halves the equivalent script offset,
  leaving the pixel offset unchanged. Period zero uses one 100 ns tick.
  Four arguments preserve period and seed. An animated seed takes effect
  immediately. The local sequence matches the tested Windows runtime only.
  See manual 04, Mod RTS.cpp 1365, 1438, 1557, 3215–3240 and STS.cpp
  4237–4266. Another C runtime can produce different offsets.
- Mod distort fixes the top left of the outline box. The other three
  pairs describe top right, bottom right and bottom left in normalized
  coordinates. Identity is (1,0,1,1,0,1). Extra arguments are unused and
  an empty or short closed list leaves the previous setting in place.
  With a rectangle, (2,0,2,1,0,1) matches horizontal scale 200 and its
  halfway transform from identity matches 150. See manual 04, Mod STS.cpp
  4213–4222 and RTS.cpp 334, 581–622, 3036–3053. Libass and pinterf
  have no such branch and matched the unscaled control.
- Mod blend selects a background-dependent operation immediately, even
  in a future transform. Short numeric 02 selects add. The longer 002
  and uppercase ADD fall back to normal. At BGR (64,112,160) over gray
  90, add produced (154,202,250). Black alone hides this distinction.
  See manual 04, Mod STS.h 82–92, RTS.cpp 3716–3735, Rasterizer.cpp 1009
  and OverlayMix.cpp 5–111. Libass ass_parse.c 825 and pinterf RTS.cpp
  1714, 2320–2325 consume b and clear bold for the lendadd suffix.
- Mod stores rndx, rndy and rndz in integer eighths and rnds in an
  integer parsed from hexadecimal. It truncates after interpolation.
  The midpoint from 1 to 1.375 is 1.125. The seed midpoint from 10 to
  13 is decimal 17. A common rnd writes all three axes. Nonpositive
  strengths do not perturb the outline. The tested DLL matched repeated
  seeded samples, without implying portable rand sequences. See manual
  04, Mod STS.h 96–106, STS.cpp 3893–3898 and RTS.cpp 299–305, 3557–3588.
  Libass ass_parse.c 805–811 and pinterf RTS.cpp 1745, 2135, 2623 read
  the r prefix and use the entire suffix as a style name.
- A three-argument pos reserves the first Mod movement slot and sets
  depth from that run onward. An earlier placement suppresses both writes.
  Mod RTS.cpp 3510–3544 stores X where 4234–4388 reads a motion type.
  At 640×360, an7 with pos(160,120,10) followed by pos(320,100) matched
  pos(0,0) plus z10 for 32×24 and 80×40 drawings. The 80×40 samples with
  X of 0, 0.125, 0.25 and 0.375 had no visible pixels. Neither the authored
  point nor (0,0) is a reliable general projection. A reset clears depth
  without releasing placement. AuthoredPosition3D and Lua authored_xyz
  return the original numeric triple even after a later z override. They
  do not supply projected coordinates. See manual 04. Libass ass_parse.c 606–612
  and pinterf RTS.cpp 2592–2598 accept only the two-argument form.
  In four independent Mod 2.5.2.7 CSRI processes the same two-second
  event with an7, bord0, shad0, pos(0,120,0) and a 32×24 drawing gave
  top rows 0, 48, 48 and 0 at 500 ms. The renderer reopened the event
  for each sample. The three-argument branch sets parameters 0 through 3.
  The linear path selected by zero also reads parameter 4. The cause of
  the variation in the binary is unconfirmed. In the [source declaration](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.h)
  Effect has no constructor or default initializer for its parameter array.
  The same event as the first render in four fresh processes gave top rows
  0, 0, 20 and 0. Keep position coverage unresolved even with a timestamp.
  The separate depth write remains static.
- With an7, p1, no border or shadow, pos(160,120,10), z0 and pos(320,100),
  the 32×24 drawing on black covers 768 pixels at 500 ms on both VSFilter
  builds. Mod starts at (0,0), pinterf at (320,100). The libass 0.17.5
  mask contains 80 more nonzero pixels with coverage 1 or 2. The visible
  half-open bounds are [319,353) × [99,125). Preserve the measured bounds
  separately from the source anchor, even for a drawing without a border.
- Mod 2.5.2.7 interpolates xblur and yblur separately, then clamps
  negatives to zero. A bare axis restores that axis immediately. A blur
  write targets both axes from their respective current values. For
  blur4, xblur8 and a halfway transform to blur2 the values are 5 and 3.
  Rasterizer.cpp 717–745 and 814–847 use the maximum strength in both
  directions when both are positive. A zero axis disables that direction.
  The 640×360 controls match blur5, while libass and pinterf ignore the
  axis writes and match blur3. See manual 04, Mod RTS.cpp 2916–2926 and
  3686–3701, libass ass_parse.c 425–435 and pinterf RTS.cpp 1711.
- With only Alt's outline changed from 5 to 11 at 500 ms, `\rnd(Alt)`
  changed libass and pinterf frames alone. Standard readers dispatch the
  reset and use Alt, while Mod owns the random path command. Compare manual
  02 and 04, libass ass_parse.c 805–811 and pinterf RTS.cpp 2620–2625.
  All three changed for `\r(Alt,B,C,D,E,F,G,H,I)` and `\r(Alt` before a
  closing brace. With `\r((Alt))`, changing Alt had no effect. Varying
  each candidate name separately identified `(Alt` on libass and pinterf,
  `(Alt)` on Mod. All three read Alt in `\rMissing(Alt)tail`. Motion
  capture still retains Alt for the legacy nested argument projection.
  An extra dependency can invalidate a snapshot but never
  authorizes rewriting a recovered argument.
- At 500 ms the three builds agreed on 22 numeric style commands. The
  first nonempty parenthesized argument precedes the suffix. An empty
  list uses the suffix. This includes `\fscx80(150)`, `\fsp1(,7,2)` and
  `\blur1(3)`. The same priority selected Alt for `\rMissing(Alt)`,
  `\rAlt()`, `\r(,Alt)`, `\r( , Alt )` and `\r(,Alt,Missing)`. Keep the
  effective style in Motion Track source snapshots even when the first
  slot is empty. A change to Alt must invalidate the snapshot. With only
  Alt defined besides Default, `\rAlt(Missing)` and
  `\r Alt()` restored the event baseline. Do not trim the space after r
  or rename a style through these ambiguous source spellings. See manual
  02 §3, libass ass_parse.c 310–351 and 436–462, pinterf RTS.cpp 2080–2191,
  2454–2481 and 2620–2625. Separate 500 ms samples inside a
  0–1000 ms transform gave 25 degrees for `\frx10(50)`, scale 125 for
  `\fscx80(150)` and shear 0.25 for `\fax0.1(0.5)` on all three builds.
  Each differed from interpolation using the numeric suffix alone.
  For `\b0(1)\i0(1)\fs25(50)` keep the raw strings `0(1)`, `0(1)` and
  `25(50)` in the inventory. Request bold 700, italic and height 50.
  Legacy font adapters must forward bold 1 even when the suffix is 0.
- B03/B04 cover a closed, flat parenthesized border. All three builds
  collect nonempty arguments before appending the command suffix. Thus
  bord8(4) gives 4, bord8() gives 8 and bord() restores the style outline.
  A bare reset inside a transform is immediate. Retain the invalid lexical
  value, source diagnosis and edit guard. See libass ass_parse.c 310–351,
  pinterf RTS.cpp 2080–2180 and 2230, Mod RTS.cpp 2432–2462 and 2546–2547.
- Manual 09 E07 also holds on VSFilterMod 2.5.2.7. With outline 2,
  bord8px, bordabc and bare bord produce 8, 0 and 2 respectively. From
  outline 6, animating to bordabc gives 3 at 500 of 1000 ms. The renderer
  can read a zero destination even when the source has an invalid number.
  Keep the diagnostic and deny scalar editing. See libass ass_parse.c
  477–488, pinterf RTS.cpp 2299 and Mod RTS.cpp 2927.
- Manual 09 E06 distinguishes an empty size from a zero endpoint. With
  event size 40 and current size 60, fs-10, fs0 and fsbad all restore 40
  outside a transform. Halfway through 0–1000 ms each gives 30. Empty fs
  restores 40 immediately. A signed nonnumeric delta (fs+bad) retains 60.
  fs20px yields 20 and fs+2px reaches 66 halfway. Keep the malformed
  spelling and diagnostic. See libass ass_parse.c 465–477, pinterf
  RTS.cpp 2483–2503 and Mod RTS.cpp's fs branch. Only Mod uses wcstol.
- On Mod, fshp and fsvp subtract horizontal and vertical offsets at
  drawing time. The run keeps the authored sign. frs orients glyphs
  independently of frz. Depth uses z and ortho switches projection even
  before an enclosing transform starts. Resetting the run clears all five.
  See manual 04, Mod RTS.cpp 703–735, 1425–1427, 3108–3116, 3173–3187,
  3589–3593 and 3702–3715. On libass and pinterf the two spacing names
  consume the fs prefix and frs consumes fr. A nonnumeric suffix supplies
  a zero destination, so at half progress two successive spacing writes
  take size 60 through 30 to 15. See libass ass_parse.c 465–477, 547–554
  and pinterf RTS.cpp 2447–2453, 2483–2503. Neither applies z or ortho.
- Mod 2.5.2.7 reads the integer prefix of `fs`, `fscx` and `fscy` before
  interpolation. A relative +2.5 at size 40 ends at 48 and passes through
  44 halfway. Its numeric `fsc` extension reads a real value on both axes.
  Starting at 80 and 120 and moving to 160 yields 120 and 140 halfway.
  libass and pinterf instead restore both style scales immediately, even
  at zero progress. An empty scale restores the affected axes immediately
  on all three. See manual 02 and 04, libass 4a05d812 ass_parse.c 436–477,
  pinterf 053d9321 RTS.cpp 2454–2503 and Mod 7a00567e RTS.cpp 3136–3208.
- With event scales 100/100 and Alt 150/125, bare \fsc after 180/160
  restores 100/100 on all three renderers. After a named Alt reset, empty
  \fscx keeps 150/125 on libass but gives 100/125 on pinterf and Mod.
  Empty \fsc gives 150/125 and 100/100 respectively. All three display
  \fscx150junk like 150, which is insufficient for safe replacement.
  See manual 06 and 07, libass ass_parse.c 436–457 and pinterf RTS.cpp
  2454–2475. Similarity may flatten only matching, exact effective axes.
- Nested transforms select the inner time window even if the outer window
  has not started. For an initial size 40 and an inner transition to 80
  over 1000 ms, all three providers give 60 at 500 ms. With an outer
  2000 ms window and a size 120 write after the inner close, libass and
  pinterf give 120 while Mod gives 90. Mod retains the inner clock for
  the following write. Preserve the authored parent separately. See
  manual 04 and 08, libass ass_parse.c 696–728, pinterf RTS.cpp 2647–2676
  and Mod RTS.cpp 3617–3645 at the revisions below.
- At 500 ms a nested 0–1000 ms rectangle transition from right edge 120
  to 200 gives 160 on all three builds. An outer 0–2000 ms clock would
  give 140. A later static rectangle replaces the animated source even
  when the initial canvas size was unavailable to the offline model.
- For Arial at size 80 the lam-alef sequence U+0644 U+0627 matches U+FEFB
  during a karaoke sweep at 499, 1000 and 1500 ms. Inserting U+200C breaks
  the match. Latin ffi does not match U+FB03 in the same probe. Keep the
  authored text intact. These comparisons depend on shaping and installed
  fonts (manual 03 and 08), and do not identify glyph indices.
- Transform timestamp parsing depends on arity. See libass 4a05d812
  ass_parse.c 670–691, pinterf 053d9321 RTS.cpp 2661–2672 and Mod 7a00567e
  RTS.cpp 3631–3639. With three arguments, floating-point conversion of
  999.99999999999999999 rounds to 1000 before truncation. Adding acceleration
  1 selects integer-prefix parsing and gives 999. Preserve the original token.
- For karaoke see manual 03 and 06, libass ass_parse.c 837–868, pinterf
  RTS.cpp 2511–2552 and Mod RTS.cpp 3242–3272 at the same revisions.
  At 50.59 cs the first two switch at 505 ms and Mod at 500 ms. Two
  consecutive 25.09 cs empty syllables advance by 500 ms on all three.
  Convert each duration before accumulation. Resetting style keeps the clock.
  A sampled sweep fraction alone cannot identify the glyph at its boundary.
  For {\k20}A{\kt80\K40}BBBB, all three builds matched \kf40 at 799,
  800, 850, 1000, 1199 and 1200 ms and differed from \k40 at 1000 ms.
  Empty \kf matched \kf100 and differed from \kf0 at 100 and 500 ms.
  Preserve the editor's zero default and the legacy Lua millisecond table.
  Reject oversized signed karaoke prefixes before integer wrapping, even
  for hexadecimal input. Packed colors retain their existing bit patterns.
- For edge blur, compare manual 02 and 04 with [libass](https://github.com/libass/libass/blob/4a05d8127f525943ebf45fdc6497c9e665947f0d/libass/ass_parse.c#L812-L824),
  [pinterf](https://github.com/pinterf/xy-VSFilter/blob/053d9321541f73ffe2fe3900a7e356517fd44c03/src/subtitles/RTS.cpp#L2312-L2318)
  and [Mod](https://github.com/AmusementClub/VSFilterMod/blob/7a00567e4a49b6310691b9a6791646b2a018bfa2/src/subtitles/RTS.cpp#L2939-L2945).
  The 0 to 3 midpoint distinguishes pinterf's fractional result from both
  rounded results. A separate fractional input distinguishes Mod's integer
  parser from libass. Use modest values for frame controls and test the
  libass upper limit in the model without rasterizing expensive blurs.
- Static edits use family rules with separate binary evidence. At 500 ms,
  pinterf 3.2.0.810 uses visible BGR bytes in CSRI_F_BGR_. Ignore only the
  unspecified fourth byte. The controls distinguish X and Y, both S03
  anchors, BGR 12ABEF versus 12ABEE and blur 2 versus 1. Hex letter case
  does not change length. Use editability after bytes to prefer uppercase.
  No output copy gains document publication rights.
- MultiOutput uses a green outline on both runs and a global alpha followed
  by a primary alpha on the second run. At 500 ms libass 0.17.5 (mask and
  colors) and pinterf 3.2.0.810 (visible BGR) distinguish the control without
  the final primary override. All generated exact copies match the handwritten
  reference in this sample. No inference about arbitrary frames, approximate
  blur, Cyberbeing binaries or VSFilterMod follows from this comparison.
- J01 at 500 ms in libass 0.17.5 and pinterf 3.2.0.810 preserves the
  repeated primary color, primary alpha and blur across an empty block.
  Changing primary alpha on the second run distinguishes the control.
  Two consecutive one-second ABC events match a single two-second ABC
  event at 0, 999, 1000, 1001 and 1999 ms in isolation. This does not
  establish collision safety with overlapping dialogue.
- In both binaries, replacing a border transform with its final value agrees
  at 1500 ms and differs at 500 ms. Merging two identical one-second events
  with a 300 ms fade-in loses the restart at 1000 ms. A linear move between
  two held positions agrees at 0 and 1000 ms and differs at 500 ms. See
  output_timed_experiments_disagree_between_samples before using anchor-only
  checks to authorize any time rewrite.
- pinterf 3.2.0.810 consumes HTML comments across ASS blocks. In
  `<!--{\pos(80,80)}-->{\pos(500,300)}ABC` only the second position acts.
  Keeping or moving the position inside the comment loses the anchor.
  `<font outline-level="8">` can also override both ASS border axes.
  Decline static candidates with possible markup for VSFilter, including
  mixed selections. Keep source editing and inspection available.
- A space or tab before a command name is accepted by the three tested
  builds. At 500 ms each matched its unpadded control for `pos`, `move`,
  `org`, `clip`, `fad`, `bord`, `i`, `fs`, `blur` and `t`. The first two
  still occupy the slot ahead of a second position. See ass-format 02,
  libass ass_parse.c 286–300 and pinterf RTS.cpp 2057–2078. Anchor prefix
  arguments at the name rather than counting from the backslash. Preserve
  the skipped bytes and reject automatic edits through a padded transform.
- At 500 ms libass 0.17.5 draws `{\ rAlt}ABC` with Alt's outline of 5,
  matching `{\bord5}ABC` and differing from the event default of 2. The
  same command matched an unpadded Alt reset on libass, pinterf 3.2.0.810
  and Mod 2.5.2.7, including a tab after the backslash or trailing spaces
  and tabs. All three kept the event baseline for `\r Alt` with only Alt
  defined. See manual 02, libass ass_parse.c 805–815 and pinterf RTS.cpp
  2071–2078, 2179 and 2620–2625. At 500 ms renaming Alt to Longer and
  replacing only the three matching name ranges in the UTF-8 fixture
  preserved each frame. Leaving stale references changed all three.
  Keep the original spelling in the syntax tree. The binding and style
  graph recognize these names, but a shared font change still requires
  exact top-level resets throughout the document. The three providers
  also matched `{\fnArial\ rAlt }A{\ r}B` to two ordinary resets and
  distinguished it from Arial on both letters. In the same fixture, a
  preceding bold override stops at either reset. Preserve the leading
  space in the argument of `\r Alt` when tokenizing for font lookup.
- In libass 0.17.5 at 500 ms, `A\\{\blur1.00}B` and `A\\{\blur1}B`
  have different masks. The syntax tree uses backslash parity and sees a
  tag, while the renderer can display its spelling. Reject automatic edits
  at these boundaries before comparing run values or reloading the copy.
- In pinterf 3.2.0.810, `A\{\bord6}BC` still sets the border on C to 6.
  An escaped opening brace can also hide a second blur after a transform.
  Reject such candidates for VSFilter. Both tested binaries resolve
  `\r(Alt)` to Alt (outline 5 in the fixture). The tree can instead look up
  the literal parenthesized name. Exclude parentheses from editable resets.
- At 640×360 and 500 ms, `\fs(cx150)` and `\b(ord10)` matched the fixture's
  baseline size 40 and normal weight on all three builds. Changing them to
  `\fscx150` and `\bord10` changed the frame. Keep a delimiter between a
  numeric command name and its recovered argument before a second prefix lookup.
  A reset name has significant leading whitespace.
- In the same fixture, `\fs2e1`, `\fs(2e1)` and `\fs(,2E+1)note` matched 20
  in libass 0.17.5 and pinterf 3.2.0.810 and 2 in Mod 2.5.2.7. Each build
  distinguished the other value. See manual 02, libass ass_parse.c 465–476
  and pinterf RTS.cpp 2483–2496. Resampling follows the standard targets.
- With a two-second event at 50 and 1850 ms, `\fad(100,200(3))` matched
  `\fad(100,200)` on all three builds. Adding a comma before 4 in
  `\fad(100,200(3,4))` matched no fade instead. The first closing delimiter
  and balanced source span disagree. Keep both nested forms opaque in the
  mutable editor and frame-rate writer. See manual 02 line 13.
- Numeric font arguments stop at the first close. At 500 ms on a 640×360
  Courier New 40 event with normal weight and upright text, all three builds kept
  those values for `\b((1))`, `\i(0(1))` and `\fs(40(25))`. The corresponding
  flat lists `\b(,1)note`, `\i(,1)note` and `\fs(,25)note` produced distinct
  bold, italic and 25 px controls respectively. An inner opening parenthesis
  inside a scalar does not start another lookup. See manual 02 §1,
  libass ass_parse.c 465–476 and pinterf RTS.cpp 2320, 2483 and 2504.
- At 110, 800 and 1810 ms of a two-second event, `\fad (220,,380)note`
  matched `\fad(220,380)` in libass 0.17.5, pinterf 3.2.0.810 and
  Mod 2.5.2.7. The 200/400 control differed during both ramps. Skip
  padding before splitting the list and keep the suffix outside the time
  slots even when an ordinary parameter edit serializes the whole block.
- At 640×360 and 500 ms, changing just one named outline from 5 to 11
  distinguishes `\rMissing((Alt))` and `\r(,(Alt))` from plain `\rAlt`.
  Both forms select `(Alt` in libass 0.17.5 and pinterf 3.2.0.810 and
  `(Alt)` in Mod 2.5.2.7. Geometry preview can also resolve `Alt` when
  it reparses the recovered argument. Keep that dependency for invalidation.
  After `\t(\clip(1,2,3,4)` the standard targets select `Alt` for
  `\rnd(Alt))` and `Alt)` for `\rAlt)`. Mod did not respond to any
  of the seven candidate styles for the first form and chose `Alt` for the second.
  In a separate Alt versus event control, `\rAlt ()`, `\rMissing(,Alt)`
  and `\ rAlt` selected Alt on all three backends. Both `\r ()` and
  `\r Alt` matched the event style. Only the standard pair selected Alt
  for `\rnd(Alt)`. See manual 07, libass ass_parse.c 293–337 and 805,
  and pinterf RTS.cpp 1745 and 2620.
- On libass 0.17.5, `\b0.99999999999999999` matches `\b0`, while binary64
  rounds the argument to 1. Require a literal switch before converting
  either the source or the requested absolute value.
- The [property probes](../tests/support/ass_language_cases.h) need a future
  karaoke syllable for secondary opacity and a visible white shadow for channel
  four on black. A plain static ABC cannot distinguish those controls. Keep
  the probe prefixes out of the editable grammar. At 500 ms, blur from 0 to 8
  over 100–900 ms with acceleration 2 matches static blur 2 and differs from 4
  on libass 0.17.5 and pinterf 3.2.0.810. This samples one instant only.
