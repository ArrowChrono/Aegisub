#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [ValidateSet('all','macro','dialog','manager','export','startup','media','quit','external-changes','preferences')] [string] $Suite = 'all',
    [ValidateRange(1024, 65535)] [int] $Port = 8903,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
$Transport = 'http'
. (Join-Path $PSScriptRoot 'gacui_video_property_prompt.ps1')
$Scenario = 'automation-native-' + $Suite
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-automation-'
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
            '-Suite', $Suite, '-Port', [string]$Port, '-RunDirectory', $RunDirectory, '-Worker')) {
        $start.ArgumentList.Add($argument)
    }
    foreach ($pair in @(@('APPDATA', 'profile/AppData/Roaming'), @('LOCALAPPDATA', 'profile/AppData/Local'),
            @('USERPROFILE', 'profile'), @('TEMP', 'temp'), @('TMP', 'temp'))) {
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
        if (!$process.WaitForExit(180000)) {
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
            timeout_seconds = 180; request_timeout_seconds = 5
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
if ($definitions.Count -ne 1) { throw 'Existing owned desktop helper is ambiguous.' }
$desktopCode=$definitions[0].Groups['code'].Value
$inventoryPattern='callback\(resizeWindow, IntPtr.Zero\);\s*EnumChildWindows\(resizeWindow, callback, IntPtr.Zero\);'
if([regex]::Matches($desktopCode,$inventoryPattern).Count -ne 1){throw 'Owned private-desktop window inventory helper is ambiguous.'}
$desktopCode=[regex]::Replace($desktopCode,$inventoryPattern,@'
EnumWindowProc owned = (window, argument) => {
 uint pid; GetWindowThreadProcessId(window, out pid);
 if (pid == Process.Id && IsWindowVisible(window) != 0) return callback(window, argument);
 return 1;
};
if (EnumDesktopWindows(desktop, owned, IntPtr.Zero) == 0)
 throw new Win32Exception(Marshal.GetLastWin32Error(), "Owned private-desktop inventory failed");
GC.KeepAlive(owned);
'@)
Add-Type -TypeDefinition $desktopCode
Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
public static class OwnedAutomationClose {
 [DllImport("user32.dll", ExactSpelling=true)] static extern int IsWindow(IntPtr window);
 [DllImport("user32.dll", ExactSpelling=true)] static extern int IsWindowVisible(IntPtr window);
 [DllImport("user32.dll", ExactSpelling=true)] static extern uint GetWindowThreadProcessId(IntPtr window, out uint pid);
 [DllImport("user32.dll", ExactSpelling=true, CharSet=CharSet.Unicode)] static extern int GetWindowTextLengthW(IntPtr window);
 [DllImport("user32.dll", ExactSpelling=true, CharSet=CharSet.Unicode)] static extern int GetWindowTextW(IntPtr window, StringBuilder text, int count);
 [DllImport("user32.dll", ExactSpelling=true, SetLastError=true)]
 [return: MarshalAs(UnmanagedType.Bool)] static extern bool PostMessageW(IntPtr window, uint message, IntPtr wparam, IntPtr lparam);
 [DllImport("user32.dll", ExactSpelling=true, SetLastError=true)]
 [return: MarshalAs(UnmanagedType.Bool)] static extern bool PostThreadMessageW(uint thread, uint message, IntPtr wparam, IntPtr lparam);
 public static uint PostOwnedQuit(long handle, int expectedPid, string expectedTitle) {
  var window=new IntPtr(handle); uint pid;
  uint thread=GetWindowThreadProcessId(window,out pid);
  if(handle==0 || expectedPid<=0 || IsWindow(window)==0 || IsWindowVisible(window)==0 || thread==0 || pid!=(uint)expectedPid)
   throw new InvalidOperationException("Native quit target is not the expected visible owned fixture window");
  int length=GetWindowTextLengthW(window);
  if(length<0 || length>4096) throw new InvalidOperationException("Native quit target title is outside bounds");
  var text=new StringBuilder(length+1);
  int copied=GetWindowTextW(window,text,text.Capacity);
  if(copied!=length || !String.Equals(text.ToString(),expectedTitle,StringComparison.Ordinal))
   throw new InvalidOperationException("Native quit target title changed");
  if(!PostThreadMessageW(thread,0x0012,IntPtr.Zero,IntPtr.Zero))
   throw new Win32Exception(Marshal.GetLastWin32Error(),"Owned WM_QUIT was rejected");
  return thread;
 }
 public static void PostOwnedClose(long handle, int expectedPid, string expectedTitle) {
  var window=new IntPtr(handle); uint pid;
  if(handle==0 || expectedPid<=0 || IsWindow(window)==0 || IsWindowVisible(window)==0 || GetWindowThreadProcessId(window,out pid)==0 || pid!=(uint)expectedPid)
   throw new InvalidOperationException("Native close target is not the expected visible owned fixture window");
  int length=GetWindowTextLengthW(window);
  if(length<0 || length>4096) throw new InvalidOperationException("Native close target title is outside bounds");
  var text=new StringBuilder(length+1);
  int copied=GetWindowTextW(window,text,text.Capacity);
  if(copied!=length || !String.Equals(text.ToString(),expectedTitle,StringComparison.Ordinal))
   throw new InvalidOperationException("Native close target title changed");
  if(!PostMessageW(window,0x0010,IntPtr.Zero,IntPtr.Zero))
   throw new Win32Exception(Marshal.GetLastWin32Error(),"Owned WM_CLOSE was rejected");
 }
}
'@
foreach ($folder in @('profile/user','autoload','local','second')) { New-Item -ItemType Directory -Path (Join-Path $outputPath $folder) -Force | Out-Null }
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/automation-ass.ass.in' -Destination (Join-Path $outputPath 'input.ass')
if ($Suite -eq 'media') {
    $mediaInput = Join-Path $outputPath 'input.ass'
    $mediaText = [IO.File]::ReadAllText($mediaInput)
    [IO.File]::WriteAllText($mediaInput, $mediaText.Replace('[Script Info]', "[Script Info]`nYCbCr Matrix: TV.601"), [Text.UTF8Encoding]::new($false))
}
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/automation-ass-no-styles.ass.in' -Destination (Join-Path $outputPath 'no-styles.ass')
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/automation-ass.ass.in' -Destination (Join-Path $outputPath 'second/input.ass')
if ($Suite -eq 'startup') { Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/automation-failed.lua.in' -Destination (Join-Path $outputPath 'autoload/failed.lua') }
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/automation-native.lua.in' -Destination (Join-Path $outputPath 'autoload/native.lua')

Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/automation-native.lua.in' -Destination (Join-Path $outputPath 'local/native.lua')
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/preferences-config.json.in' -Destination (Join-Path $outputPath 'profile/user/config.json')
if($Suite -eq 'media') {
 $video=[IO.File]::Create((Join-Path $outputPath 'automation-media.y4m'))
 try {
  $header=[Text.Encoding]::ASCII.GetBytes("YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg`n");$video.Write($header,0,$header.Length)
  $plane=[byte[]]::new(320*180*3/2)
  [Array]::Fill[byte]($plane,16,0,320*180);[Array]::Fill[byte]($plane,128,320*180,320*180/2)
  $frame=[Text.Encoding]::ASCII.GetBytes("FRAME`n")
  for($i=0;$i -lt 75;$i++){$video.Write($frame,0,$frame.Length);$video.Write($plane,0,$plane.Length)}
 } finally { $video.Dispose() }
 $timecodes=@('# timecode format v2',0,40,100,180,220)+@(for($i=5;$i -lt 75;$i++){220+($i-4)*40})
 $timecodes|Set-Content -LiteralPath (Join-Path $outputPath 'automation-media-vfr.txt') -Encoding utf8NoBOM
}
[IO.File]::WriteAllText((Join-Path $outputPath 'transport.txt'), "http $Port $Suite")
$nativeResultRoot = $outputPath
$session = $null
$handler = [Net.Http.HttpClientHandler]::new(); $handler.UseProxy = $false
$client = [Net.Http.HttpClient]::new($handler); $client.Timeout = [TimeSpan]::FromSeconds(5)
$base = "http://localhost:$Port/Automation/AegisubAutomationFixture"
$script:requestNumber = 0
$watch = [Diagnostics.Stopwatch]::StartNew()
$result = [ordered]@{status='failed'; scenario=$Scenario; transport='http'; tests=@(); normal_exit=$false; native_processes=@()}
function Read-SharedText([string] $Path) {
    $stream = [IO.File]::Open($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read,
        [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
    $reader = [IO.StreamReader]::new($stream, [Text.Encoding]::UTF8)
    try { return $reader.ReadToEnd() } finally { $reader.Dispose() }
}
function Check-Process {
    if ($watch.Elapsed.TotalSeconds -ge 165) { throw 'Automation worker exceeded its bounded scenario deadline.' }
    if ($session.Process.HasExited) {
        [IO.File]::WriteAllText((Join-Path $outputPath 'actual-exit.json'), ([ordered]@{exit_code=$session.WaitForExit(5000); observed_process_id=$session.Process.Id} | ConvertTo-Json))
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
function Window-Id($ExpectedBounds, [string] $WindowTitle) {
    $tree = (Request 'Controls') | ConvertFrom-Json
    if ($tree.WindowManagement -ne 'MultiWindow') { throw 'Expected the actual native multi-window control tree.' }
    $windows = @($tree.MainWindow) + @($tree.SubWindows) + @($tree.Popups)
    $matches = @($windows | Where-Object { $_.title -ceq $WindowTitle })
    if ($matches.Count -eq 0) { return $null }
    if ($matches.Count -ne 1 -or !$matches[0].windowId -or !$matches[0].composition) { throw 'Actual tree did not uniquely expose the requested native window.' }
    if ($ExpectedBounds) {
        $pending = [Collections.Generic.Stack[object]]::new()
        $pending.Push($matches[0].composition)
        $found = $false
        while ($pending.Count) {
            $node = $pending.Pop()
            $b = $node.bounds
            if ($b.x1 -eq $ExpectedBounds.x1 -and $b.y1 -eq $ExpectedBounds.y1 -and
                $b.x2 -eq $ExpectedBounds.x2 -and $b.y2 -eq $ExpectedBounds.y2) { $found = $true; break }
            foreach ($child in $node.children) { $pending.Push($child) }
        }
        if (!$found) { return $null }
    }
    return [string]$matches[0].windowId
}
function Resolve-Target([string] $Name) {
    $resolved = @{}
    $null = Wait-State {
        param($s)
        if (!$s.geometry_ready -or $null -eq $s.targets.$Name) { return $false }
        $target = $s.targets.$Name
        $id = Window-Id $target.bounds $target.window_title
        if (!$id) { return $false }
        $resolved.target = $target
        $resolved.id = $id
        return $true
    }
    return $resolved
}
function Click([string] $Name) {
    $r=Resolve-Target $Name; $null=Request 'IO' $r.id "!LeftClick:$($r.target.center[0]),$($r.target.center[1])"
}
function Key([string]$Name,[string]$Keys) { $r=Resolve-Target $Name; $null=Request 'IO' $r.id "!KeyPress:$Keys" }
function Text([string]$Name,[string]$Value) { Click $Name; Key $Name 'Ctrl+A'; $r=Resolve-Target $Name; $null=Request 'IO' $r.id $(if($Value.Length){"!Type:$Value"}else{'!KeyPress:Backspace'}) }
function Refresh-AutomationMenu {
 Click 'automationMenu';$null=Wait-State {param($s) $s.automation_menu_open}
 Key 'automationMenu' 'ESC';return Wait-State {param($s) !$s.automation_menu_open}
}
function Close-OwnedParameter([string]$Name) {
 $s=Wait-State {param($s) $s.parameter_open -and $null -ne $s.targets.$Name}
 $target=$s.targets.$Name;$handle=[long]$target.window_handle
 $owned=@($session.Windows()|Where-Object {$_.Visible -and $_.Text -ceq $target.window_title -and $_.Handle -eq $handle})
 if($owned.Count -ne 1){throw 'Parameter WM_CLOSE target is not unique in the owned private desktop inventory.'}
 $pidExpected=$session.Process.Id
 [OwnedAutomationClose]::PostOwnedClose($owned[0].Handle,$pidExpected,$target.window_title)
 [ordered]@{action='WM_CLOSE';message=16;window_handle=$handle;window_title=$target.window_title;expected_process_id=$pidExpected;owned_private_desktop=$true;native_visible=$true;posts=1}|ConvertTo-Json -Compress|Add-Content -LiteralPath (Join-Path $outputPath 'native-close.jsonl') -Encoding utf8NoBOM
}
function Assert-Events($State,[string[]]$Expected) { if(($State.events -join "`n") -cne ($Expected -join "`n")){throw 'Complete ASS events differ from independent source-derived literal oracle.'} }
function Case([string]$Name,$State) { $result.tests+= $Name; $State | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath (Join-Path $outputPath ($Name+'.json')) -Encoding utf8NoBOM }
function Finish-Command([int]$Before) { return Wait-State {param($s) !$s.busy -and $s.completed -gt $Before} }
function Capture([string]$Name) { $s=Wait-State {param($s) $null -ne $s.targets.$Name}; $count=$s.captures; Key $Name 'F10'; $null=Wait-State {param($s) $s.captures -gt $count} }
function Add-Script([string]$Relative,[switch]$Diagnostic) {
 Click 'add'; $null=Wait-State {param($s) $s.file_open -and $null -ne $s.targets.filefilename}
 Text 'filefilename' (Join-Path $outputPath $Relative)
 Click 'fileOpen'
 return Wait-State {param($s) !$s.file_open -and (!$s.busy -or ($Diagnostic -and $s.message_open))}
}
function Dismiss-Message { $s=Wait-State {param($s) $s.message_open}; if($s.targets.messageOK){Click 'messageOK'}else{throw 'Native notification did not expose OK.'}; return Wait-State {param($s) !$s.message_open} }
function Preferences-Open {
 Click 'preferences';$null=Wait-State {param($s) $s.preferences_open -and $s.targets.prefsAutomationPage};Click 'prefsAutomationPage'
 return Wait-State {param($s) $s.preferences_open -and $s.preferences_fields.page -eq 11}
}
function Preferences-Choice([string]$Name,[int]$Index) {
 Click $Name;Key $Name 'Home';for($i=0;$i -lt $Index;$i++){Key $Name 'Down'};Key $Name 'Enter'
}
function Preferences-Mode([int]$Mode) {
 $null=Preferences-Open;Preferences-Choice 'prefsautomationAutoreloadMode' $Mode
 $null=Wait-State {param($s) $s.preferences_fields.automationAutoreloadMode.selected -eq $Mode};Click 'prefsaccept'
 return Wait-State {param($s) !$s.preferences_open -and $s.owner_enabled}
}
function Preferences-WriteLua([string]$Relative,[string]$Scope,[string]$Version) {
 $file=Join-Path $outputPath $Relative
 $lua="script_name='Preferences $Scope'`nlocal loaded=assert(io.open('preferences-load-$Scope.txt','a'));loaded:write('$Version\n');loaded:close();local extra=require('preference_include')`n"+
  "aegisub.register_filter('Preferences $Scope','Actual preference reload',300,function(subs,config) for i=1,#subs do local l=subs[i];if l.class=='dialogue' then l.text=l.text..'|$($Scope):$($Version):'..extra;subs[i]=l end end end)`n"
 if($Scope -ceq 'local') {$lua+="aegisub.register_macro('Preferences trace','Actual trace threshold',function(subs,selected) aegisub.debug.out(1,'PREFERENCE ERROR MARKER\n');aegisub.debug.out(5,'PREFERENCE TRACE MARKER\n');local started=os.clock();repeat aegisub.progress.set(35);if aegisub.progress.is_cancelled() then aegisub.cancel() end until os.clock()-started>20;error('Trace cancellation deadline was not met') end)"}
 [IO.File]::WriteAllText($file,$lua)
}
function Preferences-Export([string]$Leaf,[string]$Local,[string]$Global) {
 $baseline=Wait-State {param($s) !$s.busy};Click 'export';$s=Wait-State {param($s) $s.export_open -and $s.export_filters.Count -gt 1};Click 'exportnone'
 foreach($name in @('Preferences local','Preferences global')) {
  $index=0;while($index -lt $s.export_filters.Count -and $s.export_filters[$index].name -cne $name){$index++}
  if($index -eq $s.export_filters.Count){throw "Actual $name filter missing from Export"}
  Click ('exportRow'+$index);Key 'exportfilters' 'Space';$s=Wait-State {param($s) $s.export_filters[$index].checked}
 }
 if(@($s.export_filters|Where-Object checked).Count -ne 2){throw 'Export selected filters outside the actual two-scope fixture.'}
 $selected=@($s.export_filters|Where-Object checked).name
 Click 'exportaccept';$null=Wait-State {param($s) $s.file_open -and $s.targets.filefilename}
 Text 'filefilename' (Join-Path $outputPath $Leaf);Click 'fileSave';$s=Wait-State {param($s) !$s.export_open -and $s.export_outcome -ceq 'exported'}
 Assert-Events $s $events
 if($s.can_undo -ne $baseline.can_undo -or $s.can_redo -ne $baseline.can_redo -or $s.modified -ne $baseline.modified -or $s.active -ne $baseline.active -or ($s.selection -join ',') -cne ($baseline.selection -join ',') -or $s.video.frame -ne $baseline.video.frame -or $s.video.timing_revision -ne $baseline.video.timing_revision){throw 'Export reload changed source history selection or live media.'}
 $suffix=($selected | ForEach-Object {if($_ -ceq 'Preferences local'){$Local}else{$Global}}) -join ''
 $expected=@($events|ForEach-Object {$_+$suffix})
 $actual=@(Get-Content -LiteralPath (Join-Path $outputPath $Leaf)|Where-Object {$_ -match '^(Dialogue|Comment):'})
 if(($actual -join "`n") -cne ($expected -join "`n")){throw 'Export full events differ from independent scope and Lua include-version oracle.'}
 return $s
}
function Run-Preferences {
 foreach($folder in @('preferences-base-a','preferences-base-b','preferences-include-a','preferences-include-b','preferences-autoload-new')){New-Item -ItemType Directory -Path (Join-Path $outputPath $folder) -Force | Out-Null}
 [IO.File]::WriteAllText((Join-Path $outputPath 'preferences-include-a/preference_include.lua'),"return 'include-A'")
 [IO.File]::WriteAllText((Join-Path $outputPath 'preferences-include-b/preference_include.lua'),"return 'include-B'")
 $null=Preferences-Open;Click 'prefsaccept';$null=Wait-State {param($s) !$s.preferences_open}
 $configPath=Join-Path $outputPath 'profile/user/config.json';$baselineConfig=(Read-SharedText $configPath)|ConvertFrom-Json -AsHashtable
 $original=Wait-State {param($s) !$s.busy};$s=Preferences-Open
 foreach($name in @('automationBasePath','automationIncludePath','automationAutoloadPath','automationTraceLevel','automationAutoreloadMode')){if(!$s.preferences_fields.$name.enabled){throw 'One of the five Automation controls remained read-only.'}}
 Text 'prefsautomationBasePath' 'pending-base';Text 'prefsautomationIncludePath' 'pending-include';Text 'prefsautomationAutoloadPath' 'pending-autoload';Preferences-Choice 'prefsautomationTraceLevel' 5;Preferences-Choice 'prefsautomationAutoreloadMode' 3
 $s=Wait-State {param($s) $s.preferences_fields.apply_enabled -and $s.preferences_fields.automationBasePath.text -ceq 'pending-base'};Capture 'prefsautomationBasePath'
 if((Read-SharedText $configPath|ConvertFrom-Json -AsHashtable|ConvertTo-Json -Depth 30 -Compress) -cne ($baselineConfig|ConvertTo-Json -Depth 30 -Compress)){throw 'Pending Preferences persisted configuration.'}
 Click 'prefscancel';$s=Wait-State {param($s) !$s.preferences_open};Assert-Events $s $events
 if((Read-SharedText $configPath|ConvertFrom-Json -AsHashtable|ConvertTo-Json -Depth 30 -Compress) -cne ($baselineConfig|ConvertTo-Json -Depth 30 -Compress)){throw 'Cancel changed the complete persisted configuration tree.'}
 if($s.revision -ne $original.revision -or $s.can_undo -ne $original.can_undo -or $s.can_redo -ne $original.can_redo -or $s.modified -ne $original.modified -or $s.active -ne $original.active -or ($s.selection -join ',') -cne ($original.selection -join ',') -or ($s.styles -join "`n") -cne ($original.styles -join "`n") -or ($s.video|ConvertTo-Json -Compress) -cne ($original.video|ConvertTo-Json -Compress)){throw 'Pending edits or Cancel changed source/history/selection/media.'}
 $s=Preferences-Open
 if($s.preferences_fields.apply_enabled -or $s.preferences_fields.automationBasePath.text -cne $baselineConfig.Path.Automation.Base -or $s.preferences_fields.automationIncludePath.text -cne $baselineConfig.Path.Automation.Include -or $s.preferences_fields.automationAutoloadPath.text -cne $baselineConfig.Path.Automation.Autoload -or $s.preferences_fields.automationTraceLevel.selected -ne $baselineConfig.Automation.'Trace Level' -or $s.preferences_fields.automationAutoreloadMode.selected -ne $baselineConfig.Automation.'Autoreload Mode'){throw 'Cancel/reopen did not restore each exact original field and clean pending state.'}
 Case 'AutomationFiveNativePendingCancelPreservesCompleteConfigAndSource' $s
 $baseA=Join-Path $outputPath 'preferences-base-a';$baseB=Join-Path $outputPath 'preferences-base-b';$includeA=Join-Path $outputPath 'preferences-include-a';$includeB=Join-Path $outputPath 'preferences-include-b'
 Text 'prefsautomationBasePath' $baseA;Text 'prefsautomationIncludePath' $includeA;Text 'prefsautomationAutoloadPath' 'preferences-autoload-new';Preferences-Choice 'prefsautomationTraceLevel' 5;Preferences-Choice 'prefsautomationAutoreloadMode' 0
 Click 'prefsapply';$s=Wait-State {param($s) $s.preferences_open -and !$s.preferences_fields.apply_enabled}
 $expected=$baselineConfig;$expected.Path.Automation.Base=$baseA;$expected.Path.Automation.Include=$includeA;$expected.Path.Automation.Autoload='preferences-autoload-new';$expected.Automation.'Trace Level'=5;$expected.Automation.'Autoreload Mode'=0
 $actual=(Read-SharedText $configPath)|ConvertFrom-Json -AsHashtable
 $expected|ConvertTo-Json -Depth 30|Set-Content (Join-Path $outputPath 'preferences-expected-config.json') -Encoding utf8NoBOM
 $actual|ConvertTo-Json -Depth 30|Set-Content (Join-Path $outputPath 'preferences-actual-config.json') -Encoding utf8NoBOM
 if(($actual|ConvertTo-Json -Depth 30 -Compress) -cne ($expected|ConvertTo-Json -Depth 30 -Compress)){throw 'Automation Apply changed outside exact five existing keys.'}
 if($s.scripts.Count -ne 1){throw 'Autoload Apply unexpectedly rescanned the constructor-cached collection.'}
 Case 'AutomationApplyExactFiveKeysDoesNotReloadExistingScripts' $s;Click 'prefscancel';$null=Wait-State {param($s) !$s.preferences_open}
 Preferences-WriteLua 'autoload/preferences-global.lua' 'global' 'G1';Preferences-WriteLua 'preferences-base-a/preferences-local.lua' 'local' 'L1';Preferences-WriteLua 'preferences-base-b/preferences-local.lua' 'local' 'LB'
 $before=$s.completed;Click 'rescan';$s=Finish-Command $before;if($s.scripts.Count -ne 2){throw 'Current Rescan did not preserve wx constructor-cached autoload directory.'}
 Case 'AutoloadApplyCurrentRescanUsesOriginalDirectory' $s
 Click 'manager';$null=Wait-State {param($s) $s.manager_open};$s=Add-Script 'preferences-base-a/preferences-local.lua';Click 'close';$s=Wait-State {param($s) !$s.manager_open -and $s.scripts.Count -eq 3}
 if($s.references -cne '$preferences-local.lua'){throw 'Base path Apply did not affect actual local reference serialization.'}
 Case 'BasePathApplyUsedByActualLocalReferenceSerialization' $s
 $null=Preferences-Open;Text 'prefsautomationIncludePath' $includeB;Click 'prefsaccept';$s=Wait-State {param($s) !$s.preferences_open}
 $s=Preferences-Export 'preferences-mode-0.ass' '|local:L1:include-A' '|global:G1:include-A';Case 'AutoreloadNonePreservesActualOldLuaAndIncludeSnapshots' $s
 foreach($mode in @(0,1)) {
  $null=Preferences-Mode $mode;Text 'start' '0:00:01.10';$draft=Wait-State {param($s) $s.draft -and $s.timing_start -ceq '0:00:01.10'}
  Click 'export';$null=Wait-State {param($s) $s.export_open};Click 'exportcancel';$s=Wait-State {param($s) !$s.export_open}
  Assert-Events $s $events
  if(!$s.draft -or $s.timing_start -cne '0:00:01.10' -or $s.revision -ne $draft.revision -or $s.can_undo -ne $draft.can_undo -or $s.can_redo -ne $draft.can_redo -or $s.modified -ne $draft.modified -or $s.active -ne $draft.active -or ($s.selection -join ',') -cne ($draft.selection -join ',') -or ($s.video|ConvertTo-Json -Compress) -cne ($draft.video|ConvertTo-Json -Compress)){throw 'Export reload or Cancel altered exact valid timing draft/source/history/media.'}
  Case ('ExportMode'+$mode+'CancelPreservesActualValidTimingDraft') $s
  Key 'start' 'Ctrl+Shift+D';$s=Wait-State {param($s) !$s.draft -and $s.timing_start -ceq '0:00:02.00'}
 }
 $null=Preferences-Mode 1;Text 'layer' '-';$invalid=Wait-State {param($s) $s.layer_input -ceq '-'}
 $counterPath=Join-Path $outputPath 'preferences-load-local.txt';$counter=[IO.File]::ReadAllBytes($counterPath);$before=$invalid.completed
 Click 'export';$s=Finish-Command $before
 if($s.export_open -or $s.layer_input -cne '-' -or $s.revision -ne $invalid.revision -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($counterPath)) -cne [Convert]::ToBase64String($counter)){throw 'Invalid metadata input opened Export/reloaded Lua or changed draft/source.'}
 Assert-Events $s $events;Case 'InvalidMetadataDraftRejectsExportBeforeActualLuaLoadSideEffect' $s
  Text 'layer' '0';$s=Wait-State {param($s) $s.layer_input -ceq '0' -and !$s.draft};Assert-Events $s $events
 if($s.revision -ne $invalid.revision -or $s.modified -ne $invalid.modified -or $s.can_undo -ne $invalid.can_undo -or $s.can_redo -ne $invalid.can_redo -or $s.active -ne $invalid.active -or ($s.selection -join ',') -cne ($invalid.selection -join ',') -or ($s.styles -join "`n") -cne ($invalid.styles -join "`n") -or ($s.video|ConvertTo-Json -Compress) -cne ($invalid.video|ConvertTo-Json -Compress) -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($counterPath)) -cne [Convert]::ToBase64String($counter)){throw 'Restoring the committed Layer text published source/history/media or initialized Lua.'}
 Case 'InvalidMetadataRepairRestoresExactSourceWithoutBulkCommit' $s
 Preferences-WriteLua 'autoload/preferences-global.lua' 'global' 'G2';Preferences-WriteLua 'preferences-base-a/preferences-local.lua' 'local' 'L2'
 $null=Preferences-Mode 1;$s=Preferences-Export 'preferences-mode-1.ass' '|local:L2:include-B' '|global:G1:include-A';Case 'AutoreloadLocalUsesNewLuaIncludeAndKeepsActualGlobalVersion' $s
 Preferences-WriteLua 'autoload/preferences-global.lua' 'global' 'G3';Preferences-WriteLua 'preferences-base-a/preferences-local.lua' 'local' 'L3'
 $null=Preferences-Mode 2;$s=Preferences-Export 'preferences-mode-2.ass' '|local:L2:include-B' '|global:G3:include-B';Case 'AutoreloadGlobalUsesNewLuaAndKeepsActualLocalVersion' $s
 Preferences-WriteLua 'autoload/preferences-global.lua' 'global' 'G4';Preferences-WriteLua 'preferences-base-a/preferences-local.lua' 'local' 'L4'
 $null=Preferences-Mode 3;$s=Preferences-Export 'preferences-mode-3.ass' '|local:L4:include-B' '|global:G4:include-B';Case 'AutoreloadAllRunsBothActualNewLuaVersions' $s
 $null=Preferences-Open;Text 'prefsautomationBasePath' $baseB;Preferences-Choice 'prefsautomationAutoreloadMode' 1;Click 'prefsaccept';$s=Wait-State {param($s) !$s.preferences_open}
 $s=Preferences-Export 'preferences-base-b.ass' '|local:LB:include-B' '|global:G4:include-B';Case 'BasePathApplyUsedBySubtitleLocalReloadWithoutRestart' $s
 $null=Preferences-Mode 3;Preferences-WriteLua 'autoload/preferences-global.lua' 'global' 'G5'
 $globalCounterPath=Join-Path $outputPath 'preferences-load-global.txt';$globalCounter=[IO.File]::ReadAllBytes($globalCounterPath)
 [IO.File]::WriteAllText((Join-Path $outputPath 'preferences-base-b/preferences-local.lua'),"error('PREFERENCE RELOAD FAILURE')")
 $before=$s.completed;Click 'export';$s=Wait-State {param($s) $s.message_open -and $s.message_text -match 'PREFERENCE RELOAD FAILURE'};Capture 'messageOK';Key 'messageOK' 'Enter';$null=Wait-State {param($s) !$s.message_open};$s=Finish-Command $before
 if($s.export_open -or @($s.scripts|Where-Object {-not $_.loaded}).Count -ne 1 -or @($s.macros|Where-Object name -ceq 'Preferences trace').Count){throw 'Failed local reload opened Export or retained old local features.'}
 Assert-Events $s $events;Case 'ExportReloadFailureShowsActualDiagnosticAndRetiresOldFeatures' $s
 if([Convert]::ToBase64String([IO.File]::ReadAllBytes($globalCounterPath)) -cne [Convert]::ToBase64String($globalCounter)){throw 'All-mode local failure initialized the later global scope.'}
 Case 'AutoreloadAllLocalFailureShortCircuitsActualGlobalInitialization' $s
 Preferences-WriteLua 'preferences-base-b/preferences-local.lua' 'local' 'RECOVERED';$null=Preferences-Mode 1
 $s=Preferences-Export 'preferences-recovered.ass' '|local:RECOVERED:include-B' '|global:G4:include-B';Case 'ExportReloadAfterRepairRunsActualRecoveredLua' $s
 $null=Preferences-Mode 2
 [IO.File]::WriteAllText((Join-Path $outputPath 'autoload/preferences-global.lua'),"error('PREFERENCE GLOBAL RELOAD FAILURE')")
 $before=$s.completed;Click 'export';$s=Wait-State {param($s) $s.message_open -and $s.message_text -match 'PREFERENCE GLOBAL RELOAD FAILURE'};Capture 'messageOK';Key 'messageOK' 'Enter';$null=Wait-State {param($s) !$s.message_open};$s=Finish-Command $before
 if($s.export_open -or @($s.scripts|Where-Object {-not $_.loaded}).Count -ne 1 -or @($s.scripts|Where-Object {-not $_.loaded -and $_.global}).Count -ne 1){throw 'Failed global reload opened Export or lost its actual failure diagnostic.'}
 Assert-Events $s $events;Case 'AutoreloadGlobalFailureShowsActualDiagnosticAndBlocksExport' $s
 Preferences-WriteLua 'autoload/preferences-global.lua' 'global' 'GRECOVERED'
 $s=Preferences-Export 'preferences-global-recovered.ass' '|local:RECOVERED:include-B' '|global:GRECOVERED:include-B';Case 'AutoreloadGlobalRepairRunsActualNewLuaAndKeepsLocalVersion' $s
 foreach($level in @(1,5)){
  $null=Preferences-Open;Preferences-Choice 'prefsautomationTraceLevel' $level;Click 'prefsaccept';$s=Wait-State {param($s) !$s.preferences_open}
  Click 'automationMenu';$null=Wait-State {param($s) $s.automation_menu_open -and $s.targets.'automationItem:Preferences trace'};Click 'automationItem:Preferences trace'
  $s=Wait-State {param($s) $s.busy -and $s.progress_positive -and $s.targets.progressCancel -and $s.progress_log -match 'PREFERENCE ERROR MARKER'}
  if(($s.progress_log -match 'PREFERENCE TRACE MARKER') -ne ($level -eq 5)){throw 'Actual Lua trace threshold did not use applied option.'};Capture 'progressCancel';Case ('TraceLevel'+$level+'FiltersActualLuaDiagnostics') $s;Click 'progressCancel';$s=Wait-State {param($s) !$s.busy};Assert-Events $s $events
 }
 Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/automation-native.lua.in' -Destination (Join-Path $outputPath 'preferences-autoload-new/new-path.lua')
 Copy-Item -LiteralPath $configPath -Destination (Join-Path $outputPath 'preferences-restart-config.json')
 $before=$s.completed;$generation=$s.workspace_generation;Click 'newworkspace';$s=Wait-State {param($s) $s.workspace_generation -gt $generation -and $s.initialized -and !$s.busy -and $s.scripts.Count -eq 1 -and $s.completed -gt $before}
 if($s.scripts[0].filename -cne 'new-path.lua' -or !$s.scripts[0].loaded -or !$s.scripts[0].global){throw 'New Workspace did not load actual scripts from applied autoload path.'}
 $before=$s.completed;Click 'Native defaults';$s=Wait-State {param($s) $s.parameter_open -and $s.fields.default -ceq 'default Ω'};Capture 'default';Key 'default' 'ESC';$s=Finish-Command $before;Assert-Events $s $events
 Case 'AutoloadAppliedPathUsedByNewWorkspaceAndActualLuaDialog' $s
 $null=Preferences-Open;Click 'prefsrestore';$null=Wait-State {param($s) $s.message_open};Click 'messageNo';$s=Wait-State {param($s) !$s.message_open -and $s.preferences_open};if($s.preferences_fields.automationBasePath.text -cne $baseB){throw 'Restore No changed applied values.'}
 Case 'AutomationRestoreNoPreservesAppliedValues' $s
 Click 'prefsrestore';$null=Wait-State {param($s) $s.message_open};Click 'messageYes';$s=Wait-State {param($s) !$s.message_open -and $s.preferences_open -and !$s.preferences_fields.apply_enabled -and $s.preferences_fields.automationTraceLevel.selected -eq 3 -and $s.preferences_fields.automationAutoreloadMode.selected -eq 1};Capture 'prefsautomationAutoreloadMode';Case 'AutomationRestoreYesRestoresOriginalDefaults' $s;Click 'prefscancel';$s=Wait-State {param($s) !$s.preferences_open};Assert-Events $s $events
}
try {
 $session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
  if($Suite -eq 'startup') {
  $s=Wait-State {param($s) $s.events.Count -eq 3 -and $s.message_open -and $s.message_text -match 'fixture load failure Ω' -and $null -ne $s.targets.messageOK}
  Case 'BrokenAutoloadStartupFullActualLuaDiagnostic' $s;Capture 'messageOK'; $s=Dismiss-Message; $s=Wait-State {param($s) $s.initialized -and $s.owner_enabled -and $s.scripts.Count -eq 2 -and !$s.busy}
  Case 'BrokenAutoloadStartupOwnerReadyAndRealDiagnostic' $s
 } else { $s=Wait-State {param($s) $s.initialized -and $s.owner_enabled -and $s.events.Count -eq 3 -and $s.scripts.Count -eq 1 -and !$s.busy} }
 $events=@(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/automation-ass.ass.in' | Where-Object {$_ -match '^(Dialogue|Comment):'})
 Assert-Events $s $events
 if($Suite -notin @('startup','export','media','quit','preferences')) {
  $before=$s.completed
  Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/automation-failed.lua.in' -Destination (Join-Path $outputPath 'autoload/failed.lua')
  Click 'rescan';$failure=Wait-State {param($s) $s.message_open -and $s.message_text -match 'fixture load failure Ω'}
  Case 'RegistryActualFailedLuaDiagnostic' $failure;$s=Dismiss-Message;$s=Finish-Command $before
 }
 if($Suite -notin @('export','media','quit','preferences')) {
  Remove-Item -LiteralPath (Join-Path $outputPath 'autoload/failed.lua')
  if(@($s.scripts|Where-Object loaded).Count -ne 1 -or @($s.scripts|Where-Object {-not $_.loaded}).Count -ne 1){throw 'Real factory must preserve loaded and failed global entries.'}
  $s=Refresh-AutomationMenu
 $success=@($s.macros|Where-Object name -ceq 'Native success')[0]
  if($success.enabled -or $success.checked){throw 'Real Lua validate/checked callbacks ignored initial single dialogue selection.'}
  Case 'RegistryLoadedFailedAndDynamicValidation' $s
 }
 if($Suite -eq 'quit') {
  Click 'grid';Key 'grid' 'Ctrl+Home';Key 'grid' 'Shift+Down'
  $baseline=Wait-State {param($s) ($s.selection -join ',') -ceq '0,1' -and $s.active -eq 1}
  Assert-Events $baseline $events
  Case 'AutomationModalQuitPristineDocumentBaseline' $baseline
  Click 'Native parameters';$null=Wait-State {param($s) $s.parameter_open -and !$s.owner_enabled}
  Text 'single' 'quit pending Ω😀'
  $modal=Wait-State {param($s) $s.parameter_open -and $s.busy -and $s.fields.single -ceq 'quit pending Ω😀'}
  Assert-Events $modal $events
  Case 'AutomationModalQuitRealPendingParameterInput' $modal
  $target=$modal.targets.single;$handle=[long]$target.window_handle
  $owned=@($session.Windows()|Where-Object {$_.Visible -and $_.Text -ceq $target.window_title -and $_.Handle -eq $handle})
  if($owned.Count -ne 1){throw 'WM_QUIT target is not unique in the owned private desktop inventory.'}
  $pidExpected=$session.Process.Id
  $thread=[OwnedAutomationClose]::PostOwnedQuit($handle,$pidExpected,$target.window_title)
  [ordered]@{action='WM_QUIT';message=18;window_handle=$handle;window_title=$target.window_title;expected_process_id=$pidExpected;ui_thread=$thread;owned_private_desktop=$true;posts=1}|ConvertTo-Json -Compress|Set-Content -LiteralPath (Join-Path $outputPath 'native-quit.json') -Encoding utf8NoBOM
  $exit=$session.WaitForExit(5000)
  if($exit -ne 0){throw 'Terminal modal quit did not exit normally; inspect native-quit and final document evidence, including the known upstream SDK Stop WM_QUIT boundary.'}
  $fixture=Read-SharedText (Join-Path $outputPath 'fixture-result.txt');if(!$fixture.StartsWith('STATUS passed',[StringComparison]::Ordinal)){throw $fixture}
  $final=(Read-SharedText (Join-Path $outputPath 'quit-final-document.json'))|ConvertFrom-Json
  Assert-Events $final $events
  if(!$final.has_document -or $final.revision -ne $baseline.revision -or $final.active -ne $baseline.active -or ($final.selection -join ',') -cne ($baseline.selection -join ',') -or $final.can_undo -ne $baseline.can_undo -or $final.can_redo -ne $baseline.can_redo -or $final.modified -ne $baseline.modified -or ($final.styles -join "`n") -cne ($baseline.styles -join "`n")){throw 'Terminal modal quit published subtitles, styles, selection or history.'}
  $actual=@(Get-Content -LiteralPath (Join-Path $outputPath 'quit-final.ass')|Where-Object {$_ -match '^(Dialogue|Comment):'})
  if(($actual -join "`n") -cne ($events -join "`n")){throw 'Terminal quit saved ASS differs from the independent complete event oracle.'}
  Case 'AutomationModalQuitNormalExitWithoutPublication' $final

 $result.status='passed';$result.normal_exit=$true
  return
 }
 Capture 'body'
 Click 'grid'; Key 'grid' 'Ctrl+Home'; Key 'grid' 'Shift+Down'
 $s=Wait-State {param($s) ($s.selection -join ',') -ceq '0,1' -and $s.active -eq 1}
 if($Suite -eq 'macro') {
  $s=Wait-State {param($s) ($s.selection -join ',') -ceq '0,1' -and !$s.automation_menu_open -and $s.macro_button.enabled -and $s.macro_button.checked}
  $null=Request 'Controls'
  Assert-Events $s $events
  Case 'CommandBarMacroValidatesSelectionBeforeOpeningAutomationMenu' $s
  if ($s.macro_button.help -cne 'Select two rows with active comment' -or $s.no_help_macro_tooltip -cne 'automation/lua/native/Native noop') {
    throw "Unexpected Commands Bar macro tooltips. Help: '$($s.macro_button.help)'. Fallback: '$($s.no_help_macro_tooltip)'."
  }
  Case 'CommandBarMacroTooltipsUseDescriptionOrCommandId' $s
 }
 $s=Refresh-AutomationMenu
 $s=Wait-State {param($s) ($s.selection -join ',') -ceq '0,1' -and $s.active -eq 1 -and @($s.macros|Where-Object name -ceq 'Native success')[0].enabled -and @($s.macros|Where-Object name -ceq 'Native success')[0].checked}
 Case 'DynamicValidationCheckedWithActiveComment' $s
 if($Suite -eq 'preferences') { Run-Preferences }
 if($Suite -eq 'external-changes') {
  $baseline=$s; $before=$s.completed; Click 'Native progress'
  $s=Wait-State {param($s) $s.busy -and $s.progress_positive -and $s.targets.progressCancel}; Assert-Events $s $events
  $source=Join-Path $outputPath 'input.ass'; $raw=[IO.File]::ReadAllText($source)
  $externalEvent=($events[0] -split ',',10)[0..8] -join ','; $externalEvent+=',External author during actual Lua progress Ω😀'
  $external=$raw.Replace($events[0],$externalEvent); $stage=$source+'.external'
  [IO.File]::WriteAllText($stage,$external,[Text.UTF8Encoding]::new($false)); [IO.File]::Replace($stage,$source,[NullString]::Value)
  $externalBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($source)); $deadline=[Diagnostics.Stopwatch]::StartNew()
  do {
   Check-Process; $s=Wait-State {param($s) $s.busy -and $s.progress_positive}; Assert-Events $s $events
   if($s.message_open -or $s.revision -ne $baseline.revision -or $s.can_undo -ne $baseline.can_undo -or $s.can_redo -ne $baseline.can_redo -or $s.modified -ne $baseline.modified -or ($s.selection -join ',') -cne ($baseline.selection -join ',') -or $s.active -ne $baseline.active){throw 'External change during real Lua execution prompted or published staged document/history changes.'}
   Start-Sleep -Milliseconds 25
  } while($deadline.Elapsed.TotalMilliseconds -lt 650)
  Capture 'progressCancel'; Case 'ExternalChangeDuringActualLuaBusyDefersWithoutStagedPublication' $s
  Click 'progressCancel'; $s=Finish-Command $before; Assert-Events $s $events
  if($s.revision -ne $baseline.revision -or $s.can_undo -ne $baseline.can_undo -or $s.can_redo -ne $baseline.can_redo -or $s.modified -ne $baseline.modified){throw 'Cancelling actual Lua worker published staged changes before external reload decision.'}
  Case 'ActualLuaCancelRollsBackBeforeDeferredExternalDecision' $s
  $s=Wait-State {param($s) !$s.busy -and $s.message_open -and $s.targets.messageNo -and $s.targets.messageYes -and $s.message_text.Contains('Subtitle file changed') -and $s.message_text.Contains('Do you want to reload it?')}
  Assert-Events $s $events; Capture 'messageNo'; Case 'DeferredExternalReloadAppearsOnlyAfterActualLuaCancel' $s
  Click 'messageNo'; $s=Wait-State {param($s) !$s.message_open -and !$s.busy}; Assert-Events $s $events
  $deadline=[Diagnostics.Stopwatch]::StartNew()
  do {
   Check-Process; $s=Wait-State {param($s) !$s.busy}; Assert-Events $s $events
   if($s.message_open -or $s.revision -ne $baseline.revision -or $s.can_undo -ne $baseline.can_undo -or $s.can_redo -ne $baseline.can_redo -or $s.modified -ne $baseline.modified -or ($s.selection -join ',') -cne ($baseline.selection -join ',') -or $s.active -ne $baseline.active -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($source)) -cne $externalBytes){throw 'Declined deferred external reload changed original memory, dirty history, selection, external author bytes or repeated same hash prompt.'}
   Start-Sleep -Milliseconds 25
  } while($deadline.Elapsed.TotalMilliseconds -lt 900)
  Capture 'body'; Case 'DeferredExternalReloadNoPreservesMemoryAndAcknowledgesSameHash' $s
  [IO.File]::WriteAllText((Join-Path $outputPath 'external-author-during-lua.ass'),$external)
 }
 if($Suite -in @('all','macro','startup')) {
 $before=$s.completed; Click 'Native success'; $s=Finish-Command $before
 $final=@(($events[0]+'|one|two|final'),($events[1]+'|one|two|final'),($events[2]))
 Assert-Events $s $final
 if(($s.selection -join ',') -cne '1' -or $s.active -ne 1 -or !$s.can_undo){throw 'Lua macro returned selection/active/history incorrectly.'}
 Case 'MacroSuccessPreservesCommentUnicodeMetadataAndFinalSelection' $s
 foreach($suffix in @('|one|two','|one','')) { Click 'undo'; $expected=@(($events[0]+$suffix),($events[1]+$suffix),($events[2])); $s=Wait-State {param($s) ($s.events -join "`n") -ceq ($expected -join "`n")}; Assert-Events $s $expected }
 if($s.can_undo -or ($s.selection -join ',') -cne '0,1' -or $s.active -ne 1){throw 'Three undo boundaries did not restore exact history baseline and multi-selection.'}
 Case 'TwoExplicitUndoPointsAndFinalCommitUndoBaseline' $s
 foreach($suffix in @('|one','|one|two','|one|two|final')) { Click 'redo'; $expected=@(($events[0]+$suffix),($events[1]+$suffix),($events[2])); $s=Wait-State {param($s) ($s.events -join "`n") -ceq ($expected -join "`n")}; Assert-Events $s $expected }
 Case 'ThreeRedoBoundariesRestoreExactFinalEvents' $s
 1..3|ForEach-Object {Click 'undo'; $null=Wait-State {param($s) !$s.busy}}
 $s=Wait-State {param($s) !$s.can_undo}; Assert-Events $s $events
 foreach($macro in @('Native noop','Native cancel','Native error','Native nil error')) {
  $revision=$s.revision; $before=$s.completed; Click $macro
    if($macro -in @('Native error','Native nil error')) {
   $failure=Wait-State {param($s) $null -ne $s.targets.progressClose -and $s.progress_log.Length -gt 0}
   if($macro -eq 'Native error' -and $failure.progress_log -notmatch 'fixture runtime failure Ω'){throw 'Actual Lua error did not reach native progress log.'}
   Case ($macro.Replace(' ','')+'ActualLuaErrorLog') $failure; Click 'progressClose'
  }
  $s=Finish-Command $before; Assert-Events $s $events
  if($s.revision -ne $revision -or $s.can_undo -or ($s.selection -join ',') -cne '0,1' -or $s.active -ne 1){throw "Rollback/noop changed publication or history: $macro"}
  Case ($macro.Replace(' ','')+'NoStagedPublication') $s
 }
 if($Suite -in @('all','macro')) {
  Click 'load';$null=Wait-State {param($s) $s.file_open -and $null -ne $s.targets.filefilename}
  Text 'filefilename' (Join-Path $outputPath 'no-styles.ass');Click 'fileOpen'
  $s=Wait-State {param($s) !$s.loading -and !$s.busy -and $s.document_file -ceq 'no-styles.ass' -and $s.styles.Count -eq 0}
  Assert-Events $s $events
  Click 'grid';Key 'grid' 'Ctrl+Home';Key 'grid' 'Shift+Down'
  $s=Wait-State {param($s) ($s.selection -join ',') -ceq '0,1' -and $s.active -eq 1}
  if($s.styles.Count -ne 0 -or $s.can_undo -or $s.can_redo){throw 'Actual no-style ASS did not load a pristine empty-style history baseline.'}
  Case 'NativeNoStylesAssLoadsWithoutDefaultStyle' $s
  foreach($macro in @('Native noop','Native cancel')) {
   $baseline=$s;$before=$s.completed;Click $macro;$s=Finish-Command $before
   Assert-Events $s $events
   if($s.styles.Count -ne 0 -or $s.revision -ne $baseline.revision -or ($s.selection -join ',') -cne ($baseline.selection -join ',') -or $s.active -ne $baseline.active -or $s.can_undo -ne $baseline.can_undo -or $s.can_redo -ne $baseline.can_redo -or $s.modified -ne $baseline.modified){throw "Real Lua $macro changed empty Styles, events, revision, selection or history through EnsureHistory."}
   Case $(if($macro -eq 'Native noop'){'NativeLuaNoopPreservesEmptyStylesThroughEnsureHistory'}else{'NativeLuaCancelPreservesEmptyStylesThroughEnsureHistory'}) $s
  }
  Capture 'body'
  Click 'load';$null=Wait-State {param($s) $s.file_open -and $null -ne $s.targets.filefilename}
  Text 'filefilename' (Join-Path $outputPath 'input.ass');Click 'fileOpen'
  $s=Wait-State {param($s) !$s.loading -and !$s.busy -and $s.document_file -ceq 'input.ass' -and $s.styles.Count -eq 1}
  Assert-Events $s $events
  Click 'grid';Key 'grid' 'Ctrl+Home';Key 'grid' 'Shift+Down'
  $s=Wait-State {param($s) ($s.selection -join ',') -ceq '0,1' -and $s.active -eq 1}
  $s=Refresh-AutomationMenu
  $s=Wait-State {param($s) ($s.selection -join ',') -ceq '0,1' -and $s.active -eq 1 -and @($s.macros|Where-Object name -ceq 'Native success')[0].enabled}
  if($s.can_undo -or $s.can_redo){throw 'Restoring the regular ASS retained no-style scenario history.'}
  Case 'RegularAssRestoredAfterEmptyStyleHistoryChecks' $s
 }
  $revision=$s.revision; $before=$s.completed; Click 'Native progress'
 $s=Wait-State {param($s) $s.busy -and $s.progress_positive -and $null -ne $s.targets.progressCancel}
 if($Suite -eq 'macro' -and $s.automation_toolbar_enabled){throw 'Automation Manager toolbar stayed enabled during a running macro.'}
 Capture 'progressCancel'; Click 'progressCancel'; $s=Finish-Command $before; Assert-Events $s $events
 if($Suite -eq 'macro') {
  $s=Wait-State {param($s) !$s.busy -and $s.completed -gt $before -and $s.automation_toolbar_enabled}
  $null=Request 'Controls'
  Case 'AutomationToolbarRecoversAfterMacroCancellation' $s
 }
 if($s.revision -ne $revision -or $s.can_undo){throw 'Positive progress cancellation published staged Lua changes.'}
 Case 'RealPositiveProgressCancelNoStagedPublication' $s
 $before=$s.completed; Click 'Native chooser'
  foreach($kind in @('open','save')) { $dialog=Wait-State {param($s) $s.file_open -and $null -ne $s.targets.fileCancel}; $returns=$dialog.file_returned; Capture 'fileCancel'; Click 'fileCancel'; $null=Wait-State {param($s) $s.file_returned -gt $returns} }
 $s=Finish-Command $before; Assert-Events $s $events
 Case 'LuaFileOpenAndSaveNativeChooserCancellation' $s
 $baseline=$s
 if($baseline.timing_start -cne '0:00:02.00'){throw 'Active comment did not retain the source fixture original start before timing draft edit.'}
 Text 'start' '0:00:01.10';$s=Wait-State {param($s) $s.draft -and $s.timing_start -ceq '0:00:01.10'}
 Assert-Events $s $events
 if($s.revision -ne $baseline.revision -or $s.can_undo -ne $baseline.can_undo -or $s.can_redo -ne $baseline.can_redo -or $s.modified -ne $baseline.modified){throw 'Staging valid pending timing input published document/history changes.'}
 Case 'OwnerTimingDraftHasValidPendingInputWithoutPublication' $s
 $before=$s.completed;Click 'Native success';$s=Finish-Command $before
 Assert-Events $s $events
 if($s.revision -ne $baseline.revision -or !$s.draft -or $s.timing_start -cne '0:00:01.10' -or $s.can_undo -ne $baseline.can_undo -or $s.can_redo -ne $baseline.can_redo -or $s.modified -ne $baseline.modified -or ($s.selection -join ',') -cne ($baseline.selection -join ',') -or $s.active -ne $baseline.active){throw 'Owner draft guard allowed Lua publication, altered history/selection or discarded exact pending timing input.'}
 Case 'OwnerTimingDraftGuardPreservesDocumentAndDraft' $s
 Key 'start' 'Ctrl+Shift+D';$s=Wait-State {param($s) !$s.draft -and $s.timing_start -ceq '0:00:02.00'}
 Assert-Events $s $events
 if($s.revision -ne $baseline.revision -or $s.can_undo -ne $baseline.can_undo -or $s.can_redo -ne $baseline.can_redo -or $s.modified -ne $baseline.modified){throw 'Explicit draft Discard changed original document or history.'}
 Case 'OwnerTimingDraftDiscardRestoresOriginalStart' $s
 }
 if($Suite -in @('all','dialog')) {
 foreach($method in @('custom-button','escape','wm-close')) {
  $before=$s.completed; Click 'Native parameters'; $s=Wait-State {param($s) $s.parameter_open -and !$s.owner_enabled}
  Capture 'single'
  Text 'single' 'discarded Ω😀'
  if($method -eq 'custom-button'){Click 'button1'}elseif($method -eq 'escape'){Key 'single' 'ESC'}else{Close-OwnedParameter 'single'}
  $s=Finish-Command $before; Assert-Events $s $events
  if($s.parameter_open -or $s.can_undo){throw 'Parameter cancellation published staged changes.'}
  Case ('ParameterCancel-'+$method) $s
 }
 $before=$s.completed;Click 'Native parameters';$s=Wait-State {param($s) $s.parameter_open -and $s.fields.choice -ceq 'unmatched Ω'}
 Click 'choice';$null=Wait-State {param($s) $s.choice_popup_open -and $null -ne $s.targets.choiceSecond}
 Capture 'choiceSecond';Click 'choiceSecond'
 $s=Wait-State {param($s) $s.parameter_open -and !$s.choice_popup_open -and $s.fields.choice -ceq 'second'}
 Click 'button0';$s=Finish-Command $before
 $dropdownSuffix='|café Ω😀|first~second|7|0.2|second|true|#123456|#78563412'
 $dropdownEvents=@(($events[0]+$dropdownSuffix),($events[1]+$dropdownSuffix),($events[2]));Assert-Events $s $dropdownEvents
 if(($s.selection -join ',') -cne '0,1' -or $s.active -ne 1 -or !$s.can_undo){throw 'Actual parameter popup selection changed source selection or failed to publish Lua result history.'}
 Case 'ParameterNativeDropdownSelectionPublishesExactLuaAssResult' $s
 Click 'undo';$s=Wait-State {param($s) !$s.can_undo};Assert-Events $s $events
 Case 'ParameterNativeDropdownUndoRestoresBaseline' $s
 $before=$s.completed; Click 'Native parameters'; $s=Wait-State {param($s) $s.parameter_open}
 if($s.fields.single -cne 'café Ω😀' -or $s.fields.decimal -cne '0.2' -or $s.fields.integer -cne '7' -or $s.fields.choice -cne 'unmatched Ω'){throw 'Lua dialog native initial values lost Unicode, numeric precision or unmatched dropdown.'}
 Text 'integer' '-'; $s=Wait-State {param($s) $s.fields.integer -ceq '-' -and !$s.fields.accept_enabled}
 Click 'integerUp'; $s=Wait-State {param($s) $s.fields.integer -ceq '-' -and !$s.fields.accept_enabled}
 Text 'integer' '11'
 Text 'decimal' 'NaN'; $s=Wait-State {param($s) $s.fields.decimal -ceq 'NaN' -and !$s.fields.accept_enabled}
 Click 'decimalUp'; $s=Wait-State {param($s) $s.fields.decimal -ceq 'NaN' -and !$s.fields.accept_enabled}
 Text 'decimal' '0.2'; Click 'decimalUp'; $s=Wait-State {param($s) $s.fields.decimal -ceq '0.3'}
 Text 'decimal' '1.234'; Click 'decimalUp'; $s=Wait-State {param($s) $s.fields.decimal -ceq '1.334'}
 Text 'decimal' '2e-1'; Click 'decimalUp'; $s=Wait-State {param($s) $s.fields.decimal -ceq '0.3'}
 Text 'decimal' '0.123456789012345'; $s=Wait-State {param($s) $s.fields.decimal -ceq '0.123456789012345' -and $s.fields.accept_enabled}
 Case 'NumericRawInvalidBlocksSubmitAndStepsPrecisionPreserved' $s
 Text 'single' 'accepted Ω😀';Text 'multi' 'alpha';Key 'multi' 'Enter'
 $null=Wait-State {param($s) $s.parameter_open -and $s.fields.multi -ceq "alpha`r`n"}
 $multiline=Resolve-Target 'multi';$null=Request 'IO' $multiline.id '!Type:beta'
 $s=Wait-State {param($s) $s.parameter_open -and $s.fields.multi -ceq "alpha`r`nbeta"}
 Case 'ParameterNativeMultilineInputRetainsBothLogicalLines' $s
 Click 'check'
 Click 'rgb'; $null=Wait-State {param($s) $null -ne $s.targets.colorHtml}; Text 'colorHtml' '#102030'; Click 'colorAccept'
 $s=Wait-State {param($s) $s.fields.rgb -ceq '#102030' -and $null -eq $s.targets.colorAccept}
 Click 'rgba'; $null=Wait-State {param($s) $null -ne $s.targets.colorHtml}; Text 'colorHtml' '#405060'; Text 'colorAlpha' '77'; Click 'colorAccept'
 $s=Wait-State {param($s) $null -eq $s.targets.colorAccept}
 Capture 'button0'; Click 'button0'; $s=Finish-Command $before
 $serialized='|accepted Ω😀|alpha~beta|11|0.123456789012345|unmatched Ω|false|#102030|#4050604D'
 $parameterEvents=@(($events[0]+$serialized),($events[1]+$serialized),($events[2])); Assert-Events $s $parameterEvents
 Case 'AllParameterControlsRealLuaReadbackAndSeparateRgbAlphaPicker' $s
 Click 'undo'; $s=Wait-State {param($s) !$s.can_undo}; Assert-Events $s $events
 foreach($accept in @($false,$true)) {
  $before=$s.completed; Click 'Native defaults'; $null=Wait-State {param($s) $s.parameter_open -and $null -ne $s.targets.default}
  Key 'default' $(if($accept){'Enter'}else{'ESC'}); $s=Finish-Command $before
  if($accept){$expected=@(($events[0]+'|default Ω'),($events[1]+'|default Ω'),($events[2]));Assert-Events $s $expected;Click 'undo';$s=Wait-State {param($s) !$s.can_undo}}else{Assert-Events $s $events}
  Case ('DefaultButtonRoles-'+$accept) $s
 }
 foreach($invalid in @($false,$true)) {
  $before=$s.completed; Click 'Native escape roles'; $s=Wait-State {param($s) $s.parameter_open -and $null -ne $s.targets.roleInteger}
  if($invalid){Text 'roleInteger' '-';$s=Wait-State {param($s) $s.fields.roleInteger -ceq '-' -and !$s.fields.accept_enabled}}
  Key 'roleInteger' 'ESC';$s=Finish-Command $before
  if($invalid){Assert-Events $s $events;if($s.can_undo){throw 'Invalid numeric Esc published despite mapped No/Close role.'}}
  else{$expected=@(($events[0]+'|role:No Ω:7'),($events[1]+'|role:No Ω:7'),($events[2]));Assert-Events $s $expected;Click 'undo';$s=Wait-State {param($s) !$s.can_undo}}
  Case ('MappedCloseNoRolesEscape-'+$invalid) $s
 }
 }
 if($Suite -in @('all','manager')) {
 Click 'manager'; $s=Wait-State {param($s) $s.manager_open -and !$s.owner_enabled}
  Capture 'scripts'; Click 'scripts'; Key 'scripts' 'Home';
 $nativeIndex=0; while($nativeIndex -lt $s.scripts.Count -and !($s.scripts[$nativeIndex].global -and $s.scripts[$nativeIndex].loaded)){Key 'scripts' 'Down';$nativeIndex++} $s=Wait-State {param($s) !$s.targets.remove.enabled -and $s.targets.info.enabled}
 Click 'info'; $s=Wait-State {param($s) $s.info.Length -gt 0 -and $null -ne $s.targets.infoClose}
 if($s.info -notmatch 'E2E fixture' -or $s.info -notmatch '1.0'){throw 'Selected global script Show Info omitted actual Lua metadata.'}
 Capture 'infoClose'; Click 'infoClose'; $null=Wait-State {param($s) $null -eq $s.targets.infoClose}
 if(@($s.manager_filename_texts).Count -ne 2 -or (@($s.manager_filename_texts|Sort-Object) -join ',') -cne 'failed.lua,native.lua'){throw 'Actual manager ListView Filename column did not show the two literal leaf names.'}
 Case 'ManagerSelectedInfoAndGlobalRemoveBlocked' $s
 $s=Add-Script 'autoload/native.lua';$s=Dismiss-Message
 if($s.scripts.Count -ne 2 -or @($s.scripts|Where-Object {-not $_.global}).Count -ne 0){throw 'Adding the same fullfile as a global script changed the registry.'}
 Case 'ManagerSameGlobalFullfileAddRejected' $s
 $s=Add-Script 'local/native.lua'
 if($s.scripts.Count -ne 3 -or @($s.scripts|Where-Object {-not $_.global -and $_.loaded}).Count -ne 1){throw 'Native Add did not load local Lua alongside same basename global Lua.'}
 Case 'ManagerLocalAddBesideGlobalDuplicateBasename' $s
 $s=Add-Script 'local/native.lua'; $s=Dismiss-Message
 if($s.scripts.Count -ne 3){throw 'Duplicate local Add changed registry.'}
 Case 'ManagerDuplicateLocalAddRejected' $s
 [IO.File]::WriteAllText((Join-Path $outputPath 'local/unknown.engine'),'not an Automation engine')
 $s=Add-Script 'local/unknown.engine' -Diagnostic
 $warning=Wait-State {param($s) $s.message_open -and $s.message_text -match 'File was not recognized as a script'}
 Case 'ManagerUnknownEngineActualDiagnostic' $warning;$s=Dismiss-Message;$s=Wait-State {param($s) !$s.busy}
 $unknown=@($s.scripts|Where-Object filename -ceq 'unknown.engine')
 if($s.scripts.Count -ne 4 -or $unknown.Count -ne 1 -or $unknown[0].loaded -or $unknown[0].global -or $unknown[0].description -cne 'File was not recognized as a script'){throw 'Unknown engine local entry differs from shared UnavailableScript literal contract.'}
 Case 'ManagerUnknownEngineRetainedAsUnavailableLocalEntry' $s
 Click 'scripts';Key 'scripts' 'End';Click 'remove';$s=Wait-State {param($s) !$s.busy -and $s.scripts.Count -eq 3}
 if($s.references -match 'unknown.engine'){throw 'Native Remove retained unavailable script reference.'}
 Case 'ManagerRemoveUnavailableLocalEntryUpdatesReferences' $s
 Click 'close'; $s=Wait-State {param($s) !$s.manager_open -and $s.owner_enabled}
 $before=$s.completed;Click 'Native lifecycle';$s=Finish-Command $before
 $leaf=[IO.Path]::GetFileName($outputPath);$suffix='|context:'+$leaf+':2:true'
 $contextEvents=@(($events[0]+$suffix),($events[1]+$suffix),($events[2]));Assert-Events $s $contextEvents
 Case 'FirstInvocationCapturesInitialPathActiveCommentAndMultiSelection' $s
 Click 'undo';$s=Wait-State {param($s) !$s.can_undo};Assert-Events $s $events
 $before=$s.completed; Click 'saveas'; $s=Finish-Command $before
 if($s.references -notmatch '\.\./local/native.lua' -or !(Test-Path -LiteralPath (Join-Path $outputPath 'rebased/saved.ass'))){throw 'SaveAs did not persist rebased script reference.'}
 Case 'ScriptReferenceSaveAsRebasesAndPersists' $s
 $before=$s.completed; Click 'reopen'; $s=Finish-Command $before
 if(@($s.scripts|Where-Object {-not $_.global -and $_.loaded}).Count -ne 1){throw 'Reopening saved ASS did not restore real local Lua.'}
 Case 'ScriptReferenceReopenRestoresLocalRegistry' $s
 $before=$s.completed;Click 'Native lifecycle';$s=Finish-Command $before
 $contextEvents=@(($events[0]+'|context:rebased:1:false'),($events[1]),($events[2]));Assert-Events $s $contextEvents
 Case 'SaveAsInvocationRefreshesScriptPathAndCurrentSelection' $s
 Click 'undo';$s=Wait-State {param($s) !$s.can_undo};Assert-Events $s $events
 $before=$s.completed;Click 'newworkspace';$s=Finish-Command $before
 if($s.workspace_generation -ne 2 -or !$s.retired_services_held){throw 'Second Workspace lifecycle was not actually exercised with old service retained.'}
 $s=Wait-State {param($s) @($s.macros|Where-Object name -ceq 'Native lifecycle').Count -eq 1}
 $before=$s.completed;Click 'Native lifecycle';$s=Finish-Command $before
 $contextEvents=@(($events[0]+'|context:second:1:false'),($events[1]),($events[2]));Assert-Events $s $contextEvents
 Case 'SecondWorkspaceUsesFreshServicesNotRetiredFirstOwner' $s
 Click 'undo';$s=Wait-State {param($s) !$s.can_undo};Assert-Events $s $events
 Click 'manager';$null=Wait-State {param($s) $s.manager_open};$s=Add-Script 'local/native.lua';Click 'close';$s=Wait-State {param($s) !$s.manager_open}
 Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/automation-reloaded.lua.in' -Destination (Join-Path $outputPath 'autoload/native.lua')
 Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/automation-reloaded.lua.in' -Destination (Join-Path $outputPath 'local/native.lua')
 $before=$s.completed; Click 'rescan'; $s=Finish-Command $before
 Click 'manager';$null=Wait-State {param($s) $s.manager_open};Click 'scripts';Key 'scripts' 'End';Click 'reload'
 $s=Wait-State {param($s) !$s.busy -and $s.scripts.Count -eq 2 -and @($s.scripts|Where-Object {$_.loaded -and $_.name -ceq 'Reloaded fixture'}).Count -eq 2 -and @($s.macros|Where-Object name -ceq 'Native replacement').Count -eq 1}
 $global=@($s.scripts|Where-Object global);$local=@($s.scripts|Where-Object {-not $_.global})
 if($global.Count -ne 1 -or $local.Count -ne 1 -or $global[0].filename -cne 'native.lua' -or $local[0].filename -cne 'native.lua' -or $global[0].description -cne 'Replacement actual Lua feature' -or $local[0].description -cne 'Replacement actual Lua feature' -or $global[0].version -cne '2.0' -or $local[0].version -cne '2.0'){throw 'Same-stem reload did not retain both actual loaded global/local metadata rows.'}
 $replacement=@($s.macros|Where-Object name -ceq 'Native replacement')
 if($replacement.Count -ne 1 -or $replacement[0].id -cne 'automation/lua/native/Native replacement' -or $replacement[0].help -cne 'Replacement help' -or @($s.macros|Where-Object {$_.name -like 'Native *' -and $_.name -cne 'Native replacement'}).Count -ne 0){throw 'Inherited wx same-stem collision policy did not publish exactly one replacement identity/help or retained old Native macros.'}
 Case 'RewriteLuaReloadReplacesFeaturesAndRetiresOldMacros' $s
 Case 'SameStemReloadKeepsTwoLoadedScriptsAndOneExecutableIdentity' $s
 Click 'close';$s=Wait-State {param($s) !$s.manager_open}
 Click 'grid';Key 'grid' 'Ctrl+Home';Key 'grid' 'Shift+Down';$s=Wait-State {param($s) ($s.selection -join ',') -ceq '0,1' -and $s.active -eq 1}
 Click 'automationMenu';$null=Wait-State {param($s) $s.automation_menu_open -and $null -ne $s.targets.'automationItem:Native replacement'}
 Click 'automationItem:Native replacement'
 $expected=@(($events[0]+'|replacement'),($events[1]+'|replacement'),($events[2]))
 $s=Wait-State {param($s) !$s.busy -and !$s.automation_menu_open -and ($s.events -join "`n") -ceq ($expected -join "`n")};Assert-Events $s $expected
 if(($s.selection -join ',') -cne '0,1' -or $s.active -ne 1 -or !$s.can_undo){throw 'Sole replacement native-menu Lua invocation altered selection or failed to publish real history.'}
 Case 'SameStemCollisionWinnerRunsRealLuaFromNativeMenu' $s
 Click 'undo';$s=Wait-State {param($s) !$s.can_undo};Assert-Events $s $events
  Remove-Item -LiteralPath (Join-Path $outputPath 'local/native.lua')
 $before=$s.completed;Click 'reopen'
 $warning=Wait-State {param($s) $s.message_open -and $s.message_text -match 'Automation Script referenced could not be found\.' -and $s.message_text -match 'Filename specified:' -and $s.message_text -match 'Searched relative to:' -and $s.message_text -match 'Resolved filename:'}
 Case 'MissingScriptFullNativeWarning' $warning;$s=Dismiss-Message;$s=Finish-Command $before
 $s=Wait-State {param($s) @($s.scripts|Where-Object {-not $_.global}).Count -eq 0 -and $s.references -ceq ''}
 Assert-Events $s $events;Case 'MissingScriptWarnSkipAndSerializeEmptyReferences' $s
 }
 if($Suite -eq 'export') {
  $baselineRevision=$s.revision;Click 'export';$s=Wait-State {param($s) $s.export_open -and $s.export_filters.Count -gt 0}
  Click 'exportnone'
  $index=0;while($index -lt $s.export_filters.Count -and $s.export_filters[$index].name -cne 'Native export'){$index++}
  if($index -eq $s.export_filters.Count){throw 'Real Lua export filter did not reach native Export list.'}
  $row='exportRow'+$index;Click $row;Key 'exportfilters' 'Space'
  $s=Wait-State {param($s) $s.export_fields.exportText -ceq 'export Ω' -and $s.export_filters[$index].checked}
  if(@($s.export_filters|Where-Object checked).Count -ne 1){throw 'Export selected filters other than the actual Lua fixture.'}
  Capture 'exportText';Text 'exportText' 'configured Ω😀';Text 'exportDecimal' '0.2';Click 'exportDecimalUp'
  $s=Wait-State {param($s) $s.export_fields.exportDecimal -ceq '0.3'}
  Case 'EmbeddedRealLuaExportConfigurationNativeControls' $s
  Click 'exportaccept';$null=Wait-State {param($s) $s.file_open -and $null -ne $s.targets.fileCancel};Click 'fileCancel'
  $s=Wait-State {param($s) $s.export_open -and $s.export_outcome -ceq 'save-cancelled' -and !$s.file_open}
  Assert-Events $s $events;if($s.revision -ne $baselineRevision -or $s.can_undo){throw 'Export chooser cancellation changed source/history.'}
  Case 'ExportNativeSaveChooserCancellationPreservesSource' $s
  Click 'exportaccept';$null=Wait-State {param($s) $s.file_open -and $null -ne $s.targets.filefilename};Text 'filefilename' (Join-Path $outputPath 'exported.ass');Click 'fileSave'
  $s=Wait-State {param($s) !$s.export_open -and $s.export_outcome -ceq 'exported'}
  Assert-Events $s $events;if($s.revision -ne $baselineRevision -or $s.can_undo){throw 'Real Lua export mutated source events or undo history.'}
  $leaf=[IO.Path]::GetFileName($outputPath);$suffix='|export:configured Ω😀:0.3:'+$leaf
  $expected=@(($events[0]+$suffix),($events[1]+$suffix),($events[2]+$suffix))
  $actual=@(Get-Content -LiteralPath (Join-Path $outputPath 'exported.ass')|Where-Object {$_ -match '^(Dialogue|Comment):'})
  if(($actual -join "`n") -cne ($expected -join "`n")){throw 'Actual exported full ASS events differ from independent Lua configuration/path oracle.'}
  Case 'RealLuaExportProcessesSnapshotWithConfigAndFreshScriptPath' $s
  Click 'export';$s=Wait-State {param($s) $s.export_open};Click $row
  $s=Wait-State {param($s) $s.export_fields.exportText -ceq 'configured Ω😀' -and $s.export_fields.exportDecimal -ceq '0.3'}
  Case 'AcceptedLuaExportConfigurationPersistsOnReopen' $s
  Click 'exportcancel';$s=Wait-State {param($s) !$s.export_open};Assert-Events $s $events
 }
 if($Suite -eq 'media') {
  if($s.video.loaded -or $s.video.vfr){throw 'Media mapping scenario requires an actually unloaded native video initially.'}
  $before=$s.completed;Click 'Native mappings';$s=Finish-Command $before
  $nilFrames='nil,nil,nil,nil,nil,nil,nil,nil,nil,nil,nil,nil,nil,nil';$nilTimes='nil,nil,nil,nil,nil'
  $suffix='|mapping:'+$nilFrames+':'+$nilTimes;$expected=@(($events[0]+$suffix),($events[1]+$suffix),($events[2]));Assert-Events $s $expected
  Case 'LuaFrameMappingUnloadedMediaReturnsNil' $s
  Click 'undo';$s=Wait-State {param($s) !$s.can_undo};Assert-Events $s $events
  Click 'videoopen';$null=Wait-State {param($s) $s.file_open -and $null -ne $s.targets.filefilename}
  Text 'filefilename' (Join-Path $outputPath 'automation-media.y4m');Click 'fileOpen'
  $s=Wait-State {param($s) $s.video.loaded -and !$s.video.opening -and !$s.video.frame_pending -and $s.video.drawn -and !$s.video.vfr}
  $selection=@($s.selection)
  $s=Invoke-LayoutResNotNow
  if(($s.selection -join ',') -cne ($selection -join ',') -or !$s.video.loaded -or $s.video.opening -or $s.video.frame_pending -or !$s.video.drawn -or $s.video.vfr){throw 'Declining LayoutRes changed selection or the accepted CFR video readiness.'}
  if($s.video.frames -ne 75 -or $s.video.width -ne 320 -or $s.video.height -ne 180){throw 'Actual Y4M native source did not publish the literal fixture dimensions/frame count.'}
  Assert-Events $s $events;Capture 'body';Case 'NativeY4mLoadedForLuaCfrMapping' $s
  $before=$s.completed;Click 'Native mappings';$s=Finish-Command $before
  $suffix='|mapping:0,1,1,1,2,3,3,3,5,5,5,6,6,6:20,60,100,140,180'
  $expected=@(($events[0]+$suffix),($events[1]+$suffix),($events[2]));Assert-Events $s $expected
  Case 'LuaCfrStartMappingExactAndInteriorTimes' $s
  Click 'undo';$s=Wait-State {param($s) !$s.can_undo};Assert-Events $s $events
  $timing=$s.video.timing_revision;Click 'timecodesopen';$null=Wait-State {param($s) $s.file_open -and $null -ne $s.targets.filefilename}
  Text 'filefilename' (Join-Path $outputPath 'automation-media-vfr.txt');Click 'fileOpen'
  $s=Wait-State {param($s) $s.video.loaded -and $s.video.vfr -and $s.video.timecodes -ceq 'automation-media-vfr.txt' -and $s.video.timing_revision -gt $timing -and !$s.video.frame_pending -and $s.video.drawn}
  Assert-Events $s $events;Capture 'body';Case 'NativeVfrTimecodesReplaceLoadedCfrTiming' $s
  $before=$s.completed;Click 'Native mappings';$s=Finish-Command $before
  $suffix='|mapping:0,1,1,1,2,2,2,3,3,3,4,4,4,5:20,70,140,200,240'
  $expected=@(($events[0]+$suffix),($events[1]+$suffix),($events[2]));Assert-Events $s $expected
  Case 'LuaVfrStartMappingRefreshesExistingScriptHost' $s
  Click 'undo';$s=Wait-State {param($s) !$s.can_undo};Assert-Events $s $events
  $baseline=$s;$before=$s.completed;Click 'Native mapping overflow'
  $failure=Wait-State {param($s) $null -ne $s.targets.progressClose -and $s.progress_log -match 'Frame/time conversion is outside the supported range'}
  Case 'LuaExtremeFrameMappingActualRangeErrorLog' $failure;Capture 'progressClose';Click 'progressClose';$s=Finish-Command $before
  Assert-Events $s $events
  if($s.revision -ne $baseline.revision -or $s.can_undo -ne $baseline.can_undo -or $s.can_redo -ne $baseline.can_redo -or ($s.selection -join ',') -cne ($baseline.selection -join ',') -or $s.active -ne $baseline.active){throw 'Extreme loaded-media frame mapping published staged events, selection or history.'}
  Case 'LuaExtremeFrameMappingRejectsOverflowWithoutPublication' $s
 }
 Click 'finish'; $exit=$session.WaitForExit(5000)
 if($exit -ne 0){throw 'Fixture process did not exit normally.'}
 $result.native_processes += [ordered]@{phase='initial';exit_code=$exit;process_id=$session.Process.Id;timed_out=$false}
 $fixture=Read-SharedText (Join-Path $outputPath 'fixture-result.txt'); if(!$fixture.StartsWith('STATUS passed',[StringComparison]::Ordinal)){throw $fixture}
 $actual=@(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass')|Where-Object {$_ -match '^(Dialogue|Comment):'})
 if(($actual -join "`n") -cne ($events -join "`n")){throw 'Final saved complete ASS differs from literal event oracle.'}
 if($Suite -eq 'preferences') {
  $firstOutput=$outputPath;$reopen=Join-Path $firstOutput 'reopen'
  foreach($folder in @('profile/user','profile/local','preferences-autoload-new','second','local','autoload')){New-Item -ItemType Directory -Path (Join-Path $reopen $folder) -Force | Out-Null}
  Copy-Item -LiteralPath (Join-Path $firstOutput 'preferences-restart-config.json') -Destination (Join-Path $reopen 'profile/user/config.json')
  Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/automation-ass.ass.in' -Destination (Join-Path $reopen 'input.ass')
  Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/automation-native.lua.in' -Destination (Join-Path $reopen 'preferences-autoload-new/new-path.lua')
  [IO.File]::WriteAllText((Join-Path $reopen 'transport.txt'),"http $Port preferences-reopen")
  $session.Dispose();$session=$null;$outputPath=$reopen;$script:requestNumber=0
  $session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
  $s=Wait-State {param($s) $s.initialized -and $s.owner_enabled -and !$s.busy -and $s.scripts.Count -eq 1 -and $s.scripts[0].filename -ceq 'new-path.lua'}
  if(!$s.scripts[0].loaded -or !$s.scripts[0].global){throw 'Fresh process did not load actual applied Autoload root.'}
  $before=$s.completed;Click 'Native defaults';$s=Wait-State {param($s) $s.parameter_open -and $s.fields.default -ceq 'default Ω'};Capture 'default';Key 'default' 'ESC';$s=Finish-Command $before;Assert-Events $s $events
  Case 'FreshProcessPersistedAutoloadRootExecutesActualLuaDialog' $s
  Click 'finish';$reopenExit=$session.WaitForExit(5000);if($reopenExit -ne 0){throw 'Reopened native fixture failed normal exit.'}
  $result.native_processes += [ordered]@{phase='reopen';exit_code=$reopenExit;process_id=$session.Process.Id;timed_out=$false}
  if(!(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed',[StringComparison]::Ordinal)){throw 'Reopened fixture result missing actual pass.'}
  $outputPath=$firstOutput
 }
 $result.status='passed';$result.normal_exit=$true
} catch { $result.error=$_.Exception.ToString();throw }
finally { $result.elapsed_ms=$watch.Elapsed.TotalMilliseconds; $result|ConvertTo-Json -Depth 20|Set-Content -LiteralPath (Join-Path $nativeResultRoot 'result.json') -Encoding utf8NoBOM; $client.Dispose(); if($session){$session.Dispose()} }
