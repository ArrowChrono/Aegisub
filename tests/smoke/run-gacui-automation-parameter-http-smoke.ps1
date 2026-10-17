#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [ValidateRange(1024, 65535)] [int] $Port = 8936,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
$Transport = 'http'
$Scenario = 'automation-parameter-owner'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-automation-parameter-'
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
        if (!$process.WaitForExit(100000)) {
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
            timeout_seconds = 100; request_timeout_seconds = 5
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

foreach($folder in @('profile/user','profile/local')){New-Item -ItemType Directory -Path (Join-Path $outputPath $folder) -Force|Out-Null}
[IO.File]::WriteAllText((Join-Path $outputPath 'transport.txt'),"http $Port")
$session=$null;$handler=[Net.Http.HttpClientHandler]::new();$handler.UseProxy=$false
$client=[Net.Http.HttpClient]::new($handler);$client.Timeout=[TimeSpan]::FromSeconds(5)
$base="http://localhost:$Port/Automation/AegisubParameterFixture";$script:requestNumber=0;$watch=[Diagnostics.Stopwatch]::StartNew()
$result=[ordered]@{status='failed';scenario=$Scenario;transport='http';tests=@();normal_exit=$false;owner_only=$true}
function Read-SharedText([string] $Path) {
    $stream = [IO.File]::Open($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read,
        [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
    $reader = [IO.StreamReader]::new($stream, [Text.Encoding]::UTF8)
    try { return $reader.ReadToEnd() } finally { $reader.Dispose() }
}
function Check-Process {
    if ($watch.Elapsed.TotalSeconds -ge 90) { throw 'Automation worker exceeded its bounded scenario deadline.' }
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
function Close-OwnedParameter([string]$Name) {
 $s=Wait-State {param($s) $s.parameter_open -and $null -ne $s.targets.$Name}
 $target=$s.targets.$Name;$handle=[long]$target.window_handle
 $owned=@($session.Windows()|Where-Object {$_.Visible -and $_.Text -ceq $target.window_title -and $_.Handle -eq $handle})
 if($owned.Count -ne 1){throw 'Parameter WM_CLOSE target is not unique in the owned private desktop inventory.'}
 $pidExpected=$session.Process.Id
 [OwnedAutomationClose]::PostOwnedClose($owned[0].Handle,$pidExpected,$target.window_title)
 [ordered]@{action='WM_CLOSE';message=16;window_handle=$handle;window_title=$target.window_title;expected_process_id=$pidExpected;owned_private_desktop=$true;native_visible=$true;posts=1}|ConvertTo-Json -Compress|Add-Content -LiteralPath (Join-Path $outputPath 'native-close.jsonl') -Encoding utf8NoBOM
}
function Case([string]$Name,$State) { $result.tests+= $Name; $State | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath (Join-Path $outputPath ($Name+'.json')) -Encoding utf8NoBOM }
function Capture([string]$Name) { $s=Wait-State {param($s) $null -ne $s.targets.$Name}; $count=$s.captures; Key $Name 'F10'; $null=Wait-State {param($s) $s.captures -gt $count} }
function Open-Form {
 $s=Wait-State {param($s) !$s.parameter_open -and $s.owner_enabled};$generation=$s.generation
 Click 'open';$s=Wait-State {param($s) $s.parameter_open -and !$s.owner_enabled -and $s.generation -eq ($generation+1) -and $null -ne $s.targets.multi -and $null -ne $s.targets.single -and $null -ne $s.targets.integer -and $null -ne $s.targets.decimal}
 if($s.fields.label -cne 'Unicode Ω😀' -or $s.fields.single -cne 'café Ω😀' -or $s.fields.multi -cne "first`r`nsecond" -or $s.fields.integer -cne '7' -or $s.fields.decimal -cne '0.123456789012345' -or $s.fields.choice -cne 'unmatched Ω' -or $s.fields.choice_index -ne -1 -or !$s.fields.check_selected){throw 'Actual LuaDialog did not preserve representative initial typed values.'}
 $single=$s.targets.single.bounds;$multi=$s.targets.multi.bounds;$integer=$s.targets.integer.bounds;$decimal=$s.targets.decimal.bounds
 if($multi.y2-$multi.y1 -lt 2*($single.y2-$single.y1) -or $multi.x1 -gt $integer.x1 -or $multi.x2 -lt $decimal.x2){throw 'Actual multiline native geometry does not cover its two-column/two-row form span.'}
 $s | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath (Join-Path $outputPath ("form-insets-generation-$($s.generation).json")) -Encoding utf8NoBOM
 if(@($s.content_insets).Count -ne 4 -or @($s.content_insets | Where-Object {$_ -ne 8}).Count) {Capture 'multi';throw 'Standalone parameter form did not retain its eight-pixel content inset on all four sides.'}
 return $s
}
try {
 $session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
 $null=Wait-State {param($s) $s.owner_enabled -and !$s.parameter_open}
 foreach($method in @('custom','escape','wm-close')) {
  $s=Open-Form;$before=$s.completed
  if($method -eq 'custom'){Case 'OwnerOnlyStandaloneEightPixelInsets' $s}
  Capture 'multi';Text 'single' 'cancel Ω😀';$null=Wait-State {param($s) $s.fields.single -ceq 'cancel Ω😀'}
  if($method -eq 'custom'){Click 'button1'}elseif($method -eq 'escape'){Key 'single' 'ESC'}else{Close-OwnedParameter 'single'}
  $s=Wait-State {param($s) !$s.parameter_open -and $s.owner_enabled -and $s.completed -eq ($before+1)}
  if($s.readback.button -ne $false){throw 'Actual LuaReadBack did not return false for native form cancellation.'}
  Case ('OwnerOnlyLuaDialogCancel-'+$method) $s
 }
 $s=Open-Form;$before=$s.completed;Capture 'multi';Case 'OwnerOnlyComplexLuaFormInitialGeometry' $s
 Text 'integer' '-';$null=Wait-State {param($s) $s.fields.integer -ceq '-' -and !$s.fields.accept_enabled};Click 'integerUp';Capture 'integer'
 $s=Wait-State {param($s) $s.fields.integer -ceq '-' -and !$s.fields.accept_enabled};Case 'OwnerOnlyInvalidIntegerBlocksAcceptAndStep' $s
 Text 'integer' '-9';Click 'integerDown';Capture 'integer';$null=Wait-State {param($s) $s.fields.integer -ceq '-9' -and $s.fields.accept_enabled}
 Text 'integer' '99';Click 'integerUp';Capture 'integer';$s=Wait-State {param($s) $s.fields.integer -ceq '99' -and $s.fields.accept_enabled};Case 'OwnerOnlyIntegerNativeBounds' $s
 Text 'integer' '100';$null=Wait-State {param($s) $s.fields.integer -ceq '100' -and !$s.fields.accept_enabled};Text 'integer' '-10';$null=Wait-State {param($s) $s.fields.integer -ceq '-10' -and !$s.fields.accept_enabled};Text 'integer' '11'
 Text 'decimal' 'NaN';$null=Wait-State {param($s) $s.fields.decimal -ceq 'NaN' -and !$s.fields.accept_enabled};Click 'decimalUp';Capture 'decimal'
 $s=Wait-State {param($s) $s.fields.decimal -ceq 'NaN' -and !$s.fields.accept_enabled};Case 'OwnerOnlyInvalidFloatBlocksAcceptAndStep' $s
 Text 'decimal' '0.2';Click 'decimalUp';$null=Wait-State {param($s) $s.fields.decimal -ceq '0.3'}
 Text 'decimal' '1.234';Click 'decimalUp';$null=Wait-State {param($s) $s.fields.decimal -ceq '1.334'}
 Text 'decimal' '2e-1';Click 'decimalUp';$null=Wait-State {param($s) $s.fields.decimal -ceq '0.3'}
 Text 'decimal' '0.123456789012345';$s=Wait-State {param($s) $s.fields.decimal -ceq '0.123456789012345' -and $s.fields.accept_enabled};Case 'OwnerOnlyFloatStepScientificAndHighPrecision' $s
 Text 'single' 'accepted Ω😀';Text 'multi' 'alpha';Key 'multi' 'Enter'
 $null=Wait-State {param($s) $s.parameter_open -and $s.fields.multi -ceq "alpha`r`n"}
 $multiline=Resolve-Target 'multi';$null=Request 'IO' $multiline.id '!Type:beta'
 $null=Wait-State {param($s) $s.parameter_open -and $s.fields.multi -ceq "alpha`r`nbeta"};Click 'check'
 Click 'choice';$null=Wait-State {param($s) $s.choice_popup_open -and $null -ne $s.targets.choiceSecond}
 Capture 'choiceSecond';Click 'choiceSecond'
 $s=Wait-State {param($s) $s.parameter_open -and !$s.choice_popup_open -and $s.fields.choice -ceq 'second' -and $s.fields.choice_index -eq 1 -and $s.fields.multi -ceq "alpha`r`nbeta"}
 Case 'OwnerOnlyNativeMultilineAndDropdownInput' $s
 Capture 'multi'
 Click 'rgb';$s=Wait-State {param($s) $s.picker_open -and $null -ne $s.targets.colorHtml}
 if($s.picker_alpha_visible){throw 'RGB-only actual picker exposed alpha controls.'}
 Text 'colorHtml' '#102030';Capture 'colorHtml';Click 'colorAccept';$null=Wait-State {param($s) !$s.picker_open -and $s.fields.rgb -ceq '#102030'}
 Click 'rgba';$s=Wait-State {param($s) $s.picker_open -and $s.picker_alpha_visible};Text 'colorHtml' '#405060';Text 'colorAlpha' '77';Capture 'colorAlpha';Click 'colorAccept'
 $s=Wait-State {param($s) !$s.picker_open -and $s.fields.rgba -ceq '#4050604D'};Case 'OwnerOnlySeparateRgbAndAlphaNativePicker' $s
 Capture 'button0';Click 'button0';$s=Wait-State {param($s) !$s.parameter_open -and $s.owner_enabled -and $s.completed -eq ($before+1)}
 $v=$s.readback.values
 if($s.readback.button -cne 'Apply Ω' -or $v.single -cne 'accepted Ω😀' -or $v.multi -cne "alpha`r`nbeta" -or $v.integer -ne 11 -or $v.decimal -ne 0.123456789012345 -or $v.choice -cne 'second' -or $v.check -ne $false -or $v.rgb -cne '#102030' -or $v.rgba -cne '#4050604D'){throw 'Real LuaDialog LuaReadBack does not match the independent complete accepted value oracle.'}
 Case 'OwnerOnlyCompleteRealLuaReadBack' $s
 Click 'finish';$exit=$session.WaitForExit(5000)
 if($exit -ne 0){throw 'Owner-only parameter fixture failed to exit normally.'}
 $fixture=Read-SharedText (Join-Path $outputPath 'fixture-result.txt');if(!$fixture.StartsWith('STATUS passed',[StringComparison]::Ordinal)){throw $fixture}
 $result.status='passed';$result.normal_exit=$true
} catch {$result.error=$_.Exception.ToString();throw}
finally {$result.elapsed_ms=$watch.Elapsed.TotalMilliseconds;$result|ConvertTo-Json -Depth 20|Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM;$client.Dispose();if($session){$session.Dispose()}}
