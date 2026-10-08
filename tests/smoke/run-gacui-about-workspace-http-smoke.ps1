#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [ValidateRange(1024, 65535)] [int] $Port = 8908,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
$Transport = 'http'
$Scenario = 'about-workspace'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-about-workspace-'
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
        [IO.File]::WriteAllText((Join-Path $outputPath 'actual-exit.json'), ([ordered]@{exit_code=$session.WaitForExit([int]0); observed_process_id=$session.Process.Id} | ConvertTo-Json))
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
            if ($state.has_document -or $state.error.Length) { throw ('Workspace observation failed: '+$state.error) }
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
function Window-Id([bool] $Picker, $ExpectedBounds = $null, $WindowTitle = $null, [bool] $CompositionOnly = $false, [bool] $PendingSnapshot = $false) {
    $tree = (Request 'Controls') | ConvertFrom-Json
    if ($tree.WindowManagement -ne 'MultiWindow') { throw 'Expected the actual native multi-window control tree.' }
    $title = 'Automation about workspace owner'
    if ($null -ne $WindowTitle) { $title = $WindowTitle }
    $windows = @($tree.MainWindow) + @($tree.SubWindows) + @($tree.Popups)
    $matches = @()
    foreach ($window in @($windows | Where-Object { $_.title -ceq $title })) {
        if (!$window.windowId -or !$window.composition) { throw 'Actual native window lacks its identity or composition.' }
        if (!$ExpectedBounds) { $matches += $window; continue }
        $pending = [Collections.Generic.Stack[object]]::new()
        $pending.Push($window.composition)
        $found = $false
        while ($pending.Count) {
            $node = $pending.Pop()
            $b = $node.bounds
            if (($node.control -or $CompositionOnly) -and $b.x1 -eq $ExpectedBounds.x1 -and $b.y1 -eq $ExpectedBounds.y1 -and
                $b.x2 -eq $ExpectedBounds.x2 -and $b.y2 -eq $ExpectedBounds.y2) { $found = $true; break }
            foreach ($child in $node.children) { $pending.Push($child) }
        }
        if ($found) { $matches += $window }
    }
    if ($matches.Count -eq 0 -and $PendingSnapshot) { return $null }
    if ($matches.Count -ne 1) { throw 'Actual tree did not uniquely expose the complete native window/title/control-bounds tuple.' }
    return [string]$matches[0].windowId
}
function Resolve-Target([string] $Name) {
    $resolved = @{}
    $null = Wait-State {
        param($s)
        if (!$s.geometry_ready -or $null -eq $s.targets.$Name) { return $false }
        $target = $s.targets.$Name
        $id = Window-Id $s.open $target.bounds $target.window_title ($target.kind -ceq 'composition') $true
        if (!$id) { return $false }
        $resolved.target = $target
        $resolved.id = $id
        return $true
    }
    return $resolved
}
function Click([string] $Name, [bool] $Double = $false) {
    $resolved = Resolve-Target $Name
    $target = $resolved.target
    $operation = $(if ($Double) { 'LeftDbClick' } else { 'LeftClick' })
    $null = Request 'IO' $resolved.id "!${operation}:$($target.center[0]),$($target.center[1])"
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
function Open-About {
    Click 'help'; $null=Wait-State {param($s) $s.menu_open -and $s.about_enabled -and !$s.has_document}
    Click 'about'; return Wait-State {param($s) $s.open -and !$s.owner_enabled -and !$s.has_document}
}
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $null=Wait-State {param($s) !$s.open -and !$s.has_document -and $s.about_enabled -and $s.owner_enabled -and $s.geometry_ready}
    Key 'help' 'F10'; $null=Wait-State {param($s) $s.captureDone -eq 1}
    $s=Open-About
    if ($s.generations -ne 1 -or !$s.credits.StartsWith('Aegisub '+$s.version,[StringComparison]::Ordinal) -or !$s.credits.Contains('See the help file for full credits.')) {throw 'Native Help/About failed its generation/version/content contract.'}
    $original=$s.credits
    $cursor=0
    foreach ($line in (Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/about-credits-oracle.txt')) {
        if (!$line.Length) {continue}
        $position=$original.IndexOf($line,$cursor,[StringComparison]::Ordinal)
        if ($position -lt 0) {throw ('Workspace About lost or reordered a wx credits line: '+$line)}
        $cursor=$position+$line.Length
    }
    [IO.File]::WriteAllText((Join-Path $outputPath 'actual-credits.txt'),$original,[Text.UTF8Encoding]::new($false))
    Key 'credits' 'F10'; $null=Wait-State {param($s) $s.captureDone -eq 2}
    Key 'credits' 'Esc'; $null=Wait-State {param($s) !$s.open -and $s.owner_enabled -and !$s.has_document}
    $s=Open-About
    if ($s.generations -ne 2 -or $s.credits -cne $original -or $s.scroll_y -ne 0) {throw 'Actual workspace menu did not reopen fresh About with identical credits.'}
    Click 'credits'; Key 'credits' 'Ctrl+End'; $null=Wait-State {param($s) $s.scroll_y -gt 0}
    Key 'credits' 'F10'; $s=Wait-State {param($s) $s.captureDone -eq 3}
    $id=Window-Id $true $s.targets.credits.bounds $s.targets.credits.window_title
    $null=Request 'IO' $id '!Exit'; $null=Wait-State {param($s) !$s.open -and $s.owner_enabled -and !$s.has_document}
    $s=Open-About
    if ($s.generations -ne 3) {throw 'Native menu lifecycle did not create the third About.'}
    Click 'accept'; $null=Wait-State {param($s) !$s.open -and $s.owner_enabled -and !$s.has_document}
    $s=Open-About
    if ($s.generations -ne 4) {throw 'Native menu lifecycle did not create the fourth About.'}
    $id=Window-Id $true $s.targets.help.bounds $s.targets.help.window_title
    $beforeClose=$s.rejected_owner_closes
    $null=Request 'IO' $id '!Exit'
    $null=Wait-State {param($s) $s.rejected_owner_closes -gt $beforeClose -and $s.open -and !$s.owner_enabled -and !$s.has_document}
    Key 'credits' 'F9'
    $exit=$session.WaitForExit([int]5000)
    if ($exit -ne 0 -or (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') {throw 'Fixture-requested real workspace destruction did not exit cleanly.'}
    $teardown=(Read-SharedText (Join-Path $outputPath 'workspace-teardown.json')) | ConvertFrom-Json
    if (!$teardown.active_modal_before -or !$teardown.native_owner_close_rejected -or !$teardown.workspace_destroyed -or !$teardown.owner_enabled_after -or $teardown.has_document) {throw 'Real active-modal workspace destruction did not satisfy its completion contract.'}
    $result.assertions=@('Real WorkspaceWindow with HasDocument=false and actual enabled Help/About item; native Help popup and item clicks only; actual production app/about modal owner disable; independent 48-line wx/version oracle; menu reopen, credits scroll, Esc/native close/OK restore owner; native disabled-owner close rejected after WindowClosing completion; F9 fixture-requested real workspace destruction with active About restores owner before normal exit')
    $result.status='passed'; $result.normal_exit=$true
} catch {$result.error=$_.Exception.ToString(); throw}
finally {
    $result.elapsed_ms=$watch.Elapsed.TotalMilliseconds
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose()
    if ($session) {$session.Dispose()}
}
