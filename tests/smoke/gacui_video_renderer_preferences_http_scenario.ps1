if ($VideoRenderer) {
    [IO.File]::WriteAllText((Join-Path $outputPath 'video-renderer-mode.txt'), 'configured renderer restart and real pixel observations')
    [IO.File]::WriteAllText((Join-Path $outputPath 'commands-bar-mode.txt'), 'native final composition capture')
    $config = Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    if (!$config.ContainsKey('Video')) { $config['Video'] = @{} }
    $config['Video']['Renderer'] = @{ Backend = 'future-renderer' }
    $config.Video['Open Audio'] = $false
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $source = Get-Content 'tests/smoke/fixtures/gacui/preferences.ass.in' -Raw
    $source.Replace('PlayResX: 1280', 'PlayResX: 317').Replace('PlayResY: 720', 'PlayResY: 239').Replace('LayoutResX: 1280', 'LayoutResX: 317').Replace('LayoutResY: 720', 'LayoutResY: 239') | Set-Content (Join-Path $outputPath 'input.ass') -Encoding utf8NoBOM
}
function VideoRenderer-Case([string] $Id, $State) {
    if ($Id -cnotmatch '^VideoRenderer[A-Za-z0-9]+$' -or $Id -cin $script:videoRendererCases) { throw 'Renderer case IDs must be unique and report safe.' }
    $script:videoRendererCases += $Id
    Preferences-Evidence $Id $State
}
function VideoRenderer-Configured($State, [string] $Expected) {
    $config = Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json
    if ($State.video_renderer.configured -cne $Expected -or $config.Video.Renderer.Backend -cne $Expected) { throw 'Active and immediately persisted renderer identifiers differ from the independent oracle.' }
}
function VideoRenderer-Page {
    $null = AdvancedMedia-Page 'advancedVideo'
    $s = Ensure-Target 'videoRenderer'
    if (!$s.fields.video_renderer.enabled -or !$s.fields.video_renderer.subtitle_enabled -or ($s.fields.video_renderer.items -join ',') -cne 'OpenGL,libplacebo') { throw 'Renderer workflow requires both actual choices and the available subtitle provider selector.' }
    $session.SelectPreferences()
    $script:uiaPreferences = $session.Windows()[0]
    $script:uiaDesktop = $session.OwnedFixtureDesktopName
    return $s
}
function VideoRenderer-Select([int] $Index) {
    $null = Ensure-Target 'videoRenderer'
    Media-Choice 'videoRenderer' $Index
    return Wait-State { param($s) $s.fields.video_renderer.index -eq $Index }
}
function VideoRenderer-Load([switch] $Video, [switch] $ExistingDocument) {
    if (!$ExistingDocument) {
        Click 'load'; $null = Wait-State { param($s) $s.file_open -and !$s.file_loading }
        Text 'fileName' (Join-Path $outputPath 'input.ass'); Click 'fileAccept'
    }
    $s = Wait-State { param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 3 }
    Same-Document $s $script:videoRendererEvents
    if ($Video) {
        $null = FastJump-Dummy '29.97'
        FastJump-Menu 'videoJump'; $null = Wait-State { param($s) $s.video.jump_open }
        Text 'jumpFrame' '45'; Click 'jumpAccept'
        $s = Wait-State { param($s) !$s.video.jump_open -and $s.video.frame -eq 45 -and $s.video.drawn -and !$s.video.pending -and $s.video.subtitles_ready -and !$s.video.subtitles_pending }
    }
    $null = Open-Preferences; Click 'accept'
    return Wait-State { param($s) !$s.open }
}
function VideoRenderer-Stage {
    Click 'body'; Key 'body' 'Ctrl+Home'; Key 'body' @('Shift+Right', 'Shift+Right', 'Shift+Right')
    Text 'start' '0:00:01.37'; Text 'end' '0:00:04.29'; Text 'actor' 'Pending renderer actor Ω😀'; Text 'effect' 'Pending renderer effect café'; Text 'layer' '-'; Text 'margin' 'oops'
    $s = Wait-State { param($s) $s.draft -and $s.owner_fields.start -ceq '0:00:01.37' -and $s.owner_fields.end -ceq '0:00:04.29' -and $s.owner_fields.actor -ceq 'Pending renderer actor Ω😀' -and $s.owner_fields.effect -ceq 'Pending renderer effect café' -and $s.owner_fields.layer -ceq '-' -and $s.owner_fields.margin -ceq 'oops' }
    if (($s.body_caret -join ',') -cne '0,0,0,3' -or ($s.selection -join ',') -cne '3,0,3') { throw 'Renderer workflow did not stage its exact native UTF-16 selection.' }
    return $s
}
function VideoRenderer-Unchanged($State, $Baseline, [string] $Actual) {
    Same-Draft $State $Baseline $script:videoRendererEvents
    Assert-UiaOwner $State $Baseline
    $persisted = Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json
    if ($State.video_renderer.subtitle_provider -cne $Baseline.video_renderer.subtitle_provider -or $persisted.Subtitle.Provider -cne $Baseline.video_renderer.subtitle_provider) { throw 'Renderer preferences changed the unrelated saved subtitle-provider preference.' }
    if ($State.video_renderer.actual -cne $Actual -or $State.video_renderer.failed -or $State.video.frame -ne $Baseline.video.frame -or $State.video.source_generation -ne $Baseline.video.source_generation -or $State.video.frame_revision -ne $Baseline.video.frame_revision -or $State.video_renderer.upload_revision -ne $Baseline.video_renderer.upload_revision) { throw 'Preferences changed the constructed renderer, uploaded frame or source while preserving only the saved next-start choice.' }
}
function VideoRenderer-Finish {
    $s = Wait-State { param($s) !$s.open }
    if ($s.draft) { Click 'discardDraft'; $null = Wait-State { param($s) !$s.draft } }
    CommandsBar-Finish
    $events = @(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object { $_ -match '^(Dialogue|Comment):' })
    if (($events -join "`n") -cne ($script:videoRendererEvents -join "`n")) { throw 'Renderer preferences changed complete representative ASS events.' }
}
function VideoRenderer-Restart([string] $Phase) {
    $oldPid = $session.Process.Id
    VideoRenderer-Finish
    Hotkeys-ArchiveProcess ('video-renderer-' + $Phase)
    $archive = 'hotkeys-process-video-renderer-' + $Phase
    foreach ($file in @(Get-ChildItem -LiteralPath $outputPath -File | Where-Object Name -Match '^video-(raw|subtitles)-\d+\.rgba$')) {
        $destination = [IO.Path]::GetFullPath((Join-Path (Join-Path $outputPath $archive) $file.Name))
        $root = [IO.Path]::GetFullPath($outputPath).TrimEnd([IO.Path]::DirectorySeparatorChar) + [IO.Path]::DirectorySeparatorChar
        if (!$destination.StartsWith($root, [StringComparison]::OrdinalIgnoreCase) -or !$file.FullName.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) { throw 'Renderer pixel archive must remain inside this run.' }
        Move-Item -LiteralPath $file.FullName -Destination $destination
    }
    foreach ($capture in $result.screenshots) {
        if ([IO.Path]::GetFileName([string]$capture.image) -ceq [string]$capture.image) {
            foreach ($name in @('image', 'raw', 'subtitles')) { $capture[$name] = $archive + '/' + $capture[$name] }
        }
    }
    $session.Dispose(); $script:session = [ResizeProbeDesktop]::new($executablePath, [string[]]@(), $outputPath)
    $s = Wait-State { param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready }
    if ($s.fixture_pid -eq $oldPid) { throw 'Renderer restart did not create a new process.' }
    $result.processes += [ordered]@{ previous_pid = $oldPid; next_pid = $s.fixture_pid; archive = $archive; normal_exit = $true }
    return $s
}
function VideoRenderer-Pixels([string] $Id, [string] $Actual) {
    $s = Wait-State { param($s) !$s.open -and $s.video.drawn -and !$s.video.pending -and $s.video.subtitles_ready -and !$s.video.subtitles_pending -and $s.video_renderer.actual -ceq $Actual -and !$s.video_renderer.failed -and $s.video_renderer.frame -eq 45 -and $s.video_renderer.drawn_revision -eq $s.video_renderer.upload_revision }
    if ($s.video.width -ne 317 -or $s.video.height -ne 239) { throw 'Renderer evidence requires the independent NPOT source dimensions.' }
    $s = CommandsBar-Capture $Id 'videoDisplay'
    $rawName = 'video-raw-' + $s.captureDone + '.rgba'; $subtitlesName = 'video-subtitles-' + $s.captureDone + '.rgba'
    $raw = [IO.File]::ReadAllBytes((Join-Path $outputPath $rawName)); $subtitles = [IO.File]::ReadAllBytes((Join-Path $outputPath $subtitlesName))
    if ($raw.Length -ne 317 * 239 * 4 -or $subtitles.Length -ne $raw.Length) { throw 'Actual renderer captures have incorrect natural-source geometry.' }
    $changed = 0
    for ($i = 0; $i -lt $raw.Length; $i += 4) {
        if ($raw[$i+3] -ne 255 -or $subtitles[$i+3] -ne 255) { throw 'Renderer capture must remain opaque.' }
        if ($raw[$i] -ne $subtitles[$i] -or $raw[$i+1] -ne $subtitles[$i+1] -or $raw[$i+2] -ne $subtitles[$i+2]) { $changed++ }
    }
    if ($changed -lt 10 -or $changed -gt 317 * 239 / 3) { throw 'Subtitle capture must differ from raw video in a bounded visible glyph region.' }
    $capture = $result.screenshots[-1]
    $capture.raw = $rawName; $capture.subtitles = $subtitlesName; $capture.backend = $s.video_renderer.actual; $capture.subtitle_pixels = $changed
    VideoRenderer-Case $Id $s
    return $s
}
function VideoRenderer-CrossPageOwner($State, $Baseline) {
    Assert-UiaOwner $State $Baseline
    if ($State.video_renderer.actual -cne $Baseline.video_renderer.actual -or $State.video_renderer.failed -or $State.video.pending -or !$State.video.drawn -or
        $State.video.source_generation -ne $Baseline.video.source_generation -or $State.video.frame -ne $Baseline.video.frame -or $State.video.frame_revision -ne $Baseline.video.frame_revision -or
        $State.video_renderer.frame -ne $Baseline.video.frame -or $State.video_renderer.drawn_revision -ne $State.video_renderer.upload_revision -or $State.video_renderer.upload_revision -lt $Baseline.video_renderer.upload_revision) { throw 'Combined Preferences changed constructed renderer/source/frame identity, regressed its content revision or failed to present the current frame.' }
}
function VideoRenderer-CrossPage {
    $draft = VideoRenderer-Stage
    $before = Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $beforeBytes = Uia-StoreBytes
    $nextDictionary = '?user/cross-batch dictionaries/字典'
    $s = VideoRenderer-Page
    $generation = $s.generation
    $applied = $s.applied
    $null = VideoRenderer-Select 1
    $s = Select-Page 1
    $dictionary = @($s.previews | Where-Object name -CEQ 'previewValue084')
    if (!$s.dictionary_available -or $dictionary.Count -ne 1 -or !$dictionary[0].enabled) { throw 'Combined Preferences workflow requires an actual editable dictionary path.' }
    Text 'previewValue084' $nextDictionary
    Text 'editorPreferredHeight' '-'
    $s = Wait-State { param($s) !$s.fields.editor_height.valid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled }
    $null = VideoRenderer-Page
    Click 'apply'
    $s = Wait-State { param($s) $s.open -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled }
    Assert-UiaOwner $s $draft
    if ($s.generation -ne $generation -or $s.applied -ne $applied -or (Uia-StoreBytes) -cne $beforeBytes) { throw 'Invalid height on another page partially applied dictionary/renderer or replaced the dialog transaction.' }
    VideoRenderer-Case 'VideoRendererCrossPageInvalidHeightBlocksWholeApply' $s
    $null = Select-Page 1
    Text 'editorPreferredHeight' '371'
    $null = Select-Page 0
    $s = VideoRenderer-Page
    if ($s.fields.video_renderer.index -ne 1) { throw 'Page navigation lost the pending renderer selection.' }
    $s = Select-Page 1
    $dictionary = @($s.previews | Where-Object name -CEQ 'previewValue084')
    if ($dictionary.Count -ne 1 -or $dictionary[0].value -cne $nextDictionary -or $s.fields.editor_height.text -cne '371' -or !$s.fields.editor_height.valid -or !$s.fields.apply_enabled -or !$s.fields.accept_enabled -or $s.options.editor_preferred_height -ne -1 -or $s.generation -ne $generation -or $s.applied -ne $applied -or (Uia-StoreBytes) -cne $beforeBytes) { throw 'Cross-page draft navigation lost input or persisted before Apply.' }
    Assert-UiaOwner $s $draft
    VideoRenderer-Case 'VideoRendererCrossPageDraftSurvivesNavigationWithoutPersisting' $s
    $null = VideoRenderer-Page
    $null = Invoke-PreferencesUia 'Invoke' 'Apply'
    $s = Wait-State { param($s) !$s.fields.apply_enabled -and $s.options.editor_preferred_height -eq 371 -and !$s.video.pending -and $s.video.drawn -and $s.video_renderer.drawn_revision -eq $s.video_renderer.upload_revision }
    $after = Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $diff = Preferences-ConfigDiff $before $after
    $diff = @($diff | Sort-Object path)
    $expected = @('/Path/Dictionary', '/Subtitle/Edit Box/Display Height', '/Video/Renderer/Backend')
    if (($diff.path -join ',') -cne ($expected -join ',') -or $diff[0].after_value -cne $nextDictionary -or $diff[1].after_value -ne 371 -or $diff[2].after_value -cne 'libplacebo' -or $s.applied -ne ($applied + 1) -or $s.generation -ne $generation) { throw 'One Apply must persist exactly the three combined options in the original transaction.' }
    Assert-UiaOwner $s $draft
    VideoRenderer-Configured $s 'libplacebo'
    if ($s.owner_enabled -or $s.video_renderer.actual -cne 'opengl' -or $s.video_renderer.failed -or $s.video.source_generation -ne $draft.video.source_generation -or $s.video.frame -ne $draft.video.frame -or $s.video.frame_revision -ne $draft.video.frame_revision) { throw 'Combined Apply changed modality, constructed renderer, source or presented frame identity.' }
    $result.combined_config_changes = $diff
    VideoRenderer-Case 'VideoRendererCrossPageApplyPersistsExactlyThreeOptions' $s
    $appliedState = $s
    $afterBytes = Uia-StoreBytes
    $null = Select-Page 1
    Text 'previewValue084' '?user/discarded dictionaries'
    Text 'editorPreferredHeight' '512'
    $null = VideoRenderer-Page; $null = VideoRenderer-Select 0
    $null = Invoke-PreferencesUia 'Invoke' 'Cancel'
    $s = Wait-State { param($s) !$s.open -and $s.owner_enabled -and !$s.video.pending -and $s.video.drawn -and $s.video_renderer.drawn_revision -eq $s.video_renderer.upload_revision }
    VideoRenderer-CrossPageOwner $s $appliedState
    VideoRenderer-Configured $s 'libplacebo'
    if ((Uia-StoreBytes) -cne $afterBytes -or $s.options.editor_preferred_height -ne 371 -or $s.applied -ne ($applied + 1)) { throw 'Cancel rolled back the applied baseline or persisted the replacement three-option draft.' }
    VideoRenderer-Case 'VideoRendererCrossPageCancelKeepsAppliedBaseline' $s
    $null = VideoRenderer-Page
    $s = Select-Page 1
    $dictionary = @($s.previews | Where-Object name -CEQ 'previewValue084')
    if ($dictionary.Count -ne 1 -or $dictionary[0].value -cne $nextDictionary -or $s.fields.editor_height.text -cne '371' -or $s.fields.apply_enabled -or $s.generation -ne ($generation + 1)) { throw 'Reopen failed to load the applied dictionary/height as a clean new baseline.' }
    $s = VideoRenderer-Page
    if ($s.fields.video_renderer.index -ne 1 -or $s.fields.apply_enabled -or (Uia-StoreBytes) -cne $afterBytes) { throw 'Reopen lost the applied renderer or changed persisted bytes.' }
    $s = Wait-State { param($s) $s.open -and !$s.video.pending -and $s.video.drawn -and $s.video_renderer.drawn_revision -eq $s.video_renderer.upload_revision }
    VideoRenderer-CrossPageOwner $s $appliedState
    VideoRenderer-Case 'VideoRendererCrossPageReopenLoadsCleanBaseline' $s
    Click 'cancel'; $null = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    $null = VideoRenderer-Restart 'combined-options'
    $s = VideoRenderer-Load -Video
    if ($s.options.editor_preferred_height -ne 371 -or $s.draft -or $s.modified -or $s.can_undo -or $s.can_redo) { throw 'Combined restart lost applied height or inherited the previous process owner draft/history.' }
    $s = VideoRenderer-Page
    if ($s.fields.video_renderer.index -ne 1 -or $s.fields.apply_enabled) { throw 'Combined restart did not load the saved renderer as a clean baseline.' }
    $s = Select-Page 1
    $dictionary = @($s.previews | Where-Object name -CEQ 'previewValue084')
    if ($dictionary.Count -ne 1 -or $dictionary[0].value -cne $nextDictionary -or $s.fields.editor_height.text -cne '371' -or $s.fields.apply_enabled) { throw 'Combined restart did not load the saved dictionary/height baseline.' }
    Click 'cancel'; $null = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    $null = VideoRenderer-Pixels 'VideoRendererCrossPageRestartLoadsCombinedOptionsAndPixels' 'libplacebo'
}
function Run-VideoRenderer {
    $result.screenshots = @(); $result.processes = @(); $script:videoRendererCases = @(); $script:uiaSequence = 0
    $script:videoRendererEvents = @(Get-Content 'tests/smoke/fixtures/gacui/preferences.ass.in' | Where-Object { $_ -match '^(Dialogue|Comment):' })
    $s = VideoRenderer-Load
    $defaults = Get-Content 'src/libresrc/default_config.json' -Raw | ConvertFrom-Json -AsHashtable
    $script:videoRendererSubtitleDefault = [string]$defaults.Subtitle.Provider
    if ($defaultPlatform.ContainsKey('Subtitle') -and $defaultPlatform.Subtitle.ContainsKey('Provider')) { $script:videoRendererSubtitleDefault = [string]$defaultPlatform.Subtitle.Provider }
    if ($s.video_renderer.subtitle_provider -isnot [string] -or !$s.video_renderer.subtitle_provider.Length -or !$script:videoRendererSubtitleDefault.Length) { throw 'Renderer workflow requires an observed saved subtitle-provider preference and its source/platform default.' }
    $result.subtitle_provider_preference = [ordered]@{ initial = $s.video_renderer.subtitle_provider; platform_default = $script:videoRendererSubtitleDefault; observation = 'saved configuration, not the GacUI provider instance' }
    VideoRenderer-Configured $s 'future-renderer'
    if ($s.video.loaded -or $s.video_renderer.failed -or $s.video_renderer.actual -cne '' -or $s.video_renderer.frame -ne -1) { throw 'Unknown startup renderer must leave the unused video host uninitialized without fallback or failure.' }
    $draft = VideoRenderer-Stage
    $s = VideoRenderer-Page
    if ($s.fields.video_renderer.index -ne -1 -or $s.fields.video_renderer.text -cne 'future-renderer') { throw 'Unknown renderer must remain visible and unselected rather than silently map to OpenGL.' }
    $actual = $s.video_renderer.actual
    $null = Select-Page 0; Text 'findHistory' '23'
    $null = Invoke-PreferencesUia 'Invoke' 'Apply'
    $s = Wait-State { param($s) !$s.fields.apply_enabled -and $s.options.find_history -eq 23 }
    VideoRenderer-Configured $s 'future-renderer'; VideoRenderer-Unchanged $s $draft $actual
    VideoRenderer-Case 'VideoRendererUnknownStartupAndUnrelatedApplyPreserveValue' $s
    $null = VideoRenderer-Page; $null = VideoRenderer-Select 0
    $null = Invoke-PreferencesUia 'Invoke' 'OK'; $s = Wait-State { param($s) !$s.open }
    VideoRenderer-Configured $s 'opengl'; VideoRenderer-Unchanged $s $draft $actual
    $null = VideoRenderer-Restart 'unknown-repaired'; $s = VideoRenderer-Load
    VideoRenderer-Configured $s 'opengl'
    if ($s.video.loaded -or $s.video_renderer.failed -or $s.video_renderer.actual -cne '' -or $s.video_renderer.frame -ne -1) { throw 'The repaired OpenGL process must reach its first Apply with an unused renderer.' }
    VideoRenderer-Case 'VideoRendererExplicitSelectionRepairsUnknownOnRestart' $s
    $unloaded = $s
    $null = VideoRenderer-Page; $null = VideoRenderer-Select 1
    $null = Invoke-PreferencesUia 'Invoke' 'Apply'; $s = Wait-State { param($s) !$s.fields.apply_enabled }
    Assert-UiaOwner $s $unloaded; VideoRenderer-Configured $s 'libplacebo'
    if ($s.video.loaded -or $s.video_renderer.failed -or $s.video_renderer.actual -cne '' -or $s.video_renderer.upload_revision -ne $unloaded.video_renderer.upload_revision) { throw 'Apply before the first video eagerly initialized or changed the unused renderer.' }
    Click 'cancel'; $null = Wait-State { param($s) !$s.open }
    $s = VideoRenderer-Load -Video -ExistingDocument
    VideoRenderer-Configured $s 'libplacebo'
    if ($s.video_renderer.actual -cne 'opengl' -or $s.video_renderer.failed -or $s.video_renderer.frame -ne 45 -or $s.video_renderer.drawn_revision -ne $s.video_renderer.upload_revision) { throw 'First video in the same process consumed the next-start renderer choice instead of its OpenGL startup choice.' }
    VideoRenderer-Case 'VideoRendererStartupChoiceRemainsFrozenBeforeFirstVideo' $s
    $captured = VideoRenderer-Pixels 'VideoRendererOpenGLRendersSubtitlePixels' 'opengl'
    $null = VideoRenderer-Page; $null = VideoRenderer-Select 0
    $null = Invoke-PreferencesUia 'Invoke' 'Apply'; $s = Wait-State { param($s) !$s.fields.apply_enabled }
    Assert-UiaOwner $s $captured; VideoRenderer-Configured $s 'opengl'
    if ($s.video_renderer.actual -cne 'opengl' -or $s.video_renderer.failed -or $s.video_renderer.upload_revision -ne $captured.video_renderer.upload_revision) { throw 'Resetting the saved choice changed the already constructed OpenGL renderer.' }
    Click 'cancel'; $null = Wait-State { param($s) !$s.open }
    $draft = VideoRenderer-Stage; $before = Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    $beforeBytes = [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))
    $null = VideoRenderer-Page; $null = VideoRenderer-Select 1
    $null = Invoke-PreferencesUia 'Invoke' 'Cancel'; $s = Wait-State { param($s) !$s.open }
    VideoRenderer-Unchanged $s $draft 'opengl'; VideoRenderer-Configured $s 'opengl'
    if ([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json'))) -cne $beforeBytes) { throw 'Cancel changed exact saved config bytes or persisted the staged renderer.' }
    VideoRenderer-Case 'VideoRendererPendingCancelPreservesComplexOwnerAndDisk' $s
    $null = VideoRenderer-Page; $null = VideoRenderer-Select 1
    $null = Invoke-PreferencesUia 'Invoke' 'Apply'; $s = Wait-State { param($s) !$s.fields.apply_enabled }
    VideoRenderer-Unchanged $s $draft 'opengl'; VideoRenderer-Configured $s 'libplacebo'
    $diff = Preferences-ConfigDiff $before (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw)
    if ($diff.Count -ne 1 -or $diff[0].path -cne '/Video/Renderer/Backend' -or $diff[0].after_value -cne 'libplacebo') { throw 'Apply must persist only the renderer identifier.' }
    VideoRenderer-Case 'VideoRendererApplyPersistsOnlyRendererWithoutReplacingSurface' $s
    Click 'cancel'; $null = Wait-State { param($s) !$s.open }
    $null = VideoRenderer-Restart 'libplacebo'; $null = VideoRenderer-Load -Video
    $null = VideoRenderer-Pixels 'VideoRendererLibplaceboRestartRendersSubtitlePixels' 'libplacebo'
    $draft = VideoRenderer-Stage; $null = VideoRenderer-Page; $null = VideoRenderer-Select 0
    Click 'restore'; $null = Wait-State { param($s) $s.confirm }; Click 'confirmNo'
    $s = Wait-State { param($s) !$s.confirm -and $s.open -and $s.fields.video_renderer.index -eq 0 -and $s.fields.apply_enabled }
    VideoRenderer-Unchanged $s $draft 'libplacebo'; VideoRenderer-Configured $s 'libplacebo'
    Click 'restore'; $null = Wait-State { param($s) $s.confirm }; Click 'confirmYes'
    $s = Wait-State { param($s) !$s.confirm -and $s.open -and $s.layout_ready -and !$s.fields.apply_enabled -and $s.video_renderer.height -gt $draft.video_renderer.height -and $s.video_renderer.upload_revision -gt $draft.video_renderer.upload_revision -and $s.video_renderer.drawn_revision -eq $s.video_renderer.upload_revision }
    Hotkeys-DefaultOracle $s
    $beforeView = $draft.targets.videoDisplay.bounds; $afterView = $s.targets.videoDisplay.bounds
    $heightDelta = $afterView.y2 - $beforeView.y2
    if ($s.fixture_pid -ne $draft.fixture_pid -or $s.targets.videoDisplay.window_title -cne $draft.targets.videoDisplay.window_title -or $afterView.x1 -ne $beforeView.x1 -or $afterView.x2 -ne $beforeView.x2 -or $afterView.y1 -ne $beforeView.y1 -or $heightDelta -le 0 -or $s.video_renderer.width -ne $draft.video_renderer.width) { throw 'Restore must reflow the same native video target vertically without replacing its owner, origin or width.' }
    if ($s.targets.body.bounds.y2 - $draft.targets.body.bounds.y2 -ne $heightDelta -or $s.targets.grid.bounds.y1 - $draft.targets.grid.bounds.y1 -ne $heightDelta -or $s.targets.grid.bounds.y2 -ne $draft.targets.grid.bounds.y2) { throw 'Restore video growth must exactly match the automatic workspace track redistribution between editor and grid.' }
    $restoredConfig = Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json
    if ($s.options.editor_preferred_height -ne -1 -or $restoredConfig.Subtitle.'Edit Box'.'Display Height' -ne -1) { throw 'Restore reflow must retain the independent automatic editor-height default.' }
    $result.restore_reflow = [ordered]@{ logical_height_delta = $heightDelta; old_surface_width = $draft.video_renderer.width; new_surface_width = $s.video_renderer.width; old_surface_height = $draft.video_renderer.height; new_surface_height = $s.video_renderer.height; old_upload_revision = $draft.video_renderer.upload_revision; new_upload_revision = $s.video_renderer.upload_revision; drawn_revision = $s.video_renderer.drawn_revision; editor_height_default = -1 }
    $restoredDraft = $draft | ConvertTo-Json -Depth 60 | ConvertFrom-Json
    $restoredDraft.hotkey_map = $s.hotkey_map
    $restoredDraft.video_renderer.upload_revision = $s.video_renderer.upload_revision
    VideoRenderer-Unchanged $s $restoredDraft 'libplacebo'; VideoRenderer-Configured $s 'opengl'
    if ($s.video_renderer.subtitle_provider -cne $script:videoRendererSubtitleDefault -or $restoredConfig.Subtitle.Provider -cne $script:videoRendererSubtitleDefault) { throw 'Restore must retain the authoritative platform subtitle-provider default, not substitute the GacUI runtime provider.' }
    Click 'cancel'; $null = Wait-State { param($s) !$s.open }
    $s = VideoRenderer-Pixels 'VideoRendererRestoreReflowsWithoutReplacingRenderer' 'libplacebo'
    VideoRenderer-Unchanged $s $restoredDraft 'libplacebo'; VideoRenderer-Configured $s 'opengl'
    $s = VideoRenderer-Page
    if ($s.fields.video_renderer.index -ne 0) { throw 'Restore followed by Cancel/reopen must retain OpenGL.' }
    Hotkeys-DefaultOracle $s
    VideoRenderer-Unchanged $s $restoredDraft 'libplacebo'; VideoRenderer-Configured $s 'opengl'
    VideoRenderer-Case 'VideoRendererRestoreNoPreservesDraftAndYesPersistsDefault' $s
    Click 'cancel'; $null = Wait-State { param($s) !$s.open }
    $null = VideoRenderer-Restart 'restored'; $null = VideoRenderer-Load -Video
    $null = VideoRenderer-Pixels 'VideoRendererRestoredOpenGLRestartRendersSubtitlePixels' 'opengl'
    VideoRenderer-CrossPage
    VideoRenderer-Finish
    $result.case_ids = @($script:videoRendererCases); $result.case_count = $script:videoRendererCases.Count; $result.expected_case_count = 16
    $result.status = 'passed'; $result.normal_exit = $true
}
