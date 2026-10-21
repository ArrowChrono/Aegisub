$script:frameSplitMenuSequence=0
function FrameSplit-Commands($Sample,[bool]$Enabled) {
    foreach($mode in 'before','after') {
        $command='edit/line/split/'+$mode;$state=$Sample.state.grid.fold_commands.$command
        foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
        if(!$state.exists -or $state.enabled -ne $Enabled) {throw ('Frame split command disagrees with its video/pending-input guard: '+$command)}
    }
}
function FrameSplit-Menu([string]$Mode) {
    $script:frameSplitMenuSequence++;$id='frame-split-menu-'+$frameSplitMenuSequence;$command='edit/line/split/'+$Mode
    $before=FrameSplit-Ready ($id+'-presented');$state=$before.state.grid.fold_commands.$command
    foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
    if(!$state.exists -or !$state.enabled) {throw ('Frame split is unavailable before the actual default XML menu input: '+$command)}
    Entry-ClickTarget (Folding-MenuTarget $script:frameSplitCaptions.subtitle ($id+'-bar') -MenuBar)
    $captions=@($script:frameSplitCaptions.before,$script:frameSplitCaptions.after)
    $tree=Entry-Wait {param($t) @(foreach($popup in $t.Popups) {Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -cin $captions}}).Count -eq 2}
    $items=@(foreach($popup in $tree.Popups) {Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -cin $captions}})|Sort-Object {$_.node.bounds.y1}
    if((@($items|ForEach-Object {Entry-NodeText $_.node}) -join ',') -cne ($captions -join ',')) {throw 'Actual localized Subtitle menu lost its complete ordered before/after frame split inventory.'}
    Entry-ClickTarget (Folding-MenuTarget $script:frameSplitCaptions.$Mode ($id+'-item'))
    if($command -cnotin $result.commands) {$result.commands+=$command}
}
function FrameSplit-Ready([string]$Id) {
    $frame=$script:frameSplitCurrentFrame
    $sample=Grid-Wait $Id {param($s)
        if($s.video.failed) {throw 'Actual frame split video presentation failed.'}
        $s.video.loaded -and !$s.video.opening -and !$s.video.frame_pending -and $s.video.current_frame_drawn -and
        !$s.video.subtitles_pending -and !$s.video.visual_pending -and $s.video.subtitles_ready -and
        $s.video.requested_frame -eq $frame -and $s.video.frame_number -eq $frame -and $s.video.displayed_frame -eq $frame -and
        $s.video.drawn_frame_number -eq $frame -and $s.video.upload_revision -eq $s.video.drawn_revision}
    $v=$sample.state.video
    if($v.source_generation -ne $script:frameSplitVideoGeneration -or $v.timing_revision -ne $script:frameSplitTimingRevision -or
        $v.frame_width -ne 640 -or $v.frame_height -ne 480 -or !$v.host.visible -or !$v.host.display_host_matches -or
        $v.host.process_id -ne $session.Process.Id -or $v.host.window_id -cne $sample.state.window_id -or $v.host.hwnd -ne $sample.state.hwnd) {throw 'Frame split seek changed the accepted video/timing identity or did not reach its actual owned drawn surface.'}
    return $sample
}
function FrameSplit-Seek([int]$Frame) {
    $captions=$script:frameSplitCaptions
    Entry-Key 'Ctrl+G';$null=Entry-Wait {param($t) @($t.SubWindows|Where-Object {$_.title -ceq $captions.jump}).Count -eq 1}
    Entry-TypeTarget (Entry-Field $captions.frame $captions.jump) ([string]$Frame);Entry-Click $captions.ok $captions.jump
    $script:frameSplitCurrentFrame=$Frame;$null=FrameSplit-Ready ('frame-split-drawn-'+$Frame)
    return Folding-Wait ('frame-split-seek-editor-'+$Frame)
}
function FrameSplit-SingleEvents($Events,[int]$Row,[string]$OldEnd,[string]$CopyStart,[string]$CopyEnd='') {
    $original=$Events[$Row].Split(',',10);$copy=@($original)
    if($OldEnd) {$original[2]=$OldEnd};if($CopyStart) {$copy[1]=$CopyStart};if($CopyEnd) {$copy[2]=$CopyEnd}
    $prefix=@(if($Row -gt 0){$Events[0..($Row-1)]})
    return ,($prefix+@(($original -join ','),($copy -join ','))+@($Events[($Row+1)..($Events.Count-1)]))
}
function FrameSplit-CopyIds($Sample,[int[]]$Before,[int[]]$Slots) {
    $ids=@($Sample.state.ass.row_ids)
    if($ids.Count -ne $Before.Count+$Slots.Count -or @($ids|Sort-Object -Unique).Count -ne $ids.Count -or
        @($Slots|Where-Object {$ids[$_] -in $Before}).Count -or
        (@(for($i=0;$i -lt $ids.Count;$i++) {if($i -notin $Slots){$ids[$i]}}) -join ',') -cne ($Before -join ',')) {throw 'Frame split replaced a source identity or failed to allocate one distinct identity for each selected source copy.'}
    return ,$ids
}
function FrameSplit-Guard([string]$Id,$Sample,$Before,$Expected,[bool]$Timing) {
    $null=Folding-Check $Sample $Expected.events $Expected.groups $Expected.foreign $Expected.active $Expected.selected $Expected.anchor $true $Expected.ids
    FrameSplit-Commands $Sample $false
    if($Sample.state.document.draft -ne $Timing -or $Sample.state.document.committed_revision -ne $Before.state.document.committed_revision -or
        $Sample.state.document.modified -ne $Before.state.document.modified -or $Sample.state.document.can_undo -ne $Before.state.document.can_undo -or
        $Sample.state.document.can_redo -ne $Before.state.document.can_redo) {throw ('Frame split pending input changed complete committed source/history: '+$Id)}
}
function Entry-Scenario {
    $result.commands=@()
    $script:frameSplitCaptions=@{subtitle='Subtitle';before='Split lines before current frame';after='Split lines after current frame';jump='Jump to';frame='Frame:';ok='OK'}
    $script:cursorSplitCaptions=@{subtitle='Subtitle';estimate='Split at cursor (estimate times)';preserve='Split at cursor (preserve times)';video='Split at cursor (at video frame)'}
    $script:sortingCaptions=@{subtitle='Subtitle';transit='Select All';all='Sort all lines';selected='Sort selected lines';text='Text';text_stripped='Stripped Text';text_length='Text by Length';text_stripped_length='Stripped Text by Length'}
    $script:recombineTimingCaptions=@{subtitle='Subtitle';timing='Timing';continuous='Make Times Continuous';'edit/line/recombine'='Recombine Lines';'time/continuous/start'='Change Start';'time/continuous/end'='Change End';'time/lead/both'='Add lead in and out'}
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Audio=@{Auto=@{Commit=$false}};Subtitle=@{Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}};Video=@{'Script Resolution Mismatch'=0;'Subtitle Sync'=$false;'Open Audio'=$false;Dummy=@{Last=@{Width=640;Height=480;Length=300};FPS=25.0}}}
    $config|ConvertTo-Json -Depth 16|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"],"video/jump":["Ctrl-G"]}}')
    $raw=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-structural-editing.ass.in')) -replace '(PlayResX|LayoutResX): 320','$1: 640' -replace '(PlayResY|LayoutResY): 180','$1: 480'
    $lines=$raw -split '\r?\n';$events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'}|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
    if($events.Count -ne 64) {throw 'Frame split fixture must retain its explicit sixty-four-row complete ASS inventory.'}
    Grid-EditEvent $events 1 1 '0:00:01.00';Grid-EditEvent $events 1 2 '0:00:03.40';Grid-EditEvent $events 1 9 '{\i1}café 東京 😀 Ω'
    Grid-EditEvent $events 2 1 '0:00:00.00';Grid-EditEvent $events 2 2 '0:00:00.04'
    Grid-EditEvent $events 3 1 '0:00:01.20';Grid-EditEvent $events 3 2 '0:00:02.80'
    Grid-EditEvent $events 4 1 '0:00:01.60';Grid-EditEvent $events 4 2 '0:00:03.00'
    Grid-EditEvent $events 5 1 '0:00:01.80';Grid-EditEvent $events 5 2 '0:00:02.40'
    Grid-EditEvent $events 7 1 '0:00:06.00';Grid-EditEvent $events 7 2 '0:00:07.00'
    Grid-EditEvent $events 8 1 '0:00:08.00';Grid-EditEvent $events 8 2 '0:00:09.00';Grid-EditEvent $events 8 9 '重复 Русский'
    Grid-EditEvent $events 9 1 '0:00:09.00';Grid-EditEvent $events 9 2 '0:00:10.00';Grid-EditEvent $events 9 9 '重复 Русский'
    $script:foldingStyles=@($lines|Where-Object {$_ -cmatch '^Style:'});$script:foldingInfo=@(($raw -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -match '^[^\[;\s][^:]*:'})
    $script:foldingAttachments=@("filename: structural-payload.bin`r`n!!!!`r`n")
    $marked=@($events)
    foreach($pair in @(@(0,'{=0}'),@(3,'{=0=1}'),@(5,'{=2}'),@(11,'{=3}'),@(13,'{=4}'))) {$p=$marked[$pair[0]].Split(',',10);$p[9]=$pair[1]+$p[9];$marked[$pair[0]]=$p -join ','}
    $eventIndex=0;$generated=@(foreach($line in $lines) {if($line -cmatch '^(Dialogue|Comment):') {$marked[$eventIndex];$eventIndex++} else {$line}})
    $path=Join-Path $outputPath 'frame-split 日本語 Ω.ass';[IO.File]::WriteAllText($path,($generated -join "`n"))
    $groups=@((Folding-Group '101' 3 5 $true),(Folding-Group '202' 11 13 $false));$singleGroups=@((Folding-Group '101' 4 6 $true),(Folding-Group '202' 12 14 $false))
    $inputHash=Folding-Disk $path $events $groups @(0,3) 'frame-split-input'
    $cfrCases=@(
        @{name='BeforeOutsideEarlierPreservesOriginalAndSelectsFrameCopy';mode='before';frame=0;row=1;old='';start='0:00:00.00';end='0:00:00.02'},
        @{name='AfterLastVideoFramePreservesOriginalAndSelectsFrameCopy';mode='after';frame=299;row=1;old='';start='0:00:11.94';end='0:00:11.98'},
        @{name='BeforeStartBoundaryPreservesLegacyExtent';mode='before';frame=25;row=1;old='0:00:00.98';start='0:00:00.98';end=''},
        @{name='AfterStartBoundaryUsesAdjacentBoundary';mode='after';frame=25;row=1;old='0:00:01.02';start='0:00:01.02';end=''},
        @{name='BeforeInteriorUsesPreviousEndBoundary';mode='before';frame=50;row=1;old='0:00:01.98';start='0:00:01.98';end=''},
        @{name='AfterInteriorUsesNextStartBoundary';mode='after';frame=50;row=1;old='0:00:02.02';start='0:00:02.02';end=''},
        @{name='BeforeEndBoundaryUsesAdjacentBoundary';mode='before';frame=84;row=1;old='0:00:03.34';start='0:00:03.34';end=''},
        @{name='AfterEndBoundaryUsesAdjacentBoundary';mode='after';frame=84;row=1;old='0:00:03.38';start='0:00:03.38';end=''},
        @{name='BeforeFrameZeroPreservesLegacyClamping';mode='before';frame=0;row=2;old='0:00:00.00';start='0:00:00.00';end=''},
        @{name='AfterSingleFramePreservesLegacyTiming';mode='after';frame=0;row=2;old='0:00:00.02';start='0:00:00.02';end=''}
    )
    $vfrPath=Join-Path $outputPath 'alternating 日本語.txt';$timestamps=@(for($i=0;$i -lt 300;$i++) {[int][Math]::Floor($i/2.0)*120+$(if($i%2){40}else{0})})
    @('# timecode format v2')+$timestamps|Set-Content -LiteralPath $vfrPath -Encoding utf8NoBOM
    [ordered]@{events=@($events);cfr_cases=$cfrCases;vfr_timestamp_sample=@($timestamps[0..12]);vfr_frame50_ms=3000;vfr_before50_boundary='0:00:02.96';vfr_after50_boundary='0:00:03.02';legacy_inverted_source_start_boundary=$true;scenario_deadline_seconds=600;maximum_native_attempts=3}|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'frame-split-literal-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'frame-split-first';$session.Resize(1920,1000);Entry-Picker $path
    $initial=Folding-Wait 'frame-split-initial' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64}
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id};$ids=@($initial.state.ass.row_ids)
    $null=CursorSplit-Check 'frame-split-initial' $initial (CursorSplit-Expected $events $groups @(0,3) $ids 0 @(0) 0 $false)
    if($initial.state.document.can_undo -or $initial.state.document.can_redo -or @($ids|Sort-Object -Unique).Count -ne 64 -or $initial.state.video.loaded -or $initial.state.grid.visible_rows -ge $initial.state.grid.total_rows) {throw 'Frame split requires a clean folded offscreen source, unique IDs and no video before its real prerequisite.'}
    FrameSplit-Commands $initial $false
    Entry-Evidence 'EntryFrameSplitInitialCompleteAssAndVideoGuards' $initial.tree -Image
    Entry-Dummy;$video=Grid-Wait 'frame-split-dummy-ready' {param($s)
        if($s.video.failed) {throw 'Actual frame split video presentation failed.'}
        $s.video.loaded -and !$s.video.opening -and $s.video.current_frame_drawn -and !$s.video.frame_pending -and $s.video.drawn_frame_number -eq 0}
    $script:frameSplitVideoGeneration=$video.state.video.source_generation;$script:frameSplitTimingRevision=$video.state.video.timing_revision;$script:frameSplitCurrentFrame=0
    $current=Sorting-Select (Folding-Wait 'frame-split-video-ready') @(1);$current=CursorSplit-Caret $current 10 13;FrameSplit-Commands (FrameSplit-Ready 'frame-split-initial-presented-commands') $true
    $baseline=CursorSplit-Expected $events $groups @(0,3) $ids 1 @(1) 1 $false 10 13
    Entry-TypeTarget (Grid-Field $current 'actor') '未提交 frame Ω😀';$draft=Grid-Wait 'frame-split-actor-draft' {param($s) $s.grid.fields.actor.text -ceq '未提交 frame Ω😀'}
    FrameSplit-Guard 'frame-split-actor-draft' $draft $current $baseline $false
    Entry-TypeTarget (Grid-Field $draft 'actor') '分割者';$current=Folding-Wait 'frame-split-actor-restored';$null=CursorSplit-Check 'frame-split-actor-restored' $current $baseline;FrameSplit-Commands (FrameSplit-Ready 'frame-split-actor-restored-presented-commands') $true
    Entry-Evidence 'EntryFrameSplitPendingNativeMetadataDisablesBothRoutes' $current.tree
    Entry-TypeTarget (Grid-Field $current 'end') '0:00:00.50';$invalid=Grid-Wait 'frame-split-invalid-timing' {param($s) $s.document.draft};FrameSplit-Guard 'frame-split-invalid-timing' $invalid $current $baseline $true
    Entry-TypeTarget (Grid-Field $invalid 'end') '0:00:04.00';$draft=Grid-Wait 'frame-split-valid-timing' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:04.00'};FrameSplit-Guard 'frame-split-valid-timing' $draft $current $baseline $true
    Entry-TypeTarget (Grid-Field $draft 'end') '0:00:03.40';$current=Folding-Wait 'frame-split-timing-restored';$null=CursorSplit-Check 'frame-split-timing-restored' $current $baseline;FrameSplit-Commands (FrameSplit-Ready 'frame-split-timing-restored-presented-commands') $true
    Entry-Evidence 'EntryFrameSplitValidAndInvalidTimingDraftsDisableBothRoutes' $current.tree
    foreach($case in $cfrCases) {
        $current=FrameSplit-Seek $case.frame;$current=Sorting-Select $current @($case.row)
        $first=if($case.row -eq 1){10}else{1};$last=if($case.row -eq 1){13}else{3};$current=CursorSplit-Caret $current $first $last
        $before=CursorSplit-Expected $events $groups @(0,3) $ids $case.row @($case.row) $case.row $false $first $last
        $expectedEvents=FrameSplit-SingleEvents $events $case.row $case.old $case.start $case.end
        FrameSplit-Menu $case.mode;$split=Folding-Wait ('frame-split-cfr-'+$case.name) {param($s) $s.grid.total_source_rows -eq 65};$copyIds=FrameSplit-CopyIds $split $ids @($case.row+1)
        $expected=CursorSplit-Expected $expectedEvents $singleGroups @(0,4) $copyIds ($case.row+1) @($case.row+1) ($case.row+1) $true
        $null=CursorSplit-Check ('frame-split-cfr-'+$case.name) $split $expected
        $null=CursorSplit-History ('frame-split-cfr-'+$case.name+'-undo') 'Ctrl+Z' $before
        $split=CursorSplit-History ('frame-split-cfr-'+$case.name+'-redo') 'Ctrl+Y' $expected
        Entry-Evidence ('EntryFrameSplit'+$case.name) $split.tree
        $current=CursorSplit-History ('frame-split-cfr-'+$case.name+'-restored') 'Ctrl+Z' $before
    }
    $current=FrameSplit-Seek 50;$current=Sorting-Select $current @(2,6) -Range;$current=CursorSplit-Caret $current 1 2
    $hiddenBefore=CursorSplit-Expected $events $groups @(0,3) $ids 6 @(2..6) 2 $false 1 2
    $hiddenEvents=@($events[0..6])+@($events[2..6])+@($events[7..63])
    foreach($row in 3,4,5) {Grid-EditEvent $hiddenEvents $row 2 '0:00:01.98'}
    foreach($row in 7,8,9,10,11) {Grid-EditEvent $hiddenEvents $row 1 '0:00:01.98'}
    foreach($row in 7,11) {Grid-EditEvent $hiddenEvents $row 2 '0:00:02.02'}
    FrameSplit-Menu 'before';$hidden=Folding-Wait 'frame-split-hidden-fold' {param($s) $s.grid.total_source_rows -eq 69};$hiddenIds=FrameSplit-CopyIds $hidden $ids @(7..11)
    $copyFold=[string]$hidden.state.grid.folding.groups[1].id
    if($copyFold -notmatch '^[1-9]\d*$' -or $copyFold -in @('101','202')) {throw 'Frame splitting a complete selected fold reused a persisted fold identity.'}
    $hiddenGroups=@((Folding-Group '101' 3 5 $true),(Folding-Group $copyFold 8 10 $true),(Folding-Group '202' 16 18 $false))
    $hiddenExpected=CursorSplit-Expected $hiddenEvents $hiddenGroups @(0,3,8) $hiddenIds 7 @(7..11) 7 $true
    $null=CursorSplit-Check 'frame-split-hidden-fold' $hidden $hiddenExpected
    $null=CursorSplit-History 'frame-split-hidden-fold-undo' 'Ctrl+Z' $hiddenBefore
    $hidden=CursorSplit-History 'frame-split-hidden-fold-redo' 'Ctrl+Y' $hiddenExpected
    Entry-Evidence 'EntryFrameSplitHiddenSelectedFoldCopiesMetadataIdsAndCollapse' $hidden.tree -Image
    $current=CursorSplit-History 'frame-split-hidden-fold-restored' 'Ctrl+Z' $hiddenBefore
    $current=Sorting-Select $current @(1,7);$current=CursorSplit-Caret $current 1 3
    $runsBefore=CursorSplit-Expected $events $groups @(0,3) $ids 7 @(1,7) 7 $false 1 3
    $runsEvents=@($events[0..1])+@($events[1])+@($events[2..7])+@($events[7])+@($events[8..63])
    Grid-EditEvent $runsEvents 1 2 '0:00:02.02';Grid-EditEvent $runsEvents 2 1 '0:00:02.02';Grid-EditEvent $runsEvents 9 1 '0:00:01.98';Grid-EditEvent $runsEvents 9 2 '0:00:02.02'
    FrameSplit-Menu 'after';$runs=Folding-Wait 'frame-split-noncontiguous-runs' {param($s) $s.grid.total_source_rows -eq 66};$runsIds=FrameSplit-CopyIds $runs $ids @(2,9)
    $runsGroups=@((Folding-Group '101' 4 6 $true),(Folding-Group '202' 13 15 $false));$runsExpected=CursorSplit-Expected $runsEvents $runsGroups @(0,4) $runsIds 2 @(2,9) 2 $true
    $null=CursorSplit-Check 'frame-split-noncontiguous-runs' $runs $runsExpected
    $null=CursorSplit-History 'frame-split-noncontiguous-runs-undo' 'Ctrl+Z' $runsBefore
    $runs=CursorSplit-History 'frame-split-noncontiguous-runs-redo' 'Ctrl+Y' $runsExpected
    Entry-Evidence 'EntryFrameSplitNoncontiguousRunsSelectOnlyFreshCopiesAndResetBookmark' $runs.tree -Image
    $current=CursorSplit-History 'frame-split-noncontiguous-runs-restored' 'Ctrl+Z' $runsBefore
    $beforeTimeline=Grid-Observe 'frame-split-before-vfr';Entry-Picker $vfrPath -Timecodes;$null=Entry-TimecodeConsumer 600
    $timeline=Grid-Wait 'frame-split-loaded-vfr' {param($s) $s.video.loaded -and !$s.video.opening -and $s.video.timing_revision -gt $beforeTimeline.state.video.timing_revision}
    Structural-NoMutation $timeline $beforeTimeline
    if($timeline.state.video.source_generation -ne $script:frameSplitVideoGeneration) {throw 'Loading native VFR timecodes replaced the accepted Dummy Video source.'}
    $script:frameSplitTimingRevision=$timeline.state.video.timing_revision
    [ordered]@{source_generation=$timeline.state.video.source_generation;before_timing_revision=$beforeTimeline.state.video.timing_revision;accepted_timing_revision=$timeline.state.video.timing_revision;native_frame10_time_ms=600;literal_frame50_time_ms=3000;timestamp_sample=@($timestamps[0..12])}|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath 'frame-split-vfr-ready.json') -Encoding utf8NoBOM
    foreach($mode in @(@{name='Before';key='before';time='0:00:02.96'},@{name='After';key='after';time='0:00:03.02'})) {
        $current=FrameSplit-Seek 50;$current=Sorting-Select $current @(1);$current=CursorSplit-Caret $current 10 13
        $before=CursorSplit-Expected $events $groups @(0,3) $ids 1 @(1) 1 $false 10 13
        $expectedEvents=FrameSplit-SingleEvents $events 1 $mode.time $mode.time
        FrameSplit-Menu $mode.key;$split=Folding-Wait ('frame-split-vfr-'+$mode.name) {param($s) $s.grid.total_source_rows -eq 65};$copyIds=FrameSplit-CopyIds $split $ids @(2)
        $expected=CursorSplit-Expected $expectedEvents $singleGroups @(0,4) $copyIds 2 @(2) 2 $true
        $null=CursorSplit-Check ('frame-split-vfr-'+$mode.name) $split $expected
        $null=CursorSplit-History ('frame-split-vfr-'+$mode.name+'-undo') 'Ctrl+Z' $before
        $split=CursorSplit-History ('frame-split-vfr-'+$mode.name+'-redo') 'Ctrl+Y' $expected
        Entry-Evidence ('EntryFrameSplitVfr'+$mode.name+'UsesLoadedTimecodesAndDrawnFrame') $split.tree -Image
        $current=CursorSplit-History ('frame-split-vfr-'+$mode.name+'-restored') 'Ctrl+Z' $before
    }
    $current=FrameSplit-Seek 50;$current=Sorting-Select $current @(1);$current=CursorSplit-Caret $current 10 13
    $baseline=CursorSplit-Expected $events $groups @(0,3) $ids 1 @(1) 1 $false 10 13
    Entry-TypeTarget (Grid-Field $current 'end') '0:00:04.00';$draft=Grid-Wait 'frame-split-explicit-timing-draft' {param($s) $s.document.draft};FrameSplit-Guard 'frame-split-explicit-timing-draft' $draft $current $baseline $true
    Entry-Key 'Enter';$timedEvents=@($events);Grid-EditEvent $timedEvents 1 2 '0:00:04.00';$timedExpected=CursorSplit-Expected $timedEvents $groups @(0,3) $ids 1 @(1) 1 $true 10 13
    $current=Folding-Wait 'frame-split-explicit-timing-commit' {param($s) !$s.document.draft -and $s.document.committed_revision -eq $draft.state.document.committed_revision+1};$null=CursorSplit-Check 'frame-split-explicit-timing-commit' $current $timedExpected
    FrameSplit-Menu 'after';$split=Folding-Wait 'frame-split-combined-frame' {param($s) $s.grid.total_source_rows -eq 65};$frameIds=FrameSplit-CopyIds $split $ids @(2)
    $frameEvents=FrameSplit-SingleEvents $timedEvents 1 '0:00:03.02' '0:00:03.02';$frameExpected=CursorSplit-Expected $frameEvents $singleGroups @(0,4) $frameIds 2 @(2) 2 $true
    $null=CursorSplit-Check 'frame-split-combined-frame' $split $frameExpected
    $null=CursorSplit-History 'frame-split-explicit-frame-undo' 'Ctrl+Z' $timedExpected
    $null=CursorSplit-History 'frame-split-explicit-timing-undo' 'Ctrl+Z' $baseline
    $null=CursorSplit-History 'frame-split-explicit-timing-redo' 'Ctrl+Y' $timedExpected
    $split=CursorSplit-History 'frame-split-explicit-frame-redo' 'Ctrl+Y' $frameExpected
    Entry-Evidence 'EntryFrameSplitExplicitTimingAndFrameSplitHaveSeparateUndoRedo' $split.tree -Image
    $current=CursorSplit-Caret $split 10 13;CursorSplit-Menu 'preserve'
    $cursor=Folding-Wait 'frame-split-combined-cursor' {param($s) $s.grid.total_source_rows -eq 66};$cursorIds=CursorSplit-NewIds $cursor $frameIds 2
    $cursorEvents=CursorSplit-InsertEvents $frameEvents 2 '{\i1}café' '東京 😀 Ω' '' '';$cursorGroups=@((Folding-Group '101' 5 7 $true),(Folding-Group '202' 13 15 $false))
    $cursorExpected=CursorSplit-Expected $cursorEvents $cursorGroups @(0,5) $cursorIds 2 @(2) 2 $true 9 9;$null=CursorSplit-Check 'frame-split-combined-cursor' $cursor $cursorExpected
    $frameBeforeCursor=CursorSplit-Expected $frameEvents $singleGroups @(0,4) $frameIds 2 @(2) 2 $true 10 13
    $null=CursorSplit-History 'frame-split-combined-cursor-undo' 'Ctrl+Z' $frameBeforeCursor
    $cursor=CursorSplit-History 'frame-split-combined-cursor-redo' 'Ctrl+Y' $cursorExpected
    Entry-Evidence 'EntryFrameSplitSameSessionCursorSplitPreservesFrameCopyIdentity' $cursor.tree -Image
    $pair=Sorting-Select $cursor @(2,3);Sorting-Menu 'text_length' $true
    $sortedEvents=@($cursorEvents);$sortedEvents[2]=$cursorEvents[3];$sortedEvents[3]=$cursorEvents[2];$sortedIds=@($cursorIds);$sortedIds[2]=$cursorIds[3];$sortedIds[3]=$cursorIds[2]
    $sortedExpected=CursorSplit-Expected $sortedEvents $cursorGroups @(0,5) $sortedIds 2 @(2,3) 2 $true
    $sorted=Folding-Wait 'frame-split-combined-sort' {param($s) $s.document.committed_revision -eq $pair.state.document.committed_revision+1};$null=CursorSplit-Check 'frame-split-combined-sort' $sorted $sortedExpected
    $pairExpected=CursorSplit-Expected $cursorEvents $cursorGroups @(0,5) $cursorIds 3 @(2,3) 3 $true
    $null=CursorSplit-History 'frame-split-combined-sort-undo' 'Ctrl+Z' $pairExpected
    $sorted=CursorSplit-History 'frame-split-combined-sort-redo' 'Ctrl+Y' $sortedExpected
    Entry-Evidence 'EntryFrameSplitSameSessionSortMovesCursorFragmentsByIdentity' $sorted.tree -Image
    $pair=Sorting-Select $sorted @(10,11);RecombineTiming-Menu 'edit/line/recombine'
    $recombinedEvents=@($sortedEvents[0..9])+@($sortedEvents[11..65]);Grid-EditEvent $recombinedEvents 10 1 '0:00:08.00'
    $recombinedIds=@($sortedIds[0..9])+@($sortedIds[11..65]);$recombinedGroups=@((Folding-Group '101' 5 7 $true),(Folding-Group '202' 12 14 $false))
    $recombinedExpected=CursorSplit-Expected $recombinedEvents $recombinedGroups @(0,5) $recombinedIds 10 @(10) 10 $true
    $recombined=Folding-Wait 'frame-split-combined-recombine' {param($s) $s.grid.total_source_rows -eq 65};$null=CursorSplit-Check 'frame-split-combined-recombine' $recombined $recombinedExpected
    $pairExpected=CursorSplit-Expected $sortedEvents $cursorGroups @(0,5) $sortedIds 11 @(10,11) 11 $true
    $null=CursorSplit-History 'frame-split-combined-recombine-undo' 'Ctrl+Z' $pairExpected
    $recombined=CursorSplit-History 'frame-split-combined-recombine-redo' 'Ctrl+Y' $recombinedExpected
    Entry-Evidence 'EntryFrameSplitSameSessionRecombineRetainsFrameCursorFragmentsAndFolds' $recombined.tree -Image
    RecombineTiming-Menu 'time/continuous/start';$finalEvents=@($recombinedEvents);Grid-EditEvent $finalEvents 10 1 '0:00:07.00'
    $finalExpected=CursorSplit-Expected $finalEvents $recombinedGroups @(0,5) $recombinedIds 10 @(10) 10 $true
    $final=Folding-Wait 'frame-split-combined-direct-timing' {param($s) $s.document.committed_revision -eq $recombined.state.document.committed_revision+1};$null=CursorSplit-Check 'frame-split-combined-direct-timing' $final $finalExpected
    $null=CursorSplit-History 'frame-split-combined-direct-timing-undo' 'Ctrl+Z' $recombinedExpected
    $final=CursorSplit-History 'frame-split-combined-direct-timing-redo' 'Ctrl+Y' $finalExpected
    Entry-Evidence 'EntryFrameSplitSameSessionDirectTimingRetainsCombinedSource' $final.tree
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $inputHash) {throw 'Frame split or its combined operations wrote complete ASS before normal Save.'}
    Entry-Key 'Ctrl+S';$saved=Folding-Wait 'frame-split-save' {param($s) !$s.document.modified};$finalExpected.dirty=$false;$null=CursorSplit-Check 'frame-split-save' $saved $finalExpected
    $savedHash=Folding-Disk $path $finalEvents $recombinedGroups @(0,5) 'frame-split-save'
    $null=CursorSplit-History 'frame-split-saved-undo' 'Ctrl+Z' $recombinedExpected
    $saved=CursorSplit-History 'frame-split-saved-redo' 'Ctrl+Y' $finalExpected
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $savedHash) {throw 'Frame split Undo/Redo changed the normal saved checkpoint on disk.'}
    Entry-Evidence 'EntryFrameSplitNormalSaveAndUndoRedoRetainCompleteAssCheckpoint' $saved.tree -Image
    Entry-Stop;$script:gridIdentity=$null
    $profilePath=Join-Path $outputPath 'profile/user/config.json';$persisted=[IO.File]::ReadAllText($profilePath)|ConvertFrom-Json;$persisted.App.Language='zh_CN';$persisted|ConvertTo-Json -Depth 24|Set-Content $profilePath -Encoding utf8NoBOM
    $script:frameSplitCaptions=@{subtitle='字幕';before='以当前帧前分割行';after='以当前帧后分割行';jump='跳至';frame='帧：';ok='确定'}
    $script:foldingColumnTitles=@('直线','层级','开始时间','结束时间','字/秒','样式','说话人','文本')
    $null=Entry-Start 'frame-split-second' '自动化' 'AegisubGac | 无文档';$session.Resize(1920,1000);Entry-Picker $path
    $reopen=Folding-Wait 'frame-split-chinese-reopen' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 65};$script:gridIdentity=@{instance=$reopen.state.grid.instance;hwnd=$reopen.state.hwnd;window=$reopen.state.window_id};$reopenIds=@($reopen.state.ass.row_ids)
    $reopenExpected=CursorSplit-Expected $finalEvents $recombinedGroups @(0,5) $reopenIds 0 @(0) 0 $false;$null=CursorSplit-Check 'frame-split-chinese-reopen' $reopen $reopenExpected
    if($reopen.state.document.can_undo -or $reopen.state.document.can_redo -or @($reopenIds|Sort-Object -Unique).Count -ne 65 -or $reopen.state.video.loaded -or
        (Folding-Disk $path $finalEvents $recombinedGroups @(0,5) 'frame-split-chinese-reopen') -cne $savedHash) {throw 'Fresh Chinese same-profile process lost complete saved source, clean history, unique IDs or explicit disabled linked-media policy.'}
    FrameSplit-Commands $reopen $false
    Entry-Evidence 'EntryFrameSplitChineseRestartReopensCompleteSourceAndCleanHistory' $reopen.tree -Image
    Entry-Menu '视频' '使用虚拟视频...';$null=Entry-Wait {param($t) @($t.SubWindows|Where-Object {$_.title -ceq '空白视频选项'}).Count -eq 1};Entry-Click '确定' '空白视频选项'
    $video=Grid-Wait 'frame-split-chinese-dummy-ready' {param($s)
        if($s.video.failed) {throw 'Actual Chinese frame split video presentation failed.'}
        $s.video.loaded -and !$s.video.opening -and $s.video.current_frame_drawn -and !$s.video.frame_pending -and $s.video.drawn_frame_number -eq 0}
    $script:frameSplitVideoGeneration=$video.state.video.source_generation;$script:frameSplitTimingRevision=$video.state.video.timing_revision;$script:frameSplitCurrentFrame=0
    $current=FrameSplit-Seek 50;$current=Sorting-Select $current @(0)
    Entry-ClickTarget (Grid-Field $current 'body');Entry-Key 'Ctrl+Home';Entry-Key 'Right';Entry-Key 'Shift+Right';Entry-Key 'Shift+Right'
    $current=Folding-Wait 'frame-split-chinese-native-bookmark' {param($s) $s.document.bookmark.selection_start -eq 1 -and $s.document.bookmark.selection_end -eq 3}
    Visual-Bookmark $current $finalEvents[0].Split(',',10)[9] 1 3;FrameSplit-Commands (FrameSplit-Ready 'frame-split-chinese-presented-commands') $true
    $continuedEvents=FrameSplit-SingleEvents $finalEvents 0 '' '0:00:01.98' '0:00:02.02';$continuedGroups=@((Folding-Group '101' 6 8 $true),(Folding-Group '202' 13 15 $false))
    FrameSplit-Menu 'before';$continued=Folding-Wait 'frame-split-chinese-continued' {param($s) $s.grid.total_source_rows -eq 66};$continuedIds=FrameSplit-CopyIds $continued $reopenIds @(1)
    $continuedExpected=CursorSplit-Expected $continuedEvents $continuedGroups @(0,1,6) $continuedIds 1 @(1) 1 $true;$null=CursorSplit-Check 'frame-split-chinese-continued' $continued $continuedExpected
    $before=CursorSplit-Expected $finalEvents $recombinedGroups @(0,5) $reopenIds 0 @(0) 0 $false 1 3
    $null=CursorSplit-History 'frame-split-chinese-continued-undo' 'Ctrl+Z' $before
    $continued=CursorSplit-History 'frame-split-chinese-continued-redo' 'Ctrl+Y' $continuedExpected
    Entry-Evidence 'EntryFrameSplitChineseMenusContinueFrameSplitAndUndoRedo' $continued.tree -Image
    Entry-Key 'Ctrl+S';$continued=Folding-Wait 'frame-split-final-save' {param($s) !$s.document.modified};$continuedExpected.dirty=$false;$null=CursorSplit-Check 'frame-split-final-save' $continued $continuedExpected
    $null=Folding-Disk $path $continuedEvents $continuedGroups @(0,1,6) 'frame-split-final-save'
    Entry-Evidence 'EntryFrameSplitCombinedContinuationNormalSaveAndBothNormalExits' $continued.tree -Image
    Entry-Stop
}
