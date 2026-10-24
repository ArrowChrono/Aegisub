function Initialize-CloseExitNative {
    if ('CloseExitNative' -as [type]) { return }

    Add-Type -AssemblyName UIAutomationClient
    Add-Type -AssemblyName UIAutomationTypes
    Add-Type -AssemblyName WindowsBase
    $references = @(
        [System.Windows.Automation.AutomationElement].Assembly.Location,
        [System.Windows.Automation.TreeScope].Assembly.Location,
        [System.Windows.Threading.Dispatcher].Assembly.Location
    )
    if ($PSVersionTable.PSEdition -eq 'Core') {
        $referenceDirectory = Join-Path $PSHOME 'ref'
        if (-not (Test-Path -LiteralPath $referenceDirectory -PathType Container)) {
            throw 'The current PowerShell runtime does not provide its reference assembly directory.'
        }
        $desktopAssemblyNames = @($references | ForEach-Object { [IO.Path]::GetFileName($_) })
        $coreReferences = @(
            Get-ChildItem -LiteralPath $referenceDirectory -Filter '*.dll' -File |
                Where-Object { $_.Name -notin $desktopAssemblyNames } |
                Select-Object -ExpandProperty FullName
        )
        if ($coreReferences.Count -eq 0) { throw 'The current PowerShell runtime reference assembly set is empty.' }
        $references = $coreReferences + $references
    }
    Add-Type -ReferencedAssemblies $references -TypeDefinition @'
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Automation;
using Microsoft.Win32.SafeHandles;

public static class CloseExitNative {
    private const uint GW_OWNER = 4;
    private const uint GA_PARENT = 1;
    private const uint BM_CLICK = 0x00F5;
    private const uint WM_SETTEXT = 0x000C;
    private const uint WM_GETTEXT = 0x000D;
    private const uint WM_GETTEXTLENGTH = 0x000E;
    private const uint SendFlags = 0x0001 | 0x0002 | 0x0020;

    [UnmanagedFunctionPointer(CallingConvention.Winapi)]
    private delegate int EnumWindowProc(IntPtr hwnd, IntPtr parameter);

    [DllImport("user32.dll", SetLastError = true)]
    private static extern int EnumDesktopWindows(IntPtr desktop, EnumWindowProc callback, IntPtr parameter);
    [DllImport("user32.dll")]
    private static extern int EnumChildWindows(IntPtr parent, EnumWindowProc callback, IntPtr parameter);
    [DllImport("user32.dll")]
    private static extern int IsWindow(IntPtr hwnd);
    [DllImport("user32.dll")]
    private static extern int IsWindowVisible(IntPtr hwnd);
    [DllImport("user32.dll")]
    private static extern int IsWindowEnabled(IntPtr hwnd);
    [DllImport("user32.dll", SetLastError = true)]
    private static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
    [DllImport("user32.dll")]
    private static extern IntPtr GetAncestor(IntPtr hwnd, uint flags);
    [DllImport("user32.dll")]
    private static extern IntPtr GetWindow(IntPtr hwnd, uint command);
    [DllImport("user32.dll")]
    private static extern int GetDlgCtrlID(IntPtr hwnd);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    private static extern int GetClassNameW(IntPtr hwnd, [Out] char[] name, int maximum);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    private static extern int GetWindowTextLengthW(IntPtr hwnd);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    private static extern int GetWindowTextW(IntPtr hwnd, [Out] char[] text, int maximum);
    [DllImport("user32.dll", SetLastError = true)]
    private static extern int SetThreadDesktop(IntPtr desktop);
    [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)]
    private static extern IntPtr GetThreadDesktop(uint threadId);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    private static extern IntPtr CreateDesktopW(string name, IntPtr device, IntPtr mode, uint flags, uint access, IntPtr security);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    private static extern int GetUserObjectInformationW(IntPtr handle, int index, [Out] char[] information,
        uint length, out uint needed);
    [DllImport("user32.dll", EntryPoint = "GetUserObjectInformationW", ExactSpelling = true, SetLastError = true)]
    private static extern int GetUserObjectInputInformation(IntPtr handle, int index, out int information,
        uint length, out uint needed);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    private static extern IntPtr OpenDesktopW([MarshalAs(UnmanagedType.LPWStr)] string name, uint flags,
        int inherit, uint access);
    [DllImport("user32.dll", SetLastError = true)]
    private static extern int CloseDesktop(IntPtr desktop);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    private static extern int PostMessageW(IntPtr hwnd, uint message, UIntPtr wParam, IntPtr lParam);
    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    private static extern IntPtr SendText(IntPtr hwnd, uint message, UIntPtr wParam,
        [MarshalAs(UnmanagedType.LPWStr)] string text, uint flags, uint timeout, out UIntPtr result);
    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    private static extern IntPtr ReadText(IntPtr hwnd, uint message, UIntPtr wParam,
        [Out] char[] text, uint flags, uint timeout, out UIntPtr result);
    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    private static extern IntPtr SendValue(IntPtr hwnd, uint message, UIntPtr wParam,
        IntPtr lParam, uint flags, uint timeout, out UIntPtr result);
    [DllImport("kernel32.dll", ExactSpelling = true)]
    private static extern void SetLastError(uint error);
    [DllImport("kernel32.dll", ExactSpelling = true)]
    private static extern uint GetCurrentThreadId();
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    private static extern int CreateProcessW(string application, [In, Out] char[] commandLine,
        IntPtr processSecurity, IntPtr threadSecurity, int inheritHandles, uint flags,
        [In, MarshalAs(UnmanagedType.LPArray, ArraySubType = UnmanagedType.U2)] char[] environment,
        string directory, ref StartupInfo startup, out ProcessInfo process);
    [DllImport("kernel32.dll", ExactSpelling = true, SetLastError = true)]
    private static extern uint WaitForSingleObject(KernelHandle handle, uint milliseconds);
    [DllImport("kernel32.dll", ExactSpelling = true, SetLastError = true)]
    private static extern int GetExitCodeProcess(KernelHandle process, out uint exitCode);
    [DllImport("kernel32.dll", ExactSpelling = true, SetLastError = true)]
    private static extern int TerminateProcess(KernelHandle process, uint exitCode);
    [DllImport("kernel32.dll", ExactSpelling = true, SetLastError = true)]
    private static extern int CloseHandle(IntPtr handle);

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct StartupInfo {
        public uint Size;
        public string Reserved, Desktop, Title;
        public uint X, Y, Width, Height, CharsX, CharsY, Fill, Flags;
        public ushort ShowWindow, ReservedSize;
        public IntPtr ReservedData, Input, Output, Error;
    }
    [StructLayout(LayoutKind.Sequential)]
    private struct ProcessInfo {
        public IntPtr Process, Thread;
        public uint ProcessId, ThreadId;
    }

    public sealed class FirstWindowEvidence {
        public long hwnd, request_sequence, deadline_tick_ms;
        public string operation, desktop_name;
        public uint worker_thread_id;
        public bool? first_is_window, final_is_window;
        public int? pid, final_pid;
        public uint? ui_thread_id, final_ui_thread_id;
        internal FirstWindowEvidence Copy() { return (FirstWindowEvidence)MemberwiseClone(); }
    }

    public sealed class NativeWindow {
        public long hwnd;
        public long parent;
        public long owner;
        public long[] owner_chain;
        public bool owner_chain_truncated;
        public int pid;
        public uint thread_id;
        public string class_name;
        public string title;
        public bool visible;
        public bool enabled;
        public int control_id;
        public NativeWindow[] children = new NativeWindow[0];
    }

    public sealed class UiaElement {
        public long hwnd;
        public int pid;
        public string name;
        public string control_type;
        public string automation_id;
        public string access_key;
        public bool enabled;
        public bool offscreen;
        public long native_window_handle;
        public int[] runtime_id;
        public bool invoke_pattern_available;
        public bool value_pattern_available;
        public bool? value_read_only;
        public string value;
        public bool labeled_by_available;
        public UiaLabel labeled_by;
    }

    public sealed class UiaLabel {
        public long hwnd;
        public string name;
        public string automation_id;
        public string control_type;
        public int[] runtime_id;
    }

    public sealed class UiaObservation {
        public string scope = "native-action-HWNDs";
        public long desktop;
        public long hwnd;
        public int expected_pid;
        public NativeWindow native_window;
        public UiaElement root;
        public UiaElement[] descendants = new UiaElement[0];
        public bool completed;
        public bool timed_out;
        public string error;
        public string expected_desktop_name, actual_desktop_name;
        public uint worker_thread_id;
        public bool? desktop_inactive;
        public bool worker_started;
        internal Thread worker;
        internal long owned_lease;
        internal int joined;
        private readonly ConcurrentQueue<string> lateErrors = new ConcurrentQueue<string>();
        public bool worker_alive { get { return worker != null && worker.IsAlive; } }
        public bool lease_retained { get { return Interlocked.Read(ref owned_lease) != 0; } }
        public bool worker_exit_confirmed { get { return Volatile.Read(ref joined) != 0; } }
        public bool late_errors_complete { get { return worker_exit_confirmed; } }
        public string[] late_errors { get { return lateErrors.ToArray(); } }
        internal void AddLateError(Exception error) { lateErrors.Enqueue(error.ToString()); }
        internal void AddLateError(string error) { lateErrors.Enqueue(error); }
    }

    private sealed class KernelHandle : SafeHandleZeroOrMinusOneIsInvalid {
        public KernelHandle() : base(true) { }
        public void Adopt(IntPtr value) { SetHandle(value); }
        public void CloseChecked() {
            if (IsClosed) return;
            if (IsInvalid) { Dispose(); return; }
            if (CloseHandle(handle) == 0)
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Closing the owned process or primary-thread handle failed");
            SetHandleAsInvalid();
            Dispose();
        }
        protected override bool ReleaseHandle() { return CloseHandle(handle) != 0; }
    }

    private sealed class DesktopLease : SafeHandleZeroOrMinusOneIsInvalid {
        public string Name { get; private set; }
        public DesktopLease() : base(true) { }

        public void Open(string name) {
            Name = name;
            SetHandle(OpenDesktopW(name, 0, 0, 0xff));
            if (IsInvalid)
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Acquiring the independent desktop lease failed");
        }

        public void Create(string name) {
            Name = name;
            SetHandle(CreateDesktopW(name, IntPtr.Zero, IntPtr.Zero, 0, 0x00ff, IntPtr.Zero));
            if (IsInvalid)
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Creating the independently owned inactive desktop failed");
        }

        public void CloseAfterWorkerExit(Thread worker) {
            if (worker != null && worker.IsAlive)
                throw new InvalidOperationException("The UIA desktop lease cannot be closed while its worker is alive");
            CloseChecked();
        }

        public void CloseChecked() {
            if (IsClosed) return;
            if (IsInvalid) { Dispose(); return; }
            if (CloseDesktop(handle) == 0)
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Closing the independently owned desktop lease failed");
            SetHandleAsInvalid();
            Dispose();
        }

        protected override bool ReleaseHandle() { return CloseDesktop(handle) != 0; }
    }

    public static void ValidatePrivateDesktop(string expected, string actual, bool receivesInput) {
        const string prefix = "AegisubResizeProbe_";
        if (String.IsNullOrEmpty(expected) || expected.Length <= prefix.Length ||
            !expected.StartsWith(prefix, StringComparison.Ordinal) ||
            !String.Equals(expected, actual, StringComparison.Ordinal) || receivesInput)
            throw new InvalidOperationException("The actual desktop is not the exact owned inactive private desktop");
    }

    public static void ValidateNativeRequest(long expectedSequence, long sequence, int expectedPid, int pid,
        long deadline, long now, string kind) {
        if (expectedSequence <= 0 || sequence != expectedSequence || expectedPid <= 0 || pid != expectedPid ||
            (kind != "Inventory" && kind != "ValidateOwner" && kind != "SetFileName" && kind != "PostButton" && kind != "ObserveUia"))
            throw new InvalidOperationException("The native request identity, order, or operation differs from its owning session");
        if (deadline <= now) throw new TimeoutException("The native request absolute deadline has expired");
    }

    public static string QuoteArgument(string value) {
        if (value == null) throw new ArgumentNullException("value");
        if (value.IndexOf('\0') >= 0) throw new ArgumentException("A process argument cannot contain a null", "value");
        StringBuilder quoted = new StringBuilder("\"");
        int slashes = 0;
        foreach (char ch in value) {
            if (ch == '\\') { ++slashes; continue; }
            quoted.Append('\\', ch == '"' ? slashes * 2 + 1 : slashes);
            quoted.Append(ch);
            slashes = 0;
        }
        quoted.Append('\\', slashes * 2);
        return quoted.Append('"').ToString();
    }

    public static ProcessStartInfo CreateStartInfo(string executable, string[] arguments, string workingDirectory) {
        if (String.IsNullOrWhiteSpace(executable))
            throw new ArgumentException("An executable path is required", "executable");
        if (String.IsNullOrWhiteSpace(workingDirectory))
            throw new ArgumentException("A working directory is required", "workingDirectory");
        if (arguments == null) throw new ArgumentNullException("arguments");
        ProcessStartInfo start = new ProcessStartInfo {
            FileName = executable,
            WorkingDirectory = workingDirectory,
            UseShellExecute = false,
            WindowStyle = ProcessWindowStyle.Normal
        };
        foreach (string argument in arguments) {
            if (argument == null) throw new ArgumentException("Arguments must not contain null", "arguments");
            start.ArgumentList.Add(argument);
        }
        return start;
    }

    private sealed class NativeCall {
        public long sequence, deadline, hwnd, expectedThread;
        public int pid;
        public string session, kind, text;
        public object result;
        public UiaOperation uiaOperation;
        public ExceptionDispatchInfo failure;
        public bool started, done;
    }

    [ThreadStatic] private static InactiveDesktopSession windowSession;
    [ThreadStatic] private static long windowDeadline;
    [ThreadStatic] private static UiaOperation windowUia;
    [ThreadStatic] private static NativeCall windowCall;

    private static int TimeLeft(long deadline) {
        long remaining = deadline - Environment.TickCount64;
        if (remaining <= 0) throw new TimeoutException("The original native operation deadline has expired");
        return (int)Math.Min(Int32.MaxValue, remaining);
    }

    private static int CleanupTimeLeft(long deadline) {
        return (int)Math.Max(0, Math.Min(Int32.MaxValue, deadline - Environment.TickCount64));
    }

    private static void CheckWindowAccess() {
        if (windowSession == null) throw new InvalidOperationException("Native window access requires a session-owned desktop worker");
        windowSession.CheckWindowAccess(windowDeadline);
        if (windowUia != null) {
            lock (windowUia.gate) {
                if (windowUia.terminal) throw new InvalidOperationException("The UIA operation is terminal");
            }
        }
    }

    public sealed class InactiveDesktopSession : IDisposable {
        private readonly object gate = new object();
        private readonly ProcessStartInfo start;
        private readonly KernelHandle processHandle = new KernelHandle(), primaryThreadHandle = new KernelHandle();
        private DesktopLease desktop, nativeLease;
        private Process process;
        private Thread nativeWorker;
        private NativeCall pending;
        private UiaOperation uia;
        private ExceptionDispatchInfo nativeFailure;
        private FirstWindowEvidence firstWindow;
        private readonly ConcurrentQueue<string> lateErrors = new ConcurrentQueue<string>();
        private bool ready, stopping, nativeJoined, disposed, startAttempted, startCompleted, processCreated;
        private long issuedSequence, workerSequence;
        private int processId;
        private uint createdProcessId;
        public Process Process { get { lock (gate) { RequireStarted(); return process; } } }
        public bool ProcessCreated { get { lock (gate) { return processCreated; } } }
        public uint? ProcessId { get { lock (gate) { return processCreated ? (uint?)createdProcessId : null; } } }
        public bool StartCompleted { get { lock (gate) { return startCompleted; } } }
        public bool Closed { get { lock (gate) { return disposed; } } }
        public bool TerminationRequested { get; private set; }
        public string DesktopName { get; private set; }
        public long DeadlineTickMs { get; private set; }
        public uint NativeWorkerThreadId { get; private set; }
        public string NativeWorkerDesktopName { get; private set; }
        public bool DesktopIsInactive { get; private set; }
        public bool NativeWorkerAlive { get { return nativeWorker != null && nativeWorker.IsAlive; } }
        public bool NativeWorkerExitConfirmed { get { lock (gate) { return nativeJoined; } } }
        public string NativeWorkerFailure { get { lock (gate) { return nativeFailure == null ? null : nativeFailure.SourceException.ToString(); } } }
        public string[] NativeLateErrors { get { return lateErrors.ToArray(); } }
        public FirstWindowEvidence FirstWindowObservation { get { lock (gate) { return firstWindow == null ? null : firstWindow.Copy(); } } }
        public UiaObservation LastUiaObservation { get { lock (gate) { return uia == null ? null : uia.observation; } } }
        public IntPtr OwnedDesktopHandle {
            get {
                lock (gate) { RequireStarted(); return desktop.DangerousGetHandle(); }
            }
        }

        public InactiveDesktopSession(string executable, string[] arguments, string workingDirectory, long absoluteDeadlineTickMs) {
            start = CreateStartInfo(executable, arguments, workingDirectory);
            DeadlineTickMs = absoluteDeadlineTickMs;
            TimeLeft(DeadlineTickMs);
            DesktopName = "AegisubResizeProbe_" + Guid.NewGuid().ToString("N");
        }

        private void RequireStarted() {
            if (disposed) throw new ObjectDisposedException("InactiveDesktopSession");
            if (!startCompleted) throw new InvalidOperationException("The inactive-desktop session has not completed its one-shot start");
        }

        public void Start() {
            lock (gate) {
                if (startAttempted || stopping || disposed) throw new InvalidOperationException("The inactive-desktop session can only be started once");
                startAttempted = true;
                try {
                    TimeLeft(DeadlineTickMs);
                    desktop = new DesktopLease();
                    desktop.Create(DesktopName);
                    nativeLease = new DesktopLease();
                    nativeWorker = new Thread(NativeLoop);
                    nativeWorker.SetApartmentState(ApartmentState.MTA);
                    nativeWorker.IsBackground = true;
                    nativeWorker.Start();
                    while (!ready && nativeFailure == null && !stopping) Monitor.Wait(gate, TimeLeft(DeadlineTickMs));
                    if (nativeFailure != null) nativeFailure.Throw();
                    if (stopping) throw new InvalidOperationException("The inactive-desktop session closed during start");
                    start.Environment["AEGISUB_CLOSE_EXIT_DESKTOP"] = DesktopName;
                    List<string> command = new List<string> { QuoteArgument(start.FileName) };
                    foreach (string argument in start.ArgumentList) command.Add(QuoteArgument(argument));
                    List<string> environment = new List<string>();
                    List<string> keys = new List<string>(start.Environment.Keys);
                    keys.Sort(StringComparer.OrdinalIgnoreCase);
                    foreach (string key in keys) environment.Add(key + "=" + start.Environment[key]);
                    StartupInfo startup = new StartupInfo { Size = (uint)Marshal.SizeOf<StartupInfo>(), Desktop = DesktopName, Flags = 1, ShowWindow = 4 };
                    ProcessInfo info;
                    TimeLeft(DeadlineTickMs);
                    if (CreateProcessW(start.FileName, (String.Join(" ", command) + "\0").ToCharArray(), IntPtr.Zero, IntPtr.Zero,
                        0, 0x400, (String.Join("\0", environment) + "\0\0").ToCharArray(), start.WorkingDirectory, ref startup, out info) == 0)
                        throw new Win32Exception(Marshal.GetLastWin32Error(), "Creating the inactive-desktop fixture process failed");
                    processHandle.Adopt(info.Process);
                    primaryThreadHandle.Adopt(info.Thread);
                    createdProcessId = info.ProcessId;
                    processCreated = true;
                    processId = checked((int)createdProcessId);
                    process = System.Diagnostics.Process.GetProcessById(processId);
                    IntPtr retainedProcessHandle = process.Handle;
                    primaryThreadHandle.CloseChecked();
                    TimeLeft(DeadlineTickMs);
                    startCompleted = true;
                } catch (Exception primary) {
                    StopAccepting(primary);
                    throw;
                }
            }
        }

        internal void StopAccepting(Exception error) {
            lock (gate) {
                stopping = true;
                if (error != null && nativeFailure == null) nativeFailure = ExceptionDispatchInfo.Capture(error);
                if (pending != null && !pending.done) {
                    if (nativeFailure == null) nativeFailure = ExceptionDispatchInfo.Capture(
                        new OperationCanceledException("The session closed before its native request completed"));
                    pending.failure = nativeFailure;
                    pending.done = true;
                }
                Monitor.PulseAll(gate);
            }
        }

        internal void CheckWindowAccess(long deadline) {
            lock (gate) {
                if (stopping) throw new InvalidOperationException("The native desktop session is terminal", nativeFailure == null ? null : nativeFailure.SourceException);
            }
            TimeLeft(Math.Min(deadline, DeadlineTickMs));
        }

        private void NativeLoop() {
            try {
                nativeLease.Open(DesktopName);
                if (SetThreadDesktop(nativeLease.DangerousGetHandle()) == 0)
                    throw new Win32Exception(Marshal.GetLastWin32Error(), "Binding the native worker to its owned desktop failed");
                NativeWorkerThreadId = GetCurrentThreadId();
                IntPtr actual = GetThreadDesktop(NativeWorkerThreadId);
                bool inactive;
                NativeWorkerDesktopName = VerifyPrivateDesktop(actual, DesktopName, out inactive);
                DesktopIsInactive = inactive;
                lock (gate) { ready = true; Monitor.PulseAll(gate); }
                while (true) {
                    NativeCall call;
                    lock (gate) {
                        while (!stopping && (pending == null || pending.done)) Monitor.Wait(gate, TimeLeft(DeadlineTickMs));
                        if (stopping) return;
                        call = pending;
                        call.started = true;
                    }
                    try {
                        ValidateNativeRequest(workerSequence + 1, call.sequence, processId, call.pid, call.deadline, Environment.TickCount64, call.kind);
                        if (!String.Equals(call.session, DesktopName, StringComparison.Ordinal)) throw new InvalidOperationException("The native request belongs to another session");
                        bool inactiveRequest;
                        VerifyPrivateDesktop(GetThreadDesktop(NativeWorkerThreadId), DesktopName, out inactiveRequest);
                        windowSession = this; windowDeadline = call.deadline; windowUia = null; windowCall = call;
                        object result;
                        switch (call.kind) {
                            case "Inventory": result = CloseExitNative.Inventory(desktop.DangerousGetHandle().ToInt64(), processId); break;
                            case "ValidateOwner": result = CloseExitNative.ValidateOwner(call.hwnd, processId, call.expectedThread); break;
                            case "SetFileName":
                                CloseExitNative.ValidateOwner(call.hwnd, processId, call.expectedThread);
                                result = CloseExitNative.SetFileName(call.hwnd, call.text, call.deadline); break;
                            case "PostButton":
                                CloseExitNative.ValidateOwner(call.hwnd, processId, call.expectedThread);
                                CloseExitNative.PostButton(call.hwnd); result = null; break;
                            case "ObserveUia": result = StartUia(call); break;
                            default: throw new InvalidOperationException("Unknown native operation");
                        }
                        CheckWindowAccess(call.deadline);
                        lock (gate) {
                            if (call.done) throw new InvalidOperationException("The native work completed after its request became terminal");
                            call.result = result; call.done = true; workerSequence = call.sequence;
                            Monitor.PulseAll(gate);
                        }
                    } catch (Exception error) {
                        lock (gate) {
                            if (call.done) lateErrors.Enqueue(error.ToString());
                            else { call.failure = ExceptionDispatchInfo.Capture(error); call.done = true; }
                            Monitor.PulseAll(gate);
                        }
                        throw;
                    } finally { windowSession = null; windowUia = null; windowCall = null; }
                }
            } catch (Exception error) { StopAccepting(error); }
            finally { lock (gate) { Monitor.PulseAll(gate); } }
        }

        private object Invoke(string kind, long hwnd, long expectedThread, string text, long deadline) {
            lock (gate) {
                NativeCall call = null;
                try {
                    RequireStarted();
                    if (disposed || stopping) throw new InvalidOperationException("The inactive-desktop session no longer accepts native work", nativeFailure == null ? null : nativeFailure.SourceException);
                    if (pending != null || (uia != null && !uia.waited)) throw new InvalidOperationException("Only one native or UIA request may be outstanding");
                    deadline = Math.Min(deadline, DeadlineTickMs);
                    call = new NativeCall { sequence = checked(issuedSequence + 1), pid = processId, session = DesktopName, kind = kind,
                        hwnd = hwnd, expectedThread = expectedThread, text = text, deadline = deadline };
                    ValidateNativeRequest(workerSequence + 1, call.sequence, processId, call.pid, deadline, Environment.TickCount64, kind);
                    if (kind != "Inventory" && (hwnd == 0 || expectedThread <= 0 || expectedThread > UInt32.MaxValue))
                        throw new InvalidOperationException("Native window work requires its exact HWND and UI thread");
                    issuedSequence = call.sequence;
                    pending = call;
                    Monitor.PulseAll(gate);
                    while (!call.done) {
                        if (nativeFailure != null) nativeFailure.Throw();
                        Monitor.Wait(gate, TimeLeft(deadline));
                    }
                    if (call.failure != null) call.failure.Throw();
                    TimeLeft(deadline);
                    return call.result;
                } catch (Exception error) {
                    if (call != null) {
                        if (!call.done) { call.failure = ExceptionDispatchInfo.Capture(error); call.done = true; }
                        if (error is TimeoutException && call.uiaOperation != null)
                            MarkUiaTimeout(call.uiaOperation, (TimeoutException)error);
                    }
                    StopAccepting(error);
                    throw;
                } finally {
                    if (Object.ReferenceEquals(pending, call)) pending = null;
                    Monitor.PulseAll(gate);
                }
            }
        }

        public NativeWindow[] Inventory(long deadline) { return (NativeWindow[])Invoke("Inventory", 0, 0, null, deadline); }
        public NativeWindow ValidateOwner(long hwnd, long expectedThread, long deadline) { return (NativeWindow)Invoke("ValidateOwner", hwnd, expectedThread, null, deadline); }
        public string SetFileName(long hwnd, string text, long expectedThread, long deadline) { return (string)Invoke("SetFileName", hwnd, expectedThread, text, deadline); }
        public void PostButton(long hwnd, long expectedThread, long deadline) { Invoke("PostButton", hwnd, expectedThread, null, deadline); }

        private UiaOperation StartUia(NativeCall call) {
            CloseExitNative.ValidateOwner(call.hwnd, processId, call.expectedThread);
            RequireDesktopRoot(desktop.DangerousGetHandle(), new IntPtr(call.hwnd));
            UiaOperation operation = new UiaOperation {
                session = this, deadline = call.deadline, expectedThread = call.expectedThread,
                observation = new UiaObservation { desktop = desktop.DangerousGetHandle().ToInt64(), hwnd = call.hwnd,
                    expected_pid = processId, expected_desktop_name = DesktopName }
            };
            lock (gate) { uia = operation; call.uiaOperation = operation; }
            try {
                operation.lease = AcquireDesktopLease(desktop.DangerousGetHandle());
                Interlocked.Exchange(ref operation.observation.owned_lease, operation.lease.DangerousGetHandle().ToInt64());
                TimeLeft(call.deadline);
                operation.worker = new Thread(delegate() { Observe(operation, new IntPtr(call.hwnd), processId); });
                operation.observation.worker = operation.worker;
                operation.worker.SetApartmentState(ApartmentState.MTA);
                operation.worker.IsBackground = true;
                lock (gate) {
                    CheckWindowAccess(call.deadline);
                    operation.worker.Start();
                    operation.observation.worker_started = true;
                }
                return operation;
            } catch (Exception error) {
                RecordUiaFailure(operation, error);
                CloseUiaLeaseAfterExit(operation);
                throw;
            }
        }

        public UiaObservation ObserveUia(long hwnd, long expectedThread, long deadline) {
            UiaOperation operation = (UiaOperation)Invoke("ObserveUia", hwnd, expectedThread, null, deadline);
            try {
                if (!operation.worker.Join(CleanupTimeLeft(operation.deadline))) throw MarkUiaTimeout(operation);
                CloseUiaLeaseAfterExit(operation);
                if (Environment.TickCount64 >= operation.deadline) throw MarkUiaTimeout(operation);
                if (operation.failure != null) operation.failure.Throw();
                if (!operation.observation.completed) throw new InvalidOperationException("The UIA worker exited without completing its observation");
                lock (gate) {
                    if (Environment.TickCount64 >= operation.deadline) throw MarkUiaTimeout(operation);
                    if (stopping) throw new InvalidOperationException("The desktop session became terminal before the UIA result was returned",
                        nativeFailure == null ? null : nativeFailure.SourceException);
                    operation.waited = true;
                }
                return operation.observation;
            } catch (Exception error) { StopAccepting(error); throw; }
        }

        internal void RecordFirstWindow(long hwnd, bool final, bool exists, uint? pid, uint? thread) {
            lock (gate) {
                if (firstWindow == null) firstWindow = new FirstWindowEvidence { hwnd = hwnd, request_sequence = windowCall.sequence,
                    operation = windowCall.kind, deadline_tick_ms = windowCall.deadline, desktop_name = NativeWorkerDesktopName, worker_thread_id = NativeWorkerThreadId };
                if (firstWindow.hwnd != hwnd || firstWindow.request_sequence != windowCall.sequence) return;
                if (final && !firstWindow.final_is_window.HasValue) { firstWindow.final_is_window = exists; firstWindow.final_pid = pid.HasValue ? (int?)checked((int)pid.Value) : null; firstWindow.final_ui_thread_id = thread; }
                else if (final && !firstWindow.final_pid.HasValue && pid.HasValue) { firstWindow.final_pid = checked((int)pid.Value); firstWindow.final_ui_thread_id = thread; }
                else if (!firstWindow.first_is_window.HasValue) { firstWindow.first_is_window = exists; firstWindow.pid = pid.HasValue ? (int?)checked((int)pid.Value) : null; firstWindow.ui_thread_id = thread; }
                else if (!firstWindow.pid.HasValue && pid.HasValue) { firstWindow.pid = checked((int)pid.Value); firstWindow.ui_thread_id = thread; }
            }
        }

        public int WaitForExit(int milliseconds) {
            if (milliseconds < 0) throw new ArgumentOutOfRangeException("milliseconds");
            if (disposed) throw new ObjectDisposedException("InactiveDesktopSession");
            if (!processCreated) throw new InvalidOperationException("The fixture process was not created");
            uint wait = WaitForSingleObject(processHandle, (uint)milliseconds);
            if (wait == 258) throw new TimeoutException("The owned fixture process did not exit before its deadline");
            if (wait != 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "Waiting for the original fixture process handle failed");
            uint code;
            if (GetExitCodeProcess(processHandle, out code) == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "Reading the original fixture exit code failed");
            return unchecked((int)code);
        }

        public int WaitForExitUntil(long absoluteDeadlineTickMs) { return WaitForExit(CleanupTimeLeft(absoluteDeadlineTickMs)); }

        public void Terminate(long cleanupAbsoluteDeadlineTickMs) {
            if (disposed) throw new ObjectDisposedException("InactiveDesktopSession");
            if (!processCreated) throw new InvalidOperationException("The fixture process was not created");
            TimeLeft(cleanupAbsoluteDeadlineTickMs);
            if (TerminateProcess(processHandle, 1) == 0)
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Terminating the original fixture process failed");
            TerminationRequested = true;
        }

        public void Close(long cleanupAbsoluteDeadlineTickMs) {
            if (disposed) return;
            StopAccepting(null);
            List<Exception> failures = new List<Exception>();
            try {
                if (nativeWorker != null && (nativeWorker.ThreadState & System.Threading.ThreadState.Unstarted) == 0) {
                    if (!nativeWorker.Join(CleanupTimeLeft(cleanupAbsoluteDeadlineTickMs))) throw new TimeoutException("The native worker is still alive; its desktop lease is retained");
                    lock (gate) { nativeJoined = true; }
                }
            } catch (Exception error) { failures.Add(error); }
            if (uia != null) {
                lock (uia.gate) { uia.terminal = true; }
                try {
                    if (uia.observation.worker_started && !uia.worker.Join(CleanupTimeLeft(cleanupAbsoluteDeadlineTickMs)))
                        throw new TimeoutException("The UIA worker is still alive; its independent desktop lease is retained");
                } catch (Exception error) { RecordUiaFailure(uia, error); failures.Add(error); }
            }
            try { if (processCreated) WaitForExit(0); }
            catch (Exception error) { failures.Add(error); }
            if (failures.Count != 0) throw new AggregateException("The session still owns live process or worker resources", failures);
            if (uia != null) {
                try { TimeLeft(cleanupAbsoluteDeadlineTickMs); CloseUiaLeaseAfterExit(uia); }
                catch (Exception error) { failures.Add(error); }
                if (uia.observation.lease_retained) failures.Add(new InvalidOperationException("The UIA lease could not be released after its worker exited"));
            }
            try { if (nativeLease != null) { TimeLeft(cleanupAbsoluteDeadlineTickMs); nativeLease.CloseChecked(); } }
            catch (Exception error) { failures.Add(error); }
            try { if (desktop != null) { TimeLeft(cleanupAbsoluteDeadlineTickMs); desktop.CloseChecked(); } }
            catch (Exception error) { failures.Add(error); }
            try { if (process != null) { TimeLeft(cleanupAbsoluteDeadlineTickMs); process.Dispose(); } }
            catch (Exception error) { failures.Add(error); }
            try { TimeLeft(cleanupAbsoluteDeadlineTickMs); primaryThreadHandle.CloseChecked(); }
            catch (Exception error) { failures.Add(error); }
            try { TimeLeft(cleanupAbsoluteDeadlineTickMs); processHandle.CloseChecked(); }
            catch (Exception error) { failures.Add(error); }
            if (failures.Count != 0) throw new AggregateException("Closing the inactive-desktop session resources failed", failures);
            disposed = true;
        }

        public void Dispose() { Close(DeadlineTickMs); }
    }

    private sealed class UiaOperation {
        public readonly object gate = new object();
        public UiaObservation observation;
        public ExceptionDispatchInfo failure;
        public bool terminal;
        public DesktopLease lease;
        public Thread worker;
        public InactiveDesktopSession session;
        public long deadline, expectedThread;
        public bool waited;
    }

    private static IntPtr RequiredHandle(long value, string name) {
        if (value == 0) throw new ArgumentException("A nonzero borrowed handle is required", name);
        return new IntPtr(value);
    }

    private static void RequireLive(IntPtr hwnd) {
        CheckWindowAccess();
        if (IsWindow(hwnd) == 0) throw new InvalidOperationException("The borrowed HWND is no longer live");
    }

    private static string ReadDesktopName(IntPtr borrowed) {
        if (borrowed == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error(), "Reading the actual worker desktop handle failed");
        uint needed;
        SetLastError(0);
        int initial = GetUserObjectInformationW(borrowed, 2, null, 0, out needed);
        int error = Marshal.GetLastWin32Error();
        if (initial != 0 || error != 122 || needed < 2 || needed % 2 != 0)
            throw new Win32Exception(error, "The borrowed desktop name query did not report a valid UTF-16 buffer");
        char[] name = new char[checked((int)(needed / 2))];
        if (GetUserObjectInformationW(borrowed, 2, name, needed, out needed) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "Reading the borrowed desktop name failed");
        int length = Array.IndexOf(name, '\0');
        if (length <= 0) throw new InvalidOperationException("The borrowed desktop name is empty or unterminated");
        return new string(name, 0, length);
    }

    private static string VerifyPrivateDesktop(IntPtr borrowed, string expected, out bool inactive) {
        string actual = ReadDesktopName(borrowed);
        int receivesInput;
        uint needed;
        if (GetUserObjectInputInformation(borrowed, 6, out receivesInput, 4, out needed) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "Reading whether the owned desktop receives input failed");
        if (needed != 4) throw new InvalidOperationException("The desktop input query returned an invalid BOOL extent");
        inactive = receivesInput == 0;
        ValidatePrivateDesktop(expected, actual, !inactive);
        return actual;
    }

    private static DesktopLease AcquireDesktopLease(IntPtr borrowed) {
        DesktopLease lease = new DesktopLease();
        lease.Open(ReadDesktopName(borrowed));
        return lease;
    }

    private static void RequireDesktopRoot(IntPtr desktop, IntPtr hwnd) {
        int matches = 0;
        foreach (IntPtr candidate in Enumerate(desktop, true)) if (candidate == hwnd) ++matches;
        if (matches != 1)
            throw new InvalidOperationException("The UIA root HWND is not a unique top-level member of the specified desktop");
    }

    private static void RecordUiaFailure(UiaOperation operation, Exception error) {
        lock (operation.gate) {
            operation.observation.completed = false;
            if (error is TimeoutException) operation.observation.timed_out = true;
            operation.terminal = true;
            if (operation.observation.error == null) {
                operation.failure = ExceptionDispatchInfo.Capture(error);
                operation.observation.error = error.ToString();
            } else operation.observation.AddLateError(error);
        }
        operation.session.StopAccepting(error);
    }

    private static TimeoutException MarkUiaTimeout(UiaOperation operation, TimeoutException error = null) {
        if (error == null) error = new TimeoutException("The borrowed-desktop UIA observation exceeded its absolute deadline");
        lock (operation.gate) {
            if (operation.observation.error != null) operation.observation.AddLateError(operation.observation.error);
            operation.terminal = true;
            operation.observation.completed = false;
            operation.observation.timed_out = true;
            operation.observation.error = error.ToString();
        }
        return error;
    }

    private static void CloseUiaLeaseAfterExit(UiaOperation operation) {
        try {
            if (operation.lease != null) operation.lease.CloseAfterWorkerExit(operation.worker);
            Interlocked.Exchange(ref operation.observation.owned_lease, 0);
        } catch (Exception error) {
            RecordUiaFailure(operation, error);
        }
        if (operation.observation.worker_started && !operation.worker.IsAlive)
            Volatile.Write(ref operation.observation.joined, 1);
    }

    private static IntPtr[] Enumerate(IntPtr handle, bool desktop) {
        CheckWindowAccess();
        List<IntPtr> windows = new List<IntPtr>();
        ExceptionDispatchInfo failure = null;
        EnumWindowProc callback = delegate(IntPtr hwnd, IntPtr parameter) {
            try { CheckWindowAccess(); windows.Add(hwnd); return 1; }
            catch (Exception error) { failure = ExceptionDispatchInfo.Capture(error); return 0; }
        };
        SetLastError(0);
        int result = desktop
            ? EnumDesktopWindows(handle, callback, IntPtr.Zero)
            : EnumChildWindows(handle, callback, IntPtr.Zero);
        int lastError = Marshal.GetLastWin32Error();
        GC.KeepAlive(callback);
        if (failure != null) failure.Throw();
        if (desktop && result == 0) throw new Win32Exception(lastError, "Enumerating the borrowed desktop failed");
        return windows.ToArray();
    }

    private static string WindowText(IntPtr hwnd) {
        CheckWindowAccess();
        SetLastError(0);
        int length = GetWindowTextLengthW(hwnd);
        int error = Marshal.GetLastWin32Error();
        if (length == 0 && error != 0) throw new Win32Exception(error, "Reading native window title length failed");
        char[] buffer = new char[checked(length + 1)];
        CheckWindowAccess();
        SetLastError(0);
        int copied = GetWindowTextW(hwnd, buffer, buffer.Length);
        error = Marshal.GetLastWin32Error();
        if (copied == 0 && error != 0) throw new Win32Exception(error, "Reading native window title failed");
        CheckWindowAccess();
        SetLastError(0);
        int finalLength = GetWindowTextLengthW(hwnd);
        error = Marshal.GetLastWin32Error();
        if (finalLength == 0 && error != 0) throw new Win32Exception(error, "Verifying native window title length failed");
        if (finalLength > copied) throw new InvalidOperationException("Native window title changed or was truncated during its snapshot");
        return new string(buffer, 0, copied);
    }

    private static NativeWindow Snapshot(IntPtr hwnd) {
        CheckWindowAccess();
        bool initiallyLive = IsWindow(hwnd) != 0;
        if (windowUia == null) windowSession.RecordFirstWindow(hwnd.ToInt64(), false, initiallyLive, null, null);
        if (!initiallyLive) throw new InvalidOperationException("The borrowed HWND is no longer live");
        uint pid;
        CheckWindowAccess();
        uint thread = GetWindowThreadProcessId(hwnd, out pid);
        if (thread == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "Reading native window PID/thread failed");
        if (windowUia == null) windowSession.RecordFirstWindow(hwnd.ToInt64(), false, true, pid, thread);
        char[] className = new char[1024];
        CheckWindowAccess();
        int copied = GetClassNameW(hwnd, className, className.Length);
        if (copied == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "Reading native window class failed");
        if (copied == className.Length - 1) throw new InvalidOperationException("Native window class was truncated");
        CheckWindowAccess();
        IntPtr owner = GetWindow(hwnd, GW_OWNER);
        List<long> chain = new List<long>();
        HashSet<long> seen = new HashSet<long>();
        IntPtr current = owner;
        while (current != IntPtr.Zero && chain.Count < 16) {
            if (!seen.Add(current.ToInt64())) throw new InvalidOperationException("Native window owner chain contains a cycle");
            chain.Add(current.ToInt64());
            CheckWindowAccess();
            current = GetWindow(current, GW_OWNER);
        }
        CheckWindowAccess();
        long parent = GetAncestor(hwnd, GA_PARENT).ToInt64();
        string title = WindowText(hwnd);
        CheckWindowAccess();
        bool visible = IsWindowVisible(hwnd) != 0;
        CheckWindowAccess();
        bool enabled = IsWindowEnabled(hwnd) != 0;
        CheckWindowAccess();
        int controlId = GetDlgCtrlID(hwnd);
        NativeWindow result = new NativeWindow {
            hwnd = hwnd.ToInt64(), parent = parent,
            owner = owner.ToInt64(), owner_chain = chain.ToArray(), owner_chain_truncated = current != IntPtr.Zero,
            pid = checked((int)pid), thread_id = thread, class_name = new string(className, 0, copied),
            title = title, visible = visible, enabled = enabled, control_id = controlId
        };
        CheckWindowAccess();
        bool finallyLive = IsWindow(hwnd) != 0;
        if (windowUia == null) windowSession.RecordFirstWindow(hwnd.ToInt64(), true, finallyLive, null, null);
        if (!finallyLive) throw new InvalidOperationException("The borrowed HWND is no longer live");
        uint finalPid;
        CheckWindowAccess();
        uint finalThread = GetWindowThreadProcessId(hwnd, out finalPid);
        if (windowUia == null) windowSession.RecordFirstWindow(hwnd.ToInt64(), true, true, finalPid, finalThread);
        if (finalThread != thread || finalPid != pid)
            throw new InvalidOperationException("Native window identity changed during its snapshot");
        return result;
    }

    private static NativeWindow SnapshotTree(IntPtr hwnd) {
        NativeWindow root = Snapshot(hwnd);
        Dictionary<long, NativeWindow> nodes = new Dictionary<long, NativeWindow>();
        Dictionary<long, List<NativeWindow>> children = new Dictionary<long, List<NativeWindow>>();
        nodes.Add(root.hwnd, root);
        foreach (IntPtr child in Enumerate(hwnd, false)) {
            NativeWindow node = Snapshot(child);
            nodes.Add(node.hwnd, node);
        }
        foreach (NativeWindow node in nodes.Values) {
            children.Add(node.hwnd, new List<NativeWindow>());
        }
        foreach (NativeWindow node in nodes.Values) {
            if (node.hwnd == root.hwnd) continue;
            List<NativeWindow> siblings;
            if (!children.TryGetValue(node.parent, out siblings))
                throw new InvalidOperationException("Native child hierarchy changed during its snapshot");
            siblings.Add(node);
        }
        foreach (NativeWindow node in nodes.Values) node.children = children[node.hwnd].ToArray();
        return root;
    }

    private static NativeWindow[] Inventory(long borrowedDesktopHandle, int expectedPid) {
        IntPtr desktop = RequiredHandle(borrowedDesktopHandle, "borrowedDesktopHandle");
        if (expectedPid <= 0) throw new ArgumentOutOfRangeException("expectedPid");
        List<NativeWindow> result = new List<NativeWindow>();
        foreach (IntPtr hwnd in Enumerate(desktop, true)) {
            uint pid;
            CheckWindowAccess();
            uint thread = GetWindowThreadProcessId(hwnd, out pid);
            if (thread == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "Reading desktop candidate PID/thread failed");
            if (pid == (uint)expectedPid) result.Add(SnapshotTree(hwnd));
        }
        return result.ToArray();
    }

    private static NativeWindow ValidateOwner(long hwnd, int expectedPid, long expectedThread = 0) {
        if (expectedPid <= 0) throw new ArgumentOutOfRangeException("expectedPid");
        if (expectedThread < 0 || expectedThread > UInt32.MaxValue) throw new ArgumentOutOfRangeException("expectedThread");
        NativeWindow snapshot = Snapshot(RequiredHandle(hwnd, "hwnd"));
        if (snapshot.pid != expectedPid) throw new InvalidOperationException("The borrowed HWND belongs to a different process");
        if (expectedThread != 0 && snapshot.thread_id != (uint)expectedThread)
            throw new InvalidOperationException("The borrowed HWND belongs to a different thread");
        return snapshot;
    }

    private static UiaElement UiaSnapshot(AutomationElement element) {
        CheckWindowAccess();
        AutomationElement.AutomationElementInformation current = element.Current;
        long native = unchecked((uint)current.NativeWindowHandle);
        UiaElement snapshot = new UiaElement {
            hwnd = native, pid = current.ProcessId, name = current.Name,
            control_type = current.ControlType.ProgrammaticName, automation_id = current.AutomationId,
            access_key = current.AccessKey,
            enabled = current.IsEnabled, offscreen = current.IsOffscreen,
            native_window_handle = native, runtime_id = element.GetRuntimeId()
        };
        object pattern;
        snapshot.invoke_pattern_available = element.TryGetCurrentPattern(InvokePattern.Pattern, out pattern);
        snapshot.value_pattern_available = element.TryGetCurrentPattern(ValuePattern.Pattern, out pattern);
        if (snapshot.value_pattern_available) {
            ValuePattern.ValuePatternInformation information = ((ValuePattern)pattern).Current;
            snapshot.value_read_only = information.IsReadOnly;
            snapshot.value = information.Value;
        }
        AutomationElement label = current.LabeledBy;
        snapshot.labeled_by_available = label != null;
        if (label != null) {
            AutomationElement.AutomationElementInformation information = label.Current;
            snapshot.labeled_by = new UiaLabel {
                hwnd = unchecked((uint)information.NativeWindowHandle), name = information.Name,
                automation_id = information.AutomationId, control_type = information.ControlType.ProgrammaticName,
                runtime_id = label.GetRuntimeId()
            };
        }
        return snapshot;
    }

    private static NativeWindow[] SelectUiaTargets(NativeWindow root) {
        Dictionary<long, NativeWindow> nodes = new Dictionary<long, NativeWindow>();
        Stack<NativeWindow> pending = new Stack<NativeWindow>();
        pending.Push(root);
        while (pending.Count != 0) {
            NativeWindow node = pending.Pop();
            nodes.Add(node.hwnd, node);
            foreach (NativeWindow child in node.children) pending.Push(child);
        }
        List<NativeWindow> targets = new List<NativeWindow>();
        foreach (NativeWindow node in nodes.Values) {
            NativeWindow combo, host;
            bool filename = node.class_name == "Edit" && node.control_id == 1148 &&
                nodes.TryGetValue(node.parent, out combo) && combo.class_name == "ComboBox" && combo.control_id == 1148 &&
                nodes.TryGetValue(combo.parent, out host) && host.class_name == "ComboBoxEx32" && host.control_id == 1148 && host.parent == root.hwnd;
            bool button = node.class_name == "Button" &&
                (node.control_id == 1 || node.control_id == 2 || node.control_id == 6 || node.control_id == 7);
            if (button || (node.class_name == "Static" && node.parent == root.hwnd) || filename) targets.Add(node);
        }
        return targets.ToArray();
    }

    private static void Observe(UiaOperation operation, IntPtr hwnd, int expectedPid) {
        try {
            IntPtr desktop = operation.lease.DangerousGetHandle();
            if (SetThreadDesktop(desktop) == 0)
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Attaching the UIA worker to its owned desktop lease failed");
            windowSession = operation.session; windowDeadline = operation.deadline; windowUia = operation;
            operation.observation.worker_thread_id = GetCurrentThreadId();
            bool inactive;
            operation.observation.actual_desktop_name = VerifyPrivateDesktop(GetThreadDesktop(operation.observation.worker_thread_id),
                operation.observation.expected_desktop_name, out inactive);
            operation.observation.desktop_inactive = inactive;
            NativeWindow native = ValidateOwner(hwnd.ToInt64(), expectedPid, operation.expectedThread);
            RequireDesktopRoot(desktop, hwnd);
            lock (operation.gate) {
                if (operation.terminal) return;
                operation.observation.native_window = native;
            }
            CheckWindowAccess();
            AutomationElement root = AutomationElement.FromHandle(hwnd);
            UiaElement rootSnapshot = UiaSnapshot(root);
            lock (operation.gate) {
                if (operation.terminal) return;
                operation.observation.root = rootSnapshot;
            }
            if (rootSnapshot.pid != expectedPid || rootSnapshot.native_window_handle != hwnd.ToInt64())
                throw new InvalidOperationException("The UIA root identity differs from the borrowed native HWND/PID");
            List<UiaElement> descendants = new List<UiaElement>();
            CheckWindowAccess();
            NativeWindow tree = SnapshotTree(hwnd);
            lock (operation.gate) {
                if (operation.terminal) return;
                operation.observation.native_window = tree;
            }
            foreach (NativeWindow target in SelectUiaTargets(tree)) {
                NativeWindow before = ValidateOwner(target.hwnd, expectedPid, native.thread_id);
                if (before.parent != target.parent || before.control_id != target.control_id || before.class_name != target.class_name)
                    throw new InvalidOperationException("The selected native UIA role changed before observation");
                UiaElement item = UiaSnapshot(AutomationElement.FromHandle(new IntPtr(target.hwnd)));
                if (item.pid != expectedPid || item.native_window_handle != target.hwnd)
                    throw new InvalidOperationException("The selected UIA action identity differs from its concrete native HWND/PID");
                NativeWindow after = ValidateOwner(target.hwnd, expectedPid, native.thread_id);
                if (after.parent != target.parent || after.control_id != target.control_id || after.class_name != target.class_name)
                    throw new InvalidOperationException("The selected native UIA role changed during observation");
                descendants.Add(item);
                lock (operation.gate) {
                    if (operation.terminal) return;
                    operation.observation.descendants = descendants.ToArray();
                }
            }
            ValidateOwner(hwnd.ToInt64(), expectedPid, native.thread_id);
            lock (operation.gate) {
                if (operation.terminal) return;
                operation.observation.completed = true;
                operation.terminal = true;
            }
        } catch (Exception error) {
            RecordUiaFailure(operation, error);
        } finally { windowSession = null; windowUia = null; }
    }

    private static void PostButton(long buttonHwnd) {
        IntPtr hwnd = RequiredHandle(buttonHwnd, "buttonHwnd");
        RequireLive(hwnd);
        CheckWindowAccess();
        if (PostMessageW(hwnd, BM_CLICK, UIntPtr.Zero, IntPtr.Zero) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "Posting the single native button input failed");
    }

    private static uint Remaining(long deadline) {
        CheckWindowAccess();
        return checked((uint)TimeLeft(Math.Min(deadline, windowDeadline)));
    }

    private static void RequireMessage(IntPtr result, string operation) {
        if (result != IntPtr.Zero) return;
        int error = Marshal.GetLastWin32Error();
        if (error == 0) throw new TimeoutException(operation + " returned no result within its bounded wait");
        throw new Win32Exception(error, operation + " failed");
    }

    private static string SetFileName(long editHwnd, string text, long deadline) {
        IntPtr hwnd = RequiredHandle(editHwnd, "editHwnd");
        if (text == null) throw new ArgumentNullException("text");
        if (text.IndexOf('\0') >= 0) throw new ArgumentException("Filename input must not contain an embedded null", "text");
        RequireLive(hwnd);
        UIntPtr result;
        SetLastError(0);
        RequireMessage(SendText(hwnd, WM_SETTEXT, UIntPtr.Zero, text, SendFlags, Remaining(deadline), out result), "WM_SETTEXT");
        if (result == UIntPtr.Zero) throw new InvalidOperationException("The native filename edit rejected WM_SETTEXT");
        SetLastError(0);
        RequireMessage(SendValue(hwnd, WM_GETTEXTLENGTH, UIntPtr.Zero, IntPtr.Zero, SendFlags, Remaining(deadline), out result), "WM_GETTEXTLENGTH");
        int length = checked((int)result.ToUInt64());
        char[] buffer = new char[checked(length + 1)];
        SetLastError(0);
        RequireMessage(ReadText(hwnd, WM_GETTEXT, new UIntPtr((uint)buffer.Length), buffer, SendFlags, Remaining(deadline), out result), "WM_GETTEXT");
        int copied = checked((int)result.ToUInt64());
        if (copied >= buffer.Length) throw new InvalidOperationException("Native filename readback exceeded its buffer");
        string actual = new string(buffer, 0, copied);
        SetLastError(0);
        RequireMessage(SendValue(hwnd, WM_GETTEXTLENGTH, UIntPtr.Zero, IntPtr.Zero, SendFlags, Remaining(deadline), out result), "WM_GETTEXTLENGTH after readback");
        if (result.ToUInt64() != (ulong)copied) throw new InvalidOperationException("Native filename length changed or readback was truncated");
        RequireLive(hwnd);
        Remaining(deadline);
        return actual;
    }
}
'@
}
