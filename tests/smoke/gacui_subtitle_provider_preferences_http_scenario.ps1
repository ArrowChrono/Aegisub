if ($SubtitleProvider) {
    [IO.File]::WriteAllText((Join-Path $outputPath 'video-renderer-mode.txt'), 'actual subtitle provider and native frame pixels')
    [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'), 'native final composition capture')
    Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/subtitle-provider.ass.in' -Destination (Join-Path $outputPath 'input.ass')
    $config = [IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    $config.Subtitle.Provider = $(if ($SubtitleProviderFallback) { 'CSRI/vsfilter_textsub' } else { 'libass' })
    if (!$config.ContainsKey('Video')) { $config.Video = @{} }
    $config.Video['Open Audio'] = $false
    $config.Video.Renderer = @{ Backend = 'opengl' }
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}
function SubtitleProvider-Case([string] $Id, $State) {
    if ($Id -cnotmatch '^SubtitleProvider[A-Za-z0-9]+$' -or $Id -cin $script:subtitleProviderCases) { throw 'Subtitle provider case IDs must be unique and report safe.' }
    $script:subtitleProviderCases += $Id
    Preferences-Evidence $Id $State
}
function SubtitleProvider-Store {
    return [IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
}
function SubtitleProvider-OwnerReady {
    return Wait-State { param($s)
        !$s.open -and !$s.confirm -and !$s.file_open -and !$s.video.jump_open -and !$s.video.dummy_open -and
        $s.owner_enabled -and $s.geometry_ready -and $s.preferences_entry.toolbar_enabled -and $s.preferences_entry.toolbar_visually_enabled
    }
}
function SubtitleProvider-Ready([string] $Provider, [int] $Frame = 45) {
    return Wait-State { param($s)
        $s.video.loaded -and !$s.video.opening -and $s.video.requested -eq $Frame -and $s.video.frame -eq $Frame -and
        $s.video.drawn -and !$s.video.pending -and $s.video.subtitles_ready -and !$s.video.subtitles_pending -and
        $s.video.subtitles_provider -ceq $Provider -and $s.video.subtitles_error -ceq '' -and
        !$s.video_renderer.failed -and $s.video_renderer.frame -eq $Frame -and
        $s.video_renderer.drawn_revision -eq $s.video_renderer.upload_revision
    }
}
function SubtitleProvider-Page {
    $null = AdvancedMedia-Page 'advancedVideo'
    return Ensure-Target 'subtitleProvider'
}
function SubtitleProvider-Select([string] $Provider) {
    $s = SubtitleProvider-Page
    $index = [Array]::IndexOf([string[]]$s.fields.subtitle_provider.items, $Provider)
    if ($index -lt 0 -or !$s.fields.subtitle_provider.enabled) { throw "Requested real subtitle provider is unavailable: $Provider" }
    Media-Choice 'subtitleProvider' $index
    return Wait-State { param($s) $s.fields.subtitle_provider.index -eq $index -and $s.fields.subtitle_provider.text -ceq $Provider }
}
function SubtitleProvider-Seek([int] $Frame, [string] $Provider) {
    $null = SubtitleProvider-OwnerReady
    FastJump-Menu 'videoJump'
    $null = Wait-State { param($s) $s.video.jump_open }
    Text 'jumpFrame' ([string]$Frame); Click 'jumpAccept'
    $null = SubtitleProvider-OwnerReady
    return SubtitleProvider-Ready $Provider $Frame
}
function SubtitleProvider-Load([string] $Provider) {
    Click 'load'; $null = Wait-State { param($s) $s.file_open -and !$s.file_loading }
    Text 'fileName' (Join-Path $outputPath 'input.ass'); Click 'fileAccept'
    $s = Wait-State { param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 5 }
    $null = SubtitleProvider-OwnerReady
    Same-Document $s $script:subtitleProviderEvents
    $null = FastJump-Dummy '29.97'
    $null = SubtitleProvider-Seek 45 $Provider
    $null = Open-Preferences; Click 'accept'
    $null = SubtitleProvider-OwnerReady
    return SubtitleProvider-Ready $Provider
}
function SubtitleProvider-Unchanged($State, $Baseline) {
    Same-Draft $State $Baseline $script:subtitleProviderEvents
    if ($State.fixture_pid -ne $Baseline.fixture_pid -or $State.video.source_generation -ne $Baseline.video.source_generation -or
        $State.video.provider -cne $Baseline.video.provider -or $State.video.frame -ne $Baseline.video.frame -or
        $State.video.requested -ne $Baseline.video.requested -or $State.video.width -ne 317 -or $State.video.height -ne 239 -or
        $State.video_renderer.actual -cne $Baseline.video_renderer.actual) { throw 'Subtitle provider transaction changed video/source/renderer identity or the selected frame.' }
}
function SubtitleProvider-Configured($State, [string] $Provider) {
    $persisted = SubtitleProvider-Store | ConvertFrom-Json
    if ($State.video_renderer.subtitle_provider -cne $Provider -or $persisted.Subtitle.Provider -cne $Provider) { throw 'Saved subtitle provider differs between live configuration and disk.' }
}
function SubtitleProvider-Pixels([string] $Id, [string] $Provider, [int] $Frame = 45, [switch] $Empty) {
    $null = SubtitleProvider-OwnerReady
    $null = SubtitleProvider-Ready $Provider $Frame
    $s = CommandsBar-Capture $Id 'videoDisplay'
    if ($s.video.width -ne 317 -or $s.video.height -ne 239 -or $s.video.subtitles_provider -cne $Provider -or
        !$s.video.drawn -or $s.video.frame -ne $Frame -or $s.video_renderer.drawn_revision -ne $s.video_renderer.upload_revision) { throw 'Captured native presentation does not belong to the required provider and frame.' }
    $rawName = 'video-raw-' + $s.captureDone + '.rgba'; $subtitlesName = 'video-subtitles-' + $s.captureDone + '.rgba'
    $raw = [IO.File]::ReadAllBytes((Join-Path $outputPath $rawName)); $subtitles = [IO.File]::ReadAllBytes((Join-Path $outputPath $subtitlesName))
    if ($raw.Length -ne 317 * 239 * 4 -or $subtitles.Length -ne $raw.Length) { throw 'Provider captures have incorrect natural-source geometry.' }
    $changed = 0; $redDrawing = 0
    for ($i = 0; $i -lt $raw.Length; $i += 4) {
        if ($raw[$i+3] -ne 255 -or $subtitles[$i+3] -ne 255) { throw 'Subtitle provider composition must remain opaque.' }
        if ($raw[$i] -ne $subtitles[$i] -or $raw[$i+1] -ne $subtitles[$i+1] -or $raw[$i+2] -ne $subtitles[$i+2]) { $changed++ }
        $x = ($i / 4) % 317; $y = [Math]::Floor($i / 4 / 317)
        if ($x -ge 20 -and $x -lt 64 -and $y -ge 15 -and $y -lt 33 -and $subtitles[$i] -gt 200 -and $subtitles[$i+1] -lt 50 -and $subtitles[$i+2] -lt 50) { $redDrawing++ }
    }
    if ($Empty) {
        if ($changed -ne 0 -or $redDrawing -ne 0) { throw 'A timestamp before every dialogue still renders stale subtitles or a comment.' }
    } elseif ($changed -lt 1000 -or $changed -gt 317 * 239 / 3 -or $redDrawing -lt 600) { throw 'Rendered output lacks the representative timed text and independently positioned red ASS drawing.' }
    $capture = $result.screenshots[-1]
    $capture.raw = $rawName; $capture.subtitles = $subtitlesName; $capture.provider = $Provider
    $capture.frame = $Frame; $capture.subtitle_pixels = $changed; $capture.red_drawing_pixels = $redDrawing
    SubtitleProvider-Case $Id $s
    return $s
}
function SubtitleProvider-Apply([string] $Provider, $Baseline, [switch] $OK) {
    $before = SubtitleProvider-Store
    $null = SubtitleProvider-Select $Provider
    Click $(if ($OK) { 'accept' } else { 'apply' })
    $s = SubtitleProvider-Ready $Provider
    SubtitleProvider-Unchanged $s $Baseline
    SubtitleProvider-Configured $s $Provider
    $diff = @(Preferences-ConfigDiff $before (SubtitleProvider-Store))
    if ($diff.Count -ne 1 -or $diff[0].path -cne '/Subtitle/Provider' -or $diff[0].after_value -cne $Provider -or
        $s.video.subtitle_renderer_revision -le $Baseline.video.subtitle_renderer_revision -or
        $s.video.frame_revision -le $Baseline.video.frame_revision -or $s.video_renderer.upload_revision -le $Baseline.video_renderer.upload_revision) { throw 'Apply must persist only Subtitle/Provider, replace its renderer and present the current frame with a new accepted upload.' }
    if (!$OK) { Click 'cancel' }
    $s = SubtitleProvider-OwnerReady
    return $s
}
function SubtitleProvider-Finish {
    $s = SubtitleProvider-OwnerReady
    if ($s.draft) { Click 'discardDraft'; $null = Wait-State { param($s) !$s.draft } }
    CommandsBar-Finish
    $events = @([IO.File]::ReadAllLines((Join-Path $outputPath 'final.ass')) | Where-Object { $_ -match '^(Dialogue|Comment):' })
    if (($events -join "`n") -cne ($script:subtitleProviderEvents -join "`n")) { throw 'Provider workflow changed the complete representative ASS events.' }
}
function SubtitleProvider-Restart {
    $oldPid = $session.Process.Id
    SubtitleProvider-Finish
    Hotkeys-ArchiveProcess 'subtitle-provider-saved-csri'
    $archive = 'hotkeys-process-subtitle-provider-saved-csri'
    $root = [IO.Path]::GetFullPath($outputPath).TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar
    foreach ($file in @(Get-ChildItem -LiteralPath $outputPath -File | Where-Object Name -Match '^video-(raw|subtitles)-\d+\.rgba$')) {
        $destination = [IO.Path]::GetFullPath((Join-Path (Join-Path $outputPath $archive) $file.Name))
        if (!$destination.StartsWith($root, [StringComparison]::OrdinalIgnoreCase) -or !$file.FullName.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) { throw 'Provider capture archive must stay inside this run.' }
        Move-Item -LiteralPath $file.FullName -Destination $destination
    }
    foreach ($capture in $result.screenshots) { foreach ($name in @('image', 'raw', 'subtitles')) { $capture[$name] = $archive + '/' + $capture[$name] } }
    $session.Dispose(); $script:session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $null = Wait-State { param($s) $s.commands_ready }
    $s = SubtitleProvider-OwnerReady
    if ($s.fixture_pid -eq $oldPid) { throw 'Persisted provider restart did not create a new process.' }
    $result.processes += [ordered]@{ previous_pid = $oldPid; next_pid = $s.fixture_pid; archive = $archive; normal_exit = $true }
}
function Run-SubtitleProvider {
    $script:subtitleProviderCases = @(); $result.screenshots = @(); $result.processes = @()
    $script:subtitleProviderEvents = @([IO.File]::ReadAllLines('tests/smoke/fixtures/gacui/subtitle-provider.ass.in') | Where-Object { $_ -match '^(Dialogue|Comment):' })
    if ($SubtitleProviderFallback) { Run-SubtitleProviderFallback; return }
    $null = SubtitleProvider-Load 'libass'
    $s = SubtitleProvider-Page
    $csri = @($s.fields.subtitle_provider.items | Where-Object { $_ -cmatch '^CSRI/.+' })
    if (!$s.fields.subtitle_provider.enabled -or $s.fields.subtitle_provider.text -cne 'libass' -or
        @($s.fields.subtitle_provider.items | Where-Object { $_ -ceq 'libass' }).Count -ne 1 -or $csri.Count -lt 1) { throw 'Acceptance requires enabled libass and at least one actual CSRI runtime choice; unavailable CSRI is not a passing skip.' }
    $script:subtitleProviderCsri = [string]$csri[0]; $result.csri_provider = $script:subtitleProviderCsri
    Click 'cancel'; $null = SubtitleProvider-OwnerReady
    $s = SubtitleProvider-Pixels 'SubtitleProviderChoicesAndLibassPixels' 'libass'
    $firstRaw = [IO.File]::ReadAllBytes((Join-Path $outputPath $result.screenshots[-1].raw))
    $firstSubtitles = [IO.File]::ReadAllBytes((Join-Path $outputPath $result.screenshots[-1].subtitles))
    $draft = VideoRenderer-Stage
    $before = SubtitleProvider-Store
    $null = SubtitleProvider-Select $script:subtitleProviderCsri
    $s = Wait-State { param($s) $s.fields.apply_enabled }
    SubtitleProvider-Unchanged $s $draft; SubtitleProvider-Configured $s 'libass'
    if ((SubtitleProvider-Store) -cne $before -or $s.video.subtitles_provider -cne 'libass' -or $s.video.subtitle_renderer_revision -ne $draft.video.subtitle_renderer_revision) { throw 'Pending provider selection must not touch disk or active rendering.' }
    Click 'cancel'; $s = SubtitleProvider-OwnerReady
    SubtitleProvider-Unchanged $s $draft
    if ((SubtitleProvider-Store) -cne $before -or $s.video.subtitles_provider -cne 'libass' -or $s.video.subtitle_renderer_revision -ne $draft.video.subtitle_renderer_revision) { throw 'Cancel replaced the active provider or persisted its discarded draft.' }
    SubtitleProvider-Case 'SubtitleProviderPendingCancelPreservesOwnerAndDisk' $s
    $null = SubtitleProvider-Apply $script:subtitleProviderCsri $draft
    $s = SubtitleProvider-Pixels 'SubtitleProviderApplyCsriReplacesRendererAndDrawsPixels' $script:subtitleProviderCsri
    if ([Convert]::ToBase64String($firstRaw) -cne [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath $result.screenshots[-1].raw)))) { throw 'Provider replacement altered raw video pixels.' }
    $null = SubtitleProvider-Seek 0 $script:subtitleProviderCsri
    $null = SubtitleProvider-Pixels 'SubtitleProviderCsriSeekClearsExpiredGlyphs' $script:subtitleProviderCsri 0 -Empty
    $current = SubtitleProvider-Seek 45 $script:subtitleProviderCsri
    $null = SubtitleProvider-Apply 'libass' $current
    $current = SubtitleProvider-Pixels 'SubtitleProviderReturnLibassDrawsSamePixels' 'libass'
    if ([Convert]::ToBase64String($firstSubtitles) -cne [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath $result.screenshots[-1].subtitles)))) { throw 'The same-frame libass round trip did not restore identical subtitle pixels.' }
    $null = SubtitleProvider-Apply $script:subtitleProviderCsri $current -OK
    SubtitleProvider-Restart
    $null = SubtitleProvider-Load $script:subtitleProviderCsri
    $s = SubtitleProvider-Page
    if ($s.fields.subtitle_provider.text -cne $script:subtitleProviderCsri -or $s.fields.apply_enabled) { throw 'Fresh process did not load the saved provider as a clean Preferences baseline.' }
    Click 'cancel'; $null = SubtitleProvider-OwnerReady
    $null = SubtitleProvider-Pixels 'SubtitleProviderSavedCsriRestartsAndDrawsPixels' $script:subtitleProviderCsri
    $s = SubtitleProvider-Select 'libass'; $before = SubtitleProvider-Store; $rendererRevision = $s.video.subtitle_renderer_revision
    Click 'restore'; $null = Wait-State { param($s) $s.confirm }; Click 'confirmNo'
    $s = Wait-State { param($s) $s.open -and $s.layout_ready -and !$s.owner_enabled -and !$s.confirm -and $s.fields.subtitle_provider.text -ceq 'libass' -and $s.fields.apply_enabled }
    if ((SubtitleProvider-Store) -cne $before -or $s.video.subtitles_provider -cne $script:subtitleProviderCsri -or $s.video.subtitle_renderer_revision -ne $rendererRevision) { throw 'Declining Restore changed the applied provider or discarded its pending choice.' }
    SubtitleProvider-Case 'SubtitleProviderRestoreNoPreservesPendingChoice' $s
    $defaults = [IO.File]::ReadAllText('src/libresrc/default_config.json') | ConvertFrom-Json -AsHashtable
    $defaultProvider = [string]$defaults.Subtitle.Provider
    if ($defaultPlatform.ContainsKey('Subtitle') -and $defaultPlatform.Subtitle.ContainsKey('Provider')) { $defaultProvider = [string]$defaultPlatform.Subtitle.Provider }
    $result.default_provider = $defaultProvider
    $availableProviders = @($s.fields.subtitle_provider.items)
    $beforeRestoreRenderer = $s.video.subtitle_renderer_revision
    $beforeRestoreUpload = $s.video_renderer.upload_revision
    Click 'restore'; $null = Wait-State { param($s) $s.confirm }; Click 'confirmYes'
    $s = Wait-State { param($s)
        $s.open -and $s.layout_ready -and !$s.owner_enabled -and !$s.confirm -and !$s.fields.apply_enabled -and $s.fields.subtitle_provider.text -ceq $defaultProvider -and
        $s.video.subtitle_renderer_revision -gt $beforeRestoreRenderer -and $s.video.subtitles_ready -and !$s.video.subtitles_pending -and
        $s.video.subtitles_error -ceq '' -and $s.video.subtitles_provider -cin $availableProviders -and
        $s.video.frame -eq 45 -and $s.video.requested -eq 45 -and $s.video.drawn -and !$s.video.pending -and
        !$s.video_renderer.failed -and $s.video_renderer.frame -eq 45 -and $s.video_renderer.upload_revision -gt $beforeRestoreUpload -and
        $s.video_renderer.drawn_revision -eq $s.video_renderer.upload_revision
    }
    SubtitleProvider-Configured $s $defaultProvider
    $result.default_provider_actual = [string]$s.video.subtitles_provider
    Click 'cancel'; $null = SubtitleProvider-OwnerReady
    $null = SubtitleProvider-Pixels 'SubtitleProviderRestoreYesLoadsDefaultAndDrawsPixels' $result.default_provider_actual
    SubtitleProvider-Finish
    $result.case_ids = @($script:subtitleProviderCases); $result.case_count = $script:subtitleProviderCases.Count; $result.expected_case_count = 8
    $result.status = 'passed'; $result.normal_exit = $true
}
function Run-SubtitleProviderFallback {
    $unknown = 'CSRI/vsfilter_textsub'; $result.unavailable_provider = $unknown
    $null = SubtitleProvider-Load 'libass'
    $s = SubtitleProvider-Page
    $result.observed_csri_count = @($s.fields.subtitle_provider.items | Where-Object { $_ -cmatch '^CSRI/.+' }).Count
    if ($result.observed_csri_count -ne 0 -or !$s.fields.subtitle_provider.enabled -or
        ($s.fields.subtitle_provider.items -join ',') -cne 'libass' -or $s.fields.subtitle_provider.index -ne -1 -or
        $s.fields.subtitle_provider.text -cne $unknown -or $s.fields.apply_enabled) { throw 'Fallback requires an absent CSRI runtime, an available libass choice and the unavailable saved name displayed unselected without silently rewriting it.' }
    SubtitleProvider-Configured $s $unknown
    Click 'cancel'; $null = SubtitleProvider-OwnerReady
    $baseline = SubtitleProvider-Pixels 'SubtitleProviderFallbackRetainsUnknownChoiceAndDrawsLibass' 'libass'
    $before = SubtitleProvider-Store
    $null = Open-Preferences; $null = Select-Page 0; Text 'findHistory' '23'; Click 'apply'
    $s = Wait-State { param($s) !$s.fields.apply_enabled -and $s.options.find_history -eq 23 }
    $diff = @(Preferences-ConfigDiff $before (SubtitleProvider-Store))
    if ($diff.Count -ne 1 -or $diff[0].path -cne '/Limits/Find Replace' -or $diff[0].after_value -ne 23 -or
        $s.video.subtitles_provider -cne 'libass' -or $s.video.subtitle_renderer_revision -ne $baseline.video.subtitle_renderer_revision -or
        $s.video.source_generation -ne $baseline.video.source_generation -or $s.video.frame -ne 45) { throw 'Unrelated Apply rewrote the unavailable provider, replaced its working fallback or changed the video identity.' }
    SubtitleProvider-Configured $s $unknown; Same-Document $s $script:subtitleProviderEvents
    $s = SubtitleProvider-Page
    if ($s.fields.subtitle_provider.text -cne $unknown -or $s.fields.subtitle_provider.index -ne -1 -or $s.fields.apply_enabled) { throw 'Unrelated Apply silently mapped the unavailable preference to its fallback choice.' }
    SubtitleProvider-Case 'SubtitleProviderFallbackUnrelatedApplyPreservesUnknownChoice' $s
    $before = SubtitleProvider-Store
    $null = SubtitleProvider-Select 'libass'; Click 'accept'
    $null = SubtitleProvider-OwnerReady
    $s = SubtitleProvider-Ready 'libass'
    $diff = @(Preferences-ConfigDiff $before (SubtitleProvider-Store))
    if ($diff.Count -ne 1 -or $diff[0].path -cne '/Subtitle/Provider' -or $diff[0].before_value -cne $unknown -or $diff[0].after_value -cne 'libass' -or
        $s.video.source_generation -ne $baseline.video.source_generation -or $s.video.frame -ne 45) { throw 'Explicit fallback repair must change only the saved provider without replacing the video source or frame.' }
    SubtitleProvider-Configured $s 'libass'; Same-Document $s $script:subtitleProviderEvents
    $null = SubtitleProvider-Pixels 'SubtitleProviderFallbackExplicitLibassRepairsSavedChoiceAndDraws' 'libass'
    SubtitleProvider-Finish
    $result.case_ids = @($script:subtitleProviderCases); $result.case_count = $script:subtitleProviderCases.Count; $result.expected_case_count = 3
    $result.status = 'passed'; $result.normal_exit = $true
}
