$script:soleMediaCases=@(
    'EntrySoleMediaVideoStartupOwnsAggregateAndDrawsWithoutPrimaryRenderer',
    'EntrySoleMediaOpenAdoptsCompleteAssAndRetainsVideoWithNeverLinkedPolicy',
    'EntrySoleMediaDirtyDraftCancellationPreservesOwnerWhileReplacingVideo',
    'EntrySoleMediaRecentDiscardRestoresSourceAndFirstNormalExit',
    'EntrySoleMediaAudioStartupRetainsEmptyOwnerAndPersistedSubtitleRecent',
    'EntrySoleMediaRecentAdoptionRetainsAudioAndActualPlaybackProgresses',
    'EntrySoleMediaMissingVideoPublishesStructuredFailureWithoutSubtitleError',
    'EntrySoleMediaValidDropRecoversBeforeCompleteSubtitleAdoptionAndNormalExit'
)
function SoleMedia-Require($Object,[string]$Name,[type]$Type) {
    if($null -eq $Object -or $null -eq $Object.PSObject.Properties[$Name] -or $Object.$Name -isnot $Type){throw ('Sole media missing or incorrectly typed field: '+$Name)}
}
function SoleMedia-Empty($State,[string[]]$Order) {
    $d=$State.document
    foreach($name in 'path'){SoleMedia-Require $d $name ([string])}
    foreach($name in 'revision','committed_revision','active_row'){SoleMedia-Require $d $name ([long])}
    foreach($name in 'loading','modified','draft','can_undo','can_redo'){SoleMedia-Require $d $name ([bool])}
    SoleMedia-Require $d 'selected_rows' ([array]);SoleMedia-Require $State.grid 'subtitle_recent' ([array])
    if($d.path -cne '' -or $d.revision -ne 0 -or $d.committed_revision -ne 0 -or $d.active_row -ne -1 -or $d.selected_rows.Count -or
        $d.loading -or $d.modified -or $d.draft -or $d.can_undo -or $d.can_redo -or $d.bookmark.insertion_point -ne 0 -or $d.bookmark.selection_start -ne 0 -or $d.bookmark.selection_end -ne 0 -or
        $null -eq $State.ass -or @($State.ass.PSObject.Properties).Count -or ($State.grid.subtitle_recent.path -join "`n") -cne ($Order -join "`n")){throw 'Sole media startup adopted a primary source, history, draft, selection, bookmark or unexpected subtitle MRU.'}
}
function SoleMedia-Video($State,[string]$Path,[bool]$Empty) {
    $v=$State.video
    foreach($name in 'loaded','opening','current_frame_drawn','frame_pending','subtitles_ready','subtitles_pending','visual_pending','failed'){SoleMedia-Require $v $name ([bool])}
    foreach($name in 'source_generation','open_revision','requested_frame','drawn_frame_number','upload_revision','drawn_revision'){SoleMedia-Require $v $name ([long])}
    if(!$v.loaded -or $v.opening -or $v.path -cne $Path -or $v.source_generation -le 0 -or $v.open_revision -le 0 -or !$v.current_frame_drawn -or $v.frame_pending -or
        $v.subtitles_ready -eq $Empty -or $v.subtitles_pending -or $v.visual_pending -or $v.failed -or $v.subtitles_error -or $v.requested_frame -ne 0 -or $v.drawn_frame_number -ne 0 -or
        $v.drawn_revision -le 0 -or $v.upload_revision -ne $v.drawn_revision){return $false}
    if(!$v.host.visible -or !$v.host.display_host_matches -or $v.host.process_id -ne $State.process_id -or $v.host.hwnd -ne $State.hwnd -or $v.host.window_id -cne $State.window_id){throw 'Sole media draw is not on its exact actual owned host.'}
    foreach($axis in 'x1','y1','x2','y2'){if($v.display_bounds.$axis -ne $v.ancestor_clip_bounds.$axis){return $false}}
    $b=$v.display_bounds;$c=$v.native_client_bounds
    if($b.x2 -le $b.x1 -or $b.y2 -le $b.y1 -or $b.x1 -lt $c.x1 -or $b.y1 -lt $c.y1 -or $b.x2 -gt $c.x2 -or $b.y2 -gt $c.y2){return $false}
    return $true
}
function SoleMedia-Audio($State,[string]$Path) {
    $a=$State.audio
    foreach($name in 'loaded','opening'){SoleMedia-Require $a $name ([bool])}
    foreach($name in 'source_generation','open_revision','sample_rate','total_samples'){SoleMedia-Require $a $name ([long])}
    return $a.loaded -and !$a.opening -and $a.path -ceq $Path -and $a.source_generation -gt 0 -and $a.open_revision -gt 0 -and $a.sample_rate -eq 48000 -and $a.total_samples -eq 576000
}
function SoleMedia-VisibleError($Tree,[string]$Message) {
    if(!$Message -or @($Tree.SubWindows).Count -or !$Tree.MainWindow.composition){return $false}
    $pending=[Collections.Generic.Stack[object]]::new();$pending.Push(@{node=$Tree.MainWindow.composition;clips=@($Tree.MainWindow.bounds)})
    while($pending.Count) {
        $item=$pending.Pop();$node=$item.node;$text=[string]$node.elementText
        if($node.elementDocument){$xml=[xml]$node.elementDocument;$text=[string]$xml.SelectSingleNode('/Doc/Content').InnerText}
        if($text.Contains($Message)) {
            $b=$node.bounds;$contained=$b.x2 -gt $b.x1 -and $b.y2 -gt $b.y1
            foreach($clip in $item.clips){if($b.x1 -lt $clip.x1 -or $b.y1 -lt $clip.y1 -or $b.x2 -gt $clip.x2 -or $b.y2 -gt $clip.y2){$contained=$false}}
            if($contained){return $true}
        }
        foreach($child in $node.children){$pending.Push(@{node=$child;clips=@($item.clips)+@($node.bounds)})}
    }
    return $false
}
function SoleMedia-Content($State,$Fixture,[string[]]$Order,[bool]$Clean) {
    foreach($field in 'events','styles','info','attachments','extradata','row_ids'){SoleMedia-Require $State.ass $field ([array])}
    foreach($field in 'styles','info','attachments'){if(($State.ass.$field -join "`n") -cne ($Fixture.$field -join "`n")){throw ('Sole media full ASS '+$field+' differs.') }}
    $events=@($State.ass.events|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
    if(($events -join "`n") -cne ($Fixture.events -join "`n") -or $State.ass.events.Count -ne 64 -or $State.ass.row_ids.Count -ne 64 -or @($State.ass.row_ids|Sort-Object -Unique).Count -ne 64 -or
        $State.document.path -cne $Fixture.path -or ($State.grid.subtitle_recent.path -join "`n") -cne ($Order -join "`n") -or $State.grid.total_source_rows -ne 64 -or $State.grid.total_rows -ne 62){throw 'Sole media complete events, owner, row identity, folded extent or subtitle MRU differs.'}
    $extra=@($State.ass.extradata|Sort-Object id)
    $keys=@('folding-workflow/unrelated','_aegi_folddata','_aegi_folddata','_aegi_folddata','_aegi_folddata');$values=@('retained payload Ω','0;1;101','1;1;101','0;0;202','1;0;202')
    if($extra.Count -ne 5){throw 'Sole media extradata inventory differs.'}
    for($i=0;$i -lt 5;$i++){if($extra[$i].id -ne $i -or $extra[$i].key -cne $keys[$i] -or $extra[$i].value -cne $values[$i]){throw 'Sole media exact unrelated/fold extradata differs.'}}
    for($i=0;$i -lt 64;$i++) {
        $actual=[regex]::Match($State.ass.events[$i].Split(',',10)[9],'^\{(?:=\d+)+\}').Value
        $expected=[regex]::Match($Fixture.raw_events[$i].Split(',',10)[9],'^\{(?:=\d+)+\}').Value
        if($actual -cne $expected){throw 'Sole media per-row extradata references differ from the independent source.'}
    }
    $d=$State.document
    if($Clean -and ($d.loading -or $d.modified -or $d.draft -or $d.can_undo -or $d.can_redo -or $d.revision -ne 1 -or $d.committed_revision -ne 1 -or $d.active_row -ne 0 -or
        ($d.selected_rows -join ',') -cne '0' -or $State.grid.anchor_row -ne 0 -or $State.grid.selection_navigation.can_back -or $State.grid.selection_navigation.can_forward -or $null -ne $State.grid.selection_navigation.anchor)){throw 'Sole media adoption did not reset the complete normal history/selection boundary.'}
}
function SoleMedia-Record([string]$Id,$Sample) {
    $file='sole-'+$Id+'-state.json';$Sample.state|ConvertTo-Json -Depth 25|Set-Content (Join-Path $outputPath $file) -Encoding utf8NoBOM
    $result.sole_boundaries+=@{id=$Id;phase=$phase;process_id=$session.Process.Id;hwnd=$Sample.state.hwnd;sequence=$Sample.state.sequence;state_file=$file}
}
function SoleMedia-WaitVideo([string]$Id,[string]$Path,[bool]$Empty) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {$sample=Grid-Observe $Id;if(SoleMedia-Video $sample.state $Path $Empty){return $sample}}while($deadline.Elapsed.TotalSeconds -lt 45)
    throw ('Sole media actual drawn frame did not settle: '+$Id)
}
function SoleMedia-Start([string]$Phase,[string]$Path,[string[]]$Order) {
    $script:gridIdentity=$null;$script:projectAfterGeneration=-1
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,'--',[IO.Path]::GetFileName($Path))
    $null=Entry-Start $Phase -Arguments $arguments
    $sample=Project-Wait ($Phase+'-aggregate') @($Path) -AfterGeneration 0
    $script:gridIdentity=@{instance=$sample.state.grid.instance;hwnd=$sample.state.hwnd;window=$sample.state.window_id}
    SoleMedia-Empty $sample.state $Order
    $result.startup_inputs+=@{phase=$Phase;arguments=$arguments;paths=@($Path);process_id=$session.Process.Id;generation=$sample.state.project_input.generation;hwnd=$sample.state.hwnd}
    $session.Resize(1920,1000)
    return $sample
}
function SoleMedia-Exit([string]$Id,[string[]]$Order,[string[]]$Videos,[string[]]$Audios) {
    Entry-Stop;$script:gridIdentity=$null
    $config=Entry-Config;$mru=Get-Content (Join-Path $outputPath 'profile/user/mru.json') -Raw|ConvertFrom-Json
    if($config.App.Auto.'Load Linked Files' -ne 0 -or $config.Video.'Open Audio' -or !$config.App.Auto.Backup -or ($mru.Subtitle -join "`n") -cne ($Order -join "`n") -or
        ($mru.Video -join "`n") -cne ($Videos -join "`n") -or ($mru.Audio -join "`n") -cne ($Audios -join "`n")){throw 'Sole media shared profile did not persist exact settings and separate subtitle/video/audio MRUs after normal exit.'}
    [ordered]@{config=$config;mru=$mru}|ConvertTo-Json -Depth 25|Set-Content (Join-Path $outputPath ('sole-'+$Id+'-settings.json')) -Encoding utf8NoBOM
}
function SoleMedia-Fixtures {
    $a=Recent-Fixture (Join-Path $outputPath 'Owner 日本語 Ω.ass') 'sole media owner';$b=Recent-Fixture (Join-Path $outputPath 'Replacement café.ass') 'sole media replacement'
    foreach($fixture in @($a,$b)){$fixture|Add-Member -NotePropertyName raw_events -NotePropertyValue @([IO.File]::ReadAllLines($fixture.path)|Where-Object {$_ -cmatch '^(Dialogue|Comment):'})}
    $videos=@()
    foreach($index in 0,1) {
        $path=Join-Path $outputPath @('Video 日本語 Ω.y4m','Replacement café.y4m')[$index];$stream=[IO.File]::Create($path)
        try {
            $stream.Write([Text.Encoding]::ASCII.GetBytes("YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg`n"))
            $frame=[byte[]]::new(320*180*3/2);[Array]::Fill[byte]($frame,128);[Array]::Fill[byte]($frame,[byte]@(48,160)[$index],0,320*180)
            foreach($i in 0..74){$stream.Write([Text.Encoding]::ASCII.GetBytes("FRAME`n"));$stream.Write($frame)}
        }finally{$stream.Dispose()}
        $videos+=$path
    }
    $audio=Join-Path $outputPath 'Audio 日本語 Ω.wav';$stream=[IO.File]::Create($audio);$writer=[IO.BinaryWriter]::new($stream)
    try {
        $writer.Write([Text.Encoding]::ASCII.GetBytes('RIFF'));$writer.Write([int](36+576000*2));$writer.Write([Text.Encoding]::ASCII.GetBytes('WAVEfmt '));$writer.Write([int]16)
        $writer.Write([int16]1);$writer.Write([int16]1);$writer.Write([int]48000);$writer.Write([int]96000);$writer.Write([int16]2);$writer.Write([int16]16)
        $writer.Write([Text.Encoding]::ASCII.GetBytes('data'));$writer.Write([int](576000*2))
        for($i=0;$i -lt 576000;$i++){$writer.Write([int16](12000*[Math]::Sin(2*[Math]::PI*440*$i/48000)))}
    }finally{$writer.Dispose()}
    $missing=Join-Path $outputPath 'Missing 日本語 Ω.y4m';if(Test-Path -LiteralPath $missing){throw 'Missing sole video must be absent, not a malformed subtitle fixture.'}
    return [pscustomobject]@{owner=$a;replacement=$b;video=$videos[0];replacement_video=$videos[1];audio=$audio;missing=$missing}
}
function SoleMedia-Run {
    $result.commands=@();$result.fold_commands=@();$result.drop_inputs=@();$result.project_jobs=@();$result.project_choices=@();$result.startup_inputs=@();$result.sole_boundaries=@();$result.source_receipts=@()
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text');Drop-NativeHelper
    $null=New-Item -ItemType Directory -Force (Join-Path $outputPath 'profile/user')
    $config=Get-Content (Join-Path $repo 'src/libresrc/default_config.json') -Raw|ConvertFrom-Json -AsHashtable
    $config.App.Language='en_US';$config.App.'First Start'=$false;$config.App.Auto.Save=$false;$config.App.Auto.'Save on Every Change'=$false;$config.App.Auto.Backup=$true;$config.App.Auto.'Load Linked Files'=0
    $config.Discord.Enabled=$false;$config.Audio.Auto.Commit=$false;$config.Video.'Open Audio'=$false;$config.Video.'Script Resolution Mismatch'=0;$config.Video.'Subtitle Sync'=$false
    $config.Video.Detached.Enabled=$false;$config.Video.'Secondary Subtitles'.Enabled=$false;$config.Video.'Secondary Subtitles'.'Auto Load From Video'=$false
    $config.Subtitle.Grid.'Show Folding Column'=$true;$config.Subtitle.Grid.'Hide Overrides'=0;$config.Subtitle.Grid.'Focus Allow'=$true;$config.Subtitle.'Edit Box'.'Display Height'=180
    $config|ConvertTo-Json -Depth 25|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'audio/play/to_end'=@('Ctrl-F9');'audio/stop'=@('Ctrl-F10')}}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $f=SoleMedia-Fixtures;$paths=@($f.owner.path,$f.replacement.path,$f.video,$f.replacement_video,$f.audio)
    $sources=@(foreach($path in $paths){[pscustomobject]@{path=$path;bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($path));sha256=(Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash}})
    $sourceInputs=@($sources|ForEach-Object {@{relative_path=[IO.Path]::GetFileName($_.path);sha256=$_.sha256}})
    [ordered]@{scenario_deadline_seconds=600;supervisor_deadline_seconds=610;ctest_deadline_seconds=625;fixtures=$f;source_paths=$paths;source_inputs=$sourceInputs;audio_rate=48000;audio_samples=576000}|
        ConvertTo-Json -Depth 15|Set-Content (Join-Path $outputPath 'sole-media-literal-oracle.json') -Encoding utf8NoBOM
    $empty=SoleMedia-Start 'sole-video' $f.video @();$empty=SoleMedia-WaitVideo 'video-empty' $f.video $true;SoleMedia-Empty $empty.state @()
    if($empty.state.audio.loaded -or $empty.state.video.subtitle_renderer_revision -ne 0 -or $empty.state.video.last_open.status -ne 1){throw 'Sole video unexpectedly created audio or a primary subtitle renderer.'}
    SoleMedia-Record 'video-empty' $empty;Entry-Evidence $soleMediaCases[0] $empty.tree -Image
    Entry-Picker $f.owner.path;$order=@($f.owner.path);$owner=Drop-WaitReady 'sole-video-open' $f.owner.path $order ($f.owner.events[0].Split(',',10)[9]) 0
    Recent-Content $owner $f.owner -Clean;$owner=SoleMedia-WaitVideo 'video-adopted' $f.video $false;SoleMedia-Content $owner.state $f.owner $order $true
    if($owner.state.video.source_generation -ne $empty.state.video.source_generation -or $owner.state.video.open_revision -ne $empty.state.video.open_revision){throw 'Never-linked Open replaced startup media.'}
    SoleMedia-Record 'video-adopted' $owner;Entry-Evidence $soleMediaCases[1] $owner.tree -Image
    $null=Structural-Select $owner @(1);$dirtyFixture=$f.owner|ConvertTo-Json -Depth 15|ConvertFrom-Json
    $body='Retained sole-media café Ω😀';Entry-TypeTarget (Grid-Field (Folding-Wait 'sole-edit') 'body') $body;Grid-EditEvent $dirtyFixture.events 1 9 $body
    $dirty=Folding-Wait 'sole-dirty' {param($s) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo}
    Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.50';$pending=Folding-Wait 'sole-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'}
    Recent-Content $pending $dirtyFixture;SoleMedia-Record 'dirty-before' $pending
    $drop=@($f.replacement.path,$f.replacement_video);Project-Drop 'sole-dirty-media' $drop
    Recent-Decision $pending 2 'sole-dirty-cancel';$kept=Project-Wait 'sole-dirty-settled' $drop;$kept=SoleMedia-WaitVideo 'video-replaced' $f.replacement_video $false
    Project-PreserveMain $kept $pending;Grid-PreserveEditor $kept $pending;Recent-Content $kept $dirtyFixture;SoleMedia-Record 'dirty-after' $kept;Entry-Evidence $soleMediaCases[2] $kept.tree -Image
    $cancelledBackup=Join-Path $outputPath ('profile/user/autoback/'+[IO.Path]::GetFileNameWithoutExtension($f.replacement.path)+'.ORIGINAL.ass')
    if(Test-Path -LiteralPath $cancelledBackup){throw 'Cancelled subtitle replacement created a primary original-byte backup.'}
    [ordered]@{process_id=$session.Process.Id;replacement_backup_created=$false;replacement_sha256=(Get-FileHash -LiteralPath $f.replacement.path -Algorithm SHA256).Hash}|
        ConvertTo-Json|Set-Content (Join-Path $outputPath 'sole-dirty-source-policy.json') -Encoding utf8NoBOM
    $null=Recent-Popup $order 0;Recent-Decision $kept 7 'sole-recent-discard';$restored=Drop-WaitReady 'sole-restored' $f.owner.path $order ($f.owner.events[0].Split(',',10)[9]) 0
    Recent-Content $restored $f.owner -Clean;$restored=SoleMedia-WaitVideo 'video-restored' $f.replacement_video $false;SoleMedia-Record 'video-restored' $restored
    $restored.tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($soleMediaCases[3]+'.json')) -Encoding utf8NoBOM
    Entry-CaptureImage $soleMediaCases[3] $restored.tree;SoleMedia-Exit 'video' $order @($f.replacement_video,$f.video) @();$result.assertions+=$soleMediaCases[3]
    $audio=SoleMedia-Start 'sole-audio' $f.audio $order;$audio=Grid-Wait 'sole-audio-ready' {param($s) SoleMedia-Audio $s $f.audio}
    SoleMedia-Empty $audio.state $order;if($audio.state.video.loaded){throw 'Sole audio started an unrelated video.'};SoleMedia-Record 'audio-empty' $audio;Entry-Evidence $soleMediaCases[4] $audio.tree -Image
    $null=Recent-Popup $order 0;$adopted=Drop-WaitReady 'sole-audio-recent' $f.owner.path $order ($f.owner.events[0].Split(',',10)[9]) 0;Recent-Content $adopted $f.owner -Clean
    if(!(SoleMedia-Audio $adopted.state $f.audio) -or $adopted.state.audio.source_generation -ne $audio.state.audio.source_generation -or $adopted.state.audio.open_revision -ne $audio.state.audio.open_revision){throw 'Recent subtitle adoption did not retain the actual sole audio source.'}
    SoleMedia-Record 'audio-adopted' $adopted;Entry-Key 'Ctrl+F9'
    $playing=Grid-Wait 'sole-audio-playing' {param($s) $s.audio.playback.playing -and !$s.audio.playback.starting -and $s.audio.playback.id -gt 0 -and $s.audio.playback.current -gt $s.audio.playback.first}
    $progress=Grid-Wait 'sole-audio-progress' {param($s) $s.audio.playback.id -eq $playing.state.audio.playback.id -and $s.audio.playback.playing -and $s.audio.playback.current -gt $playing.state.audio.playback.current}
    Project-PreserveMain $progress $adopted;SoleMedia-Record 'audio-playing' $playing;SoleMedia-Record 'audio-progress' $progress;Entry-Key 'Ctrl+F10'
    $stopped=Grid-Wait 'sole-audio-stopped' {param($s) !$s.audio.playback.playing -and !$s.audio.playback.starting -and !$s.audio.playback.stopping};Project-PreserveMain $stopped $adopted
    SoleMedia-Record 'audio-stopped' $stopped
    $stopped.tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($soleMediaCases[5]+'.json')) -Encoding utf8NoBOM
    Entry-CaptureImage $soleMediaCases[5] $stopped.tree;SoleMedia-Exit 'audio' $order @($f.replacement_video,$f.video) @($f.audio);$result.assertions+=$soleMediaCases[5]
    $failed=SoleMedia-Start 'sole-missing-video' $f.missing $order;$failed=Grid-Wait 'sole-failed' {param($s) !$s.video.opening -and $s.video.last_open.status -eq 3 -and $s.video.last_open.error}
    SoleMedia-Empty $failed.state $order;$last=$failed.state.video.last_open
    if($failed.state.video.loaded -or $failed.state.video.path -or $failed.state.audio.loaded -or $last.kind -ne 1 -or $last.opened -or $last.error -cne $failed.state.video.open_error){throw 'Missing sole video crossed into subtitle error or accepted a nonexistent source.'}
    if(!(SoleMedia-VisibleError $failed.tree $last.error)){throw 'Missing sole video did not expose its structured activity error without a subtitle modal.'}
    SoleMedia-Record 'video-failed' $failed;Entry-Evidence $soleMediaCases[6] $failed.tree -Image
    Project-Drop 'sole-recover' @($f.video);$null=Project-Wait 'sole-recovered-settled' @($f.video);$recovered=SoleMedia-WaitVideo 'sole-recovered' $f.video $true;SoleMedia-Empty $recovered.state $order
    if($recovered.state.video.last_open.status -ne 1 -or !$recovered.state.video.last_open.opened -or $recovered.state.video.open_error){throw 'Valid media drop did not replace the structured failed outcome.'}
    SoleMedia-Record 'video-recovered' $recovered;Entry-Picker $f.replacement.path;$order=@($f.replacement.path,$f.owner.path)
    $final=Drop-WaitReady 'sole-recovered-adopted' $f.replacement.path $order ($f.replacement.events[0].Split(',',10)[9]) 0;Recent-Content $final $f.replacement -Clean
    $final=SoleMedia-WaitVideo 'sole-final' $f.video $false;SoleMedia-Content $final.state $f.replacement $order $true;SoleMedia-Record 'video-final' $final
    $final.tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($soleMediaCases[7]+'.json')) -Encoding utf8NoBOM
    Entry-CaptureImage $soleMediaCases[7] $final.tree;SoleMedia-Exit 'recovered' $order @($f.video,$f.replacement_video) @($f.audio)
    foreach($source in $sources){if([Convert]::ToBase64String([IO.File]::ReadAllBytes($source.path)) -cne $source.bytes){throw 'Sole media workflow changed an original source.'};$result.source_receipts+=@{relative_path=[IO.Path]::GetRelativePath($outputPath,$source.path);sha256=(Get-FileHash -LiteralPath $source.path -Algorithm SHA256).Hash;bytes_preserved=$true}}
    foreach($fixture in @($f.owner,$f.replacement)){$backup=Join-Path $outputPath ('profile/user/autoback/'+[IO.Path]::GetFileNameWithoutExtension($fixture.path)+'.ORIGINAL.ass');if(!(Test-Path -LiteralPath $backup) -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($backup)) -cne [Convert]::ToBase64String([IO.File]::ReadAllBytes($fixture.path))){throw 'Sole media source adoption lost its exact original-byte backup.'}}
    $result.settings_persisted=$true;$result.uia_client=Stop-IsolatedDesktopUia;$result.assertions+=$soleMediaCases[7]
}
function Entry-Scenario {SoleMedia-Run}
function Assert-SoleMediaReport($Report,[string]$Directory) {
    if($Report.scenario -cne 'real-entry-sole-media' -or $Report.assertions -isnot [array] -or ($Report.assertions -join "`n") -cne ($soleMediaCases -join "`n") -or
        $Report.failures -isnot [array] -or $Report.failures.Count -or $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or
        $Report.elapsed_ms -isnot [long] -or $Report.elapsed_ms -lt 0 -or $Report.elapsed_ms -gt 600000){throw 'Sole media exact cases, failures, normal exit or immutable deadline differ.'}
    $oracle=Get-Content (Join-Path $Directory 'sole-media-literal-oracle.json') -Raw|ConvertFrom-Json;$f=$oracle.fixtures
    if($oracle.scenario_deadline_seconds -ne 600 -or $oracle.supervisor_deadline_seconds -ne 610 -or $oracle.ctest_deadline_seconds -ne 625 -or $oracle.audio_rate -ne 48000 -or $oracle.audio_samples -ne 576000){throw 'Sole media literal fixture or finite deadline contract differs.'}
    $phases=@('sole-video','sole-audio','sole-missing-video');$paths=@($f.video,$f.audio,$f.missing)
    if($Report.launches -isnot [array] -or $Report.launches.Count -ne 3 -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 3 -or $Report.startup_inputs -isnot [array] -or $Report.startup_inputs.Count -ne 3){throw 'Sole media requires three distinct owned normally exited process lifetimes.'}
    $pids=@{};$hwnds=@{};$profiles=@()
    for($i=0;$i -lt 3;$i++) {
        $launch=$Report.launches[$i];$inputReceipt=$Report.startup_inputs[$i];$phaseName=$phases[$i]
        $spawn=Get-Content (Join-Path $Directory ('spawn-'+$phaseName+'.json')) -Raw|ConvertFrom-Json
        $native=Get-Content (Join-Path $Directory ('startup-'+$phaseName+'-native.json')) -Raw|ConvertFrom-Json
        foreach($name in 'process_id','exit_code'){SoleMedia-Require $launch $name ([long])}
        foreach($name in 'generation','hwnd','process_id'){SoleMedia-Require $inputReceipt $name ([long])}
        SoleMedia-Require $inputReceipt 'arguments' ([array]);SoleMedia-Require $inputReceipt 'paths' ([array])
        if($launch.phase -cne $phaseName -or $launch.process_id -le 0 -or $launch.exit_code -ne 0 -or $inputReceipt.phase -cne $phaseName -or
            $inputReceipt.process_id -ne $launch.process_id -or $inputReceipt.generation -ne 1 -or $inputReceipt.hwnd -le 0 -or $inputReceipt.paths.Count -ne 1 -or $inputReceipt.paths[0] -cne $paths[$i] -or
            $inputReceipt.arguments.Count -ne 6 -or $inputReceipt.arguments[0] -cne '--profile-dir' -or $inputReceipt.arguments[2] -cne '--automation-port' -or
            $inputReceipt.arguments[4] -cne '--' -or $inputReceipt.arguments[5] -cne [IO.Path]::GetFileName($paths[$i]) -or [IO.Path]::IsPathRooted($inputReceipt.arguments[5]) -or
            $spawn.process_id -ne $launch.process_id -or ($spawn.arguments -join "`n") -cne ($inputReceipt.arguments -join "`n") -or $spawn.expected_load_error -or $spawn.expected_automation_modals -ne 2 -or
            $native.process_id -ne $launch.process_id -or $native.error -or $native.expected_load_error -or $native.expected_automation_modals -ne 2 -or
            $native.readiness_timeout_seconds -ne 5 -or $native.readiness_elapsed_ms -lt 0 -or $native.readiness_elapsed_ms -ge 5000 -or $native.modals.Count -ne 2 -or @($native.modals|Where-Object {!$_.seen_closed}).Count -or
            !$native.owner.Enabled -or $native.owner.Handle -ne $inputReceipt.hwnd -or $native.owner.ProcessId -ne $launch.process_id -or $native.owner.Text -cne 'AegisubGac | No document' -or $null -ne $native.load_error -or $null -ne $native.intake){throw 'Sole media startup argv, aggregate generation, native readiness or process identity differs.'}
        $pids[$phaseName]=$launch.process_id;$hwnds[$phaseName]=$inputReceipt.hwnd;$profiles+=$spawn.profile_directory
    }
    if(@($profiles|Sort-Object -Unique).Count -ne 1 -or @($Report.startup_inputs|ForEach-Object {$_.arguments[1]}|Sort-Object -Unique).Count -ne 1){throw 'Sole media process lifetimes did not share exactly one profile.'}
    $ids=@('video-empty','video-adopted','dirty-before','dirty-after','video-restored','audio-empty','audio-adopted','audio-playing','audio-progress','audio-stopped','video-failed','video-recovered','video-final')
    $boundaryPhases=@('sole-video','sole-video','sole-video','sole-video','sole-video','sole-audio','sole-audio','sole-audio','sole-audio','sole-audio','sole-missing-video','sole-missing-video','sole-missing-video')
    if($Report.sole_boundaries -isnot [array] -or ($Report.sole_boundaries.id -join ',') -cne ($ids -join ',')){throw 'Sole media exact raw boundary inventory differs.'}
    $states=@{};$sequence=0
    for($i=0;$i -lt $ids.Count;$i++) {
        $r=$Report.sole_boundaries[$i];$name=$ids[$i];$phaseName=$boundaryPhases[$i]
        foreach($field in 'process_id','hwnd','sequence'){SoleMedia-Require $r $field ([long])}
        if($r.state_file -cne ('sole-'+$name+'-state.json') -or $r.phase -cne $phaseName -or $r.process_id -ne $pids[$phaseName] -or $r.hwnd -ne $hwnds[$phaseName] -or $r.sequence -le $sequence){throw 'Sole media raw boundary lost actual process/window or monotonic request identity.'}
        $s=Get-Content (Join-Path $Directory $r.state_file) -Raw|ConvertFrom-Json
        if($s.success -isnot [bool] -or !$s.success -or $s.error -or $s.sequence -ne $r.sequence -or $s.process_id -ne $r.process_id -or $s.hwnd -ne $r.hwnd -or !$s.window_id -or
            $s.document.loading -or $s.project_input.busy -isnot [bool] -or $s.project_input.busy){throw 'Sole media raw artifact is not a fresh settled owned observation.'}
        $states[$name]=$s;$sequence=$r.sequence
    }
    SoleMedia-Empty $states['video-empty'] @();SoleMedia-Empty $states['audio-empty'] @($f.owner.path);SoleMedia-Empty $states['video-failed'] @($f.owner.path);SoleMedia-Empty $states['video-recovered'] @($f.owner.path)
    foreach($id in @('video-empty','video-adopted','dirty-before','dirty-after','video-restored','video-recovered','video-final')) {
        $path=if($id -cin @('dirty-after','video-restored')){$f.replacement_video}else{$f.video}
        if(!(SoleMedia-Video $states[$id] $path ($id -cin @('video-empty','video-recovered')))){throw ('Sole media raw drawn readiness differs: '+$id)}
    }
    $initial=$states['video-empty'];$adopted=$states['video-adopted'];$before=$states['dirty-before'];$after=$states['dirty-after'];$restored=$states['video-restored']
    if($initial.audio.loaded -or $initial.video.subtitle_renderer_revision -ne 0 -or $initial.video.last_open.kind -ne 1 -or $initial.video.last_open.status -ne 1 -or !$initial.video.last_open.opened -or
        $adopted.video.source_generation -ne $initial.video.source_generation -or $adopted.video.open_revision -ne $initial.video.open_revision -or $adopted.video.subtitle_renderer_revision -le 0 -or
        $after.video.source_generation -le $before.video.source_generation -or $after.video.open_revision -le $before.video.open_revision -or
        $restored.video.source_generation -ne $after.video.source_generation -or $restored.video.open_revision -ne $after.video.open_revision){throw 'Sole media accepted video/renderer source identities did not follow startup, adoption, replacement and Recent boundaries.'}
    SoleMedia-Content $adopted $f.owner @($f.owner.path) $true
    $dirtyFixture=$f.owner|ConvertTo-Json -Depth 15|ConvertFrom-Json
    $parts=$dirtyFixture.events[1].Split(',',10);$parts[9]='Retained sole-media café Ω😀';$dirtyFixture.events[1]=$parts -join ','
    SoleMedia-Content $before $dirtyFixture @($f.owner.path) $false;SoleMedia-Content $after $dirtyFixture @($f.owner.path) $false
    foreach($name in 'document','ass'){if(($before.$name|ConvertTo-Json -Depth 22 -Compress) -cne ($after.$name|ConvertTo-Json -Depth 22 -Compress)){throw 'Cancelled sole media replacement changed the complete primary owner/content/history/bookmark.'}}
    foreach($name in 'body','start','end','actor','style'){if($before.grid.fields.$name.text -cne $after.grid.fields.$name.text){throw 'Cancelled sole media replacement changed a pending editor field.'}}
    if(!$before.document.modified -or !$before.document.draft -or !$before.document.can_undo -or $before.document.can_redo -or $before.grid.fields.end.text -cne '0:00:07.50' -or
        $before.document.revision -le $adopted.document.revision -or $before.document.committed_revision -le $adopted.document.committed_revision){throw 'Sole media cancellation baseline lacks actual committed dirty history and pending timing draft.'}
    SoleMedia-Content $restored $f.owner @($f.owner.path) $false
    if($restored.document.modified -or $restored.document.draft -or $restored.document.can_undo -or $restored.document.can_redo -or $restored.document.committed_revision -le $before.document.committed_revision){throw 'Recent discard did not restore the original rich source and reset history before normal exit.'}
    $audio=$states['audio-empty'];$audioAdopted=$states['audio-adopted'];$playing=$states['audio-playing'];$progress=$states['audio-progress'];$stopped=$states['audio-stopped']
    foreach($id in 'audio-empty','audio-adopted','audio-playing','audio-progress','audio-stopped') {
        $s=$states[$id]
        if(!(SoleMedia-Audio $s $f.audio) -or $s.video.loaded -or $s.audio.source_generation -ne $audio.audio.source_generation -or $s.audio.open_revision -ne $audio.audio.open_revision){throw 'Sole audio/Recent/playback changed accepted media identity or lost exact normalized PCM metadata.'}
    }
    SoleMedia-Content $audioAdopted $f.owner @($f.owner.path) $true
    foreach($s in @($playing,$progress,$stopped)) {
        foreach($name in 'id','first','end','current'){SoleMedia-Require $s.audio.playback $name ([long])}
        foreach($name in 'playing','starting','stopping','completed'){SoleMedia-Require $s.audio.playback $name ([bool])}
        foreach($name in 'document','ass'){if(($s.$name|ConvertTo-Json -Depth 22 -Compress) -cne ($audioAdopted.$name|ConvertTo-Json -Depth 22 -Compress)){throw 'Actual sole audio audition changed primary content/history.'}}
    }
    $play=$playing.audio.playback;$move=$progress.audio.playback
    if(!$play.playing -or $play.starting -or $play.id -le 0 -or $play.first -ne 144000 -or $play.end -ne 576000 -or $play.current -le $play.first -or
        !$move.playing -or $move.id -ne $play.id -or $move.first -ne $play.first -or $move.end -ne $play.end -or $move.current -le $play.current -or $move.current -gt $move.end -or
        $stopped.audio.playback.playing -or $stopped.audio.playback.starting -or $stopped.audio.playback.stopping){throw 'Sole media actual playback did not progress under one owned sample-range identity and stop.'}
    $failed=$states['video-failed'];$recovered=$states['video-recovered'];$final=$states['video-final'];$last=$failed.video.last_open
    foreach($name in 'kind','status'){SoleMedia-Require $last $name ([long])};SoleMedia-Require $last 'opened' ([bool]);SoleMedia-Require $last 'error' ([string])
    if($failed.video.loaded -or $failed.audio.loaded -or $failed.video.path -or $last.kind -ne 1 -or $last.status -ne 3 -or $last.opened -or !$last.error -or $last.error -cne $failed.video.open_error -or
        $recovered.video.last_open.status -ne 1 -or !$recovered.video.last_open.opened -or $recovered.video.open_error -or $recovered.video.open_revision -le $failed.video.open_revision -or
        $recovered.video.source_generation -le $failed.video.source_generation -or $final.video.source_generation -ne $recovered.video.source_generation -or $final.video.open_revision -ne $recovered.video.open_revision){throw 'Sole video structured FileNotFound, recovery or final media preservation boundary differs.'}
    $failedControls=Get-Content (Join-Path $Directory ($soleMediaCases[6]+'.json')) -Raw|ConvertFrom-Json
    if(!(SoleMedia-VisibleError $failedControls $last.error)){throw 'Missing media lost its visible structured activity error or retained a subtitle modal.'}
    SoleMedia-Content $final $f.replacement @($f.replacement.path,$f.owner.path) $true
    $jobIds=@('sole-video-aggregate','sole-dirty-settled','sole-audio-aggregate','sole-missing-video-aggregate','sole-recovered-settled')
    $jobPhases=@('sole-video','sole-video','sole-audio','sole-missing-video','sole-missing-video');$jobPaths=@(@($f.video),@($f.replacement.path,$f.replacement_video),@($f.audio),@($f.missing),@($f.video));$generations=@(1,2,1,1,2)
    if($Report.project_jobs -isnot [array] -or ($Report.project_jobs.id -join ',') -cne ($jobIds -join ',')){throw 'Sole media exact aggregate job inventory differs.'}
    for($i=0;$i -lt $jobIds.Count;$i++) {
        $job=$Report.project_jobs[$i];SoleMedia-Require $job 'generation' ([long]);SoleMedia-Require $job 'busy' ([bool]);SoleMedia-Require $job 'paths' ([array])
        if($job.busy -or $job.generation -ne $generations[$i] -or $job.process_id -ne $pids[$jobPhases[$i]] -or $job.hwnd -ne $hwnds[$jobPhases[$i]] -or ($job.paths -join "`n") -cne ($jobPaths[$i] -join "`n")){throw 'Sole media aggregate completion lost exact generation, owner or normalized paths.'}
    }
    $stateJobs=@(0,0,0,1,1,2,2,2,2,2,3,4,4)
    for($i=0;$i -lt $ids.Count;$i++) {
        $job=$Report.project_jobs[$stateJobs[$i]];$s=$states[$ids[$i]]
        if($s.project_input.generation -ne $job.generation -or ($s.project_input.paths -join "`n") -cne ($job.paths -join "`n")){throw 'Sole media raw settled owner disagrees with its exact aggregate job receipt.'}
    }
    if($Report.drop_inputs -isnot [array] -or ($Report.drop_inputs.id -join ',') -cne 'sole-dirty-media,sole-recover'){throw 'Sole media exact native HDROP inventory differs.'}
    for($i=0;$i -lt 2;$i++) {
        $drop=$Report.drop_inputs[$i];$job=$Report.project_jobs[@(1,4)[$i]]
        foreach($name in 'posted','ownership_transferred','accept_files','unicode','double_nul'){SoleMedia-Require $drop $name ([bool]);if(!$drop.$name){throw 'Sole media HDROP did not transfer actual Unicode native ownership.'}}
        if($drop.process_id -ne $job.process_id -or $drop.hwnd -ne $job.hwnd -or $drop.message -ne 0x233 -or $drop.after_controls -isnot [long] -or $drop.after_controls -le $drop.before_controls -or ($drop.paths -join "`n") -cne ($job.paths -join "`n")){throw 'Sole media native drop used a foreign HWND, stale Controls or unexpected accepted paths.'}
    }
    if($Report.project_choices -isnot [array] -or $Report.project_choices.Count){throw 'Disabled secondary destination must not expose an aggregate chooser for sole media or one subtitle candidate.'}
    $cancelledPolicy=Get-Content (Join-Path $Directory 'sole-dirty-source-policy.json') -Raw|ConvertFrom-Json
    if($cancelledPolicy.process_id -ne $pids['sole-video'] -or $cancelledPolicy.replacement_backup_created -isnot [bool] -or $cancelledPolicy.replacement_backup_created -or
        $cancelledPolicy.replacement_sha256 -cne $oracle.source_inputs[1].sha256){throw 'Cancelled sole subtitle replacement changed its source or created a primary backup.'}
    foreach($id in 'sole-dirty-cancel','sole-recent-discard') {
        $prompt=Get-Content (Join-Path $Directory ($id+'-native.json')) -Raw|ConvertFrom-Json
        if($prompt.process_id -ne $pids['sole-video'] -or $prompt.main_hwnd -ne $hwnds['sole-video'] -or !$prompt.dialog_closed -or !$prompt.choice_queued -or $prompt.expected_title -cne 'Unsaved subtitle changes' -or
            $prompt.requested_choice -ne $(if($id -ceq 'sole-dirty-cancel'){2}else{7}) -or (($prompt.native_choices.native.Id|Sort-Object) -join ',') -cne '2,6,7'){throw 'Sole media dirty Cancel/Recent discard lacks exact actual owned native/UIA decision evidence.'}
    }
    $requests=@(Get-Content (Join-Path $Directory 'requests.jsonl')|ForEach-Object {$_|ConvertFrom-Json})
    foreach($chord in 'Ctrl+F9','Ctrl+F10') {
        $matching=@($requests|Where-Object {$_.process_id -eq $pids['sole-audio'] -and $_.operation -ceq 'IO' -and $_.command -ceq ('!KeyPress:'+$chord)})
        if($matching.Count -ne 1 -or $matching[0].window_id -cne $audio.window_id){throw 'Sole audio audition did not issue its exact one owned real UI input.'}
    }
    $captureIds=@($soleMediaCases[0],$soleMediaCases[1],$soleMediaCases[2],
        'subtitle-recent-menu-1-bar','subtitle-recent-menu-1-transit','subtitle-recent-menu-1-parent','subtitle-recent-menu-1-leaf',
        $soleMediaCases[3],$soleMediaCases[4],
        'subtitle-recent-menu-2-bar','subtitle-recent-menu-2-transit','subtitle-recent-menu-2-parent','subtitle-recent-menu-2-leaf',
        $soleMediaCases[5],$soleMediaCases[6],$soleMediaCases[7])
    if($Report.captures -isnot [array] -or ($Report.captures.id -join ',') -cne ($captureIds -join ',')){throw 'Sole media exact native final-composition capture inventory differs.'}
    Add-Type -AssemblyName System.Drawing
    for($i=0;$i -lt $captureIds.Count;$i++) {
        $id=$captureIds[$i];$capture=$Report.captures[$i];$phaseName=if($i -lt 8){'sole-video'}elseif($i -lt 14){'sole-audio'}else{'sole-missing-video'}
        $metadata=Get-Content (Join-Path $Directory ($id+'-capture.json')) -Raw|ConvertFrom-Json
        foreach($name in 'sequence','process_id','hwnd'){SoleMedia-Require $capture $name ([long]);SoleMedia-Require $metadata $name ([long])}
        if($metadata.success -isnot [bool] -or !$metadata.success -or $capture.sequence -ne $i+1 -or $metadata.sequence -ne $capture.sequence -or
            $metadata.process_id -ne $pids[$phaseName] -or $capture.process_id -ne $metadata.process_id -or $capture.hwnd -ne $metadata.hwnd -or $capture.hwnd -le 0 -or
            $capture.window_id -isnot [string] -or !$capture.window_id -or $capture.window_id -cne $metadata.window_id -or $capture.distinct_colors_lower_bound -lt 8 -or
            $capture.metadata_file -cne ($id+'-capture.json') -or $metadata.filename -cne ('capture-'+$capture.sequence+'.bmp') -or $metadata.error_file -cne '' -or
            $metadata.client_width -le 0 -or $metadata.client_height -le 0 -or $capture.physical_width -ne $metadata.client_width -or $capture.physical_height -ne $metadata.client_height){throw 'Sole media visual evidence lost its actual process/native host/fresh capture identity or rendered dimensions.'}
        if($id -cmatch '^subtitle-recent-menu-[12]-(bar|transit|parent|leaf)$') {
            $part=$Matches[1];$target=Get-Content (Join-Path $Directory ($id+'-target.json')) -Raw|ConvertFrom-Json
            $caption=switch($part){bar {'File'};transit {'Open Subtitles...'};parent {'Recent'};leaf {'1 '+[IO.Path]::GetFileName($f.owner.path)}}
            $chainLength=switch($part){bar {1};transit {2};parent {2};leaf {3}}
            if($target.caption -cne $caption -or $target.control -cne $(if($part -ceq 'bar'){'MenuBarButton'}else{'MenuItemButton'}) -or
                $target.process_id -ne $metadata.process_id -or $target.hwnd -ne $metadata.hwnd -or $target.window_id -cne $metadata.window_id -or
                $target.native_enabled -isnot [bool] -or !$target.native_enabled -or $target.native_visible -isnot [bool] -or !$target.native_visible -or
                $target.owner_chain -isnot [array] -or $target.owner_chain.Count -ne $chainLength -or $target.owner_chain[0].Handle -ne $metadata.hwnd -or
                $target.owner_chain[-1].Handle -ne $hwnds[$phaseName]){throw 'Sole media Recent capture lost its exact menu caption, native target or bounded main-owner chain.'}
            for($j=0;$j -lt $target.owner_chain.Count;$j++) {
                $owner=$target.owner_chain[$j]
                if($owner.ProcessId -ne $metadata.process_id -or $owner.Class -cne 'VczhWindow' -or $owner.Visible -isnot [bool] -or !$owner.Visible -or $owner.Enabled -isnot [bool] -or !$owner.Enabled -or
                    ($j+1 -lt $target.owner_chain.Count -and $owner.Owner -ne $target.owner_chain[$j+1].Handle)){throw 'Sole media Recent capture owner chain contains a foreign, hidden, disabled or disconnected HWND.'}
            }
        }elseif($metadata.hwnd -ne $hwnds[$phaseName]){throw 'Sole media case capture no longer belongs to its exact native main window.'}
        foreach($extension in 'bmp','png') {
            $stream=[IO.File]::OpenRead((Join-Path $Directory ($id+'.'+$extension)));$bitmap=$null
            try {
                $bitmap=[Drawing.Bitmap]::new([IO.Stream]$stream)
                if($bitmap.Width -ne $metadata.client_width -or $bitmap.Height -ne $metadata.client_height){throw 'Sole media native BMP or PNG does not decode to the recorded capture dimensions.'}
            }finally{if($bitmap){$bitmap.Dispose()};$stream.Dispose()}
        }
    }
    $settingsIds=@('video','audio','recovered');$orders=@(@($f.owner.path),@($f.owner.path),@($f.replacement.path,$f.owner.path))
    $videoOrders=@(@($f.replacement_video,$f.video),@($f.replacement_video,$f.video),@($f.video,$f.replacement_video));$audioOrders=@(@(),@($f.audio),@($f.audio))
    for($i=0;$i -lt 3;$i++) {
        $settings=Get-Content (Join-Path $Directory ('sole-'+$settingsIds[$i]+'-settings.json')) -Raw|ConvertFrom-Json
        if($settings.config.App.Auto.'Load Linked Files' -ne 0 -or $settings.config.Video.'Open Audio' -or !$settings.config.App.Auto.Backup -or ($settings.mru.Subtitle -join "`n") -cne ($orders[$i] -join "`n") -or
            ($settings.mru.Video -join "`n") -cne ($videoOrders[$i] -join "`n") -or ($settings.mru.Audio -join "`n") -cne ($audioOrders[$i] -join "`n")){throw 'Sole media post-normal-exit exact shared settings or separate subtitle/video/audio MRUs differ.'}
    }
    $diskMru=Get-Content (Join-Path $Directory 'profile/user/mru.json') -Raw|ConvertFrom-Json
    if(($diskMru.Subtitle -join "`n") -cne (@($f.replacement.path,$f.owner.path) -join "`n") -or ($diskMru.Video -join "`n") -cne (@($f.video,$f.replacement_video) -join "`n") -or
        ($diskMru.Audio -join "`n") -cne $f.audio){throw 'Sole media final persisted Subtitle/Video/Audio MRUs differ.'}
    if($Report.source_receipts -isnot [array] -or $Report.source_receipts.Count -ne 5 -or ($Report.source_receipts.relative_path -join "`n") -cne (@($oracle.source_paths|ForEach-Object {[IO.Path]::GetFileName($_)}) -join "`n")){throw 'Sole media exact original source receipt inventory differs.'}
    for($i=0;$i -lt $Report.source_receipts.Count;$i++) {
        $r=$Report.source_receipts[$i];$original=$oracle.source_inputs[$i]
        if($r.bytes_preserved -isnot [bool] -or !$r.bytes_preserved -or $r.sha256 -cnotmatch '^[A-F0-9]{64}$' -or $original.relative_path -cne $r.relative_path -or $original.sha256 -cne $r.sha256 -or
            (Get-FileHash -LiteralPath (Join-Path $Directory $r.relative_path) -Algorithm SHA256).Hash -cne $r.sha256){throw 'Sole media original source preservation artifact differs.'}
    }
    foreach($fixture in @($f.owner,$f.replacement)) {
        $backup=Join-Path $Directory ('profile/user/autoback/'+[IO.Path]::GetFileNameWithoutExtension($fixture.path)+'.ORIGINAL.ass')
        if(!(Test-Path -LiteralPath $backup) -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($backup)) -cne [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $Directory ([IO.Path]::GetFileName($fixture.path)))))){throw 'Sole media exact primary original-byte backup artifact differs.'}
    }
    if(Test-Path -LiteralPath (Join-Path $Directory ([IO.Path]::GetFileName($f.missing)))){throw 'Sole media missing-video fixture unexpectedly exists.'}
    $uia=$Report.uia_client
    foreach($name in 'normal_exit','aborted','timed_out','output_drained'){SoleMedia-Require $uia $name ([bool])}
    if(!$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or $uia.exit_code -ne 0 -or $uia.requests -ne 2 -or $Report.settings_persisted -isnot [bool] -or !$Report.settings_persisted){throw 'Sole media requires exactly two completed dirty native/UIA observations and settings after three normal exits.'}
}
