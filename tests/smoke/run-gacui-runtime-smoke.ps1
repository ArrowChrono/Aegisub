#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [ValidateSet('runtime', 'grid', 'editor', 'video', 'video-session', 'secondary-loader', 'secondary-identity', 'secondary-persistence', 'visual-tools', 'motion-track', 'visual-edit-document', 'video-details', 'video-jump', 'color-picker', 'workspace', 'media-commands', 'media-workflow', 'media-seek', 'timing', 'audio', 'playback', 'waveform', 'document-ops', 'clipboard', 'paste-over', 'hotkey', 'progress', 'skia-audio', 'audio-content', 'skia-audio-window', 'font-picker', 'style-editor', 'style-manager')] [string] $Suite = 'runtime',
    [string] $FixtureDirectory,
    [switch] $CompatibilityPipeline,
    [ValidateSet('opengl', 'libplacebo')] [string] $VideoRenderer = 'opengl',
    [switch] $ExpectBackendFailure,
    [switch] $RetireLostContext,
    [switch] $SceneChange,
    [switch] $NearCamera,
    [ValidateSet('drag', 'rect-clip', 'both')] [string] $VisualMotionApply,
    [switch] $MotionPrecision,
    [switch] $SmallCommands,
    [switch] $GridColumnAlignment,
    [switch] $CommandPublication,
    [ValidateRange(1024, 65535)] [int] $Port = 8947,
    [switch] $AssSemantics,
    [switch] $DrawingEndpoint,
    [switch] $AssAppearance,
    [switch] $TextDrag,
    [switch] $ColorTargetModel,
    [switch] $ColorSwatches,
    [switch] $SecondaryProviderPolicy,
    [switch] $SecondaryProviderRendered,
    [switch] $SecondaryProviderPreferences,
    [switch] $VisualRail,
    [switch] $SecondarySources,
    [switch] $SecondaryStyleWatch,
    [switch] $AssNativeMouseDiagnostic,
    [ValidateRange(20, 210)] [int] $TimeoutSeconds = 60,
    [switch] $Worker,
    [string] $RunDirectory
)

$ErrorActionPreference = 'Stop'
if ($Suite -ne 'motion-track' -and $TimeoutSeconds -gt 180) { throw 'Only the motion-track suite supports a supervisor budget over 180 seconds.' }
if (($CommandPublication -or $VisualRail -or $SecondarySources -or $SecondaryStyleWatch) -and $Suite -ne 'workspace') { throw 'Workspace modes require the workspace suite.' }
if ([int]$CommandPublication.IsPresent + [int]$VisualRail.IsPresent + [int]$SecondarySources.IsPresent + [int]$SecondaryStyleWatch.IsPresent -gt 1) { throw 'Select at most one workspace mode.' }
if ($SecondaryProviderPolicy -and $Suite -ne 'video-session') { throw 'SecondaryProviderPolicy requires the video-session suite.' }
if ($SecondaryProviderRendered -and $Suite -ne 'video-session') { throw 'SecondaryProviderRendered requires the video-session suite.' }
if ($SecondaryProviderPreferences -and $Suite -ne 'video-session') { throw 'SecondaryProviderPreferences requires the video-session suite.' }
if ([int]$SecondaryProviderPolicy.IsPresent + [int]$SecondaryProviderRendered.IsPresent + [int]$SecondaryProviderPreferences.IsPresent -gt 1) { throw 'Secondary provider modes are distinct.' }
if ($MotionPrecision -and $Suite -ne 'motion-track') { throw 'MotionPrecision requires the motion-track suite.' }
if ($NearCamera -and $Suite -ne 'visual-tools') { throw 'NearCamera requires the visual-tools suite.' }
if ($VisualMotionApply -and ($Suite -ne 'visual-tools' -or $NearCamera)) { throw 'VisualMotionApply requires the visual-tools suite without NearCamera.' }
if ($GridColumnAlignment -and $Suite -ne 'grid') { throw 'GridColumnAlignment requires the grid suite.' }
if ($SmallCommands -and $Suite -ne 'media-commands') { throw 'SmallCommands requires the media-commands suite.' }
$editorComponentModeCount = ([int]$AssSemantics.IsPresent + [int]$AssNativeMouseDiagnostic.IsPresent +
    [int]$DrawingEndpoint.IsPresent + [int]$AssAppearance.IsPresent + [int]$TextDrag.IsPresent +
    [int]$ColorTargetModel.IsPresent + [int]$ColorSwatches.IsPresent)
if ($editorComponentModeCount -gt 0 -and $Suite -ne 'editor') { throw 'ASS modes require the editor suite.' }
if ($editorComponentModeCount -gt 1) { throw 'ASS component modes are distinct.' }
if (($ExpectBackendFailure -or $RetireLostContext) -and $Suite -ne 'video') { throw 'Renderer failure injection requires the video suite.' }
if ($VideoRenderer -ne 'opengl' -and $Suite -notin @('video', 'visual-tools')) { throw 'Renderer variants require the video or visual-tools suite.' }
if ($ExpectBackendFailure -and ($VideoRenderer -ne 'libplacebo' -or $RetireLostContext)) { throw 'Unavailable-backend validation requires libplacebo without context-retirement injection.' }

function New-RuntimeDeadlineBudget([long]$SupervisorDeadline, [bool]$FailureDebugger) {
    if ($SupervisorDeadline -le 0) { throw 'A positive absolute supervisor deadline is required.' }
    # These are reservations inside the original timeout, not extra time after it.
    $collectionMilliseconds = if ($FailureDebugger) { 8000 } else { 0 }
    return [ordered]@{
        supervisor_deadline_tick = $SupervisorDeadline
        worker_deadline_tick = $SupervisorDeadline - 2000
        collection_deadline_tick = $SupervisorDeadline - 7000
        scenario_deadline_tick = $SupervisorDeadline - 7000 - $collectionMilliseconds
        collection_budget_ms = $collectionMilliseconds
        cleanup_budget_ms = 7000
        supervisor_cleanup_budget_ms = 2000
    }
}
function Get-RuntimeRemainingMilliseconds([long]$Deadline) {
    return [int][Math]::Max(0, [Math]::Min([int]::MaxValue, $Deadline - [Environment]::TickCount64))
}

$supervisorBeganTick = [Environment]::TickCount64
$supervisorDeadline = $supervisorBeganTick + $TimeoutSeconds * 1000
if ($Worker -and (![long]::TryParse($env:AEGISUB_GACUI_RUNTIME_SUPERVISOR_DEADLINE, [ref]$supervisorDeadline) -or $supervisorDeadline -le 0)) {
    throw 'The runtime worker requires its original absolute supervisor deadline.'
}
$runtimeBudget = New-RuntimeDeadlineBudget $supervisorDeadline (![string]::IsNullOrEmpty($env:AEGISUB_GACUI_RUNTIME_FAILURE_DEBUGGER))

$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt') -or !(Test-Path -LiteralPath 'tools/gui-resize-probe.ps1')) {
    throw 'Run the GacUI runtime smoke from the repository root.'
}
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)

if (!$Worker) {
    $RunDirectory = Join-Path $artifactsPath ('gacui-' + $Suite + '-' + [Guid]::NewGuid().ToString('N'))
    if ($Suite -eq 'editor' -and $editorComponentModeCount -eq 0) {
        # The longest fixture in EditorRecoveryCatalogSelectionAndGuardedFormatHandoffs
        # uses ordinary file streams and must fit in MAX_PATH including the terminator.
        $recoveryFixture = 'recovery-ui-profile/foreign-script/saved-autosave/WrongAuto.2026-10-21-00-00-00.AUTOSAVE.ass'
        $fixturePathLength = (Join-Path $RunDirectory $recoveryFixture).Length
        $maxPathLength = 259
        if ($fixturePathLength -gt $maxPathLength) {
            $excess = $fixturePathLength - $maxPathLength
            throw "The editor smoke recovery fixture '$recoveryFixture' would use $fixturePathLength characters (limit $maxPathLength). Shorten the resolved -ArtifactsRoot by at least $excess character(s)."
        }
    }
    New-Item -ItemType Directory -Path $RunDirectory | Out-Null
    $runtimeBudget | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $RunDirectory 'runtime-budget.json') -Encoding utf8NoBOM
    foreach ($name in @('profile', 'profile/AppData/Roaming', 'profile/AppData/Local', 'temp')) {
        New-Item -ItemType Directory -Path (Join-Path $RunDirectory $name) -Force | Out-Null
    }
    if ($Suite -eq 'workspace') {
        New-Item -ItemType Directory -Path (Join-Path $RunDirectory 'profile/user/combined visual dictionaries') -Force | Out-Null
        Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/spell-checker-dictionaries' -Destination (Join-Path $RunDirectory 'profile/user/dictionaries') -Recurse
        Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/spell-checker-dictionaries-next' -Destination (Join-Path $RunDirectory 'profile/user/combined visual dictionaries/字典') -Recurse
    }
    if ($Suite -in @('grid', 'editor', 'color-picker')) {
        if (!$FixtureDirectory) { throw 'The document smoke requires its repository fixture directory.' }
        $fixtures = (Resolve-Path -LiteralPath $FixtureDirectory).Path
        foreach ($name in @('unicode.ass', 'empty.ass', 'invalid.ass')) {
            Copy-Item -LiteralPath (Join-Path $fixtures $name) -Destination (Join-Path $RunDirectory $name)
        }
    }
    if ($Suite -in @('editor', 'media-commands') -or $SecondarySources) {
        Copy-Item -LiteralPath 'tests/fixtures/subtitle-intake' -Destination (Join-Path $RunDirectory 'subtitle-intake') -Recurse
    }
    if ($Suite -eq 'media-commands') {
        Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/subtitle-provider.ass.in' -Destination (Join-Path $RunDirectory 'video-provider-cycle.ass')
    }
    if ($Suite -eq 'editor') {
        Copy-Item -LiteralPath 'tests/fixtures/charset-intake' -Destination (Join-Path $RunDirectory 'charset-intake') -Recurse
    }
    if ($editorComponentModeCount -gt 0) {
        Copy-Item -LiteralPath 'src/libresrc/default_config.json' -Destination (Join-Path $RunDirectory 'syntax-default-config.json')
    }
    if ($ExpectBackendFailure) {
        $isolatedRuntime = Join-Path $RunDirectory 'runtime-without-libplacebo'
        New-Item -ItemType Directory -Path $isolatedRuntime | Out-Null
        Copy-Item -LiteralPath $executablePath -Destination $isolatedRuntime
        foreach ($dll in @(Get-ChildItem -LiteralPath ([IO.Path]::GetDirectoryName($executablePath)) -File -Filter '*.dll' | Where-Object Name -NotMatch 'placebo')) {
            Copy-Item -LiteralPath $dll.FullName -Destination $isolatedRuntime
        }
        $executablePath = Join-Path $isolatedRuntime ([IO.Path]::GetFileName($executablePath))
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
    if ($Suite -in @('media-workflow', 'media-seek', 'secondary-loader', 'secondary-identity') -and $FixtureDirectory) {
        $start.ArgumentList.Add('-FixtureDirectory')
        $start.ArgumentList.Add($FixtureDirectory)
    }
    if ($SceneChange) { $start.ArgumentList.Add('-SceneChange') }
    $null = $start.Environment.Remove('AEGISUB_GACUI_VISUAL_MOTION_APPLY')
    if ($VisualMotionApply) {
        $start.ArgumentList.Add('-VisualMotionApply')
        $start.ArgumentList.Add($VisualMotionApply)
        $start.Environment['AEGISUB_GACUI_VISUAL_MOTION_APPLY'] = $VisualMotionApply
    }
    $null = $start.Environment.Remove('AEGISUB_GACUI_VISUAL_NEAR_CAMERA')
    if ($NearCamera) {
        $start.ArgumentList.Add('-NearCamera')
        $start.Environment['AEGISUB_GACUI_VISUAL_NEAR_CAMERA'] = '1'
    }
    if ($SmallCommands) {
        $probe=[Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback,$Port)
        try { $probe.Start() } finally { $probe.Stop() }
        $start.ArgumentList.Add('-SmallCommands'); $start.ArgumentList.Add('-Port'); $start.ArgumentList.Add([string]$Port)
    }
    $null = $start.Environment.Remove('AEGISUB_GACUI_SMALL_COMMANDS')
    $null = $start.Environment.Remove('AEGISUB_GACUI_SMALL_COMMANDS_PORT')
    if ($SmallCommands) {
        $start.Environment['AEGISUB_GACUI_SMALL_COMMANDS'] = '1'
        $start.Environment['AEGISUB_GACUI_SMALL_COMMANDS_PORT'] = [string]$Port
    }
    if ($GridColumnAlignment) { $start.ArgumentList.Add('-GridColumnAlignment') }
    if ($CommandPublication) { $start.ArgumentList.Add('-CommandPublication') }
    if ($DrawingEndpoint) { $start.ArgumentList.Add('-DrawingEndpoint') }
    if ($AssAppearance) { $start.ArgumentList.Add('-AssAppearance') }
    if ($TextDrag) { $start.ArgumentList.Add('-TextDrag') }
    if ($ColorTargetModel) { $start.ArgumentList.Add('-ColorTargetModel') }
    if ($ColorSwatches) { $start.ArgumentList.Add('-ColorSwatches') }
    if ($SecondaryProviderPolicy) { $start.ArgumentList.Add('-SecondaryProviderPolicy') }
    if ($SecondaryProviderRendered) { $start.ArgumentList.Add('-SecondaryProviderRendered') }
    if ($SecondaryProviderPreferences) { $start.ArgumentList.Add('-SecondaryProviderPreferences') }
    if ($VisualRail) { $start.ArgumentList.Add('-VisualRail') }
    if ($SecondarySources) { $start.ArgumentList.Add('-SecondarySources') }
    if ($SecondaryStyleWatch) { $start.ArgumentList.Add('-SecondaryStyleWatch') }
    if ($AssSemantics) { $start.ArgumentList.Add('-AssSemantics') }
    if ($AssNativeMouseDiagnostic) { $start.ArgumentList.Add('-AssNativeMouseDiagnostic') }
    if ($MotionPrecision) { $start.ArgumentList.Add('-MotionPrecision') }
    if ($Suite -in @('video', 'visual-tools')) {
        $start.ArgumentList.Add('-VideoRenderer'); $start.ArgumentList.Add($VideoRenderer)
        $start.Environment['AEGISUB_GACUI_VIDEO_RENDERER'] = $VideoRenderer
    }
    if ($Suite -eq 'video') {
        $null = $start.Environment.Remove('AEGISUB_GACUI_VIDEO_EXPECT_BACKEND_FAILURE')
        if ($ExpectBackendFailure) { $start.Environment['AEGISUB_GACUI_VIDEO_EXPECT_BACKEND_FAILURE'] = '1' }
        $null = $start.Environment.Remove('AEGISUB_GACUI_VIDEO_RETIRE_LOST_CONTEXT')
        if ($RetireLostContext) { $start.Environment['AEGISUB_GACUI_VIDEO_RETIRE_LOST_CONTEXT'] = '1' }
        if ($ExpectBackendFailure) { $start.ArgumentList.Add('-ExpectBackendFailure') }
        if ($RetireLostContext) { $start.ArgumentList.Add('-RetireLostContext') }
    }
    $start.Environment['APPDATA'] = Join-Path $RunDirectory 'profile/AppData/Roaming'
    $start.Environment['LOCALAPPDATA'] = Join-Path $RunDirectory 'profile/AppData/Local'
    $start.Environment['USERPROFILE'] = Join-Path $RunDirectory 'profile'
    $start.Environment['TEMP'] = Join-Path $RunDirectory 'temp'
    $start.Environment['TMP'] = Join-Path $RunDirectory 'temp'
    if ($Suite -in @('video', 'media-commands', 'visual-tools', 'motion-track')) {
        $start.Environment['AEGISUB_OPENGL_FORCE_COMPATIBILITY_PIPELINE'] = $(if ($CompatibilityPipeline) { '1' } else { '0' })
    }
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $start
    $start.Environment['AEGISUB_GACUI_RUNTIME_SUPERVISOR_DEADLINE'] = [string]$runtimeBudget.supervisor_deadline_tick
    $timedOut = $false
    $exitCode = -1
    $started = $false
    $completed = $false
    $supervisorPrimary = $null
    try {
        if ((Get-RuntimeRemainingMilliseconds $runtimeBudget.scenario_deadline_tick) -le 0) { throw 'Smoke preparation exhausted the original scenario deadline.' }
        if (!$process.Start()) { throw 'Could not start the isolated smoke supervisor.' }
        $started = $true
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        if (!$process.WaitForExit((Get-RuntimeRemainingMilliseconds $runtimeBudget.worker_deadline_tick))) {
            $timedOut = $true
            $process.Kill($true)
            if (!$process.WaitForExit((Get-RuntimeRemainingMilliseconds $runtimeBudget.supervisor_deadline_tick))) { throw 'The timed-out smoke process tree did not terminate before the supervisor deadline.' }
        }
        $exitCode = $process.ExitCode
        if (![Threading.Tasks.Task]::WaitAll([Threading.Tasks.Task[]]@($stdout, $stderr), (Get-RuntimeRemainingMilliseconds $runtimeBudget.supervisor_deadline_tick))) { throw 'Collecting smoke output exceeded its deadline.' }
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stdout.log'), $stdout.Result)
        [IO.File]::WriteAllText((Join-Path $RunDirectory 'stderr.log'), $stderr.Result)
        $completed = $true
    } catch {
        $supervisorPrimary = $_
        throw
    } finally {
        try {
            if ($started -and !$process.HasExited) {
                $process.Kill($true)
                if (!$process.WaitForExit((Get-RuntimeRemainingMilliseconds $runtimeBudget.supervisor_deadline_tick))) { throw 'Supervisor cleanup did not confirm worker exit before its deadline.' }
            }
        } catch {
            if (!$supervisorPrimary -and !$timedOut) { throw }
            Write-Warning ('Supervisor cleanup also failed: ' + $_.Exception.Message)
        } finally {
            $process.Dispose()
            [ordered]@{
                status = $(if ($completed -and !$timedOut -and $exitCode -eq 0) { 'passed' } else { 'failed' })
                timed_out = $timedOut
                worker_exit_code = $exitCode
                timeout_seconds = $TimeoutSeconds
                elapsed_ms = [Environment]::TickCount64 - $supervisorBeganTick
                isolated_desktop = $true
                global_input = $false
                small_commands = $SmallCommands.IsPresent
                input_transport = $(if ($SmallCommands) { 'AutomationService HTTP Controls/IO' } else { 'owned native IO' })
                http_port = $(if ($SmallCommands) { $Port } else { $null })
                compatibility_pipeline_forced = $CompatibilityPipeline.IsPresent
                video_renderer = $VideoRenderer
                near_camera = $NearCamera.IsPresent
                expected_backend_failure = $ExpectBackendFailure.IsPresent
                retire_lost_context = $RetireLostContext.IsPresent
                drawing_endpoint_style = $DrawingEndpoint.IsPresent
                ass_appearance = $AssAppearance.IsPresent
                text_drag = $TextDrag.IsPresent
                color_target_model = $ColorTargetModel.IsPresent
                color_swatches = $ColorSwatches.IsPresent
                secondary_provider_policy = $SecondaryProviderPolicy.IsPresent
                secondary_provider_rendered = $SecondaryProviderRendered.IsPresent
                secondary_provider_preferences = $SecondaryProviderPreferences.IsPresent
                visual_rail = $VisualRail.IsPresent
                secondary_session_sources = $SecondarySources.IsPresent
                secondary_style_watch = $SecondaryStyleWatch.IsPresent
                ass_semantics = $AssSemantics.IsPresent
                ass_native_mouse_diagnostic = $AssNativeMouseDiagnostic.IsPresent
            } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $RunDirectory 'supervisor.json') -Encoding utf8NoBOM
        }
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
if ($Suite -in @('media-workflow', 'media-seek', 'secondary-loader', 'secondary-identity')) {
    if (!$FixtureDirectory -or [IO.Path]::IsPathRooted($FixtureDirectory)) {
        throw "The $Suite smoke requires a repository-relative fixture directory."
    }
    $fixtures = [IO.Path]::GetFullPath($FixtureDirectory, $repo)
    if (!$fixtures.StartsWith($repo.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar,
            [StringComparison]::OrdinalIgnoreCase)) {
        throw 'Media smoke fixtures must remain under the repository root.'
    }
    $fixtureNames = if ($Suite -eq 'media-seek') {
        @('cfr-aac.mp4', 'vfr-opus.mkv', 'reference.txt')
    } elseif ($Suite -in @('secondary-loader', 'secondary-identity')) {
        @('multi-ass-utf8.mkv')
    } else {
        @('primary.mkv', 'replacement.mkv', 'multitrack.mkv')
    }
    $fixtureDestination = $outputPath
    if ($Suite -in @('secondary-loader', 'secondary-identity')) {
        $fixtureDestination = Join-Path $outputPath 'fixtures'
        New-Item -ItemType Directory -Path $fixtureDestination | Out-Null
    }
    foreach ($name in $fixtureNames) {
        Copy-Item -LiteralPath (Join-Path $fixtures $name) -Destination (Join-Path $fixtureDestination $name)
    }
}
# Reuse the repository's isolated-desktop owner rather than creating a second
# native process/window automation implementation. No global input is sent.
$source = Get-Content -LiteralPath 'tools/gui-resize-probe.ps1' -Raw
$definitions = [regex]::Matches($source, "(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
if ($definitions.Count -ne 1) { throw 'The existing isolated-desktop helper could not be located unambiguously.' }
Add-Type -TypeDefinition $definitions[0].Groups['code'].Value

function Invoke-ToolbarUiaProbe($RequestPath, $Phase, $Session, [long]$ScenarioDeadline) {
    $ackPath = Join-Path $outputPath ('toolbar-probe-' + $Phase + '.ack')
    try {
        $request = Get-Content -LiteralPath $RequestPath -Raw | ConvertFrom-Json
        if ($request.phase -cne $Phase -or $request.window.pid -ne $Session.Process.Id -or
                $request.window.hwnd -le 0 -or !$request.window.desktopName -or !$request.window.title) {
            throw 'The toolbar UIA request does not identify the owned process and phase.'
        }
        $targets = @($request.targets)
        if ($targets.Count -ne 7 -or @($targets.name | Sort-Object -Unique).Count -ne 7) {
            throw 'The toolbar UIA request must identify seven distinct native controls.'
        }
        $rectangles = foreach ($target in $targets) {
            $bounds = @($target.nativeScreenBounds)
            if ($bounds.Count -ne 4 -or $target.selected -isnot [bool] -or $target.visuallyEnabled -isnot [bool]) {
                throw 'The toolbar UIA request is missing native bounds or literal state.'
            }
            foreach ($coordinate in $bounds) {
                if ($coordinate -isnot [long] -and $coordinate -isnot [int]) { throw 'Native toolbar coordinates must be integers.' }
            }
            $bounds -join ','
        }
        if (@($rectangles | Sort-Object -Unique).Count -ne 7) { throw 'Native toolbar screen rectangles must be distinct.' }
        $probePath = Join-Path $outputPath ('toolbar-uia-' + $Phase + '.json')
        $start = [Diagnostics.ProcessStartInfo]::new()
        $start.FileName = 'powershell.exe'
        $start.WorkingDirectory = $repo
        $start.UseShellExecute = $false
        $start.CreateNoWindow = $true
        $start.RedirectStandardOutput = $true
        $start.RedirectStandardError = $true
        foreach ($argument in @('-NoLogo', '-NoProfile', '-NonInteractive', '-Mta', '-File',
                (Join-Path $repo 'tests/smoke/assert-gacui-isolated-desktop-uia.ps1'),
                '-NativeWindowHandle', [string]$request.window.hwnd, '-ExpectedProcessId', [string]$Session.Process.Id,
                '-DesktopName', $request.window.desktopName, '-ExpectedWindowName', $request.window.title,
                '-OutputPath', $probePath, '-Action', 'InspectButtonBounds', '-Value', ($rectangles -join ';'))) {
            $start.ArgumentList.Add($argument)
        }
        $probe = [Diagnostics.Process]::new()
        $probe.StartInfo = $start
        $started = $false
        try {
            if (!$probe.Start()) { throw 'Could not start the isolated toolbar UIA observer.' }
            $started = $true
            $stdout = $probe.StandardOutput.ReadToEndAsync()
            $stderr = $probe.StandardError.ReadToEndAsync()
            $finished = $probe.WaitForExit([Math]::Min(8000, (Get-RuntimeRemainingMilliseconds $ScenarioDeadline)))
            if (!$finished) {
                $probe.Kill($true)
                if (!$probe.WaitForExit([Math]::Min(2000, (Get-RuntimeRemainingMilliseconds $ScenarioDeadline)))) { throw 'The timed-out toolbar UIA observer did not terminate.' }
            }
            if (![Threading.Tasks.Task]::WaitAll([Threading.Tasks.Task[]]@($stdout, $stderr), [Math]::Min(1000, (Get-RuntimeRemainingMilliseconds $ScenarioDeadline)))) { throw 'Collecting toolbar UIA output exceeded its deadline.' }
            [IO.File]::WriteAllText((Join-Path $outputPath ('toolbar-uia-' + $Phase + '.stdout.log')), $stdout.Result)
            [IO.File]::WriteAllText((Join-Path $outputPath ('toolbar-uia-' + $Phase + '.stderr.log')), $stderr.Result)
            if (!$finished) { throw 'The isolated toolbar UIA observer exceeded eight seconds.' }
            if ($probe.ExitCode -ne 0) { throw 'The isolated toolbar UIA observer failed; inspect its JSON and stderr artifacts.' }
        } finally {
            if ($started -and !$probe.HasExited) { $probe.Kill($true); $null = $probe.WaitForExit([Math]::Min(2000, (Get-RuntimeRemainingMilliseconds $ScenarioDeadline))) }
            $probe.Dispose()
        }
        $result = Get-Content -LiteralPath $probePath -Raw | ConvertFrom-Json
        $actual = @($result.observation.Action.Targets)
        if ($result.status -cne 'passed' -or $result.observation.Action.Completed -ne $true -or $actual.Count -ne 7) {
            throw 'The isolated toolbar UIA observer did not complete all seven native targets.'
        }
        $runtimeIds = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
        for ($index = 0; $index -lt $targets.Count; ++$index) {
            $expected = $targets[$index]
            $state = $actual[$index]
            if ($state.ControlType -cne 'ControlType.Button' -or $state.Enabled -ne $expected.visuallyEnabled -or
                    $state.InvokePatternAvailable -ne $true -or $state.TogglePatternAvailable -ne $false -or
                    $state.SelectionItemPatternAvailable -ne $false -or @($state.RuntimeId).Count -eq 0 -or
                    !$runtimeIds.Add(($state.RuntimeId -join ','))) {
                throw ('The native toolbar UIA identity or enabled state differs for ' + $expected.name)
            }
            if (@($state.Bounds).Count -ne 4) { throw 'The toolbar UIA screen rectangle is missing.' }
            for ($coordinate = 0; $coordinate -lt 4; ++$coordinate) {
                if ($state.Bounds[$coordinate] -ne $expected.nativeScreenBounds[$coordinate]) {
                    throw ('The toolbar UIA screen rectangle changed while observing ' + $expected.name)
                }
            }
        }
        [IO.File]::WriteAllText(($ackPath + '.tmp'), 'PASS')
        Move-Item -LiteralPath ($ackPath + '.tmp') -Destination $ackPath
    } catch {
        [IO.File]::WriteAllText(($ackPath + '.tmp'), ('FAIL ' + $_.Exception.Message))
        Move-Item -LiteralPath ($ackPath + '.tmp') -Destination $ackPath
        throw
    }
}

function Stop-RuntimeSession($Session, $Receipt, [long]$Deadline) {
    $record = [ordered]@{status='not_started'; pid=$Receipt.pid; started_tick=[Environment]::TickCount64; deadline_tick=$Deadline; target_debugger_attached=$null; exit_confirmed=$false; error=$null}
    try {
        if (!$Session) { $record.status='no_owned_target'; return }
        $target = $Session.Process
        if (!$target.HasExited -and $Receipt -and ($target.Id -ne $Receipt.pid -or $target.StartTime.ToUniversalTime().ToString('O') -cne $Receipt.start_utc -or
            ![string]::Equals([RuntimeFailureNative]::ImagePath($target), $Receipt.path, [StringComparison]::OrdinalIgnoreCase))) { throw 'Owned runtime cleanup target changed PID, executable or start time.' }
        try {
            if (!$target.HasExited) { $record.target_debugger_attached = [RuntimeFailureNative]::IsBeingDebugged($target) }
        } finally {
            # The session retains its original process handle even if receipt or
            # debugger-state observation failed; those failures must not leak it.
            $Session.DisposeBefore($Deadline)
        }
        $record.exit_confirmed = $true
        $record.status = 'completed'
    } catch {
        $record.status = 'cleanup_failed'
        $record.error = $_.Exception.Message
        throw
    } finally {
        $record.finished_tick = [Environment]::TickCount64
        $record | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'runtime-cleanup.json') -Encoding utf8NoBOM
    }
}

function Assert-RuntimeDebuggerImage([string]$Path) {
    # Reject malformed images without entering the OS loader: CreateProcess can
    # otherwise spend the collection reservation just reporting a bad image.
    $stream = [IO.File]::OpenRead($Path)
    try {
        $image = [System.Reflection.PortableExecutable.PEReader]::new($stream)
        try {
            if (!$image.PEHeaders.PEHeader -or
                !($image.PEHeaders.CoffHeader.Characteristics -band [System.Reflection.PortableExecutable.Characteristics]::ExecutableImage) -or
                ($image.PEHeaders.CoffHeader.Characteristics -band [System.Reflection.PortableExecutable.Characteristics]::Dll)) {
                throw 'The runtime failure debugger must be a Windows executable image.'
            }
        } finally { $image.Dispose() }
    } finally { $stream.Dispose() }
}

function Save-RuntimeFailureEvidence($Session, $Receipt, $Budget) {
    $began = [Environment]::TickCount64
    $deadline = [Math]::Min($began + $Budget.collection_budget_ms, $Budget.collection_deadline_tick)
    $record = [ordered]@{status='not_started'; pid=$Receipt.pid; path=$Receipt.path; start_utc=$Receipt.start_utc; max_ms=$Budget.collection_budget_ms; cleanup_reserved_ms=$Budget.cleanup_budget_ms; started_tick=$began; deadline_tick=$deadline; dump_present=$false; dump_complete=$null; detached=$null; collector_exit_code=$null; collector_exited=$false; error=$null}
    $debugger = $null
    $started = $false
    $stdout = $null
    $stderr = $null
    try {
        if (!$Session -or !$Receipt) { $record.status='no_owned_target'; return }
        $target = $Session.Process
        if ($target.HasExited) { $record.status='target_exited'; return }
        if ($target.Id -ne $Receipt.pid -or $target.StartTime.ToUniversalTime().ToString('O') -cne $Receipt.start_utc -or
            ![string]::Equals([RuntimeFailureNative]::ImagePath($target), $Receipt.path, [StringComparison]::OrdinalIgnoreCase)) { throw 'Owned runtime failure target changed PID, executable or start time.' }
        $record.windows = @([RuntimeFailureNative]::Windows($Session.OwnedDesktopHandle, $target.Id) | ForEach-Object { @{hwnd=$_[0]; pid=$_[1]; tid=$_[2]} })
        $record.thread_ids = @($target.Threads | ForEach-Object Id)
        if ($deadline - [Environment]::TickCount64 -lt 2000) { $record.status='deadline_exhausted'; return }
        Assert-RuntimeDebuggerImage $env:AEGISUB_GACUI_RUNTIME_FAILURE_DEBUGGER
        $commands = '.lastevent; .effmach; ~* kb 0n64; .dump /m "failure.dmp"; .detach; q'
        [IO.File]::WriteAllText((Join-Path $outputPath 'failure.cdb'), $commands, [Text.Encoding]::ASCII)
        $start = [Diagnostics.ProcessStartInfo]::new($env:AEGISUB_GACUI_RUNTIME_FAILURE_DEBUGGER)
        $start.WorkingDirectory = $outputPath
        $start.UseShellExecute = $false
        $start.CreateNoWindow = $true
        $start.WindowStyle = [Diagnostics.ProcessWindowStyle]::Hidden
        $start.RedirectStandardOutput = $true
        $start.RedirectStandardError = $true
        $symbols = [IO.Path]::GetDirectoryName($Receipt.path)
        $start.Environment['_NT_SYMBOL_PATH'] = $symbols
        $start.Environment['_NT_ALT_SYMBOL_PATH'] = ''
        foreach ($argument in @('-pd','-p',[string]$target.Id,'-y',$symbols,'-cf','failure.cdb','-logo','failure-cdb.log')) { $start.ArgumentList.Add($argument) }
        if ($target.HasExited) { $record.status='target_exited'; return }
        if ($target.Id -ne $Receipt.pid -or $target.StartTime.ToUniversalTime().ToString('O') -cne $Receipt.start_utc -or
            ![string]::Equals([RuntimeFailureNative]::ImagePath($target), $Receipt.path, [StringComparison]::OrdinalIgnoreCase)) { throw 'Owned runtime target identity changed immediately before CDB attach.' }
        if ((Get-RuntimeRemainingMilliseconds $deadline) -lt 2000) { $record.status='deadline_exhausted'; return }
        $debugger = [Diagnostics.Process]::new()
        $debugger.StartInfo = $start
        if (!$debugger.Start()) { throw 'Owned runtime failure debugger did not start.' }
        $started = $true
        $record.collector_pid = $debugger.Id
        $stdout = $debugger.StandardOutput.ReadToEndAsync()
        $stderr = $debugger.StandardError.ReadToEndAsync()
        $remaining = [int][Math]::Max(0, [Math]::Min(6000, $deadline - [Environment]::TickCount64 - 2000))
        if ($remaining -gt 0 -and $debugger.WaitForExit($remaining)) { $record.collector_exit_code=$debugger.ExitCode; $record.status='completed' }
        else { $record.status='timed_out' }
    } catch { $record.status='capture_failed'; $record.error=$_.Exception.Message }
    finally {
        if ($debugger) {
            try {
                if ($started -and !$debugger.HasExited) {
                    $record.forced_collector_termination=$true
                    $record.target_execution_after_capture='unknown_after_forced_collector_exit'
                    $debugger.Kill()
                    $remaining = [int][Math]::Max(0, [Math]::Min(1000, $deadline - [Environment]::TickCount64))
                    if ($remaining -gt 0) { $null=$debugger.WaitForExit($remaining) }
                }
                if ($started) { $record.collector_exited = $debugger.HasExited }
                if ($stdout -and $stderr) {
                    $remaining = [int][Math]::Max(0, $deadline - [Environment]::TickCount64)
                    if ($remaining -gt 0) { $null=[Threading.Tasks.Task]::WaitAll([Threading.Tasks.Task[]]@($stdout,$stderr),$remaining) }
                    $record.output_complete=$stdout.IsCompletedSuccessfully -and $stderr.IsCompletedSuccessfully
                    $transport=''
                    if ($stdout.IsCompletedSuccessfully) { $transport+=$stdout.Result }
                    if ($stderr.IsCompletedSuccessfully) { $transport+=$stderr.Result }
                    [IO.File]::WriteAllText((Join-Path $outputPath 'failure-cdb-transport.log'),$transport)
                    $record.dump_complete=if($transport -cmatch '(?m)^Dump successfully written\r?$'){$true}elseif($record.output_complete){$false}else{$null}
                    $record.detached=if($transport -cmatch '(?m)^Detached\r?$'){$true}elseif($record.output_complete){$false}else{$null}
                }
            } catch { $record.status='capture_failed'; $record.cleanup_error=$_.Exception.Message }
            finally { $debugger.Dispose() }
        }
        $record.dump_present=Test-Path -LiteralPath (Join-Path $outputPath 'failure.dmp') -PathType Leaf
        $record.finished_tick=[Environment]::TickCount64
        $record.elapsed_ms=$record.finished_tick-$began
        $record.deadline_exceeded=$record.finished_tick -gt $deadline
        if ($record.status -ceq 'completed' -and $record.deadline_exceeded) { $record.status='timed_out' }
        if ($record.status -ceq 'completed' -and ($record.collector_exit_code -ne 0 -or !$record.dump_present -or $record.dump_complete -ne $true -or $record.detached -ne $true)) { $record.status='capture_failed' }
        $record | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $outputPath 'failure-debugger.json') -Encoding utf8NoBOM
    }
}
if ($env:AEGISUB_GACUI_RUNTIME_FAILURE_DEBUGGER -and !(Test-Path -LiteralPath $env:AEGISUB_GACUI_RUNTIME_FAILURE_DEBUGGER -PathType Leaf)) { throw 'Requested runtime failure debugger does not exist.' }
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class RuntimeFailureNative {
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, ExactSpelling=true, SetLastError=true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool QueryFullProcessImageNameW(Microsoft.Win32.SafeHandles.SafeProcessHandle process,
        uint flags, [Out] char[] path, ref uint size);
    public static string ImagePath(System.Diagnostics.Process process) {
        var path = new char[32768];
        uint size = (uint)path.Length;
        if (!QueryFullProcessImageNameW(process.SafeHandle, 0, path, ref size))
            throw new Win32Exception(Marshal.GetLastWin32Error(), "QueryFullProcessImageName failed");
        return new string(path, 0, checked((int)size));
    }
    [DllImport("kernel32.dll", SetLastError=true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool CheckRemoteDebuggerPresent(Microsoft.Win32.SafeHandles.SafeProcessHandle process,
        [MarshalAs(UnmanagedType.Bool)] out bool present);
    public static bool IsBeingDebugged(System.Diagnostics.Process process) {
        bool present;
        if (!CheckRemoteDebuggerPresent(process.SafeHandle, out present))
            throw new Win32Exception(Marshal.GetLastWin32Error(), "CheckRemoteDebuggerPresent failed");
        return present;
    }
    [UnmanagedFunctionPointer(CallingConvention.Winapi)]
    [return: MarshalAs(UnmanagedType.Bool)]
    delegate bool Callback(IntPtr window, IntPtr data);
    [DllImport("user32.dll", SetLastError=true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool EnumDesktopWindows(IntPtr desktop, Callback callback, IntPtr data);
    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool EnumChildWindows(IntPtr window, Callback callback, IntPtr data);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    public static long[][] Windows(IntPtr desktop, int owner) {
        var result = new List<long[]>();
        Callback child = (window, data) => { uint process; uint thread=GetWindowThreadProcessId(window,out process); if(process==owner) result.Add(new long[]{window.ToInt64(),process,thread}); return true; };
        Callback root = (window, data) => { uint process; GetWindowThreadProcessId(window,out process); if(process==owner) { child(window,IntPtr.Zero); EnumChildWindows(window,child,IntPtr.Zero); } return true; };
        if (!EnumDesktopWindows(desktop, root, IntPtr.Zero)) {
            // An empty desktop can return false without setting a Win32 error.
            int error = Marshal.GetLastWin32Error();
            if (error != 0) throw new Win32Exception(error);
        }
        GC.KeepAlive(child); GC.KeepAlive(root); return result.ToArray();
    }
}
'@

$session = $null
$ownedReceipt = $null
$primary = $null
try {
    $env:AEGISUB_GACUI_COMMAND_PUBLICATION_ONLY = $(if ($CommandPublication) { '1' } else { $null })
    $env:AEGISUB_GACUI_GRID_COLUMN_ALIGNMENT_ONLY = $(if ($GridColumnAlignment) { '1' } else { $null })
    $env:AEGISUB_GACUI_VISUAL_RAIL_ONLY = $(if ($VisualRail) { '1' } else { $null })
    $env:AEGISUB_GACUI_SECONDARY_STYLE_WATCH_ONLY = $(if ($SecondaryStyleWatch) { '1' } else { $null })
    $env:AEGISUB_GACUI_SECONDARY_SOURCES_ONLY = $(if ($SecondarySources) { '1' } else { $null })
    $env:AEGISUB_GACUI_SECONDARY_PROVIDER_ONLY = $(if ($SecondaryProviderPolicy) { '1' } else { $null })
    $env:AEGISUB_GACUI_SECONDARY_PROVIDER_RENDERED_ONLY = $(if ($SecondaryProviderRendered) { '1' } else { $null })
    $env:AEGISUB_GACUI_SECONDARY_PROVIDER_PREFERENCES_ONLY = $(if ($SecondaryProviderPreferences) { '1' } else { $null })
    if ($Suite -eq 'editor') {
        $env:AEGISUB_GACUI_ASS_SEMANTICS_ONLY = $(if ($AssSemantics -or $AssNativeMouseDiagnostic) { '1' } else { $null })
        $env:AEGISUB_GACUI_ASS_NATIVE_MOUSE_DIAGNOSTIC = $(if ($AssNativeMouseDiagnostic) { '1' } else { $null })
        $env:AEGISUB_GACUI_ACTIVE_EDITOR_COMMANDS_ONLY = $null
        $env:AEGISUB_GACUI_ENDPOINT_STYLE_ONLY = $(if ($DrawingEndpoint) { '1' } else { $null })
        $env:AEGISUB_GACUI_ASS_APPEARANCE_ONLY = $(if ($AssAppearance) { '1' } else { $null })
        $env:AEGISUB_GACUI_TEXT_DRAG = $(if ($TextDrag) { '1' } else { $null })
        $env:AEGISUB_GACUI_COLOR_TARGET_MODEL_ONLY = $(if ($ColorTargetModel) { '1' } else { $null })
        $env:AEGISUB_GACUI_COLOR_SWATCHES_ONLY = $(if ($ColorSwatches) { '1' } else { $null })
    }
    $env:AEGISUB_GACUI_MOTION_RELOAD = $null
    $env:AEGISUB_GACUI_MOTION_PRECISION = $(if ($MotionPrecision) { '1' } else { $null })
    $env:AEGISUB_GACUI_VISUAL_MOTION_APPLY = $(if ($VisualMotionApply) { $VisualMotionApply } else { $null })
    $env:AEGISUB_GACUI_VISUAL_NEAR_CAMERA = $(if ($NearCamera) { '1' } else { $null })
    if ((Get-RuntimeRemainingMilliseconds $runtimeBudget.scenario_deadline_tick) -le 0) { throw 'Worker preparation exhausted the original scenario deadline.' }
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    if ($TextDrag) {
        $spawn = [ordered]@{pid=$session.Process.Id; expected_path=$executablePath; start_utc=$session.Process.StartTime.ToUniversalTime().ToString('O'); actual_path=$null}
        $spawn | ConvertTo-Json | Set-Content (Join-Path $outputPath 'text-drag-process.json') -Encoding utf8NoBOM
        $spawn.actual_path = [RuntimeFailureNative]::ImagePath($session.Process)
        $spawn | ConvertTo-Json | Set-Content (Join-Path $outputPath 'text-drag-process.json') -Encoding utf8NoBOM
        if ([string]::IsNullOrEmpty($spawn.actual_path)) { throw 'Text drag process identity is unavailable' }
        if ($spawn.actual_path -ine $executablePath) { throw 'Text drag launched a different image' }
    }
    $ownedReceipt = [ordered]@{pid=$session.Process.Id; path=[RuntimeFailureNative]::ImagePath($session.Process); start_utc=$session.Process.StartTime.ToUniversalTime().ToString('O')}
    if (![string]::Equals($ownedReceipt.path,$executablePath,[StringComparison]::OrdinalIgnoreCase)) { throw 'Runtime launch receipt does not match the requested executable.' }
    $ownedReceipt | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'owned-process.json') -Encoding utf8NoBOM
    $observeToolbarUia = $Suite -eq 'workspace' -and !$CommandPublication -and !$VisualRail -and !$SecondarySources -and !$SecondaryStyleWatch
    if ($observeToolbarUia) {
        $phases = @('initial', 'opposite', 'disabled')
        $phaseIndex = 0
        while (!$session.Process.HasExited) {
            $remaining = Get-RuntimeRemainingMilliseconds $runtimeBudget.scenario_deadline_tick
            if ($remaining -le 0) { throw 'The runtime process exceeded its total deadline.' }
            if ($phaseIndex -lt $phases.Count) {
                $phase = $phases[$phaseIndex]
                $requestPath = Join-Path $outputPath ('toolbar-probe-' + $phase + '.json')
                if (Test-Path -LiteralPath $requestPath) {
                    Invoke-ToolbarUiaProbe $requestPath $phase $session $runtimeBudget.scenario_deadline_tick
                    ++$phaseIndex
                }
            }
            Start-Sleep -Milliseconds 10
        }
        $remaining = Get-RuntimeRemainingMilliseconds $runtimeBudget.scenario_deadline_tick
        if ($remaining -le 0) { throw 'The runtime process exceeded its total deadline.' }
        $exitCode = $session.WaitForExit($remaining)
    } else {
        $exitCode = $session.WaitForExit((Get-RuntimeRemainingMilliseconds $runtimeBudget.scenario_deadline_tick))
    }
    if ($RetireLostContext) {
        $markers = @(Get-Content -LiteralPath (Join-Path $outputPath 'video-context-retirement.txt'))
        if ($exitCode -ne 86 -or ($markers -join "`n") -cne "before-retirement`nentered-terminate") { throw 'Lost-context retirement must reach the exact fail-fast boundary and exit 86.' }
        [IO.File]::WriteAllText((Join-Path $outputPath 'video-result.txt'), "PASS CompositedSurfaceFailsFastWhenRetirementLosesContext`nSTATUS passed`n")
        return
    }
    if ($exitCode -ne 0) { throw ('The runtime process exited with code ' + $exitCode) }
    $lines = @(Get-Content -LiteralPath (Join-Path $outputPath ($Suite + '-result.txt')))
    if ($Suite -eq 'workspace') {
        # A reported scene failure explains why later UIA phases never ran.
        $failureIndex = [Array]::IndexOf($lines, 'STATUS failed')
        if ($failureIndex -ge 0) {
            $diagnostic = $lines | Select-Object -Skip ($failureIndex + 1)
            throw ("The workspace reported a failure.`n" + ($diagnostic -join "`n"))
        }
        if ($observeToolbarUia -and $phaseIndex -ne $phases.Count) { throw 'The workspace did not complete all three isolated toolbar UIA observations.' }
    }
    $expected = if ($TextDrag) { @(
        'PASS BodyDragPreviewIsNonMutatingAndNativeGpuMarkerDisappears',
        'PASS BodyDragMoveRightPreservesSelectedActiveAndOneGlobalHistory',
        'PASS BodyDragReverseMoveLeftPreservesUnicodeAndDirectedBookmark',
        'PASS BodyDragCtrlCopyRightPreservesSourceAndOneGlobalHistory',
        'PASS BodyDragReverseCtrlCopyLeftPreservesDirectedBookmark',
        'PASS BodyDragCopyMarkerHasDistinctWidthAndRealCaptureLossClearsPixels',
        'PASS BodyDragMoveAndCopyInsideOrOnEitherSelectionEdgeAreExactNoops',
        'PASS BodyDragByteIdenticalOutputNeverBroadcastsToSelectedRows',
        'PASS BodyDragBelowThresholdIsANormalCaretClickNotAnEdit',
        'PASS BodyDragUnmarkedSdkClicksKeepTheStockSelectionContract',
        'PASS BodyDragNullCaptureLossCancelsBeforeQueuedLateUp',
        'PASS BodyDragOwnedCaptureTransferCancelsBeforeLateUp',
        'PASS BodyDragCancelModeCancelsWithoutMutation',
        'PASS BodyDragEscapeCancelsWithoutMutation',
        'PASS BodyDragActualFocusLossCancelsWithoutMutation',
        'PASS BodyDragActualDisableCancelsWithoutMutation',
        'PASS BodyDragActualNativeDisableCancelsWithoutMutation',
        'PASS BodyDragCaretChangeRetiresTheOldBookmark',
        'PASS BodyDragSelectedSetChangeRetiresTheOldAuthority',
        'PASS BodyDragActualRowRebindRejectsLateDrop',
        'PASS BodyDragActualDocumentReplacementRejectsLateDrop',
        'PASS BodyDragPostNativeEscapeIsRevalidatedBeforeAck',
        'PASS BodyDragPostNativeRebindIsRevalidatedBeforeAck',
        'PASS BodyDragStaleAndDuplicateTicketsCannotDrainANewerGesture',
        'PASS BodyDragRealNativeMoveCommitsOnlyAfterItsDispatchFrame',
        'PASS BodyDragRealNativeCtrlCopyPreservesReverseSelectionAfterDispatch',
        'PASS BodyDragWrapScrollAndResizeRecomputeLiveCaretAndOutsideDropIsNoop',
        'PASS BodyDragRealCloseLeasesControllerModelAndWindowThroughDrain',
        'PASS BodyDragDestroyedQueuedOwnerAndForeignTicketsCannotTouchFreshStream',
        'PASS BodyDragActualControllerRetirementRejectsLateInputWithoutDanglingBorrows',
        'STATUS passed'
    ) } elseif ($CommandPublication) { @(
        'PASS WorkspaceOpensSubtitleAndVideoControlsWithRealLibassPixels',
        'PASS WorkspaceStateOnlyCommandsDoNotRebuildConfiguredButtons',
        'STATUS passed'
    ) } elseif ($VisualRail) { @(
        'PASS WorkspaceConsumesStoredEditorHeightDuringConstruction',
        'PASS WorkspaceCompiledXmlPreservesNamedMountsAndGeometry',
        'PASS WorkspaceVisualRailCollapsesHiddenSubtools',
        'STATUS passed'
    ) } elseif ($SecondaryStyleWatch) { @(
        'PASS SecondaryStyleCatalogFileChangeReloadsPublishedText',
        'PASS SecondaryStyleCatalogPreferenceChangeReplacesOldSubscription',
        'PASS SecondaryStyleCatalogDefersHiddenBusyAndRetiresOnReplacement',
        'STATUS passed'
    ) } elseif ($SecondarySources) { @(
        'PASS SecondarySessionSourcesRememberDescriptorsAndReloadWithoutPicker',
        'PASS SecondarySessionSourcesRetainSuccessOnCancelFailureAndNewHiddenIntent',
        'PASS SecondarySessionSourcesRetireEmbeddedWithAcceptedVideoIdentity',
        'PASS SecondarySessionSourcesBoundLongRosterAndKeepLastEntryReachable',
        'STATUS passed'
    ) } elseif ($ColorSwatches) { @(
        'PASS BodyColorSwatchesRenderWithoutChangingSource',
        'PASS BodyColorSwatchesDefaultRejectsClick',
        'PASS BodyColorSwatchPreferencesStageCancelApplyOkAndPersist',
        'PASS BodyColorSwatchCancelPreservesBookmarkDraftsAndHistory',
        'PASS BodyColorSwatchCommitPreservesAlphaAndOneHistoryStep',
        'PASS BodyColorSwatchesRecomputeWrappedAndScrolledGeometry',
        'STATUS passed'
    ) } elseif ($ColorTargetModel) { @(
        'PASS ModelColorTargetReadAndCancelPreserveOwner',
        'PASS ModelColorTargetNoopPreservesBookmarkAndHistory',
        'PASS ModelColorTargetCommitsSelectedRowsAndExactHistory',
        'STATUS passed'
    ) } elseif ($AssAppearance) { @(
        'PASS AssSyntaxBoldOptionsPreserveDraftsAndHistory',
        'PASS AssMatchedBracketsTrackCaretAndRebindWithoutHistory',
        'STATUS passed'
    ) } elseif ($DrawingEndpoint) { @(
        'PASS AssEndpointOptionRefreshPreservesDraftsAndHistory',
        'STATUS passed'
    ) } elseif ($AssNativeMouseDiagnostic) { @(
        'PASS AssSmartBoundaryNavigationUsesSourceOffsets',
        'PASS AssAltArrowsMoveBlocksWithGlobalHistoryAndBodyFocus',
        'PASS AssPairInputUsesOneGlobalHistoryOwner',
        'PASS AssNativeMouseContrastRecordsIoAndNativeOutcomes',
        'STATUS passed'
    ) } elseif ($AssSemantics) { @(
        'PASS AssSmartBoundaryNavigationUsesSourceOffsets',
        'PASS AssAltArrowsMoveBlocksWithGlobalHistoryAndBodyFocus',
        'PASS AssPairInputUsesOneGlobalHistoryOwner',
        'PASS AssDoubleClickSelectsEditingUnits',
        'PASS AssPolicyRebindAndRetirementKeepOwnersIsolated',
        'STATUS passed'
    ) } elseif ($Suite -eq 'runtime') { @(
        'PASS RuntimeRejectsRequestedCapabilitiesWithoutHostHooks',
        'PASS RuntimeFailureRollsBackAndReinitializes',
        'PASS RuntimeUsesIsolatedProfile',
        'PASS RuntimeRejectsDuplicateInitializationAndRestartsAfterShutdown',
        'PASS OwnedWindowTaskFlushReportsDeadlineAndQueueFailuresAfterDraining',
        'PASS NativeTooltipRefitsReplacedContentAtFractionalDpi',
        'PASS NativeAsyncNestedDrainsExecuteDueTimersExactlyOnce',
        'PASS NativeAsyncPendingDelaysRespectCancellationRescheduleAndEntrySnapshot',
        'PASS MainQueueDispatchesAndContainsExceptions',
        'PASS UiTimersRunOnMainThreadAndContainExceptions',
        'PASS UiTimerStopRestartAndDestructionRejectExpiredCallbacks',
        'PASS DeactivatedUiRejectsQueuedCallbacks',
        'PASS NativeSaveDialogAcceptCancelAndDefaultExtensionPreserveState',
        'PASS NativeEditorSaveAsOverwriteRejectCancelAndConfirmPreserveDocument',
        'PASS NativeMultiOpenAcceptCancelPreserveCanonicalPathsAndState',
        'PASS NativeDirectoryPickerDefaultChildAndCancelPreserveState',
        'PASS InactiveDialogServicesDoNotUseDestroyedOwnerOrMutateState',
        'PASS RuntimeShutdownPersistsAndResets',
        'PASS ShutdownOrderDrainsThenClosesQueue',
        'STATUS passed'
    ) } elseif ($Suite -eq 'video-details') { @(
        'PASS VideoDetailsMatchesWxFieldsAndModalGuards',
        'PASS VideoDetailsDetachedSourceAndOwnerLifetimes',
        'STATUS passed'
    ) } elseif ($Suite -eq 'font-picker') { @(
        'PASS CustomFontXmlSearchInformationAndCancelPreserveDocument',
        'PASS CustomFontSaveSnapshotExcludesNativePreviewWithoutRetiringIt',
        'PASS CustomFontCommitWritesFullSelectionOnceAndUndoRedo',
        'PASS CustomFontStalePreviewNeverOverwritesNewerEdits',
        'PASS CustomFontReentrantPreviewCloseNeverCommits',
        'PASS CustomFontSaveSnapshotsPreserveDirtyPermanentStateAndDetachFromLaterEdits',
        'PASS CustomFontSaveSnapshotDocumentReplacementAndEmptyBoundary',
        'PASS CustomFontSameFamilyReselectionPreservesManualVariantsAndCancel',
        'PASS CustomFontEditorOwnerTeardownPreservesPreviewAndPendingCommit',
        'STATUS passed'
    ) } elseif ($Suite -eq 'style-editor') { @(
        'PASS NumericSpinnerHostRequestPreservesDefaultContract',
        'PASS StyleEditorFirstNumericErrorAndAtomicDraftRepair',
        'PASS StyleEditorTenNumericContractsAndBoundaryInputs',
        'PASS StyleEditorEmptyBlurAndEnterKeepNumericDefaults',
        'PASS StyleEditorInvalidDraftAfterApplyCancelKeepsAppliedTransaction',
        'PASS StyleEditorNativeControlsPreviewApplyCancelPreserveDialogueState',
        'PASS StyleEditorRenameUndoRedoPreserveBookmarksAndSavedCheckpoint',
        'PASS StyleEditorConflictAndRenameNoRespectWxChoices',
        'PASS StyleEditorRejectsChangedDocumentAuthority',
        'PASS StyleEditorLocalizedValidationPreservesRawDraftAndCancel',
        'PASS StyleEditorManagedNewCopyAndExactDuplicateTransactions',
        'PASS StyleEditorPrimaryXmlEntryAndPhysicalLocationPersistence',
        'STATUS passed'
    ) } elseif ($Suite -eq 'style-manager') { @(
        'PASS StyleManagerCatalogTransferDuplicatesAndHistory',
        'PASS StyleManagerStorageNewEditCopyDeleteReorderAndSort',
        'PASS StyleManagerCurrentCleanReorderNewCopyDeleteAndRename',
        'PASS StyleManagerImportAndClipboardUseOwnedChoicesAndOneTransaction',
        'PASS StyleManagerCatalogDeleteAndClosePreserveLastStorage',
        'STATUS passed'
    ) } elseif ($GridColumnAlignment) { @(
        'PASS OnlyCpsIsCenteredAfterNativeColumnRemapping',
        'PASS InputSubtitleFilesRemainByteIdentical',
        'STATUS passed'
    ) } elseif ($Suite -eq 'grid') { @(
        'PASS LoadsUnicodeAssFields',
        'PASS FailedLoadPreservesDocument',
        'PASS CancelledLoadPreservesDocument',
        'PASS EmptyDocumentHasNoRows',
        'PASS AdoptPreservesTargetRevisionAndResetsSelection',
        'PASS LargeDocumentQueriesStayBounded',
        'PASS SelectionUsesCorePolicy',
        'PASS AsyncLoaderCompletesOnUiThreadAndRejectsConcurrentStart',
        'PASS AsyncLoaderCancellationWinsBeforeAndAfterWorkerCompletion',
        'PASS AsyncLoaderFailureReturnsToIdleWithoutPublication',
        'PASS DestroyedAsyncLoaderSuppressesQueuedCompletion',
        'PASS VirtualGridNativeThemeFrameTint',
        'PASS VirtualGridRendersOnlyVisibleRows',
        'PASS VirtualGridMouseUsesCoreSelection',
        'PASS VirtualGridKeyboardUsesCoreSelection',
        'PASS GridContextPreservesSelectionAndRejectsStaleCommands',
        'PASS VirtualGridResizeRecomputesVisibleWindow',
        'PASS VirtualGridScrollKeepsBoundedCache',
        'PASS VirtualGridReplacementClearsStaleRows',
        'PASS VirtualGridRapidScrollFillsViewport',
        'PASS VirtualGridWheelFramesFillViewport',
        'PASS GridEffectAndMarginsUseLogicalColumns',
        'PASS AdaptiveColumnsMeasureAndResizeNativeGeometry',
        'PASS AdaptiveColumnsCacheIgnoresNavigationAndText',
        'PASS AdaptiveColumnsTrackIncrementalMetadataAndHistory',
        'PASS AdaptiveColumnsPreserveManualWidthsAndFormatChanges',
        'PASS InputSubtitleFilesRemainByteIdentical',
        'STATUS passed'
    ) } elseif ($Suite -eq 'editor') { @(
        'PASS ModelFullTextApplyUndoRedoRestoresBookmarksWithoutImplicitSave',
        'PASS ModelSavePreservesMetadataExtradataAndUnrelatedRows',
        'PASS ModelFailedSaveRetainsPathDirtyHistoryAndSourceBytes',
        'PASS ModelSaveUndoEditKeepsDistinctDirtyHistoryBranch',
        'PASS ModelSaveRejectsExternalChangesWithoutLosingEdits',
        'PASS ModelNormalizesLineBreaksWithoutEditingEmptyDocuments',
        'PASS ModelSsaRequiresExplicitAssSaveAs',
        'PASS ModelTtxtVersionsDecodeXmlAndRequireExplicitAssSaveAs',
        'PASS ModelTxtImportRequiresExplicitAssSaveAs',
        'PASS ModelTxtSnapshotOwnsDefaultsAndCatalogAcrossReaderReuse',
        'PASS ModelTxtEmptySettingsAndEmptyFilePreserveImportContract',
        'PASS ModelMicroDvdHeaderImportRequiresExplicitAssSaveAs',
        'PASS ModelMicroDvdEmbeddedStandardAndVideoCfrFpsUseExactBoundaries',
        'PASS ModelMicroDvdCancelledInvalidAndForeignSubNeverAdoptEmptyOwner',
        'PASS ModelMicroDvdSnapshotOwnsResolutionCatalogAndVideoVfrAcrossReuse',
        'PASS ModelMatroskaEmbeddedAssRequiresExplicitAssSaveAs',
        'PASS ModelMatroskaOrderedTrackChoiceAndSingleTrackAliasesUseLiteralContent',
        'PASS ModelMatroskaCancelledInvalidNoTextAndCorruptInputsNeverAdoptEmptyOwner',
        'PASS ModelMatroskaUtf8SnapshotOwnsResolutionAndCatalogContentsAcrossChoiceAndReuse',
        'PASS ModelCharsetAssSsaSrtExplicitDecodeConversionAndWrongEncodingPreserveContracts',
        'PASS ModelFontOverridePreservesMultiRowUnicodeRangeAndHistory',
        'PASS ModelColorOverrideWritesColorAlphaAndCaret',
        'PASS WorkerChoiceHandlerFailureReturnsExactExceptionToWaitingWorker',
        'PASS WorkerChoiceQueuedOwnerExpirationSettlesCancelWithoutStopOrUi',
        'PASS WorkerChoiceQueuedStopWakesWorkerAndSuppressesLaterUi',
        'PASS WorkerChoiceLateHandlerFailureSurfacesAfterWorkerCancellation',
        'PASS WorkerChoiceSettledHandlerErrorWinsOverLaterStop',
        'PASS MatroskaLoaderAcceptedExtractionEntryCancelSettlesWithoutDocumentPublication',
        'PASS CharsetLoaderPromptPreservesCompleteChoicesCancellationErrorsAndFormatDefaultIsolation',
        'PASS CharsetSelectedTxtLoaderOwnsSeedRejectsInvalidContractsAndDoesNotLeakIntoStartupDefaults',
        'PASS CharsetChoiceDialogTranslatesSharedPromptWithoutTranslatingEncodingLabels',
        'PASS AssSyntaxProjectionPreservesNativeHistoryAndUnicodeRanges',
        'PASS EditorApplyRefreshesRealizedCellsWithoutJumpingViewport',
        'PASS EditorControlsApplyUndoRedoSaveFullUnicodeText',
        'PASS EditorMultilineShortcutsRestoreReverseUtf16Bookmark',
        'PASS EditorAudioTimingGesturesPreserveSelectedAndCoincidentBoundaries',
        'PASS EditorOpenCancelPreservesUnappliedDraftAndHistory',
        'PASS EditorFailedOpenRetainsDraftUntilSuccessfulPublication',
        'PASS EditorLoadingDisablesEditsAndCancellationPreservesDraft',
        'PASS EditorCloseDuringLoadCancelsWorkerBeforeDirtyPrompt',
        'PASS EditorOpenDiscardPublishesDocumentAndClearsHistoryAtomically',
        'PASS EditorOpenSavePersistsDraftBeforeReplacement',
        'PASS EditorCloseSaveDiscardCancelUsesDirtyGuard',
        'PASS EditorFailedCloseSavePreservesUnsavedAndExternalData',
        'PASS EditorSaveAsCancelAndRecoveryPreserveCurrentDocument',
        'PASS EditorRecentOpenPathUsesGuardedAdoptionAndAcceptedMru',
        'PASS EditorTtxtIntakePreservesGuardedOwnerUntilAdoption',
        'PASS EditorTxtOptionsCancelPreservesDirtyDraftHistoryCaretMruAndConfig',
        'PASS EditorTxtAcceptedOptionsPublishSnapshotOnlyAfterWorkerAdoption',
        'PASS EditorTxtSaveCommitsDraftThroughExplicitAssConversion',
        'PASS EditorMicroDvdFpsCancelPreservesDirtyDraftCaretHistoryMruAndFullConfig',
        'PASS EditorMicroDvdCancelLoadReleasesWaitingFpsWorkerAndModal',
        'PASS EditorMicroDvdAcceptedFpsPublishesCapturedVideoSnapshotOnlyAtAdoption',
        'PASS EditorMicroDvdSaveCommitsDraftThroughExplicitAssConversion',
        'PASS EditorMatroskaTrackCancelPreservesDirtyDraftCaretHistoryMruAndFullConfig',
        'PASS EditorMatroskaCancelLoadReleasesWaitingTrackWorkerAndModal',
        'PASS EditorMatroskaNoTextAndCorruptFailuresPreserveDirtyOwnerAndReportErrors',
        'PASS EditorMatroskaAcceptedAssTrackPublishesOnlyAfterExtractionAdoption',
        'PASS EditorMatroskaSaveCommitsDraftThroughExplicitAssConversion',
        'PASS EditorMatroskaUtf8TrackAdoptsOwnDefaultsAndExactPacketMilliseconds',
        'PASS EditorCharsetCommandPickerCancelDoesNotLoadOrRequestEncoding',
        'PASS EditorCharsetDirtyCancelPreservesOwnerWithoutEncodingPrompt',
        'PASS EditorCharsetUnsupportedTtxtAndMatroskaRejectBeforeAnyImportPrompt',
        'PASS EditorCharsetChoiceCancelPreservesDirtyDraftCaretHistoryMruAndFullConfig',
        'PASS EditorCharsetCancelLoadReleasesWaitingWorkerAndModal',
        'PASS EditorCharsetConversionFailureRetainsDirtyOwnerAndReportsError',
        'PASS EditorCharsetAcceptedAssAdoptsOnlyAtPublicationAndPreservesOriginalByteBackup',
        'PASS EditorCharsetExplicitSsaAndBomlessUtf16SrtPreserveMetadataTimingAndConversion',
        'PASS EditorCharsetOverrideDoesNotLeakIntoOrdinaryOpenRecentOrConfiguration',
        'PASS EditorExplicitTxtCharsetPrecedesOptionsAndWorkerAndCancelsWithoutMutation',
        'PASS EditorExplicitTxtFilenameDirtyCharsetAndOptionsCancellationRetainOwnerAndDefaults',
        'PASS EditorExplicitTxtConversionFailureRetainsOwnerButKeepsAcceptedImportDefaults',
        'PASS EditorExplicitTxtCharsetAndOptionsPublishOwnedSeedThenConvertWithoutChangingSource',
        'PASS EditorExplicitTxtCharsetDoesNotLeakIntoOrdinaryOpenOrRecentOptions',
        'PASS EditorExplicitSubCharsetAndFpsCancellationPreserveDirtyOwnerAndConfiguration',
        'PASS EditorExplicitSubPublishesOwnedVideoAndCatalogSnapshotThenConvertsWithoutSourceMutation',
        'PASS EditorExplicitSubEmbeddedHeaderAndOrdinaryBomIntakeKeepIndependentFpsAndEncodingPolicies',
        'PASS EditorDroppedPathsRejectEmptyElementBeforeIntake',
        'PASS EditorDroppedPathsEmptyAndSingleUseSharedOpenPolicy',
        'PASS EditorDroppedPathsOwnOrderedUnfilteredAbsoluteChoicesBeforeDirtyPrompt',
        'PASS EditorDroppedPathsInvalidSelectionCancelEscapeAndCloseRetainDirtyOwner',
        'PASS EditorDroppedPathsDirtyCancelFailureAndWorkerCancelRetainOwner',
        'PASS EditorDroppedPathsRejectStaleDocumentSelectionBeforeDirtyHandoff',
        'PASS EditorDroppedPathsTxtSelectionUsesOwnedOptionsAndSharedAdoption',
        'PASS EditorDroppedPathsMicroDvdSelectionUsesOwnedFpsAndSharedAdoption',
        'PASS EditorInputRequestsSettleDirtyAndTxtCancellationExactlyOnce',
        'PASS EditorSecondaryInputOwnsFullContentWithoutPrimaryAdoptionBackupOrMru',
        'PASS EditorSecondaryInputReusesOwnedFpsChoicesAndCancellation',
        'PASS EditorInputRequestsSettleFailureCancelAndStaleAndSuppressDestroyedHost',
        'PASS EditorAutosaveCommandOpensOwnedRecoveryWithoutFilenamePicker',
        'PASS EditorRecoveryFileDeselectDisablesOpenImmediatelyAndReturnCannotAccept',
        'PASS EditorRecoveryCancelAndClosePreserveDirtyOwnerBeforeDirtyPrompt',
        'PASS EditorRecoveryCatalogOwnsConfigurationUntilNextReopen',
        'PASS EditorRecoveryDirtyCancelReaderFailureAndWorkerCancelRetainOwner',
        'PASS EditorRecoveryOlderVersionAdoptsOnlyAfterWorkerPublicationWithBackupAndMru',
        'PASS EditorRecoveryOriginalAndRecoveredAssUseSharedAdoption',
        'PASS EditorRecoveryTxtOriginalUsesOwnedOptionsCancelAndAcceptedConversionPolicy',
        'PASS EditorRecoveryMicroDvdOriginalUsesOwnedFpsCancelAndAcceptedConversionPolicy',
        'PASS EditorRecoveryTtxtAndSrtOriginalsRetainOrdinaryFormatPoliciesAndSourceBytes',
        'PASS EditorRecoveryRemovedSelectionReportsOneErrorWithoutChangingOwner',
        'PASS EditorRecoveryRejectsStaleDocumentSelectionBeforeDirtyHandoff',
        'PASS EditorRecoveryEmptyCatalogDisablesOpenAndCancelsWithoutLoading',
        'PASS EditorRecoveryEmptyConfiguredDirectoriesUseSourceParentWithoutGlobalScriptMutation',
        'PASS EditorRecoveryScriptRelativeDirectoriesUseLocalSourceTokenAndPreserveOwnerOnCancel',
        'PASS EditorRecoveryUntitledEmptyDirectoriesUseCwdAndCancelPreservesOwner',
        'PASS EditorActorEffectChoicesTrackWholeDocumentAndHistory',
        'PASS EditorActorEffectChoicesPreserveDraftSelectionAndRebind',
        'PASS EditorMetadataControlsProjectEditAndUndoActiveRow',
        'PASS EditorStyleToggleButtonsEditSelectionAndUndo',
        'PASS EditorNumericFieldsStepWithArrowKeys',
        'PASS EditorNumericTypingCommitsSelectedMetadataWithoutReprojectingDrafts',
        'PASS EditorDurationFieldMovesEachSelectedRowEnd',
        'PASS EditorShowOriginalRowEditsAndRestoresTheInitialText',
        'PASS EditorNextLineButtonCommitsDraftAndAdvances',
        'PASS EditorStructuralCommandsRespectSelectionDraftAndTextInput',
        'PASS EditorCursorSplitModesTrackVideoReadinessAndNativeSelection',
        'PASS EditorCursorSplitRefusesTimingDraftsAndIncompleteUnicode',
        'PASS EditorCursorSplitPreservesPendingMetadataUntilExplicitCommit',
        'PASS EditorFrameSplitRoutesUseSelectedSourcesAndRestoreNativeHistory',
        'PASS EditorFrameSplitGuardsPendingInputAndAcceptsFrameEndpoints',
        'PASS EditorFrameSplitRequiresPresentedFrameBeforeMutation',
        'PASS EditorVideoTimeInsertRoutesUsePresentedVfrStartAndNativeHistory',
        'PASS EditorVideoTimeInsertGuardsPreserveDraftsSourceAndHistory',
        'PASS EditorKaraokeSplitReplacesSelectedSourcesAndRestoresNativeHistory',
        'PASS EditorKaraokeSplitGuardsDraftsAndKeepsNoOpHistory',
        'PASS EditorEnterInBodyCreatesAndAdvances',
        'PASS AssSyntaxProjectionPreservesDocumentAndRendersColors',
        'PASS EditorColorButtonAppliesThroughThePicker',
        'PASS EditorFontButtonAppliesThroughTheDialog',
        'STATUS passed'
    ) } elseif ($Suite -eq 'workspace') { @(
        'PASS WorkspacePendingStartupRejectsCompetingInputsAndPreShowDestruction',
        'PASS NativeFileDropUnicodeOrderDuplicatesAndReleaseBeforeDelivery',
        'PASS NativeFileDropEmptyPayloadDeliveredAndReleased',
        'PASS NativeFileDropCallbackFailureReportedAfterRelease',
        'PASS NativeFileDropUnbindRebindAndNativeDestroyLifetime',
        'PASS WorkspaceConsumesStoredEditorHeightDuringConstruction',
        'PASS WorkspaceCompiledXmlPreservesNamedMountsAndGeometry',
        'PASS WorkspaceVisualRailCollapsesHiddenSubtools',
        'PASS WorkspaceNativeResizePreservesAdjustedSplitterTracks',
        'PASS WorkspaceNativeSplittersResizeIndependentRegions',
        'PASS WorkspaceStatusRemainsVisibleAtStartupAndMinimumSizes',
        'PASS WorkspaceUi07NativeMenuInventoryAndNoDocumentGuards',
        'PASS WorkspaceWxMainToolbarInventoryAndDisabledNativeInput',
        'PASS WorkspaceOpensSubtitleAndVideoControlsWithRealLibassPixels',
        'PASS WorkspaceAggregateExplicitProjectOverridesLinkedMediaAndRejectsBusyReplay',
        'PASS WorkspaceAggregateSubtitleAndDestinationCancelPreserveOwnerAndLoadIndependentMedia',
        'PASS WorkspaceAggregateFailedVideoSkipsDependentTimelineAndLoadsIndependentAudio',
        'PASS WorkspacePendingSecondaryResourcesTeardownCancelsWorkerAndRejectsLateWork',
        'PASS WorkspaceSecondaryCurrentScriptCommandFollowsActualPrimaryEdits',
        'PASS WorkspaceSecondaryUnrelatedDirectoryWriteKeepsPublishedSource',
        'PASS WorkspaceSecondaryExternalFileChangeReloadsWithoutPrimaryHistoryOrMruMutation',
        'PASS WorkspaceSecondaryExternalChangeWaitsForActualModalOwnerAndPreservesPrimary',
        'PASS WorkspaceSecondaryHiddenSourceChangeResumesOnActualToolbarReveal',
        'PASS WorkspaceSecondaryBusyReloadPreservesNewerHiddenPreference',
        'PASS WorkspaceCombinedPreferencesPreservesLiveDictionaryEngine',
        'PASS WorkspaceCombinedPreferencesApplyPreservesDraftAndPersistsEditableKeys',
        'PASS WorkspaceAppliedPreferencesVisualDragCommitsOneUndoRedo',
        'PASS WorkspaceAppliedPreferencesDetachedDialogReopenPreservesOwnerAndConfig',
        'PASS WorkspaceAppliedPreferencesDetachCloseReopenKeepsSourceAndHistory',
        'PASS WorkspaceAppliedPreferencesVideoSourceReopenRetainsVisualEditAndConfig',
        'PASS WorkspaceAppliedPreferencesVisualSaveAsPreservesSourceAndCheckpoint',
        'PASS WorkspaceAppliedPreferencesSavedVisualReopenRestoresContentAndPixels',
        'PASS WorkspaceAppliedPreferencesSavedVisualReopenUsesNewDictionary',
        'PASS WorkspaceAppliedPreferencesReopenedVisualEditUndoRedoAndSave',
        'PASS WorkspaceAppliedPreferencesContinuedEditUsesNewDictionary',
        'PASS WorkspaceExplicitEditorHeightSurvivesVideoZoom',
        'PASS WorkspaceEditorAreaPreferenceSurvivesMediaAndWindowChanges',
        'PASS WorkspaceExplicitEditorHeightPreservesNativeDividerRequests',
        'PASS WorkspaceAutomaticEditorHeightDragCountsExtraControlsOnce',
        'PASS WorkspaceEditorAreaPreferenceCoordinatesOriginalAndWrappedCommands',
        'PASS WorkspaceNativeRegisteredToolbarRoutesShareGuardsAndCommitEffects',
        'PASS WorkspaceStateOnlyCommandsDoNotRebuildConfiguredButtons',
        'PASS WorkspaceNativeStyleManagerRoutesPreserveDraftAndModelessOwnership',
        'PASS WorkspaceNativeXmlVisualToolsSelectModesToggleMoveAndUndo',
        'PASS WorkspaceVisualToolsSynchronizeEditorGridSelectionAndPreserveDraft',
        'PASS WorkspaceNativeSingleChoiceInitialMinimumSurvivesDpiConversion',
        'PASS WorkspaceNativeSingleChoiceScrollReopenAndCompletion',
        'PASS WorkspaceNativeVideoToolbarStepsAndCommittedBoundariesPreserveDraft',
        'PASS WorkspaceTimecodesDraftPreservation',
        'PASS WorkspaceNativeVisibleSelectionPreservesHistoryAndDraft',
        'PASS WorkspaceNativeTagModesPreserveHistoryAndDraft',
        'PASS WorkspaceNativeMainToolbarSnapActionsPublishSharedTiming',
        'PASS WorkspaceNativeSceneTimingPublishesCfrVfrSelectedSetAndHistory',
        'PASS WorkspaceNativeShiftTimingRetainsCfrVfrFrameOffsetsAndHistory',
        'PASS WorkspaceNativeAlignToVideoCfrVfrActiveLineHistoryAndFirstFrame',
        'PASS WorkspaceNativeAlignToVideoRealGradientRawAndRoundedFade',
        'PASS WorkspaceAlignToVideoInsetsResizeAndScanningState',
        'PASS WorkspaceNativeRegularMenusExecuteRowAndHistoryActionsOnce',
        'PASS WorkspaceUi07SelectLinesNativeSingletonPreservesDraftAndHistory',
        'PASS WorkspaceUi07TimingPostProcessorNativeModalCancelApplyUndo',
        'PASS WorkspaceEditBoxFontFollowsOptions',
        'PASS WorkspaceTooltipsWrapAndRefitToTheirText',
        'PASS WorkspaceCompiledAudioMountKeepsExistingControlEvents',
        'PASS WorkspaceNativeSelectableToolbarInputPreservesState',
        'PASS WorkspaceDisplayModesPreserveDocumentDraftAndVideo',
        'PASS WorkspaceRejectsAlreadyQueuedSubtitlePacketAfterNewEdit',
        'PASS WorkspaceClearsRestoresAndPreservesLatestSubtitlePixelsAcrossVideoReopen',
        'PASS WorkspaceLiveUndoRedoUpdatesRealOverlayAndClearsOldGlyphs',
        'PASS WorkspaceNativeMainToolbarSavePersistsEditedDocument',
        'PASS WorkspaceActiveLineSelectionSeeksSharedTimelineAndReplacesOverlay',
        'PASS WorkspaceFailedAndCancelledSubtitleLoadPreservesMediaDocumentAndDraft',
        'PASS WorkspaceShutdownRejectsQueuedMediaLoadsAndDisconnectsDocumentSignals',
        'STATUS passed'
    ) } elseif ($Suite -eq 'video-jump') { @(
        'PASS VideoJumpCouplesVfrFramesMaskedTimesAndNativeAcceptance',
        'PASS VideoJumpPreservesCancelMaskModesAndWxRangeClamping',
        'PASS VideoJumpStopsPlaybackAndGuardsDetachedModalLifecycle',
        'PASS VideoJumpRejectsStaleAcceptanceAndReleasesSourceShutdownAuthority',
        'PASS VideoJumpNativeFormGeometryPreservesLabelsEditorsAndFooter',
        'STATUS passed'
    ) } elseif ($Suite -eq 'media-commands' -and $SmallCommands) { @(
        'PASS SmallCommandsToolbarHotkeyAndDynamicMenuPreserveDraftsWithoutMedia',
        'PASS SmallCommandsAspectAliasesShareRadioCustomCancelPlaybackAndBusyOwner',
        'PASS SmallCommandsCrossStandardAndDefaultKeyUseOwnedVideoFocus',
        'PASS SmallCommandsVisualDefaultKeysRespectFocusModalAndPendingHistory',
        'PASS SmallCommandsDetachedHistoryUsesActualOwnerAndCustomContextPrecedence',
        'PASS SmallCommandsDetachedUndoFinishesPendingNudgeOnce',
        'PASS SmallCommandsDetachedEditorRoutesPreserveDraftFocusAndModalGuards',
        'PASS SmallCommandsShearToolbarKeysAndResetsRespectHistoryFocusAndHosts',
        'PASS SmallCommandsVectorToolbarSubmodesKeysAndHostsPreserveSource',
        'PASS SmallCommandsMeasureSegmentToolbarPreservesSessionAndSubtitleOwners',
        'PASS SmallCommandsMeasurePerspectiveActionsPreserveTargetAndOptions',
        'PASS SmallCommandsMeasureKeysRespectFocusModalAndExplicitApplyHistory',
        'PASS SmallCommandsMeasureVerticalToolbarAndCustomKeysFollowNativeHosts',
        'PASS SmallCommandsGeometryToolbarKeepsVerticalOrderAndIndependentState',
        'PASS SmallCommandsMotionToolbarAndShortcutFollowModelessWorkspaceHosts',
        'PASS SmallCommandsVisualHotkeysPreserveDraftsAndFinalizePreviewOnce',
        'STATUS passed'
    ) } elseif ($Suite -eq 'media-commands') { @(
        'PASS MediaCommandsResolveOneSharedContextAndLiveRemapping',
        'PASS MediaCommandsPreserveTextAndNativeControlFocus',
        'PASS MediaVideoSeekFocusTogglesPreviousControlAcrossOwnedHostsAndGuards',
        'PASS MediaVideoTimeKeyframeHintTracksDisplayedFramesMapsAndInputDraft',
        'PASS MediaCommandsExecuteDraftAppliedAudioAndVideoStepsOnce',
        'PASS MediaVideoKeyframeCommandsSeekStrictNeighborsWithoutStepAudio',
        'PASS MediaVideoBoundaryCommandsUseSourceOrderAndTimeModes',
        'PASS MediaVideoNavigationCommandsPreservePlaybackRanges',
        'PASS MediaVideoNavigationCommandsRespectDraftAndSourceGuards',
        'PASS MediaVideoAutoscrollCommandSynchronizesOptionPanelAndSelection',
        'PASS MediaVideoSubtitleProviderCycleDrawsCurrentRendererAndPreservesState',
        'PASS MediaVideoOptionCommandsRespectRepeatModalPendingAndSourceGuards',
        'PASS MediaCommandsDefaultDialogueKeysDistinguishDynamicAndFrozenAuditions',
        'PASS MediaMenusOpenNativePopupsAndRecheckLiveState',
        'PASS MediaUi09NativeHelpUrlsAndDefaultF1PreserveDraftHistoryAndMedia',
        'PASS MediaUi09HelpRepeatModalPendingAndLauncherErrorsPreserveState',
        'PASS MediaUi09NativeHelpRemainsAvailableWithoutDocument',
        'PASS MediaCustomVideoZoomClearsNativePresetSelection',
        'PASS SecondarySubtitleVisibilitySharesBusyStateAndRejectsRepeatAndRetiredOwner',
        'PASS SecondarySubtitleSourceCommandsRouteAndCancelWhileBusy',
        'PASS MediaMenusUseXmlLeavesAndNativeViewState',
        'PASS MediaVideoCanvasKeepsNaturalDemandAcrossViewportResize',
        'PASS MediaVideoSizingKeepsDockedZoomScrollsEdgesAndFitsDetached',
        'PASS MediaDetachedVideoPersistsWxLocationTitleAndWantedPreference',
        'PASS MediaVideoContextUsesOwnedWxMenuNaturalSnapshotsAndLocalClipboard',
        'PASS MediaVideoContextCommandsShareNativeMenusHotkeysAndAuthorityGuards',
        'PASS EditorMenusUseXmlLeavesAndNativeSharedDocumentCommands',
        'PASS current-video-gates',
        'PASS current-video-dirty-cancel',
        'PASS current-video-track-cancel',
        'PASS current-video-adopt-preserves-media',
        'PASS current-video-stale-close',
        'PASS current-video-stale-reopen',
        'PASS current-video-stale-cancel-open',
        'PASS external-reload-retains-restore-ui-and-media-policy',
        'PASS ordinary-open-retains-linked-media-policy',
        'PASS MediaPopupsUseOwnerAltKeysEscapeAndRestoreFocus',
        'PASS MediaCommandsRejectModalPendingAndOpeningActions',
        'PASS MediaCommandsRestoreManagersAndRevokeDestroyedOwners',
        'STATUS passed'
    ) } elseif ($Suite -eq 'media-workflow') { @(
        'PASS RealWorkflowVideoOpenAutomaticallyLoadsMatchingAudioAndHonorsSameFile',
        'PASS RealWorkflowOpensSameMediaWithRealProvidersAndDecodedPcm',
        'PASS RealWorkflowMultiTrackModalSelectsDecodedStreamsAndRetainsAcceptedMedia',
        'PASS RealWorkflowRowSelectionAndAppliedEditsReachAsyncPixels',
        'PASS RealWorkflowNativeRangeDraftAuditionsRealPcmBeforeApply',
        'PASS RealWorkflowPlaybackReplacementCancelAndFailurePreserveEdits',
        'PASS RealWorkflowTimeFieldsOverwriteTimestampDigitsWithNativeInput',
        'PASS RealWorkflowTimeClipboardAndModifiedKeysRespectNativeInputContracts',
        'PASS RealWorkflowStatusFieldsTrackNativeSelectionCommandsAndTimedActivity',
        'PASS RealWorkflowMultilingualEditingSaveHistoryAndWorkspaceResize',
        'PASS RealWorkflowColorButtonsSampleTheDisplayedFrame',
        'PASS RealWorkflowShutdownRevokesQueuedRealMediaCallbacks',
        'STATUS passed'
    ) } elseif ($Suite -eq 'media-seek') { @(
        'PASS ComplexMediaLongGopSeeksReachDecodedPixels',
        'PASS ComplexMediaVfrTimeSeeksRespectIrregularBoundaries',
        'PASS ComplexMediaLossyAudioDelayAndPrerollMatchReference',
        'PASS ComplexMediaRapidSeeksAndReplacementRejectStaleFrames',
        'STATUS passed'
    ) } elseif ($Suite -eq 'progress') { @(
        'PASS WorkerRunnerQueuedStopJoinsWithoutUiAndSuppressesLateCallback',
        'PASS WorkerRunnerQueuedOwnerExpirationCancelsWithoutExecutingTask',
        'PASS WorkerRunnerActiveStopWaitsForBorrowedTaskCompletion',
        'PASS WorkerRunnerFactoryFailureWinsSimultaneousStop',
        'PASS WorkerRunnerExecutionFailureWinsSimultaneousStop',
        'PASS WorkerRunnerPreservesInjectedFactoryAndEveryProgressOperation',
        'PASS ProgressTooltipDelaysRespectHostAndIndependentControlLifetimes',
        'PASS ProgressRunsWorkerAndDisplaysNativeStateThroughRuntime',
        'PASS ProgressRetainsCompletedLogsUntilAcknowledgedAndResetsReuse',
        'PASS ProgressCancelAndWindowCloseWaitForWorkerExit',
        'PASS ProgressPreservesWorkerErrorsAndErrorWinsCancellation',
        'PASS ProgressFactoryMarshalsWorkerCallersAndRejectsUnavailableOwners',
        'PASS ProgressRejectsReentrancyAndDrainsLifetimeCallbacks',
        'PASS ProgressDefaultEditorFactoryRunsReadOnlyFontConsumer',
        'PASS ProgressShutdownDrainsAcceptedCallbacksAndRepostsQuit',
        'STATUS passed'
    ) } elseif ($Suite -eq 'skia-audio-window') { @(
        'PASS SkiaAudioWindowDefaultPcmWaveformReachesParentD2D',
        'PASS SkiaAudioWindowNativeModeSwitchRendersSpectrumAndReusesSource',
        'PASS SkiaAudioWindowReplacementFailureCancelAndCloseRevokeGpuIdentity',
        'PASS SkiaAudioWindowResizeAndFractionalDpiUsePhysicalViewport',
        'PASS SkiaAudioWindowOwnedInputStagesDraftAndPreservesSharedHistory',
        'PASS SkiaAudioWindowPlaybackMovesCursorWithoutRestartingAnalysis',
        'PASS SkiaAudioWindowContentFailureIsVisibleAndExplicitRequestRecovers',
        'STATUS passed'
    ) } elseif ($Suite -eq 'audio-content') { @(
        'PASS AudioContentRealPcmPublishesWaveformAndSpectrumPayloads',
        'PASS AudioContentRejectsInvalidRequestsWithoutChangingSnapshot',
        'PASS AudioContentCompletesProgressiveDecodeWithoutReadingUnknownSamples',
        'PASS AudioContentSupersedesQueuedAndInFlightReadyAndErrors',
        'PASS AudioContentFailurePreservesPlayerAndNewRequestRecovers',
        'PASS AudioContentCancelRevokesPendingButRetainsReadyTiles',
        'PASS AudioContentFailedAndCancelledOpenRetainsReusableSource',
        'PASS AudioContentReplacementCloseAndShutdownJoinBeforeProviderDestruction',
        'STATUS passed'
    ) } elseif ($Suite -eq 'skia-audio') { @(
        'PASS SkiaAudioRealPcmWorkerWaveformReachesParentD2D',
        'PASS SkiaAudioRealPcmWorkerSpectrumReachesParentD2D',
        'PASS SkiaAudioClearsAndEmptyFramesRemoveRetainedContent',
        'PASS SkiaAudioResizeRebuildsTargetAndContentGeometry',
        'PASS SkiaAudioRestoresForeignGlContext',
        'PASS SkiaAudioReleasesBothDestructionOrders',
        'PASS SkiaAudioRejectsDestroyedNativeOwner',
        'STATUS passed'
    ) } elseif ($Suite -eq 'hotkey') { @(
        'PASS HotkeysLoadAuthoritativeConfigAndDispatchKeyDownOnlyOnce',
        'PASS HotkeysRespectSharedContextAlwaysAndLiveRemapping',
        'PASS HotkeysConsumeDisabledCommandsAndRestrictRowEditsToGrid',
        'PASS HotkeysPreserveNativeInputAndTimingClipboardContract',
        'PASS HotkeysRetainGridNavigationAndSharedRowHistory',
        'PASS HotkeysRejectModalPendingAndDestroyedEditorCommands',
        'STATUS passed'
    ) } elseif ($Suite -eq 'paste-over') { @(
        'PASS PasteOverModelMapsExactFieldsAndPreservesDestinationIdentity',
        'PASS PasteOverModelFallbackAndNoOpsDoNotCreateHistory',
        'PASS PasteOverNativeDialogPresetsCancelAndClosePreserveState',
        'PASS PasteOverNativeMixedFieldsPreserveUncheckedContent',
        'PASS PasteOverNativeApplyUpdatesCellsMediaAndSharedHistory',
        'PASS PasteOverMismatchConfirmationUsesActualTargetCounts',
        'PASS PasteOverGuardsDraftsLoadsAndReentrantIntent',
        'PASS PasteOverDialogLifetimeRejectsQueuedAcceptance',
        'STATUS passed'
    ) } elseif ($Suite -eq 'clipboard') { @(
        'PASS ClipboardCopyPreservesExactUnicodeFoldStateAndHistory',
        'PASS ClipboardPasteUsesFreshIdsExactTimesAndSharedHistory',
        'PASS ClipboardPasteFallsBackToPlainRowsAndRestoresEmptyDocuments',
        'PASS ClipboardCutRequiresSuccessfulWriteAndUsesSharedHistory',
        'PASS ClipboardPasteRefreshesNativeMediaAndRejectsReentrantSelections',
        'PASS ClipboardGuardsDraftsLoadsAndLeavesTextShortcutsUntouched',
        'STATUS passed'
    ) } elseif ($Suite -eq 'document-ops') { @(
        'PASS DocumentNewCreatesUntitledDefaultsAndResetsHistory',
        'PASS DocumentInsertPreservesFieldsIdsBookmarksAndSaveCheckpoint',
        'PASS DocumentVideoInsertUsesFrameTimeFreshFieldsAndFoldedSourceWithHistory',
        'PASS DocumentVideoInsertHandlesFrameZeroAndRejectsMissingActiveWithoutHistory',
        'PASS DocumentDeletePreservesSurvivorsAndRestoresNoncontiguousHistory',
        'PASS DocumentWorkspaceStructuralEditsRefreshGridAndLiveMedia',
        'PASS DocumentWorkspaceVirtualRowsFollowStructuralUndoRedo',
        'PASS DocumentWorkspaceGuardsDraftsAndPendingLoads',
        'PASS DocumentNewGuardsCancelInvalidSaveAndRetainsMedia',
        'PASS DocumentNewFailedSaveRetainsAppliedHistoryAndExternalFile',
        'PASS DocumentNewSuccessfulSaveAndDiscardStartFreshHistory',
        'PASS DocumentPersistedFoldQueryRowsUsesDisplayExtentAndSourceIdentity',
        'PASS DocumentDuplicateUsesFreshRunCopiesAndSharedHistory',
        'PASS DocumentMovePreservesIdentityBookmarksAndBoundaryNoOps',
        'PASS DocumentTextSortIncludesHiddenSourcesAndPreservesLiveAnchors',
        'PASS DocumentSortUsesStableKeysAndSelectedRunScope',
        'PASS DocumentJoinModesRetainFirstIdentityFieldsAndSharedHistory',
        'PASS RecombineAbsentEmptySingletonAndNoOpPreserveHistory',
        'PASS RecombineHiddenNoncontiguousSelectionUndoRedoAndSaveReload',
        'PASS RecombineActiveRemovalAndSuffixPreserveIdentityAndBookmarks',
        'PASS DocumentDirectTimingUsesHiddenSourceNeighborAndPreservesUnicodeHistorySave',
        'PASS DocumentDirectTimingAdjoinsContiguousBlocksAndRefusesGappedSelection',
        'PASS DocumentDirectTimingPreservesSharedCrossingNeighborEndpoints',
        'PASS DocumentDirectTimingHandlesSingletonEdgesFullSelectionAndEmptyFile',
        'PASS DocumentSelectionNavigationBranchesPreserveIndependentContentHistory',
        'PASS DocumentSelectionAnchorTracksIdentityAcrossReorderDeleteUndoRedo',
        'PASS DocumentSelectionNavigationRevealsFoldedTargetsAndSkipsDeadIds',
        'PASS DocumentSelectionNavigationSessionStateSurvivesSaveNotReplacement',
        'PASS DocumentSelectionNavigationExactVisibleRoutesAndEmptyGuards',
        'PASS DocumentSwapMovesTwoSourceIdsAndRestoresFoldedHistory',
        'PASS DocumentSelectAllIncludesHiddenSourcesWithoutContentHistory',
        'PASS DocumentWhitespaceSplitPreservesUnicodeMetadataIdsAndFolding',
        'PASS DocumentKaraokeSplitRejectsMissingAndUnsplittableSourcesWithoutHistory',
        'PASS DocumentKaraokeSplitReplacesMixedHiddenSourcesPreservingFieldsFoldsAndHistory',
        'PASS DocumentKaraokeSplitRemovesReplacedFoldBoundariesWithoutCopyingMarkers',
        'PASS DocumentKaraokeSplitRetiresRenderedPreviewWithoutPersistingTransientTags',
        'PASS DocumentCursorSplitStrategiesPreserveUnicodeSourceIdentitySelectionFoldsAndSaveCheckpoint',
        'PASS DocumentCursorSplitRejectsMissingSourcesAndVideoTimeAndHandlesEmptyTextEndpoints',
        'PASS DocumentCursorSplitPreservesLiveShiftAnchor',
        'PASS DocumentFrameSplitUsesSharedRunCopiesAndPreservesMetadataFoldsAndHistory',
        'PASS DocumentFrameSplitKeepsLegacySingletonFirstLastAndOutsideFrameEndpoints',
        'PASS DocumentFrameSplitRejectsMissingSelectionAndInvalidVideoInputsBeforeMutation',
        'PASS DocumentTextSortRefusesValidTimingDraftWithoutImplicitApplyOrDiscard',
        'PASS DocumentRowsMenuRoutesCommandsAndPreservesDraftGuards',
        'PASS DocumentReorderRefreshesNativeCellsAndLiveOverlay',
        'STATUS passed'
    ) } elseif ($Suite -eq 'waveform') { @(
        'PASS WaveformSessionUsesSharedSummariesForRealPcmSignals',
        'PASS WaveformSessionSeparatesReadyBlocksFromUnknownAudio',
        'PASS WaveformSessionRejectsStaleRequestsSourcesAndDestroyedCallbacks',
        'PASS WaveformWindowBoundsLongRecordingQueriesAndRecoversExplicitly',
        'PASS WaveformShiftWheelWithoutAmplitudeOwnerDoesNotPan',
        'PASS WaveformControlDrawsSignalSilenceUnknownAndTimelineMarkers',
        'PASS WaveformPointerStagesPreservedDraftAndCommitsOneSharedHistoryEntry',
        'PASS WaveformNativeShiftWheelUsesAmplitudeOwnerAndPreservesDraftAndSource',
        'PASS WaveformWheelModifiersKeepAmplitudeAndHorizontalZoomRemaindersSeparate',
        'PASS WaveformRefreshPreservesPlaybackAuthorityAndAppliedAudition',
        'STATUS passed'
    ) } elseif ($Suite -eq 'color-picker') { @(
        'PASS ColorPickerWxStructureAndEveryAncestorAllocation',
        'PASS ColorPickerChannelsHexAlphaPreviewAndCommit',
        'PASS ColorPickerSpectrumModesRecentsAndCancelRestore',
        'PASS ColorPickerOwnedSamplingCancellationFailureAndLifetime',
        'PASS ColorPickerInlineUnicodeAcceptCancelHistoryAndSave',
        'STATUS passed'
    ) } elseif ($Suite -eq 'playback') { @(
        'PASS VideoPlaybackCoalescesClockBurstsWithoutStarvingInFlightFrames',
        'PASS VideoPlaybackInvalidatesSeekCancelContentReplacementAndDecodeFailures',
        'PASS AudioPlaybackIdentityRejectsPendingStoppedReentrantAndReplacedClocks',
        'PASS PlaybackWaitsForRealFirstDrawAndAcknowledgedAudioStart',
        'PASS PlaybackUsesOnlyCurrentAudioIdentityAndDrawsNaturalEndFrame',
        'PASS MotionAnalyzeRetiresAcknowledgedPlaybackClockBeforeJobCompletion',
        'PASS PlaybackDetachedVideoRetainsSessionRoutesNativeInputAndDocksOnClose',
        'PASS PlaybackSteadyClockHonorsCfrVfrBoundariesAndDistinctFinalPixels',
        'PASS PlaybackControlsBoundSeekBurstsAndInvalidateStopReplacementErrorAndShutdown',
        'STATUS passed'
    ) } elseif ($Suite -eq 'audio') { @(
        'PASS AudioSessionSelectsPcmAndPreservesConfiguredCachePolicy',
        'PASS AudioSessionPreservesAcceptedSourceAcrossOpenFailureCancellationAndSupersession',
        'PASS AudioSessionMarshalsTrackChoiceAndCancelsWithoutUiReply',
        'PASS AudioSessionClampsRangesRejectsUnreadyCacheAndTracksCompletion',
        'PASS AudioSessionUpdatesAuditionEndWithoutRestartOrStaleAuthority',
        'PASS AudioSessionCancelsPendingStartsOnStopCloseAndReplacement',
        'PASS AudioSessionOwnsPlayerLifetimeAndSuppressesDestroyedCallbacks',
        'PASS AudioClipExportUsesExactSharedWavEndpointRoundingAndIdentity',
        'PASS AudioClipExportReportsReadAndWriteFailuresWithoutRetiringMedia',
        'PASS AudioClipExportKeepsAcceptedSourceAcrossReplacement',
        'PASS AudioClipExportCompletesAcceptedWorkBeforeCloseRetiresSource',
        'PASS AudioClipExportShutdownDrainsAcceptedWorkWithoutUiCallbacks',
        'PASS AudioWorkspaceClipCommandUsesSelectedAppliedBoundsAndCancelsStaleDialogs',
        'PASS AudioWindowUsesAppliedSubtitleRangeWithFakePlayerAndVolume',
        'STATUS passed'
    ) } elseif ($Suite -eq 'timing') { @(
        'PASS TimingModelAppliesSelectedRowsWithBookmarksHistoryAndSaveProjection',
        'PASS TimingModelRejectsInvalidAndNoopWithoutMutatingHistory',
        'PASS TimingModelSnapsCfrVfrBoundariesAndPreservesFrameIdentity',
        'PASS TimingControlsSeparateLiveBodyFromValidatedTimingTransactions',
        'PASS TimingControlsSnapDisplayedFrameInsteadOfQueuedSeekTarget',
        'PASS TimingControlsRenderFrameBoundariesAndPersistSnappedTiming',
        'PASS TimingControlsTimeByFrameAndFallBackWithoutMedia',
        'STATUS passed'
    ) } elseif ($Suite -eq 'motion-track' -and $MotionPrecision) { @(
        'PASS MotionTrackNativeAffinePrecisionApplyReloadDrawn',
        'PASS MotionTrackNativeHomographyPrecisionApplyReloadDrawn',
        'STATUS passed'
    ) } elseif ($Suite -eq 'motion-track') { @(
        'PASS MotionTrackNativeRoiUsesDrawnFrameAndPreservesCaptureLossEdits',
        'PASS MotionTrackNativeAnalyzeRunsFourModelsWithoutSubtitleMutation',
        'PASS MotionTrackNativeCancelContinueKeepsJobAndCommittedPrefix',
        'PASS MotionTrackNativeCompactExactReapplyPreservesOriginalsAndHistory',
        'PASS MotionTrackNativeStaleSourceTimingAndRowsRejectApply',
        'PASS MotionTrackNativeDialogOptionsAndReattachFollowCurrentHost',
        'STATUS passed'
    ) } elseif ($Suite -eq 'visual-edit-document') { @(
        'PASS VisualFeatureSelectionPublishesOneNormalizedBookmark',
        'PASS VisualEditCommitsMultipleRowsAsOneUndoEntry',
        'PASS VisualEditRejectsStaleAndDuplicateBatchesAtomically',
        'STATUS passed'
    ) } elseif ($Suite -eq 'visual-tools' -and $VisualMotionApply) { @(
        if ($VisualMotionApply -ne 'rect-clip') { 'PASS VisualToolsNativeMotionApplyPublicationFailureRetiresDragAndRecovers' }
        if ($VisualMotionApply -ne 'drag') { 'PASS VisualToolsNativeMotionApplyPublicationFailureRetiresRectClipAndRecovers' }
        'STATUS passed'
    ) } elseif ($Suite -eq 'visual-tools' -and $NearCamera) { @(
        'PASS VisualToolsNativeRotateXYNearCameraPreservesVisibleFrontRay',
        'STATUS passed'
    ) } elseif ($Suite -eq 'visual-tools') { @(
        'PASS VisualToolsNativeMixedDragCommitsOneUndoAndRendersHandles',
        'PASS VisualToolsNativeStyledFallbackUsesAlignmentAndDialogueMargins',
        'PASS VisualToolsNativeMixedMotionDoubleClickKeepsCanonicalHandlesAndHistory',
        'PASS VisualToolsNativeRectClipPreservesInverseAndOneUndo',
        'PASS VisualToolsNativeRotateZPreservesPreviewIdentityAndExactHistory',
        'PASS VisualToolsNativeRotateXYUsesProjectedPreviewAndExactHistory',
        'PASS VisualToolsNativeScaleUsesInheritedPercentagesAndExactHistory',
        'PASS VisualToolsNativeTransformOriginsModifiersAndFoldedSources',
        'PASS VisualToolsNativeRepeatedNudgeUsesSettingsHiddenSourcesAndOneIdleCommit',
        'PASS VisualToolsNativeNormalizeUsesEachHiddenSourceRatioAndExactHistory',
        'PASS VisualToolsNativeDiscreteCommandsRejectOwnerGateAndUnsupportedModes',
        'PASS VisualToolsNativeNudgeNormalizeAndPressRespectFinalHistoryBoundaries',
        'PASS VisualToolsNativeVectorClipDrawsScaledInverseContoursAndHandlePixels',
        'PASS VisualToolsNativeVectorClipEditsSevenModesHiddenRowsAndExactHistory',
        'PASS VisualToolsNativeVectorClipFreehandReleaseSmoothsAndReturnsToDrag',
        'PASS VisualToolsNativeVectorClipPointSelectionAndReturnPreserveOriginalBytes',
        'PASS VisualToolsNativeVectorClipQueuesModeAfterFinalAndRejectsStalePress',
        'PASS VisualToolsNativeVectorClipRetiresCaptureSourceFrameViewportAndToolOwners',
        'PASS VisualToolsNativeVectorClipRejectsUnsupportedAndNonfiniteSourcesAtomically',
        'PASS VisualToolsNativeMeasureCreatesSessionGuidesAndDrawsLabels',
        'PASS VisualToolsNativeMeasureEditsLabelsAndCancelsCapturedGuides',
        'PASS VisualToolsNativeMeasurePreservesGuidesUntilVideoReplacement',
        'PASS VisualToolsNativePerspectiveEditsTargetsWithoutSubtitleHistory',
        'PASS VisualToolsNativePerspectiveRejectsInvalidTargetsAndPreservesOptions',
        'PASS VisualToolsNativePerspectiveAppliesActiveLineWithExactHistory',
        'PASS VisualToolsNativePerspectiveRetiresCapturedAndStaleTargets',
        'PASS VisualToolsNativePerspectiveMeasuresStyledTextAndRejectsAnimatedSource',
        'PASS VisualToolsNativeAutohideTracksPointerAndCapturedPresentation',
        'PASS VisualToolsNativeAutohideKeepsSessionGuidesAndCancelsMeasureCapture',
        'PASS VisualToolsNativeVisualShadeRefreshesWithoutPointerMotion',
        'PASS VisualToolsNativeVisualPaletteRefreshesDistinctConsumerRoles',
        'PASS VisualToolsNativeGeometryLinkingTranslatesHiddenClipOriginAndMoveTimes',
        'PASS VisualToolsNativeGeometryLinkingIgnoresCapturedToggleAndRestoresExactOrigin',
        'PASS VisualToolsNativeGeometryLinkingScalesPerSourceInAnisotropicLayout',
        'PASS VisualToolsNativeGeometryLinkingNormalizesEachSourceAndKeepsNoOpHistory',
        'PASS VisualToolsNativeGeometryLinkingQueuesNormalizeAfterActualNudgeFinal',
        'PASS VisualToolsNativeGeometryLinkingRotatesClipWithIndependentCornerOracle',
        'PASS VisualToolsNativeGeometryLinkingUsesPoseForOriginInsteadOfTranslation',
        'PASS VisualToolsNativeGeometryLinkingRejectsBadSecondRowAndOffAllowsPerspective',
        'PASS VisualToolsNativeGeometryLinkingRetainsLastValidDraftAfterRejectedScale',
        'PASS VisualToolsNativeGeometryLinkingRetiresFrameAndRebindsSourceAfterRejection',
        'PASS VisualToolsNativeShearDrawsOwnedGeometryLabelsAndPixels',
        'PASS VisualToolsNativeShearDragsDistinctHiddenSourcesAndRestoresExactNoop',
        'PASS VisualToolsNativeShearNudgeResetUseSeparateFinalHistory',
        'PASS VisualToolsNativeShearRejectsAnimatedSelectionAndRetiresPendingCommands',
        'PASS VisualToolsNativeCrossHoverUsesFullCanvasLabelsAndNativePixels',
        'PASS VisualToolsNativeCrossDoubleClickTranslatesHiddenRowsAndExactHistory',
        'PASS VisualToolsNativeCrossRejectsLateDoubleClickBeforeFinalDraw',
        'PASS VisualToolsNativeTextMeasuresAndDrawsStylesAtSimulatedFractionalDpi',
        'PASS VisualToolsNativeTextRecreatesSurfaceWithoutMetricOrPixelDrift',
        'PASS VisualToolsPanZoomAndSimulatedFractionalDpiKeepHitTestingAligned',
        'PASS VisualToolsMixedTagReturnPreservesNormalizationAndExactUndo',
        'PASS VisualToolsReturnToOriginRestoresLivePreviewWithoutHistory',
        'PASS VisualToolsCaptureLossSwitchAndStaleDocumentRetireDrafts',
        'PASS VisualToolsSubtitleRebindFinishesCapturedGestureBeforeSessionReset',
        'PASS VisualToolsFinalAcknowledgementSurvivesSurfaceInvalidation',
        'PASS VisualToolsFailedAndCancelledOpenPreserveOldHandles',
        'PASS VisualToolsContinuousMultilinePreviewUsesIncrementalUpdatesAndCachedSource',
        'STATUS passed'
    ) } elseif ($SecondaryProviderPreferences) { @(
        'PASS SecondaryPreferencesNativeDraftAndCancelPreserveConfiguration',
        'PASS SecondaryPreferencesNativeApplyAndLaterCancelKeepAppliedBaseline',
        'PASS SecondaryPreferencesNativeReopenAndAcceptRestoreFollowMain',
        'STATUS passed'
    ) } elseif ($SecondaryProviderRendered) { @(
        'PASS SecondaryProviderRenderedDrawnFrameIsNotCurrentForNewRenderer',
        'PASS SecondaryProviderRenderedStrictFailureRetiresDrawnIdentityAndRecovers',
        'STATUS passed'
    ) } elseif ($SecondaryProviderPolicy) { @(
        'PASS VideoSessionSecondaryPreferenceFollowsAndRequiresExplicitProvider',
        'PASS VideoSessionBitmapSubtitleRendererTransitions',
        'PASS VideoSessionSecondaryBitmapIgnoresTextPreferenceAndRetires',
        'STATUS passed'
    ) } elseif ($Suite -eq 'video-session') { @(
        'PASS VideoSessionVisualPreviewCommitsFinalSnapshotWithoutSourceRedecode',
        'PASS VideoSessionVisualPreviewCancellationRestoresCommittedPixels',
        'PASS VideoSessionVisualPreviewStaleEditPreservesNewerCommittedPixels',
        'PASS VideoSessionVisualPreviewStructuralReplacementRestoresCurrentRows',
        'PASS VideoSessionVisualPreviewResumesAfterClearingSubtitles',
        'PASS VideoSessionVisualPreviewRejectsInvalidBatchAtomically',
        'PASS VideoSessionVisualPreviewCumulativeOmissionsRestoreCommittedPixels',
        'PASS VideoSessionVisualPreviewRetiresDraftOnCloseAndReplacement',
        'PASS VideoSessionVisualPreviewTerminalDiscardRestoresOwnedBaselineWithoutPublication',
        'PASS VideoSessionBitmapSubtitleRendererTransitions',
        $(if ($lines -ccontains 'CONFIG PGS decoder unavailable; repeated bitmap clear not exercised') {
            'CONFIG PGS decoder unavailable; repeated bitmap clear not exercised'
        } else {
            'PASS VideoSessionBitmapRepeatedClearRetiresInstalledProvider'
        }),
        'PASS VideoSessionRawFramesFeedColorPicking',
        'PASS VideoSessionSelectsRealY4MFactoryAndSeeksDecodedPixels',
        'PASS VideoSessionSelectsFFmpegSourceAndSeeksRealAviContainer',
        'PASS VideoSessionSelectsLsmasNativeAndSeeksRealAviContainer',
        'PASS VideoSessionReportsProgressAndPreservesAcceptedVideoOnCancelOrFailure',
        'PASS VideoSessionSupersedesOpenAndCancelsAlreadyQueuedCompletion',
        'PASS VideoSessionCoalescesBurstSeeksAndRejectsInFlightStaleFrame',
        'PASS VideoSessionRejectsStaleFrameAlreadyQueuedOnUiThread',
        'PASS VideoSessionRetainsImageAfterDecodeFailureAndRecoversOnSeek',
        'PASS VideoSessionMarshalsTrackChoiceAndCancelsWithoutWaitingForReply',
        'PASS VideoSessionCloseReopenAndDestructionRejectOldProviderCallbacks',
        'PASS VideoSessionHonorsConsumerAcceptanceSeekBoundsAndReentrantClose',
        'PASS VideoWindowControlsOpenSelectProviderSeekAndCloseRealMedia',
        'STATUS passed'
    ) } elseif ($Suite -eq 'secondary-identity') { @(
        'PASS SecondaryIdentityCapturesCodecAndReplaysExactSelection',
        'PASS SecondaryIdentityRejectsReplacedMediaAndPreservesPreviousResult',
        'PASS SecondaryIdentityRejectsCodecMismatchAndMissingSource',
        'PASS SecondaryIdentityRejectsSourceChangedDuringRead',
        'STATUS passed'
    ) } elseif ($Suite -eq 'secondary-persistence') { @(
        'PASS SecondaryAssociationMetadataPreservesPrimary',
        'PASS SecondaryAssociationSaveAsRebasesAndRollsBack',
        'PASS SecondaryAssociationUiOffOmitsReferences',
        'PASS SecondaryAssociationEmbeddedAndLegacySelection',
        'STATUS passed'
    ) } elseif ($Suite -eq 'secondary-loader') { @(
        'PASS MatroskaSelectionAndReplay'
        'PASS CancellationWinsBeforePublication'
        $(if ($lines -ccontains 'CONFIG PGS decoder unavailable; availability rejection verified') {
            'CONFIG PGS decoder unavailable; availability rejection verified'
        })
        'PASS PgsRemainsBitmap'
        $(if ($lines -ccontains 'CONFIG VobSub decoder unavailable; availability rejection verified') {
            'CONFIG VobSub decoder unavailable; availability rejection verified'
        })
        'PASS VobSubSelectsAndReplaysNonDefaultTrack'
        'STATUS passed'
    ) } else { @(
        'PASS CompositedSurfaceRejectsUnknownBackend'
        'PASS CompositedSurfaceCapturesRawAndSubtitleFramesWithoutChangingPreview'
        'PASS CompositedSurfaceRendersDecodedFramesAndOverlay'
        'PASS CompositedSurfaceProducesOpaqueD2DPixels'
        'PASS CompositedSurfaceClearsRetainedPixels'
        'PASS CompositedSurfaceReplicatesNpotSourceAndDirtyOverlayEdges'
        'PASS CompositedSurfaceResizesInsideParentWithoutVisibleChild'
        'PASS CompositedSurfacePresentsDuringSystemSizingLoop'
        'PASS CompositedSurfaceUsesCompositionClipAndVisibility'
        'PASS CompositedSurfaceSizesFractionalDpiFromAbsoluteEdges'
        'PASS CompositedSurfaceRejectsInvalidFramesWithoutLosingImage'
        'PASS CompositedSurfaceRestoresForeignContext'
        'PASS CompositedSurfaceReleasesBothDestructionOrders'
        'PASS SecondarySubtitlePreviewDrawsIndependentSubtitlesAtMainFrame'
        'PASS SecondarySubtitlePreviewReplaysAcceptedTrackWithoutNewChoice'
        'PASS SecondarySubtitlePreviewReportsTerminalOpenFailureOnce'
        'PASS SecondarySubtitlePreviewFollowsCurrentScriptEditsWithDrawnRevision'
        'PASS SecondarySubtitlePreviewFollowsCurrentScriptUndo'
        'PASS SecondarySubtitlePreviewFollowsNewCurrentScript'
        'PASS SecondarySubtitlePreviewExternalSourceDisconnectsCurrentScriptFollow'
        $(if ($lines -ccontains 'CONFIG PGS decoder unavailable; positive bitmap presentation scenarios not run') {
            'CONFIG PGS decoder unavailable; positive bitmap presentation scenarios not run'
        } else {
            'PASS SecondarySubtitlePreviewDrawsDecodedPgsBitmap'
            'PASS SecondarySubtitlePreviewRejectsHistoricalPgsDrawAtSameFrame'
            'PASS SecondarySubtitlePreviewSwitchesFromPgsBitmapToText'
        })
        'PASS SecondarySubtitlePreviewRejectsStaleFramesAndRetiresOwnedSources'
        'STATUS passed'
    ) }
    if ($Suite -eq 'video' -and $ExpectBackendFailure) { $expected = @('PASS CompositedSurfaceRejectsUnavailableBackend', 'STATUS passed') }
    if ($Suite -eq 'video-session' -and $SceneChange) {
        $windowIndex = [Array]::IndexOf([object[]]$expected, 'PASS VideoWindowControlsOpenSelectProviderSeekAndCloseRealMedia')
        if ($windowIndex -lt 1) { throw 'The video-session scenario inventory lost its window-control boundary.' }
        $expected = @($expected[0..($windowIndex - 1)]) + @(
            'PASS VideoSessionSceneChangeFrozenRequestStagingProgressAndCacheReuse',
            'PASS VideoSessionSceneChangeCancellationManualOwnershipAndPublicationFailurePreserveCache',
            'PASS VideoSessionSceneChangeConfirmationCancelReplacementShutdownAndLateReplies',
            'PASS VideoSessionSceneChangeSourceReplacementAndShutdownWhileScanning'
        ) + @($expected[$windowIndex..($expected.Count - 1)])
    }
    if ($observeToolbarUia) {
        $capabilities = Get-Content -LiteralPath (Join-Path $outputPath 'combined-preferences-capabilities.txt')
        if (($capabilities -join "`n") -ceq "dictionary_editable=0`nexpected_config_changes=2") {
            $expected = @($expected | ForEach-Object {
                if ($_ -cmatch '^PASS (WorkspaceCombinedPreferencesPreservesLiveDictionaryEngine|WorkspaceAppliedPreferencesSavedVisualReopenUsesNewDictionary|WorkspaceAppliedPreferencesContinuedEditUsesNewDictionary)$') {
                    'SKIP ' + $Matches[1] + ' Hunspell unavailable'
                } else { $_ }
            })
        } elseif (($capabilities -join "`n") -cne "dictionary_editable=1`nexpected_config_changes=3") {
            throw 'Workspace dictionary capability evidence is missing or invalid.'
        }
    }
    if ($AssNativeMouseDiagnostic) {
        $contrast = Get-Content -Raw -LiteralPath (Join-Path $outputPath 'ass-native-mouse-contrast.json') | ConvertFrom-Json -AsHashtable
        if ($contrast.case_id -cne 'AssNativeMouseContrastRecordsIoAndNativeOutcomes' -or
            $contrast.diagnostic_status -cne 'observed' -or $contrast.acceptance_status -cne 'not_run' -or
            $contrast.physical_mouse_acceptance -isnot [bool] -or $contrast.physical_mouse_acceptance -or
            $contrast.expected_utf16_hex -cne '0070 006F 0073') {
            throw 'The native mouse contrast did not identify its diagnostic-only contract.'
        }
        foreach ($name in @('io_matches_expected', 'native_matches_expected', 'same_source', 'same_line', 'same_model',
                'same_window', 'same_owner', 'same_history', 'same_target')) {
            if ($contrast[$name] -isnot [bool] -or ($name -ne 'io_matches_expected' -and !$contrast[$name])) {
                throw "The native mouse contrast lost its typed invariant: $name."
            }
        }
        if ($contrast.io_matches_expected -ne ($contrast.io_actual_utf16_hex -ceq $contrast.expected_utf16_hex) -or
            $contrast.native_actual_utf16_hex -cne $contrast.expected_utf16_hex) {
            throw 'The native mouse contrast misreported the observed IO or strict native outcome.'
        }
        $initial = $contrast.initial
        $stableFields = @('source_utf16_hex', 'viewer_source_utf16_hex', 'active_row', 'line_id', 'line_pointer',
            'model_pointer', 'native_window_pointer', 'native_handle', 'focused_composition_pointer',
            'focused_control_pointer', 'active_viewer_pointer', 'selected_rows', 'revision', 'committed_revision',
            'document_dirty', 'document_can_undo', 'document_can_redo', 'viewer_can_undo', 'viewer_can_redo',
            'viewer_modified', 'timing_draft', 'other_owner_unchanged')
        foreach ($phase in @('initial', 'official_io', 'native_reset', 'native_messages')) {
            $snapshot = $contrast[$phase]
            if ($snapshot -isnot [System.Collections.IDictionary]) { throw "Missing native mouse snapshot: $phase." }
            foreach ($field in $stableFields) {
                if (!$initial.Contains($field) -or !$snapshot.Contains($field) -or
                    (ConvertTo-Json -Compress -InputObject $snapshot[$field]) -cne (ConvertTo-Json -Compress -InputObject $initial[$field])) {
                    throw "The native mouse snapshot changed or omitted $phase/$field."
                }
            }
            foreach ($field in @('document_dirty', 'document_can_undo', 'document_can_redo', 'viewer_can_undo',
                    'viewer_can_redo', 'viewer_modified', 'timing_draft', 'other_owner_unchanged')) {
                if ($snapshot[$field] -isnot [bool]) { throw "Untyped native mouse state: $phase/$field." }
            }
        }
        if (!$initial.source_utf16_hex -or $initial.source_utf16_hex -cne $initial.viewer_source_utf16_hex -or
            !$initial.other_owner_unchanged -or $initial.document_dirty -or $initial.document_can_undo -or
            $initial.document_can_redo -or $initial.viewer_can_undo -or $initial.viewer_can_redo -or $initial.timing_draft -or
            ($initial.anchor -join ',') -cne '0,0' -or ($initial.focus -join ',') -cne '0,0' -or
            ($contrast.native_reset.anchor -join ',') -cne '0,0' -or ($contrast.native_reset.focus -join ',') -cne '0,0' -or
            ($contrast.native_messages.anchor -join ',') -cne '0,5' -or ($contrast.native_messages.focus -join ',') -cne '0,8' -or
            $contrast.official_io.selection_utf16_hex -cne $contrast.io_actual_utf16_hex -or
            $contrast.native_messages.selection_utf16_hex -cne $contrast.native_actual_utf16_hex) {
            throw 'The native mouse contrast lost its clean reset, exact selection or independent owner.'
        }
        foreach ($phase in @('native_boundary_before', 'native_boundary_after')) {
            $boundary = $contrast[$phase]
            if ($boundary -isnot [System.Collections.IDictionary] -or $boundary.hwnd -cne $initial.native_handle -or
                $boundary.process_id -le 0 -or $boundary.window_thread -le 0 -or $boundary.owned -isnot [bool] -or !$boundary.owned) {
                throw "The native mouse boundary does not identify its owned window: $phase."
            }
            foreach ($flag in @('capturing', 'ctrl', 'shift', 'alt', 'os_super')) {
                if ($boundary[$flag] -isnot [bool] -or $boundary[$flag]) { throw "The native mouse boundary retained $phase/$flag." }
            }
            foreach ($field in @('hwnd', 'process_id', 'window_thread')) {
                if ($boundary[$field] -cne $contrast.native_boundary_before[$field]) { throw "Native mouse boundary identity changed: $field." }
            }
        }
        $selections = @(Import-Csv -LiteralPath (Join-Path $outputPath 'ass-semantics-selection.tsv') -Delimiter "`t")
        $targets = @(Import-Csv -LiteralPath (Join-Path $outputPath 'ass-semantics-targets.tsv') -Delimiter "`t")
        if ($selections.Count -ne 2 -or $targets.Count -ne 2 -or ($selections.route -join ',') -cne 'official_io,native_messages' -or
            ($targets.route -join ',') -cne 'official_io,native_messages') {
            throw 'The native mouse contrast is missing its two ordered route observations.'
        }
        for ($i = 0; $i -lt 2; ++$i) {
            $selection = $selections[$i]
            $target = $targets[$i]
            $route = if ($i -eq 0) { 'io' } else { 'native' }
            if ($selection.check -cne [string]($i + 1) -or $selection.click -cne [string]($i + 1) -or
                $target.click -cne [string]($i + 1) -or $selection.expected_utf16_hex -cne $contrast.expected_utf16_hex -or
                $selection.selection_utf16_hex -cne $contrast[($route + '_actual_utf16_hex')] -or
                ($target.logical_client_x, $target.logical_client_y -join ',') -cne ($contrast[($route + '_target_logical')] -join ',') -or
                ($target.native_x, $target.native_y -join ',') -cne ($contrast[($route + '_target_native')] -join ',')) {
                throw "The native mouse contrast lost its route/target correspondence: $route."
            }
        }
        if (($contrast.io_target_logical -join ',') -cne ($contrast.native_target_logical -join ',') -or
            ($contrast.io_target_native -join ',') -cne ($contrast.native_target_native -join ',')) {
            throw 'The native mouse contrast used different A/B points.'
        }
        $messages = @(Import-Csv -LiteralPath (Join-Path $outputPath 'ass-native-mouse-messages.tsv') -Delimiter "`t")
        if ($messages.Count -ne 5 -or ($messages.step -join ',') -cne '1,2,3,4,5' -or
            ($messages.message -join ',') -cne 'WM_MOUSEMOVE,WM_LBUTTONDOWN,WM_LBUTTONUP,WM_LBUTTONDBLCLK,WM_LBUTTONUP' -or
            ($messages.message_code -join ',') -cne '512,513,514,515,514' -or ($messages.wparam -join ',') -cne '0,1,0,1,0') {
            throw 'The native mouse contrast did not record the exact stationary Windows message sequence.'
        }
        foreach ($message in $messages) {
            if ($message.route -cne 'native_messages' -or $message.hwnd -cne $initial.native_handle -or
                $message.process_id -ne $contrast.native_boundary_before.process_id -or
                $message.window_thread -ne $contrast.native_boundary_before.window_thread -or
                ($message.native_x, $message.native_y -join ',') -cne ($contrast.native_target_native -join ',') -or
                [int]$message.native_x -lt 0 -or [int]$message.native_y -lt 0 -or
                [int]$message.native_x -ge [int]$message.client_width -or [int]$message.native_y -ge [int]$message.client_height) {
                throw 'The native mouse contrast message lost its owned client target.'
            }
        }
        $events = @(Import-Csv -LiteralPath (Join-Path $outputPath 'ass-semantics-mouse-events.tsv') -Delimiter "`t")
        foreach ($route in @('official_io', 'native_messages')) {
            $routeEvents = @($events | Where-Object route -CEQ $route)
            if ($routeEvents.Count -eq 0 -or @($routeEvents | Where-Object phase -CEQ 'double-click-after-body-handlers').Count -ne 1 -or
                $routeEvents[-1].phase -cne 'up-after-window-handlers' -or $routeEvents[-1].left -cne '0') {
                throw "The native mouse contrast lost routed double-click/Up observations: $route."
            }
            foreach ($event in $routeEvents) {
                if ($event.ctrl -cne '0' -or $event.shift -cne '0' -or $event.alt -cne '0' -or $event.os_super -cne '0' -or
                    $event.same_native_window -cne '1' -or $event.native_window -cne $initial.native_window_pointer -or
                    $event.model_source_utf16_hex -cne $initial.source_utf16_hex -or $event.viewer_source_utf16_hex -cne $initial.source_utf16_hex) {
                    throw "The native mouse contrast routed event changed modifiers, source or window: $route."
                }
            }
        }
    }
    if (($lines -join "`n") -cne ($expected -join "`n")) {
        throw 'The process did not report every expected smoke assertion exactly once in order.'
    }
    if ($Suite -eq 'motion-track' -and $MotionPrecision) {
        $cleanup = @(Get-Content -LiteralPath (Join-Path $outputPath 'motion-track-cleanup.txt'))
        if (($cleanup -join "`n") -cne "video_destroyed=1`nwindow_destroyed=1`nruntime_shutdown=1") { throw 'Motion precision did not complete normal shutdown.' }
    }
    if ($Suite -eq 'motion-track' -and !$MotionPrecision) {
        $lifecycle = [ordered]@{status='failed'; same_profile=$true; first_pid=$session.Process.Id; first_exit_code=$exitCode; reload_pid=$null; reload_exit_code=$null; first_normal_exit=$false; reload_normal_exit=$false}
        $lifecyclePath = Join-Path $outputPath 'motion-track-lifecycle.json'
        try {
            $cleanup = @(Get-Content -LiteralPath (Join-Path $outputPath 'motion-track-cleanup.txt'))
            if (($cleanup -join "`n") -cne "video_destroyed=1`nwindow_destroyed=1`nruntime_shutdown=1") { throw 'The first Motion process did not complete normal shutdown.' }
            $lifecycle.first_normal_exit = $true
            $configPath = Join-Path $outputPath 'profile/user/config.json'
            function Assert-MotionDiskOptions {
                $config = Get-Content -Raw -LiteralPath $configPath | ConvertFrom-Json -AsHashtable
                $motion = $config['Tool']['Motion Track']
                foreach ($entry in @(@('Model',1), @('Direction',0), @('Apply Mode',1), @('Position Decimals',4), @('Search Radius',12), @('Smooth Frames',3))) {
                    if (!$motion.Contains($entry[0]) -or ($motion[$entry[0]] -isnot [long] -and $motion[$entry[0]] -isnot [int]) -or $motion[$entry[0]] -ne $entry[1]) { throw "Motion disk option differs: $($entry[0])." }
                }
                foreach ($name in @('Stabilize', 'Scale Border Shadow Blur', 'Apply Fad')) {
                    if ($motion[$name] -isnot [bool] -or !$motion[$name]) { throw "Motion disk option differs: $name." }
                }
                if ($motion['Template Refresh'] -isnot [bool] -or $motion['Template Refresh']) { throw 'Motion disk option differs: Template Refresh.' }
                if ($motion['Compact Error'] -isnot [double] -or $motion['Compact Error'] -ne 0.37) { throw 'Motion disk option differs: Compact Error.' }
            }
            Assert-MotionDiskOptions
            Copy-Item -LiteralPath $configPath -Destination (Join-Path $outputPath 'motion-track-first-config.json')
            $session.DisposeBefore($runtimeBudget.worker_deadline_tick)
            $session = $null
            $remaining = Get-RuntimeRemainingMilliseconds $runtimeBudget.scenario_deadline_tick
            if ($remaining -le 0) { throw 'The Motion reload exhausted the original supervisor deadline.' }
            $env:AEGISUB_GACUI_MOTION_RELOAD = '1'
            $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
            $lifecycle.reload_pid = $session.Process.Id
            $ownedReceipt = [ordered]@{pid=$session.Process.Id; path=[RuntimeFailureNative]::ImagePath($session.Process); start_utc=$session.Process.StartTime.ToUniversalTime().ToString('O')}
            if (![string]::Equals($ownedReceipt.path,$executablePath,[StringComparison]::OrdinalIgnoreCase)) { throw 'Motion reload receipt does not match the requested executable.' }
            $ownedReceipt | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'owned-reload-process.json') -Encoding utf8NoBOM
            if ($lifecycle.reload_pid -eq $lifecycle.first_pid) { throw 'Motion reload did not receive a fresh process identity.' }
            $remaining = Get-RuntimeRemainingMilliseconds $runtimeBudget.scenario_deadline_tick
            if ($remaining -le 0) { throw 'The Motion reload exhausted the original supervisor deadline.' }
            $lifecycle.reload_exit_code = $session.WaitForExit([int]$remaining)
            if ($lifecycle.reload_exit_code -ne 0) { throw 'The Motion reload process did not exit normally.' }
            $reloadLines = @(Get-Content -LiteralPath (Join-Path $outputPath 'motion-track-reload-result.txt'))
            if (($reloadLines -join "`n") -cne "PASS MotionTrackFreshProcessReloadsPersistedOptionsIntoActualDialog`nSTATUS passed") { throw 'The Motion reload did not report its exact actual-dialog assertion.' }
            $cleanup = @(Get-Content -LiteralPath (Join-Path $outputPath 'motion-track-reload-cleanup.txt'))
            if (($cleanup -join "`n") -cne "video_destroyed=1`nwindow_destroyed=1`nruntime_shutdown=1") { throw 'The Motion reload did not complete normal shutdown.' }
            Assert-MotionDiskOptions
            $lifecycle.reload_normal_exit = $true
            $lifecycle.status = 'passed'
        } finally {
            $env:AEGISUB_GACUI_MOTION_RELOAD = $null
            $lifecycle | ConvertTo-Json | Set-Content -LiteralPath $lifecyclePath -Encoding utf8NoBOM
        }
    }
    if ($AssSemantics -or $AssNativeMouseDiagnostic) {
        $locale = @(Import-Csv -LiteralPath (Join-Path $outputPath 'ass-semantics-locale.tsv') -Delimiter "`t")
        if (($locale.phase -join ',') -cne 'before,after' -or $locale[1].char_boundary_facet -cne '1' -or
            @($locale | Where-Object { $_.char_boundary_facet -notin @('0', '1') -or !$_.locale_name }).Count -ne 0) {
            throw 'The ASS fixture did not record its actual segmentation locale bootstrap.'
        }
        $states = @(Import-Csv -LiteralPath (Join-Path $outputPath 'ass-semantics-state.tsv') -Delimiter "`t")
        $phases = if ($AssNativeMouseDiagnostic) { 'ass-smart-boundaries,ass-pair-wrap-draft,ass-pair-negative' }
            else { 'ass-smart-boundaries,ass-pair-wrap-draft,ass-pair-negative,ass-double-click-units' }
        if (($states.phase -join ',') -cne $phases) {
            throw 'The ASS semantics state artifact did not contain its exact ordered phases.'
        }
        $syntax = @(Import-Csv -LiteralPath (Join-Path $outputPath 'syntax-workflow-state.tsv') -Delimiter "`t")
        if (($syntax.phase -join ',') -cne ($states.phase -join ',')) {
            throw 'The ASS semantics syntax artifact lost its exact source-phase inventory.'
        }
        foreach ($state in $states) {
            if (!$state.source_utf16_hex -or $state.insertion -notmatch '^\d+$' -or
                $state.selection_start -notmatch '^\d+$' -or $state.selection_end -notmatch '^\d+$' -or
                $state.timing_draft -notin @('0', '1')) {
                throw 'The ASS semantics state artifact is incomplete or incorrectly typed.'
            }
            if (!(Get-Item -LiteralPath (Join-Path $outputPath ('syntax-' + $state.phase + '.txt'))).Length) {
                throw 'The ASS semantics source artifact is empty.'
            }
        }
    }
    if ($Suite -eq 'grid' -and !$GridColumnAlignment) {
        $geometry = @(Import-Csv -LiteralPath (Join-Path $outputPath 'column-geometry.tsv') -Delimiter "`t")
        foreach ($phase in @('long-offscreen', 'longest-numeric-row', 'longest-numeric-return', 'resize-roundtrip', 'navigation-text', 'shortened-longest',
                'undo-longest', 'deleted-longest', 'undo-delete', 'redo-delete', 'history-restored',
                'large-exact-decimal', 'font-format-roundtrip', 'manual-splitters',
                'manual-large-frame-resize', 'manual-reloaded-timecodes', 'manual-restored-timecodes',
                'manual-no-timecodes', 'manual-replaced', 'manual-empty')) {
            $rows = @($geometry | Where-Object phase -CEQ $phase)
            if ($rows.Count -ne 12 -or ($rows.column -join ',') -cne ((0..11) -join ',')) {
                throw "Adaptive grid geometry is missing a complete native column observation for $phase."
            }
            foreach ($row in $rows) {
                if ([int]$row.dpi -le 0 -or [int]$row.width -le 0 -or [int]$row.minimum -le 0) {
                    throw "Adaptive grid geometry has invalid dimensions or an unobserved native DPI for $phase."
                }
            }
        }
        foreach ($name in @('columns-wide.bmp', 'columns-manual.bmp')) {
            $bytes = [IO.File]::ReadAllBytes((Join-Path $outputPath $name))
            if ($bytes.Length -le 54 -or $bytes[0] -ne 0x42 -or $bytes[1] -ne 0x4d -or
                [BitConverter]::ToInt32($bytes,18) -le 0 -or [BitConverter]::ToInt32($bytes,22) -eq 0 -or
                [BitConverter]::ToUInt32($bytes,2) -ne $bytes.Length) {
                throw "Adaptive grid native capture $name is missing, incomplete, or invalid."
            }
        }
    }
} catch {
    $primary = $_
    if ($env:AEGISUB_GACUI_RUNTIME_FAILURE_DEBUGGER) {
        try { Save-RuntimeFailureEvidence $session $ownedReceipt $runtimeBudget }
        catch {
            try { [IO.File]::WriteAllText((Join-Path $outputPath 'failure-collector-error.txt'),$_.Exception.ToString()) }
            catch { Write-Warning ('Recording the failure collector error also failed: ' + $_.Exception.Message) }
        }
    }
    throw $primary
} finally {
    $env:AEGISUB_GACUI_COMMAND_PUBLICATION_ONLY = $null
    $env:AEGISUB_GACUI_GRID_COLUMN_ALIGNMENT_ONLY = $null
    $env:AEGISUB_GACUI_SECONDARY_PROVIDER_ONLY = $null
    $env:AEGISUB_GACUI_SECONDARY_PROVIDER_RENDERED_ONLY = $null
    $env:AEGISUB_GACUI_SECONDARY_PROVIDER_PREFERENCES_ONLY = $null
    try { Stop-RuntimeSession $session $ownedReceipt $runtimeBudget.worker_deadline_tick }
    catch {
        if (!$primary) { throw }
        Write-Warning ('Runtime cleanup also failed: ' + $_.Exception.Message)
    }
}
