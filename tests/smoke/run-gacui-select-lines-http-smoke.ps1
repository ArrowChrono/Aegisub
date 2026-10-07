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
$Scenario = 'select-lines'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-select-lines-'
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
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/select-lines.ass.in' -Destination (Join-Path $outputPath 'input.ass')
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
    $title = 'Automation select lines owner'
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
function Query([string] $Needle, [string] $Mode, [string] $Field, [string] $Action,
    [bool] $Case = $false, [bool] $Invert = $false, [bool] $Dialogue = $true, [bool] $Comments = $false) {
    foreach ($name in @($Mode, $Field, $Action, $(if($Invert){'unmatching'}else{'matches'}))) {
        Click $name
        $null = Wait-State { param($s) $s.fields.$name }
    }
    Set-Flag 'caseSensitive' $Case
    if ($Dialogue) { Set-Flag 'dialogue' $true }
    if ($Comments) { Set-Flag 'comments' $true }
    Set-Flag 'dialogue' $Dialogue
    Set-Flag 'comments' $Comments
    Text 'matchText' $Needle
    $null = Wait-State { param($s) $s.fields.text -ceq $Needle }
}
function Expected-Active($Before, [int[]] $Rows) {
    if (!$Rows.Count -or $Before.active -in $Rows) { return [int]$Before.active }
    foreach ($row in $Before.pointer_order) { if ($row -in $Rows) { return [int]$row } }
    throw 'Independent identity oracle has no surviving active candidate.'
}
function Check-Selection($State, $Before, [int[]] $Rows) {
    if (($State.selected -join ',') -cne ($Rows -join ',') -or $State.active -ne (Expected-Active $Before $Rows)) {
        throw "Selection/active differs from independent wx oracle: wanted [$($Rows -join ',')], received [$($State.selected -join ',')]."
    }
    if (($State.events -join "`n") -cne ($Before.events -join "`n") -or $State.can_undo -ne $Before.can_undo -or
        $State.can_redo -ne $Before.can_redo -or $State.modified -ne $Before.modified) { throw 'Selection changed events, dirty state or history.' }
    if ($State.active -eq $Before.active -and ($State.caret -join ',') -cne ($Before.caret -join ',')) { throw 'Unchanged active identity lost its text bookmark.' }
    if ($State.active -eq $Before.active -and $State.anchor -ne $Before.anchor) { throw 'Unchanged active identity lost its selection anchor.' }
    if ($State.active -eq $Before.active -and ($State.draft -ne $Before.draft -or $State.start -cne $Before.start -or $State.end -cne $Before.end -or
        $State.body -cne $Before.body -or $State.actor -cne $Before.actor -or $State.effect -cne $Before.effect)) { throw 'Selection-only Apply overwrote the modeless owner draft or active fields.' }
    if ($State.active -ne $Before.active -and ($State.caret -join ',') -cne '0,0,0') { throw 'Changed active identity retained the old text bookmark.' }
}
function Apply-Expected([int[]] $Rows, [bool] $Accept = $false) {
    $before = Wait-State { param($s) $s.open -and !$s.message }
    Click $(if($Accept){'accept'}else{'apply'})
    $s = Wait-State { param($s) $s.action_sequence -gt $before.action_sequence -and ($s.selected -join ',') -ceq ($Rows -join ',') }
    Check-Selection $s $before $Rows
    if ($s.message) { Click 'message_ok' }
    $s = Wait-State { param($s) !$s.message -and $s.open -eq !$Accept }
    if (!$Accept -and !$s.owner_enabled) { throw 'Apply made the modeless owner inaccessible.' }
    return $s
}
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $baseState = Wait-State { param($s) !$s.open -and $s.geometry_ready }
    if (($baseState.selected -join ',') -cne '0,2,5' -or $baseState.active -ne 5 -or ($baseState.caret -join ',') -cne '2,1,2') { throw 'Independent noncontiguous/caret baseline differs.' }
    $sourceEvents = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/select-lines.ass.in' | Where-Object { $_ -match '^(Dialogue|Comment):' })
    if (($baseState.events -join "`n") -cne ($sourceEvents -join "`n") -or $baseState.can_undo -or $baseState.can_redo -or $baseState.modified) { throw 'Complete fixture events/history differ from independent ASS literals.' }
    Click 'open'
    $s = Wait-State { param($s) $s.open -and $s.generation -eq 1 -and $s.owner_enabled }
    Click 'open'
    $s = Wait-State { param($s) $s.open -and $s.generation -eq 1 }
    $result.assertions += 'Production command opens one modeless instance; repeat command raises it without blocking owner'
    $s = Wait-State { param($s) $s.open -and $s.geometry_ready }
    $fields = @('textField', 'styleField', 'actorField', 'effectField')
    for ($i = 1; $i -lt $fields.Count; ++$i) {
        $previous = $s.targets.($fields[$i - 1]).bounds
        $current = $s.targets.($fields[$i]).bounds
        if ($current.y1 -ne $previous.y1 -or $current.y2 -ne $previous.y2 -or $current.x1 -lt $previous.x2) {
            throw 'In Field choices are not in one nonoverlapping horizontal row.'
        }
    }
    $inputWidth = $s.targets.matchText.bounds.x2 - $s.targets.matchText.bounds.x1
    $buttons = @('help', 'accept', 'cancel', 'apply')
    foreach ($name in $buttons) {
        $bounds = $s.targets.$name.bounds
        if ($bounds.x2 -le $bounds.x1 -or ($bounds.x2 - $bounds.x1) -ge $inputWidth / 4) {
            throw 'Standard dialog buttons are expanded to fill the form.'
        }
    }
    for ($i = 1; $i -lt $buttons.Count; ++$i) {
        $previous = $s.targets.($buttons[$i - 1]).bounds
        $current = $s.targets.($buttons[$i]).bounds
        if ($current.y1 -ne $previous.y1 -or $current.y2 -ne $previous.y2 -or $current.x1 -lt $previous.x2) {
            throw 'Standard dialog button order or horizontal arrangement differs.'
        }
    }
    $result.assertions += 'In Field choices share one horizontal row; Help and compact OK/Cancel/Apply buttons retain nonoverlapping wx order'
    Query 'alpha' 'contains' 'textField' 'set'
    $s = Apply-Expected @(0,2,3,6)
    Query 'Alt' 'exact' 'styleField' 'add'
    $s = Apply-Expected @(0,2,3,6,7)
    Query 'Alice' 'exact' 'actorField' 'subtract' $true
    $s = Apply-Expected @(2,3,6,7)
    Query 'fx-a' 'exact' 'effectField' 'intersect'
    $s = Apply-Expected @(2,3,6)
    $result.assertions += 'Text/Style/Actor/Effect and Set/Add/Subtract/Intersect match complete noncontiguous oracle without editing content/history'
    Query '^Alpha$' 'regex' 'textField' 'set' $true $true
    $s = Apply-Expected @(3,4,6,7)
    Query '^(Alpha|Gamma)$' 'regex' 'textField' 'set' $true $false $true $true
    $s = Apply-Expected @(0,2,5)
    Query 'gamma' 'exact' 'textField' 'set' $false $false $false $true
    $s = Apply-Expected @(5)
    Query 'gamma' 'exact' 'textField' 'set' $true $false $false $true
    $s = Apply-Expected @()
    if ($s.active -ne 5) { throw 'Set-to-empty did not preserve wx active line.' }
    Query 'Café' 'exact' 'styleField' 'set'
    $s = Apply-Expected @(4)
    Query '演员' 'exact' 'actorField' 'set'
    $s = Apply-Expected @(7)
    Text 'start' '0:00:08.25'
    $null = Wait-State { param($s) $s.draft -and $s.start -ceq '0:00:08.25' }
    Click 'body'
    Key 'body' 'Home'
    Key 'body' 'Shift+Right'
    $draft = Wait-State { param($s) $s.draft -and ($s.caret -join ',') -ceq '1,0,1' }
    Query '^Alpha$' 'regex' 'textField' 'add' $true
    $s = Apply-Expected @(0,2,7)
    if (!$s.draft -or $s.start -cne $draft.start -or $s.body -cne 'Delta' -or $s.actor -cne '演员' -or $s.effect -cne '注释' -or ($s.caret -join ',') -cne '1,0,1') { throw 'Selection expansion cleared the real owner staged timing or caret/fields.' }
    Query '注释' 'exact' 'effectField' 'intersect'
    $s = Apply-Expected @(7)
    $result.assertions += 'Actual modeless timing input and body caret survive noncontiguous selection expansion/contraction with unchanged active Text/Actor/Effect fields'
    Query 'unmatched' 'exact' 'effectField' 'intersect'
    $s = Apply-Expected @()
    if ($s.active -ne 7) { throw 'Intersect-to-empty did not preserve active line.' }
    Query 'Delta' 'exact' 'textField' 'add'
    $s = Apply-Expected @(7)
    Query 'Delta' 'exact' 'textField' 'subtract'
    $s = Apply-Expected @()
    $result.assertions += 'Regex/case/inverted matches, dialogue/comment filtering, Unicode NFC and all empty-result actions preserve wx active/bookmark behavior'
    Set-Flag 'comments' $true
    Set-Flag 'dialogue' $false
    Click 'comments'
    $s = Wait-State { param($s) !$s.fields.comments -and $s.fields.dialogue }
    $result.assertions += 'Turning off the last eligibility checkbox turns the other on'
    Query '(' 'regex' 'textField' 'set'
    foreach ($action in @('apply','accept')) {
        $before = Wait-State { param($s) $s.open -and !$s.message }
        Click $action
        $s = Wait-State { param($s) $s.message }
        Check-Selection $s $before @()
        if ($s.revision -ne $before.revision -or !$s.message_request_active -or $s.message_created -ne $before.message_created + 1 -or
            $s.message_returned -ne $before.message_returned -or $s.message_ok_clicked -ne $before.message_ok_clicked -or
            $s.message_title -cne 'Select Lines' -or $s.message_icon -ne 1 -or
            !$s.message_text.StartsWith('Unmatched marking parenthesis ( or \(.', [StringComparison]::Ordinal)) {
            throw 'Invalid regex did not reach the real SDK error-icon notification with the shared Boost parenthesis diagnostic and active request.'
        }
        Click 'message_ok'
        $s = Wait-State { param($s) $s.open -and !$s.message -and !$s.message_request_active -and $s.message_returned -eq $before.message_returned + 1 }
        Check-Selection $s $before @()
        if ($s.revision -ne $before.revision -or $s.message_created -ne $before.message_created + 1 -or
            $s.message_ok_clicked -ne $before.message_ok_clicked + 1 -or $s.message_last_result -ne 0 -or $s.message_vm_result -ne 0) {
            throw 'Native hosted OK did not produce exactly one stock control Clicked event and return SDK SelectOK with matching VM result.'
        }
    }
    $result.assertions += 'Invalid shared Boost regex on Apply and OK reaches the actual SDK title/text/error icon; native hosted OK Clicked and completed request/VM SelectOK preserve dialog, document, revision and selection'
    Key 'start' 'Ctrl+Shift+D'
    $null = Wait-State { param($s) !$s.draft }
    Query 'cancelled 🌏' 'contains' 'actorField' 'add' $true $true $false $true
    $before = Wait-State { param($s) $s.open -and !$s.message }
    if ($CaptureDialogs) {
        Key 'matchText' 'F10'
        $null = Wait-State { param($s) $s.captureDone -eq 1 }
    }
    Click 'cancel'
    $s = Wait-State { param($s) !$s.open -and !$s.message }
    Check-Selection $s $before @()
    if ($s.revision -ne $before.revision -or $s.options.text -cne 'cancelled 🌏' -or $s.options.Condition -ne 1 -or $s.options.Mode -ne 1 -or $s.options.Field -ne 2 -or $s.options.Action -ne 1 -or !$s.options.Case -or $s.options.Dialogue -or !$s.options.Comment) { throw 'Cancel failed to persist every wx option without selection mutation.' }
    Click 'open'
    $s = Wait-State { param($s) $s.open -and $s.generation -eq 2 }
    if ($s.fields.text -cne 'cancelled 🌏' -or !$s.fields.contains -or !$s.fields.actorField -or !$s.fields.add -or !$s.fields.unmatching -or !$s.fields.caseSensitive -or $s.fields.dialogue -or !$s.fields.comments) { throw 'Reopened dialog lost cancelled draft options.' }
    Click 'external'
    $s = Wait-State { param($s) $s.can_undo -and $s.modified -and $s.events[4] -cmatch ',Changed Actor,' }
    Query 'Changed Actor' 'exact' 'actorField' 'set' $true
    $s = Apply-Expected @(4) $true
    $result.assertions += 'Cancel/reopen preserves all settings; fixture external button uses real document SelectMouse/ApplyMetadata and OK matches current rows without stale-revision rejection'
    Click 'open'
    $s = Wait-State { param($s) $s.open -and $s.generation -eq 3 }
    Text 'matchText' 'closed by native 🌙'
    $before = Wait-State { param($s) $s.fields.text -ceq 'closed by native 🌙' }
    $id = Window-Id $true $before.targets.matchText.bounds $before.targets.matchText.window_title
    $null = Request 'IO' $id '!Exit'
    $s = Wait-State { param($s) !$s.open }
    Check-Selection $s $before @(4)
    if ($s.revision -ne $before.revision -or $s.options.text -cne 'closed by native 🌙' -or $s.options.Condition -ne 0 -or
        $s.options.Mode -ne 0 -or $s.options.Field -ne 2 -or $s.options.Action -ne 0 -or !$s.options.Case -or
        !$s.options.Dialogue -or $s.options.Comment) { throw 'Native close changed document/selection/revision or did not persist every independently specified option.' }
    Click 'open'
    $s = Wait-State { param($s) $s.open -and $s.generation -eq 4 }
    if ($s.fields.text -cne 'closed by native 🌙' -or !$s.fields.matches -or !$s.fields.exact -or !$s.fields.actorField -or
        !$s.fields.set -or !$s.fields.caseSensitive -or !$s.fields.dialogue -or $s.fields.comments) { throw 'Native-close settings were not fully restored.' }
    Key 'matchText' 'Esc'
    $s = Wait-State { param($s) !$s.open }
    if (($s.selected -join ',') -cne '4') { throw 'Esc changed applied selection.' }
    Click 'finish'
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0 -or (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Fixture did not exit normally.' }
    $config = (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json
    $persisted = $config.Tool.'Select Lines'
    if ($persisted.Text -cne 'closed by native 🌙' -or $persisted.Condition -ne 0 -or $persisted.Mode -ne 0 -or $persisted.Field -ne 2 -or $persisted.Action -ne 0 -or !$persisted.Match.Case -or !$persisted.Match.Dialogue -or $persisted.Match.Comment) { throw 'Runtime shutdown did not persist final complete Select Lines options.' }
    $finalEvents = @(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object { $_ -match '^(Dialogue|Comment):' })
    $sourceEvents[4] = $sourceEvents[4].Replace(',Café,Alice,', ',Café,Changed Actor,')
    if (($finalEvents -join "`n") -cne ($sourceEvents -join "`n")) { throw 'Saved complete document differs beyond the explicit owner actor edit.' }
    $result.assertions += 'Native close and Escape persist options; final ASS and config independently verify exact owner edit and unchanged subtitle data'
    $result.status = 'passed'; $result.normal_exit = $true
} catch { $result.error = $_.Exception.ToString(); throw }
finally {
    $result.elapsed_ms = $watch.Elapsed.TotalMilliseconds
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose()
    if ($session) { $session.Dispose() }
}
