#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [switch] $CaptureDialogs,
    [switch] $LoadedMedia,
    [ValidateRange(1024, 65535)] [int] $Port = 8888,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
$Transport = 'http'
$Scenario = $(if ($LoadedMedia) {'translation-assistant-loaded-media'} else {'translation-assistant'})
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-translation-assistant-'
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
    if ($LoadedMedia) { $start.ArgumentList.Add('-LoadedMedia') }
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
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/translation-assistant.ass.in' -Destination (Join-Path $outputPath 'input.ass')
if ($LoadedMedia) {
    $mediaInput = Join-Path $outputPath 'input.ass'
    $mediaText = [IO.File]::ReadAllText($mediaInput)
    [IO.File]::WriteAllText($mediaInput, $mediaText.Replace('[Script Info]', "[Script Info]`nYCbCr Matrix: TV.601"), [Text.UTF8Encoding]::new($false))
}
[IO.File]::WriteAllText((Join-Path $outputPath 'transport.txt'), "http $Port $(if ($LoadedMedia) {'loaded-media'} else {'document'})")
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
    $title = 'Automation translation assistant owner'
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
    $id = Window-Id $state.open $target.bounds $target.window_title
    $null = Request 'IO' $id "!LeftClick:$($target.center[0]),$($target.center[1])"
}
function Key([string] $Name, [string] $Key) {
    $s = Wait-State { param($s) $s.geometry_ready -and $null -ne $s.targets.$Name }
    $id = Window-Id $s.open $s.targets.$Name.bounds $s.targets.$Name.window_title
    $before = [int]$s.input_sequence
    $null = Request 'IO' $id "!KeyPress:$Key"
    $null = Wait-State { param($s) $s.input_sequence -gt $before -or $s.message -or !$s.open }
}
function Text([string] $Name, [string] $Value) {
    Click $Name
    Key $Name 'Ctrl+A'
    $s = Wait-State { param($s) $s.geometry_ready -and $null -ne $s.targets.$Name }
    $id = Window-Id $s.open $s.targets.$Name.bounds $s.targets.$Name.window_title
    if ($Value.Length) { $null = Request 'IO' $id "!Type:$Value" } else { $null = Request 'IO' $id '!KeyPress:Backspace' }
    $normalized = $Value.Replace("`r`n", "`n").Replace("`r", "`n")
    $null = Wait-State { param($s) ([string]$(if ($Name -eq 'translation') {$s.draft} else {$s.targets.$Name.text})).Replace("`r`n", "`n").Replace("`r", "`n") -ceq $normalized }
}

function Assert-Events($State, [string[]] $Expected) {
    if (($State.events -join "`n") -cne ($Expected -join "`n")) { throw 'Complete ASS events differ from independent literal oracle.' }
}
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    if ($LoadedMedia) {
        . (Join-Path $repo 'tests/smoke/gacui-translation-assistant-loaded-media-scenario.ps1')
        Invoke-LoadedMediaScenario
        return
    }
    $baseState = Wait-State { param($s) !$s.open -and $s.geometry_ready }
    $expected = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/translation-assistant.ass.in' | Where-Object { $_ -match '^(Dialogue|Comment):' })
    Assert-Events $baseState $expected
    Click 'open'
    $s = Wait-State { param($s) $s.open -and $s.geometry_ready -and $s.block -eq 1 }
    if ($s.owner_enabled -or $s.draft -cne '' -or $s.audio_enabled -or $s.video_enabled -or !$s.preview_enabled) { throw 'Modal, empty-draft, provider availability or preview defaults differ.' }
    if ($CaptureDialogs) { Key 'translation' 'F10'; $null = Wait-State { param($s) $s.captures -ge 1 } }
    Text 'translation' 'boundary draft'
    Key 'translation' 'PageUp'
    $s = Wait-State { param($s) $s.active -eq 0 -and $s.block -eq 1 -and $s.draft -ceq 'boundary draft' }
    Assert-Events $s $expected
    Text 'translation' '译🌙文R'
    Key 'translation' 'Left'
    Key 'translation' 'Insert'
    $null = Wait-State { param($s) $s.draft -ceq '译🌙文AlphaR' }
    Text 'translation' '译🌙文R'
    Key 'translation' 'Left'
    Key 'translation' 'Shift+A'
    $null = Wait-State { param($s) $s.draft -ceq '译🌙文AlphaR' }
    Key 'translation' 'F8'
    $expected[0] = 'Dialogue: 2,0:00:01.00,0:00:03.00,Default,Actor A,10,20,30,fx,{\i1}译🌙文AlphaR{note}   {\i0}Beta 🌙{\p1}m 0 0 l 10 10{\p0}Gamma'
    $s = Wait-State { param($s) $s.open -and $s.block -eq 1 -and $s.draft -ceq '' -and $s.can_undo }
    Assert-Events $s $expected
    $result.assertions += 'Insert original uses the native caret; Preview permanently commits only the active PLAIN block, preserves tags/drawing/comment and clears draft without advancing'
    Key 'translation' 'Insert'
    $s = Wait-State { param($s) $s.draft -ceq '译🌙文AlphaR' }
    $id = Window-Id $true $s.targets.translation.bounds $s.targets.translation.window_title
    $null = Request 'IO' $id '!Type:!'
    Key 'translation' 'Enter'
    $expected[0] = 'Dialogue: 2,0:00:01.00,0:00:03.00,Default,Actor A,10,20,30,fx,{\i1}译🌙文AlphaR!{note}   {\i0}Beta 🌙{\p1}m 0 0 l 10 10{\p0}Gamma'
    $s = Wait-State { param($s) $s.block -eq 5 -and $s.draft -ceq '' }
    Assert-Events $s $expected
    Text 'translation' 'discard me'
    Key 'translation' 'PageDown'
    $s = Wait-State { param($s) $s.block -eq 9 -and $s.draft -ceq '' }
    Assert-Events $s $expected
    Key 'translation' 'PageUp'
    $null = Wait-State { param($s) $s.block -eq 5 }
    Click 'translation'
    Key 'translation' 'Ctrl+A'
    Key 'translation' 'F7'
    $null = Wait-State { param($s) $s.clipboard_seed -eq 1 }
    Key 'translation' 'Ctrl+V'
    $null = Wait-State { param($s) $s.draft.Replace("`r`n", "`n") -ceq "Deux`n行🌙" }
    Key 'translation' 'Enter'
    $expected[0] = 'Dialogue: 2,0:00:01.00,0:00:03.00,Default,Actor A,10,20,30,fx,{\i1}译🌙文AlphaR!{note}   {\i0}Deux\N行🌙{\p1}m 0 0 l 10 10{\p0}Gamma'
    $s = Wait-State { param($s) $s.block -eq 9 -and $s.draft -ceq '' }
    Assert-Events $s $expected
    Text 'translation' 'Third'
    Key 'translation' 'F8'
    $expected[0] = 'Dialogue: 2,0:00:01.00,0:00:03.00,Default,Actor A,10,20,30,fx,{\i1}译🌙文AlphaR!{note}   {\i0}Deux\N行🌙{\p1}m 0 0 l 10 10{\p0}Third'
    $s = Wait-State { param($s) $s.block -eq 9 -and $s.draft -ceq '' }
    Assert-Events $s $expected
    Key 'translation' 'PageDown'
    $s = Wait-State { param($s) $s.active -eq 2 -and $s.block -eq 1 }
    Assert-Events $s $expected
    Key 'translation' 'PageUp'
    $null = Wait-State { param($s) $s.active -eq 0 -and $s.block -eq 9 }
    Key 'translation' 'PageDown'
    $null = Wait-State { param($s) $s.active -eq 2 }
    Text 'translation' 'boundary at end'
    Key 'translation' 'PageDown'
    $s = Wait-State { param($s) $s.active -eq 2 -and $s.block -eq 1 -and $s.draft -ceq 'boundary at end' }
    Assert-Events $s $expected
    $result.assertions += 'Manual Previous/Next exhaustion restores the valid PLAIN cursor and active row, keeps draft and does not touch history or ASS data'
    Text 'translation' 'Fin'
    Key 'translation' 'Enter'
    $expected[2] = 'Dialogue: 4,0:00:04.00,0:00:06.00,Default,Actor C,30,40,50,end,{\b1}Fin'
    $s = Wait-State { param($s) $s.message }
    Assert-Events $s $expected
    Click 'message_ok'
    $null = Wait-State { param($s) !$s.message -and !$s.open -and $s.owner_enabled }
    $result.assertions += 'Accept advances across whitespace, comments, override tags and drawings; navigation discards uncommitted draft; CRLF becomes ASS \N; exhaustion closes and shows hosted notification'
    Click 'undo'
    $s = Wait-State { param($s) $s.can_redo }
    $undoExpected = @($expected)
    $undoExpected[2] = 'Dialogue: 4,0:00:04.00,0:00:06.00,Default,Actor C,30,40,50,end,{\b1}Final'
    Assert-Events $s $undoExpected
    Click 'undo'
    $s = Wait-State { param($s) $s.events[0] -cmatch 'Gamma$' }
    $undoExpected[0] = 'Dialogue: 2,0:00:01.00,0:00:03.00,Default,Actor A,10,20,30,fx,{\i1}译🌙文AlphaR!{note}   {\i0}Deux\N行🌙{\p1}m 0 0 l 10 10{\p0}Gamma'
    Assert-Events $s $undoExpected
    Click 'redo'
    $null = Wait-State { param($s) $s.events[0] -cmatch 'Third$' }
    Click 'redo'
    $s = Wait-State { param($s) !$s.can_redo }
    Assert-Events $s $expected
    Click 'open'
    $null = Wait-State { param($s) $s.open }
    Text 'translation' 'never committed'
    Key 'translation' 'Esc'
    $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    Assert-Events $s $expected
    Click 'whitespace'
    Click 'open'
    $null = Wait-State { param($s) $s.open -and $s.active -eq 0 -and $s.block -eq 1 }
    Key 'translation' 'PageDown'
    $null = Wait-State { param($s) $s.block -eq 3 }
    Key 'translation' 'Insert'
    $null = Wait-State { param($s) $s.draft -ceq '   ' }
    Key 'translation' 'F8'
    $s = Wait-State { param($s) $s.block -eq 3 -and $s.draft -ceq '' }
    Assert-Events $s $expected
    Key 'translation' 'Esc'
    $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    $result.assertions += 'Each accepted or preview change is one reversible document transaction; cancel keeps committed previews and discards draft; disabling Skip Whitespace exposes the actual whitespace PLAIN block'
    Click 'deleteSeed'
    Click 'open'
    $null = Wait-State { param($s) $s.open -and $s.active -eq 0 }
    Text 'translation' 'structural draft'
    Key 'translation' 'Ctrl+D'
    $deletedExpected = @($expected[0], $expected[2], $expected[3])
    $s = Wait-State { param($s) $s.open -and $s.active -eq 1 -and $s.events.Count -eq 3 -and $s.draft -ceq '' }
    Assert-Events $s $deletedExpected
    Text 'translation' 'undo must retire this draft'
    Key 'translation' 'Ctrl+Z'
    $s = Wait-State { param($s) $s.open -and $s.active -eq 0 -and $s.events.Count -eq 4 -and $s.draft -ceq '' }
    Assert-Events $s $expected
    Key 'translation' 'Ctrl+Shift+Z'
    $s = Wait-State { param($s) $s.open -and $s.active -eq 1 -and $s.events.Count -eq 3 }
    Assert-Events $s $deletedExpected
    Key 'translation' 'Ctrl+Z'
    $s = Wait-State { param($s) $s.open -and $s.active -eq 0 -and $s.events.Count -eq 4 }
    Assert-Events $s $expected
    Key 'translation' 'Ctrl+S'
    $savedEvents = @(Get-Content -LiteralPath (Join-Path $outputPath 'input.ass') | Where-Object { $_ -match '^(Dialogue|Comment):' })
    if (($savedEvents -join "`n") -cne ($expected -join "`n")) { throw 'Modal-safe Save did not persist the complete literal ASS oracle.' }
    Text 'translation' 'local map wins'
    Key 'translation' 'Ctrl+P'
    $s = Wait-State { param($s) $s.block -eq 3 -and $s.draft -ceq '' -and !$s.medusa }
    Assert-Events $s $expected
    Key 'translation' 'Ctrl+G'
    $null = Wait-State { param($s) $s.medusa }
    Text 'translation' 'Always owns this key'
    Key 'translation' 'Ctrl+P'
    $alwaysExpected = @($expected)
    $alwaysExpected[0] = 'Dialogue: 2,0:00:01.00,0:00:03.00,Default,Actor A,10,20,30,fx,{\i1}译🌙文AlphaR!{note}Always owns this key{\i0}Deux\N行🌙{\p1}m 0 0 l 10 10{\p0}Third'
    $s = Wait-State { param($s) $s.block -eq 3 -and $s.draft -ceq '' }
    Assert-Events $s $alwaysExpected
    Key 'translation' 'Ctrl+Z'
    $s = Wait-State { param($s) $s.block -eq 1 -and $s.draft -ceq '' }
    Assert-Events $s $expected
    Key 'translation' 'Ctrl+G'
    $null = Wait-State { param($s) !$s.medusa }
    Key 'translation' 'Esc'
    $null = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    Click 'skipOn'
    Click 'open'
    $null = Wait-State { param($s) $s.open -and $s.active -eq 0 -and $s.block -eq 1 }
    Key 'translation' 'PageDown'
    $null = Wait-State { param($s) $s.block -eq 5 }
    Key 'translation' 'PageDown'
    $null = Wait-State { param($s) $s.block -eq 9 }
    Key 'translation' 'PageDown'
    $null = Wait-State { param($s) $s.active -eq 2 }
    Text 'translation' 'deleted active draft'
    Key 'translation' 'Ctrl+D'
    $deletedActive = @($expected[0], $expected[1], $expected[3])
    $s = Wait-State { param($s) $s.message -and $s.events.Count -eq 3 }
    Assert-Events $s $deletedActive
    Click 'message_ok'
    $null = Wait-State { param($s) !$s.open -and !$s.message -and $s.owner_enabled }
    Click 'undo'
    $s = Wait-State { param($s) $s.events.Count -eq 4 }
    Assert-Events $s $expected
    $result.assertions += 'Default/global modal-safe Delete removes selected-other rows and reparses the survivor, Undo/Redo restore structure via observers and clear stale draft, Save persists literal data, Medusa Always overrides local map only when enabled, active deletion exhausts and closes'
    Click 'finish'
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0 -or (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Fixture did not exit normally.' }
    $finalEvents = @(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object { $_ -match '^(Dialogue|Comment):' })
    if (($finalEvents -join "`n") -cne ($expected -join "`n")) { throw 'Saved ASS does not match the independent final literal oracle.' }
    $result.status = 'passed'; $result.normal_exit = $true
} catch { $result.error = $_.Exception.ToString(); throw }
finally {
    $result.elapsed_ms = $watch.Elapsed.TotalMilliseconds
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose()
    if ($session) { $session.Dispose() }
}
