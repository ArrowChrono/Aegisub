if ($ScriptResolution) {
    [IO.File]::WriteAllText((Join-Path $outputPath 'script-resolution-mode.txt'),'native Script Resolution preferences and real video workflow')
    $seed=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/script-resolution.ass.in'))
    $fixtures=@{
        'resolution-input.ass'=$seed
        'resolution-same.ass'=$seed.Replace('PlayResX: 320','PlayResX: 960').Replace('PlayResY: 240','PlayResY: 360')
        'resolution-multiple.ass'=$seed.Replace('PlayResX: 320','PlayResX: 1920').Replace('PlayResY: 240','PlayResY: 720')
        'resolution-same-aspect.ass'=$seed.Replace('PlayResX: 320','PlayResX: 480').Replace('PlayResY: 240','PlayResY: 180')
        'resolution-no-layout.ass'=($seed -replace '(?m)^LayoutRes[XY]:[^\r\n]*\r?\n','')
        'resolution-intentional.ass'=$seed.Replace('LayoutResX: 320','LayoutResX: 960').Replace('LayoutResY: 240','LayoutResY: 360')
    }
    foreach($name in $fixtures.Keys) {[IO.File]::WriteAllText((Join-Path $outputPath $name),$fixtures[$name])}
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    if(!$config.ContainsKey('Video')) {$config.Video=@{}}
    $config.Video.Provider='ffmpegsource';$config.Video['Open Audio']=$false;$config.Video['Script Resolution Mismatch']=1
    $config.Subtitle['Default Resolution']=@{Auto=$true;Width=1280;Height=720}
    if(!$config.ContainsKey('App')) {$config.App=@{}}
    if(!$config.App.ContainsKey('Auto')) {$config.App.Auto=@{}}
    $config.App.Auto['Load Linked Files']=0;$config.App.Auto.Save=$false;$config.App.Auto.Backup=$false;$config.App.Auto['Save on Every Change']=$false
    if(!$config.ContainsKey('Path')) {$config.Path=@{}}
    if(!$config.Path.ContainsKey('Last')) {$config.Path.Last=@{}}
    $config.Path.Last.Video=$outputPath
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $start=[Diagnostics.ProcessStartInfo]::new((Get-Command ffmpeg -ErrorAction Stop).Source)
    $start.WorkingDirectory=$outputPath;$start.UseShellExecute=$false;$start.CreateNoWindow=$true
    $start.RedirectStandardError=$true;$start.RedirectStandardOutput=$true
    foreach($arg in @('-nostdin','-y','-f','lavfi','-i','testsrc2=size=960x360:rate=30000/1001','-frames:v','73','-an','-c:v','ffv1','-colorspace','smpte170m','-color_range','tv','resolution-video.mkv')) {$start.ArgumentList.Add($arg)}
    $media=[Diagnostics.Process]::new();$media.StartInfo=$start
    try {
        if(!$media.Start()) {throw 'Could not generate representative real Script Resolution video.'}
        $stderr=$media.StandardError.ReadToEndAsync();$stdout=$media.StandardOutput.ReadToEndAsync()
        if(!$media.WaitForExit(30000)) {$media.Kill($true);$null=$media.WaitForExit(3000);throw 'Script Resolution media generation exceeded 30 seconds.'}
        [IO.File]::WriteAllText((Join-Path $outputPath 'ffmpeg-resolution-fixture.log'),$stderr.GetAwaiter().GetResult())
        if($media.ExitCode -ne 0) {throw 'Script Resolution media generation failed.'}
    } finally {$media.Dispose()}
    Copy-Item -LiteralPath (Join-Path $outputPath 'resolution-video.mkv') -Destination (Join-Path $outputPath 'resolution-race.mkv')
    [ordered]@{video='resolution-video.mkv';codec='ffv1';width=960;height=360;frames=73;rate_numerator=30000;rate_denominator=1001;color_space='smpte170m';color_range='tv';source='testsrc2';audio=$false} | ConvertTo-Json | Set-Content (Join-Path $outputPath 'script-resolution-media-oracle.json') -Encoding utf8NoBOM
}
function Resolution-Case([string] $Id,$State) {
    if($Id -cnotmatch '^ScriptResolution[A-Za-z0-9]+$' -or $Id -cin $script:resolutionCases) {throw 'Resolution case IDs must be unique and report safe.'}
    $script:resolutionCases += $Id
    Preferences-Evidence $Id $State
}
function Resolution-Owner($State) {
    return [ordered]@{snapshot=(Backup-Snapshot $State);committed_revision=$State.committed_revision;styles=$State.styles;attachments=$State.attachments;event_times=$State.event_times;script_info=$State.script_info;script_info_entries=$State.script_info_entries;project_references=$State.project_references} | ConvertTo-Json -Depth 40 -Compress
}
function Resolution-Unchanged($State,[string] $Expected) {
    if((Resolution-Owner $State) -cne $Expected) {throw 'Resolution preference operation changed complete document/events/styles/attachments/history/revisions/selection/IDs/drafts/caret/script headers or project references.'}
}
function Resolution-NoCommit($Before,$After) {
    foreach($name in @('revision','committed_revision','modified','can_undo','can_redo')) {
        if($null -eq $Before.$name -or $null -eq $After.$name -or $After.$name -ne $Before.$name) {throw ('Resolution no-op created a document/history change: '+$name)}
    }
}
function Resolution-Content($State) {
    return [ordered]@{events=$State.events;styles=$State.styles;attachments=$State.attachments;event_times=$State.event_times;script_info_entries=$State.script_info_entries} | ConvertTo-Json -Depth 20 -Compress
}
function Resolution-Header($State,[string] $Name,[int] $Expected) {
    $matches=@($State.script_info_entries | Where-Object {$_ -clike ($Name+': *')})
    if($matches.Count -ne 1 -or $matches[0] -cne ($Name+': '+$Expected)) {throw ('Exact Script Info header differs: '+$Name)}
}
function Resolution-Size($State,[int] $Width,[int] $Height,[int] $LayoutWidth=$Width,[int] $LayoutHeight=$Height) {
    Resolution-Header $State 'PlayResX' $Width;Resolution-Header $State 'PlayResY' $Height
    Resolution-Header $State 'LayoutResX' $LayoutWidth;Resolution-Header $State 'LayoutResY' $LayoutHeight
}
function Resolution-Page {
    $null=Open-Preferences;Click 'page:video'
    return Ensure-Target 'scriptResolutionMismatch'
}
function Resolution-Value($State,[string] $Name) {return @($State.previews | Where-Object name -ceq $Name)[0].value}
function Resolution-Form([bool] $Auto,[int] $Width,[int] $Height,[int] $Mode) {
    $s=Wait-State {param($s) $s.open}
    $changeWidth=$s.fields.script_resolution_width.text -cne [string]$Width
    $changeHeight=$s.fields.script_resolution_height.text -cne [string]$Height
    if(($changeWidth -or $changeHeight) -and (Resolution-Value $s 'scriptResolutionAuto') -ceq 'true') {Click 'scriptResolutionAuto';$s=Wait-State {param($s) $s.fields.script_resolution_width.enabled}}
    if($changeWidth) {Text 'scriptResolutionWidthSpinner' ([string]$Width)}
    if($changeHeight) {Text 'scriptResolutionHeightSpinner' ([string]$Height)}
    $index=@{0=0;1=1;2=3;3=2}[$Mode]
    if((Resolution-Value $s 'scriptResolutionMismatch') -cne [string]$index) {Media-Choice 'scriptResolutionMismatch' $index}
    $s=Wait-State {param($s) $s.fields.script_resolution_width.text -ceq [string]$Width -and $s.fields.script_resolution_height.text -ceq [string]$Height}
    if(((Resolution-Value $s 'scriptResolutionAuto') -ceq 'true') -ne $Auto) {Click 'scriptResolutionAuto'}
    return Wait-State {param($s) (Resolution-Value $s 'scriptResolutionAuto') -ceq $Auto.ToString().ToLowerInvariant() -and $s.fields.script_resolution_width.text -ceq [string]$Width -and $s.fields.script_resolution_height.text -ceq [string]$Height -and $s.fields.script_resolution_width.enabled -eq !$Auto -and $s.fields.script_resolution_height.enabled -eq !$Auto}
}
function Resolution-Options($State,[bool] $Auto,[int] $Width,[int] $Height,[int] $Mode) {
    if($State.options.script_resolution_auto -ne $Auto -or $State.options.script_resolution_width -ne $Width -or $State.options.script_resolution_height -ne $Height -or $State.options.script_resolution_mismatch -ne $Mode) {throw 'Live resolution options differ from independent literal values.'}
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json
    $r=$config.Subtitle.'Default Resolution'
    if($r.Auto -isnot [bool] -or $r.Auto -ne $Auto -or $r.Width -isnot [long] -or $r.Width -ne $Width -or $r.Height -isnot [long] -or $r.Height -ne $Height -or $config.Video.'Script Resolution Mismatch' -isnot [long] -or $config.Video.'Script Resolution Mismatch' -ne $Mode) {throw 'Persisted resolution option types or values differ from independent literals.'}
}
function Resolution-Apply([bool] $Auto,[int] $Width,[int] $Height,[int] $Mode,[switch] $OK) {
    $before=Wait-State {param($s) !$s.open -and $s.owner_enabled};$owner=Resolution-Owner $before
    if($before.options.script_resolution_auto -eq $Auto -and $before.options.script_resolution_width -eq $Width -and $before.options.script_resolution_height -eq $Height -and $before.options.script_resolution_mismatch -eq $Mode) {Resolution-Options $before $Auto $Width $Height $Mode;return $before}
    $null=Resolution-Page;$null=Resolution-Form $Auto $Width $Height $Mode
    if($OK) {Click 'accept';$s=Wait-State {param($s) !$s.open}}
    else {Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled};Click 'cancel';$s=Wait-State {param($s) !$s.open}}
    Resolution-Options $s $Auto $Width $Height $Mode;Resolution-Unchanged $s $owner
    return $s
}
function Resolution-Menu([string] $Target) {
    Click 'videoMenu';$null=Wait-State {param($s) $s.targets.$Target};Click $Target
}
function Resolution-CloseVideo {
    $s=Wait-State {param($s) !$s.open -and !$s.resolution_choice.open -and !$s.confirm}
    if($s.video.loaded) {Resolution-Menu 'videoClose';$null=Wait-State {param($s) !$s.video.loaded}}
}
function Resolution-Load([string] $Name='resolution-input.ass') {
    Resolution-CloseVideo
    $before=Wait-State {param($s) !$s.video.loaded -and !$s.file_open -and !$s.loading}
    $revision=$before.revision;$activeEvents=$before.source_events[1]
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath($Name,$outputPath));Click 'fileAccept'
    $s=Wait-State {param($s) !$s.file_open -and ($s.confirm -or (!$s.loading -and $s.source -ceq $Name))}
    if($s.confirm) {Click 'confirmNo'}
    $s=Wait-State {param($s) !$s.confirm -and !$s.loading -and $s.owner_enabled -and $s.source -ceq $Name -and $s.revision -gt $revision -and $s.source_events[1] -gt $activeEvents -and !$s.modified -and !$s.draft -and $s.events.Count -eq 4}
    Resolution-Oracle $s 'Original'
    return $s
}
function Resolution-NewReady($State) {
    return !$State.confirm -and !$State.source -and !$State.draft -and !$State.modified -and !$State.can_undo -and !$State.can_redo -and
        $State.events.Count -eq 1 -and $State.events[0] -ceq 'Dialogue: 0,0:00:00.00,0:00:05.00,Default,,0,0,0,,' -and
        $State.owner_fields.body -ceq '' -and $State.owner_fields.start -ceq '0:00:00.00' -and $State.owner_fields.end -ceq '0:00:05.00' -and
        $State.owner_fields.actor -ceq '' -and $State.owner_fields.effect -ceq '' -and $State.owner_fields.layer -ceq '0' -and $State.owner_fields.margin -ceq '0' -and
        $State.time_fields.start -ceq '0:00:00.00' -and $State.time_fields.end -ceq '0:00:05.00' -and $State.time_fields.duration -ceq '0:00:05.00' -and
        ($State.body_caret -join ',') -ceq '0,0,0,0'
}
function Resolution-New {
    Resolution-CloseVideo
    $before=Wait-State {param($s) !$s.video.loaded -and !$s.confirm -and !$s.open}
    $revision=$before.revision;$committed=$before.committed_revision;$ids=$before.grid.document_ids -join ','
    Click 'newDocument';$s=Wait-State {param($s) $s.confirm -or $s.revision -gt $revision}
    if($s.confirm) {Click 'confirmNo'}
    return Wait-State {param($s) $s.revision -gt $revision -and $s.committed_revision -gt $committed -and ($s.grid.document_ids -join ',') -cne $ids -and (Resolution-NewReady $s)}
}
function Resolution-VideoFilename([string] $Name) {
    $picker=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    if($null -eq $picker.file_folder -or $picker.file_folder -isnot [string]) {throw 'Video picker must expose its actual folder, including an explicit empty SDK root.'}
    $target=[IO.Path]::GetFullPath($Name,$outputPath);$rawFolder=[string]$picker.file_folder
    $folder=if($rawFolder) {[IO.Path]::GetFullPath($rawFolder)} else {''}
    if(!$folder) {$inputName=$target}
    elseif([string]::Equals($folder.TrimEnd('\','/'),$outputPath.TrimEnd('\','/'),[StringComparison]::OrdinalIgnoreCase)) {$inputName=$Name}
    elseif([string]::Equals($folder,[IO.Path]::GetPathRoot($folder),[StringComparison]::OrdinalIgnoreCase)) {$inputName=$target}
    else {throw 'Video picker folder does not permit the generated artifact basename or a rooted SDK input.'}
    Text 'fileName' $inputName
    $s=Wait-State {param($s) $s.file_active -and !$s.file_loading -and $s.file_text -ceq $inputName -and $s.file_parsed_names.Count -eq 1 -and $s.file_parsed_names[0] -ceq $inputName -and $s.file_accept_enabled -and $s.file_accept_visually_enabled}
    if($s.file_folder -cne $rawFolder) {throw 'Video picker folder changed while preparing a filename.'}
    $resolved=if([IO.Path]::IsPathRooted($inputName)) {[IO.Path]::GetFullPath($inputName)} else {[IO.Path]::GetFullPath($inputName,$folder)}
    if(![string]::Equals($resolved,$target,[StringComparison]::OrdinalIgnoreCase) -or !(Test-Path -LiteralPath $resolved -PathType Leaf)) {throw 'Independent video picker name/folder resolution does not reach generated media.'}
    return $s
}
function Resolution-OpenVideo([string] $ExpectedTitle='') {
    $before=Wait-State {param($s) !$s.video.loaded -and $s.owner_enabled};$generation=$before.video.source_generation
    Resolution-Menu 'videoOpen';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    $picker=Resolution-VideoFilename 'resolution-video.mkv';$acceptBefore=$picker.file_accept_before;$acceptAfter=$picker.file_accept_after;Click 'fileAccept'
    $s=Wait-State {param($s) Resolution-RequireOpenSuccess $s; $s.file_accept_before -eq ($acceptBefore+1) -and $s.file_accept_after -eq ($acceptAfter+1) -and !$s.file_open -and $s.video.source_generation -gt $generation -and ($s.resolution_choice.open -or ($s.video.loaded -and !$s.video.opening -and $s.video.drawn -and !$s.video.pending -and $s.video.subtitles_ready -and !$s.video.subtitles_pending))}
    if($ExpectedTitle) {
        if(!$s.resolution_choice.open -or $s.resolution_choice.title -cne $ExpectedTitle -or $s.owner_enabled) {throw ('Expected native resolution request was not shown: '+$ExpectedTitle)}
    } elseif($s.resolution_choice.open) {throw ('Unexpected native resolution request: '+$s.resolution_choice.title)}
    if($s.video.width -ne 960 -or $s.video.height -ne 360 -or $s.video.frames -ne 73 -or $s.video.provider -cne 'FFmpegSource') {throw 'Actual source differs from independent generated FFV1 dimensions/frame-count/provider oracle.'}
    return $s
}
function Resolution-RequireOpenSuccess($State) {
    if(!$State.video.opening -and $State.video.last_open_status -ge 2) {throw ('Real video open failed before resolution handling: status='+$State.video.last_open_status+'; error='+$State.video.last_open_error+'; factory='+($State.resolution_gate | ConvertTo-Json -Compress))}
}
function Resolution-Ready {
    return Wait-State {param($s) !$s.resolution_choice.open -and !$s.confirm -and $s.owner_enabled -and $s.video.loaded -and !$s.video.opening -and $s.video.drawn -and !$s.video.pending -and $s.video.subtitles_ready -and !$s.video.subtitles_pending}
}
function Resolution-Choose([int] $Index,[int] $Count=4,[switch] $Layout) {
    $s=Wait-State {param($s) $s.resolution_choice.open -and $s.targets.resolutionChoiceList}
    $expected=if($Layout) {@('Set to video resolution','Not now')} elseif($Count -eq 2) {@('Set to video resolution','Resample script')} else {@('Set to video resolution','Resample script (stretch to new aspect ratio)','Resample script (add borders)','Resample script (remove borders)')}
    if(($s.resolution_choice.items -join '|') -cne ($expected -join '|') -or !$s.resolution_choice.accept_enabled) {throw 'Native resolution choices differ from independent shared UX literals.'}
    Key 'resolutionChoiceList' (@('Home')+@('Down')*$Index)
    $null=Wait-State {param($s) $s.resolution_choice.selected -eq $Index};Click 'resolutionChoiceAccept'
    return Resolution-Ready
}
function Resolution-Oracle($State,[string] $Variant) {
    $lines=@(Get-Content 'tests/smoke/fixtures/gacui/script-resolution.ass.in')
    $events=@($lines | Where-Object {$_ -match '^(Dialogue|Comment):'})
    $style=@($lines | Where-Object {$_ -cmatch '^Style:'})[0]
    $changes=switch($Variant) {
        'Original' {$null}
        'Stretch' {@{margins=@('60,120,120','120,180,150','180,240,180','240,300,210');pos='300,120';draw='15 15';small='3 3 l 6 6';size='36';scale='200';outline='3';styleMargins='60,120,120'}}
        'AddBorder' {@{margins=@('270,300,120','300,330,150','330,360,180','360,390,210');pos='390,120';draw='15 15';small='3 3 l 6 6';size='36';scale='100';outline='3';styleMargins='270,300,120'}}
        'RemoveBorder' {@{margins=@('60,120,60','120,180,120','180,240,180','240,300,240');pos='300,60';draw='30 30';small='6 6 l 12 12';size='72';scale='100';outline='6';styleMargins='60,120,60'}}
        'Double' {@{margins=@('40,80,160','80,120,200','120,160,240','160,200,280');pos='200,160';draw='20 20';small='4 4 l 8 8';size='48';scale='100';outline='4';styleMargins='40,80,160'}}
        default {throw 'Unknown independent resolution event oracle.'}
    }
    if($changes) {
        $old=@('20,40,80','40,60,100','60,80,120','80,100,140')
        for($i=0;$i -lt 4;$i++) {$events[$i]=$events[$i].Replace(','+$old[$i]+',',','+$changes.margins[$i]+',')}
        $events[0]=$events[0].Replace('\pos(100,80)','\pos('+$changes.pos+')').Replace('l 10 10','l '+$changes.draw)
        $events[1]=$events[1].Replace('2 2 l 4 4',$changes.small)
        $style='Style: Default,Arial,'+$changes.size+',&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,'+$changes.scale+',100,0,0,1,'+$changes.outline+','+$changes.outline+',2,'+$changes.styleMargins+',1'
    }
    if(($State.events -join "`n") -cne ($events -join "`n") -or ($State.styles -join "`n") -cne $style -or $State.attachments.Count -ne 0 -or ($State.event_times | ConvertTo-Json -Compress) -cne '[[1000,3000],[3000,4000],[4000,6000],[6000,7000]]') {throw ('Complete events/styles/times/attachments differ from independent resolution oracle: '+$Variant)}
    foreach($literal in @('Title: Script Resolution HTTP fixture','ScriptType: v4.00+','WrapStyle: 2','ScaledBorderAndShadow: yes','Original Script: Owner sentinel Ω😀')) {if($literal -cnotin $State.script_info_entries) {throw 'Unrelated Script Info sentinel was lost.'}}
}
function Resolution-History($Before,$After,[string] $Variant) {
    Resolution-Oracle $After $Variant;Resolution-Size $After 960 360
    if(!$After.modified -or !$After.can_undo -or $After.can_redo -or $After.committed_revision -le $Before.committed_revision) {throw 'Resolution update was not a genuine undoable document commit.'}
    if(($After.grid.document_ids -join ',') -cne ($Before.grid.document_ids -join ',') -or $After.active -ne $Before.active -or $After.anchor -ne $Before.anchor -or ($After.selection -join ',') -cne ($Before.selection -join ',')) {throw 'Resolution document commit replaced event identity or selection.'}
    $expected=Resolution-Content $After;$beforeContent=Resolution-Content $Before;$frame=$After.video.frame_revision
    Key 'body' 'Ctrl+Z';$undo=Wait-State {param($s) $s.can_redo -and $s.video.frame_revision -gt $frame -and $s.video.drawn -and !$s.video.pending}
    if((Resolution-Content $undo) -cne $beforeContent -or $undo.can_undo) {throw 'One native Undo did not restore the complete pre-resolution document in one transaction.'}
    $frame=$undo.video.frame_revision;Key 'body' 'Ctrl+Y'
    $redo=Wait-State {param($s) !$s.can_redo -and $s.can_undo -and $s.video.frame_revision -gt $frame -and $s.video.drawn -and !$s.video.pending}
    if((Resolution-Content $redo) -cne $expected) {throw 'One native Redo did not restore exact complete resampled document.'}
    return $redo
}
function Run-ScriptResolution {
    $script:resolutionCases=@();$result.screenshots=@()
    $s=Resolution-Load
    Text 'start' '0:00:01.37';Text 'end' '0:00:04.29';Text 'actor' 'Pending actor Ω😀';Text 'effect' 'Pending effect é';Text 'layer' '-';Text 'margin' 'oops'
    Click 'body';Key 'body' 'Ctrl+Home';Key 'body' @('Shift+Right','Shift+Right','Shift+Right')
    $s=Wait-State {param($s) $s.draft -and $s.owner_fields.margin -ceq 'oops' -and ($s.body_caret -join ',') -ceq '0,0,0,3'}
    $owner=Resolution-Owner $s;$store=Read-SharedText (Join-Path $outputPath 'profile/user/config.json')
    $s=Resolution-Page;Resolution-Options $s $true 1280 720 1
    if($s.fields.script_resolution_width.enabled -or $s.fields.script_resolution_height.enabled) {throw 'Auto must disable both remembered default dimensions.'}
    Click 'scriptResolutionAuto';$s=Wait-State {param($s) $s.fields.script_resolution_width.enabled -and $s.fields.script_resolution_height.enabled}
    foreach($name in @('script_resolution_width','script_resolution_height')) {if($s.fields.$name.minimum -ne 0 -or $s.fields.$name.maximum -ne 2147483647 -or $s.fields.$name.step -ne 1) {throw 'Native resolution dimensions must preserve inclusive 0..INT_MAX and unit steps.'}}
    $s=CommandsBar-Capture 'ScriptResolutionNativeControlsAndPendingOwner' 'scriptResolutionWidthSpinner';Resolution-Unchanged $s $owner
    Resolution-Case 'ScriptResolutionNativeControlsAndPendingOwner' $s
    foreach($entry in @(@('Empty',''),@('Negative','-1'),@('Fraction','1.5'),@('Text','oopsΩ'),@('AboveMaximum','2147483648'),@('Overflow','9223372036854775808'))) {
        foreach($field in @(@('scriptResolutionWidthSpinner','script_resolution_width','1280'),@('scriptResolutionHeightSpinner','script_resolution_height','720'))) {
            Text $field[0] $entry[1];$s=Wait-State {param($s) $s.fields.($field[1]).text -ceq $entry[1] -and !$s.fields.($field[1]).valid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
            Click 'apply';Key $field[0] 'Enter';$s=Wait-State {param($s) $s.open -and $s.fields.($field[1]).text -ceq $entry[1]}
            Resolution-Unchanged $s $owner;Resolution-Options $s $true 1280 720 1
            if((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Invalid resolution dimension altered persisted configuration.'}
            Text $field[0] $field[2]
        }
        Resolution-Case ('ScriptResolutionReject'+$entry[0]+'InBothDimensions') $s
    }
    foreach($field in @(@('scriptResolutionWidthSpinner','script_resolution_width','scriptResolutionWidthUp','scriptResolutionWidthDown'),@('scriptResolutionHeightSpinner','script_resolution_height','scriptResolutionHeightUp','scriptResolutionHeightDown'))) {
        Text $field[0] '0';$s=Wait-State {param($s) $s.fields.($field[1]).text -ceq '0' -and $s.fields.($field[1]).valid}
        if($s.fields.($field[1]).down -or !$s.fields.($field[1]).up) {throw 'Zero boundary arrows differ.'}
        Click $field[2];$null=Wait-State {param($s) $s.fields.($field[1]).text -ceq '1'}
        Text $field[0] '2147483647';$s=Wait-State {param($s) $s.fields.($field[1]).text -ceq '2147483647' -and $s.fields.($field[1]).valid}
        if($s.fields.($field[1]).up -or !$s.fields.($field[1]).down) {throw 'INT_MAX boundary arrows differ.'}
        Click $field[3];$null=Wait-State {param($s) $s.fields.($field[1]).text -ceq '2147483646'}
    }
    Resolution-Case 'ScriptResolutionBothInclusiveEndpointsAndNativeButtons' $s
    Text 'scriptResolutionWidthSpinner' 'oops';Click 'scriptResolutionAuto';$s=Wait-State {param($s) !$s.fields.script_resolution_width.enabled -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled -and $s.fields.script_resolution_width.text -ceq 'oops'}
    Resolution-Unchanged $s $owner;Resolution-Case 'ScriptResolutionAutoRetainsInvalidDraftWithoutBypassingValidation' $s
    Click 'cancel';$s=Wait-State {param($s) !$s.open};Resolution-Unchanged $s $owner
    if((Read-SharedText (Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Cancel altered complete configuration.'}
    Resolution-Case 'ScriptResolutionCancelDiscardsOnlyPreferenceDraft' $s
    $s=Resolution-Apply $false 1024 576 0;Resolution-Unchanged $s $owner
    $after=Read-SharedText (Join-Path $outputPath 'profile/user/config.json');$changes=@(Preferences-ConfigDiff $store $after)
    $expected=@('/Subtitle/Default Resolution/Auto','/Subtitle/Default Resolution/Width','/Subtitle/Default Resolution/Height','/Video/Script Resolution Mismatch')
    if((($changes.path | Sort-Object) -join '|') -cne (($expected | Sort-Object) -join '|')) {throw 'Apply changed other than exactly the four resolution settings.'}
    [IO.File]::WriteAllText((Join-Path $outputPath 'script-resolution-apply-before-config.json'),$store);[IO.File]::WriteAllText((Join-Path $outputPath 'script-resolution-apply-after-config.json'),$after)
    $changes | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'script-resolution-apply-config-diff.json') -Encoding utf8NoBOM
    Resolution-Case 'ScriptResolutionApplyChangesExactlyFourKeysWithoutTouchingPendingOwner' $s
    $s=Resolution-Apply $true 800 600 1 -OK;Resolution-Unchanged $s $owner;Resolution-Case 'ScriptResolutionOKPreservesCurrentDocumentAndRememberedDimensions' $s
    $null=Resolution-Page;$null=Resolution-Form $false 777 555 3
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo';$s=Wait-State {param($s) !$s.confirm}
    if($s.fields.script_resolution_width.text -cne '777' -or $s.fields.script_resolution_height.text -cne '555') {throw 'Restore No discarded pending resolution dimensions.'}
    Resolution-Unchanged $s $owner;Resolution-Options $s $true 800 600 1;Resolution-Case 'ScriptResolutionRestoreNoPreservesDraftAndOwner' $s
    $restoreBefore=Read-SharedText (Join-Path $outputPath 'profile/user/config.json');$generation=$s.generation
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes';$s=Wait-State {param($s) !$s.confirm -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled}
    Resolution-Options $s $true 1280 720 1;Resolution-Unchanged $s $owner
    $restoreAfter=Disk-Defaults
    if((Without-LiveOptions $restoreBefore) -cne (Without-LiveOptions $restoreAfter)) {throw 'Restore changed outside capability-gated editable settings.'}
    [IO.File]::WriteAllText((Join-Path $outputPath 'script-resolution-restore-before-config.json'),$restoreBefore);[IO.File]::WriteAllText((Join-Path $outputPath 'script-resolution-restore-after-config.json'),$restoreAfter)
    Click 'cancel';$s=Wait-State {param($s) !$s.open};Resolution-Unchanged $s $owner;Resolution-Case 'ScriptResolutionRestoreYesPersistsDefaultsAndCancelCannotUndoThem' $s
    $null=Open-Preferences;$null=Linked-Form 0 $false;$null=Autosave-Form $false 60 '?user/autosave';$null=Backup-Form $false '?user/autoback'
    Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and !$s.options.video_open_audio -and $s.options.linked_file_policy -eq 0 -and !$s.options.autosave_enabled -and !$s.options.backup_enabled}
    Resolution-Unchanged $s $owner;Click 'cancel';$null=Wait-State {param($s) !$s.open}
    Click 'discardDraft';$null=Wait-State {param($s) !$s.draft}
    $null=Resolution-Apply $false 1024 576 0;$s=Resolution-New;Resolution-Size $s 1024 576
    Resolution-Case 'ScriptResolutionAutoOffDimensionsTakeEffectOnlyOnNextNew' $s
    $null=Resolution-Apply $false 1024 576 3;$null=Resolution-Load
    Resolution-Menu 'videoOpen';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    $picker=Resolution-VideoFilename 'resolution-race.mkv';$acceptBefore=$picker.file_accept_before;$acceptAfter=$picker.file_accept_after;Click 'fileAccept'
    $gate=Wait-State {param($s) Resolution-RequireOpenSuccess $s; $s.file_accept_before -eq ($acceptBefore+1) -and $s.file_accept_after -eq ($acceptAfter+1) -and $s.resolution_gate.entered -and !$s.resolution_gate.released -and $s.video.opening -and !$s.video.loaded -and !$s.file_open}
    $gate | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'ScriptResolutionDelayedOpenSourceGate.json') -Encoding utf8NoBOM
    Click 'newDocument';$new=Wait-State {param($s) $s.revision -gt $gate.revision -and $s.committed_revision -gt $gate.committed_revision -and ($s.grid.document_ids -join ',') -cne ($gate.grid.document_ids -join ',') -and (Resolution-NewReady $s) -and $s.video.opening}
    $new | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'ScriptResolutionDelayedOpenReplacementBaseline.json') -Encoding utf8NoBOM
    Resolution-Size $new 1024 576;$newContent=Resolution-Content $new;$newRevision=$new.committed_revision
    $newOwner=[ordered]@{fields=$new.owner_fields;times=$new.time_fields;ids=$new.grid.document_ids;selection=$new.selection;active=$new.active;anchor=$new.anchor;caret=$new.body_caret} | ConvertTo-Json -Depth 30 -Compress
    Click 'resolutionGateRelease';$s=Resolution-Ready
    $afterOwner=[ordered]@{fields=$s.owner_fields;times=$s.time_fields;ids=$s.grid.document_ids;selection=$s.selection;active=$s.active;anchor=$s.anchor;caret=$s.body_caret} | ConvertTo-Json -Depth 30 -Compress
    if(!$s.resolution_gate.released -or $s.source -or $s.modified -or $s.can_undo -or $s.can_redo -or $s.draft -or $s.committed_revision -ne $newRevision -or (Resolution-Content $s) -cne $newContent -or $afterOwner -cne $newOwner) {throw 'Delayed real video open from document A applied script properties or changed clean owner/history in replacement document B.'}
    Resolution-Case 'ScriptResolutionDelayedOpenCannotOverwriteReplacementDocument' $s
    $null=Resolution-Apply $true 1024 576 0;$s=Resolution-New
    if(@($s.script_info_entries | Where-Object {$_ -cmatch '^(PlayRes|LayoutRes)[XY]:'}).Count) {throw 'Auto New must not preseed PlayRes or LayoutRes.'}
    $s=Resolution-OpenVideo;Resolution-Size $s 960 360
    if(!$s.modified -or !$s.can_undo) {throw 'First real video adoption must commit script resolution.'}
    Resolution-Case 'ScriptResolutionAutoFirstRealVideoAdoptsBothHeaderPairs' $s
    $null=Resolution-Apply $true 1024 576 1
    Resolution-CloseVideo;$before=Wait-State {param($s) !$s.video.loaded};$s=Resolution-OpenVideo
    Resolution-NoCommit $before $s
    if((Resolution-Content $s) -cne (Resolution-Content $before)) {throw 'Equal resolution reopen changed document content.'}
    Resolution-Case 'ScriptResolutionSameVideoReopenDoesNotPromptOrRewrite' $s
    $null=Resolution-Apply $true 1024 576 1;$before=Resolution-Load 'resolution-multiple.ass';$s=Resolution-OpenVideo
    Resolution-NoCommit $before $s
    if((Resolution-Content $s) -cne (Resolution-Content $before)) {throw 'Integer-multiple script resolution should suppress mismatch without rewriting.'}
    Resolution-Case 'ScriptResolutionIntegerMultiplePreservesScriptWithoutPrompt' $s
    $before=Resolution-Load 'resolution-intentional.ass';$s=Resolution-OpenVideo
    Resolution-NoCommit $before $s
    if((Resolution-Content $s) -cne (Resolution-Content $before)) {throw 'Matching LayoutRes aspect ratio should preserve intentional PlayRes mismatch.'}
    Resolution-Case 'ScriptResolutionIntentionalLayoutAspectSuppressesMismatch' $s
    $null=Resolution-Apply $true 1024 576 0;$before=Resolution-Load;$s=Resolution-OpenVideo
    Resolution-NoCommit $before $s
    if((Resolution-Content $s) -cne (Resolution-Content $before)) {throw 'Never unexpectedly changed the script.'}
    Resolution-Case 'ScriptResolutionNeverKeepsExistingDimensionsAndContent' $s
    $before=Resolution-Load 'resolution-no-layout.ass';$null=Resolution-OpenVideo 'LayoutRes not set';$s=Resolution-Choose 1 2 -Layout
    Resolution-NoCommit $before $s
    if((Resolution-Content $s) -cne (Resolution-Content $before)) {throw 'Not now must leave missing LayoutRes and all original content unchanged.'}
    Resolution-Case 'ScriptResolutionNeverStillOffersIndependentLayoutRequest' $s
    $null=Resolution-Apply $true 1024 576 1;$before=Resolution-Load 'resolution-no-layout.ass';$null=Resolution-OpenVideo 'Resolution mismatch'
    Click 'resolutionChoiceCancel';$null=Wait-State {param($s) $s.resolution_choice.open -and $s.resolution_choice.title -ceq 'LayoutRes not set'};$s=Resolution-Choose 0 2 -Layout
    Resolution-Size $s 320 240 960 360;Resolution-Oracle $s 'Original'
    Resolution-Case 'ScriptResolutionAskCancelContinuesIndependentLayoutAcceptance' $s
    $before=Resolution-Load;$null=Resolution-OpenVideo 'Resolution mismatch';Click 'resolutionChoiceCancel';$s=Resolution-Ready
    Resolution-NoCommit $before $s
    if((Resolution-Content $s) -cne (Resolution-Content $before)) {throw 'Ask Cancel changed an already-layout-tagged script.'}
    Resolution-Case 'ScriptResolutionAskCancelKeepsVideoAndCompleteDocument' $s
    $null=Resolution-Apply $true 1024 576 3;$before=Resolution-Load;$s=Resolution-OpenVideo;$s=Resolution-History $before $s 'Original'
    Resolution-Case 'ScriptResolutionAlwaysSetUsesStoredEnumThreeAndNativeHistory' $s
    $null=Resolution-Apply $true 1024 576 2;$before=Resolution-Load 'resolution-same-aspect.ass';$s=Resolution-OpenVideo;$s=Resolution-History $before $s 'Double'
    Resolution-Case 'ScriptResolutionAlwaysResampleSameAspectUsesStoredEnumTwo' $s
    $before=Resolution-Load;$null=Resolution-OpenVideo 'Resolution mismatch';$s=Resolution-Choose 2;$s=Resolution-History $before $s 'AddBorder'
    Resolution-Case 'ScriptResolutionAlwaysResampleChangedAspectStillAsks' $s
    $null=Resolution-Apply $true 1024 576 1
    foreach($case in @(@('Set',0,'Original'),@('Stretch',1,'Stretch'),@('AddBorders',2,'AddBorder'),@('RemoveBorders',3,'RemoveBorder'))) {
        $before=Resolution-Load;$prompt=Resolution-OpenVideo 'Resolution mismatch'
        $prompt | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath ('ScriptResolutionAsk'+$case[0]+'Prompt.json')) -Encoding utf8NoBOM
        $s=Resolution-Choose $case[1];$s=Resolution-History $before $s $case[2]
        Resolution-Case ('ScriptResolutionAsk'+$case[0]+'UsesExactContentAndSingleUndoRedo') $s
    }
    $s=CommandsBar-Capture 'ScriptResolutionSavedResampledDocumentMatchesCompleteOracle' 'videoDisplay'
    Click 'manualSave';$s=Wait-State {param($s) !$s.modified -and !$s.file_open};Resolution-Oracle $s 'RemoveBorder';Resolution-Size $s 960 360
    $saved=@(Get-Content (Join-Path $outputPath 'resolution-input.ass'))
    if((($saved | Where-Object {$_ -match '^(Dialogue|Comment):'}) -join "`n") -cne ($s.events -join "`n") -or (($saved | Where-Object {$_ -cmatch '^Style:'}) -join "`n") -cne ($s.styles -join "`n")) {throw 'Native Save lost complete independent resampled events or style.'}
    foreach($literal in @('PlayResX: 960','PlayResY: 360','LayoutResX: 960','LayoutResY: 360')) {if($literal -cnotin $saved) {throw 'Native Save omitted a committed resolution header.'}}
    Resolution-Case 'ScriptResolutionSavedResampledDocumentMatchesCompleteOracle' $s
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0 -or !([IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))).StartsWith('STATUS passed')) {throw 'Script Resolution fixture did not finish with normal zero exit.'}
    $planned=32
    if($script:resolutionCases.Count -ne $planned -or $result.assertions.Count -ne $planned -or @($script:resolutionCases | Sort-Object -Unique).Count -ne $planned) {throw 'Script Resolution report omitted or duplicated planned cases.'}
    $result.case_ids=$script:resolutionCases;$result.case_count=$planned;$result.expected_case_count=$planned
    $result.status='passed';$result.normal_exit=$true
}
