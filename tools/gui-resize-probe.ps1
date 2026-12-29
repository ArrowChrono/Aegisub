#requires -Version 7.0

<#
.SYNOPSIS
Run one Aegisub probe on an inactive Windows desktop, using an empty artifact directory.
.DESCRIPTION
Resize keeps the original resize scenarios. Down, Click, Type and TimeDrag run
60 inputs by default. RepeatGridText keeps the dialogue text identical across
rows while preserving distinct line numbers and timestamps. Mixed exercises
bidirectional scripts, fallback, combining accents and truncation. Bands uses six
fixed blocks of ten invalidations. Pixels
and VideoPixels compare each grid surface against a forced full repaint.
MultiEdit checks a two-row edit, undo and redo against saved ASS data. Use
-MultiEditSelection for nonadjacent, folded or scrolled selections.
Metadata edits actor, effect and comment controls. Use -RowCount 10000 with
-MetadataActors Repeated or Distinct to compare rescans. Steps counts the stable
actor replacements in addition to fixed maximum-width transitions.
Use -VerifyGridSurface for pixel checks on other inputs, including undo and
redo after TimeDrag. Keep pixel checks separate from performance measurements.
Use -Mode Video -VerifyVideoZoom to check that a burst of wheel inputs restores
the attached canvas size without presenting successive layouts over a stale editor.
Use -VerifyPlaybackZoom to include the paused check, measure playback gaps and
verify that the editor moves between frames after previewing intermediate zoom levels.
Use -VerifyZoomSurface in a separate run to sample the zoom box, splitter and editor
while the attached video shrinks. Pixel reads affect timing.
.EXAMPLE
pwsh -File tools/gui-resize-probe.ps1 -Scenario Bands -Backend native -TextCase Ass -Artifacts build-dir/perf/region
python tools/summarize-grid-probe.py build-dir/perf/region --samples -o build-dir/perf/region/summary.json
#>
[CmdletBinding()]
param(
    [string] $Executable = 'build-dir/RelWithDebInfo/Aegisub.exe',
    [Parameter(Mandatory)] [string] $Artifacts,
    [ValidateSet('Empty', 'Video', 'Waveform', 'Spectrum')] [string] $Mode = 'Empty',
    [ValidateSet('Width', 'Height', 'Both')] [string] $Axis = 'Width',
    [ValidateSet('Short', 'Long', 'Ass', 'Mixed')] [string] $TextCase = 'Short',
    [ValidateRange(800, 2400)] [int] $BaseWidth = 1280,
    [ValidateRange(1, 10000)] [int] $RowCount = 100,
    [switch] $ScrollGridPage,
    [switch] $ShowOriginal,
    [switch] $PlainTextEditor,
    [ValidateRange(1, 600)] [int] $Steps = 120,
    [ValidateRange(10, 100)] [int] $IntervalMs = 20,
    [ValidateRange(15, 180)] [int] $TimeoutSeconds = 90,
    [switch] $DisableSceneCache,
    [switch] $WithoutTrace,
    [switch] $DisableSystemCompositing,
    [switch] $DisableCompositingAtCreation,
    [switch] $DetachedVideo,
    [switch] $Diagnostics,
    [switch] $CaptureSurface,
    [switch] $VerifyGridSurface,
    [switch] $VerifyLayoutTransition,
    [switch] $AssertContainerPaintPolicy,
    [switch] $AssertEditorPaintPolicy,
    [switch] $VerifyVideoRepaint,
    [switch] $VerifyVideoZoom,
    [switch] $VerifyPlaybackZoom,
    [switch] $VerifyZoomSurface,
    [switch] $AssertNoRedundantVideoRender,
    [ValidateSet('Resize', 'Down', 'Click', 'Type', 'MultiEdit', 'Metadata', 'TimeDrag', 'Bands', 'Pixels', 'VideoPixels')] [string] $Scenario = 'Resize',
    [ValidateSet('wx', 'native')] [string] $Backend = 'wx',
    [ValidateRange(650, 1800)] [int] $BaseHeight = 1000,
    [ValidateRange(0, 2)] [int] $HideOverrides = 1,
    [switch] $RepeatGridText,
    [ValidateSet('Repeated', 'Distinct')] [string] $MetadataActors = 'Repeated',
    [ValidateRange(1, 100)] [int] $ClickGap = 12,
    [ValidateSet('Adjacent', 'Separated', 'Folded', 'Scrolled')] [string] $MultiEditSelection = 'Adjacent',
    [string] $BuildConfig
)

$ErrorActionPreference = 'Stop'
$gridProbe = $Scenario -ne 'Resize'
if ($TextCase -eq 'Mixed' -and !$gridProbe) { throw 'Mixed requires a grid scenario.' }
if ($RepeatGridText -and !$gridProbe) { throw 'RepeatGridText requires a grid scenario.' }
if ($gridProbe) {
    . (Join-Path $PSScriptRoot 'gui-grid-scenarios.ps1')
    if ($WithoutTrace -or $PlainTextEditor -or $Mode -ne 'Empty' -or $DetachedVideo -or $ScrollGridPage -or $TextCase -eq 'Long') {
        throw 'Grid scenarios select their own media and require traced STC with Short, Ass or Mixed text.'
    }
    if ($AssertContainerPaintPolicy -or $AssertEditorPaintPolicy -or $VerifyLayoutTransition -or $VerifyVideoRepaint -or
        $AssertNoRedundantVideoRender -or $DisableSystemCompositing -or $CaptureSurface) {
        throw 'Resize-only checks require -Scenario Resize. For a grid comparison use -VerifyGridSurface.'
    }
    if (!$PSBoundParameters.ContainsKey('BaseWidth')) { $BaseWidth = 1500 }
    if (!$PSBoundParameters.ContainsKey('RowCount')) { $RowCount = 2000 }
    if (!$PSBoundParameters.ContainsKey('Steps')) { $Steps = 60 }
    if ($RowCount -lt 3) { throw 'Grid scenarios need at least three rows.' }
    if ($Scenario -eq 'Down' -and $RowCount -le $Steps) { throw 'Down requires more rows than steps.' }
    $foldFixture = $Scenario -eq 'Pixels' -or ($Scenario -eq 'MultiEdit' -and $MultiEditSelection -eq 'Folded')
    if ($Scenario -eq 'TimeDrag') { $Mode = 'Waveform' }
    if ($Scenario -eq 'VideoPixels') { $Mode = 'Video' }
    if ($Scenario -in @('Pixels', 'VideoPixels')) { $VerifyGridSurface = $true }
}
if ($AssertNoRedundantVideoRender -and ($Mode -ne 'Video' -or $WithoutTrace)) {
    throw 'The redundant-render assertion requires Video mode with tracing.'
}
if ($DetachedVideo -and ($Mode -ne 'Video' -or $AssertNoRedundantVideoRender -or $WithoutTrace)) {
    throw 'DetachedVideo requires traced Video mode without the unchanged-canvas assertion.'
}
if ($AssertContainerPaintPolicy -and ($DetachedVideo -or $DisableCompositingAtCreation -or $DisableSystemCompositing)) {
    throw 'The container-policy assertion requires the main window without compositing ablations.'
}
if ($VerifyVideoRepaint -and ($Mode -ne 'Video' -or $WithoutTrace)) {
    throw 'The repaint verification requires Video mode with tracing.'
}
if ($VerifyPlaybackZoom -or $VerifyZoomSurface) { $VerifyVideoZoom = $true }
if ($VerifyVideoZoom -and ($Mode -ne 'Video' -or $DetachedVideo -or $WithoutTrace -or $PlainTextEditor -or $gridProbe)) {
    throw 'Video zoom verification requires traced, attached Video mode with STC and the Resize scenario.'
}
if ($VerifyGridSurface -and $DetachedVideo) { throw 'Grid surface verification requires the main window.' }
if ($VerifyLayoutTransition -and (!$Diagnostics -or $DetachedVideo)) { throw 'Layout transition verification requires main-window diagnostics.' }
$repo = (Get-Location).Path
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$outputPath = [IO.Path]::GetFullPath($Artifacts, $repo)
if (Test-Path -LiteralPath $outputPath) {
    if (Get-ChildItem -LiteralPath $outputPath -Force | Select-Object -First 1) {
        throw 'Artifacts must be empty; use a new directory for each run.'
    }
}
$profile = Join-Path $outputPath 'profile'
$hostOutput = Join-Path $outputPath 'host'
New-Item -ItemType Directory -Path (Join-Path $profile 'user'), $hostOutput -Force | Out-Null

# The test desktop is never switched to the input desktop. All window operations
# target the process created here; no global input or focus APIs are used.
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;
using Microsoft.Win32.SafeHandles;

public sealed class ResizeProbeDesktop : IDisposable {
    sealed class DesktopHandle : SafeHandleZeroOrMinusOneIsInvalid {
        public DesktopHandle() : base(true) { }
        protected override bool ReleaseHandle() { return CloseDesktop(handle) != 0; }
    }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct StartupInfo {
        public uint Size;
        public string Reserved, Desktop, Title;
        public uint X, Y, Width, Height, CharsX, CharsY, Fill, Flags;
        public ushort ShowWindow, ReservedSize;
        public IntPtr ReservedData, Input, Output, Error;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct ProcessInfo { public IntPtr Process, Thread; public uint ProcessId, ThreadId; }
    [StructLayout(LayoutKind.Sequential)]
    public struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)]
    public struct ScrollInfo {
        public uint Size, Mask;
        public int Min, Max;
        public uint Page;
        public int Position, TrackPosition;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct BitmapInfo {
        public uint Size;
        public int Width, Height;
        public ushort Planes, BitCount;
        public uint Compression, SizeImage;
        public int XPelsPerMeter, YPelsPerMeter;
        public uint ClrUsed, ClrImportant;
    }
    public sealed class WindowInfo {
        public long Handle { get; set; }
        public string Class { get; set; }
        public string Text { get; set; }
        public long Style { get; set; }
        public long ExtendedStyle { get; set; }
        public long ClassStyle { get; set; }
        public Rect Bounds { get; set; }
        public long Parent { get; set; }
        public bool Visible { get; set; }
        public Rect PendingPaint { get; set; }
    }
    [UnmanagedFunctionPointer(CallingConvention.Winapi)]
    delegate int EnumWindowProc(IntPtr window, IntPtr argument);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    static extern DesktopHandle CreateDesktopW(string name, IntPtr device, IntPtr mode, uint flags, uint access, IntPtr security);
    [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)] static extern int SetThreadDesktop(DesktopHandle desktop);
    [DllImport("user32.dll", ExactSpelling = true)] static extern int CloseDesktop(IntPtr desktop);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, ExactSpelling = true, SetLastError = true)]
    static extern int CreateProcessW(string application, [In, Out] char[] commandLine, IntPtr processSecurity, IntPtr threadSecurity,
        int inheritHandles, uint flags, IntPtr environment, string directory, ref StartupInfo startup, out ProcessInfo process);
    [DllImport("kernel32.dll", ExactSpelling = true)] static extern uint WaitForSingleObject(SafeWaitHandle handle, uint milliseconds);
    [DllImport("kernel32.dll", ExactSpelling = true, SetLastError = true)] static extern int GetExitCodeProcess(SafeWaitHandle process, out uint exitCode);
    [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)]
    static extern int EnumDesktopWindows(DesktopHandle desktop, EnumWindowProc callback, IntPtr argument);
    [DllImport("user32.dll", ExactSpelling = true)] static extern int EnumChildWindows(IntPtr window, EnumWindowProc callback, IntPtr argument);
    [DllImport("user32.dll", ExactSpelling = true)] static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);
    [DllImport("user32.dll", ExactSpelling = true)] static extern int IsWindowVisible(IntPtr window);
    [DllImport("user32.dll", ExactSpelling = true)] static extern int GetWindowRect(IntPtr window, out Rect rect);
    [DllImport("user32.dll", ExactSpelling = true)] static extern int GetClientRect(IntPtr window, out Rect rect);
    [DllImport("user32.dll", ExactSpelling = true)] static extern IntPtr GetParent(IntPtr window);
    [DllImport("user32.dll", ExactSpelling = true)] static extern int GetUpdateRect(IntPtr window, out Rect rect, int erase);
    [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)] static extern int GetScrollInfo(IntPtr window, int bar, ref ScrollInfo info);
    [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)] static extern int InvalidateRect(IntPtr window, IntPtr rect, int erase);
    [DllImport("user32.dll", ExactSpelling = true)] static extern IntPtr GetDC(IntPtr window);
    [DllImport("user32.dll", ExactSpelling = true)] static extern IntPtr GetDCEx(IntPtr window, IntPtr region, uint flags);
    [DllImport("gdi32.dll", ExactSpelling = true)] static extern int GetPixel(IntPtr dc, int x, int y);
    [DllImport("user32.dll", ExactSpelling = true)] static extern int ReleaseDC(IntPtr window, IntPtr dc);
    [DllImport("user32.dll", ExactSpelling = true)] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll", ExactSpelling = true)] public static extern uint GetDpiForWindow(IntPtr window);
    [DllImport("user32.dll", ExactSpelling = true)] static extern uint MapVirtualKeyW(uint code, uint type);
    [DllImport("kernel32.dll", ExactSpelling = true)] static extern uint GetCurrentThreadId();
    [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)] static extern int AttachThreadInput(uint from, uint to, int attach);
    [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)] static extern int GetKeyboardState([Out] byte[] state);
    [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)] static extern int SetKeyboardState(byte[] state);
    [DllImport("user32.dll", ExactSpelling = true)] static extern IntPtr GetMenu(IntPtr window);
    [DllImport("user32.dll", ExactSpelling = true)] static extern IntPtr GetSubMenu(IntPtr menu, int position);
    [DllImport("user32.dll", ExactSpelling = true)] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll", ExactSpelling = true)] static extern uint GetMenuItemID(IntPtr menu, int position);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)] static extern int GetMenuStringW(IntPtr menu, uint item, [Out] char[] text, int count, uint flags);
    [DllImport("user32.dll", ExactSpelling = true)] static extern int InvalidateRgn(IntPtr window, IntPtr region, int erase);
    [DllImport("gdi32.dll", ExactSpelling = true)] static extern IntPtr CreateRectRgn(int left, int top, int right, int bottom);
    [DllImport("gdi32.dll", ExactSpelling = true)] static extern int CombineRgn(IntPtr result, IntPtr first, IntPtr second, int mode);
    [DllImport("gdi32.dll", ExactSpelling = true)] static extern IntPtr CreateCompatibleDC(IntPtr dc);
    [DllImport("gdi32.dll", ExactSpelling = true)] static extern int DeleteDC(IntPtr dc);
    [DllImport("gdi32.dll", ExactSpelling = true)] static extern int DeleteObject(IntPtr value);
    [DllImport("gdi32.dll", ExactSpelling = true)] static extern int GdiFlush();
    [DllImport("gdi32.dll", ExactSpelling = true)] static extern IntPtr SelectObject(IntPtr dc, IntPtr value);
    [DllImport("gdi32.dll", ExactSpelling = true)] static extern IntPtr CreateDIBSection(IntPtr dc, ref BitmapInfo info, uint usage, out IntPtr bits, IntPtr section, uint offset);
    [DllImport("gdi32.dll", ExactSpelling = true)] static extern int BitBlt(IntPtr destination, int x, int y, int width, int height, IntPtr source, int sourceX, int sourceY, uint operation);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)] static extern int GetClassNameW(IntPtr window, [Out] char[] name, int count);
    [DllImport("user32.dll", CharSet = CharSet.Unicode, ExactSpelling = true)] static extern int GetWindowTextW(IntPtr window, [Out] char[] text, int count);
    [DllImport("user32.dll", ExactSpelling = true)] static extern IntPtr GetWindowLongPtrW(IntPtr window, int index);
    [DllImport("user32.dll", ExactSpelling = true)] static extern UIntPtr GetClassLongPtrW(IntPtr window, int index);
    [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)] static extern IntPtr SetWindowLongPtrW(IntPtr window, int index, IntPtr value);
    [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)] static extern int SetWindowPos(IntPtr window, IntPtr after, int x, int y, int width, int height, uint flags);
    [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)] static extern int PostMessageW(IntPtr window, uint message, UIntPtr wparam, IntPtr lparam);
    [DllImport("user32.dll", ExactSpelling = true, SetLastError = true)] static extern IntPtr SendMessageTimeoutW(IntPtr window, uint message, UIntPtr wparam, IntPtr lparam, uint flags, uint timeout, out UIntPtr result);

    [DllImport("user32.dll", EntryPoint = "SendMessageTimeoutW", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr SendMessageTimeoutW(IntPtr window, uint message, UIntPtr capacity, System.Text.StringBuilder text, uint flags, uint timeout, out UIntPtr result);

    readonly DesktopHandle desktop;
    readonly SafeWaitHandle processHandle;
    public Process Process { get; private set; }
    public IntPtr MainWindow { get; private set; }
    IntPtr resizeWindow;
    public ResizeProbeDesktop(string application, string[] arguments, string directory) {
        string name = "AegisubResizeProbe_" + Guid.NewGuid().ToString("N");
        desktop = CreateDesktopW(name, IntPtr.Zero, IntPtr.Zero, 0, 0x00ff, IntPtr.Zero);
        if (desktop.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error(), "CreateDesktop failed");
        try {
            var command = new List<string> { Quote(application) };
            foreach (string argument in arguments) command.Add(Quote(argument));
            var startup = new StartupInfo { Size = (uint)Marshal.SizeOf<StartupInfo>(), Desktop = name, Flags = 1, ShowWindow = 4 };
            ProcessInfo info;
            if (CreateProcessW(application, (string.Join(" ", command) + "\0").ToCharArray(), IntPtr.Zero, IntPtr.Zero,
                    0, 0, IntPtr.Zero, directory, ref startup, out info) == 0)
                throw new Win32Exception(Marshal.GetLastWin32Error(), "CreateProcess failed");
            processHandle = new SafeWaitHandle(info.Process, true);
            using (var threadHandle = new SafeWaitHandle(info.Thread, true))
                Process = Process.GetProcessById((int)info.ProcessId);
        } catch { if (processHandle != null) processHandle.Dispose(); desktop.Dispose(); throw; }
    }
    static string Quote(string value) {
        var quoted = new System.Text.StringBuilder("\"");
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
    public bool FindMainWindow() {
        IntPtr found = IntPtr.Zero;
        long largest = 0;
        EnumWindowProc callback = (window, argument) => {
            uint processId;
            GetWindowThreadProcessId(window, out processId);
            Rect bounds;
            if (processId == Process.Id && IsWindowVisible(window) != 0 && GetWindowRect(window, out bounds) != 0) {
                long area = (long)(bounds.Right - bounds.Left) * (bounds.Bottom - bounds.Top);
                if (area > largest) { found = window; largest = area; }
            }
            return 1;
        };
        if (EnumDesktopWindows(desktop, callback, IntPtr.Zero) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "EnumDesktopWindows failed");
        GC.KeepAlive(callback);
        MainWindow = found;
        resizeWindow = found;
        return found != IntPtr.Zero;
    }
    public void SelectDetachedVideo() {
        IntPtr found = IntPtr.Zero;
        EnumWindowProc callback = (window, argument) => {
            uint processId;
            GetWindowThreadProcessId(window, out processId);
            var text = new char[256];
            if (processId == Process.Id && IsWindowVisible(window) != 0
                && new string(text, 0, GetWindowTextW(window, text, text.Length)).Contains("fixture.y4m", StringComparison.Ordinal))
                found = window;
            return 1;
        };
        EnumDesktopWindows(desktop, callback, IntPtr.Zero);
        GC.KeepAlive(callback);
        if (found == IntPtr.Zero) throw new InvalidOperationException("Detached video window was not created");
        resizeWindow = found;
    }
    public WindowInfo[] Windows() {
        var windows = new List<WindowInfo>();
        EnumWindowProc callback = (window, argument) => {
            var className = new char[256];
            var text = new char[256];
            Rect bounds;
            Rect pendingPaint;
            GetWindowRect(window, out bounds);
            GetUpdateRect(window, out pendingPaint, 0);
            windows.Add(new WindowInfo {
                Handle = window.ToInt64(), Class = new string(className, 0, GetClassNameW(window, className, className.Length)),
                Text = new string(text, 0, GetWindowTextW(window, text, text.Length)), Bounds = bounds,
                Style = GetWindowLongPtrW(window, -16).ToInt64(), ExtendedStyle = GetWindowLongPtrW(window, -20).ToInt64(),
                ClassStyle = (long)GetClassLongPtrW(window, -26).ToUInt64(),
                Parent = GetParent(window).ToInt64(), Visible = IsWindowVisible(window) != 0, PendingPaint = pendingPaint
            });
            return 1;
        };
        callback(resizeWindow, IntPtr.Zero);
        EnumChildWindows(resizeWindow, callback, IntPtr.Zero);
        GC.KeepAlive(callback);
        return windows.ToArray();
    }
    public int Capture(string path) {
        return CaptureWindow(path, resizeWindow);
    }
    int CaptureWindow(string path, IntPtr window) {
        int colors = 0;
        OnDesktop(() => colors = CaptureOnDesktop(path, window));
        return colors;
    }
    void OnDesktop(Action action, int timeoutSeconds = 5) {
        Exception failure = null;
        var worker = new Thread(() => {
            try {
                if (SetThreadDesktop(desktop) == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "SetThreadDesktop failed");
                // The worker does not inherit the caller's DPI context. Both
                // captures and mouse messages must use physical client pixels.
                var previousDpi = SetThreadDpiAwarenessContext(new IntPtr(-4));
                if (previousDpi == IntPtr.Zero) throw new InvalidOperationException("Cannot set private desktop DPI awareness");
                try { action(); }
                finally { SetThreadDpiAwarenessContext(previousDpi); }
            } catch (Exception error) { failure = error; }
        }) { IsBackground = true };
        worker.Start();
        if (!worker.Join(TimeSpan.FromSeconds(timeoutSeconds)))
            throw new TimeoutException($"Private desktop operation exceeded {timeoutSeconds} seconds");
        if (failure != null) throw new InvalidOperationException(failure.Message, failure);
    }
    int CaptureOnDesktop(string path, IntPtr window) {
        // Copy only this private-desktop window's existing surface. Printing a
        // window would repaint it and could conceal the stale pixels under test.
        IntPtr source = IntPtr.Zero, destination = IntPtr.Zero, bitmap = IntPtr.Zero, previousBitmap = IntPtr.Zero;
        try {
            Rect bounds;
            if (GetClientRect(window, out bounds) == 0) throw new InvalidOperationException("GetClientRect failed");
            int width = bounds.Right, height = bounds.Bottom;
            int bytes = checked(width * height * 4);
            if (width <= 0 || height <= 0 || bytes > 128 * 1024 * 1024) throw new InvalidOperationException("Invalid capture dimensions");
            source = GetDC(window);
            if (source == IntPtr.Zero) throw new InvalidOperationException("GetDC failed");
            destination = CreateCompatibleDC(source);
            if (destination == IntPtr.Zero) throw new InvalidOperationException("CreateCompatibleDC failed");
            var info = new BitmapInfo { Size = (uint)Marshal.SizeOf<BitmapInfo>(), Width = width, Height = -height, Planes = 1, BitCount = 32 };
            IntPtr pixels;
            bitmap = CreateDIBSection(source, ref info, 0, out pixels, IntPtr.Zero, 0);
            if (bitmap == IntPtr.Zero) throw new InvalidOperationException("CreateDIBSection failed");
            previousBitmap = SelectObject(destination, bitmap);
            if (previousBitmap == IntPtr.Zero || previousBitmap == new IntPtr(-1)) throw new InvalidOperationException("SelectObject failed");
            var data = new byte[bytes];
            // A known sentinel distinguishes unavailable pixels from real black.
            for (int i = 0; i < bytes; i += 4) { data[i] = 255; data[i + 2] = 255; }
            Marshal.Copy(data, 0, pixels, bytes);
            if (BitBlt(destination, 0, 0, width, height, source, 0, 0, 0x00cc0020) == 0)
                throw new InvalidOperationException("BitBlt could not read the inactive desktop surface");
            if (GdiFlush() == 0) throw new InvalidOperationException("GdiFlush failed before reading the capture bitmap");
            Marshal.Copy(pixels, data, 0, bytes);
            var colors = new HashSet<int>();
            for (int i = 0; i < bytes; i += 4) colors.Add(data[i] | data[i + 1] << 8 | data[i + 2] << 16);
            using (var output = new BinaryWriter(File.Create(path))) {
                output.Write((ushort)0x4d42); output.Write(54 + bytes); output.Write(0); output.Write(54);
                output.Write(40); output.Write(width); output.Write(-height); output.Write((ushort)1); output.Write((ushort)32);
                output.Write(0); output.Write(bytes); output.Write(0); output.Write(0); output.Write(0); output.Write(0);
                output.Write(data);
            }
            return colors.Count;
        } finally {
            if (previousBitmap != IntPtr.Zero && previousBitmap != new IntPtr(-1)) SelectObject(destination, previousBitmap);
            if (bitmap != IntPtr.Zero) DeleteObject(bitmap);
            if (destination != IntPtr.Zero) DeleteDC(destination);
            if (source != IntPtr.Zero) ReleaseDC(window, source);
        }
    }
    static WindowInfo FindGrid(WindowInfo[] windows) {
        var splitter = Array.Find(windows, window => window.Text == "splitter" && window.Visible);
        var editor = Array.Find(windows, window => window.Text == "SubsEditBox");
        if (splitter == null || editor == null) return null;
        var grids = Array.FindAll(windows, window => window.Parent == splitter.Handle && window.Handle != editor.Parent && window.Visible);
        return grids.Length == 1 ? grids[0] : null;
    }
    public long GridWindow() {
        return FindGrid(Windows())?.Handle ?? throw new InvalidOperationException("Expected exactly one subtitle grid");
    }
    public int CaptureGrid(string path) { return CaptureWindow(path, new IntPtr(GridWindow())); }
    public Rect Client(long window) {
        if (GetClientRect(new IntPtr(window), out var bounds) == 0) throw new InvalidOperationException("GetClientRect failed");
        return bounds;
    }
    public ScrollInfo Scroll(long scrollbar) {
        var info = new ScrollInfo { Size = (uint)Marshal.SizeOf<ScrollInfo>(), Mask = 7 };
        if (GetScrollInfo(new IntPtr(scrollbar), 2, ref info) == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "GetScrollInfo failed");
        return info;
    }
    // Timestamp the native dispatch itself, excluding PowerShell binding,
    // region construction and the readiness check between measurements.
    public long InputStart { get; private set; }
    public long InputEnd { get; private set; }
    public void BeginInput() { InputStart = InputEnd = 0; }
    void MarkInput() { if (InputStart == 0) InputStart = ClockNs(); }
    // Use a single update region, so the UI thread cannot paint between bands.
    public void InvalidateBands(long grid, int width, int[] intervals) {
        IntPtr region = CreateRectRgn(0, 0, 0, 0);
        if (region == IntPtr.Zero) throw new InvalidOperationException("CreateRectRgn failed");
        try {
            for (int i = 0; i < intervals.Length; i += 2) {
                var part = CreateRectRgn(0, intervals[i], width, intervals[i+1]);
                if (part == IntPtr.Zero) throw new InvalidOperationException("CreateRectRgn failed");
                try {
                    if (CombineRgn(region, region, part, 2) == 0) throw new InvalidOperationException("CombineRgn failed");
                } finally { DeleteObject(part); }
            }
            MarkInput();
            if (InvalidateRgn(new IntPtr(grid), region, 0) == 0) throw new InvalidOperationException("InvalidateRgn failed");
            InputEnd = ClockNs();
        } finally { DeleteObject(region); }
    }
    // SetWindowPos is asynchronous. Startup can still be painting the original
    // size, so use the scenario deadline even for the first UI round trip.
    public WindowInfo[] WaitForGridStartup(int width, int height, Stopwatch watch, int timeoutSeconds) {
        long deadline = timeoutSeconds * 1000L;
        int quiet = 0;
        while (true) {
            if (Process.HasExited) throw new InvalidOperationException("Aegisub exited during grid startup");
            if (GetWindowRect(MainWindow, out var bounds) == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "GetWindowRect failed");
            long remaining = deadline - watch.ElapsedMilliseconds;
            if (remaining <= 0)
                throw new TimeoutException($"Grid startup timed out after {watch.ElapsedMilliseconds} ms: expected {width}x{height}, actual {bounds.Right-bounds.Left}x{bounds.Bottom-bounds.Top}, quiet checks {quiet}/2");
            if (bounds.Right - bounds.Left == width && bounds.Bottom - bounds.Top == height &&
                SendMessageTimeoutW(MainWindow, 0, UIntPtr.Zero, IntPtr.Zero, 0x22, (uint)remaining, out _) != IntPtr.Zero) {
                var windows = Windows();
                var current = windows[0].Bounds;
                var grid = FindGrid(windows);
                var box = Array.Find(windows, w => w.Visible && w.Text == "SubsEditBox");
                var editor = Array.Find(windows, w => w.Visible && w.Text == "stcwindow" && w.Parent == box?.Handle);
                bool ready = current.Right - current.Left == width && current.Bottom - current.Top == height &&
                    grid != null && editor != null && grid.PendingPaint.Right == 0 && editor.PendingPaint.Right == 0;
                quiet = ready ? quiet + 1 : 0;
                if (quiet == 2 && watch.ElapsedMilliseconds < deadline) return windows;
            } else quiet = 0;
            long delay = Math.Min(quiet == 0 ? 50 : 5, deadline - watch.ElapsedMilliseconds);
            if (delay > 0) Thread.Sleep((int)delay);
        }
    }
    public void WaitForPaint(long grid, long editor, int interval) {
        var watch = Stopwatch.StartNew();
        int quiet = 0;
        while (quiet < 2) {
            Thread.Sleep(quiet == 0 ? interval : 5);
            Ping();
            quiet = GetUpdateRect(new IntPtr(grid), out _, 0) == 0 && GetUpdateRect(new IntPtr(editor), out _, 0) == 0 ? quiet + 1 : 0;
            if (watch.ElapsedMilliseconds > 5000) throw new TimeoutException("Grid/editor paint did not settle");
        }
    }
    // Deliver only to windows enumerated under this private host. Do not
    // inject global input, activate the desktop or replace the editor's text.
    void Send(long window, uint message, uint data, int param) {
        MarkInput();
        if (SendMessageTimeoutW(new IntPtr(window), message, new UIntPtr(data), new IntPtr(param), 0x22, 5000, out _) == IntPtr.Zero)
            throw new TimeoutException($"Window message 0x{message:x} failed ({Marshal.GetLastWin32Error()})");
        InputEnd = ClockNs();
    }
    public void SelectAll(long edit) { Send(edit, 0x00B1, 0, -1); } // EM_SETSEL
    public void PressButton(long button) { Send(button, 0x00F5, 0, 0); } // BM_CLICK
    public void Key(long window, uint key) {
        // wx translates queued key messages before dispatch. A sent WM_CHAR
        // would bypass that path and cannot test normal text entry.
        uint data = 1 | MapVirtualKeyW(key, 0) << 16;
        if (key >= 0x21 && key <= 0x28) data |= 1 << 24;
        MarkInput();
        if (PostMessageW(new IntPtr(window), 0x100, new UIntPtr(key), new IntPtr(data)) == 0 ||
            PostMessageW(new IntPtr(window), 0x101, new UIntPtr(key), new IntPtr(data | 0xc0000000)) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "Key delivery failed");
        InputEnd = ClockNs();
    }
    public void Mouse(long window, uint message, int x, int y, uint flags) {
        var size = Client(window);
        if (x < 0 || x >= size.Right || y < 0 || y >= size.Bottom) throw new ArgumentOutOfRangeException("Mouse outside client");
        Send(window, message, flags, x | y << 16);
    }
    public void Click(long window, int x, int y, uint modifiers) {
        Mouse(window, 0x201, x, y, 1 | modifiers);
        Mouse(window, 0x202, x, y, modifiers);
    }
    public string EditText(long edit) {
        // GetWindowTextW cannot read the edit of a combo in another process.
        var text = new System.Text.StringBuilder(64);
        if (SendMessageTimeoutW(new IntPtr(edit), 0x000D, (UIntPtr)text.Capacity, text, 0x22, 1000, out var length) == IntPtr.Zero)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "WM_GETTEXT failed");
        if (length.ToUInt64() >= (ulong)text.Capacity - 1) throw new InvalidOperationException("Truncated combo edit");
        return text.ToString();
    }
    public string ComboKeyAndWait(long edit, uint key, long grid, long editor, int interval) {
        string actual = null;
        // wx translates the queued key later. Keep modifiers released through
        // readback so a held Ctrl cannot turn the first A into Select All.
        WithPrivateKeyboard(edit, keys => Array.Clear(keys, 0, keys.Length), () => {
            Key(edit, key);
            WaitForPaint(grid, editor, interval);
            actual = EditText(edit);
        });
        return actual;
    }
    public void AltClick(long grid, int x, int y) {
        // WM_LBUTTONDOWN carries Ctrl and Shift, but wx reads Alt from its thread's keyboard state.
        WithPrivateKeyboard(grid, keys => keys[0x12] = keys[0xa4] = 0x80, () => Click(grid, x, y, 0));
    }
    void WithPrivateKeyboard(long window, Action<byte[]> prepare, Action input) {
        // Leave time to restore and detach after two 5 s mouse sends or a
        // 5 s paint wait with a final 2 s ping and a 1 s edit readback.
        const int keyboardTimeoutSeconds = 12;
        OnDesktop(() => {
            uint target = GetWindowThreadProcessId(new IntPtr(window), out var owner);
            if (target == 0 || owner != Process.Id) throw new InvalidOperationException("Private window owner changed");
            uint current = GetCurrentThreadId();
            if (AttachThreadInput(current, target, 1) == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "Private input attach failed");
            try {
                var state = new byte[256];
                if (GetKeyboardState(state) == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "Read keyboard state failed");
                var keys = (byte[])state.Clone();
                prepare(keys);
                if (SetKeyboardState(keys) == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "Set keyboard state failed");
                try { input(); }
                finally {
                    if (SetKeyboardState(state) == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "Restore keyboard state failed");
                }
            } finally {
                if (AttachThreadInput(current, target, 0) == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "Private input detach failed");
            }
        }, keyboardTimeoutSeconds);
    }
    public void MenuCommand(string command) {
        var bar = GetMenu(MainWindow);
        for (int i = 0; i < GetMenuItemCount(bar); ++i) {
            var menu = GetSubMenu(bar, i);
            for (int item = 0; item < GetMenuItemCount(menu); ++item) {
                var text = new char[256];
                var label = new string(text, 0, GetMenuStringW(menu, (uint)item, text, text.Length, 0x400)).Split('\t')[0].Replace("&", "");
                if (label != command && !((command == "Undo" || command == "Redo") &&
                    (label.StartsWith(command + " ") || label == "Nothing to " + command.ToLowerInvariant()))) continue;
                var id = GetMenuItemID(menu, item);
                if (id == uint.MaxValue) throw new InvalidOperationException("No command ID for " + command);
                Send(MainWindow.ToInt64(), 0x111, id, 0);
                return;
            }
        }
        throw new InvalidOperationException("Menu command not found: " + command);
    }
    public int ScrollGridPageDown() {
        long grid = GridWindow();
        var scrollbars = Array.FindAll(Windows(), window => window.Parent == grid && window.Class == "ScrollBar");
        if (scrollbars.Length != 1) throw new InvalidOperationException("Expected the grid scrollbar");
        var scrollbar = new IntPtr(scrollbars[0].Handle);
        var info = new ScrollInfo { Size = (uint)Marshal.SizeOf<ScrollInfo>(), Mask = 4 };
        if (GetScrollInfo(scrollbar, 2, ref info) == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "GetScrollInfo failed");
        int before = info.Position;
        UIntPtr result;
        MarkInput();
        if (SendMessageTimeoutW(new IntPtr(grid), 0x115, new UIntPtr(3), scrollbar, 0x22, 2000, out result) == IntPtr.Zero)
            throw new TimeoutException("Grid page scroll exceeded two seconds");
        InputEnd = ClockNs();
        if (GetScrollInfo(scrollbar, 2, ref info) == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "GetScrollInfo failed");
        if (info.Position <= before) throw new InvalidOperationException("The grid did not scroll down");
        return info.Position;
    }
    public void InvalidateGrid() {
        if (InvalidateRect(new IntPtr(GridWindow()), IntPtr.Zero, 0) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "Grid invalidation failed");
    }
    public static int CompareSurfaces(string firstPath, string secondPath, string diffPath = null) {
        // These are the fixed 32-bit BMP files emitted by CaptureOnDesktop.
        var first = File.ReadAllBytes(firstPath);
        var second = File.ReadAllBytes(secondPath);
        if (first.Length != second.Length || first.Length < 54) throw new InvalidOperationException("Surface dimensions changed");
        for (int i = 0; i < 54; ++i)
            if (first[i] != second[i]) throw new InvalidOperationException("Surface formats changed");
        int different = 0;
        for (int i = 54; i < first.Length; i += 4) {
            bool changed = first[i] != second[i] || first[i + 1] != second[i + 1] || first[i + 2] != second[i + 2];
            if (changed) ++different;
            if (diffPath != null) first[i] = first[i + 1] = first[i + 2] = changed ? (byte)255 : (byte)0;
        }
        if (different > 0 && diffPath != null) File.WriteAllBytes(diffPath, first);
        return different;
    }
    public void Resize(int width, int height) {
        // ASYNCWINDOWPOS avoids an unbounded cross-thread SendMessage wait.
        if (SetWindowPos(resizeWindow, IntPtr.Zero, 40, 40, width, height, 0x4054) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "SetWindowPos failed");
    }
    public int DisableSystemCompositing() {
        int changed = 0;
        foreach (var window in Windows()) {
            if ((window.ExtendedStyle & 0x02000000) == 0) continue;
            if (SetWindowLongPtrW(new IntPtr(window.Handle), -20, new IntPtr(window.ExtendedStyle & ~0x02000000L)) == IntPtr.Zero)
                throw new Win32Exception(Marshal.GetLastWin32Error(), "SetWindowLongPtr failed");
            ++changed;
        }
        return changed;
    }
    public double Ping() {
        var watch = Stopwatch.StartNew();
        UIntPtr result;
        if (SendMessageTimeoutW(MainWindow, 0, UIntPtr.Zero, IntPtr.Zero, 0x22, 2000, out result) == IntPtr.Zero)
            throw new TimeoutException("UI did not respond within two seconds");
        return watch.Elapsed.TotalMilliseconds;
    }
    public void PlayVideo(long canvas) {
        var parent = GetParent(new IntPtr(canvas));
        var bar = Array.Find(Windows(), w => w.Visible && w.Parent == parent.ToInt64() && w.Class == "ToolbarWindow32" &&
            w.Bounds.Right - w.Bounds.Left > w.Bounds.Bottom - w.Bounds.Top);
        // The first video toolbar command is Play, as in video-presentation-probe.ps1.
        if (bar == null) throw new InvalidOperationException("Video toolbar not found");
        if (PostMessageW(parent, 0x111, new UIntPtr(5000), new IntPtr(bar.Handle)) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "Playback command failed");
    }
    static void PostZoom(IntPtr window, int[] steps, int gapMs) {
        if (GetWindowRect(window, out var bounds) == 0) throw new Win32Exception(Marshal.GetLastWin32Error(), "GetWindowRect failed");
        // WM_MOUSEWHEEL uses screen coordinates. Queue all inputs before waiting for paint.
        var point = new IntPtr((bounds.Left + 100) | ((bounds.Top + 80) << 16));
        for (int i = 0; i < steps.Length; ++i) {
            if (i > 0 && gapMs > 0) Thread.Sleep(gapMs);
            var delta = new UIntPtr(unchecked((uint)(steps[i] * 120 << 16)));
            if (PostMessageW(window, 0x020A, delta, point) == 0)
                throw new Win32Exception(Marshal.GetLastWin32Error(), "WM_MOUSEWHEEL failed");
        }
    }
    public void ZoomAndWait(long canvas, long grid, long editor, int[] steps, int width, int height, int gapMs = 0) {
        var window = new IntPtr(canvas);
        PostZoom(window, steps, gapMs);
        var timer = Stopwatch.StartNew();
        while (true) {
            WaitForPaint(grid, editor, 15);
            var size = Client(canvas);
            if (size.Right == width && size.Bottom == height && GetUpdateRect(window, out _, 0) == 0) return;
            if (timer.ElapsedMilliseconds > 5000)
                throw new TimeoutException($"Expected zoom to {width}x{height}, got {size.Right}x{size.Bottom}");
        }
    }
    // Sample the private host's existing pixels, including child windows.
    // Printing controls would paint over precisely the artifacts under test.
    public int CheckZoomSurface(long canvas, long editor, long grid, int width, int height) {
        int samples = 0;
        OnDesktop(() => {
            var windows = Windows();
            var parent = GetParent(new IntPtr(canvas)).ToInt64();
            var combo = Array.Find(windows, w => w.Parent == parent && w.Class == "ComboBox" && w.Visible);
            var table = Array.Find(windows, w => w.Handle == grid);
            var text = Array.Find(windows, w => w.Handle == editor);
            if (combo == null || table == null || text == null) throw new InvalidOperationException("Missing zoom controls");
            var origin = windows[0].Bounds;
            int[] ReadSurface(int dx, int dy) {
                var dc = GetDCEx(MainWindow, IntPtr.Zero, 3); // DCX_WINDOW | DCX_CACHE, without child clipping
                if (dc == IntPtr.Zero) throw new InvalidOperationException("Cannot read the private window surface");
                try {
                    int Read(int x, int y) {
                        int pixel = GetPixel(dc, x - origin.Left, y - origin.Top);
                        if (pixel == -1) throw new InvalidOperationException($"Unavailable zoom surface pixel at {x},{y}");
                        return pixel;
                    }
                    int barX = combo.Bounds.Left + dx;
                    int barY = (combo.Bounds.Top + combo.Bounds.Bottom) / 2 + dy;
                    int textY = (text.Bounds.Top + text.Bounds.Bottom) / 2;
                    int gridX = table.Bounds.Left + width / 2;
                    int gridY = table.Bounds.Top + dy;
                    // Read each neighbour first. Once it has moved, its companion
                    // must not show black video pixels or the grey panel background.
                    int border = Read(text.Bounds.Left + dx, textY);
                    return new[] {
                        Read(barX - 3, barY), Read(barX + 6, barY),
                        Read(gridX, gridY + 8), Read(gridX, gridY - 2),
                        // The video plane may retain the old white editor background.
                        // Use the moving STC border to check both ends of its interior.
                        border, Read(text.Bounds.Left + dx + 26, textY),
                        border, Read(text.Bounds.Right - 30, textY)
                    };
                } finally { ReleaseDC(MainWindow, dc); }
            }
            var target = ReadSurface(0, 0);
            // The GPU video plane can leave the previous toolbar pixels in
            // the GDI backing store. Shrink to a fresh position one notch
            // above the reference on the 640 x 360 fixture.
            const int dx = 640 / 8, dy = 360 / 8;
            ZoomAndWait(canvas, grid, editor, new[] {4}, width + 4 * dx, height + 4 * dy);
            var previous = ReadSurface(dx, dy);
            for (int i = 0; i < target.Length; i += 2) {
                if (previous[i] == target[i]) throw new InvalidOperationException($"Indistinguishable zoom references at pair {i / 2}: {target[i]:X6}");
            }
            PostZoom(new IntPtr(canvas), new[] {-3}, 0);
            var timer = Stopwatch.StartNew();
            var artifacts = new HashSet<string>();
            string[] regions = { "zoom box", "splitter", "editor left edge", "editor right edge" };
            while (true) {
                var pixels = ReadSurface(dx, dy);
                ++samples;
                for (int i = 0; i < target.Length; i += 2) {
                    if (pixels[i] == target[i] && pixels[i + 1] != target[i + 1]) artifacts.Add(regions[i / 2]);
                }
                if (pixels.AsSpan().SequenceEqual(target)) break;
                if (timer.ElapsedMilliseconds > 3000) throw new TimeoutException("Zoom surface did not settle");
                Thread.Sleep(1);
            }
            if (artifacts.Count != 0) throw new InvalidOperationException("Transient stale pixels in " + string.Join(", ", artifacts));
            ZoomAndWait(canvas, grid, editor, new[] {-1}, width, height);
        }, 15);
        return samples;
    }
    public void InvalidateVideo() {
        var canvases = Array.FindAll(Windows(), window => window.Class == "wxGLCanvas");
        if (canvases.Length != 1) throw new InvalidOperationException("Expected exactly one video canvas");
        if (InvalidateRect(new IntPtr(canvases[0].Handle), IntPtr.Zero, 0) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "InvalidateRect failed");
    }
    public void Close() {
        if (PostMessageW(MainWindow, 0x10, UIntPtr.Zero, IntPtr.Zero) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "WM_CLOSE failed");
        if (WaitForSingleObject(processHandle, 10000) != 0) throw new TimeoutException("Aegisub did not exit within ten seconds");
        uint exitCode;
        if (GetExitCodeProcess(processHandle, out exitCode) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "GetExitCodeProcess failed");
        if (exitCode != 0) throw new InvalidOperationException("Aegisub exit code: " + exitCode);
    }
    public void Dispose() {
        try {
            if (Process != null) {
                if (!Process.HasExited) { Process.Kill(true); Process.WaitForExit(5000); }
                Process.Dispose();
            }
        } finally { processHandle.Dispose(); desktop.Dispose(); }
    }
    public static long ClockNs() {
        long ticks = Stopwatch.GetTimestamp();
        return ticks / Stopwatch.Frequency * 1000000000L + ticks % Stopwatch.Frequency * 1000000000L / Stopwatch.Frequency;
    }
    public static void WriteVideo(string path, int frames) {
        using (var output = new BinaryWriter(File.Create(path))) {
            output.Write(System.Text.Encoding.ASCII.GetBytes("YUV4MPEG2 W640 H360 F24:1 Ip A1:1 C420jpeg\n"));
            var y = new byte[640 * 360]; var uv = new byte[640 * 360 / 4];
            for (int i = 0; i < y.Length; ++i) y[i] = (byte)(32 + i % 192);
            Array.Fill(uv, (byte)128);
            for (int frame = 0; frame < frames; ++frame) {
                output.Write(System.Text.Encoding.ASCII.GetBytes("FRAME\n"));
                output.Write(y); output.Write(uv); output.Write(uv);
            }
        }
    }
    public static void WriteAudio(string path) {
        const int samples = 48000 * 12;
        using (var output = new BinaryWriter(File.Create(path))) {
            output.Write(System.Text.Encoding.ASCII.GetBytes("RIFF")); output.Write(36 + samples * 2);
            output.Write(System.Text.Encoding.ASCII.GetBytes("WAVEfmt ")); output.Write(16);
            output.Write((short)1); output.Write((short)1); output.Write(48000); output.Write(96000);
            output.Write((short)2); output.Write((short)16);
            output.Write(System.Text.Encoding.ASCII.GetBytes("data")); output.Write(samples * 2);
            for (int i = 0; i < samples; ++i) output.Write((short)(12000 * Math.Sin(i * 2 * Math.PI * 440 / 48000)));
        }
    }
}
'@

$config = @{
    App = @{ Auto = @{ 'Check For Updates' = $false; 'Load Linked Files' = 0; 'Save on Every Change' = $false } }
    Subtitle = @{ Provider = 'libass'; 'Show Original' = [bool]$ShowOriginal; 'Use STC' = !$PlainTextEditor; Grid = @{} }
    Audio = @{ Spectrum = ($Mode -eq 'Spectrum'); Display = @{ Skia = @{ Enabled = $false } }; Cache = @{ Type = 1 } }
    Video = @{ 'Open Audio' = $false; 'Default Zoom' = 7; 'Scale with DPI' = $false; Renderer = @{ Backend = 'opengl' } }
}
if ($DetachedVideo) { $config.Video.Detached = @{ Enabled = $true } }
if ($gridProbe) {
    $config.App.Language = 'en_US'
    if ($Scenario -eq 'Metadata') {
        $config.Subtitle.Grid.Column = @(1..12 | ForEach-Object { @{ bool = $true } })
    }
    $config.Subtitle.Grid['Hide Overrides'] = $HideOverrides
    $config.Subtitle.Grid['Font Face'] = 'Tahoma'
    $config.Subtitle.Grid['Font Size'] = 8
    $config.Subtitle['Edit Box'] = @{ 'Font Face' = ''; 'Font Size' = 10 }
    $config.Audio.Auto = @{ Commit = $true; Scroll = $false }
    $config.Audio.Snap = @{ Enable = $false }
    $config.Audio.Zoom = @{ Horizontal = 0 }
    $config.Video['Subtitle Sync'] = $false
}
$config | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $profile 'user/config.json') -Encoding utf8NoBOM
$fixture = @'
[Script Info]
Title: Resize probe
ScriptType: v4.00+
PlayResX: 640
PlayResY: 360
LayoutResX: 640
LayoutResY: 360
YCbCr Matrix: TV.601

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,10,10,10,1

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
'@
$fixturePath = Join-Path $outputPath 'fixture.ass'
if ($gridProbe) {
    New-GridFixture $fixturePath $fixture
    if ($Scenario -in @('Type', 'MultiEdit', 'Metadata', 'TimeDrag', 'Pixels')) {
        Copy-Item -LiteralPath $fixturePath -Destination (Join-Path $outputPath 'input.ass')
    }
} else {
    $lines = @(1..$RowCount | ForEach-Object { "Dialogue: 0,0:00:00.00,0:00:10.00,Default,,0,0,0,,Resize row $_" })
    if ($TextCase -ne 'Short') {
        $text = if ($TextCase -eq 'Long') { 'A longer subtitle with repeated words for wrapping, punctuation, and selection. ' * 96 } else { '{\bord2\c&H44CCFF&}Tagged subtitle {\b1}bold{\b0}\N' * 96 }
        $lines[0] = 'Dialogue: 0,0:00:00.00,0:00:10.00,Default,,0,0,0,,' + $text
    }
    [IO.File]::WriteAllText($fixturePath, $fixture + "`n" + ($lines -join "`n") + "`n")
}
$arguments = [Collections.Generic.List[string]]::new()
$arguments.AddRange([string[]]@('--gui-test', 'host', '--profile-dir', $profile, '--artifacts', $hostOutput, '--open', $fixturePath))
if ($Mode -eq 'Video') {
    $mediaPath = Join-Path $outputPath 'fixture.y4m'
    [ResizeProbeDesktop]::WriteVideo($mediaPath, ($VerifyPlaybackZoom ? 96 : 24))
    $arguments.AddRange([string[]]@('--open', $mediaPath))
} elseif ($Mode -ne 'Empty') {
    $mediaPath = Join-Path $outputPath 'fixture.wav'
    [ResizeProbeDesktop]::WriteAudio($mediaPath)
    $arguments.AddRange([string[]]@('--open', $mediaPath))
}
$environmentNames = @('AEGISUB_SUBTITLE_GRID_BACKEND', 'AEGISUB_ENABLE_SKIA_SUBTITLE_GRID', 'AEGISUB_PERF_TRACE', 'AEGISUB_ENABLE_VIDEO_SCENE_CACHE', 'AEGISUB_ENABLE_SKIA_AUDIO_DISPLAY', 'wx_msw_window_no_composited')
$savedEnvironment = @{}
foreach ($name in $environmentNames) { $savedEnvironment[$name] = [Environment]::GetEnvironmentVariable($name) }
$session = $null
$watch = [Diagnostics.Stopwatch]::StartNew()
$result = [ordered]@{
    status = 'running'; mode = $Mode; axis = $Axis; steps = $Steps; interval_ms = $IntervalMs
    text_case = $TextCase; show_original = [bool]$ShowOriginal; base_width = $BaseWidth
    plain_text_editor = [bool]$PlainTextEditor
    row_count = $RowCount
    isolated_desktop = $true; global_input = $false; scene_cache = !$DisableSceneCache; trace = !$WithoutTrace
    redundant_video_render_assertion = [bool]$AssertNoRedundantVideoRender
    detached_video = [bool]$DetachedVideo; diagnostics = [bool]$Diagnostics
    compositing_disabled_at_creation = [bool]$DisableCompositingAtCreation
    container_paint_policy_assertion = [bool]$AssertContainerPaintPolicy
    executable_sha256 = (Get-FileHash -LiteralPath $executablePath -Algorithm SHA256).Hash
}
$stepResults = [Collections.Generic.List[object]]::new()
try {
    $env:AEGISUB_PERF_TRACE = if ($WithoutTrace) { '' } elseif ($gridProbe) { 'video,log' } else { 'video,audio,log' }
    $env:AEGISUB_ENABLE_VIDEO_SCENE_CACHE = if ($DisableSceneCache) { '0' } else { '1' }
    if ($gridProbe) {
        $env:AEGISUB_SUBTITLE_GRID_BACKEND = $Backend
        $env:AEGISUB_ENABLE_SKIA_SUBTITLE_GRID = $null
    }
    $env:AEGISUB_ENABLE_SKIA_AUDIO_DISPLAY = '0'
    $env:wx_msw_window_no_composited = if ($DisableCompositingAtCreation) { '1' } else { '0' }
    $session = [ResizeProbeDesktop]::new($executablePath, $arguments.ToArray(), $repo)
    $readyPath = Join-Path $hostOutput 'ready.json'
    while (!(Test-Path -LiteralPath $readyPath) -or !$session.FindMainWindow()) {
        if ($session.Process.HasExited) { throw 'Aegisub exited before becoming ready.' }
        if ($watch.Elapsed.TotalSeconds -ge $TimeoutSeconds) { throw 'Startup timed out.' }
        Start-Sleep -Milliseconds 100
    }
    if ($gridProbe) {
        $previousDpi = [ResizeProbeDesktop]::SetThreadDpiAwarenessContext([IntPtr](-4))
        if (!$previousDpi) { throw 'Could not enable physical coordinates for the probe.' }
        try { Invoke-GridScenario } finally { $null = [ResizeProbeDesktop]::SetThreadDpiAwarenessContext($previousDpi) }
        $session.Close()
        if ($result.verification_error) { throw $result.verification_error }
        $result.status = 'passed'
        $result | ConvertTo-Json -Depth 8
        return
    }
    if ($DetachedVideo) { $session.SelectDetachedVideo() }
    $session.Resize($BaseWidth, 900)
    Start-Sleep -Milliseconds 1500
    $null = $session.Ping()
    if ($ScrollGridPage) {
        $result.grid_scroll_position = $session.ScrollGridPageDown()
        Start-Sleep -Milliseconds 200
        $null = $session.Ping()
    }
    $compositingChanges = if ($DisableSystemCompositing) { $session.DisableSystemCompositing() } else { 0 }
    $result.system_compositing_disabled_windows = $compositingChanges
    $initialWindows = $session.Windows()
    $initialWindows | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $outputPath 'windows.json') -Encoding utf8NoBOM
    if ($AssertContainerPaintPolicy) {
        $splitter = @($initialWindows | Where-Object { $_.Text -eq 'splitter' -and $_.Visible })
        $editor = @($initialWindows | Where-Object Text -eq 'SubsEditBox')
        if ($splitter.Count -ne 1 -or $editor.Count -ne 1) { throw 'Expected the main edit/grid splitter and subtitle editor.' }
        $containers = @($initialWindows | Where-Object { $_.Handle -in @($splitter[0].Handle, $splitter[0].Parent, $editor[0].Parent) })
        if ($containers.Count -ne 3) { throw 'Expected three distinct main layout containers.' }
        foreach ($container in $containers) {
            if (($container.ClassStyle -band 3) -ne 0 -or ($container.ExtendedStyle -band 0x02000000) -ne 0) {
                throw 'A main layout container still uses full-resize redraw or system compositing.'
            }
        }
        if (!$PlainTextEditor) {
            $textControls = @($initialWindows | Where-Object { $_.Parent -eq $editor[0].Handle -and $_.Text -eq 'stcwindow' })
            if ($textControls.Count -ne 1 -or ($textControls[0].ClassStyle -band 3) -ne 3) { throw 'The container policy leaked into text-control creation.' }
        }
        $result.container_paint_policy = 'passed'
    }
    if ($AssertEditorPaintPolicy) {
        $editors = @($initialWindows | Where-Object Text -eq 'SubsEditBox')
        if ($editors.Count -ne 1 -or ($editors[0].ClassStyle -band 3) -ne 0 -or ($editors[0].ExtendedStyle -band 0x02000000) -ne 0) {
            throw 'The subtitle editor still uses full-resize redraw or system compositing.'
        }
        $result.editor_paint_policy = 'passed'
    }
    $cpuStart = $session.Process.TotalProcessorTime.TotalMilliseconds
    $startNs = [ResizeProbeDesktop]::ClockNs()
    $result.start_ns = $startNs
    $pings = [Collections.Generic.List[double]]::new()
    for ($step = 0; $step -lt $Steps; ++$step) {
        if ($watch.Elapsed.TotalSeconds -ge $TimeoutSeconds) { throw 'Resize probe timed out.' }
        $offset = 4 * [Math]::Abs(($step % 80) - 40)
        $width = if ($Axis -eq 'Height') { $BaseWidth } else { $BaseWidth + $offset }
        $height = if ($Axis -eq 'Width') { 900 } else { 900 + $offset }
        $stepStart = [ResizeProbeDesktop]::ClockNs()
        $session.Resize($width, $height)
        Start-Sleep -Milliseconds $IntervalMs
        $pings.Add($session.Ping())
        if ($Diagnostics) {
            $stepResults.Add([ordered]@{
                step = $step; start_ns = $stepStart; end_ns = [ResizeProbeDesktop]::ClockNs()
                width = $width; height = $height; ping_ms = $pings[-1]; windows = $session.Windows()
            })
        }
    }
    Start-Sleep -Milliseconds 300
    $null = $session.Ping()
    $endNs = [ResizeProbeDesktop]::ClockNs()
    $cpuMs = $session.Process.TotalProcessorTime.TotalMilliseconds - $cpuStart
    $result.end_ns = $endNs
    $result.elapsed_ms = ($endNs - $startNs) / 1e6
    $result.cpu_ms = $cpuMs
    $result.max_ui_ping_ms = ($pings | Measure-Object -Maximum).Maximum
    $finalWindows = $session.Windows()
    $finalWindows | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $outputPath 'windows-after.json') -Encoding utf8NoBOM
    $frameBounds = $finalWindows[0].Bounds
    if ($frameBounds.Right - $frameBounds.Left -ne $width -or $frameBounds.Bottom - $frameBounds.Top -ne $height) {
        throw 'The main window did not reach the requested final dimensions.'
    }
    if ($VerifyGridSurface) {
        $beforePath = Join-Path $outputPath 'grid-before.bmp'
        $afterPath = Join-Path $outputPath 'grid-full-repaint.bmp'
        $colors = $session.CaptureGrid($beforePath)
        if ($colors -le 16) { throw 'The captured grid surface is blank or unavailable.' }
        $session.InvalidateGrid()
        $gridWatch = [Diagnostics.Stopwatch]::StartNew()
        do {
            Start-Sleep -Milliseconds 50
            $null = $session.Ping()
            $grid = @($session.Windows() | Where-Object Handle -eq $session.GridWindow())[0]
            if ($gridWatch.Elapsed.TotalSeconds -ge 2) { throw 'Grid repaint exceeded two seconds.' }
        } while ($grid.PendingPaint.Right -gt $grid.PendingPaint.Left)
        $null = $session.CaptureGrid($afterPath)
        $different = [ResizeProbeDesktop]::CompareSurfaces($beforePath, $afterPath)
        $result.grid_surface = @{ different_pixels = $different; unique_colors = $colors }
        if ($different -ne 0) { throw "Partial and full grid repaint differ at $different pixels." }
        $result.grid_surface.status = 'passed'
    }
    if ($CaptureSurface) {
        try {
            $colors = $session.Capture((Join-Path $outputPath 'surface.bmp'))
            $result.surface_capture = @{ status = $(if ($colors -gt 16) { 'requires_visual_inspection' } else { 'unavailable' }); unique_colors = $colors; forces_repaint = $false }
        } catch {
            $result.surface_capture = @{ status = 'unavailable'; error = $_.Exception.Message; forces_repaint = $false }
        }
    }
    if ($VerifyVideoRepaint) {
        $repaintStartNs = [ResizeProbeDesktop]::ClockNs()
        $session.InvalidateVideo()
        $repaintWatch = [Diagnostics.Stopwatch]::StartNew()
        do {
            if ($repaintWatch.Elapsed.TotalSeconds -ge 2) { throw 'The video update region was not painted within two seconds.' }
            Start-Sleep -Milliseconds 50
            $null = $session.Ping()
            $canvas = @($session.Windows() | Where-Object Class -eq 'wxGLCanvas')[0]
        } while ($canvas.PendingPaint.Right -gt $canvas.PendingPaint.Left)
        if ($repaintWatch.Elapsed.TotalSeconds -ge 2) { throw 'The video repaint verification exceeded two seconds.' }
        $repaintEndNs = [ResizeProbeDesktop]::ClockNs()
    }
    if ($VerifyVideoZoom) {
        $canvas = @($finalWindows | Where-Object { $_.Class -eq 'wxGLCanvas' -and $_.Visible })
        $box = $finalWindows | Where-Object Text -eq 'SubsEditBox'
        $editor = @($finalWindows | Where-Object { $_.Parent -eq $box.Handle -and $_.Text -eq 'stcwindow' -and $_.Visible })
        if ($canvas.Count -ne 1 -or $editor.Count -ne 1) { throw 'Expected an attached canvas and an STC editor.' }
        $grid = $session.GridWindow()
        $previousDpi = [ResizeProbeDesktop]::SetThreadDpiAwarenessContext([IntPtr](-4))
        if (!$previousDpi) { throw 'Could not enable physical coordinates for the probe.' }
        try {
            $size = $session.Client($canvas[0].Handle)
            # Four 12.5% steps on the 640x360 fixture, then a burst that reverses direction.
            $session.ZoomAndWait($canvas[0].Handle, $grid, $editor[0].Handle, @(4), $size.Right + 320, $size.Bottom + 180)
            # A zoom blocks size events while applying its own viewport. The next
            # frame resize must not schedule another swap for that same canvas.
            $afterZoomStartNs = [ResizeProbeDesktop]::ClockNs()
            $session.Resize(($width + 4), $height)
            $null = $session.WaitForGridStartup(($width + 4), $height, $watch, $TimeoutSeconds)
            $afterZoomEndNs = [ResizeProbeDesktop]::ClockNs()
            $session.Resize($width, $height)
            $null = $session.WaitForGridStartup($width, $height, $watch, $TimeoutSeconds)
            $zoomStartNs = [ResizeProbeDesktop]::ClockNs()
            $session.ZoomAndWait($canvas[0].Handle, $grid, $editor[0].Handle, @(-1,-1,1,-1,-1,-1), $size.Right, $size.Bottom)
            $zoomEndNs = [ResizeProbeDesktop]::ClockNs()
            if ($VerifyZoomSurface) {
                $samples = $session.CheckZoomSurface($canvas[0].Handle, $editor[0].Handle, $grid, $size.Right, $size.Bottom)
                $result.zoom_surface = @{ status = 'passed'; samples = $samples }
            }
            if ($VerifyPlaybackZoom) {
                $session.ZoomAndWait($canvas[0].Handle, $grid, $editor[0].Handle, @(8), $size.Right + 640, $size.Bottom + 360)
                $session.PlayVideo($canvas[0].Handle)
                Start-Sleep -Milliseconds 300
                $playZoomStartNs = [ResizeProbeDesktop]::ClockNs()
                # Reverse briefly while shrinking. Queued wheel steps must supersede a ready layout.
                $session.ZoomAndWait($canvas[0].Handle, $grid, $editor[0].Handle, @(-1,-1,-1,1,-1,-1,-1,-1,-1,-1), $size.Right, $size.Bottom, 24)
                $playZoomEndNs = [ResizeProbeDesktop]::ClockNs()
                # The canvas may resize between frames. Observe three more frame
                # periods at 24 fps without counting them towards resize latency.
                Start-Sleep -Milliseconds 125
                $playObservationEndNs = [ResizeProbeDesktop]::ClockNs()
            }
        } finally { $null = [ResizeProbeDesktop]::SetThreadDpiAwarenessContext($previousDpi) }
    }
    $session.Close()
    $entries = @()
    if (!$WithoutTrace) {
        $trace = @(Get-ChildItem -LiteralPath (Join-Path $profile 'user/perf-sessions') -Recurse -Filter trace.ndjson)
        if ($trace.Count -ne 1) { throw 'Expected exactly one performance trace.' }
        $allEntries = @(Get-Content -LiteralPath $trace[0].FullName | ForEach-Object { $_ | ConvertFrom-Json })
        $entries = @($allEntries | Where-Object { $_.t_monotonic_ns -ge $startNs -and $_.t_monotonic_ns -le $endNs })
        if ($entries.Count -eq 0) { throw 'No trace events were recorded during the resize interval.' }
        if ($Mode -eq 'Video' -and !($allEntries | Where-Object { $_.name -eq 'video_ui_duration' -and $_.payload.phase -eq 'video_display.render' -and $_.payload.detail_b -eq 1 })) {
            throw 'The video fixture did not complete a successful buffer swap.'
        }
    }
    $scopes = @($entries | Where-Object { $_.name -in @('video_ui_duration', 'audio_ui_duration') } | Group-Object { $_.payload.phase } | ForEach-Object {
        $values = @($_.Group | ForEach-Object { [double]$_.payload.duration_ms } | Sort-Object)
        [pscustomobject]@{ phase = $_.Name; count = $values.Count; total_ms = ($values | Measure-Object -Sum).Sum; max_ms = $values[-1]; p95_ms = $values[[Math]::Max(0, [int][Math]::Ceiling($values.Count * 0.95) - 1)] }
    })
    $result.trace_entries = $entries.Count
    $result.grid_paints = @($entries | Where-Object { $_.name -eq 'subtitle/grid/host_frame' }).Count
    $result.scopes = $scopes
    if ($Diagnostics) {
        $result.pending_video_paint_steps = @($stepResults | Where-Object {
            $_.windows | Where-Object { $_.Class -eq 'wxGLCanvas' -and $_.PendingPaint.Right -gt $_.PendingPaint.Left }
        }).Count
    }
    if ($VerifyLayoutTransition) {
        $tops = @($stepResults | ForEach-Object {
            $buttons = @($_.windows | Where-Object { $_.Text -eq 'Toggle Bold' -and $_.Visible })
            if ($buttons.Count -ne 1) { throw 'Expected one visible formatting button.' }
            $buttons[0].Bounds.Top
        })
        $changes = 0
        for ($i = 1; $i -lt $tops.Count; ++$i) { if ($tops[$i] -ne $tops[$i - 1]) { ++$changes } }
        $result.layout_transitions = $changes
        if ($changes -ne 2 -or $tops[0] -ne $tops[-1]) { throw 'Expected one collapse and one expansion of the formatting row.' }
    }
    if ($VerifyVideoRepaint) {
        $repaints = @($allEntries | Where-Object { $_.t_monotonic_ns -ge $repaintStartNs -and $_.t_monotonic_ns -le $repaintEndNs })
        $paintCount = @($repaints | Where-Object { $_.payload.phase -eq 'video_display.paint' }).Count
        $swapCount = @($repaints | Where-Object { $_.payload.phase -eq 'video_display.swap' -and $_.payload.detail_a -eq 1 }).Count
        $result.video_repaint = @{ paints = $paintCount; swaps = $swapCount; elapsed_ms = ($repaintEndNs - $repaintStartNs) / 1e6 }
        if ($paintCount -lt 1 -or $swapCount -lt 1) { throw 'An explicit video invalidation did not repaint and present the paused frame.' }
        $result.video_repaint.status = 'passed'
    }
    if ($VerifyVideoZoom) {
        $afterZoom = @($allEntries | Where-Object { $_.t_monotonic_ns -ge $afterZoomStartNs -and $_.t_monotonic_ns -le $afterZoomEndNs })
        $sizes = @($afterZoom | Where-Object { $_.payload.phase -eq 'video_display.resize' })
        if (!$sizes.Count -or ($sizes | Where-Object { $_.payload.detail_a -ne ($size.Right + 320) -or $_.payload.detail_b -ne ($size.Bottom + 180) })) {
            throw 'Expected a size event for the unchanged zoomed canvas.'
        }
        if ($afterZoom | Where-Object { $_.payload.phase -eq 'video_display.render_dispatch.scheduled' }) {
            throw 'Resizing the frame scheduled another video render for the unchanged zoomed canvas.'
        }
        $zoom = @($allEntries | Where-Object { $_.t_monotonic_ns -ge $zoomStartNs -and $_.t_monotonic_ns -le $zoomEndNs -and $_.name -eq 'video_ui_duration' })
        $paints = 0
        $swaps = 0
        $unpainted = 0
        $maxUnpainted = 0
        foreach ($entry in $zoom) {
            if ($entry.payload.phase -eq 'subs_edit_stc.paint') {
                ++$paints
                $unpainted = 0
            }
            if ($entry.payload.phase -eq 'video_display.swap' -and $entry.payload.detail_a -eq 1) {
                ++$swaps
                ++$unpainted
                $maxUnpainted = [Math]::Max($maxUnpainted, $unpainted)
            }
        }
        $result.video_zoom = @{ editor_paints = $paints; swaps = $swaps; max_swaps_between_paints = $maxUnpainted }
        if (!$paints -or !$swaps) { throw 'Zoom did not repaint both the editor and video.' }
        if ($maxUnpainted -gt 1) { throw "Video presented $maxUnpainted times without an intervening editor paint during zoom." }
    }
    if ($VerifyPlaybackZoom) {
        $playZoom = @($allEntries | Where-Object { $_.t_monotonic_ns -ge $playZoomStartNs -and $_.t_monotonic_ns -le $playObservationEndNs })
        $frames = @($playZoom | Where-Object { $_.payload.stage -eq 'display_present' })
        $resizes = @($playZoom | Where-Object { $_.payload.phase -eq 'subs_edit_box.resize.native' })
        $cached = @($playZoom | Where-Object { $_.payload.stage -eq 'display_overlay_present' })
        $previews = @($playZoom | Where-Object { $_.payload.phase -eq 'video_display.zoom_preview' })
        # Include a stall that starts before the first wheel message.
        $previous = $allEntries | Where-Object { $_.payload.stage -eq 'display_present' -and $_.t_monotonic_ns -lt $playZoomStartNs } | Select-Object -Last 1
        if (!$previous -or $previous.payload.frame -le 0) { throw 'Playback did not advance before zoom.' }
        $maxGap = 0L
        $skipped = 0
        foreach ($frame in $frames) {
            $maxGap = [Math]::Max($maxGap, [long]($frame.t_monotonic_ns - $previous.t_monotonic_ns))
            $skipped += [Math]::Max(0, [int]($frame.payload.frame - $previous.payload.frame - 1))
            $previous = $frame
        }
        $result.playback_zoom = @{
            frames = @($frames | ForEach-Object { $_.payload.frame })
            preview_widths = @($previews | ForEach-Object { $_.payload.detail_a })
            skipped_frames = $skipped
            max_frame_gap_ms = $maxGap / 1e6
            cached_presents = $cached.Count
            editor_resizes = $resizes.Count
            elapsed_ms = ($playZoomEndNs - $playZoomStartNs) / 1e6
            observation_ms = ($playObservationEndNs - $playZoomStartNs) / 1e6
        }
        if ($resizes.Count -ne 1) { throw "Expected one editor resize during playback zoom, got $($resizes.Count)." }
        $resizeNs = $resizes[-1].t_monotonic_ns
        $before = $frames | Where-Object { $_.t_monotonic_ns -lt $resizeNs } | Select-Object -Last 1
        $after = $frames | Where-Object { $_.t_monotonic_ns -ge $resizeNs } | Select-Object -First 1
        if (!$before) { throw 'No new frame was shown before the editor moved.' }
        if (!$after) { throw 'No playback frame was presented at the final zoom.' }
        $result.playback_zoom.final_frame_gap_ms = ($after.t_monotonic_ns - $before.t_monotonic_ns) / 1e6
        $received = $playZoom | Where-Object {
            $_.payload.stage -eq 'display_receive' -and $_.payload.frame -eq $after.payload.frame -and
            $_.t_monotonic_ns -le $after.t_monotonic_ns
        } | Select-Object -Last 1
        if (!$received) { throw 'Missing delivery for the first frame at the final size.' }
        $result.playback_zoom.final_frame_display_ms = ($after.t_monotonic_ns - $received.t_monotonic_ns) / 1e6
        if ($received.t_monotonic_ns -lt $resizeNs) { throw 'The final layout blocked an already delivered playback frame.' }
        $layouts = @($playZoom | Where-Object { $_.payload.phase -eq 'video_display.wheel_layout' })
        if ($layouts.Count -ne 1) { throw "Expected one wheel layout during playback zoom, got $($layouts.Count)." }
        $result.playback_zoom.final_layout_ms = $layouts[0].payload.duration_ms
        $layoutStartNs = $layouts[0].t_monotonic_ns - $layouts[0].payload.duration_ms * 1e6
        if ($layoutStartNs -lt $before.t_monotonic_ns -or $layouts[0].t_monotonic_ns -gt $received.t_monotonic_ns) {
            throw 'The wheel layout did not fit between presentation and the next frame delivery.'
        }
        # A stalled decoder may need one cached repaint at the final size.
        if ($cached.Count -gt 1) { throw 'Zoom repeatedly presented the previous frame during playback.' }
        $intermediate = $previews | Where-Object {
            $_.t_monotonic_ns -lt $resizes[0].t_monotonic_ns -and
            $_.payload.detail_a -gt $size.Right -and $_.payload.detail_a -lt ($size.Right + 640)
        }
        if (!$intermediate) { throw 'No playback frame previewed an intermediate zoom before the editor moved.' }
        $resized = $playZoom | Where-Object { $_.t_monotonic_ns -ge $resizeNs }
        $present = $resized | Where-Object { $_.payload.stage -in 'display_present', 'display_overlay_present' } | Select-Object -First 1
        $painted = $resized | Where-Object { $_.t_monotonic_ns -lt $present.t_monotonic_ns }
        if (!($painted | Where-Object { $_.payload.phase -eq 'subs_edit_stc.paint' }) -or
            !($painted | Where-Object { $_.name -eq 'subtitle/grid/host_frame' })) {
            throw 'The final zoom was presented before the editor and subtitle grid repainted.'
        }
    }
    if ($AssertNoRedundantVideoRender) {
        $beforeCanvas = @($initialWindows | Where-Object Class -eq 'wxGLCanvas')
        $afterCanvas = @($finalWindows | Where-Object Class -eq 'wxGLCanvas')
        if ($beforeCanvas.Count -ne 1 -or $afterCanvas.Count -ne 1) { throw 'Expected exactly one video canvas.' }
        $before = $beforeCanvas[0].Bounds
        $after = $afterCanvas[0].Bounds
        if ($before.Right - $before.Left -ne $after.Right - $after.Left -or $before.Bottom - $before.Top -ne $after.Bottom - $after.Top) {
            throw 'The video canvas dimensions changed during the probe.'
        }
        if ($Diagnostics) {
            foreach ($sample in $stepResults) {
                $canvases = @($sample.windows | Where-Object Class -eq 'wxGLCanvas')
                if ($canvases.Count -ne 1) { throw 'A resize step did not have exactly one video canvas.' }
                $bounds = $canvases[0].Bounds
                if ($bounds.Left -ne $before.Left -or $bounds.Top -ne $before.Top -or $bounds.Right -ne $before.Right -or $bounds.Bottom -ne $before.Bottom) {
                    throw 'The video canvas moved or resized during an intermediate step.'
                }
            }
        }
        $resizes = @($entries | Where-Object { $_.name -eq 'video_ui_duration' -and $_.payload.phase -eq 'video_display.resize' })
        $sizes = @($resizes | ForEach-Object { '{0}x{1}' -f $_.payload.detail_a, $_.payload.detail_b } | Sort-Object -Unique)
        if ($sizes.Count -gt 1) { throw 'The video size events did not describe one unchanged canvas size.' }
        if ($entries | Where-Object { $_.name -eq 'video_frame_delivered' }) { throw 'The video changed during the paused resize interval.' }
        $renders = @($entries | Where-Object { $_.name -eq 'video_ui_duration' -and $_.payload.phase -eq 'video_display.render' }).Count
        $paints = @($entries | Where-Object { $_.name -eq 'video_ui_duration' -and $_.payload.phase -eq 'video_display.paint' }).Count
        if ($renders -gt $paints) { throw "Unchanged size events scheduled extra renders: $renders renders, $paints paint events." }
        if ($renders -gt 1) { throw "An unchanged video canvas repainted $renders times during the resize interval." }
    }
    if ($DetachedVideo) {
        $sizes = @($entries | Where-Object { $_.name -eq 'video_ui_duration' -and $_.payload.phase -eq 'video_display.resize' } | ForEach-Object { '{0}x{1}' -f $_.payload.detail_a, $_.payload.detail_b } | Sort-Object -Unique)
        $swaps = @($entries | Where-Object { $_.name -eq 'video_ui_duration' -and $_.payload.phase -eq 'video_display.swap' -and $_.payload.detail_a -eq 1 })
        if ($sizes.Count -lt 2 -or $swaps.Count -lt 2) { throw 'Actual video resizes did not produce updated dimensions and successful buffer swaps.' }
    }
    $result.status = 'passed'
    $result | ConvertTo-Json -Depth 8
} catch {
    $result.status = 'failed'
    $result.error = $_.Exception.Message
    throw
} finally {
    if ($session) { $session.Dispose() }
    foreach ($name in $environmentNames) { [Environment]::SetEnvironmentVariable($name, $savedEnvironment[$name]) }
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    if ($gridProbe) { ConvertTo-Json -InputObject $stepResults -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'steps.json') -Encoding utf8NoBOM }
    elseif ($Diagnostics) { $stepResults | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'steps.json') -Encoding utf8NoBOM }
}
