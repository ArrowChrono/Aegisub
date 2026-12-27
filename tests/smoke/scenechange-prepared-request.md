# Prepared SceneChange request E2E

This scenario verifies an API contract: a prepared keyframe request retains its
selected backend and cache token while a later request observes the current
preference. It deliberately changes the preference programmatically between
preparation and execution. It is **not a reproduction of a normal wx confirmation
dialog interaction**; that modal dialog disables the other windows in the same
process, including the ordinary Preferences route.

Run the scenario with LsmasNative, FFMS2 and cache-wrapped FFMS2. Each run
keeps one real provider open. Before scanning, it checks that `auto` selects
WWXD when both formats are available and falls back to Scxvid for YUV420P8-only
input. The test uses the real decoder, scanner, keyframe writer and backend selector. An isolated
`agi::Options` instance with `FLUSH_SKIP` supplies the preference without reading
or writing the user's profile.

The shared provider and `AsyncVideoProvider` API no longer exposes
`CanGenerateSceneChangeKeyframes` or `GetSceneChangeKeyframeCacheToken`.
Call `PrepareSceneChangeKeyframes` to obtain an optional request value, derive
the cache token from that value, and pass the same request as the first argument
to `GenerateSceneChangeKeyframes`. Project's public menu-facing
`CanGenerateSceneChangeKeyframes` remains available. A request captures the
decoder, selected stream, algorithm and provider function table by value. The
provider owns the video handle and must remain alive through execution.

## Build and runtime prerequisites

Run commands from the repository root. Build `scenechange-provider-smoke` using
the existing build directory and configuration, normally:

```powershell
cmake --build build-dir --config RelWithDebInfo --target scenechange-provider-smoke --parallel
```

Use the configured CMake executable if it is not on `PATH`. Keep the existing
adjacent runtime layout. WWXD comes from Aegisub.Runtime (shared or statically
linked) unless a compatible app-local `scenechange_wwxd` overrides it. The switch
scenario requires the dynamic `scenechange_xvid` provider too. Shared and static
hosts need the ABI-bearing `MIR.SceneChange` version pinned in the Runtime project.

On Windows, launch the following media preparation and smoke commands through
an owned, inactive private-desktop supervisor. The existing native GUI driver in
`tests/gui-automation/driver/PrivateDesktop.cs` provides that isolation; an
existing bounded private-command wrapper may also be reused. Do not switch to
the desktop, send global input, or access the normal application profile. Use a
finite outer deadline, and treat timeout or a nonzero exit status as failure.

## Representative fixture

Use a fresh artifact directory and generate a lossless 640-by-360, 25 fps video
containing four distinct 20-second segments: black, white, blue, and moving
`testsrc2` content. The result contains 2,000 frames, static scene cuts, and motion.
The four scans exercise 8,000 real decoded/analyzed frames on the same provider.

```powershell
$artifacts = 'build-dir/artifacts/scenechange-prepared-backend'
if (Test-Path $artifacts) { throw 'Use a fresh artifact directory' }
New-Item -ItemType Directory $artifacts | Out-Null
ffmpeg -nostdin -y -f lavfi -i "color=black:s=640x360:r=25:d=20" -f lavfi -i "color=white:s=640x360:r=25:d=20" -f lavfi -i "color=blue:s=640x360:r=25:d=20" -f lavfi -i "testsrc2=s=640x360:r=25:d=20" -filter_complex "[0:v][1:v][2:v][3:v]concat=n=4:v=1:a=0,format=yuv420p[v]" -map "[v]" -c:v ffv1 -threads 2 "$artifacts/scenes.mkv"
if ($LASTEXITCODE -ne 0) { throw 'Fixture generation failed' }
```

Preserve the fixture and its SHA-256. A previously generated identical fixture
can be reused without rerunning ffmpeg, but smoke outputs must be new.

## Execute and retain evidence

Run the block inside the owned private-desktop worker with a 180-second outer
deadline. Use fresh output directories and change the first argument to
`--decoder=ffms2` and `--decoder=ffms2-cache` for the other runs. The latter
requires the real frame cache wrapper. Use `--decoder=ffms2-native` on planar
YUV to verify playback in native mode before and after a scan. When omitted,
the decoder defaults to LsmasNative if compiled in, otherwise FFMS2.

```powershell
$ErrorActionPreference = 'Stop'
$artifacts = 'build-dir/artifacts/scenechange-prepared-backend'
$exe = 'build-dir/RelWithDebInfo/scenechange-provider-smoke.exe'
$process = $null
$result = [ordered]@{ passed = $false; timeout_seconds = 120; exit_code = $null }
try {
    $process = Start-Process -FilePath $exe -ArgumentList @('--decoder=lsmas', "$artifacts/scenes.mkv", "$artifacts/request", '--prepared-switch') -WindowStyle Hidden -PassThru -RedirectStandardOutput "$artifacts/smoke.stdout.log" -RedirectStandardError "$artifacts/smoke.stderr.log"
    if (!$process.WaitForExit(120000)) {
        $process.Kill($true)
        throw 'Prepared backend smoke exceeded 120 seconds'
    }
    $process.Refresh()
    $result.exit_code = $process.ExitCode
    if ($process.ExitCode -ne 0) { throw "Prepared backend smoke failed: $($process.ExitCode)" }
    $result.passed = $true
} finally {
    if ($process) { $process.Dispose() }
    $result.revision = git rev-parse HEAD
    $result.executable_sha256 = (Get-FileHash $exe).Hash
    $result.video_sha256 = (Get-FileHash "$artifacts/scenes.mkv").Hash
    $result | ConvertTo-Json | Set-Content "$artifacts/result.json"
}
```

Keep the private-desktop supervisor's ownership, timeout, and exit-status
evidence alongside `result.json`, both output logs, and the four generated
`request.*.kf.txt` files. Record the built target and configuration and preserve
the source diff or source hashes for an uncommitted build; the revision alone
does not identify uncommitted source. No successful output from an earlier build
is evidence for a later one.

## Assertions

| Output suffix | Preference at preparation | Preference at execution | Request token | Actual scanner |
| --- | --- | --- | --- | --- |
| `scxvid-prepared` | `scxvid` | `wwxd` | `scxvid` | `scxvid` |
| `wwxd-fresh` | `wwxd` | `wwxd` | `wwxd` | `wwxd-provider` |
| `wwxd-prepared` | `wwxd` | `scxvid` | `wwxd` | `wwxd-provider` |
| `scxvid-fresh` | `scxvid` | `scxvid` | `scxvid` | `scxvid` |

Each run must finish scanning the complete frame count with monotonic progress,
publish a readable, nonempty, strictly increasing keyframe vector within the
video frame range, and produce exactly one scanner event in section
`provider/scenechange/scanner` with message
`Scanning scene changes with backend: <expected backend>`.

That production event comes from the actual `Api` passed into
`Scan`, which supplies the native create/frame-commit calls;
it is not synthesized by the test from a cache token or current preference.
The test observes it through a log emitter and independently compares it with
the table above. The event alone is not success: full progress and successful
keyframe publication are also required. The entire prepared and fresh vectors
must match for each backend. Different algorithms are not required to produce
different cuts on a particular fixture.

The stdout log reports each scenario, execution-time preference, request token,
observed scanner event, frame count, and full keyframe list. Only completion of
all four cases prints `prepared-switch=passed` and exits with status zero.

## Decode, padding and recovery

Compare the four files across decoders byte for byte. The fixture above gives
`0,500,1000,1500` with each algorithm. For a normal or cancelled scan, pass
`<video> <output.kf.txt> 0,500,1000,1500 wwxd [77]` after the decoder option.
Repeat with `scxvid`. Frame 77 must cancel without creating the output. The
smoke seeks to the last frame and back and compares visible BGRA pixels,
dimensions and color space with the pre-scan frame.

For short format cases use 100 frames at 25 fps, alternating black and white
every 25 frames, and require exactly `0,25,50,75`. Use FFV1 with TV range for
64×48, 66×50 and 1920×1080 YUV420P, 65×49 gray (WWXD only), and 128×72
YUV422P, YUV444P, 10-bit planar YUV and BGR0. For example, run

```powershell
ffmpeg -nostdin -f lavfi -i 'nullsrc=s=128x72:r=25:d=4,geq=lum=16+219*(floor(N/25)-2*floor(N/50)):cb=128:cr=128' -pix_fmt yuv420p10le -color_range tv -c:v ffv1 -threads 1 cuts.mkv
```

Check packed YUYV422 with rawvideo in AVI and RGB24 with PNG in MOV, copying
the latter into a second MOV with `-metadata:s:v:0 rotate=90`. FFMS2 must keep
encoded dimensions throughout detection. The `ffms_scenechange` tests verify
signed strides, padding and guard bytes independently of codec output.
For GUI publication failures, run the [cache transaction scenarios](../gui-automation/scenechange-cache-native.md).
