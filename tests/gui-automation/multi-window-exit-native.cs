#:property TargetFramework=net10.0-windows
#:property UseWPF=true
#:property ImplicitUsings=enable
#:property Nullable=enable
#:property PublishAot=false
#:project driver/Aegisub.GuiAutomation.Driver.csproj

using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using Aegisub.GuiAutomation.Driver;

if (args.Length != 2)
{
    Console.Error.WriteLine("Usage: dotnet run --file tests/gui-automation/multi-window-exit-native.cs -- EXE build-dir/artifacts/NEW_DIRECTORY");
    return 2;
}

var artifacts = Path.GetFullPath(args[1]);
try { return PrivateDesktop.Run(args, artifacts, Run); }
catch (Exception error) { Console.Error.WriteLine(error); return 1; }

int Run(PrivateDesktop desktop)
{
    desktop.RecordDriver();
    var host = Path.Combine(artifacts, "host");
    var start = new ProcessStartInfo(Path.GetFullPath(args[0])) { UseShellExecute = false };
    foreach (var argument in new[] { "--gui-test", "host", "--artifacts", host })
        start.ArgumentList.Add(argument);
    using var app = desktop.Start(start, "multi-window-exit");
    try
    {
        AutomationProtocol.WaitForReadyArtifact(Path.Combine(host, "ready.json"), app, TimeSpan.FromSeconds(20));
        var main = desktop.MainWindow(app, 10);
        var command = ObservedWindowsCommand.FindMenuCommand(main, app.Id, "File", "New Window");
        // With only two frames, a stale iterator can still point at the right window by accident.
        for (int count = 2; count <= 3; ++count)
        {
            ObservedWindowsCommand.PostMenuCommand(main, app.Id, command);
            var timer = Stopwatch.StartNew();
            while (desktop.Windows(app).Count(window => GetMenu(window) != 0 && PrivateDesktop.ClassName(window) == PrivateDesktop.ClassName(main)) != count)
            {
                if (app.WaitForExit(50) || timer.Elapsed > TimeSpan.FromSeconds(10))
                    throw new InvalidOperationException($"Expected {count} main windows before quitting");
            }
        }

        // End the event loop while all frames are live, bypassing the normal CloseAll path.
        desktop.VerifyWindow(main, app);
        var thread = GetWindowThreadProcessId(main, out var owner);
        if (thread == 0 || owner != app.Id)
            throw new InvalidOperationException("Lost the host UI thread");
        const uint WM_QUIT = 0x0012;
        if (!PostThreadMessageW(thread, WM_QUIT, 0, 0))
            throw new Win32Exception(Marshal.GetLastWin32Error());
        if (!app.WaitForExit(15_000))
            throw new TimeoutException("Host did not exit with three live windows");
        if (desktop.ExitCode(app) != 0)
            throw new InvalidOperationException($"Host exited with code {desktop.ExitCode(app):X8}");
        return 0;
    }
    finally { desktop.Stop(app); }
}

[DllImport("user32.dll")]
static extern nint GetMenu(nint window);
[DllImport("user32.dll")]
static extern uint GetWindowThreadProcessId(nint window, out uint owner);
[DllImport("user32.dll", SetLastError = true, ExactSpelling = true)]
static extern bool PostThreadMessageW(uint thread, uint message, nuint wParam, nint lParam);
