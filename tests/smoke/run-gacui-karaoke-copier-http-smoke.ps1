#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [switch] $CaptureDialogs,
    [ValidateRange(1024, 65535)] [int] $Port = 8910,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
$Transport = 'http'
$Scenario = 'karaoke-copier'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-karaoke-copier-'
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
        if (!$process.WaitForExit(155000)) {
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
            timeout_seconds = 160; request_timeout_seconds = 5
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
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/karaoke-copier.ass.in' -Destination (Join-Path $outputPath 'input.ass')
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/karaoke-copier-empty.ass.in' -Destination (Join-Path $outputPath 'empty.ass')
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
    $failure = Join-Path $outputPath 'fixture-result.txt'
    if (Test-Path -LiteralPath $failure) {
        $failureText = Read-SharedText $failure
        if ($failureText -match '(?m)^STATUS failed\b') {
            [IO.File]::WriteAllText((Join-Path $outputPath 'actual-exit.json'), ([ordered]@{exit_code=$null; exit_status='unknown'; has_exited=$session.Process.HasExited; observed_process_id=$session.Process.Id} | ConvertTo-Json))
            throw $failureText
        }
    }
    if ($watch.Elapsed.TotalSeconds -ge 145) { throw 'Automation worker exceeded its bounded scenario deadline.' }
    if ($session.Process.HasExited) {
        [IO.File]::WriteAllText((Join-Path $outputPath 'actual-exit.json'), ([ordered]@{exit_code=$null; exit_status='unknown'; has_exited=$true; observed_process_id=$session.Process.Id} | ConvertTo-Json))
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
function Window-Id([string] $ExpectedWindowId, $ExpectedBounds, [string] $WindowTitle) {
    $identity = [UInt64]0
    if ($ExpectedWindowId -cnotmatch '^[1-9][0-9]*$' -or ![UInt64]::TryParse($ExpectedWindowId, [ref]$identity)) { throw 'Observed target has an invalid native window identity.' }
    if (!$ExpectedBounds -or $ExpectedBounds.x2 -le $ExpectedBounds.x1 -or $ExpectedBounds.y2 -le $ExpectedBounds.y1) { throw 'Observed target has invalid control bounds.' }
    $tree = (Request 'Controls') | ConvertFrom-Json
    if ($tree.WindowManagement -ne 'MultiWindow') { throw 'Expected the actual native multi-window control tree.' }
    $windows = @($tree.MainWindow) + @($tree.SubWindows) + @($tree.Popups)
    $identities = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($window in $windows) {
        $id = [string]$window.windowId
        $numeric = [UInt64]0
        if ($id -cnotmatch '^[1-9][0-9]*$' -or ![UInt64]::TryParse($id, [ref]$numeric)) { throw 'Actual tree contains an invalid native window identity.' }
        if (!$identities.Add($id)) { throw 'Actual tree contains a duplicate native window identity.' }
    }
    $matches = @($windows | Where-Object { [string]$_.windowId -ceq $ExpectedWindowId })
    if ($matches.Count -eq 0) { return $null }
    if ($matches.Count -ne 1 -or !$matches[0].composition) { throw 'Actual tree did not uniquely expose a valid requested native window.' }
    if ($matches[0].title -cne $WindowTitle) { return $null }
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
        $id = Window-Id $target.window_id $target.bounds $target.window_title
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
function Set-Flag([string] $Name, [bool] $Value) {
    $s = Wait-State { param($s) $s.open -and !$s.message }
    if ([bool]$s.fields.$Name -ne $Value) { Click $Name }
    $null = Wait-State { param($s) [bool]$s.fields.$Name -eq $Value }
}
function Styles([int] $Source = 1, [int] $Target = 2) {
    foreach ($pair in @(@('sourceStyle', $Source), @('targetStyle', $Target))) {
        $name = [string] $pair[0]; $index = [int] $pair[1]
        Click $name; Key $name 'Home'
        for ($i = 0; $i -lt $index; $i++) { Key $name 'Down' }
        Key $name 'Enter'
        $null = Wait-State { param($s) $s.fields.$name -eq $index }
    }
}
function Pair([int] $Source, [int] $Target, [int] $Stages) {
    return Wait-State { param($s) $s.open -and !$s.message -and $s.fields.source_row -eq $Source -and $s.fields.target_row -eq $Target -and $s.fields.stages -eq $Stages }
}
function Matching-Key([string] $Name) {
    $before = Wait-State { param($s) $s.open -and !$s.message -and $s.fields.focused_control -ceq 'targetText' }
    Key 'targetText' $Name
    return Wait-State { param($s) $s.key_release_sequence -gt $before.key_release_sequence }
}
function Check-ActionState($State) {
    $pair = $State.fields.source_row -ge 0 -and $State.fields.target_row -ge 0
    $selection = $State.fields.source_selected -gt 0 -or $State.fields.target_selected -gt 0
    if (!$State.fields.startEnabled -or !$State.fields.closeEnabled -or
        $State.fields.linkEnabled -ne ($pair -and $selection) -or $State.fields.unlinkEnabled -ne ($State.fields.groups -gt 0) -or
        $State.fields.skipSourceEnabled -ne $pair -or $State.fields.skipTargetEnabled -ne $pair -or $State.fields.acceptEnabled -ne $pair) { throw 'Real action enablement differs from the independent pair/selection/group contract.' }
}
function Untouched($State, $Before) {
    if (($State.events -join "`n") -cne ($Before.events -join "`n") -or $State.revision -ne $Before.revision -or
        $State.can_undo -ne $Before.can_undo -or $State.can_redo -ne $Before.can_redo -or $State.modified -ne $Before.modified -or
        $State.active -ne $Before.active -or $State.anchor -ne $Before.anchor -or ($State.selected -join ',') -cne ($Before.selected -join ',') -or
        ($State.caret -join ',') -cne ($Before.caret -join ',')) { throw 'Staging changed document events, selection, revision or history.' }
}
function Capture([string] $Name) {
    if ($CaptureDialogs) {
        $s = Wait-State { param($s) $null -ne $s.targets.$Name }
        $before = $s.captures; Key $Name 'F10'
        $null = Wait-State { param($s) $s.captures -gt $before }
    }
}
function Notify([string] $Text, [string] $Title = 'Kanji timing', [int] $Icon = 1) {
    $s = Wait-State { param($s) $s.message }
    if ($s.message_title -cne $Title -or $s.message_text -cne $Text -or $s.message_icon -ne $Icon -or !$s.message_request_active -or !$s.message_owner_is_copier) { throw 'Production notification differs from literal contract or current-dialog ownership.' }
    Click 'message_OK'
    $null = Wait-State { param($s) !$s.message -and !$s.message_request_active }
}
function Decision([string] $Answer, [int] $ExpectedResult) {
    $s = Wait-State { param($s) $s.message }
    if ($s.message_title -cne 'Kanji timing' -or $s.message_text -cne 'The unmatched destination text will be discarded. Accept this line anyway?' -or
        $s.message_icon -ne 3 -or $s.message_default_result -ne 3 -or !$s.message_owner_is_copier -or !$s.message_request_active -or !$s.targets.message_Yes -or !$s.targets.message_No) { throw 'Unlinked text did not reach real current-dialog-owned decision controls with default No.' }
    $returned = $s.message_returned
    if ($CaptureDialogs) { Key 'message_Yes' 'F10' }
    if ($Answer -eq 'DefaultNo') {
        $null = Wait-State { param($s) $s.message -and $s.message_focused_button -ceq 'No' }
        Key 'message_No' 'Enter'
    } else { Click "message_$Answer" }
    $s = Wait-State { param($s) !$s.message -and !$s.message_request_active -and $s.message_returned -eq $returned + 1 }
    if ($s.message_last_result -ne $ExpectedResult) { throw 'Actual message decision result did not propagate.' }
    if ($ExpectedResult -eq 3) { $s = Wait-State { param($s) !$s.message -and $s.fields.target_focused } }
    return $s
}
function Enter-TailWarning {
    $before = Wait-State { param($s) $s.open -and !$s.message -and $s.fields.focused_control -ceq 'targetText' -and $s.fields.source_remaining -eq 0 -and $s.fields.target_remaining -gt 0 }
    $matching = Resolve-Target 'targetText'
    $null = Request 'IO' $matching.id '!KeyDown:Enter'
    $warning = Wait-State { param($s) $s.message -and $s.message_request_active -and $s.message_created -eq $before.message_created + 1 }
    if ($warning.message_returned -ne $before.message_returned) { throw 'Tail warning returned before the opening Enter was released.' }
    $choice = Resolve-Target 'message_No'
    $null = Request 'IO' $choice.id '!KeyUp:Enter'
    $identity = Window-Id $choice.target.window_id $choice.target.bounds $choice.target.window_title
    if (!$identity) { throw 'Releasing the opening Enter dismissed the warning window.' }
    $released = Wait-State { param($s) $s.message -and $s.message_request_active -and $s.message_created -eq $warning.message_created -and $s.message_returned -eq $warning.message_returned }
    [ordered]@{matching_window_id=$matching.id; warning_window_id=$identity; released_key='Enter'; message_created=$released.message_created; message_returned=$released.message_returned; request_active=$released.message_request_active} |
        ConvertTo-Json -Compress | Add-Content -LiteralPath (Join-Path $outputPath 'warning-enter-releases.jsonl') -Encoding utf8NoBOM
}
function Reload-Fixture([bool] $Empty = $false) {
    $name = $(if ($Empty) { 'empty' } else { 'reload' })
    $count = $(if ($Empty) { 0 } else { 13 })
    $before = Wait-State { param($s) !$s.open -and $s.owner_enabled -and $s.geometry_ready -and $null -ne $s.targets.$name }
    Click $name
    $transition = Wait-State { param($s) $s.file_open_requests -eq $before.file_open_requests + 1 -and ($s.message -or $s.revision -eq $before.revision + 1) }
    if ($before.modified -or $before.draft) {
        if (!$transition.message -or !$transition.message_request_active -or !$transition.message_owner_is_editor -or
            $transition.message_title -cne 'Unsaved subtitle changes' -or
            $transition.message_text -cne "Save your subtitle changes, including pending audio timing?`nYes: Save. No: Discard. Cancel: Keep editing." -or
            $transition.message_icon -ne 3 -or !$transition.targets.message_Yes -or !$transition.targets.message_No) { throw 'Reload did not expose the production owner-owned discard confirmation.' }
        Click 'message_No'
        $null = Wait-State { param($s) !$s.message -and !$s.message_request_active -and $s.message_returned -eq $transition.message_returned + 1 }
    } elseif ($transition.message) { throw 'Pristine reload unexpectedly requested discard confirmation.' }
    $loaded = Wait-State { param($s) !$s.open -and !$s.loading -and !$s.message -and $s.owner_enabled -and $s.revision -eq $before.revision + 1 -and $s.events.Count -eq $count -and !$s.modified -and !$s.can_undo -and !$s.can_redo }
    $expected = $(if ($Empty) { @() } else { @($original) })
    $active = $(if ($Empty) { -1 } else { 0 })
    $selection = $(if ($Empty) { '' } else { '0' })
    if (($loaded.events -join "`n") -cne ($expected -join "`n") -or $loaded.active -ne $active -or $loaded.anchor -ne $active -or
        ($loaded.selected -join ',') -cne $selection -or ($loaded.caret -join ',') -cne '0,0,0' -or
        $loaded.next_enabled -ne !$Empty -or $loaded.draft -or
        (!$Empty -and ($loaded.owner_start -cne '0:00:00.00' -or $loaded.owner_end -cne '0:00:01.00'))) { throw 'Reload completion differs from the complete pristine document/bookmark and production projection oracle.' }
    return $loaded
}
function Tail-Pair([bool] $Long) {
    Click 'open'; $null = Wait-State { param($s) $s.open }
    Styles; Set-Flag 'interpolate' $false; Click 'start'; $null = Pair 1 2 0
    $steps = $(if ($Long) { 5 } else { 4 })
    for ($i = 0; $i -lt $steps; $i++) {
        Click 'skipSource'; $null = Pair (3 + 2 * $i) (2 + 2 * $i) 0
        Click 'skipTarget'; $null = Pair (3 + 2 * $i) (4 + 2 * $i) 0
    }
    Click 'targetText'; Key 'targetText' 'Enter'
    return Wait-State { param($s) $s.fields.groups -eq 1 -and $s.fields.source_remaining -eq 0 }
}
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $baseline = Wait-State { param($s) !$s.open -and $s.geometry_ready }
    $original = @(Get-Content 'tests/smoke/fixtures/gacui/karaoke-copier.ass.in' | Where-Object { $_ -match '^(Dialogue|Comment):' })
    if (($baseline.events -join "`n") -cne ($original -join "`n") -or ($baseline.selected -join ',') -cne '0,5' -or $baseline.active -ne 5 -or ($baseline.caret -join ',') -cne '2,1,2' -or $baseline.can_undo -or $baseline.modified) { throw 'Complex literal ASS/selection baseline differs.' }
    Click 'open'; $s = Wait-State { param($s) $s.open -and !$s.owner_enabled -and $s.geometry_ready }
    Check-ActionState $s
    if ($s.fields.previousEnabled) { throw 'Previous was enabled before any pair transition.' }
    $buttonWidth = $s.targets.close.bounds.x2 - $s.targets.close.bounds.x1
    if ($s.targets.help.bounds.y1 -ne $s.targets.close.bounds.y1 -or $s.targets.help.bounds.x2 -ge $s.targets.close.bounds.x1 -or
        $buttonWidth -ge ($s.targets.targetText.bounds.x2 - $s.targets.targetText.bounds.x1) / 3) { throw 'Help left / compact Close footer geometry differs.' }
    Click 'start'; Notify 'Select source and destination styles first.' 'Error' 3
    Styles; Set-Flag 'interpolate' $true; Click 'start'; $s = Pair 1 2 0
    Check-ActionState $s
    if ($s.fields.focused_control -cne 'targetText') { throw 'Start did not focus matching target input.' }
    if ($s.fields.source_selected -ne 1 -or $s.fields.target_selected -ne 1) { throw 'Shared romaji/kana interpolation did not select ka / か.' }
    Click 'accept'; Notify 'Group all of the source text.'
    Click 'targetText'; Key 'targetText' 'Enter'
    $s = Wait-State { param($s) $s.fields.groups -eq 1 }
    if ($s.fields.output -cne '{\k10}か') { throw 'First kana literal duration/output differs or key-up linked twice.' }
    Key 'targetText' 'Backspace'; $s = Wait-State { param($s) $s.fields.groups -eq 0 }
    if ($s.fields.source_remaining -ne 2 -or $s.fields.target_remaining -ne 2 -or $s.fields.source_selected -ne 1 -or $s.fields.target_selected -ne 1) { throw 'Unlink did not restore its exact selection.' }
    Key 'targetText' 'Enter'; $null = Wait-State { param($s) $s.fields.groups -eq 1 }
    Capture 'targetText'; $null = Matching-Key 'Enter'; $s = Pair 3 4 1; Untouched $s $baseline
    if ($s.fields.focused_control -cne 'targetText') { throw 'Native Accept transition did not restore matching input focus.' }
    if (!$s.fields.previousEnabled) { throw 'Previous was not enabled after an accepted pair transition.' }
    $result.assertions += 'Native Enter links the final selected source group before accepting; Enter/Backspace are keydown-only; kana matcher and normalized source durations are reused'
    Styles 2 2; Click 'start'; Notify 'The source and destination styles must be different.' 'Error' 3
    $s = Pair 3 4 1; Untouched $s $baseline
    Styles; Set-Flag 'interpolate' $false
    if (($s.fields.targetTextSelection -join ',') -cne '0,2') { throw 'Combining grapheme highlight is not two original UTF-16 units.' }
    Click 'link'; $s = Wait-State { param($s) $s.fields.groups -eq 1 }
    if ($s.fields.focused_control -cne 'link') { throw 'Non-transition Link unexpectedly stole native button focus.' }
    if ($s.fields.output -cne '{\k10}é' -or ($s.fields.targetTextSelection -join ',') -cne '0,2') { throw 'Combining text bytes or non-BMP selection were changed/split.' }
    Click 'link'; $null = Wait-State { param($s) $s.fields.groups -eq 2 }
    Click 'targetText'; Enter-TailWarning; $s = Decision 'DefaultNo' 3
    if ($s.fields.stages -ne 1 -or $s.fields.output -cne '{\k10}é{\k10}🙂') { throw 'Declined loss confirmation changed staged/current output.' }
    Click 'link'; $s = Wait-State { param($s) $s.fields.groups -eq 3 }
    if ($s.fields.output -cne '{\k10}é{\k10}🙂{\k0}Z') { throw 'Zero-source target-only link differs.' }
    Click 'targetText'; Key 'targetText' 'Backspace'; $s = Wait-State { param($s) $s.fields.groups -eq 2 }
    if ($s.fields.source_selected -ne 0 -or $s.fields.target_selected -ne 1) { throw 'Unlink lost one-sided group selection.' }
    Click 'link'; $null = Wait-State { param($s) $s.fields.groups -eq 3 }
    Click 'targetText'; Key 'targetText' 'Enter'; $s = Pair 5 6 2; Untouched $s $baseline
    Click 'skipSource'; $s = Pair 7 6 2
    if ($s.fields.focused_control -cne 'targetText') { throw 'Skip Source did not focus matching target input.' }
    $null = Matching-Key 'Right'; $null = Wait-State { param($s) $s.fields.target_selected -eq 2 }
    $null = Matching-Key 'Enter'; $s = Wait-State { param($s) $s.fields.groups -eq 1 }
    if ($s.fields.output -cne '{\k20}La' -or $s.fields.stages -ne 2 -or $s.fields.source_row -ne 7 -or $s.fields.target_row -ne 6) { throw 'Keyboard after Skip Source linked the wrong pair or activated the navigation button.' }
    $null = Matching-Key 'Backspace'; $null = Wait-State { param($s) $s.fields.groups -eq 0 }
    Click 'skipTarget'; $s = Pair 7 8 2
    if ($s.fields.focused_control -cne 'targetText') { throw 'Skip Target did not focus matching target input.' }
    $null = Matching-Key 'Enter'; $s = Pair 9 10 3
    if ($s.fields.groups -ne 0 -or $s.fields.source_remaining -ne 1 -or $s.fields.focused_control -cne 'targetText') { throw 'Native Enter after Skip Target did not link/accept exactly once and focus the next pair.' }
    Click 'previous'; $null = Pair 7 8 2
    Click 'previous'; $s = Pair 7 6 2
    if ($s.fields.focused_control -cne 'targetText') { throw 'Previous did not focus matching target input.' }
    $null = Matching-Key 'Right'; $null = Wait-State { param($s) $s.fields.target_selected -eq 2 }
    Click 'previous'; $s = Pair 5 6 2
    Check-ActionState $s
    $result.assertions += 'Invalid Start retains stages; real Yes/No declines loss; combining/non-BMP/one-sided groups preserve bytes; pair transitions restore focus and immediate native keys address the exact pair without extra clicks'
    Click 'targetText'
    for ($i=0; $i -lt 4; $i++) { Key 'targetText' 'Right' }
    $null = Wait-State { param($s) $s.fields.target_selected -eq 5 }
    Key 'targetText' 'Enter'; $null = Wait-State { param($s) $s.fields.groups -eq 1 }
    Key 'targetText' 'Right'; $null = Wait-State { param($s) $s.fields.target_selected -eq 2 }
    Click 'link'; $s = Wait-State { param($s) $s.fields.groups -eq 2 }
    if ($s.fields.output -cne '{\k10}Latin{\k15}XY') { throw 'Comment source/kt gap/truncated duration output differs.' }
    Click 'accept'; $null = Pair 7 8 3
    Click 'link'; $s = Wait-State { param($s) $s.fields.groups -eq 1 }
    if ($s.fields.output -cne '{\k20}') { throw 'End-target empty drawing group differs.' }
    Click 'unlink'; $s = Wait-State { param($s) $s.fields.groups -eq 0 }
    if ($s.fields.source_selected -ne 1 -or $s.fields.target_selected -ne 0) { throw 'Source-only group unlink selection differs.' }
    Click 'link'; $null = Wait-State { param($s) $s.fields.groups -eq 1 }
    Click 'accept'; $null = Pair 9 10 4
    Click 'targetText'; Key 'targetText' 'Down'; $null = Wait-State { param($s) $s.fields.source_selected -eq 0 }
    Key 'targetText' 'Left'; $null = Wait-State { param($s) $s.fields.target_selected -eq 0 }
    Key 'targetText' 'Up'; Key 'targetText' 'Right'; $null = Wait-State { param($s) $s.fields.source_selected -eq 1 -and $s.fields.target_selected -eq 1 }
    Click 'link'; $null = Wait-State { param($s) $s.fields.output -ceq '{\k30}C' }
    Click 'accept'; $s = Decision 'Yes' 2; $null = Pair 11 12 5
    Click 'previous'; $null = Pair 9 10 4
    Click 'link'; $null = Wait-State { param($s) $s.fields.groups -eq 1 }
    Click 'accept'; $s = Decision 'Yes' 2; $null = Pair 11 12 5
    Click 'targetText'; Key 'targetText' 'Enter'
    $s = Wait-State { param($s) !$s.message -and $s.fields.output -ceq '{\k40}Q' -and $s.fields.source_remaining -eq 0 -and $s.fields.target_remaining -eq 8 }
    Enter-TailWarning; $s = Decision 'DefaultNo' 3
    if ($s.fields.stages -ne 5 -or $s.fields.groups -ne 1 -or $s.fields.source_row -ne 11 -or $s.fields.target_row -ne 12 -or $s.fields.target_remaining -ne 8) { throw 'Long-tail default No staged, advanced, or implicitly linked target text.' }
    Untouched $s $baseline
    Capture 'targetText'; Key 'targetText' 'Esc'
    $committed = Wait-State { param($s) !$s.open -and $s.owner_enabled -and $s.can_undo -and $s.modified }
    $expected = @($original)
    $expected[2] = 'Dialogue: 2,0:00:02.00,0:00:03.00,Target,Kana,7,8,9,target,{\k10}か{\k30}な'
    $expected[4] = 'Dialogue: 4,0:00:04.00,0:00:05.00,Target,Emoji,13,14,15,target,{\k10}é{\k10}🙂{\k0}Z'
    $expected[6] = 'Dialogue: 6,0:00:06.00,0:00:07.00,Target,Latin,19,20,21,target,{\k10}Latin{\k15}XY'
    $expected[8] = 'Dialogue: 8,0:00:08.00,0:00:09.00,Target,Drawing,25,26,27,empty,{\k20}'
    $expected[10] = 'Dialogue: 10,0:00:10.00,0:00:11.00,Target,Last,31,32,33,last,{\k30}C'
    if (($committed.events -join "`n") -cne ($expected -join "`n") -or $committed.revision -ne $baseline.revision + 1 -or
        ($committed.selected -join ',') -cne '0,5' -or $committed.active -ne 5 -or $committed.anchor -ne $baseline.anchor -or ($committed.caret -join ',') -cne '2,1,2') { throw 'Atomic copier commit differs from complete literal events/history/bookmark oracle.' }
    Click 'undo'; $s = Wait-State { param($s) $s.can_redo -and !$s.can_undo }
    if (($s.events -join "`n") -cne ($original -join "`n") -or $s.modified -or ($s.selected -join ',') -cne '0,5' -or ($s.caret -join ',') -cne '2,1,2') { throw 'Single Undo failed to restore all replacements/bookmark.' }
    Click 'redo'; $s = Wait-State { param($s) $s.can_undo -and !$s.can_redo }
    if (($s.events -join "`n") -cne ($expected -join "`n") -or !$s.modified) { throw 'Single Redo failed to restore all replacements.' }
    $result.assertions += 'All five accepted replacements commit once on Escape; a refused long-tail line remains entirely pristine; one Undo/Redo restores full events and noncontiguous selection/caret'
    foreach ($long in @($false, $true)) {
        $before = Reload-Fixture
        $s = Tail-Pair $long
        $tailLength = $(if ($long) { 8 } else { 1 })
        $partial = $(if ($long) { '{\k40}Q' } else { '{\k30}C' })
        if ($s.fields.target_remaining -ne $tailLength -or $s.fields.output -cne $partial -or $s.fields.stages -ne 0) { throw 'Tail fixture did not reach independent unlinked literal boundary.' }
        Enter-TailWarning; $s = Decision 'DefaultNo' 3
        if ($s.fields.target_remaining -ne $tailLength -or $s.fields.output -cne $partial -or $s.fields.stages -ne 0 -or $s.fields.groups -ne 1) { throw 'Default No staged, advanced, or added zero-duration tail groups.' }
        Capture 'targetText'; Click 'close'; $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
        Untouched $s $before
    }
    $result.assertions += 'Single and long selected/unselected tails default to native No; restored matching focus and immediate Close leave refused lines/history pristine'
    $before = Reload-Fixture
    $null = Tail-Pair $true; Enter-TailWarning; $s = Decision 'Yes' 2; $null = Pair -1 -1 1
    Click 'close'; $s = Wait-State { param($s) !$s.open -and $s.owner_enabled -and $s.can_undo }
    $yesEvents = @($original)
    $yesEvents[12] = 'Dialogue: 12,0:00:12.00,0:00:13.00,Target,Long,37,38,39,long,{\k40}Q'
    if (($s.events -join "`n") -cne ($yesEvents -join "`n") -or $s.revision -ne $before.revision + 1) { throw 'Explicit Yes did not stage exactly the linked prefix or altered other events.' }
    Click 'undo'; $s = Wait-State { param($s) !$s.can_undo -and $s.can_redo }
    if (($s.events -join "`n") -cne ($original -join "`n") -or $s.modified) { throw 'Explicit-Yes commit Undo did not restore the full long tail.' }
    $before = Reload-Fixture
    $null = Tail-Pair $true; Enter-TailWarning; $s = Decision 'DefaultNo' 3
    for ($i=0; $i -lt 7; $i++) { Key 'targetText' 'Right' }
    $null = Wait-State { param($s) $s.fields.target_selected -eq 8 }
    Click 'link'; $s = Wait-State { param($s) $s.fields.groups -eq 2 -and $s.fields.target_remaining -eq 0 }
    if ($s.fields.output -cne '{\k40}Q{\k0}LONGTAIL') { throw 'Explicit Link after No did not preserve the full target tail.' }
    Click 'targetText'; Key 'targetText' 'Enter'; $null = Pair -1 -1 1
    Click 'close'; $s = Wait-State { param($s) !$s.open -and $s.owner_enabled -and $s.can_undo }
    $relinkedEvents = @($original)
    $relinkedEvents[12] = 'Dialogue: 12,0:00:12.00,0:00:13.00,Target,Long,37,38,39,long,{\k40}Q{\k0}LONGTAIL'
    if (($s.events -join "`n") -cne ($relinkedEvents -join "`n") -or $s.revision -ne $before.revision + 1) { throw 'No-then-relink complete-event oracle differs.' }
    $result.assertions += 'Only explicit native Yes permits long-tail discard; No followed by explicit Link preserves the whole tail and Enter accepts without another loss prompt'
    $fresh = Reload-Fixture
    Click 'open'; $null = Wait-State { param($s) $s.open }; Styles; Set-Flag 'interpolate' $true; Click 'start'; $null = Pair 1 2 0
    Click 'link'; $null = Wait-State { param($s) $s.fields.groups -eq 1 }; Click 'link'; $null = Wait-State { param($s) $s.fields.groups -eq 2 }; Click 'accept'; $null = Pair 3 4 1
    $s = Wait-State { param($s) $s.open }; $resolved = Resolve-Target 'targetText'; $id = $resolved.id
    $null = Request 'IO' $id '!Exit'; $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }; Untouched $s $fresh
    Click 'open'; $null = Wait-State { param($s) $s.open }; Styles; Click 'start'; $null = Pair 1 2 0
    Click 'link'; $null = Wait-State { param($s) $s.fields.groups -eq 1 }; Click 'link'; $null = Wait-State { param($s) $s.fields.groups -eq 2 }; Click 'accept'; $null = Pair 3 4 1
    Click 'targetText'; Key 'targetText' 'F9'; $stale = Wait-State { param($s) $s.revision -gt $fresh.revision }
    Click 'close'; Notify 'Subtitle state changed while copying karaoke timing; no subtitles were changed'
    $s = Wait-State { param($s) $s.open }; Untouched $s $stale
    $resolved = Resolve-Target 'targetText'; $id = $resolved.id; $null = Request 'IO' $id '!Exit'
    $null = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    $result.assertions += 'Native title close separately discards stages; actual external native F9 mutation causes revision-rejected commit without partial writes'
    $unusedBaseline = Reload-Fixture
    Click 'open'; $null = Wait-State { param($s) $s.open }; Styles; Set-Flag 'interpolate' $true; Click 'start'; $null = Pair 1 2 0
    Click 'link'; $null = Wait-State { param($s) $s.fields.groups -eq 1 }
    Click 'link'; $null = Wait-State { param($s) $s.fields.groups -eq 2 }
    Click 'accept'; $unusedStaged = Pair 3 4 1
    Styles 3 2; Click 'start'
    $unusedReset = Wait-State { param($s) $s.open -and !$s.message -and $s.fields.source_row -eq -1 -and $s.fields.target_row -eq -1 -and $s.fields.stages -eq 0 -and $s.fields.target_focused }
    if ($unusedReset.message_created -ne $unusedStaged.message_created -or $unusedReset.fields.groups -ne 0 -or
        $unusedReset.fields.source_remaining -ne 0 -or $unusedReset.fields.target_remaining -ne 0 -or
        $unusedReset.fields.output -cne '' -or $unusedReset.fields.previousEnabled) { throw 'Valid unused-style Start did not reset staged lines and matching state without a notification.' }
    Check-ActionState $unusedReset
    Untouched $unusedReset $unusedBaseline
    Click 'close'; $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }; Untouched $s $unusedBaseline
    $result.assertions += 'Valid unused source style resets accepted staging to a focused empty pair without a notification or document/history mutation'
    $empty = Reload-Fixture $true
    Click 'open'; $emptyOpen = Wait-State { param($s) $s.open }; Styles; Click 'start'
    $emptyPair = Wait-State { param($s) $s.open -and !$s.message -and $s.fields.source_row -eq -1 -and $s.fields.target_row -eq -1 -and $s.fields.stages -eq 0 -and $s.fields.target_focused }
    if ($emptyPair.message_created -ne $emptyOpen.message_created -or $emptyPair.fields.groups -ne 0 -or
        $emptyPair.fields.source_remaining -ne 0 -or $emptyPair.fields.target_remaining -ne 0 -or
        $emptyPair.fields.output -cne '' -or $emptyPair.fields.previousEnabled) { throw 'Empty backend document Start did not remain a safe focused empty pair without a notification.' }
    Check-ActionState $emptyPair
    Untouched $emptyPair $empty
    Capture 'targetText'; Click 'close'; $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }; Untouched $s $empty
    $null = Reload-Fixture
    Click 'next'; $timingBaseline = Wait-State { param($s) $s.active -eq 1 -and ($s.selected -join ',') -ceq '1' -and $s.owner_start -ceq '0:00:01.00' -and $s.owner_end -ceq '0:00:01.40' }
    Text 'owner_start' '0:00:01.45'
    $invalid = Wait-State { param($s) $s.draft -and !$s.copier_enabled -and $s.owner_start -ceq '0:00:01.45' }
    Untouched $invalid $timingBaseline
    Click 'open'
    $blocked = Wait-State { param($s) $s.open_attempts -eq $invalid.open_attempts + 1 }
    if ($blocked.open -or !$blocked.owner_enabled -or !$blocked.draft -or $blocked.copier_enabled -or
        $blocked.generation -ne $invalid.generation -or $blocked.message_created -ne $invalid.message_created -or $blocked.owner_start -cne '0:00:01.45') { throw 'Invalid ordered timing draft was lost or opened a copier/message.' }
    Untouched $blocked $timingBaseline
    Text 'owner_start' '0:00:01.10'
    $valid = Wait-State { param($s) $s.draft -and $s.copier_enabled -and $s.owner_start -ceq '0:00:01.10' }
    Untouched $valid $timingBaseline
    Click 'open'; $prepared = Wait-State { param($s) $s.open -and !$s.draft -and !$s.owner_enabled }
    $timedEvents = @($original)
    $timedEvents[1] = 'Dialogue: 1,0:00:01.10,0:00:01.40,Source,Romaji,4,5,6,kana,{\kf10}ka{\ko20}na'
    if (($prepared.events -join "`n") -cne ($timedEvents -join "`n") -or $prepared.revision -ne $timingBaseline.revision + 1 -or
        !$prepared.can_undo -or !$prepared.modified -or $prepared.owner_start -cne '0:00:01.10' -or $prepared.owner_end -cne '0:00:01.40') { throw 'Valid owner draft was not prepared exactly once before copier snapshot.' }
    Styles; Set-Flag 'interpolate' $true; Click 'start'; $null = Pair 1 2 0
    Click 'link'; $null = Wait-State { param($s) $s.fields.groups -eq 1 }
    Click 'link'; $s = Wait-State { param($s) $s.fields.groups -eq 2 }
    if ($s.fields.output -cne '{\k10}か{\k20}な') { throw 'Copier snapshot ignored the actual owner timing draft.' }
    Click 'accept'; $null = Pair 3 4 1
    Click 'close'; $timingCommitted = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    $timedCopyEvents = @($timedEvents)
    $timedCopyEvents[2] = 'Dialogue: 2,0:00:02.00,0:00:03.00,Target,Kana,7,8,9,target,{\k10}か{\k20}な'
    if (($timingCommitted.events -join "`n") -cne ($timedCopyEvents -join "`n") -or $timingCommitted.revision -ne $timingBaseline.revision + 2 -or
        $timingCommitted.active -ne 1 -or ($timingCommitted.selected -join ',') -cne '1') { throw 'Owner timing preparation and copier text commit were not separate exact transactions.' }
    Click 'undo'; $s = Wait-State { param($s) $s.can_redo -and $s.can_undo }
    if (($s.events -join "`n") -cne ($timedEvents -join "`n") -or !$s.modified) { throw 'First Undo did not preserve owner timing while undoing only copier text.' }
    Click 'undo'; $s = Wait-State { param($s) !$s.can_undo -and $s.can_redo }
    if (($s.events -join "`n") -cne ($original -join "`n") -or $s.modified) { throw 'Second Undo did not restore the exact original owner timing.' }
    $result.assertions += 'Real invalid owner timing blocks opening without mutation; corrected valid draft is committed before snapshot, controls copied durations, and remains a separate Undo entry'
    $null = Reload-Fixture
    Click 'finish'; $exit = $session.WaitForExit(5000)
    if ($exit -ne 0 -or (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Fixture did not exit normally.' }
    $final = @(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object { $_ -match '^(Dialogue|Comment):' })
    if (($final -join "`n") -cne ($original -join "`n")) { throw 'Final independently saved pristine ASS differs.' }
    $config = (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json
    if (!$config.Tool.'Kanji Timer'.Interpolation) { throw 'Interpolation preference was not persisted on dialog close and runtime shutdown.' }
    $result.assertions += 'Empty backend document Start remains a safe focused empty pair without a notification; close remains safe; final saved ASS verifies pristine reload'
    $result.status = 'passed'; $result.normal_exit = $true
} catch { $result.error = $_.Exception.ToString(); throw }
finally {
    $result.elapsed_ms = $watch.Elapsed.TotalMilliseconds
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose()
    if ($session) { $session.Dispose() }
}
