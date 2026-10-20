$script:cursorSplitMenuSequence=0
function CursorSplit-Commands($Sample,[bool]$Preserve,[bool]$Video) {
    foreach($mode in 'estimate','preserve','video') {
        $command='edit/line/split/'+$mode;$actual=$Sample.state.grid.fold_commands.$command
        foreach($field in 'exists','enabled') {Folding-RequireField $actual $field ([bool])}
        $enabled=if($mode -ceq 'preserve'){$Preserve}else{$Video}
        if(!$actual.exists -or $actual.enabled -ne $enabled) {throw ('Cursor split availability differs from its explicit native input/video oracle: '+$command)}
    }
}
function CursorSplit-Menu([string]$Mode) {
    $script:cursorSplitMenuSequence++;$id='cursor-split-menu-'+$cursorSplitMenuSequence;$command='edit/line/split/'+$Mode
    $before=Grid-Observe ($id+'-before');$state=$before.state.grid.fold_commands.$command
    foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
    if(!$state.exists -or !$state.enabled) {throw ('Cursor split command is unavailable before real default XML menu input: '+$command)}
    Entry-ClickTarget (Folding-MenuTarget $script:cursorSplitCaptions.subtitle ($id+'-bar') -MenuBar)
    $captions=@($script:cursorSplitCaptions.estimate,$script:cursorSplitCaptions.preserve,$script:cursorSplitCaptions.video)
    $tree=Entry-Wait {param($t) @(foreach($popup in $t.Popups) {Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -cin $captions}}).Count -eq 3}
    $items=@(foreach($popup in $tree.Popups) {Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -cin $captions}})|Sort-Object {$_.node.bounds.y1}
    if((@($items|ForEach-Object {Entry-NodeText $_.node}) -join ',') -cne ($captions -join ',')) {throw 'Real localized Subtitle menu lost the complete ordered estimate/preserve/video cursor split inventory.'}
    Entry-ClickTarget (Folding-MenuTarget $script:cursorSplitCaptions.$Mode ($id+'-item'))
    if($command -cnotin $result.commands) {$result.commands+=$command}
}
function CursorSplit-Expected($Events,$Groups,[int[]]$Foreign,[int[]]$Ids,[int]$Active,[int[]]$Selected,[int]$Anchor,[bool]$Dirty,[int]$Start=0,[int]$End=0) {
    return [pscustomobject]@{events=@($Events);groups=@($Groups);foreign=@($Foreign);ids=@($Ids);active=$Active;selected=@($Selected);anchor=$Anchor;dirty=$Dirty;start=$Start;end=$End}
}
function CursorSplit-Check([string]$Id,$Sample,$Expected) {
    $null=RecombineTiming-Check $Id $Sample $Expected.events $Expected.groups $Expected.foreign $Expected.active $Expected.selected $Expected.anchor $Expected.ids $Expected.dirty
    Visual-Bookmark $Sample $Expected.events[$Expected.active].Split(',',10)[9] $Expected.start $Expected.end
    return $Sample
}
function CursorSplit-History([string]$Id,[string]$Key,$Expected) {
    $historyExpected=CursorSplit-Expected $Expected.events $Expected.groups $Expected.foreign $Expected.ids $Expected.active $Expected.selected $Expected.active $Expected.dirty $Expected.start $Expected.end
    $sample=Folding-History $Id $Key $historyExpected.events $historyExpected.groups $historyExpected.foreign $historyExpected.active $historyExpected.selected $historyExpected.anchor $true $historyExpected.ids
    return CursorSplit-Check $Id $sample $historyExpected
}
function CursorSplit-Caret($Sample,[int]$Start,[int]$End=$Start,[switch]$AtEnd) {
    Entry-ClickTarget (Grid-Field $Sample 'body')
    if($AtEnd) {Entry-Key 'Ctrl+End'} else {
        Entry-Key 'Ctrl+Home'
        for($i=0;$i -lt $Start;$i++) {Entry-Key 'Right'}
        for($i=$Start;$i -lt $End;$i++) {Entry-Key 'Shift+Right'}
    }
    $sample=Folding-Wait 'cursor-split-native-bookmark' {param($s) $s.document.bookmark.selection_start -eq $Start -and $s.document.bookmark.selection_end -eq $End}
    Visual-Bookmark $sample $sample.state.ass.events[$sample.state.document.active_row].Split(',',10)[9] $Start $End
    return $sample
}
function CursorSplit-InsertEvents($Events,[int]$Row,[string]$First,[string]$Second,[string]$FirstEnd,[string]$SecondStart) {
    $firstParts=$Events[$Row].Split(',',10);$secondParts=@($firstParts);$firstParts[9]=$First;$secondParts[9]=$Second
    if($FirstEnd) {$firstParts[2]=$FirstEnd};if($SecondStart) {$secondParts[1]=$SecondStart}
    return ,(@($Events[0..($Row-1)])+@(($firstParts -join ','),($secondParts -join ','))+@($Events[($Row+1)..($Events.Count-1)]))
}
function CursorSplit-NewIds($Sample,[int[]]$Before,[int]$Row) {
    $ids=@($Sample.state.ass.row_ids)
    if($ids.Count -ne $Before.Count+1 -or @($ids|Sort-Object -Unique).Count -ne $ids.Count -or $ids[$Row+1] -in $Before -or
        (@($ids[0..$Row])+@($ids[($Row+2)..($ids.Count-1)]) -join ',') -cne ($Before -join ',')) {throw 'Cursor split failed to preserve every original dialogue identity or allocate exactly one distinct fragment identity.'}
    return ,$ids
}
function CursorSplit-DraftGuard([string]$Id,$Sample,$Before,$Expected) {
    $null=Folding-Check $Sample $Expected.events $Expected.groups $Expected.foreign $Expected.active $Expected.selected $Expected.anchor $true $Expected.ids
    CursorSplit-Commands $Sample $false $false
    if(!$Sample.state.document.draft -or $Sample.state.document.committed_revision -ne $Before.state.document.committed_revision -or
        $Sample.state.document.modified -ne $Before.state.document.modified -or $Sample.state.document.can_undo -ne $Before.state.document.can_undo -or
        $Sample.state.document.can_redo -ne $Before.state.document.can_redo) {throw ('Cursor split draft guard changed committed source, row identity, selection or history: '+$Id)}
    [ordered]@{id=$Id;all_three_routes_disabled=$true;committed_revision=$Sample.state.document.committed_revision;start_text=$Sample.state.grid.fields.start.text;end_text=$Sample.state.grid.fields.end.text}|ConvertTo-Json|Set-Content (Join-Path $outputPath ($Id+'-draft-oracle.json')) -Encoding utf8NoBOM
}
function CursorSplit-Seek([int]$Frame) {
    Entry-Key 'Ctrl+G';$null=Entry-Wait {param($t) @($t.SubWindows|Where-Object {$_.title -ceq 'Jump to'}).Count -eq 1}
    Entry-TypeTarget (Entry-Field 'Frame:' 'Jump to') ([string]$Frame);Entry-Click 'OK' 'Jump to'
    $sample=Grid-Wait ('cursor-split-video-frame-'+$Frame) {param($s)
        if($s.video.failed) {throw 'Actual video presentation failed.'}
        $s.video.loaded -and !$s.video.opening -and !$s.video.frame_pending -and
        $s.video.current_frame_drawn -and !$s.video.subtitles_pending -and !$s.video.visual_pending -and $s.video.subtitles_ready -and
        $s.video.frame_number -eq $Frame -and $s.video.displayed_frame -eq $Frame -and $s.video.drawn_frame_number -eq $Frame -and
        $s.video.upload_revision -eq $s.video.drawn_revision}
    $v=$sample.state.video
    if($v.failed -or $v.source_generation -ne $script:cursorSplitVideoGeneration -or $v.frame_width -ne 640 -or $v.frame_height -ne 480 -or
        !$v.host.visible -or !$v.host.display_host_matches -or $v.host.process_id -ne $session.Process.Id -or $v.host.window_id -cne $sample.state.window_id -or $v.host.hwnd -ne $sample.state.hwnd) {throw 'Cursor split video oracle did not reach the specified actual drawn frame in its original native source and host.'}
    return Folding-Wait ('cursor-split-seek-editor-'+$Frame)
}
function Entry-Scenario {
    $result.commands=@()
    $script:cursorSplitCaptions=@{subtitle='Subtitle';estimate='Split at cursor (estimate times)';preserve='Split at cursor (preserve times)';video='Split at cursor (at video frame)'}
    $script:sortingCaptions=@{subtitle='Subtitle';transit='Select All';all='Sort all lines';selected='Sort selected lines';text='Text';text_stripped='Stripped Text';text_length='Text by Length';text_stripped_length='Stripped Text by Length'}
    $script:recombineTimingCaptions=@{subtitle='Subtitle';timing='Timing';continuous='Make Times Continuous';'edit/line/recombine'='Recombine Lines';'time/continuous/start'='Change Start';'time/continuous/end'='Change End';'time/lead/both'='Add lead in and out'}
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Audio=@{Auto=@{Commit=$false}};Subtitle=@{Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}};Video=@{'Script Resolution Mismatch'=0;'Subtitle Sync'=$false;'Open Audio'=$false;Dummy=@{Last=@{Width=640;Height=480;Length=300};FPS=25.0}}}
    $config|ConvertTo-Json -Depth 16|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"],"video/jump":["Ctrl-G"]}}')
    $raw=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-structural-editing.ass.in')) -replace '(PlayResX|LayoutResX): 320','$1: 640' -replace '(PlayResY|LayoutResY): 180','$1: 480'
    $lines=$raw -split '\r?\n';$events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'}|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
    if($events.Count -ne 64) {throw 'Cursor split source must retain its explicit sixty-four-row complete ASS inventory.'}
    Grid-EditEvent $events 1 1 '0:00:01.00';Grid-EditEvent $events 1 2 '0:00:03.40';Grid-EditEvent $events 1 9 '{\i1}café 東京 😀 Ω'
    Grid-EditEvent $events 7 1 '0:00:06.00';Grid-EditEvent $events 7 2 '0:00:07.00'
    Grid-EditEvent $events 8 1 '0:00:08.00';Grid-EditEvent $events 8 2 '0:00:09.00';Grid-EditEvent $events 8 9 '重复 Русский'
    Grid-EditEvent $events 9 1 '0:00:09.00';Grid-EditEvent $events 9 2 '0:00:10.00';Grid-EditEvent $events 9 9 '重复 Русский'
    $script:foldingStyles=@($lines|Where-Object {$_ -cmatch '^Style:'});$script:foldingInfo=@(($raw -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -match '^[^\[;\s][^:]*:'})
    $script:foldingAttachments=@("filename: structural-payload.bin`r`n!!!!`r`n")
    $marked=@($events)
    foreach($pair in @(@(0,'{=0}'),@(3,'{=0=1}'),@(5,'{=2}'),@(11,'{=3}'),@(13,'{=4}'))) {$p=$marked[$pair[0]].Split(',',10);$p[9]=$pair[1]+$p[9];$marked[$pair[0]]=$p -join ','}
    $eventIndex=0;$generated=@(foreach($line in $lines) {if($line -cmatch '^(Dialogue|Comment):') {$marked[$eventIndex];$eventIndex++} else {$line}})
    $path=Join-Path $outputPath 'cursor-split 日本語 Ω.ass';[IO.File]::WriteAllText($path,($generated -join "`n"))
    $groups=@((Folding-Group '101' 3 5 $true),(Folding-Group '202' 11 13 $false));$splitGroups=@((Folding-Group '101' 4 6 $true),(Folding-Group '202' 12 14 $false))
    $inputHash=Folding-Disk $path $events $groups @(0,3) 'cursor-split-input'
    [ordered]@{events=@($events);split_position_utf16=10;selected_range_utf16=@(10,13);first_text='{\i1}café';second_text='東京 😀 Ω';first_utf8_bytes=10;second_utf8_bytes=14;estimate_split='0:00:02.00';video_fps=25;video_source_range=@('0:00:01.00','0:00:03.40');video_frame_oracles=@(@{frame=0;split='0:00:01.02'},@{frame=25;split='0:00:01.02'},@{frame=50;split='0:00:02.02'},@{frame=84;split='0:00:03.38'},@{frame=100;split='0:00:03.38'});scenario_deadline_seconds=600;maximum_native_attempts=3}|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'cursor-split-literal-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'cursor-split-first';$session.Resize(1920,1000);Entry-Picker $path
    $initial=Folding-Wait 'cursor-split-initial' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64}
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id};$ids=@($initial.state.ass.row_ids)
    $null=CursorSplit-Check 'cursor-split-initial' $initial (CursorSplit-Expected $events $groups @(0,3) $ids 0 @(0) 0 $false)
    if($initial.state.document.can_undo -or $initial.state.document.can_redo -or @($ids|Sort-Object -Unique).Count -ne 64 -or $initial.state.grid.visible_rows -ge $initial.state.grid.total_rows -or $initial.state.video.loaded) {throw 'Cursor split must begin with clean history, unique identities, folded offscreen source and no loaded video.'}
    CursorSplit-Commands $initial $true $false
    Entry-Evidence 'EntryCursorSplitInitialCompleteAssAndVideoPrerequisiteGuards' $initial.tree -Image

    $current=Sorting-Select $initial @(6,1) -Range;$current=CursorSplit-Caret $current 10 13
    $baseline=CursorSplit-Expected $events $groups @(0,3) $ids 1 @(1..6) 6 $false 10 13
    $null=CursorSplit-Check 'cursor-split-hidden-range-before' $current $baseline
    $preservedEvents=CursorSplit-InsertEvents $events 1 '{\i1}café' '東京 😀 Ω' '' ''
    CursorSplit-Menu 'preserve';$preserved=Folding-Wait 'cursor-split-preserve' {param($s) $s.grid.total_source_rows -eq 65}
    $preservedIds=CursorSplit-NewIds $preserved $ids 1;$preservedExpected=CursorSplit-Expected $preservedEvents $splitGroups @(0,4) $preservedIds 1 (@(1)+@(3..7)) 7 $true 9 9
    $null=CursorSplit-Check 'cursor-split-preserve' $preserved $preservedExpected
    $null=CursorSplit-History 'cursor-split-preserve-undo' 'Ctrl+Z' $baseline
    $preserved=CursorSplit-History 'cursor-split-preserve-redo' 'Ctrl+Y' $preservedExpected
    Entry-Evidence 'EntryCursorSplitPreserveSelectionStartUnicodeHiddenRowsIdsAndUndoRedo' $preserved.tree -Image
    $current=CursorSplit-History 'cursor-split-preserve-restored' 'Ctrl+Z' $baseline

    foreach($boundary in @(@{id='Start';position=0;first='';second='{\i1}café 東京 😀 Ω'},@{id='End';position=17;first='{\i1}café 東京 😀 Ω';second=''})) {
        $current=Sorting-Select $current @(1);$current=CursorSplit-Caret $current $boundary.position $boundary.position -AtEnd:($boundary.id -ceq 'End')
        $before=CursorSplit-Expected $events $groups @(0,3) $ids 1 @(1) 1 $false $boundary.position $boundary.position
        $boundaryEvents=CursorSplit-InsertEvents $events 1 $boundary.first $boundary.second '' ''
        CursorSplit-Menu 'preserve';$split=Folding-Wait ('cursor-split-boundary-'+$boundary.id) {param($s) $s.grid.total_source_rows -eq 65}
        $boundaryIds=CursorSplit-NewIds $split $ids 1;$expected=CursorSplit-Expected $boundaryEvents $splitGroups @(0,4) $boundaryIds 1 @(1) 1 $true $boundary.position $boundary.position
        $null=CursorSplit-Check ('cursor-split-boundary-'+$boundary.id) $split $expected
        $null=CursorSplit-History ('cursor-split-boundary-'+$boundary.id+'-undo') 'Ctrl+Z' $before
        $split=CursorSplit-History ('cursor-split-boundary-'+$boundary.id+'-redo') 'Ctrl+Y' $expected
        Entry-Evidence ('EntryCursorSplitPreserve'+$boundary.id+'BoundaryCreatesEmptyFragmentAndHistory') $split.tree
        $current=CursorSplit-History ('cursor-split-boundary-'+$boundary.id+'-restored') 'Ctrl+Z' $before
    }
    Entry-Dummy
    $video=Grid-Wait 'cursor-split-dummy-drawn' {param($s)
        if($s.video.failed) {throw 'Actual video presentation failed.'}
        $s.video.loaded -and !$s.video.opening -and $s.video.current_frame_drawn -and !$s.video.frame_pending -and $s.video.drawn_frame_number -eq 0}
    $script:cursorSplitVideoGeneration=$video.state.video.source_generation;$current=Folding-Wait 'cursor-split-video-ready';CursorSplit-Commands $current $true $true
    $current=Sorting-Select $current @(7,1);$current=CursorSplit-Caret $current 10 13
    $baseline=CursorSplit-Expected $events $groups @(0,3) $ids 1 @(1,7) 1 $false 10 13
    $estimateEvents=CursorSplit-InsertEvents $events 1 '{\i1}café' '東京 😀 Ω' '0:00:02.00' '0:00:02.00'
    CursorSplit-Menu 'estimate';$estimate=Folding-Wait 'cursor-split-estimate' {param($s) $s.grid.total_source_rows -eq 65}
    $estimateIds=CursorSplit-NewIds $estimate $ids 1;$estimateExpected=CursorSplit-Expected $estimateEvents $splitGroups @(0,4) $estimateIds 1 @(1,8) 1 $true 9 9
    $null=CursorSplit-Check 'cursor-split-estimate' $estimate $estimateExpected
    $null=CursorSplit-History 'cursor-split-estimate-undo' 'Ctrl+Z' $baseline
    $estimate=CursorSplit-History 'cursor-split-estimate-redo' 'Ctrl+Y' $estimateExpected
    Entry-Evidence 'EntryCursorSplitEstimateUsesTrimmedUtf8BytesAndPreservesOriginalSelectionIds' $estimate.tree -Image
    $current=CursorSplit-History 'cursor-split-estimate-restored' 'Ctrl+Z' $baseline
    $current=Sorting-Select $current @(6);$current=CursorSplit-Caret $current 1
    $emptyBefore=CursorSplit-Expected $events $groups @(0,3) $ids 6 @(6) 6 $false 1 1
    $emptyEvents=CursorSplit-InsertEvents $events 6 '' '' '' '';$emptyGroups=@((Folding-Group '101' 3 5 $true),(Folding-Group '202' 12 14 $false))
    CursorSplit-Menu 'estimate';$empty=Folding-Wait 'cursor-split-estimate-empty' {param($s) $s.grid.total_source_rows -eq 65};$emptyIds=CursorSplit-NewIds $empty $ids 6
    $emptyExpected=CursorSplit-Expected $emptyEvents $emptyGroups @(0,3) $emptyIds 6 @(6) 6 $true
    $null=CursorSplit-Check 'cursor-split-estimate-empty' $empty $emptyExpected
    $null=CursorSplit-History 'cursor-split-estimate-empty-undo' 'Ctrl+Z' $emptyBefore
    $empty=CursorSplit-History 'cursor-split-estimate-empty-redo' 'Ctrl+Y' $emptyExpected
    Entry-Evidence 'EntryCursorSplitEstimateWhitespaceOnlyRetainsBothOriginalTimes' $empty.tree
    $current=CursorSplit-History 'cursor-split-estimate-empty-restored' 'Ctrl+Z' $emptyBefore

    foreach($frame in @(@{value=0;time='0:00:01.02';name='BeforeStart'},@{value=25;time='0:00:01.02';name='StartFrame'},@{value=50;time='0:00:02.02';name='InteriorFrame'},@{value=84;time='0:00:03.38';name='EndFrame'},@{value=100;time='0:00:03.38';name='AfterEnd'})) {
        $current=CursorSplit-Seek $frame.value;$current=Sorting-Select $current @(1);$current=CursorSplit-Caret $current 10 13
        $before=CursorSplit-Expected $events $groups @(0,3) $ids 1 @(1) 1 $false 10 13
        $videoEvents=CursorSplit-InsertEvents $events 1 '{\i1}café' '東京 😀 Ω' $frame.time $frame.time
        CursorSplit-Menu 'video';$split=Folding-Wait ('cursor-split-video-'+$frame.name) {param($s) $s.grid.total_source_rows -eq 65};$videoIds=CursorSplit-NewIds $split $ids 1
        $expected=CursorSplit-Expected $videoEvents $splitGroups @(0,4) $videoIds 1 @(1) 1 $true 9 9
        $null=CursorSplit-Check ('cursor-split-video-'+$frame.name) $split $expected
        $null=CursorSplit-History ('cursor-split-video-'+$frame.name+'-undo') 'Ctrl+Z' $before
        $split=CursorSplit-History ('cursor-split-video-'+$frame.name+'-redo') 'Ctrl+Y' $expected
        Entry-Evidence ('EntryCursorSplitVideo'+$frame.name+'UsesDrawnIdentityAndEndMidpoint') $split.tree
        $current=CursorSplit-History ('cursor-split-video-'+$frame.name+'-restored') 'Ctrl+Z' $before
    }

    $current=Sorting-Select $current @(1);$current=CursorSplit-Caret $current 10 13
    $baseline=CursorSplit-Expected $events $groups @(0,3) $ids 1 @(1) 1 $false 10 13
    Entry-TypeTarget (Grid-Field $current 'actor') '未提交 actor Ω😀'
    $metadata=Grid-Wait 'cursor-split-pending-actor' {param($s) $s.grid.fields.actor.text -ceq '未提交 actor Ω😀'}
    $null=Folding-Check $metadata $events $groups @(0,3) 1 @(1) 1 $true $ids;CursorSplit-Commands $metadata $false $false
    if($metadata.state.document.committed_revision -ne $current.state.document.committed_revision -or $metadata.state.document.modified -ne $current.state.document.modified -or
        $metadata.state.document.can_undo -ne $current.state.document.can_undo -or $metadata.state.document.can_redo -ne $current.state.document.can_redo) {throw 'A pending native actor edit changed complete committed source/history before cursor split.'}
    Entry-TypeTarget (Grid-Field $metadata 'actor') '分割者';$metadataRestored=Folding-Wait 'cursor-split-pending-actor-restored'
    $null=CursorSplit-Check 'cursor-split-pending-actor-restored' $metadataRestored $baseline;CursorSplit-Commands $metadataRestored $true $true
    if($metadataRestored.state.document.committed_revision -ne $current.state.document.committed_revision -or $metadataRestored.state.document.can_undo -ne $current.state.document.can_undo -or
        $metadataRestored.state.document.can_redo -ne $current.state.document.can_redo) {throw 'Restoring a pending actor draft created history or lost the existing Redo branch.'}
    Entry-Evidence 'EntryCursorSplitPendingNativeMetadataDisablesAllThreeRoutesWithoutDataLoss' $metadataRestored.tree
    $current=$metadataRestored
    Entry-TypeTarget (Grid-Field $current 'end') '0:00:00.50';$invalid=Grid-Wait 'cursor-split-invalid-draft' {param($s) $s.document.draft};CursorSplit-DraftGuard 'cursor-split-invalid' $invalid $current $baseline
    Entry-TypeTarget (Grid-Field $invalid 'end') '0:00:04.00';$draft=Grid-Wait 'cursor-split-valid-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:04.00'};CursorSplit-DraftGuard 'cursor-split-valid' $draft $current $baseline
    Entry-Evidence 'EntryCursorSplitValidAndInvalidTimingDraftsDisableAllThreeRoutes' $draft.tree
    Entry-Key 'Enter';$timedEvents=@($events);Grid-EditEvent $timedEvents 1 2 '0:00:04.00'
    $timedExpected=CursorSplit-Expected $timedEvents $groups @(0,3) $ids 1 @(1) 1 $true 10 13
    $current=Folding-Wait 'cursor-split-explicit-timing-commit' {param($s) !$s.document.draft -and $s.document.committed_revision -eq $draft.state.document.committed_revision+1};$null=CursorSplit-Check 'cursor-split-explicit-timing-commit' $current $timedExpected
    $current=CursorSplit-Caret $current 10 13;$combinedEvents=CursorSplit-InsertEvents $timedEvents 1 '{\i1}café' '東京 😀 Ω' '' ''
    CursorSplit-Menu 'preserve';$split=Folding-Wait 'cursor-split-combined' {param($s) $s.grid.total_source_rows -eq 65};$combinedIds=CursorSplit-NewIds $split $ids 1
    $combinedExpected=CursorSplit-Expected $combinedEvents $splitGroups @(0,4) $combinedIds 1 @(1) 1 $true 9 9;$null=CursorSplit-Check 'cursor-split-combined' $split $combinedExpected
    $null=CursorSplit-History 'cursor-split-explicit-split-undo' 'Ctrl+Z' $timedExpected
    $null=CursorSplit-History 'cursor-split-explicit-timing-undo' 'Ctrl+Z' $baseline
    $null=CursorSplit-History 'cursor-split-explicit-timing-redo' 'Ctrl+Y' $timedExpected
    $split=CursorSplit-History 'cursor-split-explicit-split-redo' 'Ctrl+Y' $combinedExpected
    Entry-Evidence 'EntryCursorSplitExplicitTimingAndSplitHaveSeparateUndoRedoBoundaries' $split.tree -Image
    $pair=Sorting-Select $split @(1,2);Sorting-Menu 'text_length' $true
    $sortedEvents=@($combinedEvents);$sortedEvents[1]=$combinedEvents[2];$sortedEvents[2]=$combinedEvents[1];$sortedIds=@($combinedIds);$sortedIds[1]=$combinedIds[2];$sortedIds[2]=$combinedIds[1]
    $sortedExpected=CursorSplit-Expected $sortedEvents $splitGroups @(0,4) $sortedIds 1 @(1,2) 1 $true
    $sorted=Folding-Wait 'cursor-split-combined-sort' {param($s) $s.document.committed_revision -eq $pair.state.document.committed_revision+1};$null=CursorSplit-Check 'cursor-split-combined-sort' $sorted $sortedExpected
    $pairExpected=CursorSplit-Expected $combinedEvents $splitGroups @(0,4) $combinedIds 2 @(1,2) 2 $true
    $null=CursorSplit-History 'cursor-split-combined-sort-undo' 'Ctrl+Z' $pairExpected
    $sorted=CursorSplit-History 'cursor-split-combined-sort-redo' 'Ctrl+Y' $sortedExpected
    Entry-Evidence 'EntryCursorSplitSameSessionSortMovesFragmentsByIdentityAndHistory' $sorted.tree -Image
    $pair=Sorting-Select $sorted @(9,10);RecombineTiming-Menu 'edit/line/recombine'
    $recombinedEvents=@($sortedEvents[0..8])+@($sortedEvents[10..64]);Grid-EditEvent $recombinedEvents 9 1 '0:00:08.00'
    $recombinedIds=@($sortedIds[0..8])+@($sortedIds[10..64]);$recombinedGroups=@((Folding-Group '101' 4 6 $true),(Folding-Group '202' 11 13 $false))
    $recombinedExpected=CursorSplit-Expected $recombinedEvents $recombinedGroups @(0,4) $recombinedIds 9 @(9) 9 $true
    $recombined=Folding-Wait 'cursor-split-combined-recombine' {param($s) $s.grid.total_source_rows -eq 64};$null=CursorSplit-Check 'cursor-split-combined-recombine' $recombined $recombinedExpected
    $pairExpected=CursorSplit-Expected $sortedEvents $splitGroups @(0,4) $sortedIds 10 @(9,10) 10 $true
    $null=CursorSplit-History 'cursor-split-combined-recombine-undo' 'Ctrl+Z' $pairExpected
    $recombined=CursorSplit-History 'cursor-split-combined-recombine-redo' 'Ctrl+Y' $recombinedExpected
    Entry-Evidence 'EntryCursorSplitSameSessionRecombinePreservesSplitFragmentsFoldsAndSurvivorId' $recombined.tree -Image
    RecombineTiming-Menu 'time/continuous/start';$finalEvents=@($recombinedEvents);Grid-EditEvent $finalEvents 9 1 '0:00:07.00'
    $finalExpected=CursorSplit-Expected $finalEvents $recombinedGroups @(0,4) $recombinedIds 9 @(9) 9 $true
    $final=Folding-Wait 'cursor-split-combined-direct-timing' {param($s) $s.document.committed_revision -eq $recombined.state.document.committed_revision+1};$null=CursorSplit-Check 'cursor-split-combined-direct-timing' $final $finalExpected
    $null=CursorSplit-History 'cursor-split-combined-direct-timing-undo' 'Ctrl+Z' $recombinedExpected
    $final=CursorSplit-History 'cursor-split-combined-direct-timing-redo' 'Ctrl+Y' $finalExpected
    Entry-Evidence 'EntryCursorSplitSameSessionDirectTimingRetainsCombinedSourceAndHistory' $final.tree
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $inputHash) {throw 'Cursor splitting or its combined commands wrote the source before normal Save.'}
    Entry-Key 'Ctrl+S';$saved=Folding-Wait 'cursor-split-save' {param($s) !$s.document.modified};$finalExpected.dirty=$false;$null=CursorSplit-Check 'cursor-split-save' $saved $finalExpected
    $savedHash=Folding-Disk $path $finalEvents $recombinedGroups @(0,4) 'cursor-split-save'
    $null=CursorSplit-History 'cursor-split-saved-undo' 'Ctrl+Z' $recombinedExpected
    $saved=CursorSplit-History 'cursor-split-saved-redo' 'Ctrl+Y' $finalExpected
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $savedHash) {throw 'Cursor split saved checkpoint changed on Undo/Redo.'}
    Entry-Evidence 'EntryCursorSplitNormalSaveAndHistoryRetainCompleteAssCheckpoint' $saved.tree -Image
    Entry-Stop;$script:gridIdentity=$null
    $profilePath=Join-Path $outputPath 'profile/user/config.json';$persisted=[IO.File]::ReadAllText($profilePath)|ConvertFrom-Json;$persisted.App.Language='zh_CN';$persisted|ConvertTo-Json -Depth 24|Set-Content $profilePath -Encoding utf8NoBOM
    $script:cursorSplitCaptions=@{subtitle='字幕';estimate='在光标处分割（概略计时）';preserve='在光标处分割 (保留原计时)';video='在光标处分割（以视频帧）'}
    $script:foldingColumnTitles=@('直线','层级','开始时间','结束时间','字/秒','样式','说话人','文本')
    $null=Entry-Start 'cursor-split-second' '自动化' 'AegisubGac | 无文档';$session.Resize(1920,1000);Entry-Picker $path
    $reopen=Folding-Wait 'cursor-split-chinese-reopen' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64};$script:gridIdentity=@{instance=$reopen.state.grid.instance;hwnd=$reopen.state.hwnd;window=$reopen.state.window_id};$reopenIds=@($reopen.state.ass.row_ids)
    $reopenExpected=CursorSplit-Expected $finalEvents $recombinedGroups @(0,4) $reopenIds 0 @(0) 0 $false;$null=CursorSplit-Check 'cursor-split-chinese-reopen' $reopen $reopenExpected
    if($reopen.state.document.can_undo -or $reopen.state.document.can_redo -or @($reopenIds|Sort-Object -Unique).Count -ne 64 -or $reopen.state.video.loaded -or
        (Folding-Disk $path $finalEvents $recombinedGroups @(0,4) 'cursor-split-chinese-reopen') -cne $savedHash) {throw 'Same-profile Chinese fresh process lost saved complete source, folds, metadata, clean history or disabled linked-media policy.'}
    CursorSplit-Commands $reopen $true $false
    Entry-Evidence 'EntryCursorSplitChineseSameProfileRestartReopensCompleteSourceCleanHistory' $reopen.tree -Image
    $current=Sorting-Select $reopen @(1);$current=CursorSplit-Caret $current 0
    $continuedEvents=CursorSplit-InsertEvents $finalEvents 1 '' '東京 😀 Ω' '' '';$continuedGroups=@((Folding-Group '101' 5 7 $true),(Folding-Group '202' 12 14 $false))
    CursorSplit-Menu 'preserve';$continued=Folding-Wait 'cursor-split-chinese-continued' {param($s) $s.grid.total_source_rows -eq 65};$continuedIds=CursorSplit-NewIds $continued $reopenIds 1
    $continuedExpected=CursorSplit-Expected $continuedEvents $continuedGroups @(0,5) $continuedIds 1 @(1) 1 $true;$null=CursorSplit-Check 'cursor-split-chinese-continued' $continued $continuedExpected
    $before=CursorSplit-Expected $finalEvents $recombinedGroups @(0,4) $reopenIds 1 @(1) 1 $false
    $null=CursorSplit-History 'cursor-split-chinese-undo' 'Ctrl+Z' $before
    $continued=CursorSplit-History 'cursor-split-chinese-redo' 'Ctrl+Y' $continuedExpected
    Entry-Evidence 'EntryCursorSplitChineseDefaultMenuContinuesPreserveAndUndoRedo' $continued.tree -Image
    Entry-Key 'Ctrl+S';$continued=Folding-Wait 'cursor-split-final-save' {param($s) !$s.document.modified};$continuedExpected.dirty=$false;$null=CursorSplit-Check 'cursor-split-final-save' $continued $continuedExpected
    $null=Folding-Disk $path $continuedEvents $continuedGroups @(0,5) 'cursor-split-final-save'
    Entry-Evidence 'EntryCursorSplitCombinedContinuationNormalSaveAndBothNormalExits' $continued.tree -Image
    Entry-Stop
}
