if ($AudioBackend) {
    # Reuse the real stereo/Unicode ASS fixture, not a renderer or provider seam.
    $generator=Get-Content -LiteralPath 'tests/smoke/gacui_audio_parameters_preferences_http_scenario.ps1' -Raw
    $generator=$generator.Substring(0,$generator.IndexOf('function AudioParameters-Case')).Replace('if ($AudioParameters)', 'if ($AudioBackend)')
    $generator=$generator.Replace('0.62*sin(2*PI*440*t)+0.12*sin(2*PI*2300*t)|0.27*sin(2*PI*1800*t)-0.18*sin(2*PI*440*t)', '(0.2+0.7*sin(2*PI*0.43*t)^2)*sin(2*PI*440*t)+0.06*sin(2*PI*(600+30*t)*t)|(0.15+0.6*cos(2*PI*0.31*t)^2)*sin(2*PI*1800*t)-0.08*sin(2*PI*440*t)')
    Invoke-Expression $generator
    $script:audioBackendEvents=@($script:audioParametersEvents)
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    $null=$config.Audio.Remove('Spectrum')
    $config.Audio['Lock Scroll on Cursor']=$false
    $config.Subtitle['Edit Box']['Command Buttons'].Enabled=$false
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}
function AudioBackend-Case([string]$Id,$State,$Data=$null) {
    if($Id -cnotmatch '^AudioBackend[A-Za-z0-9]+$' -or $Id -cin $script:audioBackendCases) {throw 'Audio backend case IDs must be unique and report safe.'}
    $script:audioBackendCases += $Id
    Preferences-Evidence $Id $State
    if($null -ne $Data) {$Data | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ($Id+'Data.json')) -Encoding utf8NoBOM}
}
function AudioBackend-Option($s,[bool]$Enabled,[switch]$Disk) {
    if($s.options.audio_skia_enabled -ne $Enabled -or $s.audio_backend.configured_skia -ne $Enabled) {throw 'Saved audio backend option differs from the independent boolean oracle.'}
    if($Disk) {
        $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
        if(!$config.Audio.Display.ContainsKey('Skia') -or !$config.Audio.Display.Skia.ContainsKey('Enabled') -or $config.Audio.Display.Skia.Enabled -ne $Enabled) {throw 'Persisted audio backend boolean is missing or incorrect.'}
    }
}
function AudioBackend-Page {
    $null=Open-Preferences;Click 'page:audio'
    return Ensure-Target 'audioSkiaEnabled'
}
function AudioBackend-AssertControls($s, [string]$Actual, [bool]$SkiaAvailable) {
    if ($s.audio_backend.actual -cne $Actual -or $s.fields.audio_skia.enabled -cne $SkiaAvailable) {
        throw 'Renderer selection must stay editable in a Skia build regardless of the active renderer.'
    }
    $skiaActive = $Actual -ceq 'Skia'
    $expected = [ordered]@{
        audioWaveformStyle = $skiaActive
        spectrumQuality = $skiaActive
        spectrumInputFormat = $skiaActive
        spectrumComputationMode = $skiaActive
        spectrumCacheMemorySpinner = $skiaActive
        audioSpectrumScheme = $skiaActive
        audioWaveformScheme = $true
        previewValue118 = $true
        previewValue119 = $true
        previewValue120 = $true
        previewValue121 = $true
    }
    foreach ($name in $expected.Keys) {
        $fields = @($s.previews | Where-Object name -CEQ $name)
        if ($fields.Count -ne 1 -or !$fields[0].input_capable -or $fields[0].enabled -cne $expected[$name]) {
            throw "Audio preference $name on $Actual (Skia build=$SkiaAvailable) expected enabled=$($expected[$name]), observed $($fields[0].enabled)."
        }
    }
}
function AudioBackend-Set([bool]$Enabled) {
    $s=Wait-State {param($s) $s.open -and $s.fields.audio_skia.enabled}
    if($s.fields.audio_skia.selected -ne $Enabled) {Click 'audioSkiaEnabled'}
    return Wait-State {param($s) $s.open -and $s.fields.audio_skia.selected -eq $Enabled}
}
function AudioBackend-Owner($s) {
    return [ordered]@{document=(AudioParameters-Owner $s);video=@($s.video.frame,$s.video.requested,$s.video.source_generation);viewport=@($s.audio_display.start,$s.audio_display.end,$s.audio_display.zoom);range=$s.audio_display.range;contexts=$s.audio_display.contexts;observers=$s.audio_factory;audio_generation=$s.advanced_media_runtime.audio_generation;audio_provider=$s.audio_playback.provider;playback_id=$s.audio_playback.id} | ConvertTo-Json -Depth 40 -Compress
}
function AudioBackend-Unchanged($s,[string]$Expected) {
    $actual=AudioBackend-Owner $s
    if($actual -cne $Expected) {
        [ordered]@{expected=($Expected|ConvertFrom-Json);actual=($actual|ConvertFrom-Json)} | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'audio-backend-owner-failure.json') -Encoding utf8NoBOM
        throw 'Audio backend preference changed committed ASS, staged invalid fields/caret, selection/history, video, viewport/range or decoder/player identity before restart.'
    }
}
function AudioBackend-Ready([string]$Actual,[int]$Kind=0) {
    $s=Wait-State {
        param($s)
        $b=$s.audio_backend
        $b.actual -ceq $Actual -and $s.audio_playback.loaded -and !$s.audio_playback.opening -and
        $(if($Actual -ceq 'Skia') {$s.audio_display.frame -and $s.audio_display.frame.kind -eq $Kind -and !$s.audio_display.frame.pending -and $s.audio_display.frame.tiles -gt 0 -and $s.audio_display.frame.drawn -eq $s.audio_display.frame.revision -and $s.audio_display.frame.payload_bytes -gt 0 -and $s.audio_display.frame.payload_current -and $s.audio_display.frame.frame_analysis -eq $s.audio_display.frame.analysis -and $s.audio_display.frame.frame_provider -eq $s.audio_display.frame.provider -and $s.audio_display.frame.request -eq $b.content_request -and $s.audio_display.frame.source -eq $b.content_source -and $b.content_source -eq $s.advanced_media_runtime.audio_generation -and $b.content_request -gt 0 -and !$b.content_pending} else {$b.waveform_request -gt 0 -and $b.waveform_source -eq $s.advanced_media_runtime.audio_generation -and !$b.waveform_pending -and $b.waveform_columns -gt 0 -and $b.waveform_draws -gt 0})
    }
    if($s.open -or $null -eq $s.targets.audioSpectrum) {throw 'Audio display behavior requires closed Preferences and its real native Spectrum target.'}
    if($s.audio_backend.renderer_error -cne '' -or $s.audio_backend.content_error -cne '' -or $s.audio_backend.waveform_error -cne '' -or $s.audio_playback.error -cne '') {throw 'Audio backend has an explicit renderer/content/source failure; this is not a successful fallback.'}
    if($Actual -ceq 'Direct2D' -and ($null -ne $s.audio_display.frame -or $s.audio_backend.content_request -ne 0 -or $s.audio_backend.content_source -ne 0 -or $s.audio_backend.content_tiles -ne 0 -or $s.audio_backend.content_pending)) {throw 'Legacy audio display created Skia content requests or a Skia frame.'}
    return $s
}
function AudioBackend-NativeSpectrumNoOp([string]$Phase) {
    $before=AudioBackend-Ready 'Direct2D';$owner=AudioBackend-Owner $before
    Click 'audioSpectrum';$null=CommandsBar-Barrier
    $s=AudioBackend-Ready 'Direct2D';AudioBackend-Unchanged $s $owner
    [ordered]@{phase=$Phase;before=$before.audio_backend;after=$s.audio_backend;native_request_sequence=$script:requestNumber;owner_unchanged=$true} | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath ('audio-backend-spectrum-noop-'+$Phase+'.json')) -Encoding utf8NoBOM
    return $s
}
function AudioBackend-Pixels([string]$Id,[string]$Actual,[int]$Kind=0) {
    $null=AudioBackend-Ready $Actual $Kind
    $s=CommandsBar-Capture $Id 'audioDisplay'
    $null=AudioBackend-Ready $Actual $Kind
    $image='preferences-'+$s.captureDone+'.bmp';$bytes=[IO.File]::ReadAllBytes((Join-Path $outputPath $image))
    if($bytes.Length -lt 54 -or $bytes[0] -ne 66 -or $bytes[1] -ne 77) {throw 'Native audio display capture has a missing or truncated BMP header.'}
    $dibSize=[BitConverter]::ToUInt32($bytes,14)
    if($dibSize -lt 40 -or [int64]$dibSize+14 -gt $bytes.Length) {throw 'Native audio display capture has an unsupported or truncated DIB header.'}
    $width=[BitConverter]::ToInt32($bytes,18);$signedHeight=[BitConverter]::ToInt32($bytes,22)
    $pixelOffset=[BitConverter]::ToUInt32($bytes,10)
    if($width -le 0 -or $signedHeight -eq 0 -or $signedHeight -eq [int]::MinValue -or [BitConverter]::ToUInt16($bytes,26) -ne 1 -or [BitConverter]::ToUInt16($bytes,28) -ne 32 -or [BitConverter]::ToUInt32($bytes,30) -ne 0) {throw 'Native audio display capture requires nonempty 32bpp BI_RGB pixels.'}
    $height=[Math]::Abs($signedHeight);$stride=[int64]$width*4
    if($pixelOffset -lt [int64]$dibSize+14 -or $pixelOffset -gt $bytes.Length -or $height -gt [Math]::Floor(($bytes.Length-[int64]$pixelOffset)/[double]$stride) -or [int64]$pixelOffset+$stride*$height -ne $bytes.Length) {throw 'Native audio display capture has an invalid pixel offset or truncated pixel rows.'}
    if($s.capture_size.Count -ne 2 -or $s.capture_size[0] -le 0 -or $s.capture_size[1] -le 0 -or $null -eq $s.targets.audioDisplay -or $s.targets.audioDisplay.bounds.x2 -le $s.targets.audioDisplay.bounds.x1 -or $s.targets.audioDisplay.bounds.y2 -le $s.targets.audioDisplay.bounds.y1) {throw 'Audio backend output crop has missing or invalid native display geometry.'}
    $b=$s.targets.audioDisplay.bounds;$sx=$width/[double]$s.capture_size[0];$sy=$height/[double]$s.capture_size[1]
    # Inspect the display interior, excluding ruler, borders and surrounding UI.
    $x1=[int][Math]::Ceiling(($b.x1+($b.x2-$b.x1)*0.2)*$sx);$x2=[int][Math]::Floor(($b.x1+($b.x2-$b.x1)*0.8)*$sx)
    $y1=[int][Math]::Ceiling(($b.y1+($b.y2-$b.y1)*0.25)*$sy);$y2=[int][Math]::Floor(($b.y1+($b.y2-$b.y1)*0.75)*$sy)
    if($x1 -lt 0 -or $x2 -ge $width -or $y1 -lt 0 -or $y2 -ge $height -or $x2-$x1 -lt 40 -or $y2-$y1 -lt 20) {throw 'Audio backend output crop is not a usable native display interior.'}
    $colors=[Collections.Generic.HashSet[uint32]]::new();$transitions=0
    for($y=$y1;$y -le $y2;$y+=2) {
        $previous=[uint32]0
        for($x=$x1;$x -le $x2;$x+=2) {
            $row=$(if($signedHeight -gt 0) {[int64]$height-1-$y} else {[int64]$y})
            $offset=[int64]$pixelOffset+$row*$stride+[int64]$x*4;$pixel=[BitConverter]::ToUInt32($bytes,[int]$offset)
            $null=$colors.Add($pixel);if($x -gt $x1 -and $pixel -ne $previous) {$transitions++};$previous=$pixel
        }
    }
    if($colors.Count -lt 3 -or $transitions -lt 20) {throw 'Native audio display interior lacks nonuniform rendered audio data.'}
    $data=[ordered]@{backend=$Actual;kind=$Kind;image=$image;crop=@($x1,$y1,$x2,$y2);colors=$colors.Count;horizontal_transitions=$transitions;native_source=$s.capture_native.source;content=$s.audio_backend}
    if($Actual -ceq 'Skia') {
        $rawName='audio-display-'+$s.captureDone+'.rgba';$raw=[IO.File]::ReadAllBytes((Join-Path $outputPath $rawName));$f=$s.audio_display.frame
        if($raw.Length -ne [int64]$f.surface_width*$f.surface_height*4 -or !$f.surface_width -or !$f.surface_height) {throw 'Skia backend capture differs from actual content surface dimensions.'}
        $data.raw=$rawName;$data.raw_sha256=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($raw));$data.renderer_generation=$f.renderer;$data.content_generation=@($f.analysis,$f.provider)
        $result.screenshots[-1].raw=$rawName
    }
    AudioBackend-Case $Id $s $data
    return $data
}
function AudioBackend-Load {
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading}
    Text 'fileName' (Join-Path $outputPath 'input.ass');Click 'fileAccept';$null=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 3}
    $s=AudioPlayback-OpenMedia 'audioMenu' 'audioOpen' 'media-fixture/stereo.wav'
    if($null -eq $s.audio_factory) {throw 'Audio backend provider/player factory observations are missing from the fixture schema.'}
    if($s.audio_playback.rate -ne 48000 -or $s.audio_playback.samples -ne 2880000 -or !$s.audio_playback.provider -or $s.audio_factory.source_creations -lt 1 -or $s.audio_factory.player_creations -lt 1) {throw 'Backend E2E requires the real sixty-second stereo provider and player.'}
    # Persist Last/Audio before the exact single-key preferences transaction.
    $null=Open-Preferences;Click 'accept';return Wait-State {param($s) !$s.open}
}
function AudioBackend-Stage([switch]$KeepSelection) {
    if(!$KeepSelection) {Click 'gridRow2';Native-Click 'gridRow0' 'Left' 'ctrl';$null=Wait-State {param($s) $s.active -eq 0 -and ($s.grid.selected -join ',') -ceq '0,2'}}
    Text 'start' '0:01:05.00';Text 'actor' 'Pending backend actor Ω😀';Text 'effect' 'Pending backend effect é';Text 'layer' '-';Text 'margin' 'oops'
    Click 'body';Key 'body' 'Ctrl+Home';Key 'body' @('Right','Shift+Right')
    return Wait-State {param($s) $s.draft -and $s.owner_fields.start -ceq '0:01:05.00' -and $s.owner_fields.layer -ceq '-' -and $s.owner_fields.margin -ceq 'oops' -and ($s.body_caret -join ',') -ceq '0,1,0,2'}
}
function AudioBackend-Finish {
    $s=Wait-State {param($s) !$s.open}
    if($s.draft) {Click 'discardDraft';$null=Wait-State {param($s) !$s.draft}}
    CommandsBar-Finish
    $final=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($final -join "`n") -cne ($script:audioBackendEvents -join "`n")) {throw 'Backend workflow changed the complete representative source ASS events.'}
    $fixture=Get-Content (Join-Path $outputPath 'fixture-result.txt') -Raw
    if($fixture -notmatch 'STATUS passed' -or $fixture -notmatch 'normal_exit=true') {throw 'Backend process lacks actual successful native shutdown.'}
}
function AudioBackend-Restart([string]$Phase) {
    $old=$session.Process.Id
    AudioBackend-Finish
    Hotkeys-ArchiveProcess ('audio-backend-'+$Phase)
    $archive='hotkeys-process-audio-backend-'+$Phase
    # Preserve raw surfaces as well as the generic archived native BMP/state.
    foreach($file in @(Get-ChildItem -LiteralPath $outputPath -File | Where-Object {$_.Name -match '^audio-display-\d+\.rgba$'})) {Move-Item -LiteralPath $file.FullName -Destination (Join-Path (Join-Path $outputPath $archive) $file.Name)}
    foreach($image in $result.screenshots) {
        if([IO.Path]::GetFileName([string]$image.image) -ceq [string]$image.image) {
            $oldImage=[string]$image.image;$oldRaw=[string]$image.raw
            $image.image=$archive+'/'+$oldImage;if($oldRaw){$image.raw=$archive+'/'+$oldRaw}
            $manifestPath=Join-Path $outputPath ($image.case+'Data.json')
            if(Test-Path -LiteralPath $manifestPath) {
                $manifest=Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
                if($manifest.image -cne $oldImage -or ($oldRaw -and $manifest.raw -cne $oldRaw)) {throw 'Audio backend capture manifest differs from its process-local screenshot identity.'}
                $manifest.image=$image.image;if($oldRaw){$manifest.raw=$image.raw}
                $manifest | ConvertTo-Json -Depth 40 | Set-Content -LiteralPath $manifestPath -Encoding utf8NoBOM
            }
        }
    }
    $session.Dispose();$script:session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
    if($s.fixture_pid -eq $old) {throw 'Backend restart did not create a fresh process.'}
    $result.processes += [ordered]@{previous_pid=$old;next_pid=$s.fixture_pid;archive=$archive;normal_exit=$true}
    return $s
}
function AudioBackend-Apply([bool]$Enabled,[string]$Actual,[string]$Id) {
    $s=Wait-State {param($s) !$s.open}
    if($s.draft) {Click 'discardDraft';$null=Wait-State {param($s) !$s.draft}}
    Click 'audioPlay';$playing=Wait-State {param($s) $s.audio_playback.playing -and $s.audio_playback.current -gt 4800}
    $s=AudioBackend-Stage -KeepSelection;$owner=AudioBackend-Owner $s
    $disk=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    $null=AudioBackend-Page;$null=AudioBackend-Set $Enabled;Click 'apply'
    $s=Wait-State {param($s) $s.open -and !$s.fields.apply_enabled -and $s.options.audio_skia_enabled -eq $Enabled -and $s.audio_playback.playing -and $s.audio_playback.id -eq $playing.audio_playback.id -and $s.audio_playback.current -gt $playing.audio_playback.current}
    AudioBackend-Option $s $Enabled -Disk;AudioBackend-Unchanged $s $owner
    AudioBackend-AssertControls $s $Actual $true
    $diff=Preferences-ConfigDiff $disk (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw)
    if($diff.Count -ne 1 -or $diff[0].path -cne '/Audio/Display/Skia/Enabled' -or $diff[0].after_value -ne $Enabled) {
        throw ('Audio backend Apply should update only the Skia preference. Changed paths: '+($diff.path -join ', '))
    }
    AudioBackend-Case $Id $s @($playing.audio_playback,$s.audio_playback,$diff)
    Click 'cancel';$null=Wait-State {param($s) !$s.open};Click 'audioStop';return Wait-State {param($s) !$s.audio_playback.playing -and !$s.audio_playback.stopping}
}
function Run-AudioBackend {
    $result.screenshots=@();$result.processes=@();$script:audioBackendCases=@()
    $initial=Wait-State {param($s) !$s.open -and $s.geometry_ready -and $s.commands_ready}
    $result.skia_available=[bool]$initial.audio_backend.skia_available
    AudioBackend-Option $initial $result.skia_available
    $s=AudioBackend-Page
    if($s.fields.audio_skia.enabled -ne $result.skia_available -or $s.fields.audio_skia.selected -ne $result.skia_available) {throw 'Skia restart checkbox must reflect the default selection and actual build capability.'}
    if($s.audio_backend.actual -cne $(if($result.skia_available){'Skia'}else{'Direct2D'})) {throw 'Constructed backend does not honor the default selection and build capability.'}
    AudioBackend-AssertControls $s $(if($result.skia_available){'Skia'}else{'Direct2D'}) $result.skia_available
    $s=CommandsBar-Capture 'AudioBackendCapabilityBoundNativeCheckboxAndConfiguredStartup' 'audioSkiaEnabled'
    AudioBackend-Case 'AudioBackendCapabilityBoundNativeCheckboxAndConfiguredStartup' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open};$null=AudioBackend-Load
    if(!$result.skia_available) {
        $null=AudioBackend-NativeSpectrumNoOp 'unavailable'
        $null=AudioBackend-Pixels 'AudioBackendUnavailableBuildUsesNativeWaveformWithoutSkiaRequests' 'Direct2D'
        AudioBackend-Finish;$result.case_ids=@($script:audioBackendCases);$result.case_count=2;$result.expected_case_count=2;$result.status='passed';$result.normal_exit=$true;return
    }
    $first=AudioBackend-Pixels 'AudioBackendDefaultSkiaRendersRealSpectrum' 'Skia' 1
    Click 'audioSpectrum';$second=AudioBackend-Pixels 'AudioBackendDefaultSkiaSwitchesToRealWaveform' 'Skia'
    if($first.raw_sha256 -ceq $second.raw_sha256) {throw 'Waveform and spectrum captured identical Skia output.'}
    # Persist the mode change before comparing the renderer preference transaction.
    $null=Open-Preferences;Click 'accept';$null=Wait-State {param($s) !$s.open}
    $s=AudioBackend-Stage;$owner=AudioBackend-Owner $s;$disk=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    $null=AudioBackend-Page;$null=AudioBackend-Set $false
    $s=Wait-State {param($s) $s.fields.apply_enabled};AudioBackend-Option $s $true -Disk;AudioBackend-Unchanged $s $owner
    Click 'cancel';$s=Wait-State {param($s) !$s.open};AudioBackend-Unchanged $s $owner;AudioBackend-Option $s $true -Disk
    if((Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw) -cne $disk -or $s.audio_backend.actual -cne 'Skia') {throw 'Pending Cancel wrote config or replaced the live Skia backend.'}
    AudioBackend-Case 'AudioBackendPendingDisableCancelPreservesOwnerAndDisk' $s
    $null=AudioBackend-Apply $false 'Skia' 'AudioBackendApplyDisableWhilePlayingDefersReplacementAndPreservesOwner'
    Click 'discardDraft';$null=Wait-State {param($s) !$s.draft}
    $s=Wait-State {param($s) !$s.open};$generation=$s.advanced_media_runtime.audio_generation;$creations=$s.audio_factory.source_creations
    AudioPlayback-Menu 'audioMenu' 'audioClose';$s=Wait-State {param($s) !$s.audio_playback.loaded -and !$s.audio_playback.opening -and !$s.audio_backend.content_pending -and $s.audio_backend.content_tiles -eq 0}
    if($s.audio_backend.actual -cne 'Skia') {throw 'Closing audio recreated the configured window backend.'}
    $null=AudioPlayback-OpenMedia 'audioMenu' 'audioOpen' 'media-fixture/stereo.wav';$s=AudioBackend-Ready 'Skia'
    if($s.advanced_media_runtime.audio_generation -le $generation -or $s.audio_factory.source_creations -ne $creations+1 -or $s.options.audio_skia_enabled) {throw 'Close/reopen must retire source content and create a new source while retaining the original Skia view despite pending restart.'}
    AudioBackend-Case 'AudioBackendCloseReopenRetiresSourceWithoutApplyingWindowRestart' $s
    $null=AudioBackend-Restart 'disabled';$null=AudioBackend-Load
    $s=AudioBackend-Ready 'Direct2D';AudioBackend-Option $s $false -Disk
    $null=AudioBackend-NativeSpectrumNoOp 'disabled'
    $null=AudioBackend-Pixels 'AudioBackendFreshDisabledProcessRendersNativeWaveformWithoutSkiaRequests' 'Direct2D'
    $s=AudioBackend-Stage;$owner=AudioBackend-Owner $s;$disk=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    $s=AudioBackend-Page;AudioBackend-AssertControls $s 'Direct2D' $true
    $s=AudioBackend-Set $true;AudioBackend-AssertControls $s 'Direct2D' $true
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    AudioBackend-Unchanged $s $owner;AudioBackend-Option $s $false -Disk
    if($s.audio_backend.actual -cne 'Direct2D' -or (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw) -cne $disk) {throw 'Pending enable Cancel changed native backend or disk.'}
    AudioBackend-Case 'AudioBackendPendingEnableCancelKeepsNativeBackendAndDisk' $s
    $null=AudioBackend-Apply $true 'Direct2D' 'AudioBackendApplyEnableWhilePlayingDefersReplacementAndPreservesOwner'
    $s=AudioBackend-NativeSpectrumNoOp 'enabled-pending-restart';AudioBackend-Option $s $true -Disk
    $null=AudioBackend-Restart 'enabled';$null=AudioBackend-Load
    $s=AudioBackend-Ready 'Skia';AudioBackend-Option $s $true -Disk
    $third=AudioBackend-Pixels 'AudioBackendFreshEnabledProcessRendersSkiaWaveform' 'Skia'
    Click 'audioSpectrum';$fourth=AudioBackend-Pixels 'AudioBackendFreshEnabledProcessRendersSkiaSpectrum' 'Skia' 1
    if($third.raw_sha256 -ceq $fourth.raw_sha256) {throw 'Fresh enabled process waveform/spectrum output is identical.'}
    $s=Wait-State {param($s) !$s.open};AudioBackend-Finish
    AudioBackend-Case 'AudioBackendAllProcessesCloseNormallyAndPreserveCommittedAss' $s $result.processes
    $result.case_ids=@($script:audioBackendCases);$result.case_count=$script:audioBackendCases.Count;$result.expected_case_count=12
    if($result.case_count -ne 12) {throw 'Audio backend scenario omitted a planned behavioral case.'}
    $result.status='passed';$result.normal_exit=$true
}
