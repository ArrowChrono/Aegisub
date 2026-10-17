. (Join-Path $PSScriptRoot 'gacui_video_property_prompt.ps1')

function Invoke-LoadedMediaScenario {
    $expected = @(Get-Content -LiteralPath 'tests/smoke/fixtures/gacui/translation-assistant.ass.in' | Where-Object { $_ -match '^(Dialogue|Comment):' })
    $s = Wait-State { param($s) !$s.open -and $s.geometry_ready }
    Assert-Events $s $expected
    if ($s.video_sync) { throw 'Enable-preview isolation requires Video/Subtitle Sync disabled, not a hidden independent listener seek.' }
    foreach ($kind in @('video', 'audio')) {
        Click ($kind + 'Load')
        $null = Wait-State { param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName -and $s.targets.fileOpen }
        Text 'fileName' $(if ($kind -eq 'video') {'translation.y4m'} else {'translation.wav'})
        $null = Wait-State { param($s) $s.targets.fileOpen.enabled }
        Click 'fileOpen'
        $null = Wait-State { param($s) !$s.file_open -and $(if ($kind -eq 'video') {$s.video_ready} else {$s.audio_loaded}) }
        if ($kind -eq 'video') {
            $s = Invoke-LayoutResNotNow
            if (!$s.video_ready) { throw 'Declining LayoutRes lost the accepted video ready state.' }
            Assert-Events $s $expected
            $result.assertions += 'Video load exposes its real owned LayoutRes choice; native Not now and OK restore the owner without changing ASS events or document history before loading audio'
        }
    }
    $s = Wait-State { param($s) $s.video_ready -and $s.audio_loaded }
    if ($s.video_provider -cne 'YUV4MPEG' -or $s.audio_provider -cne 'PCM') { throw 'Production provider selection did not load the independently generated Y4M and PCM WAV.' }
    $result.assertions += 'Actual WorkspaceWindow production file-picker/load path accepted generated Y4M and PCM WAV through real providers and real configured XAudio2 player; no fake media factory or playback callback'
    Click 'seekZero'
    $null = Wait-State { param($s) $s.video_frame -eq 0 -and $s.video_displayed -eq 0 }
    Click 'open'
    $s = Wait-State { param($s) $s.open -and $s.audio_enabled -and $s.video_enabled -and $s.video_frame -eq 25 -and $s.video_displayed -eq 25 }
    Assert-Events $s $expected
    if ($CaptureDialogs) { Key 'translation' 'F10'; $null = Wait-State { param($s) $s.captures -ge 1 } }
    Click 'preview'
    $null = Wait-State { param($s) !$s.preview_enabled }
    Key 'translation' 'PageDown'
    $null = Wait-State { param($s) $s.block -eq 5 }
    Key 'translation' 'PageDown'
    $null = Wait-State { param($s) $s.block -eq 9 }
    Key 'translation' 'PageDown'
    $s = Wait-State { param($s) $s.active -eq 2 -and $s.block -eq 1 }
    if ($s.video_frame -ne 25 -or $s.video_sync) { throw 'Enable-preview off changed video position with subtitle sync disabled.' }
    Assert-Events $s $expected
    Click 'playAudio'
    $s = Wait-State { param($s) $s.audio_playing -and $s.audio_start -eq 192000 -and $s.audio_end -eq 288000 -and $s.audio_sample -gt 192000 }
    if ($s.video_frame -ne 25) { throw 'Audio-only selection playback unexpectedly sought video.' }
    $previousPlayback = [long]$s.audio_playback_id
    Key 'translation' 'End'
    $s = Wait-State { param($s) $s.audio_playing -and $s.audio_playback_id -gt $previousPlayback -and $s.audio_start -eq 192000 -and $s.audio_end -eq 288000 }
    Key 'translation' 'PageUp'
    $null = Wait-State { param($s) $s.active -eq 0 -and $s.block -eq 9 }
    Key 'translation' 'End'
    $s = Wait-State { param($s) $s.audio_playing -and $s.audio_start -eq 48000 -and $s.audio_end -eq 144000 -and $s.audio_sample -gt 48000 }
    if ($s.video_frame -ne 25) { throw 'Backward navigation with preview off sought video.' }
    Key 'translation' 'PageDown'
    $null = Wait-State { param($s) $s.active -eq 2 -and $s.block -eq 1 }
    $previousPlayback = [long]$s.audio_playback_id
    Click 'playVideo'
    $s = Wait-State { param($s) $s.playback_phase -eq 3 -and $s.audio_playing -and $s.audio_playback_id -gt $previousPlayback -and $s.video_frame -gt 100 -and $s.video_frame -lt 150 -and $s.audio_sample -gt 192000 }
    if ($s.audio_start -ne 192000 -or $s.audio_end -ne 288000) { throw 'Video PlayLine did not use the active subtitle applied range.' }
    Assert-Events $s $expected
    $result.assertions += 'Assistant preview sought active start 1000ms at 25fps; preview-off crossed skipped rows without seek under sync-off; real audio PlaySelection advanced the 4000–6000ms PCM range; real PlaybackController PlayLine advanced loaded video/audio'
    Text 'translation' 'draft survives provider close'
    Key 'translation' 'F9'
    $s = Wait-State { param($s) !$s.video_loaded -and !$s.audio_loaded -and !$s.audio_enabled -and !$s.video_enabled -and $s.open -and $s.playback_phase -eq 0 }
    if ($s.draft -cne 'draft survives provider close') { throw 'Provider close discarded the translation draft.' }
    Assert-Events $s $expected
    Click 'playAudio'
    Click 'playVideo'
    $s = Wait-State { param($s) !$s.audio_loaded -and !$s.video_loaded }
    if ($s.audio_playing -or $s.playback_phase -ne 0) { throw 'Disabled provider actions restarted playback.' }
    Key 'translation' 'Esc'
    $s = Wait-State { param($s) !$s.open -and $s.owner_enabled }
    Assert-Events $s $expected
    Click 'finish'
    $exit = $session.WaitForExit(5000)
    if ($exit -ne 0 -or (Read-SharedText (Join-Path $outputPath 'fixture-result.txt')) -notmatch '^STATUS passed') { throw 'Loaded-media fixture did not exit normally.' }
    $finalEvents = @(Get-Content -LiteralPath (Join-Path $outputPath 'final.ass') | Where-Object { $_ -match '^(Dialogue|Comment):' })
    if (($finalEvents -join "`n") -cne ($expected -join "`n")) { throw 'Loaded-media actions changed the independent ASS literal oracle.' }
    $result.assertions += 'Production provider close stopped transport and immediately disabled assistant actions without retiring draft; Cancel and workspace shutdown preserved complete ASS data'
    $result.status = 'passed'; $result.normal_exit = $true
}
