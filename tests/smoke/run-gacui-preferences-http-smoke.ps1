#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string] $Executable,
    [Parameter(Mandatory)] [string] $ArtifactsRoot,
    [switch] $CaptureDialogs,
    [switch] $LayoutMatrix,
    [switch] $UiaWorkflow,
    [switch] $GridFont,
    [switch] $GridDisplay,
    [switch] $GridFocus,
    [switch] $GridFrame,
    [switch] $GridColor,
    [switch] $CharacterCounter,
    [switch] $MarginSpin,
    [switch] $EditorHeight,
    [switch] $TranslationPreferences,
    [switch] $FastJump,
    [switch] $VisualNudge,
    [switch] $PerspectivePreferences,
    [switch] $VisualAppearance,
    [switch] $CoordinateFont,
    [switch] $VideoSliderKeyframes,
    [switch] $ScriptResolution,
    [switch] $SpectrumCache,
    [switch] $TimeInput,
    [switch] $LinkedMedia,
    [switch] $FontCatalog,
    [switch] $Backup,
    [switch] $NotificationOwner,
    [switch] $Autosave,
    [switch] $AutosaveEveryChange,
    [switch] $ExternalChanges,
    [switch] $Srt,
    [switch] $DefaultStyles,
    [switch] $Hotkeys,
    [switch] $CommandsBar,
    [switch] $Toolbar,
    [switch] $VideoToolbar,
    [switch] $CommandsBarLegacy,
    [switch] $AudioPlayback,
    [switch] $AudioDisplay,
    [switch] $AudioBackend,
    [switch] $VideoRenderer,
    [switch] $SubtitleProvider,
    [switch] $SubtitleProviderFallback,
    [switch] $BackendLocale,
    [ValidateSet('en_US', 'zh_CN', 'zz_ZZ')] [string] $UiLanguage = 'en_US',
    [ValidateSet(1, 1.5)] [double] $UiFontScale = 1,
    [switch] $AudioOverlayFont,
    [switch] $AudioOverlayNative,
    [switch] $AudioSeconds,
    [switch] $AudioSecondsNative,
    [switch] $AudioParameters,
    [switch] $AudioColors,
    [switch] $AudioColorsUnlisted,
    [switch] $AdvancedMedia,
    [switch] $AdvancedProvider,
    [switch] $Discord,
    [switch] $DiscordLifecycle,
    [string] $DiscordPeer,
    [ValidateRange(1024, 65535)] [int] $Port = 8903,
    [switch] $Worker,
    [string] $RunDirectory
)
$ErrorActionPreference = 'Stop'
if ($AudioSecondsNative -and !$AudioSeconds) { throw 'AudioSecondsNative requires AudioSeconds.' }
if ($AudioOverlayNative -and !$AudioOverlayFont) { throw 'AudioOverlayNative requires AudioOverlayFont.' }
if ($CommandsBarLegacy -and !$CommandsBar) { throw 'CommandsBarLegacy requires CommandsBar.' }
if ($DiscordLifecycle -and !$Discord) { throw 'DiscordLifecycle requires Discord.' }
if ($SubtitleProviderFallback -and !$SubtitleProvider) { throw 'SubtitleProviderFallback requires SubtitleProvider.' }
if ($NotificationOwner -and !$Backup) { throw 'NotificationOwner requires Backup and runs only its focused notification lifecycle subset.' }
if ($UiaWorkflow -and $UiLanguage -cne 'en_US') { throw 'The existing real-menu UIA workflow requires its explicit English label contract.' }
if ($UiFontScale -ne 1 -and !$LayoutMatrix) { throw 'A UI font override is allowed only in the owned layout matrix fixture.' }
$Transport = 'http'

$Scenario = $(if ($UiaWorkflow) {'preferences-uia-workflow'} elseif ($LayoutMatrix) {'preferences-layout'} elseif ($NotificationOwner) {'notification-owner-lifecycle'} elseif ($GridFont) {'preferences-grid-font'} elseif ($GridDisplay) {'preferences-grid-display'} elseif ($GridFocus) {'preferences-grid-focus'} elseif ($GridFrame) {'preferences-grid-frame'} elseif ($GridColor) {'preferences-grid-color'} elseif ($CharacterCounter) {'preferences-character-counter'} elseif ($EditorHeight) {'preferences-editor-height'} elseif ($MarginSpin) {'preferences-margin-spin'} elseif ($TranslationPreferences) {'preferences-translation-whitespace'} elseif ($VideoSliderKeyframes) {'preferences-video-slider-keyframes'} elseif ($CoordinateFont) {'preferences-coordinate-font'} elseif ($VisualNudge) {'preferences-visual-nudge'} elseif ($PerspectivePreferences) {'preferences-perspective'} elseif ($VisualAppearance) {'preferences-visual-appearance'} elseif ($FastJump) {'preferences-fast-jump'} elseif ($ScriptResolution) {'preferences-script-resolution'} elseif ($SpectrumCache) {'preferences-spectrum-cache'} elseif ($TimeInput) {'preferences-time-input'} elseif ($LinkedMedia) {'preferences-linked-media'} elseif ($FontCatalog) {'preferences-font-catalog'} elseif ($DiscordLifecycle) {'discord-document-lifecycle'} elseif ($Discord) {'discord-preferences-workflow'} elseif ($AdvancedProvider) {'advanced-provider-preferences-workflow'} elseif ($AdvancedMedia) {'advanced-media-preferences-workflow'} elseif ($AudioColorsUnlisted) {'audio-colors-unlisted-workflow'} elseif ($AudioColors) {'audio-colors-preferences-workflow'} elseif ($AudioParameters) {'audio-parameters-preferences-workflow'} elseif ($AudioSeconds) {$(if($AudioSecondsNative){'audio-seconds-native'}else{'audio-seconds-skia'})} elseif ($AudioOverlayFont) {$(if($AudioOverlayNative){'audio-overlay-font-native'}else{'audio-overlay-font-skia'})} elseif ($BackendLocale) {'backend-locale-preferences-workflow'} elseif ($SubtitleProviderFallback) {'subtitle-provider-fallback-workflow'} elseif ($SubtitleProvider) {'subtitle-provider-preferences-workflow'} elseif ($VideoRenderer) {'video-renderer-preferences-workflow'} elseif ($AudioBackend) {'audio-backend-preferences-workflow'} elseif ($AudioDisplay) {'audio-display-preferences-workflow'} elseif ($AudioPlayback) {'audio-playback-preferences-workflow'} elseif ($VideoToolbar) {'video-toolbar-preferences-workflow'} elseif ($Toolbar) {'toolbar-preferences-workflow'} elseif ($CommandsBar) {'commands-bar-preferences-workflow'} elseif ($Hotkeys) {'hotkeys-preferences-workflow'} elseif ($DefaultStyles) {'default-styles-workflow'} elseif ($Srt) {'srt-workflow'} elseif ($ExternalChanges) {'preferences-external-changes'} elseif ($AutosaveEveryChange) {'preferences-autosave-every-change'} elseif ($Autosave) {'preferences-autosave'} elseif ($Backup) {'preferences-backup'} else {'preferences'})
if ([int]$UiaWorkflow.IsPresent + [int]$LayoutMatrix.IsPresent + [int]$BackendLocale.IsPresent + [int]$GridFont.IsPresent + [int]$GridDisplay.IsPresent + [int]$GridFocus.IsPresent + [int]$GridFrame.IsPresent + [int]$GridColor.IsPresent + [int]$CharacterCounter.IsPresent + [int]$EditorHeight.IsPresent + [int]$MarginSpin.IsPresent + [int]$TranslationPreferences.IsPresent + [int]$VideoSliderKeyframes.IsPresent + [int]$FastJump.IsPresent + [int]$CoordinateFont.IsPresent + [int]$VisualNudge.IsPresent + [int]$PerspectivePreferences.IsPresent + [int]$VisualAppearance.IsPresent + [int]$ScriptResolution.IsPresent + [int]$SpectrumCache.IsPresent + [int]$TimeInput.IsPresent + [int]$LinkedMedia.IsPresent + [int]$FontCatalog.IsPresent + [int]$Backup.IsPresent + [int]$Autosave.IsPresent + [int]$AutosaveEveryChange.IsPresent + [int]$ExternalChanges.IsPresent + [int]$Srt.IsPresent + [int]$DefaultStyles.IsPresent + [int]$Hotkeys.IsPresent + [int]$CommandsBar.IsPresent + [int]$Toolbar.IsPresent + [int]$VideoToolbar.IsPresent + [int]$AudioPlayback.IsPresent + [int]$AudioOverlayFont.IsPresent + [int]$AudioSeconds.IsPresent + [int]$AudioDisplay.IsPresent + [int]$SubtitleProvider.IsPresent + [int]$VideoRenderer.IsPresent + [int]$AudioBackend.IsPresent + [int]$AudioParameters.IsPresent + [int]$AudioColors.IsPresent + [int]$AudioColorsUnlisted.IsPresent + [int]$AdvancedMedia.IsPresent + [int]$AdvancedProvider.IsPresent + [int]$Discord.IsPresent -gt 1) { throw 'Select one independent scenario per bounded run.' }
$repo = (Get-Location).Path
if (!(Test-Path -LiteralPath 'CMakeLists.txt')) { throw 'Run from the repository root.' }
. (Join-Path $repo 'tests/smoke/gacui_preferences_http_support.ps1')
$executablePath = (Resolve-Path -LiteralPath $Executable).Path
$artifactsPath = [IO.Path]::GetFullPath($ArtifactsRoot, $repo)
if (!$Worker) {
    $prefix = 'gacui-preferences-'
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
            '-Port', [string]$Port, '-UiLanguage', $UiLanguage, '-UiFontScale', $UiFontScale.ToString([Globalization.CultureInfo]::InvariantCulture), '-RunDirectory', $RunDirectory, '-Worker')) {
        $start.ArgumentList.Add($argument)
    }
    if ($CaptureDialogs) { $start.ArgumentList.Add('-CaptureDialogs') }
    if ($LayoutMatrix) { $start.ArgumentList.Add('-LayoutMatrix') }
    if ($UiaWorkflow) { $start.ArgumentList.Add('-UiaWorkflow') }
    if ($GridFont) { $start.ArgumentList.Add('-GridFont') }
    if ($GridDisplay) { $start.ArgumentList.Add('-GridDisplay') }
    if ($GridFocus) { $start.ArgumentList.Add('-GridFocus') }
    if ($GridFrame) { $start.ArgumentList.Add('-GridFrame') }
    if ($GridColor) { $start.ArgumentList.Add('-GridColor') }
    if ($CharacterCounter) { $start.ArgumentList.Add('-CharacterCounter') }
    if ($EditorHeight) { $start.ArgumentList.Add('-EditorHeight') }
    if ($MarginSpin) { $start.ArgumentList.Add('-MarginSpin') }
    if ($TranslationPreferences) { $start.ArgumentList.Add('-TranslationPreferences') }
    if ($FastJump) { $start.ArgumentList.Add('-FastJump') }
    if ($VisualNudge) { $start.ArgumentList.Add('-VisualNudge') }
    if ($PerspectivePreferences) { $start.ArgumentList.Add('-PerspectivePreferences') }
    if ($VisualAppearance) { $start.ArgumentList.Add('-VisualAppearance') }
    if ($CoordinateFont) { $start.ArgumentList.Add('-CoordinateFont') }
    if ($VideoSliderKeyframes) { $start.ArgumentList.Add('-VideoSliderKeyframes') }
    if ($ScriptResolution) { $start.ArgumentList.Add('-ScriptResolution') }
    if ($SpectrumCache) { $start.ArgumentList.Add('-SpectrumCache') }
    if ($TimeInput) { $start.ArgumentList.Add('-TimeInput') }
    if ($LinkedMedia) { $start.ArgumentList.Add('-LinkedMedia') }
    if ($FontCatalog) { $start.ArgumentList.Add('-FontCatalog') }
    if ($Backup) { $start.ArgumentList.Add('-Backup') }
    if ($NotificationOwner) { $start.ArgumentList.Add('-NotificationOwner') }
    if ($Autosave) { $start.ArgumentList.Add('-Autosave') }
    if ($AutosaveEveryChange) { $start.ArgumentList.Add('-AutosaveEveryChange') }
    if ($ExternalChanges) { $start.ArgumentList.Add('-ExternalChanges') }
    if ($Srt) { $start.ArgumentList.Add('-Srt') }
    if ($DefaultStyles) { $start.ArgumentList.Add('-DefaultStyles') }
    if ($Hotkeys) { $start.ArgumentList.Add('-Hotkeys') }
    if ($CommandsBar) { $start.ArgumentList.Add('-CommandsBar') }
    if ($Toolbar) { $start.ArgumentList.Add('-Toolbar') }
    if ($VideoToolbar) { $start.ArgumentList.Add('-VideoToolbar') }
    if ($CommandsBarLegacy) { $start.ArgumentList.Add('-CommandsBarLegacy') }
    if ($AudioDisplay) { $start.ArgumentList.Add('-AudioDisplay') }
    if ($VideoRenderer) { $start.ArgumentList.Add('-VideoRenderer') }
    if ($SubtitleProvider) { $start.ArgumentList.Add('-SubtitleProvider') }
    if ($SubtitleProviderFallback) { $start.ArgumentList.Add('-SubtitleProviderFallback') }
    if ($AudioBackend) { $start.ArgumentList.Add('-AudioBackend') }
    if ($BackendLocale) { $start.ArgumentList.Add('-BackendLocale') }
    if ($AudioOverlayFont) { $start.ArgumentList.Add('-AudioOverlayFont') }
    if ($AudioOverlayNative) { $start.ArgumentList.Add('-AudioOverlayNative') }
    if ($AudioSeconds) { $start.ArgumentList.Add('-AudioSeconds') }
    if ($AudioSecondsNative) { $start.ArgumentList.Add('-AudioSecondsNative') }
    if ($AudioParameters) { $start.ArgumentList.Add('-AudioParameters') }
    if ($AudioColors) { $start.ArgumentList.Add('-AudioColors') }
    if ($AudioColorsUnlisted) { $start.ArgumentList.Add('-AudioColorsUnlisted') }
    if ($AudioPlayback) { $start.ArgumentList.Add('-AudioPlayback') }
    if ($AdvancedMedia) { $start.ArgumentList.Add('-AdvancedMedia') }
    if ($AdvancedProvider) { $start.ArgumentList.Add('-AdvancedProvider') }
    if ($Discord) { $start.ArgumentList.Add('-Discord'); $start.ArgumentList.Add('-DiscordPeer'); $start.ArgumentList.Add((Resolve-Path -LiteralPath $DiscordPeer).Path) }
    if ($DiscordLifecycle) { $start.ArgumentList.Add('-DiscordLifecycle') }
    if ($Autosave) {
        $autosaveOsTemp=[IO.Path]::GetFullPath($env:TEMP)
        if ([IO.Path]::GetPathRoot($autosaveOsTemp) -ceq [IO.Path]::GetPathRoot($RunDirectory)) { throw 'Absolute-script semantics require a different volume from recovery artifacts.' }
        $autosaveExternalDirectory=Join-Path $autosaveOsTemp ('aegisub-autosave-reference-'+[Guid]::NewGuid().ToString('N'))
        $start.Environment['AEGISUB_AUTOSAVE_REFERENCE_OS_TEMP']=$autosaveOsTemp
        $start.Environment['AEGISUB_AUTOSAVE_REFERENCE_DIRECTORY']=$autosaveExternalDirectory
    }

    foreach ($pair in @(@('APPDATA', 'profile/AppData/Roaming'), @('LOCALAPPDATA', 'profile/AppData/Local'),
            @('USERPROFILE', 'profile'), @('TEMP', 'temp'), @('TMP', 'temp'))) {
        if (($Backup -or $Autosave -or $AutosaveEveryChange -or $ExternalChanges -or $Srt -or $DefaultStyles -or $Hotkeys -or $CommandsBar -or $Toolbar -or $VideoToolbar -or $AudioPlayback -or $AudioOverlayFont -or $AudioSeconds -or $AudioDisplay -or $VideoRenderer -or $SubtitleProvider -or $AudioBackend -or $AudioParameters -or $AudioColors -or $AudioColorsUnlisted -or $AdvancedMedia -or $AdvancedProvider -or $Discord) -and $pair[0] -in @('USERPROFILE','APPDATA','LOCALAPPDATA')) { continue }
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
        if (!$process.WaitForExit($(if ($LayoutMatrix -and $UiFontScale -eq 1.5) {320000} elseif ($AudioColorsUnlisted) {120000} elseif ($Autosave -or $AutosaveEveryChange -or $ExternalChanges -or $Srt -or $DefaultStyles -or $Hotkeys -or $CommandsBar -or $Toolbar -or $VideoToolbar -or $AudioPlayback -or $AudioOverlayFont -or $AudioSeconds -or $AudioDisplay -or $VideoRenderer -or $SubtitleProvider -or $AudioBackend -or $AudioParameters -or $AudioColors -or $AudioColorsUnlisted -or $AdvancedMedia -or $AdvancedProvider -or $Discord) {200000} elseif ($Backup) {180000} else {120000}))) {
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
        if ($Autosave -and [IO.Directory]::Exists($autosaveExternalDirectory)) {
            [IO.File]::Delete((Join-Path $autosaveExternalDirectory 'absolute.lua'))
            [IO.Directory]::Delete($autosaveExternalDirectory,$false)
        }
        [ordered]@{
            status = $(if (!$timedOut -and $exitCode -eq 0) { 'passed' } else { 'failed' })
            transport = $Transport; scenario = $Scenario; worker_exit_code = $exitCode; timed_out = $timedOut
            timeout_seconds = $(if ($LayoutMatrix -and $UiFontScale -eq 1.5) {320} elseif ($AudioColorsUnlisted) {120} elseif ($Autosave -or $AutosaveEveryChange -or $ExternalChanges -or $Srt -or $DefaultStyles -or $Hotkeys -or $CommandsBar -or $Toolbar -or $VideoToolbar -or $AudioPlayback -or $AudioOverlayFont -or $AudioSeconds -or $AudioDisplay -or $VideoRenderer -or $SubtitleProvider -or $AudioBackend -or $AudioParameters -or $AudioColors -or $AudioColorsUnlisted -or $AdvancedMedia -or $AdvancedProvider -or $Discord) {200} elseif ($Backup) {180} else {120}); request_timeout_seconds = 5
            elapsed_ms = [Math]::Round($watch.Elapsed.TotalMilliseconds, 1)
            isolated_inactive_desktop = $true; global_input = $false; real_clipboard = $false
        } | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $RunDirectory 'supervisor.json') -Encoding utf8NoBOM
    }
    if ($NotificationOwner -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $focused=[IO.File]::ReadAllText((Join-Path $RunDirectory 'notification-owner-results.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        $expected=@('NotificationOpeningTransitionDefersUntilOwnerRestored','NotificationLivePickerOwnerPreservesOriginalError','NotificationCloseCallbackUsesCurrentModalOwner','NotificationInitiallyDisposedOwnerDoesNotDispatch','NotificationHiddenDeferredOwnerDestroyedDoesNotDispatch')
        if ($parsed.status -cne 'passed' -or !$parsed.normal_exit -or ($parsed.assertions -join ',') -cne ($expected -join ',') -or
            $focused.status -cne 'passed' -or $focused.scope -cne 'notification-owner-only' -or $focused.remaining_backup_workflow -cne 'not-run' -or
            ($focused.groups -join ',') -cne ($expected -join ',') -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or
            $supervisor.timeout_seconds -ne 180 -or $supervisor.request_timeout_seconds -ne 5) {
            throw 'NotificationOwner requires exactly five lifecycle cases, focused scope, normal native exit and unchanged Backup deadlines.'
        }
        foreach ($artifact in $focused.artifacts) {
            if (!(Test-Path -LiteralPath (Join-Path $RunDirectory $artifact) -PathType Leaf)) { throw "Missing notification lifecycle evidence: $artifact" }
        }
    }
    if ($VideoRenderer -and !$timedOut -and $exitCode -eq 0) {
        $parsed = Get-Content (Join-Path $RunDirectory 'result.json') -Raw | ConvertFrom-Json
        $expected = @('VideoRendererUnknownStartupAndUnrelatedApplyPreserveValue', 'VideoRendererExplicitSelectionRepairsUnknownOnRestart', 'VideoRendererStartupChoiceRemainsFrozenBeforeFirstVideo', 'VideoRendererOpenGLRendersSubtitlePixels', 'VideoRendererPendingCancelPreservesComplexOwnerAndDisk', 'VideoRendererApplyPersistsOnlyRendererWithoutReplacingSurface', 'VideoRendererLibplaceboRestartRendersSubtitlePixels', 'VideoRendererRestoreReflowsWithoutReplacingRenderer', 'VideoRendererRestoreNoPreservesDraftAndYesPersistsDefault', 'VideoRendererRestoredOpenGLRestartRendersSubtitlePixels', 'VideoRendererCrossPageInvalidHeightBlocksWholeApply', 'VideoRendererCrossPageDraftSurvivesNavigationWithoutPersisting', 'VideoRendererCrossPageApplyPersistsExactlyThreeOptions', 'VideoRendererCrossPageCancelKeepsAppliedBaseline', 'VideoRendererCrossPageReopenLoadsCleanBaseline', 'VideoRendererCrossPageRestartLoadsCombinedOptionsAndPixels')
        if ($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.case_count -ne $expected.Count -or $parsed.expected_case_count -ne $expected.Count -or ($parsed.case_ids -join ',') -cne ($expected -join ',') -or ($parsed.assertions -join ',') -cne ($expected -join ',') -or $parsed.processes.Count -ne 4 -or @($parsed.processes | Where-Object { !$_.normal_exit -or $_.previous_pid -eq $_.next_pid }).Count -ne 0 -or $parsed.screenshots.Count -ne 5 -or ($parsed.screenshots.backend -join ',') -cne 'opengl,libplacebo,libplacebo,opengl,libplacebo') { throw 'Renderer workflow requires every exact planned case, four normal restart boundaries and all five native pixel captures.' }
        foreach ($capture in $parsed.screenshots) {
            foreach ($file in @($capture.image, $capture.raw, $capture.subtitles, $capture.state)) {
                if (!(Test-Path -LiteralPath (Join-Path $RunDirectory $file) -PathType Leaf)) { throw 'Renderer workflow omitted a native screenshot, actual frame pixels or their observation.' }
            }
        }
    }
    if ($SubtitleProvider -and !$timedOut -and $exitCode -eq 0) {
        $parsed = [IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor = [IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        $expected = @('SubtitleProviderChoicesAndLibassPixels', 'SubtitleProviderPendingCancelPreservesOwnerAndDisk', 'SubtitleProviderApplyCsriReplacesRendererAndDrawsPixels', 'SubtitleProviderCsriSeekClearsExpiredGlyphs', 'SubtitleProviderReturnLibassDrawsSamePixels', 'SubtitleProviderSavedCsriRestartsAndDrawsPixels', 'SubtitleProviderRestoreNoPreservesPendingChoice', 'SubtitleProviderRestoreYesLoadsDefaultAndDrawsPixels')
        $providers = @('libass', $parsed.csri_provider, $parsed.csri_provider, 'libass', $parsed.csri_provider, $parsed.default_provider_actual)
        $expectedProcesses = 1; $expectedCaptures = 6; $expectedFrames = '45,45,0,45,45,45'
        if ($SubtitleProviderFallback) {
            $expected = @('SubtitleProviderFallbackRetainsUnknownChoiceAndDrawsLibass', 'SubtitleProviderFallbackUnrelatedApplyPreservesUnknownChoice', 'SubtitleProviderFallbackExplicitLibassRepairsSavedChoiceAndDraws')
            $providers = @('libass', 'libass'); $expectedProcesses = 0; $expectedCaptures = 2; $expectedFrames = '45,45'
            if ($parsed.unavailable_provider -cne 'CSRI/vsfilter_textsub' -or $parsed.observed_csri_count -ne 0) { throw 'Fallback acceptance requires the known unavailable preference and an actually empty CSRI runtime inventory.' }
        }
        if ($parsed.status -cne 'passed' -or $parsed.normal_exit -isnot [bool] -or !$parsed.normal_exit -or
            $parsed.case_count -ne $expected.Count -or $parsed.expected_case_count -ne $expected.Count -or
            ($parsed.case_ids -join ',') -cne ($expected -join ',') -or ($parsed.assertions -join ',') -cne ($expected -join ',') -or
            (!$SubtitleProviderFallback -and $parsed.csri_provider -cnotmatch '^CSRI/.+') -or $parsed.processes.Count -ne $expectedProcesses -or
            @($parsed.processes | Where-Object { !$_.normal_exit -or $_.previous_pid -eq $_.next_pid }).Count -ne 0 -or
            $parsed.screenshots.Count -ne $expectedCaptures -or ($parsed.screenshots.provider -join ',') -cne ($providers -join ',') -or
            ($parsed.screenshots.frame -join ',') -cne $expectedFrames -or
            $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 200 -or $supervisor.request_timeout_seconds -ne 5) { throw 'Subtitle provider acceptance requires every exact planned case, normal process lifecycle, actual provider/frame captures and unchanged 200/5-second deadlines.' }
        foreach ($capture in $parsed.screenshots) {
            foreach ($file in @($capture.image, $capture.raw, $capture.subtitles, $capture.state)) {
                if (!(Test-Path -LiteralPath (Join-Path $RunDirectory $file) -PathType Leaf)) { throw 'Subtitle provider workflow omitted native screenshot, actual frame pixels or matching state evidence.' }
            }
        }
    }
    if ($AudioBackend -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $expected=$(if($parsed.skia_available){12}else{2})
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.case_count -ne $expected -or $parsed.expected_case_count -ne $expected -or $parsed.case_ids.Count -ne $expected -or $parsed.assertions.Count -ne $expected -or @($parsed.case_ids | Sort-Object -Unique).Count -ne $expected -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^AudioBackend[A-Za-z0-9]+$'}).Count) {throw 'Audio backend supervisor requires every unique report-safe case and actual normal fixture exit.'}
    }
    if ($BackendLocale -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        foreach($field in @('status','normal_exit','case_count','expected_case_count','case_ids','assertions','document_baseline','initial_locale','restored_locale','screenshots','requested_language','effective_language','uia_operations')) {
            if(@($parsed.PSObject.Properties.Name) -cnotcontains $field) {throw "Backend locale result is missing its required field: $field"}
        }
        foreach($field in @('worker_exit_code','timed_out','timeout_seconds','request_timeout_seconds')) {
            if(@($supervisor.PSObject.Properties.Name) -cnotcontains $field) {throw "Backend locale supervisor is missing its required field: $field"}
        }
        $expected=@('BackendLocaleStartupNative','BackendLocaleSdkEnglishIsolatedNative','BackendLocaleSdkChineseIsolatedNative','BackendLocaleSdkFallbackIsolatedNative','BackendLocaleSdkRestoredNative','BackendLocaleApplyNative','BackendLocaleCancelNative','BackendLocaleReopenNative')
        if($parsed.status -cne 'passed' -or $parsed.normal_exit -isnot [bool] -or !$parsed.normal_exit -or $parsed.case_count -ne 8 -or $parsed.expected_case_count -ne 8 -or ($parsed.case_ids -join ',') -cne ($expected -join ',') -or ($parsed.assertions -join ',') -cne ($expected -join ',') -or @($parsed.case_ids | Sort-Object -Unique).Count -ne 8 -or $parsed.document_baseline -cne 'unloaded' -or $parsed.initial_locale -isnot [string] -or $parsed.initial_locale.Length -eq 0 -or $parsed.restored_locale -isnot [string] -or $parsed.initial_locale -cne $parsed.restored_locale -or $parsed.requested_language -cne $UiLanguage -or $parsed.effective_language -cne $(if($UiLanguage -ceq 'zh_CN'){'zh_CN'}else{'en_US'}) -or $parsed.uia_operations -ne 11 -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -isnot [bool] -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 120 -or $supervisor.request_timeout_seconds -ne 5) {throw 'Backend locale supervisor requires eight exact report-safe cases, eleven real UIA operations, immutable startup language and restored SDK locale, normal fixture exit and unchanged 110/120/5-second budgets.'}
        $captures=@('BackendLocaleStartupNative:preferences','BackendLocaleStartupNative:tooltip-popup')
        if((@($parsed.screenshots | ForEach-Object {$_.case+':'+$_.kind}) -join ',') -cne ($captures -join ',') -or @($parsed.screenshots | Where-Object {$_.source -cne 'direct2d-final-composition' -or $_.width -le 0 -or $_.height -le 0 -or $_.native_triggers -le 0 -or $_.native_key_ups -le 0}).Count) {throw 'Backend locale supervisor requires exact startup-language Preferences and real tooltip-popup native final compositions.'}
        foreach($capture in $parsed.screenshots) {
            foreach($field in @('case','kind','image','state','width','height','source','window_title','native_triggers','native_key_ups')) {
                if(@($capture.PSObject.Properties.Name) -cnotcontains $field) {throw "Backend locale capture is missing its required field: $field"}
            }
            if(!(Test-Path -LiteralPath (Join-Path $RunDirectory $capture.image) -PathType Leaf) -or !(Test-Path -LiteralPath (Join-Path $RunDirectory $capture.state) -PathType Leaf) -or [IO.FileInfo]::new((Join-Path $RunDirectory $capture.image)).Length -ne (54+[int64]$capture.width*$capture.height*4)) {throw 'Backend locale supervisor requires complete fresh native BMP and state evidence.'}
        }
    }
    if ($GridColor -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.case_count -ne 18 -or $parsed.expected_case_count -ne 18 -or $parsed.case_ids.Count -ne 18 -or $parsed.assertions.Count -ne 18 -or @($parsed.case_ids | Sort-Object -Unique).Count -ne 18 -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^GridColor[A-Za-z0-9]+$'}).Count -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 120 -or $supervisor.request_timeout_seconds -ne 5) { throw 'GridColor supervisor requires all 18 unique report-safe cases, normal fixture exit and unchanged 120-second process/5-second request deadlines.' }
    }
    if ($CharacterCounter -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        $expectedCaptures=@('CharacterCounterNativeCorpusIntegerAndThresholdBoundaries','CharacterCounterLimitEqualIsClear','CharacterCounterLimitExceededHasNativeWarning','CharacterCounterLimitZeroDisablesAndClearsWarning','CharacterCounterLimitIncreaseRecoversWithoutBodyReload','CharacterCounterDecimalRefreshesExistingNativeRows','CharacterCounterWarningEqualityAndFractionalGradient','CharacterCounterErrorEqualityUsesFullNativeError','CharacterCounterReversedThresholdsRemainAllowed','CharacterCounterWhitespaceFlagRefreshesBothConsumers','CharacterCounterPunctuationFlagRefreshesBothConsumers','CharacterCounterBothFlagsCountRenderedUnicodeNotOverrides','CharacterCounterNewScrolledRowsUseCurrentOptions','CharacterCounterOKCommitsWithoutDraftLoss','CharacterCounterRestoreThenCancelKeepsLiveDefaults','CharacterCounterRestartLoadsPersistedOptionsAndNativeConsumers')
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.native_fixture_launches -ne 2 -or $parsed.normal_exits -ne 2 -or $parsed.case_count -ne 24 -or $parsed.expected_case_count -ne 24 -or $parsed.case_ids.Count -ne 24 -or $parsed.assertions.Count -ne 24 -or @($parsed.case_ids | Sort-Object -Unique).Count -ne 24 -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^CharacterCounter[A-Za-z0-9]+$'}).Count -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 120 -or $supervisor.request_timeout_seconds -ne 5) {throw 'Character Counter supervisor requires every unique planned case, two normal fixture exits, native final paint evidence and unchanged 120/5-second deadlines.'}
        if(($parsed.screenshots.case -join ',') -cne ($expectedCaptures -join ',') -or @($parsed.screenshots | Where-Object {$_.source -cne 'direct2d-final-composition' -or $_.width -le 0 -or $_.height -le 0 -or $_.image -cne ($_.case+'.bmp') -or $_.state -cne (Preferences-EvidenceFile $_.case)}).Count) {throw 'Character Counter supervisor requires the exact named native capture matrix and actual final-renderer metadata.'}
        foreach($capture in $parsed.screenshots) {
            if(!(Test-Path -LiteralPath (Join-Path $RunDirectory $capture.image) -PathType Leaf) -or !(Test-Path -LiteralPath (Join-Path $RunDirectory $capture.state) -PathType Leaf) -or [IO.FileInfo]::new((Join-Path $RunDirectory $capture.image)).Length -ne (54+[int64]$capture.width*$capture.height*4)) {throw 'Character Counter supervisor requires complete stable native BMP and state artifacts for every capture case.'}
        }
    }
    if ($EditorHeight -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.case_count -ne 15 -or $parsed.expected_case_count -ne 15 -or $parsed.case_ids.Count -ne 15 -or $parsed.assertions.Count -ne 15 -or @($parsed.case_ids | Sort-Object -Unique).Count -ne 15 -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^EditorHeight[A-Za-z0-9]+$'}).Count -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 120 -or $supervisor.request_timeout_seconds -ne 5) {throw 'Editor height supervisor requires all 15 unique cases, normal exit and unchanged scenario/request deadlines.'}
    }
    if ($CoordinateFont -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        $expected=@('CoordinateFontNativeControlAndComplexOwner','CoordinateFontRejectInvalidPartitions','CoordinateFontInclusiveBoundsAndStepClamp','CoordinateFontCancelPreservesBytesAndOwner','CoordinateFontApplyExactlyOneKey','CoordinateFontReopenLoadsAppliedInteger','CoordinateFontOKPersistsAndCloses','CoordinateFontRestoreNoPreservesDraftAndBytes','CoordinateFontRestoreYesPersistsDefault','CoordinateFontReopenRestoredDefaultAndOwner')
        if($parsed.status -cne 'passed' -or $parsed.normal_exit -isnot [bool] -or !$parsed.normal_exit -or $parsed.case_count -ne 10 -or $parsed.expected_case_count -ne 10 -or ($parsed.case_ids -join ',') -cne ($expected -join ',') -or ($parsed.assertions -join ',') -cne ($expected -join ',') -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 120 -or $supervisor.request_timeout_seconds -ne 5) {throw 'Coordinate font requires every exact planned case, normal fixture exit, and unchanged 120-second supervisor/5-second request limits.'}
        foreach($id in $expected) {
            $evidence=[IO.File]::ReadAllText((Join-Path $RunDirectory (Preferences-EvidenceFile $id))) | ConvertFrom-Json
            if($null -eq $evidence.options.visual_coordinate_font_size) {throw 'Coordinate font evidence omitted the actual option.'}
        }
        foreach($partition in @('BelowMinimum','AboveMaximum','Fractional','NonNumeric')) {
            $null=[IO.File]::ReadAllText((Join-Path $RunDirectory ('coordinate-font-'+$partition+'.json'))) | ConvertFrom-Json
        }
        if($parsed.screenshots.Count -ne 1 -or !(Test-Path -LiteralPath (Join-Path $RunDirectory $parsed.screenshots[0].image) -PathType Leaf)) {throw 'Coordinate font requires its native Preferences screenshot.'}
    }
    if ($VisualNudge -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        $expected=@('VisualNudgeNativeControlsAndComplexOwner')
        foreach($name in @('Rotate','RotateLarge','Scale','ScaleLarge','Origin','OriginLarge','Shear','ShearLarge')) {
            $expected+=('VisualNudgeReject'+$name+'InvalidPartitions'),('VisualNudge'+$name+'InclusiveBoundsAndStep')
        }
        $expected+='VisualNudgeCancelPreservesBytesAndOwner','VisualNudgeShearApplyExactlyTwoKeys','VisualNudgeApplyExactlyEightKeys','VisualNudgeReopenLoadsAppliedDecimals','VisualNudgeOKPersistsAndCloses','VisualNudgeRestoreNoPreservesDraftAndBytes','VisualNudgeRestoreYesPersistsDefaults','VisualNudgeReopenRestoredDefaultsAndOwner'
        if($parsed.status -cne 'passed' -or $parsed.normal_exit -isnot [bool] -or !$parsed.normal_exit -or $parsed.case_count -ne 25 -or $parsed.expected_case_count -ne 25 -or ($parsed.case_ids -join ',') -cne ($expected -join ',') -or ($parsed.assertions -join ',') -cne ($expected -join ',') -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 120 -or $supervisor.request_timeout_seconds -ne 5) {throw 'Visual Nudge requires every exact planned case, normal fixture exit, and unchanged 120-second supervisor/5-second request limits.'}
        foreach($id in $expected) {
            $evidence=[IO.File]::ReadAllText((Join-Path $RunDirectory (Preferences-EvidenceFile $id))) | ConvertFrom-Json
            if($null -eq $evidence.options.visual_nudge_steps -or $evidence.options.visual_nudge_steps.Count -ne 8) {throw 'Visual Nudge case evidence omitted the eight actual options.'}
        }
        foreach($name in @('Rotate','RotateLarge','Scale','ScaleLarge','Origin','OriginLarge','Shear','ShearLarge')) {
            foreach($partition in @('Zero','AboveMaximum','ExcessPrecision','NonNumeric')) {
                $null=[IO.File]::ReadAllText((Join-Path $RunDirectory ('visual-nudge-'+$name+'-'+$partition+'.json'))) | ConvertFrom-Json
            }
        }
        if($parsed.screenshots.Count -ne 1 -or !(Test-Path -LiteralPath (Join-Path $RunDirectory $parsed.screenshots[0].image) -PathType Leaf)) {throw 'Visual Nudge requires its native Preferences screenshot.'}
    }
    if ($VisualAppearance -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        $expected=@('VisualAppearanceNativeControlsAndComplexOwner','VisualAppearancePickerCancelPreservesPendingAndBytes','VisualAppearanceRejectAlphaInvalidPartitions','VisualAppearanceAlphaInclusiveBoundsAndStep','VisualAppearancePreferencesCancelPreservesAllEightValues','VisualAppearanceApplyExactlyEightKeys','VisualAppearanceReopenLoadsAppliedPalette','VisualAppearanceOkPersistsOnlyAlphaAndCloses','VisualAppearanceRestoreNoPreservesDraftAndBytes','VisualAppearanceRestoreDefaultsAndOwner','VisualAppearanceReopenRestoredPaletteAndOwner')
        if($parsed.status -cne 'passed' -or $parsed.normal_exit -isnot [bool] -or !$parsed.normal_exit -or $parsed.case_count -ne 11 -or $parsed.expected_case_count -ne 11 -or ($parsed.case_ids -join ',') -cne ($expected -join ',') -or ($parsed.assertions -join ',') -cne ($expected -join ',') -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 120 -or $supervisor.request_timeout_seconds -ne 5) {throw 'Visual appearance requires every exact planned case, normal fixture exit, and unchanged 120-second supervisor and 5-second request limits.'}
        foreach($id in $expected) {
            $evidence=[IO.File]::ReadAllText((Join-Path $RunDirectory (Preferences-EvidenceFile $id))) | ConvertFrom-Json
            if($null -eq $evidence.options.visual_appearance -or $evidence.options.visual_appearance.colors.Count -ne 6 -or $evidence.options.visual_appearance.autohide -isnot [bool]) {throw 'Visual appearance case evidence omitted actual settings.'}
        }
        for($partition=0;$partition -lt 4;$partition++) {$null=[IO.File]::ReadAllText((Join-Path $RunDirectory ('visual-appearance-invalid-'+$partition+'.json'))) | ConvertFrom-Json}
        if($parsed.screenshots.Count -ne 1 -or !(Test-Path -LiteralPath (Join-Path $RunDirectory $parsed.screenshots[0].image) -PathType Leaf)) {throw 'Visual appearance requires its native screenshot.'}
    }
    if ($PerspectivePreferences -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        $expected=@('PerspectiveNativeControlsAndComplexOwner')
        foreach($name in @('Decimals','Tolerance','Step','LargeStep')) {
            $expected+=('PerspectiveReject'+$name+'InvalidPartitions'),('Perspective'+$name+'InclusiveBoundsAndStep')
        }
        $expected+='PerspectiveCancelPreservesBytesAndOwner','PerspectiveBestFitPreservesIgnoredDraft','PerspectiveApplyExactlySevenKeys','PerspectiveReopenLoadsIgnoredValues','PerspectiveDisableBestFitPreservesSavedValues','PerspectiveRestoreNoPreservesDraftAndBytes','PerspectiveRestoreDefaultsAndOwner'
        if($parsed.status -cne 'passed' -or $parsed.normal_exit -isnot [bool] -or !$parsed.normal_exit -or $parsed.case_count -ne 16 -or $parsed.expected_case_count -ne 16 -or ($parsed.case_ids -join ',') -cne ($expected -join ',') -or ($parsed.assertions -join ',') -cne ($expected -join ',') -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 120 -or $supervisor.request_timeout_seconds -ne 5) {throw 'Perspective preferences require every exact planned case, normal fixture exit, and unchanged 120-second supervisor and 5-second request limits.'}
        foreach($id in $expected) {
            $evidence=[IO.File]::ReadAllText((Join-Path $RunDirectory (Preferences-EvidenceFile $id))) | ConvertFrom-Json
            if($null -eq $evidence.options.visual_perspective -or $evidence.options.visual_perspective.nudge_steps.Count -ne 2) {throw 'Perspective case evidence omitted actual options.'}
        }
        foreach($name in @('Decimals','Tolerance','Step','LargeStep')) {
            for($partition=0;$partition -lt 4;$partition++) {
                $null=[IO.File]::ReadAllText((Join-Path $RunDirectory ('perspective-'+$name+'-invalid-'+$partition+'.json'))) | ConvertFrom-Json
            }
        }
        if($parsed.screenshots.Count -ne 1 -or !(Test-Path -LiteralPath (Join-Path $RunDirectory $parsed.screenshots[0].image) -PathType Leaf)) {throw 'Perspective preferences require its native screenshot.'}
    }
    if ($MarginSpin -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.case_count -ne 22 -or $parsed.expected_case_count -ne 22 -or $parsed.case_ids.Count -ne 22 -or $parsed.assertions.Count -ne 22 -or @($parsed.case_ids | Sort-Object -Unique).Count -ne 22 -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^MarginSpin[A-Za-z0-9]+$'}).Count -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 120) {throw 'Margin supervisor requires all 22 report-safe cases, normal fixture exit and unchanged bounded timeout.'}
    }
    if ($TranslationPreferences -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.case_count -ne 15 -or $parsed.expected_case_count -ne 15 -or $parsed.case_ids.Count -ne 15 -or $parsed.assertions.Count -ne 15 -or @($parsed.case_ids | Sort-Object -Unique).Count -ne 15 -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^TranslationPreferences[A-Za-z0-9]+$'}).Count -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 120) {throw 'Translation Preferences supervisor requires all 15 report-safe cases, normal fixture exit and unchanged bounded timeout.'}
    }
    if ($VideoSliderKeyframes -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.case_count -ne 17 -or $parsed.expected_case_count -ne 17 -or $parsed.case_ids.Count -ne 17 -or $parsed.assertions.Count -ne 17 -or @($parsed.case_ids | Sort-Object -Unique).Count -ne 17 -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^VideoSlider[A-Za-z0-9]+$'}).Count -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 120 -or $supervisor.request_timeout_seconds -ne 5) {throw 'Video slider supervisor requires all 17 unique report-safe cases, native final paint evidence, normal fixture exit and unchanged bounded timeouts.'}
    }
    if ($FastJump -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.case_count -ne 23 -or $parsed.expected_case_count -ne 23 -or $parsed.case_ids.Count -ne 23 -or $parsed.assertions.Count -ne 23 -or @($parsed.case_ids | Sort-Object -Unique).Count -ne 23 -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^FastJump[A-Za-z0-9]+$'}).Count -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 120) {throw 'Fast-jump supervisor requires all 23 report-safe cases, normal fixture exit and unchanged bounded timeout.'}
    }
    if ($ScriptResolution -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.expected_case_count -ne 32 -or $parsed.case_count -ne 32 -or $parsed.case_ids.Count -ne 32 -or $parsed.assertions.Count -ne $parsed.expected_case_count -or @($parsed.case_ids | Sort-Object -Unique).Count -ne $parsed.expected_case_count -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^ScriptResolution[A-Za-z0-9]+$'}).Count -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 120 -or $supervisor.request_timeout_seconds -ne 5) {throw 'Script Resolution supervisor requires all unique planned cases, normal fixture exit and unchanged bounded timeouts.'}
    }
    if ($AudioSeconds -and !$timedOut -and $exitCode -eq 0) {
        $parsed=Get-Content (Join-Path $RunDirectory 'result.json') -Raw | ConvertFrom-Json
        $supervisor=Get-Content (Join-Path $RunDirectory 'supervisor.json') -Raw | ConvertFrom-Json
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.case_count -ne 14 -or $parsed.expected_case_count -ne 14 -or $parsed.case_ids.Count -ne 14 -or $parsed.assertions.Count -ne 14 -or @($parsed.case_ids | Sort-Object -Unique).Count -ne 14 -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^AudioSeconds[A-Za-z0-9]+$'}).Count -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 200 -or $supervisor.request_timeout_seconds -ne 5) { throw 'AudioSeconds supervisor requires fourteen exact unique report-safe cases, real successful fixture shutdown and unchanged 200/5 second deadlines.' }
    }
    if ($AudioOverlayFont -and !$timedOut -and $exitCode -eq 0) {
        $parsed=Get-Content (Join-Path $RunDirectory 'result.json') -Raw | ConvertFrom-Json
        $supervisor=Get-Content (Join-Path $RunDirectory 'supervisor.json') -Raw | ConvertFrom-Json
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.case_count -ne 10 -or $parsed.expected_case_count -ne 10 -or $parsed.case_ids.Count -ne 10 -or $parsed.assertions.Count -ne 10 -or @($parsed.case_ids | Sort-Object -Unique).Count -ne 10 -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^AudioOverlay[A-Za-z0-9]+$'}).Count -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 200 -or $supervisor.request_timeout_seconds -ne 5) { throw 'AudioOverlay supervisor requires ten exact unique report-safe cases, real successful fixture shutdown and unchanged 200/5 second deadlines.' }
    }
    if ($AudioParameters -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.case_count -ne 66 -or $parsed.expected_case_count -ne 66 -or $parsed.case_ids.Count -ne 66 -or $parsed.assertions.Count -ne 66 -or @($parsed.case_ids | Sort-Object -Unique).Count -ne 66 -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^AudioParameters[A-Za-z0-9]+$'}).Count -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 200) { throw 'AudioParameters supervisor requires exact parsed planned counts, safe IDs, normal fixture exit and bounded zero worker exit.' }
    }
    if ($Toolbar -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        $supervisor=[IO.File]::ReadAllText((Join-Path $RunDirectory 'supervisor.json')) | ConvertFrom-Json
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.consumer_focus_supplement_passed -isnot [bool] -or !$parsed.consumer_focus_supplement_passed -or $parsed.case_count -ne 26 -or $parsed.expected_case_count -ne 26 -or $parsed.case_ids.Count -ne 26 -or $parsed.assertions.Count -ne 26 -or @($parsed.case_ids | Sort-Object -Unique).Count -ne 26 -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^Toolbar[A-Za-z0-9]+$'}).Count -or $supervisor.worker_exit_code -ne 0 -or $supervisor.timed_out -or $supervisor.timeout_seconds -ne 200 -or $supervisor.request_timeout_seconds -ne 5) {throw 'Toolbar supervisor requires all 26 unique report-safe cases, the consumer-only focus supplement, normal fixture exit and bounded 200-second process/5-second request deadlines.'}
    }
    if ($VideoToolbar -and !$timedOut -and $exitCode -eq 0) {
        $parsed=[IO.File]::ReadAllText((Join-Path $RunDirectory 'result.json')) | ConvertFrom-Json
        if($parsed.status -cne 'passed' -or !$parsed.normal_exit -or $parsed.case_count -ne 44 -or $parsed.expected_case_count -ne 44 -or $parsed.case_ids.Count -ne 44 -or $parsed.assertions.Count -ne 44 -or @($parsed.case_ids | Sort-Object -Unique).Count -ne 44 -or @($parsed.case_ids | Where-Object {$_ -cnotmatch '^VideoToolbar[A-Za-z0-9]+$'}).Count) {throw 'Video toolbar supervisor requires all 44 unique evidence-backed cases and normal fixture exit.'}
    }
    Write-Output ('Automation artifacts: ' + [IO.Path]::GetRelativePath($repo, $RunDirectory))
    if ($timedOut -or $exitCode -ne 0) { throw 'Automation trial failed; inspect fixture-result.txt, result.json and stderr.log.' }
    return
}
if ($VideoToolbar) { $Toolbar = $true }
$outputPath = [IO.Path]::GetFullPath($RunDirectory, $repo)
if (!$outputPath.StartsWith($artifactsPath.TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar,
        [StringComparison]::OrdinalIgnoreCase)) { throw 'Worker outputs must stay inside the requested artifacts directory.' }
$defaultBuildDirectory=[IO.DirectoryInfo]::new([IO.Path]::GetDirectoryName($executablePath))
$defaultPlatformPath=$null
for($level=0;$level -lt 8 -and $defaultBuildDirectory;$level++) {
    $candidate=Join-Path $defaultBuildDirectory.FullName 'src/libresrc/default_config_platform.json'
    if((Test-Path -LiteralPath (Join-Path $defaultBuildDirectory.FullName 'CMakeCache.txt')) -and (Test-Path -LiteralPath $candidate)) {$defaultPlatformPath=$candidate;break}
    $defaultBuildDirectory=$defaultBuildDirectory.Parent
}
if(!$defaultPlatformPath) {throw 'The fixture executable requires its CMake generated platform-default source for an independent Restore oracle.'}
$defaultPlatform=[IO.File]::ReadAllText($defaultPlatformPath) | ConvertFrom-Json -AsHashtable
if(!$defaultPlatform.ContainsKey('Audio') -or !$defaultPlatform.Audio.ContainsKey('Player') -or $defaultPlatform.Audio.Player -isnot [string]) {throw 'Generated platform defaults must contain the configured audio player string.'}
$script:defaultAudioPlayer=[string]$defaultPlatform.Audio.Player
[ordered]@{source=[IO.Path]::GetRelativePath($repo,$defaultPlatformPath);template=$(if($IsWindows) {'src/libresrc/default_config_win.json.in'} else {'src/libresrc/default_config_platform.json.in'});cmake_variable='DEFAULT_PLAYER_AUDIO';audio_player=$script:defaultAudioPlayer} | ConvertTo-Json | Set-Content (Join-Path $outputPath 'restore-platform-default-oracle.json') -Encoding utf8NoBOM
$source = Get-Content -LiteralPath 'tools/gui-resize-probe.ps1' -Raw
$definitions = [regex]::Matches($source, "(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
if ($definitions.Count -ne 1) { throw 'Existing private-desktop helper could not be located unambiguously.' }
$desktopCode = $definitions[0].Groups['code'].Value
$preferencesDesktop = @'
    public WindowInfo OwnedFixtureWindow() {
        uint processId;
        if (MainWindow == IntPtr.Zero || GetWindowThreadProcessId(MainWindow, out processId) == 0 || processId != Process.Id)
            throw new InvalidOperationException("Owned fixture HWND/PID changed");
        var text = new char[256];
        int length = GetWindowTextW(MainWindow, text, text.Length);
        if (length == 0) throw new InvalidOperationException("Owned fixture title is missing");
        return new WindowInfo { Handle = MainWindow.ToInt64(), Text = new string(text, 0, length) };
    }
    public string OwnedFixtureDesktopName { get { return DesktopName(desktop.DangerousGetHandle(), "Owned fixture desktop"); } }
    uint preferencesThread;
    string preferencesDesktopName;
    public string PreferencesDesktopName { get { ValidatePreferencesMembership(); return preferencesDesktopName; } }
    [DllImport("user32.dll", ExactSpelling = true, CharSet = CharSet.Unicode, SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    static extern bool GetUserObjectInformationW(IntPtr handle, int index, [Out] char[] value, uint length, out uint needed);
    static string DesktopName(IntPtr handle, string phase) {
        if (handle == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error(), phase + ": desktop handle is null");
        uint needed;
        bool queried = GetUserObjectInformationW(handle, 2, null, 0, out needed);
        int error = Marshal.GetLastWin32Error();
        if ((!queried && error != 122) || needed == 0 || needed % 2 != 0)
            throw new Win32Exception(error, phase + ": sizing desktop identity failed; handle=" + handle.ToInt64() + "; needed=" + needed + "; error=" + error);
        var value = new char[checked((int)(needed / 2))];
        if (!GetUserObjectInformationW(handle, 2, value, checked((uint)value.Length * 2), out needed)) {
            error = Marshal.GetLastWin32Error();
            throw new Win32Exception(error, phase + ": reading desktop identity failed; handle=" + handle.ToInt64() + "; needed=" + needed + "; error=" + error);
        }
        int end = Array.IndexOf(value, '\0');
        if (end <= 0) throw new InvalidOperationException(phase + ": desktop identity is empty or unterminated");
        return new string(value, 0, end);
    }
    public string ExpectedPreferencesTitle { get; set; } = "Preferences";
    public void SelectPreferences() {
        IntPtr found = IntPtr.Zero;
        uint foundThread = 0;
        int matches = 0;
        string expectedDesktop = DesktopName(desktop.DangerousGetHandle(), "Owned supervisor desktop");
        EnumWindowProc callback = (window, argument) => {
            uint processId;
            uint threadId = GetWindowThreadProcessId(window, out processId);
            var text = new char[256];
            if (processId == Process.Id && IsWindowVisible(window) != 0
                && new string(text, 0, GetWindowTextW(window, text, text.Length)) == ExpectedPreferencesTitle) {
                found = window;
                foundThread = threadId;
                matches++;
            }
            return 1;
        };
        if (EnumDesktopWindows(desktop, callback, IntPtr.Zero) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "Owned preferences enumeration failed");
        GC.KeepAlive(callback);
        if (matches != 1) throw new InvalidOperationException("Owned Preferences window is not unique");
        resizeWindow = found;
        preferencesThread = foundThread;
        preferencesDesktopName = expectedDesktop;
        ValidatePreferencesMembership();
    }
    void ValidatePreferencesMembership() {
        if (preferencesThread == 0 || resizeWindow == IntPtr.Zero)
            throw new InvalidOperationException("Preferences native identity has not been selected");
        if (DesktopName(desktop.DangerousGetHandle(), "Owned desktop revalidation") != preferencesDesktopName)
            throw new InvalidOperationException("Owned Preferences desktop identity changed");
        int matches = 0;
        bool sameIdentity = false;
        EnumWindowProc callback = (window, argument) => {
            uint processId;
            uint threadId = GetWindowThreadProcessId(window, out processId);
            var text = new char[256];
            if (processId == Process.Id && IsWindowVisible(window) != 0
                && new string(text, 0, GetWindowTextW(window, text, text.Length)) == ExpectedPreferencesTitle) {
                matches++;
                if (window == resizeWindow && threadId == preferencesThread) sameIdentity = true;
            }
            return 1;
        };
        if (EnumDesktopWindows(desktop, callback, IntPtr.Zero) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "Revalidating owned Preferences desktop membership failed");
        GC.KeepAlive(callback);
        if (matches != 1 || !sameIdentity)
            throw new InvalidOperationException("Preferences HWND/PID/thread identity or owned desktop membership changed");
    }
'@
$commandsBarDesktop = @'
    [DllImport("user32.dll", ExactSpelling = true)] static extern uint GetDpiForWindow(IntPtr window);
    IntPtr commandsBarOwnerWindow;
    uint commandsBarOwnerThread;
    string commandsBarOwnerDesktopName;
    void ValidateCommandsBarOwner(string expectedTitle) {
        if (commandsBarOwnerWindow == IntPtr.Zero || commandsBarOwnerThread == 0)
            throw new InvalidOperationException("Commands Bar owner identity has not been selected");
        if (DesktopName(desktop.DangerousGetHandle(), "Commands Bar owned desktop revalidation") != commandsBarOwnerDesktopName)
            throw new InvalidOperationException("Commands Bar owned desktop identity changed");
        int matches = 0;
        bool sameIdentity = false;
        EnumWindowProc callback = (window, argument) => {
            uint processId;
            uint threadId = GetWindowThreadProcessId(window, out processId);
            var text = new char[256];
            if (processId == Process.Id && IsWindowVisible(window) != 0 && new string(text, 0, GetWindowTextW(window, text, text.Length)) == expectedTitle) {
                matches++;
                if (window == commandsBarOwnerWindow && threadId == commandsBarOwnerThread) sameIdentity = true;
            }
            return 1;
        };
        if (EnumDesktopWindows(desktop, callback, IntPtr.Zero) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "Revalidating Commands Bar owner desktop membership failed");
        GC.KeepAlive(callback);
        if (matches != 1 || !sameIdentity)
            throw new InvalidOperationException("Commands Bar owner HWND/title/PID/thread identity or owned desktop membership changed");
    }
    public long CloseDiscordOwner(string expectedTitle) {
        IntPtr found = IntPtr.Zero;
        uint foundThread = 0;
        int matches = 0;
        string expectedDesktop = DesktopName(desktop.DangerousGetHandle(), "Discord close owned desktop");
        EnumWindowProc callback = (window, argument) => {
            uint processId;
            uint threadId = GetWindowThreadProcessId(window, out processId);
            var text = new char[256];
            if (processId == Process.Id && IsWindowVisible(window) != 0 && new string(text, 0, GetWindowTextW(window, text, text.Length)) == expectedTitle) {
                found = window; foundThread = threadId; matches++;
            }
            return 1;
        };
        if (EnumDesktopWindows(desktop, callback, IntPtr.Zero) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "Discord close owner enumeration failed");
        GC.KeepAlive(callback);
        if (matches != 1 || foundThread == 0) throw new InvalidOperationException("Discord close owner HWND/PID/title/thread is not unique");

        if (commandsBarOwnerWindow != IntPtr.Zero && (commandsBarOwnerWindow != found || commandsBarOwnerThread != foundThread))
            throw new InvalidOperationException("Discord close owner identity changed");
        commandsBarOwnerWindow = found;
        commandsBarOwnerThread = foundThread;
        commandsBarOwnerDesktopName = expectedDesktop;
        ValidateCommandsBarOwner(expectedTitle);
        if (DesktopName(desktop.DangerousGetHandle(), "Discord close owned desktop final identity") != expectedDesktop)
            throw new InvalidOperationException("Discord close owned desktop identity changed");
        int finalMatches = 0;
        bool sameIdentity = false;
        EnumWindowProc finalCallback = (window, argument) => {
            uint processId;
            uint threadId = GetWindowThreadProcessId(window, out processId);
            var text = new char[256];
            if (processId == Process.Id && IsWindowVisible(window) != 0 && new string(text, 0, GetWindowTextW(window, text, text.Length)) == expectedTitle) {
                finalMatches++;
                if (window == found && threadId == foundThread) sameIdentity = true;
            }
            return 1;
        };
        if (EnumDesktopWindows(desktop, finalCallback, IntPtr.Zero) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "Discord close final owned desktop membership enumeration failed");
        GC.KeepAlive(finalCallback);
        if (finalMatches != 1 || !sameIdentity)
            throw new InvalidOperationException("Discord close final HWND/PID/thread/title membership changed");
        if (PostMessageW(found, 0x0112, new UIntPtr(0xF060u), IntPtr.Zero) == 0)
            throw new Win32Exception(Marshal.GetLastWin32Error(), "Discord owned SC_CLOSE failed");
        return found.ToInt64();
    }
    public long[] CommandsBarOwnerClient(string expectedTitle) {
        ValidateCommandsBarOwner(expectedTitle);
        IntPtr previousDpi = SetThreadDpiAwarenessContext(new IntPtr(-4));
        if (previousDpi == IntPtr.Zero) throw new InvalidOperationException("Could not read physical owner client coordinates");
        try {
            uint dpi = GetDpiForWindow(commandsBarOwnerWindow);
            Rect client;
            if (dpi == 0 || GetClientRect(commandsBarOwnerWindow, out client) == 0)
                throw new InvalidOperationException("Owned client size or DPI is unavailable");
            return new long[] { commandsBarOwnerWindow.ToInt64(), dpi, client.Right - client.Left, client.Bottom - client.Top };
        } finally {
            SetThreadDpiAwarenessContext(previousDpi);
        }
    }
    public void ResizeCommandsBarOwner(int width, int height, string expectedTitle) {
        if (commandsBarOwnerWindow == IntPtr.Zero) {
            IntPtr found = IntPtr.Zero;
            uint foundThread = 0;
            int matches = 0;
            string expectedDesktop = DesktopName(desktop.DangerousGetHandle(), "Commands Bar owner desktop");
            EnumWindowProc callback = (window, argument) => {
                uint processId;
                uint threadId = GetWindowThreadProcessId(window, out processId);
                var text = new char[256];
                if (processId == Process.Id && IsWindowVisible(window) != 0 && new string(text, 0, GetWindowTextW(window, text, text.Length)) == expectedTitle) {
                    found = window; foundThread = threadId; matches++;
                }
                return 1;
            };
            if (EnumDesktopWindows(desktop, callback, IntPtr.Zero) == 0)
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Commands Bar owner enumeration failed");
            GC.KeepAlive(callback);
            if (matches != 1 || foundThread == 0) throw new InvalidOperationException("Commands Bar owner is not unique or its thread is invalid");
            commandsBarOwnerWindow = found;
            commandsBarOwnerThread = foundThread;
            commandsBarOwnerDesktopName = expectedDesktop;
        }
        ValidateCommandsBarOwner(expectedTitle);
        IntPtr previousDpi = SetThreadDpiAwarenessContext(new IntPtr(-4));
        if (previousDpi == IntPtr.Zero) throw new InvalidOperationException("Commands Bar resize could not select physical DPI coordinates");
        try {
            uint dpi = GetDpiForWindow(commandsBarOwnerWindow);
            if (dpi == 0) throw new InvalidOperationException("Commands Bar owner DPI is unavailable");
            Rect outer, client;
            if (GetWindowRect(commandsBarOwnerWindow, out outer) == 0 || GetClientRect(commandsBarOwnerWindow, out client) == 0)
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Commands Bar owner frame measurements failed");
            int clientWidth = checked((int)(((long)width * dpi + 48) / 96));
            int clientHeight = checked((int)(((long)height * dpi + 48) / 96));
            int outerWidth = checked(clientWidth + outer.Right - outer.Left - (client.Right - client.Left));
            int outerHeight = checked(clientHeight + outer.Bottom - outer.Top - (client.Bottom - client.Top));
            if (SetWindowPos(commandsBarOwnerWindow, IntPtr.Zero, 40, 40, outerWidth, outerHeight, 0x4054) == 0)
                throw new Win32Exception(Marshal.GetLastWin32Error(), "Commands Bar owner resize failed");
        } finally {
            SetThreadDpiAwarenessContext(previousDpi);
        }
    }
'@
$desktopCode = $desktopCode.Replace('    public void SelectDetachedVideo() {', $preferencesDesktop + "`n" + $commandsBarDesktop + "`n    public void SelectDetachedVideo() {")
foreach ($method in @('    public WindowInfo[] Windows() {', '    public void Resize(int width, int height) {')) {
    if ([regex]::Matches($desktopCode, [regex]::Escape($method)).Count -ne 1) { throw 'Owned Preferences native membership guard entry point is ambiguous or missing.' }
    $desktopCode = $desktopCode.Replace($method, $method + "`n        ValidatePreferencesMembership();")
}
if ($Backup -or $Autosave -or $AutosaveEveryChange -or $ExternalChanges -or $Srt -or $DefaultStyles -or $Hotkeys -or $CommandsBar -or $Toolbar -or $AudioPlayback -or $AudioOverlayFont -or $AudioSeconds -or $AudioDisplay -or $VideoRenderer -or $SubtitleProvider -or $AudioBackend -or $AudioParameters -or $AudioColors -or $AudioColorsUnlisted -or $AdvancedMedia -or $AdvancedProvider -or $Discord) {
    $captureMethod='    public int Capture(string path) {'
    if ([regex]::Matches($desktopCode,[regex]::Escape($captureMethod)).Count -ne 1) { throw 'Owned native window capture entry point is missing or ambiguous.' }
    $desktopCode=$desktopCode.Replace($captureMethod,"    public int CaptureOwnedWindow(string path, long handle) { return CaptureWindow(path, new IntPtr(handle)); }`n"+$captureMethod)
}
Add-Type -TypeDefinition $desktopCode
if ($Backup -or $Autosave -or $AutosaveEveryChange -or $ExternalChanges -or $Srt -or $DefaultStyles -or $Hotkeys -or $CommandsBar -or $Toolbar -or $AudioPlayback -or $AudioOverlayFont -or $AudioSeconds -or $AudioDisplay -or $VideoRenderer -or $SubtitleProvider -or $AudioBackend -or $AudioParameters -or $AudioColors -or $AudioColorsUnlisted -or $AdvancedMedia -or $AdvancedProvider -or $Discord) {
    $shellSource = Get-Content -LiteralPath 'tests/smoke/run-gacui-attachment-manager-shell-smoke.ps1' -Raw
    $shellDefinitions = [regex]::Matches($shellSource, "(?ms)^Add-Type -TypeDefinition @'\r?\n(?<code>.*?)\r?\n'@")
    $shellCode = @($shellDefinitions | Where-Object { $_.Groups['code'].Value.Contains('public static class AttachmentShellInput') })
    if ($shellCode.Count -ne 1) { throw 'Owned shell input helper is missing or ambiguous.' }
    Add-Type -TypeDefinition $shellCode[0].Groups['code'].Value
    foreach ($name in @('Find-Shell','Wait-ShellClosed','Native-Click')) {
        $functions = [regex]::Matches($shellSource, "(?ms)^function $name\b.*?^}")
        if ($functions.Count -ne 1) { throw 'Owned shell folder function is missing or ambiguous.' }
        $shellFunction=$functions[0].Value.Replace('Find-Shell','Backup-FindShell').Replace('Wait-ShellClosed','Backup-WaitShellClosed').Replace('Native-Click','Backup-NativeClick')
        Invoke-Expression $shellFunction
    }
    [IO.File]::WriteAllText((Join-Path $outputPath 'backup-mode.txt'), 'real backup error notifications')
    if ($Autosave -or $AutosaveEveryChange -or $ExternalChanges -or $Srt -or $DefaultStyles -or $Hotkeys -or $CommandsBar -or $Toolbar -or $AudioPlayback -or $AudioOverlayFont -or $AudioSeconds -or $AudioDisplay -or $VideoRenderer -or $SubtitleProvider -or $AudioBackend -or $AudioParameters -or $AudioColors -or $AudioColorsUnlisted -or $AdvancedMedia -or $AdvancedProvider -or $Discord) { [IO.File]::WriteAllText((Join-Path $outputPath 'autosave-mode.txt'), 'real UiTimer autosave') }
    if ($Srt) { [IO.File]::WriteAllText((Join-Path $outputPath 'srt-mode.txt'), 'real SRT open save workflow') }
    if ($DefaultStyles) { [IO.File]::WriteAllText((Join-Path $outputPath 'default-styles-mode.txt'), 'real catalogs and consumer workflow') }
    if ($Hotkeys) { [IO.File]::WriteAllText((Join-Path $outputPath 'hotkeys-mode.txt'), 'real shortcuts preferences workflow') }
    if ($AudioParameters) { [IO.File]::WriteAllText((Join-Path $outputPath 'audio-parameters-mode.txt'), 'real audio parameters preferences'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-playback-mode.txt'), 'real player observations'); [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'), 'native capture and uncluttered owner') }
    if ($AudioColors -or $AudioColorsUnlisted) { [IO.File]::WriteAllText((Join-Path $outputPath 'audio-colors-mode.txt'), 'real audio color preferences'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-display-mode.txt'), 'real audio display preferences'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-playback-mode.txt'), 'real player observations'); [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'), 'native capture and uncluttered owner') }
    if ($AudioSeconds) { [IO.File]::WriteAllText((Join-Path $outputPath 'audio-seconds-mode.txt'), 'real whole-second body markers'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-overlay-mode.txt'), 'real source and player observers'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-display-mode.txt'), 'real seconds native pixels'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-playback-mode.txt'), 'real player observations'); [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'), 'native final composition capture'); if ($AudioSecondsNative) {[IO.File]::WriteAllText((Join-Path $outputPath 'audio-overlay-native-mode.txt'), 'explicit DirectWrite backend')} }
    if ($AudioOverlayFont) { [IO.File]::WriteAllText((Join-Path $outputPath 'audio-overlay-mode.txt'), 'real overlay observer activation'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-display-mode.txt'), 'real audio overlay fonts'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-playback-mode.txt'), 'real player observations'); [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'), 'native final composition capture'); if ($AudioOverlayNative) {[IO.File]::WriteAllText((Join-Path $outputPath 'audio-overlay-native-mode.txt'), 'explicit DirectWrite backend')} }
    if ($AudioBackend) { [IO.File]::WriteAllText((Join-Path $outputPath 'audio-backend-mode.txt'), 'configured audio display backend restart boundary'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-parameters-mode.txt'), 'real content worker observations'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-display-mode.txt'), 'native waveform and spectrum output'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-playback-mode.txt'), 'real player observations'); [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'), 'native final composition capture') }
    if ($AudioDisplay) { [IO.File]::WriteAllText((Join-Path $outputPath 'audio-display-mode.txt'), 'real audio display preferences'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-playback-mode.txt'), 'real player observations'); [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'), 'native capture and uncluttered owner') }
    if ($AudioPlayback) { [IO.File]::WriteAllText((Join-Path $outputPath 'audio-playback-mode.txt'), 'real audio playback preferences'); [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'), 'native capture and uncluttered owner') }
    if ($AdvancedMedia) { [IO.File]::WriteAllText((Join-Path $outputPath 'advanced-media-mode.txt'), 'real advanced media preferences'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-playback-mode.txt'), 'real player observations'); [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'), 'native capture and uncluttered owner') }
    if ($AdvancedProvider) { [IO.File]::WriteAllText((Join-Path $outputPath 'advanced-provider-mode.txt'), 'real advanced media preferences'); [IO.File]::WriteAllText((Join-Path $outputPath 'audio-playback-mode.txt'), 'real player observations'); [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'), 'native capture and uncluttered owner') }
    if ($CommandsBar) { [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'), 'real command buttons preferences workflow') }
    if ($ExternalChanges) { [IO.File]::WriteAllText((Join-Path $outputPath 'external-changes-mode.txt'), 'real filewatch and native external-change decisions') }
    if ($AutosaveEveryChange) { [IO.File]::WriteAllText((Join-Path $outputPath 'autosave-every-change-mode.txt'), 'real original-file autosave') }
}
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/preferences.ass.in' -Destination (Join-Path $outputPath 'input.ass')
New-Item -ItemType Directory -Path (Join-Path $outputPath 'profile/user') -Force | Out-Null
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/preferences-config.json.in' -Destination (Join-Path $outputPath 'profile/user/config.json')
$initialAudioConfig=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json
$initialAudioConfig | Add-Member -NotePropertyName App -NotePropertyValue ([pscustomobject]@{Language=$UiLanguage}) -Force
[IO.File]::WriteAllText((Join-Path $outputPath 'ui-language.txt'),$UiLanguage)
[IO.File]::WriteAllText((Join-Path $outputPath 'ui-font-scale.txt'),$UiFontScale.ToString([Globalization.CultureInfo]::InvariantCulture))
$initialAudioConfig.Audio | Add-Member -NotePropertyName 'Lock Scroll on Cursor' -NotePropertyValue $true -Force
# Skia-specific scenarios start a configured Skia window when it is available.
if ($AudioDisplay -or $SpectrumCache -or $AudioParameters -or $AudioColors -or $AudioColorsUnlisted -or ($AudioOverlayFont -and !$AudioOverlayNative) -or ($AudioSeconds -and !$AudioSecondsNative)) {
    if (!$initialAudioConfig.Audio.PSObject.Properties['Display']) { $initialAudioConfig.Audio | Add-Member -NotePropertyName Display -NotePropertyValue ([pscustomobject]@{}) }
    $initialAudioConfig.Audio.Display | Add-Member -NotePropertyName Skia -NotePropertyValue ([pscustomobject]@{Enabled=$true}) -Force
}
if ($Scenario -ceq 'preferences') {
    # Exercise Restore with Direct2D active and nondefault Skia-only settings.
    $initialAudioConfig.Audio | Add-Member -NotePropertyName Display -NotePropertyValue ([pscustomobject]@{Skia=[pscustomobject]@{Enabled=$false}})
    $initialAudioConfig.Audio | Add-Member -NotePropertyName Renderer -NotePropertyValue ([pscustomobject]@{Spectrum=[pscustomobject]@{Quality=2;'Memory Max'=257}})
}
$initialAudioConfig | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/preferences-hotkeys.json.in' -Destination (Join-Path $outputPath 'profile/user/hotkey.json')
if ($Autosave) {
    $config=Get-Content -LiteralPath (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    if (!$config.ContainsKey('Path')) { $config.Path=@{} }
    if (!$config.Path.ContainsKey('Automation')) { $config.Path.Automation=@{} }
    $config.Path.Automation.Base='?user/reference-global'
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $globalDirectory=Join-Path $outputPath 'profile/user/reference-global'
    $null=New-Item -ItemType Directory -Path $globalDirectory -Force
    [IO.File]::WriteAllText((Join-Path $globalDirectory 'global.lua'),"script_name = 'Recovery reference oracle'`nscript_description = 'No registered macros'`nscript_author = 'E2E'`nscript_version = '1'`n")
}

if ($DefaultStyles) {
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    $config['Subtitle Format']=@{}
    $names=@('Missing ASS','','Missing SRT','😀 Astral',' BMP')
    $formats=@('ASS','MicroDVD','SRT','TTXT','TXT')
    for($i=0;$i -lt 5;$i++) { $config['Subtitle Format'][$formats[$i]]=@{'Default Style Catalog'=$names[$i]} }
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}
if ($FontCatalog) {
    [IO.File]::WriteAllText((Join-Path $outputPath 'font-catalog-mode.txt'),'real gated Windows source')
    $config = Get-Content -LiteralPath (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    $config.Subtitle.Font.'Prefer Localized Family Names'=$true
    $config.Subtitle.Font.'Auto Expand List On Input'=$false
    $config | ConvertTo-Json -Depth 100 | Set-Content -LiteralPath (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}

if ($TimeInput -or $LinkedMedia) {
    $config = Get-Content -LiteralPath (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    if (!$config.ContainsKey('Video')) { $config.Video=@{} }
    if (!$config.Video.ContainsKey('Dummy')) { $config.Video.Dummy=@{} }
    if (!$config.Video.Dummy.ContainsKey('Last')) { $config.Video.Dummy.Last=@{} }
    $config.Video.Dummy.FPS=25
    $config.Video.Dummy.Last.Width=640; $config.Video.Dummy.Last.Height=360; $config.Video.Dummy.Last.Length=80
    $config | ConvertTo-Json -Depth 100 | Set-Content -LiteralPath (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}

if ($GridFrame -or $GridColor) {
    $gridHotkeyConfig = Get-Content -LiteralPath (Join-Path $outputPath 'profile/user/hotkey.json') -Raw | ConvertFrom-Json -AsHashtable
    $gridHotkeyConfig.Video = @{'video/frame/next'=@('Right'); 'video/frame/prev'=@('Left')}
    $gridHotkeyConfig | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
}


if ($GridFont -or $GridDisplay -or $GridFocus -or $GridFrame -or $GridColor) {
    $config = Get-Content -LiteralPath (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    if (!$config.Subtitle.ContainsKey('Grid')) { $config.Subtitle.Grid = @{} }
    $config.Subtitle.Grid.'Font Face' = $(if ($GridFont) {'Arial'} else {'Tahoma'}); $config.Subtitle.Grid.'Font Size' = $(if ($GridFont) {20} else {8})
    if ($GridFocus) { $config.Subtitle.Grid.'Focus Allow'=$false }
    if ($GridFrame -or $GridColor) { $config.Subtitle.Grid.'Highlight Subtitles in Frame'=$true }
    if ($GridDisplay) { $config.Subtitle.Grid.'Hide Overrides'=1; $config.Subtitle.Grid.'Hide Overrides Char'='old◇' }
    $config | ConvertTo-Json -Depth 100 | Set-Content -LiteralPath (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $header = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/preferences.ass.in' | Where-Object {$_ -notmatch '^(Dialogue|Comment):'})
    $script:gridEvents = @(for ($row=0; $row -lt 160; $row++) { "Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Grid row $row 😀—z!" })
    if ($GridDisplay) {
        $script:gridEvents=@(for ($row=0; $row -lt 160; $row++) {
            $text=switch ($row % 4) {
                0 { "Row $row {\i1}A😀{\b1}B café!" }
                1 { "Row $row plain Ω😀!" }
                2 { "Row $row {\i1}A{tail" }
                3 { "Row $row {\i1}{\b1}終😀" }
            }
            "Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,$text"
        })
    }
    if ($GridFrame -or $GridColor) {
        $script:gridEvents=@(for ($row=0; $row -lt 160; $row++) {
            $kind=$(if ($row % 8 -eq 3) {'Comment'} else {'Dialogue'})
            $times=switch ($row % 8) {
                1 {'0:00:00.80,0:00:01.20'}
                2 {'0:00:00.60,0:00:00.60'}
                4 {'0:00:00.41,0:00:00.79'}
                6 {'0:00:00.00,0:00:00.40'}
                default {'0:00:00.40,0:00:00.80'}
            }
            "${kind}: 0,$times,Default,Actor,0,0,0,,Frame row $row Ω😀"
        })
        $timecodes=@('# timecode format v2') + @(for ($frame=0; $frame -lt 80; $frame++) { $frame*40 + $(if ($frame -ge 10) {40} else {0}) + $(if ($frame -ge 20) {20} else {0}) })
        $timecodes | Set-Content -LiteralPath (Join-Path $outputPath 'grid-frame-vfr.txt') -Encoding utf8NoBOM
    }
    if ($GridColor) { $script:gridEvents[12]='Dialogue: 0,0:00:00.41,0:03:20.41,Default,Actor,0,0,0,,'+('x'*5000) }
    @($header) + $script:gridEvents | Set-Content -LiteralPath (Join-Path $outputPath 'input.ass') -Encoding utf8NoBOM
    $script:gridEvents | Set-Content -LiteralPath (Join-Path $outputPath 'source-events.txt') -Encoding utf8NoBOM
}
[IO.File]::WriteAllText((Join-Path $outputPath 'transport.txt'), "http $Port")
$session = $null
$handler = [Net.Http.HttpClientHandler]::new()
$handler.UseProxy = $false
$client = [Net.Http.HttpClient]::new($handler)
$client.Timeout = [TimeSpan]::FromSeconds(5)
$base = "http://localhost:$Port/Automation/AegisubColourFixture"
$script:requestNumber = 0
$watch = [Diagnostics.Stopwatch]::StartNew()
$result = [ordered]@{ status = 'failed'; transport = $Transport; scenario = $Scenario; assertions = @(); normal_exit = $false }

function Read-SharedText([string] $Path) {
    $stream = [IO.File]::Open($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read,
        [IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete)
    $reader = [IO.StreamReader]::new($stream, [Text.Encoding]::UTF8)
    try { return $reader.ReadToEnd() } finally { $reader.Dispose() }
}
function Check-Process {
    if ($watch.Elapsed.TotalSeconds -ge $(if ($LayoutMatrix -and $UiFontScale -eq 1.5) {300} elseif ($AudioColorsUnlisted) {110} elseif ($Autosave -or $AutosaveEveryChange -or $ExternalChanges -or $Srt -or $DefaultStyles -or $Hotkeys -or $CommandsBar -or $Toolbar -or $AudioPlayback -or $AudioOverlayFont -or $AudioSeconds -or $AudioDisplay -or $VideoRenderer -or $SubtitleProvider -or $AudioBackend -or $AudioParameters -or $AudioColors -or $AudioColorsUnlisted -or $AdvancedMedia -or $AdvancedProvider -or $Discord) {190} elseif ($Backup) {170} else {110})) { throw 'Automation worker exceeded its bounded scenario deadline.' }
    $failure = Join-Path $outputPath 'fixture-result.txt'
    if (Test-Path -LiteralPath $failure) {
        $failureText = Read-SharedText $failure
        if (($failureText -split '\r?\n', 2)[0] -ceq 'STATUS failed') { throw $failureText }
    }
    if ($session.Process.HasExited) {
        [IO.File]::WriteAllText((Join-Path $outputPath 'actual-exit.json'), ([ordered]@{exit_code=$session.WaitForExit(5000); observed_process_id=$session.Process.Id} | ConvertTo-Json))
        $failure = Join-Path $outputPath 'fixture-result.txt'
        if (Test-Path -LiteralPath $failure) { throw (Read-SharedText $failure) }
        throw 'Automation fixture exited before completing the scenario.'
    }
}
function Wait-State([scriptblock] $Predicate, [switch] $UseWorkerDeadline) {
    # Cold startup uses the existing worker deadline enforced by Check-Process.
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process
        $published = Get-ChildItem -LiteralPath $outputPath -Filter 'state-*.json' -File |
            Sort-Object Name -Descending | Select-Object -First 1
        if ($published) {
            $state = (Read-SharedText $published.FullName) | ConvertFrom-Json
            $script:lastObservedState = $state
            $script:skiaAudioAvailable = [bool]$state.spectrum_cache_available
            $script:skiaAudioActive = [bool]$state.skia_audio_active
            $script:advancedBufferAvailable = [bool]$state.options.advanced_media.buffer_available
            $script:advancedFfmsAvailable = [bool]$state.options.advanced_provider.ffms_available
            $script:advancedLsmasAvailable = [bool]$state.options.advanced_provider.lsmas_available
            $script:advancedSceneAvailable = [bool]$state.options.advanced_provider.scene_available
            # Toolbar startup/restart already tests commands_ready in this wait.
            # Also fence initialization that is queued but has not entered Busy.
            # Do not gate later modal Preferences waits on commands_ready.
            if ((!$Toolbar -or $state.command_bar_automation.initialized) -and (& $Predicate $state)) {
                if ($UseWorkerDeadline) { Check-Process }
                return $state
            }
        }
        Start-Sleep -Milliseconds 16
    } while ($UseWorkerDeadline -or $deadline.Elapsed.TotalSeconds -lt 5)
    throw 'Observed fixture state did not reach the required condition within five seconds.'
}
function Write-PreferencesStartupStage([string] $Phase, $Detail = $null) {
    [ordered]@{ phase=$Phase; worker_elapsed_ms=$watch.ElapsedMilliseconds; utc=[DateTime]::UtcNow.ToString('O'); detail=$Detail } |
        ConvertTo-Json -Depth 5 -Compress | Add-Content -LiteralPath (Join-Path $outputPath 'preferences-startup.jsonl') -Encoding utf8NoBOM
}
function Wait-PreferencesStartup {
    $fixtureId = $session.Process.Id
    $startupObservation = @{ last=$null; automation_initialized=$false }
    try {
        $state = Wait-State -UseWorkerDeadline {
            param($s)
            if ($s.fixture_pid -ne $fixtureId) { throw 'Startup state does not belong to the launched Preferences fixture.' }
            if (!$startupObservation.last) {
                $first = Get-Item -LiteralPath (Join-Path $outputPath 'state-000001.json')
                Write-PreferencesStartupStage 'first_state' @{ published_utc=$first.LastWriteTimeUtc.ToString('O') }
            }
            $startupObservation.last = $s
            if (!$startupObservation.automation_initialized -and $s.command_bar_automation.initialized) {
                $startupObservation.automation_initialized = $true
                Write-PreferencesStartupStage 'automation_initialized'
            }
            return !$s.open -and $s.geometry_ready -and $s.owner_enabled -and $s.commands_ready -and $s.command_bar_automation.initialized
        }
        Write-PreferencesStartupStage 'commands_ready'
        return $state
    } catch {
        $startupError = $_.Exception.Message
        try {
            $desktopPath = Join-Path $outputPath 'desktop-isolation.tsv'
            $desktopUtc = if (Test-Path -LiteralPath $desktopPath -PathType Leaf) { (Get-Item -LiteralPath $desktopPath).LastWriteTimeUtc.ToString('O') }
            $last = if ($startupObservation.last) { $startupObservation.last | Select-Object geometry_ready, owner_enabled, commands_ready, open }
            Write-PreferencesStartupStage 'failed' @{ desktop_verified_utc=$desktopUtc; last_state=$last; error=$startupError }
        } catch {
            $result['startup_evidence_error'] = $_.Exception.Message
        }
        throw
    }
}
function Request([string] $Operation, [string] $WindowId = '', [string] $Command = '', [Threading.CancellationToken] $CancellationToken = [Threading.CancellationToken]::None) {
    Check-Process
    $script:requestNumber++
    $number = $script:requestNumber
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    if ($Operation -eq 'Controls') { $response = $client.GetAsync("$base/Controls",$CancellationToken).GetAwaiter().GetResult() }
    else {
        $suffix = $(if ($WindowId) { "/$WindowId" } else { '' })
        $content = [Net.Http.ByteArrayContent]::new([Text.Encoding]::UTF8.GetBytes($Command))
        $content.Headers.TryAddWithoutValidation('Content-Type', 'application/json; charset=utf8') | Out-Null
        try { $response = $client.PostAsync("$base/IO$suffix", $content,$CancellationToken).GetAwaiter().GetResult() }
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
function Window-Id($ExpectedBounds, [string] $WindowTitle) {
    $tree = (Request 'Controls') | ConvertFrom-Json
    if ($tree.WindowManagement -ne 'MultiWindow') { throw 'Expected the actual native multi-window control tree.' }
    $windows = @($tree.MainWindow) + @($tree.SubWindows) + @($tree.Popups)
    $matches = @($windows | Where-Object { $_.title -ceq $WindowTitle } | Where-Object {
        if (!$_.windowId -or !$_.composition) { throw 'Actual tree did not uniquely expose the requested native window.' }
        if (!$ExpectedBounds) { return $true }
        $pending = [Collections.Generic.Stack[object]]::new()
        $pending.Push($_.composition)
        while ($pending.Count) {
            $node = $pending.Pop()
            $b = $node.bounds
            if ($b.x1 -eq $ExpectedBounds.x1 -and $b.y1 -eq $ExpectedBounds.y1 -and
                $b.x2 -eq $ExpectedBounds.x2 -and $b.y2 -eq $ExpectedBounds.y2) { return $true }
            foreach ($child in $node.children) { $pending.Push($child) }
        }
        return $false
    })
    if ($matches.Count -eq 0) { return $null }
    if ($matches.Count -ne 1) { throw 'Actual tree did not uniquely expose the requested native window.' }
    return [string]$matches[0].windowId
}
function Resolve-Target([string] $Name) {
    $resolved = @{}
    $null = Wait-State {
        param($s)
        if (!$s.geometry_ready -or $null -eq $s.targets.$Name) { return $false }
        $target = $s.targets.$Name
        $id = Window-Id $target.bounds $target.window_title
        if (!$id) { return $false }
        $resolved.target = $target
        $resolved.id = $id
        $resolved.state = $s
        return $true
    }
    return $resolved
}
function Click([string] $Name) {

    if (Scroll-Target $Name) { $null = Ensure-Target $Name }
    $resolved = Resolve-Target $Name
    $target = $resolved.target
    $null = Request 'IO' $resolved.id "!LeftClick:$($target.center[0]),$($target.center[1])"
}
function Key([string] $Name, [string[]] $Keys) {
    if (Scroll-Target $Name) { $null = Ensure-Target $Name }
    $resolved = Resolve-Target $Name
    foreach ($key in $Keys) { $null = Request 'IO' $resolved.id "!KeyPress:$key" }
}
function Text([string] $Name, [string] $Value) {
    if (Scroll-Target $Name) { $null = Ensure-Target $Name }
    $resolved = Resolve-Target $Name
    $target = $resolved.target
    $null = Request 'IO' $resolved.id "!LeftClick:$($target.center[0]),$($target.center[1])"
    $null = Request 'IO' $resolved.id '!KeyPress:Ctrl+A'
    if ($Value.Length) { $null = Request 'IO' $resolved.id "!Type:$Value" } else { $null = Request 'IO' $resolved.id '!KeyPress:Backspace' }
}
function Scroll-Target([string] $Name) {
    if ($Name -in @('visualShearStepSpinner','visualShearLargeStepSpinner','visualPerspectiveBestFit')) { return $true }
    if ($Name -like 'previewValue*' -or $Name -in @('discordEnabled','discordApplicationId','discordApplicationName','discordLargeImageKey','chooseAudioCachePath','spectrumCacheMemory','spectrumCacheUp','spectrumCacheDown','localized','contains','expand','compact','findHistory','historyUp','historyDown','fontFace','fontSize','fontUp','fontDown','chooseFont','gridFontFace','gridFontSize','gridFontUp','gridFontDown','chooseGridFont','ignoreWhitespace','ignorePunctuation','backupEnabled','backupPath','chooseBackupPath','autosaveOnEveryChange','reloadExternalChanges') ) { return $true }
    $state=$script:lastObservedState
    if(!$state) { $state=Wait-State {param($s) $true} }
    return @($state.previews | Where-Object {$Name -ceq $_.name -or $Name -ceq ($_.name+'Up') -or $Name -ceq ($_.name+'Down')}).Count -gt 0
}
function Ensure-Target([string] $Name) {
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    $state = Wait-State {param($s) $s.open -and $s.layout_ready -and $null -ne $s.targets.$Name}
    while (!(Contains-Bounds $state.layout.viewport.bounds $state.targets.$Name.bounds)) {
        if ($deadline.Elapsed.TotalSeconds -ge 5) { throw "Native page scrolling did not expose '$Name' within five seconds." }
        $b=$state.targets.$Name.bounds; $v=$state.layout.viewport.bounds
        $direction = $(if ($b.x1 -lt $v.x1) {'Left'} elseif ($b.x2 -gt $v.x2) {'Right'} elseif ($b.y1 -lt $v.y1) {'Up'} else {'Down'})
        $gap = [Math]::Max($v.y1 - $b.y1, $b.y2 - $v.y2)
        $ticks = if ($direction -in 'Up','Down' -and $gap -gt ($v.y2 - $v.y1) / 2) { 6 } else { 3 }
        $beforeX=$state.layout.scroll_x; $beforeY=$state.layout.scroll_y
        $viewport = Resolve-Target 'viewport'
        $null = Request 'IO' $viewport.id "!MouseMove:$($viewport.target.center[0]),$($viewport.target.center[1])"
        $null = Request 'IO' $viewport.id "!MouseWheel${direction}:$ticks"
        $state = Wait-State {param($s) $s.layout_ready -and ($s.layout.scroll_x -ne $beforeX -or $s.layout.scroll_y -ne $beforeY)}
    }
    return $state
}
$script:expectedLeadIn=137
$script:restoredEditorPalette=$false
$script:editorPaletteDefaults=[ordered]@{
    'Colour/Subtitle/Background'=@('#1E1E1E','rgb(30, 30, 30)')
    'Colour/Subtitle/Syntax/Normal'=@('#DCDCDC','rgb(220, 220, 220)')
    'Colour/Subtitle/Syntax/Comment'=@('#6A9955','rgb(106, 153, 85)')
    'Colour/Subtitle/Syntax/Drawing Command'=@('#DCDCAA','rgb(220, 220, 170)')
    'Colour/Subtitle/Syntax/Drawing X'=@('#B5CEA8','rgb(181, 206, 168)')
    'Colour/Subtitle/Syntax/Drawing Y'=@('#9CDCFE','rgb(156, 220, 254)')
    'Colour/Subtitle/Syntax/Brackets'=@('#FFD26F','rgb(255, 210, 111)')
    'Colour/Subtitle/Syntax/Slashes'=@('#D4D4D4','rgb(212, 212, 212)')
    'Colour/Subtitle/Syntax/Tags'=@('#569CD6','rgb(86, 156, 214)')
    'Colour/Subtitle/Syntax/Parameters'=@('#CE9178','rgb(206, 145, 120)')
    'Colour/Subtitle/Syntax/Error'=@('#FF6C6C','rgb(255, 108, 108)')
    'Colour/Subtitle/Syntax/Background/Error'=@('#642323','rgb(100, 35, 35)')
    'Colour/Subtitle/Syntax/Line Break'=@('#C586C0','rgb(197, 134, 192)')
    'Colour/Subtitle/Syntax/Karaoke Template'=@('#4EC9B0','rgb(78, 201, 176)')
    'Colour/Subtitle/Syntax/Karaoke Variable'=@('#DCDCAA','rgb(220, 220, 170)')
}
function Assert-EditorPaletteDefaults($State=$null,$Config=$null) {
    foreach($key in $script:editorPaletteDefaults.Keys) {
        if($null -ne $State) {
            $preview=@($State.previews|Where-Object key -CEQ $key)
            if($preview.Count -ne 1 -or $preview[0].value -cne $script:editorPaletteDefaults[$key][0]){throw ('Restored editor color preview differs from its independent literal: '+$key)}
        }
        if($null -ne $Config) {
            $value=$Config;foreach($part in $key.Split('/')){$value=$value.$part}
            if($value -cne $script:editorPaletteDefaults[$key][1]){throw ('Restored editor color persistence differs from its independent literal: '+$key)}
        }
    }
}
$script:mediaNames=@('audioLockScrollOnCursor','audioLineBoundariesThickness','audioInactiveLinesDisplayMode','audioInactiveComments','audioCursorTime','linkedFilePolicy','defaultStyleNewFiles','defaultStyleMicroDvd','defaultStyleSrt','defaultStyleTtxt','defaultStylePlainText','wheelZoom','snapMarkers','audioFocus','audioWhenVideoStepping','dragTiming','audioPlayBefore','audioPlayAfter','audioPlayBegin','audioPlayEnd','dragSensitivitySpinner','dragDeadZoneSpinner','snapDistanceSpinner','videoPosition','subtitleSync','videoOpenAudio','videoWheelAction','videoCtrlScroll','videoShiftScroll','defaultZoom','screenshotPath','timeEditOverwrite','gridFocusOnClick','gridFrameHighlight','gridOverrideReplacement','autosaveEnabled','autosaveIntervalSpinner','autosavePath','autosaveOnEveryChange','backupEnabled','backupPath','reloadExternalChanges','automationBasePath','automationIncludePath','automationAutoloadPath','automationTraceLevel','automationAutoreloadMode')
function Same-Media($State, [bool[]] $Flags, [int[]] $Values, [string] $Path) {
    if (($State.options.media_flags -join ',') -cne ($Flags -join ',') -or
        ($State.options.media_values -join ',') -cne ($Values -join ',') -or $State.options.screenshot_path -cne $Path) {
        throw 'Complete applied media preference values differ from independent literal oracle.'
    }
}
function Media-Choice([string] $Name, [int] $Index) {
    Click $Name
    $keys = @('Home') + @('Down') * $Index + @('Enter')
    Key $Name $keys
    $null=Wait-State {param($s) @($s.previews | Where-Object name -ceq $Name)[0].value -ceq [string]$Index}
}
function Media-Defaults($State) { Same-Media $State @($false,$true,$false,$true,$true,$true) @(8,5,8,0,2,4,7) '?video' }
function Same-Options($State, [bool[]] $Flags, [string] $Face, [int] $Size, [int] $History) {
    if (($State.options.flags -join ',') -cne ($Flags -join ',') -or $State.options.font_face -cne $Face -or
        $State.options.font_size -ne $Size -or $State.options.find_history -ne $History -or $State.sentinel -ne $script:expectedLeadIn) {
        throw 'Complete nine-option literal oracle or unrelated sentinel differs.'
    }
    $expectedNormal=if($script:restoredEditorPalette){'220,220,220,0'}else{'17,34,51,0'}
    if ($State.unported.bool -ne $true -or $State.unported.int -ne $script:expectedLeadIn -or $State.unported.double -ne 0.375 -or
        $State.unported.string -cne 'preview-cache' -or ($State.unported.color -join ',') -cne $expectedNormal) { throw 'Independent unported sentinels or phase-specific editor color differ.' }
    if($script:restoredEditorPalette -and $State.open){Assert-EditorPaletteDefaults -State $State}
}
function Same-Document($State, $Events) {
    if (($State.events -join "`n") -cne ($Events -join "`n") -or $State.modified -or $State.can_undo -or $State.can_redo -or $State.draft) {
        throw 'Preferences changed complete ASS events, pristine history or draft state.'
    }
}
function Same-Draft($State, $Baseline, $Events) {
    if (($State.events -join "`n") -cne ($Events -join "`n") -or $State.modified -or $State.can_undo -or $State.can_redo -or !$State.draft -or
        ($State.owner_fields | ConvertTo-Json -Compress) -cne ($Baseline.owner_fields | ConvertTo-Json -Compress) -or
        ($State.body_caret -join ',') -cne ($Baseline.body_caret -join ',') -or ($State.selection -join ',') -cne ($Baseline.selection -join ',') -or
        $State.revision -ne $Baseline.revision -or $State.active -ne $Baseline.active -or $State.anchor -ne $Baseline.anchor) {
        throw 'Preferences altered staged timing/metadata, native body caret, document selection, complete ASS events, revision or pristine history.'
    }
}
function Disk-Defaults {
    $raw = Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $config = $raw | ConvertFrom-Json
    if($config.App.'Show Toolbar' -ne $true -or $config.App.'Toolbar Icon Size' -ne 16) {throw 'Immediate reset must persist the independent shown/16-pixel toolbar defaults.'}
    if ($config.App.Auto.'Load Linked Files' -ne 2 -or $config.Video.'Open Audio' -ne $true -or $config.Subtitle.'Time Edit'.'Insert Mode' -ne $true -or $config.Subtitle.Font.'Prefer Localized Family Names' -ne $true -or $config.Subtitle.Font.'Use Contains Matching' -ne $false -or
        $config.Subtitle.Font.'Auto Expand List On Input' -ne $false -or $config.Subtitle.Font.'Compact Vertical Font List' -ne $false -or
        $config.Subtitle.'Edit Box'.'Font Face' -cne '' -or $config.Subtitle.'Edit Box'.'Font Size' -ne 10 -or
        $config.Subtitle.'Character Counter'.'Ignore Whitespace' -ne $true -or $config.Subtitle.'Character Counter'.'Ignore Punctuation' -ne $true -or
        $config.Subtitle.Grid.'Font Face' -cne 'Tahoma' -or $config.Subtitle.Grid.'Font Size' -ne 8 -or $config.Subtitle.Grid.'Hide Overrides Char' -cne '☀' -or $config.Subtitle.Grid.'Focus Allow' -ne $true -or $config.Subtitle.Grid.'Highlight Subtitles in Frame' -ne $true -or $config.Limits.'Find Replace' -ne 16 -or $config.Limits.MRU -ne 16 -or $config.Limits.'Undo Levels' -ne 50 -or $config.App.'Save UI State' -ne $true -or $config.Audio.Lead.IN -ne 100 -or $config.Audio.'Lock Scroll on Cursor' -ne $false -or
        $config.Player.Audio.OSS.Device -cne 'preview-cache' -or $config.Tool.'Timing Post Processor'.'Adjacent Bias' -ne 0.375 -or
        $config.Colour.Subtitle.Syntax.Normal -cne 'rgb(220, 220, 220)') { throw 'Immediate persisted config differs from independent defaults, untouched unported sentinels or the restored editor color.' }
    Assert-EditorPaletteDefaults -Config $config
    if ($config.Audio.'Wheel Default to Zoom' -ne $false -or $config.Audio.Snap.Enable -ne $true -or $config.Audio.Auto.Focus -ne $false -or
        $config.Audio.'Drag Timing' -ne $true -or $config.Audio.Display.Draw.'Video Position' -ne $true -or $config.Video.'Subtitle Sync' -ne $true -or
        $config.Audio.'Start Drag Sensitivity' -ne 8 -or $config.Audio.'Drag Dead Zone' -ne 5 -or $config.Audio.Snap.Distance -ne 8 -or
        $config.Video.'Scroll Action' -ne 0 -or $config.Video.'Ctrl Scroll Action' -ne 2 -or $config.Video.'Shift Scroll Action' -ne 4 -or
        $config.Video.'Default Zoom' -ne 7 -or $config.Path.Screenshot -cne '?video') { throw 'Immediate persisted media defaults differ from all 14 independent literals.' }
    if ($config.Video.Slider.'Show Keyframes' -ne $true) { throw 'Restore must persist the independent true slider keyframes default.' }
    if ($config.Audio.Display.Skia.Enabled -cne $script:skiaAudioAvailable) { throw 'Restore must enable Skia for the next start when the build supports it.' }
    if ($config.Timing.'Default Duration' -ne 3000 -or $config.Audio.Lead.IN -ne 100 -or $config.Audio.Lead.OUT -ne 350 -or $config.Audio.Display.Draw.'Keyframes in Dialogue Mode' -ne $true) { throw 'Restore must persist all four literal timing and keyframe defaults.' }
    if ($script:skiaAudioActive -and ($config.Audio.Display.'Waveform Style' -ne 0 -or $config.Audio.Renderer.Spectrum.Quality -ne 1 -or $config.Audio.Renderer.Spectrum.'Input Format' -ne 0 -or $config.Audio.Renderer.Spectrum.'Computation Mode' -ne 0 -or $config.Audio.Renderer.Spectrum.'Mono Mix Mode' -ne 0 -or $config.Audio.Renderer.Spectrum.FreqCurve -ne 2)) { throw 'Restore must persist all six capability gated renderer defaults.' }
    if($config.Audio.'Plays When Stepping Video' -ne $false -or @($config.Audio.Play.Section.Before,$config.Audio.Play.Section.After,$config.Audio.Play.Section.Begin,$config.Audio.Play.Section.End) -join ',' -cne '500,500,500,500') {throw 'Restore must persist all five literal audio playback defaults.'}
    if ($config.App.Auto.Backup -ne $true -or $config.Path.Auto.Backup -cne '?user/autoback') { throw 'Restore must persist original backup true and ?user/autoback defaults.' }
    if ($config.App.Auto.'Reload External Changes' -ne $true) { throw 'Restore must persist the independent external-change default true.' }
    if ($config.App.Auto.'Save on Every Change' -ne $false) { throw 'Restore must persist the independent every-change default false.' }
    if ($config.App.Auto.Save -ne $true -or $config.App.Auto.'Save Every Seconds' -ne 60 -or $config.Path.Auto.Save -cne '?user/autosave') { throw 'Restore must persist original autosave true, 60 seconds and ?user/autosave defaults.' }
    if ($script:skiaAudioActive -and $config.Audio.Renderer.Spectrum.'Memory Max' -ne 128) { throw 'Supported spectrum cache Restore did not persist independent default 128 MB.' }
    if ($config.Path.Automation.Base -cne '?data/automation/' -or
        $config.Path.Automation.Include -cne '?user/automation/include/|?data/automation/include/' -or
        $config.Path.Automation.Autoload -cne '?user/automation/autoload/|?data/automation/autoload/' -or
        $config.Automation.'Trace Level' -ne 3 -or $config.Automation.'Autoreload Mode' -ne 1) { throw 'Restore must persist all five literal Automation defaults.' }
    foreach($format in @('ASS','MicroDVD','SRT','TTXT','TXT')) {
        if($config.'Subtitle Format'.$format.'Default Style Catalog' -cne 'Default') { throw 'Restore must persist all five literal Default style catalog defaults.' }
    }
    $commands=$config.Subtitle.'Edit Box'.'Command Buttons'
    if ($commands.Enabled -ne $false -or @($commands.Commands).Count -ne 1 -or $commands.Commands[0].string -cne '') { throw 'Restore must persist exact Commands Bar disabled/single separator defaults.' }
    if ($config.Audio.Provider -cne 'ffmpegsource' -or $config.Audio.Player -cne $script:defaultAudioPlayer -or $config.Video.Provider -cne 'ffmpegsource') { throw 'Restore must persist the three independent provider/player default literals.' }
    if ($script:advancedBufferAvailable -and ($config.Player.Audio.DirectSound.'Buffer Latency' -ne 100 -or $config.Player.Audio.DirectSound.'Buffer Length' -ne 5)) { throw 'Restore must persist independent DirectSound/XAudio2 buffer defaults.' }
    if($config.Audio.Cache.Type -ne 1 -or $config.Audio.Cache.HD.Location -cne 'default' -or $config.Provider.Video.Cache.Size -ne 128) {throw 'Restore must persist independent cache defaults RAM/default/128 MB.'}
    if($script:advancedFfmsAvailable -and ($config.Provider.Audio.FFmpegSource.'Decode Error Handling' -cne 'ignore' -or $config.Provider.Audio.FFmpegSource.Downmix -ne $false -or $config.Provider.FFmpegSource.'Index All Tracks' -ne $true -or $config.Provider.FFmpegSource.'Log Level' -cne 'quiet' -or $config.Provider.Video.FFmpegSource.'Decoding Threads' -ne -1 -or $config.Provider.Video.FFmpegSource.'Unsafe Seeking' -ne $false)) {throw 'Restore must persist six independent FFMS defaults.'}
    if($script:advancedLsmasAvailable -and ($config.Provider.Audio.LsmasNative.Downmix -ne $false -or $config.Provider.Video.LsmasNative.'Decoding Threads' -ne 0)) {throw 'Restore must persist both independent LsmasNative defaults.'}
    if($script:advancedSceneAvailable -and $config.Provider.SceneChange.Backend -cne 'wwxd') {throw 'Restore must persist independent SceneChange backend default wwxd.'}
    if ($script:discordAvailable -and ($config.Discord.Enabled -ne $false -or $config.Discord.'Application ID' -cne '1546931732245123245' -or $config.Discord.'Application Name' -cne 'Aegisub' -or $config.Discord.'Large Image Key' -cne 'aegisub')) { throw 'Restore must persist all four literal Discord defaults.' }
    if ($config.Subtitle.'Character Limit' -ne 40 -or $config.Subtitle.'Character Counter'.'CPS Warning Threshold' -ne 15 -or $config.Subtitle.'Character Counter'.'CPS Error Threshold' -ne 30 -or $config.Subtitle.'Character Counter'.'Show Decimal CPS' -ne $false) { throw 'Restore must persist independent Character Counter defaults 40/15/30/false.' }
    if ($config.Tool.'Translation Assistant'.'Skip Whitespace' -ne $true) { throw 'Restore must persist the independent translation skip-whitespace default true.' }
    if ($config.Video.Slider.'Fast Jump Step' -ne 10) { throw 'Restore must persist the independent fast-jump default 10.' }
    if ($config.Subtitle.'Default Resolution'.Auto -ne $true -or $config.Subtitle.'Default Resolution'.Width -ne 1280 -or $config.Subtitle.'Default Resolution'.Height -ne 720 -or $config.Video.'Script Resolution Mismatch' -ne 1) { throw 'Restore must persist independent Script Resolution defaults true/1280/720/Ask.' }
    $palette=$config.Colour.'Subtitle Grid'
    $expectedPalette=@{'Standard'='rgb(241, 241, 241)'; 'Selection'='rgb(241, 241, 241)'; 'Collision'='rgb(255, 173, 173)'; 'Header'='rgb(45, 45, 48)'; 'Left Column'='rgb(45, 45, 48)'; 'Active Border'='rgb(105, 183, 240)'; 'Lines'='rgb(67, 67, 70)'; 'CPS Error'='rgb(255, 107, 107)'}
    $expectedBackground=@{'Background'='rgb(37, 37, 38)'; 'Selection'='rgb(37, 79, 120)'; 'Inframe'='rgb(91, 140, 101)'; 'Comment'='rgb(50, 50, 62)'; 'Selected Comment'='rgb(69, 64, 95)'}
    foreach ($key in $expectedPalette.Keys) { if ($palette.$key -cne $expectedPalette[$key]) { throw "Restore must persist independent Grid palette default: $key." } }
    foreach ($key in $expectedBackground.Keys) { if ($palette.Background.$key -cne $expectedBackground[$key]) { throw "Restore must persist independent Grid background default: $key." } }
    if ($config.Video.Renderer.Backend -cne 'opengl') { throw 'Restore must persist the independent OpenGL renderer default.' }
    $script:expectedLeadIn=100
    $script:restoredEditorPalette=$true
    return $raw
}
function Without-LiveOptions([string] $Raw,[switch] $EditorPalette) {
    $config=$Raw | ConvertFrom-Json -AsHashtable
    if($config.ContainsKey('Tool') -and $config.Tool.ContainsKey('Visual')) {$null=$config.Tool.Visual.Remove('Coordinate Font Size');$null=$config.Tool.Visual.Remove('Autohide')}
    if($config.ContainsKey('Tool') -and $config.Tool.ContainsKey('Visual') -and $config.Tool.Visual.ContainsKey('Nudge')) {
        foreach($key in @('Rotate Step','Rotate Step Large','Scale Step','Scale Step Large','Origin Step','Origin Step Large','Shear Step','Shear Step Large','Perspective Step','Perspective Step Large')) {$null=$config.Tool.Visual.Nudge.Remove($key)}
    }
    if($config.ContainsKey('Tool') -and $config.Tool.ContainsKey('Visual') -and $config.Tool.Visual.ContainsKey('Perspective')) {
        foreach($key in @('Fit Text','Best Fit','Fax Frz Only','Decimal Places','Shape Tolerance')) {$null=$config.Tool.Visual.Perspective.Remove($key)}
    }
    foreach($key in @('Lines Primary','Lines Secondary','Highlight Primary','Highlight Secondary','Perspective Invalid Line','Perspective Invalid Handle','Shaded Area Alpha')) {$null=$config.Colour['Visual Tools'].Remove($key)}
    if($EditorPalette) {
        foreach($key in $script:editorPaletteDefaults.Keys) {
            $parts=$key.Split('/');$parent=$config
            for($i=0;$i -lt $parts.Count-1;$i++){$parent=$parent[$parts[$i]]}
            $null=$parent.Remove($parts[-1])
        }
    }
    if ($script:discordAvailable) { foreach ($key in @('Enabled','Application ID','Application Name','Large Image Key')) { $null=$config.Discord.Remove($key) } }
    foreach ($key in @('Prefer Localized Family Names','Use Contains Matching','Auto Expand List On Input','Compact Vertical Font List')) { $null=$config.Subtitle.Font.Remove($key) }
    foreach ($key in @('Standard','Selection','Collision','Header','Left Column','Active Border','Lines','CPS Error')) { $null=$config.Colour.'Subtitle Grid'.Remove($key) }
    foreach ($key in @('Background','Selection','Inframe','Comment','Selected Comment')) { $null=$config.Colour.'Subtitle Grid'.Background.Remove($key) }
    foreach ($key in @('Font Face','Font Size','Margin Spin Step','Display Height')) { $null=$config.Subtitle.'Edit Box'.Remove($key) }
    $null=$config.Subtitle.Remove('Character Limit')
    foreach ($key in @('Ignore Whitespace','Ignore Punctuation','CPS Warning Threshold','CPS Error Threshold','Show Decimal CPS')) { $null=$config.Subtitle.'Character Counter'.Remove($key) }
    foreach ($key in @('Font Face','Font Size')) { $null=$config.Subtitle.Grid.Remove($key) }
    $null=$config.Subtitle.Grid.Remove('Hide Overrides Char')
    if ($config.ContainsKey('Tool') -and $config.Tool.ContainsKey('Translation Assistant')) {
        $null=$config.Tool['Translation Assistant'].Remove('Skip Whitespace')
        if ($config.Tool['Translation Assistant'].Count -eq 0) { $null=$config.Tool.Remove('Translation Assistant') }
    }
    $null=$config.Subtitle.Grid.Remove('Focus Allow')
    $null=$config.Subtitle.Grid.Remove('Highlight Subtitles in Frame')
    $null=$config.App.Auto.Remove('Load Linked Files')
    $null=$config.App.Remove('Save UI State')
    $null=$config.App.Remove('Show Toolbar')
    $null=$config.App.Remove('Toolbar Icon Size')
    $null=$config.Video.Remove('Open Audio')
    $null=$config.Video.Remove('Script Resolution Mismatch')
    $null=$config.Subtitle.Remove('Default Resolution')
    if ($config.Video.ContainsKey('Slider')) {
        $null=$config.Video.Slider.Remove('Show Keyframes')
        $null=$config.Video.Slider.Remove('Fast Jump Step')
        if ($config.Video.Slider.Count -eq 0) { $null=$config.Video.Remove('Slider') }
    }
    $null=$config.Subtitle.'Time Edit'.Remove('Insert Mode')
    $null=$config.Limits.Remove('Find Replace')
    $null=$config.Limits.Remove('MRU')
    $null=$config.Limits.Remove('Undo Levels')
    $null=$config.Subtitle.'Edit Box'.Remove('Command Buttons')
    foreach ($key in @('Lock Scroll on Cursor','Line Boundaries Thickness','Inactive Lines Display Mode','Wheel Default to Zoom','Drag Timing','Start Drag Sensitivity','Drag Dead Zone')) { $null=$config.Audio.Remove($key) }
    $null=$config.Timing.Remove('Default Duration'); $null=$config.Audio.Lead.Remove('IN'); $null=$config.Audio.Lead.Remove('OUT'); $null=$config.Audio.Display.Draw.Remove('Keyframes in Dialogue Mode')
    if ($script:skiaAudioAvailable -and $config.Audio.Display.ContainsKey('Skia')) { $null=$config.Audio.Display.Skia.Remove('Enabled'); if (!$config.Audio.Display.Skia.Count) { $null=$config.Audio.Display.Remove('Skia') } }
    foreach ($key in @('Play Cursor','Line boundary Start','Line boundary End','Line Boundary Inactive Line','Waveform')) { $null=$config.Colour.'Audio Display'.Remove($key) }
    if ($script:skiaAudioActive) {
        $null=$config.Audio.Display.Remove('Waveform Style')
        $null=$config.Colour.'Audio Display'.Remove('Spectrum')
        foreach ($key in @('Quality','Input Format','Computation Mode','Mono Mix Mode','FreqCurve','Memory Max')) { $null=$config.Audio.Renderer.Spectrum.Remove($key) }
    }
    if ($config.Audio.ContainsKey('Karaoke')) { $null=$config.Audio.Karaoke.Remove('Font Face'); $null=$config.Audio.Karaoke.Remove('Font Size'); if (!$config.Audio.Karaoke.Count) {$null=$config.Audio.Remove('Karaoke')} }
    $null=$config.Audio.Remove('Plays When Stepping Video')
    foreach($key in @('Before','After','Begin','End')) {$null=$config.Audio.Play.Section.Remove($key)}
    $null=$config.Audio.Snap.Remove('Enable'); $null=$config.Audio.Snap.Remove('Distance')
    $null=$config.Audio.Auto.Remove('Focus')
    $null=$config.Audio.Display.Draw.Remove('Video Position')
    $null=$config.Audio.Display.Draw.Remove('Seconds'); $null=$config.Colour.'Audio Display'.Remove('Seconds Line')
    $null=$config.Audio.Display.Draw.Remove('Inactive Comments'); $null=$config.Audio.Display.Draw.Remove('Cursor Time')
    foreach ($key in @('Subtitle Sync','Scroll Action','Ctrl Scroll Action','Shift Scroll Action','Default Zoom')) { $null=$config.Video.Remove($key) }
    $null=$config.Path.Remove('Screenshot')
    $null=$config.App.Auto.Remove('Backup'); $null=$config.Path.Auto.Remove('Backup')
    $null=$config.App.Auto.Remove('Reload External Changes')
    $null=$config.App.Auto.Remove('Save on Every Change')
    $null=$config.App.Auto.Remove('Save'); $null=$config.App.Auto.Remove('Save Every Seconds'); $null=$config.Path.Auto.Remove('Save')
    foreach ($key in @('Provider','Player')) { $null=$config.Audio.Remove($key) }
    $null=$config.Video.Remove('Provider')
    $null=$config.Video.Renderer.Remove('Backend')
    if ($script:advancedBufferAvailable) { foreach ($key in @('Buffer Latency','Buffer Length')) { $null=$config.Player.Audio.DirectSound.Remove($key) } }
    foreach ($key in @('Base','Include','Autoload')) { $null=$config.Path.Automation.Remove($key) }
    foreach ($key in @('Trace Level','Autoreload Mode')) { $null=$config.Automation.Remove($key) }
    foreach($format in @('ASS','MicroDVD','SRT','TTXT','TXT')) { if($config.ContainsKey('Subtitle Format') -and $config.'Subtitle Format'.ContainsKey($format)) { $null=$config.'Subtitle Format'.$format.Remove('Default Style Catalog') } }
    $null=$config.Audio.Cache.Remove('Type'); $null=$config.Audio.Cache.HD.Remove('Location')
    $null=$config.Provider.Video.Cache.Remove('Size')
    if($script:advancedFfmsAvailable) {
        foreach($key in @('Decode Error Handling','Downmix')) {$null=$config.Provider.Audio.FFmpegSource.Remove($key)}
        foreach($key in @('Index All Tracks','Log Level')) {$null=$config.Provider.FFmpegSource.Remove($key)}
        foreach($key in @('Decoding Threads','Unsafe Seeking')) {$null=$config.Provider.Video.FFmpegSource.Remove($key)}
    }
    if($script:advancedLsmasAvailable) {$null=$config.Provider.Audio.LsmasNative.Remove('Downmix');$null=$config.Provider.Video.LsmasNative.Remove('Decoding Threads')}
    if($script:advancedSceneAvailable) {$null=$config.Provider.SceneChange.Remove('Backend')}
    return $config | ConvertTo-Json -Depth 100 -Compress
}
function Open-Preferences {
    if ($CommandsBar -or $SubtitleProvider) {
        $before = Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready -and $s.preferences_entry.toolbar_enabled -and $s.preferences_entry.toolbar_visually_enabled}
        $keySequence = $before.owner_key_sequence
        $entryBefore = $before.preferences_entry.toolbar_before
        $entryClicked = $before.preferences_entry.toolbar_clicked
    }
    if ($CharacterCounter) {
        $before = Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.preferences_entry.toolbar_enabled -and $s.preferences_entry.toolbar_visually_enabled}
        $entryBefore = $before.preferences_entry.toolbar_before
        $entryClicked = $before.preferences_entry.toolbar_clicked
    }
    Click $(if ($CharacterCounter -or $VideoSliderKeyframes -or $Autosave -or $AutosaveEveryChange -or $ExternalChanges -or $Srt -or $DefaultStyles -or $Hotkeys -or $CommandsBar -or $Toolbar -or $AudioPlayback -or $AudioOverlayFont -or $AudioSeconds -or $AudioDisplay -or $VideoRenderer -or $SubtitleProvider -or $AudioBackend -or $AudioParameters -or $AudioColors -or $AudioColorsUnlisted -or $AdvancedMedia -or $AdvancedProvider -or $Discord) {'preferencesToolbar'} else {'open'})
    if ($CommandsBar -or $SubtitleProvider) {
        Key 'body' 'SHIFT'
        $completed = Wait-State {param($s) $s.owner_key_sequence -gt $keySequence -and $s.owner_last_chord -ceq ''}
        $completed | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ('preferences-open-completion-'+$script:requestNumber+'.json')) -Encoding utf8NoBOM
        if ($completed.preferences_entry.toolbar_before -ne ($entryBefore+1) -or $completed.preferences_entry.toolbar_clicked -ne ($entryClicked+1)) { throw 'Single native app/options toolbar click completed without exactly one BeforeClicked and Clicked event.' }
    }
    $state = Wait-State { param($s) $s.open -and $s.layout_ready -and !$s.owner_enabled -and $null -ne $s.targets.general }
    if ($CharacterCounter -and ($state.preferences_entry.toolbar_before -ne ($entryBefore+1) -or $state.preferences_entry.toolbar_clicked -ne ($entryClicked+1))) { throw 'Character Counter requires exactly one actual app/options toolbar BeforeClicked and Clicked event per Preferences opening.' }
    if ($state.layout.selected_page -in @(0,6)) {
        Check-Layout $state $(if ($state.layout.selected_page -eq 6) {1} else {0})
    } else {
        Check-Readonly $state
    }
    return $state
}
function Contains-Bounds($Outer, $Inner) {
    return $Inner.x2 -gt $Inner.x1 -and $Inner.y2 -gt $Inner.y1 -and
        $Inner.x1 -ge $Outer.x1 -and $Inner.y1 -ge $Outer.y1 -and $Inner.x2 -le $Outer.x2 -and $Inner.y2 -le $Outer.y2
}
function Expected-PreferencesCaption([string] $Source) {
    if($UiLanguage -cne 'zh_CN') { return $Source }
    $chinese=@{
        General='通用'; 'Default styles'='默认样式'; Discord='Discord'; Audio='音频'; Video='视频'; 'Visual Tools'='可视化工具';
        Interface='界面'; Colors='颜色'; 'Commands Bar'='命令栏'; Hotkeys='热键'; Backup='备份'; Automation='自动化'; Advanced='高级';
        'Recently Used Lists'='最近使用过的列表'; 'ASS Font Names'='ASS 字体名称'; 'Edit Box'='编辑框'; 'Character Counter'='字数统计器'
    }
    if(!$chinese.ContainsKey($Source)) { throw "The independent Chinese Preferences caption oracle has no source key: $Source" }
    return $chinese[$Source]
}
function Check-Layout($State, [int] $Page) {
    if (!$State.layout_ready) { throw 'Layout oracle requires two consecutive positive stable native geometry frames.' }
    $l = $State.layout
    $title = Expected-PreferencesCaption (@('General', 'Interface')[$Page])
    $tag = $(if ($Page -eq 1) {6} else {0})
    if ($l.selected_page -ne $tag -or $l.tree_tag -ne $tag -or $l.tree_text -cne $title -or
        $l.generalPage.visible -ne ($Page -eq 0) -or $l.interfacePage.visible -ne ($Page -eq 1)) {
        throw 'Actual tree selection and mutually exclusive page visibility disagree.'
    }
    $client = @{x1=0; y1=0; x2=$l.client_width; y2=$l.client_height}
    $pageBounds = $(if ($Page -eq 0) {$l.generalPage.bounds} else {$l.interfacePage.bounds})
    if (!(Contains-Bounds $client $l.pages.bounds) -or !(Contains-Bounds $client $l.viewport.bounds) -or $l.pages.bounds.x2 -gt $l.viewport.bounds.x1) {
        throw 'Tree and selected page are clipped or overlap.'
    }
    $groups = $(if ($Page -eq 0) {@('recentGroup','fontNamesGroup')} else {@('editGroup','counterGroup')})
    $titles = @{recentGroup=(Expected-PreferencesCaption 'Recently Used Lists'); fontNamesGroup=(Expected-PreferencesCaption 'ASS Font Names'); editGroup=(Expected-PreferencesCaption 'Edit Box'); counterGroup=(Expected-PreferencesCaption 'Character Counter')}
    $members = @{recentGroup=@('findHistory','historyUp','historyDown'); fontNamesGroup=@('localized','contains','expand','compact'); editGroup=@('fontFace','fontSize','fontUp','fontDown','chooseFont'); counterGroup=@('ignoreWhitespace','ignorePunctuation')}
    $previousBottom = $pageBounds.y1
    foreach ($group in $groups) {
        if (!$l.$group.visible -or $l."${group}_title" -cne $titles[$group] -or !(Contains-Bounds $pageBounds $l.$group.bounds) -or $l.$group.bounds.y1 -lt $previousBottom) {
            throw "Actual $group title, visibility, containment or group ordering differs."
        }
        $previousBottom = $l.$group.bounds.y2
        $bounds = $l.$group.bounds
        $interior = @{x1=$bounds.x1+6; y1=$bounds.y1+6; x2=$bounds.x2-6; y2=$bounds.y2-6}
        foreach ($control in $members[$group]) {
            if (!$l.$control.visible -or !(Contains-Bounds $l.$group.bounds $l.$control.bounds)) { throw "Actual $control is hidden or clipped outside $group." }
            if (!(Contains-Bounds $interior $l.$control.bounds)) { throw "Actual $control does not retain the six-pixel content inset inside $group." }
        }
    }
    foreach ($group in @('recentGroup','fontNamesGroup','editGroup','counterGroup') | Where-Object {$_ -notin $groups}) {
        if ($l.$group.visible) { throw 'An unselected page group remains visible.' }
    }
    if ($Page -eq 0) {
        Check-Spin-Geometry $l 'findHistory' 'historyUp' 'historyDown'
        foreach ($pair in @(@('localized','contains'), @('expand','compact'))) {
            $left = $l.($pair[0]).bounds; $right = $l.($pair[1]).bounds
            if ($left.x2 -gt $right.x1 -or [Math]::Max($left.y1,$right.y1) -ge [Math]::Min($left.y2,$right.y2)) {
                throw 'ASS Font Names checkbox columns overlap or do not share their wx row.'
            }
        }
        if ([Math]::Max($l.localized.bounds.y2,$l.contains.bounds.y2) -gt [Math]::Min($l.expand.bounds.y1,$l.compact.bounds.y1)) {
            throw 'ASS Font Names two wx rows overlap or are out of order.'
        }
    } else {
        Check-Spin-Geometry $l 'fontSize' 'fontUp' 'fontDown'
        if ($l.ignoreWhitespace.bounds.x2 -gt $l.ignorePunctuation.bounds.x1 -or
            [Math]::Max($l.ignoreWhitespace.bounds.y1,$l.ignorePunctuation.bounds.y1) -ge [Math]::Min($l.ignoreWhitespace.bounds.y2,$l.ignorePunctuation.bounds.y2)) {
            throw 'Character Counter caption checkboxes overlap or do not share their row.'
        }
        if ($l.fontFace.bounds.x2 -gt $l.chooseFont.bounds.x1 -or
            [Math]::Max($l.fontFace.bounds.y1,$l.chooseFont.bounds.y1) -ge [Math]::Min($l.fontFace.bounds.y2,$l.chooseFont.bounds.y2) -or
            $l.fontSize.bounds.y1 -lt [Math]::Max($l.fontFace.bounds.y2,$l.chooseFont.bounds.y2)) {
            throw 'Traditional font face/Choose row or following font size row overlaps.'
        }
    }
    $previousRight = 0
    foreach ($button in @('restore','accept','cancel','apply','help')) {
        $b = $l.$button
        if (!$b.visible -or !(Contains-Bounds $client $b.bounds) -or $b.bounds.y1 -lt $l.viewport.bounds.y2 -or $b.bounds.x1 -lt $previousRight) {
            throw 'Footer buttons are clipped, overlap the page or have incorrect ordering.'
        }
        $previousRight = $b.bounds.x2
    }
}
function Check-Spin-Geometry($Layout, [string] $Field, [string] $Up, [string] $Down) {
    $f=$Layout.$Field.bounds; $u=$Layout.$Up.bounds; $d=$Layout.$Down.bounds
    if ($f.x2 -gt $u.x1 -or $u.x1 -ne $d.x1 -or $u.x2 -ne $d.x2 -or $u.y2 -gt $d.y1 -or
        $u.y1 -lt $f.y1 -or $d.y2 -gt $f.y2) {
        throw 'Integer textbox and its two-button column overlap, are misaligned or inflate the textbox row height.'
    }
}
function Select-Page([int] $Page) {
    Click (@('general','interface')[$Page])
    $tag = $(if ($Page -eq 1) {6} else {0})
    $state = Wait-State {param($s) $s.layout_ready -and $s.layout.selected_page -eq $tag -and $s.layout.tree_tag -eq $tag}
    Check-Layout $state $Page
    return $state
}
function Check-Readonly($State) {
    if ($State.dictionary_available -isnot [bool]) { throw 'The independent Hunspell capability must be an actual boolean.' }
    $script:discordAvailable=[bool]$State.discord_available
    $labels=@('General','Default styles','Discord','Audio','Video','Visual Tools','Interface','Colors','Commands Bar','Hotkeys','Backup','Automation','Advanced','Audio','Video') | ForEach-Object { Expected-PreferencesCaption $_ }
    $editable = @($script:mediaNames | Where-Object { ($_ -cne 'backupPath' -or $State.fields.backupEnabled) -and ($_ -notin @('autosaveIntervalSpinner','autosavePath') -or $State.fields.autosaveEnabled) })
    $editable += 'callTips','editorPreferredHeight'
    if ($State.dictionary_available) { $editable += 'previewValue084' }
    $editable += 'showToolbar','saveUiState','toolbarIconSize','undoLevels','mruLimit','marginSpinStep','translationSkipWhitespace','fastJumpStepSpinner','videoSliderKeyframes','scriptResolutionAuto','scriptResolutionMismatch'
    $editable += 'characterLimit','cpsWarningThreshold','cpsErrorThreshold','showDecimalCps'
    $editable += 'previewValue065','previewValue070','previewValue071','previewValue072','previewValue073','previewValue074','previewValue075'
    $editable += 'previewValue064','previewValue066','previewValue068','previewValue076','previewValue077','previewValue157','previewValue158','previewValue159','previewValue160','previewValue161','previewValue162','previewValue163'
    if (!$State.fields.visual_perspective.best_fit.selected) { $editable += 'previewValue067','previewValue069' }
    if (!$State.fields.visual_perspective.best_fit.enabled) { throw 'Best Fit must expose its actual editable checkbox outside the placeholder catalog.' }
    $shearFields=@($State.fields.visual_nudge | Where-Object {$_.name -in @('visualShearStepSpinner','visualShearLargeStepSpinner')})
    if ($shearFields.Count -ne 2 -or ($shearFields.name -join ',') -cne 'visualShearStepSpinner,visualShearLargeStepSpinner' -or @($shearFields | Where-Object {!$_.enabled}).Count) {
        throw 'The two dedicated Shear controls must remain present and editable outside the placeholder catalog.'
    }
    $editable += 144..156 | ForEach-Object {"previewValue$_"}
    if (@($State.previews | Where-Object name -ceq 'scriptResolutionAuto')[0].value -ceq 'false') { $editable += 'scriptResolutionWidthSpinner','scriptResolutionHeightSpinner' }
    $editable += 'previewValue118','previewValue119','previewValue120','previewValue121','audioWaveformScheme'
    $editable += 'audioDefaultDuration','audioLeadIn','audioLeadOut','audioDialogueKeyframes','audioSeconds','audioOverlayFontFace','audioOverlayFontSize','previewValue123'
    if ($State.spectrum_cache_available) { $editable += 'audioSkiaEnabled' }
    if ($State.skia_audio_active) {
        $editable += 'spectrumCacheMemorySpinner','audioWaveformStyle','spectrumQuality','spectrumInputFormat','spectrumComputationMode','audioSpectrumScheme'
        if ($State.fields.audio_parameters.spectrumMonoMixMode.enabled) { $editable += 'spectrumMonoMixMode' }
        if ($State.fields.audio_parameters.spectrumFreqCurve.enabled) { $editable += 'spectrumFreqCurve' }
    }
    foreach ($name in @('audioProvider','audioPlayer','videoProvider')) { if ($State.fields.advanced_media_choices.$name.items.Count -gt 0) { $editable += $name } }
    if ($State.options.advanced_media.buffer_available) { $editable += 'audioBufferLatency','audioBufferLength' }
    if ($State.options.advanced_provider.ffms_available) { $editable += 'ffmsAudioErrorHandling','ffmsAudioIndexAllTracks','ffmsAudioDownmix','ffmsLogLevel','ffmsVideoThreads','ffmsUnsafeSeeking' }
    if ($State.options.advanced_provider.lsmas_available) { $editable += 'lsmasAudioDownmix','lsmasThreads' }
    if ($State.options.advanced_provider.scene_available) { $editable += 'sceneChangeBackend' }
    $editable += 'audioCacheType','audioCachePath','videoRenderer','videoCacheMemory'
    if ($State.fields.subtitle_provider.enabled) { $editable += 'subtitleProvider' }
    if ($State.discord_available) { $editable += 'discordEnabled','discordApplicationId','discordApplicationName','discordLargeImageKey' }
    $editable += 'syntaxHighlighting','colorSwatches','drawingEndpointUnderline'
    $editable += @(124..129 + 131..139 | ForEach-Object {"previewValue$_"})
    $editable += 'commandButtonsEnabled','previewValue166'
    $editable += 'debugListenPortSpinner','debugRequireToken'
    if (@($State.previews | Where-Object name -ceq 'debugRequireToken')[0].value -ceq 'true') { $editable += 'debugToken' }
    if ($State.hotkey_ui.capture_enabled) { $editable += 'previewValue167' }
    $editable=@($editable | Sort-Object)
    $status=@($State.previews | Where-Object role -ceq 'status')
    if($status.Count -ne 1 -or $status[0].name -cne 'previewValue016' -or $status[0].kind -cne 'label' -or $status[0].input_capable -or $status[0].value -cne $State.options.discord.status) {throw 'Discord status role must be exactly one actual noneditable GuiLabel projecting runtime status.'}
    $actualEditable=@(@($State.previews | Where-Object {$_.enabled -and $_.input_capable}).name | Sort-Object)
    if ($State.layout.tree_inventory.Count -ne 15 -or $State.previews.Count -ne 212 -or
        ($actualEditable -join ',') -cne ($editable -join ',') -or $State.fields.backup_browse_enabled -ne $State.fields.backupEnabled -or $State.fields.autosave_browse_enabled -ne $State.fields.autosaveEnabled) {
        [ordered]@{expected_pages=15;actual_pages=$State.layout.tree_inventory.Count;expected_fields=212;actual_fields=$State.previews.Count;
            backup_enabled=$State.fields.backupEnabled;backup_browse_enabled=$State.fields.backup_browse_enabled;
            expected_editable=$editable;actual_editable=$actualEditable;previews=$State.previews} |
            ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath 'readonly-inventory-failure.json') -Encoding utf8NoBOM
        throw 'Complete 15-page tree or capability/Backup-gated exact editable field inventory differs.'
    }
    for ($index=0; $index -lt 15; $index++) {
        $node=@($State.layout.tree_inventory | Where-Object tag -eq $index)
        if ($node.Count -ne 1 -or $node[0].label -cne $labels[$index] -or $State.layout.page_visibility[$index] -ne ($index -eq $State.layout.selected_page)) { throw 'Stable page tags, source labels or selected scroll page visibility differ.' }
    }
    $expected=@{'Audio/Display/Draw/Keyframes in Karaoke Mode'='true'; 'Colour/Audio Display/Syllable Boundaries'='#FFFF00 / A:0'; 'Colour/Subtitle/Syntax/Normal'='#112233'; 'Player/Audio/OSS/Device'='preview-cache'}
    if($script:restoredEditorPalette) {
        Assert-EditorPaletteDefaults -State $State
        $expected['Colour/Subtitle/Syntax/Normal']=$script:editorPaletteDefaults['Colour/Subtitle/Syntax/Normal'][0]
    }
    foreach ($key in $expected.Keys) {
        $field=@($State.previews | Where-Object key -ceq $key)
        if ($field.Count -ne 1 -or $field[0].value -cne $expected[$key]) { throw 'Readonly preview does not project the independent unported bool/color/string literal.' }
    }
    if ($State.unported.double -ne 0.375) { throw 'Unrelated timing-postprocessor decimal sentinel changed.' }
    if (@($State.previews | Where-Object value -ceq 'Unavailable — model not connected').Count -ne 0) { throw 'Discord status must come from the connected runtime model.' }
}
function Select-Preview([string] $Id, [int] $Tag, [string] $Label) {
    Click "page:$Id"
    $state=Wait-State {param($s) $s.layout_ready -and $s.layout.selected_page -eq $Tag -and $s.layout.tree_tag -eq $Tag}
    if ($state.layout.tree_text -cne (Expected-PreferencesCaption $Label)) { throw 'Actual readonly tree selection has the wrong stable-tag caption.' }
    Check-Readonly $state
    return $state
}
function Attempt-Readonly([string] $Id, [int] $Tag, [string] $Label, [string] $Option) {
    $state=Select-Preview $Id $Tag $Label
    $field=@($state.previews | Where-Object key -ceq $Option)[0]
    $state=Ensure-Target $field.name
    $before=$state.preference_chars
    $beforePreview=$state.previews | ConvertTo-Json -Depth 5 -Compress
    Click $field.name
    $resolved=Resolve-Target $field.name
    $null=Request 'IO' $resolved.id '!Type:BLOCKED'
    $state=Wait-State {param($s) $s.preference_chars -ge ($before+7)}
    Check-Readonly $state
    if (($state.previews | ConvertTo-Json -Depth 5 -Compress) -cne $beforePreview) { throw 'Native readonly typing changed the complete 212-field UI snapshot.' }
    if (@($state.previews | Where-Object name -ceq $field.name)[0].value -cne $field.value) { throw 'Native typing edited a disabled unported preview field.' }
    return $state
}
function Capture-Layout($State) {
    $State = Wait-State {param($s) $s.open -and $s.layout_ready}
    $before = $State.captureDone
    Key 'pages' 'F10'
    return Wait-State {param($s) $s.captureDone -eq ($before+1)}
}
function Spin-Key([string] $Field, [string] $Direction, [string] $Expected) {
    Click $Field
    $before = Wait-State {param($s) $s.open -and $s.layout_ready}
    $counter = $(if ($Field -ceq 'findHistory') {'history_key_ups'} else {'font_key_ups'})
    $ups = $before.fields.$counter
    $resolved = Resolve-Target $Field
    $null = Request 'IO' $resolved.id "!KeyDown:$Direction"
    $null = Wait-State {param($s) $s.fields.$Field -ceq $Expected}
    $null = Request 'IO' $resolved.id "!KeyUp:$Direction"
    $state = Wait-State {param($s) $s.fields.$counter -eq ($ups+1)}
    if ($state.fields.$Field -cne $Expected) { throw 'Integer Up/Down key-up applied a second step or changed the bounded value.' }
    return $state
}
function Parameter-Key([string] $Field, [string] $Direction, [string] $Expected) {
    Click $Field
    $before=Wait-State {param($s) $null -ne $s.parameters.$Field}
    $ups=$before.parameters.$Field.key_ups
    $resolved=Resolve-Target $Field
    $null=Request 'IO' $resolved.id "!KeyDown:$Direction"
    $null=Wait-State {param($s) $s.parameters.$Field.text -ceq $Expected}
    $null=Request 'IO' $resolved.id "!KeyUp:$Direction"
    $state=Wait-State {param($s) $s.parameters.$Field.key_ups -eq ($ups+1)}
    if ($state.parameters.$Field.text -cne $Expected) { throw 'Shared parameter spinner key-up repeated the configured step or changed its bounded value.' }
    return $state
}

function Grid-Columns($State) {
    if ($State.grid.columns.Count -ne 12 -or $State.grid.column_minimums.Count -ne 12 -or $State.grid.manual_columns.Count -ne 12 -or
        ($State.grid.header_titles -join ',') -cne 'Line,Layer,Start,End,CPS,Style,Actor,Effect,Left,Right,Vert,Text') { throw 'Actual grid must expose twelve semantic headers, widths, minimums and manual-override flags in native order.' }
    for ($column=0; $column -lt $State.grid.columns.Count; $column++) {
        if ($State.grid.columns[$column] -le 0 -or $State.grid.column_minimums[$column] -le 0 -or $State.grid.manual_columns[$column] -isnot [bool] -or
            (!$State.grid.manual_columns[$column] -and $State.grid.columns[$column] -lt $State.grid.column_minimums[$column])) { throw 'Actual automatic grid column does not fit its positive measured header minimum.' }
    }
}
function Grid-Font($State, [string] $Face, [int] $Pixels) {
    Grid-Columns $State
    if ($State.grid.face -cne $Face -or $State.grid.size -ne $Pixels -or !$State.grid.rows.Count) { throw 'Actual grid display font differs from point-to-logical-pixel oracle.' }
    foreach ($row in $State.grid.rows) {
        if ($row.face -cne $Face -or $row.size -ne $Pixels -or $row.height -le 0 -or $row.bold -ne ($row.row -eq $State.active) -or $row.selected -ne ($row.row -in $State.grid.selected)) { throw 'Actual realized row font, active bold, selection or height differs.' }
    }
}
function Grid-Unchanged($State, $Baseline) {
    Same-Draft $State $Baseline $script:gridEvents
    Grid-Columns $State; Grid-Columns $Baseline
    if (($State.source_events -join ',') -cne ($Baseline.source_events -join ',') -or $State.source -cne 'input.ass' -or
        ($State.grid.document_ids -join ',') -cne ($Baseline.grid.document_ids -join ',') -or ($State.grid.selected -join ',') -cne ($Baseline.grid.selected -join ',') -or
        ($State.grid.manual_columns -join ',') -cne ($Baseline.grid.manual_columns -join ',')) { throw 'Grid preference operation emitted document/selection events or altered source/selection/manual column ownership.' }
    for ($column=0; $column -lt $State.grid.columns.Count; $column++) {
        if ($Baseline.grid.manual_columns[$column] -and $State.grid.columns[$column] -ne $Baseline.grid.columns[$column]) { throw 'Grid preference operation changed an explicitly dragged column width.' }
    }
}
function Grid-Scroll([int] $Amount) {
    $target = Resolve-Target 'grid'
    $null = Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])"
    $null = Request 'IO' $target.id "!MouseWheelDown:$Amount"
}
function Without-SpectrumCache([string] $Raw) {
    $config=$Raw | ConvertFrom-Json -AsHashtable
    $null=$config.Audio.Renderer.Spectrum.Remove('Memory Max')
    return $config | ConvertTo-Json -Depth 100 -Compress
}
function Spectrum-Unchanged($State, $Baseline, $Events) {
    Same-Draft $State $Baseline $Events
    if ($State.source -cne 'input.ass' -or ($State.source_events -join ',') -cne ($Baseline.source_events -join ',') -or
        ($State.grid.document_ids -join ',') -cne ($Baseline.grid.document_ids -join ',') -or ($State.grid.columns -join ',') -cne ($Baseline.grid.columns -join ',')) {
        throw 'Spectrum cache preferences altered document/source events, IDs or native columns.'
    }
}
function Time-Capture([string] $Target, [string] $Label) {
    $before=Wait-State {param($s) $s.geometry_ready}
    Key $Target 'F10'
    $s=Wait-State {param($s) $s.captureDone -eq ($before.captureDone+1)}
    $s | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath "time-input-$Label.json") -Encoding utf8NoBOM
    return $s
}
function Time-Preference {
    $null=Open-Preferences; Click 'page:interface'; return Ensure-Target 'timeEditOverwrite'
}
function Without-TimeInput([string] $Raw) {
    $config=$Raw | ConvertFrom-Json -AsHashtable
    if ($config.Subtitle.ContainsKey('Time Edit')) {
        $null=$config.Subtitle.'Time Edit'.Remove('Insert Mode')
        if (!$config.Subtitle.'Time Edit'.Count) { $null=$config.Subtitle.Remove('Time Edit') }
    }
    return $config | ConvertTo-Json -Depth 100 -Compress
}
function Time-Consumers([bool] $Overwrite) {
    $consumerBaseline=Wait-State {param($s) $s.geometry_ready}
    $metadata=@{}
    foreach ($field in @('actor','effect','layer','margin','body')) { $metadata[$field]=$consumerBaseline.owner_fields.$field }
    foreach ($mode in @('Ass','Exact')) {
        Click "mode$mode"; $null=Wait-State {param($s) $s.time_mode -eq $(if ($mode -ceq 'Ass') {0} else {1})}
        $seed=$(if ($mode -ceq 'Ass') {'0:00:01.00'} else {'0:00:01.000'})
        foreach ($field in @('start','end','duration')) {
            Text $field $seed; $null=Wait-State {param($s) $s.time_fields.$field -ceq $seed}
            Click $field; Key $field 'Home'; Key $field 'Right'
            $target=Resolve-Target $field; $null=Request 'IO' $target.id '!Type:5'
            $s=Time-Capture $field "$mode-$field-$Overwrite-digit"
            $expected=$(if ($Overwrite) {$seed.Replace('0:00:', '0:50:')} else {'05'+$seed.Substring(1)})
            if ($s.time_fields.$field -cne $expected) { throw "Actual $mode $field native digit does not follow overwrite=$Overwrite literal." }
            Text $field $seed; Click $field; Key $field 'Home'; Key $field 'Delete'
            $s=Time-Capture $field "$mode-$field-$Overwrite-delete"
            if ($s.time_fields.$field -cne $(if ($Overwrite) {$seed} else {$seed.Substring(1)})) { throw "Actual $mode $field Delete does not follow live policy." }
            Text $field $seed; Click $field; Key $field 'Home'; Key $field 'Right'; Key $field 'Backspace'
            $s=Time-Capture $field "$mode-$field-$Overwrite-backspace"
            if ($s.time_fields.$field -cne $(if ($Overwrite) {$seed} else {$seed.Substring(1)})) { throw "Actual $mode $field Backspace does not follow live policy." }
            Text $field $seed
        }
    }
    Click 'modeFrame'; $null=Wait-State {param($s) $s.time_mode -eq 2}
    foreach ($field in @('start','end','duration')) {
        Text $field '12'; Click $field; Key $field 'Home'; Key $field 'Right'
        $target=Resolve-Target $field; $null=Request 'IO' $target.id '!Type:3'
        $s=Time-Capture $field "Frame-$field-$Overwrite-digit"
        if ($s.time_fields.$field -cne '132') { throw 'Frame native digit must insert independently of overwrite policy.' }
        Key $field 'Home'; Key $field 'Delete'; $s=Time-Capture $field "Frame-$field-$Overwrite-delete"
        if ($s.time_fields.$field -cne '32') { throw 'Frame native Delete must remain ordinary deletion.' }
    }
    Click 'modeAss'; $null=Wait-State {param($s) $s.time_mode -eq 0}
    Frame-Menu 'videoJump'; $null=Wait-State {param($s) $s.video.jump_open -and $s.targets.jumpTime}
    Text 'jumpFrame' '25'; $null=Wait-State {param($s) $s.jump_time -ceq '0:00:01.00'}
    Click 'jumpTime'; Key 'jumpTime' 'Home'; Key 'jumpTime' 'Right'
    $target=Resolve-Target 'jumpTime'; $null=Request 'IO' $target.id '!Type:5'
    $s=Time-Capture 'jumpTime' "Jump-$Overwrite-digit"
    if ($s.jump_time -cne $(if ($Overwrite) {'0:50:01.00'} else {'05:00:01.00'})) { throw 'Actual Jump time digit did not consume the live overwrite policy.' }
    Text 'jumpFrame' '25'; $null=Wait-State {param($s) $s.jump_time -ceq '0:00:01.00'}
    Click 'jumpTime'; Key 'jumpTime' 'Home'; Key 'jumpTime' 'Delete'
    $s=Time-Capture 'jumpTime' "Jump-$Overwrite-delete"
    if ($s.jump_time -cne $(if ($Overwrite) {'0:00:01.00'} else {':00:01.00'})) { throw 'Actual Jump Delete did not consume live policy.' }
    Text 'jumpFrame' '25'; $null=Wait-State {param($s) $s.jump_time -ceq '0:00:01.00'}
    Click 'jumpTime'; Key 'jumpTime' 'Home'; Key 'jumpTime' 'Right'; Key 'jumpTime' 'Backspace'
    $s=Time-Capture 'jumpTime' "Jump-$Overwrite-backspace"
    if ($s.jump_time -cne $(if ($Overwrite) {'0:00:01.00'} else {':00:01.00'})) { throw 'Actual Jump Backspace did not consume live policy.' }
    Click 'jumpCancel'; $s=Wait-State {param($s) !$s.video.jump_open}
    foreach ($field in $metadata.Keys) { if ($s.owner_fields.$field -cne $metadata[$field]) { throw 'Native timing input altered pending metadata/body.' } }
    if (($s.events -join "`n") -cne ($consumerBaseline.events -join "`n") -or $s.revision -ne $consumerBaseline.revision -or $s.modified -or $s.can_undo -or $s.can_redo -or
        ($s.selection -join ',') -cne ($consumerBaseline.selection -join ',') -or ($s.body_caret -join ',') -cne ($consumerBaseline.body_caret -join ',') -or
        ($s.grid.document_ids -join ',') -cne ($consumerBaseline.grid.document_ids -join ',') -or ($s.grid.selected -join ',') -cne ($consumerBaseline.grid.selected -join ',')) { throw 'Native timing input changed ASS/history/revision/selection/IDs.' }
}
function Time-Draft($State, $Baseline, $Events) {
    Same-Draft $State $Baseline $Events
    if (($State.time_fields | ConvertTo-Json -Compress) -cne ($Baseline.time_fields | ConvertTo-Json -Compress) -or
        ($State.source_events -join ',') -cne ($Baseline.source_events -join ',') -or ($State.grid.document_ids -join ',') -cne ($Baseline.grid.document_ids -join ',')) { throw 'Preferences changed actual timing drafts, source events or document IDs.' }
}
function Linked-Labels($State, [int] $Policy) {
    if (($State.fields.linked_policy_items -join ',') -cne 'Never,Always,Ask' -or $State.fields.linked_policy_text -cne @('Never','Always','Ask')[$Policy]) { throw 'Actual linked-file ComboBox labels/order or displayed selected label differ from independent literals.' }
}
function Linked-Form([int] $Policy, [bool] $Audio) {
    $null=Select-Page 0; Media-Choice 'linkedFilePolicy' $Policy
    $s=Wait-State {param($s) $s.open -and $s.fields.linked_policy_text -ceq @('Never','Always','Ask')[$Policy]}
    Linked-Labels $s $Policy
    $s=Select-Preview 'video' 4 'Video'
    if (@($s.previews | Where-Object name -ceq 'videoOpenAudio')[0].value -cne ([string]$Audio).ToLowerInvariant()) { Click 'videoOpenAudio' }
    return Wait-State {param($s) @($s.previews | Where-Object name -ceq 'linkedFilePolicy')[0].value -ceq [string]$Policy -and
        @($s.previews | Where-Object name -ceq 'videoOpenAudio')[0].value -ceq ([string]$Audio).ToLowerInvariant()}
}
function Linked-Stable($State, $Baseline, $Events) {
    Time-Draft $State $Baseline $Events
    if (($State.video | ConvertTo-Json -Compress) -cne ($Baseline.video | ConvertTo-Json -Compress)) { throw 'Preferences changed currently open media state instead of affecting subsequent opens.' }
}
function Without-LinkedMedia([string] $Raw) {
    $config=$Raw | ConvertFrom-Json -AsHashtable
    $null=$config.App.Auto.Remove('Load Linked Files')
    $null=$config.App.Remove('Save UI State'); $null=$config.Video.Remove('Open Audio')
    return $config | ConvertTo-Json -Depth 100 -Compress
}

function Backup-CaptureShell($Shell, [string] $Label) {
    if (!$CaptureDialogs) { return }
    $live=Backup-FindShell 'Preferences'
    if ($live.dialog.Handle -ne $Shell.dialog.Handle -or $live.owner.Handle -ne $Shell.owner.Handle -or
        $live.edit.Handle -ne $Shell.edit.Handle -or $live.ok.Handle -ne $Shell.ok.Handle -or $live.cancel.Handle -ne $Shell.cancel.Handle) {
        throw 'Verified owned native folder dialog identity changed before surface capture.'
    }
    $image="backup-native-$Label.bmp"
    $colors=$session.CaptureOwnedWindow((Join-Path $outputPath $image),$live.dialog.Handle)
    if ($colors -lt 2) { throw 'Native Backup folder dialog capture contains no usable surface.' }
    $live | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath "backup-native-$Label-controls.json") -Encoding utf8NoBOM
    $script:backupResults.native_dialogs += [ordered]@{phase=$Label;image=$image;unique_colors=$colors;owned_dialog_handle=$live.dialog.Handle;owned_modal_owner=$live.owner.Handle}
}

function Backup-Snapshot($State) {
    return [ordered]@{source=$State.source; events=$State.events; source_events=$State.source_events;
        revision=$State.revision; modified=$State.modified; can_undo=$State.can_undo; can_redo=$State.can_redo;
        draft=$State.draft; owner_fields=$State.owner_fields; time_fields=$State.time_fields; body_caret=$State.body_caret;
        selection=$State.selection; active=$State.active; anchor=$State.anchor;
        ids=$State.grid.document_ids; selected=$State.grid.selected; columns=$State.grid.columns} |
        ConvertTo-Json -Depth 30 -Compress
}
function Backup-Unchanged($State, [string] $Snapshot) {
    $actual=Backup-Snapshot $State
    if ($actual -cne $Snapshot) {
        $expectedTree=$Snapshot | ConvertFrom-Json; $actualTree=$actual | ConvertFrom-Json
        $differences=@(foreach ($property in $expectedTree.PSObject.Properties) {
            $name=$property.Name
            if ((ConvertTo-Json -InputObject $expectedTree.$name -Depth 30 -Compress) -cne
                (ConvertTo-Json -InputObject $actualTree.$name -Depth 30 -Compress)) {
                [ordered]@{field=$name;expected=$expectedTree.$name;actual=$actualTree.$name}
            }
        })
        [ordered]@{differences=$differences;expected=$expectedTree;actual=$actualTree} | ConvertTo-Json -Depth 30 |
            Set-Content -LiteralPath (Join-Path $outputPath 'backup-owner-failure.json') -Encoding utf8NoBOM
        throw 'Backup preference or failed/cancelled open changed complete old document, dirty history, timing/metadata draft, UTF16 caret, selection, IDs or columns.'
    }
}
function Backup-Capture([string] $Name, [string] $Target) {
    $state=Wait-State {param($s) $s.geometry_ready}
    $before=$state.captureDone; Key $Target 'F10'
    $state=Wait-State {param($s) $s.captureDone -eq ($before+1)}
    $state | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath "backup-$Name-state.json") -Encoding utf8NoBOM
    $script:backupResults.boundaries += [ordered]@{name=$Name;state="backup-$Name-state.json";image="preferences-$($state.captureDone).bmp"}
    return $state
}
function Without-Backup([string] $Raw) {
    $tree=$Raw | ConvertFrom-Json -AsHashtable
    $null=$tree.App.Auto.Remove('Backup'); $null=$tree.Path.Auto.Remove('Backup')
    return $tree | ConvertTo-Json -Depth 100 -Compress
}
function Backup-Form([bool] $Enabled, [string] $Path) {
    $null=Select-Preview 'backup' 10 'Backup'
    $state=Ensure-Target 'backupPath'
    if (!$state.fields.backupEnabled) {
        Click 'backupEnabled'
        $null=Wait-State {param($s) $s.fields.backupEnabled -and @($s.previews | Where-Object name -ceq 'backupPath')[0].enabled}
    }
    Text 'backupPath' $Path
    $null=Wait-State {param($s) $s.fields.backupPath -ceq $Path}
    if (!$Enabled) { Click 'backupEnabled' }
    return Wait-State {param($s) $s.fields.backupEnabled -eq $Enabled -and $s.fields.backupPath -ceq $Path}
}
function Backup-Apply([bool] $Enabled, [string] $Path) {
    $before=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    $snapshot=Backup-Snapshot $before
    $store=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $null=Open-Preferences; $null=Backup-Form $Enabled $Path; Click 'apply'
    $state=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.backup_enabled -eq $Enabled -and $s.options.backup_path -ceq $Path}
    Backup-Unchanged $state $snapshot
    $actual=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $tree=$actual | ConvertFrom-Json
    if ($tree.App.Auto.Backup -ne $Enabled -or $tree.Path.Auto.Backup -cne $Path -or (Without-Backup $actual) -cne (Without-Backup $store)) { throw 'Backup Apply changed outside exactly its two existing option keys.' }
    Click 'cancel'; $state=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    Backup-Unchanged $state $snapshot
    return $state
}
function Backup-OpenPicker([string] $Name) {
    Click 'load'; $before=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    $returned=$before.file_returned
    Text 'fileName' ([IO.Path]::GetFullPath($Name,$outputPath))
    $sourceBytes=[IO.File]::ReadAllBytes((Join-Path $outputPath $Name))
    $oracleFile="backup-source-before-open-$($script:backupSourceSequence+1).bin"
    [IO.File]::WriteAllBytes((Join-Path $outputPath $oracleFile),$sourceBytes)
    $script:backupSourceSequence++
    $script:backupSourceOracles[$Name]=[ordered]@{bytes=$sourceBytes;artifact=$oracleFile}
    Click 'fileAccept'
    return Wait-State {param($s) !$s.file_open -and !$s.file_active -and $s.file_returned -eq ($returned+1) -and ($s.confirm -or !$s.loading)}
}
function Backup-Open([string] $Name) {
    $beforeOpen=Wait-State {param($s) !$s.open -and !$s.file_open -and !$s.loading -and $s.geometry_ready}
    $activeBefore=[int]$beforeOpen.source_events[1]
    $state=Backup-OpenPicker $Name
    $sourceText=[Text.Encoding]::UTF8.GetString([byte[]]$script:backupSourceOracles[$Name].bytes)
    $sourceRow=@($sourceText -split '\r?\n' | Where-Object { $_.StartsWith('Dialogue:') })[0]
    if (!$sourceRow) { throw 'Successful Backup open requires the independent fixture first dialogue row.' }
    $sourceFields=$sourceRow -split ',',10
    if ($sourceFields.Count -ne 10) { throw 'Independent Backup source row must expose all ten ASS/SSA fields.' }
    $expectedBody=$sourceFields[9]
    $expectedStart=$sourceFields[1].Trim(); $expectedEnd=$sourceFields[2].Trim()
    if ($state.confirm) { Click 'confirmNo' }
    $completed=Wait-State {param($s) !$s.confirm -and !$s.loading -and $s.loaded -and !$s.draft -and
        $s.source_events[1] -ge ($activeBefore+1) -and
        $s.source -ceq [IO.Path]::GetFileName($Name) -and $s.active -eq 0 -and
        $s.owner_fields.body -ceq $expectedBody -and $s.owner_fields.start -ceq $expectedStart -and $s.owner_fields.end -ceq $expectedEnd}
    $script:backupResults.open_generations += [ordered]@{source=$Name;active_before=$activeBefore;active_after=$completed.source_events[1];
        source_before_open=$script:backupSourceOracles[$Name].artifact;owner_projection_exact=$true}
    return $completed
}
function Backup-Bytes([string] $Source, [string] $Destination) {
    if (!(Test-Path -LiteralPath $Destination -PathType Leaf)) { throw 'Successful eligible open did not produce the original-source backup.' }
    if (!$script:backupSourceOracles.ContainsKey($Source)) { throw 'Backup has no independent source bytes captured before native file acceptance.' }
    $oracle=$script:backupSourceOracles[$Source]
    $sourceBytes=[IO.File]::ReadAllBytes((Join-Path $outputPath $Source))
    $expectedBytes=[byte[]]$oracle.bytes
    $expected=[Convert]::ToBase64String($expectedBytes)
    if ([Convert]::ToBase64String($sourceBytes) -cne $expected) { throw 'Opening or backing up modified source bytes captured before native acceptance.' }
    $actualBytes=[IO.File]::ReadAllBytes($Destination)
    if ([Convert]::ToBase64String($actualBytes) -cne $expected) { throw 'Backup differs from independent raw source bytes captured before native acceptance.' }
    $script:backupResults.copies += [ordered]@{source=$Source; source_before_open=$oracle.artifact;
        destination=[IO.Path]::GetRelativePath($outputPath,$Destination);byte_count=$actualBytes.Length;source_unchanged=$true;raw_bytes_exact=$true}
}
function Backup-DirtyDraft {
    Text 'body' 'Dirty prior document Ω😀, never the source backup!'
    $null=Wait-State {param($s) $s.modified -and $s.can_undo}
    Text 'start' '0:00:01.37'; Text 'end' '0:00:04.29'; Text 'actor' 'Pending Actor Ω'; Text 'effect' 'Pending Effect café'; Text 'layer' '-'; Text 'margin' 'oops'
    Click 'body'; Key 'body' 'Ctrl+Home'; Key 'body' 'Shift+Right'; Key 'body' 'Shift+Right'; Key 'body' 'Shift+Right'
    return Wait-State {param($s) $s.draft -and $s.modified -and $s.can_undo -and $s.owner_fields.margin -ceq 'oops' -and $s.owner_fields.layer -ceq '-' -and ($s.body_caret -join ',') -ceq '0,0,0,3'}
}
function Autosave-Snapshot($State) {
    $snapshot=Backup-Snapshot $State | ConvertFrom-Json -AsHashtable
    $snapshot.committed_revision=$State.committed_revision
    $snapshot.project_references=$State.project_references
    $snapshot.rows=@($State.grid.rows | Select-Object row,text,comment,selected,height,face,size,bold)
    return $snapshot | ConvertTo-Json -Depth 30 -Compress
}
function Autosave-Unchanged($State, [string] $Snapshot) {
    if ((Autosave-Snapshot $State) -cne $Snapshot) {
        [ordered]@{expected=($Snapshot|ConvertFrom-Json);actual=((Autosave-Snapshot $State)|ConvertFrom-Json)} | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'autosave-owner-failure.json') -Encoding utf8NoBOM
        throw 'Recovery altered complete live events, dirty state, history, committed revision, caret, selection, draft, source or realized row data.'
    }
}
function Autosave-FontRestored($State, [string] $Snapshot) {
    $before=$Snapshot|ConvertFrom-Json -AsHashtable; $after=Autosave-Snapshot $State|ConvertFrom-Json -AsHashtable
    if ($after.revision -le $before.revision -or $after.source_events[0] -le $before.source_events[0] -or $after.committed_revision -ne $before.committed_revision) { throw 'Real font preview must publish transient content while preserving committed version.' }
    foreach ($name in @('revision','source_events')) { $null=$before.Remove($name); $null=$after.Remove($name) }
    if (($before|ConvertTo-Json -Depth 30 -Compress) -cne ($after|ConvertTo-Json -Depth 30 -Compress)) { throw 'Font Cancel did not restore complete dirty document, history, selection, caret, draft, source and realized rows.' }
}
function Without-Autosave([string] $Raw) {
    $tree=$Raw | ConvertFrom-Json -AsHashtable
    $null=$tree.App.Auto.Remove('Save'); $null=$tree.App.Auto.Remove('Save Every Seconds'); $null=$tree.Path.Auto.Remove('Save')
    return $tree | ConvertTo-Json -Depth 100 -Compress
}
function Autosave-Form([bool] $Enabled, [string] $Interval, [string] $Path) {
    $null=Select-Preview 'backup' 10 'Backup'
    $s=Ensure-Target 'autosaveEnabled'
    if (!$s.fields.autosaveEnabled) { Click 'autosaveEnabled'; $null=Wait-State {param($s) $s.fields.autosaveEnabled} }
    Text 'autosaveInterval' $Interval; Text 'autosavePath' $Path
    if (!$Enabled) { Click 'autosaveEnabled' }
    return Wait-State {param($s) $s.fields.autosaveEnabled -eq $Enabled -and $s.fields.autosaveInterval -ceq $Interval -and $s.fields.autosavePath -ceq $Path}
}
function Autosave-Apply([bool] $Enabled, [int] $Interval, [string] $Path) {
    $snapshot=Autosave-Snapshot (Wait-State {param($s) !$s.open -and $s.geometry_ready})
    $store=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $null=Open-Preferences; $null=Autosave-Form $Enabled ([string]$Interval) $Path; Click 'apply'
    $s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.autosave_enabled -eq $Enabled -and $s.options.autosave_interval -eq $Interval -and $s.options.autosave_path -ceq $Path}
    Autosave-Unchanged $s $snapshot
    $actual=Read-SharedText (Join-Path $outputPath 'profile/user/config.json'); $tree=$actual | ConvertFrom-Json
    if ($tree.App.Auto.Save -ne $Enabled -or $tree.App.Auto.'Save Every Seconds' -ne $Interval -or $tree.Path.Auto.Save -cne $Path -or (Without-Autosave $actual) -cne (Without-Autosave $store)) { throw 'Autosave Apply changed beyond exactly its three option keys.' }
    Click 'cancel'; $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}; Autosave-Unchanged $s $snapshot
    return $s
}
function Autosave-Files([string] $Directory) {
    return @(if (Test-Path -LiteralPath $Directory -PathType Container) { Get-ChildItem -LiteralPath $Directory -Filter '*.AUTOSAVE.ass' -File | Sort-Object Name })
}
function Autosave-Quiet([string] $Directory, [int] $Count, [string] $Snapshot, [ValidateRange(2300, 11000)] [int] $DurationMilliseconds = 2300) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        $s=Wait-State {param($s) $s.geometry_ready}
        Autosave-Unchanged $s $Snapshot
        if ((Autosave-Files $Directory).Count -ne $Count) { throw 'Disabled or unchanged committed document produced an extra recovery copy.' }
        Start-Sleep -Milliseconds 50
    } while ($deadline.Elapsed.TotalMilliseconds -lt $DurationMilliseconds)
    return $s
}
function Autosave-Copy([string] $Directory, [int] $Count, [string[]] $ExpectedEvents, [string] $Snapshot, [string] $Name) {
    $deadline=[Diagnostics.Stopwatch]::StartNew(); $complete=$false
    do {
        Check-Process
        $files=Autosave-Files $Directory
        if ($files.Count -gt $Count) { throw 'One committed revision produced more than one recovery copy.' }
        if ($files.Count -eq $Count) {
            $latest=$files[-1]; $raw=Read-SharedText $latest.FullName
            $events=@($raw -split '\r?\n' | Where-Object { $_ -match '^(Dialogue|Comment):' })
            $complete=($events -join "`n") -ceq ($ExpectedEvents -join "`n") -and $raw.Contains('[Script Info]') -and $raw.Contains('[V4+ Styles]') -and $raw.Contains('[Events]')
            if ($complete) { break }
        }
        Start-Sleep -Milliseconds 25
    } while ($deadline.Elapsed.TotalSeconds -lt 8)
    if (!$complete) { throw 'Actual UiTimer did not publish a complete independently expected recovery ASS within eight seconds.' }
    $s=Wait-State {param($s) $s.editor.status.Contains($latest.Name)}
    Autosave-Unchanged $s $Snapshot
    $styles=@($raw -split '\r?\n' | Where-Object { $_.StartsWith('Style:') })
    $sourceStyles=@($script:autosaveSource -split '\r?\n' | Where-Object { $_.StartsWith('Style:') })
    $sourceFormats=@($script:autosaveSource -split '\r?\n' | Where-Object { $_.StartsWith('Format:') })
    $recoveryFormats=@($raw -split '\r?\n' | Where-Object { $_.StartsWith('Format:') })
    if ($sourceFormats.Count -ne 2 -or $recoveryFormats.Count -ne 2 -or ($recoveryFormats -join "`n") -cne ($sourceFormats -join "`n")) { throw 'Recovery ASS must contain exactly the independent source style and event Format lines, in original order.' }

    if (($styles -join "`n") -cne ($sourceStyles -join "`n") -or !$raw.Contains('ScriptType: v4.00+') -or ($Name -cne 'untitled-native-new' -and (!$raw.Contains('PlayResX: 1280') -or !$raw.Contains('PlayResY: 720')))) { throw 'Recovery ASS lost complete source styles or script metadata.' }
    Copy-Item -LiteralPath $latest.FullName -Destination (Join-Path $outputPath "autosave-$Name.ass")
    $s | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath "autosave-$Name-state.json") -Encoding utf8NoBOM
    $null=Backup-Capture "autosave-$Name" $(if ($s.picker.open) {'pickerFace'} else {'body'})
    $script:backupResults.copies += [ordered]@{group=$Name;destination=[IO.Path]::GetRelativePath($outputPath,$latest.FullName);oracle_events=$ExpectedEvents;complete_ass=$true;owner_preserved=$true}
    return $s
}
function Autosave-AssReferences([string] $Raw) {
    $labels=[ordered]@{audio='Audio File';video='Video File';timecodes='Timecodes File';keyframes='Keyframes File';secondary_subtitles='Secondary Subtitles File';automation_scripts='Automation Scripts'}
    $references=[ordered]@{}
    foreach ($name in $labels.Keys) {
        $rows=@($Raw -split '\r?\n' | Where-Object { $_.StartsWith($labels[$name]+': ') })
        if ($rows.Count -ne 1) { throw "Recovery must contain exactly one independent $name project reference." }
        $references[$name]=$rows[0].Substring($labels[$name].Length+2)
    }
    return $references
}
function Autosave-ResolveReference([string] $Value, [string] $Parent) {
    if ([IO.Path]::IsPathFullyQualified($Value)) { return [IO.Path]::GetFullPath($Value) }
    return [IO.Path]::GetFullPath($Value,$Parent)
}
function Autosave-ResolveScript([string] $Token, [string] $SubtitleParent) {
    if ($Token.Length -lt 2) { throw 'Independent script references must have a location marker and filename.' }
    $filename=$Token.Substring(1)
    switch ($Token.Substring(0,1)) {
        '~' { return Autosave-ResolveReference $filename $SubtitleParent }
        '$' { return Autosave-ResolveReference $filename (Join-Path $outputPath 'profile/user/reference-global') }
        '/' {
            if (![IO.Path]::IsPathFullyQualified($filename)) { throw 'Absolute script token must name an independently created absolute Lua fixture.' }
            return [IO.Path]::GetFullPath($filename)
        }
        default { throw 'Unknown local-script reference location marker.' }
    }
}
function Autosave-PreserveAdoptedScripts([string] $Adopted, [string] $Recovered) {
    $before=@($Adopted -split '\|'); $after=@($Recovered -split '\|')
    if ($before.Count -ne $after.Count) { throw 'Recovery changed the native-adopted script token count.' }
    for ($index=0;$index -lt $before.Count;$index++) {
        if ($before[$index].StartsWith('~')) {
            if (!$after[$index].StartsWith('~')) { throw 'Recovery changed the adopted local-script token location semantics.' }
        } elseif (($before[$index].StartsWith('$') -or $before[$index].StartsWith('/')) -and $after[$index] -ceq $before[$index]) {
            continue
        } else { throw 'Recovery rewrote a native-adopted global or absolute script token.' }
    }
}
function Autosave-ReferenceTargets($Actual, [string] $ActualParent, $Original, [string] $OriginalParent) {
    $evidence=[ordered]@{}
    foreach ($name in @('audio','video','timecodes','keyframes','secondary_subtitles')) {
        $expected=[string]$Original[$name]; $found=[string]$Actual.$name
        if ($expected.StartsWith('?dummy') -or $expected.StartsWith('dummy-audio:')) {
            if ($found -cne $expected) { throw "Recovery changed pseudo $name semantics." }
            $evidence[$name]=[ordered]@{kind='pseudo';value=$found}
        } else {
            $expectedTarget=Autosave-ResolveReference $expected $OriginalParent
            $actualTarget=Autosave-ResolveReference $found $ActualParent
            if (![string]::Equals($actualTarget,$expectedTarget,[StringComparison]::OrdinalIgnoreCase)) { throw "Recovery $name resolves against a different target." }
            $evidence[$name]=[ordered]@{kind='file';target=[IO.Path]::GetRelativePath($outputPath,$actualTarget)}
        }
    }
    $expectedScripts=@(([string]$Original.automation_scripts) -split '\|'); $actualScripts=@(([string]$Actual.automation_scripts) -split '\|')
    if ($actualScripts.Count -ne $expectedScripts.Count) { throw 'Native load or recovery added or removed project-local script tokens.' }
    $scriptEvidence=@(for ($index=0;$index -lt $expectedScripts.Count;$index++) {
        $expected=$expectedScripts[$index]; $found=$actualScripts[$index]
        $expectedTarget=Autosave-ResolveScript $expected $OriginalParent
        $actualTarget=Autosave-ResolveScript $found $ActualParent
        if (![string]::Equals($actualTarget,$expectedTarget,[StringComparison]::OrdinalIgnoreCase)) { throw 'Native load or recovery changed an independently specified script target or its ordering.' }
        if (![IO.File]::Exists($actualTarget)) { throw 'Independent script target does not identify the actual valid Lua fixture.' }
        [ordered]@{original_location=$expected.Substring(0,1);adopted_location=$found.Substring(0,1);target=[IO.Path]::GetRelativePath($outputPath,$actualTarget)}
    })
    $evidence.automation_scripts=$scriptEvidence
    return $evidence
}
function Autosave-ProjectReferenceScene([string] $Name, [bool] $Pseudo, [string] $Template) {
    $sourceDirectory=Join-Path $outputPath "reference-sources/$Name"
    foreach ($relative in @('','scripts','assets','timeline','subtitles')) { $null=New-Item -ItemType Directory -Path (Join-Path $sourceDirectory $relative) -Force }
    $lua="script_name = 'Recovery reference oracle'`nscript_description = 'No registered macros'`nscript_author = 'E2E'`nscript_version = '1'`n"
    [IO.File]::WriteAllText((Join-Path $sourceDirectory 'scripts/local Ω.lua'),$lua)
    [IO.File]::WriteAllText((Join-Path $sourceDirectory 'scripts/absolute.lua'),$lua)
    $references=[ordered]@{audio='assets/audio Ω.wav';video='assets/video clip.mkv';timecodes='timeline/timecodes.txt';keyframes='timeline/keyframes.txt';secondary_subtitles='subtitles/secondary Ω.ass';automation_scripts='~scripts/local Ω.lua'}
    if ($Pseudo) {
        $references.audio='dummy-audio:silence?sr=44100&bd=16&ch=1&ln=396900000'
        $references.video='?dummy:25:80:640:360:0:0:0:c'

        $externalDirectory=$env:AEGISUB_AUTOSAVE_REFERENCE_DIRECTORY
        $osTemp=$env:AEGISUB_AUTOSAVE_REFERENCE_OS_TEMP
        if (!$externalDirectory -or !$osTemp -or ![IO.Path]::IsPathFullyQualified($externalDirectory) -or
            [IO.Path]::GetPathRoot($externalDirectory) -ceq [IO.Path]::GetPathRoot($outputPath) -or
            [IO.Path]::GetFullPath([IO.Path]::GetDirectoryName($externalDirectory)).TrimEnd('\') -cne [IO.Path]::GetFullPath($osTemp).TrimEnd('\') -or
            [IO.Path]::GetFileName($externalDirectory) -cnotmatch '^aegisub-autosave-reference-[0-9a-f]{32}$') { throw 'Absolute-script fixture must use the owned cross-volume directory supplied by the supervisor.' }
        if ([IO.Directory]::Exists($externalDirectory)) { throw 'Owned absolute-script fixture directory unexpectedly exists.' }
        $null=[IO.Directory]::CreateDirectory($externalDirectory)
        $script:autosaveAbsoluteScript=Join-Path $externalDirectory 'absolute.lua'
        [IO.File]::WriteAllText($script:autosaveAbsoluteScript,$lua)
        [IO.File]::WriteAllText((Join-Path $outputPath 'autosave-absolute-script-oracle.lua'),$lua)
        $references.automation_scripts='~scripts/local Ω.lua|$global.lua|/'+$script:autosaveAbsoluteScript.Replace('\','/')

    }
    $garbage="`n[Aegisub Project Garbage]`nAudio File: $($references.audio)`nVideo File: $($references.video)`nTimecodes File: $($references.timecodes)`nKeyframes File: $($references.keyframes)`nSecondary Subtitles File: $($references.secondary_subtitles)`nAutomation Scripts: $($references.automation_scripts)`n"
    $relativeSource="reference-sources/$Name/source.ass"
    [IO.File]::WriteAllText((Join-Path $outputPath $relativeSource),$Template+$garbage)
    $null=Backup-Open $relativeSource
    $s=Wait-State {param($s) $s.source -ceq 'source.ass' -and !$s.modified}
    $sourceTargets=Autosave-ReferenceTargets $s.project_references $sourceDirectory $references $sourceDirectory
    $adoptedScripts=[string]$s.project_references.automation_scripts
    $sourceOracle=[IO.File]::ReadAllBytes((Join-Path $outputPath $relativeSource))
    Text 'body' "Independent recovery references $Name Ω😀"
    $s=Wait-State {param($s) $s.modified -and $s.owner_fields.body -ceq "Independent recovery references $Name Ω😀"}; $snapshot=Autosave-Snapshot $s
    $recoveryRelative="profile/user/rebased/$Name/deep"
    $recoveryDirectory=Join-Path $outputPath $recoveryRelative
    $expected=@($Template -split '\r?\n' | Where-Object { $_ -match '^(Dialogue|Comment):' })
    $expected[0]="Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Independent recovery references $Name Ω😀"
    $script:autosaveSource=$Template
    $null=Autosave-Apply $true 1 "?user/rebased/$Name/deep"
    $null=Autosave-Copy $recoveryDirectory 1 $expected $snapshot "references-$Name"
    $null=Autosave-Apply $false 1 "?user/rebased/$Name/deep"
    $recovery=(Autosave-Files $recoveryDirectory)[0]
    $raw=Read-SharedText $recovery.FullName
    $fileReferences=Autosave-AssReferences $raw
    $writtenTargets=Autosave-ReferenceTargets $fileReferences $recoveryDirectory $references $sourceDirectory
    Autosave-PreserveAdoptedScripts $adoptedScripts ([string]$fileReferences.automation_scripts)
    $reopened=$null
    if (!$Pseudo) {
        $reopened=Backup-Open ([IO.Path]::GetRelativePath($outputPath,$recovery.FullName))
        if (($reopened.events -join "`n") -cne ($expected -join "`n") -or $reopened.modified -or $reopened.can_undo -or $reopened.can_redo) { throw 'Actual native recovery reopen failed to adopt complete saved text with clean history.' }
        $reopenedTargets=Autosave-ReferenceTargets $reopened.project_references $recoveryDirectory $references $sourceDirectory
        $null=Backup-Capture "reference-reopen-$Name" 'body'
    }
    if ([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath $relativeSource))) -cne [Convert]::ToBase64String($sourceOracle)) { throw 'Recovery relocation changed original source bytes.' }
    [ordered]@{group=$Name;source=$relativeSource;recovery=[IO.Path]::GetRelativePath($outputPath,$recovery.FullName);source_targets=$sourceTargets;written_targets=$writtenTargets;native_load_canonicalization_checked=$true;original_script_literals=$references.automation_scripts;adopted_script_tokens=$adoptedScripts;recovered_script_tokens=$fileReferences.automation_scripts;nonlocal_adopted_tokens_exact=$true;absolute_script_target_checked=$Pseudo;raw_absolute_marker_preservation_claimed=$false;native_reopen=(!$Pseudo);reopened_targets=$(if ($Pseudo) {$null} else {$reopenedTargets});linked_policy_never=$true;source_bytes_unchanged=$true} |
        ConvertTo-Json -Depth 20 | Set-Content (Join-Path $outputPath "autosave-reference-$Name.json") -Encoding utf8NoBOM
    if (!$Pseudo) { $reopened | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath "autosave-reference-$Name-reopened-state.json") -Encoding utf8NoBOM }
}
function EveryChange-Form([bool] $Enabled) {
    $null=Select-Preview 'backup' 10 'Backup'
    $s=Ensure-Target 'autosaveOnEveryChange'
    if ($s.fields.autosaveOnEveryChange -ne $Enabled) { Click 'autosaveOnEveryChange' }
    return Wait-State {param($s) $s.fields.autosaveOnEveryChange -eq $Enabled}
}
function EveryChange-Apply([bool] $Enabled) {
    $before=Wait-State {param($s) !$s.open -and $s.geometry_ready}; $snapshot=Autosave-Snapshot $before
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    $null=Open-Preferences; $null=EveryChange-Form $Enabled; Click 'apply'
    $s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.autosave_on_every_change -eq $Enabled}
    Autosave-Unchanged $s $snapshot
    $actual=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    $store.App.Auto.'Save on Every Change'=$Enabled
    if (($actual|ConvertTo-Json -Depth 100 -Compress) -cne ($store|ConvertTo-Json -Depth 100 -Compress)) { throw 'Every-change Apply changed outside its single existing option key.' }
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Autosave-Unchanged $s $snapshot
    return $s
}
function EveryChange-Disk([string] $Source, [string[]] $Events, [string] $Name) {
    $path=Join-Path $outputPath $Source; $deadline=[Diagnostics.Stopwatch]::StartNew(); $complete=$false
    do {
        Check-Process
        $raw=[IO.File]::ReadAllText($path)
        $actual=@($raw -split '\r?\n' | Where-Object {$_ -match '^(Dialogue|Comment):'})
        $complete=($actual -join "`n") -ceq ($Events -join "`n")
        if ($complete) { break }
        Start-Sleep -Milliseconds 25
    } while ($deadline.Elapsed.TotalSeconds -lt 8)
    if (!$complete) { throw "Every-change original ASS differs from independent complete events: $Name" }
    foreach ($literal in @('[Script Info]','ScriptType: v4.00+','PlayResX: 1280','PlayResY: 720','[V4+ Styles]','[Events]')) {
        if (!$raw.Contains($literal)) { throw 'Every-change original ASS lost required source metadata or sections.' }
    }
    $styles=@($raw -split '\r?\n' | Where-Object {$_.StartsWith('Style:') -or $_.StartsWith('Format:')})
    $oracle=@($script:everyChangeSource -split '\r?\n' | Where-Object {$_.StartsWith('Style:') -or $_.StartsWith('Format:')})
    if (($styles -join "`n") -cne ($oracle -join "`n")) { throw 'Every-change write lost original complete styles or Format lines.' }
    $s=Wait-State {param($s) !$s.modified -and ($s.events -join "`n") -ceq ($Events -join "`n")}
    Copy-Item -LiteralPath $path -Destination (Join-Path $outputPath "every-change-$Name.ass")
    $s|ConvertTo-Json -Depth 30|Set-Content (Join-Path $outputPath "every-change-$Name-state.json") -Encoding utf8NoBOM
    $script:everyChangeEvidence += [ordered]@{name=$Name;source=$Source;file="every-change-$Name.ass";state="every-change-$Name-state.json";expected_events=$Events;clean_checkpoint=$true}
    return $s
}
function EveryChange-Quiet([string] $Source, [string] $Bytes, [string] $Name, [int] $Milliseconds = 1200) {
    $path=Join-Path $outputPath $Source; $stamp=[IO.File]::GetLastWriteTimeUtc($path); $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process
        if ([Convert]::ToBase64String([IO.File]::ReadAllBytes($path)) -cne $Bytes -or [IO.File]::GetLastWriteTimeUtc($path) -ne $stamp) { throw "Excluded operation rewrote the actual original source: $Name" }
        $s=Wait-State {param($s) $s.geometry_ready}
        Start-Sleep -Milliseconds 25
    } while ($deadline.Elapsed.TotalMilliseconds -lt $Milliseconds)
    $s|ConvertTo-Json -Depth 30|Set-Content (Join-Path $outputPath "every-change-$Name-state.json") -Encoding utf8NoBOM
    $script:everyChangeEvidence += [ordered]@{name=$Name;source=$Source;bytes_unchanged=$true;mtime_unchanged=$true;state="every-change-$Name-state.json"}
    return $s
}
function EveryChange-Bytes([string] $Source) { return [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath $Source))) }
function Run-AutosaveEveryChange {
    $script:backupResults=[ordered]@{status='failed';groups=@();boundaries=@();copies=@();open_generations=@();native_dialogs=@()}
    $script:backupSourceOracles=@{}; $script:backupSourceSequence=0; $script:everyChangeEvidence=@()
    $script:everyChangeSource=[IO.File]::ReadAllText((Join-Path $outputPath 'input.ass'))
    $expected=@($script:everyChangeSource -split '\r?\n' | Where-Object {$_ -match '^(Dialogue|Comment):'})
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    if ($s.options.autosave_on_every_change) { throw 'Independent every-change default must be false.' }
    $null=Backup-Open 'input.ass'; $null=Autosave-Apply $false 60 '?user/autosave'
    $original=EveryChange-Bytes 'input.ass'
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $null=Open-Preferences; $s=EveryChange-Form $true
    if ($s.options.autosave_on_every_change -or [IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) { throw 'Pending every-change checkbox prematurely persisted.' }
    $null=Backup-Capture 'every-change-pending-backup-page' 'autosaveOnEveryChange'
    Click 'cancel'; $null=Wait-State {param($s) !$s.open}; $null=Open-Preferences; $s=Select-Preview 'backup' 10 'Backup'
    if ($s.fields.autosaveOnEveryChange -or $s.fields.apply_enabled) { throw 'Cancel/reopen retained pending every-change setting.' }
    Click 'cancel'; $null=Wait-State {param($s) !$s.open}
    Text 'body' 'Disabled edits Ω😀, first'
    $continuation=Resolve-Target 'body'
    $null=Request 'IO' $continuation.id '!Type: + continued final Ω😀'
    $s=Wait-State {param($s) $s.modified -and $s.can_undo -and $s.owner_fields.body -ceq 'Disabled edits Ω😀, first + continued final Ω😀'}
    $null=EveryChange-Quiet 'input.ass' $original 'DisabledEditsPreserveOriginal'
    Click 'undo'; $s=Wait-State {param($s) $s.can_redo -and !$s.can_undo -and !$s.modified -and ($s.events -join "`n") -ceq ($expected -join "`n")}
    $null=EveryChange-Quiet 'input.ass' $original 'DisabledContinuousTextCoalescesSingleUndoPreservesOriginal'
    Click 'redo'; $s=Wait-State {param($s) $s.modified -and $s.owner_fields.body -ceq 'Disabled edits Ω😀, first + continued final Ω😀'}
    $null=EveryChange-Apply $true
    $null=EveryChange-Quiet 'input.ass' $original 'EnableDoesNotSaveExistingDirtyDocument'
    Text 'body' 'Original saved Ω😀, comma and \N second segment'
    $expected[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Original saved Ω😀, comma and \N second segment'
    $s=EveryChange-Disk 'input.ass' $expected 'NamedAssBodyReplacementCheckpoint'
    if (!$s.can_undo -or $s.can_redo) { throw 'Automatic checkpoint removed edit history or invented redo.' }
    Text 'actor' 'Saved Actor Ω'; Text 'effect' 'Saved Effect café'; Text 'layer' '7'; Text 'margin' '42'; Key 'actor' 'Enter'
    $expected[0]='Dialogue: 7,0:00:01.00,0:00:04.00,Default,Saved Actor Ω,42,0,0,Saved Effect café,Original saved Ω😀, comma and \N second segment'
    $s=EveryChange-Disk 'input.ass' $expected 'NamedAssMetadataCheckpoint'
    Text 'start' '0:00:01.37'; Text 'end' '0:00:04.29'; Key 'end' 'Enter'
    $expected[0]='Dialogue: 7,0:00:01.37,0:00:04.29,Default,Saved Actor Ω,42,0,0,Saved Effect café,Original saved Ω😀, comma and \N second segment'
    $s=EveryChange-Disk 'input.ass' $expected 'NamedAssTimingCheckpoint'
    $saved=EveryChange-Bytes 'input.ass'; Click 'undo'; $s=Wait-State {param($s) $s.modified -and $s.can_redo -and ($s.events -join "`n") -cne ($expected -join "`n")}
    $null=EveryChange-Quiet 'input.ass' $saved 'UndoLeavesSavedCheckpointOnDisk'
    Click 'redo'; $s=Wait-State {param($s) !$s.modified -and ($s.events -join "`n") -ceq ($expected -join "`n")}
    $null=EveryChange-Quiet 'input.ass' $saved 'RedoReturnsCleanCheckpointWithoutDiskWrite'
    $snapshot=Autosave-Snapshot $s; Click 'editorFont'; $null=Wait-State {param($s) $s.picker.open}
    Text 'pickerFace' 'Tahoma'; Text 'pickerSize' '27'; $null=Wait-State {param($s) $s.owner_fields.body.Contains('\fnTahoma') -and $s.owner_fields.body.Contains('\fs27')}
    $null=EveryChange-Quiet 'input.ass' $saved 'LiveFontPreviewDoesNotSave'
    Click 'pickerCancel'; $s=Wait-State {param($s) !$s.picker.open}; Autosave-FontRestored $s $snapshot
    $null=EveryChange-Apply $false; Text 'body' 'Manual save lifecycle Ω😀'; $s=Wait-State {param($s) $s.modified -and $s.owner_fields.body -ceq 'Manual save lifecycle Ω😀'}
    $null=EveryChange-Quiet 'input.ass' $saved 'DisableStopsOriginalWrites'
    Click 'manualSave'; $expected[0]='Dialogue: 7,0:00:01.37,0:00:04.29,Default,Saved Actor Ω,42,0,0,Saved Effect café,Manual save lifecycle Ω😀'
    $null=EveryChange-Disk 'input.ass' $expected 'ManualSaveOwnsCheckpoint'
    $null=EveryChange-Apply $true
    $external=$script:everyChangeSource.Replace('{\i1}A b, 😀—z!','External author owns disk Ω😀')
    [IO.File]::WriteAllText((Join-Path $outputPath 'input.ass'),$external); $conflict=EveryChange-Bytes 'input.ass'
    $null=External-Prompt 'reload'; Click 'confirmNo'; $null=Wait-State {param($s) !$s.confirm}
    Text 'body' 'Conflicting live edit remains dirty Ω😀'; $null=External-Prompt 'overwrite'; Click 'confirmNo'; $s=Wait-State {param($s) $s.modified -and $s.owner_fields.body -ceq 'Conflicting live edit remains dirty Ω😀'}
    $s=EveryChange-Quiet 'input.ass' $conflict 'ExternalConflictPreservesAuthorAndDirtyHistory' 1800
    if (!$s.modified -or !$s.can_undo -or $s.owner_fields.body -cne 'Conflicting live edit remains dirty Ω😀') { throw 'External conflict cleared dirty edit or edit history.' }
    Copy-Item (Join-Path $outputPath 'input.ass') (Join-Path $outputPath 'every-change-external-author.ass')
    Click 'newDocument'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'; $null=Wait-State {param($s) !$s.confirm -and !$s.source -and !$s.modified}
    Text 'body' 'Untitled cannot overwrite old source Ω😀'; $s=Wait-State {param($s) !$s.source -and $s.modified}
    $null=EveryChange-Quiet 'input.ass' $conflict 'NewUntitledInvalidatesOldOriginalWrites'
    if (Test-Path (Join-Path $outputPath 'Untitled.ass')) { throw 'Every-change autosave invented an untitled source file.' }
    $ssa="[Script Info]`r`nScriptType: v4.00`r`n; Independent SSA source Ω`r`n[V4 Styles]`r`nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, TertiaryColour, BackColour, Bold, Italic, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, AlphaLevel, Encoding`r`nStyle: Default,Arial,20,16777215,255,0,0,0,0,1,2,0,2,10,10,10,0,1`r`n[Events]`r`nFormat: Marked, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text`r`nDialogue: Marked=0,0:00:01.00,0:00:04.00,Default,SSAActor,0,0,0,,Independent SSA source Ω😀`r`n"
    [IO.File]::WriteAllText((Join-Path $outputPath 'non-ass.ssa'),$ssa)
    $null=Backup-Open 'non-ass.ssa'
    $s=Wait-State {param($s) !$s.loading -and $s.source -ceq 'non-ass.ssa' -and !$s.modified -and $s.events.Count -eq 1 -and $s.grid.document_ids.Count -eq 1 -and $s.owner_fields.body -ceq 'Independent SSA source Ω😀'}
    $ssaBytes=EveryChange-Bytes 'non-ass.ssa'; Text 'body' 'SSA live edit stays unsaved Ω😀'
    $s=Wait-State {param($s) $s.modified -and $s.can_undo -and $s.events.Count -eq 1 -and $s.owner_fields.body -ceq 'SSA live edit stays unsaved Ω😀'}
    $s=EveryChange-Quiet 'non-ass.ssa' $ssaBytes 'SsaDoesNotWriteOrConvert'
    if (!$s.modified -or !$s.can_undo -or $s.owner_fields.body -cne 'SSA live edit stays unsaved Ω😀') { throw 'Excluded SSA edit lost dirty history or current text.' }
    if (Test-Path (Join-Path $outputPath 'non-ass.ass')) { throw 'Every-change autosave silently converted an SSA source to ASS.' }
    Copy-Item 'tests/smoke/fixtures/gacui/preferences.ass.in' (Join-Path $outputPath 'second.ass')
    $null=Backup-Open 'second.ass'; $second=EveryChange-Bytes 'second.ass'
    $null=EveryChange-Quiet 'second.ass' $second 'LoadDoesNotWriteNewCleanDocument'
    $null=EveryChange-Quiet 'input.ass' $conflict 'LoadInvalidatesPreviousDocumentWrites'
    $null=Open-Preferences; $null=EveryChange-Form $false; Click 'accept'; $null=Wait-State {param($s) !$s.open -and !$s.options.autosave_on_every_change}
    $null=Open-Preferences; $null=EveryChange-Form $true; Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm -and $s.fields.autosaveOnEveryChange -and !$s.options.autosave_on_every_change}
    Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'; $s=Wait-State {param($s) !$s.confirm -and !$s.fields.autosaveOnEveryChange -and !$s.options.autosave_on_every_change -and !$s.fields.apply_enabled}
    $null=Backup-Capture 'every-change-restored-backup-page' 'autosaveOnEveryChange'; Click 'cancel'; $null=Wait-State {param($s) !$s.open}
    $null=EveryChange-Quiet 'second.ass' $second 'RestoreDoesNotSaveDocument'
    $script:everyChangeEvidence += [ordered]@{name='EveryChangePendingCancelApplyOkRestoreNoYes';single_key_apply=$true;default_false=$true;backup_page_images=$script:backupResults.boundaries}
    Click 'finish'
    if ($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) { throw 'Every-change fixture did not exit normally.' }
    [ordered]@{status='passed';scenario='preferences-autosave-every-change';cases=$script:everyChangeEvidence;capture_boundaries=$script:backupResults.boundaries;fresh_process_persistence='separate options E2E required'}|ConvertTo-Json -Depth 35|Set-Content (Join-Path $outputPath 'every-change-result.json') -Encoding utf8NoBOM
    $result.assertions += @($script:everyChangeEvidence.name); $result.status='passed'; $result.normal_exit=$true
}

function External-Form([bool] $Enabled) {
    $null=Select-Preview 'backup' 10 'Backup'; $s=Ensure-Target 'reloadExternalChanges'
    if ($s.fields.reloadExternalChanges -ne $Enabled) { Click 'reloadExternalChanges' }
    return Wait-State {param($s) $s.fields.reloadExternalChanges -eq $Enabled}
}
function External-Apply([bool] $Enabled) {
    $before=Wait-State {param($s) !$s.open -and !$s.confirm}; $snapshot=Autosave-Snapshot $before
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))|ConvertFrom-Json -AsHashtable
    $null=Open-Preferences; $null=External-Form $Enabled; Click 'apply'
    $s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.reload_external_changes -eq $Enabled}
    Autosave-Unchanged $s $snapshot
    $store.App.Auto.'Reload External Changes'=$Enabled
    $actual=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))|ConvertFrom-Json -AsHashtable
    if (($actual|ConvertTo-Json -Depth 100 -Compress) -cne ($store|ConvertTo-Json -Depth 100 -Compress)) { throw 'External-change Apply changed outside exactly its existing option key.' }
    Click 'cancel'; return Wait-State {param($s) !$s.open}
}
function External-Record([string] $Name, $State, $Details = @{}) {
    $file="external-$Name-state.json"; $State|ConvertTo-Json -Depth 35|Set-Content (Join-Path $outputPath $file) -Encoding utf8NoBOM
    $script:externalEvidence += [ordered]@{name=$Name;state=$file;details=$Details}
}
function External-Prompt([ValidateSet('reload','deleted','overwrite')] [string] $Kind, [bool] $Dirty = $false) {
    $s=Wait-State {param($s) $s.confirm -and $s.notification_text.Contains('Subtitle file changed') -and
        $(if ($Kind -eq 'deleted') {$s.targets.notificationOk -and $s.notification_text.Contains('deleted or moved') -and $s.notification_text.Contains('kept in memory')}
          elseif ($Kind -eq 'overwrite') {$s.targets.confirmYes -and $s.targets.confirmNo -and $s.notification_text.Contains('Saving now will') -and $s.notification_text.Contains('Continue?')}
          else {$s.targets.confirmYes -and $s.targets.confirmNo -and $s.notification_text.Contains('Do you want to reload it?')})}
    if ($Kind -eq 'reload') {
        if (!$s.notification_text.Contains('The currently loaded audio, video, timecodes, and keyframes will be kept.') -or
            ($Dirty -and !$s.notification_text.Contains('Reloading will discard the current in-memory changes.'))) { throw 'Native reload prompt lost scoped-media or dirty-discard warning.' }
    }
    return $s
}
function External-Quiet([int] $Generation, [string] $Name, [int] $Milliseconds = 900) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process; $s=Wait-State {param($s) $s.geometry_ready}
        if ($s.confirm -or $s.message_generation -ne $Generation) { throw "Unexpected repeated or self-write prompt: $Name" }
        Start-Sleep -Milliseconds 25
    } while ($deadline.Elapsed.TotalMilliseconds -lt $Milliseconds)
    External-Record $Name $s @{no_prompt=$true;message_generation=$Generation}; return $s
}
function External-Write([string] $Source, [string] $Raw, [switch] $SameMtime) {
    $path=Join-Path $outputPath $Source; $stamp=[IO.File]::GetLastWriteTimeUtc($path); $oldSize=$(if ([IO.File]::Exists($path)) {[IO.File]::ReadAllBytes($path).Length} else {-1})
    $stage=$path+'.external'; [IO.File]::WriteAllText($stage,$Raw,[Text.UTF8Encoding]::new($false))
    if ($SameMtime) {
        if ([IO.File]::ReadAllBytes($stage).Length -ne $oldSize) { throw 'Same-size external fixture must retain exact original byte length.' }
        [IO.File]::SetLastWriteTimeUtc($stage,$stamp)
    }
    if ([IO.File]::Exists($path)) { [IO.File]::Replace($stage,$path,[NullString]::Value) } else { [IO.File]::Move($stage,$path) }
    if ($SameMtime -and [IO.File]::GetLastWriteTimeUtc($path) -ne $stamp) { throw 'Same-mtime external fixture did not retain exact mtime.' }
    return EveryChange-Bytes $Source
}
function External-Events([string] $Raw) { return @($Raw -split '\r?\n'|Where-Object {$_ -match '^(Dialogue|Comment):'}) }
function External-Reloaded([string] $Source, [string[]] $Events, [string] $Name) {
    $s=Wait-State {param($s) !$s.confirm -and !$s.loading -and $s.source -ceq $Source -and !$s.modified -and !$s.can_undo -and !$s.can_redo -and !$s.draft -and ($s.events -join "`n") -ceq ($Events -join "`n")}
    External-Record $Name $s @{expected_events=$Events;clean_history=$true}; return $s
}
function External-Media($State) {
    return [ordered]@{live=$State.external_media;video=$State.video|Select-Object loaded,provider,frames,timecodes,vfr,requested,frame,phase} | ConvertTo-Json -Depth 12 -Compress
}
function External-Saved([string] $Source, [string[]] $Expected, [string] $Name, [Parameter(Mandatory)] [long] $BeforeRevision) {
    $deadline=[Diagnostics.Stopwatch]::StartNew(); $done=$false
    do {
        Check-Process
        if ([IO.File]::Exists((Join-Path $outputPath $Source))) {
            $events=External-Events (Read-SharedText (Join-Path $outputPath $Source))
            if (($events -join "`n") -ceq ($Expected -join "`n")) {$done=$true;break}
        }
        Start-Sleep -Milliseconds 25
    } while ($deadline.Elapsed.TotalSeconds -lt 8)
    if (!$done) { throw "External-change native save did not write independently expected events: $Name" }
    $s=Wait-State {param($s) $s.revision -gt $BeforeRevision -and !$s.confirm -and !$s.modified -and ($s.events -join "`n") -ceq ($Expected -join "`n")}
    Copy-Item (Join-Path $outputPath $Source) (Join-Path $outputPath "external-$Name.ass")
    External-Record $Name $s @{source=$Source;disk="external-$Name.ass";expected_events=$Expected;revision_before=$BeforeRevision;revision_after=$s.revision};return $s
}
function Run-ExternalChanges {
    $script:backupResults=[ordered]@{status='failed';groups=@();boundaries=@();copies=@();open_generations=@();native_dialogs=@()}
    $script:backupSourceOracles=@{}; $script:backupSourceSequence=0; $script:externalEvidence=@()
    $template=[IO.File]::ReadAllText((Join-Path $outputPath 'input.ass')); $script:everyChangeSource=$template
    $sourceEvents=External-Events $template
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    if (!$s.options.reload_external_changes) { throw 'Original external-change detection default must be true.' }
    $null=Backup-Open 'input.ass'; $null=Autosave-Apply $false 60 '?user/autosave'
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')); $null=Open-Preferences; $s=External-Form $false
    if (!$s.options.reload_external_changes -or [IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) { throw 'Pending external checkbox prematurely persisted.' }
    $null=Backup-Capture 'external-checkbox-pending' 'reloadExternalChanges'; Click 'cancel'; $null=Wait-State {param($s) !$s.open}
    $null=Open-Preferences; $s=Select-Preview 'backup' 10 'Backup'
    if (!$s.fields.reloadExternalChanges -or $s.fields.apply_enabled) { throw 'External checkbox Cancel/reopen kept pending false.' }
    Click 'cancel'; $null=Wait-State {param($s) !$s.open}; $null=External-Apply $false; $null=External-Apply $true
    External-Record 'ExternalCheckboxPendingCancelSingleKeyApply' $s
    $same=$template.Replace('A b,','X y,'); $null=External-Write 'input.ass' $same -SameMtime
    $s=External-Prompt 'reload'; $null=Backup-Capture 'external-clean-reload' 'confirmNo'; Click 'confirmYes'
    $s=External-Reloaded 'input.ass' (External-Events $same) 'SameSizeSameMtimeHashChangeReloadsClean'
    $null=External-Quiet $s.message_generation 'ReloadAcknowledgesExactDiskState'
    Text 'body' 'Dirty external interaction Ω😀'; Text 'actor' 'Pending actor Ω'; Text 'start' '0:00:01.37'
    $dirty=Wait-State {param($s) $s.modified -and $s.draft -and $s.owner_fields.body -ceq 'Dirty external interaction Ω😀' -and $s.owner_fields.actor -ceq 'Pending actor Ω'}
    $dirtySnapshot=Autosave-Snapshot $dirty
    $second=$same.Replace('X y,','Z q,'); $secondBytes=External-Write 'input.ass' $second
    $s=External-Prompt 'reload' $true; $null=Backup-Capture 'external-dirty-reload' 'confirmNo'; Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm}; Autosave-Unchanged $s $dirtySnapshot; External-Record 'DirtyReloadNoPreservesDraftCaretAndHistory' $s
    $null=External-Quiet $s.message_generation 'ReloadNoAcknowledgesSameHashOnce'
    $null=Open-Preferences; $null=External-Form $true
    $third=$second.Replace('Z q,','P r,'); $null=External-Write 'input.ass' $third
    Key 'reloadExternalChanges' 'F11'
    $deadline=[Diagnostics.Stopwatch]::StartNew(); do {
        $s=Wait-State {param($s) $s.open}; if ($s.confirm) { throw 'External reload prompted while Preferences modal owned input.' }; Autosave-Unchanged $s $dirtySnapshot
        Start-Sleep -Milliseconds 25
    } while ($deadline.Elapsed.TotalMilliseconds -lt 650)
    Click 'cancel'; $s=External-Prompt 'reload' $true; Click 'confirmYes'
    $s=External-Reloaded 'input.ass' (External-Events $third) 'ModalDefersAndSameValueNotificationDoesNotRebaseline'
    $null=External-Quiet $s.message_generation 'NewDiskHashPromptsAfterPriorNo'
    $s=Time-Preference; if($s.options.time_edit_overwrite) { Click 'timeEditOverwrite'; Click 'apply'; $null=Wait-State {param($s) !$s.options.time_edit_overwrite -and !$s.fields.apply_enabled} }; Click 'cancel'; $null=Wait-State {param($s) !$s.open}
    Text 'layer' '-'; Text 'start' 'invalid timing'; $s=Wait-State {param($s) $s.draft -and $s.owner_fields.layer -ceq '-' -and $s.owner_fields.start -ceq 'invalid timing'}
    $invalid=Autosave-Snapshot $s; $generation=$s.message_generation
    $fourth=$third.Replace('P r,','R t,'); $null=External-Write 'input.ass' $fourth
    $s=External-Quiet $generation 'InvalidTimingAndMetadataDeferExternalPrompt'; Autosave-Unchanged $s $invalid
    Key 'body' 'Ctrl+Shift+D'; $null=Wait-State {param($s) !$s.draft}; $null=External-Prompt 'reload'; Click 'confirmYes'
    $s=External-Reloaded 'input.ass' (External-Events $fourth) 'DeferredInvalidInputPromptsOnlyAfterExplicitDiscard'
    $third=$fourth
    $s=Time-Preference; if(!$s.options.time_edit_overwrite) { Click 'timeEditOverwrite'; Click 'apply'; $null=Wait-State {param($s) $s.options.time_edit_overwrite -and !$s.fields.apply_enabled} }; Click 'cancel'; $null=Wait-State {param($s) !$s.open}
    Frame-Menu 'dummyOpen'; $null=Wait-State {param($s) $s.video.dummy_open}
    foreach ($entry in @(@('dummywidth','640'),@('dummyheight','360'),@('dummyfps','25'),@('dummyframes','80'))) { Text $entry[0] $entry[1] }
    $null=Wait-State {param($s) $s.dummy_fields.accept_enabled}; Click 'dummyaccept'; $null=Wait-State {param($s) $s.video.loaded -and !$s.video.opening -and $s.video.drawn}
    Click 'externalAudioBlank'; $null=Wait-State {param($s) $s.external_media.audio_loaded -and !$s.external_media.audio_opening}
    [IO.File]::WriteAllText((Join-Path $outputPath 'external-tc.txt'),"# timecode format v2`n0`n40`n85`n130`n180`n")
    Click 'externalTimecodes'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading}; Text 'fileName' ([IO.Path]::GetFullPath('external-tc.txt',$outputPath)); Click 'fileAccept'
    $null=Wait-State {param($s) !$s.file_open -and $s.video.timecodes -ceq 'external-tc.txt' -and $s.video.vfr}
    [IO.File]::WriteAllText((Join-Path $outputPath 'external-kf.txt'),"# keyframe format v1`nfps 25`n0`n2`n4`n")
    Click 'externalKeyframes'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading}; Text 'fileName' ([IO.Path]::GetFullPath('external-kf.txt',$outputPath)); Click 'fileAccept'
    $s=Wait-State {param($s) !$s.file_open -and $s.external_media.keyframes_path.EndsWith('external-kf.txt')}
    $beforeMediaSaveRevision=$s.revision; $beforeMediaSaveEvents=External-Events $third
    Click 'manualSave'; $s=Wait-State {param($s) $s.revision -gt $beforeMediaSaveRevision -and !$s.modified -and !$s.confirm -and ($s.events -join "`n") -ceq ($beforeMediaSaveEvents -join "`n")}
    $mediaSource=Read-SharedText (Join-Path $outputPath 'input.ass')
    if(((External-Events $mediaSource) -join "`n") -cne ($beforeMediaSaveEvents -join "`n")){throw 'Completed clean manual save did not write the exact current subtitle events before the next external replacement.'}
    $expectedSavedMedia=[ordered]@{'Audio File'=$s.external_media.audio_path;'Video File'=$s.external_media.video_path;'Timecodes File'='external-tc.txt';'Keyframes File'='external-kf.txt'}
    foreach($label in $expectedSavedMedia.Keys) {
        $matching=@($mediaSource -split '\r?\n'|Where-Object {$_.StartsWith($label+': ')})
        if($matching.Count -ne 1 -or $matching[0].Substring($label.Length+2) -cne $expectedSavedMedia[$label]){throw 'Completed clean manual save did not write each exact current media reference before the next external replacement.'}
    }
    Copy-Item (Join-Path $outputPath 'input.ass') (Join-Path $outputPath 'external-clean-manual-media-baseline.ass')
    External-Record 'CleanManualSaveCompletesBeforeNextExternalWrite' $s @{revision_before=$beforeMediaSaveRevision;revision_after=$s.revision;expected_events=$beforeMediaSaveEvents;media_references=$expectedSavedMedia;disk='external-clean-manual-media-baseline.ass'}
    $media=External-Media $s
    [IO.File]::WriteAllText((Join-Path $outputPath 'disk-only-tc.txt'),"# timecode format v2`n"+(@(0..79|ForEach-Object {$_*35}) -join "`n")+"`n")
    [IO.File]::WriteAllText((Join-Path $outputPath 'disk-only-kf.txt'),"# keyframe format v1`nfps 25`n1`n3`n5`n")
    $externalMediaReferences=[ordered]@{audio='disk-only-audio.wav';video='disk-only-video.mkv';timecodes='disk-only-tc.txt';keyframes='disk-only-kf.txt'}
    $mediaRows=@($mediaSource.Replace('R t,','M n,').Replace('PlayResX: 1280','PlayResX: 1440') -split '\r?\n'|Where-Object {$_ -notmatch '^(Audio File|Video File|Timecodes File|Keyframes File):'})
    $mediaExternal=($mediaRows -join "`n")+"`n[Aegisub Project Garbage]`nAudio File: $($externalMediaReferences.audio)`nVideo File: $($externalMediaReferences.video)`nTimecodes File: $($externalMediaReferences.timecodes)`nKeyframes File: $($externalMediaReferences.keyframes)`n"
    $null=External-Write 'input.ass' $mediaExternal; $null=External-Prompt 'reload'; Click 'confirmYes'
    $s=External-Reloaded 'input.ass' (External-Events $mediaExternal) 'ReloadUpdatesDiskScriptPreservesLiveMediaAndTimelines'
    if ((External-Media $s) -cne $media) { throw 'External subtitle reload reopened or changed live audio/video/timecodes/keyframes.' }
    foreach($name in $externalMediaReferences.Keys) {
        if($s.project_references.$name -cne $externalMediaReferences[$name]){throw 'External reload did not adopt independently different media references from the disk document.'}
    }
    if($s.external_media.audio_path -ceq $externalMediaReferences.audio -or $s.external_media.video_path -ceq $externalMediaReferences.video -or $s.video.timecodes -ceq $externalMediaReferences.timecodes -or $s.external_media.keyframes_path.EndsWith($externalMediaReferences.keyframes)){throw 'Disk-only linked media was loaded instead of retaining existing actual media sessions.'}
    $s|ConvertTo-Json -Depth 35|Set-Content (Join-Path $outputPath 'external-disk-media-references-adopted-state.json') -Encoding utf8NoBOM
    [ordered]@{case='ReloadUpdatesDiskScriptPreservesLiveMediaAndTimelines';new_disk_references=$externalMediaReferences;new_document_references=$s.project_references;old_actual_media=($media|ConvertFrom-Json);actual_media_after=((External-Media $s)|ConvertFrom-Json);disk_property_references_adopted=$true;actual_sessions_and_video_seek_unchanged=$true}|ConvertTo-Json -Depth 35|Set-Content (Join-Path $outputPath 'external-disk-media-references-oracle.json') -Encoding utf8NoBOM
    if ($s.script_info.play_res_x -ne 1440) { throw 'Independent changed script info was not written.' }
    $largeEvents=@(for($row=0;$row -lt 45;$row++) {
        $start='0:00:'+([string]$row).PadLeft(2,'0')+'.00'; $end='0:00:'+([string]($row+2)).PadLeft(2,'0')+'.00'
        "Dialogue: $($row%3),$start,$end,Default,ReloadActor$row,12,23,34,reloaded,External viewport row $row Ω😀, complete source metadata"
    })
    $header=$mediaExternal.Substring(0,$mediaExternal.IndexOf('[Events]'))
    $eventFormat=@($mediaExternal -split '\r?\n'|Where-Object {$_.StartsWith('Format: Layer,')})[0]
    if(!$eventFormat){throw 'Independent external grid fixture needs the source event Format line.'}
    $large=$header+"[Events]`n"+$eventFormat+"`n"+($largeEvents -join "`n")+"`n[Aegisub Project Garbage]`nActive Line: 15`nScroll Position: 10`nVideo Position: 70`n"
    $mediaBeforeLarge=External-Media $s; $null=External-Write 'input.ass' $large; $null=External-Prompt 'reload'; Click 'confirmYes'
    $s=External-Reloaded 'input.ass' $largeEvents 'ExternalReloadAdoptsComplete45RowDiskScript'
    $s=Wait-State {param($s) $s.active -eq 15 -and $s.anchor -eq 15 -and ($s.grid.selected -join ',') -ceq '15' -and $s.grid.first -eq 10 -and $s.grid.document_ids.Count -eq 45}
    if((External-Media $s) -cne $mediaBeforeLarge){throw 'External reload applied disk Video Position or sought after restoring active row instead of keeping live media.'}
    $null=Backup-Capture 'external-disk-active15-scroll10' 'body'; External-Record 'ExternalReloadRestoresDiskActiveAndScrollWithoutVideoSeek' $s @{active_row=15;scroll_position=10;expected_events=$largeEvents;video_requested=$s.video.requested;video_displayed=$s.video.frame}
    $restoredSmall=$mediaExternal+"`n[Aegisub Project Garbage]`nActive Line: 0`nScroll Position: 0`n"
    $null=External-Write 'input.ass' $restoredSmall; $null=External-Prompt 'reload'; Click 'confirmYes'
    $s=External-Reloaded 'input.ass' (External-Events $mediaExternal) 'ExternalReloadRestoresSmallDiskBaselineForFollowingSaveCases'
    $s=Wait-State {param($s) $s.active -eq 0 -and ($s.grid.selected -join ',') -ceq '0' -and $s.grid.first -eq 0}
    if((External-Media $s) -cne $mediaBeforeLarge){throw 'Restoring small disk source changed live media or video seek state.'}
    $setupOwner=Autosave-Snapshot $s; $setupMedia=External-Media $s
    $setupBefore=Read-SharedText (Join-Path $outputPath 'profile/user/config.json'); [IO.File]::WriteAllText((Join-Path $outputPath 'external-media-setup-config-before-flush.json'),$setupBefore)
    $null=Open-Preferences; $s=Wait-State {param($s) $s.open -and $s.fields.accept_enabled -and !$s.fields.apply_enabled}; Autosave-Unchanged $s $setupOwner
    Click 'accept'; $s=Wait-State {param($s) !$s.open}; Autosave-Unchanged $s $setupOwner
    if((External-Media $s) -cne $setupMedia){throw 'Explicit Preferences OK baseline commit changed actual media or document UI state.'}
    $setupAfter=Read-SharedText (Join-Path $outputPath 'profile/user/config.json'); [IO.File]::WriteAllText((Join-Path $outputPath 'external-media-setup-config-after-flush.json'),$setupAfter)
    $setupExpected=$setupBefore|ConvertFrom-Json -AsHashtable
    $setupExpected.Video.Dummy.FPS=[double]25; $setupExpected.Video.Dummy.Last.Width=640; $setupExpected.Video.Dummy.Last.Height=360; $setupExpected.Video.Dummy.Last.Length=80
    $setupExpected.Path.Last.Timecodes=[IO.Path]::GetDirectoryName([IO.Path]::GetFullPath('external-tc.txt',$outputPath))
    $setupExpected.Path.Last.Keyframes=[IO.Path]::GetDirectoryName([IO.Path]::GetFullPath('external-kf.txt',$outputPath))
    $setupExpected|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'external-media-setup-config-expected.json') -Encoding utf8NoBOM
    if(($setupAfter|ConvertFrom-Json -AsHashtable|ConvertTo-Json -Depth 100 -Compress) -cne ($setupExpected|ConvertTo-Json -Depth 100 -Compress)){throw 'Native media setup baseline commit persisted options beyond the four exact Dummy parameters and the two native import parent directories.'}
    External-Record 'NativeMediaSetupPreferencesOkFlushesBeforeSingleKeyAssertions' $s @{config_before='external-media-setup-config-before-flush.json';config_after='external-media-setup-config-after-flush.json';config_expected='external-media-setup-config-expected.json';expected_fps=[double]25;expected_width=640;expected_height=360;expected_length=80;expected_last_timecodes=$setupExpected.Path.Last.Timecodes;expected_last_keyframes=$setupExpected.Path.Last.Keyframes;document_and_media_unchanged=$true}
    $s=EveryChange-Apply $true; $beforeSaveRevision=$s.revision; Text 'body' 'Self automatic write Ω😀'
    $autoExpected=External-Events $mediaExternal; $autoExpected[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Self automatic write Ω😀'
    $s=External-Saved 'input.ass' $autoExpected 'AutomaticSaveSelfWriteIsClean' $beforeSaveRevision
    if($s.project_references.audio -cne $s.external_media.audio_path -or $s.project_references.video -cne $s.external_media.video_path -or $s.project_references.timecodes -cne 'external-tc.txt' -or $s.project_references.keyframes -cne 'external-kf.txt'){throw 'Automatic save preparation did not refresh disk-only document references from retained actual media.'}
    $null=External-Quiet $s.message_generation 'AutomaticSaveDoesNotPromptItself'
    $null=EveryChange-Apply $false; Text 'body' 'Manual memory dirty Ω😀'; $null=Wait-State {param($s) $s.modified}
    $author=$template.Replace('A b,','C d,'); $authorBytes=External-Write 'input.ass' $author
    $null=External-Prompt 'reload' $true; Click 'confirmNo'; $null=Wait-State {param($s) !$s.confirm}
    Click 'manualSave'; $s=External-Prompt 'overwrite'; $null=Backup-Capture 'external-overwrite-manual' 'confirmNo'; Click 'confirmNo'; $s=Wait-State {param($s) !$s.confirm}
    if (!$s.modified -or (EveryChange-Bytes 'input.ass') -cne $authorBytes) { throw 'Declined manual overwrite changed external bytes or dirty checkpoint.' }
    External-Record 'ManualOverwriteNoPreservesExternalAuthor' $s
    Click 'manualSave'; $s=External-Prompt 'overwrite'; $null=Backup-Capture 'external-manual-confirmation-race' 'confirmYes'
    $manualRaceAuthor=$template.Replace('A b,','J k,'); $manualRaceBytes=External-Write 'input.ass' $manualRaceAuthor
    Click 'confirmYes'
    $s=Wait-State {param($s) $s.confirm -and $s.targets.notificationOk -and $s.notification_text.Contains('The subtitle file changed while the save was pending; no file was written')}
    $manualExpected=@($autoExpected); $manualExpected[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Manual memory dirty Ω😀'
    if(!$s.modified -or !$s.can_undo -or ($s.events -join "`n") -cne ($manualExpected -join "`n") -or (EveryChange-Bytes 'input.ass') -cne $manualRaceBytes){throw 'Manual confirmation authorized a later external write or changed complete dirty memory/history.'}
    Copy-Item (Join-Path $outputPath 'input.ass') (Join-Path $outputPath 'external-manual-confirmation-new-author.ass')
    $null=Backup-Capture 'external-manual-confirmation-race-error' 'notificationOk'; External-Record 'ManualOverwriteModalSecondChangeRetainsNewAuthorAndDirty' $s @{author='external-manual-confirmation-new-author.ass';expected_events=$manualExpected;write_refused=$true}
    Click 'notificationOk'; $null=External-Prompt 'reload' $true; Click 'confirmNo'; $s=Wait-State {param($s) !$s.confirm}
    if((EveryChange-Bytes 'input.ass') -cne $manualRaceBytes -or !$s.modified){throw 'Post-race reload No lost new external author or dirty memory.'}
    Click 'manualSave'; $s=External-Prompt 'overwrite'; $beforeSaveRevision=$s.revision; Click 'confirmYes'
    $manualExpected=@($autoExpected); $manualExpected[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Manual memory dirty Ω😀'
    $s=External-Saved 'input.ass' $manualExpected 'ManualOverwriteYesSavesCurrentMemory' $beforeSaveRevision; $null=External-Quiet $s.message_generation 'ManualSaveDoesNotPromptItself'
    $null=EveryChange-Apply $true; $null=Open-Preferences; $null=External-Form $true
    $autoAuthor=$template.Replace('A b,','E f,'); $autoAuthorBytes=External-Write 'input.ass' $autoAuthor
    Click 'cancel'; $null=External-Prompt 'reload'; Click 'confirmNo'; $null=Wait-State {param($s) !$s.confirm}
    Text 'body' 'Automatic declined overwrite Ω😀'; $null=External-Prompt 'overwrite'; $null=Backup-Capture 'external-overwrite-automatic' 'confirmNo'; Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm -and $s.modified -and $s.owner_fields.body -ceq 'Automatic declined overwrite Ω😀'}
    if ((EveryChange-Bytes 'input.ass') -cne $autoAuthorBytes) { throw 'Declined automatic overwrite changed external author bytes.' }
    External-Record 'AutomaticOverwriteNoPreservesExternalAuthorAndDirty' $s
    Text 'body' 'Automatic racing overwrite Ω😀'; $s=External-Prompt 'overwrite'; $null=Backup-Capture 'external-automatic-confirmation-race' 'confirmYes'
    $automaticRaceAuthor=$template.Replace('A b,','N o,'); $automaticRaceBytes=External-Write 'input.ass' $automaticRaceAuthor
    Click 'confirmYes'
    $s=Wait-State {param($s) $s.modified -and $s.editor.status.Contains('Save on every change failed: The subtitle file changed while the save was pending; no file was written')}
    $automaticRaceEvents=@($manualExpected); $automaticRaceEvents[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Automatic racing overwrite Ω😀'
    if(!$s.can_undo -or ($s.events -join "`n") -cne ($automaticRaceEvents -join "`n") -or (EveryChange-Bytes 'input.ass') -cne $automaticRaceBytes){throw 'Automatic confirmation authorized a later external write or lost complete dirty snapshot/history.'}
    Copy-Item (Join-Path $outputPath 'input.ass') (Join-Path $outputPath 'external-automatic-confirmation-new-author.ass')
    External-Record 'AutomaticOverwriteModalSecondChangeRetainsNewAuthorAndDirty' $s @{author='external-automatic-confirmation-new-author.ass';expected_events=$automaticRaceEvents;write_refused=$true;status=$s.editor.status}
    $null=External-Prompt 'reload' $true; $null=Backup-Capture 'external-automatic-confirmation-race-reload' 'confirmNo'; Click 'confirmNo'; $s=Wait-State {param($s) !$s.confirm}
    if((EveryChange-Bytes 'input.ass') -cne $automaticRaceBytes -or !$s.modified){throw 'Automatic post-race reload No lost new author or dirty snapshot.'}
    $beforeSaveRevision=$s.revision; Text 'body' 'Automatic accepted overwrite Ω😀'; $null=External-Prompt 'overwrite'; Click 'confirmYes'
    $autoExpected=@($manualExpected); $autoExpected[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Automatic accepted overwrite Ω😀'
    $s=External-Saved 'input.ass' $autoExpected 'AutomaticOverwriteYesSavesExactSnapshot' $beforeSaveRevision; $null=External-Quiet $s.message_generation 'OverwriteAcceptedSelfWriteNoReload'
    $null=EveryChange-Apply $false; [IO.File]::Move((Join-Path $outputPath 'input.ass'),(Join-Path $outputPath 'moved-source.ass'))
    $s=External-Prompt 'deleted'; $null=Backup-Capture 'external-deleted-warning' 'notificationOk'; Click 'notificationOk'; $s=Wait-State {param($s) !$s.confirm -and $s.modified}
    if (($s.events -join "`n") -cne ($autoExpected -join "`n")) { throw 'Deleted-file warning lost complete in-memory subtitles.' }
    External-Record 'MovedFileWarnsOnceKeepsDirtyMemory' $s; $null=External-Quiet $s.message_generation 'MovedFileSameMissingStateDoesNotRepeat'
    Click 'manualSave'; $null=External-Prompt 'overwrite'; Click 'confirmNo'; $s=Wait-State {param($s) !$s.confirm -and $s.modified}
    if (Test-Path (Join-Path $outputPath 'input.ass')) { throw 'Declined recreate invented deleted subtitle source.' }
    External-Record 'RecreateNoKeepsMissingFileAndDirtyMemory' $s
    Click 'manualSave'; $s=External-Prompt 'overwrite'; $beforeSaveRevision=$s.revision; Click 'confirmYes'; $s=External-Saved 'input.ass' $autoExpected 'RecreateYesRestoresExactMemory' $beforeSaveRevision; $null=External-Quiet $s.message_generation 'RecreatedSelfWriteDoesNotReload'
    $null=External-Apply $false; $disabledAuthor=$template.Replace('A b,','G h,'); $null=External-Write 'input.ass' $disabledAuthor
    $s=External-Quiet $s.message_generation 'DisabledDetectionDoesNotPromptExternalChange'
    Text 'body' 'Disabled guard permits manual overwrite Ω😀'; $s=Wait-State {param($s) $s.modified}; $beforeSaveRevision=$s.revision; Click 'manualSave'
    $disabledExpected=@($autoExpected); $disabledExpected[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Disabled guard permits manual overwrite Ω😀'
    $s=External-Saved 'input.ass' $disabledExpected 'DisabledDetectionPermitsManualOverwriteWithoutPrompt' $beforeSaveRevision
    $s=EveryChange-Apply $true; $beforeSaveRevision=$s.revision; $null=External-Write 'input.ass' $template; Text 'body' 'Disabled guard permits automatic overwrite Ω😀'
    $disabledExpected[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Disabled guard permits automatic overwrite Ω😀'
    $s=External-Saved 'input.ass' $disabledExpected 'DisabledDetectionPermitsAutomaticWriteWithoutPrompt' $beforeSaveRevision; $null=External-Quiet $s.message_generation 'DisabledAutomaticOverwriteRemainsPromptFree'; $null=EveryChange-Apply $false
    $enableBaseline=$template.Replace('A b,','I j,'); $null=External-Write 'input.ass' $enableBaseline
    $s=External-Apply $true; $null=External-Quiet $s.message_generation 'EnableUsesThenCurrentDiskBaseline'
    $enableChange=$enableBaseline.Replace('I j,','K l,'); $null=External-Write 'input.ass' $enableChange; $null=External-Prompt 'reload'; Click 'confirmYes'
    $s=External-Reloaded 'input.ass' (External-Events $enableChange) 'NewChangeAfterEnablePromptsAndReloads'
    $oldBytes=EveryChange-Bytes 'input.ass'; Click 'externalSaveAs'; $s=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.file_default_extension -ceq 'ass'}
    $expectedSaveAs=[IO.Path]::GetFullPath('renamed.ass',$outputPath)
    if(![string]::Equals([IO.Path]::GetFullPath($s.file_folder),[IO.Path]::GetFullPath($outputPath),[StringComparison]::OrdinalIgnoreCase)){throw 'Native SaveAs folder must equal the independently expected artifact destination directory.'}
    $saveAsReturnedBefore=$s.file_returned; Text 'fileName' 'renamed.ass'
    $s=Wait-State {param($s) $s.file_open -and $s.file_text -ceq 'renamed.ass' -and $s.file_parsed_names.Count -eq 1 -and $s.file_parsed_names[0] -ceq 'renamed.ass' -and $s.file_accept_enabled -and $s.file_accept_visually_enabled}
    if(![string]::Equals([IO.Path]::GetFullPath($s.file_parsed_names[0],$s.file_folder),$expectedSaveAs,[StringComparison]::OrdinalIgnoreCase)){throw 'Native SaveAs basename parsing resolves to an unexpected full output destination.'}
    External-Record 'SaveAsNativeBasenameResolvesExactOutputDestination' $s @{expected_relative_destination='renamed.ass';parsed_basename='renamed.ass';folder_is_artifact_directory=$true;native_accept_enabled=$true}
    Click 'fileAccept'; $s=Wait-State {param($s) !$s.file_open -and !$s.confirm -and $s.file_returned -eq ($saveAsReturnedBefore+1) -and $s.source -ceq 'renamed.ass' -and !$s.modified -and $s.file_names.Count -eq 1 -and $s.file_names[0] -ceq 'renamed.ass'}
    if(![IO.File]::Exists($expectedSaveAs) -or ((External-Events (Read-SharedText $expectedSaveAs)) -join "`n") -cne ((External-Events $enableChange) -join "`n")){throw 'Native SaveAs did not publish the exact independently expected ASS events at its verified destination.'}
    $newBytes=EveryChange-Bytes 'renamed.ass'; $null=External-Write 'input.ass' $template; $s=External-Quiet $s.message_generation 'SaveAsStopsWatchingPreviousTarget'
    if ((EveryChange-Bytes 'renamed.ass') -cne $newBytes) { throw 'Old-target external change rewrote SaveAs document.' }
    $renamedRaw=[IO.File]::ReadAllText((Join-Path $outputPath 'renamed.ass')); $null=External-Write 'renamed.ass' ($renamedRaw.Replace('K l,','Q s,'))
    $null=External-Prompt 'reload'; Click 'confirmNo'; $null=Wait-State {param($s) !$s.confirm}
    $beforeNewRevision=$s.revision; Click 'newDocument'
    $s=Wait-State {param($s) !$s.source -and $s.revision -gt $beforeNewRevision -and !$s.loading -and $s.confirm -and
        $s.notification_text -ceq "(Un)Load files?`nNo`nYes`nDo you want to load/unload the associated files?`n`nUnload audio`nUnload video`nUnload timecodes`nUnload keyframes`n" -and $s.targets.confirmNo -and $s.targets.confirmYes}
    External-Record 'NewAssociatedFilesQuestionDeclinedBeforeWatcherOracle' $s @{native_title='(Un)Load files?';question='Do you want to load/unload the associated files?';requested_unloads=@('audio','video','timecodes','keyframes');response='No'}
    Click 'confirmNo'; $s=Wait-State {param($s) !$s.source -and $s.revision -gt $beforeNewRevision -and !$s.confirm -and !$s.loading}; $newGeneration=$s.message_generation
    $null=External-Write 'renamed.ass' $template; $s=External-Quiet $newGeneration 'NewRetiresPreviousWatchResult'
    Copy-Item 'tests/smoke/fixtures/gacui/preferences.ass.in' (Join-Path $outputPath 'replacement.ass'); $beforeLoadRevision=$s.revision
    $null=Backup-OpenPicker 'replacement.ass'
    $s=Wait-State {param($s) $s.source -ceq 'replacement.ass' -and $s.revision -gt $beforeLoadRevision -and !$s.loading -and $s.confirm -and
        $s.notification_text -ceq "(Un)Load files?`nNo`nYes`nDo you want to load/unload the associated files?`n`nUnload audio`nUnload video`nUnload timecodes`nUnload keyframes`n" -and $s.targets.confirmNo -and $s.targets.confirmYes}
    External-Record 'LoadAssociatedFilesQuestionDeclinedBeforeWatcherOracle' $s @{native_title='(Un)Load files?';question='Do you want to load/unload the associated files?';requested_unloads=@('audio','video','timecodes','keyframes');response='No'}
    Click 'confirmNo'; $s=Wait-State {param($s) $s.source -ceq 'replacement.ass' -and $s.revision -gt $beforeLoadRevision -and !$s.confirm -and !$s.loading -and $s.loaded -and !$s.modified -and !$s.draft -and $s.active -eq 0 -and ($s.events -join "`n") -ceq ((External-Events $template) -join "`n")}; $generation=$s.message_generation
    $null=External-Write 'renamed.ass' $enableChange; $s=External-Quiet $generation 'LoadRetiresPreviousTargetWatch'
    $null=Open-Preferences; $null=External-Form $false; Click 'accept'; $null=Wait-State {param($s) !$s.open -and !$s.options.reload_external_changes}
    $null=Open-Preferences; $null=External-Form $true; Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'; $s=Wait-State {param($s) !$s.confirm -and !$s.options.reload_external_changes -and $s.fields.reloadExternalChanges}
    Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'; $s=Wait-State {param($s) !$s.confirm -and $s.options.reload_external_changes -and $s.fields.reloadExternalChanges -and !$s.fields.apply_enabled}
    $null=Backup-Capture 'external-checkbox-restored' 'reloadExternalChanges'; Click 'cancel'; $s=Wait-State {param($s) !$s.open}; External-Record 'ExternalCheckboxOkRestoreNoYesDefaultsTrue' $s
    Click 'finish'; if ($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) { throw 'External-change fixture did not exit normally.' }
    [ordered]@{status='passed';scenario='preferences-external-changes';cases=$script:externalEvidence;captures=$script:backupResults.boundaries}|ConvertTo-Json -Depth 35|Set-Content (Join-Path $outputPath 'external-results.json') -Encoding utf8NoBOM
    $result.assertions += @($script:externalEvidence.name); $result.status='passed'; $result.normal_exit=$true
}

function Run-Autosave {
    $script:backupResults=[ordered]@{status='failed';groups=@();boundaries=@();copies=@();open_generations=@();native_dialogs=@()}
    $script:backupSourceOracles=@{}; $script:backupSourceSequence=0
    $script:autosaveSource=[IO.File]::ReadAllText((Join-Path $outputPath 'input.ass'))
    $independentSourceFormats=@($script:autosaveSource -split '\r?\n' | Where-Object { $_.StartsWith('Format:') })
    if ($independentSourceFormats.Count -ne 2) { throw 'Independent source fixture must define exactly style and event Format lines.' }
    $sourceBytes=[IO.File]::ReadAllBytes((Join-Path $outputPath 'input.ass'))
    $originalEvents=@($script:autosaveSource -split '\r?\n' | Where-Object {$_ -match '^(Dialogue|Comment):'})
    try {
        $initial=Wait-State {param($s) !$s.open -and $s.geometry_ready}
        if (!$initial.options.autosave_enabled -or $initial.options.autosave_interval -ne 60 -or $initial.options.autosave_path -cne '?user/autosave') { throw 'Autosave defaults differ from true / 60 / ?user/autosave.' }
        $null=Backup-Open 'input.ass'
        $directory=Join-Path $outputPath 'profile/user/recovery-one'
        $clean=Autosave-Apply $true 1 '?user/recovery-one'
        $null=Autosave-Quiet $directory 0 (Autosave-Snapshot $clean)
        $null=Autosave-Apply $false 1 '?user/recovery-one'
        Text 'body' 'Recovery Ω😀, dirty text and comma!'
        $s=Wait-State {param($s) $s.modified -and $s.can_undo -and $s.owner_fields.body -ceq 'Recovery Ω😀, dirty text and comma!'}
        $snapshot=Autosave-Snapshot $s; $store=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
        $null=Autosave-Quiet $directory 0 $snapshot
        $null=Open-Preferences; $s=Autosave-Form $true '1' '?user/pending-recovery'
        $session.SelectPreferences();$autosaveWindow=$session.Windows()[0].Bounds
        $autosaveHeight=$autosaveWindow.Bottom-$autosaveWindow.Top
        $session.Resize(520,$autosaveHeight)
        $s=Wait-State {param($s) $s.open -and $s.layout_ready -and $s.layout.client_width -eq 520 -and $s.fields.autosaveInterval -ceq '1' -and $s.fields.autosavePath -ceq '?user/pending-recovery'}
        $narrowGeometry=[ordered]@{client_width=$s.layout.client_width;client_height=$s.layout.client_height;viewport=$s.layout.viewport.bounds;controls=[ordered]@{};footer=[ordered]@{}}
        foreach($name in @('autosaveEnabled','autosaveInterval','autosaveUp','autosaveDown','autosavePath','chooseAutosavePath','autosaveOnEveryChange')) {
            $s=Ensure-Target $name;$bounds=$s.targets.$name.bounds
            if(!$bounds -or $bounds.x2 -le $bounds.x1 -or $bounds.y2 -le $bounds.y1 -or !(Contains-Bounds $s.layout.viewport.bounds $bounds)) {throw 'Narrow autosave controls must remain fully reachable within their actual page viewport.'}
            $narrowGeometry.controls[$name]=$bounds
        }
        if([Math]::Abs($s.targets.autosaveInterval.bounds.x1-$s.targets.autosavePath.bounds.x1) -gt 1) {throw 'Narrow autosave interval and path editors must retain their actual left alignment.'}
        foreach($name in @('restore','accept','cancel','apply','help')) {
            $bounds=$s.targets.$name.bounds
            if(!$bounds -or $bounds.x2 -le $bounds.x1 -or $bounds.y2 -le $bounds.y1 -or $bounds.x1 -lt 0 -or $bounds.x2 -gt $s.layout.client_width -or $bounds.y1 -lt $s.layout.viewport.bounds.y2 -or $bounds.y2 -gt $s.layout.client_height) {throw 'Narrow autosave footer controls must remain reachable below the actual page viewport.'}
            $narrowGeometry.footer[$name]=$bounds
        }
        $narrowGeometry | ConvertTo-Json -Depth 6 | Set-Content (Join-Path $outputPath 'autosave-narrow-form-geometry.json') -Encoding utf8NoBOM
        $null=Backup-Capture 'autosave-narrow-enabled-form' 'autosaveEnabled'
        $session.Resize(650,$autosaveHeight)
        $s=Wait-State {param($s) $s.open -and $s.layout_ready -and $s.layout.client_width -eq 650 -and $s.fields.autosaveInterval -ceq '1' -and $s.fields.autosavePath -ceq '?user/pending-recovery'}
        $intervalBounds=$s.targets.autosaveInterval.bounds; $pathBounds=$s.targets.autosavePath.bounds
        $intervalWidth=$intervalBounds.x2-$intervalBounds.x1; $pathWidth=$pathBounds.x2-$pathBounds.x1
        [ordered]@{interval_editor=$intervalBounds;path_editor=$pathBounds;interval_width=$intervalWidth;path_width=$pathWidth;left_difference=[Math]::Abs($intervalBounds.x1-$pathBounds.x1)} |
            ConvertTo-Json -Depth 5 | Set-Content (Join-Path $outputPath 'autosave-enabled-form-geometry.json') -Encoding utf8NoBOM
        if (!$intervalBounds -or !$pathBounds -or $intervalWidth -le 0 -or $pathWidth -le 0 -or
            $intervalBounds.y2 -le $intervalBounds.y1 -or $pathBounds.y2 -le $pathBounds.y1 -or
            [Math]::Abs($intervalBounds.x1-$pathBounds.x1) -gt 1 -or $intervalWidth -ge (0.8*$pathWidth)) {
            throw 'Actual native autosave interval editor must share the path left edge within one pixel and remain distinctly narrower than the path editor.'
        }
        $null=Backup-Capture 'autosave-enabled-form' 'autosaveEnabled'
        if ($s.fields.autosaveMinimum -ne 1 -or $s.fields.autosaveMaximum -ne 2147483) { throw 'Autosave actual NumericSpinner does not expose timer-safe limits.' }
        foreach ($invalid in @('0','2147484','bad')) {
            Text 'autosaveInterval' $invalid
            $s=Wait-State {param($s) !$s.fields.autosaveValid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
            Autosave-Unchanged $s $snapshot
        }
        Text 'autosaveInterval' '2147483'; $null=Wait-State {param($s) $s.fields.autosaveValid}; Text 'autosaveInterval' '1'
        Click 'autosaveUp'; $null=Wait-State {param($s) $s.fields.autosaveInterval -ceq '2'}; Click 'autosaveDown'; $null=Wait-State {param($s) $s.fields.autosaveInterval -ceq '1'}
        Click 'chooseAutosavePath'; $shell=Backup-FindShell 'Preferences'; Backup-CaptureShell $shell 'autosave-cancel'; Backup-NativeClick $shell 2
        $null=Wait-State {param($s) $s.open -and $s.layout_ready -and $s.fields.autosavePath -ceq '?user/pending-recovery'}
        $browse=Join-Path $outputPath 'native-recovery'; $null=New-Item -ItemType Directory -Path $browse
        Click 'chooseAutosavePath'; $shell=Backup-FindShell 'Preferences'
        [AttachmentShellInput]::TypePath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.edit.Handle,$browse)
        Backup-CaptureShell $shell 'autosave-accept'; Backup-NativeClick $shell 1
        $s=Wait-State {param($s) $s.fields.autosavePath -ceq $browse -and $s.fields.apply_enabled}; Autosave-Unchanged $s $snapshot
        if ($s.options.autosave_enabled -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store) { throw 'Pending/native autosave form prematurely persisted options.' }
        Click 'cancel'; $null=Wait-State {param($s) !$s.open}; $null=Open-Preferences; $s=Select-Preview 'backup' 10 'Backup'
        if ($s.fields.autosaveEnabled -or $s.fields.autosaveInterval -cne '1' -or $s.fields.autosavePath -cne '?user/recovery-one' -or $s.fields.apply_enabled) { throw 'Cancel/reopen retained pending autosave values.' }
        $null=Backup-Capture 'autosave-disabled-form' 'autosaveEnabled'
        Click 'cancel'; $null=Wait-State {param($s) !$s.open}
        $s=Autosave-Apply $true 1 '?user/recovery-one'; $snapshot=Autosave-Snapshot $s
        $expected=@($originalEvents); $expected[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Recovery Ω😀, dirty text and comma!'
        $s=Autosave-Copy $directory 1 $expected $snapshot 'first-real-tick'
        $null=Autosave-Quiet $directory 1 $snapshot
        $null=Autosave-Apply $false 1 '?user/recovery-one'
        Text 'body' 'Coalesced first Ω'; Text 'body' 'Coalesced final Ω😀, second revision!'
        $s=Wait-State {param($s) $s.modified -and $s.owner_fields.body -ceq 'Coalesced final Ω😀, second revision!'}
        $snapshot=Autosave-Snapshot $s; $null=Autosave-Quiet $directory 1 $snapshot
        $s=Autosave-Apply $true 1 '?user/recovery-one'; $snapshot=Autosave-Snapshot $s
        $expected[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Coalesced final Ω😀, second revision!'
        $null=Autosave-Copy $directory 2 $expected $snapshot 'coalesced-final'
        $null=Autosave-Apply $false 1 '?user/preview-recovery'
        Text 'body' 'Dirty before real font preview Ω😀'
        $s=Wait-State {param($s) $s.owner_fields.body -ceq 'Dirty before real font preview Ω😀' -and $s.modified}; $snapshot=Autosave-Snapshot $s
        $null=Autosave-Apply $true 5 '?user/preview-recovery'
        Click 'editorFont'; $null=Wait-State {param($s) $s.picker.open}; Text 'pickerFace' 'Tahoma'; Text 'pickerSize' '27'
        $livePreview=Wait-State {param($s) $s.picker.open -and $s.picker.face -ceq 'Tahoma' -and $s.picker.size -ceq '27' -and $s.owner_fields.body.Contains('\fnTahoma') -and $s.owner_fields.body.Contains('\fs27')}
        $previewDirectory=Join-Path $outputPath 'profile/user/preview-recovery'
        if ((Autosave-Files $previewDirectory).Count -ne 0) { throw 'Recovery happened before the real font preview was stable; this run cannot prove capture during live preview.' }
        $expected[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Dirty before real font preview Ω😀'
        $previewSnapshot=Autosave-Snapshot $livePreview
        $null=Autosave-Copy $previewDirectory 1 $expected $previewSnapshot 'font-preview-excluded'
        Click 'pickerCancel'; $s=Wait-State {param($s) !$s.picker.open}; Autosave-FontRestored $s $snapshot
        $snapshot=Autosave-Snapshot $s; $null=Autosave-Quiet $previewDirectory 1 $snapshot 10500
        $blocked=Join-Path $outputPath 'blocked-recovery'; [IO.File]::WriteAllText($blocked,'actual file blocks destination')
        $null=Autosave-Apply $false 1 $blocked; Text 'body' 'Failure retries same committed Ω😀'
        $s=Wait-State {param($s) $s.owner_fields.body -ceq 'Failure retries same committed Ω😀' -and $s.modified}; $snapshot=Autosave-Snapshot $s
        $null=Autosave-Apply $true 1 $blocked
        $s=Wait-State {param($s) $s.editor.status.Contains('Exception when attempting to autosave')}; Autosave-Unchanged $s $snapshot
        if ([IO.File]::ReadAllText($blocked) -cne 'actual file blocks destination') { throw 'Failed recovery overwrote blocker.' }
        $retryDirectory=Join-Path $outputPath 'profile/user/retry-recovery'
        $null=Autosave-Apply $true 1 '?user/retry-recovery'
        $expected[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Failure retries same committed Ω😀'
        $null=Autosave-Copy $retryDirectory 1 $expected $snapshot 'failure-same-version-retry'
        $null=Autosave-Apply $false 1 '?script/script-recovery'
        Text 'body' 'Script macro recovery Ω😀'; $s=Wait-State {param($s) $s.owner_fields.body -ceq 'Script macro recovery Ω😀'}; $snapshot=Autosave-Snapshot $s
        $null=Autosave-Apply $true 1 '?script/script-recovery'
        $expected[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Script macro recovery Ω😀'
        $null=Autosave-Copy (Join-Path $outputPath 'script-recovery') 1 $expected $snapshot 'script-macro'
        $null=Autosave-Apply $false 1 ''
        Text 'body' 'Blank directory recovery Ω😀'; $s=Wait-State {param($s) $s.owner_fields.body -ceq 'Blank directory recovery Ω😀'}; $snapshot=Autosave-Snapshot $s
        $null=Autosave-Apply $true 1 ''
        $expected[0]='Dialogue: 0,0:00:01.00,0:00:04.00,Default,Actor,0,0,0,,Blank directory recovery Ω😀'
        $null=Autosave-Copy $outputPath 1 $expected $snapshot 'blank-source-directory'
        $null=Autosave-Apply $false 1 '?user/reference-disabled'
        $null=Open-Preferences; $null=Linked-Form 0 $false; Click 'apply'; $null=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.linked_file_policy -eq 0 -and !$s.options.video_open_audio}; Click 'cancel'; $null=Wait-State {param($s) !$s.open}
        $referenceTemplate=$script:autosaveSource
        Autosave-ProjectReferenceScene 'normal-relative' $false $referenceTemplate
        Autosave-ProjectReferenceScene 'pseudo-script-tokens' $true $referenceTemplate
        $null=Autosave-Apply $false 1 '?user/untitled-recovery'
        $old=Wait-State {param($s) !$s.open}; Click 'newDocument'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'
        $s=Wait-State {param($s) !$s.confirm -and !$s.source -and !$s.modified -and $s.active -eq 0 -and $s.grid.document_ids.Count -eq 1 -and $s.source_events[1] -gt $old.source_events[1]}
        Text 'body' 'Untitled recovery from actual native New Ω😀'
        $s=Wait-State {param($s) !$s.source -and $s.modified -and $s.can_undo -and $s.owner_fields.body -ceq 'Untitled recovery from actual native New Ω😀'}; $snapshot=Autosave-Snapshot $s
        $script:autosaveSource="[Script Info]`nTitle: Default Aegisub file`nScriptType: v4.00+`nWrapStyle: 0`nScaledBorderAndShadow: yes`nYCbCr Matrix: None`n[V4+ Styles]`n$($independentSourceFormats[0])`nStyle: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1`n[Events]`n$($independentSourceFormats[1])"
        $expected=@('Dialogue: 0,0:00:00.00,0:00:05.00,Default,,0,0,0,,Untitled recovery from actual native New Ω😀')
        $null=Autosave-Apply $true 1 '?user/untitled-recovery'
        $untitledDirectory=Join-Path $outputPath 'profile/user/untitled-recovery'
        $null=Autosave-Copy $untitledDirectory 1 $expected $snapshot 'untitled-native-new'
        $untitled=(Autosave-Files $untitledDirectory)[0]
        if ($untitled.Name -cnotmatch '^Untitled\.\d{4}-\d{2}-\d{2}-\d{2}-\d{2}-\d{2}\.AUTOSAVE\.ass$') { throw 'Native New recovery lacks original Untitled timestamp filename contract.' }
        $untitledRaw=Read-SharedText $untitled.FullName
        foreach ($literal in @('Title: Default Aegisub file','WrapStyle: 0','ScaledBorderAndShadow: yes','YCbCr Matrix: None')) { if (!$untitledRaw.Contains($literal)) { throw 'Untitled recovery lost default script metadata.' } }
        $null=Autosave-Apply $false 1 '?user/final-disabled'
        $null=Open-Preferences; Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'; $null=Wait-State {param($s) !$s.confirm}
        if ((Read-SharedText (Join-Path $outputPath 'profile/user/config.json') | ConvertFrom-Json).App.Auto.Save) { throw 'Restore No persisted defaults.' }
        $beforeRestore=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
        Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'; $s=Wait-State {param($s) !$s.confirm -and !$s.fields.apply_enabled -and $s.options.autosave_interval -eq 60}
        $restored=Disk-Defaults
        if ((Without-LiveOptions $restored) -cne (Without-LiveOptions $beforeRestore)) { throw 'Restore exceeded exact 48/49 live key scope.' }
        Autosave-Unchanged $s $snapshot; Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Autosave-Unchanged $s $snapshot
        if ([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'input.ass'))) -cne [Convert]::ToBase64String($sourceBytes)) { throw 'Autosave changed original source bytes.' }
        $script:backupResults.groups=@('AutosaveCleanEnabledTwoTimerPeriodsNoCopy','AutosavePendingCancelNativeBrowseAndIntegerBounds','AutosaveApplyExactlyThreeKeys','AutosaveDisabledNoCopyRealTimerCompleteASS','AutosaveNoDuplicateAndCoalescedFinalRevision','AutosaveRealFontPreviewExcludesTemporaryTagsCancelNoCopy','AutosaveFailureSameRevisionRetry','AutosaveScriptMacroAndBlankSourceDirectory','AutosaveRelativeReferenceResolvedTargetsAndNativeReopen','AutosaveNativeLoadScriptCanonicalizationAndRecoveryPreservesNonlocalTokens','AutosaveNativeNewUntitledRecovery','AutosaveImmediateRestoreExact36Or37KeysDirtyOwnerPreserved')
        Click 'finish'
        if ($session.WaitForExit(5000) -ne 0 -or !(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) { throw 'Autosave fixture shutdown did not join worker and exit passed within five seconds.' }
        $script:backupResults.status='passed'; $result.assertions += $script:backupResults.groups; $result.status='passed'; $result.normal_exit=$true
    } catch { $script:backupResults.error=$_.Exception.ToString(); throw }
    finally { $script:backupResults | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'autosave-results.json') -Encoding utf8NoBOM }
}

function Run-Backup {
    $script:backupSourceOracles=@{}
    $script:backupSourceSequence=0
    $script:backupResults=[ordered]@{status='failed';groups=@();boundaries=@();copies=@();open_generations=@();native_dialogs=@();native_folder_injected=$false}
    try {
        $initial=Wait-State {param($s) !$s.open -and $s.geometry_ready}
        if (!$initial.options.backup_enabled -or $initial.options.backup_path -cne '?user/autoback') { throw 'Original backup defaults must remain true and ?user/autoback.' }
        $sourceBytes=[IO.File]::ReadAllBytes((Join-Path $outputPath 'input.ass'))
        $template=[Text.Encoding]::UTF8.GetString($sourceBytes)
        foreach ($name in @('candidate.ass','candidate-cancel.ass','candidate-gate.ass','candidate-default.ass','candidate-failure.ass','other/candidate-script.ass')) {
            $path=Join-Path $outputPath $name
            $null=New-Item -ItemType Directory -Path ([IO.Path]::GetDirectoryName($path)) -Force
            $body=$template.Replace('ScriptType: v4.00+',"ScriptType: v4.00+`r`n; Independent raw source $name Ω")
            [IO.File]::WriteAllBytes($path,([byte[]](239,187,191)+[Text.Encoding]::UTF8.GetBytes($body)))
        }
        $ssa="[Script Info]`r`nScriptType: v4.00`r`n; Raw SSA source Ω`r`n[V4 Styles]`r`nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, TertiaryColour, BackColour, Bold, Italic, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, AlphaLevel, Encoding`r`nStyle: Default,Arial,20,16777215,255,0,0,0,0,1,2,0,2,10,10,10,0,1`r`n[Events]`r`nFormat: Marked, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text`r`nDialogue: Marked=0,0:00:01.00,0:00:04.00,Default,SSAActor,0,0,0,,Raw SSA Ω😀`r`n"
        [IO.File]::WriteAllBytes((Join-Path $outputPath 'candidate-empty.ssa'),[Text.Encoding]::UTF8.GetBytes($ssa))
        [IO.File]::WriteAllText((Join-Path $outputPath 'candidate-invalid.ass'),"[Events]`r`nDialogue: invalid numeric malformed line`r`n")
        # Exercise the actual workspace error sink while its stock picker still
        # blocks the main window. This invalid selection must not become a
        # basename-only substitute for fully-qualified user input.
        Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
        $illegal=[IO.Path]::GetPathRoot($outputPath)+('x'*280)+'.ass'
        Text 'fileName' $illegal; Click 'fileAccept'
        $nested=Wait-State {param($s) $s.confirm -and $s.targets.notificationOk -and $s.file_open}
        if (!$nested.notification_text.Contains('The path is illegal') -or !$nested.notification_owner_is_file -or
            $nested.('owner_'+'enabled') -or !$nested.owner_blocked -or $nested.file_enabled -or !$nested.file_blocked) {
            throw 'Original illegal selection must report unchanged through an owned picker-modal notification, not disabled main owner.'
        }
        $nested | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'notification-live-modal-state.json') -Encoding utf8NoBOM
        Click 'notificationOk'; $null=Wait-State {param($s) !$s.confirm -and $s.file_open -and $s.file_enabled -and !$s.file_blocked}
        Click 'fileCancel'; $null=Wait-State {param($s) !$s.file_open -and !$s.file_active -and $s.('owner_'+'enabled') -and !$s.owner_blocked}

        # The SDK disables its owner before attaching/showing the new picker.
        # The actual owner event queues the error; no test-side enable mutation.
        [IO.File]::WriteAllText((Join-Path $outputPath 'notification-open-transition.txt'),'one-shot opening callback')
        Click 'load'; $opening=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileCancel -and $s.open_transition_attempts -eq 1}
        if ($opening.confirm) { throw 'Notification must remain deferred while the opening picker owns the disabled main window.' }
        Click 'fileCancel'; $deferred=Wait-State {param($s) $s.confirm -and !$s.file_open -and $s.targets.notificationOk}
        if (!$deferred.notification_owner_is_main -or !$deferred.notification_text.Contains('Original opening-transition error retained') -or
            $deferred.message_generation -ne ($opening.message_generation+1) -or !$deferred.owner_blocked -or $deferred.('owner_'+'enabled')) {
            throw 'Event-deferred opening error must survive picker closure and then own the restored main window.'
        }
        $deferred | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'notification-deferred-opening-state.json') -Encoding utf8NoBOM
        Click 'notificationOk'; $null=Wait-State {param($s) !$s.confirm -and $s.('owner_'+'enabled') -and !$s.owner_blocked}
        $script:backupResults.groups += 'NotificationOpeningTransitionDefersUntilOwnerRestored'

        # The real pre-SDK close callback still has an open enabled picker.
        # Safely nest there; do not fabricate a hidden-window ordering.
        Click 'load'; $beforeClose=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileCancel}
        [IO.File]::WriteAllText((Join-Path $outputPath 'notification-close-boundary.txt'),'one-shot close callback')
        Click 'fileCancel'
        $closed=Wait-State {param($s) $s.confirm -and $s.targets.notificationOk -and $s.file_open}
        if (!$closed.notification_text.Contains('Original close-boundary error retained') -or !$closed.notification_owner_is_file -or
            $closed.('owner_'+'enabled') -or !$closed.owner_blocked -or !$closed.file_blocked -or $closed.file_enabled -or
            $closed.disposed_notification_attempts -ne 1 -or $closed.message_generation -ne ($beforeClose.message_generation+1)) {
            throw 'Close callback must use its still-open picker, and disposed owner dispatch must create no extra message.'
        }
        $closed | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'notification-close-boundary-state.json') -Encoding utf8NoBOM
        Click 'notificationOk'; $restored=Wait-State {param($s) !$s.confirm -and !$s.file_open -and !$s.file_active -and $s.('owner_'+'enabled') -and !$s.owner_blocked -and $s.hidden_deferred_started -eq 1 -and $s.hidden_deferred_destroying -eq 1 -and $s.hidden_deferred_completed -eq 1}
        $restored | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'notification-main-after-dismiss-state.json') -Encoding utf8NoBOM
        $script:backupResults.groups += 'NotificationLivePickerOwnerPreservesOriginalError','NotificationCloseCallbackUsesCurrentModalOwner','NotificationInitiallyDisposedOwnerDoesNotDispatch','NotificationHiddenDeferredOwnerDestroyedDoesNotDispatch'
        if ($NotificationOwner) {
            $script:backupResults.scope='notification-owner-only'
            $script:backupResults.remaining_backup_workflow='not-run'
            Click 'finish'
            if ($session.WaitForExit(5000) -ne 0 -or !(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) {
                throw 'Focused notification fixture did not exit normally passed.'
            }
            $script:backupResults.status='passed'
            [ordered]@{status='passed';scope='notification-owner-only';remaining_backup_workflow='not-run';groups=$script:backupResults.groups;
                artifacts=@('notification-live-modal-state.json','notification-deferred-opening-state.json','notification-close-boundary-state.json','notification-main-after-dismiss-state.json','workspace-native-errors.jsonl','fixture-result.txt')} |
                ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $outputPath 'notification-owner-results.json') -Encoding utf8NoBOM
            $result.assertions += $script:backupResults.groups
            $result.status='passed'; $result.normal_exit=$true
            return
        }
        $state=Backup-Open 'input.ass'
        Backup-Bytes 'input.ass' (Join-Path $outputPath 'profile/user/autoback/input.ORIGINAL.ass')
        $baseline=Backup-DirtyDraft; $snapshot=Backup-Snapshot $baseline
        $store=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
        $null=Open-Preferences; $state=Backup-Form $false '?user/backup-pending'
        Backup-Unchanged $state $snapshot
        if (!$state.options.backup_enabled -or $state.options.backup_path -cne '?user/autoback' -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store) { throw 'Pending Backup form wrote options prematurely.' }
        $null=Backup-Capture 'pending-disabled-path' 'backupPath'
        Click 'cancel'; $null=Wait-State {param($s) !$s.open}; $null=Open-Preferences
        $state=Select-Preview 'backup' 10 'Backup'
        if (!$state.fields.backupEnabled -or $state.fields.backupPath -cne '?user/autoback' -or $state.fields.apply_enabled) { throw 'Backup Cancel/reopen retained pending fields.' }
        Backup-Unchanged $state $snapshot
        foreach ($group in @('Automatic Save','External Changes')) {
            $gray=@($state.previews | Where-Object { $_.page -ceq 'backup' -and $_.group -ceq $group })
            if ($gray.Count -ne $(if ($group -ceq 'Automatic Save') {4} else {1}) -or @($gray | Where-Object { $_.name -eq 'autosaveOnEveryChange' -and !$_.enabled }).Count -or ($group -ceq 'External Changes' -and @($gray | Where-Object {!$_.enabled}).Count)) { throw 'Every-change and external-change checkboxes must be editable.' }
        }
        Click 'chooseBackupPath'; $shell=Backup-FindShell 'Preferences'
        $shell | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath 'backup-native-cancel-dialog.json') -Encoding utf8NoBOM
        Backup-CaptureShell $shell 'cancel'
        Backup-NativeClick $shell 2
        $state=Wait-State {param($s) $s.open -and $s.layout_ready -and $s.fields.backupPath -ceq '?user/autoback'}
        Backup-Unchanged $state $snapshot
        $browsePath=Join-Path $outputPath 'browse-destination'; $null=New-Item -ItemType Directory -Path $browsePath
        Click 'chooseBackupPath'; $shell=Backup-FindShell 'Preferences'
        [AttachmentShellInput]::TypePath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$shell.dialog.Handle,$shell.owner.Handle,$shell.edit.Handle,$browsePath)
        Backup-CaptureShell $shell 'accept'
        Backup-NativeClick $shell 1
        $state=Wait-State {param($s) $s.fields.backupPath -ceq $browsePath -and $s.fields.apply_enabled}
        Backup-Unchanged $state $snapshot
        if ($state.options.backup_path -cne '?user/autoback' -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store) { throw 'Native Browse acceptance must edit only the pending form.' }
        $null=Backup-Capture 'native-browse-accepted-draft' 'backupPath'
        Click 'cancel'; $null=Wait-State {param($s) !$s.open}
        $script:backupResults.groups += 'BackupPendingCancelReopenPreservesDirtyOwner','BackupNativeFolderCancelAcceptPendingOnly','BackupPerChangeAutosaveExternalChangesRemainDisabled'
        $null=Backup-Apply $false '?user/backup-custom/nested'
        $state=Backup-Open 'candidate.ass'
        if (Test-Path -LiteralPath (Join-Path $outputPath 'profile/user/backup-custom/nested/candidate.ORIGINAL.ass')) { throw 'Disabled backup created a candidate copy.' }
        $state=Backup-Capture 'disabled-open-no-copy' 'body'
        $snapshot=Backup-Snapshot $state
        $store=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
        $null=Open-Preferences; $state=Select-Preview 'backup' 10 'Backup'
        if ($state.fields.backupEnabled -or $state.fields.backupPath -cne '?user/backup-custom/nested' -or $state.fields.apply_enabled) { throw 'Reopen did not reload both applied Backup values.' }
        Backup-Unchanged $state $snapshot
        Click 'backupEnabled'; Click 'accept'
        $state=Wait-State {param($s) !$s.open -and $s.options.backup_enabled -and $s.options.backup_path -ceq '?user/backup-custom/nested'}
        Backup-Unchanged $state $snapshot
        $applied=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
        if (!(($applied | ConvertFrom-Json).App.Auto.Backup) -or (Without-Backup $applied) -cne (Without-Backup $store)) { throw 'Backup OK failed to persist enabled state or changed unrelated tree.' }
        $null=Backup-DirtyDraft
        $state=Backup-Open 'candidate.ass'
        $custom=Join-Path $outputPath 'profile/user/backup-custom/nested/candidate.ORIGINAL.ass'
        Backup-Bytes 'candidate.ass' $custom
        $null=Backup-Capture 'custom-copy-before-adoption' 'body'
        [IO.File]::WriteAllText($custom,'stale existing backup bytes')
        # Keep validation legal until the external watcher has acknowledged the
        # source rewrite; invalid draft fields intentionally defer that prompt.
        $null=Wait-State {param($s) !$s.confirm -and !$s.modified -and !$s.draft}
        Text 'body' 'Legal dirty body before external source rewrite Ω😀'
        $beforeRewrite=Wait-State {param($s) !$s.confirm -and $s.modified -and $s.can_undo}
        $rewriteSnapshot=Backup-Snapshot $beforeRewrite
        $candidate=Join-Path $outputPath 'candidate.ass'
        [IO.File]::WriteAllBytes($candidate,([byte[]](239,187,191)+[Text.Encoding]::UTF8.GetBytes($template.Replace('ScriptType: v4.00+',"ScriptType: v4.00+`r`n; SECOND independent raw source Ω"))))
        $external=External-Prompt 'reload' $true
        $external | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath 'backup-external-reload-declined-state.json') -Encoding utf8NoBOM
        Click 'confirmNo'; $declined=Wait-State {param($s) !$s.confirm -and !$s.loading -and $s.('owner_'+'enabled') -and !$s.owner_blocked}
        Backup-Unchanged $declined $rewriteSnapshot
        $null=Backup-DirtyDraft; $state=Backup-Open 'candidate.ass'; Backup-Bytes 'candidate.ass' $custom
        $script:backupResults.groups += 'BackupDisabledOpenCreatesNothing','BackupCustomMacroDirectoryExactRawBytes','BackupOverwriteSameOriginalNameIgnoresDirtyDocument'
        $null=Backup-Apply $true '?script/backups'
        $state=Backup-Open 'other/candidate-script.ass'
        Backup-Bytes 'other/candidate-script.ass' (Join-Path $outputPath 'other/backups/candidate-script.ORIGINAL.ass')
        if (Test-Path -LiteralPath (Join-Path $outputPath 'backups/candidate-script.ORIGINAL.ass')) { throw '?script resolved against the old source instead of the candidate.' }
        $null=Backup-Apply $true ''
        $state=Backup-Open 'candidate-empty.ssa'
        Backup-Bytes 'candidate-empty.ssa' (Join-Path $outputPath 'candidate-empty.ORIGINAL.ssa')
        $null=Backup-Capture 'empty-path-ssa-source-directory' 'body'
        $script:backupResults.groups += 'BackupScriptMacroUsesCandidateDirectory','BackupEmptyPathUsesSourceDirectorySSA'
        $baseline=Backup-DirtyDraft; $snapshot=Backup-Snapshot $baseline
        $null=Open-Preferences; $null=Backup-Form $false '?user/pending-restore'
        $beforeRestore=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
        Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'
        $state=Wait-State {param($s) !$s.confirm -and $s.fields.apply_enabled}
        if ($state.fields.backupEnabled -or $state.fields.backupPath -cne '?user/pending-restore' -or $state.options.backup_path -cne '' -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $beforeRestore) { throw 'Restore No changed pending Backup or persisted values.' }
        Backup-Unchanged $state $snapshot
        Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'
        $state=Wait-State {param($s) !$s.confirm -and $s.open -and !$s.fields.apply_enabled -and $s.options.backup_enabled -and $s.options.backup_path -ceq '?user/autoback'}
        $restored=Disk-Defaults
        if ((Without-LiveOptions $restored) -cne (Without-LiveOptions $beforeRestore)) { throw 'Backup Restore changed beyond all exact 48/49 approved live keys.' }
        Backup-Unchanged $state $snapshot
        $null=Backup-Capture 'restore-defaults-dirty-owner' 'backupPath'
        Click 'cancel'; $null=Wait-State {param($s) !$s.open}; $null=Open-Preferences; $state=Select-Preview 'backup' 10 'Backup'
        if (!$state.fields.backupEnabled -or $state.fields.backupPath -cne '?user/autoback' -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $restored) { throw 'Cancel/reopen undid immediate Backup Restore.' }
        Backup-Unchanged $state $snapshot; Click 'cancel'; $null=Wait-State {param($s) !$s.open}
        $state=Backup-Open 'candidate-default.ass'
        Backup-Bytes 'candidate-default.ass' (Join-Path $outputPath 'profile/user/autoback/candidate-default.ORIGINAL.ass')
        $script:backupResults.groups += 'BackupApplyOnlyTwoKeysAndReopen','BackupRestoreNoYesExactScopePreservesDirtyOwner','BackupRestoredDefaultMacroDirectoryCopiesSource'
        $baseline=Backup-DirtyDraft; $snapshot=Backup-Snapshot $baseline
        Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading}
        Text 'fileName' (Join-Path $outputPath 'candidate-cancel.ass'); Click 'fileCancel'
        $state=Wait-State {param($s) !$s.file_open -and !$s.file_active -and !$s.loading}
        Backup-Unchanged $state $snapshot
        if (Test-Path (Join-Path $outputPath 'profile/user/autoback/candidate-cancel.ORIGINAL.ass')) { throw 'Cancelled file dialog created a backup.' }
        $state=Backup-OpenPicker 'candidate-gate.ass'
        if (!$state.confirm -or !$state.targets.confirmCancel) { throw 'Dirty prior document must require real discard confirmation.' }
        Click 'confirmCancel'; $state=Wait-State {param($s) !$s.confirm -and !$s.loading}
        Backup-Unchanged $state $snapshot
        if (Test-Path (Join-Path $outputPath 'profile/user/autoback/candidate-gate.ORIGINAL.ass')) { throw 'Cancelled discard gate created a backup.' }
        $null=Backup-Capture 'cancelled-dialog-and-discard-retained' 'body'
        $state=Backup-OpenPicker 'candidate-invalid.ass'; Click 'confirmNo'
        $state=Wait-State {param($s) $s.confirm -and $s.targets.notificationOk -and !$s.loading}
        if (!$state.notification_text) { throw 'Failed parse did not report through actual existing error dialog.' }
        Click 'notificationOk'; $state=Wait-State {param($s) !$s.confirm -and !$s.loading}
        Backup-Unchanged $state $snapshot
        if (Test-Path (Join-Path $outputPath 'profile/user/autoback/candidate-invalid.ORIGINAL.ass')) { throw 'Failed parse produced a candidate backup.' }
        $blocked=Join-Path $outputPath 'blocked-destination'; [IO.File]::WriteAllText($blocked,'destination is an actual file')
        $null=Backup-Apply $true $blocked
        $snapshot=Backup-Snapshot (Wait-State {param($s) !$s.open})
        $state=Backup-OpenPicker 'candidate-failure.ass'; Click 'confirmNo'
        $state=Wait-State {param($s) $s.confirm -and $s.targets.notificationOk -and !$s.loading}
        if (!$state.notification_text.Contains('blocked-destination')) { throw 'Real copy failure did not identify actual invalid destination in existing error dialog.' }
        $state | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'backup-copy-failure-dialog-state.json') -Encoding utf8NoBOM
        Click 'notificationOk'; $state=Wait-State {param($s) !$s.confirm -and !$s.loading}
        Backup-Unchanged $state $snapshot
        if ([IO.File]::ReadAllText($blocked) -cne 'destination is an actual file' -or (Test-Path (Join-Path $outputPath 'profile/user/autoback/candidate-failure.ORIGINAL.ass'))) { throw 'Failed copy altered blocker or unexpectedly wrote fallback backup.' }
        $null=Backup-Capture 'copy-failure-old-dirty-draft-retained' 'body'
        $null=Backup-Apply $true '?user/retry-backups'
        $state=Backup-Open 'candidate-failure.ass'
        Backup-Bytes 'candidate-failure.ass' (Join-Path $outputPath 'profile/user/retry-backups/candidate-failure.ORIGINAL.ass')
        $null=Backup-Capture 'retry-success' 'body'
        $script:backupResults.groups += 'BackupCancelledChooserAndDiscardGateCreateNothing','BackupFailedParseCreatesNothingRetainsOldDraft','BackupCopyFailureReportsRetainsDirtyOwnerAndRetryWorks'
        if ([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'input.ass'))) -cne [Convert]::ToBase64String($sourceBytes)) { throw 'Backup scene modified original source bytes.' }
        foreach ($name in $script:backupSourceOracles.Keys) {
            if ([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath $name))) -cne
                [Convert]::ToBase64String([byte[]]$script:backupSourceOracles[$name].bytes)) { throw 'An opened, failed or discard-cancelled source changed from independent pre-acceptance bytes.' }
        }
        $finalEvents=@($state.events)
        Click 'finish'
        if ($session.WaitForExit(5000) -ne 0 -or !(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) { throw 'Backup fixture did not exit normally passed.' }
        $actual=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
        if (($actual -join "`n") -cne ($finalEvents -join "`n")) { throw 'Final Backup ASS differs from actual independently adopted source event data.' }
        $script:backupResults.status='passed'; $result.assertions += $script:backupResults.groups
        $result.status='passed'; $result.normal_exit=$true
    } catch { $script:backupResults.error=$_.Exception.ToString(); throw }
    finally { $script:backupResults | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath 'backup-results.json') -Encoding utf8NoBOM }
}

function Run-LinkedMedia {
    $initial=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    if ($initial.options.linked_file_policy -ne 2 -or !$initial.options.video_open_audio) { throw 'Existing linked-media defaults must be Ask and true.' }
    Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath)); Click 'fileAccept'; $s=Wait-State {param($s) $s.loaded -and !$s.loading}
    $events=@(Get-Content 'tests/smoke/fixtures/gacui/preferences.ass.in' | Where-Object {$_ -match '^(Dialogue|Comment):'})
    Same-Document $s $events
    Frame-Menu 'dummyOpen'; $null=Wait-State {param($s) $s.video.dummy_open -and $s.targets.dummywidth}
    foreach ($entry in @(@('dummywidth','640'),@('dummyheight','360'),@('dummyfps','25'),@('dummyframes','80'))) { Text $entry[0] $entry[1] }
    $null=Wait-State {param($s) $s.dummy_fields.accept_enabled}; Click 'dummyaccept'
    $null=Wait-State {param($s) $s.video.loaded -and !$s.video.opening -and $s.video.drawn -and !$s.video.pending}
    Text 'start' '0:00:01.37'; Text 'end' '0:00:04.29'; Text 'duration' '0:00:02.92'
    Text 'actor' 'Pending Actor Ω'; Text 'effect' 'Pending Effect café'; Text 'layer' '-'; Text 'margin' 'oops'
    $baseline=Grid-FocusBodySelection
    $store=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $s=Open-Preferences; Linked-Labels $s 2
    $s=Linked-Form 0 $false; Linked-Stable $s $baseline $events
    if ($s.options.linked_file_policy -ne 2 -or !$s.options.video_open_audio -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store) { throw 'Pending linked-media edits changed persistent state.' }
    Click 'cancel'; $null=Wait-State {param($s) !$s.open}; $s=Open-Preferences
    Linked-Labels $s 2
    if (@($s.previews | Where-Object name -ceq 'linkedFilePolicy')[0].value -cne '2' -or @($s.previews | Where-Object name -ceq 'videoOpenAudio')[0].value -cne 'true') { throw 'Cancel/reopen retained pending linked-media form.' }
    $s=Linked-Form 1 $false; Click 'apply'; $s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.linked_file_policy -eq 1 -and !$s.options.video_open_audio}
    Linked-Stable $s $baseline $events
    $applied=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    if (($applied | ConvertFrom-Json).App.Auto.'Load Linked Files' -ne 1 -or ($applied | ConvertFrom-Json).Video.'Open Audio' -ne $false -or
        (Without-LinkedMedia $applied) -cne (Without-LinkedMedia $store)) { throw 'Linked-media Apply changed beyond the two existing keys.' }
    [IO.File]::WriteAllText((Join-Path $outputPath 'linked-media-applied-config.json'),$applied)
    $null=Capture-Layout $s; Click 'cancel'; $null=Wait-State {param($s) !$s.open}; $s=Open-Preferences
    if (@($s.previews | Where-Object name -ceq 'linkedFilePolicy')[0].value -cne '1' -or @($s.previews | Where-Object name -ceq 'videoOpenAudio')[0].value -cne 'false') { throw 'Applied linked-media form lost on reopen.' }
    $null=Linked-Form 0 $true; Click 'accept'; $s=Wait-State {param($s) !$s.open -and $s.options.linked_file_policy -eq 0 -and $s.options.video_open_audio}; Linked-Stable $s $baseline $events
    $null=Open-Preferences; $s=Linked-Form 1 $false
    $beforeRestore=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    [IO.File]::WriteAllText((Join-Path $outputPath 'linked-media-before-restore-config.json'),$beforeRestore)
    Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'; $s=Wait-State {param($s) !$s.confirm -and $s.fields.apply_enabled}
    if ($s.options.linked_file_policy -ne 0 -or !$s.options.video_open_audio -or @($s.previews | Where-Object name -ceq 'linkedFilePolicy')[0].value -cne '1' -or
        @($s.previews | Where-Object name -ceq 'videoOpenAudio')[0].value -cne 'false' -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $beforeRestore) { throw 'Restore No changed pending or stored linked-media values.' }
    Linked-Stable $s $baseline $events
    Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and !$s.fields.apply_enabled -and $s.options.linked_file_policy -eq 2 -and $s.options.video_open_audio}; Linked-Stable $s $baseline $events
    Linked-Labels $s 2
    $restored=Disk-Defaults
    [IO.File]::WriteAllText((Join-Path $outputPath 'linked-media-restored-config.json'),$restored)
    if ((Without-LiveOptions $restored -EditorPalette) -cne (Without-LiveOptions $beforeRestore -EditorPalette)) { throw 'Linked-media Restore changed persisted options outside the editable scope.' }
    $null=Capture-Layout $s; Click 'cancel'; $null=Wait-State {param($s) !$s.open}; $s=Open-Preferences
    Linked-Labels $s 2
    if ($s.options.linked_file_policy -ne 2 -or !$s.options.video_open_audio -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $restored) { throw 'Cancel/reopen undid immediate Ask/true Restore.' }
    Linked-Stable $s $baseline $events; Click 'cancel'; $null=Wait-State {param($s) !$s.open}
    $s | ConvertTo-Json -Depth 12 | Set-Content (Join-Path $outputPath 'linked-media-final-state.json') -Encoding utf8NoBOM
    Click 'discardDraft'; $null=Wait-State {param($s) !$s.draft}; Click 'finish'
    if ($session.WaitForExit(5000) -ne 0 -or !(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) { throw 'LinkedMedia fixture failed to exit normally.' }
    $actual=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if (($actual -join "`n") -cne ($events -join "`n")) { throw 'LinkedMedia final ASS changed.' }
    $result.assertions += 'LinkedMedia: native Never/Always/Ask and audio checkbox pending/Cancel/Apply/OK/reopen/Restore NoYes, exact two-key Apply persistence, and capability-gated Restore scope including editor palette defaults. Complete metadata/timing/UTF16/source/history/IDs and current Dummy video remain intact.'
    $result.status='passed'; $result.normal_exit=$true
}
function Run-TimeInput {
    $initial=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    if (!$initial.options.time_edit_overwrite) { throw 'Existing independent overwrite default must be true.' }
    Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath)); Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and $s.grid.rows.Count}
    $events=@(Get-Content 'tests/smoke/fixtures/gacui/preferences.ass.in' | Where-Object {$_ -match '^(Dialogue|Comment):'})
    Same-Document $s $events
    Frame-Menu 'dummyOpen'; $null=Wait-State {param($s) $s.video.dummy_open -and $s.targets.dummywidth}
    foreach ($entry in @(@('dummywidth','640'),@('dummyheight','360'),@('dummyfps','25'),@('dummyframes','80'))) { Text $entry[0] $entry[1] }
    $null=Wait-State {param($s) $s.dummy_fields.accept_enabled}; Click 'dummyaccept'
    $null=Wait-State {param($s) $s.video.loaded -and !$s.video.opening -and $s.video.drawn}
    Text 'actor' 'Pending Actor Ω'; Text 'effect' 'Pending Effect café'; Text 'layer' '-'; Text 'margin' 'oops'
    $null=Grid-FocusBodySelection
    Time-Consumers $true
    Text 'start' '0:00:01.37'; Text 'end' '0:00:04.29'; Text 'duration' '0:00:02.92'
    Text 'actor' 'Pending Actor Ω'; Text 'effect' 'Pending Effect café'; Text 'layer' '-'; Text 'margin' 'oops'
    $baseline=Grid-FocusBodySelection
    $store=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $null=Time-Preference; Click 'timeEditOverwrite'; $s=Wait-State {param($s) $s.fields.apply_enabled}
    Time-Draft $s $baseline $events
    if (!$s.options.time_edit_overwrite -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store) { throw 'Pending checkbox persisted prematurely.' }
    Click 'cancel'; $null=Wait-State {param($s) !$s.open}; $s=Time-Preference
    if (@($s.previews | Where-Object name -ceq 'timeEditOverwrite')[0].value -cne 'true') { throw 'Cancel/reopen retained pending checkbox.' }
    Click 'timeEditOverwrite'; Click 'apply'; $s=Wait-State {param($s) !$s.fields.apply_enabled -and !$s.options.time_edit_overwrite}
    Time-Draft $s $baseline $events
    $applied=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    if (($applied | ConvertFrom-Json).Subtitle.'Time Edit'.'Insert Mode' -ne $false -or (Without-TimeInput $applied) -cne (Without-TimeInput $store)) { throw 'Apply did not persist exactly the existing time-input key.' }
    [IO.File]::WriteAllText((Join-Path $outputPath 'time-input-applied-config.json'),$applied)
    $null=Capture-Layout $s; Click 'cancel'; $null=Wait-State {param($s) !$s.open}
    Time-Consumers $false
    $baseline=Grid-FocusBodySelection
    $s=Time-Preference
    if (@($s.previews | Where-Object name -ceq 'timeEditOverwrite')[0].value -cne 'false') { throw 'Applied policy lost on reopen.' }
    Click 'timeEditOverwrite'; Click 'accept'; $s=Wait-State {param($s) !$s.open -and $s.options.time_edit_overwrite}; Time-Draft $s $baseline $events
    $s=Time-Preference; Click 'timeEditOverwrite'; Click 'apply'; $s=Wait-State {param($s) !$s.options.time_edit_overwrite -and !$s.fields.apply_enabled}
    $beforeRestore=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    Click 'timeEditOverwrite'; Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm -and $s.fields.apply_enabled}; Time-Draft $s $baseline $events
    if ($s.options.time_edit_overwrite -or @($s.previews | Where-Object name -ceq 'timeEditOverwrite')[0].value -cne 'true' -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $beforeRestore) { throw 'Restore No altered pending or stored policy.' }
    Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.options.time_edit_overwrite -and !$s.fields.apply_enabled}; Time-Draft $s $baseline $events
    $restored=Disk-Defaults
    if ((Without-LiveOptions $restored) -cne (Without-LiveOptions $beforeRestore)) { throw 'Restore exceeded exact 33/34-key scope.' }
    [IO.File]::WriteAllText((Join-Path $outputPath 'time-input-restored-config.json'),$restored)
    $null=Capture-Layout $s; Click 'cancel'; $null=Wait-State {param($s) !$s.open}; $s=Time-Preference
    if (!$s.options.time_edit_overwrite -or @($s.previews | Where-Object name -ceq 'timeEditOverwrite')[0].value -cne 'true' -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $restored) { throw 'Cancel/reopen undid immediate true default.' }
    Time-Draft $s $baseline $events; Click 'cancel'; $null=Wait-State {param($s) !$s.open}
    Click 'discardDraft'; $null=Wait-State {param($s) !$s.draft}; Click 'finish'
    if ($session.WaitForExit(5000) -ne 0 -or !(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) { throw 'TimeInput fixture did not exit normally passed.' }
    $actual=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if (($actual -join "`n") -cne ($events -join "`n")) { throw 'Final TimeInput ASS differs from independent source literals.' }
    $result.assertions += 'TimeInput: real ASS/Exact Start End Duration digit/Delete/Backspace and Frame digit/Delete under true/false; actual Jump time digit/Delete; pending/Cancel/Apply/OK/reopen/Restore NoYes, one-key persistence and exact33/34 scope; complete draft/source/history/UTF16 selection preservation and final ASS; F10 queue barriers and original BMP/state artifacts'
    $result.status='passed'; $result.normal_exit=$true
}
function Run-SpectrumCache {
    $initial=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    if ($initial.spectrum_cache_memory -ne 128) { throw 'Independent spectrum cache startup default must be 128 MB.' }
    $store=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $null -ne $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath)); Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and $s.grid.rows.Count -gt 0}
    $events=@(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/preferences.ass.in' | Where-Object {$_ -match '^(Dialogue|Comment):'})
    Same-Document $s $events
    Click 'body'; Key 'body' 'Ctrl+Home'; Key 'body' 'Shift+Right'; Key 'body' 'Shift+Right'; Key 'body' 'Shift+Right'
    Text 'start' '0:00:01.37'; Text 'end' '0:00:04.29'
    Text 'actor' 'Pending Actor Ω'; Text 'effect' 'Pending Effect café'; Text 'layer' '-'; Text 'margin' 'oops'
    $baseline=Wait-State {param($s) $s.draft -and $s.owner_fields.actor -ceq 'Pending Actor Ω' -and $s.owner_fields.layer -ceq '-' -and $s.owner_fields.margin -ceq 'oops'}
    $null=Open-Preferences; $null=Select-Preview 'advanced' 12 'Advanced'
    $s=Select-Preview 'advancedAudio' 13 'Audio'
    Spectrum-Unchanged $s $baseline $events
    if (!$s.skia_audio_active) {
        $s=Attempt-Readonly 'advancedAudio' 13 'Audio' 'Audio/Renderer/Spectrum/Memory Max'
        if ((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store -or $s.spectrum_cache_memory -ne 128) { throw 'Unsupported spectrum cache native input changed options/store.' }
        $result.assertions += 'Direct2D keeps the spectrum cache field disabled and native typing preserves the stored value and document draft'
    } else {
        $s=Ensure-Target 'spectrumCacheMemory'
        if ($s.fields.spectrumCacheMemory -cne '128' -or !$s.fields.spectrumCacheValid -or $s.fields.spectrumCacheMinimum -ne 2 -or
            $s.fields.spectrumCacheMaximum -ne 1024 -or $s.fields.spectrumCacheDefault -ne 128 -or $s.fields.spectrumCacheStep -ne 1 -or $s.fields.spectrumCachePlaces -ne 0) { throw 'Actual NumericSpinner configuration differs from independent 2..1024 integer MB literals.' }
        foreach ($invalid in @('invalid Ω','128.5','1','1025')) {
            Text 'spectrumCacheMemory' $invalid
            $s=Wait-State {param($s) $s.fields.spectrumCacheMemory -ceq $invalid -and !$s.fields.spectrumCacheValid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
            Click 'apply'
            $s=Wait-State {param($s) $s.open -and $s.fields.spectrumCacheMemory -ceq $invalid}
            if ($s.applied -ne 0 -or $s.spectrum_cache_memory -ne 128 -or $s.fields.spectrumCacheUp_enabled -or $s.fields.spectrumCacheDown_enabled -or
                (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store) { throw 'Invalid raw integer text was rewritten, allowed arrows/Apply or persisted.' }
            Spectrum-Unchanged $s $baseline $events
        }
        Text 'spectrumCacheMemory' '2'; $s=Wait-State {param($s) $s.fields.spectrumCacheValid -and !$s.fields.spectrumCacheDown_enabled -and $s.fields.spectrumCacheUp_enabled}
        Click 'spectrumCacheUp'; $null=Wait-State {param($s) $s.fields.spectrumCacheMemory -ceq '3'}
        Click 'spectrumCacheDown'; $null=Wait-State {param($s) $s.fields.spectrumCacheMemory -ceq '2'}
        Text 'spectrumCacheMemory' '1024'; $s=Wait-State {param($s) $s.fields.spectrumCacheValid -and !$s.fields.spectrumCacheUp_enabled -and $s.fields.spectrumCacheDown_enabled}
        Click 'spectrumCacheDown'; $null=Wait-State {param($s) $s.fields.spectrumCacheMemory -ceq '1023'}
        Click 'spectrumCacheUp'; $null=Wait-State {param($s) $s.fields.spectrumCacheMemory -ceq '1024'}
        Text 'spectrumCacheMemory' '257'; Click 'cancel'; $s=Wait-State {param($s) !$s.open}
        Spectrum-Unchanged $s $baseline $events
        if ($s.spectrum_cache_memory -ne 128 -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store) { throw 'Cancel persisted spectrum cache draft.' }
        $null=Open-Preferences; $s=Ensure-Target 'spectrumCacheMemory'
        if ($s.fields.spectrumCacheMemory -cne '128') { throw 'Cancel/reopen retained unapplied spectrum cache draft.' }
        Text 'spectrumCacheMemory' '256'; Click 'spectrumCacheUp'
        $null=Wait-State {param($s) $s.fields.spectrumCacheMemory -ceq '257' -and $s.fields.apply_enabled}
        Click 'apply'; $s=Wait-State {param($s) $s.applied -eq 1 -and !$s.fields.apply_enabled -and $s.spectrum_cache_memory -eq 257}
        $applied=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
        if (($applied | ConvertFrom-Json).Audio.Renderer.Spectrum.'Memory Max' -ne 257 -or (Without-SpectrumCache $applied) -cne (Without-SpectrumCache $store)) { throw 'Spectrum cache Apply did not persist exactly its one key.' }
        [IO.File]::WriteAllText((Join-Path $outputPath 'spectrum-cache-applied-config.json'),$applied)
        Spectrum-Unchanged $s $baseline $events
        $s=Capture-Layout $s
        Click 'cancel'; $null=Wait-State {param($s) !$s.open}; $null=Open-Preferences
        $s=Ensure-Target 'spectrumCacheMemory'
        if ($s.fields.spectrumCacheMemory -cne '257' -or $s.fields.apply_enabled) { throw 'Applied spectrum cache did not survive Cancel/reopen.' }
        Text 'spectrumCacheMemory' '300'
        Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'
        $s=Wait-State {param($s) !$s.confirm -and $s.fields.spectrumCacheMemory -ceq '300'}
        if ($s.spectrum_cache_memory -ne 257 -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $applied) { throw 'Declining Restore changed spectrum cache draft/store.' }
        $restoreScope=Without-LiveOptions $applied -EditorPalette
        Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'
        $s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.spectrum_cache_memory -eq 128 -and $s.fields.spectrumCacheMemory -ceq '128' -and !$s.fields.apply_enabled}
        $restored=Disk-Defaults
        if ((Without-LiveOptions $restored -EditorPalette) -cne $restoreScope) { throw 'Restore changed configuration outside the editable scope.' }
        [IO.File]::WriteAllText((Join-Path $outputPath 'spectrum-cache-restored-config.json'),$restored)
        Spectrum-Unchanged $s $baseline $events
        Click 'cancel'; $null=Wait-State {param($s) !$s.open}; $null=Open-Preferences
        $s=Ensure-Target 'spectrumCacheMemory'
        if ($s.spectrum_cache_memory -ne 128 -or $s.fields.spectrumCacheMemory -cne '128' -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $restored) { throw 'Cancel/reopen undid immediate spectrum cache defaults.' }
        $result.assertions += 'Actual native Preferences NumericSpinner rejects invalid Unicode text/fraction/adjacent out-of-range values without rewriting or Apply; inclusive 2/1024 boundaries and one-MB up/down; Cancel discard, one-key 257 MB Apply/persistence/reopen; Restore No preserves draft and Yes immediately restores 128 with the editable scope that later Cancel cannot undo; complete source ASS/history/selection/UTF16 caret and pending invalid metadata/timing preserved; UI/config oracle only, no renderer-memory claim'
    }
    $s=Capture-Layout $s
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Spectrum-Unchanged $s $baseline $events
    Click 'discardDraft'; $null=Wait-State {param($s) !$s.draft}
    Click 'finish'
    if ($session.WaitForExit(5000) -ne 0) { throw 'Spectrum cache fixture exited unsuccessfully.' }
    $fixtureResult=Read-SharedText (Join-Path $outputPath 'fixture-result.txt')
    if (!$fixtureResult.StartsWith('STATUS passed',[StringComparison]::Ordinal)) { throw $fixtureResult }
    $finalEvents=@(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if (($finalEvents -join "`n") -cne ($events -join "`n")) { throw 'Final spectrum cache source ASS differs from independent literals.' }
    $result.status='passed'; $result.normal_exit=$true
}
function FontCatalog-Capture([string] $Label, [string] $Target) {
    $before=Wait-State {param($s) $s.geometry_ready}
    Key $Target 'F10'
    $s=Wait-State {param($s) $s.captureDone -eq ($before.captureDone+1)}
    $s | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath (Join-Path $outputPath "font-catalog-$Label.json") -Encoding utf8NoBOM
    $script:fontCatalogResults.states[$Label]=$s
    $script:fontCatalogResults.boundaries += [ordered]@{name=$Label;state_file="font-catalog-$Label.json";capture_file="preferences-$($s.captureDone).bmp";generation=$s.font_catalog.generation;build_count=$s.font_catalog.build_count;completed=$s.font_catalog.completed}
    return $s
}
function FontCatalog-Unchanged($State, $Baseline, [string] $Store, [string] $ParentFace, [string] $ParentSize) {
    Grid-Unchanged $State $Baseline
    if (($State.options | ConvertTo-Json -Depth 20 -Compress) -cne ($Baseline.options | ConvertTo-Json -Depth 20 -Compress) -or
        $State.applied -ne 0 -or $State.grid.face -cne 'Tahoma' -or $State.grid.size -ne 11 -or
        $State.grid.first -ne $Baseline.grid.first -or $State.grid.total -ne $Baseline.grid.total -or
        $State.editor_font_face -cne $Baseline.editor_font_face -or $State.editor_font_size -ne $Baseline.editor_font_size -or
        ($State.open -and ($State.fields.gridFontFace -cne $ParentFace -or $State.fields.gridFontSize -cne $ParentSize)) -or
        (Get-Content -Raw (Join-Path $outputPath 'profile/user/config.json')) -cne $Store) {
        throw 'Font catalog readiness changed parent preference draft, runtime options, native grid/editor font, viewport or persisted bytes.'
    }
}
function FontCatalog-InvalidDraft($State) {
    if (!$State.picker.open -or !$State.picker.session_open -or $State.picker.face -cne 'Courier New' -or $State.picker.size -cne '1.234' -or
        !$State.picker.bold -or $State.picker.italic -or $State.picker.underline -or
        $State.picker.face_caret_begin -ne 0 -or $State.picker.face_caret_end -ne 3 -or
        $State.picker.accept_enabled -or $State.picker.size_up_enabled -or $State.picker.size_down_enabled) {
        throw 'Actual ready transition altered raw invalid font draft, UTF-16 face selection, style checks or invalid Accept/step disabling.'
    }
}
function FontCatalog-FrozenPopup($State, $Baseline) {
    if (!$State.picker.family_popup_open -or $State.picker.family_count -ne $Baseline.picker.family_count -or
        ($State.picker.family_labels | ConvertTo-Json -Compress) -cne ($Baseline.picker.family_labels | ConvertTo-Json -Compress) -or
        $State.picker.information -cne $Baseline.picker.information -or $State.picker.status -cne $Baseline.picker.status) {
        throw 'Catalog publication replaced or reordered actual popup family labels, information or status while the popup remained open.'
    }
}
function Run-FontCatalog {
    $script:fontCatalogResults=[ordered]@{status='running';groups=@();boundaries=@();states=[ordered]@{}}
    try {
        $initial=Wait-State {param($s) !$s.open -and $s.geometry_ready}
        Same-Options $initial @($true,$true,$false,$false,$true,$true) '' 10 16
        $store=Get-Content -Raw (Join-Path $outputPath 'profile/user/config.json')
        $originalTree=($store | ConvertFrom-Json -AsHashtable | ConvertTo-Json -Depth 100 -Compress)
        Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
        Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath)); Click 'fileAccept'
        $s=Wait-State {param($s) $s.loaded -and !$s.loading -and $s.grid.rows.Count -gt 0}
        $script:gridEvents=@(Get-Content 'tests/smoke/fixtures/gacui/preferences.ass.in' | Where-Object {$_ -match '^(Dialogue|Comment):'})
        Same-Document $s $script:gridEvents
        Text 'start' '0:00:01.37'; Text 'end' '0:00:04.29'
        Text 'actor' 'Pending Actor Ω'; Text 'effect' 'Pending Effect café'; Text 'layer' '-'; Text 'margin' 'oops'
        $baseline=Grid-FocusBodySelection
        if (!$baseline.draft -or $baseline.owner_fields.start -cne '0:00:01.37' -or $baseline.owner_fields.end -cne '0:00:04.29' -or
            $baseline.owner_fields.actor -cne 'Pending Actor Ω' -or $baseline.owner_fields.effect -cne 'Pending Effect café' -or
            $baseline.owner_fields.layer -cne '-' -or $baseline.owner_fields.margin -cne 'oops' -or
            $baseline.owner_fields.body -cne '{\i1}A b, 😀—z!' -or ($baseline.body_caret -join ',') -cne '0,0,0,3' -or
            ($baseline.selection -join ',') -cne '3,0,3') { throw 'Independent complex font catalog owner draft was not reached.' }
        $null=Open-Preferences; Click 'page:interface'; $null=Ensure-Target 'gridFontSize'
        Text 'gridFontFace' 'Arial'; Text 'gridFontSize' '20'; Click 'chooseGridFont'
        $cold=Wait-State {param($s) $s.picker.open -and $s.picker.session_open -and $s.picker.face -ceq 'Arial' -and $s.picker.size -ceq '20' -and
            !$s.font_catalog.ready -and $s.font_catalog.gate_waiting -and $s.font_catalog.build_count -eq 1 -and $s.font_catalog.completed -eq 0}
        if (!$cold.picker.information.Contains('Catalog match: Font catalog unavailable')) { throw 'Cold real font picker must report the unavailable catalog without a waiting lookup.' }
        $generation=$cold.font_catalog.generation
        $firstWindow=(Resolve-Target 'pickerFace').id
        $script:fontCatalogResults.first_window_id=$firstWindow
        FontCatalog-Unchanged $cold $baseline $store 'Arial' '20'
        $null=FontCatalog-Capture 'cold-open' 'pickerFace'
        Text 'pickerFace' 'Courier New'; Text 'pickerSize' '1.234'; Click 'pickerBold'
        Click 'pickerFace'; Key 'pickerFace' 'Home'
        for ($step=0; $step -lt 3; $step++) { Key 'pickerFace' 'Shift+Right' }
        $draft=Wait-State {param($s) $s.picker.face -ceq 'Courier New' -and $s.picker.size -ceq '1.234' -and $s.picker.bold -and
            $s.picker.face_caret_begin -eq 0 -and $s.picker.face_caret_end -eq 3 -and $s.picker.face_focused}
        FontCatalog-InvalidDraft $draft
        $draft=FontCatalog-Capture 'invalid-draft' 'pickerFace'
        $family=Resolve-Target 'pickerFamily'
        $null=Request 'IO' $family.id "!LeftClick:$($family.target.bounds.x2-8),$($family.target.center[1])"
        $popup=Wait-State {param($s) $s.picker.family_popup_open}
        FontCatalog-InvalidDraft $popup
        if ($popup.font_catalog.ready -or $popup.picker.family_count -lt 1 -or !$popup.picker.information.Contains('Catalog match: Font catalog unavailable')) { throw 'Cold popup must expose actual matching families while the catalog gate remains held.' }
        $popup=FontCatalog-Capture 'popup-before-publication' 'pickerFace'
        Key 'pickerFace' 'Ctrl+Shift+F8'
        $published=Wait-State {param($s) $s.font_catalog.ready -and $s.font_catalog.has_arial -and $s.font_catalog.has_courier_new -and
            !$s.font_catalog.gate_waiting -and $s.font_catalog.build_count -eq 1 -and $s.font_catalog.completed -eq 1}
        if ($published.font_catalog.generation -ne $generation) { throw 'Real catalog publication changed cache generation.' }
        FontCatalog-FrozenPopup $published $popup
        FontCatalog-InvalidDraft $published
        FontCatalog-Unchanged $published $baseline $store 'Arial' '20'
        $popupInterval=[Diagnostics.Stopwatch]::StartNew()
        do {
            $published=Wait-State {param($s) $s.geometry_ready}
            FontCatalog-FrozenPopup $published $popup
            FontCatalog-InvalidDraft $published
            FontCatalog-Unchanged $published $baseline $store 'Arial' '20'
            Start-Sleep -Milliseconds 16
        } while ($popupInterval.ElapsedMilliseconds -lt 250)
        $published=FontCatalog-Capture 'published-popup-frozen' 'pickerFace'
        FontCatalog-FrozenPopup $published $popup
        FontCatalog-InvalidDraft $published
        FontCatalog-Unchanged $published $baseline $store 'Arial' '20'
        $script:fontCatalogResults.groups += 'FontCatalogPopupDefersListReplacement'
        Key 'pickerFamily' 'Esc'
        $ready=Wait-State {param($s) $s.picker.open -and !$s.picker.family_popup_open -and $s.picker.information.Contains('Catalog match: Exact') -and
            $s.picker.information.Contains('Localized family name: Courier New')}
        $readyWindow=(Resolve-Target 'pickerFace').id
        $script:fontCatalogResults.ready_window_id=$readyWindow
        if ($readyWindow -cne $firstWindow -or $ready.font_catalog.generation -ne $generation -or
            $ready.font_catalog.build_count -ne 1 -or $ready.font_catalog.completed -ne 1) { throw 'Ready catalog did not update the original live picker from the same cache generation.' }
        FontCatalog-InvalidDraft $ready
        FontCatalog-Unchanged $ready $baseline $store 'Arial' '20'
        $ready=FontCatalog-Capture 'ready-invalid-draft' 'pickerFace'
        FontCatalog-InvalidDraft $ready
        FontCatalog-Unchanged $ready $baseline $store 'Arial' '20'
        $adoptedFamilyLabels=$ready.picker.family_labels | ConvertTo-Json -Compress
        $script:fontCatalogResults.groups += 'ColdFontCatalogPublishesWithoutWaitingLookup','FontCatalogReadyPreservesInvalidDraftAndCaret'
        Text 'pickerSize' '8'; $null=Wait-State {param($s) $s.picker.size -ceq '8' -and $s.picker.accept_enabled}
        Click 'pickerAccept'; $accepted=Wait-State {param($s) !$s.picker.session_open -and $s.fields.gridFontFace -ceq 'Courier New' -and $s.fields.gridFontSize -ceq '8'}
        FontCatalog-Unchanged $accepted $baseline $store 'Courier New' '8'
        $null=FontCatalog-Capture 'accepted-parent-draft-only' 'gridFontFace'
        Click 'chooseGridFont'
        $warm=Wait-State {param($s) $s.picker.open -and $s.picker.information.Contains('Catalog match: Exact') -and
            $s.picker.information.Contains('Localized family name: Courier New')}
        if ($warm.font_catalog.generation -ne $generation -or $warm.font_catalog.build_count -ne 1 -or $warm.font_catalog.completed -ne 1 -or
            ($warm.picker.family_labels | ConvertTo-Json -Compress) -cne $adoptedFamilyLabels) {
            throw 'Adopted actual family list differs from an independently constructed warm picker using the same ready snapshot.'
        }
        FontCatalog-Unchanged $warm $baseline $store 'Courier New' '8'
        $null=FontCatalog-Capture 'warm-list-matches-adopted' 'pickerFace'
        Click 'pickerCancel'; $warmClosed=Wait-State {param($s) !$s.picker.session_open -and !$s.picker.open}
        FontCatalog-Unchanged $warmClosed $baseline $store 'Courier New' '8'
        Key 'gridFontFace' 'Ctrl+Shift+F9'
        $invalidated=Wait-State {param($s) !$s.font_catalog.ready -and $s.font_catalog.generation -eq ($generation+1) -and $s.font_catalog.build_count -eq 1}
        Click 'chooseGridFont'
        $second=Wait-State {param($s) $s.picker.open -and !$s.font_catalog.ready -and $s.font_catalog.gate_waiting -and
            $s.font_catalog.build_count -eq 2 -and $s.font_catalog.completed -eq 1}
        if ($second.picker.face -cne 'Courier New' -or $second.picker.size -cne '8' -or
            !$second.picker.information.Contains('Catalog match: Font catalog unavailable')) { throw 'Second actual cold picker did not use the accepted parent draft and held fresh generation.' }
        FontCatalog-Unchanged $second $baseline $store 'Courier New' '8'
        $null=FontCatalog-Capture 'second-cold-before-cancel' 'pickerFace'
        Click 'pickerCancel'; $cancelled=Wait-State {param($s) !$s.picker.session_open -and !$s.picker.open}
        FontCatalog-Unchanged $cancelled $baseline $store 'Courier New' '8'
        $null=FontCatalog-Capture 'closed-before-publication' 'gridFontFace'
        Key 'gridFontFace' 'Ctrl+Shift+F8'
        $late=Wait-State {param($s) $s.font_catalog.ready -and !$s.font_catalog.gate_waiting -and $s.font_catalog.build_count -eq 2 -and $s.font_catalog.completed -eq 2}
        if ($late.picker.open -or $late.picker.session_open -or $late.font_catalog.generation -ne ($generation+1) -or
            !$late.font_catalog.has_arial -or !$late.font_catalog.has_courier_new) { throw 'Late real publication reopened a cancelled picker or published the wrong generation/catalog.' }
        FontCatalog-Unchanged $late $baseline $store 'Courier New' '8'
        $null=FontCatalog-Capture 'late-publication-after-cancel' 'gridFontFace'
        $script:fontCatalogResults.groups += 'FontCatalogClosedWindowIgnoresLatePublication'
        Click 'chooseGridFont'
        $reopened=Wait-State {param($s) $s.picker.open -and $s.picker.information.Contains('Catalog match: Exact') -and
            $s.picker.information.Contains('Localized family name: Courier New')}
        if ($reopened.picker.face -cne 'Courier New' -or $reopened.picker.size -cne '8' -or !$reopened.picker.accept_enabled -or
            !$reopened.font_catalog.ready -or $reopened.font_catalog.generation -ne ($generation+1) -or
            $reopened.font_catalog.build_count -ne 2 -or $reopened.font_catalog.completed -ne 2) { throw 'Reopened real picker did not immediately consume the ready snapshot without another build.' }
        FontCatalog-Unchanged $reopened $baseline $store 'Courier New' '8'
        $null=FontCatalog-Capture 'reopened-ready-no-build' 'pickerFace'
        Click 'pickerCancel'; $s=Wait-State {param($s) !$s.picker.session_open}
        FontCatalog-Unchanged $s $baseline $store 'Courier New' '8'
        Click 'cancel'; $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
        FontCatalog-Unchanged $s $baseline $store 'Courier New' '8'
        $null=Open-Preferences; Click 'page:interface'; $s=Ensure-Target 'gridFontSize'
        if ($s.fields.gridFontFace -cne 'Tahoma' -or $s.fields.gridFontSize -cne '8' -or $s.fields.apply_enabled) { throw 'Parent Cancel did not discard accepted picker drafts and reload independent grid option defaults.' }
        FontCatalog-Unchanged $s $baseline $store 'Tahoma' '8'
        Click 'cancel'; $null=Wait-State {param($s) !$s.open}
        $script:fontCatalogResults.groups += 'FontCatalogReopenUsesReadySnapshot'
        Key 'body' 'Ctrl+Shift+D'; $s=Wait-State {param($s) !$s.draft}
        Same-Document $s $script:gridEvents
        $null=FontCatalog-Capture 'parent-cancel-and-owner-cleanup' 'body'
        Click 'finish'
        if ($session.WaitForExit(5000) -ne 0 -or !(Get-Content -Raw (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) { throw 'Font catalog fixture did not complete with normal passed exit.' }
        $actual=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
        if (($actual -join "`n") -cne ($script:gridEvents -join "`n")) { throw 'Final literal font catalog ASS events differ from source.' }
        $finalStore=Get-Content -Raw (Join-Path $outputPath 'profile/user/config.json')
        if ($finalStore -cne $store -or ($finalStore | ConvertFrom-Json -AsHashtable | ConvertTo-Json -Depth 100 -Compress) -cne $originalTree) { throw 'Final complete persisted option tree/bytes differ after all font catalog operations.' }
        $script:fontCatalogResults.status='passed'
        $result.assertions += $script:fontCatalogResults.groups
        $result.status='passed'; $result.normal_exit=$true
    } catch {
        $script:fontCatalogResults.status='failed'; $script:fontCatalogResults.error=$_.Exception.ToString(); throw
    } finally {
        $script:fontCatalogResults | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath (Join-Path $outputPath 'font-catalog-results.json') -Encoding utf8NoBOM
    }
}
function Run-GridFont {
    $initial = Wait-State {param($s) !$s.open -and $s.geometry_ready}
    if ($initial.grid.face -cne 'Arial' -or $initial.grid.size -ne 27) { throw 'Isolated startup option seed did not reach the actual grid before document load.' }
    Click 'load'
    $s=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $null -ne $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath)); Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and $s.grid.rows.Count -gt 0}
    Same-Document $s $script:gridEvents; Grid-Font $s 'Arial' 27
    Click 'gridRow0'; Key 'grid' 'Home'
    for ($step=0; $step -lt 3; $step++) { Key 'grid' 'Shift+Down' }
    $s=Wait-State {param($s) $s.active -eq 3 -and ($s.grid.selected -join ',') -ceq '0,1,2,3'}
    $target=Resolve-Target 'grid'
    $tree=(Request 'Controls') | ConvertFrom-Json
    $pending=[Collections.Generic.Stack[object]]::new(); $pending.Push($tree.MainWindow.composition)
    $splitters=@(while ($pending.Count) {
        $node=$pending.Pop()
        if ($node.cursor -ceq 'SizeWE' -and (Contains-Bounds $target.target.bounds $node.bounds)) { $node }
        foreach ($child in $node.children) { $pending.Push($child) }
    }) | Sort-Object {$_.bounds.x1}
    if ($splitters.Count -ne 12) { throw 'Actual grid HTTP tree must expose twelve native SizeWE header splitters.' }
    $beforeDrag=Wait-State {param($s) $s.geometry_ready}; Grid-Columns $beforeDrag; $initialLineWidth=$beforeDrag.grid.columns[0]
    $splitter=$splitters[0].bounds
    $x=[int](($splitter.x1+$splitter.x2)/2); $y=[int](($splitter.y1+$splitter.y2)/2)
    $splitter | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'grid-column-splitter.json') -Encoding utf8NoBOM
    $null=Request 'IO' $target.id "!MouseMove:$x,$y"
    $null=Request 'IO' $target.id "!LeftDown:$x,$y"
    $null=Request 'IO' $target.id "!MouseMove:$($x+35),$y"
    $null=Request 'IO' $target.id "!LeftUp:$($x+35),$y"
    $s=Wait-State {param($s) $s.geometry_ready -and $s.grid.manual_columns[0] -and $s.grid.columns[0] -gt $initialLineWidth}
    Grid-Scroll 12
    $s=Wait-State {param($s) $s.grid.first -ge 20 -and $s.grid.first -lt 130}
    Click 'body'; Key 'body' 'Ctrl+Home'; Key 'body' 'Shift+Right'; Key 'body' 'Shift+Right'; Key 'body' 'Shift+Right'
    Text 'start' '0:00:01.37'; Text 'end' '0:00:04.29'; Text 'actor' 'Pending Actor Ω'; Text 'effect' 'Pending Effect café'; Text 'layer' '-'; Text 'margin' 'oops'
    $baseline=Wait-State {param($s) $s.draft -and $s.owner_fields.margin -ceq 'oops'}
    if (($baseline.body_caret -join ',') -cne '0,0,0,3') { throw 'Independent UTF-16 body selection oracle not reached.' }
    $before=$baseline.captureDone; Key 'body' 'F10'; $null=Wait-State {param($s) $s.captureDone -eq ($before+1)}
    Click 'viewMenu'; $null=Wait-State {param($s) $null -ne $s.targets.optionsMenu}; Click 'optionsMenu'
    $s=Wait-State {param($s) $s.open -and $s.layout_ready}; Check-Readonly $s
    Click 'page:interface'; $s=Ensure-Target 'gridFontSize'
    if ($s.fields.gridFontFace -cne 'Arial' -or $s.fields.gridFontSize -cne '20') { throw 'Preferences did not load grid startup seed.' }
    Text 'gridFontSize' 'bad'; $s=Wait-State {param($s) !$s.fields.apply_enabled -and !$s.fields.accept_enabled -and !$s.fields.choose_grid_enabled -and !$s.fields.gridFontUp_enabled -and !$s.fields.gridFontDown_enabled}
    Text 'gridFontSize' '1'; $s=Wait-State {param($s) !$s.fields.gridFontDown_enabled -and $s.fields.gridFontUp_enabled}
    Text 'gridFontSize' '10000'; $s=Wait-State {param($s) !$s.fields.gridFontUp_enabled -and $s.fields.gridFontDown_enabled}
    Text 'gridFontSize' '10001'; $s=Wait-State {param($s) !$s.fields.choose_grid_enabled -and !$s.fields.accept_enabled}
    Text 'gridFontSize' '20'; Click 'gridFontUp'; $s=Wait-State {param($s) $s.fields.gridFontSize -ceq '21'}; Click 'gridFontDown'; $s=Wait-State {param($s) $s.fields.gridFontSize -ceq '20'}
    Click 'gridFontSize'; $ups=$s.fields.grid_font_key_ups; $target=Resolve-Target 'gridFontSize'
    $null=Request 'IO' $target.id '!KeyDown:Down'; $s=Wait-State {param($s) $s.fields.gridFontSize -ceq '19'}
    $null=Request 'IO' $target.id '!KeyUp:Down'; $s=Wait-State {param($s) $s.fields.grid_font_key_ups -eq ($ups+1)}
    if ($s.fields.gridFontSize -cne '19') { throw 'Grid font spinner key-up repeated the step.' }
    Text 'gridFontSize' '20'; Click 'chooseGridFont'; $s=Wait-State {param($s) $s.picker.open -and $s.picker.face -ceq 'Arial' -and $s.picker.size -ceq '20'}
    $before=$s.captureDone; Key 'pickerFace' 'F10'; $s=Wait-State {param($s) $s.captureDone -eq ($before+1)}
    Text 'pickerSize' '9'; Click 'pickerCancel'; $s=Wait-State {param($s) !$s.picker.open}
    if ($s.fields.gridFontSize -cne '20') { throw 'Font picker Cancel changed preference draft.' }
    Click 'chooseGridFont'; $null=Wait-State {param($s) $s.picker.open}; Text 'pickerFace' 'Tahoma'; Text 'pickerSize' '8'; Click 'pickerAccept'
    $s=Wait-State {param($s) !$s.picker.open -and $s.fields.gridFontFace -ceq 'Tahoma' -and $s.fields.gridFontSize -ceq '8'}
    Grid-Font $s 'Arial' 27; Grid-Unchanged $s $baseline
    $s=Capture-Layout $s; Click 'apply'; $small=Wait-State {param($s) !$s.fields.apply_enabled -and $s.grid.size -eq 11 -and $s.grid.total -lt $baseline.grid.total -and $s.grid.rows.Count -gt 0 -and $s.grid.rows[0].height -lt $baseline.grid.rows[0].height}
    @($baseline,$small) | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath 'grid-font-size-transition.json') -Encoding utf8NoBOM
    Grid-Font $small 'Tahoma' 11; Grid-Unchanged $small $baseline
    if ($small.grid.first -ne $baseline.grid.first -or $small.grid.total -ge $baseline.grid.total -or $small.grid.rows[0].height -ge $baseline.grid.rows[0].height -or $small.editor_font_size -ne $baseline.editor_font_size) { throw 'Large-to-small actual row height/scroll extent/row anchor or grid-only contract failed.' }
    Text 'gridFontSize' '24'; Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Grid-Font $s 'Tahoma' 11; Grid-Unchanged $s $baseline
    Click 'open'; $s=Wait-State {param($s) $s.open -and $s.layout_ready}
    if ($s.fields.gridFontSize -cne '8' -or $s.fields.gridFontFace -cne 'Tahoma') { throw 'Reopen kept cancelled grid font draft.' }
    Click 'page:interface'; Text 'gridFontFace' 'Arial'; Text 'gridFontSize' '20'; Click 'apply'; $s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.grid.size -eq 27}
    Grid-Font $s 'Arial' 27; Grid-Unchanged $s $baseline
    $store=Without-LiveOptions (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')); $generation=$s.generation
    Text 'gridFontSize' '17'; Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm}; if ($s.fields.gridFontSize -cne '17' -or $s.generation -ne $generation) { throw 'Restore No changed grid draft/generation.' }
    Grid-Font $s 'Arial' 27; Grid-Unchanged $s $baseline
    Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled -and $s.grid.size -eq 11}
    Grid-Font $s 'Tahoma' 11; Grid-Unchanged $s $baseline; Check-Readonly $s
    $raw=Disk-Defaults; if ((Without-LiveOptions $raw) -cne $store) { throw 'Restore wrote outside exactly capability-gated editable effective preference keys.' }
    [IO.File]::WriteAllText((Join-Path $outputPath 'restore-immediate-config.json'),$raw)
    $s=Capture-Layout $s; Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Grid-Unchanged $s $baseline
    Grid-Scroll 8; $new=Wait-State {param($s) $s.grid.first -gt $small.grid.first}; Grid-Font $new 'Tahoma' 11; Grid-Unchanged $new $baseline
    $target=Resolve-Target 'grid'; $null=Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])"; $null=Request 'IO' $target.id '!MouseWheelUp:50'
    $s=Wait-State {param($s) $s.grid.first -eq 0}; Grid-Font $s 'Tahoma' 11; Grid-Unchanged $s $baseline
    if (@($s.grid.rows | Where-Object {$_.row -eq 3 -and $_.bold -and $_.selected}).Count -ne 1) { throw 'Re-realized non-first active selected row lost bold font.' }
    $before=$s.captureDone; Key 'body' 'F10'; $s=Wait-State {param($s) $s.captureDone -eq ($before+1)}
    $s | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath 'grid-font-final-state.json') -Encoding utf8NoBOM
    Click 'discardDraft'; $s=Wait-State {param($s) !$s.draft}; Same-Document $s $script:gridEvents
    Click 'finish'; if ($session.WaitForExit(5000) -ne 0) { throw 'Grid font fixture exited unsuccessfully.' }
    if (!(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) { throw 'Grid font fixture did not publish passed completion.' }
    $actual=@(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if (($actual -join "`n") -cne ($script:gridEvents -join "`n")) { throw 'Final complete grid-font ASS events differ from independent source oracle.' }
    $result.assertions += 'Isolated startup seed; actual View/Options, grid font spinner bounds and key-up, native font picker Accept/Cancel, Apply/Cancel/reopen and immediate capability-gated Restore No/Yes including all 13 Grid colors; actual realized row fonts/active bold/selection, 20pt=27px to 8pt=11px row/scroll shrink, middle-row anchor/custom column widths, new realized rows, independent ASS/history/source/revision/selection events and pending metadata/timing/UTF-16 selection; F10 frames and complete state retained'
    $result.status='passed'; $result.normal_exit=$true
}

function Grid-Texts($State, [string] $Replacement, [int] $Mode = 1) {
    if ($State.grid.override_mode -ne $Mode -or $State.grid.rows.Count -lt 4) { throw 'Actual Replace-mode realized grid must expose representative text rows.' }
    foreach ($row in $State.grid.rows) {
        $number=$row.row
        $expected=switch ($number % 4) {
            0 { "Row $number ${Replacement}A😀${Replacement}B café!" }
            1 { "Row $number plain Ω😀!" }
            2 { "Row $number ${Replacement}A${Replacement}" }
            3 { "Row $number ${Replacement}${Replacement}終😀" }
        }
        if ($Mode -eq 0) {
            $expected=switch ($number % 4) {
                0 { "Row $number {\i1}A😀{\b1}B café!" }
                1 { "Row $number plain Ω😀!" }
                2 { "Row $number {\i1}A{tail" }
                3 { "Row $number {\i1}{\b1}終😀" }
            }
        }
        if ($row.text -cne $expected) { throw "Actual realized text row $number differs from independent literal override projection: $($row.text)" }
    }
}
function Grid-DisplayUnchanged($State, $Baseline) {
    Grid-Unchanged $State $Baseline
    if ($State.grid.override_mode -ne 1 -or $State.grid.first -ne $Baseline.grid.first -or $State.grid.position -ne $Baseline.grid.position -or
        $State.grid.total -ne $Baseline.grid.total -or $State.grid.page -ne $Baseline.grid.page -or $State.grid.face -cne $Baseline.grid.face -or
        $State.grid.size -ne $Baseline.grid.size -or $State.editor_font_size -ne $Baseline.editor_font_size) { throw 'Replacement-only preference changed display mode, viewport, row metrics or fonts.' }
}
function Wait-GridTexts([string] $Replacement) {
    return Wait-State {
        param($s)
        if ($s.fields.apply_enabled -or $s.options.grid_override_replacement -cne $Replacement -or $s.grid.rows.Count -lt 4) { return $false }
        $number=$s.grid.rows[0].row
        $expected=switch ($number % 4) {
            0 { "Row $number ${Replacement}A😀${Replacement}B café!" }
            1 { "Row $number plain Ω😀!" }
            2 { "Row $number ${Replacement}A${Replacement}" }
            3 { "Row $number ${Replacement}${Replacement}終😀" }
        }
        return $s.grid.rows[0].text -ceq $expected
    }
}
function Run-GridDisplay {
    $initial=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    if ($initial.options.grid_override_replacement -cne 'old◇' -or $initial.grid.override_mode -ne 1) { throw 'Isolated replacement string/Replace-mode startup seed differs.' }
    Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $null -ne $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath)); Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and $s.grid.rows.Count -gt 0}
    Same-Document $s $script:gridEvents; Grid-Font $s 'Tahoma' 11; Grid-Texts $s 'old◇'
    Click 'gridRow0'; Key 'grid' 'Home'
    for ($step=0; $step -lt 3; $step++) { Key 'grid' 'Shift+Down' }
    $s=Wait-State {param($s) $s.active -eq 3 -and ($s.grid.selected -join ',') -ceq '0,1,2,3'}
    $target=Resolve-Target 'grid'
    $tree=(Request 'Controls') | ConvertFrom-Json
    $pending=[Collections.Generic.Stack[object]]::new(); $pending.Push($tree.MainWindow.composition)
    $splitters=@(while ($pending.Count) {
        $node=$pending.Pop()
        if ($node.cursor -ceq 'SizeWE' -and (Contains-Bounds $target.target.bounds $node.bounds)) { $node }
        foreach ($child in $node.children) { $pending.Push($child) }
    }) | Sort-Object {$_.bounds.x1}
    if ($splitters.Count -ne 12) { throw 'Actual grid HTTP tree must expose twelve native SizeWE header splitters.' }
    $beforeDrag=Wait-State {param($s) $s.geometry_ready}; Grid-Columns $beforeDrag; $initialLineWidth=$beforeDrag.grid.columns[0]
    $splitter=$splitters[0].bounds
    $x=[int](($splitter.x1+$splitter.x2)/2); $y=[int](($splitter.y1+$splitter.y2)/2)
    $splitter | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'grid-column-splitter.json') -Encoding utf8NoBOM
    $null=Request 'IO' $target.id "!MouseMove:$x,$y"
    $null=Request 'IO' $target.id "!LeftDown:$x,$y"
    $null=Request 'IO' $target.id "!MouseMove:$($x+35),$y"
    $null=Request 'IO' $target.id "!LeftUp:$($x+35),$y"
    $s=Wait-State {param($s) $s.geometry_ready -and $s.grid.manual_columns[0] -and $s.grid.columns[0] -gt $initialLineWidth}
    Grid-Scroll 12; $s=Wait-State {param($s) $s.grid.first -ge 20 -and $s.grid.first -lt 130}
    Click 'body'; Key 'body' 'Ctrl+Home'; Key 'body' 'Shift+Right'; Key 'body' 'Shift+Right'; Key 'body' 'Shift+Right'
    Text 'start' '0:00:01.37'; Text 'end' '0:00:04.29'; Text 'actor' 'Pending Actor Ω'; Text 'effect' 'Pending Effect café'; Text 'layer' '-'; Text 'margin' 'oops'
    $baseline=Wait-State {param($s) $s.draft -and $s.owner_fields.margin -ceq 'oops'}
    if (($baseline.body_caret -join ',') -cne '0,0,0,3' -or $baseline.owner_fields.body -cne 'Row 3 {\i1}{\b1}終😀') { throw 'Independent GridDisplay pending body/UTF-16 selection baseline differs.' }
    Grid-Texts $baseline 'old◇'
    $before=$baseline.captureDone; Key 'body' 'F10'; $null=Wait-State {param($s) $s.captureDone -eq ($before+1)}
    Click 'viewMenu'; $null=Wait-State {param($s) $null -ne $s.targets.optionsMenu}; Click 'optionsMenu'
    $s=Wait-State {param($s) $s.open -and $s.layout_ready}; Check-Readonly $s
    Click 'page:interface'; $s=Ensure-Target 'gridOverrideReplacement'
    if (@($s.previews | Where-Object name -ceq 'gridOverrideReplacement')[0].value -cne 'old◇') { throw 'Actual replacement Preferences field did not load complete seed string.' }
    Text 'gridOverrideReplacement' 'Ω😀字'; $s=Wait-State {param($s) $s.fields.apply_enabled -and @($s.previews | Where-Object name -ceq 'gridOverrideReplacement')[0].value -ceq 'Ω😀字'}
    Grid-Texts $s 'old◇'; Grid-DisplayUnchanged $s $baseline
    $s=Capture-Layout $s; Click 'apply'; $multi=Wait-GridTexts 'Ω😀字'
    Grid-Texts $multi 'Ω😀字'; Grid-DisplayUnchanged $multi $baseline
    @($baseline,$multi) | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath 'grid-display-multichar-transition.json') -Encoding utf8NoBOM
    Text 'gridOverrideReplacement' 'CANCEL◇'; Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Grid-Texts $s 'Ω😀字'; Grid-DisplayUnchanged $s $baseline
    $before=$s.captureDone; Key 'body' 'F10'; $s=Wait-State {param($s) $s.captureDone -eq ($before+1)}
    Click 'open'; $s=Wait-State {param($s) $s.open -and $s.layout_ready}; Click 'page:interface'; $s=Ensure-Target 'gridOverrideReplacement'
    if (@($s.previews | Where-Object name -ceq 'gridOverrideReplacement')[0].value -cne 'Ω😀字' -or $s.fields.apply_enabled) { throw 'Cancel/reopen changed complete applied replacement string.' }
    Text 'gridOverrideReplacement' ''; $s=Wait-State {param($s) $s.fields.apply_enabled -and @($s.previews | Where-Object name -ceq 'gridOverrideReplacement')[0].value -ceq ''}
    Click 'apply'; $empty=Wait-GridTexts ''; Grid-Texts $empty ''; Grid-DisplayUnchanged $empty $baseline
    if ((Read-SharedText (Join-Path $outputPath 'profile/user/config.json') | ConvertFrom-Json).Subtitle.Grid.'Hide Overrides Char' -cne '') { throw 'Empty replacement was not persisted as the full empty string.' }
    @($multi,$empty) | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath 'grid-display-empty-transition.json') -Encoding utf8NoBOM
    $store=Without-LiveOptions (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')); $generation=$empty.generation
    Text 'gridOverrideReplacement' 'Pending😀'; Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'; $s=Wait-State {param($s) !$s.confirm}
    if ($s.generation -ne $generation -or @($s.previews | Where-Object name -ceq 'gridOverrideReplacement')[0].value -cne 'Pending😀') { throw 'Restore No changed complete pending replacement or generation.' }
    Grid-Texts $s ''; Grid-DisplayUnchanged $s $baseline
    Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled}
    Grid-Texts $s '☀'; Grid-DisplayUnchanged $s $baseline; Check-Readonly $s
    if (@($s.previews | Where-Object name -ceq 'gridOverrideReplacement')[0].value -cne '☀') { throw 'Restore did not project literal wx default U+2600 SUN.' }
    $raw=Disk-Defaults; if ((Without-LiveOptions $raw) -cne $store) { throw 'Restore wrote outside exactly capability-gated editable effective keys, including changing display mode.' }
    [IO.File]::WriteAllText((Join-Path $outputPath 'restore-immediate-config.json'),$raw)
    $s=Capture-Layout $s; Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Grid-Texts $s '☀'; Grid-DisplayUnchanged $s $baseline
    Grid-Scroll 8; $new=Wait-State {param($s) $s.grid.first -gt $baseline.grid.first}; Grid-Texts $new '☀'; Grid-Unchanged $new $baseline
    $before=$new.captureDone; Key 'body' 'F10'; $s=Wait-State {param($s) $s.captureDone -eq ($before+1)}

    foreach ($mode in @(2,0,1)) {
        Click 'tagMode'; $s=Wait-State {param($s) $s.grid.override_mode -eq $mode}
        Grid-Texts $s $(if ($mode -eq 2) {''} else {'☀'}) $mode; Grid-Unchanged $s $baseline
        $before=$s.captureDone; Key 'body' 'F10'; $s=Wait-State {param($s) $s.captureDone -eq ($before+1)}
        $s | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath "grid-display-native-mode-$mode.json") -Encoding utf8NoBOM
    }
    $s | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath 'grid-display-final-state.json') -Encoding utf8NoBOM
    Click 'discardDraft'; $s=Wait-State {param($s) !$s.draft}; Same-Document $s $script:gridEvents
    Click 'finish'; if ($session.WaitForExit(5000) -ne 0 -or !(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) { throw 'GridDisplay fixture did not complete with normal passed exit.' }
    $actual=@(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if (($actual -join "`n") -cne ($script:gridEvents -join "`n")) { throw 'Final complete GridDisplay ASS differs from independent source events.' }
    $result.assertions += 'Native View/Options editable preview114 retains complete Unicode/non-BMP multichar and empty replacement strings; Apply updates actual realized labels with independent multiple/adjacent/no-tag/unterminated-tag literals; Cancel/reopen and immediate Restore No/Yes preserve mode while resetting exactly the capability-gated editable keys; multiple selection/nonfirst active/invalid metadata/timing/UTF16 caret/IDs/source/history/events/viewport/native columns preserved; new realized rows, native tag-mode toolbar cycles Hide/Show/Replace without document edits, F10 frames, paired actual texts and final ASS retained'
    $result.status='passed'; $result.normal_exit=$true
}

function Native-Click([string] $Name, [string] $Button = 'Left', [string] $Modifiers = '') {
    $target=Resolve-Target $Name
    $suffix=$(if ($Modifiers) {",$Modifiers"} else {''})
    $null=Request 'IO' $target.id "!${Button}Click:$($target.target.center[0]),$($target.target.center[1])$suffix"
}
function Focus-Preference {
    Click 'open'; $s=Wait-State {param($s) $s.open -and $s.layout_ready}
    Click 'page:interface'; return Ensure-Target 'gridFocusOnClick'
}
function Grid-HeaderFocus([bool] $Expected, [string] $Previous) {
    foreach ($button in @('Left','Right','Middle')) {
        Click $Previous
        $null=Wait-State {param($s) $s.focus.$Previous}
        Native-Click 'gridHeader' $button
        $s=Wait-State {param($s) $s.focus.grid -eq $Expected -and ($Expected -or $s.focus.$Previous)}
        if ($s.focus.host_grid -ne $Expected) { throw 'Actual owner host composition disagrees with native header focus contract.' }
    }
    return $s
}
function Grid-EmptyFocus([bool] $Expected) {
    foreach ($button in @('Left','Right','Middle')) {
        Click 'parameter'; $null=Wait-State {param($s) $s.focus.parameter}
        $target=Resolve-Target 'grid'
        $null=Request 'IO' $target.id "!${button}Click:$($target.target.center[0]),$($target.target.center[1])"
        $s=Wait-State {param($s) $s.focus.grid -eq $Expected -and ($Expected -or $s.focus.parameter)}
        Same-Document $s @()
        if ($s.focus.host_grid -ne $Expected) { throw 'Native empty-grid focus disagrees with owner host composition.' }
    }
    return $s
}
function Grid-FocusBodySelection {
    $previous=Wait-State {param($s) $s.geometry_ready}; $selectionEvents=$previous.source_events[3]
    Click 'body'; Key 'body' 'Ctrl+Home'
    for ($step=0; $step -lt 3; $step++) { Key 'body' 'Shift+Right' }
    return Wait-State {param($s) $s.focus.body -and $s.focus.host_body -and $s.source_events[3] -gt $selectionEvents -and ($s.body_caret -join ',') -ceq '0,0,0,3'}
}
function Grid-FocusSplitter([bool] $Expected, $Baseline) {
    $target=Resolve-Target 'grid'; $tree=(Request 'Controls') | ConvertFrom-Json
    $pending=[Collections.Generic.Stack[object]]::new(); $pending.Push($tree.MainWindow.composition)
    $splitters=@(while ($pending.Count) {
        $node=$pending.Pop()
        if ($node.cursor -ceq 'SizeWE' -and (Contains-Bounds $target.target.bounds $node.bounds)) { $node }
        foreach ($child in $node.children) { $pending.Push($child) }
    }) | Sort-Object {$_.bounds.x1}
    if ($splitters.Count -ne 12) { throw 'Actual grid must expose twelve native header splitters.' }
    $b=$splitters[0].bounds; $x=[int](($b.x1+$b.x2)/2); $y=[int](($b.y1+$b.y2)/2); $width=$Baseline.grid.columns[0]
    $null=Request 'IO' $target.id "!LeftDown:$x,$y"
    $null=Request 'IO' $target.id "!MouseMove:$($x+35),$y"
    $null=Request 'IO' $target.id "!LeftUp:$($x+35),$y"
    $s=Wait-State {param($s) $s.geometry_ready -and $s.grid.manual_columns[0] -and $s.grid.columns[0] -gt $width -and $s.focus.grid -eq $Expected -and ($Expected -or $s.focus.body)}
    Same-Draft $s $Baseline $script:gridEvents
    Grid-Columns $s; Grid-Columns $Baseline
    if (($s.source_events -join ',') -cne ($Baseline.source_events -join ',') -or ($s.grid.document_ids -join ',') -cne ($Baseline.grid.document_ids -join ',') -or
        ($s.grid.selected -join ',') -cne ($Baseline.grid.selected -join ',') -or ($s.grid.columns[1..4] -join ',') -cne ($Baseline.grid.columns[1..4] -join ',') -or
        ($s.grid.manual_columns[1..11] -join ',') -cne ($Baseline.grid.manual_columns[1..11] -join ',') -or
        ($s.grid.viewport_bounds -join ',') -cne ($Baseline.grid.viewport_bounds -join ',') -or $s.grid.first -ne $Baseline.grid.first) { throw 'Native splitter focus changed draft/document/selection/anchor, numeric columns, manual ownership or viewport.' }
    for ($column=1; $column -lt $s.grid.columns.Count; $column++) {
        if ($Baseline.grid.manual_columns[$column] -and $s.grid.columns[$column] -ne $Baseline.grid.columns[$column]) { throw 'Dragging Line changed another explicitly dragged column width.' }
        if ($column -ge 5 -and !$Baseline.grid.manual_columns[$column] -and $s.grid.columns[$column] -gt $Baseline.grid.columns[$column]) { throw 'Growing Line expanded an automatic metadata or Text column instead of sharing available space.' }
    }
    return $s
}
function Grid-FocusDraftHeaders([bool] $Expected, $Baseline) {
    foreach ($button in @('Left','Right','Middle')) {
        $before=Grid-FocusBodySelection
        Same-Draft $before $Baseline $script:gridEvents
        Native-Click 'gridHeader' $button
        $s=Wait-State {param($s) $s.focus.grid -eq $Expected -and ($Expected -or $s.focus.body)}
        Grid-Unchanged $s $before
        if ($s.grid.first -ne $before.grid.first -or $s.grid.size -ne 11) { throw 'Header focus changed viewport or font.' }
        $Baseline=$s
    }
    return $s
}

function Grid-ScrollFocus([bool] $Expected) {
    $previous=Wait-State {param($s) $s.geometry_ready}; $keys=$previous.focus.body_navigation_keys
    Click 'body'; Key 'body' 'Up'; $before=Wait-State {param($s) $s.focus.body -and $s.focus.host_body -and $s.focus.body_navigation_keys -eq ($keys+1)}
    Native-Click 'gridScroll'
    $s=Wait-State {param($s) $s.grid.position -ne $before.grid.position -and $s.focus.grid -eq $Expected -and ($Expected -or $s.focus.host_body)}
    Same-Document $s $script:gridEvents; Grid-Font $s 'Tahoma' 11
    if ($s.active -ne $before.active -or ($s.grid.selected -join ',') -cne ($before.grid.selected -join ',') -or
        ($s.source_events -join ',') -cne ($before.source_events -join ',') -or ($s.grid.document_ids -join ',') -cne ($before.grid.document_ids -join ',')) { throw 'Native scrollbar track changed row selection, source IDs or document events.' }
    $s | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath "grid-focus-scroll-$Expected.json") -Encoding utf8NoBOM
    $target=Resolve-Target 'grid'; $null=Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])"; $null=Request 'IO' $target.id '!MouseWheelUp:50'
    return Wait-State {param($s) $s.grid.first -eq 0}
}
function Run-GridFocus {
    $initial=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    if ($initial.options.grid_focus_on_click) { throw 'Isolated Focus Allow=false seed did not load.' }
    $s=Grid-EmptyFocus $false; $s=Grid-HeaderFocus $false 'parameter'; Same-Document $s @()
    $s=Focus-Preference; Check-Readonly $s
    if (@($s.previews | Where-Object name -ceq 'gridFocusOnClick')[0].value -cne 'false') { throw 'Actual checkbox did not load false seed.' }
    Click 'gridFocusOnClick'; Click 'apply'; $s=Wait-State {param($s) $s.options.grid_focus_on_click -and !$s.fields.apply_enabled}; $s=Capture-Layout $s
    Click 'cancel'; $null=Wait-State {param($s) !$s.open}
    $s=Grid-EmptyFocus $true; $s=Grid-HeaderFocus $true 'parameter'; Same-Document $s @()
    $s=Focus-Preference; Click 'gridFocusOnClick'; Click 'cancel'; $s=Wait-State {param($s) !$s.open}
    if (!$s.options.grid_focus_on_click) { throw 'Cancel applied the staged focus checkbox.' }
    $s=Focus-Preference
    if (@($s.previews | Where-Object name -ceq 'gridFocusOnClick')[0].value -cne 'true') { throw 'Reopen retained cancelled false draft.' }
    Click 'gridFocusOnClick'; $s=Capture-Layout (Wait-State {param($s) $s.fields.apply_enabled}); Click 'accept'
    $s=Wait-State {param($s) !$s.open -and !$s.options.grid_focus_on_click}
    Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $null -ne $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath)); Click 'fileAccept'; $s=Wait-State {param($s) $s.loaded -and !$s.loading -and $s.grid.rows.Count -gt 0}
    Click 'body'; Native-Click 'gridRow3'; $s=Wait-State {param($s) $s.active -eq 3 -and $s.focus.body -and $s.focus.host_body}
    Native-Click 'gridRow5' 'Left' 'ctrl'; $s=Wait-State {param($s) $s.active -eq 5 -and ($s.grid.selected -join ',') -ceq '3,5' -and $s.focus.body}
    Native-Click 'gridRow7' 'Left' 'shift'; $s=Wait-State {param($s) $s.active -eq 7 -and ($s.grid.selected -join ',') -ceq '5,6,7' -and $s.focus.body}
    Native-Click 'gridRow9' 'Left' 'ctrl,shift'; $s=Wait-State {param($s) $s.active -eq 9 -and ($s.grid.selected -join ',') -ceq '5,6,7,8,9' -and $s.focus.body}
    Same-Document $s $script:gridEvents; Grid-Font $s 'Tahoma' 11
    $keys=$s.focus.body_navigation_keys; $gridKeys=$s.focus.grid_navigation_keys
    Key 'body' 'Ctrl+Home'; Key 'body' 'Down'; Key 'body' 'Up'
    $s=Wait-State {param($s) $s.focus.body_navigation_keys -eq ($keys+2)}
    if ($s.active -ne 9 -or $s.focus.grid_navigation_keys -ne $gridKeys -or !$s.focus.host_body -or ($s.body_caret -join ',') -cne '0,0,0,0') { throw 'False click policy redirected actual body navigation into grid.' }
    $before=$s.captureDone; Key 'body' 'F10'; $null=Wait-State {param($s) $s.captureDone -eq ($before+1)}
    $s=Grid-ScrollFocus $false
    for ($step=0; $step -lt 48 -and !$s.focus.grid; $step++) { $focus=$s.focus.host_id; Key 'body' 'Tab'; $s=Wait-State {param($s) $s.focus.host_id -ne $focus} }
    if (!$s.focus.grid -or !$s.focus.host_grid) { throw 'Focus Allow=false incorrectly prevented explicit native Tab focus.' }
    $keys=$s.focus.grid_navigation_keys; Key 'grid' 'Down'; $s=Wait-State {param($s) $s.active -eq 10 -and $s.focus.grid_navigation_keys -eq ($keys+1)}
    $s=Focus-Preference; Click 'gridFocusOnClick'; Click 'apply'; $s=Wait-State {param($s) $s.options.grid_focus_on_click -and !$s.fields.apply_enabled}; Click 'cancel'; $null=Wait-State {param($s) !$s.open}
    Click 'body'; Native-Click 'gridRow3'; $s=Wait-State {param($s) $s.active -eq 3 -and $s.focus.grid -and $s.focus.host_grid}
    $keys=$s.focus.grid_navigation_keys; Key 'grid' 'Down'; $s=Wait-State {param($s) $s.active -eq 4 -and $s.focus.grid_navigation_keys -eq ($keys+1)}
    $s=Grid-HeaderFocus $true 'body'; Same-Document $s $script:gridEvents; $s=Grid-ScrollFocus $true
    $s=Focus-Preference; Click 'gridFocusOnClick'; Click 'apply'; $s=Wait-State {param($s) !$s.options.grid_focus_on_click -and !$s.fields.apply_enabled}; Click 'cancel'; $null=Wait-State {param($s) !$s.open}
    Click 'body'; Native-Click 'gridRow2'; $s=Wait-State {param($s) $s.active -eq 2 -and $s.focus.body}
    Native-Click 'gridRow4' 'Left' 'shift'; $s=Wait-State {param($s) $s.active -eq 4 -and ($s.grid.selected -join ',') -ceq '2,3,4' -and $s.focus.body}
    Grid-Scroll 12; $s=Wait-State {param($s) $s.grid.first -ge 20 -and $s.grid.first -lt 130}
    Text 'start' '0:00:01.37'; Text 'end' '0:00:04.29'; Text 'actor' 'Pending Actor Ω'; Text 'effect' 'Pending Effect café'; Text 'layer' '-'; Text 'margin' 'oops'
    $baseline=Grid-FocusBodySelection
    if (!$baseline.draft -or $baseline.owner_fields.margin -cne 'oops') { throw 'Complex GridFocus draft baseline not reached.' }
    $s=Grid-FocusDraftHeaders $false $baseline; $baseline=Grid-FocusBodySelection; $baseline=Grid-FocusSplitter $false $baseline
    $s=Focus-Preference; Grid-Unchanged $s $baseline; Click 'gridFocusOnClick'; Click 'apply'; $s=Wait-State {param($s) $s.options.grid_focus_on_click -and !$s.fields.apply_enabled}; Grid-Unchanged $s $baseline
    $s=Capture-Layout $s; Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Grid-Unchanged $s $baseline
    $s=Grid-FocusDraftHeaders $true $baseline; $baseline=Grid-FocusBodySelection; $baseline=Grid-FocusSplitter $true $baseline
    $s=Focus-Preference; Click 'gridFocusOnClick'; Click 'apply'; $s=Wait-State {param($s) !$s.options.grid_focus_on_click -and !$s.fields.apply_enabled}; Grid-Unchanged $s $baseline
    $store=Without-LiveOptions (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')); $generation=$s.generation
    Click 'gridFocusOnClick'; Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'; $s=Wait-State {param($s) !$s.confirm}
    if ($s.options.grid_focus_on_click -or $s.generation -ne $generation -or @($s.previews | Where-Object name -ceq 'gridFocusOnClick')[0].value -cne 'true') { throw 'Restore No changed runtime false policy or pending true checkbox.' }
    Grid-Unchanged $s $baseline; Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled -and $s.options.grid_focus_on_click}
    Grid-Unchanged $s $baseline; Check-Readonly $s; $raw=Disk-Defaults
    if ((Without-LiveOptions $raw) -cne $store) { throw 'Restore changed options outside exactly the capability-gated editable effective keys.' }
    [IO.File]::WriteAllText((Join-Path $outputPath 'restore-immediate-config.json'),$raw); $s=Capture-Layout $s
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Grid-Unchanged $s $baseline; $s=Grid-FocusDraftHeaders $true $baseline
    $before=$s.captureDone; Key 'body' 'F10'; $s=Wait-State {param($s) $s.captureDone -eq ($before+1)}
    $s | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath 'grid-focus-final-state.json') -Encoding utf8NoBOM
    Click 'discardDraft'; $s=Wait-State {param($s) !$s.draft}; Same-Document $s $script:gridEvents
    Click 'finish'; if ($session.WaitForExit(5000) -ne 0 -or !(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) { throw 'GridFocus fixture did not complete normally.' }
    $actual=@(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if (($actual -join "`n") -cne ($script:gridEvents -join "`n")) { throw 'GridFocus final complete events differ from independent source.' }
    $result.assertions += 'Actual Focus Allow checkbox seed false, Apply/Cancel/OK/reopen/Restore NoYes with exact capability-gated scope including all 13 Grid colors; native scrollbar track and left/right/middle empty/header clicks respect true/false actual control and owner-host focus; false row clicks still select including ctrl/shift/ctrlshift while body receives UpDown, explicit Tab still focuses grid and Down navigates; true runtime Apply focuses grid; complex invalid metadata/timing/UTF16 draft/selection/IDs/history/source/events/rowfont/viewport survive nonselecting headers/splitter drags and preference operations; fresh frames and full states/final ASS retained'
    $result.status='passed'; $result.normal_exit=$true
}

function Frame-Menu([string] $Name) {
    Click 'videoMenu'; $null=Wait-State {param($s) $null -ne $s.targets.$Name}; Click $Name
}
function Frame-Expected($Row, [int] $Frame, [bool] $Enabled, [bool] $Loaded, [bool] $Vfr) {
    if (!$Enabled -or !$Loaded -or $Row.selected -or $Row.row % 8 -eq 3 -or $Row.row % 8 -eq 2) { return $false }
    $range=switch ($Row.row % 8) {
        1 { $(if ($Vfr) {@(19,28)} else {@(20,29)}) }
        4 { $(if ($Vfr) {@(10,18)} else {@(11,19)}) }
        6 { @(0,9) }
        default { $(if ($Vfr) {@(10,18)} else {@(10,19)}) }
    }
    return $Frame -ge $range[0] -and $Frame -le $range[1]
}
function Frame-OverlaysReady($State) {
    if (!$State.grid.rows.Count) { return $false }
    foreach ($row in $State.grid.rows) {
        if ($row.overlay -ne (Frame-Expected $row $State.video.frame $State.options.grid_frame_highlight $State.video.loaded $State.video.vfr)) { return $false }
    }
    return $true
}
function Frame-Rows($State) {
    if (!(Frame-OverlaysReady $State)) { throw 'Actual frame-overlay visibility differs from independent literal CFR/VFR frame intervals.' }
    if ($State.active -ne 7 -or ($State.grid.selected -join ',') -cne '5,7') { throw 'Frame scenario must retain the independent active row 7 and selected rows 5,7.' }
    foreach ($row in $State.grid.rows) {
        $collision=$row.row -ne 7 -and $row.row % 8 -notin @(1,6)
        $foreground=$(if ($collision) {'255,173,173,255'} else {'241,241,241,255'})
        if (($row.tint -join ',') -cne '91,140,101,64' -or $row.comment -ne ($row.row % 8 -eq 3) -or $row.theme_selected -ne $row.selected -or
            $row.theme_focused -ne $row.background_focused -or $row.theme_state -ne $row.background_state -or ($row.foreground -join ',') -cne $foreground) { throw 'Actual tint RGB/alpha, comment suppression, native selected/focus theme or literal selected/collision foreground differs.' }
    }
    Grid-Font $State 'Tahoma' 11
}
function Frame-Stable($State, $Baseline, [switch] $AllowLayoutChange) {
    Grid-Unchanged $State $Baseline
    Frame-Rows $State
    if (!$AllowLayoutChange -and ($State.grid.first -ne $Baseline.grid.first -or $State.grid.position -ne $Baseline.grid.position -or
        $State.grid.total -ne $Baseline.grid.total -or $State.grid.page -ne $Baseline.grid.page -or
        ($State.grid.viewport_bounds -join ',') -cne ($Baseline.grid.viewport_bounds -join ','))) { throw 'Frame-only refresh changed native grid viewport/scroll metrics.' }
}
function Frame-Jump([int] $Frame) {
    Frame-Menu 'videoJump'; $null=Wait-State {param($s) $s.video.jump_open -and $s.targets.jumpFrame -and $s.targets.jumpFrame.bounds.x2 -gt $s.targets.jumpFrame.bounds.x1}
    Text 'jumpFrame' ([string]$Frame); $null=Wait-State {param($s) $s.jump_field -ceq [string]$Frame}; Click 'jumpAccept'
    return Wait-State {param($s) !$s.video.jump_open -and $s.video.loaded -and !$s.video.opening -and !$s.video.pending -and $s.video.frame -eq $Frame -and $s.video.drawn -and (Frame-OverlaysReady $s)}
}
function Frame-Capture($State, [string] $Label) {
    $before=$State.captureDone; Key 'body' 'F10'; $s=Wait-State {param($s) $s.captureDone -eq ($before+1)}
    [ordered]@{label=$Label; image="preferences-$($s.captureDone).bmp"; frame=$s.video.frame; vfr=$s.video.vfr; enabled=$s.options.grid_frame_highlight} |
        ConvertTo-Json -Compress | Add-Content -LiteralPath (Join-Path $outputPath 'grid-frame-captures.jsonl') -Encoding utf8NoBOM
    return $s
}
function Frame-Pixel($State, [int] $Row) {
    $rowState=@($State.grid.rows | Where-Object row -eq $Row)
    if ($rowState.Count -ne 1) { throw 'Pixel contrast sample row is not actually realized.' }
    Use-PreferencesCaptureBitmap (Join-Path $outputPath "preferences-$($State.captureDone).bmp") {
        param($bitmap)
        $scale=GridColor-CaptureScale $bitmap $State
        return GridColor-Pixel $bitmap $scale $rowState[0].sample
    }
}
function Frame-Preferences {
    Click 'open'; $s=Wait-State {param($s) $s.open -and $s.layout_ready}; Click 'page:interface'; return Ensure-Target 'gridFrameHighlight'
}
function Run-GridFrame {
    $initial=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    if (!$initial.options.grid_frame_highlight -or $initial.video.loaded) { throw 'Independent startup frame-highlight default/no-video baseline differs.' }
    Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath)); Click 'fileAccept'; $s=Wait-State {param($s) $s.loaded -and !$s.loading -and $s.grid.rows.Count -gt 0}
    Same-Document $s $script:gridEvents
    Native-Click 'gridRow5'; $null=Wait-State {param($s) $s.active -eq 5}
    Native-Click 'gridRow7' 'Left' 'ctrl'; $s=Wait-State {param($s) $s.active -eq 7 -and ($s.grid.selected -join ',') -ceq '5,7'}
    Frame-Rows $s
    Frame-Menu 'dummyOpen'; $null=Wait-State {param($s) $s.video.dummy_open -and $s.targets.dummywidth -and $s.targets.dummywidth.bounds.x2 -gt $s.targets.dummywidth.bounds.x1}
    foreach ($entry in @(@('dummywidth','640'),@('dummyheight','360'),@('dummyfps','25'),@('dummyframes','80'))) { Text $entry[0] $entry[1] }
    $s=Wait-State {param($s) $s.dummy_fields.accept_enabled -and $s.dummy_fields.fps -ceq '25' -and $s.dummy_fields.frames -ceq '80'}
    $before=$s.captureDone; Key 'dummywidth' 'F10'; $null=Wait-State {param($s) $s.captureDone -eq ($before+1)}
    Click 'dummyaccept'; $s=Wait-State {param($s) !$s.video.dummy_open -and $s.video.loaded -and !$s.video.opening -and $s.video.provider -ceq 'Dummy' -and $s.video.frames -eq 80 -and $s.video.drawn}
    Same-Document $s $script:gridEvents
    $s=Frame-Jump 10
    Text 'start' '0:00:00.43'; Text 'end' '0:00:00.77'; Text 'actor' 'Pending Actor Ω'; Text 'effect' 'Pending Effect café'; Text 'layer' '-'; Text 'margin' 'oops'
    $baseline=Grid-FocusBodySelection
    if (!$baseline.draft -or $baseline.owner_fields.margin -cne 'oops' -or $baseline.owner_fields.body -cne 'Frame row 7 Ω😀') { throw 'Independent complex frame-highlight draft not reached.' }
    $baseline=Grid-FocusSplitter $true $baseline
    Frame-Stable $baseline $baseline
    foreach ($frame in @(9,10,11,18,19,20,29,30,15)) {
        $s=Frame-Jump $frame; Frame-Stable $s $baseline
        $s | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath "grid-frame-cfr-$frame.json") -Encoding utf8NoBOM
    }
    $s=Frame-Jump 10; $tinted=Frame-Capture $s 'CFR frame10 enabled comment/selected suppression over default dark palette'
    $sample=@($tinted.grid.rows | Where-Object overlay | Select-Object -First 1)
    if ($sample.Count -ne 1) { throw 'At-start frame must contain an actual unselected highlighted row.' }
    $sampleRow=$sample[0].row; $tintPixel=Frame-Pixel $tinted $sampleRow
    $s=Frame-Preferences; Check-Readonly $s
    if (@($s.previews | Where-Object name -ceq 'gridFrameHighlight')[0].value -cne 'true') { throw 'Actual frame-highlight checkbox did not load true default.' }
    Click 'gridFrameHighlight'; $s=Capture-Layout (Wait-State {param($s) $s.fields.apply_enabled}); Click 'apply'
    $s=Wait-State {param($s) !$s.options.grid_frame_highlight -and !$s.fields.apply_enabled -and (Frame-OverlaysReady $s)}; Frame-Stable $s $baseline
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}; $plain=Frame-Capture $s 'CFR frame10 runtime Apply false retained after Cancel'
    Frame-Stable $plain $baseline; $plainPixel=Frame-Pixel $plain $sampleRow
    $expectedPlain=GridColor-Background $sample[0] $script:gridColorDefaults
    $expectedTint=GridColor-Background $sample[0] $script:gridColorDefaults -Composed
    GridColor-PixelEqual $plainPixel $expectedPlain 'frame highlight disabled'
    GridColor-PixelEqual $tintPixel $expectedTint 'frame highlight enabled'
    $pixelDelta=@(for ($channel=0; $channel -lt 3; $channel++) { $plainPixel[$channel]-$tintPixel[$channel] })
    [ordered]@{row=$sampleRow;frame=10;enabled_rgb=$tintPixel;disabled_rgb=$plainPixel;expected_enabled_rgb=$expectedTint;expected_disabled_rgb=$expectedPlain;disabled_minus_enabled_rgb=$pixelDelta;overlay_rgba=@($script:gridColorDefaults[5])+@(64)} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $outputPath 'grid-frame-pixel-contrast.json') -Encoding utf8NoBOM
    $s=Frame-Preferences; Click 'gridFrameHighlight'; Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Frame-Stable $s $baseline
    if ($s.options.grid_frame_highlight) { throw 'Cancel applied pending frame-highlight checkbox.' }
    $s=Frame-Preferences
    if (@($s.previews | Where-Object name -ceq 'gridFrameHighlight')[0].value -cne 'false') { throw 'Reopen retained cancelled true checkbox.' }
    Click 'gridFrameHighlight'; Click 'accept'; $s=Wait-State {param($s) !$s.open -and $s.options.grid_frame_highlight -and (Frame-OverlaysReady $s)}; Frame-Stable $s $baseline
    $s=Frame-Jump 9; Click 'videoPlay'; $s=Wait-State {param($s) $s.video.phase -ne 0 -and $s.video.frame -ge 11}
    Click 'videoStop'; $s=Wait-State {param($s) $s.video.phase -eq 0 -and !$s.video.pending -and $s.video.drawn -and (Frame-OverlaysReady $s)}; Frame-Stable $s $baseline
    $s=Frame-Capture $s 'Actual Dummy playback and Stop refresh realized frame highlight without subtitle reload'
    Frame-Menu 'timecodesOpen'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('grid-frame-vfr.txt',$outputPath)); Click 'fileAccept'
    $s=Wait-State {param($s) !$s.file_open -and $s.video.timecodes -ceq 'grid-frame-vfr.txt' -and $s.video.vfr -and !$s.video.pending -and (Frame-OverlaysReady $s)}; Frame-Stable $s $baseline
    foreach ($frame in @(9,10,18,19,28,29,14)) {
        $s=Frame-Jump $frame; Frame-Stable $s $baseline
        $s | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath "grid-frame-vfr-$frame.json") -Encoding utf8NoBOM
    }
    $s=Frame-Jump 10; $s=Frame-Capture $s 'Actual stock VFR open: START10 END18 from literal irregular timestamps'
    Click 'videoDisplay'; Key 'videoDisplay' 'Right'; $s=Wait-State {param($s) $s.video.frame -eq 11 -and !$s.video.pending -and $s.video.drawn -and (Frame-OverlaysReady $s)}; Frame-Stable $s $baseline
    Click 'videoDisplay'; Key 'videoDisplay' 'Left'; $s=Wait-State {param($s) $s.video.frame -eq 10 -and !$s.video.pending -and $s.video.drawn -and (Frame-OverlaysReady $s)}; Frame-Stable $s $baseline
    Grid-Scroll 8; $s=Wait-State {param($s) $s.grid.first -ge 10 -and (Frame-OverlaysReady $s)}; Grid-Unchanged $s $baseline; Frame-Rows $s
    $baseline=$s; $s=Frame-Capture $s 'New realized rows inherit actual frame tint, palette and literal collision foreground'
    $s=Frame-Preferences; Click 'gridFrameHighlight'; Click 'apply'; $s=Wait-State {param($s) !$s.options.grid_frame_highlight -and !$s.fields.apply_enabled -and (Frame-OverlaysReady $s)}; Frame-Stable $s $baseline
    $store=Without-LiveOptions (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -EditorPalette; $generation=$s.generation
    Click 'gridFrameHighlight'; Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmNo'; $s=Wait-State {param($s) !$s.confirm}
    if ($s.options.grid_frame_highlight -or $s.generation -ne $generation -or @($s.previews | Where-Object name -ceq 'gridFrameHighlight')[0].value -cne 'true') { throw 'Restore No changed disabled runtime or pending checkbox.' }
    Frame-Stable $s $baseline; Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.layout_ready -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled -and $s.options.grid_frame_highlight -and (Frame-OverlaysReady $s)}
    $raw=Disk-Defaults; Check-Readonly $s; Frame-Stable $s $baseline
    if ((Without-LiveOptions $raw -EditorPalette) -cne $store) { throw 'Frame Restore wrote outside exactly the capability-gated editable effective keys.' }
    [IO.File]::WriteAllText((Join-Path $outputPath 'restore-immediate-config.json'),$raw); $s=Capture-Layout $s
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}; Frame-Stable $s $baseline
    Frame-Menu 'videoClose'; $s=Wait-State {param($s) !$s.video.loaded -and !$s.video.opening -and (Frame-OverlaysReady $s)}; Frame-Stable $s $baseline -AllowLayoutChange
    $s=Frame-Capture $s 'Video Close clears actual tint; subtitle authority preserved with media-layout change explicitly allowed'
    @($baseline,$s) | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath (Join-Path $outputPath 'grid-frame-video-close-transition.json') -Encoding utf8NoBOM
    Click 'discardDraft'; $s=Wait-State {param($s) !$s.draft}; Same-Document $s $script:gridEvents
    Click 'finish'; if ($session.WaitForExit(5000) -ne 0 -or !(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) { throw 'GridFrame did not finish with verified normal exit.' }
    $actual=@(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if (($actual -join "`n") -cne ($script:gridEvents -join "`n")) { throw 'GridFrame final complete ASS events differ from independent literal source.' }
    $result.assertions += 'Production Dummy form, actual Jump/step/playback/Stop, stock irregular VFR open and Video Close drive real displayed-frame overlay; literal CFR/VFR before/START/lastEND/after and zero-duration intervals; actual selected/comment suppression, preserved native factory selection/focus, literal committed-row collision foreground and exact alpha-64 Inframe composition over the dark default palette; Apply/Cancel/OK/reopen/Restore NoYes exact capability-gated scope including all 13 Grid colors; complex invalid metadata/timing/UTF16 caret/IDs/source/history/events/columns/viewport preserved, new realized rows, explicit VideoClose layout allowance; fresh actual frames/paired states/final ASS retained'
    $result.status='passed'; $result.normal_exit=$true
}
function Srt-Picker([string] $Action, [string] $Name, [bool] $AllowEmpty = $false) {
    $before=Wait-State {param($s) $s.owner_enabled -and !$s.loading -and !$s.file_open -and !$s.file_active -and !$s.confirm}
    $returned=$before.file_returned; $activeBefore=$before.source_events[1]
    Click $Action
    $s=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName -and $s.targets.fileAccept}
    if ($Action -eq 'load' -and $s.file_filter -notmatch '\*\.srt') { throw 'SrtNativeOpenFilterExposesSrt: ordinary Open does not offer SRT.' }
    $pickerText=if($Action -eq 'load'){Join-Path $outputPath $Name}else{$Name}
    if($Action -ne 'load' -and ![string]::Equals([IO.Path]::GetFullPath($s.file_folder),[IO.Path]::GetFullPath($outputPath),[StringComparison]::OrdinalIgnoreCase)){throw 'SRT SaveAs native folder differs from verified artifact directory.'}
    Text 'fileName' $pickerText
    $null=Wait-State {param($s) $s.file_text -ceq $pickerText -and $s.file_accept_enabled -and $s.file_accept_visually_enabled}
    Click 'fileAccept'
    $s=Wait-State {param($s) !$s.file_open -and !$s.file_active -and $s.file_returned -eq ($returned+1) -and ($s.confirm -or !$s.loading)}
    if ($s.confirm) { Click 'confirmNo' }
    $completed=Wait-State {param($s) !$s.loading -and !$s.confirm -and !$s.file_open -and !$s.file_active -and $s.owner_enabled -and $s.source -ceq [IO.Path]::GetFileName($Name) -and !$s.modified -and !$s.draft -and ($AllowEmpty -or $s.owner_fields.body -ne '') -and $(if($Action -eq 'load'){$s.source_events[1] -gt $activeBefore -and $s.editor.status -ceq 'Loaded.'}else{$s.editor.status.StartsWith('Saved as')})}
    $script:srtOpenGenerations += [ordered]@{action=$Action;destination=$Name;picker_before=$returned;picker_after=$completed.file_returned;active_before=$activeBefore;active_after=$completed.source_events[1];revision_before=$before.revision;revision_after=$completed.revision;source_after=$completed.source;status_after=$completed.editor.status;clean_after=(!$completed.modified -and !$completed.draft)}
    $script:srtOpenGenerations | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath 'srt-open-generations.json') -Encoding utf8NoBOM
    return $completed
}
function Srt-Evidence([string] $Id, $State) {
    $State | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath ($Id+'.json')) -Encoding utf8NoBOM
    $result.assertions += $Id
}
function Srt-Snapshot($State) {
    return [ordered]@{owner=(Autosave-Snapshot $State);styles=$State.styles;attachments=$State.attachments;event_times=$State.event_times;video=$State.video;time_mode=$State.time_mode} | ConvertTo-Json -Depth 35 -Compress
}
function Srt-Unchanged($State, [string] $Snapshot) {
    if ((Srt-Snapshot $State) -cne $Snapshot) { throw 'SRT excluded operation changed complete document/styles/attachments/history/selection/drafts/media.' }
}
function Srt-CancelSave([string] $Id) {
    $s=Wait-State {param($s) $s.owner_enabled -and !$s.loading -and !$s.file_open}
    $snapshot=Srt-Snapshot $s; $bytes=EveryChange-Bytes 'ordinary.srt'
    Click 'manualSave'; $s=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileCancel}
    if ($s.file_default_extension -cne 'ass' -or $s.file_filter -match '\*\.srt') { throw 'Unrepresentable SRT must request ASS SaveAs.' }
    Click 'fileCancel'; $s=Wait-State {param($s) !$s.file_open -and !$s.file_active -and $s.owner_enabled}
    Srt-Unchanged $s $snapshot
    if ((EveryChange-Bytes 'ordinary.srt') -cne $bytes) { throw 'Cancelled fallback SaveAs changed original SRT bytes.' }
    Srt-Evidence $Id $s
}
function Srt-BeginOpen([string] $Name) {
    $before=Wait-State {param($s) $s.owner_enabled -and !$s.loading -and !$s.file_open}; $returned=$before.file_returned
    Click 'load'; $null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' (Join-Path $outputPath $Name)
    $null=Wait-State {param($s) $s.file_text -ceq (Join-Path $outputPath $Name) -and $s.file_accept_enabled}
    Click 'fileAccept'; $s=Wait-State {param($s) $s.file_returned -eq ($returned+1) -and !$s.file_active}
    if ($s.confirm -and $s.notification_text -notmatch 'Parsing SRT') { Click 'confirmNo' }
}
function Default-Evidence([string] $Id, $State) {
    $State | ConvertTo-Json -Depth 35 | Set-Content (Join-Path $outputPath ($Id+'.json')) -Encoding utf8NoBOM
    $result.assertions += $Id
}
function Default-Candidates($State, [string[]] $Expected) {
    if($State.fields.default_catalog_choices.Count -ne 5) { throw 'Five actual default catalog ComboBoxes are required.' }
    foreach($choice in $State.fields.default_catalog_choices) {
        if((ConvertTo-Json -InputObject @($choice.items) -Compress) -cne (ConvertTo-Json -InputObject $Expected -Compress)) { throw 'Exact shared candidate list, uniqueness or UTF16 ordering differs.' }
    }
}
function Default-Choice([int] $Slot, [string] $Value) {
    $s=Wait-State {param($s) $s.open -and $s.layout_ready -and $s.layout.selected_page -eq 1}
    $items=@($s.fields.default_catalog_choices[$Slot].items)
    $index=[Array]::IndexOf($items,$Value)
    if($index -lt 0) { throw 'Actual catalog candidate is missing.' }
    $name=@('defaultStyleNewFiles','defaultStyleMicroDvd','defaultStyleSrt','defaultStyleTtxt','defaultStylePlainText')[$Slot]
    Click $name; Key $name 'Home'
    for($i=0;$i -lt $index;$i++) { Key $name 'Down' }
    Key $name 'Enter'
    $null=Wait-State {param($s) $s.fields.default_catalog_choices[$Slot].index -eq $index -and $s.fields.default_catalog_choices[$Slot].value -ceq $Value}
}
function Default-Page {
    $s=Open-Preferences; Click 'page:defaultStyles'
    return Wait-State {param($s) $s.layout_ready -and $s.layout.selected_page -eq 1}
}
function Default-Options($State, [string[]] $Expected) {
    if((ConvertTo-Json -InputObject @($State.options.default_style_catalogs) -Compress) -cne (ConvertTo-Json -InputObject $Expected -Compress)) { throw 'All five applied catalog strings differ from literal oracle.' }
    $config=Read-SharedText (Join-Path $outputPath 'profile/user/config.json') | ConvertFrom-Json
    $formats=@('ASS','MicroDVD','SRT','TTXT','TXT')
    for($i=0;$i -lt 5;$i++) {
        if($config.'Subtitle Format'.$($formats[$i]).'Default Style Catalog' -cne $Expected[$i]) { throw 'Immediate persisted five catalog strings differ from literal oracle.' }
    }
}
function Default-OnlyConfig([string] $Raw) {
    $config=$Raw | ConvertFrom-Json -AsHashtable
    foreach($format in @('ASS','MicroDVD','SRT','TTXT','TXT')) { $null=$config.'Subtitle Format'.$format.Remove('Default Style Catalog') }
    return $config | ConvertTo-Json -Depth 100 -Compress
}
function Default-Styles($State, [string[]] $Styles) {
    if(($State.styles -join "`n") -cne ($Styles -join "`n")) { throw 'Complete actual document styles differ from independent literal oracle.' }
}
function Default-Catalog([string] $Name) {
    Click 'managercatalogNew'
    $null=Wait-State {param($s) $s.style_manager.prompt -and $s.targets.catalogName}
    Text 'catalogName' $Name; Click 'catalogAccept'
    return Wait-State {param($s) $s.style_manager.open -and !$s.style_manager.prompt -and $s.style_manager.catalog -ceq $Name -and $s.style_manager.storage.Count -eq 0}
}
function Default-NewStyle([string] $Name, [string] $Family, [string] $Size) {
    Click 'managerstorageNew'; $null=Wait-State {param($s) $s.style_manager.editor -and $s.targets.stylename}
    Text 'stylename' $Name; Text 'stylefamily' $Family; Text 'stylefontsize' $Size
    $null=Wait-State {param($s) $s.style_manager.editor_fields.name -ceq $Name -and $s.style_manager.editor_fields.family -ceq $Family -and $s.style_manager.editor_fields.fontsize -ceq $Size}
    Click 'styleaccept'
    return Wait-State {param($s) $s.style_manager.open -and !$s.style_manager.editor -and $s.style_manager.storage -ccontains $Name}
}
function Default-NewDocument {
    $s=Wait-State {param($s) $s.owner_enabled -and !$s.loading -and !$s.open -and !$s.style_manager.open}
    $active=$s.source_events[1]
    Click 'newDocument'; $s=Wait-State {param($s) $s.confirm -or ($s.owner_enabled -and $s.source_events[1] -gt $active)}
    if($s.confirm) { Click 'confirmNo' }
    return Wait-State {param($s) $s.owner_enabled -and !$s.confirm -and !$s.loading -and $s.source_events[1] -gt $active -and $s.source -ceq '' -and !$s.modified -and !$s.draft}
}
function Run-DefaultStyles {
    $script:srtOpenGenerations=@(); $script:backupResults=[ordered]@{boundaries=@();open_generations=@()}
    $initial=@('Missing ASS','','Missing SRT','😀 Astral',' BMP')
    $candidates=@('','Default','Missing ASS','Missing SRT','😀 Astral',' BMP')
    $s=Default-Page
    foreach($name in @('defaultStyleNewFiles','defaultStyleMicroDvd','defaultStyleSrt','defaultStyleTtxt','defaultStylePlainText')) {
        $field=@($s.previews | Where-Object name -ceq $name)
        if($field.Count -ne 1 -or !$field[0].enabled) { throw 'DefaultStylesNativeEditableChoices: default style catalog choice remains disabled.' }
    }
    Default-Candidates $s $candidates; Default-Options $s $initial
    if($s.fields.apply_enabled) { throw 'Catalog initial state must be clean.' }
    Default-Evidence 'DefaultStylesNativeEditableChoicesAndUtf16CandidateUnion' $s
    $configBefore=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    Default-Choice 0 'Default'; Default-Choice 2 ''
    Click 'cancel'; $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    if((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $configBefore) { throw 'Cancel wrote staged catalog choices.' }
    $s=Default-Page; Default-Options $s $initial; Default-Candidates $s $candidates
    Default-Evidence 'DefaultStylesCancelAndReopenPreserveAllFiveStoredStrings' $s
    Click 'cancel'; $null=Wait-State {param($s) !$s.open}
    $s=Srt-Picker 'load' 'input.ass'
    $sourceEvents=$s.events; $sourceStyles=$s.styles
    Click 'defaultManager'; $s=Wait-State {param($s) $s.style_manager.open -and $s.targets.managercatalogNew}
    $s=Default-Catalog 'Atlas Ω😀'
    Click 'managerCurrent'; Key 'managerCurrent' 'Home'; Click 'managercurrentTransfer'
    $s=Wait-State {param($s) $s.style_manager.storage.Count -eq 1 -and $s.style_manager.storage[0] -ceq 'Default'}
    Click 'managerstorageEdit'; $null=Wait-State {param($s) $s.style_manager.editor -and $s.targets.stylefamily}
    Text 'stylefamily' 'Tahoma'; Text 'stylefontsize' '36'; Text 'stylemargin0' '31'; Text 'stylemargin1' '47'; Text 'stylemargin2' '59'
    Click 'stylecolor0'; $null=Wait-State {param($s) $s.style_manager.color -and $s.targets.styleColorHtml}
    Text 'styleColorHtml' '#315A7C'; Click 'styleColorAccept'; $null=Wait-State {param($s) !$s.style_manager.color -and $s.style_manager.editor}
    Click 'styleaccept'; $null=Wait-State {param($s) !$s.style_manager.editor -and $s.style_manager.storage.Count -eq 1}
    $s=Default-NewStyle 'Accent' 'Arial' '48'
    $atlas=@('Style: Default,Tahoma,36,&H007C5A31,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,31,47,59,1', 'Style: Accent,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1')
    $actual=@(Get-Content -LiteralPath (Join-Path $outputPath 'profile/user/catalog/Atlas Ω😀.sty'))
    if(($actual -join "`n") -cne ($atlas -join "`n")) { throw 'Native Style Manager catalog complete disk bytes differ from literal Default/Accent styles.' }
    Default-Evidence 'DefaultStylesNativeStyleManagerCreatesAndEditsCompleteCatalog' $s
    $s=Default-Catalog 'NoDefault'; $s=Default-NewStyle 'Secondary' 'Courier New' '28'
    $secondary='Style: Secondary,Courier New,28,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1'
    if((Get-Content -LiteralPath (Join-Path $outputPath 'profile/user/catalog/NoDefault.sty') -Raw).TrimEnd("`r","`n") -cne $secondary) { throw 'Actual no-Default catalog disk content differs from literal style.' }
    Click 'managerclose'; $s=Wait-State {param($s) !$s.style_manager.open -and $s.owner_enabled}
    Default-Styles $s $sourceStyles
    if(($s.events -join "`n") -cne ($sourceEvents -join "`n")) { throw 'Storage catalog edits changed current document events.' }
    Default-Evidence 'DefaultStylesStorageOnlyEditsPreserveCurrentDocument' $s
    $fenceSnapshot=Srt-Snapshot $s; $fenceCount=$s.default_config_fences; $colorBefore=$s.color_options | ConvertTo-Json -Depth 8 -Compress
    $fenceRaw=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    [IO.File]::WriteAllText((Join-Path $outputPath 'DefaultStylesConfigBeforeFence.json'),$fenceRaw)
    $s | ConvertTo-Json -Depth 35 | Set-Content (Join-Path $outputPath 'DefaultStylesStateBeforeFence.json') -Encoding utf8NoBOM
    Click 'defaultConfigFence'; $s=Wait-State {param($s) $s.default_config_fences -eq ($fenceCount+1)}
    Srt-Unchanged $s $fenceSnapshot
    if(($s.color_options | ConvertTo-Json -Depth 8 -Compress) -cne $colorBefore -or $s.color_options.recent.Count -ne 32 -or $s.color_options.recent[0] -cne 'rgb(49, 90, 124)') { throw 'Setup config fence changed native ColorPicker RAM state or lost its accepted color.' }
    $afterFence=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    [IO.File]::WriteAllText((Join-Path $outputPath 'DefaultStylesConfigAfterFence.json'),$afterFence)
    $expectedFence=$fenceRaw | ConvertFrom-Json -AsHashtable
    $expectedFence.Tool.'Colour Picker'.Last.X=$s.color_options.x; $expectedFence.Tool.'Colour Picker'.Last.Y=$s.color_options.y
    $expectedFence.Tool.'Colour Picker'.'Recent Colours'=@($s.color_options.recent | ForEach-Object { [ordered]@{color=$_} })
    if(($expectedFence | ConvertTo-Json -Depth 100 -Compress) -cne (($afterFence | ConvertFrom-Json -AsHashtable) | ConvertTo-Json -Depth 100 -Compress)) { throw 'Setup config fence persisted changes beyond the preceding real ColorPicker state.' }
    Default-Evidence 'DefaultStylesSetupConfigFencePublishesPriorColorPickerStateOnly' $s
    Text 'start'  '0:00:00.85'; Text 'actor' 'Staged catalog actor Ω'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.start -ceq '0:00:00.85' -and $s.owner_fields.actor -ceq 'Staged catalog actor Ω'}; $snapshot=Srt-Snapshot $s
    $s | ConvertTo-Json -Depth 35 | Set-Content (Join-Path $outputPath 'DefaultStylesDraftBeforePreferences.json') -Encoding utf8NoBOM
    $beforeConfig=Read-SharedText (Join-Path $outputPath 'profile/user/config.json'); [IO.File]::WriteAllText((Join-Path $outputPath 'DefaultStylesConfigBeforeApply.json'),$beforeConfig); $scope=Default-OnlyConfig $beforeConfig
    $s=Default-Page; $candidates=@('','Atlas Ω😀','Default','Missing ASS','Missing SRT','NoDefault','😀 Astral',' BMP'); Default-Candidates $s $candidates
    Default-Choice 0 'Atlas Ω😀'; Default-Choice 1 'NoDefault'; Default-Choice 2 'Atlas Ω😀'; Default-Choice 3 'NoDefault'; Default-Choice 4 ''
    Click 'apply'; $s=Wait-State {param($s) $s.open -and !$s.fields.apply_enabled}
    $applied=@('Atlas Ω😀','NoDefault','Atlas Ω😀','NoDefault',''); Default-Options $s $applied; Default-Candidates $s $candidates; Srt-Unchanged $s $snapshot
    $afterConfig=Read-SharedText (Join-Path $outputPath 'profile/user/config.json'); [IO.File]::WriteAllText((Join-Path $outputPath 'DefaultStylesConfigAfterApply.json'),$afterConfig)
    if((Default-OnlyConfig $afterConfig) -cne $scope) { throw 'Catalog Apply changed other complete config values.' }
    Default-Evidence 'DefaultStylesApplyPersistsFiveOnlyAndPreservesComplexDraft' $s
    Key 'defaultStyleNewFiles' 'F10'; $null=Wait-State {param($s) $s.captureDone -ge 1}
    Default-Choice 0 'Default'; Default-Choice 2 'Missing SRT'; Click 'cancel'; $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}; Srt-Unchanged $s $snapshot
    $s=Default-Page; Default-Options $s $applied
    Default-Candidates $s @('','Atlas Ω😀','Default','NoDefault')
    Default-Evidence 'DefaultStylesApplyRetainsCurrentCandidatesAndReopenRebuildsUnion' $s
    Click 'accept'; $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}; Srt-Unchanged $s $snapshot
    $s=Default-NewDocument; Default-Styles $s $atlas
    if(($s.events -join "`n") -cne 'Dialogue: 0,0:00:00.00,0:00:05.00,Default,,0,0,0,,') { throw 'New ASS default event changed.' }
    Default-Evidence 'DefaultStylesNextNativeNewAssUsesSelectedSharedCatalog' $s
    $input="1`r`n00:00:01,234 --> 00:00:02,345`r`n<b>Catalog Ω😀</b>`r`nsecond line`r`n`r`n2`r`n00:00:04,567 --> 00:00:07,891`r`n<i>Second café</i>`r`n"
    [IO.File]::WriteAllText((Join-Path $outputPath 'catalog.srt'),$input,[Text.UTF8Encoding]::new($false))
    $events=@('Dialogue: 0,0:00:01.23,0:00:02.35,Default,,0,0,0,,{\b1}Catalog Ω😀{\b}\Nsecond line','Dialogue: 0,0:00:04.57,0:00:07.89,Default,,0,0,0,,{\i1}Second café{\i}')
    $s=Srt-Picker 'load' 'catalog.srt'; Default-Styles $s $atlas
    if(($s.events -join "`n") -cne ($events -join "`n") -or (ConvertTo-Json -InputObject $s.event_times -Compress) -cne '[[1234,2345],[4567,7891]]' -or !$s.can_save) { throw 'Selected SRT catalog altered complete events, exact milliseconds or shared CanSave predicate.' }
    Default-Evidence 'DefaultStylesSrtOpenUsesCatalogWithExtraDefinitionAndExactTimes' $s
    Text 'body' '{\b1}Saved catalog Ω😀{\b}\Nsecond line'; $s=Wait-State {param($s) $s.modified}
    $events[0]='Dialogue: 0,0:00:01.23,0:00:02.35,Default,,0,0,0,,{\b1}Saved catalog Ω😀{\b}\Nsecond line'
    Click 'manualSave'; $s=Wait-State {param($s) !$s.modified -and !$s.file_open}; Default-Styles $s $atlas
    $output="1`r`n00:00:01,234 --> 00:00:02,345`r`n<b>Saved catalog Ω😀</b>`r`nsecond line`r`n`r`n2`r`n00:00:04,567 --> 00:00:07,891`r`n<i>Second café</i>`r`n`r`n"
    $bytes=[Text.UTF8Encoding]::new($true).GetPreamble()+[Text.Encoding]::UTF8.GetBytes($output)
    if((EveryChange-Bytes 'catalog.srt') -cne [Convert]::ToBase64String($bytes)) { throw 'SRT Save whole-file bytes differ from independent BOM/timestamps/tags/newlines oracle.' }
    $s=Srt-Picker 'load' 'catalog.srt'; Default-Styles $s $atlas
    if(($s.events -join "`n") -cne ($events -join "`n") -or (ConvertTo-Json -InputObject $s.event_times -Compress) -cne '[[1234,2345],[4567,7891]]') { throw 'SRT Save/reopen lost full events or milliseconds.' }
    Default-Evidence 'DefaultStylesSrtNativeSaveAndReopenPreserveExactContent' $s
    $s=Srt-Picker 'srtSaveAs' 'catalog.ass'; $saved=$s.events
    $s=Srt-Picker 'load' 'catalog.ass'; Default-Styles $s $atlas
    if(($s.events -join "`n") -cne ($saved -join "`n")) { throw 'ASS SaveAs/reopen lost complete saved events.' }
    Default-Evidence 'DefaultStylesSrtAssSaveAsAndReopenPreserveCompleteStyles' $s
    $s=Default-Page; Default-Choice 0 'NoDefault'; Default-Choice 2 'NoDefault'; Click 'accept'; $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    $noDefault=@('Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1',$secondary)
    $s=Default-NewDocument; Default-Styles $s $noDefault
    $s=Srt-Picker 'load' 'catalog.srt'; Default-Styles $s $noDefault
    Default-Evidence 'DefaultStylesCatalogWithoutDefaultPreservesBuiltinForAssAndSrt' $s
    $s=Default-Page; Default-Choice 0 ''; Default-Choice 2 ''; Click 'accept'; $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    $s=Default-NewDocument; Default-Styles $s @($noDefault[0])
    $s=Srt-Picker 'load' 'catalog.srt'; Default-Styles $s @($noDefault[0])
    Default-Evidence 'DefaultStylesEmptyCatalogUsesSharedBuiltinFallback' $s
    $s=Default-Page; Default-Choice 0 'Atlas Ω😀'; Default-Choice 2 'Atlas Ω😀'; Click 'accept'; $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    Remove-Item -LiteralPath (Join-Path $outputPath 'profile/user/catalog/Atlas Ω😀.sty')
    $s=Default-Page; Default-Candidates $s @('','Atlas Ω😀','Default','NoDefault')
    if($s.fields.default_catalog_choices[0].value -cne 'Atlas Ω😀' -or $s.fields.default_catalog_choices[2].value -cne 'Atlas Ω😀') { throw 'Missing configured catalog must remain selected in every relevant ComboBox.' }
    Click 'cancel'; $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    $s=Default-NewDocument; Default-Styles $s @($noDefault[0]); $s=Srt-Picker 'load' 'catalog.srt'; Default-Styles $s @($noDefault[0])
    Default-Evidence 'DefaultStylesMissingCatalogRetainsConfiguredNameAndSharedFallback' $s
    Text 'body' '{\pos(321,654)}Unsaved catalog Ω😀'; Text 'start' '0:00:01.730'; Text 'actor' 'Pending catalog actor Ω'
    $s=Wait-State {param($s) $s.modified -and $s.draft -and $s.owner_fields.body -ceq '{\pos(321,654)}Unsaved catalog Ω😀' -and $s.owner_fields.start -ceq '0:00:01.730' -and $s.owner_fields.actor -ceq 'Pending catalog actor Ω'}
    $snapshot=Srt-Snapshot $s; $sourceBytes=EveryChange-Bytes 'catalog.srt'
    [IO.File]::WriteAllText((Join-Path $outputPath 'malformed.srt'),"1`r`nThis is not a timestamp`r`nMalformed Ω`r`n")
    Srt-BeginOpen 'malformed.srt'
    $s=Wait-State {param($s) $s.confirm -and $s.notification_text.Contains('Parsing SRT: Expected timestamp pair at line 2') -and $s.targets.notificationOk}
    Click 'notificationOk'; $s=Wait-State {param($s) !$s.confirm -and !$s.loading -and $s.owner_enabled}; Srt-Unchanged $s $snapshot
    if((EveryChange-Bytes 'catalog.srt') -cne $sourceBytes) { throw 'Failed shared SRT read changed original source bytes.' }
    Default-Evidence 'DefaultStylesFailedSrtLoadPreservesCompleteDirtyDraftAndSource' $s
    $large=[IO.StreamWriter]::new((Join-Path $outputPath 'cancel-large.srt'),$false,[Text.UTF8Encoding]::new($true))
    try { for($i=1;$i -le 300000;$i++) { $large.WriteLine($i); $large.WriteLine('00:00:01,234 --> 00:00:02,345'); $large.WriteLine('Default catalog cancel Ω😀'); $large.WriteLine() } } finally { $large.Dispose() }
    Srt-BeginOpen 'cancel-large.srt'; $null=Wait-State {param($s) $s.loading -and $s.cancel_load_enabled -and $s.targets.cancelLoad}
    $cancelWatch=[Diagnostics.Stopwatch]::StartNew(); Click 'cancelLoad'
    $null=Wait-State {param($s) $s.loading -and !$s.cancel_load_enabled -and $s.editor.status.StartsWith('Cancelling load')}
    $s=Wait-State {param($s) !$s.loading -and $s.source -ceq 'catalog.srt' -and $s.owner_enabled}; Srt-Unchanged $s $snapshot
    if((EveryChange-Bytes 'catalog.srt') -cne $sourceBytes) { throw 'Cancelled shared SRT read changed original source bytes.' }
    [ordered]@{cancel_latency_ms=$cancelWatch.ElapsedMilliseconds;source_bytes=[IO.FileInfo]::new((Join-Path $outputPath 'cancel-large.srt')).Length;event_count=300000} | ConvertTo-Json | Set-Content (Join-Path $outputPath 'DefaultStylesCancelLatency.json') -Encoding utf8NoBOM
    Default-Evidence 'DefaultStylesCancelledLargeSrtLoadPreservesCompleteDirtyDraft' $s
    $s=Srt-Picker 'load' 'catalog.srt'; Default-Styles $s @($noDefault[0]); $snapshot=Srt-Snapshot $s
    $s=Default-Page; Default-Choice 2 'NoDefault'; Click 'accept'; $s=Wait-State {param($s) !$s.open -and $s.owner_enabled}; Srt-Unchanged $s $snapshot
    Default-Evidence 'DefaultStylesOkPersistsNewCatalogWithoutRestylingCurrentSrt' $s
    Text 'body' 'Dirty catalog external Ω😀'; Text 'start' '0:00:01.730'; Text 'actor' 'Pending external catalog Ω'
    $s=Wait-State {param($s) $s.modified -and $s.draft -and $s.owner_fields.body -ceq 'Dirty catalog external Ω😀' -and $s.owner_fields.start -ceq '0:00:01.730' -and $s.owner_fields.actor -ceq 'Pending external catalog Ω'}; $snapshot=Srt-Snapshot $s
    $script:externalEvidence=@(); $external=[IO.File]::ReadAllText((Join-Path $outputPath 'catalog.srt')).Replace('Saved catalog Ω😀','External first Ω😀')
    $disk=External-Write 'catalog.srt' $external
    $null=External-Prompt 'reload' $true; Click 'confirmNo'; $s=Wait-State {param($s) !$s.confirm}; Srt-Unchanged $s $snapshot
    if((EveryChange-Bytes 'catalog.srt') -cne $disk) { throw 'External reload No overwrote external SRT source.' }
    Default-Evidence 'DefaultStylesExternalReloadNoPreservesCompleteDirtyDraft' $s
    $external=$external.Replace('External first Ω😀','External accepted Ω😀'); $null=External-Write 'catalog.srt' $external
    $null=External-Prompt 'reload' $true; Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and !$s.loading -and !$s.modified -and !$s.draft -and $s.owner_fields.body -ceq '{\b1}External accepted Ω😀{\b}\Nsecond line'}
    Default-Styles $s $noDefault
    $externalEvents=@('Dialogue: 0,0:00:01.23,0:00:02.35,Default,,0,0,0,,{\b1}External accepted Ω😀{\b}\Nsecond line',$events[1])
    if(($s.events -join "`n") -cne ($externalEvents -join "`n") -or (ConvertTo-Json -InputObject $s.event_times -Compress) -cne '[[1234,2345],[4567,7891]]' -or $s.can_undo -or $s.can_redo) { throw 'External reload Yes lost exact full events or clean history.' }
    Default-Evidence 'DefaultStylesExternalReloadYesConsumesNewCatalogAndExactEvents' $s
    Text 'body' 'Own save catalog Ω😀'; $s=Wait-State {param($s) $s.modified -and $s.owner_fields.body -ceq 'Own save catalog Ω😀'}
    Click 'manualSave'; $s=Wait-State {param($s) !$s.modified -and !$s.file_open}; $generation=$s.message_generation
    $s=External-Quiet $generation 'Default catalog SRT own Save'; Default-Styles $s $noDefault
    Default-Evidence 'DefaultStylesOwnSrtSaveUpdatesExternalBaseline' $s
    $s=Srt-Picker 'srtSaveAs' 'watch-target.ass'; $snapshot=Srt-Snapshot $s; $generation=$s.message_generation
    $null=External-Write 'catalog.srt' $external.Replace('External accepted Ω😀','Changed former source Ω😀')
    $s=External-Quiet $generation 'Default catalog SaveAs former SRT target'; Srt-Unchanged $s $snapshot
    Default-Evidence 'DefaultStylesAssSaveAsSeparatesPreviousExternalTarget' $s
    $s=Default-Page; $snapshot=Srt-Snapshot $s
    Click 'restore' ; $s=Wait-State {param($s) $s.confirm -and $s.notification_text -match 'Restore defaults'}; Click 'confirmNo'; $s=Wait-State {param($s) !$s.confirm -and $s.open}; Srt-Unchanged $s $snapshot
    Default-Evidence 'DefaultStylesRestoreNoPreservesCatalogsAndCurrentDocument' $s
    $scope=Without-LiveOptions (Read-SharedText (Join-Path $outputPath 'profile/user/config.json'))
    Click 'restore'; $null=Wait-State {param($s) $s.confirm}; Click 'confirmYes'; $s=Wait-State {param($s) $s.open -and $s.layout_ready -and !$s.confirm -and !$s.fields.apply_enabled}
    Default-Options $s @('Default','Default','Default','Default','Default'); Default-Candidates $s @('Default','NoDefault')
    $restored=Disk-Defaults
    if((Without-LiveOptions $restored) -cne $scope) { throw 'Restore changed complete unrelated configuration.' }
    Srt-Unchanged $s $snapshot; Default-Evidence 'DefaultStylesRestoreYesPersistsFiveDefaultsAndRebuildsCandidates' $s
    Click 'cancel'; $null=Wait-State {param($s) !$s.open -and $s.owner_enabled}
    Key 'body' 'F10'; $null=Wait-State {param($s) $s.captureDone -ge 2}
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) { throw 'Default styles workflow did not exit normally.' }
    $result.status='passed'; $result.normal_exit=$true
}
function Run-Srt {
    $script:srtOpenGenerations=@()
    $script:backupResults=[ordered]@{boundaries=@();open_generations=@()}
    $s=Wait-State {param($s) $s.geometry_ready -and !$s.loaded}
    $source="1`r`n00:00:01,250 --> 00:00:03,500`r`n<b>Ω😀 café</b>`r`n<i>第二行</i>`r`n`r`n2`r`n00:00:04,000 --> 00:00:05,750`r`n<u>Under</u> <s>Strike</s>`r`n"
    [IO.File]::WriteAllText((Join-Path $outputPath 'ordinary.srt'),$source,[Text.UTF8Encoding]::new($true))
    $s=Srt-Picker 'load' 'ordinary.srt'
    $expected=@('Dialogue: 0,0:00:01.25,0:00:03.50,Default,,0,0,0,,{\b1}Ω😀 café{\b}\N{\i1}第二行{\i}', 'Dialogue: 0,0:00:04.00,0:00:05.75,Default,,0,0,0,,{\u1}Under{\u} {\s1}Strike{\s}')
    if (($s.events -join "`n") -cne ($expected -join "`n") -or $s.modified -or $s.can_undo -or $s.active -ne 0 -or ($s.grid.selected -join ',') -cne '0') { throw 'SrtNativeOpenPreservesCompleteSharedReaderEvents: complete events or clean initial state differ from literal oracle.' }
    Srt-Evidence 'SrtNativeOpenPreservesCompleteSharedReaderEvents' $s
    Text 'body' '{\b1}Edited Ω😀{\b0}\N第二行'
    $s=Wait-State {param($s) $s.modified -and $s.owner_fields.body -ceq '{\b1}Edited Ω😀{\b0}\N第二行'}
    $expected[0]='Dialogue: 0,0:00:01.25,0:00:03.50,Default,,0,0,0,,{\b1}Edited Ω😀{\b0}\N第二行'
    Click 'manualSave'; $s=Wait-State {param($s) !$s.modified -and !$s.file_open}
    if (($s.events -join "`n") -cne ($expected -join "`n") -or $s.source -cne 'ordinary.srt') { throw 'SRT Save changed in-memory events or adopted an ASS path.' }
    $expected[0]=$expected[0].Replace('{\b0}','{\b}')
    $s=Srt-Picker 'load' 'ordinary.srt'
    if (($s.events -join "`n") -cne ($expected -join "`n")) { throw 'SRT actual save/reopen lost complete events.' }
    Srt-Evidence 'SrtNativeEditSaveAndReopenPreservesCompleteEvents' $s
    Text 'body' '{\pos(123,456)}ASS-only Ω😀'
    $s=Wait-State {param($s) $s.modified -and $s.owner_fields.body -ceq '{\pos(123,456)}ASS-only Ω😀'}
    Text 'start' '0:00:01.37'; $s=Wait-State {param($s) $s.draft}
    $snapshot=Backup-Snapshot $s; $bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'ordinary.srt')))
    Click 'manualSave'; $s=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileCancel}
    if ($s.file_default_extension -cne 'ass' -or $s.file_filter -match '\*\.srt') { throw 'Unsupported SRT edit did not require ASS Save As.' }
    Click 'fileCancel'; $s=Wait-State {param($s) !$s.file_open -and !$s.file_active}; Backup-Unchanged $s $snapshot
    if ([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'ordinary.srt'))) -cne $bytes) { throw 'SaveAs Cancel altered SRT source bytes.' }
    Srt-Evidence 'SrtUnsupportedEditSaveAsCancelPreservesCompleteState' $s
    $s=Srt-Picker 'srtSaveAs' 'converted.ass'
    $written=$s.events; $writtenStyles=$s.styles; $writtenAttachments=$s.attachments
    $s=Srt-Picker 'load' 'converted.ass'
    if (($s.events -join "`n") -cne ($written -join "`n") -or ($s.styles -join "`n") -cne ($writtenStyles -join "`n") -or ($s.attachments -join "`n") -cne ($writtenAttachments -join "`n")) { throw 'ASS SaveAs/reopen lost complete events/styles/attachments.' }
    Srt-Evidence 'SrtNativeSaveAsAssAndReopenPreservesCompleteDocument' $s
    $s=Srt-Picker 'load' 'ordinary.srt'
    Key 'body' 'F10'; $null=Wait-State {param($s) $s.captureDone -ge 1}
    Click 'srtExtraStyle'; $s=Wait-State {param($s) $s.styles.Count -eq 2 -and $s.modified -and $s.can_save}
    $styleSnapshot=($s.styles | ConvertTo-Json -Compress); $eventSnapshot=$s.events
    Click 'manualSave'; $s=Wait-State {param($s) !$s.modified -and !$s.file_open}
    if (($s.styles | ConvertTo-Json -Compress) -cne $styleSnapshot -or ($s.events -join "`n") -cne ($eventSnapshot -join "`n")) { throw 'SRT writer mutated in-memory styles/events.' }
    Srt-Evidence 'SrtAdditionalStyleDefinitionAllowsOriginalFormatSave' $s
    Click 'srtEventStyle'; $s=Wait-State {param($s) !$s.can_save -and $s.modified}
    Srt-CancelSave 'SrtNonDefaultEventStyleRequiresAssSaveAs'
    $s=Srt-Picker 'load' 'ordinary.srt'
    Click 'srtAttachment'; $s=Wait-State {param($s) $s.attachments.Count -eq 1 -and !$s.can_save -and $s.modified}
    Srt-CancelSave 'SrtAttachmentRequiresAssSaveAs'
    $s=Srt-Picker 'load' 'ordinary.srt'
    Click 'srtUtf16'; $null=Wait-State {param($s) $s.save_charset -ceq 'UTF-16LE'}
    Text 'body' 'UTF16 Ω😀 café 日本語'; $s=Wait-State {param($s) $s.modified -and $s.owner_fields.body -ceq 'UTF16 Ω😀 café 日本語'}
    Click 'manualSave'; $s=Wait-State {param($s) !$s.modified -and !$s.file_open}
    $utf16=[IO.File]::ReadAllBytes((Join-Path $outputPath 'ordinary.srt'))
    if ($utf16.Length -lt 2 -or $utf16[0] -ne 255 -or $utf16[1] -ne 254 -or ![Text.Encoding]::Unicode.GetString($utf16).Contains('UTF16 Ω😀 café 日本語')) { throw 'SRT save ignored actual UTF16 Save Charset or lost Unicode.' }
    Copy-Item (Join-Path $outputPath 'ordinary.srt') (Join-Path $outputPath 'saved-utf16.srt')
    $s=Srt-Picker 'load' 'ordinary.srt'
    $utfExpected=@('Dialogue: 0,0:00:01.25,0:00:03.50,Default,,0,0,0,,UTF16 Ω😀 café 日本語',$expected[1])
    if (($s.events -join "`n") -cne ($utfExpected -join "`n")) { throw 'Actual UTF16 SRT reopen did not restore exact complete events.' }
    Srt-Evidence 'SrtConfiguredUtf16SaveAndAutomaticCharsetReopen' $s
    Click 'srtUtf8'; $null=Wait-State {param($s) $s.save_charset -ceq 'UTF-8'}
    $previewBase=Wait-State {param($s) $s.can_save -and !$s.modified}; $previewBytes=EveryChange-Bytes 'ordinary.srt'; $previewSnapshot=Autosave-Snapshot $previewBase
    Click 'editorFont'; $null=Wait-State {param($s) $s.picker.open}; Text 'pickerFace' 'Tahoma'; Text 'pickerSize' '27'
    $s=Wait-State {param($s) $s.picker.open -and $s.owner_fields.body.Contains('\fnTahoma') -and $s.owner_fields.body.Contains('\fs27') -and $s.can_save}
    if ((EveryChange-Bytes 'ordinary.srt') -cne $previewBytes) { throw 'Transient native font preview changed actual SRT source.' }
    Srt-Evidence 'SrtTransientNativeFontPreviewUsesPristineCanSave' $s
    Click 'pickerCancel'; $s=Wait-State {param($s) !$s.picker.open -and $s.can_save}; Autosave-FontRestored $s $previewSnapshot
    if (($s.styles -join "`n") -cne ($previewBase.styles -join "`n") -or (EveryChange-Bytes 'ordinary.srt') -cne $previewBytes) { throw 'Native font Cancel changed SRT styles/source bytes.' }
    Srt-Evidence 'SrtNativeFontPreviewCancelPreservesPristineDocument' $s
    Click 'editorFont'; $null=Wait-State {param($s) $s.picker.open}; Text 'pickerFace' 'Tahoma'; Text 'pickerSize' '27'
    $null=Wait-State {param($s) $s.picker.open -and $s.owner_fields.body.Contains('\fnTahoma') -and $s.can_save}; Click 'pickerAccept'
    $s=Wait-State {param($s) !$s.picker.open -and $s.modified -and !$s.can_save -and $s.owner_fields.body.Contains('\fnTahoma')}
    if ((EveryChange-Bytes 'ordinary.srt') -cne $previewBytes) { throw 'Committed unrepresentable font unexpectedly wrote SRT source.' }
    Srt-Evidence 'SrtCommittedNativeFontRequiresAssSaveAs' $s
    $s=Srt-Picker 'load' 'ordinary.srt'
    Click 'srtEveryOn'; $null=Wait-State {param($s) $s.options.autosave_on_every_change}
    Text 'body' 'Actual SRT automatic Ω😀 café'
    $s=Wait-State {param($s) !$s.modified -and $s.owner_fields.body -ceq 'Actual SRT automatic Ω😀 café'}
    if (![IO.File]::ReadAllText((Join-Path $outputPath 'ordinary.srt')).Contains('Actual SRT automatic Ω😀 café')) { throw 'EveryChange did not actually write eligible SRT source.' }
    Srt-Evidence 'SrtEveryChangeWritesActualOriginalSrt' $s
    $eligibleBytes=EveryChange-Bytes 'ordinary.srt'
    Text 'body' '{\pos(123,456)'
    $s=Wait-State {param($s) !$s.modified -and $s.can_save -and $s.owner_fields.body -ceq '{\pos(123,456)'}
    $prefixExpected="1`r`n00:00:01,250 --> 00:00:03,500`r`n{\pos(123,456)`r`n`r`n2`r`n00:00:04,000 --> 00:00:05,750`r`n<u>Under</u> <s>Strike</s>`r`n`r`n"
    $prefixBytes=[Convert]::ToBase64String([byte[]](@(239,187,191)+[Text.Encoding]::UTF8.GetBytes($prefixExpected)))
    if((EveryChange-Bytes 'ordinary.srt') -cne $prefixBytes){throw 'Native unclosed override input must automatically save the complete literal SRT oracle.'}
    $prefixWriteTime=[IO.File]::GetLastWriteTimeUtc((Join-Path $outputPath 'ordinary.srt')).Ticks
    $prefixRevision=$s.committed_revision
    $inputBoundaries=[ordered]@{unclosed=[ordered]@{committed_revision=$prefixRevision;source_bytes=$prefixBytes;source_write_ticks=$prefixWriteTime}}
    Srt-Evidence 'SrtEveryChangeSavesNativeUnclosedOverrideAsLiteralText' $s
    Key 'body' 'End'; $body=Resolve-Target 'body'; $null=Request 'IO' $body.id '!Type:}'
    $s=Wait-State {param($s) $s.modified -and !$s.can_save -and $s.owner_fields.body -ceq '{\pos(123,456)}'}
    if($s.committed_revision -ne ($prefixRevision+1)){throw 'One native closing brace must publish exactly one committed revision.'}
    $snapshot=Srt-Snapshot $s; $quiet=[Diagnostics.Stopwatch]::StartNew()
    do { $s=Wait-State {param($s) !$s.loading}; Srt-Unchanged $s $snapshot; if((EveryChange-Bytes 'ordinary.srt') -cne $prefixBytes -or [IO.File]::GetLastWriteTimeUtc((Join-Path $outputPath 'ordinary.srt')).Ticks -ne $prefixWriteTime){throw 'Closing an unsupported override rewrote the previously saved literal SRT bytes or modification time.'}; Start-Sleep -Milliseconds 25 } while($quiet.ElapsedMilliseconds -lt 650)
    $inputBoundaries.closed=[ordered]@{committed_revision=$s.committed_revision;source_bytes=(EveryChange-Bytes 'ordinary.srt');source_write_ticks=[IO.File]::GetLastWriteTimeUtc((Join-Path $outputPath 'ordinary.srt')).Ticks}
    Srt-Evidence 'SrtEveryChangeClosingNativeOverrideKeepsSavedBytesAndTime' $s
    Text 'body' 'Actual SRT automatic Ω😀 café'
    $s=Wait-State {param($s) !$s.modified -and $s.can_save -and $s.owner_fields.body -ceq 'Actual SRT automatic Ω😀 café' -and (EveryChange-Bytes 'ordinary.srt') -ceq $eligibleBytes}
    $atomicRevision=$s.committed_revision
    Click 'srtClipboardUnsupported'; Click 'body'; Key 'body' @('Ctrl+A','Ctrl+V')
    $s=Wait-State {param($s) $s.modified -and !$s.can_save -and $s.owner_fields.body -ceq '{\pos(123,456)}Automatic forbidden Ω😀'}
    if($s.committed_revision -ne ($atomicRevision+1)){throw 'One native paste must publish exactly one committed revision.'}
    $snapshot=Srt-Snapshot $s; $quiet=[Diagnostics.Stopwatch]::StartNew()
    do { $s=Wait-State {param($s) !$s.loading}; Srt-Unchanged $s $snapshot; if((EveryChange-Bytes 'ordinary.srt') -cne $eligibleBytes){throw 'Ineligible automatic edit overwrote SRT source.'}; Start-Sleep -Milliseconds 25 } while($quiet.ElapsedMilliseconds -lt 650)
    Srt-Evidence 'SrtEveryChangeRejectsUnrepresentableEditsWithoutSourceWrite' $s
    $inputBoundaries.atomic=[ordered]@{input='native Ctrl+V';committed_revision_before=$atomicRevision;committed_revision_after=$s.committed_revision;expected_source_bytes=$eligibleBytes;actual_source_bytes=(EveryChange-Bytes 'ordinary.srt')}
    $inputBoundaries | ConvertTo-Json -Depth 6 | Set-Content (Join-Path $outputPath 'srt-native-input-boundaries.json') -Encoding utf8NoBOM
    Click 'srtEveryOff'; $null=Wait-State {param($s) !$s.options.autosave_on_every_change}
    $recoveryDirectory=Join-Path $outputPath 'profile/user/srt-recovery'
    $s=Autosave-Apply $true 1 '?user/srt-recovery'; $recoverySnapshot=Autosave-Snapshot $s; $recoveryEvents=$s.events; $recoveryBytes=EveryChange-Bytes 'ordinary.srt'
    $recoveryStyles=$s.styles; $recoveryLive=Srt-Snapshot $s; $recoveryClock=[Diagnostics.Stopwatch]::StartNew(); $recoveryComplete=$false
    do {
        Check-Process; $files=Autosave-Files $recoveryDirectory
        if($files.Count -gt 1){throw 'SRT one committed version produced more than one periodic recovery copy.'}
        if($files.Count -eq 1){
            $recoveryRaw=[IO.File]::ReadAllText($files[0].FullName)
            $actualEvents=@($recoveryRaw -split '\r?\n'|Where-Object {$_ -match '^(Dialogue|Comment):'})
            $actualStyles=@($recoveryRaw -split '\r?\n'|Where-Object {$_.StartsWith('Style:')})
            $recoveryComplete=($actualEvents -join "`n") -ceq ($recoveryEvents -join "`n") -and ($actualStyles -join "`n") -ceq ($recoveryStyles -join "`n") -and $recoveryRaw.Contains('[Script Info]') -and $recoveryRaw.Contains('[V4+ Styles]') -and $recoveryRaw.Contains('[Events]')
            if($recoveryComplete){break}
        }
        Start-Sleep -Milliseconds 25
    } while($recoveryClock.Elapsed.TotalSeconds -lt 8)
    if(!$recoveryComplete){throw 'Real UiTimer failed to write complete SRT-edit ASS recovery within eight seconds.'}
    $s=Wait-State {param($s) $s.editor.status.Contains($files[0].Name)}; Srt-Unchanged $s $recoveryLive
    $s=Autosave-Apply $false 1 '?user/srt-recovery'
    if((EveryChange-Bytes 'ordinary.srt') -cne $recoveryBytes -or !$s.modified -or $s.can_save){throw 'SRT periodic recovery rewrote source or cleared unrepresentable dirty state.'}
    $recoveryFile=@(Autosave-Files $recoveryDirectory)[0]
    Copy-Item -LiteralPath $recoveryFile.FullName -Destination (Join-Path $outputPath 'srt-periodic-recovery.ass')
    Srt-Evidence 'SrtPeriodicAutosaveCreatesAssRecoveryWithoutSourceOverwrite' $s
    $s=Srt-Picker 'load' 'srt-periodic-recovery.ass'
    if(($s.events -join "`n") -cne ($recoveryEvents -join "`n")){throw 'Actual ASS recovery reopen lost complete unrepresentable SRT edits.'}
    Srt-Evidence 'SrtPeriodicAssRecoveryActualReopenPreservesEdits' $s
    $s=Srt-Picker 'load' 'ordinary.srt'
    Text 'body' '{\pos(123,456)}Automatic forbidden Ω😀'; $s=Wait-State {param($s) $s.modified -and !$s.can_save}
    Text 'start' '0:00:01.37'; Text 'actor' 'Pending SRT Actor Ω'; $s=Wait-State {param($s) $s.draft -and $s.owner_fields.actor -ceq 'Pending SRT Actor Ω'}
    $snapshot=Srt-Snapshot $s
    [IO.File]::WriteAllText((Join-Path $outputPath 'malformed.srt'),"1`r`nThis is not a timestamp`r`nMalformed Ω`r`n")
    [IO.File]::WriteAllText((Join-Path $outputPath 'srt-expected-parse-error.txt'),'Parsing SRT: Expected timestamp pair at line 2')
    Srt-BeginOpen 'malformed.srt'
    $s=Wait-State {param($s) $s.confirm -and $s.srt_expected_errors -eq 1 -and $s.notification_text.Contains('Parsing SRT: Expected timestamp pair at line 2') -and $s.targets.notificationOk}
    Click 'notificationOk'; $s=Wait-State {param($s) !$s.confirm -and !$s.loading -and $s.owner_enabled}; Srt-Unchanged $s $snapshot
    Remove-Item -LiteralPath (Join-Path $outputPath 'srt-expected-parse-error.txt')
    Srt-Evidence 'SrtNativeFailedLoadPreservesDocumentAndDraft' $s
    $large=[IO.StreamWriter]::new((Join-Path $outputPath 'cancel-large.srt'),$false,[Text.UTF8Encoding]::new($true))
    try { for($i=1;$i -le 300000;$i++) { $large.WriteLine($i);$large.WriteLine('00:00:01,234 --> 00:00:02,345');$large.WriteLine('Large cancellation Ω😀');$large.WriteLine() } } finally { $large.Dispose() }
    Srt-BeginOpen 'cancel-large.srt'
    $null=Wait-State {param($s) $s.loading -and $s.targets.cancelLoad -and $s.cancel_load_enabled}
    $cancelWatch=[Diagnostics.Stopwatch]::StartNew(); Click 'cancelLoad'
    $null=Wait-State {param($s) $s.loading -and !$s.cancel_load_enabled -and $s.editor.status.StartsWith('Cancelling load')}
    $s=Wait-State {param($s) !$s.loading -and $s.source -ceq 'ordinary.srt' -and $s.owner_enabled}
    Srt-Unchanged $s $snapshot
    [ordered]@{cancel_latency_ms=$cancelWatch.ElapsedMilliseconds;source_bytes=[IO.FileInfo]::new((Join-Path $outputPath 'cancel-large.srt')).Length} | ConvertTo-Json | Set-Content (Join-Path $outputPath 'SrtCancelLatency.json') -Encoding utf8NoBOM
    Srt-Evidence 'SrtNativeCancelledLoadPreservesDocumentAndDraft' $s
    $s=Srt-Picker 'load' 'ordinary.srt'
    $script:externalEvidence=@()
    $original=[IO.File]::ReadAllText((Join-Path $outputPath 'ordinary.srt'))
    Text 'body' 'Dirty SRT external Ω😀'; Text 'start' '0:00:01.37'
    $s=Wait-State {param($s) $s.modified -and $s.draft}; $snapshot=Srt-Snapshot $s
    $external=$original.Replace('Actual SRT automatic Ω😀 café','First external SRT Ω😀 café')
    $disk=External-Write 'ordinary.srt' $external
    $null=External-Prompt 'reload' $true; Click 'confirmNo'; $s=Wait-State {param($s) !$s.confirm}; Srt-Unchanged $s $snapshot
    if ((EveryChange-Bytes 'ordinary.srt') -cne $disk) { throw 'SRT reload No overwrote external source.' }
    Srt-Evidence 'SrtExternalReloadNoPreservesCompleteDirtyDraft' $s
    $external=$external.Replace('First external SRT Ω😀 café','Second external SRT Ω😀 café'); $null=External-Write 'ordinary.srt' $external
    $null=External-Prompt 'reload' $true; Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and !$s.loading -and !$s.modified -and !$s.draft -and $s.owner_fields.body -ceq 'Second external SRT Ω😀 café'}
    $externalExpected=@('Dialogue: 0,0:00:01.25,0:00:03.50,Default,,0,0,0,,Second external SRT Ω😀 café',$expected[1])
    if (($s.events -join "`n") -cne ($externalExpected -join "`n") -or $s.can_undo -or $s.can_redo -or $s.styles.Count -ne 1) { throw 'SRT external reload Yes did not adopt exact clean shared-reader events/styles.' }
    Srt-Evidence 'SrtExternalReloadYesUsesActualSharedSrtReader' $s
    Text 'body' 'Own saved SRT Ω😀'; $s=Wait-State {param($s) $s.modified}; Click 'manualSave'
    $s=Wait-State {param($s) !$s.modified -and !$s.confirm}; $s=External-Quiet $s.message_generation 'SrtOwnSaveQuietBaseline'
    Srt-Evidence 'SrtOwnSaveUpdatesExternalFileBaseline' $s
    $outside=[IO.File]::ReadAllText((Join-Path $outputPath 'ordinary.srt')).Replace('Own saved SRT Ω😀','Conflicting external SRT Ω😀')
    $conflict=External-Write 'ordinary.srt' $outside; $null=External-Prompt 'reload'; Click 'confirmNo'; $null=Wait-State {param($s) !$s.confirm}
    Text 'body' 'Confirmed overwrite SRT Ω😀'; $s=Wait-State {param($s) $s.modified -and $s.owner_fields.body -ceq 'Confirmed overwrite SRT Ω😀'}; $snapshot=Srt-Snapshot $s
    Click 'manualSave'; $null=External-Prompt 'overwrite'; Click 'confirmNo'; $s=Wait-State {param($s) !$s.confirm}; Srt-Unchanged $s $snapshot
    if ((EveryChange-Bytes 'ordinary.srt') -cne $conflict) { throw 'Rejected SRT overwrite changed external bytes.' }
    Srt-Evidence 'SrtExternalOverwriteNoRetainsActualSourceAndEdits' $s
    Click 'manualSave'; $null=External-Prompt 'overwrite'; Click 'confirmYes'; $s=Wait-State {param($s) !$s.confirm -and !$s.modified}
    if (![IO.File]::ReadAllText((Join-Path $outputPath 'ordinary.srt')).Contains('Confirmed overwrite SRT Ω😀')) { throw 'Confirmed overwrite did not save actual SRT content.' }
    Srt-Evidence 'SrtExternalOverwriteYesWritesActualSrt' $s
    $s=Srt-Picker 'srtSaveAs' 'isolated.ass'; $snapshot=Srt-Snapshot $s; $savedAss=EveryChange-Bytes 'isolated.ass'
    $null=External-Write 'ordinary.srt' $original; $s=External-Quiet $s.message_generation 'SrtSaveAsStopsOldTargetWatch'; Srt-Unchanged $s $snapshot
    if ((EveryChange-Bytes 'isolated.ass') -cne $savedAss) { throw 'Old SRT target change rewrote new ASS target.' }
    Srt-Evidence 'SrtSaveAsSeparatesPreviousExternalTarget' $s
    $normal="1`r`n00:00:02,000 --> 00:00:04,567`r`nB`r`n`r`n2`r`n00:00:01,234 --> 00:00:03,345`r`nA`r`n`r`n3`r`n00:00:05,123 --> 00:00:06,234`r`nC`r`n`r`n4`r`n00:00:06,234 --> 00:00:07,345`r`nC`r`n"
    [IO.File]::WriteAllText((Join-Path $outputPath 'normalized.srt'),$normal,[Text.UTF8Encoding]::new($true))
    $s=Srt-Picker 'load' 'normalized.srt'
    if ((ConvertTo-Json -InputObject $s.event_times -Compress) -cne '[[2000,4567],[1234,3345],[5123,6234],[6234,7345]]') { throw 'SRT reader rounded millisecond boundaries before publication.' }
    Click 'srtNormalizeComment'; $s=Wait-State {param($s) $s.events.Count -eq 5 -and $s.events[4].StartsWith('Comment:') -and $s.modified -and $s.can_save}
    Text 'actor' 'Lossy actor Ω'; Key 'actor' 'Enter'; $s=Wait-State {param($s) $s.events[0].Contains(',Lossy actor Ω,') -and $s.can_save}
    $beforeEvents=$s.events; $beforeTimes=$s.event_times; $beforeStyles=$s.styles
    Click 'manualSave'; $s=Wait-State {param($s) !$s.modified -and !$s.file_open}
    if (($s.events -join "`n") -cne ($beforeEvents -join "`n") -or (ConvertTo-Json -InputObject $s.event_times -Compress) -cne (ConvertTo-Json -InputObject $beforeTimes -Compress) -or ($s.styles -join "`n") -cne ($beforeStyles -join "`n")) { throw 'SRT sorting/overlap/comment conversion mutated live events/styles/timings.' }
    $normalExpected="1`r`n00:00:01,234 --> 00:00:02,000`r`nA`r`n`r`n2`r`n00:00:02,000 --> 00:00:03,345`r`nB`r`nA`r`n`r`n3`r`n00:00:03,345 --> 00:00:04,567`r`nB`r`n`r`n4`r`n00:00:05,123 --> 00:00:07,345`r`nC`r`n`r`n"
    $bytesExpected=[byte[]](@(239,187,191)+[Text.Encoding]::UTF8.GetBytes($normalExpected))
    if ([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'normalized.srt'))) -cne [Convert]::ToBase64String($bytesExpected)) { throw 'Actual SRT output differs from independent complete sorting/comment/overlap/identical/newline byte oracle.' }
    Srt-Evidence 'SrtWriterNormalizesCopyWithExactWholeFileOracle' $s
    $s=Srt-Picker 'load' 'normalized.srt'
    $normalEvents=@('Dialogue: 0,0:00:01.23,0:00:02.00,Default,,0,0,0,,A','Dialogue: 0,0:00:02.00,0:00:03.35,Default,,0,0,0,,B\NA','Dialogue: 0,0:00:03.35,0:00:04.57,Default,,0,0,0,,B','Dialogue: 0,0:00:05.12,0:00:07.35,Default,,0,0,0,,C')
    if (($s.events -join "`n") -cne ($normalEvents -join "`n") -or (ConvertTo-Json -InputObject $s.event_times -Compress) -cne '[[1234,2000],[2000,3345],[3345,4567],[5123,7345]]') { throw 'Normalized actual SRT reopen lost complete canonical event text or exact millisecond interval boundaries.' }
    Srt-Evidence 'SrtNormalizedSaveReopenPreservesExactMilliseconds' $s
    $captureBefore=$s.captureDone; Key 'body' 'F10'; $null=Wait-State {param($s) $s.captureDone -gt $captureBefore}
    if($s.srt_expected_errors -ne 1 -or (Test-Path (Join-Path $outputPath 'srt-expected-parse-error.txt'))){throw 'SRT exact single expected parse error was not consumed and reset.'}
    [IO.File]::WriteAllText((Join-Path $outputPath 'all-comment.srt'),$source,[Text.UTF8Encoding]::new($true))
    $s=Srt-Picker 'load' 'all-comment.srt'
    Click 'grid'; Key 'grid' 'Home'; $null=Wait-State {param($s) $s.active -eq 0 -and ($s.grid.selected -join ',') -ceq '0'}
    Key 'grid' 'Shift+End'; $s=Wait-State {param($s) $s.grid.selected.Count -eq 2}; Click 'srtComment'
    $s=Wait-State {param($s) $s.events.Count -eq 2 -and @($s.events|Where-Object {!$_.StartsWith('Comment:')}).Count -eq 0 -and $s.can_save -and $s.modified}
    $commentEvents=$s.events; $commentTimes=$s.event_times; $commentStyles=$s.styles
    Click 'manualSave'; $s=Wait-State {param($s) !$s.modified -and !$s.confirm}
    if(($s.events -join "`n") -cne ($commentEvents -join "`n") -or ($s.styles -join "`n") -cne ($commentStyles -join "`n") -or (ConvertTo-Json -InputObject $s.event_times -Compress) -cne (ConvertTo-Json -InputObject $commentTimes -Compress)){throw 'Comment-only SRT writer mutated live events/styles/times.'}
    if((EveryChange-Bytes 'all-comment.srt') -cne [Convert]::ToBase64String([byte[]]@(239,187,191))){throw 'Comment-only SRT did not write exactly the UTF8 BOM and no cues.'}
    Srt-Evidence 'SrtAllCommentSavePreservesLiveDocumentAndWritesEmptySrt' $s
    $s=Srt-Picker 'load' 'all-comment.srt' $true
    if($s.events.Count -ne 0 -or $s.event_times.Count -ne 0 -or $s.grid.document_ids.Count -ne 0 -or $s.active -ne -1 -or $s.styles.Count -ne 1 -or !$s.can_save -or $s.modified -or $s.can_undo){throw 'Actual comment-only output reopen did not restore an empty clean SRT document.'}
    Srt-Evidence 'SrtAllCommentSavedSrtActualReopenIsEmpty' $s
    [IO.File]::WriteAllBytes((Join-Path $outputPath 'empty.srt'),[byte[]]@(239,187,191))
    $s=Srt-Picker 'load' 'empty.srt' $true
    if($s.events.Count -ne 0 -or $s.grid.document_ids.Count -ne 0 -or $s.active -ne -1 -or !$s.can_save){throw 'Native empty SRT open produced spurious events or non-saveable state.'}
    $beforeEmptyRevision=$s.revision; Click 'manualSave'; $s=Wait-State {param($s) !$s.modified -and !$s.file_open -and $s.revision -gt $beforeEmptyRevision}
    if((EveryChange-Bytes 'empty.srt') -cne [Convert]::ToBase64String([byte[]]@(239,187,191))){throw 'Empty SRT save did not preserve exact BOM-only bytes.'}
    $s=Srt-Picker 'load' 'empty.srt' $true
    if($s.events.Count -ne 0 -or $s.grid.document_ids.Count -ne 0 -or $s.active -ne -1 -or $s.modified -or $s.can_undo -or $s.can_redo){throw 'Actual empty SRT save/reopen created events or dirty/history state.'}
    Srt-Evidence 'SrtEmptyNativeOpenSaveAndReopenPreservesEmptyFile' $s
    $noBom="1`r`n00:00:01,234 --> 00:00:02,345`r`n<i>A b, 😀—z!</i>`r`n"
    [IO.File]::WriteAllText((Join-Path $outputPath 'utf8-no-bom.srt'),$noBom,[Text.UTF8Encoding]::new($false))
    $s=Srt-Picker 'load' 'utf8-no-bom.srt'
    $s | ConvertTo-Json -Depth 30 | Set-Content (Join-Path $outputPath 'SrtUtf8NoBomActualOpenObservation.json') -Encoding utf8NoBOM
    if($s.events.Count -ne 1 -or $s.owner_fields.body -cne '{\i1}A b, 😀—z!{\i}' -or (ConvertTo-Json -InputObject $s.event_times -Compress) -cne '[[1234,2345]]'){throw 'SrtUtf8NoBomActualUnicodeReader: actual ordinary Open misdecoded valid UTF8 emoji/em dash input.'}
    Srt-Evidence 'SrtUtf8NoBomActualUnicodeReader' $s
    Click 'finish'
    if ($session.WaitForExit(5000) -ne 0 -or !(Read-SharedText (Join-Path $outputPath 'fixture-result.txt')).StartsWith('STATUS passed')) { throw 'SRT workflow fixture failed normal exit.' }
    $result.status='passed'; $result.normal_exit=$true
}

. (Join-Path $repo 'tests/smoke/gacui_editor_height_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_margin_spin_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_translation_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_fast_jump_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_visual_nudge_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_perspective_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_visual_appearance_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_coordinate_font_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_video_slider_keyframes_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_script_resolution_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_hotkeys_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_commands_bar_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_toolbar_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_video_toolbar_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_audio_playback_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_audio_display_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_audio_parameters_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_audio_colors_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_audio_overlay_font_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_audio_seconds_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_audio_backend_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_backend_locale_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_grid_color_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_character_counter_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_advanced_media_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_advanced_provider_preferences_http_scenario.ps1')

. (Join-Path $repo 'tests/smoke/gacui_discord_preferences_http_scenario.ps1')
Initialize-DiscordFixture
if($BackendLocale) {
    [IO.File]::WriteAllText((Join-Path $outputPath 'backend-locale-mode.txt'),'immutable startup language versus SDK locale changes and actual UI properties')
    [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'),'native final composition capture only')
}
. (Join-Path $repo 'tests/smoke/gacui_preferences_uia_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_preferences_layout_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_video_renderer_preferences_http_scenario.ps1')
. (Join-Path $repo 'tests/smoke/gacui_subtitle_provider_preferences_http_scenario.ps1')
if ($LayoutMatrix) { [IO.File]::WriteAllText((Join-Path $outputPath 'layout-matrix-mode.txt'),'actual active-page layout geometry') }
try {
    if ($AudioSeconds) { Write-PreferencesStartupStage 'launch_started' }
    $session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    if ($AudioSeconds) {
        Write-PreferencesStartupStage 'process_launched' @{ fixture_pid=$session.Process.Id; started_utc=$session.Process.StartTime.ToUniversalTime().ToString('O') }
    }
    $session.ExpectedPreferencesTitle=$(if($UiLanguage -ceq 'zh_CN'){'偏好'}else{'Preferences'})
    if ($LayoutMatrix) { Run-LayoutMatrix; return }
    if ($UiaWorkflow) { Run-UiaWorkflow; return }
    if ($Discord) { Run-Discord; return }
    if ($BackendLocale) { Run-BackendLocale; return }
    if ($GridFont) { Run-GridFont; return }
    if ($GridDisplay) { Run-GridDisplay; return }
    if ($GridFocus) { Run-GridFocus; return }
    if ($GridFrame) { Run-GridFrame; return }
    if ($GridColor) { Run-GridColor; return }
    if ($CharacterCounter) { Run-CharacterCounter; return }
    if ($SpectrumCache) { Run-SpectrumCache; return }
    if ($TimeInput) { Run-TimeInput; return }
    if ($LinkedMedia) { Run-LinkedMedia; return }
    if ($FontCatalog) { Run-FontCatalog; return }
    if ($EditorHeight) { Run-EditorHeight; return }
    if ($MarginSpin) { Run-MarginSpin; return }
    if ($TranslationPreferences) { Run-TranslationPreferences; return }
    if ($VideoSliderKeyframes) { Run-VideoSliderKeyframes; return }
    if ($FastJump) { Run-FastJump; return }
    if ($VisualNudge) { Run-VisualNudge; return }
    if ($PerspectivePreferences) { Run-PerspectivePreferences; return }
    if ($VisualAppearance) { Run-VisualAppearance; return }
    if ($CoordinateFont) { Run-CoordinateFont; return }
    if ($ScriptResolution) { Run-ScriptResolution; return }
    if ($Hotkeys) { Run-Hotkeys; return }
    if ($AdvancedProvider) { Run-AdvancedProvider; return }
    if ($AdvancedMedia) { Run-AdvancedMedia; return }
    if ($AudioColorsUnlisted) { Run-AudioColorsUnlisted; return }
    if ($AudioColors) { Run-AudioColors; return }
    if ($AudioParameters) { Run-AudioParameters; return }
    if ($AudioSeconds) { Run-AudioSeconds; return }
    if ($AudioOverlayFont) { Run-AudioOverlayFont; return }
    if ($VideoRenderer) { Run-VideoRenderer; return }
    if ($SubtitleProvider) { Run-SubtitleProvider; return }
    if ($AudioBackend) { Run-AudioBackend; return }
    if ($AudioDisplay) { Run-AudioDisplay; return }
    if ($AudioPlayback) { Run-AudioPlayback; return }
    if ($VideoToolbar) { Run-VideoToolbar; return }
    if ($Toolbar) { Run-Toolbar; return }
    if ($CommandsBar) { Run-CommandsBar; return }
    if ($DefaultStyles) { Run-DefaultStyles; return }
    elseif ($Srt) { Run-Srt; return }
    if ($ExternalChanges) { Run-ExternalChanges; return }
    if ($AutosaveEveryChange) { Run-AutosaveEveryChange; return }
    if ($Autosave) { Run-Autosave; return }
    if ($Backup) { Run-Backup; return }
    $initial = Wait-State { param($s) !$s.open -and $s.geometry_ready }
    Same-Options $initial @($true,$true,$true,$false,$true,$true) '' 10 16
    if ($initial.options_menu_caption -cne 'Options...') { throw 'Actual View app/options leaf must retain the wx Options... caption.' }
    if ($initial.loaded) { throw 'Empty owner must not need a subtitle document for Preferences.' }
    if ($initial.parameters.parameter.text -cne '-5' -or $initial.parameters.parameter.default -ne -5 -or $initial.parameters.parameter.step -ne 3 -or
        $initial.parameters.parameter.empty_default -ne -2 -or $initial.parameters.nullable.text -cne '2' -or $initial.parameters.nullable.step -ne 2 -or $null -ne $initial.parameters.nullable.empty_default) { throw 'Shared integer spinner native parameter samples did not initialize from independent negative/default/step/nullable literals.' }
    $parameterConfig=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    Click 'parameterUp'; $s=Wait-State {param($s) $s.parameters.parameter.text -ceq '-2'}
    $s=Parameter-Key 'parameter' 'Up' '1'
    $s=Parameter-Key 'parameter' 'Down' '-2'
    Click 'parameterDown'; $s=Wait-State {param($s) $s.parameters.parameter.text -ceq '-5'}
    Text 'parameter' '13'; $s=Wait-State {param($s) $s.parameters.parameter.text -ceq '13' -and !$s.parameters.parameter.up -and $s.parameters.parameter.down}
    $s=Parameter-Key 'parameter' 'Up' '13'
    Text 'parameter' '-11'; $s=Wait-State {param($s) $s.parameters.parameter.text -ceq '-11' -and !$s.parameters.parameter.down -and $s.parameters.parameter.up}
    Click 'parameterUp'; $s=Wait-State {param($s) $s.parameters.parameter.text -ceq '-8'}
    Text 'parameter' '12'; $s=Wait-State {param($s) $s.parameters.parameter.valid -and !$s.parameters.parameter.up}
    $s=Parameter-Key 'parameter' 'Up' '12'
    Text 'parameter' '-10'; $s=Wait-State {param($s) $s.parameters.parameter.valid -and !$s.parameters.parameter.down}
    $s=Parameter-Key 'parameter' 'Down' '-10'
    Text 'parameter' '14'; Key 'parameter' 'Enter'; Click 'parameterFocus'
    $s=Wait-State {param($s) $s.parameters.parameter.text -ceq '14' -and !$s.parameters.parameter.valid -and !$s.parameters.parameter.up -and !$s.parameters.parameter.down}
    Text 'parameter' 'bad'; Key 'parameter' 'Enter'; Click 'parameterFocus'
    $s=Wait-State {param($s) $s.parameters.parameter.text -ceq 'bad' -and !$s.parameters.parameter.valid}
    Click 'parameterReset'; $s=Wait-State {param($s) $s.parameters.parameter.text -ceq '-5' -and $s.parameters.parameter.valid}
    Text 'parameter' ''; Key 'parameter' 'Enter'
    $s=Wait-State {param($s) $s.parameters.parameter.text -ceq '-2' -and $s.parameters.parameter.valid}
    Text 'parameter' ''; Click 'parameterFocus'
    $s=Wait-State {param($s) $s.parameters.parameter.text -ceq '-2' -and $s.parameters.parameter.valid}
    Click 'nullableDown'; $s=Wait-State {param($s) $s.parameters.nullable.text -ceq '0'}
    $s=Parameter-Key 'nullable' 'Down' '-2'
    Text 'nullable' ''; Key 'nullable' 'Enter'; Click 'parameterFocus'
    $s=Wait-State {param($s) $s.parameters.nullable.text -ceq '' -and !$s.parameters.nullable.valid -and !$s.parameters.nullable.up -and !$s.parameters.nullable.down}
    Text 'nullable' '2147483648'; Key 'nullable' 'Enter'; Click 'parameterFocus'
    $s=Wait-State {param($s) $s.parameters.nullable.text -ceq '2147483648' -and !$s.parameters.nullable.valid}
    Click 'nullableReset'; $s=Wait-State {param($s) $s.parameters.nullable.text -ceq '2' -and $s.parameters.nullable.valid}
    Click 'parameterReset'; $s=Wait-State {param($s) $s.parameters.parameter.text -ceq '-5'}
    Same-Options $s @($true,$true,$true,$false,$true,$true) '' 10 16
    Same-Document $s @()
    if ((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $parameterConfig) { throw 'Independent shared spinner parameter controls changed persistent Preferences options.' }
    $s.parameters | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $outputPath 'integer-spinner-parameters.json') -Encoding utf8NoBOM
    $result.assertions += 'Real shared integer spinner controls exercise Step=3/2 across negative and positive values, negative Default/reset, nullable and configured EmptyDefault via Enter/blur, min/max and non-aligned near-boundaries, invalid/overflow text without clamp and no key-up repeat; Preferences options/store and empty document remain unchanged'
    if ($initial.parameters.decimal.text -cne '-0.20' -or $initial.parameters.decimal.places -ne 2 -or $initial.parameters.decimal.step -ne 0.1 -or
        $initial.parameters.milli.text -cne '-0.005' -or $initial.parameters.milli.places -ne 3 -or $initial.parameters.milli.step -ne 0.005 -or
        !$initial.parameters.decimal.configuration_valid -or !$initial.parameters.milli.configuration_valid) { throw 'Actual decimal parameter controls did not initialize exact independent precision/step/default literals.' }
    Text 'decimal' '0.20'; Click 'decimalCap'
    $s=Wait-State {param($s) $s.parameters.decimal.maximum -eq 0.3 -and $s.parameters.decimal.up}
    $s=Parameter-Key 'decimal' 'Up' '0.30'
    if ($s.parameters.decimal.up -or !$s.parameters.decimal.valid) { throw '0.2 + 0.1 must reach the real 0.3 maximum without a binary tail or disabled-before-boundary defect.' }
    $s=Parameter-Key 'decimal' 'Down' '0.20'
    Click 'decimalWide'; $s=Wait-State {param($s) $s.parameters.decimal.maximum -eq 1}
    Text 'decimal' '0.95'; $s=Wait-State {param($s) $s.parameters.decimal.valid -and !$s.parameters.decimal.up}
    $s=Parameter-Key 'decimal' 'Up' '0.95'
    Text 'decimal' '-0.95'; $s=Wait-State {param($s) $s.parameters.decimal.valid -and !$s.parameters.decimal.down}
    $s=Parameter-Key 'decimal' 'Down' '-0.95'
    Click 'decimalUp'; $s=Wait-State {param($s) $s.parameters.decimal.text -ceq '-0.85'}
    Text 'decimal' '0.123'; Key 'decimal' 'Enter'; Click 'parameterFocus'
    $s=Wait-State {param($s) $s.parameters.decimal.text -ceq '0.123' -and !$s.parameters.decimal.valid -and !$s.parameters.decimal.up -and !$s.parameters.decimal.down}
    Text 'decimal' 'NaN'; Key 'decimal' 'Enter'; Click 'parameterFocus'
    $s=Wait-State {param($s) $s.parameters.decimal.text -ceq 'NaN' -and !$s.parameters.decimal.valid}
    Click 'decimalReset'; $s=Wait-State {param($s) $s.parameters.decimal.text -ceq '-0.20' -and $s.parameters.decimal.valid}
    Text 'decimal' ''; Key 'decimal' 'Enter'
    $s=Wait-State {param($s) $s.parameters.decimal.text -ceq '0.25' -and $s.parameters.decimal.valid}
    Text 'decimal' ''; Click 'parameterFocus'
    $s=Wait-State {param($s) $s.parameters.decimal.text -ceq '0.25' -and $s.parameters.decimal.valid}
    Click 'milliUp'; $s=Wait-State {param($s) $s.parameters.milli.text -ceq '0.000'}
    $s=Parameter-Key 'milli' 'Up' '0.005'
    $s=Parameter-Key 'milli' 'Down' '0.000'
    Text 'milli' '0.030'; $s=Wait-State {param($s) $s.parameters.milli.valid -and !$s.parameters.milli.up}
    $s=Parameter-Key 'milli' 'Up' '0.030'
    Text 'milli' '-0.020'; $s=Wait-State {param($s) $s.parameters.milli.valid -and !$s.parameters.milli.down}
    Text 'milli' '0.028'; $s=Wait-State {param($s) $s.parameters.milli.valid -and !$s.parameters.milli.up}
    $s=Parameter-Key 'milli' 'Up' '0.028'
    Text 'milli' '0.0123'; Key 'milli' 'Enter'; Click 'parameterFocus'
    $s=Wait-State {param($s) $s.parameters.milli.text -ceq '0.0123' -and !$s.parameters.milli.valid}
    Text 'milli' '0.01'; Click 'milli2dp'
    $s=Wait-State {param($s) $s.parameters.milli.places -eq 2 -and !$s.parameters.milli.configuration_valid -and !$s.parameters.milli.valid -and !$s.parameters.milli.up -and !$s.parameters.milli.down}
    Click 'milliReset'; $s=Wait-State {param($s) $s.parameters.milli.text -ceq '0.01' -and !$s.parameters.milli.configuration_valid}
    Click 'milliMaxPlaces'; $s=Wait-State {param($s) $s.parameters.milli.places -eq 1074 -and $s.parameters.milli.configuration_valid -and $s.parameters.milli.text -ceq '0.01'}
    Click 'milliInvalid'; $s=Wait-State {param($s) $s.parameters.milli.places -eq 1075 -and !$s.parameters.milli.configuration_valid -and $s.parameters.milli.text -ceq '0.01'}
    Click 'milliNegative'; $s=Wait-State {param($s) $s.parameters.milli.places -eq -1 -and !$s.parameters.milli.configuration_valid -and $s.parameters.milli.text -ceq '0.01'}
    Click 'milli3dp'; $s=Wait-State {param($s) $s.parameters.milli.places -eq 3 -and $s.parameters.milli.configuration_valid -and $s.parameters.milli.valid -and $s.parameters.milli.text -ceq '0.01'}
    Click 'milliReset'; $s=Wait-State {param($s) $s.parameters.milli.text -ceq '-0.005'}
    Click 'decimalReset'; $s=Wait-State {param($s) $s.parameters.decimal.text -ceq '-0.20'}
    Same-Options $s @($true,$true,$true,$false,$true,$true) '' 10 16
    Same-Document $s @()
    if ((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $parameterConfig) { throw 'Decimal parameter controls changed persistent Preferences options.' }
    $s.parameters | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $outputPath 'numeric-spinner-parameters.json') -Encoding utf8NoBOM
    $result.assertions += 'Real NumericSpinner 2/3 decimal samples step 0.1/0.005 with exact fixed text, reach max 0.3 from 0.2 without binary tails, enforce negative/nonaligned bounds and fraction limits without rewrite, honor decimal Default/EmptyDefault, reject precision-incompatible configuration without silent rounding and validate public places 1074 vs invalid 1075/-1; key-up never repeats and options/store remain unchanged'
    if ($CaptureDialogs) {
        $before = $s.captureDone
        Key 'parameterFocus' 'F10'
        $s = Wait-State {param($s) $s.captureDone -eq ($before + 1)}
    }
    Click 'viewMenu'
    $null = Wait-State { param($s) $null -ne $s.targets.optionsMenu }
    Click 'optionsMenu'
    $s = Wait-State { param($s) $s.open -and $s.layout_ready -and !$s.owner_enabled }
    Check-Layout $s 0
    $s = Capture-Layout $s
    $initialWidth = $s.layout.client_width; $initialHeight = $s.layout.client_height
    $session.SelectPreferences()
    $window = $session.Windows()[0].Bounds
    $width = $window.Right - $window.Left; $height = $window.Bottom - $window.Top
    $pageHeight = $s.layout.generalPage.bounds.y2 - $s.layout.generalPage.bounds.y1
    $session.Resize($width, ($height+120))
    $taller = Wait-State {param($s) $s.layout_ready -and $s.layout.client_width -eq $initialWidth -and $s.layout.client_height -gt $initialHeight}
    Check-Layout $taller 0
    $tallerPageHeight = $taller.layout.generalPage.bounds.y2 - $taller.layout.generalPage.bounds.y1
    [ordered]@{before=$s.layout; taller=$taller.layout} | ConvertTo-Json -Depth 15 |
        Set-Content -LiteralPath (Join-Path $outputPath 'preferences-content-height.json') -Encoding utf8NoBOM
    if ($tallerPageHeight -ge ($taller.layout.viewport.bounds.y2 - $taller.layout.viewport.bounds.y1)) { throw 'Natural-height coverage requires scroll content shorter than the expanded viewport.' }
    if ($pageHeight -ne $tallerPageHeight) { throw 'Preferences scroll content stretched vertically with its viewport instead of retaining its natural height.' }
    $result.assertions += 'General scroll content retains its natural height when only the native viewport height increases'
    $session.Resize(($width+160), ($height+120))
    $expanded = Wait-State {param($s) $s.layout_ready -and $s.layout.client_width -gt $initialWidth -and $s.layout.client_height -gt $initialHeight}
    Check-Layout $expanded 0
    $s = Select-Page 1
    $s = Ensure-Target 'fontFace'
    $s = Capture-Layout $s
    $session.Resize($width, ([Math]::Max(1, $height-120)))
    $s = Wait-State {param($s) $s.layout_ready -and $s.layout.client_width -lt $expanded.layout.client_width -and $s.layout.client_height -lt $expanded.layout.client_height}
    Check-Layout $s 1
    $s = Ensure-Target 'ignoreWhitespace'
    $s = Capture-Layout $s
    Click 'interface'
    Key 'pages' 'Home'
    $s = Wait-State {param($s) $s.layout_ready -and $s.layout.selected_page -eq 0 -and $s.layout.tree_tag -eq 0}
    Check-Layout $s 0
    $s = Capture-Layout $s
    $result.assertions += 'Actual realized General/Interface tree leaves and native Home selection switch mutually exclusive pages; four literal wx categories, traditional font face/Choose row, following font size row and same-row Character Counter caption checkboxes and complete footer remain contained and ordered at expanded and compact native sizes; four layout captures retained'
    Click 'localized'; Click 'contains'; Text 'findHistory' '7'
    $s = Wait-State { param($s) $s.fields.findHistory -ceq '7' -and !$s.fields.localized -and !$s.fields.contains -and $s.fields.apply_enabled }
    Same-Options $s @($true,$true,$true,$false,$true,$true) '' 10 16
    Click 'cancel'; $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    Key 'open' 'Ctrl+Shift+P'
    $s = Wait-State { param($s) $s.open -and $s.layout_ready -and !$s.owner_enabled }
    if (!$s.fields.localized -or !$s.fields.contains -or $s.fields.findHistory -cne '16' -or $s.fields.apply_enabled) { throw 'Cancel/reopen failed to discard staged General values.' }
    Click 'cancel'; $null = Wait-State { param($s) !$s.open }
    $result.assertions += 'Without subtitles, actual View/Options menu and global app/options hotkey both open Preferences; Cancel/reopen preserve nine literal values'
    Click 'load'
    $s = Wait-State { param($s) $s.file_open -and !$s.file_loading -and $null -ne $s.targets.fileName -and $null -ne $s.targets.fileAccept }
    $pickerReturned = $s.file_returned
    $inputPath = [IO.Path]::GetFullPath('input.ass', $outputPath)
    Text 'fileName' $inputPath
    $null = Wait-State { param($s) $s.file_text -ceq $inputPath }
    Click 'fileAccept'
    $s = Wait-State { param($s) !$s.file_open -and !$s.file_active -and $s.file_returned -eq ($pickerReturned+1) -and $s.loaded -and !$s.loading -and $s.counter -ceq '4' }
    if (!$s.file_accepted -or ($s.file_names -join ',') -cne 'input.ass' -or $s.owner_fields.body -cne '{\i1}A b, 😀—z!') { throw 'Production subtitle/open did not accept native filename and re-project the literal active row.' }
    $result.assertions += 'Production subtitle/open uses the observed stock SDK chooser and actual native filename/Open; async adoption re-projects literal loaded body'
    $events = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/preferences.ass.in' | Where-Object { $_ -match '^(Dialogue|Comment):' })
    Same-Document $s $events
    $s = Open-Preferences
    Check-Readonly $s
    Media-Defaults $s
    $mediaStore=Without-LiveOptions (Read-SharedText (Join-Path $outputPath 'profile/user/config.json'))
    $s=Select-Preview 'audio' 3 'Audio'
    Click 'wheelZoom'; Click 'audioFocus'; Click 'videoPosition'
    Text 'dragSensitivitySpinner' '16'
    $s=Wait-State {param($s) !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
    Media-Defaults $s
    Text 'dragSensitivitySpinner' '12'; Text 'dragDeadZoneSpinner' '0'; Text 'snapDistanceSpinner' '25'
    if ($CaptureDialogs) { $s=Capture-Layout (Wait-State {param($s) $s.open -and $s.layout_ready}) }
    $s=Select-Preview 'video' 4 'Video'
    Click 'subtitleSync'
    Text 'screenshotPath' 'snapshots/nested'
    $s=Wait-State {param($s) $s.fields.apply_enabled}
    $s=Capture-Layout $s
    Click 'cancel'
    $s=Wait-State {param($s) !$s.open}
    Media-Defaults $s; Same-Document $s $events
    $s=Open-Preferences
    $s=Select-Preview 'audio' 3 'Audio'
    Click 'wheelZoom'; Click 'audioFocus'; Click 'videoPosition'
    Text 'dragSensitivitySpinner' '12'; Text 'dragDeadZoneSpinner' '0'; Text 'snapDistanceSpinner' '25'
    $s=Select-Preview 'video' 4 'Video'
    Click 'subtitleSync'; Text 'screenshotPath' 'snapshots/nested'
    Media-Choice 'videoWheelAction' 3; Media-Choice 'videoCtrlScroll' 5; Media-Choice 'videoShiftScroll' 6; Media-Choice 'defaultZoom' 11
    if ($CaptureDialogs) { $s=Capture-Layout (Wait-State {param($s) $s.open -and $s.layout_ready}) }
    Click 'apply'
    $s=Wait-State {param($s) !$s.fields.apply_enabled}
    Same-Media $s @($true,$true,$true,$true,$false,$false) @(12,0,25,3,5,6,11) 'snapshots/nested'
    Same-Document $s $events
    if ((Without-LiveOptions (Read-SharedText (Join-Path $outputPath 'profile/user/config.json'))) -cne $mediaStore) { throw 'Media Apply changed an option outside the exact editable scope.' }
    Click 'cancel'; $s=Wait-State {param($s) !$s.open}
    $s=Open-Preferences
    Same-Media $s @($true,$true,$true,$true,$false,$false) @(12,0,25,3,5,6,11) 'snapshots/nested'
    $s=Select-Preview 'audio' 3 'Audio'
    Click 'wheelZoom'; Click 'audioFocus'; Click 'videoPosition'
    Text 'dragSensitivitySpinner' '8'; Text 'dragDeadZoneSpinner' '5'; Text 'snapDistanceSpinner' '8'
    $s=Select-Preview 'video' 4 'Video'
    Click 'subtitleSync'; Text 'screenshotPath' '?video'
    Media-Choice 'videoWheelAction' 0; Media-Choice 'videoCtrlScroll' 2; Media-Choice 'videoShiftScroll' 4; Media-Choice 'defaultZoom' 7
    Click 'apply'; $s=Wait-State {param($s) !$s.fields.apply_enabled}
    Media-Defaults $s
    $s=Select-Page 0
    $result.assertions += 'Fourteen exact editable media fields: native cross-page edits, invalid numeric rejection, Cancel discard, Apply persistence, reopen, custom screenshot path and complete unrelated-store/document preservation; media dialog capture retained'
    if ($s.applied -ne 2) { throw 'Media preference phase did not perform exactly its two acknowledged Apply actions.' }
    $script:fontApplyBaseline = $s.applied
    $readonlyConfig = Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $s=Attempt-Readonly 'audio' 3 'Audio' 'Audio/Display/Draw/Keyframes in Karaoke Mode'
    $s=Capture-Layout $s
    $s=Attempt-Readonly 'colors' 7 'Colors' 'Colour/Audio Display/Syllable Boundaries'
    $s=Capture-Layout $s
    $s=Select-Preview 'advanced' 12 'Advanced'
    $s=Attempt-Readonly 'advancedAudio' 13 'Audio' 'Player/Audio/OSS/Device'
    $s=Capture-Layout $s
    Same-Options $s @($true,$true,$true,$false,$true,$true) '' 10 16
    Same-Document $s $events
    if ((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $readonlyConfig) { throw 'Readonly native selection/scroll/type operations changed complete persisted option-store bytes.' }
    $s=Select-Page 0
    $result.assertions += 'Complete stable-tag 15-page native tree and capability-gated 212 actual descriptor fields with the exact capability/Backup/Autosave-gated editable inventory including five Automation fields project independent bool/int/color/double/string sentinels; Audio/Colors/Advanced pages select and native-scroll, processed typing cannot edit values, unavailable models stay unavailable, and complete persisted config plus ASS/history remain unchanged; three readonly captures retained'
    $spinConfig = Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    Text 'findHistory' '7'; Click 'historyUp'
    $s = Wait-State {param($s) $s.fields.findHistory -ceq '8'}
    Click 'historyDown'; $s = Wait-State {param($s) $s.fields.findHistory -ceq '7'}
    $s = Spin-Key 'findHistory' 'Up' '8'
    $s = Spin-Key 'findHistory' 'Down' '7'
    Text 'findHistory' '0'
    $s = Wait-State {param($s) $s.fields.findHistory -ceq '0' -and !$s.fields.historyDown_enabled -and $s.fields.historyUp_enabled}
    $s = Spin-Key 'findHistory' 'Down' '0'
    Text 'findHistory' '2147483647'
    $s = Wait-State {param($s) $s.fields.findHistory -ceq '2147483647' -and !$s.fields.historyUp_enabled -and $s.fields.historyDown_enabled}
    $s = Spin-Key 'findHistory' 'Up' '2147483647'
    Click 'historyDown'; $s = Wait-State {param($s) $s.fields.findHistory -ceq '2147483646'}
    Text 'findHistory' 'bad'
    $s = Wait-State {param($s) $s.fields.findHistory -ceq 'bad' -and !$s.fields.historyUp_enabled -and !$s.fields.historyDown_enabled -and !$s.fields.accept_enabled}
    if (!$s.fields.choose_enabled) { throw 'Invalid MRU spinner text must not disable the independent valid font picker seed.' }
    Same-Options $s @($true,$true,$true,$false,$true,$true) '' 10 16
    Same-Document $s $events
    Text 'findHistory' '16'
    $s = Wait-State {param($s) $s.fields.historyUp_enabled -and $s.fields.historyDown_enabled -and $s.fields.accept_enabled}
    $s = Select-Page 1
    Click 'fontUp'; $s = Wait-State {param($s) $s.fields.fontSize -ceq '11'}
    Click 'fontDown'; $s = Wait-State {param($s) $s.fields.fontSize -ceq '10'}
    $s = Spin-Key 'fontSize' 'Up' '11'
    $s = Spin-Key 'fontSize' 'Down' '10'
    Text 'fontSize' '1'
    $s = Wait-State {param($s) $s.fields.fontSize -ceq '1' -and !$s.fields.fontDown_enabled -and $s.fields.fontUp_enabled}
    $s = Spin-Key 'fontSize' 'Down' '1'
    Text 'fontSize' '10000'
    $s = Wait-State {param($s) $s.fields.fontSize -ceq '10000' -and !$s.fields.fontUp_enabled -and $s.fields.fontDown_enabled}
    $s = Spin-Key 'fontSize' 'Up' '10000'
    Text 'fontSize' 'bad'
    $s = Wait-State {param($s) $s.fields.fontSize -ceq 'bad' -and !$s.fields.fontUp_enabled -and !$s.fields.fontDown_enabled -and !$s.fields.choose_enabled -and !$s.fields.accept_enabled}
    Same-Options $s @($true,$true,$true,$false,$true,$true) '' 10 16
    Same-Document $s $events
    Text 'fontSize' '10'
    $s = Wait-State {param($s) $s.fields.fontUp_enabled -and $s.fields.fontDown_enabled -and $s.fields.choose_enabled -and !$s.fields.apply_enabled}
    if ((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $spinConfig) { throw 'Staged integer button/key stepping unexpectedly flushed persistent options.' }
    $s = Select-Page 0
    $result.assertions += 'Native MRU/font-size arrow buttons and separate key-down/key-up step once, respect zero/one/int32-max/10000 bounds, disable both arrows for invalid text then re-enable on valid input, preserve all nine stored options and complete pristine ASS/history without Flush'
    Click 'localized'; Click 'contains'; Click 'expand'; Click 'compact'; Text 'findHistory' '5'
    if ($CaptureDialogs) { $s = Capture-Layout (Wait-State { param($s) $s.open }) }
    $s = Select-Page 1
    Text 'fontFace' 'Arial'; Text 'fontSize' '18'; Click 'ignoreWhitespace'; Click 'ignorePunctuation'
    $s = Wait-State { param($s) $s.fields.fontSize -ceq '18' -and !$s.fields.ignoreWhitespace -and !$s.fields.ignorePunctuation -and $s.fields.apply_enabled }
    Same-Options $s @($true,$true,$true,$false,$true,$true) '' 10 16
    Same-Document $s $events
    if ($s.counter -cne '4') { throw 'Unapplied counter options leaked into the owner.' }
    if ($CaptureDialogs) { $s = Capture-Layout $s }
    Click 'apply'
    $s = Wait-State { param($s) $s.applied -eq ($script:fontApplyBaseline + 1) -and $s.open -and !$s.fields.apply_enabled -and $s.counter -ceq '9' }
    Same-Options $s @($false,$false,$false,$true,$false,$false) 'Arial' 18 5
    Same-Document $s $events
    if ($s.editor_font_face -cne 'Arial' -or $s.editor_font_size -ne 24) { throw 'Live edit-box font subscriber did not apply 18 points as 24 GacUI pixels.' }
    Text 'fontSize' '21'; Click 'ignoreWhitespace'
    $s = Wait-State { param($s) $s.fields.fontSize -ceq '21' -and $s.fields.ignoreWhitespace -and $s.fields.apply_enabled }
    Key 'fontSize' 'Esc'
    $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    Same-Options $s @($false,$false,$false,$true,$false,$false) 'Arial' 18 5
    Same-Document $s $events
    $s = Open-Preferences
    if ($s.fields.fontSize -cne '18' -or $s.fields.fontFace -cne 'Arial' -or $s.fields.ignoreWhitespace -or $s.fields.findHistory -cne '5') { throw 'Reopen lost applied values or kept edits cancelled after Apply.' }
    $result.assertions += 'Across General/Interface Apply commits nine options, refreshes live font and Unicode character counter, and Escape discards only subsequent edits'
    $s = Select-Page 1
    Text 'fontSize' '1x'
    $s = Wait-State { param($s) $s.fields.fontSize -ceq '1x' -and !$s.fields.accept_enabled -and !$s.fields.apply_enabled }
    if ($s.fields.choose_enabled) { throw 'Font picker must be disabled when its font-size seed has an invalid suffix.' }
    Same-Options $s @($false,$false,$false,$true,$false,$false) 'Arial' 18 5
    $invalidDraftConfig = Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $s = Select-Preview 'colors' 7 'Colors'
    Click 'drawingEndpointUnderline'
    $s = Wait-State {param($s) $s.layout.selected_page -eq 7 -and $s.fields.fontSize -ceq '1x' -and !$s.fields.accept_enabled -and !$s.fields.apply_enabled}
    Click 'drawingEndpointUnderline'
    $s = Select-Page 1
    if ($s.fields.fontSize -cne '1x' -or (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $invalidDraftConfig) { throw 'A Colors edit lost invalid Interface input or wrote to the option store.' }
    Text 'fontSize' '20'; Click 'ignoreWhitespace'
    $s = Select-Page 0; $null = Wait-State { param($s) $null -ne $s.targets.findHistory }
    Text 'findHistory' '-1'
    $s = Wait-State { param($s) $s.fields.findHistory -ceq '-1' -and !$s.fields.accept_enabled }
    if (!$s.fields.choose_enabled) { throw 'An invalid MRU limit must not disable the font picker with a valid font-size seed.' }
    Same-Options $s @($false,$false,$false,$true,$false,$false) 'Arial' 18 5
    Text 'findHistory' '0'
    $null = Wait-State { param($s) $s.fields.findHistory -ceq '0' -and $s.fields.accept_enabled }
    Click 'accept'
    $s = Wait-State { param($s) !$s.open -and $s.applied -eq ($script:fontApplyBaseline + 2) -and $s.counter -ceq '7' }
    Same-Options $s @($false,$false,$false,$true,$true,$false) 'Arial' 20 0
    Same-Document $s $events
    if ($s.editor_font_size -ne 27) { throw '20-point font did not update to rounded 27-pixel font.' }
    $s = Open-Preferences
    if ($s.fields.fontSize -cne '20' -or $s.fields.findHistory -cne '0' -or !$s.fields.ignoreWhitespace -or $s.fields.apply_enabled) { throw 'OK/reopen did not preserve complete accepted values.' }
    Click 'cancel'; $null = Wait-State { param($s) !$s.open }
    $result.assertions += 'Invalid integer suffix and negative MRU are rejected without option writes; OK commits valid zero MRU and 20-point font, persists across reopen'
    $s = Open-Preferences
    Click 'contains'; Click 'expand'
    $s = Select-Page 1
    Click 'ignoreWhitespace'; Click 'apply'
    $s = Wait-State { param($s) $s.applied -eq ($script:fontApplyBaseline + 3) -and $s.counter -ceq '9' -and !$s.fields.apply_enabled }
    Same-Options $s @($false,$true,$true,$true,$false,$false) 'Arial' 20 0
    Same-Document $s $events
    Click 'cancel'; $null = Wait-State { param($s) !$s.open }
    Click 'body'; Key 'body' 'Ctrl+Home'
    Key 'body' 'Shift+Right'; Key 'body' 'Shift+Right'; Key 'body' 'Shift+Right'
    Text 'start' '0:00:01.37'; Text 'end' '0:00:04.29'
    Text 'actor' 'Pending Actor Ω'; Text 'effect' 'Pending Effect café'; Text 'layer' '-'; Text 'margin' 'oops'
    $draftBaseline = Wait-State { param($s) $s.draft -and $s.owner_fields.start -ceq '0:00:01.37' -and $s.owner_fields.end -ceq '0:00:04.29' -and $s.owner_fields.actor -ceq 'Pending Actor Ω' -and $s.owner_fields.effect -ceq 'Pending Effect café' -and $s.owner_fields.layer -ceq '-' -and $s.owner_fields.margin -ceq 'oops' }
    if (($draftBaseline.body_caret -join ',') -cne '0,0,0,3' -or ($draftBaseline.selection -join ',') -cne '3,0,3' -or $draftBaseline.owner_fields.body -cne '{\i1}A b, 😀—z!') { throw 'Native owner caret/selection did not reach the independently specified draft baseline.' }
    if (($draftBaseline.events -join "`n") -cne ($events -join "`n") -or $draftBaseline.modified -or $draftBaseline.can_undo -or $draftBaseline.can_redo) { throw 'Native draft preparation changed independent source ASS events or pristine history.' }
    $s = Open-Preferences
    Same-Draft $s $draftBaseline $events
    Text 'fontSize' '19'; Click 'ignoreWhitespace'; Click 'apply'
    $s = Wait-State { param($s) $s.applied -eq ($script:fontApplyBaseline + 4) -and $s.counter -ceq '7' -and !$s.fields.apply_enabled }
    Same-Options $s @($false,$true,$true,$true,$true,$false) 'Arial' 19 0
    Same-Draft $s $draftBaseline $events
    Click 'ignoreWhitespace'; Click 'apply'
    $s = Wait-State { param($s) $s.applied -eq ($script:fontApplyBaseline + 5) -and $s.counter -ceq '9' -and !$s.fields.apply_enabled }
    Same-Options $s @($false,$true,$true,$true,$false,$false) 'Arial' 19 0
    Same-Draft $s $draftBaseline $events
    Click 'cancel'; $s = Wait-State { param($s) !$s.open }
    Same-Draft $s $draftBaseline $events
    $s = Open-Preferences
    Same-Draft $s $draftBaseline $events
    $draftSpinConfig = Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    Click 'fontUp'; $s = Wait-State {param($s) $s.fields.fontSize -ceq '20'}
    Click 'fontDown'; $s = Wait-State {param($s) $s.fields.fontSize -ceq '19'}
    Same-Draft $s $draftBaseline $events
    if ((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $draftSpinConfig) { throw 'Font-size staging flushed options while owner drafts were pending.' }
    $result.assertions += 'Native staged valid timing, Unicode actor/effect and invalid layer/margin plus exact UTF-16 body selection survive Preferences open, font/counter Apply twice, Cancel and reopen with complete ASS/history/revision unchanged'
    $s=Select-Preview 'audio' 3 'Audio'
    foreach ($name in @('wheelZoom','snapMarkers','audioFocus','audioWhenVideoStepping','dragTiming','audioPlayBefore','audioPlayAfter','audioPlayBegin','audioPlayEnd','videoPosition')) { Click $name }
    Text 'dragSensitivitySpinner' '15'; Text 'dragDeadZoneSpinner' '50'; Text 'snapDistanceSpinner' '0'
    $s=Select-Preview 'video' 4 'Video'
    Click 'subtitleSync'; Text 'screenshotPath' 'restore/nested'
    Media-Choice 'videoWheelAction' 1; Media-Choice 'videoCtrlScroll' 3; Media-Choice 'videoShiftScroll' 5; Media-Choice 'defaultZoom' 23
    Click 'apply'; $s=Wait-State {param($s) !$s.fields.apply_enabled}
    Same-Media $s @($true,$false,$true,$false,$false,$false) @(15,50,0,1,3,5,23) 'restore/nested'
    Same-Draft $s $draftBaseline $events
    $s=Select-Page 1
    Text 'fontSize' '10001'
    $s = Wait-State { param($s) $s.fields.fontSize -ceq '10001' -and !$s.fields.accept_enabled -and !$s.fields.apply_enabled }
    if ($s.fields.choose_enabled) { throw 'Font picker must be disabled when its font-size seed exceeds 10000.' }
    Same-Options $s @($false,$true,$true,$true,$false,$false) 'Arial' 19 0
    Text 'fontSize' '23'; Text 'fontFace' 'Verdana'; Click 'ignorePunctuation'
    $s = Select-Page 0; $null = Wait-State { param($s) $null -ne $s.targets.findHistory }
    Text 'findHistory' '11'; Click 'localized'; Click 'contains'
    Click 'historyUp'; $s = Wait-State {param($s) $s.fields.findHistory -ceq '12'}
    Click 'historyDown'; $s = Wait-State {param($s) $s.fields.findHistory -ceq '11'}
    Same-Draft $s $draftBaseline $events
    $s = Wait-State { param($s) $s.fields.findHistory -ceq '11' -and $s.fields.fontSize -ceq '23' -and $s.fields.apply_enabled }
    Same-Options $s @($false,$true,$true,$true,$false,$false) 'Arial' 19 0
    $hotkeyLiteral = Read-SharedText (Join-Path $repo 'tests/smoke/fixtures/gacui/preferences-hotkeys.json.in')
    if ((Read-SharedText (Join-Path $outputPath 'profile/user/hotkey.json')) -cne $hotkeyLiteral) { throw 'Initial persisted Hotkeys bytes do not match independent source literal.' }
    $beforeRestoreGeneration = $s.generation
    $beforeRestoreStore=Without-LiveOptions (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -EditorPalette
    Click 'restore'
    $s = Wait-State { param($s) $s.confirm -and $null -ne $s.targets.confirmNo }
    Click 'confirmNo'
    $s = Wait-State { param($s) !$s.confirm -and $s.open -and $s.fields.findHistory -ceq '11' }
    Same-Options $s @($false,$true,$true,$true,$false,$false) 'Arial' 19 0
    if ($s.generation -ne $beforeRestoreGeneration -or $s.fields.fontSize -cne '23' -or !$s.fields.apply_enabled) { throw 'Declining restore unexpectedly changed pending edits or reopened dialog.' }
    Same-Draft $s $draftBaseline $events
    Click 'restore'
    $null = Wait-State { param($s) $s.confirm -and $null -ne $s.targets.confirmYes }
    Click 'confirmYes'
    $script:expectedLeadIn=100
    $script:restoredEditorPalette=$true
    $s = Wait-State { param($s) !$s.confirm -and $s.open -and $s.generation -eq ($beforeRestoreGeneration+1) -and !$s.fields.apply_enabled -and $s.counter -ceq '4' }
    Same-Options $s @($true,$false,$false,$false,$true,$true) '' 10 16
    Same-Draft $s $draftBaseline $events
    if ($s.fields.fontSize -cne '10' -or $s.fields.fontFace -cne '' -or $s.fields.findHistory -cne '16' -or !$s.fields.localized -or $s.fields.contains -or $s.fields.expand -or $s.fields.compact -or !$s.fields.ignoreWhitespace -or !$s.fields.ignorePunctuation -or $s.hotkey -cne 'Alt-O') { throw 'Immediate nine-option Restore did not discard pending edits, close/reopen, refresh fields or restore default Hotkeys.' }
    Hotkeys-DefaultOracle $s
    Media-Defaults $s
    $immediate = Disk-Defaults
    if ((Without-LiveOptions $immediate -EditorPalette) -cne $beforeRestoreStore) { throw 'Restore changed persisted options outside the capability-gated editable approved editable keys.' }
    [IO.File]::WriteAllText((Join-Path $outputPath 'restore-immediate-config.json'), $immediate)
    Click 'cancel'
    $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    Same-Options $s @($true,$false,$false,$false,$true,$true) '' 10 16
    Same-Draft $s $draftBaseline $events
    $s = Open-Preferences
    Same-Draft $s $draftBaseline $events
    if ($s.fields.fontSize -cne '10' -or $s.fields.findHistory -cne '16' -or $s.fields.apply_enabled) { throw 'Cancel/reopen undid immediately restored defaults.' }
    Click 'cancel'; $s = Wait-State { param($s) !$s.open }
    Same-Options $s @($true,$false,$false,$false,$true,$true) '' 10 16
    Same-Draft $s $draftBaseline $events
    $result.assertions += 'Native Yes/No restore while nine-key edits are pending: No preserves draft; Yes immediately resets only capability-gated editable defaults including all 15 independent editor palette literals, Flushes, discards pending edits, closes/reopens; later Cancel does not undo defaults; unported sentinels unchanged and complete active/persisted default Hotkeys restored'
    $null = Disk-Defaults
    Same-Draft $s $draftBaseline $events
    Click 'discardDraft'
    $s = Wait-State { param($s) !$s.draft -and $s.owner_fields.start -ceq '0:00:01.00' -and $s.owner_fields.end -ceq '0:00:04.00' -and $s.owner_fields.actor -ceq 'Actor' -and $s.owner_fields.layer -ceq '0' -and $s.owner_fields.margin -ceq '0' }
    Same-Document $s $events
    $result.assertions += 'Restore is verified on disk before finish/runtime Shutdown: all capability-gated editable defaults and sentinel match literals; pending owner fields/caret survive No/Yes/reopen and are discarded only by the explicit native cleanup shortcut'
    Click 'finish'
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0) { throw 'Fixture exited unsuccessfully.' }
    $fixtureResult = Read-SharedText (Join-Path $outputPath 'fixture-result.txt')
    if (!$fixtureResult.StartsWith('STATUS passed', [StringComparison]::Ordinal)) { throw $fixtureResult }
    $config = (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json
    Assert-EditorPaletteDefaults -Config $config
    if ($config.App.Auto.'Load Linked Files' -ne 2 -or $config.Video.'Open Audio' -ne $true -or $config.Subtitle.'Time Edit'.'Insert Mode' -ne $true -or $config.Subtitle.Font.'Prefer Localized Family Names' -ne $true -or $config.Subtitle.Font.'Use Contains Matching' -ne $false -or
        $config.Subtitle.Font.'Auto Expand List On Input' -ne $false -or $config.Subtitle.Font.'Compact Vertical Font List' -ne $false -or
        $config.Subtitle.'Edit Box'.'Font Face' -cne '' -or $config.Subtitle.'Edit Box'.'Font Size' -ne 10 -or
        $config.Subtitle.'Character Counter'.'Ignore Whitespace' -ne $true -or $config.Subtitle.'Character Counter'.'Ignore Punctuation' -ne $true -or
        $config.Subtitle.Grid.'Font Face' -cne 'Tahoma' -or $config.Subtitle.Grid.'Font Size' -ne 8 -or $config.Subtitle.Grid.'Hide Overrides Char' -cne '☀' -or $config.Subtitle.Grid.'Focus Allow' -ne $true -or $config.Subtitle.Grid.'Highlight Subtitles in Frame' -ne $true -or $config.Limits.'Find Replace' -ne 16 -or $config.Limits.MRU -ne 16 -or $config.Limits.'Undo Levels' -ne 50 -or $config.App.'Save UI State' -ne $true -or $config.Audio.Lead.IN -ne 100) { throw 'Persisted config does not match independent nine-default literal oracle plus sentinel.' }
    Hotkeys-DefaultOracle $s
    $finalEvents = @(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object { $_ -match '^(Dialogue|Comment):' })
    if (($finalEvents -join "`n") -cne ($events -join "`n")) { throw 'Final complete ASS events differ from source literals.' }
    $result.status = 'passed'; $result.normal_exit = $true
} catch { $result.error = $_.Exception.ToString(); $result.script_stack = $_.ScriptStackTrace; throw }
finally {
    try {
        if($script:isolatedUiaClient) {$result.uia_client=Stop-IsolatedDesktopUia -Abort:($result.status -cne 'passed')}
    } catch {
        $result.status='failed';$result.error=$_.Exception.ToString()
        throw
    } finally {
        $result.elapsed_ms = $watch.Elapsed.TotalMilliseconds
        $result | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $outputPath 'result.json') -Encoding utf8NoBOM
        if ($AudioParameters -and $result.status -ceq 'passed' -and ($result.case_count -ne $result.expected_case_count -or $result.assertions.Count -ne $result.expected_case_count -or @($result.case_ids | Sort-Object -Unique).Count -ne $result.expected_case_count)) { throw 'AudioParameters report omitted, duplicated or malformed planned cases.' }
        $parsedResult = [IO.File]::ReadAllText((Join-Path $outputPath 'result.json')) | ConvertFrom-Json
        if ($parsedResult.status -ceq 'passed' -and (!$parsedResult.normal_exit -or $parsedResult.assertions.Count -eq 0)) { throw 'Passed report requires normal fixture exit and concrete assertions.' }
        Stop-DiscordPeer
        $client.Dispose()
        if ($session) { $session.Dispose() }
    }
}
