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

if (args.Length is < 3 or > 5 || (args.Length == 5 && args[4] is not ("--draft-detached" or "--draft-history" or "--inspect" or "--toolbar-only" or "--toolbar-native" or "--track" or "--layout-first" or "--unbind" or "--autohide" or "--fade" or "--blur" or "--missing")))
{
    Console.Error.WriteLine("Usage: dotnet run --file tests/gui-automation/motion-track-roi-input.cs -- EXE VIDEO ARTIFACTS [PROVIDER] [--draft-detached|--draft-history|--inspect|--toolbar-only|--toolbar-native|--track|--layout-first|--unbind|--autohide|--fade|--blur|--missing]");
    return 2;
}

var executable = Path.GetFullPath(args[0]);
var video = Path.GetFullPath(args[1]);
var artifacts = Path.GetFullPath(args[2]);
var provider = args.Length >= 4 ? args[3] : "libass";
var detached = args.Length == 5 && args[4] == "--draft-detached";
var draftHistory = detached || (args.Length == 5 && args[4] == "--draft-history");
var inspect = args.Length == 5 && args[4] == "--inspect";
var tracking = args.Length == 5 && args[4] is "--track" or "--layout-first" or "--unbind" or "--autohide" or "--fade" or "--blur" or "--missing";
var autohide = args.Length == 5 && args[4] == "--autohide";
var width = autohide ? 816 : 640;
var layoutFirst = args.Length == 5 && args[4] == "--layout-first";
var invokeToolbar = args.Length == 5 && args[4] == "--toolbar-only";
var toolbarOnly = invokeToolbar || (args.Length == 5 && args[4] == "--toolbar-native");
if (Directory.Exists(artifacts) && Directory.EnumerateFileSystemEntries(artifacts).Any())
    throw new ArgumentException("Artifacts directory must be empty");
Directory.CreateDirectory(artifacts);
return invokeToolbar ? Run(null) : PrivateDesktop.Run(args, artifacts, Run, guardDescendants: true);

int Run(PrivateDesktop? desktop)
{
    desktop?.RecordDriver();
    int? exitCode = null;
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
        File.WriteAllText(fixture, $$"""
            [Script Info]
            Title: Motion track ROI input contracts
            ScriptType: v4.00+
            PlayResX: {{width}}
            PlayResY: 480
            LayoutResX: {{width}}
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
            App = new Dictionary<string, object> { ["Language"] = "en_US", ["Auto"] = new Dictionary<string, object> { ["Check For Updates"] = false, ["Load Linked Files"] = 0 } },
            Tool = new Dictionary<string, object> {
                ["Visual"] = new { Autohide = autohide },
                ["Motion Track"] = new Dictionary<string, object> { ["Apply Mode"] = 0, ["Model"] = autohide ? 1 : 0 }
            },
            Provider = new { Video = new { FFmpegSource = new Dictionary<string, bool> { ["Prompt for Scene Change"] = false } } },
            Subtitle = new Dictionary<string, object> { ["Provider"] = provider, ["Use STC"] = !tracking },
            Video = new Dictionary<string, object> { ["Open Audio"] = false, ["Scale with DPI"] = false, ["Default Zoom"] = 7, ["Detached"] = new { Enabled = detached },
                ["Renderer"] = new { Backend = "opengl" } },
        }));
        {
            File.WriteAllText(Path.Combine(profile, "user", "hotkey.json"), """
                { "Visual Plane": { "video/tool/motion_track/timeline": ["F9"], "edit/redo": ["F8"] },
                  "Vector Drawing": { "edit/redo": ["F8"] } }
                """);
            var menus = JsonNode.Parse(File.ReadAllText(Path.Combine("src", "libresrc", "default_menu.json")))!;
            menus["main"]!.AsArray().Add(new JsonObject { ["submenu"] = "plane-test", ["text"] = "Plane Test" });
            var commands = new JsonArray();
            foreach (var action in new[] { "settings", "unbind", "repair", "timeline" })
                commands.Add(new JsonObject { ["command"] = "video/tool/motion_track/" + action, ["text"] = action });
            commands.Add(new JsonObject { ["command"] = "subtitle/save", ["text"] = "save" });
            commands.Add(new JsonObject { ["command"] = "subtitle/select/all", ["text"] = "select-all" });
            commands.Add(new JsonObject { ["command"] = "grid/line/next", ["text"] = "next-line" });
            commands.Add(new JsonObject { ["command"] = "video/zoom/100", ["text"] = "zoom-one" });
            menus["plane-test"] = commands;
            File.WriteAllText(Path.Combine(profile, "user", "menu.json"), menus.ToJsonString());
        }
        var host = Path.Combine(artifacts, "host");
        Directory.CreateDirectory(host);
        var start = new ProcessStartInfo(executable) { UseShellExecute = false, WindowStyle = ProcessWindowStyle.Minimized };
        foreach (var arg in new[] { "--gui-test", "host", "--profile-dir", profile, "--artifacts", host, "--open", fixture, "--open", video })
            start.ArgumentList.Add(arg);
        if (!toolbarOnly) start.Environment["AEGISUB_GUI_TEST_WX_ASSERTIONS"] = "1";
        if (tracking) start.Environment["AEGISUB_PERF_TRACE"] = "video,plane-editing";
        else start.Environment.Remove("AEGISUB_PERF_TRACE");
        app = desktop is null
            ? Process.Start(start) ?? throw new InvalidOperationException("Could not start Aegisub")
            : desktop.Start(start, "motion-track");
        AutomationProtocol.WaitForReadyArtifact(Path.Combine(host, "ready.json"), app, TimeSpan.FromSeconds(30));
        var main = desktop is null ? UiaDriver.WaitForMainWindow(app, TimeSpan.FromSeconds(30))
            : AutomationElement.FromHandle(desktop.MainWindow(app, 30));
        var mainHwnd = new nint(main.Current.NativeWindowHandle);
        desktop?.VerifyWindow(mainHwnd, app);
        void Close(int seconds)
        {
            var timeout = TimeSpan.FromSeconds(seconds);
            if (desktop is null)
            {
                UiaDriver.RequestCleanClose(app, timeout);
                exitCode = app.ExitCode;
            }
            else
            {
                exitCode = desktop.CloseMainWindow(app, mainHwnd, timeout);
                if (exitCode != 0) throw new InvalidOperationException($"Aegisub exited with code {exitCode}");
            }
        }
        Native.ShowWindow(mainHwnd, 4);
        if (!Native.SetWindowPos(mainHwnd, 0, 20, 20, draftHistory ? 1800 : 1400, draftHistory ? 1250 : 950, 0x0050))
            throw new InvalidOperationException("Could not position main window");
        Thread.Sleep(1200);
        if (toolbarOnly)
        {
            ActivateTracking(main, app, toolbar, desktop);
            if (Native.Children(mainHwnd).Any(h => Native.IsWindowVisible(h) && Native.Title(h) is "Sampling settings" or "Tracking settings" or "Use text bounds" or "Output settings"))
                throw new InvalidOperationException("Sampling exposed a settings dialog or suggestion");
            var defocus = PlaneControl(mainHwnd, "Defocus");
            desktop?.VerifyWindow(defocus, app);
            if (Native.Send(defocus, 0x00F0, 0, 0) != 1)
                throw new InvalidOperationException("Defocus must start on");
            Native.Send(defocus, 0x00F5, 0, 0);
            var refresh = PlaneControl(mainHwnd, "Template refresh");
            desktop?.VerifyWindow(refresh, app);
            var initialRefresh = Native.Send(refresh, 0x00F0, 0, 0) == 1;
            Native.Send(refresh, 0x00F5, 0, 0);
            if ((Native.Send(refresh, 0x00F0, 0, 0) == 1) == initialRefresh)
                throw new InvalidOperationException("Template refresh did not toggle");
            var model = Native.Children(mainHwnd).Single(h => Native.IsWindowVisible(h)
                && Native.ClassName(h) == "ComboBox" && Native.ReadText(h) == "Position only");
            desktop?.VerifyWindow(model, app);
            foreach (var key in new[] { 0x28, 0x23, 0x24 }) // Similarity, Perspective, Position only
            {
                Native.Send(model, 0x0100, key, 1);
                Native.Send(model, 0x0101, key, 1);
                if (Native.IsWindowVisible(defocus) != (key != 0x23) || Native.Send(defocus, 0x00F0, 0, 0) != 0)
                    throw new InvalidOperationException("Model switch lost or exposed Defocus");
                if (Native.IsWindowVisible(refresh) != (key == 0x24) || (Native.Send(refresh, 0x00F0, 0, 0) == 1) == initialRefresh)
                    throw new InvalidOperationException("Model switch lost the template preference or exposed an unsupported control");
            }
            Close(15);
            using var saved = JsonDocument.Parse(File.ReadAllText(Path.Combine(profile, "user", "config.json")));
            var preferences = saved.RootElement.GetProperty("Tool").GetProperty("Motion Track");
            if (preferences.GetProperty("Template Refresh").GetBoolean() != !initialRefresh)
                throw new InvalidOperationException("Accepted tracking settings did not persist");
            File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { exitCode, toolbarOnly, toolbar, passed = true }));
            return 0;
        }
        var windows = detached ? desktop!.Windows(app).Where(h => h != mainHwnd) : new[] { mainHwnd };
        var canvas = windows.SelectMany(h => Native.Children(h)).FirstOrDefault(h => Native.ClassName(h) == "wxGLCanvas" && Native.IsWindowVisible(h));
        if (canvas == 0 || !Native.GetClientRect(canvas, out var rect)) throw new InvalidOperationException("Missing video canvas");
        if (autohide && (rect.Right != width || rect.Bottom != 480))
        {
            ObservedWindowsCommand.PostMenuCommand(mainHwnd, app.Id, ObservedWindowsCommand.FindMenuCommand(mainHwnd, app.Id, "Plane Test", "zoom-one"));
            var limit = Stopwatch.GetTimestamp() + 3 * Stopwatch.Frequency;
            while (Native.GetClientRect(canvas, out rect) && (rect.Right != width || rect.Bottom != 480) && Stopwatch.GetTimestamp() < limit)
                if (app.WaitForExit(25)) throw new InvalidOperationException("Host exited during zoom");
        }
        if (!detached && (rect.Right != width || rect.Bottom != 480))
            throw new InvalidOperationException($"Expected {width}x480 at 100% zoom, observed {rect.Right}x{rect.Bottom}");
        int sequence = 0;
        void Dispatch(string kind, int x, int y)
        {
            ++sequence;
            var token = Guid.NewGuid().ToString("N");
            File.WriteAllText(Path.Combine(host, "wx-boundary-request.json"), JsonSerializer.Serialize(new {
                sequence, token, kind, canvas_identity = (long)canvas, x, y,
                left_down = false, shift_down = false, control_down = false, alt_down = false
            }));
            var path = Path.Combine(host, $"wx-boundary-{sequence}.json");
            if (draftHistory)
            {
                // Several tool switches and subtitle publications run in this request.
                if (!Native.PostMessage(mainHwnd, 0x0111, 0x7FF6, 0)) throw new InvalidOperationException("Cannot post draft probe");
                var deadline = Stopwatch.StartNew();
                while (!File.Exists(path))
                {
                    if (app.WaitForExit(50)) throw new InvalidOperationException($"Draft probe exited with {app.ExitCode}");
                    if (deadline.Elapsed >= TimeSpan.FromSeconds(15))
                        throw new TimeoutException("Draft probe pending with windows " + string.Join(", ", desktop!.Windows(app).Where(Native.IsWindowVisible).Select(Native.Title)));
                }
            }
            else Native.Send(mainHwnd, 0x0111, 0x7FF6, 0);
            using var receipt = JsonDocument.Parse(File.ReadAllText(path));
            var reply = receipt.RootElement;
            if (reply.GetProperty("status").GetString() != "dispatched" || reply.GetProperty("token").GetString() != token ||
                reply.GetProperty("assertions").GetArrayLength() != 0)
                throw new InvalidOperationException(reply.ToString());
            if (kind is "motion" or "leave" && reply.GetProperty("after").GetProperty("display_mouse_valid").GetBoolean() != (kind == "motion"))
                throw new InvalidOperationException("Unexpected canvas pointer visibility after " + kind);
        }
        if (draftHistory)
        {
            Dispatch("plane-rows", 0, 0);
            Dispatch("draft-history", 0, 0);
            Dispatch("draft-panels", 0, 0);
            Dispatch("draft-measurements", 0, 0);
            if (!original.SequenceEqual(File.ReadAllBytes(fixture)) || Native.Title(mainHwnd).TrimStart().StartsWith('*'))
                throw new InvalidOperationException("Draft history changed the saved document or modified flag");
            Close(15);
            File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { exitCode, passed = true }));
            return 0;
        }
        var failures = new List<string>();
        // The label follows the focused draft after the first menu refresh.
        var undoCommand = tracking ? ObservedWindowsCommand.FindMenuCommand(mainHwnd, app.Id, "Edit", "Nothing to undo") : 0;
        if (layoutFirst)
        {
            OpenPerspective(main);
            Drag(canvas, new(320, 345), [], new(350, 345), false);
            Native.Send(PlaneControl(mainHwnd, "Apply"), 0x00F5, 0, 0);
            if (!Native.Title(mainHwnd).TrimStart().StartsWith('*'))
                throw new InvalidOperationException("Static layout did not apply before tracking");
        }
        ActivateTracking(main, app, toolbar, desktop);
        if (tracking)
        {
            ArgumentNullException.ThrowIfNull(desktop);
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
                File.WriteAllLines(Path.Combine(artifacts, "tracking-controls.txt"), Native.Children(mainHwnd)
                    .Where(Native.IsWindowVisible).Select(h => Native.ClassName(h) + " " + Native.Title(h)));
                throw new TimeoutException("Missing tracking action " + label);
            }
            void PostCommand(int id)
            {
                // wx validates commands on menu open. A previous popup can leave
                // the main menu disabled for the mode that was active then.
                var menu = Native.GetMenu(mainHwnd);
                var position = Enumerable.Range(0, Native.GetMenuItemCount(menu)).Single(i =>
                    Native.GetMenuState(Native.GetSubMenu(menu, i), id, 0) != uint.MaxValue);
                var submenu = Native.GetSubMenu(menu, position);
                Native.Send(mainHwnd, 0x0117, submenu, position); // WM_INITMENUPOPUP
                var state = Native.GetMenuState(submenu, id, 0);
                Native.Send(mainHwnd, 0x0125, submenu, 0); // WM_UNINITMENUPOPUP
                if ((state & 3) != 0) throw new InvalidOperationException("Unavailable menu command " + id);
                ObservedWindowsCommand.PostMenuCommand(mainHwnd, app.Id, id);
            }
            void PlaneCommand(string action) => PostCommand(ObservedWindowsCommand.FindMenuCommand(mainHwnd, app.Id, "Plane Test", action));
            void ClickButton(AutomationElement button)
            {
                var hwnd = new nint(button.Current.NativeWindowHandle);
                desktop.VerifyWindow(hwnd, app);
                ObservedWindowsCommand.PostButtonClick(hwnd, app.Id);
            }
            void Click(string label) => ClickButton(WaitButton(label));
            void DocumentUndo(nint control)
            {
                var point = new Point(8, 8);
                Native.Mouse(control, 0x0201, point, 1);
                Native.Mouse(control, 0x0202, point, 0);
                if (Native.Focus(control) != control) throw new InvalidOperationException("Subtitle editor did not receive focus");
                PostCommand(undoCommand);
            }
            void Confirm(AutomationElement dialog, bool yes)
            {
                // TaskDialog uses logical IDs, independent of localized labels and HWND control IDs.
                int id = yes ? 6 : 7;
                var handle = new nint(dialog.Current.NativeWindowHandle);
                desktop.VerifyWindow(handle, app);
                var numericId = id.ToString(CultureInfo.InvariantCulture);
                var taskButton = UiaDriver.FindDescendantByAutomationId(dialog, "CommandButton_" + numericId, ControlType.Button);
                var button = taskButton ?? UiaDriver.FindDescendantByAutomationId(dialog, numericId, ControlType.Button);
                if (button is null || !button.Current.IsEnabled || button.Current.ProcessId != app.Id)
                    throw new InvalidOperationException("Missing or disabled confirmation button " + id);
                if (taskButton is null) ClickButton(button);
                else Native.Send(handle, 0x0466, id, 0); // TDM_CLICK_BUTTON
                WaitForDialogClose(handle, app);
            }
            void MoreAction(string label, string? option = null, Action? beforeEnter = null, bool disabled = false)
            {
                var more = Native.Children(mainHwnd).Single(h => Native.IsWindowVisible(h) && Native.ClassName(h) == "Button"
                    && Native.Title(h) is "More" or "More actions");
                desktop.VerifyWindow(more, app);
                ObservedWindowsCommand.PostButtonClick(more, app.Id);
                var deadline = Stopwatch.GetTimestamp() + 5 * Stopwatch.Frequency;
                void CheckDeadline()
                {
                    if (Stopwatch.GetTimestamp() >= deadline || app.WaitForExit(15)) throw new TimeoutException("Menu navigation failed for " + label);
                }
                nint Highlight(string name, nint parent)
                {
                    nint popup;
                    while ((popup = desktop.Windows(app).SingleOrDefault(h => h != parent && Native.IsWindowVisible(h) && Native.ClassName(h) == "#32768")) == 0)
                        CheckDeadline();
                    desktop.VerifyWindow(popup, app);
                    var menu = Native.Send(popup, 0x01E1, 0, 0); // MN_GETHMENU
                    var count = Native.GetMenuItemCount(menu);
                    int selected = Enumerable.Range(0, count).Single(i => {
                        var text = new StringBuilder(128);
                        return Native.GetMenuString(menu, i, text, text.Capacity, 0x400) > 0 && text.ToString() == name;
                    });
                    if (((Native.GetMenuState(menu, selected, 0x400) & 3) != 0) != disabled)
                        throw new InvalidOperationException("Wrong enabled state for " + name);
                    if (disabled) return popup;
                    int Highlighted() => Enumerable.Range(0, count).FirstOrDefault(i => (Native.GetMenuState(menu, i, 0x400) & 0x80) != 0, -1);
                    for (int step = 0; step < count && Highlighted() != selected; ++step)
                    {
                        var before = Highlighted();
                        if (!Native.PostMessage(popup, 0x100, 0x28, 1) || !Native.PostMessage(popup, 0x101, 0x28, unchecked((int)0xC0000001)))
                            throw new InvalidOperationException("Cannot move through More actions");
                        while (Highlighted() == before || Highlighted() < 0) CheckDeadline();
                    }
                    if (Highlighted() != selected) throw new InvalidOperationException("Cannot highlight " + name);
                    return popup;
                }
                var root = Highlight(label, 0);
                var target = root;
                if (option != null)
                {
                    if (!Native.PostMessage(root, 0x100, 0x27, 1)) throw new InvalidOperationException("Cannot expand " + label);
                    target = Highlight(option, root);
                }
                beforeEnter?.Invoke();
                if (!Native.IsWindowVisible(target) || !Native.PostMessage(target, 0x100, disabled ? 0x1B : 0x0D, 1))
                    throw new InvalidOperationException("Cannot finish " + label);
                while (Native.IsWindowVisible(root)) CheckDeadline();
            }
            void EndTracking(bool accept)
            {
                Click("End tracking");
                Confirm(WaitDialog(app, "Motion Track"), accept);
                if (!accept) return;
                WaitButton("Start tracking");
                if (Native.Children(mainHwnd).Where(Native.IsWindowVisible).Select(Native.Title)
                    .Any(title => title is "Region" or "Tracking coverage" or "End tracking" or "Apply tracking" or "Text box"))
                    throw new InvalidOperationException("Ending tracking must release the entire group and return to sampling");
            }
            void Choose(string current, int key)
            {
                var combo = Native.Children(mainHwnd).Single(h => Native.IsWindowVisible(h)
                    && Native.ClassName(h) == "ComboBox" && Native.ReadText(h) == current);
                Native.Send(combo, 0x0100, key, 1);
                Native.Send(combo, 0x0101, key, 1);
            }
            static (int Width, int Height) Size(nint control) => Native.GetClientRect(control, out var bounds)
                ? (bounds.Right, bounds.Bottom) : throw new InvalidOperationException("Cannot measure plane control");
            var startButton = PlaneControl(mainHwnd, "Start tracking");
            var bar = Native.GetParent(startButton);
            desktop.VerifyWindow(bar, app);
            var wide = Size(bar);
            var narrow = Size(startButton).Width + 8;
            var originalCanvas = Size(canvas);
            void ResizeBar(int pixels)
            {
                if (!Native.SetWindowPos(bar, 0, 0, 0, pixels, wide.Height, 0x0016) || Size(bar).Width != pixels)
                    throw new InvalidOperationException("Cannot resize the plane toolbar");
            }
            void RecordRow(string step)
            {
                var visible = Native.Children(bar).Where(Native.IsWindowVisible).ToArray();
                var coverage = Native.Children(mainHwnd).SingleOrDefault(h => Native.IsWindowVisible(h) && Native.Title(h) == "Tracking coverage");
                File.AppendAllText(Path.Combine(artifacts, "toolbar.ndjson"), JsonSerializer.Serialize(new {
                    step, dpi = Native.GetDpiForWindow(bar), width = Size(bar).Width, height = Size(bar).Height, canvasWidth = Size(canvas).Width, canvasHeight = Size(canvas).Height,
                    timeline = coverage == 0 ? 0 : Size(coverage).Height,
                    buttons = visible.Where(h => Native.ClassName(h) == "Button").Select(h => new { label = Native.Title(h), selected = Native.Send(h, 0x00F0, 0, 0) == 1 }),
                    choices = visible.Where(h => Native.ClassName(h) == "ComboBox").Select(Native.ReadText)
                }) + Environment.NewLine);
            }
            if (args[4] == "--track")
            {
                var toggle = PlaneControl(mainHwnd, "Defocus");
                var choice = Native.Children(bar).Single(h => Native.ClassName(h) == "ComboBox" && Native.ReadText(h) == "Position only");
                RecordRow("sampling");
                ResizeBar(narrow);
                RecordRow("narrow");
                if (Native.IsWindowVisible(startButton)) throw new InvalidOperationException("Start tracking overflows the narrow toolbar");
                MoreAction("Defocus");
                MoreAction("Model", "Similarity");
                ResizeBar(wide.Width);
                RecordRow("restored");
                if (!Native.IsWindowVisible(toggle) || Native.Send(toggle, 0x00F0, 0, 0) != 0 || !Native.IsWindowVisible(choice)
                    || Native.ReadText(choice) != "Similarity" || Size(canvas) != originalCanvas)
                    throw new InvalidOperationException("Toolbar lost a folded selection or changed the canvas");
                Choose("Similarity", 0x24);
                Native.Send(toggle, 0x00F5, 0, 0);
            }
            Drag(canvas, new(200, 60), [new(250, 110)], new(320, 180), true);
            if (args[4] == "--unbind") PlaneCommand("select-all");
            Click("Start tracking");
            WaitButton("Apply tracking");
            if (Native.Send(PlaneControl(mainHwnd, "All frames"), 0x00F0, 0, 0) != 1)
                throw new InvalidOperationException("Tracking did not enter text layout");
            if (args[4] is "--fade" or "--blur" or "--missing")
            {
                bool missing = args[4] == "--missing";
                if (missing)
                {
                    Click("Apply tracking");
                    Confirm(WaitDialog(app, "Motion Track"), false);
                    if (Native.Title(mainHwnd).TrimStart().StartsWith('*')) throw new InvalidOperationException("Cancelling a hold wrote the subtitles");
                    if (UiaDriver.FindEnabledInvokableButton(main, "Next issue") is { } next && !next.Current.IsOffscreen) ClickButton(next);
                    else MoreAction("Next issue");
                    var jumpDeadline = Stopwatch.GetTimestamp() + 5 * Stopwatch.Frequency;
                    while (!Native.Children(mainHwnd).Any(h => Native.Title(h).Contains("Line 1 held on frames", StringComparison.Ordinal)))
                        if (Stopwatch.GetTimestamp() >= jumpDeadline || app.WaitForExit(50)) throw new TimeoutException("No held frame selected");
                    Native.Send(PlaneControl(mainHwnd, "This frame"), 0x00F5, 0, 0);
                    Drag(canvas, new(320, 345), [], new(340, 345), false);
                    WaitButton("Undo repair");
                }
                else
                {
                    PlaneCommand("settings");
                    var dialog = WaitDialog(app, "Output settings");
                    var handle = new nint(dialog.Current.NativeWindowHandle);
                    var effect = PlaneControl(handle, args[4] == "--fade" ? "Write fade tags" : "Follow defocus");
                    if (Native.Send(effect, 0x00F0, 0, 0) != 1 || !AutomationElement.FromHandle(effect).Current.IsEnabled)
                        throw new InvalidOperationException("Detected effect was not enabled by default");
                    ClickButton(UiaDriver.FindEnabledInvokableButton(dialog, "Cancel") ?? throw new InvalidOperationException("Missing Cancel"));
                    WaitForDialogClose(handle, app);
                }
                string[] ApplyAndSave()
                {
                    Click("Apply tracking");
                    if (missing) Confirm(WaitDialog(app, "Motion Track"), true);
                    var deadline = Stopwatch.GetTimestamp() + 10 * Stopwatch.Frequency;
                    while (!Native.Title(mainHwnd).TrimStart().StartsWith('*'))
                        if (Stopwatch.GetTimestamp() >= deadline || app.WaitForExit(50)) throw new TimeoutException("Apply did not edit the subtitles");
                    PlaneCommand("save");
                    while (Native.Title(mainHwnd).TrimStart().StartsWith('*'))
                        if (Stopwatch.GetTimestamp() >= deadline || app.WaitForExit(50)) throw new TimeoutException("Save did not finish");
                    return File.ReadLines(fixture).Where(line => line.StartsWith("Dialogue:", StringComparison.Ordinal)).ToArray();
                }
                var lines = ApplyAndSave();
                if (!lines.SequenceEqual(ApplyAndSave()))
                    throw new InvalidOperationException("Repeating Apply changed the saved events");
                var output = lines.Where(line => line.Contains("ROI must not edit this line", StringComparison.Ordinal)).ToArray();
                bool HasEffect(string line) => args[4] switch {
                    "--fade" => line.Contains(@"\fad(", StringComparison.Ordinal) || line.Contains(@"\fade(", StringComparison.Ordinal),
                    "--blur" => System.Text.RegularExpressions.Regex.IsMatch(line, @"\\blur(?:[1-9]|0[.]0*[1-9])"),
                    _ => line.Contains(@"\pos(", StringComparison.Ordinal)
                };
                if (!output.Any(HasEffect) || lines.Length != output.Length + 1 ||
                    !lines[^1].EndsWith(@"{\pos(320,400)}Unselected sentinel", StringComparison.Ordinal))
                    throw new InvalidOperationException("Unexpected saved Motion Track output for " + args[4]);
                if (missing)
                {
                    // At 25 fps the corrected frame is displayed at 400 ms. Compact output
                    // may return to the original position with a move by the next frame.
                    var correction = output.Single(line => line.Contains("340.00,360.00", StringComparison.Ordinal));
                    if (!correction.StartsWith("Dialogue: 0,0:00:00.38,", StringComparison.Ordinal) ||
                        !(correction.Contains(@"\move(340.00,360.00,320.00,360.00,20,60)", StringComparison.Ordinal) ||
                          (correction.Contains(@"\pos(340.00,360.00)", StringComparison.Ordinal) && correction.Contains(",0:00:00.42,", StringComparison.Ordinal))))
                        throw new InvalidOperationException("Expected an isolated correction at frame 10");
                }
                Close(15);
                File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { exitCode, toolbar, output, passed = true }));
                return 0;
            }
            if (args[4] == "--track")
            {
                RecordRow("layout");
                var coverage = Native.Children(mainHwnd).Single(h => Native.IsWindowVisible(h) && Native.Title(h) == "Tracking coverage");
                var height = Size(coverage).Height;
                for (int cycle = 0; cycle < 2; ++cycle)
                {
                    SelectPlaneObject(mainHwnd, "Sample region");
                    RecordRow("sampling with track");
                    SelectPlaneObject(mainHwnd, "Text box");
                    RecordRow("layout again");
                    if (!Native.IsWindowVisible(coverage) || Size(coverage).Height != height || Size(canvas) != originalCanvas)
                        throw new InvalidOperationException("Reattaching the timeline changed the video layout");
                }
                ResizeBar(narrow);
                MoreAction("Lock target view", beforeEnter: () => {
                    // Rebuild the plan inside the native popup's nested event loop.
                    ResizeBar(wide.Width * 3);
                    Choose("Smoothing off", 0x28);
                    if (!Native.Children(bar).Any(h => Native.ClassName(h) == "ComboBox" && Native.ReadText(h) == "Smooth +/- 1"))
                        throw new InvalidOperationException("Smoothing did not change during the popup");
                });
                if (!Native.Children(bar).Any(h => Native.IsWindowVisible(h) && Native.Title(h) == "Lock target view"))
                    throw new InvalidOperationException("Stale menu action locked a replacement plan");
                Choose("Smooth +/- 1", 0x24);
                ResizeBar(wide.Width);
            }
            if (layoutFirst) {
                var textBox = Native.Children(mainHwnd).Single(h => Native.IsWindowVisible(h)
                    && Native.ClassName(h).Contains("Edit", StringComparison.OrdinalIgnoreCase)
                    && Native.ReadText(h).Contains("ROI must not edit this line", StringComparison.Ordinal));
                var before = Native.ReadText(textBox);
                if (!System.Text.RegularExpressions.Regex.IsMatch(before, @"\\pos\(350(?:\.0+)?,360(?:\.0+)?\)"))
                    throw new InvalidOperationException("Missing measured perspective edit: " + before);
                Drag(canvas, new(350, 345), [], new(360, 345), false);
                WaitButton("Reset layout");
                OpenPerspective(main);
                WaitButton("Redraw");
                LoseFocusDuringDrag(canvas, new(350, 345), new(410, 345));
                Drag(canvas, new(350, 345), [], new(370, 345), false);
                Drag(canvas, new(370, 345), [], new(380, 345), false);
                if (AutomationElement.FromHandle(PlaneControl(mainHwnd, "Apply")).Current.IsEnabled || Native.Children(mainHwnd).Any(h => Native.IsWindowVisible(h) && Native.Title(h) is "Tracking coverage" or "Apply tracking"))
                    throw new InvalidOperationException("A temporary static draft must not authorize whole-line Apply");
                if (Native.ReadText(textBox) != before)
                    throw new InvalidOperationException("Switching to a static draft changed the document");
                ActivateTracking(main, app, toolbar, desktop, resume: true);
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
                var applyDeadline = Stopwatch.GetTimestamp() + 15 * Stopwatch.Frequency;
                while (Native.ReadText(textBox) == before)
                    if (Stopwatch.GetTimestamp() >= applyDeadline || app.WaitForExit(50)) throw new TimeoutException("First Apply did not install the preview");
                WaitButton("Apply tracking");
                var written = Native.ReadText(textBox);
                if (!System.Text.RegularExpressions.Regex.IsMatch(written, @"\\pos\(360(?:\.0+)?,360(?:\.0+)?\)"))
                    throw new InvalidOperationException("Tracked position lost the static translation: " + written);
                Native.Mouse(canvas, 0x0201, new(250, 110), 1);
                Native.Mouse(canvas, 0x0202, new(250, 110), 0);
                Dispatch("plane-delete", 0, 0);
                Confirm(WaitDialog(app, "Motion Track"), false);
                WaitButton("End tracking");
                WaitButton("Apply tracking");
                if (Native.ReadText(textBox) != written) throw new InvalidOperationException("Cancelling End tracking changed the applied subtitle");
                Drag(canvas, new(360, 345), [], new(375, 345), false);
                Click("Apply tracking");
                applyDeadline = Stopwatch.GetTimestamp() + 15 * Stopwatch.Frequency;
                while (Native.ReadText(textBox) == written)
                    if (Stopwatch.GetTimestamp() >= applyDeadline || app.WaitForExit(50)) throw new TimeoutException("Reapply did not replace the first output");
                var reapplied = Native.ReadText(textBox);
                if (!System.Text.RegularExpressions.Regex.IsMatch(reapplied, @"\\pos\(375(?:\.0+)?,360(?:\.0+)?\)"))
                    throw new InvalidOperationException("Reapply compounded the previous offset: " + reapplied);
                DocumentUndo(textBox);
                WaitButton("Update layout");
                if (Native.ReadText(textBox) != written) throw new InvalidOperationException("Undo did not restore the first Apply");
                DocumentUndo(textBox);
                applyDeadline = Stopwatch.GetTimestamp() + 5 * Stopwatch.Frequency;
                while (Native.ReadText(textBox) != before)
                    if (Stopwatch.GetTimestamp() >= applyDeadline || app.WaitForExit(50)) throw new TimeoutException("Undo first Apply");
                DocumentUndo(textBox);
                var deadlineUndo = Stopwatch.GetTimestamp() + 5 * Stopwatch.Frequency;
                while (Native.Title(mainHwnd).TrimStart().StartsWith('*'))
                    if (Stopwatch.GetTimestamp() >= deadlineUndo || app.WaitForExit(50)) throw new TimeoutException("Undo static edit");
                if (Native.ReadText(textBox) != @"{\pos(320,360)}ROI must not edit this line") throw new InvalidOperationException("Undo static edit must restore the original text");
                Close(15);
                File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { exitCode, toolbar, before, written, reapplied, passed = true }));
                return 0;
            }
            if (args[4] == "--unbind")
            {
                WaitButton("Apply tracking");
                foreach (var (answer, last) in new[] { ("No", false), ("Yes", false), ("Yes", true) })
                {
                    if (answer == "No") PlaneCommand("unbind");
                    else if (!last) MoreAction("Remove current line from group...");
                    else {
                        Native.Mouse(canvas, 0x0201, new(250, 110), 1);
                        Native.Mouse(canvas, 0x0202, new(250, 110), 0);
                        Dispatch("plane-delete", 0, 0);
                    }
                    Confirm(WaitDialog(app, "Motion Track"), answer == "Yes");
                    if (answer == "No")
                    {
                        WaitButton("Apply tracking");
                        WaitButton("End tracking");
                    }
                    else
                    {
                        WaitButton("Start tracking");
                        var visible = Native.Children(mainHwnd).Where(Native.IsWindowVisible).Select(Native.Title).ToArray();
                        if (visible.Contains("Region") == last || (!last && Native.Send(PlaneControl(mainHwnd, "Region"), 0x00F0, 0, 0) != 1) ||
                            visible.Any(title => title is "Redraw" or "Apply tracking") || visible.Contains("Tracking coverage") == last || visible.Contains("End tracking") == last)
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
                PlaneCommand("select-all");
                Drag(canvas, new(200, 60), [new(250, 110)], new(320, 180), true);
                Click("Start tracking");
                WaitButton("Apply tracking");
                EndTracking(false);
                WaitButton("Apply tracking");
                SelectPlaneObject(mainHwnd, "Sample region");
                EndTracking(true);
                if (!original.SequenceEqual(File.ReadAllBytes(fixture)) || Native.Title(mainHwnd).TrimStart().StartsWith('*'))
                    throw new InvalidOperationException("Ending tracking edited the subtitle document");
                Close(15);
                File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { exitCode, toolbar, passed = true }));
                return 0;
            }
            WaitButton("Apply tracking");
            var visits = new List<(long Start, long End)>();
            if (autohide)
            {
                desktop.VerifyWindow(canvas, app);
                // On a private desktop Windows can synthesize WM_MOUSELEAVE between
                // injected moves. Dispatch one continuous visit at the wx boundary.
                Dispatch("motion", 300, 260);
                var button = PlaneControl(mainHwnd, "Reduce jitter");
                desktop.VerifyWindow(button, app);
                foreach (bool enabled in new[] { true, false })
                {
                    Dispatch("leave", 0, 0);
                    Native.Send(button, 0x00F5, 0, 0);
                    if ((Native.Send(button, 0x00F0, 0, 0) == 1) != enabled)
                        throw new InvalidOperationException("Reduce jitter did not toggle");
                    WaitButton("Apply tracking");
                    var begin = MonotonicNanoseconds();
                    for (int i = 0; i < 12; ++i) Dispatch("motion", 300 + i, 260 + i);
                    WaitButton("Apply tracking");
                    if (!app.WaitForInputIdle(3000)) throw new TimeoutException("Host did not become idle after re-entry");
                    visits.Add((begin, MonotonicNanoseconds()));
                    if (Native.Send(PlaneControl(mainHwnd, "All frames"), 0x00F0, 0, 0) != 1)
                        throw new InvalidOperationException("Re-entry lost text layout");
                }
                SelectPlaneObject(mainHwnd, "Sample region");
                Choose("Similarity", 0x23);
                WaitButton("Reset choices");
                SelectPlaneObject(mainHwnd, "Text box");
                WaitButton("Apply tracking");
                foreach (var (scale, rotation, toggle, action) in new[] {
                    (true, true, "Follow scale", "Cancel"), (true, true, "Follow scale", "OK"),
                    (false, true, "Follow rotation", "OK"), (false, false, "Follow scale", "OK") })
                {
                    PlaneCommand("settings");
                    var dialog = WaitDialog(app, "Output settings");
                    var handle = new nint(dialog.Current.NativeWindowHandle);
                    var zoom = PlaneControl(handle, "Follow scale");
                    var angle = PlaneControl(handle, "Follow rotation");
                    if ((Native.Send(zoom, 0x00F0, 0, 0) == 1) != scale || (Native.Send(angle, 0x00F0, 0, 0) == 1) != rotation)
                        throw new InvalidOperationException("Incorrect Similarity follow settings");
                    Native.Send(PlaneControl(handle, toggle), 0x00F5, 0, 0);
                    ClickButton(UiaDriver.FindEnabledInvokableButton(dialog, action) ?? throw new InvalidOperationException("Missing " + action));
                    WaitForDialogClose(handle, app);
                    WaitButton("Apply tracking");
                }
            }
            int expectedDigits = 2;
            foreach (var action in new[] { "Cancel", "OK", "OK" })
            {
                PlaneCommand("settings");
                var draft = WaitDialog(app, "Output settings");
                var fields = draft.FindAll(TreeScope.Descendants, Condition.TrueCondition).Cast<AutomationElement>().ToArray();
                if (!autohide && fields.Any(e => e.Current.Name is "Follow scale" or "Follow rotation"))
                    throw new InvalidOperationException("Position only exposed Similarity options");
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
                var draftWindow = new nint(draft.Current.NativeWindowHandle);
                ClickButton(UiaDriver.FindEnabledInvokableButton(draft, action)
                    ?? throw new InvalidOperationException($"Settings {action} unavailable"));
                WaitForDialogClose(draftWindow, app);
                WaitButton("Apply tracking");
            }
            foreach (bool save in new[] { false, true })
            {
                SelectPlaneObject(mainHwnd, "Sample region");
                if (UiaDriver.FindEnabledInvokableButton(main, "Export...") is { } export && !export.Current.IsOffscreen)
                    ClickButton(export);
                else MoreAction("Export...");
                const string title = "Export Motion Track debug data";
                Confirm(WaitDialog(app, title), save);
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
                    ClickButton(saveButton);
                    WaitForDialogClose(pickerWindow, app);
                    WaitButton("Start tracking");
                    using var bundle = JsonDocument.Parse(File.ReadAllText(file));
                    var options = bundle.RootElement.GetProperty("input").GetProperty("options");
                    if (autohide && (!options.GetProperty("follow_scale").GetBoolean() || options.GetProperty("follow_rotation").GetBoolean()))
                        throw new InvalidOperationException("Export lost independent scale and rotation settings with a pending model");
                    if (options.GetProperty("position_decimals").GetInt32() != 2 ||
                        bundle.RootElement.GetProperty("tracking").GetProperty("roi").GetProperty("x").GetInt32() != 200)
                        throw new InvalidOperationException("Debug bundle included unconfirmed edits");
                }
                SelectPlaneObject(mainHwnd, "Text box");
                WaitButton("Apply tracking");
            }
            if (autohide)
            {
                if (Native.Title(mainHwnd).TrimStart().StartsWith('*')) throw new InvalidOperationException("Preview edited the subtitles");
                Close(15);
                var trace = Directory.GetFiles(Path.Combine(profile, "user", "perf-sessions"), "trace.ndjson", SearchOption.AllDirectories).Single();
                var draws = new List<long>();
                var feedback = new List<long>();
                foreach (var line in File.ReadLines(trace))
                {
                    using var entry = JsonDocument.Parse(line);
                    var root = entry.RootElement;
                    if (root.GetProperty("name").GetString() != "video_ui_duration") continue;
                    var time = root.GetProperty("t_monotonic_ns").GetInt64();
                    var phase = root.GetProperty("payload").GetProperty("phase").GetString();
                    if (phase == "video_display.tool_live.draw") draws.Add(time);
                    if (phase == "video_display.tool_feedback_request.begin") feedback.Add(time);
                }
                var returns = visits.Select(v => new { v.Start, v.End,
                    draws = draws.Count(t => t >= v.Start && t <= v.End), feedback = feedback.Count(t => t >= v.Start && t <= v.End) }).ToArray();
                File.WriteAllText(Path.Combine(artifacts, "reentry.json"), JsonSerializer.Serialize(returns));
                if (returns.Any(v => v.draws == 0 || v.feedback != 1))
                    throw new InvalidOperationException("Each re-entry must request feedback once and redraw the live overlay");
                File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { exitCode, toolbar, returns, passed = true }));
                return 0;
            }
            PlaneCommand("repair");
            var range = WaitDialog(app, "Repair range");
            var cancel = UiaDriver.FindEnabledInvokableButton(range, "Cancel") ?? throw new InvalidOperationException("Missing range cancellation");
            ClickButton(cancel);
            WaitButton("Repair");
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
            WaitButton("Repair");
            Drag(timeline, right, [], left, false);
            WaitButton("End repair");
            Dispatch("plane-timeline-keys", 0, 0);
            WaitButton("End repair");
            ScreenCapture.SaveWindowPng(main, Path.Combine(artifacts, "repair-range.png"));
            Drag(canvas, new(320, 345), [], new(330, 345), false);
            Click("Undo repair");
            Dispatch("plane-history", 0, 0);
            Click("End repair");
            WaitButton("Repair");
            if (UiaDriver.FindEnabledInvokableButton(main, "Undo repair") != null || Native.Title(mainHwnd).TrimStart().StartsWith('*'))
                throw new InvalidOperationException("Undo repair must clear the only repair without editing subtitles");
            if (UiaDriver.FindEnabledInvokableButton(main, "Lock target view") is { } targetLock && !targetLock.Current.IsOffscreen)
                ClickButton(targetLock);
            else MoreAction("Lock target view");
            WaitButton("Restore view");
            LoseFocusDuringDrag(canvas, new(320, 360), new(320, 280));
            WaitButton("Apply tracking");
            Drag(canvas, new(320, 360), [], new(320, 280), false);
            if (!Native.Children(mainHwnd).Any(h => Native.IsWindowVisible(h) && Native.Title(h).Contains("convex", StringComparison.OrdinalIgnoreCase)))
                throw new InvalidOperationException("Inverting the bottom edge must explain why the edit was rejected");
            WaitButton("Restore view");
            if (UiaDriver.FindEnabledInvokableButton(main, "Apply tracking") != null)
                throw new InvalidOperationException("Invalid outline must disable Apply");
            ResizeBar(narrow);
            RecordRow("locked and rejected");
            MoreAction("Apply tracking", disabled: true);
            ResizeBar(wide.Width);
            WaitButton("Restore view");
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
            Native.Send(editor, 0x00B1, initial.Length, initial.Length);
            foreach (char ch in "XYZ") Native.Send(editor, 0x0102, ch, 1);
            var translated = Native.ReadText(editor);
            if (translated != initial + "XYZ")
                throw new InvalidOperationException($"Expected the translation to end with XYZ, got '{translated}'");
            WaitButton("Apply tracking");
            if (UiaDriver.FindEnabledInvokableButton(main, "Update layout") != null)
                throw new InvalidOperationException("A text edit must refresh the layout automatically");
            SelectPlaneObject(mainHwnd, "Sample region");
            Choose("Two-way", 0x24);
            WaitButton("Reset choices");
            SelectPlaneObject(mainHwnd, "Text box");
            WaitButton("Apply tracking");
            SelectPlaneObject(mainHwnd, "Sample region");
            Click("Reset choices");
            SelectPlaneObject(mainHwnd, "Text box");
            WaitButton("Apply tracking");
            SelectPlaneObject(mainHwnd, "Sample region");
            Choose("Position only", 0x23);
            WaitButton("Reset choices");
            SelectPlaneObject(mainHwnd, "Text box");
            WaitButton("Apply tracking");
            Drag(canvas, new(320, 345), [], new(330, 345), false);
            WaitButton("Reset layout");
            WaitButton("Apply tracking");
            Click("Reset layout");
            SelectPlaneObject(mainHwnd, "Sample region");
            Click("Reset choices");
            SelectPlaneObject(mainHwnd, "Text box");
            WaitButton("Apply tracking");
            DocumentUndo(editor);
            WaitButton("Update layout");
            if (Native.ReadText(editor) != initial) throw new InvalidOperationException("Undo did not restore the translation");
            if (UiaDriver.FindEnabledInvokableButton(main, "Apply tracking") != null)
                throw new InvalidOperationException("Stale subtitles must disable Apply");
            EndTracking(true);
            if (Native.ReadText(editor) != initial || Native.Title(mainHwnd).TrimStart().StartsWith('*'))
                throw new InvalidOperationException("Ending a stale track changed the document");
            Close(15);
            File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { exitCode, toolbar, passed = true }));
            return 0;
        }
        Drag(canvas, new(100, 80), [], new(220, 160), false);
        Dispatch("plane-delete", 0, 0);
        var deleteDeadline = Stopwatch.GetTimestamp() + 5 * Stopwatch.Frequency;
        while (AutomationElement.FromHandle(PlaneControl(mainHwnd, "Start tracking")).Current.IsEnabled)
            if (Stopwatch.GetTimestamp() >= deleteDeadline || app.WaitForExit(50)) throw new TimeoutException("Delete did not clear the region");
        if (Native.Title(mainHwnd).TrimStart().StartsWith('*'))
            throw new InvalidOperationException("Delete must clear the region without editing the subtitles");
        Drag(canvas, new(40, 30), [], new(64, 46), false);
        if (!AutomationElement.FromHandle(PlaneControl(mainHwnd, "Start tracking")).Current.IsEnabled)
            throw new InvalidOperationException("Redrawing the region must enable tracking");
        Roi previous = new(40, 30, 24, 16);
        foreach (var kind in new[] { "band", "move", "resize-crossing", "resize-no-motion", "resize-return" })
        {
            Roi? reference = null;
            foreach (var terminalMotion in kind == "resize-no-motion" ? new[] { false } : new[] { true, false })
            {
                var label = kind + (terminalMotion ? "-reference" : "-release-gap");
                var initial = ReadRoi(mainHwnd);
                if (inspect) { Close(10); return 2; }
                if (initial != previous)
                    throw new InvalidOperationException($"{label}: toolbar lost ROI {previous}: {initial}");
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
                var actual = ReadRoi(mainHwnd);
                previous = actual;
                ScreenCapture.SaveWindowPng(main, Path.Combine(artifacts, label + "-main.png"));
                if (terminalMotion) reference = actual;
                var passed = actual == expected && (terminalMotion || kind == "resize-no-motion" || actual == reference);
                outcomes.Add(new { scenario = label, initial, expected, actual, reference, capture_released = Native.Capture(canvas) == 0, passed });
                if (!passed) failures.Add($"{label}: expected {expected}, actual {actual}");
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
        var afterCancel = ReadRoi(mainHwnd);
        var cancelPassed = afterCancel == beforeDrag;
        outcomes.Add(new { scenario = "capture-cancel-no-fabricated-endpoint", beforeDrag, afterCancel, passed = cancelPassed });
        if (!cancelPassed) failures.Add("Capture cancellation did not restore the pre-gesture ROI");
        ScreenCapture.SaveWindowPng(main, Path.Combine(artifacts, "cancel-main.png"));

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
        if (ReadRoi(mainHwnd) != beforeDrag) failures.Add("Cancelling a rejected edit did not restore the ROI");
        ObservedWindowsCommand.FindMenuCommand(mainHwnd, app.Id, "Edit", "Nothing to undo");

        if (Native.Title(mainHwnd).TrimStart().StartsWith("*", StringComparison.Ordinal) || !original.SequenceEqual(File.ReadAllBytes(fixture)))
            failures.Add("ROI input modified subtitles");
        Close(15);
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
        File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { exitCode, provider, toolbar, outcomes, failures, passed = failures.Count == 0 }, new JsonSerializerOptions { WriteIndented = true }));
        foreach (var failure in failures) Console.Error.WriteLine(failure);
        return failures.Count == 0 ? 0 : 1;
    }
    catch (Exception error)
    {
        if (app is { HasExited: false })
            foreach (var window in Native.TopWindows(app.Id).Where(Native.IsWindowVisible))
                Console.Error.WriteLine($"Open window: {Native.ClassName(window)} {Native.Title(window)}");
        File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { exitCode, toolbarOnly, toolbar, outcomes, error = error.Message, stack = error.StackTrace, passed = false }, new JsonSerializerOptions { WriteIndented = true }));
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
}

static long MonotonicNanoseconds()
{
    var ticks = Stopwatch.GetTimestamp();
    return ticks / Stopwatch.Frequency * 1_000_000_000L + ticks % Stopwatch.Frequency * 1_000_000_000L / Stopwatch.Frequency;
}

static nint PlaneControl(nint main, string label) => Native.Children(main).Single(h =>
    Native.IsWindowVisible(h) && Native.ClassName(h) == "Button" && Native.Title(h) == label);

static void OpenPerspective(AutomationElement main)
{
    ClickToolbar(main, "Measure with temporary guides");
    ClickToolbar(main, "Static perspective");
}

static void ClickToolbar(AutomationElement main, string label)
{
    var button = main.FindAll(TreeScope.Descendants, Condition.TrueCondition)
        .Cast<AutomationElement>().Single(e => e.Current.Name.Contains(label, StringComparison.Ordinal) && !e.Current.IsOffscreen && TreeWalker.ControlViewWalker.GetParent(e)?.Current.ControlType == ControlType.ToolBar);
    var toolbar = new nint(TreeWalker.ControlViewWalker.GetParent(button).Current.NativeWindowHandle);
    var bounds = button.Current.BoundingRectangle;
    var point = new Point((int)(bounds.Left + bounds.Width / 2), (int)(bounds.Top + bounds.Height / 2));
    if (!Native.ScreenToClient(toolbar, ref point)) throw new InvalidOperationException("Invalid subtool rectangle");
    Native.Mouse(toolbar, 0x0201, point, 1);
    Native.Mouse(toolbar, 0x0202, point, 0);
}

static void SelectPlaneObject(nint main, string label)
{
    var control = PlaneControl(main, label == "Sample region" ? "Region" : label);
    Native.Send(control, 0x00F5, 0, 0);
    control = PlaneControl(main, label == "Text box" ? "All frames" : "Region");
    if (Native.Send(control, 0x00F0, 0, 0) != 1) throw new InvalidOperationException(label + " was not selected");
}

static void ActivateTracking(AutomationElement main, Process app, List<ToolbarAttempt> toolbar, PrivateDesktop? desktop, bool resume = false)
{
    nint VisibleDialog() => Native.TopWindows(app.Id).FirstOrDefault(h => Native.IsWindowVisible(h) && Native.Title(h) == "Motion Track");
    if (VisibleDialog() != 0)
        throw new InvalidOperationException("Motion Track was already visible before toolbar activation");

    var command = main.FindAll(TreeScope.Descendants, Condition.TrueCondition).Cast<AutomationElement>()
        .FirstOrDefault(e => e.Current.Name.Contains("Track motion on the video", StringComparison.OrdinalIgnoreCase)
            && e.TryGetCurrentPattern(InvokePattern.Pattern, out _))
        ?? throw new InvalidOperationException("Motion Track toolbar command is unavailable");
    var parent = TreeWalker.ControlViewWalker.GetParent(command);
    var button = command.Current;
    var attempt = new ToolbarAttempt(button.Name, button.AutomationId, button.ProcessId, button.IsEnabled,
        button.IsOffscreen, button.ControlType.ProgrammaticName, parent?.Current.ControlType.ProgrammaticName,
        desktop is null ? "Invoke" : "PrivateDesktopMouse");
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
    if (desktop is null)
        UiaDriver.Invoke(command);
    else
    {
        desktop.VerifyWindow(hwnd, app);
        if (!Native.ScreenToClient(hwnd, ref point) || !Native.GetClientRect(hwnd, out var client)
            || point.X < 0 || point.X >= client.Right || point.Y < 0 || point.Y >= client.Bottom)
            throw new InvalidOperationException("Motion Track button center is outside the toolbar");
        Native.Mouse(hwnd, 0x0200, point, 0);
        Native.Mouse(hwnd, 0x0201, point, 1);
        Native.Mouse(hwnd, 0x0202, point, 0);
    }
    attempt.InputReturned = true;
    var deadline = Stopwatch.GetTimestamp() + 10 * Stopwatch.Frequency;
    while (Stopwatch.GetTimestamp() < deadline)
    {
        if (UiaDriver.FindEnabledInvokableButton(main, "Redraw") != null ||
            main.FindAll(TreeScope.Descendants, new PropertyCondition(AutomationElement.NameProperty, "Static perspective"))
                .Cast<AutomationElement>().Any(e => !e.Current.IsOffscreen))
            throw new InvalidOperationException("Motion Track exposed static perspective");
        if (VisibleDialog() != 0) throw new InvalidOperationException("Tracking activated the retired dialog");
        var buttonOnBar = UiaDriver.FindEnabledInvokableButton(main, resume ? "Apply tracking" : "Start tracking");
        if (buttonOnBar is not null) {
            attempt.TrackingButtonHandle = buttonOnBar.Current.NativeWindowHandle;
            return;
        }
        if (app.WaitForExit(50)) throw new InvalidOperationException("Aegisub exited while opening Motion Track");
    }
    throw new TimeoutException($"Motion Track toolbar {attempt.Method} returned but the tracking bar did not open");
}

static AutomationElement WaitDialog(Process app, string title)
{
    var deadline = Stopwatch.GetTimestamp() + 5 * Stopwatch.Frequency;
    while (Stopwatch.GetTimestamp() < deadline) {
        var handle = Native.TopWindows(app.Id).FirstOrDefault(h => Native.IsWindowVisible(h) && Native.Title(h) == title);
        if (handle != 0) {
            return AutomationElement.FromHandle(handle);
        }
        if (app.WaitForExit(50)) throw new InvalidOperationException("Aegisub exited while opening settings");
    }
    throw new TimeoutException(title + " did not open. Visible windows: " + string.Join(", ", Native.TopWindows(app.Id).Where(Native.IsWindowVisible).Select(Native.Title)));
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

static Roi ReadRoi(nint main)
{
    var bounds = Native.Children(main).Where(Native.IsWindowVisible).Select(Native.Title)
        .Select(text => System.Text.RegularExpressions.Regex.Match(text, @"^(\d+),(\d+)\s+(\d+) × (\d+)$"))
        .Single(match => match.Success);
    int Read(int index) => int.Parse(bounds.Groups[index].Value, System.Globalization.CultureInfo.InvariantCulture);
    return new(Read(1), Read(2), Read(3), Read(4));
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
    [DllImport("user32.dll")] public static extern nint GetMenu(nint window);
    [DllImport("user32.dll")] public static extern nint GetSubMenu(nint menu, int position);
    [DllImport("user32.dll")] public static extern int GetMenuItemCount(nint menu);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetMenuString(nint menu, int item, StringBuilder text, int capacity, uint flags);
    [DllImport("user32.dll")] public static extern uint GetMenuState(nint menu, int item, uint flags);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern bool PostMessage(nint window, uint message, nint wParam, nint lParam);
    [DllImport("user32.dll")] public static extern nint WindowFromPoint(Point point);
    [DllImport("user32.dll")] public static extern bool ScreenToClient(nint window, ref Point point);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(nint window);
    [DllImport("user32.dll")] public static extern nint GetParent(nint window);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(nint window);
    [DllImport("user32.dll")] public static extern bool GetClientRect(nint window, out Rect rect);
    [DllImport("user32.dll")] public static extern bool ShowWindow(nint window, int command);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(nint window, nint insertAfter, int x, int y, int width, int height, uint flags);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(nint window, out uint process);
    [DllImport("user32.dll")] static extern bool GetGUIThreadInfo(uint thread, ref GuiThreadInfo state);
    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW")] static extern nint SendMessageTimeout(nint window, uint message, nint wParam, nint lParam, uint flags, uint timeout, out nint result);
}