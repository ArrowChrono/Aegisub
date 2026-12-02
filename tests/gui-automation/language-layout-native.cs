#:property TargetFramework=net10.0-windows
#:property UseWPF=true
#:property ImplicitUsings=enable
#:property Nullable=enable
#:property PublishAot=false
#:project driver/Aegisub.GuiAutomation.Driver.csproj

using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using System.Windows.Automation;
using Aegisub.GuiAutomation.Driver;

if (args.Length != 2)
{
    Console.Error.WriteLine("Usage: dotnet run --file language-layout-native.cs -- EXE ARTIFACTS");
    return 2;
}

var exe = Path.GetFullPath(args[0]);
var artifacts = Path.GetFullPath(args[1]);
try { return PrivateDesktop.Run(args, artifacts, Run, timeoutMilliseconds: 90_000, guardDescendants: true); }
catch (Exception error) { Console.Error.WriteLine(error); return 1; }

int Run(PrivateDesktop desktop)
{
    Directory.CreateDirectory(artifacts);
    desktop.RecordDriver();
    if (Native.SetThreadDpiAwarenessContext(-4 /* PER_MONITOR_AWARE_V2 */) == 0)
        throw new Win32Exception(Marshal.GetLastPInvokeError());
    var culture = CultureInfo.CurrentUICulture;
    if (culture.TextInfo.IsRightToLeft)
        throw new InvalidOperationException("This scenario requires an LTR Windows UI language");

    var profile = Path.Combine(artifacts, "profile");
    var config = Path.Combine(profile, "user", "config.json");
    Directory.CreateDirectory(Path.GetDirectoryName(config)!);
    File.WriteAllText(config, """{"App":{"Language":"ar","Show Toolbar":true}}""");
    var failures = new List<string>();
    foreach (var (language, rtl, fileLabel, editLabel) in new[] {
        ("ar", true, "ملف", "تحرير"), ("en_US", false, "File", "Edit") })
    {
        using var settings = JsonDocument.Parse(File.ReadAllText(config));
        if (settings.RootElement.GetProperty("App").GetProperty("Language").GetString() != language)
            throw new InvalidDataException($"Expected the saved profile to select {language}");
        var output = Path.Combine(artifacts, language);
        var start = new ProcessStartInfo(exe);
        foreach (var arg in new[] { "--gui-test", "host", "--profile-dir", profile, "--artifacts", output })
            start.ArgumentList.Add(arg);
        using var host = desktop.Start(start, language);
        try
        {
            AutomationProtocol.WaitForReadyArtifact(Path.Combine(output, "ready.json"), host, TimeSpan.FromSeconds(20));
            var frame = desktop.MainWindow(host, 5);
            var toolbar = Native.FindWindowEx(frame, 0, "ToolbarWindow32", null);
            desktop.VerifyWindow(toolbar, host);
            var frameRtl = ScreenCapture.IsMirrored(frame);
            var toolbarRtl = ScreenCapture.IsMirrored(toolbar);
            var tools = LeadingTools(toolbar);
            var menu = Native.GetMenu(frame);
            var file = Native.MenuItem(frame, menu, 0);
            var edit = Native.MenuItem(frame, menu, 1);
            File.WriteAllText(Path.Combine(output, "layout.json"), JsonSerializer.Serialize(new {
                desktopLanguage = culture.Name, language, frameRtl, toolbarRtl, file, edit, tools
            }, new JsonSerializerOptions { WriteIndented = true }));
            ScreenCapture.SaveWindowPng(frame, Path.Combine(output, "frame.png"));
            if (file.Label != fileLabel || edit.Label != editLabel)
                throw new InvalidDataException($"Expected {fileLabel} and {editLabel}, found {file.Label} and {edit.Label}");
            bool InReadingOrder(Bounds first, Bounds second) => rtl ? first.Left >= second.Right : first.Right <= second.Left;
            if (frameRtl != rtl || toolbarRtl != rtl || !InReadingOrder(file, edit) || !InReadingOrder(tools[0], tools[1]))
                failures.Add($"{language}: expected RTL={rtl}, observed frame RTL={frameRtl}, toolbar RTL={toolbarRtl}, " +
                    $"File/Edit x={file.Left}/{edit.Left}, first two tools x={tools[0].Left}/{tools[1].Left}");

            if (rtl)
                SelectEnglish(desktop, host, frame);
            if (!Native.PostMessage(frame, 0x0010 /* WM_CLOSE */, 0, 0) || !host.WaitForExit(10_000) || desktop.ExitCode(host) != 0)
                throw new InvalidOperationException($"The {language} host did not close normally");
        }
        finally { desktop.Stop(host); }
    }
    if (failures.Count != 0)
        throw new InvalidDataException(string.Join(Environment.NewLine, failures));
    return 0;
}

static Bounds[] LeadingTools(nint toolbar)
{
    var buttons = AutomationElement.FromHandle(toolbar).FindAll(TreeScope.Children,
        new PropertyCondition(AutomationElement.ControlTypeProperty, ControlType.Button));
    var tools = buttons.Cast<AutomationElement>().Take(2).Select(button => {
        var bounds = button.Current.BoundingRectangle;
        return new Bounds(button.Current.Name, bounds.Left, bounds.Right);
    }).ToArray();
    if (tools.Length != 2 || tools.Any(tool => !(tool.Right > tool.Left)))
        throw new InvalidDataException("Could not measure the first two native toolbar buttons");
    return tools;
}

static void SelectEnglish(PrivateDesktop desktop, Process host, nint frame)
{
    var command = ObservedWindowsCommand.FindMenuCommand(frame, host.Id, "عرض", "اللغة... (Language)");
    ObservedWindowsCommand.PostMenuCommand(frame, host.Id, command);
    var picker = WaitForDialog("اللغة");
    var english = picker.FindFirst(TreeScope.Descendants, new PropertyCondition(AutomationElement.NameProperty, "English (United States)"))
        ?? throw new InvalidOperationException("The language picker has no US English choice");
    if (english.Current.ControlType == ControlType.RadioButton)
        Click(english);
    else
        ((SelectionItemPattern)english.GetCurrentPattern(SelectionItemPattern.Pattern)).Select();
    ClickButton(picker, "5100"); // wxID_OK
    ClickButton(WaitForDialog("Restart Aegisub?"), "CommandButton_7"); // IDNO, relaunch with the private profile.
    if (!SpinWait.SpinUntil(() => Native.IsWindowEnabled(frame), TimeSpan.FromSeconds(5)))
        throw new TimeoutException("The frame remained disabled after declining the immediate restart");

    AutomationElement WaitForDialog(string title)
    {
        nint dialog = 0;
        if (!SpinWait.SpinUntil(() => Native.IsWindowVisible(dialog = Native.FindWindowEx(0, 0, null, title)), TimeSpan.FromSeconds(5)))
            throw new TimeoutException($"Dialog did not appear: {title}");
        desktop.VerifyWindow(dialog, host);
        return AutomationElement.FromHandle(dialog);
    }

    void ClickButton(AutomationElement dialog, string id)
    {
        var button = UiaDriver.FindDescendantByAutomationId(dialog, id, ControlType.Button)
            ?? throw new InvalidOperationException($"Missing dialog button {id}");
        Click(button);
    }

    void Click(AutomationElement button)
    {
        var window = (nint)button.Current.NativeWindowHandle;
        desktop.VerifyWindow(window, host);
        if (!Native.PostMessage(window, 0x00F5 /* BM_CLICK */, 0, 0))
            throw new InvalidOperationException($"Could not click {button.Current.Name}");
    }
}

sealed record Bounds(string Label, double Left, double Right);

static class Native
{
    [StructLayout(LayoutKind.Sequential)]
    private struct Rect { public int Left, Top, Right, Bottom; }

    [DllImport("user32.dll", SetLastError = true)] public static extern nint SetThreadDpiAwarenessContext(nint context);

    [DllImport("user32.dll", EntryPoint = "FindWindowExW", CharSet = CharSet.Unicode)]
    public static extern nint FindWindowEx(nint parent, nint after, string? className, string? title);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(nint window);
    [DllImport("user32.dll")] public static extern bool IsWindowEnabled(nint window);
    [DllImport("user32.dll", EntryPoint = "PostMessageW")] public static extern bool PostMessage(nint window, uint message, nint wp, nint lp);
    [DllImport("user32.dll")] public static extern nint GetMenu(nint window);
    [DllImport("user32.dll", EntryPoint = "GetMenuStringW", CharSet = CharSet.Unicode)]
    private static extern int GetMenuString(nint menu, uint item, StringBuilder text, int capacity, uint flags);
    [DllImport("user32.dll")] private static extern bool GetMenuItemRect(nint window, nint menu, uint item, out Rect rect);

    public static Bounds MenuItem(nint frame, nint menu, uint index)
    {
        var text = new StringBuilder(256);
        if (GetMenuString(menu, index, text, text.Capacity, 0x400 /* MF_BYPOSITION */) == 0 ||
            !GetMenuItemRect(frame, menu, index, out var rect) || rect.Right <= rect.Left || rect.Bottom <= rect.Top)
            throw new InvalidDataException($"Could not measure menu bar item {index}");
        return new Bounds(text.ToString().Replace("&", ""), rect.Left, rect.Right);
    }
}
