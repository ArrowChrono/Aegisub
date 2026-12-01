param(
    [Parameter(Mandatory)] [string] $AegisubExe,
    [Parameter(Mandatory)] [string] $WorkDir,
    [Parameter(Mandatory)] [string] $Extension
)
$ErrorActionPreference = 'Stop'

$caseDir = Join-Path ([IO.Path]::GetFullPath($WorkDir)) ([IO.Path]::GetRandomFileName())
$profileDir = Join-Path $caseDir 'profile'
$userDir = Join-Path $profileDir 'user'
[void][IO.Directory]::CreateDirectory($userDir)
[IO.File]::WriteAllText((Join-Path $userDir 'config.json'), '{"Video":{"Open Audio":false,"Script Resolution Mismatch":0}}')
$mruFile = Join-Path $userDir 'mru.json'
[IO.File]::WriteAllText($mruFile, '{"Video":[]}')

# The built-in YUV4MPEG reader recognizes the contents. Only the filename varies.
$video = Join-Path $caseDir "clip.$Extension"
$frame = "YUV4MPEG2 W16 H16 F25:1 Ip A1:1 C420jpeg`nFRAME`n" + ('x' * (16 * 16 * 3 / 2))
[IO.File]::WriteAllText($video, $frame, [Text.Encoding]::ASCII)

$arguments = "--gui-test host --profile-dir `"$profileDir`" --artifacts `"$caseDir`" --open `"$video`""
$app = Start-Process -FilePath $AegisubExe -ArgumentList $arguments -PassThru
try {
    $ready = Join-Path $caseDir 'ready.json'
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while (!(Test-Path -LiteralPath $ready)) {
        if ($app.HasExited) { throw "Aegisub exited with code $($app.ExitCode) before startup completed in $caseDir" }
        if ($timer.Elapsed.TotalSeconds -gt 30) { throw "Timed out waiting for startup in $caseDir" }
        Start-Sleep -Milliseconds 100
    }

    $recent = (Get-Content -LiteralPath $mruFile -Raw | ConvertFrom-Json).Video
    if ($recent.Count -ne 1 -or [IO.Path]::GetFullPath($recent[0]) -ne $video) {
        throw "Expected '$video' in recent videos after startup, got [$($recent -join ', ')]."
    }
}
finally {
    # The GUI test host waits for an external driver after publishing ready.json.
    if (!$app.HasExited) {
        $app.Kill()
        if (!$app.WaitForExit(5000)) { throw "GUI test host did not exit in $caseDir" }
    }
    $app.Dispose()
}
Remove-Item -LiteralPath $caseDir -Recurse -Force
