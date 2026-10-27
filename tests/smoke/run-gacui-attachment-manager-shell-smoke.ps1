#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [switch] $CaptureDialogs,
    [ValidateRange(1024, 65535)] [int] $Port = 8888,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
$Transport = 'http'
$Scenario = 'attachment-manager-shell'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-attachment-manager-shell-'
    $RunDirectory = Join-Path $artifactsPath ($prefix + $Transport + '-' + [Guid]::NewGuid().ToString('N'))
    foreach ($name in @('', 'profile', 'profile/AppData/Roaming', 'profile/AppData/Local', 'temp')) {
        New-Item -ItemType Directory -Path (Join-Path $RunDirectory $name) -Force | Out-Null
    }
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = Join-Path $PSHOME 'pwsh.exe'
    $start.WorkingDirectory = $repo
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    foreach ($argument in @('-NoLogo', '-NoProfile', '-NonInteractive', '-File', $PSCommandPath,
            '-Executable', $executablePath, '-ArtifactsRoot', $artifactsPath,
            '-Port', [string]$Port, '-RunDirectory', $RunDirectory, '-Worker')) {
        $start.ArgumentList.Add($argument)
    }
    if ($CaptureDialogs) { $start.ArgumentList.Add('-CaptureDialogs') }
    foreach ($pair in @(@('TEMP', 'temp'), @('TMP', 'temp'))) {
        $start.Environment[$pair[0]] = Join-Path $RunDirectory $pair[1]
    }
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $start
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $timedOut = $false
    $exitCode = -1
    $started = $false
    try {
        if (!$process.Start()) { throw 'Could not start the automation supervisor worker.' }
        $started = $true
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit(85000)) {
            $timedOut = $true
            $process.Kill($true)
            if (!$process.WaitForExit(3000)) { throw 'Timed-out automation process tree did not terminate.' }
        }
        $exitCode = $process.ExitCode
        if (!$stdout.Wait(1000) -or !$stderr.Wait(1000)) { throw 'Collecting automation output exceeded its deadline.' }
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stdout.log'), $stdout.Result)
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stderr.log'), $stderr.Result)
    } finally {
        if ($started -and !$process.HasExited) { $process.Kill($true); $null = $process.WaitForExit(3000) }
        $process.Dispose()
        [ordered]@{
            status = $(if (!$timedOut -and $exitCode -eq 0) { 'passed' } else { 'failed' })
            transport = $Transport; scenario = $Scenario; worker_exit_code = $exitCode; timed_out = $timedOut
            timeout_seconds = 90; request_timeout_seconds = 5
            elapsed_ms = [Math]::Round($watch.Elapsed.TotalMilliseconds, 1)
            isolated_inactive_desktop = $true; global_input = $false; real_clipboard = $false
        } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $RunDirectory 'supervisor.json') -Encoding utf8NoBOM
    }
    Write-Output ('Automation artifacts: ' + [IO.Path]::GetRelativePath($repo, $RunDirectory))
    if ($timedOut -or $exitCode -ne 0) { throw 'Automation trial failed; inspect fixture-result.txt, result.json and stderr.log.' }
    return
}
$outputPath = [IO.Path]::GetFullPath($RunDirectory, $repo)
if (!$outputPath.StartsWith($artifactsPath.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar,
        [StringComparison]::OrdinalIgnoreCase)) { throw 'Worker outputs must stay inside the requested artifacts directory.' }
$source = Get-Content -LiteralPath 'tools/gui-resize-probe.ps1' -Raw
$definitions = [regex]::Matches($source, "(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
if ($definitions.Count -ne 1) { throw 'Existing private-desktop helper could not be located unambiguously.' }
$desktopCode = $definitions[0].Groups['code'].Value.Replace('    public int Capture(string path) {', "    public int CaptureOwnedWindow(string path, long handle) { return CaptureWindow(path, new IntPtr(handle)); }`n    public int Capture(string path) {")
Add-Type -TypeDefinition $desktopCode
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
public static class AttachmentShellInput {
    public sealed class Window {
        public long Handle, Owner, Parent;
        public uint ProcessId, ThreadId;
        public string Class, Text;
        public int Id;
        public bool Visible, Enabled;
    }
    delegate bool EnumProc(IntPtr h, IntPtr p);
    [DllImport("user32.dll", SetLastError=true)] static extern bool EnumDesktopWindows(IntPtr d, EnumProc f, IntPtr p);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr h, EnumProc f, IntPtr p);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
    [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr h, uint c);
    [DllImport("user32.dll")] static extern IntPtr GetParent(IntPtr h);
    [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr h);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll", CharSet=CharSet.Unicode, SetLastError=true)] static extern IntPtr SendMessageTimeoutW(IntPtr h, uint m, UIntPtr w, IntPtr l, uint f, uint t, out UIntPtr r);
    [StructLayout(LayoutKind.Sequential)] public struct GuiThreadInfo {
        public uint Size, Flags;
        public IntPtr Active, Focus, Capture, MenuOwner, MoveSize, Caret;
        public int Left, Top, Right, Bottom;
    }
    [DllImport("user32.dll", SetLastError=true)] static extern bool GetGUIThreadInfo(uint thread, ref GuiThreadInfo info);
    public static object ReadGuiThread(uint thread) {
        if(thread==0) throw new ArgumentOutOfRangeException(nameof(thread));
        var info=new GuiThreadInfo {Size=(uint)Marshal.SizeOf<GuiThreadInfo>()};
        bool success=GetGUIThreadInfo(thread,ref info);
        int error=success?0:Marshal.GetLastWin32Error();
        return new {ThreadId=thread,Success=success,Error=error,Flags=success?(uint?)info.Flags:null,
            Active=success?(long?)info.Active.ToInt64():null,Focus=success?(long?)info.Focus.ToInt64():null,Capture=success?(long?)info.Capture.ToInt64():null,
            MenuOwner=success?(long?)info.MenuOwner.ToInt64():null,MoveSize=success?(long?)info.MoveSize.ToInt64():null,Caret=success?(long?)info.Caret.ToInt64():null};
    }
    static Window Read(IntPtr h) {
        uint p; uint thread=GetWindowThreadProcessId(h, out p);
        var c=new StringBuilder(256); GetClassNameW(h,c,c.Capacity);
        var s=new StringBuilder(32768); GetWindowTextW(h,s,s.Capacity);
        return new Window { Handle=h.ToInt64(), Owner=GetWindow(h,4).ToInt64(), Parent=GetParent(h).ToInt64(), ProcessId=p, ThreadId=thread,
            Class=c.ToString(), Text=s.ToString(), Id=GetDlgCtrlID(h), Visible=IsWindowVisible(h), Enabled=IsWindowEnabled(h) };
    }
    public static Window[] TopWindows(IntPtr desktop) {
        var list=new List<Window>(); EnumProc f=(h,p)=>{list.Add(Read(h));return true;};
        if (!EnumDesktopWindows(desktop,f,IntPtr.Zero)) throw new InvalidOperationException("Owned desktop enumeration failed");
        GC.KeepAlive(f); return list.ToArray();
    }
    public static Window[] Children(long dialog) {
        var list=new List<Window>(); EnumProc f=(h,p)=>{list.Add(Read(h));return true;};
        EnumChildWindows(new IntPtr(dialog),f,IntPtr.Zero); GC.KeepAlive(f); return list.ToArray();
    }
    static void Validate(IntPtr desktop, uint pid, long dialog, long owner, long control, string cls, int id) {
        var tops=TopWindows(desktop);
        var d=Array.Find(tops,x=>x.Handle==dialog); var o=Array.Find(tops,x=>x.Handle==owner);
        if (d==null || o==null || d.ProcessId!=pid || o.ProcessId!=pid || d.Owner!=owner || d.Class!="#32770" || !d.Visible || !d.Enabled || !o.Visible || o.Enabled)
            throw new InvalidOperationException("Shell dialog PID, desktop, owner, class or modal state changed");
        var c=Array.Find(Children(dialog),x=>x.Handle==control);
        if (c==null || c.ProcessId!=pid || c.Class!=cls || (id>=0 && c.Id!=id) || !c.Visible || !c.Enabled) {
            var actual=c ?? Read(new IntPtr(control));
            throw new InvalidOperationException("Shell control PID, ancestry, class, ID or enabled state changed; expected handle="+control+", pid="+pid+", descendant-of="+dialog+", class="+cls+", id="+id+", visible=True, enabled=True; actual descendant="+(c!=null)+", pid="+actual.ProcessId+", parent="+actual.Parent+", owner="+actual.Owner+", class="+actual.Class+", id="+actual.Id+", visible="+actual.Visible+", enabled="+actual.Enabled);
        }
    }
    static void Send(long control, uint msg, UIntPtr w, IntPtr l) {
        UIntPtr result;
        if (SendMessageTimeoutW(new IntPtr(control),msg,w,l,2,1000,out result)==IntPtr.Zero)
            throw new TimeoutException("Native shell input exceeded one second or failed");
    }
    public static void TypePath(IntPtr desktop,uint pid,long dialog,long owner,long edit,string path) {
        string phase="initial-validate"; int character=-1;
        try {
            Validate(desktop,pid,dialog,owner,edit,"Edit",-1);
            phase="select-all"; Send(edit,0xB1,UIntPtr.Zero,new IntPtr(-1));
            character=0;
            foreach (char ch in path) {
                phase="character-validate"; Validate(desktop,pid,dialog,owner,edit,"Edit",-1);
                phase="character-input"; Send(edit,0x102,new UIntPtr(ch),IntPtr.Zero); character++;
            }
            phase="readback"; IntPtr buffer=Marshal.AllocHGlobal((path.Length+1)*2);
            try { Send(edit,0xD,new UIntPtr((uint)path.Length+1),buffer);
                if (Marshal.PtrToStringUni(buffer)!=path) throw new InvalidOperationException("Shell edit did not receive the exact typed destination");
            } finally { Marshal.FreeHGlobal(buffer); }
        } catch (InvalidOperationException error) {
            throw new InvalidOperationException("Native filename input phase="+phase+", char-index="+character+": "+error.Message,error);
        } catch (TimeoutException error) {
            throw new TimeoutException("Native filename input phase="+phase+", char-index="+character+": "+error.Message,error);
        }
    }
    public static void Click(IntPtr desktop,uint pid,long dialog,long owner,long button,int id) {
        Validate(desktop,pid,dialog,owner,button,"Button",id);
        Send(button,0xF5,UIntPtr.Zero,IntPtr.Zero);
    }
}
'@
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/attachment-manager.ass.in' -Destination (Join-Path $outputPath 'input.ass')
[IO.File]::WriteAllText((Join-Path $outputPath 'transport.txt'), "http $Port")
$session = $null
$handler = [Net.Http.HttpClientHandler]::new()
$handler.UseProxy = $false
$client = [Net.Http.HttpClient]::new($handler)
$client.Timeout = [TimeSpan]::FromSeconds(5)
$base = "http://localhost:$Port/Automation/AegisubColourFixture"
$script:requestNumber = 0
$watch = [Diagnostics.Stopwatch]::StartNew()
$result = [ordered]@{ status = 'failed'; transport = $Transport; scenario = $Scenario; assertions = @(); normal_exit = $false }

function Read-SharedText([string] $Path) {
    $stream = [IO.File]::Open($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read,
        [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
    $reader = [IO.StreamReader]::new($stream, [Text.Encoding]::UTF8)
    try { return $reader.ReadToEnd() } finally { $reader.Dispose() }
}
function Check-Process {
    if ($watch.Elapsed.TotalSeconds -ge 75) { throw 'Automation worker exceeded its bounded scenario deadline.' }
    if ($session.Process.HasExited) {
        [IO.File]::WriteAllText((Join-Path $outputPath 'actual-exit.json'), ([ordered]@{exit_code=$session.WaitForExit(1); observed_process_id=$session.Process.Id} | ConvertTo-Json))
        $failure = Join-Path $outputPath 'fixture-result.txt'
        if (Test-Path -LiteralPath $failure) { throw (Read-SharedText $failure) }
        throw 'Automation fixture exited before completing the scenario.'
    }
}
function Wait-State([scriptblock] $Predicate) {
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process
        $published = Get-ChildItem -LiteralPath $outputPath -Filter 'state-*.json' -File |
            Sort-Object Name -Descending | Select-Object -First 1
        if ($published) {
            $state = (Read-SharedText $published.FullName) | ConvertFrom-Json
            if (& $Predicate $state) { return $state }
        }
        Start-Sleep -Milliseconds 16
    } while ($deadline.Elapsed.TotalSeconds -lt 5)
    throw 'Observed fixture state did not reach the required condition within five seconds.'
}
function Request([string] $Operation, [string] $WindowId = '', [string] $Command = '') {
    Check-Process
    $script:requestNumber++
    $number = $script:requestNumber
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    if ($Operation -eq 'Controls') { $response = $client.GetAsync("$base/Controls").GetAwaiter().GetResult() }
    else {
        $suffix = $(if ($WindowId) { "/$WindowId" } else { '' })
        $content = [Net.Http.ByteArrayContent]::new([Text.Encoding]::UTF8.GetBytes($Command))
        $content.Headers.TryAddWithoutValidation('Content-Type', 'application/json; charset=utf8') | Out-Null
        try { $response = $client.PostAsync("$base/IO$suffix", $content).GetAwaiter().GetResult() }
        finally { $content.Dispose() }
    }
    try {
        if (!$response.IsSuccessStatusCode) { throw "Automation HTTP returned $([int]$response.StatusCode)." }
        $bytes = $response.Content.ReadAsByteArrayAsync().GetAwaiter().GetResult()
        $body = [Text.Encoding]::UTF8.GetString($bytes)
    } finally { $response.Dispose() }
    [IO.File]::WriteAllText((Join-Path $outputPath "request-$number-response.txt"), $body)
    [ordered]@{ sequence = $number; transport = $Transport; operation = $Operation; window_id = $WindowId;
        command = $Command; elapsed_ms = $deadline.Elapsed.TotalMilliseconds; response_file = "request-$number-response.txt" } |
        ConvertTo-Json -Compress | Add-Content -LiteralPath (Join-Path $outputPath 'requests.jsonl') -Encoding utf8NoBOM
    if ($Operation -eq 'IO' -and $body -cne 'Queued') { throw "Native automation IO rejected the command: $body" }
    return $body
}
function Window-Id([bool] $Picker, $ExpectedBounds = $null, $WindowTitle = $null, [bool] $CompositionOnly = $false) {
    $tree = (Request 'Controls') | ConvertFrom-Json
    if ($tree.WindowManagement -ne 'MultiWindow') { throw 'Expected the actual native multi-window control tree.' }
    $title = 'Automation attachment manager owner'
    if ($null -ne $WindowTitle) { $title = $WindowTitle }
    $windows = @($tree.MainWindow) + @($tree.SubWindows) + @($tree.Popups)
    $matches = @($windows | Where-Object { $_.title -ceq $title })
    if ($matches.Count -ne 1 -or !$matches[0].windowId -or !$matches[0].composition) { throw 'Actual tree did not uniquely expose the requested native window.' }
    if ($ExpectedBounds) {
        $pending = [Collections.Generic.Stack[object]]::new()
        $pending.Push($matches[0].composition)
        $found = $false
        while ($pending.Count) {
            $node = $pending.Pop()
            $b = $node.bounds
            if (($node.control -or $CompositionOnly) -and $b.x1 -eq $ExpectedBounds.x1 -and $b.y1 -eq $ExpectedBounds.y1 -and
                $b.x2 -eq $ExpectedBounds.x2 -and $b.y2 -eq $ExpectedBounds.y2) { $found = $true; break }
            foreach ($child in $node.children) { $pending.Push($child) }
        }
        if (!$found) { throw 'Actual control-tree bounds did not contain the observed target control geometry.' }
    }
    return [string]$matches[0].windowId
}
function Click([string] $Name) {
    $state = Wait-State { param($s) $s.geometry_ready -and $null -ne $s.targets.$Name }
    $target = $state.targets.$Name
    $id = Window-Id $state.open $target.bounds $target.window_title ($Name -match '^row[0-9]+$')
    $null = Request 'IO' $id "!LeftClick:$($target.center[0]),$($target.center[1])"
}
function Key([string] $Name, [string] $Key) {
    $s = Wait-State { param($s) $s.geometry_ready -and $null -ne $s.targets.$Name }
    $id = Window-Id $s.open $s.targets.$Name.bounds $s.targets.$Name.window_title
    $null = Request 'IO' $id "!KeyPress:$Key"
}
function Text([string] $Name, [string] $Value) {
    Click $Name
    Key $Name 'Ctrl+A'
    $s = Wait-State { param($s) $s.geometry_ready -and $null -ne $s.targets.$Name }
    $id = Window-Id $s.open $s.targets.$Name.bounds $s.targets.$Name.window_title
    if ($Value.Length) { $null = Request 'IO' $id "!Type:$Value" } else { $null = Request 'IO' $id '!KeyPress:Backspace' }
}

function Compare-Attachments($State, [string[]] $Expected) {
    if (($State.attachments.name -join '|') -cne ($Expected -join '|')) { throw 'Attachment names/order differ from the independent oracle.' }
}
function Select-Row([int] $Index) { Click "row$Index"; $null = Wait-State { param($s) ($s.selected -join ',') -ceq [string]$Index } }
function Open-Picker([string] $Action, [bool] $Multiple, [string] $Filter) {
    Click $Action
    $s = Wait-State { param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName -and $s.targets.fileAccept }
    if ($s.file_multiple -ne $Multiple -or $s.file_filter -cne $Filter) { throw 'Production picker multi-selection/filter contract differs.' }
    return $s
}
function Submit-Picker([string] $Names) {
    $before = Wait-State { param($s) $s.file_open -and !$s.file_loading }
    Text 'fileName' $Names
    $null = Wait-State { param($s) $s.file_name_text -ceq $Names }
    Click 'fileAccept'
    $s = Wait-State { param($s) !$s.file_open -and !$s.file_active -and $s.file_returned -eq ($before.file_returned + 1) }
    if (!$s.file_accepted) { throw 'Actual stock SDK picker did not accept the native typed filename selection.' }
    return $s
}
function Oracle-Encode([byte[]] $Bytes) {
    $result = [Text.StringBuilder]::new()
    for ($i = 0; $i -lt $Bytes.Length; $i += 3) {
        $a = [int]$Bytes[$i]; $b = $(if ($i + 1 -lt $Bytes.Length) { [int]$Bytes[$i + 1] } else { 0 }); $c = $(if ($i + 2 -lt $Bytes.Length) { [int]$Bytes[$i + 2] } else { 0 })
        $null = $result.Append([char](($a -shr 2) + 33))
        $null = $result.Append([char](((($a -band 3) -shl 4) -bor ($b -shr 4)) + 33))
        if ($i + 1 -lt $Bytes.Length) { $null = $result.Append([char](((($b -band 15) -shl 2) -bor ($c -shr 6)) + 33)) }
        if ($i + 2 -lt $Bytes.Length) { $null = $result.Append([char](($c -band 63) + 33)) }
    }
    return $result.ToString()
}
function Snapshot($State) {
    foreach ($field in @('full_model','fonts_destination')) {
        if ($null -eq $State.PSObject.Properties[$field]) { throw "Fixture must expose $field for full document/option verification." }
    }
    return [ordered]@{ full_model=$State.full_model; revision=$State.revision; modified=$State.modified;
        can_undo=$State.can_undo; can_redo=$State.can_redo; attachments=$State.attachments;
        model_start=$State.model_start; model_end=$State.model_end } | ConvertTo-Json -Depth 30 -Compress
}
function Observe-Barrier {
    $s = Wait-State { param($s) $s.open -and $s.geometry_ready }
    Key 'list' 'F10'
    return Wait-State { param($state) $state.captureDone -eq ($s.captureDone + 1) }
}
function Find-Shell([string] $OwnerTitle) {
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process
        $windows = @([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
        $owners = @($windows | Where-Object { $_.ProcessId -eq $session.Process.Id -and $_.Text -ceq $OwnerTitle -and $_.Visible })
        if ($owners.Count -eq 1) {
            $dialogs = @($windows | Where-Object { $_.ProcessId -eq $session.Process.Id -and $_.Owner -eq $owners[0].Handle -and $_.Class -ceq '#32770' -and $_.Visible -and $_.Enabled })
            if ($dialogs.Count -eq 1 -and !$owners[0].Enabled) {
                $children = @([AttachmentShellInput]::Children($dialogs[0].Handle))
                $edits = @($children | Where-Object { $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'Edit' -and $_.Visible -and $_.Enabled })
                $ok = @($children | Where-Object { $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'Button' -and $_.Id -eq 1 -and $_.Visible -and $_.Enabled })
                $cancel = @($children | Where-Object { $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'Button' -and $_.Id -eq 2 -and $_.Visible -and $_.Enabled })
                $trees = @($children | Where-Object { $_.ProcessId -eq $session.Process.Id -and $_.Class -ceq 'SysTreeView32' -and $_.Visible -and $_.Enabled })
                if ($edits.Count -eq 1 -and $ok.Count -eq 1 -and $cancel.Count -eq 1 -and $trees.Count -eq 1) {
                    return @{ dialog=$dialogs[0]; owner=$owners[0]; edit=$edits[0]; ok=$ok[0]; cancel=$cancel[0]; controls=$children }
                }
            }
        }
        Start-Sleep -Milliseconds 16
    } while ($deadline.Elapsed.TotalSeconds -lt 5)
    $windows | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $outputPath 'unexpected-native-windows.json') -Encoding utf8NoBOM
    throw 'A unique real classic shell folder dialog with verified owned process/modal owner/Edit/OK/Cancel/tree was not observed within five seconds.'
}
function Wait-ShellClosed($Shell) {
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process
        $remaining = @([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object { $_.Handle -eq $Shell.dialog.Handle -and $_.Visible })
        if (!$remaining.Count) { return }
        Start-Sleep -Milliseconds 16
    } while ($deadline.Elapsed.TotalSeconds -lt 5)
    throw 'The actual shell folder dialog did not close within five seconds.'
}
function Native-Click($Shell, [int] $Id) {
    $button = $(if ($Id -eq 1) { $Shell.ok } else { $Shell.cancel })
    [AttachmentShellInput]::Click($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$Shell.dialog.Handle,$Shell.owner.Handle,$button.Handle,$Id)
    Wait-ShellClosed $Shell
}
$fontA = [byte[]](0,1,2,3,255,128,127,64,33,65,10,13,0)
$fontB = [Text.Encoding]::UTF8.GetBytes('Fixture font payload B -- intentionally not installed')
$graphic = [byte[]](66,77,1,2,3,4,5,255,0,33,34,35,36,10)
foreach ($entry in @(@('fixture-a.ttf',$fontA),@('fixture-b.ttf',$fontB),@('fixture-image.bmp',$graphic))) {
    [IO.File]::WriteAllBytes((Join-Path $outputPath $entry[0]),$entry[1])
}
$destination = Join-Path $outputPath 'extracted selected fonts'
New-Item -ItemType Directory -Path $destination | Out-Null
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $baseline = Wait-State { param($s) !$s.open -and $s.geometry_ready }
    $null = Snapshot $baseline
    Compare-Attachments $baseline @()
    if ($baseline.modified -or $baseline.can_undo) { throw 'Baseline is unexpectedly dirty or undoable.' }
    Click 'open'
    $null = Wait-State { param($s) $s.open -and !$s.owner_enabled }
    $null = Open-Picker 'attachFont' $true 'Font Files (*.ttf)|*.ttf'
    $fonts = Submit-Picker '"fixture-a.ttf";"fixture-b.ttf"'
    Compare-Attachments $fonts @('fixture-a_0.ttf','fixture-b_0.ttf')
    if ($fonts.revision -ne ($baseline.revision + 1) -or !$fonts.modified -or !$fonts.can_undo) { throw 'Real font multi-import must create exactly one history entry.' }
    $null = Open-Picker 'attachGraphics' $true 'Graphic Files (*.bmp, *.gif, *.jpg, *.ico, *.wmf)|*.bmp;*.gif;*.jpg;*.ico;*.wmf'
    $imported = Submit-Picker 'fixture-image.bmp'
    Compare-Attachments $imported @('fixture-a_0.ttf','fixture-b_0.ttf','fixture-image.bmp')
    if ($imported.revision -ne ($fonts.revision + 1)) { throw 'Graphics import must create exactly one independent history entry.' }
    foreach ($index in @(0,1,2)) {
        $bytes = @($fontA,$fontB,$graphic)[$index]
        $header = @('fontname: fixture-a_0.ttf','fontname: fixture-b_0.ttf','filename: fixture-image.bmp')[$index]
        $group = @('[Fonts]','[Fonts]','[Graphics]')[$index]
        $encoded = Oracle-Encode $bytes
        if ($imported.attachments[$index].group -cne $group -or $imported.attachments[$index].encoded -cne ($header+"`r`n"+$encoded) -or $imported.attachments[$index].size -ne $encoded.Length) { throw 'Imported attachments differ from the independent original-byte encoding oracle.' }
    }
    Select-Row 0
    Key 'list' 'Shift+Down'
    $selected = Wait-State { param($s) ($s.selected -join ',') -ceq '0,1' -and $s.buttons.extract }
    $beforeSnapshot = Snapshot $selected
    $beforeOption = $selected.fonts_destination
    $selected | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath 'before-extract.json') -Encoding utf8NoBOM
    $ownerTitle = [string]$selected.targets.extract.window_title
    Click 'extract'
    $cancelShell = Find-Shell $ownerTitle
    $cancelShell | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'shell-cancel-controls.json') -Encoding utf8NoBOM
    if ($CaptureDialogs) { if ($session.CaptureOwnedWindow((Join-Path $outputPath 'shell-cancel.bmp'),$cancelShell.dialog.Handle) -lt 2) { throw 'Native shell capture contains no usable surface.' } }
    Native-Click $cancelShell 2
    $cancelled = Observe-Barrier
    if ((Snapshot $cancelled) -cne $beforeSnapshot -or $cancelled.fonts_destination -cne $beforeOption -or ($cancelled.selected -join ',') -cne '0,1') { throw 'Cancelling actual shell selection changed document, revision, history, dirty state, option or selection.' }
    if (@(Get-ChildItem -LiteralPath $destination -Force).Count) { throw 'Cancel unexpectedly produced extracted files.' }
    $cancelled | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath 'after-cancel.json') -Encoding utf8NoBOM
    Click 'extract'
    $acceptShell = Find-Shell $ownerTitle
    $acceptShell | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'shell-accept-controls.json') -Encoding utf8NoBOM
    [AttachmentShellInput]::TypePath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$acceptShell.dialog.Handle,$acceptShell.owner.Handle,$acceptShell.edit.Handle,$destination)
    if ($CaptureDialogs) { if ($session.CaptureOwnedWindow((Join-Path $outputPath 'shell-accept.bmp'),$acceptShell.dialog.Handle) -lt 2) { throw 'Native shell capture contains no usable surface.' } }
    Native-Click $acceptShell 1
    $accepted = Observe-Barrier
    if ((Snapshot $accepted) -cne $beforeSnapshot -or ($accepted.selected -join ',') -cne '0,1') { throw 'Accepted multi-extraction changed document, revision, history, dirty state or selection.' }
    if ($accepted.fonts_destination -ceq $beforeOption) { throw 'Accepted directory selection did not update the destination option.' }
    $accepted | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath 'after-accept.json') -Encoding utf8NoBOM
    $names = @(Get-ChildItem -LiteralPath $destination -File | Sort-Object Name | ForEach-Object Name)
    if (($names -join '|') -cne 'fixture-a.ttf|fixture-b.ttf' -or @(Get-ChildItem -LiteralPath $destination -Force).Count -ne 2) { throw 'Multi-extraction did not write exactly the two selected raw font filenames (or wrote unselected graphics).' }
    $hashes = @()
    foreach ($name in @('fixture-a.ttf','fixture-b.ttf')) {
        $expected = (Get-FileHash -LiteralPath (Join-Path $outputPath $name) -Algorithm SHA256).Hash
        $actual = (Get-FileHash -LiteralPath (Join-Path $destination $name) -Algorithm SHA256).Hash
        if ($actual -cne $expected) { throw "Extracted $name SHA256 differs from the independent original source file." }
        $hashes += [ordered]@{ name=$name; algorithm='SHA256'; original=$expected; extracted=$actual }
    }
    $hashes | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'extracted-sha256.json') -Encoding utf8NoBOM
    Key 'list' 'Esc'
    $null = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    Click 'finish'
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0 -or (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Fixture did not exit normally.' }
    $original = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/attachment-manager.ass.in' | Where-Object { $_ -match '^(Dialogue|Comment|Style|Title|ScriptType|PlayResX|PlayResY|Format):' })
    $saved = @(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object { $_ -match '^(Dialogue|Comment|Style|Title|ScriptType|PlayResX|PlayResY|Format):' })
    if (($saved -join "`n") -cne ($original -join "`n")) { throw 'Attachment import/extraction altered original ASS metadata, styles or dialogue.' }
    $finalText = (Read-SharedText (Join-Path $outputPath 'final.ass')).Replace("`r`n","`n")
    foreach ($entry in @(@('fontname: fixture-a_0.ttf',$fontA),@('fontname: fixture-b_0.ttf',$fontB),@('filename: fixture-image.bmp',$graphic))) {
        if (!$finalText.Contains($entry[0]+"`n"+(Oracle-Encode $entry[1]))) { throw 'Saved ASS lost the independently encoded attachments.' }
    }
    $result.assertions += 'Real Controls/IO font and graphic import, real list multi-selection, classic native shell Edit/Cancel/OK on owned inactive desktop'
    $result.assertions += 'Cancel preserves full document/revision/dirty/history/option; accept preserves full document/revision/dirty/history, writes exactly selected fonts with independent source SHA256, excludes graphics, saves original ASS metadata and attachment bytes on normal exit'
    $result.status='passed'; $result.normal_exit=$true
} catch { $result.error=$_.Exception.ToString(); throw }
finally {
    $result.elapsed_ms=$watch.Elapsed.TotalMilliseconds
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose()
    if ($session) { $session.Dispose() }
}
