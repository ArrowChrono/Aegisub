#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [ValidateRange(1024, 65535)] [int] $Port = 8940,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$exe = (Resolve-Path -LiteralPath $Executable).Path
$artifacts = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
$workerSeconds = 420
$supervisorSeconds = 435
$processSeconds = 45
$plan = @(
    @{id='legacy-cancel'; profile='legacy'; phase='cancel'; palette='legacy'},
    @{id='legacy-restart'; profile='legacy'; phase='restart'; palette='legacy'},
    @{id='custom-cancel'; profile='custom'; phase='cancel'; palette='partial-rgb'},
    @{id='custom-restart'; profile='custom'; phase='restart'; palette='partial-rgb'},
    @{id='custom-apply'; profile='apply'; phase='apply'; palette='partial'},
    @{id='apply-restart'; profile='apply'; phase='restart'; palette='dark'},
    @{id='custom-ok'; profile='ok'; phase='ok'; palette='partial'},
    @{id='ok-restart'; profile='ok'; phase='restart'; palette='dark'}
)
$keys = @(
    'Colour/Subtitle/Background', 'Colour/Subtitle/Syntax/Normal', 'Colour/Subtitle/Syntax/Comment',
    'Colour/Subtitle/Syntax/Drawing Command', 'Colour/Subtitle/Syntax/Drawing X', 'Colour/Subtitle/Syntax/Drawing Y',
    'Colour/Subtitle/Syntax/Brackets', 'Colour/Subtitle/Syntax/Slashes', 'Colour/Subtitle/Syntax/Tags',
    'Colour/Subtitle/Syntax/Parameters', 'Colour/Subtitle/Syntax/Error', 'Colour/Subtitle/Syntax/Background/Error',
    'Colour/Subtitle/Syntax/Line Break', 'Colour/Subtitle/Syntax/Karaoke Template', 'Colour/Subtitle/Syntax/Karaoke Variable'
)
$legacy = @(
    @(255,255,255,0), @(0,0,0,0), @(0,0,0,0), @(0,0,0,0), @(40,130,200,0),
    @(40,130,70,0), @(20,50,255,0), @(255,0,200,0), @(90,90,90,0), @(40,90,40,0),
    @(200,0,0,0), @(255,200,200,0), @(160,160,160,0), @(128,0,192,0), @(128,0,192,0)
)
$dark = @(
    @(30,30,30,0), @(220,220,220,0), @(106,153,85,0), @(220,220,170,0), @(181,206,168,0),
    @(156,220,254,0), @(255,210,111,0), @(212,212,212,0), @(86,156,214,0), @(206,145,120,0),
    @(255,108,108,0), @(100,35,35,0), @(197,134,192,0), @(78,201,176,0), @(220,220,170,0)
)

function Save-Json([string] $Path, $Value) {
    $Value | ConvertTo-Json -Depth 100 | Set-Content -LiteralPath $Path -Encoding utf8NoBOM
}
function Read-Json([string] $Path) {
    return [IO.File]::ReadAllText($Path) | ConvertFrom-Json -AsHashtable -Depth 100
}
function Error-Evidence([Management.Automation.ErrorRecord] $Record) {
    if ($null -eq $Record) { return $null }
    $exceptions = [Collections.Generic.List[object]]::new()
    for ($exception = $Record.Exception; $exception; $exception = $exception.InnerException) {
        $exceptions.Add(@{type=$exception.GetType().FullName; message=$exception.Message; hresult=$exception.HResult; native_error_code=$(if ($exception -is [ComponentModel.Win32Exception]) {$exception.NativeErrorCode}); stack_trace=$exception.StackTrace; detail=$exception.ToString()})
    }
    return @{
        message=$Record.Exception.Message; fully_qualified_error_id=$Record.FullyQualifiedErrorId
        category=[string]$Record.CategoryInfo; script_stack_trace=$Record.ScriptStackTrace; target=[string]$Record.TargetObject; error_details=$Record.ErrorDetails.Message
        invocation=@{script=$Record.InvocationInfo.ScriptName; line=$Record.InvocationInfo.ScriptLineNumber; column=$Record.InvocationInfo.OffsetInLine; statement=$Record.InvocationInfo.Line; position=$Record.InvocationInfo.PositionMessage}
        exceptions=$exceptions.ToArray()
    }
}
function Require-Fields($Value, [string[]] $Names) {
    if ($Value -isnot [Collections.IDictionary]) { throw 'Required evidence is not a JSON object.' }
    foreach ($name in $Names) {
        if (!$Value.Contains($name)) { throw "Required evidence field is missing: $name" }
    }
}
function Set-Option($Config, [string] $Key, $Value) {
    $parts = $Key.Split('/')
    $node = $Config
    for ($index = 0; $index -lt $parts.Count - 1; ++$index) {
        if (!$node.Contains($parts[$index])) { $node[$parts[$index]] = @{} }
        $node = $node[$parts[$index]]
    }
    $node[$parts[-1]] = $Value
}
function Merge-Config($Destination, $Source) {
    foreach ($key in $Source.Keys) {
        if ($Source[$key] -is [Collections.IDictionary] -and $Destination.Contains($key)) {
            Merge-Config $Destination[$key] $Source[$key]
        } else { $Destination[$key] = $Source[$key] }
    }
}
function Format-DefaultSeedColors($Node) {
    if ($Node -is [Array]) {
        foreach ($item in $Node) { Format-DefaultSeedColors $item }
        return
    }
    if ($Node -isnot [Collections.IDictionary]) { return }
    foreach ($key in @($Node.Keys)) {
        $value = $Node[$key]
        if ($value -isnot [string]) { Format-DefaultSeedColors $value; continue }
        if ($value -cmatch '^rgb\(\s*([0-9]{1,3})\s*,\s*([0-9]{1,3})\s*,\s*([0-9]{1,3})\s*\)$') {
            $red = [int]$Matches[1]; $green = [int]$Matches[2]; $blue = [int]$Matches[3]
            if ($red -gt 255 -or $green -gt 255 -or $blue -gt 255) { throw 'Default seed RGB component is outside the color range.' }
            $Node[$key] = 'rgb({0}, {1}, {2})' -f $red,$green,$blue
        } elseif ($value -cmatch '^&H([0-9A-Fa-f]{2})([0-9A-Fa-f]{2})([0-9A-Fa-f]{2})&$') {
            $blue = [Convert]::ToInt32($Matches[1],16); $green = [Convert]::ToInt32($Matches[2],16); $red = [Convert]::ToInt32($Matches[3],16)
            $Node[$key] = 'rgb({0}, {1}, {2})' -f $red,$green,$blue
        }
    }
}
function Get-Palette([string] $Name) {
    $palette = @(foreach ($color in $(if ($Name -ceq 'dark') { $dark } else { $legacy })) { ,@($color) })
    if ($Name -in @('partial', 'partial-rgb')) {
        $palette[1] = @(17,34,51,68)
        $palette[4] = @(12,34,56,78)
        $palette[11] = @(90,80,70,60)
        $palette[14] = @(65,43,21,9)
        if ($Name -ceq 'partial-rgb') { foreach ($color in $palette) { $color[3] = 0 } }
    }
    return ,$palette
}
function Set-Palette($Config, $Palette) {
    for ($index = 0; $index -lt $keys.Count; ++$index) {
        $c = $Palette[$index]
        $value = if ($c[3]) { '&H{0:X2}{1:X2}{2:X2}{3:X2}' -f $c[3],$c[2],$c[1],$c[0] }
                 else { 'rgb({0}, {1}, {2})' -f $c[0],$c[1],$c[2] }
        Set-Option $Config $keys[$index] $value
    }
}
function Config-Diff($Left, $Right) {
    $changes = [Collections.Generic.List[object]]::new()
    $compare = {
        param($A, $B, [string] $Path, [bool] $HasA = $true, [bool] $HasB = $true)
        if ($HasA -and $HasB -and $A -is [Collections.IDictionary] -and $B -is [Collections.IDictionary]) {
            foreach ($key in @(@($A.Keys) + @($B.Keys) | Sort-Object -Unique)) {
                & $compare $A[$key] $B[$key] ($Path + '/' + $key.Replace('~','~0').Replace('/','~1')) $A.Contains($key) $B.Contains($key)
            }
            return
        }
        if ($HasA -and $HasB -and $A -is [Array] -and $B -is [Array]) {
            for ($index = 0; $index -lt [Math]::Max($A.Count, $B.Count); ++$index) {
                & $compare $(if ($index -lt $A.Count) { $A[$index] }) $(if ($index -lt $B.Count) { $B[$index] }) ($Path + '/' + $index) ($index -lt $A.Count) ($index -lt $B.Count)
            }
            return
        }
        $typeA = if (!$HasA) { 'missing' } elseif ($null -eq $A) { 'null' } elseif ($A -is [string]) { 'string' } elseif ($A -is [bool]) { 'bool' } elseif ($A -is [ValueType]) { 'number' } else { $A.GetType().Name }
        $typeB = if (!$HasB) { 'missing' } elseif ($null -eq $B) { 'null' } elseif ($B -is [string]) { 'string' } elseif ($B -is [bool]) { 'bool' } elseif ($B -is [ValueType]) { 'number' } else { $B.GetType().Name }
        if ($typeA -cne $typeB -or ($typeA -ceq 'string' -and $A -cne $B) -or ($typeA -cne 'string' -and $A -ne $B)) {
            $changes.Add(@{path=$Path; before_present=$HasA; after_present=$HasB; before=$A; after=$B})
        }
    }
    & $compare $Left $Right ''
    return ,$changes.ToArray()
}
function Assert-Config($Expected, $Actual, [string] $Label, [string] $Directory) {
    $changes = Config-Diff $Expected $Actual
    Save-Json (Join-Path $Directory ($Label + '-diff.json')) $changes
    if ($changes.Count) { throw "Complete configuration differs from its independent baseline: $Label" }
}
function Assert-Sequence($Actual, $Expected, [string] $Label) {
    if ($Actual -isnot [Array] -or $Actual.Count -ne $Expected.Count) { throw "Evidence sequence count differs: $Label" }
    for ($index = 0; $index -lt $Expected.Count; ++$index) {
        if ($Actual[$index] -isnot [string] -or $Actual[$index] -cne $Expected[$index]) { throw "Evidence sequence differs: $Label" }
    }
}
function Assert-Bitmap([string] $Directory, [string] $Name) {
    if (!$Name -or [IO.Path]::GetFileName($Name) -cne $Name -or $Name -cnotmatch '^editor-colors-[0-9]+-[a-z-]+-(owner|preferences)\.bmp$') { throw 'Screenshot reference is not a phase-owned relative BMP.' }
    $path = Join-Path $Directory $Name
    $stream = [IO.File]::OpenRead($path)
    $reader = [IO.BinaryReader]::new($stream)
    try {
        if ($stream.Length -lt 54 -or $reader.ReadUInt16() -ne 0x4d42) { throw 'Screenshot does not contain a BMP header.' }
        $declared = $reader.ReadUInt32()
        $stream.Position = 10; $offset = $reader.ReadUInt32(); $header = $reader.ReadUInt32()
        $width = $reader.ReadInt32(); $height = $reader.ReadInt32(); $planes = $reader.ReadUInt16(); $bits = $reader.ReadUInt16()
        if ($declared -ne $stream.Length -or $header -lt 40 -or $offset -lt 54 -or $width -le 0 -or $height -eq 0 -or $planes -ne 1 -or $bits -notin @(24,32)) { throw 'Screenshot dimensions or pixel format are invalid.' }
        $stride = [long]([Math]::Floor(([long]$width * $bits + 31) / 32) * 4)
        if ($offset + $stride * [Math]::Abs([long]$height) -gt $stream.Length) { throw 'Screenshot pixel data is truncated.' }
        return @{file=$Name; width=$width; height=[Math]::Abs($height); bits_per_pixel=$bits}
    } finally { $reader.Dispose() }
}

if (!$Worker) {
    $RunDirectory = Join-Path $artifacts ('run-' + [Guid]::NewGuid().ToString('N'))
    $null = [IO.Directory]::CreateDirectory($RunDirectory)
    $start = [Diagnostics.ProcessStartInfo]::new((Join-Path $PSHOME 'pwsh.exe'))
    $start.UseShellExecute = $false; $start.CreateNoWindow = $true; $start.WorkingDirectory = $repo
    $start.RedirectStandardOutput = $true; $start.RedirectStandardError = $true
    foreach ($argument in @('-NoLogo','-NoProfile','-NonInteractive','-File',$PSCommandPath,'-Executable',$exe,'-ArtifactsRoot',$artifacts,'-Port',[string]$Port,'-Worker','-RunDirectory',$RunDirectory)) { $start.ArgumentList.Add($argument) }
    foreach ($pair in @(@('TEMP','temp'), @('TMP','temp'))) {
        $path = Join-Path $RunDirectory $pair[1]; $null = [IO.Directory]::CreateDirectory($path)
        $start.Environment[$pair[0]] = $path
    }
    $process = [Diagnostics.Process]::new(); $process.StartInfo = $start
    $started = $false; $timedOut = $false; $exitCode = $null; $failure = $null
    $supervisorCleanup = [Collections.Generic.List[Management.Automation.ErrorRecord]]::new()
    $watch = [Diagnostics.Stopwatch]::StartNew()
    Save-Json (Join-Path $RunDirectory 'plan.json') @{phases=$plan; native_process_timeout_seconds=$processSeconds; worker_timeout_seconds=$workerSeconds; supervisor_timeout_seconds=$supervisorSeconds; automatic_retry=$false; maximum_native_launches=$plan.Count}
    try {
        if (!$process.Start()) { throw 'Could not start the isolated theme automation worker.' }
        $started = $true
        $stdout = $process.StandardOutput.ReadToEndAsync(); $stderr = $process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit($supervisorSeconds * 1000)) {
            $timedOut = $true; $process.Kill($true)
            if (!$process.WaitForExit(3000)) { throw 'Theme worker termination exceeded its deadline.' }
        }
        $exitCode = $process.ExitCode
        if (!$stdout.Wait(1000) -or !$stderr.Wait(1000)) { throw 'Theme worker output drain exceeded its deadline.' }
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stdout.log'), $stdout.Result)
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stderr.log'), $stderr.Result)
        if ($timedOut -or $exitCode -ne 0) { throw 'Theme worker failed; inspect the retained phase evidence.' }
        $result = Read-Json (Join-Path $RunDirectory 'result.json')
        Require-Fields $result @('status','normal_exit','processes','phase_ids')
        Assert-Sequence $result.phase_ids @($plan.id) 'complete lifecycle phases'
        if ($result.status -cne 'passed' -or $result.normal_exit -isnot [bool] -or !$result.normal_exit -or $result.processes.Count -ne $plan.Count -or @($result.processes.pid | Sort-Object -Unique).Count -ne $plan.Count) { throw 'Theme acceptance requires eight distinct normally exited GUI processes.' }
        foreach ($record in $result.processes) {
            Require-Fields $record @('status','pid','exit_code','normal_exit','timed_out')
            if ($record.status -cne 'passed' -or $record.pid -le 0 -or $record.exit_code -ne 0 -or $record.normal_exit -isnot [bool] -or !$record.normal_exit -or $record.timed_out -isnot [bool] -or $record.timed_out) { throw 'A phase did not complete and exit normally.' }
        }
    } catch { $failure = $_ }
    finally {
        try {
            if ($started -and !$process.WaitForExit(0)) {
                $process.Kill($true)
                if (!$process.WaitForExit(3000)) { throw 'Theme worker cleanup termination exceeded its deadline.' }
            }
        } catch { $supervisorCleanup.Add($_) }
        try { $process.Dispose() } catch { $supervisorCleanup.Add($_) }
        Save-Json (Join-Path $RunDirectory 'supervisor.json') @{status=$(if ($null -eq $failure -and !$supervisorCleanup.Count) {'passed'} else {'failed'}); worker_exit_code=$exitCode; timed_out=$timedOut; timeout_seconds=$supervisorSeconds; worker_timeout_seconds=$workerSeconds; native_process_timeout_seconds=$processSeconds; elapsed_ms=$watch.Elapsed.TotalMilliseconds; isolated_inactive_desktop=$true; global_input=$false; real_clipboard=$false; failure=$(if ($failure) {$failure.Exception.Message}); failure_detail=(Error-Evidence $failure); cleanup_errors=@($supervisorCleanup | ForEach-Object {Error-Evidence $_})}
    }
    Write-Output ('Theme automation artifacts: ' + [IO.Path]::GetRelativePath($repo, $RunDirectory))
    if ($failure) { throw $failure }
    if ($supervisorCleanup.Count) { throw $supervisorCleanup[0] }
    return
}

$output = [IO.Path]::GetFullPath($RunDirectory, $repo)
if (!$output.StartsWith($artifacts.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) { throw 'Worker outputs must stay inside the requested artifacts directory.' }
$source = Get-Content -LiteralPath 'tools/gui-resize-probe.ps1' -Raw
$definitions = [regex]::Matches($source, "(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
if ($definitions.Count -ne 1) { throw 'Existing private-desktop helper could not be located unambiguously.' }
Add-Type -TypeDefinition $definitions[0].Groups['code'].Value
$build = [IO.DirectoryInfo]::new([IO.Path]::GetDirectoryName($exe))
$platformPath = $null
for ($level = 0; $level -lt 8 -and $build; ++$level) {
    $candidate = Join-Path $build.FullName 'src/libresrc/default_config_platform.json'
    if ((Test-Path -LiteralPath (Join-Path $build.FullName 'CMakeCache.txt')) -and (Test-Path -LiteralPath $candidate)) { $platformPath = $candidate; break }
    $build = $build.Parent
}
if (!$platformPath) { throw 'The executable requires its CMake-generated platform default source.' }
$defaults = Read-Json (Join-Path $repo 'src/libresrc/default_config.json')
Merge-Config $defaults (Read-Json $platformPath)
Format-DefaultSeedColors $defaults
$versionSource = 'build/git_version.h'
$revision = [regex]::Matches([IO.File]::ReadAllText((Join-Path $repo $versionSource)), '(?m)^#define BUILD_GIT_VERSION_NUMBER ([0-9]+)\s*$')
if ($revision.Count -ne 1) { throw 'The fixture requires one generated compiled version-number definition.' }
$defaults.Version.'Last Version' = [long]::Parse($revision[0].Groups[1].Value, [Globalization.CultureInfo]::InvariantCulture)
$defaults.App.'GacUI Grid Colors Initialized' = $true
$defaults.App.Language = 'en_US'
$defaults.Subtitle.Highlight.Syntax = $true
$defaults.Audio.Lead.IN = 137
$defaults.'Colour'.'Visual Tools'.'Shaded Area Alpha' = 0.375
$defaults.Player.Audio.OSS.Device = 'theme-restore-sentinel'
$defaults.Subtitle.'Edit Box'.'Font Size' = 13
$defaults.Subtitle.'Character Counter'.'Ignore Whitespace' = $false
$profiles = @{}
foreach ($name in @('legacy','custom','apply','ok')) {
    $directory = Join-Path $output ('profiles/' + $name)
    foreach ($leaf in @('profile/user','profile/local')) { $null = [IO.Directory]::CreateDirectory((Join-Path $directory $leaf)) }
    $config = $defaults | ConvertTo-Json -Depth 100 | ConvertFrom-Json -AsHashtable -Depth 100
    Set-Palette $config (Get-Palette $(if ($name -ceq 'legacy') {'legacy'} elseif ($name -ceq 'custom') {'partial-rgb'} else {'partial'}))
    Save-Json (Join-Path $directory 'profile/user/config.json') $config
    [IO.File]::WriteAllText((Join-Path $directory 'profile/user/hotkey.json'), "{}`n")
    Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/preferences.ass.in' -Destination (Join-Path $directory 'input.ass')
    [IO.File]::WriteAllText((Join-Path $directory 'ui-language.txt'), 'en_US')
    [IO.File]::WriteAllText((Join-Path $directory 'transport.txt'), "http $Port")
    [IO.File]::WriteAllText((Join-Path $directory 'editor-colors-mode.txt'), 'dedicated theme restore lifecycle')
    $profiles[$name] = @{directory=$directory; expected=$config}
    Save-Json (Join-Path $output ($name + '-seed-config.json')) $config
}
Save-Json (Join-Path $output 'default-oracle.json') @{shared_source='src/libresrc/default_config.json'; platform_source=[IO.Path]::GetRelativePath($repo,$platformPath); version_source=$versionSource; compiled_revision=$defaults.Version.'Last Version'; editor_keys=$keys; legacy_rgba=$legacy; dark_rgba=$dark; nonzero_alpha_scope='pending lifecycle until explicit Restore Apply or OK; read-only restart uses zero-alpha custom RGB'}
$watch = [Diagnostics.Stopwatch]::StartNew()
$processes = [Collections.Generic.List[object]]::new()
$status = 'failed'; $failure = $null
try {
    foreach ($phase in $plan) {
        if ($watch.Elapsed.TotalSeconds -ge $workerSeconds) { throw 'Theme workflow exceeded its non-resetting whole-run deadline.' }
        $profile = $profiles[$phase.profile]
        $directory = $profile.directory
        $phaseOutput = Join-Path $output ('phases/' + $phase.id)
        $null = [IO.Directory]::CreateDirectory($phaseOutput)
        [IO.File]::WriteAllText((Join-Path $directory 'editor-colors-phase.txt'), $phase.phase)
        [IO.File]::WriteAllText((Join-Path $directory 'editor-colors-palette.txt'), $phase.palette)
        Assert-Config $profile.expected (Read-Json (Join-Path $directory 'profile/user/config.json')) 'before-launch' $phaseOutput
        $hotkeys = [IO.File]::ReadAllText((Join-Path $directory 'profile/user/hotkey.json'))
        $record = [ordered]@{id=$phase.id; phase=$phase.phase; palette=$phase.palette; profile=$phase.profile; status='failed'; pid=$null; exit_code=$null; normal_exit=$false; timed_out=$false; elapsed_ms=$null; exit_confirmed=$false; forced_termination=$false; primary_error=$null; cleanup_errors=@(); staging_errors=@()}
        $processes.Add($record)
        $session = $null; $nativeWatch = [Diagnostics.Stopwatch]::StartNew()
        $phaseFailure = $null
        $cleanupErrors = [Collections.Generic.List[Management.Automation.ErrorRecord]]::new()
        $stagingErrors = [Collections.Generic.List[Management.Automation.ErrorRecord]]::new()
        try {
            $session = [ResizeProbeDesktop]::new($exe, [string[]]@(), $directory)
            $record.pid = $session.Process.Id
            $remaining = [int][Math]::Floor([Math]::Min($processSeconds * 1000 - $nativeWatch.Elapsed.TotalMilliseconds, $workerSeconds * 1000 - $watch.Elapsed.TotalMilliseconds))
            if ($remaining -le 0) { throw [TimeoutException]::new('Theme native process exceeded its predeclared deadline.') }
            $record.exit_code = $session.WaitForExit($remaining)
            $record.exit_confirmed = $true
            $nativeReport = Join-Path $directory 'editor-colors-selfcheck-result.json'
            if (Test-Path -LiteralPath $nativeReport) {
                $nativeResult = Read-Json $nativeReport
                if ($nativeResult.status -ceq 'failed') { throw ('Theme producer failed: ' + $nativeResult.detail) }
            }
            if ($record.exit_code -ne 0) { throw 'Theme native process did not exit successfully.' }
            $receipt = [IO.File]::ReadAllText((Join-Path $directory 'fixture-result.txt'))
            Assert-Sequence @($receipt.TrimEnd("`r","`n") -split '\r?\n') @('STATUS passed','normal_exit=true') 'native normal-exit receipt'
            $closed = @([IO.File]::ReadAllLines((Join-Path $directory 'discord-owner-window-closed.jsonl')))
            if ($closed.Count -ne 1) { throw 'Theme owner WindowClosed was not observed exactly once.' }
            $closedEvent = $closed[0] | ConvertFrom-Json -AsHashtable
            Require-Fields $closedEvent @('event','fixture_pid')
            if ($closedEvent.event -cne 'WindowClosed' -or $closedEvent.fixture_pid -ne $record.pid) { throw 'WindowClosed evidence belongs to a different native process.' }
            $record.normal_exit = $true
        } catch {
            $phaseFailure = $_
            if ($_.Exception -is [TimeoutException] -or $_.Exception.InnerException -is [TimeoutException]) { $record.timed_out = $true }
        } finally {
            $record.elapsed_ms = $nativeWatch.Elapsed.TotalMilliseconds
            if ($session) {
                if (!$record.exit_confirmed) {
                    try { $session.Process.Kill($true); $record.forced_termination = $true } catch { $cleanupErrors.Add($_) }
                    try { $record.exit_code = $session.WaitForExit(5000); $record.exit_confirmed = $true } catch { $cleanupErrors.Add($_) }
                }
                try { $session.Dispose() } catch { $cleanupErrors.Add($_) }
            }
            $record.primary_error = Error-Evidence $phaseFailure
            $record.cleanup_errors = @($cleanupErrors | ForEach-Object {Error-Evidence $_})
            try { Save-Json (Join-Path $phaseOutput 'actual-exit.json') $record } catch { $stagingErrors.Add($_) }
            if ($record.exit_confirmed) {
                try {
                    foreach ($file in @(Get-ChildItem -LiteralPath $directory -File)) {
                        try { Move-Item -LiteralPath $file.FullName -Destination (Join-Path $phaseOutput $file.Name) } catch { $stagingErrors.Add($_) }
                    }
                } catch { $stagingErrors.Add($_) }
            }
            $record.staging_errors = @($stagingErrors | ForEach-Object {Error-Evidence $_})
            try { Save-Json (Join-Path $phaseOutput 'actual-exit.json') $record } catch { $stagingErrors.Add($_) }
            $record.staging_errors = @($stagingErrors | ForEach-Object {Error-Evidence $_})
        }
        if ($phaseFailure) { throw $phaseFailure }
        if ($cleanupErrors.Count) { throw $cleanupErrors[0] }
        if ($stagingErrors.Count) { throw $stagingErrors[0] }
        $report = Read-Json (Join-Path $phaseOutput 'editor-colors-selfcheck-result.json')
        Require-Fields $report @('status','phase','palette','case_ids','closed_transactions','total_timeout_seconds','snapshots','button_dispatch','native_close_dispatch','physical_mouse_acceptance')
        $expectedCases = switch ($phase.phase) {
            'apply' { @('PreferencesEditorThemeRestorePendingCancelPreservesProfile','PreferencesEditorThemeRestoreNativeClosePreservesProfile','PreferencesEditorThemeRestoreApplyCancelAndReopen') }
            'cancel' { @('PreferencesEditorThemeRestorePendingCancelPreservesProfile','PreferencesEditorThemeRestoreNativeClosePreservesProfile','PreferencesEditorThemeCancelReopenPreservesProfile') }
            'ok' { @('PreferencesEditorThemeRestoreOkAndReopen') }
            'restart' { @('PreferencesEditorThemeRestartReadOnlyPreservesProfile') }
        }
        Assert-Sequence $report.case_ids @($expectedCases) 'phase case IDs'
        $closedCount = switch ($phase.phase) { 'apply' {4} 'cancel' {3} default {2} }
        if ($report.status -cne 'passed' -or $report.phase -cne $phase.phase -or $report.palette -cne $phase.palette -or $report.closed_transactions -ne $closedCount -or $report.total_timeout_seconds -ne $processSeconds -or $report.button_dispatch -cne 'bound-control-clicked-event' -or $report.native_close_dispatch -cne 'INativeWindow::Hide(true)/WM_CLOSE' -or $report.physical_mouse_acceptance -isnot [bool] -or $report.physical_mouse_acceptance) { throw 'Theme report differs from its explicit lifecycle contract.' }
        $expectedStages = switch ($phase.phase) {
            'apply' { @('baseline','pending-cancel','cancelled','reopened-baseline','pending-native-close','native-closed','reopened-baseline','pending-apply','applied','reopened') }
            'cancel' { @('baseline','pending-cancel','cancelled','reopened-baseline','pending-native-close','native-closed','reopened') }
            'ok' { @('baseline','pending-ok','reopened') }
            'restart' { @('restart-read-only','reopened') }
        }
        Assert-Sequence @($report.snapshots.stage) @($expectedStages) 'rendered lifecycle stages'
        $snapshots = Read-Json (Join-Path $phaseOutput 'editor-colors-lifecycle-snapshots.json')
        if ((Config-Diff $report.snapshots $snapshots).Count) { throw 'Final result and independently retained snapshot artifact differ.' }
        $captures = [Collections.Generic.List[object]]::new()
        $baseline = $report.snapshots[0]
        foreach ($snapshot in $report.snapshots) {
            Require-Fields $snapshot @('stage','cycle','owner_image','revision','committed_revision','active_row','row_count','timing_draft','timing_start','timing_end','previews','live_palette','background_rgb','caret_rgb','body_run_rgb')
            $imagePrefix = 'editor-colors-' + $snapshot.cycle + '-' + $snapshot.stage
            if ($snapshot.owner_image -cne ($imagePrefix + '-owner.bmp')) { throw 'Owner screenshot is not bound to this exact lifecycle stage.' }
            $captures.Add((Assert-Bitmap $phaseOutput $snapshot.owner_image))
            if ($snapshot.stage -notin @('cancelled','native-closed')) {
                Require-Fields $snapshot @('preferences_image')
                if ($snapshot.preferences_image -cne ($imagePrefix + '-preferences.bmp')) { throw 'Preferences screenshot is not bound to this exact lifecycle stage.' }
                $captures.Add((Assert-Bitmap $phaseOutput $snapshot.preferences_image))
            }
            foreach ($field in @('revision','committed_revision','active_row','row_count','timing_draft','timing_start','timing_end')) {
                if ($snapshot[$field] -ne $baseline[$field]) { throw 'Theme lifecycle changed the saved document or unrelated timing draft.' }
            }
            if ($snapshot.timing_draft -isnot [bool] -or !$snapshot.timing_draft -or $snapshot.timing_start -ne 1234 -or $snapshot.timing_end -ne 5678 -or $snapshot.row_count -lt 1) { throw 'Theme snapshots lack their representative owner baseline.' }
            $committed = $snapshot.stage -ceq 'applied' -or ($snapshot.stage -ceq 'reopened' -and $phase.phase -in @('apply','ok'))
            $livePalette = Get-Palette $(if ($committed) {'dark'} else {$phase.palette})
            if ((Config-Diff $livePalette $snapshot.live_palette).Count) { throw 'Actual live editor palette differs from the independent lifecycle palette.' }
            $background = '#{0:X2}{1:X2}{2:X2}' -f $livePalette[0][0],$livePalette[0][1],$livePalette[0][2]
            $caret = '#{0:X2}{1:X2}{2:X2}' -f $livePalette[1][0],$livePalette[1][1],$livePalette[1][2]
            if ($snapshot.background_rgb -cne $background -or $snapshot.caret_rgb -cne $caret) { throw 'Live editor background or caret differs from its independent RGB oracle.' }
            $runColors = @($snapshot.body_run_rgb.rgb)
            foreach ($index in @(1,6,7,8,9)) {
                $expectedRun = '#{0:X2}{1:X2}{2:X2}' -f $livePalette[$index][0],$livePalette[$index][1],$livePalette[$index][2]
                if ($runColors -cnotcontains $expectedRun) { throw 'Actual ASS syntax runs lack an independently expected representative RGB color.' }
            }
            $previewPalette = Get-Palette $(if ($committed -or $snapshot.stage -like 'pending-*' -or $snapshot.stage -in @('cancelled','native-closed')) {'dark'} else {$phase.palette})
            if ($snapshot.previews.Count -ne $keys.Count) { throw 'Theme lifecycle did not observe every actual bound color preview.' }
            for ($index = 0; $index -lt $keys.Count; ++$index) {
                $preview = $snapshot.previews[$index]; $color = $previewPalette[$index]
                Require-Fields $preview @('key','value','fully_allocated','bounds','rendered_frame')
                $expectedText = '#{0:X2}{1:X2}{2:X2} / A:{3}' -f $color[0],$color[1],$color[2],$color[3]
                if ($preview.key -cne $keys[$index] -or $preview.value -cne $expectedText -or $preview.fully_allocated -isnot [bool] -or !$preview.fully_allocated -or $preview.bounds.Count -ne 4 -or $preview.bounds[2] -le $preview.bounds[0] -or $preview.bounds[3] -le $preview.bounds[1] -or $preview.rendered_frame -le 0) { throw 'Bound editor preview differs from independent RGBA literals or allocated render evidence.' }
            }
        }
        Save-Json (Join-Path $phaseOutput 'screenshot-inventory.json') $captures.ToArray()
        $expectedAfter = $profile.expected | ConvertTo-Json -Depth 100 | ConvertFrom-Json -AsHashtable -Depth 100
        if ($phase.phase -in @('apply','ok')) { Set-Palette $expectedAfter $dark }
        Assert-Config $profile.expected (Read-Json (Join-Path $phaseOutput 'editor-colors-before-config.json')) 'startup-baseline' $phaseOutput
        foreach ($file in @(Get-ChildItem -LiteralPath $phaseOutput -Filter 'editor-colors-pending-*-config.json' -File)) { Assert-Config $profile.expected (Read-Json $file.FullName) $file.BaseName $phaseOutput }
        $requiredConfigs = switch ($phase.phase) { 'apply' {@('pending-cancel','pending-native-close','pending-apply','applied')} 'cancel' {@('pending-cancel','pending-native-close')} 'ok' {@('pending-ok','accepted')} default {@()} }
        foreach ($name in $requiredConfigs) {
            $expected = if ($name -in @('applied','accepted')) { $expectedAfter } else { $profile.expected }
            Assert-Config $expected (Read-Json (Join-Path $phaseOutput ('editor-colors-' + $name + '-config.json'))) ('required-' + $name) $phaseOutput
        }
        foreach ($name in @('reopened','after')) { Assert-Config $expectedAfter (Read-Json (Join-Path $phaseOutput ('editor-colors-' + $name + '-config.json'))) $name $phaseOutput }
        $diskAfter = Read-Json (Join-Path $directory 'profile/user/config.json')
        Assert-Config $expectedAfter $diskAfter 'normal-exit-disk' $phaseOutput
        Save-Json (Join-Path $phaseOutput 'normal-exit-config.json') $diskAfter
        $delta = Config-Diff $profile.expected $diskAfter
        Save-Json (Join-Path $phaseOutput 'persisted-option-delta.json') $delta
        if ($phase.phase -in @('apply','ok')) {
            Assert-Sequence @($delta.path | Sort-Object) @($keys | ForEach-Object {'/' + $_} | Sort-Object) 'exact fifteen persisted editor color mutations'
        } elseif ($delta.Count) { throw 'Read-only or cancelled theme lifecycle changed a persisted option.' }
        if ([IO.File]::ReadAllText((Join-Path $directory 'profile/user/hotkey.json')) -cne $hotkeys) { throw 'Theme lifecycle changed unrelated hotkey persistence.' }
        $ownerSource = [IO.File]::ReadAllText((Join-Path $phaseOutput 'editor-colors-owner.ass'))
        if (!$ownerSource.Contains('{\pos(120,240)\c&H33AAFF&}Theme Ω😀\Nsecond line')) { throw 'Saved ASS artifact does not contain its representative owner text.' }
        $profile.expected = $expectedAfter
        $record.status = 'passed'; $record.case_ids = @($expectedCases); $record.snapshots = $report.snapshots.Count
        Save-Json (Join-Path $phaseOutput 'actual-exit.json') $record
        foreach ($file in @('input.ass','ui-language.txt','transport.txt','editor-colors-mode.txt')) { Copy-Item -LiteralPath (Join-Path $phaseOutput $file) -Destination (Join-Path $directory $file) }
    }
    if (@($processes.pid | Sort-Object -Unique).Count -ne $plan.Count) { throw 'Restarts did not use eight distinct native process identities.' }
    $status = 'passed'
} catch { $failure = $_ }
finally {
    Save-Json (Join-Path $output 'result.json') @{status=$status; normal_exit=($status -ceq 'passed'); phase_ids=@($processes.id); processes=$processes.ToArray(); elapsed_ms=$watch.Elapsed.TotalMilliseconds; maximum_native_launches=$plan.Count; automatic_retry=$false; worker_timeout_seconds=$workerSeconds; native_process_timeout_seconds=$processSeconds; failure=$(if ($failure) {$failure.Exception.Message}); failure_detail=(Error-Evidence $failure); alpha_restart_survival='not-tested; nonzero alpha covers pending state before explicit Restore commit'; physical_mouse_acceptance=$false; isolated_inactive_desktop=$true; real_clipboard=$false}
}
if ($failure) { throw $failure }
