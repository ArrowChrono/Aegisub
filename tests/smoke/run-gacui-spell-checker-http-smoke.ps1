#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [switch] $CaptureDialogs,
    [switch] $DictionaryPreferences,
    [ValidateRange(1024, 65535)] [int] $Port = 8888,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
$Transport = 'http'
$Scenario = $(if ($DictionaryPreferences) { 'spell-checker-dictionary-preferences' } else { 'spell-checker' })
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-spell-checker-'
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
    if ($DictionaryPreferences) { $start.ArgumentList.Add('-DictionaryPreferences') }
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
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/spell-checker.ass.in' -Destination (Join-Path $outputPath 'input.ass')
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/spell-checker-terminal.ass.in' -Destination (Join-Path $outputPath 'terminal.ass')
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/spell-checker-dictionaries' -Destination (Join-Path $outputPath 'dictionaries') -Recurse
if ($DictionaryPreferences) {
    New-Item -ItemType Directory -Path (Join-Path $outputPath 'profile/user/dictionaries next') -Force | Out-Null
    Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/spell-checker-dictionary-preferences.ass.in' -Destination (Join-Path $outputPath 'input.ass')
    Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/spell-checker-dictionaries-next' -Destination (Join-Path $outputPath 'profile/user/dictionaries next/字典') -Recurse
}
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
function Select-BritishDictionary {
    $beforeTree = (Request 'Controls') | ConvertFrom-Json
    $previousIds = @($beforeTree.Popups | ForEach-Object { [string]$_.windowId })
    Click 'language'
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    do {
        $tree = (Request 'Controls') | ConvertFrom-Json
        if ($tree.WindowManagement -ne 'MultiWindow') { throw 'Language dropdown requires the actual multi-window tree.' }
        $matches = @()
        foreach ($popup in @($tree.Popups)) {
            if (!$popup.windowId -or !$popup.composition -or [string]$popup.windowId -cin $previousIds) { continue }
            $pending = [Collections.Generic.Stack[object]]::new()
            $pending.Push($popup.composition)
            while ($pending.Count) {
                $node = $pending.Pop()
                if ($node.elementText -ceq 'English (United Kingdom)' -and $node.bounds.x2 -gt $node.bounds.x1 -and $node.bounds.y2 -gt $node.bounds.y1) {
                    $matches += [ordered]@{ window_id = [string]$popup.windowId; label = $node.elementText; bounds = $node.bounds }
                }
                foreach ($child in $node.children) { $pending.Push($child) }
            }
        }
        if ($matches.Count -gt 1) { throw 'British dictionary row was not unique in newly opened native popups.' }
        if ($matches.Count -eq 1) {
            $target = $matches[0]
            $target | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $outputPath 'language-popup-target.json') -Encoding utf8NoBOM
            $x = [int](($target.bounds.x1 + $target.bounds.x2) / 2)
            $y = [int](($target.bounds.y1 + $target.bounds.y2) / 2)
            $null = Request 'IO' $target.window_id "!LeftClick:$x,$y"
            return
        }
        Start-Sleep -Milliseconds 16
    } while ($deadline.Elapsed.TotalSeconds -lt 5)
    throw 'New native dictionary popup did not realize the English (United Kingdom) row within five seconds.'
}
function Word([string] $Word, [int] $Row) {
    return Wait-State { param($s)
        if ($s.message -and $s.message_title -ceq 'Spell Checker') { throw ('Spellchecker backend/action failed: ' + $s.message_text) }
        $s.open -and !$s.message -and $s.fields.original -ceq $Word -and $s.active -eq $Row
    }
}
function Same-Events($Actual, $Expected) {
    if (($Actual -join "`n") -cne ($Expected -join "`n")) { throw 'Complete ASS events differ from independent source literals.' }
}
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $initial = Wait-State { param($s) !$s.open -and $s.geometry_ready }
    $events = @(Get-Content -LiteralPath (Join-Path $outputPath 'input.ass') | Where-Object { $_ -match '^(Dialogue|Comment):' })
    Same-Events $initial.events $events
    if ($initial.can_undo -or $initial.modified) { throw 'Initial document unexpectedly has history.' }
    if ($DictionaryPreferences) {
        . (Join-Path $repo 'tests/smoke/gacui_dictionary_preferences_http_scenario.ps1')
        Test-DictionaryPreferences
    } else {
    Click 'open'
    $s = Word 'wrng' 0
    if (($s.caret -join ',') -cne '17,13,17' -or !$s.fields.skipComments -or !$s.fields.skipUppercase -or !$s.fields.addEnabled) {
        throw 'UTF-16 selection after ASS tags/emoji/café or dictionary/skip state differs.'
    }
    Click 'open'
    $s = Word 'wrng' 0
    if ($s.generation -ne 1) { throw 'Repeat command created a second spell checker.' }
    if ($CaptureDialogs) { Key 'replacement' 'F10'; $null = Wait-State { param($s) $s.captureDone -eq 1 } }
    if ($s.fields.language_label -cne 'English (United States)' -or $s.fields.language_code -cne 'en_US') {
        throw 'Readable ICU English dictionary label and persisted code are not separate.'
    }
    $originalCaret = @($s.caret)
    Text 'start' '0:00:04.25'
    $invalid = Wait-State { param($s) $s.draft -and $s.start -ceq '0:00:04.25' -and !$s.fields.ignoreEnabled -and !$s.fields.replaceEnabled -and !$s.fields.languageEnabled }
    Click 'ignore'
    Click 'replace'
    $s = Wait-State { param($s) $s.draft -and $s.start -ceq '0:00:04.25' -and $s.fields.original -ceq 'wrng' }
    Same-Events $s.events $events
    if (($s.caret -join ',') -cne ($originalCaret -join ',') -or $s.can_undo) { throw 'Blocked actions changed invalid owner draft, bookmark or history.' }
    Text 'start' '0:00:00.75'
    $null = Wait-State { param($s) $s.draft -and $s.start -ceq '0:00:00.75' -and $s.fields.ignoreEnabled }
    Click 'ignore'
    $s = Word 'typo' 0
    $working = @($events)
    $working[0] = $working[0].Replace('0:00:01.00', '0:00:00.75')
    Same-Events $s.events $working
    if ($s.draft -or $s.start -cne '0:00:00.75' -or !$s.can_undo) { throw 'Traversal lost rather than prepared valid owner timing.' }
    $result.assertions += 'While-open invalid owner timing disables guarded actions without discarding text/caret/history; a valid draft is committed before traversal'
    Text 'replacement' 'happy'
    $null = Wait-State { param($s) $s.fields.replacement -ceq 'happy' }
    Click 'replace'
    $s = Word 'wrng' 2
    Text 'replacement' 'good'
    $null = Wait-State { param($s) $s.fields.replacement -ceq 'good' }
    Click 'replaceAll'
    $s = Word 'qzxcustom' 2
    Click 'add'
    $s = Word 'typo' 2
    Text 'replacement' 'qzxcustom'
    $s = Wait-State { param($s) $s.fields.removeEnabled }
    $beforeRemove = $s.action_sequence
    Click 'remove'
    $s = Wait-State { param($s)
        $s.action_sequence -eq ($beforeRemove + 1) -and $s.open -and !$s.message -and
        $s.fields.original -ceq 'typo' -and $s.active -eq 2 -and !$s.fields.removeEnabled
    }
    if ($s.fields.removeEnabled) { throw 'Custom dictionary removal did not update MVVM capability.' }
    Click 'ignoreAll'
    $s = Wait-State { param($s) $s.message }
    if ($s.message_title -cne 'Spell checking complete.' -or $s.message_text -cne 'Aegisub has finished checking spelling of this script.') {
        throw 'Completion did not use the hosted SDK notification.'
    }
    Click 'message_ok'
    $s = Wait-State { param($s) !$s.message -and !$s.open }
    $expected = @($working)
    $expected[0] = $expected[0].Replace('wrng\Ntypo', 'good\Nhappy')
    $expected[2] = $expected[2].Replace('wrng ', 'good ')
    Same-Events $s.events $expected
    $userDictionary = Join-Path $outputPath 'profile/user/dictionaries/user_en_US.dic'
    if (!(Test-Path -LiteralPath $userDictionary) -or (Get-Content -LiteralPath $userDictionary -Raw).Contains('qzxcustom')) { throw 'Isolated real Hunspell custom dictionary persistence differs.' }
    $result.assertions += 'Real Hunspell Ignore, Replace, ReplaceAll, IgnoreAll and Add/Remove preserve full ASS tags, drawing, comments, uppercase, metadata and Unicode byte/UTF16 selection'
    Click 'undo'
    $s = Wait-State { param($s) $s.can_redo -and $s.events[0] -ceq $working[0].Replace('typo ', 'happy ') }
    Click 'redo'
    $s = Wait-State { param($s) ($s.events -join "`n") -ceq ($expected -join "`n") }
    Click 'open'
    $s = Word 'qzxcustom' 2
    $before = @($s.events)
    Click 'cancel'
    $s = Wait-State { param($s) !$s.open }
    Same-Events $s.events $before
    Click 'open'
    $s = Word 'qzxcustom' 2
    Click 'reload'
    Click 'replace'
    $s = Word 'wrng' 0
    Same-Events $s.events $events
    if ($s.can_undo -or $s.modified) { throw 'Reload left stale history.' }
    $liveBody = 'good spelling'
    Text 'body' $liveBody
    $live = @($events)
    $prefix = $live[0].Substring(0, $live[0].IndexOf(',fx,') + 4)
    $live[0] = $prefix + $liveBody
    $s = Wait-State { param($s) $s.body -ceq $liveBody -and $s.events[0] -ceq $live[0] }
    Click 'replace'
    $s = Word 'wrng' 2
    Same-Events $s.events $live
    if ($s.body -cne 'wrng qzxcustom qzxcustom typo') { throw 'Stale dialog action lost the committed owner body or failed navigation projection.' }
    Click 'reloadTerminal'
    Click 'ignore'
    $s = Word 'wrng' 0
    $terminal = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/spell-checker-terminal.ass.in' | Where-Object { $_ -match '^(Dialogue|Comment):' })
    Same-Events $s.events $terminal
    Text 'replacement' 'good'
    Click 'replace'
    $s = Word 'wrng' 2
    Text 'replacement' 'happy'
    Click 'replace'
    $s = Wait-State { param($s) $s.message }
    Click 'message_ok'
    $s = Wait-State { param($s) !$s.message -and !$s.open -and $s.body -ceq 'happy correct' -and 'happy correct' -cin $s.grid_labels }
    $terminalExplicit = @($terminal)
    $terminalExplicit[0] = $terminalExplicit[0].Replace('wrng', 'good')
    $terminalExplicit[2] = $terminalExplicit[2].Replace('wrng', 'happy')
    Same-Events $s.events $terminalExplicit
    Click 'undo'
    $s = Wait-State { param($s) $s.body -ceq 'wrng correct' -and 'wrng correct' -cin $s.grid_labels }
    $terminalUndo = @($terminalExplicit); $terminalUndo[2] = $terminal[2]
    Same-Events $s.events $terminalUndo
    if (($s.caret -join ',') -cne '4,0,4') { throw 'Terminal explicit Undo lost the original word selection bookmark.' }
    Click 'reloadTerminal'
    Click 'open'
    $s = Word 'wrng' 0
    Text 'replacement' 'good'
    Click 'replaceAll'
    $s = Wait-State { param($s) $s.message }
    Click 'message_ok'
    $s = Wait-State { param($s) !$s.message -and !$s.open -and $s.body -ceq 'good correct' -and 'good correct' -cin $s.grid_labels }
    $terminalAll = @($terminalExplicit); $terminalAll[2] = $terminal[2].Replace('wrng', 'good')
    Same-Events $s.events $terminalAll
    Click 'undo'
    $s = Wait-State { param($s) $s.body -ceq 'wrng correct' -and 'wrng correct' -cin $s.grid_labels }
    Same-Events $s.events $terminalUndo
    $result.assertions += 'Live owner body is preserved; terminal Replace and automatic ReplaceAll publish owner body and realized grid cells, with exact ASS and Undo bookmark oracles'
    Click 'open'
    $s = Word 'wrng' 2
    Key 'replacement' 'Esc'
    $null = Wait-State { param($s) !$s.open }
    Click 'reload'
    $result.assertions += 'Undo/Redo restore exact explicit and automatic history; Cancel/Escape do not undo accepted edits; reload resets stale row/Id/revision without dangling pointers'
    $s = Wait-State { param($s) !$s.open -and !$s.modified -and !$s.can_undo -and !$s.can_redo -and !$s.draft }
    Same-Events $s.events $events
    Click 'open'
    $s = Word 'wrng' 0
    if (($s.caret -join ',') -cne '17,13,17' -or $s.fields.language_code -cne 'en_US' -or $s.fields.language_label -cne 'English (United States)') {
        throw 'Fresh dictionary-switch session did not start at the exact US word and UTF-16 bookmark.'
    }
    Same-Events $s.events $events
    Select-BritishDictionary
    $s = Word 'wrng' 2
    if ($s.fields.language_code -cne 'en_GB' -or $s.fields.language_label -cne 'English (United Kingdom)' -or ($s.caret -join ',') -cne '4,0,4') {
        throw 'Native dictionary selection did not switch the real backend and exact next-word bookmark.'
    }
    Same-Events $s.events $events
    if ($s.modified -or $s.can_undo -or $s.can_redo -or $s.draft) { throw 'Dictionary traversal changed the pristine document or history.' }
    Click 'cancel'
    $s = Wait-State { param($s) !$s.open }
    Same-Events $s.events $events
    if ($s.modified -or $s.can_undo -or $s.can_redo -or $s.draft) { throw 'Dictionary-session cancellation changed the pristine document or history.' }
    $result.assertions += 'Actual new native language popup selects the realized British row; real Hunspell skips British-known typo and reaches wrng on row 2 with exact UTF-16 bookmark and pristine full ASS/history'
    }
    Click 'finish'
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0) { throw 'Fixture exited unsuccessfully.' }
    $fixtureResult = Read-SharedText (Join-Path $outputPath 'fixture-result.txt')
    if (!$fixtureResult.StartsWith('STATUS passed', [StringComparison]::Ordinal)) { throw $fixtureResult }
    $finalEvents = @(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object { $_ -match '^(Dialogue|Comment):' })
    Same-Events $finalEvents $events
    $result.status = 'passed'; $result.normal_exit = $true
} catch { $result.error = $_.Exception.ToString(); throw }
finally {
    $result.elapsed_ms = $watch.Elapsed.TotalMilliseconds
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose()
    if ($session) { $session.Dispose() }
}
