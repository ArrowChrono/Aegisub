param(
    [Parameter(Mandatory=$true)][long] $NativeWindowHandle,
    [Parameter(Mandatory=$true)][ValidateRange(1,2147483647)][int] $ExpectedProcessId,
    [Parameter(Mandatory=$true)][ValidateNotNullOrEmpty()][string] $DesktopName,
    [Parameter(Mandatory=$true)][string] $OutputPath
)
$ErrorActionPreference='Stop'
$result=[ordered]@{status='failed';native_window_handle=$NativeWindowHandle;expected_process_id=$ExpectedProcessId;expected_desktop_name=$DesktopName;observation=$null;error=$null}
try {
    Add-Type -AssemblyName UIAutomationClient
    Add-Type -AssemblyName UIAutomationTypes
    Add-Type -AssemblyName WindowsBase
    $references=@([System.Windows.Automation.AutomationElement].Assembly.Location,[System.Windows.Automation.TreeScope].Assembly.Location,[System.Windows.Threading.Dispatcher].Assembly.Location)
    Add-Type -ReferencedAssemblies $references -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Automation;

public static class IsolatedDesktopUia {
    [DllImport("user32.dll", SetLastError=true)]
    static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);
    [DllImport("user32.dll", SetLastError=true)]
    static extern IntPtr GetThreadDesktop(uint threadId);
    [DllImport("kernel32.dll")]
    static extern uint GetCurrentThreadId();
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern bool GetUserObjectInformationW(IntPtr handle, int index, IntPtr information, uint length, out uint needed);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    static extern IntPtr OpenDesktopW(string name, uint flags, bool inherit, uint access);
    [DllImport("user32.dll", SetLastError=true)]
    static extern bool SetThreadDesktop(IntPtr desktop);
    [DllImport("user32.dll", SetLastError=true)]
    static extern bool CloseDesktop(IntPtr desktop);
    delegate bool EnumWindowProc(IntPtr window, IntPtr parameter);
    [DllImport("user32.dll", SetLastError=true)]
    static extern bool EnumDesktopWindows(IntPtr desktop, EnumWindowProc callback, IntPtr parameter);

    public sealed class ElementObservation {
        public string Name;
        public string ControlType;
        public string AutomationId;
        public bool Enabled;
    }
    public sealed class Observation {
        public long NativeWindowHandle;
        public int ProcessId;
        public string AttachedDesktopName;
        public string Name;
        public string ControlType;
        public bool WindowPatternAvailable;
        public bool? IsModal;
        public int ButtonCount;
        public ElementObservation[] Descendants;
    }
    static string DesktopName(uint threadId) {
        IntPtr borrowed = GetThreadDesktop(threadId);
        if (borrowed == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error(), "GetThreadDesktop failed");
        uint needed;
        bool initial = GetUserObjectInformationW(borrowed, 2, IntPtr.Zero, 0, out needed);
        int error = Marshal.GetLastWin32Error();
        if (initial || error != 122 || needed < 2)
            throw new Win32Exception(error, "Desktop name size query did not report the required Unicode buffer");
        IntPtr buffer = Marshal.AllocHGlobal(checked((int)needed));
        try {
            if (!GetUserObjectInformationW(borrowed, 2, buffer, needed, out needed))
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Reading target desktop name failed");
            string name = Marshal.PtrToStringUni(buffer);
            if (String.IsNullOrEmpty(name)) throw new InvalidOperationException("Target desktop name is empty");
            return name;
        } finally { Marshal.FreeHGlobal(buffer); }
    }
    public static Observation Read(long nativeWindowHandle, int expectedProcessId, string expectedDesktopName) {
        IntPtr window = new IntPtr(nativeWindowHandle);
        IntPtr desktop = OpenDesktopW(expectedDesktopName, 0, false, 0xff);
        if (desktop == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error(), "Opening target desktop failed");
        Observation observation = null;
        Exception failure = null;
        Thread worker = new Thread(delegate() {
            try {
                if (!SetThreadDesktop(desktop)) throw new Win32Exception(Marshal.GetLastWin32Error(), "Attaching UIA thread to target desktop failed");
                uint processId;
                uint threadId = GetWindowThreadProcessId(window, out processId);
                if (threadId == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "Reading target window membership failed");
                if (processId != (uint)expectedProcessId) throw new InvalidOperationException("Target HWND belongs to a different process");
                int matches = 0;
                EnumWindowProc callback = delegate(IntPtr candidate, IntPtr parameter) {
                    if (candidate == window) ++matches;
                    return true;
                };
                if (!EnumDesktopWindows(desktop, callback, IntPtr.Zero))
                    throw new Win32Exception(Marshal.GetLastWin32Error(), "Enumerating owned desktop windows failed");
                GC.KeepAlive(callback);
                if (matches != 1) throw new InvalidOperationException("Target HWND is not a unique member of the owned desktop");
                string desktopName = DesktopName(GetCurrentThreadId());
                if (!String.Equals(desktopName, expectedDesktopName, StringComparison.Ordinal))
                    throw new InvalidOperationException("UIA client thread did not attach to the owned desktop");
                AutomationElement root = AutomationElement.FromHandle(window);
                AutomationElement.AutomationElementInformation current = root.Current;
                if (current.NativeWindowHandle != unchecked((int)nativeWindowHandle) || current.ProcessId != expectedProcessId || current.Name != "Preferences")
                    throw new InvalidOperationException("UIA root identity differs from the owned Preferences HWND");
                List<ElementObservation> descendants = new List<ElementObservation>();
                int buttons = 0;
                AutomationElementCollection elements = root.FindAll(TreeScope.Descendants, Condition.TrueCondition);
                foreach (AutomationElement element in elements) {
                    AutomationElement.AutomationElementInformation item = element.Current;
                    if (item.ControlType == ControlType.Button) ++buttons;
                    descendants.Add(new ElementObservation { Name=item.Name, ControlType=item.ControlType.ProgrammaticName, AutomationId=item.AutomationId, Enabled=item.IsEnabled });
                }
                object pattern;
                bool hasWindowPattern = root.TryGetCurrentPattern(WindowPattern.Pattern, out pattern);
                observation = new Observation {
                    NativeWindowHandle=nativeWindowHandle, ProcessId=current.ProcessId, AttachedDesktopName=desktopName,
                    Name=current.Name, ControlType=current.ControlType.ProgrammaticName, ButtonCount=buttons,
                    WindowPatternAvailable=hasWindowPattern, IsModal=hasWindowPattern ? (bool?)((WindowPattern)pattern).Current.IsModal : null,
                    Descendants=descendants.ToArray()
                };
            } catch (Exception error) { failure=error; }
        });
        try {
            worker.SetApartmentState(ApartmentState.MTA);
            worker.IsBackground=true;
            worker.Start();
            if (!worker.Join(5000)) throw new TimeoutException("Attached desktop UIA observation exceeded five seconds");
            if (failure != null) ExceptionDispatchInfo.Capture(failure).Throw();
            return observation;
        } finally {
            if (!worker.IsAlive && !CloseDesktop(desktop))
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Closing owned target desktop handle failed");
        }
    }
}
'@
    $result.observation=[IsolatedDesktopUia]::Read($NativeWindowHandle,$ExpectedProcessId,$DesktopName)
    if($null -eq $result.observation -or $result.observation.ButtonCount -le 0) {throw 'The owned Preferences UIA tree did not expose a real button element.'}
    $result.status='passed'
} catch {
    $result.error=$_.Exception.ToString()
    throw
} finally {
    $result | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath $OutputPath -Encoding UTF8
}
