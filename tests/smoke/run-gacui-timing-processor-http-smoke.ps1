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
$Scenario = 'timing-processor'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-timing-processor-'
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
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/timing-processor.ass.in' -Destination (Join-Path $outputPath 'input.ass')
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
        $failure = Join-Path $outputPath 'fixture-result.txt'
        $primary = if (Test-Path -LiteralPath $failure) { Read-SharedText $failure } else { 'Automation fixture exited before completing the scenario.' }
        $exit = [ordered]@{ observed_process_id = $session.Process.Id; collection_timeout_ms = 1000 }
        try { $exit.exit_code = $session.WaitForExit(1000) }
        catch { $exit.collection_error = $_.Exception.ToString() }
        [IO.File]::WriteAllText((Join-Path $outputPath 'actual-exit.json'), ($exit | ConvertTo-Json))
        throw $primary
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
    $title = 'Automation timing processor owner'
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
    $null = Request 'IO' $id "!KeyPress:$Key"
}
function Text([string] $Name, [string] $Value) {
    Click $Name
    Key $Name 'Ctrl+A'
    $s = Wait-State { param($s) $s.geometry_ready -and $null -ne $s.targets.$Name }
    $id = Window-Id $s.open $s.targets.$Name.bounds $s.targets.$Name.window_title
    if ($Value.Length) { $null = Request 'IO' $id "!Type:$Value" } else { $null = Request 'IO' $id '!KeyPress:Backspace' }
}
function Set-Flag([string] $Name, [bool] $Value) {
    $s = Wait-State { param($s) $s.open -and !$s.message }
    if ([bool]$s.fields.$Name -ne $Value) { Click $Name }
    $null = Wait-State { param($s) [bool]$s.fields.$Name -eq $Value }
}
function Set-Number([string] $Name, [string] $Value) {
    Text $Name $Value
    $null = Wait-State { param($s) $s.fields.$Name -ceq $Value }
}
function Configure([bool] $Lead, [bool] $Adjacent, [bool] $Keys, [bool] $Selection) {
    Set-Flag 'addLeadIn' $Lead
    Set-Flag 'addLeadOut' $Lead
    Set-Flag 'adjacent' $Adjacent
    if ($Keys) { Set-Flag 'keyframes' $true } else { Set-Flag 'keyframes' $false }
    Set-Flag 'onlySelection' $Selection
    if ($Lead) { Set-Number 'leadIn' '50'; Set-Number 'leadOut' '50' }
    if ($Adjacent) {
        Set-Number 'gap' '250'; Set-Number 'overlap' '200'
        Click 'bias'; Key 'bias' 'Home'
        foreach ($n in 1..5) { Key 'bias' 'PageDown' }
        $null = Wait-State { param($s) $s.fields.bias -eq 50 }
    }
    if ($Keys) {
        Set-Number 'startBefore' '300'; Set-Number 'startAfter' '300'
        Set-Number 'endBefore' '300'; Set-Number 'endAfter' '600'
    }
}
function Millisecond-Text([int] $Ms) {
    $cs = [int][Math]::Floor(($Ms + 5) / 10)
    return '{0}:{1:00}:{2:00}.{3:00}' -f [int][Math]::Floor($cs / 360000), [int][Math]::Floor(($cs % 360000) / 6000), [int][Math]::Floor(($cs % 6000) / 100), ($cs % 100)
}
function Expected-Events($Times) {
    $events = @()
    for ($i=0; $i -lt $sourceEvents.Count; $i++) {
        $parts = $sourceEvents[$i].Split(',', 4)
        $events += $parts[0] + ',' + (Millisecond-Text $Times[$i][0]) + ',' + (Millisecond-Text $Times[$i][1]) + ',' + $parts[3]
    }
    return $events
}
function Check-Document($State, $Times, [bool] $Dirty) {
    if (($State.ass_metadata -join "`n") -cne ($baseline.ass_metadata -join "`n")) { throw 'Timing processing changed full ASS script/style metadata.' }
    $actual = ($State.timing | ForEach-Object { $_ -join ',' }) -join ';'
    $expected = ($Times | ForEach-Object { $_ -join ',' }) -join ';'
    if ($actual -cne $expected) { throw "Raw timing differs from independent literals. Expected $expected; actual $actual" }
    $events = Expected-Events $Times
    if (($State.events -join "`n") -cne ($events -join "`n")) { throw 'Complete events differ beyond the literal expected timing fields.' }
    if (($State.selected -join ',') -cne '0,2,3,6,8' -or $State.active -ne 8 -or $State.anchor -ne 8 -or
        ($State.caret -join ',') -cne '2,1,2') { throw 'Timing processor lost row selection, active identity or text bookmark.' }
    if ([bool]$State.modified -ne $Dirty) { throw 'Dirty state differs from expected timing transaction.' }
}
function Accept-Expected($Times, [bool] $Enter = $false) {
    if ($Enter) { Key 'leadIn' 'Enter' } else { Click 'accept' }
    $state = Wait-State { param($s) !$s.open -and !$s.message -and $s.owner_enabled }
    Check-Document $state $Times $true
    if ($state.reported_error -cne '') { throw "Successful timing processing reported an unexpected host error: $($state.reported_error)" }
    if (!$state.can_undo) { throw 'Timing transaction did not create one undoable change.' }
    return $state
}
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $sourceEvents = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/timing-processor.ass.in' | Where-Object { $_ -match '^(Dialogue|Comment):' })
    $original = @(@(1000,2000),@(1700,2600),@(2100,3000),@(3050,3900),@(3850,4500),@(5000,5900),@(6200,7100),@(7400,7900),@(8050,8500))
    $selected = @(@(950,2050),@(1700,2600),@(2100,3000),@(3000,3950),@(3850,4500),@(5000,5900),@(6150,7150),@(7400,7900),@(8000,8550))
    $leadAdjacent = @(@(950,2050),@(1700,2600),@(2050,3000),@(3000,3876),@(3876,4550),@(4950,6050),@(6050,7250),@(7250,7975),@(7975,8550))
    $combined = @(@(980,1980),@(1700,2600),@(1980,3000),@(3000,3980),@(3980,3980),@(4950,5980),@(5980,7250),@(7250,7940),@(7940,8550))
    $keyframe = @(@(1000,2000),@(1700,2600),@(1980,3000),@(2980,3980),@(3980,3980),@(5000,5980),@(5980,7100),@(7400,7940),@(7940,7940))
    $baseline = Wait-State { param($s) !$s.open -and $s.geometry_ready }
    Check-Document $baseline $original $false
    if ($baseline.can_undo -or $baseline.can_redo) { throw 'Baseline history was not empty.' }
    Text 'ownerStart' '0:00:09.00'
    $s = Wait-State { param($s) !$s.timing_command_enabled -and $s.owner_start -ceq '0:00:09.00' -and !$s.open }
    Check-Document $s $original $false
    Click 'blockedOpen'
    $s = Wait-State { param($s) $s.blocked_open_checks -eq 1 -and !$s.open -and $s.owner_enabled }
    Check-Document $s $original $false
    if ($s.can_undo -or $s.can_redo -or $s.revision -ne $baseline.revision -or !$s.owner_draft) { throw 'Blocked timing command changed the model/history or discarded the invalid draft.' }
    Click 'reset'
    $s = Wait-State { param($s) $s.timing_command_enabled -and $s.owner_start -ceq '0:00:08.05' }
    Check-Document $s $original $false
    $result.assertions += 'Native start-after-end input disables and blocks the production timing command without opening or applying; reset restores the seeded active projection'
    $draftPrepared = @(@(8000,8500),@(1700,2600),@(8000,8500),@(8000,8500),@(3850,4500),@(5000,5900),@(8000,8500),@(7400,7900),@(8000,8500))
    $draftProcessed = @(@(8000,8550),@(1700,2600),@(8000,8550),@(8000,8550),@(3850,4550),@(5000,5950),@(8000,8550),@(7400,7950),@(8000,8550))
    $beforeDraft = $s
    Text 'ownerStart' '0:00:08.00'
    $s = Wait-State { param($s) $s.owner_draft -and $s.timing_command_enabled -and $s.owner_start -ceq '0:00:08.00' }
    Check-Document $s $original $false
    if ($s.revision -ne $beforeDraft.revision -or $s.can_undo -or $s.can_redo) { throw 'A valid typed timing draft changed the model before opening the tool.' }
    Click 'open'
    $prepared = Wait-State { param($s) $s.open -and !$s.owner_draft -and !$s.owner_enabled -and $s.can_undo }
    Check-Document $prepared $draftPrepared $true
    if ($prepared.revision -eq $beforeDraft.revision -or $prepared.can_redo -or $prepared.owner_start -cne '0:00:08.00') { throw 'Opening did not prepare the valid draft before capturing the processor target.' }
    Click 'cancel'
    $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    Check-Document $s $draftPrepared $true
    if ($s.revision -ne $prepared.revision -or $s.owner_start -cne '0:00:08.00' -or !$s.can_undo -or $s.can_redo) { throw 'Cancel changed the prepared timing edit or added a history entry.' }
    Click 'open'
    $null = Wait-State { param($s) $s.open }
    Configure $false $false $false $false
    Set-Flag 'addLeadOut' $true
    Set-Number 'leadOut' '0'
    Click 'accept'
    $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    Check-Document $s $draftPrepared $true
    if ($s.revision -ne $prepared.revision -or $s.owner_start -cne '0:00:08.00' -or $s.reported_error -cne '') { throw 'No-op acceptance changed the prepared editing content or revision.' }
    Click 'open'
    $null = Wait-State { param($s) $s.open }
    Set-Number 'leadOut' '50'
    $s = Accept-Expected $draftProcessed
    Click 'undo'
    $s = Wait-State { param($s) $s.can_undo -and $s.can_redo }
    Check-Document $s $draftPrepared $true
    Click 'undo'
    $s = Wait-State { param($s) !$s.modified -and !$s.can_undo -and $s.can_redo }
    Check-Document $s $original $false
    Click 'redo'
    $s = Wait-State { param($s) $s.modified -and $s.can_redo }
    Check-Document $s $draftPrepared $true
    Click 'redo'
    $s = Wait-State { param($s) $s.modified -and !$s.can_redo }
    Check-Document $s $draftProcessed $true
    Click 'reset'
    $s = Wait-State { param($s) !$s.modified -and !$s.can_undo -and !$s.can_redo }
    Check-Document $s $original $false
    $result.assertions += 'Native valid typed timing draft stays staged until opening, then commits before the modal target is captured; Cancel and zero-lead no-op preserve the prepared edit/revision, actual processing uses prepared times, and Undo/Redo expose exactly two distinct edit-then-processor transactions'
    Click 'open'
    $null = Wait-State { param($s) $s.open }
    Configure $false $false $false $false
    Set-Flag 'addLeadOut' $true
    Set-Number 'leadOut' '2147483647'
    $beforeFailure = Wait-State { param($s) $s.open -and $s.fields.leadOut -ceq '2147483647' }
    Click 'accept'
    $s = Wait-State { param($s) $s.open -and $s.message -and !$s.owner_enabled -and !$s.processor_enabled }
    Check-Document $s $original $false
    if ($s.can_undo -or $s.can_redo -or $s.revision -ne $beforeFailure.revision -or
        ($s.line_ids -join ',') -cne ($beforeFailure.line_ids -join ',') -or
        $s.reported_error -cne '' -or !$s.message_processor_owned -or $s.message_title -cne 'Invalid timing' -or
        $s.message_text -cne 'Adding lead-in/out would produce a time outside the supported range. No subtitles were changed.' -or
        $s.options.numbers[1] -ne 2147483647) { throw 'Overflow failed to retain exact document/history/revision and show the processor-owned wx error while persisting accepted inputs.' }
    $failedGeneration = $s.generation
    Click 'message_ok'
    $s = Wait-State { param($s) $s.open -and !$s.message -and $s.processor_enabled -and !$s.owner_enabled -and $s.message_returned -eq 1 }
    if ($s.generation -ne $failedGeneration -or $s.fields.leadOut -cne '2147483647') { throw 'Dismissing the error replaced the dialog or discarded the invalid input.' }
    Check-Document $s $original $false
    Set-Number 'leadOut' '50'
    $leadOutOnly = @(@(1000,2050),@(1700,2600),@(2100,3050),@(3050,3950),@(3850,4550),@(5000,5950),@(6200,7150),@(7400,7950),@(8050,8550))
    $s = Accept-Expected $leadOutOnly
    if ($s.generation -ne $failedGeneration -or ($s.line_ids -join ',') -cne ($beforeFailure.line_ids -join ',')) { throw 'Correction did not succeed in the original dialog.' }
    Click 'undo'
    $s = Wait-State { param($s) !$s.modified -and $s.can_redo }
    Check-Document $s $original $false
    if ($s.can_undo) { throw 'Failed processing or correction created an extra undo entry.' }
    Click 'open'
    $null = Wait-State { param($s) $s.open }
    Set-Number 'leadOut' '2147483647'
    $beforeRedoFailure = Wait-State { param($s) $s.open -and $s.can_redo -and $s.fields.leadOut -ceq '2147483647' }
    Click 'accept'
    $s = Wait-State { param($s) $s.open -and $s.message }
    Check-Document $s $original $false
    if (!$s.can_redo -or $s.can_undo -or $s.revision -ne $beforeRedoFailure.revision -or $s.reported_error -cne '' -or
        ($s.line_ids -join ',') -cne ($beforeRedoFailure.line_ids -join ',') -or
        !$s.message_processor_owned -or $s.message_text -cne 'Adding lead-in/out would produce a time outside the supported range. No subtitles were changed.') { throw 'Overflow discarded the existing redo branch or mutated the document.' }
    Click 'message_ok'
    $null = Wait-State { param($s) $s.open -and !$s.message -and $s.message_returned -eq 2 }
    Key 'leadOut' 'Esc'
    $null = Wait-State { param($s) !$s.open -and $s.owner_enabled -and $s.can_redo }
    Click 'redo'
    $s = Wait-State { param($s) $s.modified -and !$s.can_redo }
    Check-Document $s $leadOutOnly $true
    Click 'reset'
    $null = Wait-State { param($s) !$s.modified -and !$s.can_undo -and $s.reported_error -ceq '' }
    $result.assertions += 'Real maximum-int lead-out prepares collision-rescued earlier candidates then fails atomically on the final row; exact wx error is SDK-hosted by the current processor, actual OK leaves the same input/dialog open, corrected native input succeeds once, and another real failure preserves the existing redo branch'
    Click 'open'
    $s = Wait-State { param($s) $s.open -and !$s.owner_enabled }
    Configure $true $false $false $true
    Click 'none'
    $s = Wait-State { param($s) !$s.fields.accept_enabled -and !$s.fields.Default -and !$s.fields.Alt -and !$s.fields.Café }
    Click 'Default'
    $null = Wait-State { param($s) $s.fields.Default -and !$s.fields.Alt -and !$s.fields.Café -and $s.fields.accept_enabled }
    Set-Number 'leadIn' '-1'
    $null = Wait-State { param($s) !$s.fields.accept_enabled }
    Set-Number 'leadIn' '2147483648'
    $null = Wait-State { param($s) !$s.fields.accept_enabled }
    Set-Number 'leadIn' '49'
    $beforeArrow = Wait-State { param($s) $s.fields.leadIn -ceq '49' -and $s.fields.accept_enabled }
    foreach ($arrow in @('Up', 'Down')) {
        Key 'leadIn' $arrow
        $s = Wait-State { param($s) $s.numeric_keyups -eq $beforeArrow.numeric_keyups + 1 }
        if ($s.fields.leadIn -cne '49' -or !$s.fields.accept_enabled) {
            throw 'A completed native textbox arrow gesture unexpectedly incremented or decremented the threshold.'
        }
        Check-Document $s $original $false
        if ($s.can_undo -or $s.can_redo) { throw 'Native textbox arrows changed document history.' }
        $beforeArrow = $s
    }
    Set-Number 'leadIn' '50'
    $s = Accept-Expected $selected $true
    $result.assertions += 'Modal production command, All/None style checks, selection-only Default filter and integer validation, completed native Up/Down textbox gestures do not increment/decrement or change document/history; textbox Enter accepts once and textbox Escape discards; filtering preserves unrelated comments/styles/rows and full metadata'
    Click 'undo'
    $s = Wait-State { param($s) !$s.modified -and $s.can_redo }
    Check-Document $s $original $false
    if ($s.can_undo) { throw 'Processor split one operation across multiple undo entries.' }
    Click 'redo'
    $s = Wait-State { param($s) $s.modified -and !$s.can_redo }
    Check-Document $s $selected $true
    Click 'reset'
    $null = Wait-State { param($s) !$s.modified -and !$s.can_undo }
    Click 'open'
    $null = Wait-State { param($s) $s.open }
    Configure $true $true $false $false
    Click 'all'
    $null = Wait-State { param($s) $s.fields.Default -and $s.fields.Alt -and $s.fields.Café }
    if ($CaptureDialogs) { Key 'leadIn' 'F10'; $null = Wait-State { param($s) $s.captureDone -eq 1 } }
    $s = Accept-Expected $leadAdjacent
    $result.assertions += 'Lead-in then lead-out then adjacency matches collision-limited boundaries, existing overlap exclusion, raw negative-distance bias 3876 ms and sub-centisecond 7975 ms; all non-timing event fields remain exact'
    Click 'reset'
    $null = Wait-State { param($s) !$s.modified -and !$s.can_undo }
    Click 'open'
    $null = Wait-State { param($s) $s.open }
    Configure $true $true $true $false
    $s = Accept-Expected $combined
    $result.assertions += 'Combined operation literal oracle verifies keyframes run after collision-limited leads and raw-ms adjacency rather than before either step'
    Click 'reset'
    $null = Wait-State { param($s) !$s.modified -and !$s.can_undo }
    Click 'open'
    $null = Wait-State { param($s) $s.open }
    Configure $false $false $true $false
    if ($CaptureDialogs) { Key 'startBefore' 'F10'; $null = Wait-State { param($s) $s.captureDone -eq 2 } }
    $s = Accept-Expected $keyframe
    $result.assertions += 'Keyframe-only literal oracle retains equal-frame no-op, asymmetric START/END midpoint boundaries, END keyframe-minus-one, and appended final video frame beyond the supplied keyframe list'
    Click 'open'
    $null = Wait-State { param($s) $s.open }
    Configure $true $false $false $false
    Set-Number 'leadIn' '123'
    Key 'leadIn' 'Esc'
    $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    Check-Document $s $keyframe $true
    if ($s.options.numbers[0] -ne 50) { throw 'Cancel persisted an unapplied timing input.' }
    Click 'open'
    $null = Wait-State { param($s) $s.open }
    Configure $true $false $false $false
    Set-Number 'leadIn' '321'
    Click 'cancel'
    $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    Check-Document $s $keyframe $true
    if ($s.options.numbers[0] -ne 50) { throw 'Cancel persisted an unapplied timing input.' }
    Click 'noKeys'
    Click 'open'
    $s = Wait-State { param($s) $s.open -and !$s.fields.keyframes_enabled }
    if ($s.fields.keyframes -or $s.fields.accept_enabled) { throw 'Unavailable keyframes did not clear/disable the snapping control and OK.' }
    Key 'cancel' 'Esc'
    $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    Check-Document $s $keyframe $true
    Click 'finish'
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0 -or (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Timing fixture did not exit normally.' }
    $finalEvents = @(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object { $_ -match '^(Dialogue|Comment):' })
    if (($finalEvents -join "`n") -cne ((Expected-Events $keyframe) -join "`n")) { throw 'Saved full ASS differs from the literal keyframe oracle.' }
    $config = (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json
    $p = $config.Tool.'Timing Post Processor'
    if ($p.Lead.IN -ne 50 -or $p.Lead.OUT -ne 50 -or $p.Threshold.'Adjacent Gap' -ne 250 -or $p.Threshold.'Adjacent Overlap' -ne 200 -or
        $p.Threshold.'Key Start Before' -ne 300 -or $p.Threshold.'Key Start After' -ne 300 -or $p.Threshold.'Key End Before' -ne 300 -or $p.Threshold.'Key End After' -ne 600 -or
        $p.'Adjacent Bias' -ne 0.5 -or $p.Enable.Lead.IN -or $p.Enable.Lead.OUT -or $p.Enable.Adjacent -or !$p.Enable.Keyframe -or $p.'Only Selection') { throw 'Complete persisted processor options differ from independently specified final accepted settings.' }
    $result.assertions += 'One-step Undo/Redo, Cancel and Escape preserve content/bookmarks; unavailable keys do not overwrite persisted enabled preference; final ASS and all 14 accepted options match independent literals'
    $result.status='passed'; $result.normal_exit=$true
} catch { $result.error=$_.Exception.ToString(); throw }
finally {
    $result.elapsed_ms=$watch.Elapsed.TotalMilliseconds
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose()
    if ($session) { $session.Dispose() }
}
