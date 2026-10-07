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
$Scenario = 'attachment-manager'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-attachment-manager-'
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
$fontA = [byte[]](0,1,2,3,255,128,127,64,33,65,10,13,0)
$fontB = [Text.Encoding]::UTF8.GetBytes('Fixture font payload B -- intentionally not installed')
$graphic = [byte[]](66,77,1,2,3,4,5,255,0,33,34,35,36,10)
[IO.File]::WriteAllBytes((Join-Path $outputPath 'fixture-a.ttf'), $fontA)
[IO.File]::WriteAllBytes((Join-Path $outputPath 'fixture-b.ttf'), $fontB)
[IO.File]::WriteAllBytes((Join-Path $outputPath 'fixture-image.bmp'), $graphic)
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $baseline = Wait-State { param($s) !$s.open -and $s.geometry_ready }
    Compare-Attachments $baseline @()
    if ($baseline.modified -or $baseline.can_undo) { throw 'Baseline is unexpectedly dirty or undoable.' }
    Text 'ownerStart' '0:00:03.00'
    $invalid = Wait-State { param($s) $s.owner_draft -and !$s.attachment_command_enabled -and $s.owner_start_text -ceq '0:00:03.00' }
    Click 'open'
    $s = Wait-State { param($s) $s.open_attempts -eq ($invalid.open_attempts + 1) }
    if ($s.open -or !$s.owner_enabled -or $s.revision -ne $baseline.revision -or $s.model_start -ne 1000 -or $s.model_end -ne 2000 -or $s.modified -or $s.can_undo -or $s.owner_start_text -cne '0:00:03.00') { throw 'Invalid owner timing must disable the query and block runtime opening without altering the draft, model or history.' }
    Text 'ownerStart' '0:00:01.25'
    Text 'ownerEnd' '0:00:02.50'
    $draft = Wait-State { param($s) $s.owner_draft -and $s.attachment_command_enabled -and $s.owner_start_text -ceq '0:00:01.25' -and $s.owner_end_text -ceq '0:00:02.50' }
    if ($draft.revision -ne $baseline.revision -or $draft.model_start -ne 1000 -or $draft.model_end -ne 2000) { throw 'Typing timing unexpectedly committed before opening.' }
    Click 'open'
    $prepared = Wait-State { param($s) $s.open -and !$s.owner_enabled -and !$s.owner_draft }
    if ($prepared.revision -ne ($baseline.revision + 1) -or $prepared.model_start -ne 1250 -or $prepared.model_end -ne 2500 -or !$prepared.can_undo -or !$prepared.modified) { throw 'Opening must prepare the valid owner timing exactly once.' }
    $null = Open-Picker 'attachFont' $true 'Font Files (*.ttf)|*.ttf'
    Click 'fileCancel'
    $s = Wait-State { param($s) !$s.file_open -and !$s.file_active -and $s.file_returned -eq 1 }
    if ($s.revision -ne $prepared.revision -or $s.model_start -ne 1250 -or $s.model_end -ne 2500) { throw 'Cancelled picker changed prepared timing or history.' }
    $null = Open-Picker 'attachFont' $true 'Font Files (*.ttf)|*.ttf'
    $attached = Submit-Picker 'fixture-a.ttf'
    Compare-Attachments $attached @('fixture-a_0.ttf')
    if ($attached.revision -ne ($prepared.revision + 1)) { throw 'Preparation attach did not create exactly one independent history entry.' }
    Key 'list' 'Ctrl+Z'
    $s = Wait-State { param($s) $s.attachments.Count -eq 0 -and $s.can_redo }
    if ($s.model_start -ne 1250 -or $s.model_end -ne 2500 -or !$s.can_undo -or $s.owner_draft) { throw 'Modal attachment Undo lost the prepared owner timing.' }
    Key 'list' 'Ctrl+Z'
    $restored = Wait-State { param($s) !$s.can_undo -and $s.model_start -eq 1000 -and $s.model_end -eq 2000 }
    if ($restored.modified -or $restored.attachments.Count -ne 0 -or $restored.owner_draft) { throw 'Second modal Undo did not restore the original timing/content.' }
    Key 'list' 'Esc'
    $baseline = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    if ($baseline.revision -ne $restored.revision -or $baseline.can_undo -ne $restored.can_undo -or $baseline.can_redo -ne $restored.can_redo -or $baseline.modified -ne $restored.modified) { throw 'Preparation close added history or changed dirty state.' }
    $result.assertions += 'Native owner invalid timing disables query and blocks runtime opening; valid timing is prepared once before opening, modal attachment Undo preserves it, next Undo restores original timing, cancel/close add no history'
    Click 'open'
    $s = Wait-State { param($s) $s.open -and !$s.owner_enabled }
    if ($s.buttons.extract -or $s.buttons.delete) { throw 'Extract/Delete must be disabled without a selection.' }
    $null = Open-Picker 'attachFont' $true 'Font Files (*.ttf)|*.ttf'
    Click 'fileCancel'
    $s = Wait-State { param($s) !$s.file_open -and !$s.file_active -and $s.file_returned -eq ($baseline.file_returned + 1) }
    if ($s.revision -ne $baseline.revision -or $s.modified -or $s.can_undo) { throw 'Cancelled attach created history or dirty state.' }
    $null = Open-Picker 'attachFont' $true 'Font Files (*.ttf)|*.ttf'
    $s = Submit-Picker '"fixture-a.ttf";"fixture-b.ttf"'
    Compare-Attachments $s @('fixture-a_0.ttf','fixture-b_0.ttf')
    if (($s.displayed_sizes -join '|') -cne '18 |71 ') { throw 'Rendered encoded size labels differ from wx PrettySize semantics.' }
    if ($s.revision -ne ($baseline.revision + 1) -or !$s.modified -or !$s.can_undo) { throw 'Multi-attach must commit exactly once.' }
    foreach ($index in @(0,1)) {
        $bytes = $(if ($index -eq 0) { $fontA } else { $fontB })
        $encoded = Oracle-Encode $bytes
        $expectedName = $(if ($index -eq 0) { 'fixture-a_0.ttf' } else { 'fixture-b_0.ttf' })
        if ($s.attachments[$index].group -cne '[Fonts]' -or $s.attachments[$index].encoded -cne ("fontname: $expectedName`r`n" + $encoded) -or $s.attachments[$index].size -ne $encoded.Length) { throw 'Font filename/group/encoded size differs from independent SSA byte oracle.' }
    }
    $result.assertions += 'Real SDK predefined multiselect open and native filename entry; independent UU encoding, raw font names, encoded sizes, group, single history commit; cancelled open is a no-op'
    $null = Open-Picker 'attachGraphics' $true 'Graphic Files (*.bmp, *.gif, *.jpg, *.ico, *.wmf)|*.bmp;*.gif;*.jpg;*.ico;*.wmf'
    $s = Submit-Picker 'fixture-image.bmp'
    Compare-Attachments $s @('fixture-a_0.ttf','fixture-b_0.ttf','fixture-image.bmp')
    $postGraphics = $s
    $encoded = Oracle-Encode $graphic
    if ($s.attachments[2].group -cne '[Graphics]' -or $s.attachments[2].encoded -cne ("filename: fixture-image.bmp`r`n" + $encoded)) { throw 'Graphics attachment encoded bytes/group differ.' }
    Select-Row 0
    $s = Wait-State { param($s) $s.buttons.extract -and $s.buttons.delete }
    $null = Open-Picker 'extract' $false 'Font Files (*.ttf)|*.ttf'
    $picker = Wait-State { param($s) $s.file_name_text -ceq 'fixture-a.ttf' }
    Click 'fileCancel'
    $s = Wait-State { param($s) !$s.file_open -and !$s.file_active }
    if ($s.revision -ne $postGraphics.revision) { throw 'Cancelled extraction changed history.' }
    $null = Open-Picker 'extract' $false 'Font Files (*.ttf)|*.ttf'
    $s = Submit-Picker 'extracted-font.ttf'
    if ($s.revision -ne $postGraphics.revision -or !(Test-Path -LiteralPath (Join-Path $outputPath 'extracted-font.ttf'))) { throw 'Extraction changed history or failed to produce a file.' }
    $actual = [IO.File]::ReadAllBytes((Join-Path $outputPath 'extracted-font.ttf'))
    if (![Linq.Enumerable]::SequenceEqual[byte]($actual,$fontA)) { throw 'Extracted bytes differ from independent original font payload.' }
    $result.assertions += 'Single extraction uses real SDK save, de-encodes font filename, preserves revision, writes exact independent binary bytes; cancel save does not mutate document'
    Select-Row 0
    Key 'list' 'Shift+Down'
    $null = Wait-State { param($s) ($s.selected -join ',') -ceq '0,1' }
    Key 'list' 'Delete'
    $s = Wait-State { param($s) $s.attachments.Count -eq 1 }
    Compare-Attachments $s @('fixture-image.bmp')
    if ($s.revision -ne ($postGraphics.revision + 1) -or $s.buttons.extract -or $s.buttons.delete) { throw 'Multi-delete duplicated a key event or retained stale selection/buttons.' }
    Key 'list' 'Ctrl+Z'
    $s = Wait-State { param($s) $s.attachments.Count -eq 3 -and $s.can_redo }
    if (($s.attachments.encoded -join '|') -cne ($postGraphics.attachments.encoded -join '|')) { throw 'Undo failed to restore full attachment data.' }
    Key 'list' 'Ctrl+Y'
    $s = Wait-State { param($s) $s.attachments.Count -eq 1 -and !$s.can_redo }
    Key 'list' 'Ctrl+Z'
    $beforeNoopDelete = Wait-State { param($s) $s.attachments.Count -eq 3 -and $s.selected.Count -eq 0 -and !$s.buttons.delete -and !$s.buttons.extract }
    Key 'list' 'Delete'
    Key 'list' 'F10'
    $s = Wait-State { param($s) $s.captureDone -eq ($beforeNoopDelete.captureDone + 1) }
    if ($s.revision -ne $beforeNoopDelete.revision -or $s.can_undo -ne $beforeNoopDelete.can_undo -or
        $s.can_redo -ne $beforeNoopDelete.can_redo -or $s.modified -ne $beforeNoopDelete.modified -or
        $s.selected.Count -ne 0 -or ($s.attachments.encoded -join '|') -cne ($beforeNoopDelete.attachments.encoded -join '|')) {
        throw 'No-selection Delete changed the pre-action revision, history availability, dirty state, selection or attachment data.'
    }
    $beforeClose = $s
    Key 'list' 'Esc'
    $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    if ($s.revision -ne $beforeClose.revision -or $s.can_undo -ne $beforeClose.can_undo -or $s.can_redo -ne $beforeClose.can_redo -or $s.modified -ne $beforeClose.modified) { throw 'Close changed document revision, history availability or dirty state.' }
    Click 'open'
    $s = Wait-State { param($s) $s.open }
    Compare-Attachments $s @('fixture-a_0.ttf','fixture-b_0.ttf','fixture-image.bmp')
    Click 'close'
    $null = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    $result.assertions += 'Actual list multiselection/Delete and key-down-only Ctrl-Z/Ctrl-Y restore full encoded attachment snapshots, no-selection Delete/close are no-ops, reopen reflects current attachments'
    Click 'finish'
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0 -or (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Fixture did not exit normally.' }
    $original = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/attachment-manager.ass.in' | Where-Object { $_ -match '^(Dialogue|Comment|Style):' })
    $saved = @(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object { $_ -match '^(Dialogue|Comment|Style):' })
    if (($saved -join "`n") -cne ($original -join "`n")) { throw 'Attachment-only operations modified subtitle/style content.' }
    $finalText = (Read-SharedText (Join-Path $outputPath 'final.ass')).Replace("`r`n","`n")
    foreach ($entry in @(@('fontname: fixture-a_0.ttf',$fontA),@('fontname: fixture-b_0.ttf',$fontB),@('filename: fixture-image.bmp',$graphic))) {
        if (!$finalText.Contains($entry[0]+"`n"+(Oracle-Encode $entry[1]))) { throw 'Saved ASS lost the independently encoded attachment bytes or filename.' }
    }
    $result.uncovered = @('Real SHBrowseForFolderW multi-extract shell selection is outside SDK HTTP Controls and is not injected', 'Active video stop requires workspace playback acceptance', 'Native OPENFILENAME shell skin differs from predefined SDK automation skin')
    $result.status = 'passed'; $result.normal_exit = $true
} catch { $result.error = $_.Exception.ToString(); throw }
finally {
    $result.elapsed_ms = $watch.Elapsed.TotalMilliseconds
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose()
    if ($session) { $session.Dispose() }
}
