#requires -Version 7.0
[CmdletBinding()]
param(
    [string] $Executable = 'build-dir/RelWithDebInfo/Aegisub.exe',
    [Parameter(Mandatory)] [string] $FixtureDirectory,
    [Parameter(Mandatory)] [string] $Artifacts,
    [string] $DecoderRuntimeDirectory,
    [switch] $SubtitlesOnly,
    [switch] $Worker,
    [string] $RunDirectory
)

$ErrorActionPreference = 'Stop'
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt') -or !(Test-Path -LiteralPath 'tools/gui-resize-probe.ps1')) {
    throw 'Run the UI-1 reference capture from the repository root.'
}
if ([IO.Path]::IsPathRooted($FixtureDirectory)) { throw 'FixtureDirectory must be repository-relative.' }
$fixturePath = [IO.Path]::GetFullPath($FixtureDirectory, $repo)
if (!$fixturePath.StartsWith($repo.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar,
        [StringComparison]::OrdinalIgnoreCase)) {
    throw 'FixtureDirectory must remain below the repository root.'
}
foreach ($name in @('ui1-input.ass', 'replacement.mkv')) {
    if (!(Test-Path -LiteralPath (Join-Path $fixturePath $name) -PathType Leaf)) {
        throw "Missing UI-1 fixture: $name"
    }
}
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($Artifacts, $repo)
$decoderPath = $null
if ($DecoderRuntimeDirectory) {
    if ([IO.Path]::IsPathRooted($DecoderRuntimeDirectory)) { throw 'DecoderRuntimeDirectory must be repository-relative.' }
    $decoderPath = (Resolve-Path -LiteralPath $DecoderRuntimeDirectory).Path
    if (!$decoderPath.StartsWith($repo.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar,
            [StringComparison]::OrdinalIgnoreCase)) {
        throw 'DecoderRuntimeDirectory must remain below the repository root.'
    }
}

if (!$Worker) {
    $RunDirectory = Join-Path $artifactsPath ('ui1-wx-reference-' + [Guid]::NewGuid().ToString('N'))
    foreach ($name in @('profile/AppData/Roaming', 'profile/AppData/Local', 'temp')) {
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
            '-Executable', $executablePath, '-FixtureDirectory', $FixtureDirectory,
            '-Artifacts', $artifactsPath, '-RunDirectory', $RunDirectory, '-Worker')) {
        $start.ArgumentList.Add($argument)
    }
    if ($DecoderRuntimeDirectory) {
        $start.ArgumentList.Add('-DecoderRuntimeDirectory')
        $start.ArgumentList.Add($DecoderRuntimeDirectory)
    }
    if ($SubtitlesOnly) { $start.ArgumentList.Add('-SubtitlesOnly') }
    $start.Environment['APPDATA'] = Join-Path $RunDirectory 'profile/AppData/Roaming'
    $start.Environment['LOCALAPPDATA'] = Join-Path $RunDirectory 'profile/AppData/Local'
    $start.Environment['USERPROFILE'] = Join-Path $RunDirectory 'profile'
    $start.Environment['TEMP'] = Join-Path $RunDirectory 'temp'
    $start.Environment['TMP'] = Join-Path $RunDirectory 'temp'
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $start
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $started = $false
    $timedOut = $false
    $exitCode = -1
    try {
        if (!$process.Start()) { throw 'Could not start the UI-1 capture supervisor worker.' }
        $started = $true
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit(90000)) {
            $timedOut = $true
            $process.Kill($true)
            if (!$process.WaitForExit(5000)) { throw 'Timed-out UI-1 capture process tree did not terminate.' }
        }
        $exitCode = $process.ExitCode
        if (!$stdout.Wait(2000) -or !$stderr.Wait(2000)) { throw 'Collecting UI-1 capture output exceeded its deadline.' }
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stdout.log'), $stdout.Result)
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stderr.log'), $stderr.Result)
    } finally {
        if ($started -and !$process.HasExited) {
            $process.Kill($true)
            $null = $process.WaitForExit(5000)
        }
        $process.Dispose()
        [ordered]@{
            status = $(if (!$timedOut -and $exitCode -eq 0) { 'captured' } else { 'failed' })
            timed_out = $timedOut
            worker_exit_code = $exitCode
            timeout_seconds = 90
            elapsed_ms = [Math]::Round($watch.Elapsed.TotalMilliseconds, 1)
            isolated_desktop = $true
            global_input = $false
        } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $RunDirectory 'supervisor.json') -Encoding utf8NoBOM
    }
    Write-Output ('UI-1 wx reference artifacts: ' + [IO.Path]::GetRelativePath($repo, $RunDirectory))
    if ($timedOut) { throw 'UI-1 reference capture exceeded its 90-second total deadline.' }
    if ($exitCode -ne 0) { throw 'UI-1 reference capture failed; inspect reference.json and stderr.log.' }
    return
}

if (!$RunDirectory) { throw 'Worker RunDirectory is required.' }
$outputPath = [IO.Path]::GetFullPath($RunDirectory, $repo)
if (!$outputPath.StartsWith($artifactsPath.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar,
        [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Worker outputs must remain under the requested artifacts directory.'
}
$profile = Join-Path $outputPath 'profile'
$hostOutput = Join-Path $outputPath 'host'
New-Item -ItemType Directory -Path (Join-Path $profile 'user'), $hostOutput -Force | Out-Null
foreach ($name in @('ui1-input.ass', 'replacement.mkv')) {
    Copy-Item -LiteralPath (Join-Path $fixturePath $name) -Destination (Join-Path $outputPath $name)
}
$hostBin = Join-Path $outputPath 'host-bin'
$hostRuntimes = Join-Path $hostBin 'runtimes'
New-Item -ItemType Directory -Path $hostRuntimes -Force | Out-Null
$sourceBin = Split-Path -Path $executablePath -Parent
$stagedExecutable = Join-Path $hostBin (Split-Path -Path $executablePath -Leaf)
Copy-Item -LiteralPath $executablePath -Destination $stagedExecutable
Get-ChildItem -LiteralPath $sourceBin -File -Filter '*.dll' | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $hostBin $_.Name)
}
$sourceRuntimes = Join-Path $sourceBin 'runtimes'
if (Test-Path -LiteralPath $sourceRuntimes -PathType Container) {
    Get-ChildItem -LiteralPath $sourceRuntimes -File -Filter '*.dll' | ForEach-Object {
        Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $hostRuntimes $_.Name)
    }
}
if ($decoderPath) {
    foreach ($name in @('lsmasnative.dll', 'ffms2.dll')) {
        $sourceDecoder = Join-Path $decoderPath $name
        $stagedDecoder = Join-Path $hostRuntimes $name
        if (!(Test-Path -LiteralPath $stagedDecoder -PathType Leaf) -and
            (Test-Path -LiteralPath $sourceDecoder -PathType Leaf)) {
            Copy-Item -LiteralPath $sourceDecoder -Destination $stagedDecoder
        }
    }
}
$lsmasPath = @((Join-Path $hostRuntimes 'lsmasnative.dll'), (Join-Path $hostBin 'lsmasnative.dll')) |
    Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
$ffmsPath = @((Join-Path $hostRuntimes 'ffms2.dll'), (Join-Path $hostBin 'ffms2.dll')) |
    Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
$provider = if ($lsmasPath) {
    'LsmasNative'
} elseif ($ffmsPath) {
    'FFmpegSource'
} else {
    $null
}
$config = @{
    App = @{ 'First Start' = $false; Auto = @{ Backup = $false; 'Check For Updates' = $false; 'Load Linked Files' = 0; Save = $false; 'Save on Every Change' = $false } }
    Audio = @{ Provider = $provider; Spectrum = $false; Display = @{ Skia = @{ Enabled = $false } }; Cache = @{ Type = 1 } }
    Video = @{ Provider = $provider; 'Open Audio' = $true; 'Skia Tools' = @{ Enabled = $false } }
}
$config | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $profile 'user/config.json') -Encoding utf8NoBOM

# Share the existing private-desktop process/window and passive BitBlt capture.
# This never switches the desktop, injects input, or touches the clipboard.
$source = Get-Content -LiteralPath 'tools/gui-resize-probe.ps1' -Raw
$definitions = [regex]::Matches($source, "(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
if ($definitions.Count -ne 1) { throw 'The private-desktop helper could not be located unambiguously.' }
Add-Type -TypeDefinition $definitions[0].Groups['code'].Value

$arguments = [string[]]@('--gui-test', 'host', '--profile-dir', $profile, '--artifacts', $hostOutput,
    '--open', (Join-Path $outputPath 'ui1-input.ass'))
if (!$SubtitlesOnly) { $arguments += @('--open', (Join-Path $outputPath 'replacement.mkv')) }
$session = $null
$readyObserved = $false
$watch = [Diagnostics.Stopwatch]::StartNew()
$result = [ordered]@{
    status = 'running'
    isolated_desktop = $true
    global_input = $false
    reference_mode = $(if ($SubtitlesOnly) { 'subtitles_only' } else { 'full_av' })
    fixture_ass_sha256 = (Get-FileHash -LiteralPath (Join-Path $outputPath 'ui1-input.ass') -Algorithm SHA256).Hash
    fixture_media_sha256 = (Get-FileHash -LiteralPath (Join-Path $outputPath 'replacement.mkv') -Algorithm SHA256).Hash
    executable_sha256 = (Get-FileHash -LiteralPath $executablePath -Algorithm SHA256).Hash
    decoder_provider = $provider
    decoder_runtime_sha256 = $(if ($provider) {
        Get-FileHash -LiteralPath $(if ($provider -eq 'LsmasNative') { $lsmasPath } else { $ffmsPath }) -Algorithm SHA256 | Select-Object -ExpandProperty Hash
    } else { $null })
    requested_size_semantics = 'wx native outer window, not GacUI client area'
    captures = @()
}
try {
    if (!$provider -and !$SubtitlesOnly) {
        throw 'The isolated wx host has neither LsmasNative nor FFmpegSource decoder runtime; supply -DecoderRuntimeDirectory or a staged wx build.'
    }
    $session = [ResizeProbeDesktop]::new($stagedExecutable, $arguments, $repo)
    $readyPath = Join-Path $hostOutput 'ready.json'
    while (!(Test-Path -LiteralPath $readyPath) -or !$session.FindMainWindow()) {
        if ($session.Process.HasExited) { throw 'Aegisub exited before GUI host ready.' }
        if ($watch.Elapsed.TotalSeconds -ge 65) { throw 'wx GUI host startup exceeded the bounded deadline.' }
        Start-Sleep -Milliseconds 100
    }
    $ready = Get-Content -LiteralPath $readyPath -Raw | ConvertFrom-Json
    if ($ready.host -ne 'gui-test' -or $ready.state -ne 'ready' -or $ready.process_id -ne $session.Process.Id) {
        throw 'GUI host ready.json did not identify this ready wx process.'
    }
    $readyObserved = $true
    Start-Sleep -Milliseconds 750
    foreach ($size in @(@(1280, 800), @(1040, 740), @(1600, 1000))) {
        if ($watch.Elapsed.TotalSeconds -ge 75) { throw 'UI-1 capture exceeded its worker deadline.' }
        $width, $height = $size
        $session.Resize($width, $height)
        Start-Sleep -Milliseconds 350
        $null = $session.Ping()
        $windows = $session.Windows()
        if (!$SubtitlesOnly -and @($windows | Where-Object { $_.Class -eq 'wxGLCanvas' -and $_.Visible }).Count -ne 1) {
            throw 'The real video did not create one visible wxGLCanvas in the UI-1 reference.'
        }
        $outer = $windows[0].Bounds
        $observedWidth = $outer.Right - $outer.Left
        $observedHeight = $outer.Bottom - $outer.Top
        $stem = "wx-$width`x$height"
        $windows | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $outputPath "$stem-windows.json") -Encoding utf8NoBOM
        if ($observedWidth -ne $width -or $observedHeight -ne $height) {
            throw "wx did not reach requested native outer size $width x $height."
        }
        $capturePath = Join-Path $outputPath "$stem-client.bmp"
        try {
            $colors = $session.Capture($capturePath)
        } catch {
            $result.captures += [ordered]@{
                requested_outer = @{ width = $width; height = $height }
                observed_outer = @{ width = $observedWidth; height = $observedHeight }
                windows = "$stem-windows.json"
                capture_status = 'unavailable'
                capture_error = $_.Exception.Message
            }
            throw
        }
        $bitmap = [IO.File]::ReadAllBytes($capturePath)
        $clientWidth = [BitConverter]::ToInt32($bitmap, 18)
        $clientHeight = -[BitConverter]::ToInt32($bitmap, 22)
        $entry = [ordered]@{
            requested_outer = @{ width = $width; height = $height }
            observed_outer = @{ width = $observedWidth; height = $observedHeight }
            observed_client = @{ width = $clientWidth; height = $clientHeight }
            bitmap = "$stem-client.bmp"
            windows = "$stem-windows.json"
            unique_colors = $colors
            capture_status = $(if ($colors -gt 16) { 'requires_visual_inspection' } else { 'unavailable' })
        }
        $result.captures += $entry
        if ($colors -le 16) { throw "Private-desktop surface capture unavailable at $width x $height; no visual pass claimed." }
    }
    if ($watch.Elapsed.TotalSeconds -ge 80) { throw 'UI-1 capture left insufficient time for bounded wx shutdown.' }
    $session.Close()
    $result.status = 'captured_requires_visual_inspection'
} catch {
    $result.status = 'failed'
    $result.error = $_.Exception.Message
    if ($null -ne $session -and !$readyObserved) {
        $diagnostic = [ordered]@{ ready_json_exists = (Test-Path -LiteralPath (Join-Path $hostOutput 'ready.json')) }
        try {
            $diagnostic.process_exited = $session.Process.HasExited
            $diagnostic.owned_main_window_found = $session.FindMainWindow()
            if ($diagnostic.owned_main_window_found) {
                $session.Windows() | ConvertTo-Json -Depth 5 |
                    Set-Content -LiteralPath (Join-Path $outputPath 'startup-windows.json') -Encoding utf8NoBOM
                $diagnostic.windows = 'startup-windows.json'
                try {
                    $colors = $session.Capture((Join-Path $outputPath 'startup-client.bmp'))
                    $diagnostic.capture = [ordered]@{
                        bitmap = 'startup-client.bmp'
                        unique_colors = $colors
                        status = $(if ($colors -gt 16) { 'requires_visual_inspection' } else { 'unavailable' })
                    }
                } catch {
                    $diagnostic.capture = [ordered]@{ status = 'unavailable'; error = $_.Exception.Message }
                }
            }
        } catch {
            $diagnostic.error = $_.Exception.Message
        }
        $result.startup_diagnostic = $diagnostic
    }
    throw
} finally {
    if ($null -ne $session) { $session.Dispose() }
    $result.elapsed_ms = [Math]::Round($watch.Elapsed.TotalMilliseconds, 1)
    $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'reference.json') -Encoding utf8NoBOM
}
