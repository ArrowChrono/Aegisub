using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Automation;

namespace Aegisub.GuiAutomation.Driver;

public static class AutomationManager
{
    // Fixtures choose their scripts explicitly, independently of the document being tested.
    public static void Add(nint main, Process host, string directory, params string[] files)
        => Add(main, host, directory, false, files);

    public static void Add(nint main, Process host, string directory, bool chinese, params string[] files)
    {
        var thread = GetWindowThreadProcessId(main, out var owner);
        if (thread == 0 || owner != host.Id) throw new InvalidOperationException("Unexpected main window owner");
        var command = ObservedWindowsCommand.FindMenuCommand(main, host.Id, chinese ? "自动化(U)" : "Automation", chinese ? "自动化(A)…" : "Automation...");
        ObservedWindowsCommand.PostMenuCommand(main, host.Id, command);
        var manager = WaitForDialog(chinese ? "自动化脚本管理器" : "Automation Manager");
        var list = manager.FindFirst(TreeScope.Descendants, new PropertyCondition(AutomationElement.ClassNameProperty, "SysListView32"));
        var grid = (GridPattern)list.GetCurrentPattern(GridPattern.Pattern);
        foreach (var file in files)
        {
            var path = Path.GetFullPath(Path.Combine(directory, file));
            if (!File.Exists(path)) throw new FileNotFoundException("Missing Automation fixture", path);
            var count = grid.Current.RowCount;
            Click(chinese ? "载入" : "Add");
            var picker = WaitForDialog(chinese ? "添加自动化脚本" : "Add Automation script");
            var edit = UiaDriver.FindDescendantByAutomationId(picker, "1001", ControlType.Edit)
                ?? UiaDriver.FindDescendantByAutomationId(picker, "1148", ControlType.Edit)
                ?? throw new InvalidOperationException("Missing filename field");
            ((ValuePattern)edit.GetCurrentPattern(ValuePattern.Pattern)).SetValue(path);
            var open = UiaDriver.FindDescendantByAutomationId(picker, "1", ControlType.Button)
                ?? throw new InvalidOperationException("Missing file dialog action");
            ObservedWindowsCommand.PostButtonClick(open.Current.NativeWindowHandle, host.Id);
            Wait(() => manager.Current.IsEnabled && grid.Current.RowCount == count + 1, path);
        }
        var handle = manager.Current.NativeWindowHandle;
        Click(chinese ? "关闭" : "Close");
        Wait(() => !IsWindowVisible(handle), "Automation Manager close");

        void Click(string label)
        {
            var button = UiaDriver.FindEnabledInvokableButton(manager, label)
                ?? throw new InvalidOperationException("Missing manager button " + label);
            ObservedWindowsCommand.PostButtonClick(button.Current.NativeWindowHandle, host.Id);
        }

        AutomationElement WaitForDialog(string title)
        {
            AutomationElement? dialog = null;
            Wait(() => {
                var windows = new List<nint>();
                EnumThreadWindows(thread, (window, _) => { windows.Add(window); return true; }, 0);
                foreach (var window in windows.Where(IsWindowVisible))
                {
                    var element = AutomationElement.FromHandle(window);
                    if (element.Current.Name != title || !element.Current.IsEnabled) continue;
                    dialog = element;
                    break;
                }
                return dialog != null;
            }, title);
            return dialog!;
        }

        void Wait(Func<bool> ready, string operation)
        {
            var timer = Stopwatch.StartNew();
            while (timer.Elapsed < TimeSpan.FromSeconds(10))
            {
                if (ready()) return;
                if (host.WaitForExit(40)) throw new InvalidOperationException("Host exited during " + operation);
            }
            throw new TimeoutException("Automation Manager did not complete " + operation);
        }
    }

    private delegate bool EnumWindow(nint window, nint data);
    [DllImport("user32.dll")] private static extern bool EnumThreadWindows(uint thread, EnumWindow callback, nint data);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(nint window, out uint processId);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(nint window);
}
