#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [ValidateSet('subtitle-properties')] [string] $Suite = 'subtitle-properties',
    [ValidateRange(20, 180)] [int] $TimeoutSeconds = 90,
    [switch] $Worker,
    [string] $RunDirectory
)

$ErrorActionPreference = 'Stop'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt') -or !(Test-Path -LiteralPath 'tools/gui-resize-probe.ps1')) {
    throw 'Run the GacUI runtime smoke from the repository root.'
}
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)

if (!$Worker) {
    $RunDirectory = Join-Path $artifactsPath ('gacui-' + $Suite + '-' + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $RunDirectory | Out-Null
    foreach ($name in @('profile', 'profile/AppData/Roaming', 'profile/AppData/Local', 'temp')) {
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
            '-Suite', $Suite,
            '-TimeoutSeconds', [string]$TimeoutSeconds, '-RunDirectory', $RunDirectory, '-Worker')) {
        $start.ArgumentList.Add($argument)
    }
    $start.Environment['APPDATA'] = Join-Path $RunDirectory 'profile/AppData/Roaming'
    $start.Environment['LOCALAPPDATA'] = Join-Path $RunDirectory 'profile/AppData/Local'
    $start.Environment['USERPROFILE'] = Join-Path $RunDirectory 'profile'
    $start.Environment['TEMP'] = Join-Path $RunDirectory 'temp'
    $start.Environment['TMP'] = Join-Path $RunDirectory 'temp'
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $start
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $timedOut = $false
    $exitCode = -1
    $started = $false
    $completed = $false
    try {
        if (!$process.Start()) { throw 'Could not start the isolated smoke supervisor.' }
        $started = $true
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit($TimeoutSeconds * 1000)) {
            $timedOut = $true
            $process.Kill($true)
            if (!$process.WaitForExit(5000)) { throw 'The timed-out smoke process tree did not terminate.' }
        }
        $exitCode = $process.ExitCode
        if (!$stdout.Wait(2000) -or !$stderr.Wait(2000)) { throw 'Collecting smoke output exceeded its deadline.' }
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stdout.log'), $stdout.Result)
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stderr.log'), $stderr.Result)
        $completed = $true
    } finally {
        if ($started -and !$process.HasExited) {
            $process.Kill($true)
            $null = $process.WaitForExit(5000)
        }
        $process.Dispose()
        [ordered]@{
            status = $(if ($completed -and !$timedOut -and $exitCode -eq 0) { 'passed' } else { 'failed' })
            timed_out = $timedOut
            worker_exit_code = $exitCode
            timeout_seconds = $TimeoutSeconds
            elapsed_ms = [Math]::Round($watch.Elapsed.TotalMilliseconds, 1)
            isolated_desktop = $true
            global_input = $false
            compatibility_pipeline_forced = $CompatibilityPipeline.IsPresent
        } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $RunDirectory 'supervisor.json') -Encoding utf8NoBOM
    }
    Write-Output ('Smoke artifacts: ' + [IO.Path]::GetRelativePath($repo, $RunDirectory))
    if ($timedOut) { throw 'The GacUI smoke exceeded its total deadline; its process tree was terminated.' }
    if ($exitCode -ne 0) { throw ('The GacUI smoke failed; inspect stderr.log and ' + $Suite + '-result.txt.') }
    Get-Content -LiteralPath (Join-Path $RunDirectory ($Suite + '-result.txt'))
    return
}

$outputPath = [IO.Path]::GetFullPath($RunDirectory, $repo)
if (!$outputPath.StartsWith($artifactsPath.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar,
        [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Worker outputs must remain under the requested artifacts directory.'
}
$source = Get-Content -LiteralPath 'tools/gui-resize-probe.ps1' -Raw
$definitions = [regex]::Matches($source, "(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
if ($definitions.Count -ne 1) { throw 'The existing isolated-desktop helper could not be located unambiguously.' }
Add-Type -TypeDefinition $definitions[0].Groups['code'].Value

$session = $null
try {
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $exitCode = $session.WaitForExit(($TimeoutSeconds - 10) * 1000)
    if ($exitCode -ne 0) { throw ('The runtime process exited with code ' + $exitCode) }
    $lines = @(Get-Content -LiteralPath (Join-Path $outputPath ($Suite + '-result.txt')))
    $expected = @('PASS PropertiesModalCancelAndValidation', 'PASS PropertiesAtomicHistoryAndSave', 'PASS PropertiesNoOpStaleIntentAndLifetime', 'STATUS passed')
    if (($lines -join "`n") -cne ($expected -join "`n")) {
        throw 'The process did not report every expected smoke assertion exactly once in order.'
    }
} finally {
    if ($null -ne $session) { $session.Dispose() }
}
