#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [ValidateSet('http')] [string] $Transport = 'http',
    [ValidateSet('txt')] [string] $Scenario = 'txt',
    [switch] $DecisionProbe,
    [switch] $CaptureDialogs,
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
    $prefix = $(if ($Scenario -eq 'color') { 'gacui-automation-' } else { 'gacui-automation-' + $Scenario + '-' })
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
    if ($DecisionProbe) { $start.ArgumentList.Add('-DecisionProbe') }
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
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/unicode.ass' -Destination (Join-Path $outputPath 'input.ass')
[IO.File]::WriteAllText((Join-Path $outputPath 'source.txt'), "Alice|First line`n continued line`n! A comment`n`nBob|Last line", [Text.UTF8Encoding]::new($true))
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
        if ($Scenario -ne 'manager') { Start-Sleep -Milliseconds 16 }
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
function Window-Id([bool] $Picker, $ExpectedBounds = $null, $WindowTitle = $null, [bool] $CompositionOnly = $false) {
    $tree = (Request 'Controls') | ConvertFrom-Json
    if ($tree.WindowManagement -ne 'MultiWindow') { throw 'Expected the actual native multi-window control tree.' }
    $title = $(if ($Picker) { 'Automation colour picker' } else { 'Automation colour owner' })
    if ($Scenario -eq 'style') {
        $state = Wait-State { param($s) $s.open -eq $Picker }
        $title = $(if ($Picker) { 'Select Color' } elseif ($state.style_open) { 'Style Editor' } else { 'Automation style owner' })
    }
    if ($Scenario -eq 'txt') { $title = $tree.MainWindow.title }
    if ($Scenario -eq 'font') { $title = $(if ($Picker) { 'Select Font' } else { $tree.MainWindow.title }) }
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
function Click-Target([string] $Name, [bool] $Picker) {
    $state = Wait-State { param($s) $s.open -eq $Picker }
    $target = $state.targets.$Name
    $point = $target.center
    if ($point.Count -ne 2) { throw "Observed fixture geometry missing for $Name." }
    $id = Window-Id $Picker $target.bounds $target.window_title ($target.kind -eq 'composition')
    $null = Request 'IO' $id "!LeftClick:$($point[0]),$($point[1])"
}
function Type-Target([string] $Name, [string] $Text, [bool] $Picker = $true) {
    Click-Target $Name $Picker
    $id = Window-Id $Picker
    $null = Request 'IO' $id '!KeyPress:Ctrl+A'
    $id = Window-Id $Picker
    $null = Request 'IO' $id "!Type:$Text"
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
function Capture-TextDialog {
    $before = Wait-State { param($s) $s.open -and $s.geometry_ready }
    Key 'separator' 'F10'
    $null = Wait-State { param($s) $s.open -and $s.text_captures -eq $before.text_captures + 1 }
}
function Import-Dialog {
    Click 'import'
    $null = Wait-State { param($s) $s.chooser }
    Text 'file_name' 'source.txt'
    $null = Wait-State { param($s) $s.chooser -and $s.geometry_ready -and !$s.chooser_loading -and $s.file_accept_enabled -and $s.file_name_text -ceq 'source.txt' }
    Click 'file_accept'
    return Wait-State { param($s) $s.open -and $s.blocking -and !$s.owner_enabled -and !$s.manager_enabled -and !$s.importing }
}
$expectedStyles = @(
    'Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1',
    'Style: 注釈,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1')
$expectedImportedStyles = @(
    'Style: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1',
    'Style: 注釈,Arial,20,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1',
    'Style: TXT imported,Arial,47,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,1,0,2,10,10,10,1')
function Cancelled-Options($State) {
    if ($State.separator -cne ':' -or $State.comment -cne '#' -or $State.blank -or $State.importing -or $State.prompt) { throw 'Cancellation wrote TXT options or started an import/style offer.' }
}
function Unchanged($State, $Baseline) {
    if (($State.styles -join "`n") -cne ($Baseline.styles -join "`n") -or ($State.events -join "`n") -cne ($Baseline.events -join "`n") -or
        $State.revision -ne $Baseline.revision -or $State.can_undo -ne $Baseline.can_undo -or $State.can_redo -ne $Baseline.can_redo -or $State.modified -ne $Baseline.modified) { throw 'Cancellation changed complete styles/events/history.' }
}
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $baseState = Wait-State { param($s) !$s.manager_open }
    if (($baseState.styles -join "`n") -cne ($expectedStyles -join "`n")) { throw 'Complete baseline styles differ from independent seed literals.' }
    Click 'open'
    $null = Wait-State { param($s) $s.manager_open -and $s.generations -eq 1 }
    $null = Import-Dialog
    Capture-TextDialog
    Click 'accept'
    $s = Wait-State { param($s) !$s.open -and !$s.importing -and $s.prompt }
    if (($s.choices -join ',') -cne 'Default') { throw 'Default TXT style catalog did not offer Default.' }
    Unchanged $s $baseState
    Click 'prompt_cancel'
    $null = Wait-State { param($s) !$s.prompt }
    Click 'txt_catalog'
    Click 'import'
    $null = Wait-State { param($s) $s.chooser }
    Click 'file_cancel'
    $s = Wait-State { param($s) !$s.chooser -and !$s.open -and $s.manager_open }
    Unchanged $s $baseState
    Cancelled-Options $s
    $s = Import-Dialog
    if ($s.field_separator -cne ':' -or $s.field_comment -cne '#' -or $s.field_blank) { throw 'Dialog defaults differ from wx settings.' }
    Text 'separator' '演员::'
    Text 'comment' '注释＃'
    Click 'blank'
    $s = Wait-State { param($s) $s.field_separator -ceq '演员::' -and $s.field_comment -ceq '注释＃' -and $s.field_blank }
    if ($s.separator -cne ':' -or $s.comment -cne '#' -or $s.blank) { throw 'Draft fields changed persisted options before OK.' }
    Capture-TextDialog
    Click 'cancel'
    $s = Wait-State { param($s) !$s.open -and !$s.blocking -and !$s.importing -and !$s.prompt -and $s.owner_enabled -and $s.manager_enabled }
    Unchanged $s $baseState
    Cancelled-Options $s
    if ($s.separator -cne ':' -or $s.comment -cne '#' -or $s.blank) { throw 'Cancel wrote settings.' }
    $result.assertions += 'Actual SDK file selection and edited UTF-8 Cancel preserve options, full document and history without reader/style prompt'
    $null = Import-Dialog
    Text 'separator' ''
    Text 'comment' ''
    $s = Wait-State { param($s) $s.field_separator -ceq '' -and $s.field_comment -ceq '' }
    Key 'separator' 'Esc'
    $s = Wait-State { param($s) !$s.open -and !$s.blocking }
    Unchanged $s $baseState
    Cancelled-Options $s
    $null = Import-Dialog
    Text 'separator' 'x'
    $s = Wait-State { param($s) $s.field_separator -ceq 'x' }
    $id = Window-Id $true $s.targets.separator.bounds $s.targets.separator.window_title
    $null = Request 'IO' $id '!Exit'
    $s = Wait-State { param($s) !$s.open -and !$s.blocking }
    Unchanged $s $baseState
    Cancelled-Options $s
    Click 'close'
    $null = Wait-State { param($s) !$s.manager_open }
    Click 'open'
    $null = Wait-State { param($s) $s.manager_open -and $s.generations -eq 2 }
    $s = Import-Dialog
    if ($s.field_separator -cne ':' -or $s.field_comment -cne '#') { throw 'Close/reopen retained cancelled draft.' }
    Text 'separator' '|'
    Text 'comment' '!'
    Click 'blank'
    $null = Wait-State { param($s) $s.field_separator -ceq '|' -and $s.field_comment -ceq '!' -and $s.field_blank }
    Click 'accept'
    $s = Wait-State { param($s) !$s.open -and !$s.importing -and $s.prompt }
    if ($s.separator -cne '|' -or $s.comment -cne '!' -or !$s.blank -or ($s.choices -join ',') -cne 'Default,TXT imported') { throw 'Accepted settings / TXT catalog selection differ.' }
    Unchanged $s $baseState
    Click 'choice1'
    Click 'prompt_accept'
    $s = Wait-State { param($s) !$s.prompt -and $s.can_undo -and $s.modified }
    if ($s.revision -ne $baseState.revision + 1 -or ($s.events -join "`n") -cne ($baseState.events -join "`n") -or ($s.styles -join "`n") -cne ($expectedImportedStyles -join "`n")) { throw 'Selected TXT style did not import in a single transaction while preserving original events.' }
    Click 'undo'
    $s = Wait-State { param($s) !$s.can_undo -and $s.can_redo }
    if (($s.styles -join "`n") -cne ($expectedStyles -join "`n") -or ($s.events -join "`n") -cne ($baseState.events -join "`n")) { throw 'Undo did not restore complete document.' }
    Click 'redo'
    $s = Wait-State { param($s) $s.can_undo -and !$s.can_redo }
    if (($s.styles -join "`n") -cne ($expectedImportedStyles -join "`n") -or ($s.events -join "`n") -cne ($baseState.events -join "`n")) { throw 'Redo did not restore complete imported state.' }
    $result.assertions += 'ASCII settings OK, background TXT catalog choice, selected style import and fixture-owner document Undo/Redo preserve full original events'
    Key 'import' 'F10'
    $null = Wait-State { param($s) $s.captures -eq 1 }
    Click 'close'
    $null = Wait-State { param($s) !$s.manager_open }
    Click 'open'
    $null = Wait-State { param($s) $s.manager_open -and $s.generations -eq 3 }
    $s = Import-Dialog
    if ($s.field_separator -cne '|' -or $s.field_comment -cne '!' -or !$s.field_blank) { throw 'Reopen lost accepted settings.' }
    Click 'cancel'
    $null = Wait-State { param($s) !$s.open -and !$s.blocking }
    Click 'close'
    $null = Wait-State { param($s) !$s.manager_open }
    Click 'finish'
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0 -or (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Fixture did not exit normally.' }
    $parsed = (Read-SharedText (Join-Path $outputPath 'parser-result.json')) | ConvertFrom-Json
    if ($parsed.Count -ne 5 -or $parsed[0].actor -cne 'Alice' -or $parsed[0].text -cne 'First line' -or $parsed[0].comment -or
        $parsed[1].actor -cne 'Alice' -or $parsed[1].text -cne 'continued line' -or $parsed[1].comment -or
        $parsed[2].actor -cne '' -or $parsed[2].text -cne 'A comment' -or !$parsed[2].comment -or
        $parsed[3].actor -cne '' -or $parsed[3].text -cne '' -or !$parsed[3].comment -or
        $parsed[4].actor -cne 'Bob' -or $parsed[4].text -cne 'Last line' -or $parsed[4].comment) { throw 'Actual shared TXT parser events differ for accepted ASCII settings.' }
    $config = (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json
    if ($config.Tool.Import.Text.'Actor Separator' -cne '|' -or $config.Tool.Import.Text.'Comment Starter' -cne '!' -or !$config.Tool.Import.Text.'Include Blank') { throw 'Normal shutdown did not persist accepted TXT settings.' }
    $result.assertions += 'Separate second reader observation under accepted ASCII options verifies actor persistence, comments and included blank; runtime shutdown persists accepted options'
    $result.status = 'passed'; $result.normal_exit = $true
} catch { $result.error = $_.Exception.ToString(); throw }
finally {
    $result.elapsed_ms = $watch.Elapsed.TotalMilliseconds
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose()
    if ($session) { $session.Dispose() }
}
