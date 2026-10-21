$script:videoInsertMenuSequence=0
function VideoInsert-Commands($Sample,[bool]$Enabled) {
    foreach($mode in 'before','after') {
        $command='subtitle/insert/'+$mode+'/videotime';$state=$Sample.state.grid.fold_commands.$command
        foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
        if(!$state.exists -or $state.enabled -ne $Enabled) {throw ('Video-time insertion command disagrees with its drawn-frame or draft prerequisite: '+$command)}
    }
}
function VideoInsert-Menu([string]$Mode) {
    $script:videoInsertMenuSequence++;$id='video-insert-menu-'+$videoInsertMenuSequence;$command='subtitle/insert/'+$Mode+'/videotime'
    $before=FrameSplit-Ready ($id+'-presented');$state=$before.state.grid.fold_commands.$command
    foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
    if(!$state.exists -or !$state.enabled) {throw ('Video-time insertion is unavailable before actual default XML menu input: '+$command)}
    Entry-ClickTarget (Folding-MenuTarget $script:videoInsertCaptions.subtitle ($id+'-bar') -MenuBar)
    $captions=@($script:videoInsertCaptions.normal_before,$script:videoInsertCaptions.normal_after,$script:videoInsertCaptions.before,$script:videoInsertCaptions.after)
    $tree=Entry-Wait {param($t) @(foreach($popup in $t.Popups) {Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -cin $captions}}).Count -eq 4}
    $items=@(foreach($popup in $tree.Popups) {Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -cin $captions}})|Sort-Object {$_.node.bounds.y1}
    if((@($items|ForEach-Object {Entry-NodeText $_.node}) -join ',') -cne ($captions -join ',')) {throw 'Actual localized Subtitle menu lost the ordinary-before/ordinary-after/video-before/video-after insertion grouping.'}
    Entry-ClickTarget (Folding-MenuTarget $script:videoInsertCaptions.$Mode ($id+'-item'))
    if($command -cnotin $result.commands) {$result.commands+=$command}
}
function VideoInsert-Events($Events,[int]$Slot,[string]$Start,[string]$End,[string]$Style) {
    return ,(@($Events|Select-Object -First $Slot)+@('Dialogue: 0,'+$Start+','+$End+','+$Style+',,0,0,0,,')+@($Events|Select-Object -Skip $Slot))
}
function VideoInsert-Groups($Groups,[int]$Slot) {
    return ,@(foreach($group in $Groups) {Folding-Group $group.id ($group.start+[int]($group.start -ge $Slot)) ($group.end+[int]($group.end -ge $Slot)) $group.collapsed})
}
function VideoInsert-Guard([string]$Id,$Sample,$Before,$Expected,[bool]$Timing) {
    $null=Folding-Check $Sample $Expected.events $Expected.groups $Expected.foreign $Expected.active $Expected.selected $Expected.anchor $true $Expected.ids
    VideoInsert-Commands $Sample $false
    if($Sample.state.document.draft -ne $Timing -or $Sample.state.document.committed_revision -ne $Before.state.document.committed_revision -or
        $Sample.state.document.modified -ne $Before.state.document.modified -or $Sample.state.document.can_undo -ne $Before.state.document.can_undo -or
        $Sample.state.document.can_redo -ne $Before.state.document.can_redo) {throw ('Video-time insertion draft guard changed complete source or committed history: '+$Id)}
}
function Entry-Scenario {
    $result.commands=@()
    $script:videoInsertCaptions=@{subtitle='Subtitle';normal_before='Insert (before)';normal_after='Insert (after)';before='Before Current, at Video Time';after='After Current, at Video Time'}
    $script:frameSplitCaptions=@{subtitle='Subtitle';before='Split lines before current frame';after='Split lines after current frame';jump='Jump to';frame='Frame:';ok='OK'}
    $script:cursorSplitCaptions=@{subtitle='Subtitle';estimate='Split at cursor (estimate times)';preserve='Split at cursor (preserve times)';video='Split at cursor (at video frame)'}
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Timing=@{'Default Duration'=1370};Audio=@{Auto=@{Commit=$false}};Subtitle=@{Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}};Video=@{'Script Resolution Mismatch'=0;'Subtitle Sync'=$false;'Open Audio'=$false;Dummy=@{Last=@{Width=640;Height=480;Length=300};FPS=25.0}}}
    $config|ConvertTo-Json -Depth 16|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"],"video/jump":["Ctrl-G"]}}')
    $raw=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-structural-editing.ass.in')) -replace '(PlayResX|LayoutResX): 320','$1: 640' -replace '(PlayResY|LayoutResY): 180','$1: 480'
    $lines=$raw -split '\r?\n';$events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'}|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
    if($events.Count -ne 64) {throw 'Video-time insertion fixture must retain its explicit sixty-four-row complete ASS inventory.'}
    Grid-EditEvent $events 1 1 '0:00:01.00';Grid-EditEvent $events 1 2 '0:00:03.40';Grid-EditEvent $events 1 9 '{\i1}café 東京 😀 Ω'
    $script:foldingStyles=@($lines|Where-Object {$_ -cmatch '^Style:'});$script:foldingInfo=@(($raw -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -match '^[^\[;\s][^:]*:'})
    $script:foldingAttachments=@("filename: structural-payload.bin`r`n!!!!`r`n")
    $marked=@($events)
    foreach($pair in @(@(0,'{=0}'),@(3,'{=0=1}'),@(5,'{=2}'),@(11,'{=3}'),@(13,'{=4}'))) {$p=$marked[$pair[0]].Split(',',10);$p[9]=$pair[1]+$p[9];$marked[$pair[0]]=$p -join ','}
    $eventIndex=0;$generated=@(foreach($line in $lines) {if($line -cmatch '^(Dialogue|Comment):') {$marked[$eventIndex];$eventIndex++} else {$line}})
    $path=Join-Path $outputPath 'video-time insertion 日本語 Ω.ass';[IO.File]::WriteAllText($path,($generated -join "`n"))
    $groups=@((Folding-Group '101' 3 5 $true),(Folding-Group '202' 11 13 $false))
    $inputHash=Folding-Disk $path $events $groups @(0,3) 'video-insert-input'
    $cfrCases=@(
        @{name='CfrFirstFrameBeforeClampsStartButRetainsLegacyDurationEndpoint';mode='before';frame=0;row=1;slot=1;start='0:00:00.00';end='0:00:01.35'},
        @{name='CfrInteriorAfterUsesStartBoundaryAndFreshDefaults';mode='after';frame=50;row=1;slot=2;start='0:00:01.98';end='0:00:03.35'},
        @{name='CfrLastFrameBeforeCommentCopiesOnlyStyle';mode='before';frame=299;row=2;slot=2;start='0:00:11.94';end='0:00:13.31'}
    )
    $vfrPath=Join-Path $outputPath 'video-insert alternating 日本語.txt';$timestamps=@(for($i=0;$i -lt 300;$i++) {[int][Math]::Floor($i/2.0)*120+$(if($i%2){40}else{0})})
    @('# timecode format v2')+$timestamps|Set-Content -LiteralPath $vfrPath -Encoding utf8NoBOM
    [ordered]@{events=@($events);configured_duration_ms=1370;cfr_cases=$cfrCases;vfr_timestamp_sample=@($timestamps[0..12]);vfr_frame50_exact_ms=3000;vfr_frame50_start_ms=2960;vfr_frame50_end_ms=4330;scenario_deadline_seconds=600;initial_native_attempts=1}|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'video-insert-literal-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'video-insert-first';$session.Resize(1920,1000);Entry-Picker $path
    $initial=Folding-Wait 'video-insert-initial' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64}
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id};$ids=@($initial.state.ass.row_ids)
    $null=CursorSplit-Check 'video-insert-initial' $initial (CursorSplit-Expected $events $groups @(0,3) $ids 0 @(0) 0 $false)
    if($initial.state.document.can_undo -or $initial.state.document.can_redo -or @($ids|Sort-Object -Unique).Count -ne 64 -or $initial.state.video.loaded -or $initial.state.grid.visible_rows -ge $initial.state.grid.total_rows) {throw 'Video insertion requires clean history, unique IDs, folded offscreen complete source and no linked video.'}
    VideoInsert-Commands $initial $false
    Entry-Evidence 'EntryVideoInsertInitialCompleteAssAndNoVideoGuards' $initial.tree -Image
    Entry-Dummy;$video=Grid-Wait 'video-insert-dummy-ready' {param($s)
        if($s.video.failed) {throw 'Actual video insertion presentation failed.'}
        $s.video.loaded -and !$s.video.opening -and $s.video.current_frame_drawn -and !$s.video.frame_pending -and $s.video.drawn_frame_number -eq 0}
    $script:frameSplitVideoGeneration=$video.state.video.source_generation;$script:frameSplitTimingRevision=$video.state.video.timing_revision;$script:frameSplitCurrentFrame=0
    $current=Sorting-Select (Folding-Wait 'video-insert-video-ready') @(1);$current=CursorSplit-Caret $current 10 13
    VideoInsert-Commands (FrameSplit-Ready 'video-insert-initial-presented') $true
    $baseline=CursorSplit-Expected $events $groups @(0,3) $ids 1 @(1) 1 $false 10 13
    Entry-TypeTarget (Grid-Field $current 'actor') '未提交 insert Ω😀';$draft=Grid-Wait 'video-insert-actor-draft' {param($s) $s.grid.fields.actor.text -ceq '未提交 insert Ω😀'}
    VideoInsert-Guard 'video-insert-actor-draft' $draft $current $baseline $false
    Entry-TypeTarget (Grid-Field $draft 'actor') '分割者';$current=Folding-Wait 'video-insert-actor-restored';$null=CursorSplit-Check 'video-insert-actor-restored' $current $baseline
    VideoInsert-Commands (FrameSplit-Ready 'video-insert-actor-restored-presented') $true
    Entry-Evidence 'EntryVideoInsertPendingNativeMetadataDisablesBothRoutesWithoutMutation' $current.tree
    Entry-TypeTarget (Grid-Field $current 'end') '0:00:00.50';$invalid=Grid-Wait 'video-insert-invalid-timing' {param($s) $s.document.draft};VideoInsert-Guard 'video-insert-invalid-timing' $invalid $current $baseline $true
    Entry-TypeTarget (Grid-Field $invalid 'end') '0:00:04.00';$draft=Grid-Wait 'video-insert-valid-timing' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:04.00'};VideoInsert-Guard 'video-insert-valid-timing' $draft $current $baseline $true
    Entry-TypeTarget (Grid-Field $draft 'end') '0:00:03.40';$current=Folding-Wait 'video-insert-timing-restored';$null=CursorSplit-Check 'video-insert-timing-restored' $current $baseline
    VideoInsert-Commands (FrameSplit-Ready 'video-insert-timing-restored-presented') $true
    Entry-Evidence 'EntryVideoInsertValidAndInvalidTimingDraftsDisableBothRoutes' $current.tree
    foreach($case in $cfrCases) {
        $current=FrameSplit-Seek $case.frame;$current=Sorting-Select $current @($case.row);$current=CursorSplit-Caret $current 1 3
        $before=CursorSplit-Expected $events $groups @(0,3) $ids $case.row @($case.row) $case.row $false 1 3
        $expectedEvents=VideoInsert-Events $events $case.slot $case.start $case.end 'Note';$expectedGroups=VideoInsert-Groups $groups $case.slot
        VideoInsert-Menu $case.mode;$inserted=Folding-Wait ('video-insert-'+$case.name) {param($s) $s.grid.total_source_rows -eq 65};$newIds=FrameSplit-CopyIds $inserted $ids @($case.slot)
        $expected=CursorSplit-Expected $expectedEvents $expectedGroups @(0,4) $newIds $case.slot @($case.slot) $case.slot $true
        $null=CursorSplit-Check ('video-insert-'+$case.name) $inserted $expected
        $null=CursorSplit-History ('video-insert-'+$case.name+'-undo') 'Ctrl+Z' $before
        $inserted=CursorSplit-History ('video-insert-'+$case.name+'-redo') 'Ctrl+Y' $expected
        Entry-Evidence ('EntryVideoInsert'+$case.name) $inserted.tree -Image
        $current=CursorSplit-History ('video-insert-'+$case.name+'-restored') 'Ctrl+Z' $before
    }
    $current=FrameSplit-Seek 50;$current=Sorting-Select $current @(2,6) -Range;$current=CursorSplit-Caret $current 1 2
    $rangeBefore=CursorSplit-Expected $events $groups @(0,3) $ids 6 @(2..6) 2 $false 1 2
    $rangeEvents=VideoInsert-Events $events 6 '0:00:01.98' '0:00:03.35' 'Note';$rangeGroups=VideoInsert-Groups $groups 6
    VideoInsert-Menu 'before';$range=Folding-Wait 'video-insert-hidden-range' {param($s) $s.grid.total_source_rows -eq 65};$rangeIds=FrameSplit-CopyIds $range $ids @(6)
    $rangeExpected=CursorSplit-Expected $rangeEvents $rangeGroups @(0,3) $rangeIds 6 @(6) 6 $true;$null=CursorSplit-Check 'video-insert-hidden-range' $range $rangeExpected
    $null=CursorSplit-History 'video-insert-hidden-range-undo' 'Ctrl+Z' $rangeBefore
    $range=CursorSplit-History 'video-insert-hidden-range-redo' 'Ctrl+Y' $rangeExpected
    Entry-Evidence 'EntryVideoInsertHiddenSelectedRangeInsertsOnlyAtActiveSourceAndSelectsFreshRow' $range.tree -Image
    $current=CursorSplit-History 'video-insert-hidden-range-restored' 'Ctrl+Z' $rangeBefore
    $beforeTimeline=Grid-Observe 'video-insert-before-vfr';Entry-Picker $vfrPath -Timecodes;$null=Entry-TimecodeConsumer 600
    $timeline=Grid-Wait 'video-insert-vfr-loaded' {param($s) $s.video.loaded -and !$s.video.opening -and $s.video.timing_revision -gt $beforeTimeline.state.video.timing_revision}
    Structural-NoMutation $timeline $beforeTimeline
    if($timeline.state.video.source_generation -ne $script:frameSplitVideoGeneration) {throw 'Loading VFR timecodes replaced the accepted native video source.'}
    $script:frameSplitTimingRevision=$timeline.state.video.timing_revision
    $current=FrameSplit-Seek 50;$current=Sorting-Select $current @(1);$current=CursorSplit-Caret $current 10 13
    $baseline=CursorSplit-Expected $events $groups @(0,3) $ids 1 @(1) 1 $false 10 13
    Entry-TypeTarget (Grid-Field $current 'end') '0:00:04.00';$draft=Grid-Wait 'video-insert-explicit-timing-draft' {param($s) $s.document.draft};VideoInsert-Guard 'video-insert-explicit-timing-draft' $draft $current $baseline $true
    Entry-Key 'Enter';$timedEvents=@($events);Grid-EditEvent $timedEvents 1 2 '0:00:04.00';$timedExpected=CursorSplit-Expected $timedEvents $groups @(0,3) $ids 1 @(1) 1 $true 10 13
    $current=Folding-Wait 'video-insert-explicit-timing-commit' {param($s) !$s.document.draft -and $s.document.committed_revision -eq $draft.state.document.committed_revision+1};$null=CursorSplit-Check 'video-insert-explicit-timing-commit' $current $timedExpected
    VideoInsert-Menu 'before';$first=Folding-Wait 'video-insert-vfr-before' {param($s) $s.grid.total_source_rows -eq 65};$firstIds=FrameSplit-CopyIds $first $ids @(1)
    $firstEvents=VideoInsert-Events $timedEvents 1 '0:00:02.96' '0:00:04.33' 'Note';$firstGroups=VideoInsert-Groups $groups 1
    $firstExpected=CursorSplit-Expected $firstEvents $firstGroups @(0,4) $firstIds 1 @(1) 1 $true;$null=CursorSplit-Check 'video-insert-vfr-before' $first $firstExpected
    $null=CursorSplit-History 'video-insert-vfr-before-undo' 'Ctrl+Z' $timedExpected
    $null=CursorSplit-History 'video-insert-explicit-timing-undo' 'Ctrl+Z' $baseline
    $null=CursorSplit-History 'video-insert-explicit-timing-redo' 'Ctrl+Y' $timedExpected
    $first=CursorSplit-History 'video-insert-vfr-before-redo' 'Ctrl+Y' $firstExpected
    Entry-Evidence 'EntryVideoInsertVfrBeforeUsesDrawnStartBoundaryAndSeparateTimingHistory' $first.tree -Image
    $current=Sorting-Select $first @(2);$current=CursorSplit-Caret $current 10 13
    $secondBefore=CursorSplit-Expected $firstEvents $firstGroups @(0,4) $firstIds 2 @(2) 2 $true 10 13
    VideoInsert-Menu 'after';$second=Folding-Wait 'video-insert-vfr-after' {param($s) $s.grid.total_source_rows -eq 66};$secondIds=FrameSplit-CopyIds $second $firstIds @(3)
    $secondEvents=VideoInsert-Events $firstEvents 3 '0:00:02.96' '0:00:04.33' 'Note';$secondGroups=VideoInsert-Groups $firstGroups 3
    $secondExpected=CursorSplit-Expected $secondEvents $secondGroups @(0,5) $secondIds 3 @(3) 3 $true;$null=CursorSplit-Check 'video-insert-vfr-after' $second $secondExpected
    $null=CursorSplit-History 'video-insert-vfr-after-undo' 'Ctrl+Z' $secondBefore
    $second=CursorSplit-History 'video-insert-vfr-after-redo' 'Ctrl+Y' $secondExpected
    Entry-Evidence 'EntryVideoInsertVfrAfterContinuesSameDocumentWithBothFreshIdentities' $second.tree -Image
    $current=Sorting-Select $second @(2);$current=CursorSplit-Caret $current 10 13;CursorSplit-Menu 'preserve'
    $cursor=Folding-Wait 'video-insert-combined-cursor' {param($s) $s.grid.total_source_rows -eq 67};$cursorIds=CursorSplit-NewIds $cursor $secondIds 2
    $cursorEvents=CursorSplit-InsertEvents $secondEvents 2 '{\i1}café' '東京 😀 Ω' '' '';$cursorGroups=VideoInsert-Groups $secondGroups 3
    $cursorExpected=CursorSplit-Expected $cursorEvents $cursorGroups @(0,6) $cursorIds 2 @(2) 2 $true 9 9;$null=CursorSplit-Check 'video-insert-combined-cursor' $cursor $cursorExpected
    $cursorBefore=CursorSplit-Expected $secondEvents $secondGroups @(0,5) $secondIds 2 @(2) 2 $true 10 13
    $null=CursorSplit-History 'video-insert-combined-cursor-undo' 'Ctrl+Z' $cursorBefore
    $cursor=CursorSplit-History 'video-insert-combined-cursor-redo' 'Ctrl+Y' $cursorExpected
    Entry-Evidence 'EntryVideoInsertSameSessionCursorSplitRetainsBothInsertedRowsAndCompleteSource' $cursor.tree -Image
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $inputHash) {throw 'Video insertion or composed cursor split wrote ASS before normal Save.'}
    Entry-Key 'Ctrl+S';$saved=Folding-Wait 'video-insert-save' {param($s) !$s.document.modified};$cursorExpected.dirty=$false;$null=CursorSplit-Check 'video-insert-save' $saved $cursorExpected
    $savedHash=Folding-Disk $path $cursorEvents $cursorGroups @(0,6) 'video-insert-save'
    $null=CursorSplit-History 'video-insert-saved-undo' 'Ctrl+Z' $cursorBefore
    $saved=CursorSplit-History 'video-insert-saved-redo' 'Ctrl+Y' $cursorExpected
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $savedHash) {throw 'Video insertion saved Undo/Redo changed the complete checkpoint on disk.'}
    Entry-Evidence 'EntryVideoInsertNormalSaveAndUndoRedoRetainCombinedCompleteAssCheckpoint' $saved.tree -Image
    Entry-Stop;$script:gridIdentity=$null
    $profilePath=Join-Path $outputPath 'profile/user/config.json';$persisted=[IO.File]::ReadAllText($profilePath)|ConvertFrom-Json;$persisted.App.Language='zh_CN';$persisted|ConvertTo-Json -Depth 24|Set-Content $profilePath -Encoding utf8NoBOM
    $script:videoInsertCaptions=@{subtitle='字幕';normal_before='插入（之前）';normal_after='插入(之后)';before='当前行之前，以视频时间起始';after='当前行之后，以视频时间起始'}
    $script:frameSplitCaptions=@{subtitle='字幕';before='以当前帧前分割行';after='以当前帧后分割行';jump='跳至';frame='帧：';ok='确定'}
    $script:foldingColumnTitles=@('直线','层级','开始时间','结束时间','字/秒','样式','说话人','文本')
    $null=Entry-Start 'video-insert-second' '自动化' 'AegisubGac | 无文档';$session.Resize(1920,1000);Entry-Picker $path
    $reopen=Folding-Wait 'video-insert-chinese-reopen' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 67};$script:gridIdentity=@{instance=$reopen.state.grid.instance;hwnd=$reopen.state.hwnd;window=$reopen.state.window_id};$reopenIds=@($reopen.state.ass.row_ids)
    $reopenExpected=CursorSplit-Expected $cursorEvents $cursorGroups @(0,6) $reopenIds 0 @(0) 0 $false;$null=CursorSplit-Check 'video-insert-chinese-reopen' $reopen $reopenExpected
    if($reopen.state.document.can_undo -or $reopen.state.document.can_redo -or @($reopenIds|Sort-Object -Unique).Count -ne 67 -or $reopen.state.video.loaded -or
        (Folding-Disk $path $cursorEvents $cursorGroups @(0,6) 'video-insert-chinese-reopen') -cne $savedHash -or (Entry-Config).Timing.'Default Duration' -ne 1370) {throw 'Chinese same-profile restart lost complete saved source, configured duration, unique IDs or clean history.'}
    VideoInsert-Commands $reopen $false
    Entry-Evidence 'EntryVideoInsertChineseRestartReopensCompleteSourceAndCleanHistory' $reopen.tree -Image
    Entry-Menu '视频' '使用虚拟视频...';$null=Entry-Wait {param($t) @($t.SubWindows|Where-Object {$_.title -ceq '空白视频选项'}).Count -eq 1};Entry-Click '确定' '空白视频选项'
    $video=Grid-Wait 'video-insert-chinese-dummy-ready' {param($s)
        if($s.video.failed) {throw 'Actual Chinese video insertion presentation failed.'}
        $s.video.loaded -and !$s.video.opening -and $s.video.current_frame_drawn -and !$s.video.frame_pending -and $s.video.drawn_frame_number -eq 0}
    $script:frameSplitVideoGeneration=$video.state.video.source_generation;$script:frameSplitTimingRevision=$video.state.video.timing_revision;$script:frameSplitCurrentFrame=0
    $current=FrameSplit-Seek 25;$current=Sorting-Select $current @(1)
    $continuedBefore=CursorSplit-Expected $cursorEvents $cursorGroups @(0,6) $reopenIds 1 @(1) 1 $false
    VideoInsert-Menu 'before';$continued=Folding-Wait 'video-insert-chinese-before' {param($s) $s.grid.total_source_rows -eq 68};$continuedIds=FrameSplit-CopyIds $continued $reopenIds @(1)
    $continuedEvents=VideoInsert-Events $cursorEvents 1 '0:00:00.98' '0:00:02.35' 'Note';$continuedGroups=VideoInsert-Groups $cursorGroups 1
    $continuedExpected=CursorSplit-Expected $continuedEvents $continuedGroups @(0,7) $continuedIds 1 @(1) 1 $true;$null=CursorSplit-Check 'video-insert-chinese-before' $continued $continuedExpected
    $null=CursorSplit-History 'video-insert-chinese-before-undo' 'Ctrl+Z' $continuedBefore
    $continued=CursorSplit-History 'video-insert-chinese-before-redo' 'Ctrl+Y' $continuedExpected
    Entry-Evidence 'EntryVideoInsertChineseBeforeMenuContinuesSavedSourceAndUndoRedo' $continued.tree -Image
    VideoInsert-Menu 'after';$final=Folding-Wait 'video-insert-chinese-after' {param($s) $s.grid.total_source_rows -eq 69};$finalIds=FrameSplit-CopyIds $final $continuedIds @(2)
    $finalEvents=VideoInsert-Events $continuedEvents 2 '0:00:00.98' '0:00:02.35' 'Note';$finalGroups=VideoInsert-Groups $continuedGroups 2
    $finalExpected=CursorSplit-Expected $finalEvents $finalGroups @(0,8) $finalIds 2 @(2) 2 $true;$null=CursorSplit-Check 'video-insert-chinese-after' $final $finalExpected
    $null=CursorSplit-History 'video-insert-chinese-after-undo' 'Ctrl+Z' $continuedExpected
    $final=CursorSplit-History 'video-insert-chinese-after-redo' 'Ctrl+Y' $finalExpected
    Entry-Evidence 'EntryVideoInsertChineseAfterMenuRetainsBothContinuedFreshRows' $final.tree -Image
    Entry-Key 'Ctrl+S';$final=Folding-Wait 'video-insert-final-save' {param($s) !$s.document.modified};$finalExpected.dirty=$false;$null=CursorSplit-Check 'video-insert-final-save' $final $finalExpected
    $null=Folding-Disk $path $finalEvents $finalGroups @(0,8) 'video-insert-final-save'
    Entry-Evidence 'EntryVideoInsertCombinedContinuationNormalSaveAndBothNormalExits' $final.tree -Image
    Entry-Stop
}
