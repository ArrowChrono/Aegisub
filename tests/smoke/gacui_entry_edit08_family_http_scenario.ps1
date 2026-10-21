$script:edit08FamilyMenuSequence=0
function Edit08Family-Captions([bool]$Chinese) {
    if($Chinese) {
        $script:edit08FamilySubtitle='字幕'
        $script:edit08FamilyCaptions=[ordered]@{
            'edit/line/split/estimate'='在光标处分割（概略计时）'
            'edit/line/split/preserve'='在光标处分割 (保留原计时)'
            'edit/line/split/video'='在光标处分割（以视频帧）'
            'edit/line/split/before'='以当前帧前分割行'
            'edit/line/split/after'='以当前帧后分割行'
            'subtitle/insert/before/videotime'='当前行之前，以视频时间起始'
            'subtitle/insert/after/videotime'='当前行之后，以视频时间起始'
            'edit/line/split/by_karaoke'='分割行（按照卡拉OK）'
        }
        $script:frameSplitCaptions=@{subtitle='字幕';before='以当前帧前分割行';after='以当前帧后分割行';jump='跳至';frame='帧：';ok='确定'}
        $script:foldingColumnTitles=@('直线','层级','开始时间','结束时间','字/秒','样式','说话人','文本')
    } else {
        $script:edit08FamilySubtitle='Subtitle'
        $script:edit08FamilyCaptions=[ordered]@{
            'edit/line/split/estimate'='Split at cursor (estimate times)'
            'edit/line/split/preserve'='Split at cursor (preserve times)'
            'edit/line/split/video'='Split at cursor (at video frame)'
            'edit/line/split/before'='Split lines before current frame'
            'edit/line/split/after'='Split lines after current frame'
            'subtitle/insert/before/videotime'='Before Current, at Video Time'
            'subtitle/insert/after/videotime'='After Current, at Video Time'
            'edit/line/split/by_karaoke'='Split Lines (by karaoke)'
        }
        $script:frameSplitCaptions=@{subtitle='Subtitle';before='Split lines before current frame';after='Split lines after current frame';jump='Jump to';frame='Frame:';ok='OK'}
        $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    }
}
function Edit08Family-VideoGuard($Sample,[bool]$Enabled) {
    foreach($command in 'edit/line/split/estimate','edit/line/split/video','edit/line/split/before','edit/line/split/after','subtitle/insert/before/videotime','subtitle/insert/after/videotime') {
        $state=$Sample.state.grid.fold_commands.$command
        foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
        if(!$state.exists -or $state.enabled -ne $Enabled) {throw ('EDIT-08 video prerequisite state differs from its explicit complete-family oracle: '+$command)}
    }
    foreach($command in 'edit/line/split/preserve','edit/line/split/by_karaoke') {
        $state=$Sample.state.grid.fold_commands.$command
        foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
        if(!$state.exists -or !$state.enabled) {throw ('EDIT-08 non-video route is missing or disabled for the pristine selected source: '+$command)}
    }
}
function Edit08Family-Menu([string]$Command) {
    $script:edit08FamilyMenuSequence++;$id='edit08-family-menu-'+$edit08FamilyMenuSequence
    $before=if($Command -cne 'edit/line/split/preserve' -and $Command -cne 'edit/line/split/by_karaoke'){FrameSplit-Ready ($id+'-drawn')}else{Grid-Observe ($id+'-before')}
    $state=$before.state.grid.fold_commands.$Command
    foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
    if(!$state.exists -or !$state.enabled) {throw ('EDIT-08 command is unavailable before its actual default XML menu input: '+$Command)}
    Entry-ClickTarget (Folding-MenuTarget $script:edit08FamilySubtitle ($id+'-bar') -MenuBar)
    $captions=@($script:edit08FamilyCaptions.Values)
    $tree=Entry-Wait {param($t) @(foreach($popup in $t.Popups) {Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -cin $captions}}).Count -eq 8}
    $items=@(foreach($popup in $tree.Popups) {Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -cin $captions}})
    foreach($caption in $captions) {
        if(@($items|Where-Object {(Entry-NodeText $_.node) -ceq $caption}).Count -ne 1) {throw 'Actual localized Subtitle menu lacks the complete unique eight-route EDIT-08 inventory.'}
    }
    Entry-ClickTarget (Folding-MenuTarget $script:edit08FamilyCaptions[$Command] ($id+'-item'))
    if($Command -cnotin $result.commands) {$result.commands+=$Command}
}
function Edit08Family-Splice($Items,[int]$Row,[int]$Remove,$Replacement) {
    return ,(@(for($i=0;$i -lt $Row;$i++) {$Items[$i]})+@($Replacement)+@(for($i=$Row+$Remove;$i -lt $Items.Count;$i++) {$Items[$i]}))
}
function Edit08Family-ReplacementIds($Sample,[int[]]$Before,[int]$Row,[int]$Count) {
    $ids=@($Sample.state.ass.row_ids)
    $added=@($ids[$Row..($Row+$Count-1)])
    if($ids.Count -ne $Before.Count+$Count-1 -or @($ids|Sort-Object -Unique).Count -ne $ids.Count -or
        @($added|Where-Object {$_ -in $Before}).Count -or $Before[$Row] -in $ids -or
        ((Edit08Family-Splice $ids $Row $Count @()) -join ',') -cne ((Edit08Family-Splice $Before $Row 1 @()) -join ',')) {throw 'Karaoke replacement retained its removed source ID, reused a generated identity or changed an unrelated source identity.'}
    return ,$ids
}
function Edit08Family-RoundTrip([string]$Id,$Sample,$Before,$After) {
    $null=CursorSplit-Check $Id $Sample $After
    if(!$Sample.state.document.can_undo -or $Sample.state.document.can_redo) {throw 'A composed EDIT-08 operation did not establish one normal current history branch.'}
    $null=CursorSplit-History ($Id+'-undo') 'Ctrl+Z' $Before
    return CursorSplit-History ($Id+'-redo') 'Ctrl+Y' $After
}
function Entry-Scenario {
    $result.commands=@();Edit08Family-Captions $false
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Audio=@{Auto=@{Commit=$false}};Timing=@{'Default Duration'=1370};Subtitle=@{Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}};Video=@{'Script Resolution Mismatch'=0;'Subtitle Sync'=$false;'Open Audio'=$false;Dummy=@{Last=@{Width=640;Height=480;Length=300};FPS=25.0}}}
    $config|ConvertTo-Json -Depth 16|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"],"video/jump":["Ctrl-G"]}}')
    $raw=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-structural-editing.ass.in')) -replace '(PlayResX|LayoutResX): 320','$1: 640' -replace '(PlayResY|LayoutResY): 180','$1: 480'
    $lines=$raw -split '\r?\n';$events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'}|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
    if($events.Count -ne 64) {throw 'EDIT-08 composition requires its independent sixty-four-row complete ASS source.'}
    foreach($row in 14,15,16,17) {Grid-EditEvent $events $row 1 '0:00:01.00';Grid-EditEvent $events $row 2 '0:00:03.40'}
    foreach($row in 14,15,16) {Grid-EditEvent $events $row 9 '{\i1}café 東京 😀 Ω'}
    Grid-EditEvent $events 17 9 '{\b1}Frame before Ελληνικά'
    Grid-EditEvent $events 18 0 'Comment: 7';Grid-EditEvent $events 18 1 '0:00:03.00';Grid-EditEvent $events 18 2 '0:00:05.00';Grid-EditEvent $events 18 4 '唱者 Ω😀';Grid-EditEvent $events 18 9 '{\i1\k30}café{\K40} 東京{\ko50} 😀'
    Grid-EditEvent $events 19 1 '0:00:06.00';Grid-EditEvent $events 19 2 '0:00:07.20';Grid-EditEvent $events 19 9 '{\kf40}再{\k80}见 Ω'
    $script:foldingStyles=@($lines|Where-Object {$_ -cmatch '^Style:'});$script:foldingInfo=@(($raw -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -match '^[^\[;\s][^:]*:'})
    $script:foldingAttachments=@("filename: structural-payload.bin`r`n!!!!`r`n")
    $marked=@($events)
    foreach($pair in @(@(0,'{=0}'),@(3,'{=0=1}'),@(5,'{=2}'),@(11,'{=3}'),@(13,'{=4}'),@(18,'{=0}'))) {$p=$marked[$pair[0]].Split(',',10);$p[9]=$pair[1]+$p[9];$marked[$pair[0]]=$p -join ','}
    $eventIndex=0;$generated=@(foreach($line in $lines) {if($line -cmatch '^(Dialogue|Comment):') {$marked[$eventIndex];$eventIndex++} else {$line}})
    $path=Join-Path $outputPath 'edit08-family 日本語 Ω.ass';[IO.File]::WriteAllText($path,($generated -join "`n"))
    $groups=@((Folding-Group '101' 3 5 $true),(Folding-Group '202' 11 13 $false));$foreign=@(0,3,18)
    $inputHash=Folding-Disk $path $events $groups $foreign 'edit08-family-input'
    $vfrPath=Join-Path $outputPath 'family-alternating 日本語.txt';$timestamps=@(for($i=0;$i -lt 300;$i++) {[int][Math]::Floor($i/2.0)*120+$(if($i%2){40}else{0})})
    @('# timecode format v2')+$timestamps|Set-Content -LiteralPath $vfrPath -Encoding utf8NoBOM
    [ordered]@{source_events=@($events);eight_route_session=$true;default_duration_ms=1370;cfr_cursor_frame50_end_ms=2020;vfr_frame50_timestamp_ms=3000;vfr_frame50_start_ms=2960;vfr_frame50_end_ms=3020;vfr_insert_end_ms=4330;chinese_frame25_start_ms=980;chinese_insert_end_ms=2350;scenario_deadline_seconds=600;maximum_unchanged_attempts=1}|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'edit08-family-literal-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'edit08-family-first';$session.Resize(1920,1000);Entry-Picker $path
    $current=Folding-Wait 'edit08-family-initial' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64}
    $script:gridIdentity=@{instance=$current.state.grid.instance;hwnd=$current.state.hwnd;window=$current.state.window_id};$ids=@($current.state.ass.row_ids)
    $initialExpected=CursorSplit-Expected $events $groups $foreign $ids 0 @(0) 0 $false;$null=CursorSplit-Check 'edit08-family-initial' $current $initialExpected
    if($current.state.document.can_undo -or $current.state.document.can_redo -or $current.state.video.loaded -or @($ids|Sort-Object -Unique).Count -ne 64 -or $current.state.grid.visible_rows -ge $current.state.grid.total_rows) {throw 'EDIT-08 family must begin with pristine history, unique IDs, hidden/offscreen sources and no implicitly reopened video.'}
    Edit08Family-VideoGuard $current $false
    Entry-Evidence 'EntryEdit08FamilyInitialCompleteAssAllRoutesAndVideoGuards' $current.tree -Image
    Entry-Dummy;$video=Grid-Wait 'edit08-family-dummy-drawn' {param($s)
        if($s.video.failed) {throw 'EDIT-08 family actual video presentation failed.'}
        $s.video.loaded -and !$s.video.opening -and $s.video.current_frame_drawn -and !$s.video.frame_pending -and $s.video.drawn_frame_number -eq 0}
    $script:frameSplitVideoGeneration=$video.state.video.source_generation;$script:frameSplitTimingRevision=$video.state.video.timing_revision;$script:frameSplitCurrentFrame=0
    $current=FrameSplit-Seek 50

    $current=Sorting-Select $current @(14);$current=CursorSplit-Caret $current 10 13
    $before=CursorSplit-Expected $events $groups $foreign $ids 14 @(14) 14 $false 10 13
    $next=CursorSplit-InsertEvents $events 14 '{\i1}café' '東京 😀 Ω' '' ''
    Edit08Family-Menu 'edit/line/split/preserve';$split=Folding-Wait 'edit08-family-preserve' {param($s) $s.grid.total_source_rows -eq 65};$newIds=CursorSplit-NewIds $split $ids 14;$foreign=@(0,3,19)
    $after=CursorSplit-Expected $next $groups $foreign $newIds 14 @(14) 14 $true 9 9;$current=Edit08Family-RoundTrip 'edit08-family-preserve' $split $before $after
    Entry-Evidence 'EntryEdit08FamilyPreserveStartsPersistentUnicodeFragmentChain' $current.tree
    $events=$next;$ids=$newIds

    $current=Sorting-Select $current @(16);$current=CursorSplit-Caret $current 10 13
    $before=CursorSplit-Expected $events $groups $foreign $ids 16 @(16) 16 $true 10 13
    $next=CursorSplit-InsertEvents $events 16 '{\i1}café' '東京 😀 Ω' '0:00:02.00' '0:00:02.00'
    Edit08Family-Menu 'edit/line/split/estimate';$split=Folding-Wait 'edit08-family-estimate' {param($s) $s.grid.total_source_rows -eq 66};$newIds=CursorSplit-NewIds $split $ids 16;$foreign=@(0,3,20)
    $after=CursorSplit-Expected $next $groups $foreign $newIds 16 @(16) 16 $true 9 9;$current=Edit08Family-RoundTrip 'edit08-family-estimate' $split $before $after
    Entry-Evidence 'EntryEdit08FamilyEstimateRetainsPriorFragmentsAndIndependentByteTiming' $current.tree
    $events=$next;$ids=$newIds

    $current=Sorting-Select $current @(18);$current=CursorSplit-Caret $current 10 13
    $before=CursorSplit-Expected $events $groups $foreign $ids 18 @(18) 18 $true 10 13
    $next=CursorSplit-InsertEvents $events 18 '{\i1}café' '東京 😀 Ω' '0:00:02.02' '0:00:02.02'
    Edit08Family-Menu 'edit/line/split/video';$split=Folding-Wait 'edit08-family-cursor-video' {param($s) $s.grid.total_source_rows -eq 67};$newIds=CursorSplit-NewIds $split $ids 18;$foreign=@(0,3,21)
    $after=CursorSplit-Expected $next $groups $foreign $newIds 18 @(18) 18 $true 9 9;$current=Edit08Family-RoundTrip 'edit08-family-cursor-video' $split $before $after
    Entry-Evidence 'EntryEdit08FamilyCursorVideoUsesActualCfrDrawWithoutReplacingEarlierSplits' $current.tree -Image
    $events=$next;$ids=$newIds

    $beforeTimeline=Grid-Observe 'edit08-family-before-vfr';Entry-Picker $vfrPath -Timecodes;$null=Entry-TimecodeConsumer 600
    $timeline=Grid-Wait 'edit08-family-vfr-accepted' {param($s) $s.video.loaded -and !$s.video.opening -and $s.video.timing_revision -gt $beforeTimeline.state.video.timing_revision};Structural-NoMutation $timeline $beforeTimeline
    if($timeline.state.video.source_generation -ne $script:frameSplitVideoGeneration) {throw 'Family VFR loading replaced the actual current video source.'}
    $script:frameSplitTimingRevision=$timeline.state.video.timing_revision;$current=FrameSplit-Seek 50
    $current=Sorting-Select $current @(20);$current=CursorSplit-Caret $current 1 3
    $before=CursorSplit-Expected $events $groups $foreign $ids 20 @(20) 20 $true 1 3
    $next=FrameSplit-SingleEvents $events 20 '0:00:02.96' '0:00:02.96'
    Edit08Family-Menu 'edit/line/split/before';$split=Folding-Wait 'edit08-family-frame-before' {param($s) $s.grid.total_source_rows -eq 68};$newIds=FrameSplit-CopyIds $split $ids @(21);$foreign=@(0,3,22)
    $after=CursorSplit-Expected $next $groups $foreign $newIds 21 @(21) 21 $true;$current=Edit08Family-RoundTrip 'edit08-family-frame-before' $split $before $after
    Entry-Evidence 'EntryEdit08FamilyBeforeFrameUsesFreshVfrBoundaryAndPreservesCursorResults' $current.tree
    $events=$next;$ids=$newIds

    $before=CursorSplit-Expected $events $groups $foreign $ids 21 @(21) 21 $true
    $next=FrameSplit-SingleEvents $events 21 '0:00:03.02' '0:00:03.02'
    Edit08Family-Menu 'edit/line/split/after';$split=Folding-Wait 'edit08-family-frame-after' {param($s) $s.grid.total_source_rows -eq 69};$newIds=FrameSplit-CopyIds $split $ids @(22);$foreign=@(0,3,23)
    $after=CursorSplit-Expected $next $groups $foreign $newIds 22 @(22) 22 $true;$current=Edit08Family-RoundTrip 'edit08-family-frame-after' $split $before $after
    Entry-Evidence 'EntryEdit08FamilyAfterFrameContinuesJustCreatedCopyWithDistinctHistory' $current.tree
    $events=$next;$ids=$newIds

    $before=CursorSplit-Expected $events $groups $foreign $ids 22 @(22) 22 $true
    $blank='Dialogue: 0,0:00:02.96,0:00:04.33,Default,,0,0,0,,';$next=Edit08Family-Splice $events 22 0 @($blank)
    Edit08Family-Menu 'subtitle/insert/before/videotime';$inserted=Folding-Wait 'edit08-family-insert-before' {param($s) $s.grid.total_source_rows -eq 70};$newIds=FrameSplit-CopyIds $inserted $ids @(22);$foreign=@(0,3,24)
    $after=CursorSplit-Expected $next $groups $foreign $newIds 22 @(22) 22 $true;$current=Edit08Family-RoundTrip 'edit08-family-insert-before' $inserted $before $after
    Entry-Evidence 'EntryEdit08FamilyVideoInsertBeforeUsesDrawnStartAndFreshDefaults' $current.tree
    $events=$next;$ids=$newIds

    $before=CursorSplit-Expected $events $groups $foreign $ids 22 @(22) 22 $true;$next=Edit08Family-Splice $events 23 0 @($blank)
    Edit08Family-Menu 'subtitle/insert/after/videotime';$inserted=Folding-Wait 'edit08-family-insert-after' {param($s) $s.grid.total_source_rows -eq 71};$newIds=FrameSplit-CopyIds $inserted $ids @(23);$foreign=@(0,3,25)
    $after=CursorSplit-Expected $next $groups $foreign $newIds 23 @(23) 23 $true;$current=Edit08Family-RoundTrip 'edit08-family-insert-after' $inserted $before $after
    Entry-Evidence 'EntryEdit08FamilyVideoInsertAfterContinuesFreshLineAndRetainsWholeChain' $current.tree
    $events=$next;$ids=$newIds

    $current=Sorting-Select $current @(25);$before=CursorSplit-Expected $events $groups $foreign $ids 25 @(25) 25 $true
    $syllables=@($events[25],$events[25],$events[25]);Grid-EditEvent $syllables 0 1 '0:00:03.00';Grid-EditEvent $syllables 0 2 '0:00:03.30';Grid-EditEvent $syllables 0 9 '{\i1}café';Grid-EditEvent $syllables 1 1 '0:00:03.30';Grid-EditEvent $syllables 1 2 '0:00:03.70';Grid-EditEvent $syllables 1 9 ' 東京';Grid-EditEvent $syllables 2 1 '0:00:03.70';Grid-EditEvent $syllables 2 2 '0:00:05.00';Grid-EditEvent $syllables 2 9 ' 😀'
    $next=Edit08Family-Splice $events 25 1 $syllables
    Edit08Family-Menu 'edit/line/split/by_karaoke';$split=Folding-Wait 'edit08-family-karaoke' {param($s) $s.grid.total_source_rows -eq 73};$newIds=Edit08Family-ReplacementIds $split $ids 25 3;$foreign=@(0,3,25,26,27)
    $after=CursorSplit-Expected $next $groups $foreign $newIds 25 @(25,26,27) 25 $true;$current=Edit08Family-RoundTrip 'edit08-family-karaoke' $split $before $after
    Entry-Evidence 'EntryEdit08FamilyKaraokeCompletesEightRouteSessionWithFreshCommentMetadata' $current.tree -Image
    $events=$next;$ids=$newIds;$finalExpected=$after
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $inputHash) {throw 'An EDIT-08 family command wrote the complete source before normal Save.'}
    Entry-Key 'Ctrl+S';$saved=Folding-Wait 'edit08-family-save' {param($s) !$s.document.modified};$finalExpected.dirty=$false;$null=CursorSplit-Check 'edit08-family-save' $saved $finalExpected
    $savedHash=Folding-Disk $path $events $groups $foreign 'edit08-family-save';$before.dirty=$true
    $null=CursorSplit-History 'edit08-family-saved-undo' 'Ctrl+Z' $before;$saved=CursorSplit-History 'edit08-family-saved-redo' 'Ctrl+Y' $finalExpected
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $savedHash) {throw 'Family Undo/Redo changed its complete normal saved checkpoint on disk.'}
    Entry-Evidence 'EntryEdit08FamilyNormalSaveAndHistoryRetainAllEightResultsAndFolds' $saved.tree -Image
    Entry-Stop;$script:gridIdentity=$null

    $profilePath=Join-Path $outputPath 'profile/user/config.json';$persisted=[IO.File]::ReadAllText($profilePath)|ConvertFrom-Json;$persisted.App.Language='zh_CN';$persisted|ConvertTo-Json -Depth 24|Set-Content $profilePath -Encoding utf8NoBOM
    Edit08Family-Captions $true
    $null=Entry-Start 'edit08-family-second' '自动化' 'AegisubGac | 无文档';$session.Resize(1920,1000);Entry-Picker $path
    $current=Folding-Wait 'edit08-family-chinese-reopen' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 73};$script:gridIdentity=@{instance=$current.state.grid.instance;hwnd=$current.state.hwnd;window=$current.state.window_id};$ids=@($current.state.ass.row_ids)
    $reopenExpected=CursorSplit-Expected $events $groups $foreign $ids 0 @(0) 0 $false;$null=CursorSplit-Check 'edit08-family-chinese-reopen' $current $reopenExpected
    if($current.state.document.can_undo -or $current.state.document.can_redo -or $current.state.video.loaded -or @($ids|Sort-Object -Unique).Count -ne 73 -or (Folding-Disk $path $events $groups $foreign 'edit08-family-chinese-reopen') -cne $savedHash) {throw 'Chinese same-profile restart lost the complete eight-route saved source, unique IDs, clean history or disabled linked-media policy.'}
    Edit08Family-VideoGuard $current $false
    Entry-Evidence 'EntryEdit08FamilyChineseRestartReopensEntireCompositionWithCleanHistory' $current.tree -Image
    $current=Sorting-Select $current @(28);$before=CursorSplit-Expected $events $groups $foreign $ids 28 @(28) 28 $false
    $syllables=@($events[28],$events[28]);Grid-EditEvent $syllables 0 1 '0:00:06.00';Grid-EditEvent $syllables 0 2 '0:00:06.40';Grid-EditEvent $syllables 0 9 '再';Grid-EditEvent $syllables 1 1 '0:00:06.40';Grid-EditEvent $syllables 1 2 '0:00:07.20';Grid-EditEvent $syllables 1 9 '见 Ω'
    $next=Edit08Family-Splice $events 28 1 $syllables
    Edit08Family-Menu 'edit/line/split/by_karaoke';$split=Folding-Wait 'edit08-family-chinese-karaoke' {param($s) $s.grid.total_source_rows -eq 74};$newIds=Edit08Family-ReplacementIds $split $ids 28 2
    $after=CursorSplit-Expected $next $groups $foreign $newIds 28 @(28,29) 28 $true;$current=Edit08Family-RoundTrip 'edit08-family-chinese-karaoke' $split $before $after
    Entry-Evidence 'EntryEdit08FamilyChineseKaraokeContinuesSavedCompositionAndHistory' $current.tree
    $events=$next;$ids=$newIds
    Entry-Menu '视频' '使用虚拟视频...';$null=Entry-Wait {param($t) @($t.SubWindows|Where-Object {$_.title -ceq '空白视频选项'}).Count -eq 1};Entry-Click '确定' '空白视频选项'
    $video=Grid-Wait 'edit08-family-chinese-dummy-drawn' {param($s)
        if($s.video.failed) {throw 'Actual Chinese EDIT-08 video presentation failed.'}
        $s.video.loaded -and !$s.video.opening -and $s.video.current_frame_drawn -and !$s.video.frame_pending -and $s.video.drawn_frame_number -eq 0}
    $script:frameSplitVideoGeneration=$video.state.video.source_generation;$script:frameSplitTimingRevision=$video.state.video.timing_revision;$script:frameSplitCurrentFrame=0
    $current=FrameSplit-Seek 25;$current=Sorting-Select $current @(29);$before=CursorSplit-Expected $events $groups $foreign $ids 29 @(29) 29 $true
    $next=Edit08Family-Splice $events 30 0 @('Dialogue: 0,0:00:00.98,0:00:02.35,Default,,0,0,0,,')
    Edit08Family-Menu 'subtitle/insert/after/videotime';$inserted=Folding-Wait 'edit08-family-chinese-insert' {param($s) $s.grid.total_source_rows -eq 75};$newIds=FrameSplit-CopyIds $inserted $ids @(30)
    $after=CursorSplit-Expected $next $groups $foreign $newIds 30 @(30) 30 $true;$current=Edit08Family-RoundTrip 'edit08-family-chinese-insert' $inserted $before $after
    Entry-Evidence 'EntryEdit08FamilyChineseVideoInsertUsesNewDrawnSourceAndInheritedStyle' $current.tree -Image
    $events=$next;$ids=$newIds
    Entry-Key 'Ctrl+S';$saved=Folding-Wait 'edit08-family-final-save' {param($s) !$s.document.modified};$after.dirty=$false;$null=CursorSplit-Check 'edit08-family-final-save' $saved $after
    $finalHash=Folding-Disk $path $events $groups $foreign 'edit08-family-final-save';$null=CursorSplit-History 'edit08-family-final-save-undo' 'Ctrl+Z' $before;$saved=CursorSplit-History 'edit08-family-final-save-redo' 'Ctrl+Y' $after
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $finalHash) {throw 'Continued family history changed the final saved source on disk.'}
    Entry-Evidence 'EntryEdit08FamilyFinalNormalSavePreservesContinuationAndBothNormalExits' $saved.tree -Image
    Entry-Stop
}
