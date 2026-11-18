if ($AudioParameters) {
    $generator=Get-Content -LiteralPath 'tests/smoke/gacui_audio_playback_preferences_http_scenario.ps1' -Raw
    $generator=$generator.Substring(0,$generator.IndexOf('function AudioPlayback-Page')).Replace('if ($AudioPlayback)', 'if ($AudioParameters)')
    Invoke-Expression $generator
    $resource=Join-Path $outputPath 'media-fixture'
    New-Item -ItemType Directory -Path $resource -Force | Out-Null
    $header=@(Get-Content 'tests/smoke/fixtures/gacui/preferences.ass.in' | Where-Object {$_ -notmatch '^(Dialogue|Comment):'})
    $script:audioParametersEvents=@(
        'Dialogue: 3,0:00:01.00,0:00:55.00,Default,Actor Ω,12,23,34,fx-é,{\i1}Stereo audition Ω😀 é العربية{\i0}\Nsecond line',
        'Comment: 7,0:00:02.00,0:00:05.50,Default,Comment,1,2,3,kara,{\k22}Comment overlap',
        'Dialogue: 2,0:00:56.00,0:00:57.00,Default,Tail,4,5,6,fx,{\pos(100,200)}Tail 😀')
    [IO.File]::WriteAllLines((Join-Path $resource 'input.ass'),@($header)+$script:audioParametersEvents,[Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllLines((Join-Path $outputPath 'input.ass'),@($header)+$script:audioParametersEvents,[Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $resource 'keyframes.txt'),"# keyframe format v1`nfps 25`n25`n75`n125`n")
    $start=[Diagnostics.ProcessStartInfo]::new((Get-Command ffmpeg -ErrorAction Stop).Source)
    $start.WorkingDirectory=$resource;$start.UseShellExecute=$false;$start.CreateNoWindow=$true;$start.RedirectStandardError=$true;$start.RedirectStandardOutput=$true
    foreach($arg in @('-nostdin','-y','-f','lavfi','-i','aevalsrc=0.62*sin(2*PI*440*t)+0.12*sin(2*PI*2300*t)|0.27*sin(2*PI*1800*t)-0.18*sin(2*PI*440*t):s=48000:d=60','-c:a','pcm_f32le','stereo.wav')) {$start.ArgumentList.Add($arg)}
    $media=[Diagnostics.Process]::new();$media.StartInfo=$start
    try {
        if(!$media.Start()) {throw 'Could not generate representative stereo PCM.'}
        $stderr=$media.StandardError.ReadToEndAsync();$stdout=$media.StandardOutput.ReadToEndAsync()
        if(!$media.WaitForExit(30000)) {$media.Kill($true);$null=$media.WaitForExit(3000);throw 'Stereo fixture generation exceeded its finite deadline.'}
        [IO.File]::WriteAllText((Join-Path $outputPath 'stereo-fixture-generation.log'),$stderr.GetAwaiter().GetResult())
        if($media.ExitCode -ne 0) {throw 'Stereo fixture generation failed.'}
    } finally {$media.Dispose()}
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    if(!$config.ContainsKey('Timing')) {$config.Timing=@{}}
    $config.Timing['Default Duration']=3000
    if(!$config.Audio.ContainsKey('Lead')) {$config.Audio.Lead=@{}}
    $config.Audio.Lead.IN=137;$config.Audio.Lead.OUT=350
    if(!$config.Audio.ContainsKey('Display')) {$config.Audio.Display=@{}}
    $config.Audio.Display['Waveform Style']=0
    if(!$config.Audio.Display.ContainsKey('Draw')) {$config.Audio.Display.Draw=@{}}
    $config.Audio.Display.Draw['Keyframes in Dialogue Mode']=$true
    if(!$config.Audio.ContainsKey('Renderer')) {$config.Audio.Renderer=@{}}
    if(!$config.Audio.Renderer.ContainsKey('Spectrum')) {$config.Audio.Renderer.Spectrum=@{}}
    foreach($pair in @(@('Quality',1),@('Input Format',0),@('Computation Mode',0),@('Mono Mix Mode',0),@('FreqCurve',2))) {$config.Audio.Renderer.Spectrum[$pair[0]]=$pair[1]}
    $config.Audio['Next Line on Commit']=$false
    if(!$config.Audio.ContainsKey('Auto')) {$config.Audio.Auto=@{}}
    $config.Audio.Auto.Commit=$false
    $config.Audio.Spectrum=$false
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}
$script:audioParametersTimingControls=@('audioDefaultDuration','audioLeadIn','audioLeadOut')
$script:audioParametersRendererControls=@('audioWaveformStyle','spectrumQuality','spectrumInputFormat','spectrumComputationMode','spectrumMonoMixMode','spectrumFreqCurve')
function AudioParameters-Case([string]$Id,$State,$Raw=$null) {
    if($Id -cnotmatch '^AudioParameters[A-Za-z0-9]+$' -or $Id -cin $script:audioParametersCases) {throw 'Audio parameter case IDs must be unique and report safe.'}
    $script:audioParametersCases += $Id
    $State | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ($Id+'.json')) -Encoding utf8NoBOM
    if($null -ne $Raw) {$Raw | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ($Id+'Data.json')) -Encoding utf8NoBOM}
    $result.assertions += $Id
}
function AudioParameters-Page {
    $readiness=@{}
    $before=Wait-State {
        param($s)
        if($s.open -or !$s.geometry_ready -or !$s.commands_ready) {return $false}
        $tree=(Request 'Controls') | ConvertFrom-Json
        $windows=@($tree.MainWindow)+@($tree.SubWindows)+@($tree.Popups)
        $progress=@($windows | Where-Object {$_ -and $_.title -ceq 'Automation' -and $_.windowId -and $_.composition})
        $readiness.windows=@($windows | Where-Object {$_} | Select-Object windowId,title)
        $readiness.native_automation_progress_count=$progress.Count
        $readiness.toolbar_before=$s.preferences_entry.toolbar_before
        $readiness.toolbar_clicked=$s.preferences_entry.toolbar_clicked
        return $progress.Count -eq 0
    }
    $s=Open-Preferences
    if($s.preferences_entry.toolbar_before -ne ($before.preferences_entry.toolbar_before+1) -or $s.preferences_entry.toolbar_clicked -ne ($before.preferences_entry.toolbar_clicked+1)) {throw 'One actual Preferences toolbar click did not deliver exactly one native BeforeClicked and Clicked event.'}
    $readiness.after_toolbar_before=$s.preferences_entry.toolbar_before
    $readiness.after_toolbar_clicked=$s.preferences_entry.toolbar_clicked
    $readiness | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath ('AudioParametersNativePreferencesReadiness'+$script:requestNumber+'.json')) -Encoding utf8NoBOM
    Click 'page:audio'
    return Wait-State {param($s) $s.open -and $s.layout_ready -and $s.targets.audioDefaultDuration -and $s.targets.audioDialogueKeyframes}
}
function AudioParameters-Value($s,[string]$Name) {return @($s.previews | Where-Object name -ceq $Name)[0].value}
function AudioParameters-Set([object[]]$Values) {
    $s=Wait-State {param($s) $s.open}
    for($i=0;$i -lt 3;$i++) {
        $name=$script:audioParametersTimingControls[$i];$desired=[string]$Values[$i]
        if((AudioParameters-Value $s $name) -cne $desired) {$null=Ensure-Target $name;Text $name $desired;$s=Wait-State {param($s) (AudioParameters-Value $s $name) -ceq $desired}}
    }
    if(((AudioParameters-Value $s 'audioDialogueKeyframes') -ceq 'true') -ne [bool]$Values[3]) {$null=Ensure-Target 'audioDialogueKeyframes';Click 'audioDialogueKeyframes';$s=Wait-State {param($s) ((AudioParameters-Value $s 'audioDialogueKeyframes') -ceq 'true') -eq [bool]$Values[3]}}
    if($s.spectrum_cache_available) {
        foreach($i in @(4,5,6,7,8,9)) {
            $name=$script:audioParametersRendererControls[$i-4];$desired=[string]$Values[$i]
            if((AudioParameters-Value $s $name) -ceq $desired) {continue}
            $dependency=$(if($i -eq 8){'spectrumInputFormat'}elseif($i -eq 9){'spectrumComputationMode'}else{$null})
            $dependencyValue=$null
            if(!$s.fields.audio_parameters.$name.enabled) {
                if(!$dependency) {throw 'A supported independent renderer enum is unexpectedly disabled.'}
                $dependencyValue=AudioParameters-Value $s $dependency
                $null=Ensure-Target $dependency;Media-Choice $dependency 1;$s=Wait-State {param($s) $s.fields.audio_parameters.$name.enabled}
            }
            $null=Ensure-Target $name;Media-Choice $name ([int]$Values[$i]);$s=Wait-State {param($s) (AudioParameters-Value $s $name) -ceq $desired}
            if($null -ne $dependencyValue) {$null=Ensure-Target $dependency;Media-Choice $dependency ([int]$dependencyValue);$s=Wait-State {param($s) (AudioParameters-Value $s $dependency) -ceq $dependencyValue}}
        }
    }
    return $s
}
function AudioParameters-Values($s,[object[]]$Expected,[switch]$Disk) {
    $actual=@($s.options.audio_parameters_values)
    if($actual.Count -ne 10 -or ($actual -join ',') -cne ($Expected -join ',')) {throw 'Complete ten active values differ from the independent oracle.'}
    if($Disk) {
        $config=Read-SharedText (Join-Path $outputPath 'profile/user/config.json') | ConvertFrom-Json -AsHashtable
        for($i=0;$i -lt 10;$i++) {
            $node=$config
            foreach($segment in $script:audioParametersKeys[$i].Split('/')) {if(!$node.ContainsKey($segment)) {throw 'Expected persisted audio parameter is missing.'};$node=$node[$segment]}
            if($node -cne $Expected[$i]) {throw 'One persisted audio parameter differs from independent oracle.'}
        }
    }
}
function AudioParameters-Owner($s) {return [ordered]@{owner=(Autosave-Snapshot $s);styles=$s.styles;attachments=$s.attachments;event_times=$s.event_times;hotkeys=$s.hotkey_map} | ConvertTo-Json -Depth 40 -Compress}
function AudioParameters-Unchanged($s,[string]$Expected) {if((AudioParameters-Owner $s) -cne $Expected) {throw 'Audio preferences changed complete committed document, pending metadata, caret, selection, history, references or hotkeys.'}}
function AudioParameters-Frame {
    return Wait-State {param($s) $s.audio_display.frame -and !$s.audio_display.frame.pending -and $s.audio_display.frame.drawn -eq $s.audio_display.frame.revision -and $s.audio_display.frame.tiles -gt 0 -and $s.audio_display.frame.payload_bytes -gt 0 -and $s.audio_display.frame.frame_analysis -eq $s.audio_display.frame.analysis -and $s.audio_display.frame.frame_provider -eq $s.audio_display.frame.provider -and $s.audio_display.frame.payload_current -and $s.audio_display.frame.request -eq $s.audio_display.frame.content_request -and $s.audio_display.frame.source -eq $s.audio_display.frame.content_source -and $s.audio_display.frame.cache_bytes -le $s.audio_display.frame.cache_budget}
}
function AudioParameters-PopupCaption([string]$Caption,[switch]$MainWindow,[switch]$Hover) {
    $resolved=@{}
    $null=Wait-State {
        param($s)
        $tree=(Request 'Controls') | ConvertFrom-Json
        if($tree.WindowManagement -cne 'MultiWindow') {throw 'Nested Audio Timing requires actual native multi-window controls.'}
        $matches=[Collections.Generic.List[object]]::new()
        foreach($window in $(if($MainWindow){@($tree.MainWindow)}else{@($tree.Popups)+@($tree.SubWindows)})) {
            if(!$window -or (!$MainWindow -and $window.title -cne '') -or !$window.windowId -or !$window.composition) {continue}
            $pending=[Collections.Generic.Stack[object]]::new();$pending.Push($window.composition)
            while($pending.Count) {
                $node=$pending.Pop()
                if($node.elementText -ceq $Caption -and $node.bounds.x2 -gt $node.bounds.x1 -and $node.bounds.y2 -gt $node.bounds.y1) {$matches.Add([ordered]@{window_id=[string]$window.windowId;caption=$Caption;bounds=$node.bounds})}
                foreach($child in $node.children) {$pending.Push($child)}
            }
        }
        if($matches.Count -gt 1) {throw 'Native Audio submenu caption is ambiguous across actual popup controls.'}
        if($matches.Count -eq 0) {return $false}
        $resolved.target=$matches[0];return $true
    }
    $target=$resolved.target;$b=$target.bounds
    $x=[int][Math]::Floor(($b.x1+$b.x2)/2);$y=[int][Math]::Floor(($b.y1+$b.y2)/2)
    $target | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath ('AudioParametersNativeMenuInput'+$script:requestNumber+'.json')) -Encoding utf8NoBOM
    $inputCommand=if($Hover){"!MouseMove:$x,$y"}else{"!LeftClick:$x,$y"}
    $null=Request 'IO' $target.window_id $inputCommand
}
function AudioParameters-PixelDifference($Before,$After,[string]$Id) {
    $first=[IO.File]::ReadAllBytes((Join-Path $outputPath ('audio-display-'+$Before.captureDone+'.rgba')))
    $last=[IO.File]::ReadAllBytes((Join-Path $outputPath ('audio-display-'+$After.captureDone+'.rgba')))
    if($first.Length -ne $last.Length -or $last.Length -ne [int64]$After.audio_display.frame.surface_width*$After.audio_display.frame.surface_height*4) {throw 'Measured native waveform surfaces have incompatible geometry.'}
    $beforeFrame=$Before.audio_display.frame;$afterFrame=$After.audio_display.frame
    if(($Before.audio_display.start,$Before.audio_display.end,$beforeFrame.x,$beforeFrame.y,$beforeFrame.width,$beforeFrame.height | ConvertTo-Json -Compress) -cne ($After.audio_display.start,$After.audio_display.end,$afterFrame.x,$afterFrame.y,$afterFrame.width,$afterFrame.height | ConvertTo-Json -Compress) -or ($beforeFrame.cursor | ConvertTo-Json -Compress) -cne ($afterFrame.cursor | ConvertTo-Json -Compress)) {throw 'Waveform pixel comparison requires the same actual viewport/content rectangle and cursor.'}
    $changed=0;$surfaceWidth=[int]$afterFrame.surface_width
    $left=[int][Math]::Ceiling($afterFrame.x);$right=[int][Math]::Floor($afterFrame.x+$afterFrame.width)
    $top=[int][Math]::Ceiling($afterFrame.y);$bottom=[int][Math]::Floor($afterFrame.y+$afterFrame.height)
    for($y=$top;$y -lt $bottom;$y++) {for($x=$left;$x -lt $right;$x++) {$i=4*($y*$surfaceWidth+$x);if($first[$i] -ne $last[$i] -or $first[$i+1] -ne $last[$i+1] -or $first[$i+2] -ne $last[$i+2]) {$changed++}}}

    if($changed -lt 64) {throw 'Waveform style changed metadata without a representative actual rendered RGB effect.'}
    [ordered]@{before_capture=$Before.captureDone;after_capture=$After.captureDone;changed_rgb_pixels=$changed;content_rectangle=@($left,$top,$right,$bottom);measured_content_pixels=($right-$left)*($bottom-$top);surface_pixels=$last.Length/4} | ConvertTo-Json | Set-Content (Join-Path $outputPath ($Id+'Pixels.json')) -Encoding utf8NoBOM
}
function AudioParameters-RenderApply([object[]]$Values,[string]$Id) {
    $before=AudioParameters-Frame;$owner=AudioParameters-Owner $before
    $null=AudioParameters-Page;$null=AudioParameters-Set $Values;Click 'apply'
    $s=Wait-State {param($s) !$s.fields.apply_enabled};AudioParameters-Values $s $Values -Disk;AudioParameters-Unchanged $s $owner
    Click 'cancel';$s=AudioParameters-Frame;AudioParameters-Unchanged $s $owner
    if($s.advanced_media_runtime.audio_generation -ne $before.advanced_media_runtime.audio_generation -or $s.audio_factory.source_creations -ne $before.audio_factory.source_creations -or $s.audio_factory.player_creations -ne $before.audio_factory.player_creations) {throw 'Display analysis preference replaced the actual decoder/player lifetime.'}
    if($s.audio_display.frame.static_revision -le $before.audio_display.frame.static_revision) {throw 'New renderer settings did not invalidate the actual renderer generation.'}
    if($Id -match 'Quality|StereoFloatMix|Int16Input') {if($s.audio_display.frame.analysis -le $before.audio_display.frame.analysis) {throw 'Changed actual analysis settings did not invalidate the content worker generation.'}}
    if($Id -match 'Waveform') {if($s.audio_display.frame.analysis -ne $before.audio_display.frame.analysis) {throw 'Presentation-only waveform preferences recreated worker analysis.'}}
    $s=CommandsBar-Capture $Id 'audioDisplay';AudioParameters-Case $Id $s @($before.audio_display.frame,$s.audio_display.frame)
    return $s
}
function Run-AudioParameters {
    $result.screenshots=@();$script:audioParametersCases=@()
    $script:audioParametersKeys=@('Timing/Default Duration','Audio/Lead/IN','Audio/Lead/OUT','Audio/Display/Draw/Keyframes in Dialogue Mode','Audio/Display/Waveform Style','Audio/Renderer/Spectrum/Quality','Audio/Renderer/Spectrum/Input Format','Audio/Renderer/Spectrum/Computation Mode','Audio/Renderer/Spectrum/Mono Mix Mode','Audio/Renderer/Spectrum/FreqCurve')
    $initial=@(3000,137,350,$true,0,1,0,0,0,2);$changed=@(4111,211,433,$false,1,3,1,1,2,4)
    $s=Wait-State {param($s) !$s.open -and $s.commands_ready -and $s.geometry_ready}
    if(!$s.spectrum_cache_available) {throw 'AudioParameters representative renderer trial requires the native Skia audio capability; unsupported controls are covered by the generic capability oracle.'}
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading};Text 'fileName' (Join-Path $outputPath 'media-fixture/input.ass');Click 'fileAccept'
    $s=Wait-State {param($s) !$s.file_open -and !$s.loading -and $s.events.Count -eq 3}
    if(($s.events -join "`n") -cne ($script:audioParametersEvents -join "`n")) {throw 'Representative complex Unicode source differs before trial.'}
    Text 'body' '{\b1}Committed complex Ω😀 é العربية{\b0}\Nkept body';$s=Wait-State {param($s) $s.modified};$committed=@($s.events)
    Text 'start' '0:01:05.00';Text 'actor' 'Pending actor Ω😀';Text 'effect' 'Pending effect é'
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.start -ceq '0:01:05.00' -and $s.owner_fields.end -ceq '0:00:55.00' -and $s.owner_fields.actor -ceq 'Pending actor Ω😀' -and $s.owner_fields.effect -ceq 'Pending effect é' -and ($s.events -join "`n") -ceq ($committed -join "`n")};$owner=AudioParameters-Owner $s
    $before=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $s=AudioParameters-Page;AudioParameters-Values $s $initial
    $s=CommandsBar-Capture 'AudioParametersActualNativePage' 'audioDefaultDuration';AudioParameters-Case 'AudioParametersActualNativePage' $s
    foreach($i in @(24,25,26)) {
        $name=$script:audioParametersTimingControls[$i-24];$null=Ensure-Target $name
        foreach($partition in @(@('Minimum','0',$true),@('Maximum','36000',$true),@('BelowMinimum','-1',$false),@('AboveMaximum','36001',$false),@('Empty','',$false),@('NonInteger','3.5',$false),@('NonNumeric','duration',$false))) {
            Text $name $partition[1];if(!$partition[2]) {Key $name 'Enter'}
            $s=Wait-State {param($s) (AudioParameters-Value $s $name) -ceq $partition[1] -and $s.fields.audio_parameters.$name.valid -eq $partition[2]}
            if($partition[0] -ceq 'Minimum' -and (!$s.fields.audio_parameters.$name.up -or $s.fields.audio_parameters.$name.down)) {throw 'Minimum endpoint native step buttons differ.'}
            if($partition[0] -ceq 'Maximum' -and ($s.fields.audio_parameters.$name.up -or !$s.fields.audio_parameters.$name.down)) {throw 'Maximum endpoint native step buttons differ.'}
            if($s.fields.audio_parameters.$name.minimum -ne 0 -or $s.fields.audio_parameters.$name.maximum -ne 36000) {throw 'Actual timing spinner has wrong bounds.'}
            if(!$partition[2]) {if($s.fields.apply_enabled -or $s.fields.accept_enabled) {throw 'Invalid timing parameter can commit.'};Click 'apply';Click 'accept';$s=Wait-State {param($s) $s.open};if((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $before) {throw 'Invalid spinner wrote configuration.'}}
            AudioParameters-Unchanged $s $owner
            AudioParameters-Case ('AudioParametersNumeric'+$i+$partition[0]) $s @{input=$partition[1];valid=$partition[2]}
        }
        Text $name ([string]$initial[$i-24])
    }
    $null=AudioParameters-Set $changed;Click 'cancel';$s=Wait-State {param($s) !$s.open};AudioParameters-Values $s $initial;AudioParameters-Unchanged $s $owner
    if((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $before) {throw 'Cancel changed exact original configuration bytes.'}
    AudioParameters-Case 'AudioParametersCancelExactBytesAndCompleteOwner' $s
    $null=AudioParameters-Page;$null=AudioParameters-Set $changed;Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled};AudioParameters-Values $s $changed -Disk;AudioParameters-Unchanged $s $owner
    $diff=Preferences-ConfigDiff $before (Read-SharedText (Join-Path $outputPath 'profile/user/config.json'))
    $allowed=@($script:audioParametersKeys | ForEach-Object {'/'+$_})
    if($diff.Count -ne 10 -or @($diff | Where-Object path -cnotin $allowed).Count) {throw 'Apply must change exactly ten approved keys and no other supported/unrelated scope.'}
    AudioParameters-Case 'AudioParametersApplyExactlyTenKeysPreservesOwner' $s $diff
    Click 'cancel';$null=Wait-State {param($s) !$s.open};Click 'discardDraft';$null=Wait-State {param($s) !$s.draft}
    $s=CommandsBar-Restart 'parameters-applied';AudioParameters-Values $s $changed -Disk;AudioParameters-Case 'AudioParametersApplyFreshProcessPersistsTenKeys' $s
    $null=AudioParameters-Page
    if($s.spectrum_cache_available) {
        foreach($entry in @(@('audioWaveformStyle',2),@('spectrumQuality',4),@('spectrumInputFormat',2),@('spectrumComputationMode',2),@('spectrumMonoMixMode',3),@('spectrumFreqCurve',5))) {
            if((Wait-State {param($s) $s.open}).fields.audio_parameters.($entry[0]).items.Count -ne $entry[1]) {throw 'Native enum menu differs from exact approved choice count.'}
            for($index=0;$index -lt $entry[1];$index++) {if($entry[0] -ceq 'spectrumMonoMixMode') {$null=Ensure-Target 'spectrumInputFormat';Media-Choice 'spectrumInputFormat' 1};if($entry[0] -ceq 'spectrumFreqCurve') {$null=Ensure-Target 'spectrumComputationMode';Media-Choice 'spectrumComputationMode' 1};$null=Ensure-Target $entry[0];Media-Choice $entry[0] $index;$s=Wait-State {param($s) $s.open};AudioParameters-Case ('AudioParametersEnum'+$entry[0].Substring(12)+'Choice'+$index) $s}
        }
        $null=Ensure-Target 'spectrumFreqCurve';$s=CommandsBar-Capture 'AudioParametersRendererChoicesNativePage' 'spectrumFreqCurve';$s | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'AudioParametersRendererChoicesNativePage.json') -Encoding utf8NoBOM
        $null=Ensure-Target 'spectrumMonoMixMode';Media-Choice 'spectrumMonoMixMode' 2;$null=Ensure-Target 'spectrumInputFormat';Media-Choice 'spectrumInputFormat' 0
        $s=Wait-State {param($s) !$s.fields.audio_parameters.spectrumMonoMixMode.enabled}
        if((AudioParameters-Value $s 'spectrumMonoMixMode') -cne '2') {throw 'Disabling s16 mix discarded the pending selected choice.'}
        $null=Ensure-Target 'spectrumInputFormat';Media-Choice 'spectrumInputFormat' 1;$s=Wait-State {param($s) $s.fields.audio_parameters.spectrumMonoMixMode.enabled}
        if((AudioParameters-Value $s 'spectrumMonoMixMode') -cne '2') {throw 'Reenabling float mix lost pending choice.'}
        $null=Ensure-Target 'spectrumFreqCurve';Media-Choice 'spectrumFreqCurve' 4;$null=Ensure-Target 'spectrumComputationMode';Media-Choice 'spectrumComputationMode' 0
        $s=Wait-State {param($s) !$s.fields.audio_parameters.spectrumFreqCurve.enabled}
        if((AudioParameters-Value $s 'spectrumFreqCurve') -cne '4') {throw 'Linear mode discarded pending frequency choice.'}
        AudioParameters-Case 'AudioParametersDependencyDisableRetainsPendingChoices' $s
    }
    $null=AudioParameters-Set $changed;Text 'audioDefaultDuration' '4123';Click 'accept';$s=Wait-State {param($s) !$s.open};$changed[0]=4123;AudioParameters-Values $s $changed -Disk
    $s=CommandsBar-Restart 'parameters-ok';AudioParameters-Values $s $changed -Disk;AudioParameters-Case 'AudioParametersOkFreshProcessPersistsTenKeys' $s
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading};Text 'fileName' (Join-Path $outputPath 'media-fixture/input.ass');Click 'fileAccept';$null=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open}
    $s=AudioPlayback-OpenMedia 'audioMenu' 'audioOpen' 'media-fixture/stereo.wav'
    if($s.audio_playback.rate -ne 48000 -or $s.audio_playback.samples -ne 2880000 -or $s.audio_factory.source_creations -ne 1) {throw 'Real asymmetric stereo source did not load expected sixty-second PCM.'}
    $null=AudioPlayback-OpenMedia 'videoMenu' 'videoOpen' 'media.mkv'
    AudioPlayback-Menu 'videoMenu' 'keyframesOpen';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading};Text 'fileName' (Join-Path $outputPath 'media-fixture/keyframes.txt');Click 'fileAccept';$null=Wait-State {param($s) !$s.file_open}
    if($s.spectrum_cache_available) {
        $s=AudioParameters-Frame
        $wave=$s.audio_display.frame
        if(!$wave.draw_average -or $wave.rendered_keyframes -ne 0 -or $wave.keyframes.Count -ne 0) {throw 'Applied waveform/keyframe settings did not reach actual frame.'}
        $values=@($changed);$values[4]=0;$values[3]=$true
        $s=AudioParameters-RenderApply $values 'AudioParametersWaveformPeakAndKeyframeOverlay';$peakCapture=$s
        if($s.audio_display.frame.draw_average -or $s.audio_display.frame.rendered_keyframes -ne 3 -or ($s.audio_display.frame.keyframes -join ',') -cne '1000,3000,5000') {throw 'Native keyframe overlay or waveform peak-only frame differs from literal expected times.'}
        $values[4]=1;$s=AudioParameters-RenderApply $values 'AudioParametersWaveformAverageRenderedPixels'
        if(!$s.audio_display.frame.draw_average) {throw 'Actual waveform did not enable average shading.'}
        AudioParameters-PixelDifference $peakCapture $s 'AudioParametersWaveformAverageRenderedPixels'
        Click 'audioSpectrum';$s=AudioParameters-Frame;$previous=$s.audio_display.frame
        foreach($quality in @(0,1,2,3)) {
            $values[5]=$quality;$s=AudioParameters-RenderApply $values ('AudioParametersQuality'+$quality+'EffectiveFft')
            $sizes=@(8,9,9,9,10,11);$effective=$quality+$(if($s.accelerated_fft){2}else{0});$bins=1 -shl $sizes[$effective]
            if($s.audio_display.frame.bins -ne $bins) {throw 'Actual content request FFT derivation differs from independent accelerated/fallback quality mapping.'}
        }
        $values[6]=0;$s=AudioParameters-RenderApply $values 'AudioParametersInt16InputActualPayload'
        if($s.audio_display.frame.payload_digest -ceq $previous.payload_digest) {throw 'Switching float stereo analysis to int16 mono did not change actual worker payload.'};$previous=$s.audio_display.frame;$values[6]=1
        foreach($mix in @(0,1,2)) {
            $values[8]=$mix;$s=AudioParameters-RenderApply $values ('AudioParametersStereoFloatMix'+$mix+'ActualPayload')
            if($s.audio_display.frame.payload_digest -ceq $previous.payload_digest) {throw 'Representative stereo mix did not change actual worker power payload.'};$previous=$s.audio_display.frame
        }
        $values[7]=0;$s=AudioParameters-RenderApply $values 'AudioParametersLinearBandMappingActualPayload';$linear=$s.audio_display.frame
        $values[7]=1;$values[9]=0;$s=AudioParameters-RenderApply $values 'AudioParametersFrequencyCurveLowActualPayload'
        if($s.audio_display.frame.bands_digest -ceq $linear.bands_digest) {throw 'Frequency computation mode did not change actual band mapping.'}
        $frequency=$s.audio_display.frame;$values[9]=4;$s=AudioParameters-RenderApply $values 'AudioParametersFrequencyCurveHighActualPayload'
        if($s.audio_display.frame.bands_digest -ceq $frequency.bands_digest) {throw 'Frequency preset did not change actual native band mapping.'}
        Click 'audioPlay';$playing=Wait-State {param($s) $s.audio_playback.playing -and $s.audio_playback.current -gt 48000}
        $committedPlaying=@($playing.events);Text 'start' '0:01:05.00';Text 'actor' 'Playing pending actor Ω😀';$playing=Wait-State {param($s) $s.draft -and $s.audio_playback.playing -and $s.owner_fields.start -ceq '0:01:05.00' -and $s.owner_fields.end -ceq '0:00:55.00' -and $s.owner_fields.actor -ceq 'Playing pending actor Ω😀' -and ($s.events -join "`n") -ceq ($committedPlaying -join "`n")};$owner=AudioParameters-Owner $playing
        $null=AudioParameters-Page;$values[5]=0;$null=AudioParameters-Set $values;Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.audio_playback.playing -and $s.audio_playback.id -eq $playing.audio_playback.id -and $s.audio_playback.current -gt $playing.audio_playback.current}
        AudioParameters-Unchanged $s $owner
        if($s.audio_factory.source_creations -ne $playing.audio_factory.source_creations -or $s.audio_factory.player_creations -ne $playing.audio_factory.player_creations -or $s.advanced_media_runtime.audio_generation -ne $playing.advanced_media_runtime.audio_generation) {throw 'Apply replaced actual playing decoder/player identity.'}
        Click 'cancel';$s=AudioParameters-Frame;AudioParameters-Case 'AudioParametersApplyWhilePlayingRetainsIdentitiesAndPendingDraft' $s @($playing,$s)
        Click 'audioStop';$null=Wait-State {param($s) !$s.audio_playback.playing};Click 'discardDraft';$null=Wait-State {param($s) !$s.draft}
    }
    $s=Wait-State {param($s) !$s.open};$original=@($s.events);$times=@($s.event_times)
    Click 'audioLeadInCommand';$s=Wait-State {param($s) $s.draft -and $s.time_fields.start -ceq '0:00:00.79'}
    Click 'audioLeadOutCommand';$s=Wait-State {param($s) $s.time_fields.end -ceq '0:00:55.43'};Click 'audioCommit';$s=Wait-State {param($s) !$s.draft -and $s.event_times[0][0] -eq 789 -and $s.event_times[0][1] -eq 55433};$leadApplied=$s
    Click 'undo';$s=Wait-State {param($s) ($s.events -join "`n") -ceq ($original -join "`n")}
    AudioParameters-Case 'AudioParametersSelectedLeadCommandsIndependentMillisecondsUndoCompleteEvents' $s @{before_times=$times;actual_applied=$leadApplied;restored=$s;expected_interval=@(789,55433)}
    Click 'grid';$null=Wait-State {param($s) $s.focus.grid};Key 'grid' 'Home';$s=Wait-State {param($s) $s.active -eq 0};$original=@($s.events)
    Click 'audioMenu';AudioParameters-PopupCaption 'Timing' -Hover;AudioParameters-PopupCaption 'Commit and reset next timing';$s=Wait-State {param($s) $s.active -eq 1 -and $s.draft -and $s.events.Count -eq 3}
    if($s.time_fields.start -cne '0:00:55.00' -or $s.time_fields.end -cne '0:00:59.12') {throw 'Native default timing navigation did not use independent previous-end plus configured default duration.'}
    Click 'audioCommit';$s=Wait-State {param($s) !$s.draft -and $s.event_times[1][0] -eq 55000 -and $s.event_times[1][1] -eq 59123};$navigationApplied=$s
    Click 'undo';$s=Wait-State {param($s) ($s.events -join "`n") -ceq ($original -join "`n")}
    AudioParameters-Case 'AudioParametersNativeDefaultDurationNavigationUndoCompleteEvents' $s @{actual_applied=$navigationApplied;restored=$s;expected_interval=@(55000,59123)}
    Click 'grid';$null=Wait-State {param($s) $s.focus.grid};Key 'grid' 'End';$s=Wait-State {param($s) $s.active -eq 2};AudioParameters-PopupCaption 'Subtitle' -MainWindow;AudioParameters-PopupCaption 'Insert (after)'
    $s=Wait-State {param($s) $s.active -eq 3 -and $s.events.Count -eq 4}
    if($s.event_times[3][0] -ne 57000 -or $s.event_times[3][1] -ne 61123) {throw 'Native InsertAfter did not consume configured duration for independent appended interval.'}
    $insertApplied=$s
    Click 'undo';$s=Wait-State {param($s) $s.events.Count -eq 3}
    if(($s.events -join "`n") -cne ($original -join "`n")) {throw 'Undo failed to restore every original event after native duration insertion.'}
    AudioParameters-Case 'AudioParametersNativeInsertDefaultDurationUndoCompleteEvents' $s @{actual_applied=$insertApplied;restored=$s;expected_interval=@(57000,61123)}
    AudioPlayback-Menu 'audioMenu' 'audioClose';$null=Wait-State {param($s) !$s.audio_playback.loaded}
    $s=AudioParameters-Page;$scope=Without-LiveOptions (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -EditorPalette;Text 'audioDefaultDuration' '4888';$generation=$s.generation
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo';$s=Wait-State {param($s) !$s.confirm}
    if($s.generation -ne $generation -or (AudioParameters-Value $s 'audioDefaultDuration') -cne '4888') {throw 'Restore No changed pending timing or generation.'}
    AudioParameters-Case 'AudioParametersRestoreNoPreservesPendingDraft' $s
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes';$s=Wait-State {param($s) !$s.confirm -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled}
    $defaults=@(3000,100,350,$true,0,1,0,0,0,2);AudioParameters-Values $s $defaults -Disk;$raw=Disk-Defaults
    if((Without-LiveOptions $raw -EditorPalette) -cne $scope) {throw 'Restore exceeded complete supported editable scope.'}
    AudioParameters-Case 'AudioParametersRestoreYesFullScopeImmediateDefaults' $s
    Click 'cancel';$s=CommandsBar-Restart 'parameters-restored';AudioParameters-Values $s $defaults -Disk;AudioParameters-Case 'AudioParametersRestoreFreshProcessDefaults' $s
    CommandsBar-Finish;Hotkeys-ArchiveProcess 'parameters-before-unknown';$session.Dispose()
    $config=Read-SharedText (Join-Path $outputPath 'profile/user/config.json') | ConvertFrom-Json -AsHashtable
    $config.Audio.Display.Skia.Enabled=$true
    $config.Audio.Display['Waveform Style']=9
    foreach($key in @('Quality','Input Format','Computation Mode','Mono Mix Mode','FreqCurve')) {$config.Audio.Renderer.Spectrum[$key]=9}
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $script:session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready};$s=AudioParameters-Page
    foreach($name in $script:audioParametersRendererControls) {if((AudioParameters-Value $s $name) -cne '-1' -or $s.fields.audio_parameters.$name.selected -ne -1 -or $s.fields.audio_parameters.$name.text -cne '9') {throw 'Unknown legacy enum raw value was normalized on dialog read.'}}
    AudioParameters-Values $s @(3000,100,350,$true,9,9,9,9,9,9) -Disk
    $unknownBefore=$s;$unknownConfigBefore=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    Text 'audioDefaultDuration' '3001';$null=Wait-State {param($s) (AudioParameters-Value $s 'audioDefaultDuration') -ceq '3001' -and $s.fields.apply_enabled};Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.audio_parameters_values[0] -eq 3001}
    AudioParameters-Values $s @(3001,100,350,$true,9,9,9,9,9,9) -Disk
    $unknownDiff=@(Preferences-ConfigDiff $unknownConfigBefore (Read-SharedText (Join-Path $outputPath 'profile/user/config.json')))
    if($unknownDiff.Count -ne 1 -or $unknownDiff[0].path -cne '/Timing/Default Duration') {throw 'Unrelated numeric Apply normalized an unknown enum or changed collateral configuration.'}
    AudioParameters-Case 'AudioParametersUnknownEnumRawPreservedByUnrelatedApply' $s @{before=$unknownBefore;after=$s;unknown_raw_value=9;native_selected_index=-1;native_text='9';configuration_diff=$unknownDiff}
    Click 'cancel';$null=Wait-State {param($s) !$s.open};CommandsBar-Finish
    foreach($capture in $result.screenshots) {if(!(Test-Path -LiteralPath (Join-Path $outputPath $capture.image)) -or !(Test-Path -LiteralPath (Join-Path $outputPath $capture.state))) {throw 'Final native screenshot manifest references a missing image or exact state artifact.'}}
    $result.case_ids=@($script:audioParametersCases);$result.case_count=$script:audioParametersCases.Count;$result.expected_case_count=66
    $result.status='passed';$result.normal_exit=$true
}
