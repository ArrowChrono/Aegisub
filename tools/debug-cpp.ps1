#requires -Version 7.0
<#
.SYNOPSIS
Launch CDB for a native C++ executable, interactively or with bounded commands.
.DESCRIPTION
Run from the project root. Executable, working directory, source root, Natvis,
and artifact paths are resolved against the current directory. PDB files beside
the executable are loaded without changing global symbol settings.

CDB discovery: -DebuggerPath, CDBPATH (an executable, not a directory), PATH,
Windows SDK Debuggers, then the installed WinDbg package. A packaged debugger
may not be directly executable; use a standalone installation or -DebuggerPath.
No installation, package extraction, or persistent environment change is made.

Interactive mode uses the current terminal and is intended for a PTY session.
Use Ctrl-C to interrupt, then q to terminate CDB and its debuggee. Command modes
append q and have a finite timeout; debugger completion is not a test verdict.
CommandFile is read as UTF-8, and debugger scripts are written without a BOM.

Reference: https://vczh.net/Blog/CDB/ and the official debugging guidance at
https://github.com/vczh-libraries/Tools/blob/master/Copilot/Guidelines/Debugging.md

.EXAMPLE
./tools/debug-cpp.ps1 -Executable build-dir/RelWithDebInfo/app.exe
.EXAMPLE
./tools/debug-cpp.ps1 -Executable build-dir/RelWithDebInfo/tests.exe `
    -ArgumentList @('--filter', 'a test with spaces') -Command @('g') -TimeoutSeconds 30
.EXAMPLE
./tools/debug-cpp.ps1 -Executable build-gacui/RelWithDebInfo/AegisubGac.exe `
    -Natvis vendor/gacui/Import/vlpp.natvis -CommandFile build-dir/breakpoints.cdb
#>
[CmdletBinding(DefaultParameterSetName = 'Interactive')]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [string[]] $ArgumentList = @(),
    [string] $WorkingDirectory = '.',
    [string] $SourceRoot = '.',
    [string[]] $Natvis = @(),
    [string] $Artifacts = 'build-dir/artifacts/cdb',
    [string] $DebuggerPath,
    [Parameter(Mandatory, ParameterSetName = 'Commands')] [string[]] $Command,
    [Parameter(Mandatory, ParameterSetName = 'CommandFile')] [string] $CommandFile,
    [Parameter(ParameterSetName = 'Commands')]
    [Parameter(ParameterSetName = 'CommandFile')]
    [ValidateRange(1, 3600)] [int] $TimeoutSeconds = 60
)

$ErrorActionPreference = 'Stop'
if (-not $IsWindows) { throw 'CDB requires Windows.' }

function Resolve-File([string] $Path) {
    $item = Get-Item -LiteralPath $Path
    if ($item.PSIsContainer) { throw "Expected a file: $Path" }
    return $item.FullName
}

function Find-Debugger {
    if ($DebuggerPath) { return Resolve-File $DebuggerPath }
    if ($env:CDBPATH) { return Resolve-File $env:CDBPATH }
    $found = Get-Command cdb.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($found) { return $found.Source }
    foreach ($programFiles in @(${env:ProgramFiles(x86)}, $env:ProgramFiles)) {
        if (-not $programFiles) { continue }
        $candidate = Join-Path $programFiles 'Windows Kits/10/Debuggers/x64/cdb.exe'
        if (Test-Path -LiteralPath $candidate -PathType Leaf) { return $candidate }
    }
    $package = Get-AppxPackage -Name Microsoft.WinDbg -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($package) {
        $candidate = Join-Path $package.InstallLocation 'amd64/cdb.exe'
        if (Test-Path -LiteralPath $candidate -PathType Leaf) { return $candidate }
    }
    throw 'CDB was not found. Install Debugging Tools for Windows or provide -DebuggerPath / CDBPATH.'
}

function Quote-CdbPath([string] $Path) {
    if ($Path -match '["\r\n]') { throw 'A CDB script path cannot contain quotes or newlines.' }
    return '"' + $Path + '"'
}

$debugger = Find-Debugger
$executablePath = Resolve-File $Executable
$workingPath = (Resolve-Path -LiteralPath $WorkingDirectory).ProviderPath
$sourcePath = (Resolve-Path -LiteralPath $SourceRoot).ProviderPath
if (-not (Test-Path -LiteralPath $workingPath -PathType Container)) { throw 'WorkingDirectory must be a directory.' }
if (-not (Test-Path -LiteralPath $sourcePath -PathType Container)) { throw 'SourceRoot must be a directory.' }
$artifactDirectory = New-Item -ItemType Directory -Path $Artifacts -Force
$run = [IO.Path]::GetFileNameWithoutExtension([IO.Path]::GetRandomFileName())
$commandPath = Join-Path $artifactDirectory.FullName "$run.commands.txt"
$logPath = Join-Path $artifactDirectory.FullName "$run.debugger.log"
$startup = [Collections.Generic.List[string]]::new()
$startup.Add('l+s;l+t')
foreach ($path in $Natvis) { $startup.Add('.nvload ' + (Quote-CdbPath (Resolve-File $path))) }
$batch = $PSCmdlet.ParameterSetName -ne 'Interactive'
if ($batch) {
    if ($PSCmdlet.ParameterSetName -eq 'Commands') {
        foreach ($line in $Command) { $startup.Add($line) }
    }
    else { $startup.Add([IO.File]::ReadAllText((Resolve-File $CommandFile))) }
    $startup.Add('q')
}
[IO.File]::WriteAllLines($commandPath, $startup, [Text.UTF8Encoding]::new($false))
$arguments = @('-lines', '-o', '-srcpath', $sourcePath, '-y', (Split-Path -Parent $executablePath),
    '-logo', $logPath, '-cf', $commandPath, $executablePath) + $ArgumentList
Write-Host "Debugger log: $logPath"

if (-not $batch) {
    Push-Location -LiteralPath $workingPath
    try {
        & $debugger @arguments
        if ($LASTEXITCODE -ne 0) { throw "CDB exited with code $LASTEXITCODE. See $logPath" }
    }
    catch { throw "Could not complete CDB debugging: $($_.Exception.Message) Use -DebuggerPath for a directly executable standalone CDB; packaged WinDbg binaries may deny direct execution." }
    finally { Pop-Location }
    return
}

$start = [Diagnostics.ProcessStartInfo]::new()
$start.FileName = $debugger
$start.WorkingDirectory = $workingPath
$start.UseShellExecute = $false
$start.CreateNoWindow = $true
$start.RedirectStandardOutput = $true
$start.RedirectStandardError = $true
foreach ($argument in $arguments) { $start.ArgumentList.Add($argument) }
$process = [Diagnostics.Process]::new()
$process.StartInfo = $start
$started = $false
try {
    try { $started = $process.Start() }
    catch { throw "Could not launch CDB: $($_.Exception.Message) Use -DebuggerPath for a directly executable standalone CDB; packaged WinDbg binaries may deny direct execution." }
    $stdout = $process.StandardOutput.ReadToEndAsync()
    $stderr = $process.StandardError.ReadToEndAsync()
    $timedOut = -not $process.WaitForExit($TimeoutSeconds * 1000)
    if ($timedOut) { throw "CDB exceeded the $TimeoutSeconds second deadline; terminating its process tree. See $logPath" }
    if (-not [Threading.Tasks.Task]::WhenAll([Threading.Tasks.Task[]] @($stdout, $stderr)).Wait(5000)) {
        throw 'CDB output streams did not close within five seconds.'
    }
    $output = $stdout.GetAwaiter().GetResult()
    $errors = $stderr.GetAwaiter().GetResult()
    [IO.File]::WriteAllText((Join-Path $artifactDirectory.FullName "$run.stdout.txt"), $output)
    [IO.File]::WriteAllText((Join-Path $artifactDirectory.FullName "$run.stderr.txt"), $errors)
    Write-Output $output
    if ($errors) { Write-Warning $errors }
    if ($process.ExitCode -ne 0) { throw "CDB exited with code $($process.ExitCode). See $logPath" }
}
finally {
    try {
        if ($started -and -not $process.HasExited) {
            $process.Kill($true)
            if (-not $process.WaitForExit(5000)) { throw 'CDB did not exit after terminating its process tree.' }
        }
    }
    finally { $process.Dispose() }
}
