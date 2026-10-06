#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [ValidateSet('http', 'direct')] [string] $Transport = 'http',
    [ValidateSet('color', 'style')] [string] $Scenario = 'color',
    [ValidateRange(1024, 65535)] [int] $Port = 8888,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = $(if ($Scenario -eq 'color') { 'gacui-automation-' } else { 'gacui-automation-style-' })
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
            '-Transport', $Transport, '-Scenario', $Scenario, '-Port', [string]$Port, '-RunDirectory', $RunDirectory, '-Worker')) {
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
if ($Scenario -eq 'style') {
    Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/unicode.ass' -Destination (Join-Path $outputPath 'style-input.ass')
}
[IO.File]::WriteAllText((Join-Path $outputPath 'transport.txt'), "$Transport $Port")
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
        Start-Sleep -Milliseconds 25
    } while ($deadline.Elapsed.TotalSeconds -lt 5)
    throw 'Observed fixture state did not reach the required condition within five seconds.'
}
function Request([string] $Operation, [string] $WindowId = '', [string] $Command = '') {
    Check-Process
    $script:requestNumber++
    $number = $script:requestNumber
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    if ($Transport -eq 'http') {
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
    } else {
        $requestPath = Join-Path $outputPath "request-$number.txt"
        [IO.File]::WriteAllText("$requestPath.tmp", "$Operation`n$WindowId`n$Command", [Text.UTF8Encoding]::new($false))
        [IO.File]::Move("$requestPath.tmp", $requestPath)
        $responsePath = Join-Path $outputPath "response-$number.txt"
        while (!(Test-Path -LiteralPath $responsePath)) {
            Check-Process
            if ($deadline.Elapsed.TotalSeconds -ge 5) { throw 'Direct WindowsAutomationService response exceeded five seconds.' }
            Start-Sleep -Milliseconds 10
        }
        $body = Read-SharedText $responsePath
    }
    [IO.File]::WriteAllText((Join-Path $outputPath "request-$number-response.txt"), $body)
    [ordered]@{ sequence = $number; transport = $Transport; operation = $Operation; window_id = $WindowId;
        command = $Command; elapsed_ms = $deadline.Elapsed.TotalMilliseconds; response_file = "request-$number-response.txt" } |
        ConvertTo-Json -Compress | Add-Content -LiteralPath (Join-Path $outputPath 'requests.jsonl') -Encoding utf8NoBOM
    if ($Operation -eq 'IO' -and $body -cne 'Queued') { throw "Native automation IO rejected the command: $body" }
    return $body
}
function Window-Id([bool] $Picker, $ExpectedBounds = $null) {
    $tree = (Request 'Controls') | ConvertFrom-Json
    if ($tree.WindowManagement -ne 'MultiWindow') { throw 'Expected the actual native multi-window control tree.' }
    $title = $(if ($Picker) { 'Automation colour picker' } else { 'Automation colour owner' })
    if ($Scenario -eq 'style') {
        $state = Wait-State { param($s) $s.open -eq $Picker }
        $title = $(if ($Picker) { 'Select Color' } elseif ($state.style_open) { 'Style Editor' } else { 'Automation style owner' })
    }
    $windows = @($tree.MainWindow) + @($tree.SubWindows)
    $matches = @($windows | Where-Object { $_.title -ceq $title })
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
        if (!$found) { throw 'Actual control-tree bounds did not contain the observed target control geometry.' }
    }
    return [string]$matches[0].windowId
}
function Click-Target([string] $Name, [bool] $Picker) {
    $state = Wait-State { param($s) $s.open -eq $Picker }
    $target = $state.targets.$Name
    $point = $target.center
    if ($point.Count -ne 2) { throw "Observed fixture geometry missing for $Name." }
    $id = Window-Id $Picker $target.bounds
    $null = Request 'IO' $id "!LeftClick:$($point[0]),$($point[1])"
}
function Type-Target([string] $Name, [string] $Text, [bool] $Picker = $true) {
    Click-Target $Name $Picker
    $id = Window-Id $Picker
    $null = Request 'IO' $id '!KeyPress:Ctrl+A'
    $id = Window-Id $Picker
    $null = Request 'IO' $id "!Type:$Text"
}
function Assert-Color($State, [int[]] $Current, [int[]] $Committed) {
    if (($State.current -join ',') -ne ($Current -join ',') -or ($State.committed -join ',') -ne ($Committed -join ',')) {
        throw 'Actual dialog / committed-color observation did not match required RGB and independent alpha.'
    }
}
function Style-Scenario {
    $baseline = Wait-State { param($s) !$s.style_open -and !$s.open }
    $revision = $baseline.revision
    if ($baseline.can_undo -or $baseline.can_redo -or $baseline.modified -or !$baseline.events_unchanged -or $baseline.styles_count -ne 2) {
        throw 'Actual repository document seed is not a clean multi-style history baseline.'
    }
    $fields = $baseline.document.entry.Substring(7).Split(',')
    if ($fields.Count -ne 23) { throw 'Unexpected complete ASS style entry in actual seed.' }
    $fields[2] = '44.5'; $fields[3] = '&H40332211'; $fields[7] = '-1'; $fields[9] = '-1'
    $fields[11] = '115'; $fields[16] = '3.5'; $fields[18] = '9'; $fields[19] = '-120'
    $expectedEntry = 'Style: ' + ($fields -join ',')
    Click-Target 'open' $false
    $initial = Wait-State { param($s) $s.style_open -and $s.generation -eq 1 -and $s.preview.nonbackground_pixels -gt 100 }
    $initialPreview = $initial.preview.fingerprint
    foreach ($edit in @(@('fontsize','44.5'), @('margin0','-120'), @('outlineWidth','3.5'), @('scalex','115'))) {
        Type-Target $edit[0] $edit[1] $false
        $name = $edit[0]; $expected = [double]$edit[1]
        $null = Wait-State { param($s) $s.draft.$name -eq $expected }
    }
    Click-Target 'bold' $false
    $null = Wait-State { param($s) $s.draft.bold }
    Click-Target 'underline' $false
    $null = Wait-State { param($s) $s.draft.underline }
    Click-Target 'align9' $false
    $edited = Wait-State { param($s) $s.draft.alignment -eq 9 -and $s.preview.nonbackground_pixels -gt 100 }
    if ($edited.revision -ne $revision -or $edited.document.entry -cne $baseline.document.entry -or $edited.can_undo -or
        $edited.preview.fingerprint -ceq $initialPreview) { throw 'Style draft/actual libass preview failed to remain separate from document history.' }
    $result.assertions += 'Multiple numeric, checkbox and alignment inputs change draft and actual preview without document mutation'
    Click-Target 'color0' $false
    $null = Wait-State { param($s) $s.open }
    Type-Target 'ass' '&H332211&'
    $nested = Wait-State { param($s) ($s.current -join ',') -eq '17,34,51,0' }
    if ($nested.revision -ne $revision) { throw 'Nested RGB-only ASS preview mutated the document.' }
    Type-Target 'alpha' '&HA0&'
    $null = Wait-State { param($s) ($s.current -join ',') -eq '17,34,51,160' }
    Click-Target 'cancel' $true
    $restored = Wait-State { param($s) !$s.open -and $s.style_open -and ($s.draft.primary -join ',') -eq '255,255,255,0' }
    if ($restored.revision -ne $revision -or $restored.document.entry -cne $baseline.document.entry) { throw 'Nested color cancellation failed to restore draft/document.' }
    $result.assertions += 'Nested RGB-only ASS preserves alpha and independent alpha cancellation restores live style draft'
    Click-Target 'color0' $false
    $null = Wait-State { param($s) $s.open }
    Type-Target 'ass' '&H332211&'
    $null = Wait-State { param($s) ($s.current -join ',') -eq '17,34,51,0' }
    Type-Target 'alpha' '&H40&'
    $null = Wait-State { param($s) ($s.current -join ',') -eq '17,34,51,64' }
    Click-Target 'accept' $true
    $accepted = Wait-State { param($s) !$s.open -and ($s.draft.primary -join ',') -eq '17,34,51,64' }
    if ($accepted.revision -ne $revision -or $accepted.document.entry -cne $baseline.document.entry) { throw 'Nested color acceptance committed the document before Apply.' }
    Click-Target 'apply' $false
    $applied = Wait-State { param($s) $s.applies -eq 1 -and $s.revision -eq ($revision + 1) }
    if (!$applied.style_open -or $applied.document.entry -cne $expectedEntry -or !$applied.events_unchanged -or
        !$applied.can_undo -or $applied.can_redo -or !$applied.modified -or $applied.styles_count -ne 2) {
        throw 'Actual ApplyStyle did not commit the complete expected style as one history entry while keeping the dialog open.'
    }
    $result.assertions += 'Apply commits the complete expected ASS style once via actual SubtitleDocument.ApplyStyle'
    Type-Target 'fontsize' '99' $false
    $null = Wait-State { param($s) $s.draft.fontsize -eq 99 }
    Click-Target 'cancel' $false
    $closed = Wait-State { param($s) !$s.style_open -and $s.completions -eq 1 }
    if ($closed.revision -ne ($revision + 1) -or $closed.document.entry -cne $expectedEntry) { throw 'Style Cancel after Apply committed the later unaccepted draft.' }
    Click-Target 'undo' $false
    $undone = Wait-State { param($s) $s.undoes -eq 1 -and $s.revision -eq ($revision + 2) }
    if ($undone.document.entry -cne $baseline.document.entry -or !$undone.events_unchanged -or $undone.modified -or $undone.can_undo -or !$undone.can_redo) {
        throw 'Actual Undo did not restore full style/events/clean checkpoint and history.'
    }
    Click-Target 'redo' $false
    $redone = Wait-State { param($s) $s.redoes -eq 1 -and $s.revision -eq ($revision + 3) }
    if ($redone.document.entry -cne $expectedEntry -or !$redone.events_unchanged -or !$redone.modified -or !$redone.can_undo -or $redone.can_redo) {
        throw 'Actual Redo did not restore the full committed style/events/history.'
    }
    $result.assertions += 'Cancel preserves applied style; actual Undo and Redo restore full style/events/checkpoint and revisions'
    Click-Target 'open' $false
    $reopened = Wait-State { param($s) $s.style_open -and $s.generation -eq 2 -and $s.preview.nonbackground_pixels -gt 100 }
    if ($reopened.draft.entry -cne $expectedEntry) { throw 'Reopened actual Style dialog did not load the complete committed style.' }
    Click-Target 'cancel' $false
    $final = Wait-State { param($s) !$s.style_open -and $s.completions -eq 2 }
    if ($final.document.entry -cne $expectedEntry -or $final.revision -ne ($revision + 3)) { throw 'Reopened Cancel changed committed style or history.' }
}
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    if ($Scenario -eq 'style') { Style-Scenario }
    else {
    $null = Wait-State { param($s) !$s.open }
    Click-Target 'open' $false
    $null = Wait-State { param($s) $s.open -and $s.generation -eq 1 }
    Type-Target 'red' '42'
    $null = Wait-State { param($s) $s.current[0] -eq 42 }
    Type-Target 'green' '131'
    $null = Wait-State { param($s) $s.current[1] -eq 131 }
    Type-Target 'blue' '219'
    $state = Wait-State { param($s) ($s.current -join ',') -eq '42,131,219,128' }
    Assert-Color $state @(42,131,219,128) @(1,2,3,128)
    $result.assertions += 'RGB input changes dialog color without committing or changing alpha'
    Type-Target 'ass' '&H332211&'
    $state = Wait-State { param($s) ($s.current -join ',') -eq '17,34,51,128' }
    Assert-Color $state @(17,34,51,128) @(1,2,3,128)
    Type-Target 'alpha' '&H40&'
    $state = Wait-State { param($s) ($s.current -join ',') -eq '17,34,51,64' }
    Assert-Color $state @(17,34,51,64) @(1,2,3,128)
    Click-Target 'cancel' $true
    $state = Wait-State { param($s) !$s.open -and $s.callbacks -eq 1 }
    Assert-Color $state @(1,2,3,128) @(1,2,3,128)
    if ($state.cancels -ne 1 -or $state.accepts -ne 0) { throw 'Cancel changed the committed-color update count.' }
    $result.assertions += 'Cancel completes once without committing the edited color'
    Click-Target 'open' $false
    $null = Wait-State { param($s) $s.open -and $s.generation -eq 2 }
    Type-Target 'ass' '&HC3B2A1&'
    $null = Wait-State { param($s) ($s.current -join ',') -eq '161,178,195,128' }
    Type-Target 'alpha' '&HFF&'
    $state = Wait-State { param($s) ($s.current -join ',') -eq '161,178,195,255' }
    Assert-Color $state @(161,178,195,255) @(1,2,3,128)
    Click-Target 'accept' $true
    $state = Wait-State { param($s) !$s.open -and $s.callbacks -eq 2 }
    Assert-Color $state @(161,178,195,255) @(161,178,195,255)
    if ($state.cancels -ne 1 -or $state.accepts -ne 1) { throw 'Accept did not commit exactly once.' }
    $result.assertions += 'ASS BGR and independent alpha accept through one completed callback and committed-color update'
    }
    $id = Window-Id $false
    $null = Request 'IO' $id '!Exit'
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0 -or !(Test-Path -LiteralPath (Join-Path $outputPath 'fixture-result.txt')) -or
        (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Fixture did not complete normal bounded shutdown.' }
    $result.normal_exit = $true
    $result.status = 'passed'
} catch {
    $result.error = $_.Exception.ToString()
    if ($result.error -match 'prerequisite_missing') { $result.status = 'prerequisite_missing' }
    throw
} finally {
    $result.elapsed_ms = [Math]::Round($watch.Elapsed.TotalMilliseconds, 1)
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose()
    if ($session) { $session.Dispose() }
}
