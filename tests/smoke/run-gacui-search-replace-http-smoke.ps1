#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [switch] $CaptureDialogs,
    [ValidateSet('en_US','zh_CN',IgnoreCase=$false)] [string] $UiLanguage='en_US',
    [ValidateSet('full', 'continuation', 'localized', 'grouped')] [string] $Coverage = 'full',
    [ValidateRange(1024, 65535)] [int] $Port = 8888,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
if (($Coverage -ceq 'localized') -ne ($UiLanguage -ceq 'zh_CN')) { throw 'Localized search coverage requires zh_CN; original coverage requires en_US.' }
$Transport = 'http'
$Scenario = 'search-replace-' + $Coverage
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-search-replace-' + $Coverage + '-'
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
            '-Port', [string]$Port, '-Coverage', $Coverage, '-UiLanguage', $UiLanguage, '-RunDirectory', $RunDirectory, '-Worker')) {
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
            transport = $Transport; scenario = $Scenario; coverage = $Coverage; ui_language=$UiLanguage; worker_exit_code = $exitCode; timed_out = $timedOut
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
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/search-replace.ass.in' -Destination (Join-Path $outputPath 'input.ass')
$runtimeHaystack=('a'*2048)+'!'
$runtimeTemplate=Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/search-replace-runtime-error.ass.in' -Raw
$runtimeFixture=$runtimeTemplate.Replace('@RUNTIME_HAYSTACK@',$runtimeHaystack)
[IO.File]::WriteAllText((Join-Path $outputPath 'runtime.ass'),$runtimeFixture,[Text.UTF8Encoding]::new($false))
[IO.File]::WriteAllText((Join-Path $outputPath 'transport.txt'), "http $Port")
[IO.File]::WriteAllText((Join-Path $outputPath 'ui-language.txt'),$UiLanguage)
if ($UiLanguage -ceq 'zh_CN') {
    New-Item -ItemType Directory -Path (Join-Path $outputPath 'profile/user') -Force | Out-Null
    @{App=@{Language='zh_CN';Auto=@{'Check For Updates'=$false}}} | ConvertTo-Json -Depth 6 |
        Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}
$expectedFindTitle=$(if($UiLanguage -ceq 'zh_CN'){'查找'}else{'Find'})
$expectedReplaceTitle=$(if($UiLanguage -ceq 'zh_CN'){'替换'}else{'Replace'})
$session = $null
$handler = [Net.Http.HttpClientHandler]::new()
$handler.UseProxy = $false
$client = [Net.Http.HttpClient]::new($handler)
$client.Timeout = [TimeSpan]::FromSeconds(5)
$base = "http://localhost:$Port/Automation/AegisubColourFixture"
$script:requestNumber = 0
$watch = [Diagnostics.Stopwatch]::StartNew()
$result = [ordered]@{ status = 'failed'; transport = $Transport; scenario = $Scenario; coverage = $Coverage; ui_language=$UiLanguage; assertions = @(); normal_exit = $false }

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
function Window-Id([bool] $Picker, $ExpectedBounds = $null, $WindowTitle = $null, [bool] $CompositionOnly = $false, [bool] $PendingSnapshot = $false) {
    $tree = (Request 'Controls') | ConvertFrom-Json
    if ($tree.WindowManagement -ne 'MultiWindow') { throw 'Expected the actual native multi-window control tree.' }
    $title = 'Automation search replace owner'
    if ($null -ne $WindowTitle) { $title = $WindowTitle }
    $windows = @($tree.MainWindow) + @($tree.SubWindows) + @($tree.Popups)
    $matches = @($windows | Where-Object { $_.title -ceq $title })
    if ($matches.Count -eq 0 -and $PendingSnapshot) { return $null }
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
        if (!$found -and $PendingSnapshot) { return $null }
        if (!$found) { throw 'Actual control-tree bounds did not contain the observed target control geometry.' }
    }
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
function Set-Flag([string] $Name, [bool] $Value) {
    $s = Wait-State { param($s) $s.open -and !$s.message }
    if ([bool]$s.fields.$Name -ne $Value) { Click $Name }
    $null = Wait-State { param($s) [bool]$s.fields.$Name -eq $Value }
}
function Query([string] $Needle, [string] $Replacement = '', [string] $Field = 'textField', [bool] $Regex = $false,
    [bool] $Case = $false, [bool] $Comments = $false, [bool] $Tags = $false, [bool] $Selected = $false, [bool] $Escapes = $false) {
    Click $Field
    $null = Wait-State { param($s) $s.fields.$Field }
    foreach ($pair in @(@('regex',$Regex),@('matchCase',$Case),@('skipComments',$Comments),@('skipTags',$Tags),@('unicodeEscapes',$Escapes))) { Set-Flag $pair[0] $pair[1] }
    $limit = $(if($Selected){'selectedRows'}else{'allRows'})
    Click $limit
    $null = Wait-State { param($s) $s.fields.$limit }
    Text 'find' $Needle
    Text 'replace' $Replacement
    $null = Wait-State { param($s) $s.fields.find -ceq $Needle -and $s.fields.replace -ceq $Replacement }
}
function Assert-Events($State, [string[]] $Expected) {
    if (($State.events -join "`n") -cne ($Expected -join "`n")) { throw 'Complete ASS events differ from the independently specified literal oracle.' }
}
function Assert-Caret($State, [int] $Row, [string] $Caret) {
    if ($State.active -ne $Row -or ($State.caret -join ',') -cne $Caret) { throw "Independent UTF-16 oracle expected row $Row caret [$Caret], got row $($State.active) [$($State.caret -join ',')]." }
}
function Assert-BodyCaret($State, [int] $Anchor, [int] $Focus) {
    Assert-Caret $State 0 "$Focus,$([Math]::Min($Anchor,$Focus)),$([Math]::Max($Anchor,$Focus))"
    $actual = $State.body_caret -join ','
    if ($actual -cne "0,$Anchor,0,$Focus") { throw "Native body caret expected [0,$Anchor,0,$Focus], got [$actual]." }
}
function Assert-FindRematch($State, [string] $Context, [string[]] $Ranges, [bool] $Orphaned, [string] $UnaffectedHits) {
    $status = if ($Orphaned) { '5 matches found.  (3 no longer match)' } else { '8 matches found.' }
    if (!$State.report_open -or $State.report_stale -or $State.fields.report_count -ne 8 -or $State.report_status -cne $status) {
        throw "Find report expected '$status' for '$Context', got '$($State.report_status)'."
    }
    for ($i=0; $i -lt 3; ++$i) {
        $hit = $State.report_hits[$i]
        if ($hit.row -ne 0 -or $hit.context -cne $Context -or $hit.grey -ne $Orphaned -or
            ($hit.range -join ',') -cne $Ranges[$i] -or ($hit.jump -join ',') -cne $Ranges[$i]) {
            throw "Find report hit $i has the wrong Context, orphan state or byte/jump range for '$Context'."
        }
    }
    if (($State.report_hits[3..7] | ConvertTo-Json -Compress -Depth 8) -cne $UnaffectedHits) {
        throw 'Body editing or Undo changed a Find report hit on another row.'
    }
}
function Find-Expected([int] $Row, [string] $Caret, [bool] $Enter = $false) {
    if ($Enter) { Click 'find'; Key 'find' 'Enter' } else { Click 'findNext' }
    $s = Wait-State { param($s) $s.active -eq $Row -and ($s.caret -join ',') -ceq $Caret }
    Assert-Caret $s $Row $Caret
    return $s
}
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $baseline = Wait-State { param($s) !$s.open -and $s.geometry_ready }
    $events = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/search-replace.ass.in' | Where-Object { $_ -match '^(Dialogue|Comment):' })
    Assert-Events $baseline $events
    if ($baseline.ui_language -cne $UiLanguage -or ($UiLanguage -ceq 'zh_CN' -and $baseline.configured_language -cne 'zh_CN')) { throw 'Search fixture did not adopt its requested startup language.' }
    if (($baseline.selected -join ',') -cne '0,2,5' -or $baseline.active -ne 0 -or ($baseline.caret -join ',') -cne '2,0,2' -or $baseline.can_undo -or $baseline.modified) { throw 'Noncontiguous supplementary-caret baseline differs.' }
    if ($CaptureDialogs) { Key 'body' 'F10'; $null = Wait-State { param($s) $s.captureDone -eq 1 } }
    Click 'openFind'
    $s = Wait-State { param($s) $s.open -and $s.fields.title -ceq $expectedFindTitle -and $s.owner_enabled }
    if ($s.fields.find -cne '🌏' -or $s.targets.PSObject.Properties.Name -contains 'replace') { throw 'Find did not seed the real selected supplementary character or hide replacement controls.' }
    if ($CaptureDialogs) { Key 'find' 'F10'; $null = Wait-State { param($s) $s.captureDone -eq 2 } }
    Click 'openReplace'
    $s = Wait-State { param($s) $s.open -and $s.fields.title -ceq $expectedReplaceTitle -and $s.owner_enabled -and $s.geometry_ready }
    if ($Coverage -ceq 'localized') {
        . (Join-Path $repo 'tests/smoke/gacui_search_replace_zh_http_scenario.ps1')
        $s=Invoke-SearchReplaceChineseStatus
    } elseif ($Coverage -ceq 'grouped') {
        . (Join-Path $repo 'tests/smoke/gacui_search_replace_grouped_http_scenario.ps1')
        $s=Invoke-SearchReplaceGroupedReports
    } elseif ($Coverage -eq 'continuation') {
        Click 'row6'; $null=Wait-State { param($s) $s.active -eq 6 }
        Query '(?=a)|a' '' 'textField' $true $true
        foreach($hit in @(@{row=6;caret='0,0,0'},@{row=6;caret='1,0,1'},@{row=7;caret='4,4,4'},@{row=7;caret='5,4,5'},@{row=0;caret='7,7,7'})) {
            $s=Find-Expected $hit.row $hit.caret
            Assert-Events $s $events
            if($s.can_undo -or $s.modified) { throw 'Empty/nonempty alternative FindNext changed document history.' }
        }
        Click 'row6'; $null=Wait-State { param($s) $s.active -eq 6 }
        $s=Find-Expected 6 '0,0,0'; Assert-Events $s $events
        Click 'body'; Key 'body' 'Home'; Key 'body' 'Right'
        $s=Wait-State { param($s) $s.active -eq 6 -and ($s.caret -join ',') -ceq '1,1,1' }; Assert-Events $s $events
        Key 'body' 'Left'
        $s=Wait-State { param($s) $s.active -eq 6 -and ($s.caret -join ',') -ceq '0,0,0' }; Assert-Events $s $events
        $s=Find-Expected 6 '0,0,0'; Assert-Events $s $events
        $s=Find-Expected 6 '1,0,1'; Assert-Events $s $events
        if($s.can_undo -or $s.modified) { throw 'Native owner caret movement changed document history.' }
        Click 'row0'; $null=Wait-State { param($s) $s.active -eq 0 }
        Click 'body'; Key 'body' 'Ctrl+End'
        $s=Wait-State { param($s) $s.active -eq 0 -and ($s.caret -join ',') -ceq '30,30,30' }
        Assert-BodyCaret $s 30 30
        Key 'body' 'Ctrl+Home'
        $s=Wait-State { param($s) $s.active -eq 0 -and ($s.caret -join ',') -ceq '0,0,0' }
        Assert-BodyCaret $s 0 0
        Query '(?=alpha)|alpha' '' 'textField' $true $true $false $true
        $s=Find-Expected 0 '14,14,14'; Assert-Events $s $events
        $s=Find-Expected 0 '19,14,19'; Assert-Events $s $events
        $s=Find-Expected 1 '0,0,0'; Assert-Events $s $events
        if($s.can_undo -or $s.modified) { throw 'Tag-stripped empty/nonempty continuation changed document history.' }
        $result.assertions += 'Native FindNext preserves same-position nonempty alternatives after an empty hit, then crosses row7 and wraps to row0 with literal UTF-16 carets and complete events; real owner Home/Right/Left away-and-back invalidates empty continuation; skip-tags continuation selects the raw override-surrounded range before crossing rows'
    } else {
        $before = $s.revision
        Query 'alpha' 'β'
        $s = Find-Expected 0 '8,3,8' $true
        if ($s.can_undo) { throw 'Find-only native Enter changed history/content.' }
        Assert-Events $s $events
        Click 'replace'; Key 'replace' 'Enter'
        $expected = @($events); $expected[0] = $events[0].Replace('🌏 Alpha {\i1}alpha{\i0} ALPHA','🌏 β {\i1}alpha{\i0} ALPHA')
        $s = Wait-State { param($s) $s.events[0] -ceq $expected[0] -and ($s.caret -join ',') -ceq '15,10,15' }
        Assert-Events $s $expected
        if (!$s.can_undo -or !$s.modified) { throw 'ReplaceNext failed to create a real history transaction.' }
        Click 'undo'
        $s = Wait-State { param($s) !$s.can_undo -and $s.can_redo }
        Assert-Events $s $events; Assert-Caret $s 0 '8,3,8'
        Click 'redo'
        $s = Wait-State { param($s) $s.can_undo -and !$s.can_redo }
        Assert-Events $s $expected; Assert-Caret $s 0 '15,10,15'
        Click 'undo'; $null = Wait-State { param($s) !$s.can_undo -and $s.can_redo }
        $result.assertions += 'Find dialog starts from real supplementary selection; modeless type switch; native Enter does exactly one ReplaceNext and one Undo/Redo restores complete events and before/after UTF-16 caret'

        Query 'alpha' 'X' 'textField' $false $false $true $true $true
        Click 'multi'; $null = Wait-State { param($s) ($s.selected -join ',') -ceq '0,2,5' -and $s.active -eq 0 }
        Click 'replaceAll'
        $expected = @($events)
        $expected[0] = $events[0].Replace('🌏 Alpha {\i1}alpha{\i0} ALPHA','🌏 X {\i1}X{\i0} X')
        $expected[2] = $events[2].Replace('🌏 Alpha {\i1}alpha{\i0} ALPHA','🌏 X {\i1}X{\i0} X')
        $s = Wait-State { param($s) $s.fields.report_count -eq 2 }
        Assert-Events $s $expected
        if (($s.selected -join ',') -cne '0,2,5' -or $s.active -ne 0) { throw 'ReplaceAll changed the starting selected identities.' }
        Click 'undo'; $s = Wait-State { param($s) !$s.can_undo -and $s.can_redo }; Assert-Events $s $events
        Click 'redo'; $s = Wait-State { param($s) $s.can_undo -and !$s.can_redo }; Assert-Events $s $expected
        Click 'undo'; $null = Wait-State { param($s) !$s.can_undo }
        $result.assertions += 'Atomic selected-only ReplaceAll uses tag-stripped shared matcher, excludes comment row and unselected rows, preserves all literal fields and initial selection, one Undo/Redo reverses six hits'

        Click 'row1'; $null = Wait-State { param($s) $s.active -eq 1 }
        Query 'alpha' 'ILLEGAL' 'textField' $false $false $false
        $s=Find-Expected 1 '5,0,5'
        Set-Flag 'skipComments' $true
        Click 'replaceNext'
        $s = Wait-State { param($s) $s.active -ne 1 }
        Assert-Events $s $events
        if ($s.can_undo) { throw 'ReplaceNext bypassed Skip Comments on initially active comment.' }
        Query 'Alice' 'Renamed' 'actorField' $false $true $true
        Click 'replaceAll'
        $expected = @($events); $expected[0]=$events[0].Replace(',Default,Alice,',',Default,Renamed,'); $expected[4]=$events[4].Replace(',Café,Alice,',',Café,Renamed,')
        $s = Wait-State { param($s) $s.fields.report_count -eq 2 -and $s.report_applied -and $s.report_hits[0].field -eq 2 -and $s.report_hits[0].context -ceq 'Alice' -and $s.report_hits[0].replacement -ceq 'Renamed' }; Assert-Events $s $expected
        Click 'undo'; $s = Wait-State { param($s) !$s.can_undo }; Assert-Events $s $events
        Query 'fx-a' '' 'effectField' $false $true $true
        Click 'findAll'; $s = Wait-State { param($s) $s.fields.report_count -eq 3 }; Assert-Events $s $events
        Query 'Alt' '' 'styleField' $false $true $true
        Click 'findAll'; $s = Wait-State { param($s) $s.fields.report_count -eq 2 }; Assert-Events $s $events
        $result.assertions += 'Skip Comments blocks initially active ReplaceNext; actor replacement obeys case; Style/Actor/Effect searches address their own fields and do not put nontext ranges into body caret'

        Click 'row0'; $null = Wait-State { param($s) $s.active -eq 0 }
        Query 'alpha' 'FORBIDDEN'
        $s = Find-Expected 0 '8,3,8'
        Click 'styleNone'; $null=Wait-State { param($s) !$s.checked_styles.Count }
        Click 'style_Alt'; $null=Wait-State { param($s) ($s.checked_styles -join ',') -ceq 'Alt' }
        Click 'replaceNext'; $s=Wait-State { param($s) $s.active -eq 2 -and ($s.caret -join ',') -ceq '8,3,8' }
        Assert-Events $s $events
        if ($s.can_undo) { throw 'Checked-style filter was bypassed by previously found active text.' }
        Click 'styleAll'; $s=Wait-State { param($s) $s.checked_styles.Count -eq 3 }
        Click 'styleNone'; $s=Wait-State { param($s) !$s.checked_styles.Count }
        Query '(Alpha|ALPHA)' '$1!' 'textField' $true $true
        Click 'replaceAll'; $s=Wait-State { param($s) $s.fields.report_count -eq 3 }
        $expected=@($events)
        $expected[0]=$events[0].Replace('Alpha','Alpha!').Replace('ALPHA','ALPHA!')
        $expected[2]=$events[2].Replace('Alpha','Alpha!').Replace('ALPHA','ALPHA!')
        $expected[3]=$events[3].Replace('Alpha','Alpha!')
        Assert-Events $s $expected
        Click 'undo'; $s=Wait-State { param($s) !$s.can_undo }; Assert-Events $s $events
        Click 'row6'; $null = Wait-State { param($s) $s.active -eq 6 }
        Query 'Alice' '' 'actorField' $false $true
        $s=Find-Expected 0 '0,0,0'; Assert-Events $s $events
        Query 'not present' ''
        Click 'findAll'; $s=Wait-State { param($s) $s.message -and $s.message_request_active }
        if ($s.message_text -cne 'No matches found.' -or $s.message_title -cne 'Find and Replace') { throw 'No-results query did not show actual SDK informational notification.' }
        Assert-Events $s $events
        Click 'message_ok'; $null=Wait-State { param($s) !$s.message }
        $result.assertions += 'Native checked-style filtering protects a previously found active match; All/None preserve check semantics; regex capture replacements have independent complete literal outputs; nontext Next wraps to first row; real no-results SDK notification clears old reports'
        Click 'row6'; $null = Wait-State { param($s) $s.active -eq 6 }
        Query '(?=.)' '' 'textField' $true $true
        $s = Find-Expected 6 '0,0,0'
        $s = Find-Expected 6 '1,1,1'
        $s = Find-Expected 6 '2,2,2'
        $s = Find-Expected 6 '4,4,4'
        $s = Find-Expected 7 '0,0,0'
        Assert-Events $s $events
        if ($s.can_undo) { throw 'Zero-length traversal created history.' }
        Click 'row6'; $null=Wait-State { param($s) $s.active -eq 6 }
        Query '(?=.)' '' 'textField' $true $true
        $s=Find-Expected 6 '0,0,0'
        Click 'replaceNext'; $s=Wait-State { param($s) ($s.caret -join ',') -ceq '0,0,0' }
        Assert-Events $s $events
        Click 'replaceNext'; $s=Wait-State { param($s) $s.active -eq 6 -and ($s.caret -join ',') -ceq '0,0,0' }
        Assert-Events $s $events
        if ($s.can_undo -or $s.modified) { throw 'No-op zero-width ReplaceNext manufactured history/dirty state.' }
        Query '(?=🌏)' '_' 'textField' $true $true
        Click 'replaceAll'
        $expected = @($events)
        $expected[0]=$events[0].Replace('🌏','_🌏'); $expected[2]=$events[2].Replace('🌏','_🌏'); $expected[4]=$events[4].Replace('🌏','_🌏'); $expected[6]=$events[6].Replace('🌏','_🌏')
        $s = Wait-State { param($s) $s.fields.report_count -eq 4 }; Assert-Events $s $expected
        Click 'undo'; $s = Wait-State { param($s) !$s.can_undo }; Assert-Events $s $events
        Query '\u00e9' 'e' 'textField' $false $false $false $false $false $true
        Click 'replaceAll'; $s = Wait-State { param($s) $s.fields.report_count -eq 2 }
        $expected=@($events); $expected[4]=$events[4].Replace('Café','Cafe'); $expected[6]=$events[6].Replace('aé🌏z','ae🌏z'); Assert-Events $s $expected
        Click 'undo'; $s = Wait-State { param($s) !$s.can_undo }; Assert-Events $s $events
        $result.assertions += 'Point-only zero-width FindNext traverses literal UTF-16 0/1/2/4 carets then crosses rows; repeated empty no-op ReplaceNext retains the same match without history or dirty state as wx; zero-width All inserts exactly four times; Unicode escape and decomposed NFC range replacement preserve full events'

        Query 'alpha' ''
        Click 'findAll'; $s=Wait-State { param($s) $s.report_open -and $s.fields.report_count -eq 8 -and !$s.report_stale }
        $context0=$events[0].Split(',',10)[9]
        if($s.report_hits[0].context -cne $context0 -or $s.report_hits[0].match -cne 'Alpha' -or ($s.report_hits[0].range -join ',') -cne '5,10') { throw 'Separate Find report Context/Match/UTF8 columns differ from raw literal oracle.' }
        $resize=$s.targets.resultSplitter_0
        $id=Window-Id $true $resize.bounds $resize.window_title $true
        $x=[int]$resize.center[0];$y=[int]$resize.center[1]
        $null=Request 'IO' $id "!LeftDown:$x,$y"
        $null=Request 'IO' $id "!MouseMove:$($x+45),$y"
        $null=Request 'IO' $id "!LeftUp:$($x+45),$y"
        $s=Wait-State { param($s) $s.report_columns[0] -ge 94 -and $s.report_columns[0] -le 96 }
        if(($s.report_columns[1..4] -join ',') -cne '90,100,120,300') { throw 'Resizing one native header changed unrelated report column widths.' }
        Click 'resultRow_0'; Key 'resultsList' 'Shift+Down'; $s=Wait-State { param($s) ($s.report_selected -join ',') -ceq '0,1' }
        Click 'resultsCopy'; $s=Wait-State { param($s) $s.clipboard -ceq ($context0+"`n"+$context0) }
        Click 'row1'; $null=Wait-State { param($s) $s.active -eq 1 }
        Click 'resultRow_0' $true; $s=Wait-State { param($s) $s.active -eq 0 -and ($s.caret -join ',') -ceq '8,3,8' }
        if ($s.modified -or $s.can_undo) { throw 'The body-edit sequence did not start at the saved checkpoint.' }
        foreach ($hit in $s.report_hits[3..7]) {
            if ($hit.grey -or $hit.context -cne $events[$hit.row].Split(',',10)[9]) {
                throw 'The initial Find report does not match the unaffected fixture rows.'
            }
        }
        $unaffectedHits = $s.report_hits[3..7] | ConvertTo-Json -Compress -Depth 8
        $originalRanges = @('5,10','16,21','27,32')
        $shiftedRanges = @('8,13','19,24','30,35')
        $shiftedContext = 'xx '+$context0
        $recoveredContext = $context0+' alpha'
        $eventPrefix = ($events[0].Split(',',10)[0..8] -join ',')+','
        $shiftedEvents = @($events); $shiftedEvents[0] = $eventPrefix+$shiftedContext
        $noHitEvents = @($events); $noHitEvents[0] = $eventPrefix+'no hit'
        $recoveredEvents = @($events); $recoveredEvents[0] = $eventPrefix+$recoveredContext

        Click 'body'; Key 'body' 'Ctrl+Home'
        $s = Wait-State { param($s) ($s.caret -join ',') -ceq '0,0,0' }
        Assert-BodyCaret $s 0 0
        $bodyTarget = Resolve-Target 'body'
        $null = Request 'IO' $bodyTarget.id '!Type:xx '
        $s = Wait-State { param($s) $s.events[0] -ceq $shiftedEvents[0] }
        Assert-Events $s $shiftedEvents; Assert-BodyCaret $s 3 3
        if (!$s.modified -or !$s.can_undo -or $s.can_redo) { throw 'Prefix typing did not start a new dirty history branch.' }
        Assert-FindRematch $s $shiftedContext $shiftedRanges $false $unaffectedHits

        Text 'body' 'no hit'
        $s = Wait-State { param($s) $s.events[0] -ceq $noHitEvents[0] }
        Assert-Events $s $noHitEvents; Assert-BodyCaret $s 6 6
        if (!$s.modified -or !$s.can_undo -or $s.can_redo) { throw 'Replacing the body with no hit lost the dirty history state.' }
        Assert-FindRematch $s 'no hit' $shiftedRanges $true $unaffectedHits

        # Copy through the dialog into the fixture's clipboard. Typing ASS braces in
        # the body would create their own smart-pair edits. Paste the tagged line whole.
        Text 'replace' $recoveredContext
        Key 'replace' 'Ctrl+A'; Key 'replace' 'Ctrl+C'
        $null = Wait-State { param($s) $s.clipboard -ceq $recoveredContext }
        Click 'body'; Key 'body' 'Ctrl+A'
        $s = Wait-State { param($s) ($s.caret -join ',') -ceq '6,0,6' }
        Assert-BodyCaret $s 0 6
        $beforePaste = $s.revision
        Key 'body' 'Ctrl+V'
        $s = Wait-State { param($s) $s.revision -gt $beforePaste }
        Assert-Events $s $recoveredEvents; Assert-BodyCaret $s 36 36
        if ($s.revision -ne $beforePaste+1 -or !$s.can_undo -or $s.can_redo -or !$s.modified) {
            throw 'Pasting the tagged body did not make one edit from the no-hit state.'
        }
        Assert-FindRematch $s $recoveredContext $originalRanges $false $unaffectedHits

        $undoSteps = @(
            @{events=$noHitEvents; caret=6; context='no hit'; ranges=$originalRanges; orphan=$true; dirty=$true},
            @{events=$shiftedEvents; caret=33; context=$shiftedContext; ranges=$shiftedRanges; orphan=$false; dirty=$true},
            @{events=$events; caret=0; context=$context0; ranges=$originalRanges; orphan=$false; dirty=$false}
        )
        foreach ($step in $undoSteps) {
            $beforeUndo = $s.revision
            Click 'undo'; $s = Wait-State { param($s) $s.revision -gt $beforeUndo }
            if ($s.events[0] -cne $step.events[0]) { throw "Body-edit Undo expected '$($step.events[0])', got '$($s.events[0])'." }
            Assert-Events $s $step.events; Assert-BodyCaret $s 0 $step.caret
            if ($s.revision -ne $beforeUndo+1 -or $s.can_undo -ne $step.dirty -or !$s.can_redo -or $s.modified -ne $step.dirty) {
                throw 'Body-edit Undo did not restore the expected history and saved checkpoint.'
            }
            Assert-FindRematch $s $step.context $step.ranges $step.orphan $unaffectedHits
        }
        Click 'pureInfo'; $s=Wait-State { param($s) $s.can_undo -and !$s.report_stale }
        if($s.report_hits[0].context -cne $context0) { throw 'Pure script-info commit invalidated the report Context.' }
        Click 'undo'; $s=Wait-State { param($s) !$s.can_undo -and !$s.report_stale }
        Click 'delete'; $s=Wait-State { param($s) $s.report_stale -and $s.events.Count -eq 7 }
        Click 'undo'; $s=Wait-State { param($s) !$s.can_undo -and !$s.report_stale -and $s.events.Count -eq 8 }; Assert-Events $s $events
        if($CaptureDialogs) { $beforeCapture=$s.captureDone; Click 'armResultsCapture'; Key 'resultsList' 'F10'; $null=Wait-State { param($s) $s.captureDone -eq $beforeCapture+1 } }
        Click 'resultsClose'; $null=Wait-State { param($s) !$s.report_open -and $s.open }
        $result.assertions += 'Independent resizable Search Results table exposes literal Context/Match/byte ranges; native multiselect copy preserves duplicate field lines; native double-click navigates from a different active row to exact UTF-16 match; targeted body rematch shifts, greys and recovers only original hits; three distinct typing and paste Undo steps restore complete events, native and document carets, live hit ranges and orphan counts, and the saved checkpoint; close leaves query modeless'

        $large=('alpha '*40).TrimEnd()
        Text 'body' $large
        Query 'alpha' ''
        Click 'findAll'; $s=Wait-State { param($s) $s.report_open -and $s.fields.report_count -eq 45 }
        Click 'resultsList'; Key 'resultsList' 'End'; $s=Wait-State { param($s) ($s.report_selected -join ',') -ceq '44' -and $null -ne $s.targets.resultRow_44 }
        Key 'resultsList' 'Home'; $s=Wait-State { param($s) ($s.report_selected -join ',') -ceq '0' -and $null -ne $s.targets.resultRow_0 }
        Click 'resultsCopy'; $s=Wait-State { param($s) $s.clipboard -ceq $large }
        Click 'resultsClose'; $null=Wait-State { param($s) !$s.report_open }
        Click 'undo'; $s=Wait-State { param($s) !$s.can_undo }; Assert-Events $s $events
        $result.assertions += 'Native header drag resizes one column; pure script-info preserves report; structural deletion makes it stale and Undo reconciles; 45-hit virtual report scrolls End/Home and copies the live first field without losing document history'
        Query '(Alpha|ALPHA)' '$1!' 'textField' $true $true
        Click 'replaceAll'; $s=Wait-State { param($s) $s.report_open -and $s.report_applied -and $s.fields.report_count -eq 3 }
        if($s.report_hits[0].replacement -cne 'Alpha! | ALPHA!' -or $s.report_hits[0].context -cne $context0 -or $s.report_hits[0].replaced_line -cne $context0.Replace('Alpha','Alpha!').Replace('ALPHA','ALPHA!') -or ($s.report_hits[0].jump -join ',') -cne '5,11') { throw 'Replace report did not freeze original Context plus complete replaced line and post-edit jump range.' }
        $after=@($events);$after[0]=$events[0].Replace('Alpha','Alpha!').Replace('ALPHA','ALPHA!');$after[2]=$events[2].Replace('Alpha','Alpha!').Replace('ALPHA','ALPHA!');$after[3]=$events[3].Replace('Alpha','Alpha!')
        Assert-Events $s $after
        if($CaptureDialogs) { $beforeCapture=$s.captureDone; Click 'armResultsCapture'; Key 'resultsList' 'F10'; $null=Wait-State { param($s) $s.captureDone -eq $beforeCapture+1 } }
        Click 'resultRow_0'; Key 'resultsList' 'Enter'; $s=Wait-State { param($s) $s.active -eq 0 -and ($s.caret -join ',') -ceq '9,3,9' }
        Text 'body' 'manual edit'; $s=Wait-State { param($s) $s.report_hits[0].grey -and !$s.report_hits[1].grey -and !$s.report_stale }
        if($s.report_hits[0].context -cne 'manual edit' -or $s.report_hits[0].replaced_line -cne $context0.Replace('Alpha','Alpha!').Replace('ALPHA','ALPHA!') -or !$s.report_applied -or $s.report_status -cne '5 matches were replaced.  (one row re-edited)') { throw 'Replace report recomputed substitution or lost historical before/after state after a live edit.' }
        Click 'undo'; $s=Wait-State { param($s) $s.report_stale }; Assert-Events $s $after
        Click 'undo'; $s=Wait-State { param($s) !$s.can_undo -and !$s.report_stale -and !$s.report_applied }; Assert-Events $s $events
        if(($s.report_hits[0].jump -join ',') -cne '5,10' -or $s.report_hits[0].grey) { throw 'Replace Undo did not restore frozen original jump range.' }
        Click 'redo'; $s=Wait-State { param($s) $s.report_stale }; Assert-Events $s $after
        Click 'undo'; $s=Wait-State { param($s) !$s.can_undo -and !$s.report_stale }; Assert-Events $s $events
        Click 'resultsClose'; $null=Wait-State { param($s) !$s.report_open }
        $result.assertions += 'Grouped replacement columns preserve complete before/after data and first post-replacement jump; re-edit only greys one affected subtitle line, partial Undo remains stale, original Undo reconciles, Redo deliberately becomes stale as wx'
        Click 'row6'; $null=Wait-State { param($s) $s.active -eq 6 }
        Text 'actor' ''; Key 'actor' 'Enter'
        $emptyActorEvents=@($events); $emptyActorEvents[6]=$events[6].Replace(',Default,alice,',',Default,,')
        $s=Wait-State { param($s) $s.events[6] -ceq $emptyActorEvents[6] -and $s.can_undo }
        Assert-Events $s $emptyActorEvents
        Query '^$' '' 'actorField' $true $true
        Click 'findAll'; $s=Wait-State { param($s) $s.report_open -and !$s.report_stale -and $s.fields.report_count -eq 1 }
        if($s.report_hits[0].row -ne 6 -or $s.report_hits[0].context -cne '' -or ($s.report_hits[0].range -join ',') -cne '0,0') { throw 'Empty-field zero-width report did not retain a valid empty Context and zero marker range.' }
        Click 'resultsClose'; $null=Wait-State { param($s) !$s.report_open }
        Click 'undo'; $s=Wait-State { param($s) !$s.can_undo }; Assert-Events $s $events
        $result.assertions += 'A real owner actor edit creates an empty non-text field; regex zero-width report displays empty Context without becoming stale and Undo restores complete original metadata'
        Click 'runtimeInput'; $s=Wait-State { param($s) $s.events.Count -eq 2 -and !$s.can_undo -and !$s.modified }
        $runtimeEvents=@($runtimeFixture -split '\r?\n' | Where-Object { $_ -match '^Dialogue:' })
        Assert-Events $s $runtimeEvents
        Query 'fx-a' '' 'effectField' $false $true
        Click 'findAll'; $s=Wait-State { param($s) $s.report_open -and $s.fields.report_count -eq 1 -and !$s.report_stale }
        if($s.report_hits[0].context -cne 'fx-a') { throw 'Runtime-error predecessor report did not capture first eligible field.' }
        Click 'row1'; $null=Wait-State { param($s) $s.active -eq 1 }
        Query 'fx-a|(?:a|aa)+$' 'safe' 'effectField' $true $true
        $s=Find-Expected 0 '0,0,0'; Assert-Events $s $runtimeEvents
        if($s.message -or $s.modified -or $s.can_undo -or $s.effect -cne 'fx-a') { throw 'FindNext scanned the later pathological field after its first eligible literal hit.' }
        $result.assertions += 'Native nontext FindNext wraps to its first literal hit and short-circuits before the later pathological field; it does not turn Next into whole-document All enumeration'
        $beforeRuntime=Wait-State { param($s) !$s.message -and !$s.can_undo -and !$s.modified }
        Click 'replaceNext'
        $s=Wait-State { param($s) $s.message -and $s.message_request_active }
        $runtimeReplaced=@($runtimeEvents);$runtimeReplaced[0]=$runtimeEvents[0].Replace(',fx-a,first',',safe,first')
        Assert-Events $s $runtimeReplaced
        if(!$s.modified -or !$s.can_undo -or $s.revision -ne $beforeRuntime.revision+1 -or $s.effect -cne 'safe' -or
            !$s.report_hits[0].grey -or $s.report_hits[0].context -cne 'safe' -or $s.report_stale -or
            $s.message_title -cne 'Find and Replace' -or $s.message_icon -ne 1 -or
            $s.message_text -notmatch '(?i)complexity|recursion|stack space') {
            throw 'Real later-row regex runtime failure did not preserve exactly one fully published replacement transaction, owner field and exact-scope report update.'
        }
        Click 'message_ok'; $s=Wait-State { param($s) !$s.message -and $s.message_returned -eq $beforeRuntime.message_returned+1 }
        if($s.message_ok_clicked -ne $beforeRuntime.message_ok_clicked+1 -or $s.message_last_result -ne 0) { throw 'Runtime regex notification did not complete through actual SDK OK.' }
        Click 'undo'; $s=Wait-State { param($s) !$s.modified -and !$s.can_undo -and $s.can_redo -and !$s.report_hits[0].grey }
        Assert-Events $s $runtimeEvents
        if($s.report_hits[0].context -cne 'fx-a') { throw 'Runtime-failure Undo did not restore original report field.' }
        Click 'redo'; $s=Wait-State { param($s) $s.modified -and $s.can_undo -and !$s.can_redo -and $s.report_hits[0].grey }
        Assert-Events $s $runtimeReplaced
        Click 'undo'; $s=Wait-State { param($s) !$s.modified -and !$s.can_undo };Assert-Events $s $runtimeEvents
        $beforeAllFailure=$s
        Click 'replaceAll'; $s=Wait-State { param($s) $s.message -and $s.message_request_active }
        Assert-Events $s $runtimeEvents
        if($s.revision -ne $beforeAllFailure.revision -or $s.modified -or $s.can_undo -or !$s.can_redo -or
            $s.message_title -cne 'Find and Replace' -or $s.message_icon -ne 1 -or
            $s.message_text -notmatch '(?i)complexity|recursion|stack space') {
            throw 'Late real regex failure during ReplaceAll published a partial document/history transaction or did not raise the runtime diagnostic.'
        }
        Click 'message_ok'; $s=Wait-State { param($s) !$s.message -and $s.message_returned -eq $beforeAllFailure.message_returned+1 }
        if($s.message_ok_clicked -ne $beforeAllFailure.message_ok_clicked+1 -or $s.message_last_result -ne 0) {
            throw 'ReplaceAll runtime diagnostic did not finish through actual SDK OK.'
        }
        Assert-Events $s $runtimeEvents
        $result.assertions += 'ReplaceAll prepares an earlier literal replacement then encounters a real later-row regex runtime failure: complete events, revision, dirty state and existing Redo remain unchanged'
        Click 'resultsClose'; $null=Wait-State { param($s) !$s.report_open }
        Click 'reloadInput'; $s=Wait-State { param($s) $s.events.Count -eq 8 -and !$s.can_undo -and !$s.modified };Assert-Events $s $events
        Query 'Alpha' '' 'textField' $false $true
        $s=Find-Expected 0 '8,3,8';Assert-Events $s $events
        $result.assertions += 'Legal ambiguous regex first replaces an eligible Effect, then fails on a later real 2048-character field: exactly one revision/history/CommitDetails publication survives with refreshed owner/report; actual SDK error/OK and Undo/Redo preserve complete independent ASS literals'
        Query '(' 'bad' 'textField' $true
        $before = Wait-State { param($s) $s.open -and !$s.message }
        Click 'replaceAll'
        $s = Wait-State { param($s) $s.message -and $s.message_request_active }
        Assert-Events $s $events
        if ($s.revision -ne $before.revision -or $s.message_created -ne $before.message_created+1 -or $s.message_returned -ne $before.message_returned -or $s.message_title -cne 'Find and Replace' -or $s.message_icon -ne 1 -or !$s.message_text.StartsWith('Unmatched marking parenthesis ( or \(.', [StringComparison]::Ordinal)) { throw 'Invalid regex did not yield one real SDK error request before any mutation.' }
        if ($CaptureDialogs) { Key 'message_ok' 'F10' }
        Click 'message_ok'; $s = Wait-State { param($s) !$s.message -and $s.message_returned -eq $before.message_returned+1 }
        if ($s.message_ok_clicked -ne $before.message_ok_clicked+1 -or $s.message_last_result -ne 0) { throw 'Actual SDK OK decision did not complete exactly once.' }
        $result.assertions += 'Invalid regex reaches stock error title/text/icon and actual hosted OK completes request once'
    }
    Query 'cancelled' 'draft' 'effectField' $false $true $true $true $true
    if ($CaptureDialogs) { $beforeCapture=$s.captureDone; Key 'find' 'F10'; $null = Wait-State { param($s) $s.captureDone -eq $beforeCapture+1 } }
    $before = Wait-State { param($s) $s.open -and !$s.message }
    Key 'find' 'Esc'; $s = Wait-State { param($s) !$s.open }
    Assert-Events $s $events
    if ($s.options.Field -ne 3 -or $s.options.Affect -ne 1 -or !$s.options.'Match Case' -or !$s.options.'Skip Comments' -or !$s.options.'Skip Tags' -or $s.options.RegExp) { throw 'Escape did not persist all non-text search settings.' }
    Click 'openReplace'; $s = Wait-State { param($s) $s.open -and $s.fields.effectField -and $s.fields.selectedRows }
    $id = Window-Id $true $s.targets.find.bounds $s.targets.find.window_title
    $null = Request 'IO' $id '!Exit'; $s = Wait-State { param($s) !$s.open }; Assert-Events $s $events
    Click 'finish'; $exit = $session.WaitForExit(5000)
    if ($exit -ne 0 -or (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Fixture did not exit normally.' }
    $finalEvents = @(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object { $_ -match '^(Dialogue|Comment):' })
    if (($finalEvents -join "`n") -cne ($events -join "`n")) { throw 'Saved complete ASS events differ from the independent original corpus oracle.' }
    $config=(Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json
    if ($config.Tool.'Search Replace'.Field -ne 3 -or $config.Tool.'Search Replace'.Affect -ne 1) { throw 'Runtime shutdown did not persist the final field/scope.' }
    $result.assertions += 'Escape/native close persist options; normal native shutdown saves complete ASS events identical to the independent original corpus oracle'
    $result.status='passed'; $result.normal_exit=$true
} catch { $result.error=$_.Exception.ToString(); throw }
finally {
    $result.elapsed_ms=$watch.Elapsed.TotalMilliseconds
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose()
    if ($session) { $session.Dispose() }
}
