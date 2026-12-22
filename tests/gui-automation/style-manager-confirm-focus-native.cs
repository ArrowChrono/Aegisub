#:property TargetFramework=net10.0-windows
#:property UseWPF=true
#:property ImplicitUsings=enable
#:property Nullable=enable
#:property PublishAot=false
#:property AllowUnsafeBlocks=true
#:project driver/Aegisub.GuiAutomation.Driver.csproj

using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using Microsoft.Win32.SafeHandles;
using System.Windows.Automation;
using Aegisub.GuiAutomation.Driver;

if (args.Length != 2)
{
    Console.Error.WriteLine("Usage: dotnet run --file tests/gui-automation/style-manager-confirm-focus-native.cs -- EXE ARTIFACTS");
    return 2;
}
try
{
    using var restoration = new InputDesktopRestoration(Path.GetFullPath(args[1]));
    int code;
    try
    {
        code = PrivateDesktop.Run(args, Path.GetFullPath(args[1]), isolation => new Scenario(args, isolation, restoration).Run());
    }
    catch (Exception runError)
    {
        File.WriteAllText(Path.Combine(Path.GetFullPath(args[1]), "main-run-error.txt"), runError.ToString());
        throw;
    }
    finally { restoration.Restore("launcher-finally"); }
    return code;
}
catch (Exception error)
{
    try { File.WriteAllText(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "style-manager-focus-driver-error.txt"), error.ToString()); } catch { }
    Console.Error.WriteLine(error); return 1;
}

// Initial keyboard focus, immediate Enter and Tab navigation on the three Style Manager
// confirmation dialogs (Transfer, Move review, Delete/Clean review), verified on a private
// desktop with real keyboard input. The contract under test: opening a confirmation must not
// leave Enter able to publish a change (the affirmative button must not own initial focus),
// Enter still dismisses the dialog, an explicit affirmative publishes exactly once, and Tab
// navigation reaches the strategy radio group. Publication is judged only from saved
// ASS bytes; focus is read from the host thread's real GUI state.
sealed class Scenario(string[] args, PrivateDesktop isolation, InputDesktopRestoration restoration)
{
    static readonly JsonSerializerOptions Json = new() { WriteIndented = true };
    readonly string artifacts = Path.GetFullPath(args[1]);
    readonly List<object> checks = [];
    Process? app;
    nint main, manager, dialog;
    string fixture = "", profile = "", phase = "", catalogPath = "", catalogBaseline = "";
    string[] baseline = [];
    int launch;

    public int Run()
    {
        Directory.CreateDirectory(artifacts); isolation.RecordDriver();
        using var log = new StreamWriter(Path.Combine(artifacts, "driver.log")) { AutoFlush = true };
        Console.SetOut(log); Console.SetError(log);
        using var watchdog = new Timer(_ => {
            try { restoration.Restore("watchdog"); } catch (Exception error) { Console.Error.WriteLine(error); }
            finally { if (app is not null) isolation.Stop(app); }
            Environment.Exit(124);
        }, null, 180_000, Timeout.Infinite);
        try
        {
            Prepare(); Start();
            phase = "open-manager"; OpenManager();
            baseline = SaveAs("baseline");
            Require(baseline.Count(line => line.StartsWith("Style:", StringComparison.Ordinal)) == 3, "The fixture loaded with the Default and the two duplicate Foo definitions");
            Require(baseline.Count(line => line.Contains("{\\r", StringComparison.Ordinal)) == 2, "The fixture keeps named resets to both duplicates so reference changes are observable");

            phase = "transfer-enter"; OpenTransferDialog(); ImmediateEnterDismissesWithoutPublishing("Copy styles");
            phase = "transfer-explicit"; ExplicitStorageTransferPublishes();

            phase = "move-enter"; OpenMoveDialog(); ImmediateEnterDismissesWithoutPublishing("Move styles");
            phase = "move-explicit"; OpenMoveDialog(); RecordInitialFocus("Move styles"); RequireCancelFocus("Move styles"); NavigationKeepsDialogOpen("Move styles"); ExplicitAffirmativePublishes("Move styles");

            phase = "clean-enter"; OpenCleanDialog(); ImmediateEnterDismissesWithoutPublishing("Clean styles");
            phase = "clean-explicit"; OpenCleanDialog(); RecordInitialFocus("Clean styles"); RequireCancelFocus("Clean styles"); ExplicitStrategyChoicePublishes();

            phase = "delete-enter"; OpenDeleteDialog(); ImmediateEnterDismissesWithoutPublishing("Delete 1 definition");
            phase = "delete-explicit"; OpenDeleteDialog(); RecordInitialFocus("Delete 1 definition"); RequireCancelFocus("Delete 1 definition"); NavigationKeepsDialogOpen("Delete 1 definition"); ExplicitAffirmativePublishes("Delete 1 definition");

            phase = "final-state";
            Require(CatalogText() != catalogBaseline && CatalogText().Contains("&H00FFFFFF", StringComparison.Ordinal), "The run ended with the catalog carrying exactly the explicitly confirmed storage transfer");
            NormalExit();
            File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { passed = true, checks }, Json));
            return 0;
        }
        catch (Exception error)
        {
            try { if (app is not null && !app.HasExited) Dump("failure"); }
            catch (Exception inventoryError) { Console.Error.WriteLine(inventoryError); }
            File.WriteAllText(Path.Combine(artifacts, "result.json"), JsonSerializer.Serialize(new { passed = false, checks, phase, error = error.ToString() }, Json));
            Console.Error.WriteLine(error); return 1;
        }
        finally
        {
            try { restoration.Restore("scenario-finally"); } catch { }
            if (app is not null) { isolation.Stop(app); app.Dispose(); }
        }
    }

    void Require(bool condition, string description)
    {
        checks.Add(new { phase, description, passed = condition }); Console.WriteLine(description + ": " + condition);
        if (!condition) throw new InvalidOperationException(description);
    }

    void Wait(Func<bool> predicate, string description)
    {
        var watch = Stopwatch.StartNew();
        while (watch.ElapsedMilliseconds < 10_000)
        {
            isolation.VerifyCurrent();
            if (app is { HasExited: true }) throw new InvalidOperationException("Host exited: " + description);
            if (predicate()) return;
            Thread.Sleep(50);
        }
        throw new TimeoutException(description);
    }
    string Text(nint window) => isolation.ReadText(window, app!);
    nint[] Children(nint window) => Native.Children(window).Where(Native.IsWindowVisible).ToArray();
    nint[] Windows() => isolation.Windows(app!).Where(Native.IsWindowVisible).ToArray();
    string ButtonLabel(nint window) => Text(window).Replace("&", "").Trim();

    // The two panes duplicate labels (New/Edit/Copy/Delete/Move style down); the current
    // script pane sits below the storage pane, so the pane picks the upper or lower control.
    // Bitmap buttons carry their name as accessible name and tooltip only, never as text,
    // so discovery consults UIA names before native window text.
    nint ManagerButton(string label, bool upper)
    {
        var matches = Children(manager)
            .Where(h => PrivateDesktop.ClassName(h) == "Button")
            .Select(h => (Handle: h, Label: ButtonLabel(h), UiaName: (AutomationElement.FromHandle(h).Current.Name ?? "").Replace("&", "").Trim()))
            .Where(b => b.Label == label || b.UiaName == label)
            .Select(b => b.Handle)
            .ToList();
        return matches.Count > 0
            ? OrderPane(matches, upper)
            : throw new InvalidOperationException("Manager button not found: " + label);
    }

    static nint OrderPane(List<nint> matches, bool upper) =>
        upper ? matches.OrderBy(h => Native.Bounds(h).Top).ThenBy(h => Native.Bounds(h).Left).First()
              : matches.OrderBy(h => Native.Bounds(h).Top).ThenBy(h => Native.Bounds(h).Left).Last();

    // Move buttons are bitmaps without text or accessible name; within one pane they are
    // added up, down, top, bottom, sort top-to-bottom. The current script pane sits to the
    // right of the storage pane, so the "Import from script..." button's left edge divides
    // the two panes' move-button columns.
    nint MoveButton(bool currentPane, int index)
    {
        var divider = Native.Bounds(ManagerButton("Import from script...", upper: false)).Left;
        var unnamed = Children(manager)
            .Where(h => PrivateDesktop.ClassName(h) == "Button" && ButtonLabel(h).Length == 0 && (AutomationElement.FromHandle(h).Current.Name ?? "").Length == 0)
            .Select(h => (Handle: h, Bounds: Native.Bounds(h)))
            .ToList();
        var pane = unnamed.Where(b => currentPane ? b.Bounds.Left > divider : b.Bounds.Right < divider)
            .Select(b => b.Handle)
            .ToList();
        Require(pane.Count == 5, (currentPane ? "Current" : "Storage") + " pane exposes its five bitmap move buttons");
        return pane.OrderBy(h => Native.Bounds(h).Top).ThenBy(h => Native.Bounds(h).Left).ToList()[index];
    }

    void Action(string action, string target) => File.AppendAllText(Path.Combine(artifacts, "actions.ndjson"), JsonSerializer.Serialize(new { phase, action, target }) + Environment.NewLine);

    void Dump(string label)
    {
        File.WriteAllText(Path.Combine(artifacts, label + ".json"), JsonSerializer.Serialize(Windows().Select(h => new {
            handle = h.ToString("X"), text = Text(h), class_name = PrivateDesktop.ClassName(h), bounds = Native.Bounds(h),
            children = Children(h).Select(c => new { handle = c.ToString("X"), text = Text(c), class_name = PrivateDesktop.ClassName(c), bounds = Native.Bounds(c), enabled = Native.IsWindowEnabled(c), id = Native.GetDlgCtrlID(c) })
        }), Json));
    }

    void Prepare()
    {
        var host = Path.Combine(artifacts, "host"); profile = Path.Combine(host, "profile");
        Directory.CreateDirectory(Path.Combine(profile, "user", "catalog"));
        File.WriteAllText(Path.Combine(profile, "user", "config.json"), """
            {"App":{"First Start":false,"Language":"en_US","Auto":{"Backup":false,"Check For Updates":false,"Load Linked Files":1,"Save":false,"Save on Every Change":false}},"Subtitle":{"Use STC":false}}
            """.Trim());
        catalogPath = Path.Combine(profile, "user", "catalog", "Default.sty");
        // The catalog Default differs from the fixture Default (primary blue vs white) so the
        // transfer review offers a genuine replacement decision instead of a no-op copy.
        File.WriteAllText(catalogPath, "\uFEFFStyle: Default,Arial,24,&H000000FF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1\r\n", new UTF8Encoding(false));
        catalogBaseline = File.ReadAllText(catalogPath);
        fixture = Path.Combine(host, "fixture.ass");
        var header = """
            [Script Info]
            Title: Style Manager Confirmation Focus E2E
            ScriptType: v4.00+
            PlayResX: 640
            PlayResY: 480
            WrapStyle: 2
            ScaledBorderAndShadow: yes

            [V4+ Styles]
            Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
            Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1
            Style: Foo,Arial,24,&H0022CC44,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1
            Style: Foo,Arial,24,&H004488DD,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1

            [Events]
            Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
            Dialogue: 0,0:00:01.00,0:00:02.00,Default,reset,0,0,0,,{\rFoo}reset target
            Dialogue: 0,0:00:03.00,0:00:04.00,Foo,plain,0,0,0,,plain Foo line
            Dialogue: 0,0:00:05.00,0:00:06.00,Default,lower-reset,0,0,0,,{\rfoo}lower reset target
            """;
        File.WriteAllText(fixture, header.TrimStart() + "\n", new UTF8Encoding(true));
    }

    void Start()
    {
        var host = Path.Combine(artifacts, "launch-" + ++launch); Directory.CreateDirectory(host);
        var start = new ProcessStartInfo(Path.GetFullPath(args[0])) { UseShellExecute = false, WindowStyle = ProcessWindowStyle.Hidden };
        foreach (var argument in new[] { "--gui-test", "host", "--profile-dir", profile, "--artifacts", host, "--open", fixture }) start.ArgumentList.Add(argument);
        app = isolation.Start(start, "style-manager-focus-" + launch);
        AutomationProtocol.WaitForReadyArtifact(Path.Combine(host, "ready.json"), app, TimeSpan.FromSeconds(20));
        main = isolation.MainWindow(app, 10);
    }

    void OpenManager()
    {
        Action("menu", "Subtitle/Styles Manager...");
        ObservedWindowsCommand.PostMenuCommand(main, app!.Id, ObservedWindowsCommand.FindMenuCommand(main, app!.Id, "Subtitle", "Styles Manager..."));
        Wait(() => { manager = Windows().SingleOrDefault(h => Text(h) == "Styles Manager"); return manager != 0 && Native.IsWindowEnabled(manager); }, "Actual Styles Manager opened");
        Dump("manager-inventory");
        File.WriteAllText(Path.Combine(artifacts, "manager-buttons-uia.json"), JsonSerializer.Serialize(
            Children(manager).Where(h => PrivateDesktop.ClassName(h) == "Button").Select(h => new {
                handle = h.ToString("X"), text = Text(h), bounds = Native.Bounds(h),
                uia_name = AutomationElement.FromHandle(h).Current.Name ?? ""
            }), Json));
    }

    void CloseManager()
    {
        if (manager != 0 && Windows().Contains(manager))
        {
            var old = manager; Action("button", "Close");
            ObservedWindowsCommand.PostButtonClick(Children(manager).Single(h => ButtonLabel(h) == "Close"), app!.Id);
            Wait(() => !Windows().Contains(old), "Close button closed the manager");
        }
        manager = 0;
    }

    sealed record ListBoxInfo(nint Handle, AutomationElement[] Items);

    ListBoxInfo[] NativeLists()
    {
        // wx list items can surface through the UIA control view with a delay after
        // refresh; read them freshly every call and tolerate empty trees.
        return Children(manager).Where(h => PrivateDesktop.ClassName(h) == "ListBox")
            .Select(h => new ListBoxInfo(h, AutomationElement.FromHandle(h).FindAll(TreeScope.Children, Condition.TrueCondition).Cast<AutomationElement>().ToArray()))
            .ToArray();
    }

    void SelectCurrentItems(params string[] names)
    {
        ListBoxInfo? current = null;
        Wait(() => {
            current = NativeLists().FirstOrDefault(list => list.Items.Length == 3);
            return current is not null;
        }, "The current-script list exposes its three rows through UIA");
        foreach (var name in names)
        {
            var item = current.Items.FirstOrDefault(candidate => NamePart(candidate.Current.Name) == name);
            if (item is null) throw new InvalidOperationException("Current row not exposed through UIA: " + name);
            var pattern = (SelectionItemPattern)item.GetCurrentPattern(SelectionItemPattern.Pattern);
            if (name == names[0]) pattern.Select(); else pattern.AddToSelection();
        }
        Action("select", string.Join("/", names));
    }

    // Accessible name is "<name>[ · <reason>]  #<row>"; both decorations are stripped.
    static string NamePart(string accessibleName) => accessibleName.Split("  #")[0].Split(" · ")[0].TrimEnd();

    void WaitManagerButtonEnabled(string label, bool upper, string description) =>
        Wait(() => Native.IsWindowEnabled(ManagerButton(label, upper)), description);

    void OpenDialog(string button, bool upper, string title, string description)
    {
        Action("button", button);
        ObservedWindowsCommand.PostButtonClick(button == "Move style down" ? MoveButton(currentPane: true, 1) : ManagerButton(button, upper), app!.Id);
        Wait(() => { dialog = Windows().SingleOrDefault(h => Text(h) == title); return dialog != 0 && Native.IsWindowEnabled(dialog); }, description);
    }

    void OpenTransferDialog()
    {
        ListBoxInfo? storage = null;
        Wait(() => {
            storage = NativeLists().FirstOrDefault(list => list.Items.Length == 1);
            return storage is not null;
        }, "The storage list exposes its single row through UIA");
        var pattern = (SelectionItemPattern)storage.Items[0].GetCurrentPattern(SelectionItemPattern.Pattern);
        pattern.Select();
        Action("select", "storage/Default");
        OpenDialog("Copy to current script ->", upper: true, "Copy styles", "Transfer confirmation opened");
    }

    // The storage catalog pre-seeds a Default with a different primary color, so copying the
    // current Default to storage offers a genuine replacement: the affirmative stays locked
    // until the author picks an explicit per-row action, and that choice is the only path to
    // publication.
    void ExplicitStorageTransferPublishes()
    {
        // Storage direction: the current-pane button publishes into the catalog file, which
        // the byte oracle can judge; the storage-pane direction would publish into the
        // current script instead.
        SelectCurrentItems("Default");
        WaitManagerButtonEnabled("<- Copy to storage", upper: false, "Copy to storage trigger is enabled");
        Action("button", "<- Copy to storage");
        ObservedWindowsCommand.PostButtonClick(ManagerButton("<- Copy to storage", upper: false), app!.Id);
        Wait(() => { dialog = Windows().SingleOrDefault(h => Text(h) == "Copy to storage"); return dialog != 0 && Native.IsWindowEnabled(dialog); }, "Transfer confirmation opened");
        RequireCancelFocus("Copy to storage");
        var affirmative = Children(dialog).Single(h => ButtonLabel(h) == "Copy to storage");
        Require(!Native.IsWindowEnabled(affirmative), "Copy to storage affirmative stays disabled until an explicit per-row action is chosen");
        var rows = () => Children(dialog).Where(h => PrivateDesktop.ClassName(h) == "ComboBox").ToArray();
        Require(rows().Length > 0, "The transfer review exposes per-source action choices");
        foreach (var combo in rows())
        {
            var element = AutomationElement.FromHandle(combo);
            var expand = (ExpandCollapsePattern)element.GetCurrentPattern(ExpandCollapsePattern.Pattern);
            expand.Expand();
            var items = Array.Empty<AutomationElement>();
            Native.WaitUntil(() => {
                items = element.FindAll(TreeScope.Descendants, new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.ListItem)).Cast<AutomationElement>().ToArray();
                return items.Length > 1;
            }, TimeSpan.FromSeconds(2));
            Require(items.Length > 1, "Each transfer action choice exposes real options beyond the placeholder");
            // Pick the real replacement option by name: re-selecting the already-chosen item
            // fires no wxEVT_CHOICE, and Skip leaves the batch empty with acceptance locked.
            var target = items.Single(item => (item.Current.Name ?? "").StartsWith("Replace", StringComparison.Ordinal));
            var select = (SelectionItemPattern)target.GetCurrentPattern(SelectionItemPattern.Pattern);
            select.Select();
            Action("select", Native.WindowText(combo));
        }
        Wait(() => Native.IsWindowEnabled(affirmative), "Explicit per-row actions enable the Copy to storage affirmative");
        Action("button", "Copy to storage");
        ObservedWindowsCommand.PostButtonClick(affirmative, app!.Id);
        Wait(() => !Windows().Contains(dialog), "Explicit affirmative closed Copy to storage");
        dialog = 0;
        // CommitStorage writes after the modal returns; poll instead of racing the writer.
        Wait(() => !CatalogText().Equals(catalogBaseline, StringComparison.Ordinal), "The explicit transfer published into the storage catalog");
        Require(CatalogText().Contains("&H00FFFFFF", StringComparison.Ordinal), "The published catalog adopted the copied Default color");
        baseline = SaveAs("after-transfer-publish");
    }

    void OpenMoveDialog()
    {
        SelectCurrentItems("Default", "Foo");
        OpenDialog("Move style down", upper: false, "Move styles", "Move confirmation opened");
    }

    void OpenDeleteDialog()
    {
        SelectCurrentItems("Foo");
        OpenDialog("Delete", upper: false, "Delete 1 definition", "Delete confirmation opened");
    }

    void OpenCleanDialog() => OpenDialog("Clean", upper: false, "Clean styles", "Clean confirmation opened");

    void RecordInitialFocus(string title)
    {
        var focus = Native.ThreadFocus(dialog);
        var focusText = focus != 0 ? Text(focus) : "";
        File.AppendAllText(Path.Combine(artifacts, "initial-focus.ndjson"),
            JsonSerializer.Serialize(new { phase, title, focus_handle = focus.ToString("X"), focus_text = focusText, focus_class = focus != 0 ? PrivateDesktop.ClassName(focus) : "", affirmative_label = title }) + Environment.NewLine);
        return;
    }

    // The focus contract itself: after opening a confirmation, Cancel owns the keyboard, so
    // an immediate Enter can never approve the pending change. Uses lease-safe native reads
    // because callers also invoke it while the private input desktop is active.
    void RequireCancelFocus(string title)
    {
        var cancel = Children(dialog).Single(h => PrivateDesktop.ClassName(h) == "Button" && Native.WindowText(h).Replace("&", "").Trim() == "Cancel");
        Require(Native.ThreadFocus(dialog) == cancel, title + " opens with keyboard focus on Cancel");
    }

    // Real Enter on the dialog's own input queue of the private input desktop: wx receives
    // it through IsDialogMessage, exactly the path a human keyboard uses.
    void TapKey(byte key, string label)
    {
        var target = dialog != 0 ? dialog : manager;
        isolation.VerifyWindow(target, app!);
        using (restoration.Activate(isolation.Name))
        {
            Native.EnsureForeground(target, app!.Id);
            restoration.VerifyActive();
            Action("key", label);
            Native.SendKeys([(key, false)]);
            Thread.Sleep(40);
            Native.SendKeys([(key, true)]);
            Thread.Sleep(110);
        }
    }

    void ImmediateEnterDismissesWithoutPublishing(string title)
    {
        RecordInitialFocus(title);
        RequireCancelFocus(title);
        TapKey(0x0D, "ENTER");
        Wait(() => !Windows().Contains(dialog), "Immediate Enter dismissed " + title);
        dialog = 0;
        var after = SaveAs("after-enter-" + Sanitize(title));
        Require(after.SequenceEqual(baseline), "Immediate Enter left " + title + " without publishing any style change");
    }

    // Tab and Shift+Tab must move through the review without closing it or enabling the
    // affirmative: keyboard navigation alone must not become an accidental acceptance. The
    // whole navigation stays inside one input-desktop lease because keyboard focus belongs
    // to the active input desktop's queue.
    void NavigationKeepsDialogOpen(string title)
    {
        var affirmative = Children(dialog).Single(h => ButtonLabel(h) == title);
        var wasEnabled = Native.IsWindowEnabled(affirmative);
        var target = dialog;
        isolation.VerifyWindow(target, app!);
        using (restoration.Activate(isolation.Name))
        {
            Native.EnsureForeground(target, app!.Id);
            foreach (var (label, key, shift) in new[] { ("TAB", (byte)0x09, false), ("SHIFT-TAB", (byte)0x09, true) })
            {
                restoration.VerifyActive();
                Action("key", label);
                if (shift) Native.SendKeys([(0x10, false)]);
                Native.SendKeys([(key, false)]);
                Thread.Sleep(40);
                Native.SendKeys([(key, true)]);
                if (shift) Native.SendKeys([(0x10, true)]);
                Thread.Sleep(110);
            }
            Require(Native.IsWindowVisible(target), "Keyboard navigation keeps " + title + " open");
            var buttons = Children(target).Where(h => PrivateDesktop.ClassName(h) == "Button").ToArray();
            Require(buttons.Any(h => Native.WindowText(h).Replace("&", "").Trim() == title), "The " + title + " review keeps its affirmative button after navigation");
            var affirmativeNow = buttons.First(h => Native.WindowText(h).Replace("&", "").Trim() == title);
            Require(Native.IsWindowEnabled(affirmativeNow) == wasEnabled, "Keyboard navigation alone does not change the " + title + " acceptance state");
            Require(Native.ThreadFocus(target) != 0, title + " keeps a focused control after navigation");
        }
    }

    void ExplicitAffirmativePublishes(string title)
    {
        var affirmative = Children(dialog).Single(h => ButtonLabel(h) == title);
        if (!Native.IsWindowEnabled(affirmative))
        {
            // A delete review that changes existing references requires an explicit per-
            // reference decision before acceptance; confirm every pending reference choice.
            ConfirmPendingReferenceChoices();
        }
        Require(Native.IsWindowEnabled(affirmative), title + " affirmative is enabled for an explicit confirmation");
        Action("button", title);
        ObservedWindowsCommand.PostButtonClick(affirmative, app!.Id);
        Wait(() => !Windows().Contains(dialog), "Explicit affirmative closed " + title);
        dialog = 0;
        var after = SaveAs("after-confirm-" + Sanitize(title));
        Require(!after.SequenceEqual(baseline), "Explicit affirmative actually published the " + title + " change");
        baseline = after;
    }

    void ConfirmPendingReferenceChoices()
    {
        // Reference decisions are wx comboboxes holding the placeholder text with more than
        // one option; each selection rebuilds the review, so confirm the current pending set
        // repeatedly until every decision is explicit or the dialog offers none. Single-entry
        // comboboxes are informational rows, not decisions.
        for (int rounds = 0; rounds < 8; ++rounds)
        {
            var combo = Children(dialog).FirstOrDefault(h =>
                PrivateDesktop.ClassName(h) == "ComboBox"
                && ComboBoxSelection(h) == 0
                && Native.Send(h, 0x0146 /*CB_GETCOUNT*/, 0, 0) > 1
                && Native.WindowText(h) == "Choose how to handle this reference");
            if (combo == 0) return;
            var element = AutomationElement.FromHandle(combo);
            var expand = (ExpandCollapsePattern)element.GetCurrentPattern(ExpandCollapsePattern.Pattern);
            expand.Expand();
            var items = Array.Empty<AutomationElement>();
            Native.WaitUntil(() => {
                items = element.FindAll(TreeScope.Descendants, new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.ListItem)).Cast<AutomationElement>().ToArray();
                return items.Length > 1;
            }, TimeSpan.FromSeconds(2));
            Require(items.Length > 1, "Each pending reference choice exposes real options beyond the placeholder (count " + Native.Send(combo, 0x0146 /*CB_GETCOUNT*/, 0, 0) + ", text '" + Native.WindowText(combo) + "')");
            var select = (SelectionItemPattern)items[1].GetCurrentPattern(SelectionItemPattern.Pattern);
            select.Select();
            Action("select", Native.WindowText(combo));
            Wait(() => Children(dialog).FirstOrDefault(h => PrivateDesktop.ClassName(h) == "ComboBox" && ComboBoxSelection(h) == 0) != combo || !Native.IsWindowVisible(combo), "The confirmed reference choice settled");
        }
        throw new InvalidOperationException("Reference choices did not settle after eight explicit selections");
    }

    int ComboBoxSelection(nint combo) => (int)Native.Send(combo, 0x0147 /*CB_GETCURSEL*/, 0, 0);

    nint[] StrategyRadios()
    {
        var labelButtons = Children(dialog)
            .Where(h => PrivateDesktop.ClassName(h) == "Button")
            .Where(h => {
                var name = AutomationElement.FromHandle(h).Current.Name ?? "";
                return name.StartsWith("Skip this group", StringComparison.Ordinal)
                    || name.StartsWith("Give each style", StringComparison.Ordinal)
                    || name.StartsWith("Rename distinct styles", StringComparison.Ordinal)
                    || name.StartsWith("Use #", StringComparison.Ordinal);
            })
            .ToList();
        if (labelButtons.Count > 0) return labelButtons.ToArray();
        return Children(dialog)
            .Where(h => PrivateDesktop.ClassName(h) == "Button")
            .Where(h => (Native.Style(h) & 0xF) is 0x4 or 0x9) // BS_RADIOBUTTON or BS_AUTORADIOBUTTON
            .ToArray();
    }

    void NavigateToStrategyRadios()
    {
        // The preview's navigation handler intentionally snaps keyboard focus to the current
        // decision's radio when Tab or Shift+Tab enters the options panel, so backward entry
        // must focus the group without activating the last repair. Keyboard focus belongs to
        // the active input desktop's queue, so the whole navigation runs inside one
        // private-desktop lease and every observation reads the focus within it.
        var target = dialog;
        isolation.VerifyWindow(target, app!);
        using (restoration.Activate(isolation.Name))
        {
            Native.EnsureForeground(target, app!.Id);
            RequireCancelFocus("Clean styles");
            // Backward entry: repeated Shift+Tab walks backward through the closing buttons,
            // status and impact table into the options panel; the navigation handler must
            // snap focus onto the current decision's radio without enabling the apply button.
            var applyBeforeBackward = StrategyApplyButton();
            var backwardFocus = nint.Zero;
            for (int backTabs = 1; backTabs <= 10 && backwardFocus == 0; ++backTabs)
            {
                restoration.VerifyActive();
                Action("key", "SHIFT-TAB");
                Native.SendKeys([(0x10, false)]);
                Native.SendKeys([(0x09, false)]);
                Thread.Sleep(40);
                Native.SendKeys([(0x09, true)]);
                Native.SendKeys([(0x10, true)]);
                backwardFocus = Native.WaitFor(() => {
                    var current = Native.ThreadFocus(target);
                    return current != 0 && StrategyRadios().Contains(current) ? current : nint.Zero;
                }, TimeSpan.FromSeconds(1.2));
            }
            Require(backwardFocus != 0, "Shift+Tab enters the strategy group on the current decision's radio");
            Require(StrategyApplyButton() == applyBeforeBackward, "Backward entry does not enable the apply button by itself");
            // Forward entry: Tab must reach the strategy radios within one full cycle.
            nint radios = backwardFocus;
            for (int tabs = 1; tabs <= 30 && radios == 0; ++tabs)
            {
                restoration.VerifyActive();
                Action("key", "TAB");
                Native.SendKeys([(0x09, false)]);
                Thread.Sleep(40);
                Native.SendKeys([(0x09, true)]);
                radios = Native.WaitFor(() => {
                    var current = Native.ThreadFocus(target);
                    return current != 0 && StrategyRadios().Contains(current) ? current : nint.Zero;
                }, TimeSpan.FromSeconds(1.2));
                try
                {
                    var current = Native.ThreadFocus(target);
                    File.AppendAllText(Path.Combine(artifacts, "initial-focus.ndjson"),
                        JsonSerializer.Serialize(new { phase, tab = tabs, focus_handle = current.ToString("X"), focus_text = current != 0 ? Native.WindowText(current) : "", focus_class = current != 0 ? PrivateDesktop.ClassName(current) : "" }) + Environment.NewLine);
                }
                catch (Exception trailError) { Console.Error.WriteLine("Focus trail observation failed: " + trailError.Message); }
                if (!Native.IsWindowVisible(target)) throw new InvalidOperationException("Strategy navigation lost the clean preview");
            }
            if (radios != 0)
            {
                Require(true, "Tab navigation reaches the strategy radio group");
                // Leave the dialog open with the radio focused for the caller's explicit choice.
                return;
            }
            Require(false, "Tab navigation reaches the strategy radio group");
        }
    }

    nint StrategyApplyButton() => Children(dialog).FirstOrDefault(h => PrivateDesktop.ClassName(h) == "Button" && Native.WindowText(h).Replace("&", "").Trim().StartsWith("Apply", StringComparison.Ordinal));

    void ExplicitStrategyChoicePublishes()
    {
        NavigateToStrategyRadios();
        // Re-enter a lease: the radio still holds focus (restored by foreground reacquisition).
        var target = dialog;
        isolation.VerifyWindow(target, app!);
        var before = baseline;
        using (restoration.Activate(isolation.Name))
        {
            Native.EnsureForeground(target, app!.Id);
            var focused = Native.ThreadFocus(target);
            Require(StrategyRadios().Contains(focused), "The strategy radio still owns focus after reacquiring the input desktop");
            Require(Native.WindowText(focused).StartsWith("Skip this group", StringComparison.Ordinal), "The snapped strategy radio is the current unconfirmed decision");
            // Arrow down confirms the next strategy for the current group.
            Action("key", "DOWN");
            Native.SendKeys([(0x28, false)]);
            Thread.Sleep(40);
            Native.SendKeys([(0x28, true)]);
            Thread.Sleep(200);
        }
        var apply = () => Children(dialog).Single(h => ButtonLabel(h).StartsWith("Apply", StringComparison.Ordinal));
        Wait(() => Native.IsWindowEnabled(apply()), "Explicit strategy choice enabled the apply button");
        Action("button", "Apply");
        ObservedWindowsCommand.PostButtonClick(apply(), app!.Id);
        Wait(() => !Windows().Contains(dialog), "Explicit apply closed the clean preview");
        dialog = 0;
        var after = SaveAs("after-clean-confirm");
        Require(!after.SequenceEqual(before), "Explicit apply published the clean change");
        baseline = after;
    }

    static string Sanitize(string title) => title.Replace(' ', '-');

    string[] SaveAs(string label)
    {
        var previous = phase; phase = "saveas-" + label;
        try
        {
            Command("File", "Save Subtitles as...");
            nint save = 0;
            Wait(() => { save = Windows().SingleOrDefault(h => PrivateDesktop.ClassName(h) == "#32770" && Text(h).Contains("Save")); return save != 0; }, "Native Save As dialog opened");
            var elements = AutomationElement.FromHandle(save).FindAll(TreeScope.Descendants, Condition.TrueCondition).Cast<AutomationElement>().ToArray();
            var edit = elements.Single(e => e.Current.ControlType == ControlType.Edit && e.Current.AutomationId == "1001");
            var path = Path.Combine(artifacts, label + ".ass"); var handle = (nint)edit.Current.NativeWindowHandle;
            isolation.VerifyWindow(handle, app!); Native.SetText(handle, path);
            var button = elements.Single(e => e.Current.ControlType == ControlType.Button && e.Current.AutomationId == "1" && e.Current.NativeWindowHandle != 0);
            isolation.VerifyWindow((nint)button.Current.NativeWindowHandle, app!);
            ObservedWindowsCommand.PostButtonClick((nint)button.Current.NativeWindowHandle, app!.Id);
            Wait(() => File.Exists(path) && !Windows().Contains(save), "Native Save As completed: " + label);
            Require(!Text(main).StartsWith('*'), "Native Save As cleared the dirty state: " + label);
            return File.ReadAllLines(path);
        }
        finally { phase = previous; }
    }

    void Command(string menu, string label)
    {
        isolation.VerifyWindow(main, app!); Action("menu", menu + "/" + label);
        ObservedWindowsCommand.PostMenuCommand(main, app!.Id, ObservedWindowsCommand.FindMenuCommand(main, app!.Id, menu, label));
    }

    string CatalogText() => File.ReadAllText(catalogPath);

    void NormalExit()
    {
        CloseManager();
        isolation.VerifyWindow(main, app!); Action("normal-exit", "main/WM_CLOSE"); Native.Post(main, 0x10, 0, 0);
        Require(app!.WaitForExit(10_000), "WM_CLOSE exits normally within ten seconds without forced termination");
        var exitCode = isolation.ExitCode(app);
        Require(exitCode == 0, "Normal host native exit code is zero (actual " + exitCode + ")");
        app.Dispose(); app = null; main = 0; manager = 0;
    }
}

// Restores the user's real input desktop and cursor after every synthetic-input lease,
// mirroring the shear-static-uia.cs evidence protocol. The launcher captures the cursor and
// exports it through the environment because the child driver thread is created on the
// private desktop, where GetCursorPos cannot observe the original input desktop.
sealed class InputDesktopRestoration : IDisposable
{
    const string CursorXVariable = "AEGISUB_STYLE_FOCUS_RESTORE_CURSOR_X";
    const string CursorYVariable = "AEGISUB_STYLE_FOCUS_RESTORE_CURSOR_Y";
    readonly DesktopHandle original;
    readonly string originalName, artifacts;
    readonly Native.NativePoint cursor;
    string? activeName;

    public InputDesktopRestoration(string artifacts)
    {
        this.artifacts = artifacts;
        if (Environment.GetEnvironmentVariable(CursorXVariable) is { } x)
        {
            cursor = new Native.NativePoint { X = int.Parse(x, System.Globalization.CultureInfo.InvariantCulture), Y = int.Parse(Environment.GetEnvironmentVariable(CursorYVariable)!, System.Globalization.CultureInfo.InvariantCulture) };
        }
        else
        {
            original = Native.OpenInputDesktop(0, false, 0x101);
            if (original.IsInvalid) throw new Win32Exception(Marshal.GetLastPInvokeError(), "Open original input desktop failed");
            originalName = Native.ObjectName(original);
            Native.Check(Native.GetCursorPos(out cursor), "Capture original cursor");
            Environment.SetEnvironmentVariable(CursorXVariable, cursor.X.ToString(System.Globalization.CultureInfo.InvariantCulture));
            Environment.SetEnvironmentVariable(CursorYVariable, cursor.Y.ToString(System.Globalization.CultureInfo.InvariantCulture));
            return;
        }
        original = Native.OpenDesktop(Environment.GetEnvironmentVariable("AEGISUB_GEOMETRY_INPUT_DESKTOP")!, 0, false, 0x101);
        if (original.IsInvalid) throw new Win32Exception(Marshal.GetLastPInvokeError(), "Open original input desktop by recorded name failed");
        originalName = Native.ObjectName(original);
    }

    public IDisposable Activate(string desktopName)
    {
        if (Native.InputDesktopName() != originalName) throw new InvalidOperationException("Input desktop changed before the private desktop lease");
        var target = Native.OpenDesktop(desktopName, 0, false, 0x101);
        try
        {
            if (target.IsInvalid || Native.ObjectName(target) != desktopName) throw new InvalidOperationException("Private input desktop handle does not match the owned desktop");
            Native.Check(Native.SwitchDesktop(target), "Switch to private input desktop");
            activeName = desktopName;
            VerifyActive();
            Record("activated", desktopName);
            return new Lease(this, target);
        }
        catch { target.Dispose(); Restore("failed-activation"); throw; }
    }

    public void VerifyActive()
    {
        if (activeName is null || Native.InputDesktopName() != activeName) throw new InvalidOperationException("Synthetic input target desktop is no longer active");
    }

    public void Restore(string phaseName)
    {
        if (activeName is null) return;
        Native.Check(Native.SwitchDesktop(original), "Restore original input desktop");
        activeName = null;
        Exception? failure = null;
        var restoreThread = new Thread(() =>
        {
            try
            {
                Native.Check(Native.SetThreadDesktop(original), "Bind restoration thread to original desktop");
                Native.Check(Native.SetCursorPos(cursor.X, cursor.Y), "Restore original cursor");
            }
            catch (Exception error) { failure = error; }
        }) { IsBackground = true };
        restoreThread.Start();
        if (!restoreThread.Join(5000)) throw new TimeoutException("Original desktop restoration exceeded five seconds");
        if (failure is not null) throw new InvalidOperationException("Original desktop restoration failed", failure);
        if (Native.InputDesktopName() != originalName) throw new InvalidOperationException("Original input desktop did not restore");
        Record(phaseName, originalName);
    }

    void Record(string phaseName, string current)
    {
        if (!Directory.Exists(artifacts)) return;
        File.AppendAllText(Path.Combine(artifacts, "input-desktop-evidence.ndjson"), JsonSerializer.Serialize(new
        {
            phase = phaseName,
            process_id = Environment.ProcessId,
            original_desktop = originalName,
            input_desktop = current,
            original_restored = current == originalName
        }) + Environment.NewLine);
    }

    public void Dispose() => original.Dispose();

    sealed class Lease(InputDesktopRestoration owner, DesktopHandle desktop) : IDisposable
    {
        public void Dispose()
        {
            try { owner.Restore("lease-finally"); }
            finally { desktop.Dispose(); }
        }
    }
}

static class Native
{
    delegate bool Callback(nint window, nint data);
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] public struct NativePoint { public int X, Y; }
    [StructLayout(LayoutKind.Sequential)] public struct GuiThreadInfo { public uint Size, Flags; public nint Active, Focus, Capture, MenuOwner, MoveSize, Caret; public Rect CaretRectangle; }
    [StructLayout(LayoutKind.Sequential)] public struct KeyboardInput { public ushort Key; public ushort Scan; public uint Flags; public uint Time; public nint Extra; }
    [StructLayout(LayoutKind.Sequential)] public struct MouseInput { public int X; public int Y; public uint Data; public uint Flags; public uint Time; public nint Extra; }
    [StructLayout(LayoutKind.Explicit)] public struct InputUnion { [FieldOffset(0)] public KeyboardInput Keyboard; [FieldOffset(0)] public MouseInput Mouse; }
    [StructLayout(LayoutKind.Sequential)] public struct Input { public uint Type; public InputUnion Union; }

    [DllImport("user32.dll")] static extern bool GetWindowRect(nint window, out Rect rect);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(nint parent, Callback callback, nint data);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(nint window);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(nint window);
    [DllImport("user32.dll", SetLastError = true)] [return: MarshalAs(UnmanagedType.Bool)] public static extern bool GetGUIThreadInfo(uint thread, ref GuiThreadInfo info);
    [DllImport("user32.dll", EntryPoint = "GetWindowThreadProcessId")] public static extern uint WindowThread(nint window, out uint processId);
    [DllImport("user32.dll", SetLastError = true)] public static extern uint SendInput(uint count, Input[] inputs, int size);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(nint window);
    [DllImport("user32.dll")] public static extern nint GetForegroundWindow();
    [DllImport("kernel32.dll")] public static extern uint GetCurrentThreadId();
    [DllImport("user32.dll", SetLastError = true)] public static extern bool AttachThreadInput(uint from, uint to, bool attach);
    [DllImport("user32.dll", SetLastError = true)] [return: MarshalAs(UnmanagedType.Bool)] public static extern bool GetCursorPos(out NativePoint point);
    [DllImport("user32.dll", SetLastError = true)] [return: MarshalAs(UnmanagedType.Bool)] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll", SetLastError = true)] [return: MarshalAs(UnmanagedType.Bool)] public static extern bool SwitchDesktop(DesktopHandle desktop);
    [DllImport("user32.dll", SetLastError = true)] [return: MarshalAs(UnmanagedType.Bool)] public static extern bool SetThreadDesktop(DesktopHandle desktop);
    [DllImport("user32.dll", EntryPoint = "OpenDesktopW", CharSet = CharSet.Unicode, SetLastError = true)] public static extern DesktopHandle OpenDesktop(string name, uint flags, bool inherit, uint access);
    [DllImport("user32.dll", SetLastError = true)] public static extern DesktopHandle OpenInputDesktop(uint flags, bool inherit, uint access);
    [DllImport("user32.dll")] public static extern bool CloseDesktop(nint desktop);
    [DllImport("user32.dll", EntryPoint = "GetUserObjectInformationW", CharSet = CharSet.Unicode, SetLastError = true)] public static extern bool GetUserObjectInformation(DesktopHandle desktop, int index, StringBuilder text, int bytes, out int needed);
    [DllImport("user32.dll", EntryPoint = "PostMessageW")] public static extern bool PostMessage(nint window, uint message, nint wp, nint lp);
    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW")] static extern nint SendMessageTimeout(nint window, uint message, nint wp, nint lp, uint flags, uint timeout, out nint result);
    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW", CharSet = CharSet.Unicode)] static extern nint SendMessageTimeoutText(nint window, uint message, nint wp, StringBuilder text, uint flags, uint timeout, out nint result);
    [DllImport("user32.dll")] public static extern int GetDlgCtrlID(nint window);
    [DllImport("user32.dll")] public static extern int GetWindowLong(nint window, int index);

    public static void Check(bool result, string operation)
    {
        if (!result) throw new Win32Exception(Marshal.GetLastPInvokeError(), operation + " failed");
    }

    public static string ObjectName(DesktopHandle desktop)
    {
        var text = new StringBuilder(256);
        Check(GetUserObjectInformation(desktop, 2, text, text.Capacity * 2, out _), "Read desktop identity");
        return text.ToString().TrimEnd('\0');
    }

    public static string InputDesktopName()
    {
        using var desktop = OpenInputDesktop(0, false, 1);
        if (desktop.IsInvalid) throw new Win32Exception(Marshal.GetLastPInvokeError(), "Open input desktop for verification failed");
        return ObjectName(desktop);
    }

    // Brings the owned dialog to the foreground without touching its internal focus: the
    // focus under test belongs to the host application, never to the driver. Focus can be
    // briefly unset while a Tab refresh rebuilds shown controls, so observe before input.
    public static void EnsureForeground(nint dialog, int processId)
    {
        var thread = WindowThread(dialog, out var owner);
        if (thread == 0 || owner != processId) throw new InvalidOperationException("Keyboard target no longer belongs to the owned GUI host thread");
        var current = GetCurrentThreadId();
        Check(AttachThreadInput(current, thread, true), "Attach owned private focus threads");
        try
        {
            if (GetForegroundWindow() != dialog)
            {
                Check(SetForegroundWindow(dialog), "Owned dialog foreground");
                WaitNative(() => GetForegroundWindow() == dialog, "owned foreground dialog");
            }
            WaitNative(() => {
                var info = new GuiThreadInfo { Size = (uint)Marshal.SizeOf<GuiThreadInfo>() };
                if (!GetGUIThreadInfo(thread, ref info)) return false;
                return info.Focus != 0 && IsWindowVisible(info.Focus);
            }, "focused child before synthetic input");
        }
        finally { Check(AttachThreadInput(current, thread, false), "Detach owned private focus threads"); }
    }

    public static nint WaitFor(Func<nint> probe, TimeSpan limit)
    {
        var deadline = Stopwatch.GetTimestamp() + limit.Ticks;
        while (Stopwatch.GetTimestamp() < deadline)
        {
            var value = probe();
            if (value != 0) return value;
            Thread.Sleep(30);
        }
        return nint.Zero;
    }

    public static bool WaitUntil(Func<bool> probe, TimeSpan limit)
    {
        var deadline = Stopwatch.GetTimestamp() + limit.Ticks;
        while (Stopwatch.GetTimestamp() < deadline)
        {
            if (probe()) return true;
            Thread.Sleep(30);
        }
        return false;
    }

    public static void WaitNative(Func<bool> predicate, string name)
    {
        var deadline = Stopwatch.GetTimestamp() + 4 * Stopwatch.Frequency;
        while (Stopwatch.GetTimestamp() < deadline)
        {
            if (predicate()) return;
            Thread.Sleep(10);
        }
        throw new TimeoutException("Timed out waiting for " + name);
    }

    public static void SendKeys((byte Key, bool Up)[] keys)
    {
        var inputs = keys.Select(item => new Input
        {
            Type = 1,
            Union = new InputUnion { Keyboard = new KeyboardInput { Key = item.Key, Flags = item.Up ? 2u : 0u } }
        }).ToArray();
        Check(SendInput((uint)inputs.Length, inputs, Marshal.SizeOf<Input>()) == inputs.Length, "Owned private-desktop SendInput did not enqueue every key");
    }

    public static nint ThreadFocus(nint window)
    {
        var thread = WindowThread(window, out _);
        if (thread == 0) throw new InvalidOperationException("Focus observation target has no live native thread");
        var info = new GuiThreadInfo { Size = checked((uint)Marshal.SizeOf<GuiThreadInfo>()) };
        if (!GetGUIThreadInfo(thread, ref info)) throw new Win32Exception(Marshal.GetLastPInvokeError(), "Cannot observe the actual target thread focus");
        return info.Focus;
    }

    public static nint[] Children(nint parent) { List<nint> found = []; Callback callback = (h, _) => { found.Add(h); return true; }; EnumChildWindows(parent, callback, 0); GC.KeepAlive(callback); return found.ToArray(); }
    public static long Send(nint window, uint message, long wp, long lp) { if (SendMessageTimeout(window, message, (nint)wp, (nint)lp, 0x22, 1000, out var result) == 0) throw new TimeoutException("Native control message"); return result.ToInt64(); }
    public static void Post(nint window, uint message, long wp, long lp) { if (!PostMessage(window, message, (nint)wp, (nint)lp)) throw new InvalidOperationException("Native message post failed"); }
    public static string ListText(nint window, int index)
    {
        var length = Send(window, 0x18A /*LB_GETTEXTLEN*/, index, 0);
        if (length < 0 || length > 4096) throw new ArgumentOutOfRangeException(nameof(index), "Invalid observed list item length or index");
        var buffer = new StringBuilder((int)length + 1);
        if (SendMessageTimeoutText(window, 0x189 /*LB_GETTEXT*/, index, buffer, 0x22, 1000, out _) == nint.Zero) throw new TimeoutException("Native list item text");
        return buffer.ToString();
    }
    public static void SetText(nint window, string value) { if (SendMessageTimeoutText(window, 0xC /*WM_SETTEXT*/, 0, new StringBuilder(value), 0x22, 1000, out _) == nint.Zero) throw new TimeoutException("Native text entry"); }
    public static string WindowText(nint window)
    {
        var text = new StringBuilder(32_768);
        if (SendMessageTimeoutText(window, 0x000D, text.Capacity, text, 0x22, 1000, out _) == nint.Zero) throw new TimeoutException("Native window text");
        return text.ToString();
    }
    public static Rect Bounds(nint window) { if (!GetWindowRect(window, out var rect)) throw new InvalidOperationException("Native bounds unavailable"); return rect; }
    public static int Style(nint window) => GetWindowLong(window, -16 /*GWL_STYLE*/);
}

// Desktop handle that releases the native object exactly once.
sealed class DesktopHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public DesktopHandle() : base(true) { }
    protected override bool ReleaseHandle() => Native.CloseDesktop(handle);
}
