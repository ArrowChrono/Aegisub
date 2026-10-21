$script:karaokeSplitMenuSequence=0
$script:karaokeSplitCaretSequence=0
function KaraokeSplit-Command($Sample,[bool]$Enabled) {
    $state=$Sample.state.grid.fold_commands.'edit/line/split/by_karaoke'
    foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
    if(!$state.exists -or $state.enabled -ne $Enabled) {throw 'Karaoke split availability differs from its committed source/selection/draft prerequisite.'}
}
function KaraokeSplit-Menu {
    $script:karaokeSplitMenuSequence++;$id='karaoke-split-menu-'+$karaokeSplitMenuSequence
    $before=Grid-Observe ($id+'-before');KaraokeSplit-Command $before $true
    Entry-ClickTarget (Folding-MenuTarget $script:karaokeSplitCaptions.subtitle ($id+'-bar') -MenuBar)
    Entry-ClickTarget (Folding-MenuTarget $script:karaokeSplitCaptions.karaoke ($id+'-item'))
    if('edit/line/split/by_karaoke' -cnotin $result.commands) {$result.commands+='edit/line/split/by_karaoke'}
}
function KaraokeSplit-Caret($Sample,[string]$ExpectedBody) {
    $script:karaokeSplitCaretSequence++
    Entry-ClickTarget (Grid-Field $Sample 'body');Entry-Key 'Ctrl+Home';Entry-Key 'Right';Entry-Key 'Shift+Right';Entry-Key 'Shift+Right'
    $sample=Folding-Wait ('karaoke-split-native-bookmark-'+$karaokeSplitCaretSequence) {param($s) $s.document.bookmark.selection_start -eq 1 -and $s.document.bookmark.selection_end -eq 3}
    Visual-Bookmark $sample $ExpectedBody 1 3
    return $sample
}
function KaraokeSplit-Events($Events,[hashtable]$Replacements) {
    return ,@(for($row=0;$row -lt $Events.Count;$row++) {
        if(!$Replacements.ContainsKey($row)) {$Events[$row];continue}
        foreach($fragment in $Replacements[$row]) {
            $parts=$Events[$row].Split(',',10);$parts[1]=$fragment[0];$parts[2]=$fragment[1];$parts[9]=$fragment[2]
            $parts -join ','
        }
    })
}
function KaraokeSplit-Ids($Sample,[int[]]$Before,[int[]]$Removed,[int[]]$Generated) {
    $ids=@($Sample.state.ass.row_ids)
    $survivingBefore=@(for($row=0;$row -lt $Before.Count;$row++) {if($row -notin $Removed) {$Before[$row]}})
    $survivingAfter=@(for($row=0;$row -lt $ids.Count;$row++) {if($row -notin $Generated) {$ids[$row]}})
    if($ids.Count -ne $Before.Count-$Removed.Count+$Generated.Count -or @($ids|Sort-Object -Unique).Count -ne $ids.Count -or
        ($survivingBefore -join ',') -cne ($survivingAfter -join ',') -or @($Generated|Where-Object {$ids[$_] -in $Before}).Count -or
        @($Removed|Where-Object {$Before[$_] -in $ids}).Count) {throw 'Karaoke split failed to replace exactly its splittable source identities, preserve all survivor identities or allocate fresh generated identities.'}
    return ,$ids
}
function KaraokeSplit-Guard([string]$Id,$Sample,$Before,$Expected,[bool]$Timing) {
    $null=Folding-Check $Sample $Expected.events $Expected.groups $Expected.foreign $Expected.active $Expected.selected $Expected.anchor $true $Expected.ids
    KaraokeSplit-Command $Sample $false
    if($Sample.state.document.draft -ne $Timing -or $Sample.state.document.committed_revision -ne $Before.state.document.committed_revision -or
        $Sample.state.document.modified -ne $Before.state.document.modified -or $Sample.state.document.can_undo -ne $Before.state.document.can_undo -or
        $Sample.state.document.can_redo -ne $Before.state.document.can_redo) {throw ('Karaoke split draft guard changed complete committed source, selection or history: '+$Id)}
}
function Entry-Scenario {
    $result.commands=@();$script:karaokeSplitCaptions=@{subtitle='Subtitle';karaoke='Split Lines (by karaoke)'}
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Audio=@{Auto=@{Commit=$false}};Subtitle=@{Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}}}
    $config|ConvertTo-Json -Depth 16|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"]}}')
    $raw=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-structural-editing.ass.in'))
    $lines=$raw -split '\r?\n';$events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'}|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
    if($events.Count -ne 64) {throw 'Karaoke split requires the complete explicit sixty-four-row multilingual folded ASS fixture.'}
    foreach($edit in @(
        @(0,1,'0:00:01.00'),@(0,2,'0:00:03.00'),@(0,9,'{\k50\b1}café{\K75\i1} 東京{\ko25}😀'),
        @(1,1,'0:00:04.00'),@(1,2,'0:00:06.00'),@(1,9,'{\kt20\k30}gap{\kt100\kf25}東京{\kt80\ko15}Ω'),
        @(2,1,'0:00:01.00'),@(2,2,'0:00:01.60'),@(2,9,'{\k80}長{\ko30}終{\k20}'),
        @(3,9,'{\k40}Fold start{\kf20}Ω'),@(4,9,'{\k0}A{\ko20}{\k30}B'),
        @(5,9,'{\k0}{\K0}{\ko0}'),@(6,9,'{\k0}{\K0}{\ko0}'),@(7,9,'{\k50}single😀'),
        @(8,9,'plain multiple words 東京 😀'),@(9,9,'{\kt25\k0}'),
        @(10,9,'{\k30\b1}α{note}{\p1}m 0 0 l 10 10{\p0}{\kf20\i1}終'),
        @(11,9,'{\k40}expanded Ω{\K20}終'),@(12,9,'{\k25}中{\ko25}😀'),@(13,9,'{\k30}expanded end{\kf50}終')
    )) {Grid-EditEvent $events $edit[0] $edit[1] $edit[2]}
    $script:foldingStyles=@($lines|Where-Object {$_ -cmatch '^Style:'});$script:foldingInfo=@(($raw -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -match '^[^\[;\s][^:]*:'})
    $script:foldingAttachments=@("filename: structural-payload.bin`r`n!!!!`r`n")
    $marked=@($events)
    foreach($pair in @(@(0,'{=0}'),@(3,'{=0=1}'),@(5,'{=2}'),@(11,'{=3}'),@(13,'{=4}'))) {$p=$marked[$pair[0]].Split(',',10);$p[9]=$pair[1]+$p[9];$marked[$pair[0]]=$p -join ','}
    $eventIndex=0;$generated=@(foreach($line in $lines) {if($line -cmatch '^(Dialogue|Comment):') {$marked[$eventIndex];$eventIndex++} else {$line}})
    $path=Join-Path $outputPath 'karaoke split 日本語 Ω.ass';[IO.File]::WriteAllText($path,($generated -join "`n"))
    $groups=@((Folding-Group '101' 3 5 $true),(Folding-Group '202' 11 13 $false));$inputHash=Folding-Disk $path $events $groups @(0,3) 'karaoke-split-input'
    $typed=@(@('0:00:01.00','0:00:01.50','{\b1}café'),@('0:00:01.50','0:00:02.25','{\i1} 東京'),@('0:00:02.25','0:00:03.00','😀'))
    $explicit=@(@('0:00:04.20','0:00:04.50','gap'),@('0:00:05.00','0:00:05.25','東京'),@('0:00:04.80','0:00:06.00','Ω'))
    $cropped=@(@('0:00:01.00','0:00:01.60','長'),@('0:00:01.60','0:00:01.60','終'),@('0:00:01.60','0:00:01.60',''))
    $foldStart=@(@('0:00:08.00','0:00:08.40','Fold start'),@('0:00:08.40','0:00:09.70','Ω'))
    $hidden=@(@('0:00:09.10','0:00:09.10','A'),@('0:00:09.10','0:00:09.30',''),@('0:00:09.30','0:00:10.90','B'))
    $expandedStart=@(@('0:00:19.50','0:00:19.90','expanded Ω'),@('0:00:19.90','0:00:20.80','終'))
    $expandedInterior=@(@('0:00:20.90','0:00:21.15','中'),@('0:00:21.15','0:00:22.10','😀'))
    $overrides=@(@('0:00:18.00','0:00:18.30','{\b1}α{note}{\p1}m 0 0 l 10 10{\p0}'),@('0:00:18.30','0:00:19.40','{\i1}終'))
    $cases=@(
        @{name='KUpperKKfKoNormalizeTailAndPreserveForeignMetadata';rows=@(0);range=$false;replace=@{0=$typed};slots=@(0..2);groups=@((Folding-Group '101' 5 7 $true),(Folding-Group '202' 13 15 $false));foreign=@(0,1,2,5)},
        @{name='ExplicitKtPreservesGapBackwardOverlapAndNormalizedLastEnd';rows=@(1);range=$false;replace=@{1=$explicit};slots=@(1..3);groups=@((Folding-Group '101' 5 7 $true),(Folding-Group '202' 13 15 $false));foreign=@(0,5)},
        @{name='CommentCropRetainsZeroDurationTextAndEmptyFinalSyllable';rows=@(2);range=$false;replace=@{2=$cropped};slots=@(2..4);groups=@((Folding-Group '101' 5 7 $true),(Folding-Group '202' 13 15 $false));foreign=@(0,5)},
        @{name='HiddenFullFoldMixedSelectionStripsBoundariesAndSkipsNoops';rows=@(2,6);range=$true;replace=@{2=$cropped;3=$foldStart;4=$hidden};slots=@(2..9);groups=@((Folding-Group '202' 16 18 $false));foreign=@(0,5,6)},
        @{name='PartialExpandedFoldBoundaryReplacementRepairsRemainingMarker';rows=@(11);range=$false;replace=@{11=$expandedStart};slots=@(11,12);groups=@((Folding-Group '101' 3 5 $true));foreign=@(0,3)},
        @{name='MixedNoncontiguousSelectionPreservesExpandedInteriorAndSelectsOnlyGenerated';rows=@(1,12);range=$false;replace=@{1=$explicit;12=$expandedInterior};slots=@(1,2,3,14,15);groups=@((Folding-Group '101' 5 7 $true),(Folding-Group '202' 13 16 $false));foreign=@(0,5)},
        @{name='NonkaraokeOverridesCommentsDrawingsAndUtf8OffsetsSurvive';rows=@(10);range=$false;replace=@{10=$overrides};slots=@(10,11);groups=@((Folding-Group '101' 3 5 $true),(Folding-Group '202' 12 14 $false));foreign=@(0,3)}
    )
    $oracleCases=@(foreach($case in $cases) {
        $export=$case.Clone()
        $export.replace=@(foreach($row in ($case.replace.Keys|Sort-Object)) {[ordered]@{source_row=[int]$row;fragments=@($case.replace[$row])}})
        $export
    })
    [ordered]@{events=@($events);cases=$oracleCases;plain_text_auto_split=$false;normalization=$true;scenario_deadline_seconds=600;initial_native_attempts=1}|ConvertTo-Json -Depth 16|Set-Content (Join-Path $outputPath 'karaoke-split-literal-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'karaoke-split-first';$session.Resize(1920,1000);Entry-Picker $path
    $initial=Folding-Wait 'karaoke-split-initial' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64};$script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id};$ids=@($initial.state.ass.row_ids)
    $null=CursorSplit-Check 'karaoke-split-initial' $initial (CursorSplit-Expected $events $groups @(0,3) $ids 0 @(0) 0 $false)
    if($initial.state.document.can_undo -or $initial.state.document.can_redo -or @($ids|Sort-Object -Unique).Count -ne 64 -or $initial.state.grid.visible_rows -ge $initial.state.grid.total_rows) {throw 'Karaoke split requires a clean unique-identity long folded source before native editing.'}
    KaraokeSplit-Command $initial $true;Entry-Evidence 'EntryKaraokeSplitInitialCompleteMultilingualFoldedAssAndCommand' $initial.tree -Image
    $current=KaraokeSplit-Caret $initial ($events[0].Split(',',10)[9]);$baseline=CursorSplit-Expected $events $groups @(0,3) $ids 0 @(0) 0 $false 1 3
    Entry-TypeTarget (Grid-Field $current 'actor') '未提交 karaoke Ω😀';$draft=Grid-Wait 'karaoke-split-metadata-draft' {param($s) $s.grid.fields.actor.text -ceq '未提交 karaoke Ω😀'};KaraokeSplit-Guard 'karaoke-split-metadata-draft' $draft $current $baseline $false
    Entry-TypeTarget (Grid-Field $draft 'actor') 'First人物';$current=Folding-Wait 'karaoke-split-metadata-restored';$null=CursorSplit-Check 'karaoke-split-metadata-restored' $current $baseline;KaraokeSplit-Command $current $true
    Entry-Evidence 'EntryKaraokeSplitPendingMetadataDisablesRouteWithoutImplicitCommit' $current.tree
    Entry-TypeTarget (Grid-Field $current 'end') '0:00:00.50';$invalid=Grid-Wait 'karaoke-split-invalid-timing' {param($s) $s.document.draft};KaraokeSplit-Guard 'karaoke-split-invalid-timing' $invalid $current $baseline $true
    Entry-TypeTarget (Grid-Field $invalid 'end') '0:00:03.50';$draft=Grid-Wait 'karaoke-split-valid-timing' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:03.50'};KaraokeSplit-Guard 'karaoke-split-valid-timing' $draft $current $baseline $true
    Entry-TypeTarget (Grid-Field $draft 'end') '0:00:03.00';$current=Folding-Wait 'karaoke-split-timing-restored';$null=CursorSplit-Check 'karaoke-split-timing-restored' $current $baseline;KaraokeSplit-Command $current $true
    Entry-Evidence 'EntryKaraokeSplitValidAndInvalidTimingDraftsDisableRoute' $current.tree
    $noop=Sorting-Select $current @(6,9) -Range;$noop=KaraokeSplit-Caret $noop ($events[9].Split(',',10)[9]);KaraokeSplit-Menu;$afterNoop=Folding-Wait 'karaoke-split-noops';Structural-NoMutation $afterNoop $noop
    $null=CursorSplit-Check 'karaoke-split-noops' $afterNoop (CursorSplit-Expected $events $groups @(0,3) $ids 9 @(6..9) 6 $false 1 3)
    Entry-Evidence 'EntryKaraokeSplitNoTagsSinglePlainMultiwordAndZeroEmptyCreateNoHistory' $afterNoop.tree
    $current=$afterNoop
    foreach($case in $cases) {
        $current=Sorting-Select $current $case.rows -Range:([bool]$case.range);$current=KaraokeSplit-Caret $current ($events[$case.rows[-1]].Split(',',10)[9])
        $selected=if($case.range){@($case.rows[0]..$case.rows[-1])}else{@($case.rows|Sort-Object)}
        $active=$case.rows[-1];$anchor=if($case.range){$case.rows[0]}else{$active};$before=CursorSplit-Expected $events $groups @(0,3) $ids $active $selected $anchor $false 1 3
        $null=CursorSplit-Check ('karaoke-split-'+$case.name+'-before') $current $before
        $expectedEvents=KaraokeSplit-Events $events $case.replace;$removed=@($case.replace.Keys|Sort-Object)
        KaraokeSplit-Menu;$split=Folding-Wait ('karaoke-split-'+$case.name) {param($s) $s.document.committed_revision -eq $current.state.document.committed_revision+1 -and $s.grid.total_source_rows -eq $expectedEvents.Count}
        $splitIds=KaraokeSplit-Ids $split $ids $removed $case.slots;$first=$case.slots[0]
        $expected=CursorSplit-Expected $expectedEvents $case.groups $case.foreign $splitIds $first $case.slots $first $true
        $null=CursorSplit-Check ('karaoke-split-'+$case.name) $split $expected
        $null=CursorSplit-History ('karaoke-split-'+$case.name+'-undo') 'Ctrl+Z' $before
        $split=CursorSplit-History ('karaoke-split-'+$case.name+'-redo') 'Ctrl+Y' $expected
        Entry-Evidence ('EntryKaraokeSplit'+$case.name) $split.tree -Image
        $current=CursorSplit-History ('karaoke-split-'+$case.name+'-restored') 'Ctrl+Z' $before
    }
    $current=Sorting-Select $current @(0);$current=KaraokeSplit-Caret $current ($events[0].Split(',',10)[9]);$baseline=CursorSplit-Expected $events $groups @(0,3) $ids 0 @(0) 0 $false 1 3
    Entry-TypeTarget (Grid-Field $current 'end') '0:00:03.50';$draft=Grid-Wait 'karaoke-split-explicit-timing-draft' {param($s) $s.document.draft};KaraokeSplit-Guard 'karaoke-split-explicit-timing-draft' $draft $current $baseline $true
    Entry-Key 'Enter';$timedEvents=@($events);Grid-EditEvent $timedEvents 0 2 '0:00:03.50';$timedExpected=CursorSplit-Expected $timedEvents $groups @(0,3) $ids 0 @(0) 0 $true 1 3
    $timed=Folding-Wait 'karaoke-split-explicit-timing-commit' {param($s) !$s.document.draft -and $s.document.committed_revision -eq $draft.state.document.committed_revision+1};$null=CursorSplit-Check 'karaoke-split-explicit-timing-commit' $timed $timedExpected
    $timedFragments=@(@('0:00:01.00','0:00:01.50','{\b1}café'),@('0:00:01.50','0:00:02.25','{\i1} 東京'),@('0:00:02.25','0:00:03.50','😀'))
    $firstEvents=KaraokeSplit-Events $timedEvents @{0=$timedFragments};$firstGroups=@((Folding-Group '101' 5 7 $true),(Folding-Group '202' 13 15 $false))
    KaraokeSplit-Menu;$first=Folding-Wait 'karaoke-split-combined-first' {param($s) $s.grid.total_source_rows -eq 66 -and $s.document.committed_revision -eq $timed.state.document.committed_revision+1};$firstIds=KaraokeSplit-Ids $first $ids @(0) @(0..2)
    $firstExpected=CursorSplit-Expected $firstEvents $firstGroups @(0,1,2,5) $firstIds 0 @(0..2) 0 $true;$null=CursorSplit-Check 'karaoke-split-combined-first' $first $firstExpected
    $null=CursorSplit-History 'karaoke-split-combined-first-undo' 'Ctrl+Z' $timedExpected
    $null=CursorSplit-History 'karaoke-split-explicit-timing-undo' 'Ctrl+Z' $baseline
    $null=CursorSplit-History 'karaoke-split-explicit-timing-redo' 'Ctrl+Y' $timedExpected
    $first=CursorSplit-History 'karaoke-split-combined-first-redo' 'Ctrl+Y' $firstExpected
    Entry-Evidence 'EntryKaraokeSplitExplicitTimingAndReplacementHaveSeparateUndoRedo' $first.tree -Image
    $current=Sorting-Select $first @(3);$current=KaraokeSplit-Caret $current ($firstEvents[3].Split(',',10)[9]);$secondBefore=CursorSplit-Expected $firstEvents $firstGroups @(0,1,2,5) $firstIds 3 @(3) 3 $true 1 3
    $secondEvents=KaraokeSplit-Events $firstEvents @{3=$explicit};$secondGroups=@((Folding-Group '101' 7 9 $true),(Folding-Group '202' 15 17 $false))
    KaraokeSplit-Menu;$second=Folding-Wait 'karaoke-split-combined-second' {param($s) $s.grid.total_source_rows -eq 68 -and $s.document.committed_revision -eq $current.state.document.committed_revision+1};$secondIds=KaraokeSplit-Ids $second $firstIds @(3) @(3..5)
    $secondExpected=CursorSplit-Expected $secondEvents $secondGroups @(0,1,2,7) $secondIds 3 @(3..5) 3 $true;$null=CursorSplit-Check 'karaoke-split-combined-second' $second $secondExpected
    $null=CursorSplit-History 'karaoke-split-combined-second-undo' 'Ctrl+Z' $secondBefore
    $second=CursorSplit-History 'karaoke-split-combined-second-redo' 'Ctrl+Y' $secondExpected
    Entry-Evidence 'EntryKaraokeSplitSameSessionSecondReplacementRetainsPriorGeneratedIdentities' $second.tree -Image
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $inputHash) {throw 'Karaoke split wrote complete ASS before normal Save.'}
    Entry-Key 'Ctrl+S';$saved=Folding-Wait 'karaoke-split-save' {param($s) !$s.document.modified};$secondExpected.dirty=$false;$null=CursorSplit-Check 'karaoke-split-save' $saved $secondExpected
    $savedHash=Folding-Disk $path $secondEvents $secondGroups @(0,1,2,7) 'karaoke-split-save'
    $null=CursorSplit-History 'karaoke-split-saved-undo' 'Ctrl+Z' $secondBefore
    $saved=CursorSplit-History 'karaoke-split-saved-redo' 'Ctrl+Y' $secondExpected
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $savedHash) {throw 'Karaoke split saved Undo/Redo changed the complete saved disk checkpoint.'}
    Entry-Evidence 'EntryKaraokeSplitNormalSaveAndHistoryPreserveCombinedCompleteAssCheckpoint' $saved.tree -Image
    Entry-Stop;$script:gridIdentity=$null
    $profilePath=Join-Path $outputPath 'profile/user/config.json';$persisted=[IO.File]::ReadAllText($profilePath)|ConvertFrom-Json;$persisted.App.Language='zh_CN';$persisted|ConvertTo-Json -Depth 24|Set-Content $profilePath -Encoding utf8NoBOM
    $script:karaokeSplitCaptions=@{subtitle='字幕';karaoke='分割行（按照卡拉OK）'};$script:foldingColumnTitles=@('直线','层级','开始时间','结束时间','字/秒','样式','说话人','文本')
    $null=Entry-Start 'karaoke-split-second' '自动化' 'AegisubGac | 无文档';$session.Resize(1920,1000);Entry-Picker $path
    $reopen=Folding-Wait 'karaoke-split-chinese-reopen' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 68};$script:gridIdentity=@{instance=$reopen.state.grid.instance;hwnd=$reopen.state.hwnd;window=$reopen.state.window_id};$reopenIds=@($reopen.state.ass.row_ids)
    $reopenExpected=CursorSplit-Expected $secondEvents $secondGroups @(0,1,2,7) $reopenIds 0 @(0) 0 $false;$null=CursorSplit-Check 'karaoke-split-chinese-reopen' $reopen $reopenExpected
    if($reopen.state.document.can_undo -or $reopen.state.document.can_redo -or @($reopenIds|Sort-Object -Unique).Count -ne 68 -or (Folding-Disk $path $secondEvents $secondGroups @(0,1,2,7) 'karaoke-split-chinese-reopen') -cne $savedHash) {throw 'Chinese same-profile restart lost complete saved source, unique IDs or clean history.'}
    KaraokeSplit-Command $reopen $true;Entry-Evidence 'EntryKaraokeSplitChineseRestartReopensCompleteSourceWithCleanHistory' $reopen.tree -Image
    $current=Sorting-Select $reopen @(6);$current=KaraokeSplit-Caret $current ($secondEvents[6].Split(',',10)[9]);$continuedBefore=CursorSplit-Expected $secondEvents $secondGroups @(0,1,2,7) $reopenIds 6 @(6) 6 $false 1 3
    $continuedEvents=KaraokeSplit-Events $secondEvents @{6=$cropped};$continuedGroups=@((Folding-Group '101' 9 11 $true),(Folding-Group '202' 17 19 $false))
    KaraokeSplit-Menu;$continued=Folding-Wait 'karaoke-split-chinese-continued' {param($s) $s.grid.total_source_rows -eq 70 -and $s.document.committed_revision -eq $current.state.document.committed_revision+1};$continuedIds=KaraokeSplit-Ids $continued $reopenIds @(6) @(6..8)
    $continuedExpected=CursorSplit-Expected $continuedEvents $continuedGroups @(0,1,2,9) $continuedIds 6 @(6..8) 6 $true;$null=CursorSplit-Check 'karaoke-split-chinese-continued' $continued $continuedExpected
    $null=CursorSplit-History 'karaoke-split-chinese-continued-undo' 'Ctrl+Z' $continuedBefore
    $continued=CursorSplit-History 'karaoke-split-chinese-continued-redo' 'Ctrl+Y' $continuedExpected
    Entry-Evidence 'EntryKaraokeSplitChineseMenuContinuesCommentCropAndUndoRedo' $continued.tree -Image
    KaraokeSplit-Menu;$noRepeat=Folding-Wait 'karaoke-split-chinese-already-split-noop';Structural-NoMutation $noRepeat $continued;$null=CursorSplit-Check 'karaoke-split-chinese-already-split-noop' $noRepeat $continuedExpected
    Entry-Evidence 'EntryKaraokeSplitAlreadyGeneratedFragmentsCreateNoAdditionalHistory' $noRepeat.tree
    Entry-Key 'Ctrl+S';$final=Folding-Wait 'karaoke-split-final-save' {param($s) !$s.document.modified};$continuedExpected.dirty=$false;$null=CursorSplit-Check 'karaoke-split-final-save' $final $continuedExpected
    $null=Folding-Disk $path $continuedEvents $continuedGroups @(0,1,2,9) 'karaoke-split-final-save'
    Entry-Evidence 'EntryKaraokeSplitCombinedContinuationNormalSaveAndBothNormalExits' $final.tree -Image
    Entry-Stop
}
