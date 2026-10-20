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
$result = [ordered]@{ status = 'failed'; transport = $Transport; scenario = $Scenario; assertions = @(); cases = @(); active_case = ''; normal_exit = $false }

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
function Start-Case([string] $Name) { $result.active_case = $Name }
function Complete-Case($State) {
    $name = $result.active_case
    $file = "case-$name.json"
    $State | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath $file) -Encoding utf8NoBOM
    $result.cases += [ordered]@{ name = $name; status = 'passed'; request_sequence = $script:requestNumber; state_file = $file }
    $result.active_case = ''
}
function Name-Finding([string] $Kind, [int] $Entry, [int] $Override, [string] $Style, [bool] $Comment,
        [string] $Current, [string] $Recommended, [bool] $Safe, [string] $Reason) {
    [pscustomobject][ordered]@{ kind = $Kind; entry_index = $Entry; override_index = $Override; style = $Style;
        comment = $Comment; current_name = $Current; recommended_name = $Recommended; safe = $Safe; reason = $Reason }
}
function Variant-Finding([string] $Kind, [int] $Entry, [int] $Override, [string] $Style, [bool] $Comment,
        [bool] $Transform, [string] $Family, [bool] $Safe, [string] $Reason) {
    [pscustomobject][ordered]@{ kind = $Kind; entry_index = $Entry; override_index = $Override; style = $Style;
        comment = $Comment; in_transform = $Transform; family = $Family; safe = $Safe; reason = $Reason }
}
function Assert-FindingSet($Actual, $Expected, [int[]] $SelectedIndices, [string] $Category) {
    if (@($Actual).Count -ne @($Expected).Count) { throw "$Category finding count differs from the independent source-identity oracle." }
    for ($index = 0; $index -lt @($Expected).Count; $index++) {
        foreach ($property in $Expected[$index].PSObject.Properties) {
            if (!$Actual[$index].PSObject.Properties[$property.Name] -or $Actual[$index].($property.Name) -cne $property.Value) {
                throw "$Category finding $index property $($property.Name): expected '$($property.Value)', observed '$($Actual[$index].($property.Name))'."
            }
        }
        if (!$Actual[$index].PSObject.Properties['selected'] -or $Actual[$index].selected -ne ($index -in $SelectedIndices)) {
            throw "$Category finding $index selected state differs; an unsafe finding must never become selected."
        }
    }
}
function Assert-Audit($State, $Names, $Variants, [int[]] $SelectedNames, [int[]] $SelectedVariants) {
    if ($State.controls.localized.selected -eq $State.controls.english.selected -or
        $State.name_target -cne $(if ($State.controls.localized.selected) { 'localized' } else { 'english' }) -or
        $State.allow_explicit -ne $State.controls.allowExplicit.selected) { throw 'Shared plan options disagree with the native interaction controls.' }
    Assert-FindingSet $State.name_findings $Names $SelectedNames 'Name'
    Assert-FindingSet $State.variant_findings $Variants $SelectedVariants 'Variant'
    if ($State.selected_names -ne @($SelectedNames).Count -or $State.selected_variants -ne @($SelectedVariants).Count) {
        throw 'Summary selection counts disagree with the expected individual selections.'
    }
    $visible = @()
    if ($State.filter -ne 2) {
        for ($index = 0; $index -lt @($Names).Count; $index++) {
            $visible += [pscustomobject]@{ finding = $Names[$index]; selected = ($index -in $SelectedNames); category = 'Family name' }
        }
    }
    if ($State.filter -ne 1) {
        for ($index = 0; $index -lt @($Variants).Count; $index++) {
            $visible += [pscustomobject]@{ finding = $Variants[$index]; selected = ($index -in $SelectedVariants); category = 'Variant' }
        }
    }
    if (@($State.checklist).Count -ne $visible.Count -or @($State.findings).Count -ne $visible.Count) { throw 'Native checklist lost or duplicated findings.' }
    for ($index = 0; $index -lt $visible.Count; $index++) {
        $expected = $visible[$index]
        $row = $State.checklist[$index]
        $family = $(if ($expected.category -ceq 'Family name') { $expected.finding.current_name } else { $expected.finding.family })
        if ($row.checked -ne $expected.selected -or !$row.text.StartsWith("[$($expected.category)] ", [StringComparison]::Ordinal) -or
            !$row.text.Contains($family, [StringComparison]::Ordinal) -or $row.text -cne $State.findings[$index]) {
            throw "Native checklist row $index text/checked state differs from its expected finding."
        }
    }
    if ($State.controls.apply.enabled -ne (@($SelectedNames).Count + @($SelectedVariants).Count -gt 0)) { throw 'Apply availability differs from the exact safe selection.' }
    if (($State.summary_control_text -replace "`r`n", "`n") -cne $State.summary) { throw 'Native summary text disagrees with the audit presentation model.' }
}
function Finding-Source($Finding) {
    if ($Finding.kind -ceq 'style') { return 'Style "' + $Finding.style + '"' }
    $prefix = $(if ($Finding.comment) { 'Comment line ' } else { 'Dialogue line ' })
    return $prefix + ($Finding.entry_index + 1) + ', \fn #' + ($Finding.override_index + 1) + ' (style "' + $Finding.style + '")'
}
function Finding-Reason($Finding, [string] $Category) {
    switch -CaseSensitive ($Finding.reason) {
        'font_state_preservation_unproven' { return 'Font selection cannot be proven unchanged for all affected text; report only, not applied automatically.' }
        'noncanonical_family_name_case' { return 'The family name uses noncanonical letter case.' }
        'unrecognized_family_name' {
            if ($Category -ceq 'Family name') { return 'The name is not a confirmed Win32 family name for an installed font.' }
            return 'The font name does not resolve to an installed family.'
        }
        'noncanonical_variant' { return 'The selected backend result cannot be represented safely as an RBIZ fix.' }
        'implicit_bold_fallback' { return "The Normal request resolves to the family's native Bold face." }
        'explicit_variant_override_preserved' { return 'An explicit \b or \i override is preserved unless replacement is enabled.' }
        'numeric_weight_report_only' { return 'An exact numeric \b weight cannot be verified from the RBIZ family profile.' }
        'transform_variant_report_only' { return 'Font state originating in a transform is report-only.' }
        default { throw "No independent expected Reason text for rule '$($Finding.reason)'." }
    }
}
function Assert-VisibleDetails($Names, $Variants, [string] $Phase = 'default') {
    $state = Wait-State { param($s) $s.open -and $s.geometry_ready }
    $expected = @()
    if ($state.filter -ne 2) { $expected += @($Names) }
    if ($state.filter -ne 1) { $expected += @($Variants) }
    Click 'findings'
    Key 'findings' 'Home'
    $observed = @()
    for ($index = 0; $index -lt $expected.Count; $index++) {
        if ($index) { Key 'findings' 'Down' }
        $state = Wait-State { param($s) $s.finding_selected_index -eq $index }
        $finding = $expected[$index]
        $status = $(if ($finding.safe) { 'Safe to apply' } else { 'Review only' })
        $category = $(if ($finding.PSObject.Properties['current_name']) { 'Family name' } else { 'Variant' })
        $source = Finding-Source $finding
        $reason = Finding-Reason $finding $category
        $details = $state.details_control_text -replace "`r`n", "`n"
        if ($details -cne $state.details -or $details -cnotmatch "(?m)^Status: $([regex]::Escape($status))$" -or
            $details -cnotmatch "(?m)^Rule: $([regex]::Escape($finding.reason))$" -or
            $details -cnotmatch "(?m)^Reason: $([regex]::Escape($reason))$" -or
            $details -cnotmatch "(?m)^Category: $([regex]::Escape($category))$" -or
            $details -cnotmatch "(?m)^Source: $([regex]::Escape($source))$") { throw "Native details row $index lost its source identity, safe status or reason." }
        if ($finding.PSObject.Properties['current_name']) {
            $recommended = $(if ($finding.recommended_name.Length) { $finding.recommended_name } else { 'Not available' })
            if ($details -cnotmatch "(?m)^Current name: $([regex]::Escape($finding.current_name))$" -or
                $details -cnotmatch "(?m)^Recommended name: $([regex]::Escape($recommended))$") { throw "Native details row $index shows the wrong name identity." }
        } elseif ($details -cnotmatch "(?m)^Family: $([regex]::Escape($finding.family))$") { throw "Native details row $index shows the wrong variant family." }
        $observed += [ordered]@{ row = $index; details = $details }
    }
    $observed | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $outputPath ("details-" + $result.active_case + "-$Phase.json")) -Encoding utf8NoBOM
    return $state
}
$initialNames = @(
    (Name-Finding 'style' 0 0 'Default' $false 'arial' 'Arial' $false 'font_state_preservation_unproven')
    (Name-Finding 'style' 1 0 'Vertical' $false '@courier new' '@Courier New' $false 'font_state_preservation_unproven')
    (Name-Finding 'style' 2 0 'Missing' $false 'Aegisub Missing Native Audit Font' '' $false 'unrecognized_family_name')
    (Name-Finding 'override' 0 0 'Default' $false 'courier new' 'Courier New' $true 'noncanonical_family_name_case')
    (Name-Finding 'override' 1 0 'Vertical' $false '@arial' '@Arial' $false 'font_state_preservation_unproven')
    (Name-Finding 'override' 1 2 'Vertical' $false 'Aegisub Missing Native Audit Font' '' $false 'unrecognized_family_name')
    (Name-Finding 'override' 2 0 'Missing' $false 'arial' 'Arial' $true 'noncanonical_family_name_case')
    (Name-Finding 'override' 3 0 'Default' $true 'courier new' 'Courier New' $true 'noncanonical_family_name_case')
    (Name-Finding 'override' 4 0 'Default' $false 'arial' 'Arial' $false 'font_state_preservation_unproven')
    (Name-Finding 'override' 4 1 'Default' $false 'courier new' 'Courier New' $false 'font_state_preservation_unproven')
)
$remainingNames = @($initialNames[0], $initialNames[1], $initialNames[2], $initialNames[4], $initialNames[5], $initialNames[8], $initialNames[9])
$initialVariants = @(
    (Variant-Finding 'style' 1 0 'Vertical' $false $false '@courier new' $false 'noncanonical_variant')
    (Variant-Finding 'style' 2 0 'Missing' $false $false 'Aegisub Missing Native Audit Font' $false 'unrecognized_family_name')
    (Variant-Finding 'style' 3 0 'BoldOnly' $false $false 'Aegisub GDI Variant Fixture' $false 'font_state_preservation_unproven')
    (Variant-Finding 'override' 1 0 'Vertical' $false $false '@arial' $false 'noncanonical_variant')
    (Variant-Finding 'override' 1 2 'Vertical' $false $false 'Aegisub Missing Native Audit Font' $false 'unrecognized_family_name')
    (Variant-Finding 'override' 6 0 'Default' $false $false 'Aegisub GDI Variant Fixture' $true 'implicit_bold_fallback')
    (Variant-Finding 'override' 7 0 'Default' $false $false 'Aegisub GDI Variant Fixture' $false 'explicit_variant_override_preserved')
    (Variant-Finding 'override' 8 0 'Default' $false $false 'Aegisub GDI Variant Fixture' $false 'numeric_weight_report_only')
    (Variant-Finding 'override' 9 0 'Default' $false $true 'Aegisub GDI Variant Fixture' $false 'transform_variant_report_only')
)
$explicitVariants = @($initialVariants[0..5]) + @(
    (Variant-Finding 'override' 7 0 'Default' $false $false 'Aegisub GDI Variant Fixture' $true 'implicit_bold_fallback')
) + @($initialVariants[7..8])
$remainingVariants = @($initialVariants[0..4]) + @($initialVariants[7..8])
$literalBefore = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/font_audit.ass.in' | Where-Object { $_ -match '^(Style|Dialogue|Comment):' })
$literalStale = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/font_audit_stale_before_expected.txt')
$literalNames = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/font_audit_stale_names_expected.txt')
$literalVariants = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/font_audit_stale_variants_expected.txt')
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $s = Wait-State { param($s) !$s.open -and $s.geometry_ready } 20
    $initialRevision = $s.revision
    Assert-Entries $s $literalBefore
    Start-Case 'Names_initial_shared_safe_plan'
    Click 'openNames'
    $s = Wait-State { param($s) $s.open -and $s.geometry_ready -and $s.filter -eq 1 } 20
    if ($s.owner_enabled -or !$s.controls.english.selected -or $s.controls.allowExplicit.enabled -or $s.name_target -cne 'english') { throw 'Names entry did not open the expected modal English-name view.' }
    Assert-Audit $s $initialNames $initialVariants @(3,6,7) @()
    if ($s.summary -cne "Scanned names: 15    Safe changes: 3    Issues: 7`nSelected fixes: 3") { throw 'Initial summary did not describe the per-finding safe plan.' }
    $s = Assert-VisibleDetails $initialNames $initialVariants
    Assert-Entries $s $literalBefore
    Capture-Audit
    Complete-Case $s

    Start-Case 'Names_checklist_rejects_unsafe_and_selects_safe'
    Click 'clear'
    $s = Wait-State { param($s) $s.selected_names -eq 0 -and !$s.controls.apply.enabled }
    Assert-Audit $s $initialNames $initialVariants @() @()
    Click 'findings'
    Key 'findings' 'Home'
    $s = Wait-State { param($s) $s.finding_selected_index -eq 0 }
    $checkEvents = $s.audit_check_events
    Key 'findings' 'Space'
    $s = Wait-State { param($s) $s.audit_check_events -gt $checkEvents -and $s.finding_selected_index -eq 0 -and !$s.checklist[0].checked }
    Assert-Audit $s $initialNames $initialVariants @() @()
    foreach ($step in 1..3) { Key 'findings' 'Down' }
    $null = Wait-State { param($s) $s.finding_selected_index -eq 3 }
    Key 'findings' 'Space'
    $s = Wait-State { param($s) $s.selected_names -eq 1 -and $s.controls.apply.enabled }
    Assert-Audit $s $initialNames $initialVariants @(3) @()
    Click 'clear'
    Click 'selectSafe'
    $s = Wait-State { param($s) $s.selected_names -eq 3 }
    Assert-Audit $s $initialNames $initialVariants @(3,6,7) @()
    Complete-Case $s

    Start-Case 'Names_language_rebuild_preserves_safe_contract'
    Click 'localized'
    $s = Wait-State { param($s) $s.controls.localized.selected -and $s.name_target -ceq 'localized' }
    Assert-Audit $s $initialNames $initialVariants @(3,6,7) @()
    $s = Assert-VisibleDetails $initialNames $initialVariants
    Assert-Entries $s $literalBefore
    Click 'english'
    $s = Wait-State { param($s) $s.controls.english.selected -and $s.name_target -ceq 'english' }
    Assert-Audit $s $initialNames $initialVariants @(3,6,7) @()
    if ($s.revision -ne $initialRevision -or $s.modified -or $s.can_undo) { throw 'Language rebuild mutated document or history.' }
    Complete-Case $s

    Start-Case 'Names_cancel_preserves_document'
    Key 'findings' 'Esc'
    $s = Wait-State { param($s) !$s.open -and !$s.pending -and $s.owner_enabled }
    Assert-Entries $s $literalBefore
    if ($s.revision -ne $initialRevision -or $s.modified -or $s.can_undo) { throw 'Cancel mutated document or history.' }
    Complete-Case $s

    Start-Case 'All_rebuild_preserves_other_selection'
    Click 'openAll'
    $s = Wait-State { param($s) $s.open -and $s.geometry_ready -and $s.filter -eq 0 }
    Assert-Audit $s $initialNames $initialVariants @(3,6,7) @(5)
    Click 'clear'
    $s = Wait-State { param($s) !$s.controls.apply.enabled }
    Assert-Audit $s $initialNames $initialVariants @() @()
    Click 'allowExplicit'
    $s = Wait-State { param($s) $s.allow_explicit -and $s.controls.allowExplicit.selected }
    Assert-Audit $s $initialNames $explicitVariants @() @(5,6)
    Click 'localized'
    $s = Wait-State { param($s) $s.name_target -ceq 'localized' }
    Assert-Audit $s $initialNames $explicitVariants @(3,6,7) @(5,6)
    Click 'clear'
    $s = Wait-State { param($s) !$s.controls.apply.enabled }
    Click 'english'
    $s = Wait-State { param($s) $s.name_target -ceq 'english' }
    Assert-Audit $s $initialNames $explicitVariants @(3,6,7) @()
    Click 'allowExplicit'
    $s = Wait-State { param($s) !$s.allow_explicit -and !$s.controls.allowExplicit.selected }
    Assert-Audit $s $initialNames $initialVariants @(3,6,7) @(5)
    Assert-Entries $s $literalBefore
    if ($s.revision -ne $initialRevision -or $s.modified -or $s.can_undo) { throw 'All-view rebuild changed the document rather than only the relevant selection domain.' }
    Click 'cancel'
    $s = Wait-State { param($s) !$s.open -and !$s.pending -and $s.owner_enabled }
    Complete-Case $s

    Start-Case 'Names_stale_apply_rejects_and_rebuilds'
    Click 'openNames'
    $s = Wait-State { param($s) $s.open -and $s.filter -eq 1 -and $s.generation -eq 3 }
    Assert-Audit $s $initialNames $initialVariants @(3,6,7) @()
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
    $s = Wait-State { param($s) !$s.message -and $s.message_returned -eq 1 -and $s.message_ok_clicked -eq 1 -and $s.open -and $s.selected_names -eq 3 }
    Assert-Audit $s $initialNames $initialVariants @(3,6,7) @()
    Assert-Entries $s $literalStale
    Capture-Audit
    Complete-Case $s

    Start-Case 'Names_apply_undo_redo_exact_document'
    Click 'apply'
    $s = Wait-State { param($s) !$s.open -and !$s.pending -and $s.revision -eq ($externalRevision + 1) }
    Assert-Entries $s $literalNames
    if (($s.selected -join ',') -cne '0,2,4' -or $s.active -ne 4) { throw 'Apply lost row selection authority.' }
    Click 'undo'
    $s = Wait-State { param($s) $s.can_redo -and $s.entries[4] -cmatch '\\fncourier new\\b1' }
    Assert-Entries $s $literalStale
    Click 'undo'
    $s = Wait-State { param($s) !$s.can_undo -and $s.can_redo -and !$s.modified }
    Assert-Entries $s $literalBefore
    Click 'redo'
    $s = Wait-State { param($s) $s.can_undo -and $s.entries[8] -cmatch ',External changed actor,' }
    Assert-Entries $s $literalStale
    Click 'redo'
    $s = Wait-State { param($s) !$s.can_redo -and $s.entries[4] -cmatch '\\fnCourier New\\b1' }
    Assert-Entries $s $literalNames
    Complete-Case $s
    $result.assertions += 'Names native checklist/targets/cancel; F9 external mutation; genuine SDK stale error window capture and OK dismissal; refreshed-plan second Apply succeeds atomically; independent literal two-level Undo/Redo preserves external edit authority'

    Start-Case 'File_menu_all_cancel_preserves_document'
    Click 'fileMenu'
    $s = Wait-State { param($s) $s.menu_open -and $s.targets.fileAudit }
    Click 'fileAudit'
    $s = Wait-State { param($s) $s.open -and $s.filter -eq 0 -and $s.geometry_ready }
    if (!$s.controls.allowExplicit.enabled -or $s.owner_enabled) { throw 'Actual File audit menu did not open the modal shared All view.' }
    Assert-Audit $s $remainingNames $initialVariants @() @(5)
    Capture-Audit
    Click 'clear'
    $null = Wait-State { param($s) $s.selected_names -eq 0 -and $s.selected_variants -eq 0 -and !$s.controls.apply.enabled }
    Click 'cancel'
    $s = Wait-State { param($s) !$s.open -and !$s.pending -and $s.owner_enabled }
    Assert-Entries $s $literalNames
    Complete-Case $s
    $result.assertions += 'Actual production File menu and audit popup leaf native clicks route to shared All dialog and cancellation preserves full document'

    Start-Case 'Variants_permission_rebuild_shared_safe_plan'
    Click 'openVariants'
    $s = Wait-State { param($s) $s.open -and $s.filter -eq 2 -and $s.geometry_ready }
    Assert-Audit $s $remainingNames $initialVariants @() @(5)
    $s = Assert-VisibleDetails $remainingNames $initialVariants
    Click 'clear'
    $s = Wait-State { param($s) !$s.controls.apply.enabled }
    Assert-Audit $s $remainingNames $initialVariants @() @()
    Click 'findings'
    Key 'findings' 'Home'
    foreach ($step in 1..2) { Key 'findings' 'Down' }
    $s = Wait-State { param($s) $s.finding_selected_index -eq 2 }
    $checkEvents = $s.audit_check_events
    Key 'findings' 'Space'
    $s = Wait-State { param($s) $s.audit_check_events -gt $checkEvents -and $s.finding_selected_index -eq 2 -and !$s.checklist[2].checked }
    Assert-Audit $s $remainingNames $initialVariants @() @()
    Click 'selectSafe'
    $s = Wait-State { param($s) $s.selected_variants -eq 1 }
    Assert-Audit $s $remainingNames $initialVariants @() @(5)
    Click 'allowExplicit'
    $s = Wait-State { param($s) $s.controls.allowExplicit.selected -and $s.allow_explicit -and $s.selected_variants -eq 2 }
    Assert-Audit $s $remainingNames $explicitVariants @() @(5,6)
    $s = Assert-VisibleDetails $remainingNames $explicitVariants 'explicit-allowed'
    Capture-Audit
    Complete-Case $s

    Start-Case 'Variants_apply_undo_redo_exact_document'
    $variantRevision = $s.revision
    Click 'apply'
    $s = Wait-State { param($s) !$s.open -and !$s.pending -and $s.revision -eq ($variantRevision + 1) }
    Assert-Entries $s $literalVariants
    Click 'undo'
    $s = Wait-State { param($s) $s.can_redo -and $s.entries[10] -cnotmatch '\{\\b1\}' }
    Assert-Entries $s $literalNames
    Click 'redo'
    $s = Wait-State { param($s) !$s.can_redo }
    Assert-Entries $s $literalVariants
    Complete-Case $s
    $result.assertions += 'Real FR_PRIVATE Bold-only TTF through production observed GDI resolver; complete per-source safe/reason/selected oracle; default implicit span and permitted explicit b0 span apply while style pin, numeric weight and transform remain report-only; complete literal Undo/Redo'

    Start-Case 'Invalid_input_and_post_apply_reopen'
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
    Assert-Audit $s $remainingNames $remainingVariants @() @()
    Capture-Audit
    Click 'cancel'
    $s = Wait-State { param($s) !$s.open -and !$s.pending }
    Assert-Entries $s $literalVariants
    Complete-Case $s
    $result.assertions += 'Invalid native owner timing gates audit; corrected owner timing permits reopening; already-applied real variant pins do not reappear as safe fixes'
    Start-Case 'Save_via_editor_command_exact_document'
    if (!$s.modified) { throw 'Applied fixes unexpectedly ceased being modified before the actual save command.' }
    if (!$s.PSObject.Properties['committed_revision']) { throw 'Save observation omitted the committed content revision.' }
    $saveRevision = $s.revision
    $saveCommitted = $s.committed_revision
    $saveSelected = $s.selected -join ','
    $saveActive = $s.active
    Click 'save'
    $s = Wait-State { param($s) !$s.modified -and $s.can_undo -and !$s.open }
    Assert-Entries $s $literalVariants
    if (!$s.PSObject.Properties['committed_revision'] -or $s.revision -ne ($saveRevision + 1) -or $s.committed_revision -ne $saveCommitted -or
        ($s.selected -join ',') -cne $saveSelected -or $s.active -ne $saveActive -or $s.can_redo) {
        throw 'Save did not publish exactly one saved checkpoint while preserving committed content, selection and history.'
    }
    $saved = @(Get-Content -LiteralPath (Join-Path $outputPath 'input.ass') | Where-Object { $_ -match '^(Style|Dialogue|Comment):' })
    if (($saved -join "`n") -cne ($literalVariants -join "`n")) { throw 'Actual Editor Save did not persist the full approved ASS oracle.' }
    Complete-Case $s

    Start-Case 'Normal_exit_private_font_lifetime'
    Click 'finish'
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0 -or (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Fixture did not exit normally.' }
    Copy-Item -LiteralPath (Join-Path $outputPath 'input.ass') -Destination (Join-Path $outputPath 'final.ass')
    $saved = @(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object { $_ -match '^(Style|Dialogue|Comment):' })
    if (($saved -join "`n") -cne ($literalVariants -join "`n")) { throw 'Saved ASS differs from independent literal full-style/full-event oracle.' }
    if (@(Get-ChildItem -LiteralPath $outputPath -Filter 'audit-*.png').Count -ne 5 -or !(Test-Path -LiteralPath (Join-Path $outputPath 'message-1.bmp'))) { throw 'Five native audit captures and one actual stale error window capture are required.' }
    $fontLifetime = (Read-SharedText (Join-Path $outputPath 'private-font-lifetime.json')) | ConvertFrom-Json
    if (!$fontLifetime.registered -or !$fontLifetime.unregistered -or !$fontLifetime.process_private) { throw 'Actual private font lifetime did not complete successfully.' }
    Complete-Case $fontLifetime
    if ($result.cases.Count -ne 13) { throw 'Expected all 13 exact scenario cases to complete.' }
    $result.status = 'passed'; $result.normal_exit = $true
} catch { $result.error = $_.Exception.ToString(); throw }
finally {
    $result.elapsed_ms = $watch.Elapsed.TotalMilliseconds
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
    $client.Dispose(); if ($session) { $session.Dispose() }
}
