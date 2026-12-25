#:property TargetFramework=net10.0-windows
#:property UseWPF=true
#:property ImplicitUsings=enable
#:property Nullable=enable
#:property PublishAot=false
#:project driver/Aegisub.GuiAutomation.Driver.csproj

using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Windows.Automation;
using Aegisub.GuiAutomation.Driver;

if (args.Length is < 3 or > 5 || (args.Length == 5 && args[4] is not ("--inspect" or "--toolbar-only" or "--track" or "--layout-first" or "--unbind")))
{
    Console.Error.WriteLine("Usage: dotnet run --file tests/gui-automation/motion-track-roi-input.cs -- EXE VIDEO ARTIFACTS [PROVIDER] [--inspect|--toolbar-only|--track|--layout-first|--unbind]");
    return 2;
}

var executable = Path.GetFullPath(args[0]);
var video = Path.GetFullPath(args[1]);
var artifacts = Path.GetFullPath(args[2]);
var provider = args.Length >= 4 ? args[3] : "libass";
var inspect = args.Length == 5 && args[4] == "--inspect";
var tracking = args.Length == 5 && args[4] is "--track" or "--layout-first" or "--unbind";
var layoutFirst = args.Length == 5 && args[4] == "--layout-first";
var toolbarOnly = args.Length == 5 && args[4] == "--toolbar-only";
if (Directory.Exists(artifacts) && Directory.EnumerateFileSystemEntries(artifacts).Any())
    throw new ArgumentException("Artifacts directory must be empty");
Directory.CreateDirectory(artifacts);
Process? app = null;
using var supervisor = new Timer(_ =>
{
    Console.Error.WriteLine("motion_track_roi.error=total_timeout_180s");
    try { if (app is { HasExited: false }) app.Kill(entireProcessTree: true); }
    finally { Environment.Exit(124); }
}, null, TimeSpan.FromSeconds(inspect ? 30 : 180), Timeout.InfiniteTimeSpan);

var outcomes = new List<object>();
var toolbar = new List<ToolbarAttempt>();
try
{
    var fixture = Path.Combine(artifacts, "scenario.ass");
    File.WriteAllText(fixture, """
        [Script Info]
        Title: Motion track ROI input contracts
        ScriptType: v4.00+
        PlayResX: 640
        PlayResY: 480
        LayoutResX: 640
        LayoutResY: 480
        ScaledBorderAndShadow: yes
        YCbCr Matrix: TV.601
        [V4+ Styles]
        Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
        Style: Default,Arial,30,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1
        [Events]
        Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
        Dialogue: 0,0:00:00.00,0:00:10.00,Default,,0,0,0,,{\pos(320,360)}ROI must not edit this line
        Dialogue: 0,0:00:00.00,0:00:10.00,Default,,0,0,0,,{\pos(320,400)}Unselected sentinel
        """, new UTF8Encoding(false));
    if (tracking)
        File.WriteAllText(fixture, File.ReadAllText(fixture).Replace("0:00:10.00", "0:00:01.00", StringComparison.Ordinal));
    var original = File.ReadAllBytes(fixture);
    var profile = Path.Combine(artifacts, "profile");
    Directory.CreateDirectory(Path.Combine(profile, "user"));
    File.WriteAllText(Path.Combine(profile, "user", "config.json"), JsonSerializer.Serialize(new
    {
        App = new Dictionary<string, object> { ["Auto"] = new Dictionary<string, object> { ["Check For Updates"] = false, ["Load Linked Files"] = 0 } },
        Subtitle = new Dictionary<string, object> { ["Provider"] = provider, ["Use STC"] = !tracking },
        Video = new Dictionary<string, object> { ["Open Audio"] = false, ["Scale with DPI"] = false, ["Default Zoom"] = 7,
            ["Renderer"] = new { Backend = "opengl" } },
    }));
    {
        File.WriteAllText(Path.Combine(profile, "user", "hotkey.json"), """
            { "Visual Plane": { "video/tool/motion_track/timeline": ["F9"] } }
            """);
        var menus = JsonNode.Parse(File.ReadAllText(Path.Combine("src", "libresrc", "default_menu.json")))!;
        menus["main"]!.AsArray().Add(new JsonObject { ["submenu"] = "plane-test", ["text"] = "Plane Test" });
        var commands = new JsonArray();
        foreach (var action in new[] { "settings", "unbind", "repair", "timeline" })
            commands.Add(new JsonObject { ["command"] = "video/tool/motion_track/" + action, ["text"] = action });
        commands.Add(new JsonObject { ["command"] = "subtitle/select/all", ["text"] = "select-all" });
        commands.Add(new JsonObject { ["command"] = "grid/line/next", ["text"] = "next-line" });
        menus["plane-test"] = commands;
        File.WriteAllText(Path.Combine(profile, "user", "menu.json"), menus.ToJsonString());
    }
    var host = Path.Combine(artifacts, "host");
    Directory.CreateDirectory(host);
    var start = new ProcessStartInfo(executable) { UseShellExecute = false, WindowStyle = ProcessWindowStyle.Minimized };
    foreach (var arg in new[] { "--gui-test", "host", "--profile-dir", profile, "--artifacts", host, "--open", fixture, "--open", video })
        start.ArgumentList.Add(arg);
    if (tracking) start.Environment["AEGISUB_GUI_TEST_WX_ASSERTIONS"] = "1";
    if (tracking) start.Environment["AEGISUB_PERF_TRACE"] = "video,plane-editing";
    else start.Environment.Remove("AEGISUB_PERF_TRACE");
    app = Process.Start(start) ?? throw new InvalidOperationException("Could not start Aegisub");
    AutomationProtocol.WaitForReadyArtifact(Path.Combine(host, "ready.json"), app, TimeSpan.FromSeconds(30));
    var main = UiaDriver.WaitForMainWindow(app, TimeSpan.FromSeconds(30));
    var mainHwnd = new nint(main.Current.NativeWindowHandle);
    Native.ShowWindow(mainHwnd, 4);
    if (!Native.SetWindowPos(mainHwnd, 0, 20, 20, 1400, 950, 0x0050))
        throw new InvalidOperationException("Could not position main window");
    Thread.Sleep(1200);
    if (toolbarOnly)
    {
        ActivateTracking(main, app, toolbar, invoke: true);
        var settings = OpenSettings(main, app);
        AutomationElement Control(ControlType type, string name) => settings.FindAll(TreeScope.Descendants, Condition.TrueCondition)
            .Cast<AutomationElement>().Single(e => e.Current.ControlType == type && e.Current.Name == name);
        RangeValuePattern Spinner(string name) => (RangeValuePattern)Control(ControlType.Spinner, name).GetCurrentPattern(RangeValuePattern.Pattern);
        TogglePattern Refresh() => (TogglePattern)Control(ControlType.CheckBox, "Template refresh").GetCurrentPattern(TogglePattern.Pattern);
        if (settings.FindAll(TreeScope.Descendants, Condition.TrueCondition).Cast<AutomationElement>().Any(e => e.Current.Name is "Output" or "Position decimals"))
            throw new InvalidOperationException("Tracking analysis must not contain output options");
        var initialRefresh = Refresh().Current.ToggleState;
        var initialRoi = ReadRoi(settings, artifacts);
        foreach (var action in new[] { "Cancel", "OK" })
        {
            Spinner("ROI X").SetValue(150);
            Refresh().Toggle();
            if (Spinner("ROI X").Current.Value != 150 || Refresh().Current.ToggleState == initialRefresh)
                throw new InvalidOperationException("Could not edit the tracking draft");
            CloseSettings(settings, app, action);
            settings = OpenSettings(main, app);
            bool accepted = action == "OK";
            if ((Refresh().Current.ToggleState != initialRefresh) != accepted ||
                ReadRoi(settings, artifacts) != (accepted ? initialRoi with { X = 150 } : initialRoi))
                throw new InvalidOperationException($"{action} did not preserve the expected settings and ROI");
        }
        CloseSettings(settings, app);
        UiaDriver.RequestCleanClose(app, TimeSpan.FromSeconds(15));
        using var saved = JsonDocument.Parse(File.ReadAllText(Path.Combine(profile, "user", "config.json")));
        var preferences = saved.RootElement.GetProperty("Tool").GetProperty("Motion Track");
        if (preferences.GetProperty("Template Refresh").GetBoolean() != (initialRefresh == ToggleState.Off))
            throw new InvalidOperationException("Accepted tracking settings did not persist");
        File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { toolbarOnly, toolbar, passed = true }));
        return 0;
    }
    var canvas = Native.Children(mainHwnd).FirstOrDefault(h => Native.ClassName(h) == "wxGLCanvas" && Native.IsWindowVisible(h));
    if (canvas == 0 || !Native.GetClientRect(canvas, out var rect) || rect.Right != 640 || rect.Bottom != 480)
        throw new InvalidOperationException("This exact-coordinate fixture requires a 640x480 video at 100% zoom");
    var failures = new List<string>();
    var staticUndo = layoutFirst ? ObservedWindowsCommand.FindMenuCommand(mainHwnd, app.Id, "Edit", "Nothing to undo") : 0;
    ActivateTracking(main, app, toolbar, layoutCanvas: layoutFirst ? canvas : 0);
    if (tracking)
    {
        AutomationElement WaitButton(string label)
        {
            var deadline = Stopwatch.GetTimestamp() + 15 * Stopwatch.Frequency;
            while (Stopwatch.GetTimestamp() < deadline)
            {
                var control = UiaDriver.FindEnabledInvokableButton(main, label);
                if (control != null && !control.Current.IsOffscreen) return control;
                if (app.WaitForExit(50)) throw new InvalidOperationException("Host exited during tracking");
            }
            ScreenCapture.SaveWindowPng(main, Path.Combine(artifacts, "tracking-timeout.png"));
            throw new TimeoutException("Missing tracking action " + label);
        }
        void PlaneCommand(string action) => ObservedWindowsCommand.PostMenuCommand(mainHwnd, app.Id,
            ObservedWindowsCommand.FindMenuCommand(mainHwnd, app.Id, "Plane Test", action));
        void Click(string label) => ObservedWindowsCommand.PostButtonClick(new nint(WaitButton(label).Current.NativeWindowHandle), app.Id);
        void Choose(string current, int key)
        {
            var combo = Native.Children(mainHwnd).Single(h => Native.IsWindowVisible(h)
                && Native.ClassName(h) == "ComboBox" && Native.ReadText(h) == current);
            Native.Send(combo, 0x0100, key, 1);
            Native.Send(combo, 0x0101, key, 1);
        }
        Drag(canvas, new(200, 60), [new(250, 110)], new(320, 180), true);
        if (args[4] == "--unbind") PlaneCommand("select-all");
        Click("Start tracking");
        WaitButton("Apply tracking");
        if (Native.Send(PlaneControl(mainHwnd, "All frames"), 0x00F0, 0, 0) != 1)
            throw new InvalidOperationException("Tracking did not enter text layout");
        if (layoutFirst) {
            var textBox = Native.Children(mainHwnd).Single(h => Native.IsWindowVisible(h)
                && Native.ClassName(h).Contains("Edit", StringComparison.OrdinalIgnoreCase)
                && Native.ReadText(h).Contains("ROI must not edit this line", StringComparison.Ordinal));
            var before = Native.ReadText(textBox);
            if (!System.Text.RegularExpressions.Regex.IsMatch(before, @"\\pos\(350(?:\.0+)?,360(?:\.0+)?\)"))
                throw new InvalidOperationException("Missing direct static edit: " + before);
            Drag(canvas, new(350, 345), [], new(360, 345), false);
            WaitButton("Reset layout");
            PlaneMode(main, "Static perspective");
            WaitButton("Redraw");
            LoseFocusDuringDrag(canvas, new(350, 345), new(410, 345));
            Drag(canvas, new(350, 345), [], new(370, 345), false);
            Drag(canvas, new(370, 345), [], new(380, 345), false);
            if (UiaDriver.FindEnabledInvokableButton(main, "Apply perspective") != null || Native.Children(mainHwnd).Any(h => Native.IsWindowVisible(h) && Native.Title(h) is "Tracking coverage" or "Apply tracking"))
                throw new InvalidOperationException("A temporary static draft must not authorize whole-line Apply");
            if (Native.ReadText(textBox) != before)
                throw new InvalidOperationException("Switching to a static draft changed the document");
            PlaneMode(main, "Motion Track");
            WaitButton("Reset layout");
            Native.Mouse(canvas, 0x0201, new(250, 110), 1);
            RequireCapture(canvas, false);
            Native.Mouse(canvas, 0x0202, new(250, 110), 0);
            SelectPlaneObject(mainHwnd, "Sample region");
            Drag(canvas, new(250, 110), [], new(260, 110), false);
            SelectPlaneObject(mainHwnd, "Text box");
            WaitButton("Apply tracking");
            if (Native.ReadText(textBox) != before) throw new InvalidOperationException("Preview changed the active line");
            Click("Apply tracking");
            WaitButton("Apply tracking");
            var written = Native.ReadText(textBox);
            if (!System.Text.RegularExpressions.Regex.IsMatch(written, @"\\pos\(360(?:\.0+)?,360(?:\.0+)?\)"))
                throw new InvalidOperationException("Tracked position lost the static translation: " + written);
            ObservedWindowsCommand.PostMenuCommand(mainHwnd, app.Id, staticUndo);
            WaitButton("Update layout");
            if (Native.ReadText(textBox) != before) throw new InvalidOperationException("Undo tracking must restore the static edit");
            ObservedWindowsCommand.PostMenuCommand(mainHwnd, app.Id, staticUndo);
            var deadlineUndo = Stopwatch.GetTimestamp() + 5 * Stopwatch.Frequency;
            while (Native.Title(mainHwnd).TrimStart().StartsWith('*'))
                if (Stopwatch.GetTimestamp() >= deadlineUndo || app.WaitForExit(50)) throw new TimeoutException("Undo static edit");
            if (Native.ReadText(textBox) != @"{\pos(320,360)}ROI must not edit this line") throw new InvalidOperationException("Undo static edit must restore the original text");
            UiaDriver.RequestCleanClose(app, TimeSpan.FromSeconds(15));
            File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { toolbar, before, written, passed = true }));
            return 0;
        }
        if (args[4] == "--unbind")
        {
            WaitButton("Apply tracking");
            foreach (var (answer, last) in new[] { ("No", false), ("Yes", false), ("Yes", true) })
            {
                if (answer == "No") PlaneCommand("unbind");
                else Click("Unbind...");
                var dialog = WaitDialog(app, "Motion Track");
                // Native Yes/No labels use the Windows display language.
                var id = answer == "No" ? "7" : "6";
                var button = UiaDriver.FindEnabledInvokableButtonByAutomationId(dialog, "CommandButton_" + id, answer)
                    ?? UiaDriver.FindEnabledInvokableButtonByAutomationId(dialog, id, answer)
                    ?? throw new InvalidOperationException("Missing unbind confirmation choice " + answer);
                var handle = new nint(dialog.Current.NativeWindowHandle);
                UiaDriver.Invoke(button);
                WaitForDialogClose(handle, app);
                if (answer == "No")
                {
                    WaitButton("Apply tracking");
                    WaitButton("Unbind...");
                }
                else
                {
                    WaitButton("Start tracking");
                    PlaneMode(main, "Motion Track", false);
                    var visible = Native.Children(mainHwnd).Where(Native.IsWindowVisible).Select(Native.Title).ToArray();
                    if (Native.Send(PlaneControl(mainHwnd, "Sample region"), 0x00F0, 0, 0) != 1 ||
                        visible.Any(title => title is "Redraw" or "Apply tracking") || visible.Contains("Tracking coverage") == last)
                        throw new InvalidOperationException("Unbind must return to sampling and retain coverage only for a remaining group");
                    if (!last)
                    {
                        PlaneCommand("next-line");
                        SelectPlaneObject(mainHwnd, "Text box");
                        WaitButton("Apply tracking");
                    }
                }
                if (!original.SequenceEqual(File.ReadAllBytes(fixture)) || Native.Title(mainHwnd).TrimStart().StartsWith('*'))
                    throw new InvalidOperationException("Changing track membership edited the subtitle document");
            }
            UiaDriver.RequestCleanClose(app, TimeSpan.FromSeconds(15));
            File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { toolbar, passed = true }));
            return 0;
        }
        WaitButton("Apply tracking");
        int expectedDigits = 2;
        foreach (var action in new[] { "Cancel", "OK", "OK" })
        {
            PlaneCommand("settings");
            var draft = WaitDialog(app, "Output settings");
            var fields = draft.FindAll(TreeScope.Descendants, Condition.TrueCondition).Cast<AutomationElement>().ToArray();
            if (fields.Any(e => e.Current.Name is "ROI X" or "Template refresh")) throw new InvalidOperationException("Output exposed sampling options");
            var output = new nint(fields.Single(e => e.Current.ControlType == ControlType.ComboBox).Current.NativeWindowHandle);
            var deviation = fields.Single(e => e.Current.ControlType == ControlType.Spinner && e.Current.Name != "Position decimals");
            foreach (var key in new[] { 0x23, 0x24 })
            {
                Native.Send(output, 0x0100, key, 1);
                Native.Send(output, 0x0101, key, 1);
                if (deviation.Current.IsEnabled != (key == 0x24)) throw new InvalidOperationException("Output mode did not update deviation availability");
            }
            var precision = (RangeValuePattern)fields.Single(e => e.Current.ControlType == ControlType.Spinner && e.Current.Name == "Position decimals").GetCurrentPattern(RangeValuePattern.Pattern);
            if (precision.Current.Value != expectedDigits) throw new InvalidOperationException("Unexpected output precision");
            var requested = expectedDigits == 2 ? 5 : 2;
            precision.SetValue(requested);
            if (precision.Current.Value != requested) throw new InvalidOperationException("Output precision did not change");
            if (action == "OK") expectedDigits = requested;
            CloseSettings(draft, app, action);
            WaitButton("Apply tracking");
        }
        foreach (bool save in new[] { false, true })
        {
            SelectPlaneObject(mainHwnd, "Sample region");
            PlaneCommand("settings");
            var draft = WaitDialog(app, "Tracking settings");
            var fields = draft.FindAll(TreeScope.Descendants, Condition.TrueCondition).Cast<AutomationElement>().ToArray();
            RangeValuePattern Number(string name) => (RangeValuePattern)fields.Single(e => e.Current.ControlType == ControlType.Spinner && e.Current.Name == name).GetCurrentPattern(RangeValuePattern.Pattern);
            if (Number("ROI X").Current.Value != 200)
                throw new InvalidOperationException("Export changed accepted settings");
            Number("ROI X").SetValue(150);
            ((TogglePattern)fields.Single(e => e.Current.Name == "Template refresh" && e.Current.ControlType == ControlType.CheckBox).GetCurrentPattern(TogglePattern.Pattern)).Toggle();
            CloseSettings(draft, app, "Export debug data...");
            const string title = "Export Motion Track debug data";
            var confirm = WaitDialog(app, title);
            var id = save ? "6" : "7";
            var choice = UiaDriver.FindEnabledInvokableButtonByAutomationId(confirm, "CommandButton_" + id, id)
                ?? UiaDriver.FindEnabledInvokableButtonByAutomationId(confirm, id, id)
                ?? throw new InvalidOperationException("Missing export confirmation");
            var confirmWindow = new nint(confirm.Current.NativeWindowHandle);
            UiaDriver.Invoke(choice);
            WaitForDialogClose(confirmWindow, app);
            if (save)
            {
                var picker = WaitDialog(app, title);
                var pickerWindow = new nint(picker.Current.NativeWindowHandle);
                var file = Path.Combine(artifacts, "accepted.json");
                var edit = picker.FindAll(TreeScope.Descendants, new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Edit))
                    .Cast<AutomationElement>().Single(e => e.TryGetCurrentPattern(ValuePattern.Pattern, out var pattern) && ((ValuePattern)pattern).Current.Value.Contains("motion-track-debug"));
                var value = (ValuePattern)edit.GetCurrentPattern(ValuePattern.Pattern);
                value.SetValue(file);
                if (value.Current.Value != file) throw new InvalidOperationException("File picker did not accept the export path");
                var saveButton = UiaDriver.FindEnabledInvokableButtonByAutomationId(picker, "1", "Save") ?? throw new InvalidOperationException("Missing save button");
                ObservedWindowsCommand.PostButtonClick(new nint(saveButton.Current.NativeWindowHandle), app.Id);
                WaitForDialogClose(pickerWindow, app);
                WaitButton("Start tracking");
                using var bundle = JsonDocument.Parse(File.ReadAllText(file));
                if (bundle.RootElement.GetProperty("input").GetProperty("options").GetProperty("position_decimals").GetInt32() != 2 ||
                    bundle.RootElement.GetProperty("tracking").GetProperty("roi").GetProperty("x").GetInt32() != 200)
                    throw new InvalidOperationException("Debug bundle included unconfirmed edits");
            }
            SelectPlaneObject(mainHwnd, "Text box");
            WaitButton("Apply tracking");
        }
        PlaneCommand("repair");
        var range = WaitDialog(app, "Repair range");
        var cancel = UiaDriver.FindEnabledInvokableButton(range, "Cancel") ?? throw new InvalidOperationException("Missing range cancellation");
        ObservedWindowsCommand.PostButtonClick(new nint(cancel.Current.NativeWindowHandle), app.Id);
        WaitButton("Range");
        var timeline = Native.Children(mainHwnd).Single(h => Native.IsWindowVisible(h) && Native.Title(h) == "Tracking coverage");
        if (!Native.GetClientRect(timeline, out var bounds) || bounds.Right < 100)
            throw new InvalidOperationException("Tracking coverage has no usable width");
        var left = new Point(bounds.Right / 4, bounds.Bottom / 2);
        var right = new Point(bounds.Right * 3 / 4, bounds.Bottom / 2);
        PlaneCommand("timeline");
        var focusDeadline = Stopwatch.GetTimestamp() + 5 * Stopwatch.Frequency;
        while (Native.Focus(timeline) != timeline)
            if (Stopwatch.GetTimestamp() >= focusDeadline || app.WaitForExit(50)) throw new TimeoutException("Timeline focus command failed");
        Native.Mouse(timeline, 0x0201, left, 1);
        RequireCapture(timeline, true);
        Native.Send(timeline, 0x0100, 0x1b, 1);
        RequireCapture(timeline, false);
        LoseFocusDuringDrag(timeline, left, right);
        WaitButton("Range");
        Drag(timeline, right, [], left, false);
        WaitButton("End repair");
        var token = Guid.NewGuid().ToString("N");
        File.WriteAllText(Path.Combine(host, "wx-boundary-request.json"), JsonSerializer.Serialize(new {
            sequence = 1, token, kind = "plane-timeline-keys", canvas_identity = (long)canvas, x = 0, y = 0
        }));
        Native.Send(mainHwnd, 0x0111, 0x7FF6, 0);
        using var receipt = JsonDocument.Parse(File.ReadAllText(Path.Combine(host, "wx-boundary-1.json")));
        if (receipt.RootElement.GetProperty("status").GetString() != "dispatched" || receipt.RootElement.GetProperty("token").GetString() != token ||
            receipt.RootElement.GetProperty("assertions").GetArrayLength() != 0)
            throw new InvalidOperationException(receipt.RootElement.ToString());
        WaitButton("End repair");
        ScreenCapture.SaveWindowPng(main, Path.Combine(artifacts, "repair-range.png"));
        Drag(canvas, new(320, 345), [], new(330, 345), false);
        Click("Undo repair");
        Click("End repair");
        WaitButton("Range");
        if (UiaDriver.FindEnabledInvokableButton(main, "Undo repair") != null || Native.Title(mainHwnd).TrimStart().StartsWith('*'))
            throw new InvalidOperationException("Undo repair must clear the only repair without editing subtitles");
        Click("Lock view");
        WaitButton("Unlock view");
        LoseFocusDuringDrag(canvas, new(320, 360), new(320, 280));
        WaitButton("Apply tracking");
        Drag(canvas, new(320, 360), [], new(320, 280), false);
        if (!Native.Children(mainHwnd).Any(h => Native.IsWindowVisible(h) && Native.Title(h).Contains("convex", StringComparison.OrdinalIgnoreCase)))
            throw new InvalidOperationException("Inverting the bottom edge must explain why the edit was rejected");
        WaitButton("Unlock view");
        if (UiaDriver.FindEnabledInvokableButton(main, "Apply tracking") != null)
            throw new InvalidOperationException("Invalid outline must disable Apply");
        Drag(canvas, new(320, 280), [], new(320, 370), false);
        WaitButton("Apply tracking");
        Drag(canvas, new(320, 345), [new(325, 340)], new(332, 335), false);
        WaitButton("Reset layout");
        WaitButton("Apply tracking");
        ScreenCapture.SaveWindowPng(main, Path.Combine(artifacts, "tracked-outline.png"));
        Click("Reset layout");
        SelectPlaneObject(mainHwnd, "Sample region");
        WaitButton("Start tracking");
        SelectPlaneObject(mainHwnd, "Text box");
        if (!original.SequenceEqual(File.ReadAllBytes(fixture)) || Native.Title(mainHwnd).TrimStart().StartsWith('*'))
            throw new InvalidOperationException("Preview changed the subtitle document");
        var editor = Native.Children(mainHwnd).Single(h => Native.IsWindowVisible(h)
            && Native.ClassName(h).Contains("Edit", StringComparison.OrdinalIgnoreCase)
            && Native.ReadText(h).Contains("ROI must not edit this line", StringComparison.Ordinal));
        var initial = Native.ReadText(editor);
        var undo = ObservedWindowsCommand.FindMenuCommand(mainHwnd, app.Id, "Edit", "Nothing to undo");
        Native.Send(editor, 0x00B1, initial.Length, initial.Length);
        foreach (char ch in "XYZ") Native.Send(editor, 0x0102, ch, 1);
        var translated = Native.ReadText(editor);
        if (translated != initial + "XYZ")
            throw new InvalidOperationException($"Expected the translation to end with XYZ, got '{translated}'");
        WaitButton("Apply tracking");
        if (UiaDriver.FindEnabledInvokableButton(main, "Update layout") != null)
            throw new InvalidOperationException("A text edit must refresh the layout automatically");
        SelectPlaneObject(mainHwnd, "Sample region");
        Choose("Both", 0x24);
        WaitButton("Restore last track");
        SelectPlaneObject(mainHwnd, "Text box");
        if (UiaDriver.FindEnabledInvokableButton(main, "Apply tracking") != null)
            throw new InvalidOperationException("A different direction must disable Apply");
        SelectPlaneObject(mainHwnd, "Sample region");
        Click("Restore last track");
        SelectPlaneObject(mainHwnd, "Text box");
        WaitButton("Apply tracking");
        SelectPlaneObject(mainHwnd, "Sample region");
        Choose("Position only", 0x23);
        WaitButton("Restore last track");
        SelectPlaneObject(mainHwnd, "Text box");
        if (UiaDriver.FindEnabledInvokableButton(main, "Apply tracking") != null)
            throw new InvalidOperationException("A different model must disable Apply");
        SelectPlaneObject(mainHwnd, "Sample region");
        Click("Restore last track");
        SelectPlaneObject(mainHwnd, "Text box");
        WaitButton("Apply tracking");
        ObservedWindowsCommand.PostMenuCommand(mainHwnd, app.Id, undo);
        WaitButton("Update layout");
        if (Native.ReadText(editor) != initial) throw new InvalidOperationException("Undo did not restore the translation");
        UiaDriver.RequestCleanClose(app, TimeSpan.FromSeconds(15));
        File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { toolbar, passed = true }));
        return 0;
    }
    Roi previous = new(40, 30, 24, 16);
    foreach (var kind in new[] { "band", "move", "resize-crossing", "resize-no-motion", "resize-return" })
    {
        Roi? reference = null;
        foreach (var terminalMotion in kind == "resize-no-motion" ? new[] { false } : new[] { true, false })
        {
            var label = kind + (terminalMotion ? "-reference" : "-release-gap");
            var dialog = OpenSettings(main, app);
            var initial = ReadRoi(dialog, artifacts);
            CloseSettings(dialog, app);
            if (inspect) { UiaDriver.RequestCleanClose(app, TimeSpan.FromSeconds(10)); return 2; }
            if (initial != previous)
                throw new InvalidOperationException($"{label}: settings lost ROI {previous}: {initial}");
            if (initial != new Roi(40, 30, 24, 16))
                Drag(canvas, new(40, 30), [], new(64, 46), false);
            if (kind != "band")
                Drag(canvas, new(100, 80), [new(140, 110), new(165, 125)], new(220, 160), true);
            var expected = kind switch
            {
                "band" => new Roi(100, 80, 120, 80),
                "move" => new Roi(190, 160, 120, 80),
                "resize-crossing" => new Roi(80, 50, 20, 30),
                _ => new Roi(100, 80, 120, 80),
            };
            if (kind == "band") Drag(canvas, new(100, 80), [new(140, 110), new(165, 125)], new(220, 160), terminalMotion);
            else if (kind == "move") Drag(canvas, new(160, 120), [new(200, 160), new(215, 175)], new(250, 200), terminalMotion);
            else if (kind == "resize-crossing") Drag(canvas, new(220, 160), [new(230, 170), new(180, 120)], new(80, 50), terminalMotion);
            else if (kind == "resize-no-motion") Drag(canvas, new(218, 158), [], new(218, 158), false);
            else Drag(canvas, new(220, 160), [new(250, 190), new(260, 200)], new(220, 160), terminalMotion);
            dialog = OpenSettings(main, app);
            var actual = ReadRoi(dialog, artifacts);
            previous = actual;
            ScreenCapture.SaveWindowPng(dialog, Path.Combine(artifacts, label + "-dialog.png"));
            ScreenCapture.SaveWindowPng(main, Path.Combine(artifacts, label + "-main.png"));
            if (terminalMotion) reference = actual;
            var passed = actual == expected && (terminalMotion || kind == "resize-no-motion" || actual == reference);
            outcomes.Add(new { scenario = label, initial, expected, actual, reference, capture_released = Native.Capture(canvas) == 0, passed });
            if (!passed) failures.Add($"{label}: expected {expected}, actual {actual}");
            CloseSettings(dialog, app);
        }
    }

    Drag(canvas, new(40, 30), [], new(64, 46), false);
    Drag(canvas, new(100, 80), [new(140, 110)], new(220, 160), true);
    Native.Mouse(canvas, 0x0200, new(160, 120), 0);
    Native.Mouse(canvas, 0x0201, new(160, 120), 1);
    RequireCapture(canvas, true);
    Native.Mouse(canvas, 0x0200, new(175, 135), 1);
    var beforeDrag = new Roi(100, 80, 120, 80);
    RequireCapture(canvas, true);
    Native.Send(canvas, 0x001F, 0, 0);
    RequireCapture(canvas, false);
    Native.Mouse(canvas, 0x0202, new(400, 300), 0);
    Native.Mouse(canvas, 0x0200, new(430, 330), 0);
    var cancelDialog = OpenSettings(main, app);
    var afterCancel = ReadRoi(cancelDialog, artifacts);
    var cancelPassed = afterCancel == beforeDrag;
    outcomes.Add(new { scenario = "capture-cancel-no-fabricated-endpoint", beforeDrag, afterCancel, passed = cancelPassed });
    if (!cancelPassed) failures.Add("Capture cancellation did not restore the pre-gesture ROI");
    ScreenCapture.SaveWindowPng(cancelDialog, Path.Combine(artifacts, "cancel-dialog.png"));
    CloseSettings(cancelDialog, app);

    bool HasSizeWarning() => Native.Children(mainHwnd).Any(h => Native.IsWindowVisible(h)
        && Native.Title(h).Contains("at least 8 pixels", StringComparison.OrdinalIgnoreCase));
    Native.Mouse(canvas, 0x0201, new(220, 120), 5); // MK_SHIFT | MK_LBUTTON
    RequireCapture(canvas, true);
    Native.Mouse(canvas, 0x0200, new(240, 120), 5);
    Native.Mouse(canvas, 0x0200, new(105, 120), 5);
    RequireCapture(canvas, true);
    if (!HasSizeWarning()) failures.Add("A rejected quad edge must explain the minimum size");
    Native.Mouse(canvas, 0x0200, new(250, 120), 5);
    if (HasSizeWarning()) failures.Add("A valid edit must clear the size warning");
    Native.Mouse(canvas, 0x0200, new(105, 120), 5);
    Native.Send(canvas, 0x001F, 0, 0);
    RequireCapture(canvas, false);
    Native.Mouse(canvas, 0x0202, new(105, 120), 0);
    if (HasSizeWarning()) failures.Add("Cancellation must clear the size warning");
    var restored = OpenSettings(main, app);
    if (ReadRoi(restored, artifacts) != beforeDrag) failures.Add("Cancelling a rejected edit did not restore the ROI");
    CloseSettings(restored, app);
    ObservedWindowsCommand.FindMenuCommand(mainHwnd, app.Id, "Edit", "Nothing to undo");

    app.Refresh();
    if (app.MainWindowTitle.TrimStart().StartsWith("*", StringComparison.Ordinal) || !original.SequenceEqual(File.ReadAllBytes(fixture)))
        failures.Add("ROI input modified subtitles");
    UiaDriver.RequestCleanClose(app, TimeSpan.FromSeconds(15));
    var providerLog = Directory.GetFiles(Path.Combine(profile, "user", "log"), "*.ndjson")
        .SelectMany(File.ReadLines).Select(line => JsonDocument.Parse(line)).ToArray();
    try
    {
        var selected = providerLog.Select(d => d.RootElement).Where(e =>
            e.TryGetProperty("section", out var section) && section.GetString() == "subtitle/provider/select")
            .Select(e => e.GetProperty("message").GetString()).Where(m => m?.StartsWith("Selected subtitles provider: ", StringComparison.Ordinal) == true).Distinct().ToArray();
        if (selected.Length != 1 || selected[0] != "Selected subtitles provider: " + provider)
            failures.Add("Requested subtitle provider was not selected exactly");
    }
    finally { foreach (var document in providerLog) document.Dispose(); }
    File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { provider, toolbar, outcomes, failures, passed = failures.Count == 0 }, new JsonSerializerOptions { WriteIndented = true }));
    foreach (var failure in failures) Console.Error.WriteLine(failure);
    return failures.Count == 0 ? 0 : 1;
}
catch (Exception error)
{
    if (app is { HasExited: false })
        foreach (var window in Native.TopWindows(app.Id).Where(Native.IsWindowVisible))
            Console.Error.WriteLine($"Open window: {Native.ClassName(window)} {Native.Title(window)}");
    File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { toolbarOnly, toolbar, outcomes, error = error.Message, passed = false }, new JsonSerializerOptions { WriteIndented = true }));
    Console.Error.WriteLine(error);
    return 1;
}
finally
{
    if (app is { HasExited: false })
    {
        app.Kill(entireProcessTree: true);
        app.WaitForExit(5000);
    }
    app?.Dispose();
}

static nint PlaneControl(nint main, string label) => Native.Children(main).Single(h =>
    Native.IsWindowVisible(h) && Native.ClassName(h) == "Button" && Native.Title(h) == label);

static void PlaneMode(AutomationElement main, string label, bool select = true)
{
    var button = main.FindAll(TreeScope.Descendants, new PropertyCondition(AutomationElement.NameProperty, label))
        .Cast<AutomationElement>().Single(e => !e.Current.IsOffscreen && TreeWalker.ControlViewWalker.GetParent(e)?.Current.ControlType == ControlType.ToolBar);
    var toolbar = new nint(TreeWalker.ControlViewWalker.GetParent(button).Current.NativeWindowHandle);
    var id = int.Parse(System.Text.RegularExpressions.Regex.Match(button.Current.AutomationId, @"(\d+)$").Value, CultureInfo.InvariantCulture);
    if (select)
    {
        var bounds = button.Current.BoundingRectangle;
        var point = new Point((int)(bounds.Left + bounds.Width / 2), (int)(bounds.Top + bounds.Height / 2));
        if (!Native.ScreenToClient(toolbar, ref point)) throw new InvalidOperationException("Invalid subtool rectangle");
        Native.Mouse(toolbar, 0x0201, point, 1);
        Native.Mouse(toolbar, 0x0202, point, 0);
    }
    if ((Native.Send(toolbar, 0x0412, id, 0) & 1) == 0) throw new InvalidOperationException(label + " is not checked");
}

static void SelectPlaneObject(nint main, string label)
{
    var control = PlaneControl(main, label == "Sample region" ? "Sample" : label);
    Native.Send(control, 0x00F5, 0, 0);
    control = PlaneControl(main, label == "Text box" ? "All frames" : label);
    if (Native.Send(control, 0x00F0, 0, 0) != 1) throw new InvalidOperationException(label + " was not selected");
}

static void ActivateTracking(AutomationElement main, Process app, List<ToolbarAttempt> toolbar, bool invoke = false, nint layoutCanvas = 0)
{
    nint VisibleDialog() => Native.TopWindows(app.Id).FirstOrDefault(h => Native.IsWindowVisible(h) && Native.Title(h) == "Motion Track");
    if (VisibleDialog() != 0)
        throw new InvalidOperationException("Motion Track was already visible before toolbar Invoke");

    var command = main.FindAll(TreeScope.Descendants, Condition.TrueCondition).Cast<AutomationElement>()
        .FirstOrDefault(e => e.Current.Name.Contains("Track motion on the video", StringComparison.OrdinalIgnoreCase)
            && e.TryGetCurrentPattern(InvokePattern.Pattern, out _))
        ?? throw new InvalidOperationException("Motion Track toolbar command is unavailable");
    var parent = TreeWalker.ControlViewWalker.GetParent(command);
    var button = command.Current;
    var attempt = new ToolbarAttempt(button.Name, button.AutomationId, button.ProcessId, button.IsEnabled,
        button.IsOffscreen, button.ControlType.ProgrammaticName, parent?.Current.ControlType.ProgrammaticName,
        invoke ? "Invoke" : "Mouse");
    toolbar.Add(attempt);
    if (button.ControlType != ControlType.Button || parent?.Current.ControlType != ControlType.ToolBar
        || button.ProcessId != app.Id || !button.IsEnabled || button.IsOffscreen)
        throw new InvalidOperationException("Motion Track requires a visible enabled toolbar button in the test process");
    var hwnd = new nint(parent.Current.NativeWindowHandle);
    var bounds = button.BoundingRectangle;
    if (hwnd == 0 || Native.ClassName(hwnd) != "ToolbarWindow32" || parent.Current.ProcessId != app.Id
        || bounds.IsEmpty || bounds.Width <= 0 || bounds.Height <= 0)
        throw new InvalidOperationException("Invalid native Motion Track toolbar or button bounds");
    var point = new Point((int)(bounds.Left + bounds.Width / 2), (int)(bounds.Top + bounds.Height / 2));
    attempt.CenterHitsToolbar = Native.WindowFromPoint(point) == hwnd;
    if (invoke)
        UiaDriver.Invoke(command);
    else
    {
        if (!Native.ScreenToClient(hwnd, ref point) || !Native.GetClientRect(hwnd, out var client)
            || point.X < 0 || point.X >= client.Right || point.Y < 0 || point.Y >= client.Bottom)
            throw new InvalidOperationException("Motion Track button center is outside the toolbar");
        Native.Mouse(hwnd, 0x0200, point, 0);
        Native.Mouse(hwnd, 0x0201, point, 1);
        Native.Mouse(hwnd, 0x0202, point, 0);
    }
    attempt.InputReturned = true;
    var deadline = Stopwatch.GetTimestamp() + 10 * Stopwatch.Frequency;
    bool added = false;
    while (Stopwatch.GetTimestamp() < deadline)
    {
        if (!added && UiaDriver.FindEnabledInvokableButton(main, "Redraw") != null) {
            var root = new nint(main.Current.NativeWindowHandle);
            PlaneMode(main, "Static perspective", select: false);
            if (Native.Children(root).Any(h => Native.IsWindowVisible(h) && Native.Title(h) is "Start tracking" or "Sample region" or "Tracking coverage"))
                throw new InvalidOperationException("Static entry exposed tracking controls");
            if (layoutCanvas != 0) {
                Drag(layoutCanvas, new(320, 345), [], new(350, 345), false);
                if (!Native.Title(root).TrimStart().StartsWith('*'))
                    throw new InvalidOperationException("Static layout was not ready before tracking");
            }
            PlaneMode(main, "Motion Track");
            if (Native.Send(PlaneControl(root, "Sample region"), 0x00F0, 0, 0) != 1 ||
                Native.Children(root).Any(h => Native.IsWindowVisible(h) && Native.Title(h) is "Apply perspective" or "Apply tracking" or "Redraw"))
                throw new InvalidOperationException("Sampling exposed unrelated controls");
            added = true;
        }
        if (VisibleDialog() != 0) throw new InvalidOperationException("Tracking activated the retired dialog");
        var buttonOnBar = UiaDriver.FindEnabledInvokableButton(main, "Start tracking");
        if (buttonOnBar is not null) {
            attempt.TrackingButtonHandle = buttonOnBar.Current.NativeWindowHandle;
            return;
        }
        if (app.WaitForExit(50)) throw new InvalidOperationException("Aegisub exited while opening Motion Track");
    }
    throw new TimeoutException($"Motion Track toolbar {attempt.Method} returned but the tracking bar did not open");
}

static AutomationElement OpenSettings(AutomationElement main, Process app)
{
    var hwnd = new nint(main.Current.NativeWindowHandle);
    if (UiaDriver.FindEnabledInvokableButton(main, "Tracking settings") is { } button)
        ObservedWindowsCommand.PostButtonClick(new nint(button.Current.NativeWindowHandle), app.Id);
    else
        ObservedWindowsCommand.PostMenuCommand(hwnd, app.Id, ObservedWindowsCommand.FindMenuCommand(hwnd, app.Id, "Plane Test", "settings"));
    return WaitDialog(app, "Tracking settings");
}

static AutomationElement WaitDialog(Process app, string title)
{
    var deadline = Stopwatch.GetTimestamp() + 5 * Stopwatch.Frequency;
    while (Stopwatch.GetTimestamp() < deadline) {
        var handle = Native.TopWindows(app.Id).FirstOrDefault(h => Native.IsWindowVisible(h) && Native.Title(h) == title);
        if (handle != 0) {
            if (title == "Tracking settings") {
                if (Native.Children(handle).Any(h => Native.IsWindowVisible(h) && Native.Title(h) is "Try tracking" or "ROI X"))
                    throw new InvalidOperationException("Unexpected tracking settings control");
                Native.Send(PlaneControl(handle, "Advanced"), 0x00F5, 0, 0);
            }
            return AutomationElement.FromHandle(handle);
        }
        if (app.WaitForExit(50)) throw new InvalidOperationException("Aegisub exited while opening settings");
    }
    throw new TimeoutException(title + " did not open. Visible windows: " + string.Join(", ", Native.TopWindows(app.Id).Where(Native.IsWindowVisible).Select(Native.Title)));
}

static void CloseSettings(AutomationElement dialog, Process app, string action = "OK")
{
    var button = UiaDriver.FindEnabledInvokableButton(dialog, action) ?? throw new InvalidOperationException($"Settings {action} unavailable");
    var handle = new nint(dialog.Current.NativeWindowHandle);
    ObservedWindowsCommand.PostButtonClick(new nint(button.Current.NativeWindowHandle), app.Id);
    WaitForDialogClose(handle, app);
}

static void WaitForDialogClose(nint handle, Process app)
{
    var deadline = Stopwatch.GetTimestamp() + 5 * Stopwatch.Frequency;
    while (Native.IsWindowVisible(handle))
    {
        if (Stopwatch.GetTimestamp() >= deadline) throw new TimeoutException("Motion Track dialog remained visible after the button click");
        if (app.WaitForExit(50)) throw new InvalidOperationException("Aegisub exited while closing Motion Track");
    }
}

static Roi ReadRoi(AutomationElement dialog, string artifacts)
{
    var elements = dialog.FindAll(TreeScope.Descendants, Condition.TrueCondition).Cast<AutomationElement>().ToArray();
    File.WriteAllText(Path.Combine(artifacts, "roi-uia-latest.json"), JsonSerializer.Serialize(elements.Select(e => new
    {
        name = e.Current.Name,
        control_type = e.Current.ControlType.ProgrammaticName,
        class_name = e.Current.ClassName,
        rect = e.Current.BoundingRectangle.IsEmpty ? null : new { left = e.Current.BoundingRectangle.Left, top = e.Current.BoundingRectangle.Top, width = e.Current.BoundingRectangle.Width, height = e.Current.BoundingRectangle.Height },
        patterns = e.GetSupportedPatterns().Select(p => p.ProgrammaticName).ToArray(),
        value = e.TryGetCurrentPattern(RangeValuePattern.Pattern, out var range) ? ((RangeValuePattern)range).Current.Value.ToString(System.Globalization.CultureInfo.InvariantCulture) : UiaDriver.ReadElementState(e).Value,
    }), new JsonSerializerOptions { WriteIndented = true }));
    ScreenCapture.SaveWindowPng(dialog, Path.Combine(artifacts, "roi-dialog-latest.png"));
    int Read(string name)
    {
        var spinner = elements.Single(e => e.Current.Name == name && e.Current.ControlType == ControlType.Spinner);
        var value = ((RangeValuePattern)spinner.GetCurrentPattern(RangeValuePattern.Pattern)).Current.Value;
        if (value != Math.Truncate(value)) throw new InvalidOperationException($"{name}: non-integral ROI value");
        return checked((int)value);
    }
    return new(Read("ROI X"), Read("ROI Y"), Read("ROI W"), Read("ROI H"));
}

static void LoseFocusDuringDrag(nint canvas, Point start, Point end)
{
    Native.Mouse(canvas, 0x0201, start, 1);
    RequireCapture(canvas, true);
    Native.Mouse(canvas, 0x0200, end, 1);
    Native.Send(canvas, 0x0008, 0, 0); // WM_KILLFOCUS
    RequireCapture(canvas, false);
    Native.Mouse(canvas, 0x0202, end, 0);
}

static void Drag(nint canvas, Point start, Point[] motions, Point end, bool terminalMotion)
{
    Native.Mouse(canvas, 0x0200, start, 0);
    Native.Mouse(canvas, 0x0201, start, 1);
    RequireCapture(canvas, true);
    foreach (var point in motions) Native.Mouse(canvas, 0x0200, point, 1);
    if (terminalMotion) Native.Mouse(canvas, 0x0200, end, 1);
    RequireCapture(canvas, true);
    Native.Mouse(canvas, 0x0202, end, 0);
    RequireCapture(canvas, false);
}

static void RequireCapture(nint canvas, bool captured)
{
    if (captured ? Native.Capture(canvas) != canvas : Native.Capture(canvas) != 0)
        throw new InvalidOperationException(captured ? "ROI input did not retain capture" : "ROI input did not release capture");
}

sealed record ToolbarAttempt(string Name, string AutomationId, int ProcessId, bool IsEnabled, bool IsOffscreen,
    string type, string? parent, string Method)
{
    public bool? CenterHitsToolbar { get; set; }
    public bool InputReturned { get; set; }
    public long? TrackingButtonHandle { get; set; }
}

readonly record struct Point(int X, int Y);
sealed record Roi(int X, int Y, int W, int H);
static class Native
{
    public static void Mouse(nint window, uint message, Point p, int keys) => Send(window, message, keys, (nint)((p.Y << 16) | (p.X & 0xffff)));
    public static nint Send(nint window, uint message, nint wParam, nint lParam)
    {
        if (SendMessageTimeout(window, message, wParam, lParam, 3, 3000, out var result) == 0)
            throw new TimeoutException($"Native input timed out: {message:X}");
        return result;
    }
    public static string ClassName(nint window)
    {
        var text = new StringBuilder(256);
        GetClassName(window, text, text.Capacity);
        return text.ToString();
    }
    public static List<nint> Children(nint parent)
    {
        var children = new List<nint>();
        EnumChildWindows(parent, (window, _) => { children.Add(window); return true; }, 0);
        return children;
    }
    public static List<nint> TopWindows(int pid)
    {
        var windows = new List<nint>();
        EnumWindows((window, _) => { GetWindowThreadProcessId(window, out var owner); if (owner == pid) windows.Add(window); return true; }, 0);
        return windows;
    }
    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW", CharSet = CharSet.Unicode)]
    static extern nint GetText(nint window, uint message, nint capacity, StringBuilder text, uint flags, uint timeout, out nint result);
    public static string ReadText(nint window)
    {
        var text = new StringBuilder(512);
        if (GetText(window, 0x000D, text.Capacity, text, 3, 3000, out _) == 0)
            throw new TimeoutException("Could not read native edit control");
        return text.ToString();
    }
    public static string Title(nint window)
    {
        var text = new StringBuilder(512);
        GetWindowText(window, text, text.Capacity);
        return text.ToString();
    }
    public static nint Capture(nint canvas) => State(canvas).Capture;
    public static nint Focus(nint canvas) => State(canvas).Focus;
    static GuiThreadInfo State(nint canvas)
    {
        var state = new GuiThreadInfo { Size = (uint)Marshal.SizeOf<GuiThreadInfo>() };
        if (!GetGUIThreadInfo(GetWindowThreadProcessId(canvas, out _), ref state))
            throw new InvalidOperationException("Could not read GUI capture");
        return state;
    }
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] struct GuiThreadInfo { public uint Size, Flags; public nint Active, Focus, Capture, MenuOwner, MoveSize, Caret; public Rect CaretRect; }
    delegate bool EnumProc(nint window, nint parameter);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(nint parent, EnumProc callback, nint parameter);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc callback, nint parameter);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(nint window, StringBuilder text, int count);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(nint window, StringBuilder text, int count);
    [DllImport("user32.dll")] public static extern nint WindowFromPoint(Point point);
    [DllImport("user32.dll")] public static extern bool ScreenToClient(nint window, ref Point point);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(nint window);
    [DllImport("user32.dll")] public static extern bool GetClientRect(nint window, out Rect rect);
    [DllImport("user32.dll")] public static extern bool ShowWindow(nint window, int command);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(nint window, nint insertAfter, int x, int y, int width, int height, uint flags);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(nint window, out uint process);
    [DllImport("user32.dll")] static extern bool GetGUIThreadInfo(uint thread, ref GuiThreadInfo state);
    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW")] static extern nint SendMessageTimeout(nint window, uint message, nint wParam, nint lParam, uint flags, uint timeout, out nint result);
}
