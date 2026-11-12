#:property TargetFramework=net10.0-windows
#:property UseWPF=true
#:property ImplicitUsings=enable
#:property Nullable=enable
#:property PublishAot=false
#:project driver/Aegisub.GuiAutomation.Driver.csproj

using System.Diagnostics;
using System.IO;
using System.Text;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Windows.Automation;
using Aegisub.GuiAutomation.Driver;

if (args.Length is < 2 or > 3) throw new ArgumentException("Expected executable, empty artifacts directory and optional case name");
var executable = Path.GetFullPath(args[0]);
var artifacts = Path.GetFullPath(args[1]);
if (Directory.Exists(artifacts) && Directory.EnumerateFileSystemEntries(artifacts).Any())
    throw new ArgumentException("Artifacts directory must be empty");
Directory.CreateDirectory(artifacts);
var results = new List<object>();
var failed = false;
var cases = new[] { "motion-apply-skia-audio", "motion-apply-early-stc", "motion-apply-early", "motion-apply-selection", "motion-apply-early-karaoke", "motion-apply-selection-karaoke", "motion-apply-early-grid", "motion-apply-selection-grid", "motion-apply-file-rebind", "motion-apply-style-rebind", "motion-apply-active-drag-up", "motion-apply-active-drag-capture-loss", "motion-apply-active-clip-up", "motion-apply-active-clip-capture-loss" };
if (args.Length == 3 && !cases.Contains(args[2], StringComparer.Ordinal)) throw new ArgumentException("Unknown case name");
foreach (var kind in cases.Where(kind => args.Length != 3 || kind == args[2]))
{
    var skiaAudio = kind == "motion-apply-skia-audio";
    var useStc = kind == "motion-apply-early-stc";
    var activeVisual = kind.StartsWith("motion-apply-active-", StringComparison.Ordinal);
    var fileRebind = kind == "motion-apply-file-rebind";
    var styleRebind = kind == "motion-apply-style-rebind";
    var faultKind = fileRebind || styleRebind || useStc ? "motion-apply-early" : kind;
    var directory = Path.Combine(artifacts, kind);
    var profile = Path.Combine(directory, "profile");
    var host = Path.Combine(directory, "host");
    Directory.CreateDirectory(Path.Combine(profile, "user"));
    Directory.CreateDirectory(host);
    File.WriteAllText(Path.Combine(profile, "user", "config.json"), """
        {"App":{"Language":"en_US","Auto":{"Check For Updates":false,"Load Linked Files":1}},"Subtitle":{"Use STC":false},"Video":{"Open Audio":false,"Renderer":{"Backend":"opengl"}}}
        """);
    if (skiaAudio) {
        var config = Path.Combine(profile, "user", "config.json");
        File.WriteAllText(config, File.ReadAllText(config).Replace("\"Subtitle\":", "\"Audio\":{\"Auto\":{\"Commit\":false,\"Scroll\":false},\"Next Line on Commit\":false},\"Subtitle\":", StringComparison.Ordinal));
    }
    if (useStc)
    {
        var config = Path.Combine(profile, "user", "config.json");
        File.WriteAllText(config, File.ReadAllText(config).Replace("\"Use STC\":false", "\"Use STC\":true", StringComparison.Ordinal));
    }
    var fixture = Path.Combine(directory, "scenario.ass");
    File.WriteAllText(fixture, """
        [Script Info]
        ScriptType: v4.00+
        PlayResX: 640
        PlayResY: 480
        [Aegisub Project Garbage]
        Video File: ?dummy:10.000000:20:640:480:0:0:0:
        Audio File: dummy-audio:silence?sr=44100&bd=16&ch=1&ln=88200
        [V4+ Styles]
        Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
        Style: Default,Arial,30,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1
        Style: Emphasis,Arial,30,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1
        [Events]
        Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
        Dialogue: 0,0:00:00.00,0:00:01.95,Default,,0,0,0,,{\pos(320,360)}Borrowed target
        Dialogue: 0,0:00:00.00,0:00:01.95,Default,,0,0,0,,Sentinel
        """);
    if (activeVisual)
        File.WriteAllText(fixture, File.ReadAllText(fixture).Replace(@"{\pos(320,360)}", @"{\pos(320,360)\clip(120,120,520,400)}", StringComparison.Ordinal));
    if (fileRebind)
        File.WriteAllText(Path.Combine(host, "rebind.ass"), File.ReadAllText(fixture)
            .Replace("Style: Default,", "Style: RebindOnly,", StringComparison.Ordinal)
            .Replace("Style: Emphasis,", "Style: RebindAlternate,", StringComparison.Ordinal)
            .Replace(",Default,,0,0,0,,", ",RebindOnly,LoadedActor,0,0,0,LoadedEffect,", StringComparison.Ordinal));
    var start = new ProcessStartInfo(executable) { UseShellExecute = false };
    foreach (var arg in new[] { "--gui-test", "host", "--profile-dir", profile, "--artifacts", host, "--open", fixture })
        start.ArgumentList.Add(arg);
    start.Environment["AEGISUB_GUI_TEST_WX_ASSERTIONS"] = "1";
    start.Environment["AEGISUB_ENABLE_SKIA_AUDIO_DISPLAY"] = skiaAudio ? "1" : "0";
    start.Environment["AEGISUB_SKIA_AUDIO_FAILURE_INJECTION"] = "none";
    using var app = Process.Start(start) ?? throw new InvalidOperationException("Could not start native host");
    using var supervisor = new Timer(_ => { try { File.WriteAllText(Path.Combine(directory, "supervisor-timeout.json"), JsonSerializer.Serialize(new { kind, timeoutSeconds = 60 })); if (!app.HasExited) app.Kill(true); } finally { Environment.Exit(124); } }, null, TimeSpan.FromSeconds(60), Timeout.InfiniteTimeSpan);
    try
    {
        AutomationProtocol.WaitForReadyArtifact(Path.Combine(host, "ready.json"), app, TimeSpan.FromSeconds(25));
        var main = UiaDriver.WaitForMainWindow(app, TimeSpan.FromSeconds(15));
        var hwnd = new nint(main.Current.NativeWindowHandle);
        var canvas = Native.Children(hwnd).FirstOrDefault(child => Native.ClassName(child) == "wxGLCanvas");
        if (skiaAudio) canvas = 0;
        if (!skiaAudio && canvas == 0) throw new InvalidOperationException("Native canvas missing");
        var sequence = 0;
        JsonElement Request(string requestKind, int x = 0, int y = 0)
        {
            var token = Guid.NewGuid().ToString("N");
            var current = ++sequence;
            File.WriteAllText(Path.Combine(host, "wx-boundary-request.json"), JsonSerializer.Serialize(new {
                sequence = current, token, kind = requestKind, canvas_identity = (long)canvas, x, y
            }));
            using var publication = new FileSystemWatcher(host) { EnableRaisingEvents = true };
            if (!Native.PostMessage(hwnd, 0x0111, 0x7FF6, 0)) throw new InvalidOperationException("Could not post native probe");
            var deadline = Stopwatch.StartNew();
            var receipt = Path.Combine(host, $"wx-boundary-{current}.json");
            FileStream? stream = null;
            while (!app.HasExited && deadline.Elapsed < TimeSpan.FromSeconds(15))
            {
                if (File.Exists(receipt))
                {
                    try { stream = new FileStream(receipt, FileMode.Open, FileAccess.Read, FileShare.Read); }
                    catch (IOException error) when (error.HResult is unchecked((int)0x80070020) or unchecked((int)0x80070021))
                    {
                        File.AppendAllText(Path.Combine(directory, "publication-pending.ndjson"), JsonSerializer.Serialize(new { current, error.HResult }) + Environment.NewLine);
                    }
                    if (stream != null) break;
                }
                publication.WaitForChanged(WatcherChangeTypes.Created | WatcherChangeTypes.Renamed | WatcherChangeTypes.Changed, Math.Max(1, (int)Math.Min(50, 15000 - deadline.ElapsedMilliseconds)));
            }
            using var receiptStream = stream ?? throw new TimeoutException("Current observer publication was not readable before its deadline");
            using var json = JsonDocument.Parse(receiptStream);
            var reply = json.RootElement;
            if (reply.GetProperty("status").GetString() != "dispatched" || reply.GetProperty("token").GetString() != token)
                throw new InvalidOperationException(reply.ToString());
            if ((activeVisual || useStc || skiaAudio) && reply.GetProperty("assertions").GetArrayLength() != 0)
                throw new InvalidOperationException("New native workflow observed wx assertions: " + reply);
            if (requestKind == "motion-skia-prepare") canvas = (nint)reply.GetProperty("canvas_identity").GetInt64();
            return reply.Clone();
        }
        if (skiaAudio)
        {
            var preparedAudio = Request("motion-skia-prepare");
            var audioState = preparedAudio.GetProperty("skia_audio");
            var audioHwnd = (nint)audioState.GetProperty("audio_hwnd").GetInt64();
            var contentDeadline = Stopwatch.StartNew();
            while (!audioState.GetProperty("audio_presented").GetBoolean() && contentDeadline.Elapsed < TimeSpan.FromSeconds(10))
                audioState = Request("motion-apply-inspect").GetProperty("motion_apply");
            void RequireSkia(JsonElement state) {
                if (state.GetProperty("audio_backend").GetString() != "skia"
                    || !state.GetProperty("audio_presented").GetBoolean()
                    || (nint)state.GetProperty("audio_hwnd").GetInt64() != audioHwnd)
                    throw new InvalidOperationException("Actual presented Skia widget changed or fell back: " + state);
            }
            RequireSkia(audioState);
            bool SameAudioDocument(JsonElement left, JsonElement right) => new[] {
                "document_revision", "document_generation", "modified", "undo_empty", "redo_empty", "undo_description", "redo_description", "active_id", "selected_ids", "rows"
            }.All(field => left.GetProperty(field).GetRawText() == right.GetProperty(field).GetRawText());
            nint Point(JsonElement point, bool moved) => (nint)((point.GetProperty("audio_input_x").GetInt32() + (moved ? point.GetProperty("audio_input_delta").GetInt32() : 0))
                | (point.GetProperty("audio_input_y").GetInt32() << 16));
            void AudioMessage(uint message, nint buttons, nint point) {
                if (!Native.PostMessage(audioHwnd, message, buttons, point)) throw new InvalidOperationException("Native Skia input delivery failed");
            }
            var markerPoint = Request("motion-skia-point").GetProperty("skia_audio");
            RequireSkia(markerPoint);
            AudioMessage(0x0201, 1, Point(markerPoint, false));
            AudioMessage(0x0200, 1, Point(markerPoint, true));
            var draggedAudio = Request("motion-apply-inspect");
            var dragState = draggedAudio.GetProperty("motion_apply");
            RequireSkia(dragState);
            var initialDrag = dragState.GetProperty("audio_capture").GetBoolean()
                && dragState.GetProperty("audio_range_begin").GetInt32() != markerPoint.GetProperty("audio_range_begin").GetInt32()
                && SameAudioDocument(preparedAudio.GetProperty("after"), draggedAudio.GetProperty("after"));
            if (!initialDrag) throw new InvalidOperationException("Actual Skia marker drag did not create an uncommitted captured timing draft: " + draggedAudio);
            var audioFault = Request("motion-skia-fault");
            var faultAudio = audioFault.GetProperty("motion_apply");
            RequireSkia(faultAudio);
            var audioRetired = faultAudio.GetProperty("publication_failed").GetBoolean()
                && faultAudio.GetProperty("fault_count").GetInt32() == 1
                && faultAudio.GetProperty("audio_capture").GetBoolean()
                && !faultAudio.GetProperty("audio_timing_ready").GetBoolean()
                && faultAudio.GetProperty("audio_marker_count").GetInt32() == 0
                && faultAudio.GetProperty("all_borrows_live").GetBoolean();
            if (!audioRetired) throw new InvalidOperationException("Skia publication fault did not retire timing borrowers: " + audioFault);
            AudioMessage(0x0200, 1, Point(markerPoint, true));
            var retiredMove = Request("motion-apply-inspect");
            RequireSkia(retiredMove.GetProperty("motion_apply"));
            if (!SameAudioDocument(audioFault.GetProperty("after"), retiredMove.GetProperty("after")))
                throw new InvalidOperationException("Retired Skia movement changed document/history");
            AudioMessage(0x0202, 0, Point(markerPoint, true));
            var releasedAudio = Request("motion-apply-inspect");
            RequireSkia(releasedAudio.GetProperty("motion_apply"));
            if (releasedAudio.GetProperty("motion_apply").GetProperty("audio_capture").GetBoolean()
                || !SameAudioDocument(audioFault.GetProperty("after"), releasedAudio.GetProperty("after")))
                throw new InvalidOperationException("Retired Skia release retained capture or changed document/history");
            var undoAudio = Native.FindUndo(hwnd);
            if (!Native.PostMessage(hwnd, 0x0111, undoAudio, 0)) throw new InvalidOperationException("Could not undo Skia Motion Apply");
            var reboundAudio = Request("motion-apply-inspect");
            RequireSkia(reboundAudio.GetProperty("motion_apply"));
            if (!reboundAudio.GetProperty("motion_apply").GetProperty("audio_timing_ready").GetBoolean()
                || reboundAudio.GetProperty("after").GetProperty("rows").GetRawText() != preparedAudio.GetProperty("after").GetProperty("rows").GetRawText())
                throw new InvalidOperationException("Undo did not rebind Skia timing to original rows");
            var freshPoint = Request("motion-skia-point").GetProperty("skia_audio");
            RequireSkia(freshPoint);
            AudioMessage(0x0200, 0, Point(freshPoint, false));
            var idleAudio = Request("motion-apply-inspect");
            if (!SameAudioDocument(reboundAudio.GetProperty("after"), idleAudio.GetProperty("after"))) throw new InvalidOperationException("Recovered idle Skia motion changed rows");
            AudioMessage(0x0201, 1, Point(freshPoint, false));
            AudioMessage(0x0200, 1, Point(freshPoint, true));
            var freshDrag = Request("motion-apply-inspect");
            RequireSkia(freshDrag.GetProperty("motion_apply"));
            if (!freshDrag.GetProperty("motion_apply").GetProperty("audio_capture").GetBoolean()
                || freshDrag.GetProperty("motion_apply").GetProperty("audio_range_begin").GetInt32() == freshPoint.GetProperty("audio_range_begin").GetInt32())
                throw new InvalidOperationException("Recovered Skia marker drag did not update draft timing");
            AudioMessage(0x0202, 0, Point(freshPoint, true));
            AudioMessage(0x0100, 13, 0);
            AudioMessage(0x0101, 13, 0);
            var committedAudio = Request("motion-apply-inspect");
            var committedState = committedAudio.GetProperty("motion_apply");
            RequireSkia(committedState);
            var freshCommitted = !committedState.GetProperty("audio_capture").GetBoolean()
                && committedState.GetProperty("audio_line_begin").GetInt32() == committedState.GetProperty("audio_range_begin").GetInt32()
                && committedAudio.GetProperty("after").GetProperty("rows").GetRawText() != reboundAudio.GetProperty("after").GetProperty("rows").GetRawText();
            if (!freshCommitted) throw new InvalidOperationException("Recovered native Enter did not commit Skia timing draft: " + committedAudio);
            if (!Native.PostMessage(hwnd, 0x0111, undoAudio, 0)) throw new InvalidOperationException("Could not undo fresh Skia timing edit");
            var cleanAudio = Request("motion-apply-inspect");
            RequireSkia(cleanAudio.GetProperty("motion_apply"));
            var audioClean = cleanAudio.GetProperty("after").GetProperty("rows").GetRawText() == reboundAudio.GetProperty("after").GetProperty("rows").GetRawText()
                && !cleanAudio.GetProperty("after").GetProperty("modified").GetBoolean()
                && !cleanAudio.GetProperty("motion_apply").GetProperty("audio_capture").GetBoolean();
            if (!audioClean) throw new InvalidOperationException("Fresh Skia timing Undo did not restore clean original rows");
            UiaDriver.RequestCleanClose(app, TimeSpan.FromSeconds(10));
            var skiaPassed = app.ExitCode == 0;
            failed |= !skiaPassed;
            results.Add(new { name = kind, passed = skiaPassed, initialDrag, audioRetired, freshCommitted, audioClean, exitCode = app.ExitCode });
            continue;
        }
        if (activeVisual)
        {
            var toolKind = kind.Contains("-clip-", StringComparison.Ordinal) ? "clip" : "drag";
            var prepared = Request("motion-visual-prepare-" + toolKind);
            var point = prepared.GetProperty("motion_apply");
            var x = point.GetProperty("input_x").GetInt32();
            var y = point.GetProperty("input_y").GetInt32();
            bool LiveAdapter(JsonElement state) => state.GetProperty("all_borrows_live").GetBoolean()
                && state.GetProperty("adapter_initialized").GetBoolean()
                && state.GetProperty("adapter_map_ids_match").GetBoolean()
                && state.GetProperty("controller_ids_in_map").GetBoolean()
                && state.GetProperty("visual_ready").GetBoolean()
                && state.GetProperty("visual_tool_kind").GetString() == toolKind;
            bool ActiveGesture(JsonElement state) => LiveAdapter(state)
                && state.GetProperty("visual_capture").GetBoolean()
                && state.GetProperty("controller_interacting").GetBoolean()
                && state.GetProperty("controller_draft_changes").GetInt32() > 0
                && state.GetProperty("controller_drafts").EnumerateArray().Any(draft => draft.GetProperty("text").GetString() != draft.GetProperty("original_text").GetString());
            bool SameDocument(JsonElement left, JsonElement right) => new[] {
                "document_revision", "document_generation", "modified", "undo_empty", "redo_empty", "undo_description", "redo_description", "active_id", "selected_ids", "rows"
            }.All(field => left.GetProperty(field).GetRawText() == right.GetProperty(field).GetRawText());
            if (!LiveAdapter(point)) throw new InvalidOperationException("Visual fixture is not a live adapter: " + point);
            var started = Request("motion-visual-begin", x, y);
            var startState = started.GetProperty("motion_apply");
            var nativeDownMove = started.GetProperty("native_events").EnumerateArray().Any(item => item.GetProperty("message").GetInt32() == 0x0201)
                && started.GetProperty("native_events").EnumerateArray().Any(item => item.GetProperty("message").GetInt32() == 0x0200 && (item.GetProperty("wparam").GetInt32() & 1) != 0);
            if (!nativeDownMove || !ActiveGesture(startState))
                throw new InvalidOperationException("Native visual Down/Move did not establish capture, interaction and nonempty changed drafts: " + started);
            var documentChangedDuringMove = !SameDocument(prepared.GetProperty("after"), started.GetProperty("after"));
            var faulted = Request("motion-apply-active-fault");
            var faultState = faulted.GetProperty("motion_apply");
            var faultVerified = faultState.GetProperty("publication_failed").GetBoolean()
                && faultState.GetProperty("fault_count").GetInt32() == 1
                && faultState.GetProperty("visual_capture_before").GetBoolean()
                && faultState.GetProperty("controller_interacting_before").GetBoolean()
                && faultState.GetProperty("controller_draft_changes_before").GetInt32() > 0
                && faultState.GetProperty("visual_tool_kind_before").GetString() == toolKind
                && !faultState.GetProperty("adapter_initialized").GetBoolean()
                && faultState.GetProperty("adapter_lines").GetInt32() == 0
                && faultState.GetProperty("all_borrows_live").GetBoolean();
            if (!faultVerified) throw new InvalidOperationException("Active visual publication failure did not retire row borrows: " + faultState);
            var cleanupKind = kind.EndsWith("-capture-loss", StringComparison.Ordinal) ? "motion-visual-capture-loss" : "motion-visual-up";
            var completed = Request(cleanupKind, x, y);
            var stableAfterCleanup = SameDocument(faulted.GetProperty("after"), completed.GetProperty("after"))
                && !completed.GetProperty("after").GetProperty("native_capture").GetBoolean()
                && !completed.GetProperty("after").GetProperty("visual_interacting").GetBoolean();
            if (!stableAfterCleanup) throw new InvalidOperationException("Retired visual completion changed document/history or retained capture: " + completed);
            var visualUndo = Native.FindUndo(hwnd);
            if (!Native.PostMessage(hwnd, 0x0111, visualUndo, 0)) throw new InvalidOperationException("Could not undo visual Motion Apply");
            var reboundReceipt = Request("motion-apply-inspect");
            var reboundState = reboundReceipt.GetProperty("motion_apply");
            var visualRebound = LiveAdapter(reboundState)
                && !reboundState.GetProperty("controller_interacting").GetBoolean()
                && reboundState.GetProperty("controller_draft_changes").GetInt32() == 0;
            if (!visualRebound) throw new InvalidOperationException("Visual Undo did not replace owned drafts with a live session: " + reboundReceipt);
            var nextPoint = Request("motion-visual-point").GetProperty("motion_apply");
            var nextX = nextPoint.GetProperty("input_x").GetInt32();
            var nextY = nextPoint.GetProperty("input_y").GetInt32();
            var editedVisual = Request("motion-visual-begin", nextX, nextY);
            if (!ActiveGesture(editedVisual.GetProperty("motion_apply"))) throw new InvalidOperationException("Recovered native visual move did not create valid drafts: " + editedVisual);
            var committedVisual = Request("motion-visual-up", nextX, nextY);
            var visualCommitted = !committedVisual.GetProperty("motion_apply").GetProperty("controller_interacting").GetBoolean()
                && committedVisual.GetProperty("motion_apply").GetProperty("controller_draft_changes").GetInt32() == 0
                && committedVisual.GetProperty("after").GetProperty("document_revision").GetInt64() > reboundReceipt.GetProperty("after").GetProperty("document_revision").GetInt64()
                && committedVisual.GetProperty("after").GetProperty("rows").GetRawText() != reboundReceipt.GetProperty("after").GetProperty("rows").GetRawText();
            if (!visualCommitted) throw new InvalidOperationException("Recovered visual gesture did not commit: " + committedVisual);
            if (!Native.PostMessage(hwnd, 0x0111, visualUndo, 0)) throw new InvalidOperationException("Could not undo recovered visual edit");
            var undoEdit = Request("motion-apply-inspect");
            if (undoEdit.GetProperty("after").GetProperty("rows").GetRawText() != reboundReceipt.GetProperty("after").GetProperty("rows").GetRawText())
                throw new InvalidOperationException("Recovered gesture Undo did not restore its input rows: " + undoEdit);
            if (!Native.PostMessage(hwnd, 0x0111, visualUndo, 0)) throw new InvalidOperationException("Could not undo initial visual edit");
            var cleanVisual = Request("motion-apply-inspect");
            var visualClean = !cleanVisual.GetProperty("after").GetProperty("modified").GetBoolean();
            if (!visualClean) throw new InvalidOperationException("Visual workflow Undo did not restore the clean fixture: " + cleanVisual);
            UiaDriver.RequestCleanClose(app, TimeSpan.FromSeconds(10));
            var visualPassed = app.ExitCode == 0;
            failed |= !visualPassed;
            results.Add(new { name = kind, passed = visualPassed, nativeDownMove, documentChangedDuringMove, faultVerified, stableAfterCleanup, visualRebound, visualCommitted, visualClean, exitCode = app.ExitCode });
            continue;
        }
        var root = Request(faultKind);
        var probe = root.GetProperty("motion_apply");
        bool EditorBackend(JsonElement state) => state.GetProperty("editor_backend").GetString() == (useStc ? "stc" : "textctrl")
            && (!useStc || state.GetProperty("editor_handler_enabled").GetBoolean()
                && !state.GetProperty("editor_read_only").GetBoolean()
                && (state.GetProperty("editor_mod_event_mask").GetInt32() & 3) == 3
                && state.GetProperty("editor_raw_length").GetInt32() == Encoding.UTF8.GetByteCount(state.GetProperty("edit_text").GetString()!));
        if (!EditorBackend(probe)) throw new InvalidOperationException("Selected editor backend diagnostics were invalid: " + probe);
        void ReplaceEditorText(string text, bool expectedReady)
        {
            if (useStc)
            {
                var selection = Request("motion-apply-stc-select-all").GetProperty("motion_apply");
                if (!EditorBackend(selection) || selection.GetProperty("edit_hwnd").GetInt64() != probe.GetProperty("edit_hwnd").GetInt64()
                    || selection.GetProperty("edit_ready").GetBoolean() != expectedReady
                    || selection.GetProperty("editor_selection_start").GetInt32() != 0
                    || selection.GetProperty("editor_selection_end").GetInt32() != selection.GetProperty("editor_raw_length").GetInt32())
                    throw new InvalidOperationException("GUI-thread STC selection did not cover the actual editor text: " + selection);
                Native.ReplaceStcText((nint)selection.GetProperty("edit_hwnd").GetInt64(), text);
            }
            else Native.ReplaceText((nint)probe.GetProperty("edit_hwnd").GetInt64(), text);
        }
        var setup = probe.GetProperty("pending_text_before").GetBoolean()
            && probe.GetProperty("styling_borrow_before").GetBoolean()
            && probe.GetProperty("visual_borrow_before").GetBoolean()
            && probe.GetProperty("karaoke_present").GetBoolean()
            && (kind.EndsWith("-grid", StringComparison.Ordinal)
                ? probe.GetProperty("grid_capture_before").GetBoolean()
                : probe.GetProperty("audio_marker_before").GetBoolean() && probe.GetProperty("audio_dragged_before").GetBoolean())
            && probe.GetProperty("adapter_initialized_before").GetBoolean()
            && probe.GetProperty("adapter_lines_before").GetInt32() > 0
            && probe.GetProperty("adapter_borrows_live_before").GetBoolean()
            && probe.GetProperty("adapter_map_ids_match_before").GetBoolean()
            && probe.GetProperty("controller_selected_lines_before").GetInt32() > 0
            && probe.GetProperty("controller_active_present_before").GetBoolean()
            && probe.GetProperty("controller_ids_in_map_before").GetBoolean()
            && probe.GetProperty("karaoke_timing_enabled").GetBoolean() == kind.EndsWith("-karaoke", StringComparison.Ordinal);
        if (!setup) throw new InvalidOperationException("Native borrower setup was incomplete: " + probe);
        if (!probe.GetProperty("all_borrows_live").GetBoolean() || !probe.GetProperty("adapter_map_ids_match").GetBoolean())
            throw new InvalidOperationException("Publication failure retained stale row borrows; native input was not sent: " + probe);
        var adapterRetired = !probe.GetProperty("adapter_initialized").GetBoolean()
            && probe.GetProperty("adapter_lines").GetInt32() == 0;
        var adapterRebuilt = probe.GetProperty("visual_ready").GetBoolean()
            && probe.GetProperty("adapter_initialized").GetBoolean()
            && probe.GetProperty("adapter_lines").GetInt32() > 0
            && probe.GetProperty("controller_ids_in_map").GetBoolean();
        if (!(faultKind.StartsWith("motion-apply-early", StringComparison.Ordinal) ? adapterRetired : adapterRebuilt))
            throw new InvalidOperationException("Publication failure did not leave the expected retired or rebuilt adapter: " + probe);
        var passed = probe.GetProperty("publication_failed").GetBoolean()
            && probe.GetProperty("fault_count").GetInt32() == 1
            && probe.GetProperty("undo_available").GetBoolean()
            && probe.GetProperty("row_count").GetInt32() == (faultKind.StartsWith("motion-apply-early", StringComparison.Ordinal) ? 21 : 2)
            && probe.GetProperty("all_borrows_live").GetBoolean()
            && !probe.GetProperty("audio_marker_present").GetBoolean()
            && !probe.GetProperty("audio_dragged_present").GetBoolean()
            && !probe.GetProperty("audio_scroll_timer").GetBoolean();
        var audioWindow = (nint)probe.GetProperty("capture_owner_hwnd").GetInt64();
        var audioPoint = (nint)probe.GetProperty("capture_owner_point").GetInt64();
        if (!Native.PostMessage(audioWindow, 0x0202, 0, audioPoint)) throw new InvalidOperationException("Could not post ordinary audio mouse-up");
        var captureReleased = Request("motion-apply-inspect");
        passed &= !captureReleased.GetProperty("motion_apply").GetProperty("audio_capture").GetBoolean()
            && !captureReleased.GetProperty("motion_apply").GetProperty("grid_capture").GetBoolean();
        if (!probe.GetProperty("audio_timing_ready").GetBoolean())
        {
            var audio = (nint)probe.GetProperty("audio_hwnd").GetInt64();
            var point = (nint)probe.GetProperty("audio_marker_point").GetInt64();
            if (!Native.PostMessage(audio, 0x0201, 1, point) || !Native.PostMessage(audio, 0x0202, 0, point))
                throw new InvalidOperationException("Could not post retired timing input");
            passed &= probe.GetProperty("audio_marker_count").GetInt32() == 0;
        }
        if (kind.StartsWith("motion-apply-selection", StringComparison.Ordinal))
            passed &= probe.GetProperty("initial_exact_all_ready").GetBoolean();
        var styling = (nint)probe.GetProperty("styling_hwnd").GetInt64();
        ReplaceEditorText("Retired native text must not commit", false);
        Native.SetText(styling, "Emphasis");
        if (!Native.PostMessage(styling, 0x0100, 13, 0)) throw new InvalidOperationException("Could not post Styling Enter");
        var retired = Request("motion-apply-inspect");
        var stableFields = new[] { "document_revision", "document_generation", "undo_empty", "redo_empty", "undo_description", "redo_description", "active_id", "selected_ids" };
        var unchanged = stableFields.All(field => root.GetProperty("after").GetProperty(field).GetRawText() == retired.GetProperty("after").GetProperty(field).GetRawText())
            && root.GetProperty("after").GetProperty("rows").GetRawText() == retired.GetProperty("after").GetProperty("rows").GetRawText()
            && root.GetProperty("after").GetProperty("document_revision").GetInt64() == retired.GetProperty("after").GetProperty("document_revision").GetInt64();
        var textDelivered = EditorBackend(retired.GetProperty("motion_apply")) && retired.GetProperty("motion_apply").GetProperty("edit_text").GetString() == "Retired native text must not commit"
            && retired.GetProperty("motion_apply").GetProperty("styling_text").GetString() == "Emphasis";
        var styleRequested = styleRebind ? Request("motion-apply-retired-style") : retired;
        var requestedStyle = styleRequested.GetProperty("motion_apply");
        var styleWhileRetired = !styleRebind || !requestedStyle.GetProperty("grid_ready").GetBoolean()
            && requestedStyle.GetProperty("grid_font_size").GetInt32() == requestedStyle.GetProperty("requested_grid_font_size").GetInt32()
            && requestedStyle.GetProperty("grid_background").GetInt64() == requestedStyle.GetProperty("requested_grid_background").GetInt64()
            && requestedStyle.GetProperty("grid_line_height").GetInt32() > retired.GetProperty("motion_apply").GetProperty("grid_line_height").GetInt32();
        var undo = Native.FindUndo(hwnd);
        if (!fileRebind && !Native.PostMessage(hwnd, 0x0111, undo, 0)) throw new InvalidOperationException("Could not post Undo");
        var recovered = Request(fileRebind ? "motion-apply-load-rebind" : "motion-apply-inspect");
        var recoveredStyle = recovered.GetProperty("motion_apply");
        var styleRebound = !styleRebind || recoveredStyle.GetProperty("grid_ready").GetBoolean()
            && recoveredStyle.GetProperty("grid_font_size").GetInt32() == requestedStyle.GetProperty("requested_grid_font_size").GetInt32()
            && recoveredStyle.GetProperty("grid_background").GetInt64() == requestedStyle.GetProperty("requested_grid_background").GetInt64()
            && recoveredStyle.GetProperty("grid_line_height").GetInt32() == requestedStyle.GetProperty("grid_line_height").GetInt32();
        var metadataRebound = !fileRebind || new[] {
            (Field: "style_combo", Candidates: new[] { "RebindAlternate", "RebindOnly" }, Value: "RebindOnly"),
            (Field: "actor_combo", Candidates: new[] { "LoadedActor" }, Value: "LoadedActor"),
            (Field: "effect_combo", Candidates: new[] { "LoadedEffect" }, Value: "LoadedEffect")
        }.All(expected => {
            var combo = recovered.GetProperty("motion_apply").GetProperty(expected.Field);
            return combo.GetProperty("candidates").EnumerateArray().Select(value => value.GetString()).Order(StringComparer.Ordinal)
                .SequenceEqual(expected.Candidates.Order(StringComparer.Ordinal))
                && combo.GetProperty("value").GetString() == expected.Value;
        });
        var recoveredAdapter = recovered.GetProperty("motion_apply");
        var rebound = recoveredAdapter.GetProperty("all_borrows_live").GetBoolean()
            && recoveredAdapter.GetProperty("adapter_initialized").GetBoolean()
            && recoveredAdapter.GetProperty("adapter_lines").GetInt32() > 0
            && recoveredAdapter.GetProperty("adapter_map_ids_match").GetBoolean()
            && recoveredAdapter.GetProperty("controller_ids_in_map").GetBoolean()
            && !recoveredAdapter.GetProperty("controller_interacting").GetBoolean()
            && recoveredAdapter.GetProperty("controller_draft_changes").GetInt32() == 0
            && new[] { "grid_ready", "edit_ready", "styling_ready", "visual_ready", "audio_timing_ready" }.All(field => recovered.GetProperty("motion_apply").GetProperty(field).GetBoolean())
            && recovered.GetProperty("motion_apply").GetProperty("row_count").GetInt32() == (faultKind.StartsWith("motion-apply-early", StringComparison.Ordinal) ? 2 : 21);
        if (!rebound) throw new InvalidOperationException("Recovery did not reset the adapter to live rows: " + recoveredAdapter);
        if (useStc && (!EditorBackend(recoveredAdapter) || recoveredAdapter.GetProperty("edit_text").GetString() != recovered.GetProperty("after").GetProperty("rows").EnumerateArray()
            .Single(row => row.GetProperty("source_id").GetInt64() == recovered.GetProperty("after").GetProperty("active_id").GetInt64()).GetProperty("text").GetString()))
            throw new InvalidOperationException("Undo did not rebind STC raw text to the active row");
        ReplaceEditorText("Recovered native input commits", true);
        var edited = Request("motion-apply-inspect");
        var committed = EditorBackend(edited.GetProperty("motion_apply"))
            && (!useStc || edited.GetProperty("motion_apply").GetProperty("edit_text").GetString() == "Recovered native input commits"
                && edited.GetProperty("after").GetProperty("rows").EnumerateArray().Single(row => row.GetProperty("source_id").GetInt64() == edited.GetProperty("after").GetProperty("active_id").GetInt64()).GetProperty("text").GetString() == "Recovered native input commits")
            && edited.GetProperty("after").GetProperty("rows").EnumerateArray().Any(row => row.GetProperty("text").GetString() == "Recovered native input commits")
            && edited.GetProperty("after").GetProperty("document_revision").GetInt64() > recovered.GetProperty("after").GetProperty("document_revision").GetInt64();
        if (!Native.PostMessage(hwnd, 0x0111, undo, 0)) throw new InvalidOperationException("Could not undo native edit");
        var restored = Request("motion-apply-inspect");
        var stcUndoGroups = !useStc;
        if (useStc)
        {
            var firstUndoEditor = restored.GetProperty("motion_apply");
            var firstUndoDocument = restored.GetProperty("after");
            stcUndoGroups = EditorBackend(firstUndoEditor)
                && firstUndoEditor.GetProperty("edit_text").GetString() == "R"
                && firstUndoDocument.GetProperty("rows").EnumerateArray().Single(row => row.GetProperty("source_id").GetInt64() == firstUndoDocument.GetProperty("active_id").GetInt64()).GetProperty("text").GetString() == "R"
                && firstUndoDocument.GetProperty("modified").GetBoolean()
                && firstUndoEditor.GetProperty("all_borrows_live").GetBoolean()
                && firstUndoEditor.GetProperty("adapter_initialized").GetBoolean()
                && firstUndoEditor.GetProperty("adapter_map_ids_match").GetBoolean()
                && firstUndoEditor.GetProperty("controller_ids_in_map").GetBoolean()
                && new[] { "grid_ready", "edit_ready", "styling_ready", "visual_ready", "audio_timing_ready" }.All(field => firstUndoEditor.GetProperty(field).GetBoolean());
            if (!stcUndoGroups) throw new InvalidOperationException("First STC Undo did not restore the first-character replacement group: " + restored);
            if (!Native.PostMessage(hwnd, 0x0111, undo, 0)) throw new InvalidOperationException("Could not undo STC first-character replacement");
            restored = Request("motion-apply-inspect");
            var secondUndoEditor = restored.GetProperty("motion_apply");
            stcUndoGroups = EditorBackend(secondUndoEditor)
                && secondUndoEditor.GetProperty("edit_text").GetString() == recoveredAdapter.GetProperty("edit_text").GetString()
                && restored.GetProperty("after").GetProperty("rows").GetRawText() == recovered.GetProperty("after").GetProperty("rows").GetRawText()
                && !restored.GetProperty("after").GetProperty("modified").GetBoolean()
                && secondUndoEditor.GetProperty("all_borrows_live").GetBoolean();
            if (!stcUndoGroups) throw new InvalidOperationException("Second STC Undo did not restore the exact clean fixture: " + restored);
        }
        if (kind.StartsWith("motion-apply-selection", StringComparison.Ordinal))
        {
            if (!Native.PostMessage(hwnd, 0x0111, undo, 0)) throw new InvalidOperationException("Could not undo initial Exact Apply");
            restored = Request("motion-apply-inspect");
        }
        var clean = !restored.GetProperty("after").GetProperty("modified").GetBoolean();
        passed &= unchanged && textDelivered && rebound && metadataRebound && styleWhileRetired && styleRebound && committed && stcUndoGroups && clean
            && !retired.GetProperty("motion_apply").GetProperty("audio_capture").GetBoolean()
            && !retired.GetProperty("motion_apply").GetProperty("grid_capture").GetBoolean();
        if (!clean) throw new InvalidOperationException("Undo did not restore the clean fixture");
        UiaDriver.RequestCleanClose(app, TimeSpan.FromSeconds(10));
        passed &= app.ExitCode == 0;
        failed |= !passed;
        results.Add(new { name = kind, passed, unchanged, textDelivered, rebound, metadataRebound, styleWhileRetired, styleRebound, committed, stcUndoGroups, clean, exitCode = app.ExitCode, evidence = probe.Clone() });
    }
    catch (Exception error)
    {
        failed = true;
        results.Add(new { name = kind, passed = false, error = error.ToString(), processExited = app.HasExited });
        File.WriteAllText(Path.Combine(directory, "failure.json"), JsonSerializer.Serialize(new { kind, error = error.ToString() }, new JsonSerializerOptions { WriteIndented = true }));
    }
    finally
    {
        if (!app.HasExited) app.Kill(true);
        if (!app.WaitForExit(5000)) throw new TimeoutException("Native fault host did not terminate");
    }
}
File.WriteAllText(Path.Combine(artifacts, "results.json"), JsonSerializer.Serialize(results, new JsonSerializerOptions { WriteIndented = true }));
return failed ? 1 : 0;

static class Native
{
    public delegate bool EnumCallback(nint window, nint parameter);
    [DllImport("user32.dll")] private static extern bool EnumChildWindows(nint parent, EnumCallback callback, nint parameter);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetClassName(nint window, StringBuilder text, int capacity);
    public static List<nint> Children(nint parent) { var result = new List<nint>(); EnumChildWindows(parent, (window, _) => { result.Add(window); return true; }, 0); return result; }
    public static string ClassName(nint window) { var text = new StringBuilder(256); GetClassName(window, text, text.Capacity); return text.ToString(); }

    [DllImport("user32.dll", CharSet = CharSet.Unicode, EntryPoint = "SendMessageTimeoutW", SetLastError = true)]
    private static extern nint SendText(nint window, uint message, nint wparam, string text, uint flags, uint timeout, out nuint result);
    public static void SetText(nint window, string text)
    {
        if (window == 0 || SendText(window, 0x000C, 0, text, 2, 3000, out _) == 0)
            throw new InvalidOperationException("Native text input timed out or failed");
    }
    [DllImport("user32.dll", CharSet = CharSet.Unicode, EntryPoint = "SendMessageTimeoutW", SetLastError = true)]
    private static extern nint SendNumber(nint window, uint message, nint wparam, nint lparam, uint flags, uint timeout, out nuint result);
    public static void ReplaceText(nint window, string text)
    {
        if (window == 0 || SendNumber(window, 0x00B1, 0, -1, 2, 3000, out _) == 0
            || SendText(window, 0x00C2, 1, text, 2, 3000, out _) == 0)
            throw new InvalidOperationException("Native replacement input timed out or failed");
    }
    public static void ReplaceStcText(nint window, string text)
    {
        if (window == 0 || text.Any(character => character > 0x7f))
            throw new ArgumentException("STC native input requires an observed HWND and ASCII text");
        var deadline = Stopwatch.StartNew();
        void Send(uint message, nint value)
        {
            var remaining = 5000 - deadline.ElapsedMilliseconds;
            if (remaining <= 0 || SendNumber(window, message, value, 0, 2, (uint)Math.Min(3000, remaining), out _) == 0)
                throw new TimeoutException("STC native input exceeded its bounded delivery deadline");
        }
        foreach (var character in text) Send(0x0102, (nint)character);
    }
    [DllImport("user32.dll")] private static extern nint GetMenu(nint window);
    [DllImport("user32.dll")] private static extern nint GetSubMenu(nint menu, int position);
    [DllImport("user32.dll")] private static extern int GetMenuItemCount(nint menu);
    [DllImport("user32.dll")] private static extern uint GetMenuItemID(nint menu, int position);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetMenuString(nint menu, uint item, StringBuilder text, int capacity, uint flags);
    public static nint FindUndo(nint window)
    {
        uint Find(nint menu)
        {
            for (var i = 0; i < GetMenuItemCount(menu); ++i)
            {
                var text = new StringBuilder(256);
                GetMenuString(menu, (uint)i, text, text.Capacity, 0x400);
                if (text.ToString().Replace("&", "").StartsWith("Undo", StringComparison.Ordinal) || text.ToString().Replace("&", "").StartsWith("Nothing to undo", StringComparison.Ordinal)) return GetMenuItemID(menu, i);
                var child = GetSubMenu(menu, i);
                if (child != 0 && Find(child) is var id && id != uint.MaxValue) return id;
            }
            return uint.MaxValue;
        }
        var result = Find(GetMenu(window));
        if (result == uint.MaxValue) throw new InvalidOperationException("Observed Undo menu command missing");
        return (nint)result;
    }

    [DllImport("user32.dll", EntryPoint = "PostMessageW", ExactSpelling = true, SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool PostMessage(nint hwnd, uint message, nint wparam, nint lparam);
}
