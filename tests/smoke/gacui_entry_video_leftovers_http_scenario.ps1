$script:videoLeftoverCases=@(
    'EntryVideoTrackClickDrawsIndependentFrameBarcode',
    'EntryVideoVisibleFrameSpinnerDrawsEverySequentialFrame',
    'EntryVideoConfiguredNextCommandBurstAndReverseRetainSource',
    'EntryVideoVisibleFrameSpinnerBurstRetainsLatestIntent',
    'EntryVideoFrameInputDraftStepEnterAndBlurStayDistinct',
    'EntryVideoBoundaryInputPreservesDirtyDocumentAndTimingDraft',
    'EntryVideoSameProfileRestartPreservesSourceFilesAndClosesNormally'
)
function Check-Process {
    if([Environment]::TickCount64 -ge $SupervisorDeadlineTick-65000 -or $watch.Elapsed.TotalSeconds -ge 600) {throw 'Video leftovers exceeded its immutable 600-second business deadline.'}
    if($session -and $session.Process.HasExited) {throw 'Real entry exited before the video scenario completed.'}
}
function VideoLeftovers-Require($Object,[string]$Name,[type]$Type) {
    if($Name -cnotin $Object.PSObject.Properties.Name -or $Object.$Name -isnot $Type) {throw ('Video observation lacks typed '+$Name)}
}
function VideoLeftovers-Pixels($State,[int]$Frame,[int]$Stripe,[string]$Directory) {
    $v=$State.video
    if($v.frame_width -ne 320 -or $v.frame_height -ne 180 -or !$v.filename -or [IO.Path]::GetFileName($v.filename) -cne $v.filename) {throw 'Video natural-frame artifact has invalid dimensions or filename.'}
    $bytes=[IO.File]::ReadAllBytes((Join-Path $Directory ('profile/artifacts/'+$v.filename)))
    if($bytes.Length -ne 320*180*4) {throw 'Video natural-frame artifact has incomplete RGBA bytes.'}
    $probes=@(for($bit=0;$bit -lt 8;$bit++) {@{x=20+40*$bit;y=60;expected=$(if(($Frame -shr $bit) -band 1){224}else{32})}})+@(@{x=160;y=140;expected=$Stripe})
    foreach($probe in $probes) {
        $offset=4*(320*$probe.y+$probe.x)
        foreach($channel in 0..2) {if([Math]::Abs([int]$bytes[$offset+$channel]-$probe.expected) -gt 4) {throw ('Independent video barcode/source probe differs at frame '+$Frame+', x='+$probe.x+', channel='+$channel)}}
    }
}
function VideoLeftovers-Source($State,$Fixture,[long]$Generation) {
    $v=$State.video
    foreach($name in 'loaded','opening','frame_pending','playback_request_pending','current_frame_drawn','failed') {VideoLeftovers-Require $v $name ([bool])}
    foreach($name in 'frame_count','source_generation','requested_frame','displayed_frame','frame_number','drawn_frame_number','frame_revision','upload_revision','drawn_revision') {VideoLeftovers-Require $v $name ([long])}
    VideoLeftovers-Require $v 'last_frame_error' ([string])
    if($v.failed -or $v.open_error -or $v.last_frame_error -or $v.subtitles_error) {throw 'Actual video open/decode/subtitle/presentation failed.'}
    if($v.path -cne $Fixture.path -or $v.selected_provider -cne 'FFmpegSource' -or $v.frame_count -ne $Fixture.frames -or
       $v.source_generation -ne $Generation -or $Generation -le 0 -or $State.audio.loaded -or $State.audio.opening -or $State.audio.playback.playing) {throw 'Video source, provider or paused-only audio boundary changed.'}
}
function VideoLeftovers-Drawn([string]$Id,$Fixture,[int]$Frame,[long]$Generation) {
    $sample=Grid-Wait $Id {param($s)
        VideoLeftovers-Source $s $Fixture $Generation
        $v=$s.video
        $v.loaded -and !$v.opening -and !$v.frame_pending -and !$v.playback_request_pending -and !$v.subtitles_pending -and $v.subtitles_ready -and
            $v.current_frame_drawn -and $v.requested_frame -eq $Frame -and $v.displayed_frame -eq $Frame -and $v.frame_number -eq $Frame -and
            $v.drawn_frame_number -eq $Frame -and $v.upload_revision -eq $v.drawn_revision -and $v.drawn_revision -gt 0}
    $v=$sample.state.video
    if(!$v.host.visible -or !$v.host.display_host_matches -or $v.host.process_id -ne $session.Process.Id -or
       $v.host.window_id -cne $sample.state.window_id -or $v.host.hwnd -ne $sample.state.hwnd) {throw 'Drawn video is not owned by the observed main HWND.'}
    VideoLeftovers-Pixels $sample.state $Frame $Fixture.stripe $outputPath
    return $sample
}
function VideoLeftovers-Target($Sample,[string]$Name) {
    $b=$Sample.state.video.($Name+'_bounds');$main=Entry-Window $Sample.tree
    $matches=@(Entry-Nodes $main | Where-Object {
        $node=$_.node
        $node.control -and $node.bounds -and @('x1','y1','x2','y2'|Where-Object {$node.bounds.$_ -ne $b.$_}).Count -eq 0 -and
            $node.control -ceq $(if($Name -ceq 'seek'){'HTracker'}elseif($Name -ceq 'frame_input'){'SinglelineTextBox'}else{'Button'})
    })
    if($matches.Count -ne 1) {throw ('Actual '+$Name+' control is not uniquely identified by its current owner bounds.')}
    $target=$matches[0]
    if(!(Grid-InMainClient (Grid-MainClient $Sample) $b) -or !(Entry-Visible $target.node $main)) {throw 'Video input control is not fully contained in the actual owned native client.'}
    foreach($ancestor in $target.ancestors) {
        if($ancestor.bounds -and $ancestor.bounds.x2 -gt $ancestor.bounds.x1 -and $ancestor.bounds.y2 -gt $ancestor.bounds.y1 -and
           !(Entry-Visible $target.node ([pscustomobject]@{bounds=$ancestor.bounds}))) {throw 'Video input control is clipped by a current ancestor.'}
    }
    return [pscustomobject]@{node=$target.node;window=$main;ancestors=$target.ancestors}
}
function VideoLeftovers-Record([string]$Id,$Sample,$Fixture,[int]$Frame,[string]$Kind) {
    $file='video-leftovers-'+$phase+'-'+$Id+'.json'
    $sample.state|ConvertTo-Json -Depth 25|Set-Content (Join-Path $outputPath $file) -Encoding utf8NoBOM
    $result.video_checkpoints+=@{id=$Id;phase=$phase;kind=$Kind;state_file=$file;expected_frame=$Frame;source=[IO.Path]::GetFileName($Fixture.path);stripe=$Fixture.stripe;sequence=$sample.state.sequence;process_id=$session.Process.Id;hwnd=$sample.state.hwnd;source_generation=$sample.state.video.source_generation}
}
function VideoLeftovers-BurstGeometry($Before,$After,[string]$Control) {
    $first=VideoLeftovers-Target $Before $Control;$last=VideoLeftovers-Target $After $Control
    if($Before.state.hwnd -ne $After.state.hwnd -or $Before.state.window_id -cne $After.state.window_id) {throw 'Video burst changed its actual native window identity.'}
    foreach($axis in 'x1','y1','x2','y2') {
        if($first.node.bounds.$axis -ne $last.node.bounds.$axis -or $first.window.bounds.$axis -ne $last.window.bounds.$axis) {throw 'Video burst changed the frozen input allocation or window bounds.'}
    }
}
function VideoLeftovers-InputReceipt($Sample,[string]$Kind,[int]$Expected,$Bounds,[string]$Key='') {
    $result.video_inputs+=@{phase=$phase;kind=$Kind;expected_frame=$Expected;before_sequence=$Sample.state.sequence;window_id=$Sample.state.window_id;hwnd=$Sample.state.hwnd;bounds=$Bounds;key=$Key;tick=[Environment]::TickCount64}
}
function VideoLeftovers-Button($Sample,[string]$Name,[int]$Expected,$Fixture,[long]$Generation,[switch]$NoDrawWait) {
    $target=VideoLeftovers-Target $Sample $Name
    if(!$Sample.state.video.($Name+'_enabled')) {throw ('Expected enabled video button '+$Name)}
    VideoLeftovers-InputReceipt $Sample $Name $Expected $target.node.bounds
    Entry-ClickTarget $target
    $after=Grid-Observe ($Name+'-requested-'+$Expected)
    VideoLeftovers-Source $after.state $Fixture $Generation
    if($after.state.video.requested_frame -ne $Expected) {throw 'Actual video button did not request the independently expected frame.'}
    Grid-PreserveEditor $after $script:videoEditorBaseline
    VideoLeftovers-Record ($Name+'-request-'+$Expected) $after $Fixture $Expected 'request'
    if($NoDrawWait) {return $after}
    return VideoLeftovers-Drawn ($Name+'-drawn-'+$Expected) $Fixture $Expected $Generation
}
function VideoLeftovers-Fixtures {
    $fixtures=@()
    foreach($spec in @(@{id='cfr';file='cfr-aac.mp4';frames=80;stripe=96;hash='5705BE9DD458028C9D2EB41401B5156B358FABAAC80D13D5AFC9B13E590F8800'},@{id='vfr';file='vfr-opus.mkv';frames=64;stripe=160;hash='C7765D5EB4A433DC66A584B08287A4B5897EB58DC3E55CFE18BE6483E0D8ED01'})) {
        $source=Join-Path $repo ('tests/fixtures/media-seek/'+$spec.file)
        if((Get-FileHash -Algorithm SHA256 -LiteralPath $source).Hash -cne $spec.hash) {throw 'Owned media fixture differs from its committed independent oracle.'}
        $path=Join-Path $outputPath ($spec.id+' video 日本語 Ω'+[IO.Path]::GetExtension($spec.file));Copy-Item -LiteralPath $source -Destination $path
        $fixtures+=@{id=$spec.id;path=$path;frames=$spec.frames;stripe=$spec.stripe;sha256=$spec.hash}
    }
    return ,$fixtures
}
function VideoLeftovers-Run {
    $result.video_checkpoints=@();$result.video_inputs=@();$result.video_cases=@();$result.video_sources=@();$result.video_lifetimes=@()
    $result.budget=@{business_seconds=600;cleanup_seconds=60;supervisor_seconds=665;outer_guard_seconds=700;request_seconds=3;new_diagnostic_allowance=3;new_postfix_allowance=1}
    $result.historical_media_identity='not_recorded';$result.physical_audio_tested=$false;$result.wx_like_changed=$false
    $config=Get-Content (Join-Path $repo 'src/libresrc/default_config.json') -Raw|ConvertFrom-Json -AsHashtable
    $config.App.Language='en_US';$config.App.'First Start'=$false;$config.App.Auto.Save=$false;$config.App.Auto.'Save on Every Change'=$false;$config.App.Auto.Backup=$false;$config.App.Auto.'Load Linked Files'=0
    $config.Discord.Enabled=$false;$config.Audio.Auto.Commit=$false;$config.Video.Provider='ffmpegsource';$config.Video.'Open Audio'=$false;$config.Video.'Script Resolution Mismatch'=0;$config.Video.'Subtitle Sync'=$false
    $config.Video.Detached.Enabled=$false;$config.Video.'Secondary Subtitles'.Enabled=$false;$config.Video.'Secondary Subtitles'.'Auto Load From Video'=$false
    $config.Subtitle.Grid.'Show Folding Column'=$true;$config.Subtitle.Grid.'Hide Overrides'=0;$config.Subtitle.Grid.'Focus Allow'=$true;$config.Subtitle.'Edit Box'.'Display Height'=180
    $config.Path.Last.Subtitles=$outputPath;$config.Path.Last.Video=$outputPath
    $config|ConvertTo-Json -Depth 30|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"subtitle/open":["Ctrl-O"],"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"],"video/focus_seek":["F6"],"video/frame/next":["F9"],"video/frame/prev":["F8"]}}')
    $result.configured_hotkeys=@{context='Default';next='F9';previous='F8';seek_focus='F6';default_parity_claimed=$false}
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-visual-workflow.ass.in'))
    $header=(@($template -split '\r?\n'|Where-Object {$_ -notmatch '^(Dialogue|Comment):'}) -join "`n").TrimEnd()
    $script:gridStyles=@($header -split '\r?\n'|Where-Object {$_ -cmatch '^Style:'})
    $events=@('Dialogue: 0,0:00:10.00,0:00:12.00,Default,Actor Ω,0,0,0,fx,{\i1}Video source café 日本語',
        'Dialogue: 2,0:00:12.00,0:00:14.00,Default,Actor B,12,23,34,,Second line Ω',
        'Comment: 0,0:00:14.00,0:00:15.00,Default,,0,0,0,,Retained comment',
        'Dialogue: 0,0:00:15.00,0:00:17.00,Default,,0,0,0,,Fourth line')
    $document=Join-Path $outputPath 'Video owner 日本語 Ω.ass';[IO.File]::WriteAllText($document,$header+"`n"+($events -join "`n")+"`n",[Text.UTF8Encoding]::new($false))
    $sourceBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($document));$fixtures=VideoLeftovers-Fixtures
    $script:gridSequence=0
    foreach($fixture in $fixtures) {
        Check-Process;$script:gridIdentity=$null
        $null=Entry-Start ('video-'+$fixture.id);$session.Resize(1600,1000);Entry-Picker $document
        $loaded=Grid-WaitDocumentBinding ('video-'+$fixture.id+'-document') $document 4
        $script:gridIdentity=@{instance=$loaded.state.grid.instance;hwnd=$loaded.state.hwnd;window=$loaded.state.window_id}
        Grid-Content $loaded $events 0 @(0)
        Entry-Picker $fixture.path -Video
        $opened=Grid-Wait ('video-'+$fixture.id+'-opened') {param($s) $s.video.loaded -and !$s.video.opening -and $s.video.path -ceq $fixture.path}
        $generation=[long]$opened.state.video.source_generation
        $opened=VideoLeftovers-Drawn 'initial-frame' $fixture 0 $generation
        $result.video_sources+=@{phase=$phase;source=[IO.Path]::GetFileName($fixture.path);fixture=$fixture.id;frames=$fixture.frames;stripe=$fixture.stripe;sha256=$fixture.sha256;source_generation=$generation;selected_provider=$opened.state.video.selected_provider;process_id=$session.Process.Id}
        Entry-TypeTarget (Grid-Field $opened 'body') ('Edited '+$fixture.id+' café 日本語')
        $edited=Grid-Wait 'live-body-edit' {param($s) $s.grid.fields.body.text -ceq ('Edited '+$fixture.id+' café 日本語') -and $s.document.modified -and $s.document.can_undo}
        Entry-TypeTarget (Grid-Field $edited 'end') '0:00:13.77'
        $draft=Grid-Wait 'independent-timing-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:13.77'}
        $script:videoEditorBaseline=$draft
        $fresh=Grid-Observe 'track-input-geometry';$track=VideoLeftovers-Target $fresh 'seek';$b=$track.node.bounds
        $width=$b.x2-$b.x1;$x=[int][Math]::Floor(($width-1)*0.45);$y=[int][Math]::Floor(($b.y1+$b.y2)/2)
        $maximum=$fresh.state.video.seek_total_size-$fresh.state.video.seek_page_size
        if(!$fresh.state.video.seek_enabled -or $width -le 1 -or $maximum -ne $fixture.frames-1) {throw 'Real seek track has invalid enabled state or extent.'}
        $expected=[int][Math]::Floor(($x*$maximum+[Math]::Floor(($width-1)/2))/($width-1))
        $pointX=$b.x1+$x
        $buttons=@(Entry-Nodes $track.window|Where-Object {$_.node.control -ceq 'Button' -and $_.node.bounds.x1 -le $pointX -and $_.node.bounds.x2 -gt $pointX -and $_.node.bounds.y1 -le $y -and $_.node.bounds.y2 -gt $y})
        if($buttons.Count) {throw 'Chosen blank track point hits a thumb or another button.'}
        $result.video_inputs+=@{phase=$phase;kind='track';expected_frame=$expected;before_sequence=$fresh.state.sequence;window_id=$fresh.state.window_id;hwnd=$fresh.state.hwnd;bounds=$b;x=$pointX;y=$y;tick=[Environment]::TickCount64}
        $null=Entry-Request 'IO' $track.window.windowId ('!LeftClick:'+($pointX)+','+$y)
        $sample=VideoLeftovers-Drawn 'track-drawn' $fixture $expected $generation;Grid-PreserveEditor $sample $videoEditorBaseline
        VideoLeftovers-Record 'track' $sample $fixture $expected 'drawn';$null=Entry-CaptureImage ('video-'+$fixture.id+'-track') $sample.tree
        $result.video_cases+=@{name=$videoLeftoverCases[0];phase=$phase;status='passed'}
        for($i=0;$i -lt 8;$i++) {
            $fresh=Grid-Observe ('next-geometry-'+$i);$expected++
            $sample=VideoLeftovers-Button $fresh 'frame_up' $expected $fixture $generation
            VideoLeftovers-Record ('sequential-'+$i) $sample $fixture $expected 'drawn'
        }
        $result.video_cases+=@{name=$videoLeftoverCases[1];phase=$phase;status='passed'}
        $burst=Grid-Observe 'canonical-focus-before';if(!$burst.state.video.seek_focused){Entry-Key 'F6';$burst=Grid-Wait 'canonical-seek-focus' {param($s) $s.video.seek_focused}}
        $target=VideoLeftovers-Target $burst 'seek'
        if(!$burst.state.video.next_command_enabled -or $expected+12 -ge $fixture.frames) {throw 'Configured Next burst has no enabled interior command range.'}
        for($i=0;$i -lt 12;$i++) {
            $expected++;VideoLeftovers-InputReceipt $burst 'configured-next-burst' $expected $target.node.bounds 'F9'
            $null=Entry-Request 'IO' $target.window.windowId '!KeyPress:F9'
        }
        $sample=Grid-Observe 'canonical-burst-requested';VideoLeftovers-BurstGeometry $burst $sample 'seek';VideoLeftovers-Source $sample.state $fixture $generation
        VideoLeftovers-Record 'canonical-burst-requested' $sample $fixture $expected 'request'
        if($sample.state.video.requested_frame -ne $expected) {throw ('Configured Next burst requested '+$sample.state.video.requested_frame+' instead of '+$expected)}
        Grid-PreserveEditor $sample $videoEditorBaseline
        $sample=VideoLeftovers-Drawn 'canonical-burst-final' $fixture $expected $generation;VideoLeftovers-Record 'canonical-burst-final' $sample $fixture $expected 'drawn'
        for($i=0;$i -lt 4;$i++) {
            $fresh=Grid-Observe ('reverse-geometry-'+$i);$target=VideoLeftovers-Target $fresh 'seek';$expected--
            if(!$fresh.state.video.previous_command_enabled) {throw 'Configured Previous is unexpectedly disabled.'}
            VideoLeftovers-InputReceipt $fresh 'configured-previous' $expected $target.node.bounds 'F8'
            $null=Entry-Request 'IO' $target.window.windowId '!KeyPress:F8'
            $sample=VideoLeftovers-Drawn ('reverse-'+$i) $fixture $expected $generation;Grid-PreserveEditor $sample $videoEditorBaseline
            VideoLeftovers-Record ('reverse-'+$i) $sample $fixture $expected 'drawn'
        }
        $result.video_cases+=@{name=$videoLeftoverCases[2];phase=$phase;status='passed'}
        $burst=Grid-Observe 'spinner-burst-geometry';$target=VideoLeftovers-Target $burst 'frame_up'
        if(!$burst.state.video.frame_up_enabled -or $expected+12 -ge $fixture.frames) {throw 'Visible spinner burst has no enabled interior range.'}
        for($i=0;$i -lt 12;$i++) {
            $expected++;VideoLeftovers-InputReceipt $burst 'visible-spinner-burst' $expected $target.node.bounds
            Entry-ClickTarget $target
        }
        $sample=Grid-Observe 'spinner-burst-requested';VideoLeftovers-BurstGeometry $burst $sample 'frame_up';VideoLeftovers-Source $sample.state $fixture $generation
        VideoLeftovers-Record 'spinner-burst-requested' $sample $fixture $expected 'request'
        if($sample.state.video.requested_frame -ne $expected) {throw ('Visible frame-spinner burst requested '+$sample.state.video.requested_frame+' instead of '+$expected+'; input text='+$sample.state.video.frame_input_text)}
        Grid-PreserveEditor $sample $videoEditorBaseline
        $sample=VideoLeftovers-Drawn 'spinner-burst-final' $fixture $expected $generation;VideoLeftovers-Record 'spinner-burst-final' $sample $fixture $expected 'drawn'
        $result.video_cases+=@{name=$videoLeftoverCases[3];phase=$phase;status='passed'}
        Entry-TypeTarget (VideoLeftovers-Target $sample 'frame_input') '20'
        $typed=Grid-Observe 'focused-frame-draft-20'
        if(!$typed.state.video.frame_input_focused -or $typed.state.video.frame_input_text -cne '20' -or $typed.state.video.requested_frame -ne $expected -or $typed.state.video.frame_revision -ne $sample.state.video.frame_revision) {throw 'Typing a focused frame draft sought before step or Enter.'}
        Grid-PreserveEditor $typed $videoEditorBaseline
        $sample=VideoLeftovers-Button $typed 'frame_up' 21 $fixture $generation
        if(!$sample.state.video.frame_input_focused -or $sample.state.video.frame_input_text -cne '21') {throw 'Visible spinner did not step the focused frame draft.'}
        VideoLeftovers-Record 'focused-step' $sample $fixture 21 'drawn'
        Entry-TypeTarget (VideoLeftovers-Target $sample 'frame_input') '18'
        $typed=Grid-Observe 'focused-frame-draft-18'
        if(!$typed.state.video.frame_input_focused -or $typed.state.video.frame_input_text -cne '18' -or $typed.state.video.requested_frame -ne 21 -or $typed.state.video.frame_revision -ne $sample.state.video.frame_revision) {throw 'Replacement focused frame draft committed before Enter.'}
        Entry-Key 'Enter';$sample=VideoLeftovers-Drawn 'focused-enter' $fixture 18 $generation
        Grid-PreserveEditor $sample $videoEditorBaseline;VideoLeftovers-Record 'focused-enter' $sample $fixture 18 'drawn'
        Entry-TypeTarget (VideoLeftovers-Target $sample 'frame_input') '26'
        $typed=Grid-Observe 'focused-frame-draft-26'
        if(!$typed.state.video.frame_input_focused -or $typed.state.video.frame_input_text -cne '26' -or $typed.state.video.requested_frame -ne 18) {throw 'Frame blur precondition lacks an independent focused draft.'}
        Entry-Key 'F6';$blurred=Grid-Observe 'frame-draft-blurred'
        if($blurred.state.video.frame_input_focused -or !$blurred.state.video.seek_focused -or $blurred.state.video.frame_input_text -cne '18' -or $blurred.state.video.requested_frame -ne 18 -or $blurred.state.video.frame_revision -ne $sample.state.video.frame_revision) {throw 'Frame focus loss committed its draft instead of restoring the presented frame.'}
        Grid-PreserveEditor $blurred $videoEditorBaseline
        $target=VideoLeftovers-Target $blurred 'seek';VideoLeftovers-InputReceipt $blurred 'configured-next-after-blur' 19 $target.node.bounds 'F9'
        $null=Entry-Request 'IO' $target.window.windowId '!KeyPress:F9'
        $sample=VideoLeftovers-Drawn 'next-after-blur' $fixture 19 $generation
        if($sample.state.video.frame_input_text -cne '19') {throw 'Unfocused frame readout did not follow the actually presented frame.'}
        Grid-PreserveEditor $sample $videoEditorBaseline;VideoLeftovers-Record 'next-after-blur' $sample $fixture 19 'drawn'
        $result.video_cases+=@{name=$videoLeftoverCases[4];phase=$phase;status='passed'}
        $focus=Grid-Observe 'boundary-focus';if(!$focus.state.video.seek_focused){Entry-Key 'F6';$null=Grid-Wait 'seek-focused' {param($s) $s.video.seek_focused}}
        Entry-Key 'Home';$sample=VideoLeftovers-Drawn 'first-frame' $fixture 0 $generation;VideoLeftovers-Record 'home' $sample $fixture 0 'drawn'
        if($sample.state.video.previous_command_enabled -or !$sample.state.video.next_command_enabled) {throw 'First video boundary has incorrect Previous/Next command enablement.'}
        Entry-Key 'End';$sample=VideoLeftovers-Drawn 'last-frame' $fixture ($fixture.frames-1) $generation;VideoLeftovers-Record 'end' $sample $fixture ($fixture.frames-1) 'drawn'
        if($sample.state.video.next_command_enabled -or !$sample.state.video.previous_command_enabled) {throw 'Last video boundary has incorrect Previous/Next command enablement.'}
        $fresh=Grid-Observe 'disabled-next-geometry';$target=VideoLeftovers-Target $fresh 'seek'
        VideoLeftovers-InputReceipt $fresh 'disabled-configured-next' ($fixture.frames-1) $target.node.bounds 'F9'
        $null=Entry-Request 'IO' $target.window.windowId '!KeyPress:F9'
        $sample=Grid-Observe 'disabled-next-inert';VideoLeftovers-Source $sample.state $fixture $generation
        if($sample.state.video.requested_frame -ne $fixture.frames-1 -or $sample.state.video.frame_revision -ne $fresh.state.video.frame_revision) {throw 'Disabled Next changed the terminal frame request or accepted revision.'}
        Grid-PreserveEditor $sample $videoEditorBaseline;VideoLeftovers-Record 'disabled-next' $sample $fixture ($fixture.frames-1) 'drawn'
        $null=Entry-CaptureImage ('video-'+$fixture.id+'-end') $sample.tree
        $result.video_cases+=@{name=$videoLeftoverCases[5];phase=$phase;status='passed'}
        Grid-Focus $sample 1;$rebound=Grid-Wait 'discard-only-timing-draft' {param($s) $s.document.active_row -eq 1 -and !$s.document.draft}
        Entry-Key 'Ctrl+Z';$restored=Grid-Wait 'undo-body' {param($s) !$s.document.modified -and !$s.document.can_undo -and $s.document.can_redo -and !$s.document.draft}
        if(($restored.state.ass.events -join "`n") -cne ($events -join "`n")) {throw 'Undo after media input did not restore the complete original subtitle event sequence.'}
        if([Convert]::ToBase64String([IO.File]::ReadAllBytes($document)) -cne $sourceBytes -or (Get-FileHash -Algorithm SHA256 -LiteralPath $fixture.path).Hash -cne $fixture.sha256) {throw 'Video workflow modified its subtitle or media source file.'}
        $result.video_lifetimes+=@{phase=$phase;process_id=$session.Process.Id;hwnd=$restored.state.hwnd;window_id=$restored.state.window_id;dpi=(Grid-MainClient $restored).dpi;final_sequence=$restored.state.sequence;source_unchanged=$true}
        Entry-Stop;$script:gridIdentity=$null
        $persisted=Entry-Config
        if($persisted.Video.Provider -cne 'ffmpegsource' -or $persisted.Video.'Open Audio' -or $persisted.App.Auto.'Load Linked Files' -ne 0) {throw 'Normal exit changed the selected video/profile contract.'}
    }
    $result.video_cases+=@{name=$videoLeftoverCases[6];phase='both-lifetimes';status='passed'}
    $result.assertions=@($videoLeftoverCases)
}
function Entry-Scenario {VideoLeftovers-Run}
function Assert-VideoLeftoversReport($Report,[string]$Directory) {
    foreach($name in 'business_elapsed_ms','cleanup_elapsed_ms') {VideoLeftovers-Require $Report $name ([long])}
    foreach($name in 'video_cases','video_sources','video_lifetimes','video_inputs','video_checkpoints','assertions','launches','failures','captures') {VideoLeftovers-Require $Report $name ([array])}
    $expectedCases=@(foreach($phaseName in 'video-cfr','video-vfr') {foreach($caseName in $videoLeftoverCases[0..5]) {$phaseName+':'+$caseName}})+@('both-lifetimes:'+$videoLeftoverCases[6])
    if($Report.scenario -cne 'real-entry-video-leftovers' -or $Report.status -cne 'passed' -or !$Report.normal_exit -or
       $Report.business_elapsed_ms -ge 600000 -or $Report.cleanup_elapsed_ms -ge 60000 -or $Report.video_cases.Count -ne 13 -or
       $Report.failures.Count -or $Report.captures.Count -ne 4 -or
       (@($Report.video_cases|ForEach-Object {$_.phase+':'+$_.name}) -join ',') -cne ($expectedCases -join ',') -or
       @($Report.video_cases|Where-Object status -CNE 'passed').Count -or ($Report.assertions -join ',') -cne ($videoLeftoverCases -join ',')) {throw 'Video leftovers report is incomplete, failed or outside its fixed budget.'}
    if($Report.launches.Count -ne 2 -or $Report.video_sources.Count -ne 2 -or $Report.video_lifetimes.Count -ne 2 -or
       ($Report.video_sources.fixture -join ',') -cne 'cfr,vfr' -or @($Report.launches|Where-Object exit_code -NE 0).Count -or
       @($Report.launches.process_id|Sort-Object -Unique).Count -ne 2) {throw 'Video leftovers lacks two normal same-profile source lifetimes.'}
    foreach($source in $Report.video_sources) {
        $checkpoints=@($Report.video_checkpoints|Where-Object phase -CEQ $source.phase)
        $drawn=@($checkpoints|Where-Object kind -CEQ 'drawn')
        if($drawn.Count -ne 21 -or $checkpoints.Count -ne 32 -or $source.selected_provider -cne 'FFmpegSource') {throw 'Video checkpoint inventory or real provider differs from the declared finite sequence.'}
        foreach($checkpoint in $checkpoints) {
            $state=Get-Content -Raw (Join-Path $Directory $checkpoint.state_file)|ConvertFrom-Json
            if(!$state.success -or $state.sequence -ne $checkpoint.sequence -or $state.process_id -ne $source.process_id -or
               $state.video.source_generation -ne $source.source_generation -or $state.video.requested_frame -ne $checkpoint.expected_frame) {throw 'Video checkpoint identity/request differs from its input receipt.'}
            if($checkpoint.kind -ceq 'drawn') {
                $v=$state.video
                if(!$v.current_frame_drawn -or $v.displayed_frame -ne $checkpoint.expected_frame -or $v.drawn_frame_number -ne $checkpoint.expected_frame -or $v.frame_number -ne $checkpoint.expected_frame -or $v.drawn_revision -ne $v.upload_revision) {throw 'Video checkpoint did not prove accepted/uploaded/drawn agreement.'}
                VideoLeftovers-Pixels $state $checkpoint.expected_frame $source.stripe $Directory
            }
        }
    }
}
