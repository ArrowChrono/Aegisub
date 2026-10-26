#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [ValidateRange(1024,65535)] [int] $Port = 8956,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
$exe = (Resolve-Path -LiteralPath $Executable).Path
$artifacts = [IO.Path]::GetFullPath($ArtifactsRoot,$repo)
$businessSeconds = 180
$cleanupSeconds = 20
function Save-EndpointJson([string] $Path,$Value) {
    $Value | ConvertTo-Json -Depth 100 | Set-Content -LiteralPath $Path -Encoding utf8NoBOM
}
if (!$Worker) {
    $RunDirectory = Join-Path $artifacts ('endpoint-preferences-'+[Guid]::NewGuid().ToString('N'))
    $null = [IO.Directory]::CreateDirectory($RunDirectory)
    $start = [Diagnostics.ProcessStartInfo]::new((Join-Path $PSHOME 'pwsh.exe'))
    $start.UseShellExecute=$false; $start.CreateNoWindow=$true; $start.WorkingDirectory=$repo
    $start.RedirectStandardOutput=$true; $start.RedirectStandardError=$true
    foreach ($argument in @('-NoLogo','-NoProfile','-NonInteractive','-File',$PSCommandPath,'-Executable',$exe,'-ArtifactsRoot',$artifacts,'-Port',[string]$Port,'-Worker','-RunDirectory',$RunDirectory)) { $start.ArgumentList.Add($argument) }
    foreach ($name in @('TEMP','TMP')) {
        $temp=Join-Path $RunDirectory 'temp'; $null=[IO.Directory]::CreateDirectory($temp); $start.Environment[$name]=$temp
    }
    Save-EndpointJson (Join-Path $RunDirectory 'plan.json') @{scenario='PreferencesDrawingEndpointUnderlineTransactions';deadline_seconds=$businessSeconds;cleanup_seconds=$cleanupSeconds;maximum_native_launches=1;automatic_retry=$false;port=$Port}
    $process=[Diagnostics.Process]::new(); $process.StartInfo=$start
    $watch=[Diagnostics.Stopwatch]::StartNew(); $started=$false; $timedOut=$false; $exitCode=$null; $failure=$null
    try {
        if (!$process.Start()) { throw 'Could not start the endpoint Preferences worker.' }
        $started=$true; $stdout=$process.StandardOutput.ReadToEndAsync(); $stderr=$process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit(($businessSeconds+$cleanupSeconds)*1000)) {
            $timedOut=$true; $process.Kill($true)
            if (!$process.WaitForExit(3000)) { throw 'Endpoint Preferences worker did not terminate after its total deadline.' }
        }
        $exitCode=$process.ExitCode
        if (!$stdout.Wait(1000) -or !$stderr.Wait(1000)) { throw 'Endpoint Preferences worker output drain exceeded its limit.' }
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stdout.log'),$stdout.Result)
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stderr.log'),$stderr.Result)
        if ($timedOut -or $exitCode -ne 0) { throw 'Endpoint Preferences component test failed; inspect retained result and producer evidence.' }
        $receipt=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json'))|ConvertFrom-Json
        if ($receipt.status -cne 'passed' -or $receipt.normal_exit -isnot [bool] -or !$receipt.normal_exit -or $receipt.exit_code -ne 0 -or $receipt.process_id -le 0 -or $receipt.timed_out -or $receipt.forced_termination -or !$receipt.disposed -or $receipt.elapsed_ms -ge $businessSeconds*1000 -or $receipt.cleanup_elapsed_ms -ge $cleanupSeconds*1000) { throw 'Endpoint Preferences receipt lacks one normal bounded lifecycle.' }
    } catch { $failure=$_ }
    finally {
        if ($started -and !$process.HasExited) { $process.Kill($true); $null=$process.WaitForExit(3000) }
        $process.Dispose()
        Save-EndpointJson (Join-Path $RunDirectory 'supervisor.json') @{status=$(if($failure){'failed'}else{'passed'});worker_exit_code=$exitCode;timed_out=$timedOut;deadline_seconds=$businessSeconds;cleanup_seconds=$cleanupSeconds;elapsed_ms=$watch.Elapsed.TotalMilliseconds;failure=$(if($failure){$failure.Exception.ToString()})}
    }
    Write-Output ('Endpoint Preferences artifacts: '+[IO.Path]::GetRelativePath($repo,$RunDirectory))
    if ($failure) { throw $failure }
    return
}
$output=[IO.Path]::GetFullPath($RunDirectory,$repo)
if (!$output.StartsWith($artifacts.TrimEnd([IO.Path]::DirectorySeparatorChar)+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)) { throw 'Endpoint Preferences output must stay inside its requested artifacts directory.' }
. (Join-Path $PSScriptRoot 'gacui_config_assertions.ps1')
$watch=[Diagnostics.Stopwatch]::StartNew(); $session=$null; $failure=$null
$result=[ordered]@{status='failed';normal_exit=$false;process_id=$null;exit_code=$null;exit_confirmed=$false;timed_out=$false;forced_termination=$false;disposed=$false;deadline_seconds=$businessSeconds;cleanup_seconds=$cleanupSeconds;elapsed_ms=$null;cleanup_elapsed_ms=$null;automatic_retry=$false;maximum_native_launches=1;extra_native_input=0;native_diagnostics=0;cdb=0;isolated_inactive_desktop=$true;physical_mouse_acceptance=$false;case_ids=@();cleanup_errors=@()}
try {
    $source=[IO.File]::ReadAllText((Join-Path $repo 'tools/gui-resize-probe.ps1'))
    $definitions=[regex]::Matches($source,"(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
    if ($definitions.Count -ne 1) { throw 'Existing private-desktop helper is missing or ambiguous.' }
    Add-Type -TypeDefinition $definitions[0].Groups['code'].Value
    $build=[IO.DirectoryInfo]::new([IO.Path]::GetDirectoryName($exe)); $platform=$null
    for($level=0;$level -lt 8 -and $build;$level++) {
        $candidate=Join-Path $build.FullName 'src/libresrc/default_config_platform.json'
        if ((Test-Path -LiteralPath (Join-Path $build.FullName 'CMakeCache.txt')) -and (Test-Path -LiteralPath $candidate)) { $platform=$candidate; break }
        $build=$build.Parent
    }
    if (!$platform) { throw 'The fixture requires its CMake-generated platform defaults.' }
    $config=[IO.File]::ReadAllText((Join-Path $repo 'src/libresrc/default_config.json'))|ConvertFrom-Json -AsHashtable -Depth 100
    Merge-Config $config ([IO.File]::ReadAllText($platform)|ConvertFrom-Json -AsHashtable -Depth 100)
    Merge-Config $config ([IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/preferences-config.json.in'))|ConvertFrom-Json -AsHashtable -Depth 100)
    Format-DefaultSeedColors $config
    $revision=[regex]::Matches([IO.File]::ReadAllText((Join-Path $repo 'build/git_version.h')),'(?m)^#define BUILD_GIT_VERSION_NUMBER ([0-9]+)\s*$')
    if ($revision.Count -ne 1) { throw 'The fixture requires one generated compiled version-number definition.' }
    $config.Version.'Last Version'=[long]::Parse($revision[0].Groups[1].Value,[Globalization.CultureInfo]::InvariantCulture)
    $config.App.'GacUI Grid Colors Initialized'=$true; $config.App.Language='en_US'
    $config.Subtitle.Highlight.Syntax=$true
    $config.Colour.Subtitle.Syntax.Underline.'Drawing Endpoint'=$false
    foreach($leaf in @('profile/user','profile/local','temp')) { $null=[IO.Directory]::CreateDirectory((Join-Path $output $leaf)) }
    Save-EndpointJson (Join-Path $output 'profile/user/config.json') $config
    Save-EndpointJson (Join-Path $output 'seed-config.json') $config
    Copy-Item -LiteralPath (Join-Path $repo 'src/libresrc/default_hotkey.json') -Destination (Join-Path $output 'profile/user/hotkey.json')
    Copy-Item -LiteralPath (Join-Path $repo 'tests/smoke/fixtures/gacui/preferences.ass.in') -Destination (Join-Path $output 'input.ass')
    [IO.File]::WriteAllText((Join-Path $output 'endpoint-underline-mode.txt'),'typed baseline and real Preferences transactions')
    [IO.File]::WriteAllText((Join-Path $output 'ui-language.txt'),'en_US')
    [IO.File]::WriteAllText((Join-Path $output 'transport.txt'),"http $Port")
    $listener=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,$Port)
    try { $listener.Start() } finally { $listener.Stop() }
    $session=[ResizeProbeDesktop]::new($exe,[string[]]@(),$output)
    $result.process_id=$session.Process.Id
    $remaining=[int][Math]::Floor($businessSeconds*1000-$watch.Elapsed.TotalMilliseconds)
    if ($remaining -le 0) { throw [TimeoutException]::new('Endpoint Preferences exhausted its total deadline before waiting for exit.') }
    $result.exit_code=$session.WaitForExit($remaining); $result.exit_confirmed=$true
    $producer=[IO.File]::ReadAllText((Join-Path $output 'endpoint-preferences-result.json'))|ConvertFrom-Json
    if ($producer.status -cne 'passed') { throw ('Endpoint Preferences producer failed: '+$producer.detail) }
    if ($result.exit_code -ne 0) { throw 'Endpoint Preferences fixture returned a nonzero process exit.' }
    $fixture=[IO.File]::ReadAllText((Join-Path $output 'fixture-result.txt'))
    if ((($fixture.TrimEnd("`r","`n") -split '\r?\n') -join ',') -cne 'STATUS passed,normal_exit=true') { throw 'Endpoint Preferences lacks its exact normal-exit receipt.' }
    $expected=@('PreferencesDrawingEndpointTypedReadWrite','PreferencesDrawingEndpointPendingCancelPreservesProfile','PreferencesDrawingEndpointApplyKeepsOpenBaseline','PreferencesDrawingEndpointPaletteRestoreKeepsBool','PreferencesDrawingEndpointOkAndReopen','PreferencesDrawingEndpointGlobalRestoreResetsBool')
    if ($producer.case_id -cne 'PreferencesDrawingEndpointUnderlineTransactions' -or $producer.case_ids -isnot [array] -or ($producer.case_ids -join ',') -cne ($expected -join ',') -or $producer.closed_transactions -ne 4 -or $producer.deadline_seconds -ne $businessSeconds -or $producer.cleanup_seconds -ne $cleanupSeconds -or $producer.accepted -isnot [bool] -or !$producer.accepted) { throw 'Endpoint Preferences producer omitted a planned transaction or its bounded contract.' }
    $closed=@([IO.File]::ReadAllLines((Join-Path $output 'discord-owner-window-closed.jsonl')))
    if ($closed.Count -ne 1) { throw 'Endpoint Preferences owner did not report exactly one normal WindowClosed.' }
    $close=$closed[0]|ConvertFrom-Json
    if ($close.event -cne 'WindowClosed' -or $close.fixture_pid -ne $result.process_id) { throw 'Endpoint Preferences close evidence belongs to another process.' }
    $disk=[IO.File]::ReadAllText((Join-Path $output 'profile/user/config.json'))|ConvertFrom-Json -AsHashtable -Depth 100
    $reported=$producer.config|ConvertTo-Json -Depth 100|ConvertFrom-Json -AsHashtable -Depth 100
    $delta=Config-Diff $reported $disk
    Save-EndpointJson (Join-Path $output 'normal-exit-config-diff.json') $delta
    if ($delta.Count) { throw 'Endpoint Preferences complete normal-exit config differs from its producer snapshot.' }
    $result.case_ids=$expected; $result.normal_exit=$true; $result.status='passed'
} catch {
    $failure=$_; $result.error=$_.Exception.ToString(); $result.script_stack=$_.ScriptStackTrace
    $result.timed_out=$_.Exception -is [TimeoutException] -or $_.Exception.InnerException -is [TimeoutException]
} finally {
    $result.elapsed_ms=$watch.Elapsed.TotalMilliseconds
    $cleanupWatch=[Diagnostics.Stopwatch]::StartNew()
    if ($session) {
        try {
            if (!$result.exit_confirmed) {
                if (!$session.Process.HasExited) { $session.Process.Kill($true); $result.forced_termination=$true }
                $remaining=[int][Math]::Floor(($cleanupSeconds-5)*1000-$cleanupWatch.Elapsed.TotalMilliseconds)
                if ($remaining -le 0) { throw [TimeoutException]::new('Endpoint Preferences cleanup exhausted its reserved exit wait.') }
                $result.exit_code=$session.WaitForExit($remaining); $result.exit_confirmed=$true
            }
            $session.Dispose(); $result.disposed=$true
        } catch { $result.cleanup_errors+=@($_.Exception.ToString()); $result.status='failed' }
    }
    $result.cleanup_elapsed_ms=$cleanupWatch.Elapsed.TotalMilliseconds
    if ($result.elapsed_ms -ge $businessSeconds*1000 -or $result.cleanup_elapsed_ms -ge $cleanupSeconds*1000) { $result.status='failed'; $result.timed_out=$true }
    Save-EndpointJson (Join-Path $output 'result.json') $result
}
if ($failure) { throw $failure }
if ($result.status -cne 'passed') { throw 'Endpoint Preferences failed its cleanup or deadline contract.' }