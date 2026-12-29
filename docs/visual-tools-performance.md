# Visual-tool preview timing

Use `AEGISUB_PERF_TRACE=video` to collect video timing events. Keep the input
protocol, fixture, executable, renderer, trace selection, and display conditions
constant when comparing runs. A requested mouse interval is not a guarantee of
the operating system's dispatch cadence. The posted-message benchmark does not
hold the operating system's mouse button; foreground native input is a separate
protocol, not an interchangeable result.

## ASS operation benchmark

Use the single-sign drawing reader in `cd12078c3` as the compatibility baseline.
Build the same workload against each revision's GTest libraries with MSVC or
Clang in RelWithDebInfo. Keep instrumentation out of the timed executable.
Warm both executables, alternate their order for seven pairs and retain each
batch's elapsed time per operation. Compare medians within one platform.

Start with `m 10 10 l 90 10 90 90 ` and append 80 copies of
`l 12.5 10 b 30 40 50.25 60 70 80 ` including the trailing spaces. Wrap this
path in `{\clip(PATH)\frz10\pos(200,120)}ABC` on a 640 by 480 script and canvas.
For drag, reset a vector controller with one visible selected line, press at
(90, 10) and release at (100, 20). Require one draft. For sampling, bind once
for libass and evaluate values at 0 through 90 ms in 10 ms steps.

| Operation | Iterations | Trees / binds | Drawing scans | Prefix / whole double reads | Encodes | Allocations / bytes / peak bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Highlight | 1000 | 0 / 0 | 1 | 646 / 0 | 0 | 748 / 106811 / 45430 |
| Filled path | 1000 | 0 / 0 | 1 | 646 / 0 | 0 | 20 / 63827 / 30421 |
| Strict validation | 1000 | 0 / 0 | 0 | 160 / 646 | 0 | 0 / 0 / 0 |
| Reused Spline decode | 1000 | 0 / 0 | 0 | 322 / 809 | 0 | 0 / 0 / 0 |
| Affine preparation | 500 | 1 / 2 | 1 | 1292 / 0 | 0 | 815 / 342000 / 101814 |
| ReadLine | 500 | 1 / 1 | 0 | 163 / 646 | 0 | 43 / 183753 / 101662 |
| 20 line reads | 50 | 20 / 20 | 0 | 3260 / 12920 | 0 | 860 / 3675060 / 101662 |
| Drag | 100 | 1 / 1 | 0 | 482 / 1454 | 3 | 153 / 356564 / 164444 |
| Ten samples | 200 | 0 / 0 | 10 | 6490 / 0 | 0 | 7570 / 1094750 / 45918 |

Counts are per warm operation on Windows. Count ordinary C++ allocations and
requested bytes, with peak live bytes above the starting level. Whole reads
can call the prefix reader. Count both entries separately. Affine preparation
checks two renderer targets. Keep those bindings separate. Drag includes the
initial encoding used to restore the original bytes.

### Reuse checks

Keep setup and sampling separate. For the active preview, project a single
path into an empty Spline. For the selection, query editability on 20 rows
without retaining paths. For a clip write, replace the path with
`(m 1 2 l 3 4 )` and preserve the selected mask's direction. Check the same
operations with no clip, a rectangle, both masks and an incomplete group.

| Warm operation | Windows allocations / bytes / peak | Linux allocations / bytes / peak | Work remaining |
| --- | ---: | ---: | --- |
| Highlight | 24 / 77283 / 42814 | 16 / 65760 / 49280 | 646 prefix reads |
| Affine preparation | 91 / 312472 / 101814 | 69 / 224018 / 79516 | 646 prefix reads, one tree and two target bindings |
| Active preview | 51 / 203271 / 98958 | 38 / 124088 / 76670 | 646 whole reads, including 160 decimal fallbacks |
| Selection | 740 / 3605940 / 98958 | 580 / 2113840 / 76670 | One tree and one binding per row |
| Clip write | 48 / 186889 / 98942 | 40 / 112280 / 76651 | One tree and one binding for direction and slot |
| Drag | 151 / 352485 / 164444 | 111 / 263822 / 142788 | One origin and one candidate encoding |
| Ten samples | 90 / 26640 / 2280 | 40 / 20720 / 2072 | 30 prefix reads, no drawing scans after binding |

An active preview used to read 1454 tokens as numbers. A clip write built and
bound the same source twice. On Linux this write took 69 allocations and
217972 requested bytes with a peak of 76651. Ten samples of a previously bound
row still scanned the path ten times. The binding now checks the path once,
while evaluation continues to own its time-dependent results and diagnostics.

### Paired measurements

The following batch medians and ranges are in microseconds per operation.
Each cell compares the single-sign baseline with the optimized build on the
same machine. Variations of a few percent overlap the observed batch ranges.
The drag measures controller reset, press, release and draft creation. The
sample batch excludes initial binding. The selection row keeps the original
20 full line reads in both builds to isolate any cost to other consumers.

| Operation | Windows MSVC median (range) | Linux Clang median (range) |
| --- | --- | --- |
| Highlight | 46.33 (44.81–48.06) → 19.58 (18.33–25.22) | 15.72 (15.01–15.88) → 7.94 (7.86–8.39) |
| Filled path | 17.31 (16.47–20.62) → 18.15 (17.42–20.22) | 10.23 (9.97–10.40) → 10.06 (9.85–10.24) |
| Strict validation | 8.76 (8.66–10.37) → 9.18 (8.63–10.03) | 4.20 (4.08–4.39) → 4.33 (4.19–4.65) |
| Spline decode | 9.96 (9.83–10.55) → 7.60 (7.35–8.48) | 4.38 (4.35–4.68) → 3.75 (3.59–3.84) |
| Spline encode | 149.21 (141.50–162.56) → 5.05 (4.54–6.63) | 37.56 (36.90–47.65) → 1.89 (1.85–2.21) |
| Affine preparation | 77.74 (73.03–82.51) → 43.60 (41.92–54.15) | 37.17 (36.30–38.45) → 26.16 (24.58–33.42) |
| 20 line reads | 515.30 (481.86–567.61) → 520.44 (510.55–640.27) | 315.41 (312.70–324.25) → 330.49 (315.13–432.69) |
| Drag | 532.41 (520.96–601.83) → 77.23 (73.59–107.38) | 164.57 (157.76–173.93) → 61.31 (58.39–62.06) |
| Ten samples | 473.97 (452.75–499.09) → 9.62 (9.38–10.81) | 165.76 (161.04–199.58) → 2.16 (2.14–2.87) |

In separate adjacent-revision pairs, projecting the active path during
validation reduced the median from 50.09 to 37.93 µs on Windows and from
21.32 to 17.82 µs on Linux. Resolving direction during the clip write reduced
it from 50.49 to 26.98 µs and from 36.90 to 18.32 µs respectively.

### Handle reads and clip admission

Compare against the completed analysis-reuse revision `b0700394a` using the same
long drawing and build settings above. Alternate order across 14 pairs. For
handles, query position, motion and origin separately with three full reads
on the baseline and one placement read on the new build. Use a null style
and 2,000 iterations per input. Check the X position and the presence of motion
and origin. Use `Hello`, `{\move(10,20,30,40,10,100)\org(0,10)\frz30}A` and the
long drawing. This measures data extraction, excluding control creation,
style lookup and paint.

For vector admission, compare the editable flag of the preview with the
selection predicate. Check 2,000 rows per batch in groups of 1, 20 or 100.
Start each group with the long drawing, then cycle through plain text,
`{\iclip(1,2,3,4)}X` and `{\clip(2,m 0 0 l 1 1)}X` before repeating the four
inputs. A group of one only measures the long drawing. Count allocations
separately from elapsed time.

| Operation | Windows µs before → after | Linux µs before → after | Windows / Linux slower pairs |
| --- | ---: | ---: | ---: |
| Plain placement | 0.115 → 0.017 | 0.045 → 0.009 | 0 / 0 |
| Motion and origin | 14.82 → 0.60 | 3.30 → 0.15 | 0 / 0 |
| Long path placement | 151.15 → 0.30 | 65.27 → 0.09 | 0 / 0 |
| One long vector check | 42.61 → 42.39 | 17.60 → 15.01 | 6 / 0 |
| 20 mixed checks | 226.82 → 165.70 | 78.20 → 73.07 | 0 / 1 |
| 100 mixed checks | 1134.17 → 854.60 | 396.13 → 375.76 | 0 / 5 |
| Strict validation | 14.19 → 10.89 | 4.34 → 3.23 | 2 / 0 |
| Full line read | 33.62 → 34.11 | 17.31 → 15.57 | 7 / 1 |
| 20 full line reads | 661.24 → 677.00 | 335.80 → 319.08 | 7 / 5 |

Admission reuses the last rectangle's integral edges and the first path's
scale. Every relevant mask still contributes to the exactness check. Both
the parsed number and its float projection must fit after truncation toward
zero. The accepted interval is open at `INT_MIN - 1.0` and `INT_MAX + 1.0`.

The placement query reads neither pose nor clip coordinates. For the long
path it made two allocations (48 bytes) on each platform, down from 129 on
Windows and 96 on Linux. Checking 100 mixed rows saved 50 allocations on
each platform with no change in peak bytes.

The table gives batch medians. Median paired changes for 20 full reads
were −1.2% on Windows and −8.2% on Linux. Windows had seven slower pairs,
so the small difference in batch medians has no consistent direction.
For standalone strict validation the paired changes were −21.4% and −25.3%.

A separate eight-pair comparison in the final executable alternated full
and narrow queries. Reading the transform on the long row reduced median
time by 32% on Windows and 23% on Linux. Rectangle admission took 11% and
32% less time than constructing a vector preview. Checking one long vector
without its preview took 3% and 5% more time respectively. Both paths still
validate every coordinate. The cross-build improvement on Linux includes
the faster validation shared by both paths.

### Transient parsing and parameter binding

Use `0b0a9f4f5` as the baseline. For each of 14 rounds, run the baseline,
the tree change alone and the combined build, rotating the starting build
and reversing the order on alternate rounds. Check operation checksums
for every round. Collect allocation counts in separate runs.

Use the same long path as above. Compare the mixed selections separately
in 14 alternating baseline and combined pairs. For the tree-only
measurement, count blocks and tags after parsing. Keep a separate full parse
that also observes the leaf count. For binding alone, reuse a complete tree
and bind for libass. The rectangle, motion and nested fixtures are
`{\iclip(1,2,3,4)}X`, `{\move(10,20,30,40,10,100)\org(0,10)\frz30}A` and
`{\an5\pos(20,30)\t(0,100,\frz80\fscx90)\bord2\clip(2,m 0 0 l 3 4)}X`.
The sampling controls include complete snapshot construction, initial
binding and 1, 10 or 100 evaluations spaced 10 ms apart.

Times in µs are medians for baseline → tree change → both changes. Mixed
selections compare only baseline → both. Each change column gives the
percentage change between endpoint medians, the median of the 14 paired
percentage changes and the number of slower pairs. Negative means faster.

| Operation | Windows µs | Windows change | Linux µs | Linux change |
| --- | ---: | ---: | ---: | ---: |
| Long transient tree | 62.453 → 9.677 → 9.149 | -85.4% / -85.3% / 0 | 11.199 → 4.222 → 4.293 | -61.7% / -61.8% / 1 |
| Long vector admission | 57.605 → 24.953 → 24.142 | -58.1% / -63.4% / 0 | 17.521 → 10.892 → 10.246 | -41.5% / -39.7% / 0 |
| Rectangle admission | 1.932 → 1.515 → 1.139 | -41.0% / -40.6% / 0 | 0.384 → 0.261 → 0.238 | -38.0% / -32.7% / 3 |
| Short vector admission | 1.858 → 1.276 → 1.082 | -41.8% / -43.1% / 0 | 0.355 → 0.253 → 0.241 | -32.1% / -33.2% / 0 |
| Nested admission | 5.670 → 4.460 → 3.882 | -31.5% / -33.8% / 0 | 1.637 → 1.261 → 1.152 | -29.6% / -23.9% / 1 |
| Affine preparation | 84.137 → 72.686 → 71.063 | -15.5% / -7.4% / 3 | 30.328 → 24.071 → 23.191 | -23.5% / -23.4% / 1 |
| Rectangle binding | 0.710 → 0.736 → 0.362 | -49.0% / -46.9% / 0 | 0.081 → 0.078 → 0.051 | -36.7% / -39.6% / 3 |
| Motion binding | 1.384 → 1.460 → 0.670 | -51.6% / -52.9% / 0 | 0.201 → 0.178 → 0.125 | -37.5% / -35.6% / 1 |
| Short vector binding | 0.460 → 0.430 → 0.261 | -43.2% / -42.0% / 0 | 0.088 → 0.077 → 0.056 | -36.9% / -34.8% / 1 |
| Long vector binding | 1.040 → 1.077 → 0.765 | -26.4% / -26.2% / 3 | 0.865 → 1.011 → 0.636 | -26.5% / -20.5% / 1 |
| Nested binding | 1.843 → 1.888 → 1.155 | -37.3% / -38.3% / 0 | 0.541 → 0.323 → 0.231 | -57.3% / -38.5% / 1 |
| One long check | 52.018 → 25.499 | -51.0% / -47.6% / 0 | 15.184 → 7.309 | -51.9% / -52.2% / 0 |
| 20 mixed checks | 210.375 → 155.848 | -25.9% / -27.5% / 0 | 76.452 → 38.950 | -49.1% / -49.8% / 0 |
| 100 mixed checks | 982.202 → 757.768 | -22.9% / -22.6% / 1 | 377.080 → 189.069 | -49.9% / -48.2% / 0 |
| Complete tree | 36.718 → 60.076 → 57.747 | 57.3% / 50.6% / 12 | 11.293 → 10.899 → 11.093 | -1.8% / 0.8% / 7 |
| 1 evaluation | 95.659 → 96.474 → 97.888 | 2.3% / 0.8% / 7 | 27.826 → 26.291 → 24.446 | -12.1% / 3.6% / 9 |
| 10 evaluations | 121.594 → 110.114 → 115.928 | -4.7% / -5.2% / 4 | 29.364 → 30.234 → 28.430 | -3.2% / -6.1% / 3 |
| 100 evaluations | 203.643 → 233.781 → 227.426 | 11.7% / 13.2% / 11 | 51.543 → 53.411 → 54.058 | 4.9% / 0.1% / 7 |

The transient tree skips leaf collection. The default tree still collects
leaves. The largest consistent binding gain on Windows came from motion
tags. On Linux, the nested case had the largest change between medians,
but some of that difference already appeared before the binder change.

The Windows control results depend on the workload. Even the baseline
parsed the same long row in 62.453 µs earlier in the run and 36.718 µs
later, observing different counts. In the combined build the earlier
operations also skip most leaf allocations. The cause of the later
slowdown remains unresolved.

To isolate these controls, rebuild the parser, scanner, binder and evaluator
with MSVC /O2 /Ob1 for each revision. Run one control per process for 14
alternating pairs, with 1,800 complete parses or 400 snapshot and evaluation
cycles per process. Complete parsing went from 31.149 to 34.160 µs (+9.7%,
paired +8.8%, 11 slower). At 100 evaluations the change was 195.630 to
197.192 µs (+0.8%, paired +0.5%, 8 slower). A second 14-round comparison
including a variant that moved the mode check out of the argument loop
showed +1.1% and −6.1% for the combined build against baseline. The variant
added 0.2% and 4.5% against the combined build, so it was discarded.
These controls do not establish a speedup for complete snapshots.

Allocation columns give calls to operator new, cumulative requested bytes
and peak additional live bytes during the operation.

| Operation | Windows allocations / bytes / peak before → after | Linux allocations / bytes / peak before → after |
| --- | --- | --- |
| Long transient tree | 29 / 177161 / 98958 → 9 / 4088 / 3816 | 21 / 102566 / 76670 → 9 / 4286 / 4014 |
| Long vector admission | 36 / 177625 / 98958 → 12 / 4472 / 3816 | 28 / 103030 / 76670 → 12 / 4670 / 4014 |
| Affine preparation | 91 / 312472 / 101814 → 63 / 139239 / 59629 | 69 / 224018 / 79516 → 49 / 125578 / 75132 |
| Rectangle binding | 9 / 432 / 288 → 2 / 176 / 176 | 7 / 336 / 272 → 2 / 176 / 176 |
| Motion binding | 15 / 944 / 592 → 3 / 464 / 464 | 13 / 912 / 656 → 3 / 464 / 464 |
| Nested binding | 15 / 1168 / 944 → 4 / 896 / 896 | 15 / 1200 / 976 → 4 / 896 / 896 |

The default tree retains all 1,633 leaves for the long row and has the same
allocation counts as before. Omitting the partition alone reduced long vector
admission to 16 allocations on each platform. Emitting bound spans directly
removed four more. The authored slot count is a bounded capacity hint only.
The target reader still consumes the entire argument region it recognizes.

## Live Boolean drag on Windows

The December 2026 drawing workbench review closed with the **60 fps target
unmet**. New content intervals exceeded the 16.67 ms frame budget. The
foreground OpenGL runs on AMD Radeon Graphics used a Windows x64
RelWithDebInfo build without diagnostic instrumentation or concurrent
compilation. Each direction of the [star and disk drag](../tests/gui-automation/visual-tool-input-contracts.md#L61)
lasted two seconds. Input was delivered by timed window messages. These
intervals exclude monitor scanout.

| Input cadence | Outward P95 / P99 (ms) | Return P95 / P99 (ms) | Submitted / presented versions |
| --- | ---: | ---: | ---: |
| 60 Hz | 18.50 / 19.18 | 18.41 / 21.62 | 240 / 240 |
| 120 Hz | 16.75 / 16.88 | 16.76 / 16.81 | 479 / 249 |

All eight final versions across foreground and private desktop runs matched.
The longest foreground interval was 23.96 ms. Keep private desktop results
separate. Earlier runs that left Pen selected added a node and cannot measure
operand dragging. Verify Drag and all 13 disk handles before comparing builds.
Record completed renders separately from newly presented content, including
coalesced updates and release latency. Repeat on the same adapter with both
OpenGL and native D3D11 before attributing changes to the renderer.

Real cross-monitor DPI changes remain unverified. Keep the ASSDraw command
and package until the replacement passes its performance and display checks.

## Correlating the preview pipeline

`video_preview_pipeline` records numeric metadata, never subtitle text:

- `provider_version`, `content_version`, `request_version`: the existing packet
  delivery version. Forward playback requests share a version. Include the
  frame number when matching packets within that version.
- `delivery_class`: 0 = EveryFrame, 1 = VisualSubtitleIntermediate,
  2 = VisualSubtitleFinal. Submit events describe the incoming update options;
  worker and packet events describe the effective class after pending updates
  have been merged.
- `interaction_id`: existing visual interaction identifier. It is diagnostic
  context, **not** an alternative to the strict content/request validity checks.
- `frame`: -1 if the submitter does not have a pending frame context. A subtitle
  submission can reuse the worker's current frame without a new frame request.
- `duration_ms`: present on completed worker render events; measures the existing
  `ProcRenderPacket` scope, not all worker work or input-to-display latency.

Typical stages are:

| Stage | Meaning |
| --- | --- |
| `submit_load`, `submit_update` | Subtitle snapshot merged into pending work; version and timestamp captured under the pending mutex |
| `worker_take` | Worker took the latest pending snapshot |
| `worker_skip_no_frame`, `worker_skip_no_change`, `worker_skip_stale` | Worker did not enter the renderer; the stage states why |
| `worker_render_begin` | Entering the render path, before the trace call and render duration timer |
| `worker_render_deliver`, `worker_render_drop` | Render completed; passed or failed the worker validity gate |
| `host_enqueue`, `host_replace`, `host_dequeue` | Main-thread delivery scheduling; replacement identifies the displaced packet |
| `host_drop_old_interaction`, `host_drop_closed` | Delivery rejected by visual batch ordering/final rules |
| `gui_receive`, `gui_accept`, `gui_stale` | Main preview callback entered and applied its existing validity gate |
| `display_receive`, `display_replace` | Canvas received a packet or replaced an older pending packet |
| `display_upload_begin`, `display_upload_end` | Packet upload and display-state update boundaries |
| `display_present`, `display_swap_failed` | Swap succeeded or failed for a newly uploaded packet, before presentation listeners |

The trace also distinguishes current/stale video and subtitle errors on the
worker. `worker_render_deliver` does **not** mean GUI acceptance or presentation.
An enqueue can be written after a dequeue by another thread: timestamps are
captured at the relevant boundary, and trace writes occur outside business
mutexes. Sort by `t_monotonic_ns` before matching events.
For renderer cost, use `duration_ms`; a begin-to-end stage span can also contain
trace-lock/write overhead.

Not every submission reaches every stage. Pending work, host batches, and the
canvas can coalesce updates. Seeks and lifecycle operations also invalidate work.
An absent final stage is not automatically a renderer failure. These events do
not assign a new revision to each mouse motion or undo commit, so they must not
be described as per-motion input-to-photon measurements.

## Normal playback timer and presentation

`video_playback_timer_tick` records callback entry as `t_monotonic_ns`. Within an
arm, `nominal_first_due_ns` and `interval_ms` define the requested repeating
cadence. Native timer deadlines and the number of coalesced messages are
unavailable. The `clock` phase records the audio or steady-clock authority, its
position in milliseconds, and the frame selected by the timecodes.
`start_pending` and `audio_ended` identify callbacks without a clock selection.
When a callback requests a frame, `requested_frame` records the frame after
end-of-range clamping.

Join `submit_request.playback_callback_ns` in the pipeline payload to the
callback's `t_monotonic_ns`. The submit event captures the queued playback
request version. Follow the provider and request versions with the frame number
if a concurrent subtitle update changes the content version before the worker
takes the request. From the worker onward, match the full delivery tuple
and frame number. A submission with no matching worker take in a complete
trace can indicate that a new request or a cancellation displaced it before
it started.

`display_swap_buffers` and `display_dxgi_present_call` carry the displayed
packet's version, call entry timestamp and wall time to return, including
waits. Failures use `display_swap_buffers_error` and `display_dxgi_present_error`.
Redraws can repeat a packet's version, so use `display_present` to count new
packets. GPU completion and desktop appearance require separate observations.

On Windows, `display_dxgi_present_call` covers the entire OpenGL presenter.
To localize a long call, time WGL interop lock, framebuffer blit, unlock,
back-buffer acquisition, D3D11 copy submission and swap-chain `Present`
separately. Also measure the gap from the previous return to the next entry.
Compare the same input cadence and sync interval. With interval zero, several
successful calls can occur within one refresh. A shorter return interval alone
cannot establish a higher displayed frame rate.

## Pacing and input markers

Existing `video_ui_duration` entries include:

- `visual_tool.input.down`, `.motion`, `.up`: GUI input-handler arrival;
  `detail_a` is the event's left-button state and `detail_b` says whether a visual
  interaction was already active. Ordinary hover is not recorded by these input
  markers; feedback-request scopes below distinguish hover and leave requests.
- `video_controller.subtitle_update.request.commit` and `.request.frame`:
  `detail_a` says whether the subtitle deadline admitted the request.
- `visual_tool.interaction_render.request`: admission by the feedback deadline.
- `*.timer_arm`: `detail_a` is the remaining one-shot delay rounded up to
  milliseconds (at least 1). The timer is armed at the original steady-clock
  deadline, without this diagnostic rounding.
- `*.timer_fire`: `detail_a` is deadline admission, `detail_b` says whether a
  pending deadline existed before the decision.
- `*.timer_lateness`: `duration_ms` is **signed deadline lateness**, not callback
  execution duration. Negative values mean an early callback. The deadline and
  decision use the same sampled `now`.
- `video_display.scheduled_render`: a queued render request is about to execute.
  Paint scopes and the existing interaction render reason remain available.
- On Windows, `video_display.context_pre_current`: `detail_a` says whether the
  thread's HGLRC already matched this display, and `detail_b` says whether its HDC
  matched. Both identities are sampled before activation; the event is emitted
  after the corresponding `context_activate` scope to avoid trace writes between
  the sample and the native bind. No native handle values are recorded. A slow
  activation alone does not prove that it was redundant or identify driver waits.
  The activation scope reports whether the target binding is ready; success does
  not imply a native bind was issued when the existing binding could be reused.

On Windows, video display activation reuses the binding only if live native
queries match both the display's HGLRC and its HDC. A valid context object alone,
or a remembered successful bind, is not sufficient: audio drawing, another
window, or detach/re-dock can change the current binding. Mismatches still use
the ordinary activation and failure path. Resource destruction and context-owned
texture retirement retain their existing ownership rules. Compare complete
presentation and final-packet latency, not just activation duration, when
evaluating this path: eliminating a bind must not merely move a wait elsewhere.

The active-interaction subtitle and feedback gates share a 17 ms budget. This
allows more fresh subtitle pictures than the former 33 ms submission gate,
without producing at a faster nominal rate than the display gate. The budget
is a conservative approximately-60-Hz cap, not refresh synchronization or a
guarantee that each picture appears within 17 ms. More frequent subtitle
updates perform more renderer work; latest-wins coalescing remains necessary
under load. Final submission bypasses these gates, and its separate bounded
release-feedback window remains 16 ms. Each one-shot `UiDeadlineTimer` waits
off-thread and posts the callback to the GUI
dispatcher only once the steady-clock deadline has arrived. It remains running
while that callback is queued. Restart, Stop, and destruction invalidate queued
callbacks by generation; an old callback cannot consume a newer arm. All
subtitle, renderer, and display work still runs on its existing threads.

On Windows, these two timers prefer a high-resolution waitable timer, fall back
to an ordinary waitable timer when unavailable, and use a condition-variable
deadline wait if native creation or waiting fails. They do not use `SetTimer`,
its 10 ms minimum timeout parameter, or low-priority `WM_TIMER` delivery. This
also avoids a stopped wx native timer ID being reused while its old message is
still queued. No global timer-resolution request, polling loop, or busy wait is
used. Playback, audio, idle prefetch, and keyboard-nudge undo timers are unchanged.

This removes a wakeup limitation, not Windows scheduling latency: a busy GUI
thread, graphics driver, or renderer can still delay presentation, and fallback
timers can have lower precision. Neither gate guarantees frame rate or maximum
latency. The strict pacer admission and packet validity checks remain in place.

## Render-request provenance

The video profile can distinguish requests, queued callbacks and request
consumption without changing their scheduling. The following
`video_ui_duration` phases use `detail_a` and `detail_b`:

| Phase | `detail_a` | `detail_b` |
| --- | --- | --- |
| `video_display.render_request` | Request sequence | Request kind |
| `video_display.render_queue` | Queue sequence | Request sequence at enqueue |
| `video_display.render_callback` | Captured queue sequence | Current request sequence |
| `video_display.render_dispatch.*` | Current request sequence | State flags |
| `video_display.render_consume` | Current request sequence | State flags |

Request kinds are 1: `Render`, 2: `RenderNow`, 3: deferred subtitle packet,
4: render reentry, 5: frame-dependent overlay follow-up, 6: idle promotion
of feedback, 7: paused pure tool feedback, and 8: release-window feedback.
Kinds 1 through 6 record `render_requested = true` writes; kinds 7 and 8 mark
only tool feedback dirty. Neither guarantees a new queue entry or presentation.
The dispatch suffix is
`backend_change`, `packet`, `now`, `paint`, `idle`, or `scheduled`.

State flags are bitwise: 1 playing, 2 tool interacting, 4 pending packet,
8 packet deferred for interaction, 16 render in progress, 32 render requested,
64 tool feedback dirty, and 128 render scheduled. `render_consume` is immediately
before the existing request clear, after the existing in-progress/scheduled
assignments. A reentrant return does not consume requests. Consumption does not
imply a successful upload or Swap; retain the packet and render-result checks.

The request and queue sequences are trace-only, display-local positive integers.
They wrap to 1 after `INT_MAX`; reject exact attribution across a wrap, missing
events, or indistinguishable displays rather than guessing. These records do not
carry a display identity: exact reconstruction is limited to a verified
single-display run. An older queued callback can consume newer requests. Keep
all requests since the last consume boundary rather than a single last cause.

Three synchronous wrappers record a zero-duration `.begin` event and a duration
scope with the same base phase as its end event:

- `visual_tool.feedback_request`: `detail_a` is mouse flags (down 1, double-click
  2, up 4, moving 8, dragging 16, leaving 32, entering 64, left held 128).
  `detail_b` is interaction flags (active on entry 1, currently holding 2,
  currently dragging 4).
- `video_display.tool_feedback_request`: `detail_a` is playing and `detail_b`
  is interacting. During playback it can only mark feedback dirty, with no
  immediate render request.
- `video_display.subtitle_commit_render_request`: `detail_a` is commit type,
  `detail_b` is 0 (not interacting). It covers the branch that requests a repaint,
  including a holding tool's local release commit before pacing ends. The latter
  is pure tool feedback; other commits retain their ordinary repaint route.

Use the explicit begin/end nesting on the GUI thread to attribute requests.
Duration is sampled before the end event is emitted, so `event timestamp minus
duration` is only an approximate start, not an exact scope boundary. Unwrapped
`Render` requests remain generic/unknown; proximity to mouse-up is not proof of
a hover, commit or release origin. Active interaction-render reasons and the
`scheduled_render` marker retain their meanings. Pre-merge reference builds use
interaction-render reason 2 for the unconditional release redraw; the bounded
release path instead emits the release-feedback events below.

These observers themselves do not make scheduling decisions or insert GL
synchronization. Compare complete Final delivery and necessary repaint behavior,
not only individual GL-call durations.

## Bounded release feedback

A normal paused release with a submitted Final opens one fixed 16 ms merge
window for pure tool feedback. The Final is still submitted immediately, and
incoming packets retain the existing validity and presentation paths. Release
and subsequent hover/leave feedback can share that packet's render rather than
forcing an old-scene swap just before it. This is a new interval measured from
the release handoff, not the remaining active-drag pacing deadline. GUI/driver
stalls can delay execution beyond it; it is not a hard input-to-photon bound.

Both queued and idle dispatch check the same pure-feedback eligibility. Ordinary
repaint requests, paint/expose, packets and geometry changes bypass this gate.
No-Final clicks keep immediate feedback. A holding tool's final local commit is
classified as feedback only while its own commit scope and pacing session are
still active; external subtitle edits are not reclassified.

The queued feedback intent is consumed on a render attempt, preventing failed
renders from creating an idle retry loop. Separately, a successful Swap satisfies
the window's current feedback need. Only a newly presented matching Final,
deadline expiry or semantic invalidation ends the window; an ordinary successful
paint does not allow the next hover to bypass it. Repeated feedback never extends
the deadline. At expiry the window ends before at most one fallback redraw if
feedback still needs a successful presentation, including after a failed attempt.

The display lazily owns a `UiDeadlineTimer` for this one-shot fallback. New
interactions, cancellation/capture loss, seeks, geometry/tool/provider/backend
changes, playback and unload invalidate the release window. Timer cancellation
does not discard ordinary repaint requests. No extra redraw loop, busy wait,
global timer-resolution setting or new packet acceptance rule is introduced.

The `video_display.release_feedback.*` events distinguish `arm` (`detail_a` is
the interval in ms), `immediate` (no merge window), `presented` (`detail_a` is 1
only when the matching new Final closes the window), `deadline` (`detail_a` says
whether a fallback attempt is needed), and `cancel`. An ordinary successful
presentation reports `presented` with 0 and leaves the deadline fixed. These are
diagnostics, not substitutes for the exact Final packet chain.

## Reported presentation configuration

When video tracing is enabled, the first successful activation of each video
context emits two configuration observations. Unloading the context resets this
observation; it is not repeated per upload or automatically refreshed when the
window moves between monitors. Neither observation changes presentation policy.

- `video_display.swap_interval.reported`: `detail_a` is 0 on non-WGL platforms,
  1 when the WGL extension list is unavailable, 2 when `WGL_EXT_swap_control` is
  absent, or 3 when its getter is unavailable. These unknown states omit
  `detail_b`; they do not mean interval 0. Status 4 reports a nonnegative interval
  directly in `detail_b`. Status 5 encodes a negative interval as
  `-(interval + 1)`, so decode it as `-1 - detail_b`; this preserves adaptive -1
  despite the trace API omitting negative detail fields.
- `video_display.nominal_refresh_hz`: `detail_a` is 0 when no valid display is
  available, 1 when its refresh is unknown, or 2 when `detail_b` contains a
  positive nominal refresh rate in Hz.

The swap interval is the driver's reported value for the current drawable,
not proof of effective vsync, GPU queue depth, compositor behavior, or driver
overrides. The nominal integer refresh is not an exact refresh period or a VRR
measurement. No swap-interval setter, extra context activation, GL error query,
flush, fence, or swap is issued by these observers. Compare their payloads as
part of the environment, rather than treating mere event presence as a match.

## Observation overhead

Video-only tracing retains explicit lifecycle memory snapshots, including the
first presented frame, but does not request periodic worker memory collection.
Use `video,memory` to include that collection. The memory and audio profiles keep
their existing periodic sampling behavior. Memory collection can synchronously
wait for the worker, so exclude startup/lifecycle activity and do not mix trace
profiles in a timing comparison.

The session queues a batch at 64 events, 64 KiB, or 250 ms since the last
batch submission (checked on append). A slow video scope alone does not force
a flush. One background writer writes and flushes batches in submission order.
The queue holds up to 16 batches including the one being written. When full,
producers wait for space while holding the session mutex. An immediate event
waits for its batch and all earlier batches. Normal shutdown drains the queue
before closing the file and publishing the summary.

A failed batch may leave a partial record. The writer stops without replaying
it and the summary counts only fully flushed batches. Check `trace.output_failed`
and compare `trace.entries.written` with `trace.entries`. Abrupt termination can
lose queued data. Retain trace-off checks because serialization, contention,
queue saturation and immediate events can still affect timings.

Neither these diagnostics nor matching interaction identifiers relax stale
packet rejection, final-update ordering, seek isolation, or provider lifetime
checks. Those protections must remain independently tested when changing preview
scheduling.
