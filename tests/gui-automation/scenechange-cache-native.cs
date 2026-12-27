#:property TargetFramework=net10.0-windows
#:property UseWPF=true
#:property ImplicitUsings=enable
#:property Nullable=enable
#:property PublishAot=false
#:project driver/Aegisub.GuiAutomation.Driver.csproj

using System.Diagnostics;
using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Windows.Automation;
using Aegisub.GuiAutomation.Driver;

if (args.Length is < 4 or > 5 || (args.Length == 5 && args[4] is not ("LsmasNative" or "FFmpegSource")) ||
    (args[3] == "unsupported" && (args.Length != 5 || args[4] != "FFmpegSource")) ||
    args[3] is not ("unsupported" or "decline" or "silent" or "decoders" or "cancel" or "publication" or "publication-cancel" or "ownership" or "maintenance" or "tracks" or "legacy" or "open-failure" or "corrupt" or "track-cancel"))
{
    Console.Error.WriteLine("Usage: dotnet run --file tests/gui-automation/scenechange-cache-native.cs -- EXE VIDEO ARTIFACTS cancel|publication|publication-cancel|ownership|maintenance|tracks|legacy|open-failure|corrupt|track-cancel|decline|silent|decoders|unsupported [LsmasNative|FFmpegSource]");
    return 2;
}
try { return PrivateDesktop.Run(args, Path.GetFullPath(args[2]), isolation => new Scenario(args, isolation).Run()); }
catch (Exception error) { Console.Error.WriteLine(error); return 1; }

sealed class Scenario(string[] args, PrivateDesktop isolation)
{
    readonly string exe = Path.GetFullPath(args[0]), artifacts = Path.GetFullPath(args[2]);
    readonly string video = args[3] == "ownership" ? Path.GetFullPath(Path.Combine(args[2], Path.GetFileName(args[1]))) : Path.GetFullPath(args[1]);
    string decoder = args.Length == 5 ? args[4] : "LsmasNative";
    string CacheDecoder => decoder == "FFmpegSource" ? "ffms2" : "lsmas";
    readonly List<object> checks = [];
    static readonly JsonSerializerOptions Json = new() { WriteIndented = true };
    Process? app;
    nint main;
    string cache = "", manifest = "";
    int[] generated = [];
    static readonly int[] Sentinel = [0, 7, 31, 101];

    public int Run()
    {
        Directory.CreateDirectory(artifacts); isolation.RecordDriver();
        if (args[3] == "ownership") File.Copy(args[1], video);
        using var log = new StreamWriter(Path.Combine(artifacts, "driver.log")) { AutoFlush = true };
        Console.SetOut(log); Console.SetError(log);
        using var watchdog = new Timer(_ => {
            try { Write("result.json", new { passed = false, error = "180-second total deadline exceeded", checks }); }
            finally {
                try { if (app is not null) isolation.Stop(app); }
                finally { Environment.Exit(124); }
            }
        }, null, 180_000, Timeout.Infinite);
        File.Copy("tests/gui-automation/scenechange-cache-native.cs", Path.Combine(artifacts, "producer.cs"));
        Write("inputs.json", new {
            scenario = args[3], decoder, backend = "wwxd",
            private_desktop = true, global_input = false, clipboard = false, total_timeout_seconds = 180
        });
        try
        {
            Start();
            switch (args[3])
            {
                case "tracks": Tracks(); break;
                case "decline": case "silent": PromptPolicy(); break;
                default:
                    GenerateAndReuse();
                    switch (args[3])
                    {
                        case "legacy": Legacy(); break;
                        case "maintenance": Maintenance(); break;
                        case "ownership": Ownership(); break;
                        case "decoders": ChangeDecoder(); break;
                        case "unsupported": UnsupportedInput(); break;
                        case "open-failure": case "corrupt": case "track-cancel": FailedOpen(); break;
                        case "cancel": StageSentinel(); Cancel(); break;
                        default: StageSentinel(); Publication(args[3] == "publication-cancel"); break;
                    }
                    break;
            }
            Write("result.json", new { passed = true, checks }); return 0;
        }
        catch (Exception error)
        {
            string? captureError = null;
            try { if (app is not null && !app.HasExited) Capture(main, "failure"); }
            catch (Exception capture) { captureError = capture.ToString(); }
            Write("result.json", new { passed = false, checks, error = error.ToString(), capture_error = captureError });
            Console.Error.WriteLine(error); return 1;
        }
        finally { if (app is not null) { isolation.Stop(app); app.Dispose(); } }
    }

    void Write(string file, object value) => File.WriteAllText(Path.Combine(artifacts, file), JsonSerializer.Serialize(value, Json));
    bool Check(bool value, string description)
    {
        checks.Add(new { description, passed = value }); Console.WriteLine(description + ": " + value); return value;
    }
    void Require(bool value, string description)
    {
        if (!Check(value, description)) throw new InvalidOperationException(description);
    }
    void Wait(Func<bool> predicate, string description, int seconds = 10)
    {
        Win32Exception? lastWindowError = null;
        var watch = Stopwatch.StartNew();
        while (watch.ElapsedMilliseconds < seconds * 1000)
        {
            isolation.VerifyCurrent();
            if (app is { HasExited: true }) throw new InvalidOperationException("Host exited: " + description);
            try { if (predicate()) return; }
            catch (Win32Exception error) when (error.NativeErrorCode == 1400) { lastWindowError = error; }
            Thread.Sleep(30);
        }
        throw new TimeoutException(description, lastWindowError);
    }
    string Text(nint window) => isolation.ReadText(window, app!);
    nint[] Children(nint window) => Native.Children(window).Where(Native.IsWindowVisible).ToArray();
    nint[] Windows() => isolation.Windows(app!).Where(Native.IsWindowVisible).ToArray();
    // WM_GETTEXT on the busy editor can block while it is still opening a file.
    nint Window(string title) => Windows().SingleOrDefault(h => h != main && PrivateDesktop.ClassName(h) == "#32770" && Text(h) == title);
    nint Progress() => Windows().SingleOrDefault(h => h != main && PrivateDesktop.ClassName(h) == "#32770"
        && Children(h).Any(c => PrivateDesktop.ClassName(c) == "msctls_progress32"));
    nint Control(nint parent, string label) => Children(parent).Single(h => Text(h).Replace("&", "") == label);
    void Action(string action, string target)
        => File.AppendAllText(Path.Combine(artifacts, "actions.ndjson"), JsonSerializer.Serialize(new { action, target }) + Environment.NewLine);
    void Click(nint parent, string label)
    {
        var control = Control(parent, label); isolation.VerifyWindow(control, app!);
        if (!Native.IsWindowEnabled(control)) throw new InvalidOperationException("Cannot click a disabled native button: " + label);
        Action("button", label); ObservedWindowsCommand.PostButtonClick(control, app!.Id);
    }
    void Command(string label) => Menu("Video", label);
    void Menu(string menu, string label)
    {
        isolation.VerifyWindow(main, app!);
        long enabledSince = 0;
        Wait(() => {
            if (label == "Save Keyframes..." && Window("Generate keyframes?") != 0)
                throw new InvalidOperationException("Unexpected regeneration prompt before keyframe export");
            if (!Native.IsWindowEnabled(main)) { enabledSince = 0; return false; }
            if (enabledSince == 0) enabledSince = Stopwatch.GetTimestamp();
            return Stopwatch.GetElapsedTime(enabledSince).TotalMilliseconds >= 100;
        }, "Native main window is stably enabled before menu dispatch");
        var id = ObservedWindowsCommand.FindMenuCommand(main, app!.Id, menu, label);
        Action("menu", menu + "/" + label); ObservedWindowsCommand.PostMenuCommand(main, app.Id, id);
    }
    void Capture(nint window, string label)
    {
        Write(label + "-windows.json", Windows().Select(h => new {
            handle = h.ToString("X"), text = Text(h), class_name = PrivateDesktop.ClassName(h),
            children = Children(h).Select(c => new { handle = c.ToString("X"), text = Text(c), class_name = PrivateDesktop.ClassName(c), id = Native.GetDlgCtrlID(c) })
        }));
        isolation.VerifyWindow(window, app!);
        ScreenCapture.SaveWindowPng(window, Path.Combine(artifacts, label + ".png"));
    }
    void FileDialog(string title, string path)
    {
        nint dialog = 0;
        Wait(() => (dialog = Window(title)) != 0, "Native file dialog: " + title);
        nint edit = 0;
        Wait(() => (edit = Children(dialog).SingleOrDefault(h => PrivateDesktop.ClassName(h) == "Edit" && Native.GetDlgCtrlID(h) is 1148 or 1001)) != 0, "Native file name edit is ready");
        isolation.VerifyWindow(edit, app!); Native.SetText(edit, path);
        var button = Children(dialog).Single(h => PrivateDesktop.ClassName(h) == "Button" && Native.GetDlgCtrlID(h) == 1);
        isolation.VerifyWindow(button, app!);
        Action("file-dialog", title + "/" + Path.GetFileName(path));
        ObservedWindowsCommand.PostButtonClick(button, app!.Id);
        Wait(() => !Windows().Contains(dialog), "Native file dialog accepted: " + title);
    }
    int[] Export(string label)
    {
        var path = Path.Combine(artifacts, label + ".key.txt");
        Command("Save Keyframes..."); FileDialog("Save keyframes file", path);
        Wait(() => File.Exists(path), "Current in-memory keyframes saved: " + label);
        return Parse(path);
    }
    static int[] Parse(string path) => File.ReadAllLines(path).Skip(2).Where(line => line.Length > 0).Select(int.Parse).ToArray();
    void OpenVideo()
    {
        Command("Open Video..."); FileDialog("Open video file", video);
    }
    void ChooseTrack(int index)
    {
        nint dialog = 0;
        Wait(() => (dialog = Window("Choose video track")) != 0, "Native video track choice");
        if (index >= 0)
        {
            var tracks = Children(dialog).Where(h => Text(h).StartsWith("Track ", StringComparison.Ordinal)).ToArray();
            Require(tracks.Length == 2, "Two different video streams are offered");
            isolation.VerifyWindow(tracks[index], app!);
            Native.Post(tracks[index], 0xF5);
            Wait(() => Native.Send(tracks[index], 0xF0) == 1, "Requested track is checked");
        }
        Click(dialog, index < 0 ? "Cancel" : "OK");
        Wait(() => !Windows().Contains(dialog), "Track dialog dismissed");
    }
    bool CanGenerate()
    {
        var id = ObservedWindowsCommand.FindMenuCommand(main, app!.Id, "Video", "Generate Scene Change Keyframes...");
        return Native.MenuEnabled(main, id);
    }
    void UnsupportedInput()
    {
        var candidate = Path.Combine(Path.GetDirectoryName(video)!, "rgb555.nut");
        Require(CanGenerate(), "Prior video can generate scene cuts");
        Command("Open Video..."); FileDialog("Open video file", candidate);
        Wait(() => {
            if (Window("Generate keyframes?") != 0) throw new InvalidOperationException("Prompted on unsupported input");
            return Native.IsWindowEnabled(main) && Progress() == 0 && Native.IsResponsive(main) && !CanGenerate();
        }, "Switch to unsupported input disables generation", 30);
        var lines = File.ReadAllLines(SaveAss("unsupported"));
        var reference = lines.Single(line => line.StartsWith("Video File: ", StringComparison.Ordinal))[12..];
        Require(Path.GetFullPath(reference, artifacts).Equals(candidate, StringComparison.OrdinalIgnoreCase) &&
            !lines.Any(line => line.StartsWith("Keyframes File:", StringComparison.Ordinal)), "New video is active with no stale scene cache");
    }
    void FailedOpen()
    {
        var cancel = args[3] == "track-cancel";
        var candidate = Path.Combine(Path.GetDirectoryName(video)!, cancel ? "two.mkv" : "audio-only.mkv");
        if (args[3] == "corrupt")
        {
            candidate = Path.Combine(artifacts, "invalid.mkv");
            File.WriteAllText(candidate, "invalid media");
        }
        Require(CanGenerate(), "Generation enabled before candidate open");
        Command("Open Video..."); FileDialog("Open video file", candidate);
        if (cancel) ChooseTrack(-1);
        else
        {
            nint error = 0;
            Wait(() => (error = Window("Error loading file")) != 0, "Invalid candidate rejected");
            Native.Post(Control(error, "OK"), 0xF5);
        }
        Wait(() => Native.IsWindowEnabled(main), "Original video active");
        Require(OwnershipState("after-failure", generated, cache), "Opening failed without replacing cuts or binding");
        Require(CanGenerate(), "Generation remains enabled for the previous video");
        Command("Close Video");
        Wait(() => !CanGenerate(), "Closing disables generation");
    }
    void Legacy()
    {
        Command("Close Video"); Wait(() => !CanGenerate(), "Close before legacy cache lookup");
        var legacy = cache.Replace($"_{CacheDecoder}_v0_wwxd.kf.txt", "_wwxd.kf.txt");
        File.Move(cache, legacy);
        OpenVideo();
        if (decoder == "LsmasNative")
        {
            WaitForVideo();
            Require(OwnershipState("legacy-single", generated, legacy), "One LsmasNative stream can reuse its legacy file");
            Command("Generate Scene Change Keyframes...");
        }
        Confirm(false, "regenerate");
        Require(!Complete("regenerate") && Parse(legacy).SequenceEqual(generated), "Regeneration preserves legacy cache");
        Require(OwnershipState("new-single", generated, cache), "Regeneration binds the new stream-specific cache");
    }
    void Tracks()
    {
        var directory = Path.GetDirectoryName(manifest)!;
        int[][] expected = [[0, 500, 1000, 1500], [0, 400, 800, 1200, 1600]];
        for (int pass = 0; pass < 4; ++pass)
        {
            var index = pass % 2;
            bool reused = pass >= 2;
            var label = (reused ? "reopen-" : "generate-") + index;
            if (pass == 3)
            {
                // The ASS refers to track zero. Choose track one during linked open.
                Menu("File", "Open Subtitles..."); FileDialog("Open subtitles file", Path.Combine(artifacts, "generate-0.ass"));
            }
            else OpenVideo();
            ChooseTrack(index);
            if (!reused)
            {
                Confirm(false, label);
                Require(!Complete(label), "Track scan succeeded");
            }
            Wait(() => Native.IsWindowEnabled(main) && Progress() == 0 && Native.IsResponsive(main) && CanGenerate(),
                "Track ready for export", 30);
            Require(Window("Generate keyframes?") == 0, "No extra track prompt");
            var file = Directory.GetFiles(directory, $"*_{CacheDecoder}_v{index}_wwxd.kf.txt").Single();
            Require(Parse(file).SequenceEqual(expected[index]), "The stream-specific file contains the full expected vector");
            Require(OwnershipState(label, expected[index], file), "The selected track owns the active cuts and binding");
            if (pass == 0) File.Copy(file, file.Replace($"_{CacheDecoder}_v0_wwxd.kf.txt", "_wwxd.kf.txt"));
            Command("Close Video");
            Wait(() => !CanGenerate(), "Previous track closed");
        }
        Require(Directory.GetFiles(directory, "*.kf.txt").Length == 3, "Both track caches and the ambiguous legacy file survive track changes");
    }
    void WaitForVideo()
    {
        // The file dialog closes before indexing. Querying wx menus while the
        // decoder opens can block the UI thread until indexing completes.
        Wait(() => {
            if (Window("Generate keyframes?") != 0) throw new InvalidOperationException("Unexpected generation prompt");
            return Native.IsWindowEnabled(main) && Progress() == 0 &&
                Children(main).Any(h => PrivateDesktop.ClassName(h) == "wxGLCanvas" && Native.Height(h) >= 90) && Native.IsResponsive(main);
        }, "Video display ready after indexing", 30);
        Require(CanGenerate(), "Manual generation enabled");
    }
    void PromptPolicy()
    {
        OpenVideo();
        if (args[3] == "decline" || decoder == "LsmasNative") Confirm(false, "decline", accept: false);
        WaitForVideo();
        Require(Window("Generate keyframes?") == 0 && !File.Exists(manifest), "No automatic scan or second prompt");
        int[] index = Enumerable.Range(0, 167).Select(i => i * 12).ToArray();
        Require(OwnershipState("index", index, ""), "Original FFV1 index remains active");
        Command("Generate Scene Change Keyframes..."); Confirm(false, "manual");
        Require(!Complete("manual"), "Manual generation succeeds after skipping automatic generation");
        var file = Directory.GetFiles(Path.GetDirectoryName(manifest)!, $"*_{CacheDecoder}_v0_wwxd.kf.txt").Single();
        Command("Close Video"); Wait(() => !CanGenerate(), "Video closed after manual generation");
        OpenVideo();
        WaitForVideo();
        Require(OwnershipState("manual-reopen", [0, 500, 1000, 1500], file), "Cached cuts bypass the prompt setting");
    }
    void ChangeDecoder()
    {
        var first = cache;
        WriteKeyframes(first, Sentinel);
        var sub = SaveAss("previous-decoder");
        isolation.Stop(app!); app!.Dispose(); app = null;
        decoder = decoder == "FFmpegSource" ? "LsmasNative" : "FFmpegSource";
        Start("other-decoder");
        Menu("File", "Open Subtitles..."); FileDialog("Open subtitles file", sub);
        Confirm(false, "new-decoder");
        Require(!Complete("new-decoder"), "Other decoder has its own generation request");
        var second = Directory.GetFiles(Path.GetDirectoryName(manifest)!, $"*_{CacheDecoder}_v0_wwxd.kf.txt").Single();
        Require(Parse(first).SequenceEqual(Sentinel) && Parse(second).SequenceEqual(generated), "Decoder caches coexist");
        Require(OwnershipState("decoder-switch", generated, second), "Linked ASS cannot restore the previous decoder's cache");
    }
    nint Confirm(bool existing, string label, bool accept = true)
    {
        nint prompt = 0;
        Wait(() => (prompt = Window("Generate keyframes?")) != 0, "SceneChange generation confirmation", 30);
        Capture(prompt, label + "-confirmation");
        var elements = AutomationElement.FromHandle(prompt).FindAll(TreeScope.Descendants, Condition.TrueCondition).Cast<AutomationElement>().ToArray();
        Write(label + "-confirmation-uia.json", elements.Select(e => new { name = e.Current.Name, id = e.Current.AutomationId, type = e.Current.ControlType.ProgrammaticName, handle = e.Current.NativeWindowHandle }));
        var expected = existing ? "A cached SceneChange keyframe file already exists" : "No cached SceneChange keyframe file was found";
        Require(elements.Any(e => e.Current.Name.Contains(expected, StringComparison.Ordinal)), "Confirmation identifies " + (existing ? "existing cache" : "missing cache"));
        var choice = elements.Single(e => e.Current.ControlType == ControlType.Button && e.Current.AutomationId == (accept ? "CommandButton_6" : "CommandButton_7"));
        var button = (nint)choice.Current.NativeWindowHandle; isolation.VerifyWindow(button, app!);
        Action("button", accept ? "Generate keyframes?/Yes" : "Generate keyframes?/No"); Native.Post(button, 0xF5);
        Wait(() => !Windows().Contains(prompt), "Generation confirmation dismissed");
        if (!accept) return 0;
        nint progress = 0;
        Wait(() => (progress = Progress()) != 0, "Actual SceneChange progress dialog appeared");
        return progress;
    }
    bool Complete(string label, bool expectError = false)
    {
        nint error = 0;
        var closedProgressLog = false;
        Wait(() => {
            error = Window("Error generating keyframes");
            if (error != 0) return true;
            var progress = Progress();
            if (progress != 0 && !closedProgressLog && Children(progress).Any(h => Text(h).Replace("&", "") == "Close"))
            {
                Capture(progress, label + "-progress-log"); Click(progress, "Close"); closedProgressLog = true;
            }
            // wx briefly enables the main frame between closing progress and
            // showing the publication error. A locked destination must report it.
            return !expectError && progress == 0 && Native.IsWindowEnabled(main) && Native.IsResponsive(main);
        }, expectError ? "Publication error dialog appeared" : "SceneChange operation reached explicit error or idle", 75);
        if (error != 0)
        {
            Capture(error, label + "-error");
            var elements = AutomationElement.FromHandle(error).FindAll(TreeScope.Descendants, Condition.TrueCondition).Cast<AutomationElement>().ToArray();
            var text = elements.Select(e => e.Current.Name).Where(s => s.Length > 0).ToArray();
            Write(label + "-error.json", new { title = Text(error), text, closed_progress_log = closedProgressLog });
            var button = Control(error, "OK"); isolation.VerifyWindow(button, app!);
            Action("button", "Error generating keyframes/OK"); Native.Post(button, 0xF5);
            Wait(() => !Windows().Contains(error) && Native.IsWindowEnabled(main), "Generation error acknowledged");
        }
        Capture(main, label + "-idle"); return error != 0;
    }
    void Start(string phase = "host")
    {
        var root = Path.Combine(artifacts, phase); var profile = Path.Combine(artifacts, "host", "profile");
        Directory.CreateDirectory(Path.Combine(profile, "user"));
        if (args[3] == "ownership")
        {
            File.WriteAllText(Path.Combine(artifacts, "inspect-keys.lua"), """
                local serial = 0
                aegisub.register_macro("Inspect project keyframes", "", function(subs, selected)
                    local line = subs[selected[1]]
                    serial = serial + 1
                    line.text = serial .. ",keys=" .. table.concat(aegisub.keyframes(), ",")
                    subs[selected[1]] = line
                    aegisub.set_undo_point("Inspect project keyframes")
                end)
                """);
        }
        var settings = new Dictionary<string, object> { ["SceneChange"] = new { Backend = "wwxd" } };
        if (args[3] == "silent") settings["Video"] = new { FFmpegSource = new Dictionary<string, bool> { ["Prompt for Scene Change"] = false } };
        File.WriteAllText(Path.Combine(profile, "user", "config.json"), JsonSerializer.Serialize(new {
            Subtitle = new Dictionary<string, bool> { ["Use STC"] = false },
            Video = new Dictionary<string, object> { ["Provider"] = decoder, ["Open Audio"] = false },
            Provider = settings,
            App = new Dictionary<string, object> {
                ["First Start"] = false, ["Language"] = "en_US",
                ["Auto"] = new Dictionary<string, object> {
                    ["Backup"] = false, ["Check For Updates"] = false, ["Save"] = false, ["Save on Every Change"] = false,
                    ["Load Linked Files"] = args[3] is "ownership" or "tracks" or "decoders" ? 1 : 0
                }
            }
        }));
        var start = new ProcessStartInfo(exe) { UseShellExecute = false, WindowStyle = ProcessWindowStyle.Hidden };
        foreach (var arg in new[] { "--gui-test", "host", "--profile-dir", profile, "--artifacts", root }) start.ArgumentList.Add(arg);
        app = isolation.Start(start, args[3]);
        AutomationProtocol.WaitForReadyArtifact(Path.Combine(root, "ready.json"), app, TimeSpan.FromSeconds(20));
        main = isolation.MainWindow(app, 10);
        manifest = Path.Combine(profile, "local", "scenechangekeyframes", "manifest.json");
    }
    void Maintenance()
    {
        Command("Close Video"); Wait(() => Native.IsWindowEnabled(main), "Video closed before manifest test");
        var directory = Path.GetDirectoryName(manifest)!;
        var retained = "existing.kf.txt";
        Directory.CreateDirectory(Path.Combine(directory, retained));
        var legacy = new { entries = new[] { new { keyframes = retained }, new { keyframes = "missing.kf.txt" } } };
        File.WriteAllText(manifest, JsonSerializer.Serialize(legacy));
        OpenVideo();
        Wait(() => {
            using var stream = new FileStream(manifest, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            using var document = JsonDocument.Parse(stream);
            if (document.RootElement.ValueKind != JsonValueKind.Array) return false;
            var names = document.RootElement.EnumerateArray().Select(e => e.GetProperty("keyframes").GetString()).ToArray();
            return names.Length == 2 && names.Contains(retained) && names.Contains(Path.GetFileName(cache));
        }, "Prune only confirmed missing legacy records without eviction");
        Require(generated.SequenceEqual(Export("legacy-manifest")), "Legacy manifest maintenance keeps loaded keyframes");
        Command("Close Video"); Wait(() => Native.IsWindowEnabled(main), "Video closed after legacy manifest test");
        File.WriteAllText(manifest, "[]");
        using (var blocker = new FileStream(manifest, FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            var discarded = new TaskCompletionSource();
            using var watcher = new FileSystemWatcher(directory, "manifest_tmp_*.json");
            watcher.Deleted += (_, _) => discarded.TrySetResult();
            watcher.EnableRaisingEvents = true;
            OpenVideo();
            Wait(() => Window("Generate keyframes?") != 0 || (discarded.Task.IsCompleted && Native.IsWindowEnabled(main) && Progress() == 0), "Reopen and discard the failed manifest replacement", 30);
            Require(Window("Generate keyframes?") == 0, "Manifest failure does not request regeneration");
            Require(generated.SequenceEqual(Export("locked-manifest")), "Locked manifest keeps valid keyframes");
            Require(File.ReadAllText(manifest) == "[]", "Failed replacement preserves the original manifest");
            Require(!Directory.EnumerateFiles(Path.GetDirectoryName(manifest)!, "manifest_tmp_*.json").Any(), "Failed replacement discards the temporary manifest");
        }
        Command("Close Video"); Wait(() => Native.IsWindowEnabled(main), "Video closed before timestamp test");
        var original = File.ReadAllBytes(cache);
        using (var blocker = new FileStream(cache, FileMode.Open, FileAccess.Read, FileShare.Read | FileShare.Delete))
        {
            OpenVideo();
            Wait(() => Window("Generate keyframes?") != 0 || (Native.IsWindowEnabled(main) && Progress() == 0), "Reopen with read-only cache access", 30);
            Require(Window("Generate keyframes?") == 0, "A failed timestamp update does not request regeneration");
            Require(generated.SequenceEqual(Export("locked-cache")), "A failed timestamp update keeps loaded keyframes");
            Require(File.Exists(cache) && File.ReadAllBytes(cache).SequenceEqual(original), "A failed timestamp update preserves the cache file");
        }
    }
    void GenerateAndReuse()
    {
        OpenVideo(); Confirm(false, "initial");
        Require(!Complete("initial"), "Initial SceneChange generation succeeds without error");
        var directory = Path.GetDirectoryName(manifest)!;
        cache = Directory.GetFiles(directory, "*.kf.txt").Single();
        Require(Path.GetFileName(cache).EndsWith($"_{CacheDecoder}_v0_wwxd.kf.txt", StringComparison.Ordinal), "Generated cache identity uses the selected wwxd backend");
        generated = Parse(cache);
        Require(generated.Length >= 4 && generated[0] == 0 && generated.SequenceEqual(generated.Distinct().Order()), "Real multi-scene scan publishes at least four ordered keyframes");
        Require(generated.SequenceEqual(Export("initial-memory")), "Initial published cache equals current in-memory keyframes");
        Require(File.Exists(manifest), "Initial publication records a manifest");
        using (var document = JsonDocument.Parse(File.ReadAllText(manifest)))
            Require(document.RootElement.EnumerateArray().Any(entry => entry.GetProperty("keyframes").GetString() == Path.GetFileName(cache)
                && entry.GetProperty("video_name").GetString() == Path.GetFileName(video)), "Manifest identifies generated cache and source video");
        Snapshot("initial");
        var cacheBytes = File.ReadAllBytes(cache); var manifestBytes = File.ReadAllBytes(manifest);
        Command("Close Video"); Wait(() => Native.IsWindowEnabled(main), "Video closed");
        OpenVideo();
        Wait(() => Window("Generate keyframes?") != 0 || (Native.IsWindowEnabled(main) && Progress() == 0), "Reopening video completed", 30);
        Require(Window("Generate keyframes?") == 0, "Reopening reuses cache without asking to regenerate");
        Require(generated.SequenceEqual(Export("reopened-memory")), "Reopening restores the complete cached keyframe list");
        Require(File.ReadAllBytes(cache).SequenceEqual(cacheBytes) && File.ReadAllBytes(manifest).SequenceEqual(manifestBytes), "Cache reuse preserves cache and manifest bytes");
        Command("Show Video Details"); nint details = 0;
        Wait(() => (details = Window("Video Details")) != 0, "Native Video Details opened");
        Require(Children(details).Any(h => Text(h) == decoder), "Actual loaded decoder is " + decoder);
        Capture(details, "decoder"); Click(details, "OK"); Wait(() => !Windows().Contains(details), "Video Details dismissed");
    }
    AutomationElement[] Elements(nint window) => AutomationElement.FromHandle(window).FindAll(TreeScope.Descendants, Condition.TrueCondition).Cast<AutomationElement>().ToArray();
    string Backend()
    {
        using var config = JsonDocument.Parse(File.ReadAllText(Path.Combine(artifacts, "host", "profile", "user", "config.json")));
        return config.RootElement.GetProperty("Provider").GetProperty("SceneChange").GetProperty("Backend").GetString()!;
    }
    void SwitchBackend(string backend, string label)
    {
        var previous = Backend(); Require(previous != backend, "Preferences switch changes backend: " + label);
        Menu("View", "Options..."); nint dialog = 0;
        Wait(() => (dialog = Window("Preferences")) != 0, "Preferences opened");
        var advanced = Elements(dialog).Single(e => e.Current.ControlType == ControlType.TreeItem && e.Current.Name == "Advanced");
        ((ExpandCollapsePattern)advanced.GetCurrentPattern(ExpandCollapsePattern.Pattern)).Expand();
        var page = advanced.FindFirst(TreeScope.Children, new PropertyCondition(AutomationElement.NameProperty, "Video"));
        ((SelectionItemPattern)page.GetCurrentPattern(SelectionItemPattern.Pattern)).Select();
        nint grid = 0;
        Wait(() => {
            grid = (nint)(Elements(dialog).SingleOrDefault(e => e.Current.Name == "wxPropertyGrid" && e.Current.NativeWindowHandle != 0)?.Current.NativeWindowHandle ?? 0);
            return grid != 0;
        }, "Advanced Video property grid is ready");
        isolation.VerifyWindow(grid, app!);
        var gridPath = Path.Combine(artifacts, label + "-grid.png"); ScreenCapture.SaveWindowPng(grid, gridPath);
        using (var bitmap = new System.Drawing.Bitmap(gridPath))
        {
            var x = bitmap.Width * 3 / 4; var y = bitmap.Height - 10;
            while (y > 30 && bitmap.GetPixel(x, y).R > 245 && bitmap.GetPixel(x, y).G > 245 && bitmap.GetPixel(x, y).B > 245) --y;
            Require(y > 30, "Rendered final backend row has an observable lower border: " + label);
            Write(label + "-locator.json", new { grid_width = bitmap.Width, grid_height = bitmap.Height, click_x = x, click_y = y - 10, previous_backend = previous });
            Native.ClickAt(grid, x, y - 10);
        }
        AutomationElement? combo = null;
        Wait(() => (combo = Elements(dialog).SingleOrDefault(e => e.Current.Name == "wxOwnerDrawnComboBox" && e.Current.NativeWindowHandle != 0)) is not null, "SceneChange backend editor appeared");
        var comboHandle = (nint)combo!.Current.NativeWindowHandle; isolation.VerifyWindow(comboHandle, app!);
        Capture(dialog, label + "-current");
        Native.ClickAt(comboHandle, (int)combo.Current.BoundingRectangle.Width - 8, (int)combo.Current.BoundingRectangle.Height / 2);
        nint popup = 0;
        Wait(() => (popup = Windows().SingleOrDefault(h => Text(h) == "panel" && Children(h).Any(c => Text(c) == "wxVListBox"))) != 0, "Actual backend choices popup appeared");
        var list = Children(popup).Single(h => Text(h) == "wxVListBox"); isolation.VerifyWindow(list, app!);
        Wait(() => Native.Height(popup) >= combo.Current.BoundingRectangle.Height * 2.5, "Backend popup has expanded to all three actual choices");
        Capture(popup, label + "-choices");
        Native.PostKey(comboHandle, backend == "scxvid" ? 0x26 : 0x28); Native.PostKey(comboHandle, 0x0D);
        var apply = Control(dialog, "Apply");
        Wait(() => Native.IsWindowEnabled(apply), "Backend selection creates a pending Preferences change");
        Capture(dialog, label + "-selected"); Click(dialog, "Apply");
        Wait(() => {
            if (Window("Generate keyframes?") != 0 || Progress() != 0) throw new InvalidOperationException("Backend Apply unexpectedly prompted or scanned scene changes");
            return !Native.IsWindowEnabled(apply) && Backend() == backend;
        }, "Real Preferences Apply persists the selected backend without generation");
        Require(Backend() == backend, "Actual persisted backend after native Apply is " + backend + ": " + label);
        Capture(dialog, label + "-applied"); Click(dialog, "Cancel");
        Wait(() => !Windows().Contains(dialog) && Native.IsWindowEnabled(main), "Preferences closed after Apply");
    }
    string SaveAss(string label)
    {
        var path = Path.Combine(artifacts, label + ".ass");
        Menu("File", "Save Subtitles as..."); FileDialog("Save subtitles file", path);
        Wait(() => File.Exists(path) && !Text(main).StartsWith('*'), "Native ASS Save As completed: " + label);
        return path;
    }
    bool OwnershipState(string label, int[] expected, string expectedFile)
    {
        var actual = Export(label + "-memory"); var ass = SaveAss(label);
        var reference = File.ReadAllLines(ass).SingleOrDefault(line => line.StartsWith("Keyframes File: ", StringComparison.Ordinal))?[16..] ?? "";
        var resolved = reference.Length == 0 ? "" : Path.GetFullPath(Path.Combine(Path.GetDirectoryName(ass)!, reference));
        Write(label + "-ownership.json", new { expected_keyframes = expected, actual_keyframes = actual, keyframes_file = reference, expected_file = expectedFile.Length == 0 ? "" : Path.GetRelativePath(artifacts, expectedFile) });
        var memory = Check(actual.SequenceEqual(expected), label + ": full in-memory keyframe vector retains the expected owner");
        var owner = Check(string.Equals(resolved, expectedFile, StringComparison.OrdinalIgnoreCase), label + ": native ASS preserves the expected Keyframes File reference");
        return memory && owner;
    }
    static void WriteKeyframes(string path, int[] frames)
        => File.WriteAllText(path, "# keyframe format v1\nfps 0\n" + string.Join('\n', frames) + "\n", new UTF8Encoding(false));
    void OpenKeyframes(string path)
    {
        Command("Open Keyframes..."); FileDialog("Open keyframes file", path);
    }
    void CheckLuaSnapshot(string label, int[] expected, string binding)
    {
        Menu("Automation", "Inspect project keyframes");
        Wait(() => Text(main).StartsWith('*') && Native.IsWindowEnabled(main), "Lua wrote the current keyframe snapshot");
        var lines = File.ReadAllLines(SaveAss(label));
        Require(lines.Any(line => line.StartsWith("Dialogue:") && line.EndsWith(",keys=" + string.Join(',', expected))),
            label + " exposes the project frame list to Lua");
        var path = lines.SingleOrDefault(line => line.StartsWith("Keyframes File: "))?[16..] ?? "";
        Require((path.Length == 0 ? "" : Path.GetFullPath(path, artifacts)).Equals(binding, StringComparison.OrdinalIgnoreCase),
            label + " saves the expected ASS binding independently of list length");
    }
    void RejectOverflowingScene()
    {
        // The external list extends past the test video. The scene
        // starts at zero, but its final midpoint exceeds the signed ms range.
        var timecodes = Path.Combine(artifacts, "slow-timecodes.txt");
        File.WriteAllText(timecodes, "# timecode format v1\nAssume 0.0005\n", new UTF8Encoding(false));
        Command("Open Timecodes File..."); FileDialog("Open Timecodes File", timecodes);
        var before = File.ReadAllLines(SaveAss("before-scene-snap"));
        Require(before.Any(line => line.StartsWith("Timecodes File: ") && line.EndsWith("slow-timecodes.txt")),
            "The slow timecodes are bound before snapping");
        Menu("Timing", "Snap to Scene");
        nint warning = 0;
        Wait(() => (warning = Window("Invalid timing")) != 0 || Text(main).StartsWith('*'), "Scene snap completed");
        Require(warning != 0, "An unrepresentable scene end is rejected before committing");
        var elements = Elements(warning);
        Require(elements.Any(e => e.Current.Name.Contains("outside the supported range")), "The warning explains the range failure");
        Require(elements.Any(e => e.Current.AutomationId == "CommandButton_2"), "Observed the wxMSW only-OK button");
        isolation.VerifyWindow(warning, app!);
        Native.Send(warning, 0x466, 2); // TDM_CLICK_BUTTON, wxMSW only-OK uses IDCANCEL.
        Wait(() => !Windows().Contains(warning) && Native.IsWindowEnabled(main), "Range warning dismissed");
        Require(!Text(main).StartsWith('*'), "Rejected snap keeps the document clean");
        Require(File.ReadAllLines(SaveAss("after-scene-snap")).SequenceEqual(before), "Rejected snap preserves the entire ASS");
    }
    void Ownership()
    {
        var wwxd = cache;
        SwitchBackend("scxvid", "prepare-scxvid");
        Command("Generate Scene Change Keyframes..."); Confirm(false, "prepare-scxvid");
        Require(!Complete("prepare-scxvid"), "Second backend cache is prepared by real SceneChange generation");
        var scxvid = Directory.GetFiles(Path.GetDirectoryName(cache)!, "*_scxvid.kf.txt").Single();
        Require(Parse(scxvid).Length >= 4, "Real scxvid generation produced a multi-scene cache");
        int[] wwxdFrames = [0, 17, 83, 301], scxvidFrames = [0, 23, 137, 503], linkedFrames = [0, 11, 47, 257];
        WriteKeyframes(wwxd, wwxdFrames); WriteKeyframes(scxvid, scxvidFrames);
        var wwxdBytes = File.ReadAllBytes(wwxd); var scxvidBytes = File.ReadAllBytes(scxvid); var manifestBytes = File.ReadAllBytes(manifest);
        File.Copy(wwxd, Path.Combine(artifacts, "prepared-wwxd.kf.txt")); File.Copy(scxvid, Path.Combine(artifacts, "prepared-scxvid.kf.txt")); File.Copy(manifest, Path.Combine(artifacts, "prepared-manifest.json"));
        SwitchBackend("wwxd", "prepare-wwxd");
        Require(OwnershipState("prepared-wwxd", wwxdFrames, wwxd), "Setup selects the known WWXD cache through a real backend change");

        var manual = Path.Combine(artifacts, "manual.kf.txt"); WriteKeyframes(manual, Sentinel); OpenKeyframes(manual);
        Require(OwnershipState("manual-before", Sentinel, manual), "Manual external keyframes are natively loaded before switching");
        SwitchBackend("scxvid", "manual-to-scxvid");
        var manualPreserved = OwnershipState("manual-after", Sentinel, manual);

        var linked = Path.Combine(artifacts, "linked.kf.txt"); WriteKeyframes(linked, linkedFrames);
        var fixture = Path.Combine(artifacts, "linked-fixture.ass");
        var lines = File.ReadAllLines(Path.Combine(artifacts, "manual-before.ass")).ToList();
        File.WriteAllLines(fixture, lines.Select(line => line.StartsWith("Keyframes File: ", StringComparison.Ordinal) ? "Keyframes File: linked.kf.txt" : line), new UTF8Encoding(true));
        Menu("File", "Open Subtitles..."); FileDialog("Open subtitles file", fixture);
        AutomationManager.Add(main, app!, artifacts, "inspect-keys.lua");
        Require(OwnershipState("linked-before", linkedFrames, linked), "Real ASS Open automatically loads its associated external keyframes");
        SwitchBackend("wwxd", "linked-to-wwxd");
        var linkedPreserved = OwnershipState("linked-after", linkedFrames, linked);

        Command("Close Keyframes"); var defaults = Export("provider-default-memory");
        Require(defaults.Length > 0 && !defaults.SequenceEqual(scxvidFrames), "Provider defaults are nonempty and distinguishable from cached sentinels");
        Require(OwnershipState("provider-default-before", defaults, ""), "Close Keyframes restores provider defaults and clears ownership path");
        SwitchBackend("scxvid", "default-to-scxvid");
        var defaultRefreshed = OwnershipState("provider-default-after", scxvidFrames, scxvid);
        SwitchBackend("wwxd", "scenechange-to-wwxd");
        var sceneChanged = OwnershipState("scenechange-hit", wwxdFrames, wwxd);
        var unchanged = Check(File.ReadAllBytes(wwxd).SequenceEqual(wwxdBytes) && File.ReadAllBytes(scxvid).SequenceEqual(scxvidBytes)
            && File.ReadAllBytes(manifest).SequenceEqual(manifestBytes), "Cache-hit ownership switches preserve both cache files and the complete manifest bytes");
        File.Copy(wwxd, Path.Combine(artifacts, "before-miss-wwxd.kf.txt")); File.Copy(scxvid, Path.Combine(artifacts, "before-miss-scxvid.kf.txt"));
        File.Copy(manifest, Path.Combine(artifacts, "before-miss-manifest.json"));
        using var beforeManifest = JsonDocument.Parse(manifestBytes);
        var wwxdEntry = beforeManifest.RootElement.EnumerateArray().Single(e => e.GetProperty("keyframes").GetString() == Path.GetFileName(wwxd)).Clone();
        var removed = Path.Combine(artifacts, "scxvid-cache-removed-for-miss.kf.txt"); File.Move(scxvid, removed);
        bool missDefault, missPreserved;
        try {
            SwitchBackend("scxvid", "scenechange-miss");
            missDefault = OwnershipState("scenechange-miss", defaults, "");
            missPreserved = Check(!File.Exists(scxvid) && File.ReadAllBytes(wwxd).SequenceEqual(wwxdBytes), "Cache miss does not generate a new target cache or alter the other backend cache");
            using var afterManifest = JsonDocument.Parse(File.ReadAllBytes(manifest));
            missPreserved &= Check(afterManifest.RootElement.EnumerateArray().Any(e => e.GetProperty("keyframes").GetString() == Path.GetFileName(wwxd) && JsonElement.DeepEquals(e, wwxdEntry)), "Cache miss retains the unremoved backend's manifest entry");
            File.Copy(manifest, Path.Combine(artifacts, "after-miss-manifest.json"));
        }
        finally { File.Move(removed, scxvid); }
        Require(manualPreserved && linkedPreserved && defaultRefreshed && sceneChanged && missDefault && unchanged && missPreserved, "Backend changes respect manual, linked, provider-default, and SceneChange keyframe ownership");

        SwitchBackend("wwxd", "before-read-failure");
        using (var locked = File.Open(scxvid, FileMode.Open, FileAccess.Read, FileShare.None))
        {
            SwitchBackend("scxvid", "locked-scxvid");
            Require(OwnershipState("read-failure", wwxdFrames, wwxd), "A transient cache read failure keeps the published list and binding");
        }
        Require(File.ReadAllBytes(scxvid).SequenceEqual(scxvidBytes), "A read failure does not discard the cache");
        SwitchBackend("wwxd", "before-non-file");
        File.Move(scxvid, removed);
        try
        {
            Directory.CreateDirectory(scxvid);
            SwitchBackend("scxvid", "non-file-scxvid");
            Require(OwnershipState("non-file", wwxdFrames, wwxd), "A cache path that is not a file is not a cache miss");
        }
        finally
        {
            if (Directory.Exists(scxvid)) Directory.Delete(scxvid);
            File.Move(removed, scxvid);
        }
        WriteKeyframes(wwxd, []);
        SwitchBackend("wwxd", "empty-wwxd");
        CheckLuaSnapshot("empty-cache", [], wwxd);
        Command("Close Keyframes");
        Require(OwnershipState("after-empty-cache", defaults, ""), "Closing an empty cache restores provider defaults");
        var empty = Path.Combine(artifacts, "empty.kf.txt"); WriteKeyframes(empty, []); OpenKeyframes(empty);
        SwitchBackend("scxvid", "empty-manual");
        CheckLuaSnapshot("empty-file", [], empty);
        int[] external = [0, 53687091, int.MaxValue];
        WriteKeyframes(manual, external); OpenKeyframes(manual);
        RejectOverflowingScene();
        Command("Close Video");
        CheckLuaSnapshot("closed-video", external, manual);
        Command("Close Keyframes");
        CheckLuaSnapshot("closed-both", [], "");
    }
    void StageSentinel()
    {
        Require(!generated.SequenceEqual(Sentinel), "Recognizable existing cache differs from the actual scan result");
        File.WriteAllText(cache, "# keyframe format v1\nfps 0\n" + string.Join('\n', Sentinel) + "\n", new UTF8Encoding(false));
        Command("Open Keyframes..."); FileDialog("Open keyframes file", cache);
        Require(Export("sentinel-memory").SequenceEqual(Sentinel), "Legal recognizable cache is loaded through the native keyframe command");
        Snapshot("before-operation");
    }
    void Snapshot(string label)
    {
        foreach (var pair in new[] { (cache, "cache.kf.txt"), (manifest, "manifest.json") })
            if (File.Exists(pair.Item1)) File.Copy(pair.Item1, Path.Combine(artifacts, label + "-" + pair.Item2), true);
        Write(label + "-state.json", new {
            cache_exists = File.Exists(cache), cache_copy = File.Exists(cache) ? label + "-cache.kf.txt" : null,
            manifest_exists = File.Exists(manifest), manifest_copy = File.Exists(manifest) ? label + "-manifest.json" : null,
            cache_files = Directory.GetFiles(Path.GetDirectoryName(manifest)!).Select(Path.GetFileName).Order().ToArray()
        });
    }
    bool Preserved(string label, byte[] cacheBytes, byte[] manifestBytes)
    {
        Snapshot(label);
        var bytes = Check(File.Exists(cache) && File.ReadAllBytes(cache).SequenceEqual(cacheBytes), label + ": existing cache bytes are preserved");
        var metadata = Check(File.Exists(manifest) && File.ReadAllBytes(manifest).SequenceEqual(manifestBytes), label + ": manifest bytes are preserved");
        var memory = Check(Export(label + "-memory").SequenceEqual(Sentinel), label + ": current in-memory keyframes are preserved");
        return bytes && metadata && memory;
    }
    void Cancel()
    {
        var cacheBytes = File.ReadAllBytes(cache); var manifestBytes = File.ReadAllBytes(manifest);
        Command("Generate Scene Change Keyframes..."); var progress = Confirm(true, "cancel");
        nint gauge = 0; long position = 0;
        Wait(() => {
            gauge = Children(progress).SingleOrDefault(h => PrivateDesktop.ClassName(h) == "msctls_progress32");
            if (gauge == 0) return false;
            isolation.VerifyWindow(gauge, app!); position = Native.Send(gauge, 0x408);
            return position > 0 && position < 270;
        }, "SceneChange has made nonzero progress before cancellation");
        Write("cancel-progress.json", new { value = position, maximum = 300 });
        Capture(progress, "cancel-in-progress");
        isolation.VerifyWindow(gauge, app!); var clickPosition = Native.Send(gauge, 0x408);
        Require(clickPosition > 0 && clickPosition < 270 && Native.IsWindowEnabled(Control(progress, "Cancel")), "Cancel is clicked while the observed scan progress is still active");
        Write("cancel-click-progress.json", new { value = clickPosition, maximum = 300, cancel_enabled = true });
        Click(progress, "Cancel");
        var error = Complete("cancel");
        var preserved = Preserved("after-cancel", cacheBytes, manifestBytes);
        Require(!error && preserved, "Cancellation is not a publication failure and preserves the last usable cache transaction");
        Retry("cancel-retry", cacheBytes, manifestBytes);
    }
    void CancelPublication(nint progress)
    {
        var button = Control(progress, "Cancel"); isolation.VerifyWindow(button, app!);
        var directory = Path.GetDirectoryName(cache)!;
        var pattern = Path.GetFileNameWithoutExtension(cache) + "_tmp_*" + Path.GetExtension(cache);
        string? temporary = null;
        Wait(() => {
            temporary = Directory.GetFiles(directory, pattern).SingleOrDefault();
            return temporary is not null && Parse(temporary).SequenceEqual(generated);
        }, "Completed scene scan reached the locked keyframe publication retry window", 75);
        var observed = Stopwatch.GetTimestamp();
        isolation.VerifyWindow(button, app!);
        var exists = File.Exists(temporary); var enabled = Native.IsWindowEnabled(button); var label = Text(button).Replace("&", "");
        if (exists && enabled && label == "Cancel") ObservedWindowsCommand.PostButtonClick(button, app!.Id);
        var clickMilliseconds = Stopwatch.GetElapsedTime(observed).TotalMilliseconds;
        Action("button", "Publication retry/Cancel");
        Write("publication-cancel-click.json", new {
            temporary = Path.GetFileName(temporary), complete_scan_output_observed = true,
            temporary_exists_at_click = exists, cancel_enabled_at_click = enabled,
            button_label_at_click = label, milliseconds_from_observation_to_post = clickMilliseconds
        });
        Require(exists && enabled && label == "Cancel", "Cancel is posted while complete output awaits publication and the native Cancel button is enabled");
        bool acceptedEnabled = true; string acceptedLabel = "";
        Wait(() => {
            acceptedEnabled = Native.IsWindowEnabled(button); acceptedLabel = Text(button);
            return !acceptedEnabled && acceptedLabel == "Cancelling...";
        }, "Native progress runner accepted cancellation during failed publication");
        Write("publication-cancel-accepted.json", new { cancel_enabled = acceptedEnabled, button_label = acceptedLabel });
        Capture(progress, "publication-cancelling");
    }
    void Publication(bool cancelDuringPublication)
    {
        var cacheBytes = File.ReadAllBytes(cache); var manifestBytes = File.ReadAllBytes(manifest);
        using (var blocker = new FileStream(cache, FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            Write("publication-lock.json", new { access = "Read", share = "Read", allows_readers = true, allows_replace_or_delete = false });
            if (cancelDuringPublication)
                Require(!Directory.GetFiles(Path.GetDirectoryName(cache)!, "*_tmp_*").Any(), "No stale temporary output exists before the publication-cancel operation");
            Command("Generate Scene Change Keyframes..."); var progress = Confirm(true, "blocked");
            if (cancelDuringPublication) CancelPublication(progress);
            var error = Complete("blocked", expectError: true);
            var preserved = Preserved("after-blocked", cacheBytes, manifestBytes);
            var reported = Check(error, cancelDuringPublication
                ? "Publication failure remains an explicit Error generating keyframes even when the progress runner is cancelled"
                : "Blocked replacement reports an explicit Error generating keyframes rather than success");
            var cleaned = Check(!Directory.GetFiles(Path.GetDirectoryName(cache)!).Any(path => Path.GetFileName(path).Contains("_tmp_", StringComparison.Ordinal)), "Failed keyframe publication removes its unpublished temporary file");
            Require(reported && preserved && cleaned, "Failed publication preserves cache, manifest, and active keyframes");
        }
        Retry("unlocked-retry", cacheBytes, manifestBytes);
    }
    void Retry(string label, byte[] cacheBytes, byte[] manifestBytes)
    {
        Command("Generate Scene Change Keyframes..."); Confirm(true, label);
        Require(!Complete(label), "A new user-requested generation succeeds after the prior operation");
        Snapshot("after-" + label);
        Require(Parse(cache).SequenceEqual(generated) && !File.ReadAllBytes(cache).SequenceEqual(cacheBytes), "Retry replaces recognizable old bytes with actual SceneChange output");
        Require(Export(label + "-memory").SequenceEqual(generated), "Retry publishes the complete new keyframes into current memory");
        Require(File.ReadAllBytes(manifest).SequenceEqual(manifestBytes), "Retry retains the correct existing manifest identity");
    }
}

static class Native
{
    delegate bool Callback(nint window, nint data);
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] static extern nint GetMenu(nint window);
    [DllImport("user32.dll")] static extern nint GetSubMenu(nint menu, int position);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(nint menu);
    [DllImport("user32.dll")] static extern uint GetMenuState(nint menu, uint item, uint flags);
    public static bool IsResponsive(nint window) => SendMessage(window, 0, 0, 0, 0x22, 100, out _) != 0;
    public static bool MenuEnabled(nint window, int id)
    {
        var bar = GetMenu(window);
        var popup = Enumerable.Range(0, GetMenuItemCount(bar)).Select(i => GetSubMenu(bar, i))
            .Single(m => GetMenuState(m, (uint)id, 0) != uint.MaxValue);
        Send(window, 0x117, popup);
        try
        {
            var state = GetMenuState(popup, (uint)id, 0);
            if (state == uint.MaxValue) throw new InvalidOperationException("Video menu item disappeared");
            return (state & 3) == 0;
        }
        finally { Send(window, 0x125, popup); }
    }
    [DllImport("user32.dll")] static extern bool GetWindowRect(nint window, out Rect rect);
    public static int Height(nint window) { if (!GetWindowRect(window, out var rect)) throw new Win32Exception(Marshal.GetLastPInvokeError()); return rect.Bottom - rect.Top; }
    [DllImport("user32.dll")] static extern bool EnumChildWindows(nint parent, Callback callback, nint data);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(nint window);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(nint window);
    [DllImport("user32.dll")] public static extern int GetDlgCtrlID(nint window);
    [DllImport("user32.dll", EntryPoint = "PostMessageW")] static extern bool PostMessage(nint window, uint message, nint wp, nint lp);
    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW")] static extern nint SendMessage(nint window, uint message, nint wp, nint lp, uint flags, uint timeout, out nint result);
    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW", CharSet = CharSet.Unicode)] static extern nint SendText(nint window, uint message, nint wp, string lp, uint flags, uint timeout, out nint result);
    public static nint[] Children(nint parent) { List<nint> found = []; Callback callback = (h, _) => { found.Add(h); return true; }; EnumChildWindows(parent, callback, 0); GC.KeepAlive(callback); return found.ToArray(); }
    public static void PostKey(nint window, int key) { if (!PostMessage(window, 0x100, key, 1) || !PostMessage(window, 0x101, key, unchecked((int)0xC0000001))) throw new InvalidOperationException("Native local key failed"); }
    public static void ClickAt(nint window, int x, int y) { var point = (nint)(x | y << 16); if (!PostMessage(window, 0x201, 1, point) || !PostMessage(window, 0x202, 0, point)) throw new InvalidOperationException("Native local mouse click failed"); }
    public static long Send(nint window, uint message, nint argument = 0) { if (SendMessage(window, message, argument, 0, 0x22, 1000, out var result) == 0) throw new TimeoutException("Native window message"); return result.ToInt64(); }
    public static void Post(nint window, uint message) { if (!PostMessage(window, message, 0, 0)) throw new InvalidOperationException("Native button click failed"); }
    public static void SetText(nint window, string value) { if (SendText(window, 0xC, 0, value, 0x22, 1000, out _) == 0) throw new TimeoutException("Native file name entry"); }
}
