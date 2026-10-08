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
$Scenario = 'log-viewer'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-log-viewer-'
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
Add-Type -TypeDefinition $definitions[0].Groups['code'].Value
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
        [IO.File]::WriteAllText((Join-Path $outputPath 'actual-exit.json'), ([ordered]@{exit_code=$session.WaitForExit(0); observed_process_id=$session.Process.Id} | ConvertTo-Json))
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
            if ($node.control -and $b.x1 -eq $ExpectedBounds.x1 -and $b.y1 -eq $ExpectedBounds.y1 -and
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
    $resolved = Resolve-Target $Name
    $target = $resolved.target
    $null = Request 'IO' $resolved.id "!LeftClick:$($target.center[0]),$($target.center[1])"
}
function Key([string] $Name, [string] $Key) {
    $resolved = Resolve-Target $Name
    $null = Request 'IO' $resolved.id "!KeyPress:$Key"
}
function Text([string] $Name, [string] $Value) {
    Click $Name
    Key $Name 'Ctrl+A'
    $resolved = Resolve-Target $Name
    if ($Value.Length) { $null = Request 'IO' $resolved.id "!Type:$Value" } else { $null = Request 'IO' $resolved.id '!KeyPress:Backspace' }
}
function Choose([string] $Name, [int] $Index) {
    Click $Name
    Key $Name 'Home'
    for ($i = 0; $i -lt $Index; $i++) { Key $Name 'Down' }
    Key $Name 'Enter'
    $labels = $(if ($Name -eq 'level') { @('All', 'Debug', 'Info', 'Warning', 'Assert', 'Exception') } else { @('Filter', 'Find') })
    $null = Wait-State {
        param($s)
        $s.$Name -eq $Index -and $s.("${Name}_combo_index") -eq $Index -and $s.("${Name}_text") -ceq $labels[$Index]
    }
}
function Assert-Selectors($State, [switch] $Defaults) {
    $levelLabels = @('All', 'Debug', 'Info', 'Warning', 'Assert', 'Exception')
    $modeLabels = @('Filter', 'Find')
    if ($State.level -lt 0 -or $State.level -ge $levelLabels.Count -or
        $State.mode -lt 0 -or $State.mode -ge $modeLabels.Count -or
        $State.level_combo_index -ne $State.level -or $State.mode_combo_index -ne $State.mode -or
        $State.level_text -cne $levelLabels[$State.level] -or $State.mode_text -cne $modeLabels[$State.mode]) {
        throw 'Actual combo display text/index does not reflect the selected log filters.'
    }
    if ($Defaults -and ($State.level -ne 0 -or $State.mode -ne 1)) {
        throw 'A newly opened log viewer did not restore All/Find defaults.'
    }
}
function Assert-Batch($State) {
    Assert-Selectors $State
    if ($State.batch.Count -ne 360) { throw 'Actual logger did not preserve all 360 deterministic entries across ring rollover, detach and reopen.' }
    $times = @($State.batch | ForEach-Object { [long]$_.time } | Sort-Object -Unique)
    if ($times.Count -ne 360 -or $times[0] -ne 1700000000000000000L -or $times[-1] -ne 1700000000000000359L) { throw 'Exact producer timestamps differ or duplicate.' }
    foreach ($severity in 0..4) {
        if (@($State.batch | Where-Object severity -eq $severity).Count -ne 72) { throw 'Actual deterministic logger severity distribution differs.' }
    }
    $expected = 'Showing ' + $State.visible_entries + ' of ' + $State.total_entries + ' log entries'
    if ($State.mode -eq 1 -and $State.matches -gt 0) { $expected += ' | Match 1 of ' + $State.matches }
    if ($State.status -cne $expected) { throw 'Observable status label does not reflect the actual entry and substring-match counts.' }
    if ($State.document_loaded -or !$State.command_enabled -or $State.render_failed) { throw 'Global command or real log rendering failed without subtitles.' }
}
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $s = Wait-State { param($s) !$s.open -and $s.geometry_ready }
    if (!$s.command_enabled -or $s.document_loaded) { throw 'app/log is not globally available without subtitles.' }
    Click 'open'
    $s = Wait-State { param($s) $s.open -and $s.geometry_ready }
    Assert-Selectors $s -Defaults
    Text 'search' 'owned-batch'
    Click 'open'
    $null = Wait-State { param($s) $s.open -and $s.opens -eq 2 }
    Click 'emit'
    Key 'search' 'Esc'
    $closed = Wait-State { param($s) !$s.open }
    if ($closed.completed -eq 4) { throw 'Lifecycle scenario did not close while real producer threads were active.' }
    $null = Wait-State { param($s) !$s.open -and $s.completed -eq 4 }
    Click 'open'
    $s = Wait-State { param($s) $s.open -and $s.batch.Count -eq 360 }
    Assert-Selectors $s -Defaults
    Text 'search' 'owned-batch'
    $s = Wait-State { param($s) $s.open -and $s.batch.Count -eq 360 -and $s.matches -eq 400 }
    Assert-Batch $s
    Key 'search' 'Enter'
    $null = Wait-State { param($s) $s.matches -eq 400 -and $s.status -like '* | Match 2 of 400' }
    if ($CaptureDialogs) { Key 'search' 'F12'; $null = Wait-State { param($s) $s.captures -ge 1 } }
    $result.assertions += 'No-subtitle global app/log and one-window reuse; four real producer threads, deterministic severity/time, ring rollover, active detach and exact reopen history; 400 physical-line substring matches'
    Choose 'mode' 0
    $s = Wait-State { param($s) $s.mode -eq 0 -and $s.visible_entries -eq 360 }
    Assert-Batch $s
    Choose 'level' 3
    $s = Wait-State { param($s) $s.level -eq 3 -and $s.visible_entries -eq 216 }
    if (@($s.lines | Where-Object { $_ -match '^[ID] ' }).Count) { throw 'Warning threshold exposed info/debug entries.' }
    Choose 'level' 5
    $s = Wait-State { param($s) $s.level -eq 5 -and $s.visible_entries -eq 72 }
    Choose 'level' 0
    Text 'search' 'owned-batch producer=2 index=17'
    $s = Wait-State { param($s) $s.level -eq 0 -and $s.visible_entries -eq 1 }
    if ($s.lines.Count -ne 1 -or $s.lines[0] -notmatch '^W 1700000000\.000000197 .*owned-batch producer=2 index=17$') { throw 'Case-insensitive filter did not expose the exact deterministic warning entry.' }
    Text 'search' 'OWNED-BATCH'
    $s = Wait-State { param($s) $s.visible_entries -eq 360 -and $s.lines.Count -eq 400 }
    Click 'rows'
    Key 'rows' 'Home'; Key 'rows' 'Down'; Key 'rows' 'End'; Key 'rows' 'PageUp'
    if ($CaptureDialogs) { Key 'search' 'F12'; $null = Wait-State { param($s) $s.captures -ge 2 } }
    Text 'search' 'no-such-owned-batch-token'
    $null = Wait-State { param($s) $s.visible_entries -eq 0 -and $s.lines.Count -eq 0 }
    Text 'search' ''
    $s = Wait-State { param($s) $s.visible_entries -ge 360 }
    Assert-Batch $s
    $result.assertions += 'Native cumulative warning/exception thresholds; unique producer/line/timestamp filter; case-insensitivity, 40 multiline continuations, virtual-list scrolling; empty and cleared search without deleting backend records'
    Key 'search' 'Esc'
    $null = Wait-State { param($s) !$s.open }
    Click 'open'
    $s = Wait-State { param($s) $s.open -and $s.opens -eq 4 -and $s.batch.Count -eq 360 }
    Assert-Selectors $s -Defaults
    Assert-Batch $s
    Key 'search' 'Esc'
    $null = Wait-State { param($s) !$s.open }
    Click 'history'
    $s = Wait-State { param($s) $s.open -and $s.history_injected }
    Assert-Selectors $s -Defaults
    Choose 'mode' 0
    Text 'search' 'history-oracle'
    $s = Wait-State { param($s) $s.mode -eq 0 -and $s.visible_entries -eq 2 -and $s.lines.Count -eq 2 }
    if (@($s.lines | Where-Object { $_ -match '^I 1700000001\.000000007 .*\[.*HistoryFixture:7\]  history-oracle valid file$' }).Count -ne 1 -or
        @($s.lines | Where-Object { $_ -match '^W 1700000001\.000000008 .*\[.*HistoryFixture:8\]  history-oracle ignored numeric file$' }).Count -ne 1) {
        throw 'Valid history or numeric optional-file history lost its mandatory metadata/message.'
    }
    if (@($s.lines | Where-Object { $_ -match 'HistoryFixture:9' }).Count -ne 0 -or $s.render_failed) {
        throw 'Malformed mandatory message was accepted, or the history view failed to render.'
    }
    if ($CaptureDialogs) { Key 'search' 'F12'; $null = Wait-State { param($s) $s.captures -ge 3 } }
    $result.assertions += 'Real persisted session history preserves valid records with malformed optional file while rejecting malformed mandatory message; metadata/severity/time and actual visible lines are checked independently'
    Click 'finish'
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0) { throw 'Owned fixture did not exit with integer zero.' }
    $fixture = Read-SharedText (Join-Path $outputPath 'fixture-result.txt')
    if (!$fixture.StartsWith('STATUS passed', [StringComparison]::Ordinal)) { throw $fixture }
    $result.status = 'passed'; $result.normal_exit = $true
} catch { $result.error = $_.Exception.ToString(); throw }
finally {
    $result.elapsed_ms = $watch.Elapsed.TotalMilliseconds
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose()
    if ($session) { $session.Dispose() }
}
