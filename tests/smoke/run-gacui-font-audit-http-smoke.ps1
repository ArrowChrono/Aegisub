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
$Scenario = 'font-audit'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-font-audit-'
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
        if (!$process.WaitForExit(115000)) {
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
            timeout_seconds = 115; request_timeout_seconds = 5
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
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/font_audit.ass.in' -Destination (Join-Path $outputPath 'input.ass')
Copy-Item -LiteralPath 'tests/fixtures/gdi-fonts/bold.ttf' -Destination (Join-Path $outputPath 'variant-bold.ttf')
$fontHash = (Get-FileHash -LiteralPath (Join-Path $outputPath 'variant-bold.ttf') -Algorithm SHA256).Hash
if ($fontHash -cne '469D463D1EC240EF78606BA57FE6B89DA58734FBCDB239628E25364AD07BCF2F') { throw 'Private native font bytes differ from the established real GDI fixture.' }
[ordered]@{file='variant-bold.ttf'; sha256=$fontHash; registration='FR_PRIVATE'; system_install=$false; backend='production observed GDI'} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'font-manifest.json') -Encoding utf8NoBOM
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
    if ($watch.Elapsed.TotalSeconds -ge 105) { throw 'Automation worker exceeded its bounded scenario deadline.' }
    if ($session.Process.HasExited) {
        [IO.File]::WriteAllText((Join-Path $outputPath 'actual-exit.json'), ([ordered]@{exit_code=$session.WaitForExit(1); observed_process_id=$session.Process.Id} | ConvertTo-Json))
        $failure = Join-Path $outputPath 'fixture-result.txt'
        if (Test-Path -LiteralPath $failure) { throw (Read-SharedText $failure) }
        throw 'Automation fixture exited before completing the scenario.'
    }
}
function Wait-State([scriptblock] $Predicate, [ValidateRange(1, 20)] [int] $TimeoutSeconds = 5) {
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
    } while ($deadline.Elapsed.TotalSeconds -lt $TimeoutSeconds)
    throw 'Observed fixture state did not reach the required condition within its finite observation deadline.'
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
    $title = 'Automation font audit owner'
    if ($null -ne $WindowTitle) { $title = $WindowTitle }
    $windows = @($tree.MainWindow) + @($tree.SubWindows) + @($tree.Popups)
    $matches = @($windows | Where-Object { $_.title -ceq $title -and $_.windowId -and $_.composition })
    if ($ExpectedBounds) {
        $matches = @($matches | Where-Object {
            $pending = [Collections.Generic.Stack[object]]::new()
            $pending.Push($_.composition)
            $found = $false
            while ($pending.Count) {
                $node = $pending.Pop()
                $b = $node.bounds
                if (($node.control -or $CompositionOnly) -and $b.x1 -eq $ExpectedBounds.x1 -and $b.y1 -eq $ExpectedBounds.y1 -and
                    $b.x2 -eq $ExpectedBounds.x2 -and $b.y2 -eq $ExpectedBounds.y2) { $found = $true; break }
                foreach ($child in $node.children) { $pending.Push($child) }
            }
            $found
        })
    }
    if ($matches.Count -ne 1) { throw 'Actual native title and control-tree bounds did not uniquely identify the observed target window.' }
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
function Assert-Entries($State, [string[]] $Expected) {
    if (($State.entries -join "`n") -cne ($Expected -join "`n")) { throw 'Complete literal styles/events oracle differs: unintended metadata, text, timing, or font mutation.' }
    if ($State.error) { throw $State.error }
}
function Capture-Audit {
    $before = Wait-State { param($s) $s.open -and $s.geometry_ready }
    Key 'findings' 'F12'
    $null = Wait-State { param($s) $s.captures -eq ($before.captures + 1) }
}
$literalBefore = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/font_audit.ass.in' | Where-Object { $_ -match '^(Style|Dialogue|Comment):' })
$literalStale = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/font_audit_stale_before_expected.txt')
$literalNames = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/font_audit_stale_names_expected.txt')
$literalVariants = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/font_audit_stale_variants_expected.txt')
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $s = Wait-State { param($s) !$s.open -and $s.geometry_ready } 20
    $initialRevision = $s.revision
    Assert-Entries $s $literalBefore
    Click 'openNames'
    $s = Wait-State { param($s) $s.open -and $s.geometry_ready -and $s.filter -eq 1 } 20
    if ($s.owner_enabled -or !$s.controls.english.selected -or $s.controls.allowExplicit.enabled -or !$s.controls.apply.enabled -or $s.selected_names -ne 8 -or $s.selected_variants -ne 0) { throw 'prerequisite_missing: actual Arial/Courier New catalog or Names modal/default-safe policy differs.' }
    if ($s.findings.Count -ne 10 -or $s.summary -notmatch 'Selected fixes: 8' -or $s.details -notmatch 'arial') { throw 'Normalization scan/detail/summary findings lost a source or review-only reason.' }
    Assert-Entries $s $literalBefore
    Capture-Audit
    Click 'clear'
    $s = Wait-State { param($s) $s.selected_names -eq 0 -and !$s.controls.apply.enabled }
    Click 'findings'
    Key 'findings' 'Home'
    Key 'findings' 'Space'
    $s = Wait-State { param($s) $s.selected_names -eq 1 -and $s.controls.apply.enabled }
    Click 'clear'
    Click 'selectSafe'
    $null = Wait-State { param($s) $s.selected_names -eq 8 }
    Click 'localized'
    $null = Wait-State { param($s) $s.controls.localized.selected }
    Click 'english'
    $null = Wait-State { param($s) $s.controls.english.selected -and $s.selected_names -eq 8 }
    Key 'findings' 'Esc'
    $s = Wait-State { param($s) !$s.open -and !$s.pending -and $s.owner_enabled }
    Assert-Entries $s $literalBefore
    if ($s.revision -ne $initialRevision -or $s.modified -or $s.can_undo) { throw 'Cancel mutated document or history.' }
    Click 'openNames'
    $s = Wait-State { param($s) $s.open -and $s.filter -eq 1 -and $s.generation -eq 2 }
    Key 'findings' 'F9'
    $s = Wait-State { param($s) $s.external_edits -eq 1 -and $s.revision -eq ($initialRevision + 1) }
    $externalRevision = $s.revision
    Assert-Entries $s $literalStale
    Click 'apply'
    $s = Wait-State { param($s) $s.message -and $s.message_text -match 'changed after the audit' -and $s.message_text -match 'Subtitle state changed' }
    Assert-Entries $s $literalStale
    if ($s.revision -ne $externalRevision -or !$s.open) { throw 'Stale audit mutated subtitles or closed rather than requesting review.' }
    Key 'messageOk' 'F10'
    $null = Wait-State { param($s) $s.message_captures -eq 1 }
    Click 'messageOk'
    $s = Wait-State { param($s) !$s.message -and $s.message_returned -eq 1 -and $s.message_ok_clicked -eq 1 -and $s.open -and $s.selected_names -eq 8 }
    Assert-Entries $s $literalStale
    Capture-Audit
    Click 'apply'
    $s = Wait-State { param($s) !$s.open -and !$s.pending -and $s.revision -eq ($externalRevision + 1) }
    Assert-Entries $s $literalNames
    if (($s.selected -join ',') -cne '0,2,4' -or $s.active -ne 4) { throw 'Apply lost row selection authority.' }
    Click 'undo'
    $s = Wait-State { param($s) $s.can_redo -and $s.entries[0] -cmatch ',arial,' }
    Assert-Entries $s $literalStale
    Click 'undo'
    $s = Wait-State { param($s) !$s.can_undo -and $s.can_redo -and !$s.modified }
    Assert-Entries $s $literalBefore
    Click 'redo'
    $s = Wait-State { param($s) $s.can_undo -and $s.entries[8] -cmatch ',External changed actor,' }
    Assert-Entries $s $literalStale
    Click 'redo'
    $s = Wait-State { param($s) !$s.can_redo -and $s.entries[0] -cmatch ',Arial,' }
    Assert-Entries $s $literalNames
    $result.assertions += 'Names native checklist/targets/cancel; F9 external mutation; genuine SDK stale error window capture and OK dismissal; refreshed-plan second Apply succeeds atomically; independent literal two-level Undo/Redo preserves external edit authority'

    Click 'fileMenu'
    $s = Wait-State { param($s) $s.menu_open -and $s.targets.fileAudit }
    Click 'fileAudit'
    $s = Wait-State { param($s) $s.open -and $s.filter -eq 0 -and $s.geometry_ready }
    if (!$s.controls.allowExplicit.enabled -or $s.owner_enabled) { throw 'Actual File audit menu did not open the modal shared All view.' }
    Capture-Audit
    Click 'clear'
    $null = Wait-State { param($s) $s.selected_names -eq 0 -and $s.selected_variants -eq 0 -and !$s.controls.apply.enabled }
    Click 'cancel'
    $s = Wait-State { param($s) !$s.open -and !$s.pending -and $s.owner_enabled }
    Assert-Entries $s $literalNames
    $result.assertions += 'Actual production File menu and audit popup leaf native clicks route to shared All dialog and cancellation preserves full document'

    Click 'openVariants'
    $s = Wait-State { param($s) $s.open -and $s.filter -eq 2 -and $s.geometry_ready }
    if ($s.selected_variants -ne 2 -or !$s.controls.apply.enabled -or $s.selected_names -ne 0) { throw 'prerequisite_missing: actual process-private Bold-only font must yield exactly style+implicit-span safe GDI pins.' }
    if (($s.findings -join "`n") -notmatch 'Aegisub GDI Variant Fixture') { throw 'Variant view omitted the real private native family.' }
    Click 'allowExplicit'
    $s = Wait-State { param($s) $s.controls.allowExplicit.selected -and $s.selected_variants -eq 3 }
    Capture-Audit
    $variantRevision = $s.revision
    Click 'apply'
    $s = Wait-State { param($s) !$s.open -and !$s.pending -and $s.revision -eq ($variantRevision + 1) }
    Assert-Entries $s $literalVariants
    Click 'undo'
    $s = Wait-State { param($s) $s.can_redo -and $s.entries[3] -cmatch ',0,0,0,0,100,' }
    Assert-Entries $s $literalNames
    Click 'redo'
    $s = Wait-State { param($s) !$s.can_redo }
    Assert-Entries $s $literalVariants
    $result.assertions += 'Real FR_PRIVATE Bold-only TTF through production observed GDI resolver; default two safe pins and explicit b0 review-only become three permitted pins; native Apply mutates style Bold plus separate implicit b1 and replacement explicit b1; numeric weight and transform remain report-only; complete literal Undo/Redo'

    Text 'start' '0:00:22.00'
    $s = Wait-State { param($s) $s.start -ceq '0:00:22.00' }
    $blockedRevision = $s.revision
    Click 'openNames'
    $s = Wait-State { param($s) !$s.open -and $s.start -ceq '0:00:22.00' }
    if ($s.revision -ne $blockedRevision) { throw 'Invalid owner timing opened audit or mutated document.' }
    Assert-Entries $s $literalVariants
    Text 'start' '0:00:17.00'
    $null = Wait-State { param($s) $s.start -ceq '0:00:17.00' }
    Click 'openVariants'
    $s = Wait-State { param($s) $s.open -and $s.filter -eq 2 -and $s.selected_variants -eq 0 -and !$s.controls.apply.enabled }
    Capture-Audit
    Click 'cancel'
    $s = Wait-State { param($s) !$s.open -and !$s.pending }
    Assert-Entries $s $literalVariants
    $result.assertions += 'Invalid native owner timing gates audit; corrected owner timing permits reopening; already-applied real variant pins do not reappear as safe fixes'
    Click 'finish'
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0 -or (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Fixture did not exit normally.' }
    $saved = @(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object { $_ -match '^(Style|Dialogue|Comment):' })
    if (($saved -join "`n") -cne ($literalVariants -join "`n")) { throw 'Saved ASS differs from independent literal full-style/full-event oracle.' }
    if (@(Get-ChildItem -LiteralPath $outputPath -Filter 'audit-*.png').Count -ne 5 -or !(Test-Path -LiteralPath (Join-Path $outputPath 'message-1.bmp'))) { throw 'Five native audit captures and one actual stale error window capture are required.' }
    $fontLifetime = (Read-SharedText (Join-Path $outputPath 'private-font-lifetime.json')) | ConvertFrom-Json
    if (!$fontLifetime.registered -or !$fontLifetime.unregistered -or !$fontLifetime.process_private) { throw 'Actual private font lifetime did not complete successfully.' }
    $result.status = 'passed'; $result.normal_exit = $true
} catch { $result.error = $_.Exception.ToString(); throw }
finally {
    $result.elapsed_ms = $watch.Elapsed.TotalMilliseconds
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose(); if ($session) { $session.Dispose() }
}
