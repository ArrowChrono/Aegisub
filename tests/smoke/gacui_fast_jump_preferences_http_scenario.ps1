if ($FastJump) {
    [IO.File]::WriteAllText((Join-Path $outputPath 'fast-jump-mode.txt'),'real fast jump Preferences navigation workflow')
    Copy-Item -LiteralPath 'tests/smoke/fixtures/gacui/translation-assistant.ass.in' -Destination (Join-Path $outputPath 'input.ass')
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    if(!$config.ContainsKey('Video')) {$config.Video=@{}}
    if(!$config.Video.ContainsKey('Slider')) {$config.Video.Slider=@{}}
    $config.Video.Slider['Fast Jump Step']=10
    $config.Audio['Plays When Stepping Video']=$true
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $fastJumpHotkeyConfig=Get-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Raw | ConvertFrom-Json -AsHashtable
    foreach($context in @('Video','Subtitle Grid')) {
        if(!$fastJumpHotkeyConfig.ContainsKey($context)) {$fastJumpHotkeyConfig[$context]=@{}}
        $fastJumpHotkeyConfig[$context]['video/frame/next/large']=@('Alt-Right')
        $fastJumpHotkeyConfig[$context]['video/frame/prev/large']=@('Alt-Left')
        $fastJumpHotkeyConfig[$context]['video/frame/next']=@('Right')
        $fastJumpHotkeyConfig[$context]['video/frame/prev']=@('Left')
    }
    $fastJumpHotkeyConfig | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
}
function FastJump-Hotkeys {
    $fastJumpHotkeyConfig=Get-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Raw | ConvertFrom-Json -AsHashtable
    foreach($context in @('Video','Subtitle Grid')) {
        foreach($pair in @(@('video/frame/next/large','Alt-Right'),@('video/frame/prev/large','Alt-Left'),@('video/frame/next','Right'),@('video/frame/prev','Left'))) {
            if(!$fastJumpHotkeyConfig.ContainsKey($context) -or !$fastJumpHotkeyConfig[$context].ContainsKey($pair[0]) -or (@($fastJumpHotkeyConfig[$context][$pair[0]]) -join ',') -cne $pair[1]) {throw 'Actual persisted fast-jump hotkeys differ from independent bundled default literals.'}
        }
    }
}
function FastJump-Case([string] $Id,$State) {
    if($Id -cnotmatch '^FastJump[A-Za-z0-9]+$' -or $Id -cin $script:fastJumpCases) {throw 'Fast jump case IDs must be unique and report safe.'}
    $script:fastJumpCases += $Id
    Preferences-Evidence $Id $State
}
function FastJump-Owner($State) {
    return [ordered]@{snapshot=(Backup-Snapshot $State);committed_revision=$State.committed_revision;styles=$State.styles;attachments=$State.attachments;event_times=$State.event_times;script_info=$State.script_info;project_references=$State.project_references} | ConvertTo-Json -Depth 40 -Compress
}
function FastJump-Unchanged($State,[string] $Baseline) {
    if((FastJump-Owner $State) -cne $Baseline) {throw 'Fast jump changed complete owner source/events/styles/attachments/history/revisions/selection/IDs/drafts/caret.'}
}
function FastJump-Menu([string] $Target,[string] $Menu='videoMenu') {
    Click $Menu
    $null=Wait-State {param($s) $null -ne $s.targets.$Target}
    Click $Target
}
function FastJump-Page {
    $null=Open-Preferences
    Click 'page:video'
    return Ensure-Target 'fastJumpStepSpinner'
}
function FastJump-Options($State,[int] $Expected) {
    if($null -eq $State.options.fast_jump_step -or $State.options.fast_jump_step -ne $Expected) {throw 'Live fast jump option differs from independent literal.'}
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json
    if($config.Video.Slider.'Fast Jump Step' -isnot [long] -or $config.Video.Slider.'Fast Jump Step' -ne $Expected) {throw 'Immediately persisted fast jump option differs from independent literal.'}
}
function FastJump-Apply([int] $Value,[switch] $OK) {
    $null=FastJump-Page
    Text 'fastJumpStepSpinner' ([string]$Value)
    $null=Wait-State {param($s) $s.fields.fast_jump_step.text -ceq [string]$Value -and $s.fields.fast_jump_step.valid}
    if($OK) {Click 'accept';$s=Wait-State {param($s) !$s.open -and $s.options.fast_jump_step -eq $Value}}
    else {Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.fast_jump_step -eq $Value};Click 'cancel';$s=Wait-State {param($s) !$s.open}}
    FastJump-Options $s $Value
    FastJump-Unchanged $s $script:fastJumpOwner
    return $s
}
function FastJump-Frame([int] $Expected) {
    $s=Wait-State {param($s) $s.video.loaded -and !$s.video.opening -and $s.video.frame -eq $Expected -and $s.video.requested -eq $Expected -and $s.video.drawn -and !$s.video.pending -and $s.video.phase -eq 0}
    FastJump-Unchanged $s $script:fastJumpOwner
    return $s
}
function FastJump-Navigate([string] $Target,[int] $Expected,[string] $Key='') {
    $before=Wait-State {param($s) !$s.open -and !$s.audio_playback.starting -and !$s.audio_playback.playing}
    $audioId=$before.audio_playback.id
    if($Key) {if($Target -ceq 'grid') {Click 'gridRow0'} else {Click $Target};Key $Target $Key} else {FastJump-Menu $Target}
    $s=FastJump-Frame $Expected
    if($s.audio_playback.id -ne $audioId -or $s.audio_playback.starting -or $s.audio_playback.playing) {throw 'Large navigation incorrectly dispatched single-frame audio audition.'}
    return $s
}
function FastJump-Dummy([string] $Fps) {
    FastJump-Menu 'dummyOpen'
    $null=Wait-State {param($s) $s.video.dummy_open}
    foreach($entry in @(@('dummyWidth','317'),@('dummyHeight','239'),@('dummyFps',$Fps),@('dummyFrames','73'))) {Text $entry[0] $entry[1]}
    Click 'dummyaccept'
    $null=Wait-State {param($s) $s.video.loaded -and !$s.video.opening -and !$s.video.dummy_open -and $s.video.frames -eq 73 -and $s.video.drawn -and !$s.video.pending}
    FastJump-Menu 'videoJump'
    $null=Wait-State {param($s) $s.video.jump_open -and $s.targets.jumpFrame}
    Text 'jumpFrame' '0';Click 'jumpAccept'
    return Wait-State {param($s) !$s.video.jump_open -and $s.video.frame -eq 0 -and $s.video.requested -eq 0 -and $s.video.drawn -and !$s.video.pending}
}
function FastJump-Capture([string] $Id,[string] $Target='videoDisplay') {
    $before=Wait-State {param($s) $s.geometry_ready}
    $title=[string]$before.targets.$Target.window_title
    $done=$before.captureDone;$triggers=$before.capture_native.triggers;$keyUps=$before.capture_native.key_ups
    Key $Target 'F10'
    $s=Wait-State {param($s) $s.captureDone -eq ($done+1) -and $s.capture_native.triggers -eq ($triggers+1) -and $s.capture_native.key_ups -gt $keyUps -and $s.capture_native.title -ceq $title -and $s.capture_native.source -ceq 'direct2d-final-composition'}
    FastJump-Unchanged $s $script:fastJumpOwner
    $image='preferences-'+$s.captureDone+'.bmp'
    $pixels=[IO.File]::ReadAllBytes((Join-Path $outputPath $image))
    if($pixels.Length -lt 54 -or $pixels[0] -ne 66 -or $pixels[1] -ne 77) {throw 'Fast jump native final renderer did not produce BMP evidence.'}
    $width=[BitConverter]::ToInt32($pixels,18);$height=[Math]::Abs([BitConverter]::ToInt32($pixels,22))
    if($width -ne $s.capture_native.width -or $height -ne $s.capture_native.height -or $width -le 0 -or $height -le 0 -or [BitConverter]::ToUInt16($pixels,28) -ne 32 -or $pixels.Length -ne (54+[int64]$width*$height*4)) {throw 'Native capture dimensions/format/bytes differ from the actual rendered texture.'}
    $colors=[Collections.Generic.HashSet[uint32]]::new()
    for($i=54;$i -lt $pixels.Length -and $colors.Count -lt 2;$i+=4) {$null=$colors.Add([BitConverter]::ToUInt32($pixels,$i))}
    if($colors.Count -lt 2) {throw 'Fast jump capture contains no usable surface content.'}
    $result.screenshots += [ordered]@{case=$Id;image=$image;state=(Preferences-EvidenceFile $Id);width=$width;height=$height;source=$s.capture_native.source;window_title=$title}
    return $s
}
function Run-FastJump {
    $script:fastJumpCases=@();$result.screenshots=@()
    FastJump-Hotkeys
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    if($s.video.loaded -or $s.fast_jump_commands.next_enabled -or $s.fast_jump_commands.prev_enabled) {throw 'Large jump must be disabled without a ready video.'}
    $unloaded=FastJump-Owner $s
    Click 'grid';Key 'grid' 'Alt+Right';Key 'grid' 'Alt+Left'
    $s=Wait-State {param($s) !$s.video.loaded}
    FastJump-Unchanged $s $unloaded
    FastJump-Case 'FastJumpUnloadedCommandsDisabledAndHotkeysDoNothing' $s
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath));Click 'fileAccept'
    $null=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 4}
    $null=FastJump-Dummy '29.97'
    FastJump-Menu 'fastJumpAudioBlank' 'audioMenu'
    $null=Wait-State {param($s) $s.audio_playback.loaded -and !$s.audio_playback.opening}
    $s=Wait-State {param($s) $s.targets.defaultConfigFence}
    $fences=$s.default_config_fences;Click 'defaultConfigFence'
    $null=Wait-State {param($s) $s.default_config_fences -eq ($fences+1)}
    $body='{\i1}Fast jump Ω😀 café العربية\N第二行{\i0}'
    Text 'body' $body
    $s=Wait-State {param($s) $s.modified -and $s.can_undo -and $s.owner_fields.body -ceq $body}
    Text 'start' '0:00:01.37';Text 'end' '0:00:04.29';Text 'actor' 'Pending actor Ω';Text 'effect' 'Pending effect é';Text 'layer' '-';Text 'margin' 'oops'
    Click 'body';Key 'body' 'Ctrl+Home';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.margin -ceq 'oops' -and ($s.body_caret -join ',') -ceq '0,0,0,3'}
    $expected=@(Get-Content 'tests/smoke/fixtures/gacui/translation-assistant.ass.in' | Where-Object {$_ -match '^(Dialogue|Comment):'})
    $expected[0]='Dialogue: 2,0:00:01.00,0:00:03.00,Default,Actor A,10,20,30,fx,'+$body
    if(($s.events -join "`n") -cne ($expected -join "`n")) {throw 'Complex committed complete ASS differs from independent event literals.'}
    $script:fastJumpExpected=$expected;$script:fastJumpOwner=FastJump-Owner $s
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath 'fast-jump-apply-before-config.json'),$store)
    $s=FastJump-Page
    FastJump-Options $s 10;FastJump-Unchanged $s $script:fastJumpOwner
    $f=$s.fields.fast_jump_step
    if($f.text -cne '10' -or $f.minimum -ne 0 -or $f.maximum -ne 2147483647 -or $f.step -ne 1 -or !$f.valid -or !$f.up -or !$f.down) {throw 'Actual fast jump spinner must expose inclusive 0..INT_MAX with unit preference steps.'}
    $s=Capture-Layout $s
    $result.screenshots += [ordered]@{case='FastJumpNativeSpinnerAndComplexOwner';image='preferences-'+$s.captureDone+'.bmp';state=(Preferences-EvidenceFile 'FastJumpNativeSpinnerAndComplexOwner')}
    FastJump-Case 'FastJumpNativeSpinnerAndComplexOwner' $s
    foreach($entry in @(@('Negative','-1'),@('AboveMaximum','2147483648'),@('NonNumeric','oopsΩ'),@('Fraction','1.5'),@('Overflow','9223372036854775808'))) {
        Text 'fastJumpStepSpinner' $entry[1]
        $s=Wait-State {param($s) $s.fields.fast_jump_step.text -ceq $entry[1] -and !$s.fields.fast_jump_step.valid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
        if($s.fields.fast_jump_step.up -or $s.fields.fast_jump_step.down) {throw 'Invalid fast jump retained enabled spinner arrows.'}
        Click 'apply';Key 'fastJumpStepSpinner' 'Enter'
        $s=Wait-State {param($s) $s.open -and $s.fields.fast_jump_step.text -ceq $entry[1]}
        FastJump-Options $s 10;FastJump-Unchanged $s $script:fastJumpOwner
        if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Invalid fast jump changed complete persisted configuration.'}
        FastJump-Case ('FastJumpReject'+$entry[0]) $s
    }
    Text 'fastJumpStepSpinner' '0';Key 'fastJumpStepSpinner' 'Down'
    $s=Wait-State {param($s) $s.fields.fast_jump_step.text -ceq '0' -and $s.fields.fast_jump_step.valid}
    if($s.fields.fast_jump_step.down -or !$s.fields.fast_jump_step.up) {throw 'Zero endpoint spinner arrows differ.'}
    Click 'fastJumpUp';$null=Wait-State {param($s) $s.fields.fast_jump_step.text -ceq '1'}
    Text 'fastJumpStepSpinner' '2147483647';Key 'fastJumpStepSpinner' 'Up'
    $s=Wait-State {param($s) $s.fields.fast_jump_step.text -ceq '2147483647' -and $s.fields.fast_jump_step.valid}
    if($s.fields.fast_jump_step.up -or !$s.fields.fast_jump_step.down) {throw 'INT_MAX endpoint spinner arrows differ.'}
    Click 'fastJumpDown';$s=Wait-State {param($s) $s.fields.fast_jump_step.text -ceq '2147483646'}
    FastJump-Case 'FastJumpNativeSpinnerInclusiveEndpointsAndButtons' $s
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    FastJump-Unchanged $s $script:fastJumpOwner;FastJump-Options $s 10
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Cancel changed complete persisted configuration.'}
    FastJump-Case 'FastJumpCancelPreservesCompleteConfigAndDraft' $s
    $s=FastJump-Apply 7
    $applyStore=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath 'fast-jump-apply-after-config.json'),$applyStore)
    $changes=Preferences-ConfigDiff $store $applyStore
    $changes | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'fast-jump-apply-config-diff.json') -Encoding utf8NoBOM
    if($changes.Count -ne 1 -or $changes[0].path -cne '/Video/Slider/Fast Jump Step' -or $changes[0].before_value -ne 10 -or $changes[0].after_value -ne 7) {throw 'Apply must persist exactly Video/Slider/Fast Jump Step.'}
    FastJump-Case 'FastJumpApplyChangesExactlyOneKeyAndPreservesOwner' $s
    $s=FastJump-Navigate 'fastJumpNext' 7;$s=FastJump-Navigate 'fastJumpPrev' 0
    FastJump-Case 'FastJumpAppliedStepDrivesBothNativeMenuDirections' $s
    $s=FastJump-Navigate 'videoDisplay' 7 'Alt+Right'
    $beforeDiscard=FastJump-Owner $s | ConvertFrom-Json -AsHashtable
    $beforeDiscard.snapshot=$beforeDiscard.snapshot | ConvertFrom-Json -AsHashtable
    foreach($key in @('draft','owner_fields','time_fields')) {$null=$beforeDiscard.snapshot.Remove($key)}
    Click 'discardDraft';$s=Wait-State {param($s) !$s.draft}
    $afterDiscard=FastJump-Owner $s | ConvertFrom-Json -AsHashtable
    $afterDiscard.snapshot=$afterDiscard.snapshot | ConvertFrom-Json -AsHashtable
    foreach($key in @('draft','owner_fields','time_fields')) {$null=$afterDiscard.snapshot.Remove($key)}
    if(($beforeDiscard | ConvertTo-Json -Depth 40 -Compress) -cne ($afterDiscard | ConvertTo-Json -Depth 40 -Compress) -or
        $s.owner_fields.start -cne '0:00:01.00' -or $s.owner_fields.end -cne '0:00:03.00' -or $s.owner_fields.actor -cne 'Actor A' -or
        $s.owner_fields.effect -cne 'fx' -or $s.owner_fields.layer -cne '2' -or $s.owner_fields.margin -cne '10') {throw 'Explicit Discard must retire only pending metadata/timing and preserve complete committed document/caret/history.'}
    $script:fastJumpOwner=FastJump-Owner $s
    $s=FastJump-Navigate 'grid' 14 'Alt+Right';$s=FastJump-Navigate 'grid' 7 'Alt+Left'
    $s=FastJump-Capture 'FastJumpVideoAndGridHotkeysUseAppliedStep'
    FastJump-Case 'FastJumpVideoAndGridHotkeysUseAppliedStep' $s
    foreach($frame in @(14,21,28,35,42,49,56,63,70,72,72)) {$s=FastJump-Navigate 'fastJumpNext' $frame}
    foreach($frame in @(65,58,51,44,37,30,23,16,9,2,0,0)) {$s=FastJump-Navigate 'fastJumpPrev' $frame}
    FastJump-Case 'FastJumpBothSourceEndpointsClampAndRemainNoOp' $s
    $before=$s.audio_playback.id
    Click 'videoDisplay';Key 'videoDisplay' 'Right';$s=Wait-State {param($s) $s.video.frame -eq 1 -and $s.video.requested -eq 1 -and $s.video.drawn -and !$s.video.pending -and $s.audio_playback.id -gt $before}
    FastJump-Unchanged $s $script:fastJumpOwner
    $expectedEnd=[int64][Math]::Ceiling(33.0*$s.audio_playback.rate/1000.0)
    if($s.audio_playback.first -ne 0 -or $s.audio_playback.end -ne $expectedEnd) {throw 'Ordinary first-frame audition must retain the independent 0..33 ms range for 29.97 fps.'}
    FastJump-Menu 'fastJumpAudioStop' 'audioMenu'
    $s=Wait-State {param($s) !$s.audio_playback.playing -and !$s.audio_playback.starting}
    FastJump-Case 'FastJumpOrdinaryNextStillStepsOneFrameAndAuditions' $s
    $s=FastJump-Apply 0
    $s=FastJump-Navigate 'fastJumpNext' 1;$s=FastJump-Navigate 'videoDisplay' 1 'Alt+Left'
    FastJump-Case 'FastJumpZeroPreferenceMakesBothDirectionsNoOp' $s
    $s=FastJump-Apply 2147483647
    $s=FastJump-Navigate 'fastJumpNext' 72;$s=FastJump-Navigate 'fastJumpPrev' 0
    FastJump-Case 'FastJumpIntMaxPreferenceClampsWithoutOverflow' $s
    $s=FastJump-Apply 11 -OK
    $s=FastJump-Navigate 'fastJumpNext' 11
    FastJump-Case 'FastJumpOKImmediatelyDrivesExistingVideo' $s
    $s=FastJump-Page
    if($s.fields.fast_jump_step.text -cne '11') {throw 'Reopen retained cancelled or stale fast jump value.'}
    $generation=$s.generation;Text 'fastJumpStepSpinner' '19'
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm}
    if($s.fields.fast_jump_step.text -cne '19' -or $s.generation -ne $generation -or !$s.fields.apply_enabled) {throw 'Restore No lost pending spinner value or reopened Preferences.'}
    FastJump-Options $s 11;FastJump-Unchanged $s $script:fastJumpOwner
    FastJump-Case 'FastJumpRestoreNoPreservesDraftAndOwner' $s
    $beforeRestore=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath 'fast-jump-restore-before-config.json'),$beforeRestore)
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled -and $s.fields.fast_jump_step.text -ceq '10'}
    FastJump-Options $s 10;FastJump-Unchanged $s $script:fastJumpOwner
    $afterRestore=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    [IO.File]::WriteAllText((Join-Path $outputPath 'fast-jump-restore-after-config.json'),$afterRestore)
    if((Without-LiveOptions $afterRestore) -cne (Without-LiveOptions $beforeRestore)) {throw 'Restore changed unrelated configuration.'}
    FastJump-Hotkeys
    FastJump-Case 'FastJumpRestoreYesPersistsLiteralDefaultWithExactScope' $s
    Click 'cancel';$null=Wait-State {param($s) !$s.open}
    $s=FastJump-Navigate 'fastJumpNext' 21;$s=FastJump-Navigate 'videoDisplay' 11 'Alt+Left'
    FastJump-Case 'FastJumpRestoreThenCancelUsesDefaultInRealNavigation' $s
    FastJump-Menu 'fastJumpAudioClose' 'audioMenu';$null=Wait-State {param($s) !$s.audio_playback.loaded}
    $stableMediaOwner=(FastJump-Owner $s) | ConvertFrom-Json -AsHashtable
    $null=$stableMediaOwner.Remove('script_info');$null=$stableMediaOwner.Remove('project_references')
    $s=FastJump-Dummy '1'
    $afterMediaOwner=(FastJump-Owner $s) | ConvertFrom-Json -AsHashtable
    $null=$afterMediaOwner.Remove('script_info');$null=$afterMediaOwner.Remove('project_references')
    if(($stableMediaOwner | ConvertTo-Json -Depth 40 -Compress) -cne ($afterMediaOwner | ConvertTo-Json -Depth 40 -Compress) -or ($s.events -join "`n") -cne ($script:fastJumpExpected -join "`n")) {throw 'Changing only the dummy media source altered complete owner content/drafts/caret/history.'}
    $script:fastJumpOwner=FastJump-Owner $s
    foreach($entry in @(@('Forward','Alt+Right',10),@('Backward','Alt+Left',-10))) {
        Click 'videoPlay';$s=Wait-State {param($s) $s.video.phase -eq 3 -and $s.video.drawn}
        if(!$s.fast_jump_commands.next_enabled -or !$s.fast_jump_commands.prev_enabled) {throw 'Large jump commands must remain enabled during coordinated playback.'}
        Click 'videoDisplay';$sequence=$s.fast_jump_native.sequence;Key 'videoDisplay' $entry[1]
        $s=Wait-State {param($s) $s.fast_jump_native.sequence -eq ($sequence+1) -and $s.video.phase -eq 3 -and $s.video.drawn -and !$s.video.pending}
        $n=$s.fast_jump_native
        $expectedFrame=[int][Math]::Clamp(([int64]$n.before_frame+[int]$entry[2]),0,72)
        if($n.source -cne 'native-shortcut-manager-forward' -or !$n.handled -or $n.before_phase -ne 3 -or $n.after_phase -notin @(1,3) -or $n.after_frame -ne $expectedFrame -or $s.video.frame -ne $expectedFrame -or $s.video.requested -ne $expectedFrame -or $n.chord -cne $entry[1].Replace('+','-')) {throw 'Playing fast jump did not re-anchor active playback exactly from the synchronously observed native shortcut anchor.'}
        FastJump-Unchanged $s $script:fastJumpOwner
        FastJump-Case ('FastJumpPlaying'+$entry[0]+'ReanchorsExactNativeSeek') $s
        Click 'videoStop';$s=Wait-State {param($s) $s.video.phase -eq 0 -and $s.video.drawn -and !$s.video.pending}
        FastJump-Unchanged $s $script:fastJumpOwner
    }
    $s=FastJump-Capture 'FastJumpCompleteFinalDocumentAndHistory'
    if(($s.events -join "`n") -cne ($script:fastJumpExpected -join "`n")) {throw 'Final complete ASS changed through navigation.'}
    FastJump-Case 'FastJumpCompleteFinalDocumentAndHistory' $s
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Fast jump fixture did not complete normal exit.'}
    $final=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($final -join "`n") -cne ($script:fastJumpExpected -join "`n")) {throw 'Saved final ASS differs from independently specified complete events.'}
    if($script:fastJumpCases.Count -ne 23 -or @($script:fastJumpCases | Sort-Object -Unique).Count -ne 23 -or $result.assertions.Count -ne 23) {throw 'Fast jump report omitted or duplicated a planned case.'}
    $result.case_ids=$script:fastJumpCases;$result.case_count=23;$result.expected_case_count=23
    $result.status='passed';$result.normal_exit=$true
}
