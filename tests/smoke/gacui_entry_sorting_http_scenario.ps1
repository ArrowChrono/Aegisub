$script:sortingMenuSequence=0
function Sorting-Commands($Sample,[bool]$Enabled) {
    foreach($key in 'text','text_stripped','text_length','text_stripped_length') {
        foreach($suffix in @('','/selected')) {
            $command='grid/sort/'+$key+$suffix;$state=$Sample.state.grid.fold_commands.$command
            foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
            if(!$state.exists -or $state.enabled -ne $Enabled) {throw ('Native sort route disagrees with the committed/draft guard: '+$command)}
        }
    }
}
function Sorting-Menu([string]$Key,[bool]$Selected) {
    $script:sortingMenuSequence++;$id='sorting-menu-'+$sortingMenuSequence
    $command='grid/sort/'+$Key+$(if($Selected){'/selected'}else{''})
    $before=Grid-Observe ($id+'-before');$state=$before.state.grid.fold_commands.$command
    foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
    if(!$state.exists -or !$state.enabled) {throw ('Sort command is unavailable before real default XML menu input: '+$command)}
    Entry-ClickTarget (Folding-MenuTarget $script:sortingCaptions.subtitle ($id+'-bar') -MenuBar)
    $transit=Folding-MenuTarget $script:sortingCaptions.transit ($id+'-transit')
    Entry-ClickTarget $transit -Hover
    $afterTransit=Grid-Observe ($id+'-after-transit');Structural-NoMutation $afterTransit $before
    $parent=Folding-MenuTarget $script:sortingCaptions.$(if($Selected){'selected'}else{'all'}) ($id+'-parent')
    $transitProof=[IO.File]::ReadAllText((Join-Path $outputPath ($id+'-transit-target.json')))|ConvertFrom-Json
    $parentProof=[IO.File]::ReadAllText((Join-Path $outputPath ($id+'-parent-target.json')))|ConvertFrom-Json
    if($parent.window.windowId -cne $transit.window.windowId -or $parentProof.hwnd -ne $transitProof.hwnd -or
        $parentProof.process_id -ne $transitProof.process_id -or $parentProof.dpi -ne $transitProof.dpi -or
        !(Folding-SameBounds $parentProof.popup_bounds $transitProof.popup_bounds)) {throw 'Sort parent hover lost its exact same-popup identity, DPI or complete allocation.'}
    foreach($edge in 'Left','Top','Right','Bottom') {
        if($parentProof.native_client.$edge -ne $transitProof.native_client.$edge) {throw 'Sort parent transit changed its matched native client extent.'}
    }
    Entry-ClickTarget $parent -Hover
    $leaves=@($script:sortingCaptions.text,$script:sortingCaptions.text_stripped,$script:sortingCaptions.text_length,$script:sortingCaptions.text_stripped_length)
    $tree=Entry-Wait {param($t) @(foreach($popup in $t.Popups) {Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -cin $leaves}}).Count -eq 4}
    $items=@(foreach($popup in $tree.Popups) {Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -cin $leaves}})|Sort-Object {$_.node.bounds.y1}
    if((@($items|ForEach-Object {Entry-NodeText $_.node}) -join ',') -cne ($leaves -join ',')) {throw 'Actual XML sorting submenu lost the ordered four new text/length keys.'}
    $tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($id+'-popup.json')) -Encoding utf8NoBOM
    Entry-ClickTarget (Folding-MenuTarget $script:sortingCaptions.$Key ($id+'-item'))
    if($command -cnotin $result.commands) {$result.commands+=$command}
}
function Sorting-Visible($Sample,[int]$Source) {
    $before=$Sample
    if($Sample.state.grid.folding.source_to_display[$Source] -lt 0) {throw 'Native sorting selection cannot directly click a hidden source row.'}
    for($attempt=0;$attempt -lt 12;$attempt++) {
        $v=$Sample.state.grid.viewport;$rows=@($Sample.state.grid.rows|Where-Object index -EQ $Source)
        if($rows.Count -eq 1 -and $rows[0].bounds.y1 -ge $v.y1 -and $rows[0].bounds.y2 -le $v.y2) {Structural-NoMutation $Sample $before;return $Sample}
        $point=Entry-Point (Grid-Target $Sample $v)
        $direction=if($Sample.state.grid.folding.source_to_display[$Source] -lt $Sample.state.grid.first_visible_row){'Up'}else{'Down'}
        $null=Entry-Request 'IO' $Sample.state.window_id ('!MouseMove:'+($point -join ','))
        $null=Entry-Request 'IO' $Sample.state.window_id ('!MouseWheel'+$direction+':1')
        $Sample=Folding-Wait ('sorting-scroll-'+$Source+'-'+$attempt)
    }
    throw 'Native source-row selection did not become fully visible within twelve finite wheel steps.'
}
function Sorting-Select($Sample,[int[]]$Rows,[switch]$Range) {
    $Sample=Sorting-Visible $Sample $Rows[0];Grid-Focus $Sample $Rows[0]
    for($i=1;$i -lt $Rows.Count;$i++) {
        $Sample=Sorting-Visible (Folding-Wait 'sorting-selection-target') $Rows[$i]
        $modifier=if($Range){'Shift'}else{'Ctrl'}
        $null=Entry-Request 'IO' $Sample.state.window_id ('!KeyDown:'+$modifier)
        try {Grid-Focus $Sample $Rows[$i]} finally {$null=Entry-Request 'IO' $Sample.state.window_id ('!KeyUp:'+$modifier)}
    }
    return Folding-Wait 'sorting-selected'
}
function Sorting-Blocks($Sample) {
    $Sample=Sorting-Select $Sample @(1,7) -Range
    foreach($source in 9,10,11,12,22) {
        $Sample=Sorting-Visible $Sample $source
        $null=Entry-Request 'IO' $Sample.state.window_id '!KeyDown:Ctrl'
        try {Grid-Focus $Sample $source} finally {$null=Entry-Request 'IO' $Sample.state.window_id '!KeyUp:Ctrl'}
        $Sample=Folding-Wait 'sorting-block-selection'
    }
    Entry-ClickTarget (Grid-Field $Sample 'body');Entry-Key 'Ctrl+Home';Entry-Key 'Right';Entry-Key 'Shift+Right';Entry-Key 'Shift+Right'
    return Folding-Wait 'sorting-block-bookmark' {param($s) $s.document.bookmark.selection_start -eq 1 -and $s.document.bookmark.selection_end -eq 3}
}
function Sorting-Expected($Events,[int[]]$Ids,[int[]]$Permutation,[int[]]$Selected,[int]$Active,[switch]$Sorted,[int]$Anchor=-1) {
    $groups=@(if(!$Sorted){Folding-Group '101' 3 5 $true};Folding-Group '202' 30 33 $true)
    $activeRow=[Array]::IndexOf($Permutation,$Active)
    if($Anchor -lt 0) {$Anchor=$Active}
    return [pscustomobject]@{events=@($Permutation|ForEach-Object {$Events[$_]});ids=@($Permutation|ForEach-Object {$Ids[$_]});groups=$groups;foreign=@(@(0,3)|ForEach-Object {[Array]::IndexOf($Permutation,$_)}|Sort-Object);selected=@($Selected|ForEach-Object {[Array]::IndexOf($Permutation,$_)}|Sort-Object);active=$activeRow;anchor=[Array]::IndexOf($Permutation,$Anchor);permutation=$Permutation}
}
function Sorting-Check([string]$Id,$Sample,$Expected,[bool]$Dirty,[switch]$Bookmark) {
    $null=RecombineTiming-Check $Id $Sample $Expected.events $Expected.groups $Expected.foreign $Expected.active $Expected.selected $Expected.anchor $Expected.ids $Dirty
    if($Bookmark) {Visual-Bookmark $Sample $Expected.events[$Expected.active].Split(',',10)[9] 1 3}
    [ordered]@{id=$Id;source_permutation=@($Expected.permutation);active_id=$Expected.ids[$Expected.active];selected_ids=@($Expected.selected|ForEach-Object {$Expected.ids[$_]});row_ids=@($Expected.ids);modified=$Dirty}|ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath ($Id+'-identity-oracle.json')) -Encoding utf8NoBOM
    return $Sample
}
function Sorting-History([string]$Id,[string]$Key,$Expected,[bool]$Dirty,[switch]$Bookmark) {
    $sample=RecombineTiming-History $Id $Key $Expected.events $Expected.groups $Expected.foreign $Expected.active $Expected.selected $Expected.ids $Dirty
    return Sorting-Check $Id $sample $Expected $Dirty -Bookmark:$Bookmark
}
function Sorting-DraftGuard([string]$Id,$Sample,$Before,$Expected) {
    $null=Folding-Check $Sample $Expected.events $Expected.groups $Expected.foreign $Expected.active $Expected.selected $Expected.active $true $Expected.ids
    Sorting-Commands $Sample $false
    if(!$Sample.state.document.draft -or $Sample.state.document.committed_revision -ne $Before.state.document.committed_revision -or
        $Sample.state.document.modified -ne $Before.state.document.modified -or $Sample.state.document.can_undo -ne $Before.state.document.can_undo -or
        $Sample.state.document.can_redo -ne $Before.state.document.can_redo) {throw ('Sort draft guard changed committed source or history: '+$Id)}
    [ordered]@{id=$Id;draft=$true;committed_revision=$Sample.state.document.committed_revision;end_text=$Sample.state.grid.fields.end.text;all_eight_routes_disabled=$true}|ConvertTo-Json|Set-Content (Join-Path $outputPath ($Id+'-draft-oracle.json')) -Encoding utf8NoBOM
}
function Entry-Scenario {
    $result.commands=@()
    $script:sortingCaptions=@{subtitle='Subtitle';transit='Select All';all='Sort all lines';selected='Sort selected lines';text='Text';text_stripped='Stripped Text';text_length='Text by Length';text_stripped_length='Stripped Text by Length'}
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Audio=@{Auto=@{Commit=$false}};Subtitle=@{Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $raw=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-sorting.ass.in'));$lines=$raw -split '\r?\n'
    $original=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'}|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
    if($original.Count -ne 64) {throw 'Sorting fixture must retain its explicit sixty-four-row source inventory.'}
    $script:foldingStyles=@($lines|Where-Object {$_ -cmatch '^Style:'})
    $script:foldingInfo=@(($raw -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -match '^[^\[;\s][^:]*:'})
    $script:foldingAttachments=@("filename: sorting-payload.bin`r`n!!!!`r`n")
    $permutations=[ordered]@{
        text=@(3,6,7,21,19,12,8,2,11,18,0,20,1,10,22,16,4,13,17,5,15,23,14,9)+@(24..63)
        text_stripped=@(13,20,3,1,4,6,7,21,19,12,8,2,10,11,22,18,0,17,5,15,23,14,16,9)+@(24..63)
        text_length=@(0,3,8,9,14,19,23,2,6,7,11,21,20,12,15,16,10,13,17,22,1,18,5,4)+@(24..63)
        text_stripped_length=@(13,20,0,3,4,8,9,6,14,16,18,19,21,23,7,2,10,11,22,1,12,15,17,5)+@(24..63)
    }
    $selectedPermutations=[ordered]@{
        text=@(0,3,6,7,2,1,4,5,8,12,11,10,9,13,14,15,16,17,18,19,20,21,22,23)+@(24..63)
        text_stripped=@(0,3,1,4,6,7,2,5,8,12,10,11,9,13,14,15,16,17,18,19,20,21,22,23)+@(24..63)
        text_length=@(0,3,2,6,7,1,5,4,8,9,11,12,10,13,14,15,16,17,18,19,20,21,22,23)+@(24..63)
        text_stripped_length=@(0,3,4,6,7,2,1,5,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23)+@(24..63)
    }
    [ordered]@{events=$original;all_permutations=$permutations;selected_permutations=$selectedPermutations;selected_source_rows=@(1..7)+@(9..12)+@(22);raw_grapheme_lengths=@(1,10,4,1,24,20,4,4,1,1,9,4,6,9,2,7,7,9,17,2,5,4,9,2)+@(24..63|ForEach-Object {29});rendered_character_counts=@(1,5,4,1,1,20,2,3,1,1,4,4,6,0,2,7,2,9,2,2,0,2,4,2)+@(24..63|ForEach-Object {29});stable_raw_text_ties=@(@(2,11),@(10,22));stable_stripped_text_ties=@(@(2,10,11,22));drawing_and_ass_escape_contract=$true;scattered_fold_removed=101;stable_tail_fold_retained=202}|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'sorting-literal-oracle.json') -Encoding utf8NoBOM
    $path=Join-Path $outputPath 'sorted 日本語 Ω.ass';[IO.File]::WriteAllText($path,$raw)
    $groups=@((Folding-Group '101' 3 5 $true),(Folding-Group '202' 30 33 $true));$inputHash=Folding-Disk $path $original $groups @(0,3) 'sorting-input'
    $null=Entry-Start 'sorting-first';$session.Resize(1920,1000);Entry-Picker $path
    $initial=Folding-Wait 'sorting-initial' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64}
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id};$ids=@($initial.state.ass.row_ids)
    $null=RecombineTiming-Check 'sorting-initial' $initial $original $groups @(0,3) 0 @(0) 0 $ids $false
    if($initial.state.document.can_undo -or $initial.state.document.can_redo -or @($ids|Sort-Object -Unique).Count -ne 64 -or $initial.state.grid.visible_rows -ge $initial.state.grid.total_rows) {throw 'Sorting workflow must begin with clean history, unique identities and folded source beyond the native viewport.'}
    Entry-Evidence 'EntrySortingInitialMultilingualFoldedCompleteAss' $initial.tree -Image
    $selected=@(1..7)+@(9..12)+@(22);$baseline=Sorting-Expected $original $ids @(0..63) $selected 22
    $current=Sorting-Blocks $initial;$null=Sorting-Check 'sorting-original-blocks' $current $baseline $false -Bookmark
    Sorting-Commands $current $true
    Entry-TypeTarget (Grid-Field $current 'end') '0:00:21.00';$invalid=Grid-Wait 'sorting-invalid-draft' {param($s) $s.document.draft}
    Sorting-DraftGuard 'sorting-invalid' $invalid $current $baseline
    Entry-TypeTarget (Grid-Field $invalid 'end') '0:00:24.00';$valid=Grid-Wait 'sorting-valid-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:24.00'}
    Sorting-DraftGuard 'sorting-valid' $valid $current $baseline
    Entry-TypeTarget (Grid-Field $valid 'end') '0:00:23.00';$current=Folding-Wait 'sorting-draft-restored' {param($s) !$s.document.draft}
    $null=Sorting-Check 'sorting-draft-restored' $current $baseline $false
    Entry-Evidence 'EntrySortingValidAndInvalidDraftsDisableAllEightRoutesWithoutMutation' $current.tree
    $names=@{text='Text';text_stripped='StrippedText';text_length='RawLength';text_stripped_length='RenderedLength'}
    foreach($selectedOnly in @($false,$true)) {
        foreach($key in $permutations.Keys) {
            if($selectedOnly -and $key -ceq 'text_stripped_length') {continue}
            $scope=if($selectedOnly){'SelectedBlocks'}else{'AllLines'};$id='sorting-'+$key+'-'+$scope
            $current=Sorting-Blocks $current;$null=Sorting-Check ($id+'-before') $current $baseline $false -Bookmark
            $permutation=if($selectedOnly){$selectedPermutations[$key]}else{$permutations[$key]};$expected=Sorting-Expected $original $ids $permutation $selected 22 -Sorted
            Sorting-Menu $key $selectedOnly
            $sorted=Folding-Wait $id {param($s) $s.document.committed_revision -eq $current.state.document.committed_revision+1}
            $null=Sorting-Check $id $sorted $expected $true -Bookmark
            Sorting-Menu $key $selectedOnly;$noop=Folding-Wait ($id+'-already-sorted');Structural-NoMutation $noop $sorted
            $null=Sorting-History ($id+'-undo') 'Ctrl+Z' $baseline $false -Bookmark
            $null=Sorting-History ($id+'-redo') 'Ctrl+Y' $expected $true -Bookmark
            $current=Sorting-History ($id+'-restored') 'Ctrl+Z' $baseline $false -Bookmark
            Entry-Evidence ('EntrySorting'+$names[$key]+$scope+'StableIdentitySelectionHistoryAndNoop') $current.tree -Image
        }
    }
    $current=Sorting-Blocks $current;Entry-TypeTarget (Grid-Field $current 'end') '0:00:24.00'
    $draft=Grid-Wait 'sorting-explicit-draft' {param($s) $s.document.draft};Sorting-DraftGuard 'sorting-explicit' $draft $current $baseline
    Entry-ClickTarget (Grid-Field $draft 'end');Entry-Key 'Enter'
    $timed=@($original)
    foreach($source in $selected) {Grid-EditEvent $timed $source 1 '0:00:22.00';Grid-EditEvent $timed $source 2 '0:00:24.00'}
    $committed=Sorting-Expected $timed $ids @(0..63) $selected 22
    $current=Folding-Wait 'sorting-explicit-commit' {param($s) !$s.document.draft -and $s.document.committed_revision -eq $draft.state.document.committed_revision+1}
    $null=Sorting-Check 'sorting-explicit-commit' $current $committed $true
    $current=Sorting-Blocks $current;$sortedExpected=Sorting-Expected $timed $ids $selectedPermutations.text_stripped_length $selected 22 -Sorted
    Sorting-Menu 'text_stripped_length' $true
    $sorted=Folding-Wait 'sorting-rendered-selected' {param($s) $s.document.committed_revision -eq $current.state.document.committed_revision+1}
    $null=Sorting-Check 'sorting-rendered-selected' $sorted $sortedExpected $true -Bookmark
    Sorting-Menu 'text_stripped_length' $true;$noop=Folding-Wait 'sorting-rendered-selected-noop';Structural-NoMutation $noop $sorted
    $null=Sorting-History 'sorting-explicit-sort-undo' 'Ctrl+Z' $committed $true -Bookmark
    $null=Sorting-History 'sorting-explicit-draft-undo' 'Ctrl+Z' $baseline $false
    $null=Sorting-History 'sorting-explicit-draft-redo' 'Ctrl+Y' $committed $true -Bookmark
    $sorted=Sorting-History 'sorting-explicit-sort-redo' 'Ctrl+Y' $sortedExpected $true -Bookmark
    Entry-Evidence 'EntrySortingRenderedLengthSelectedBlocksStableIdentitySelectionHistoryAndNoop' $sorted.tree -Image
    Entry-Evidence 'EntrySortingExplicitTimingCommitAndSortHaveSeparateUndoBoundaries' $sorted.tree
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $inputHash) {throw 'Sorting wrote its source before normal Save.'}
    Entry-Key 'Ctrl+S';$saved=Folding-Wait 'sorting-save' {param($s) !$s.document.modified};$null=Sorting-Check 'sorting-save' $saved $sortedExpected $false -Bookmark
    $savedHash=Folding-Disk $path $sortedExpected.events $sortedExpected.groups $sortedExpected.foreign 'sorting-save'
    $null=Sorting-History 'sorting-saved-undo' 'Ctrl+Z' $committed $true -Bookmark
    $saved=Sorting-History 'sorting-saved-redo' 'Ctrl+Y' $sortedExpected $false -Bookmark
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $savedHash) {throw 'Sort Undo/Redo changed the persisted complete checkpoint.'}
    Entry-Evidence 'EntrySortingNormalSaveAndUndoRedoRespectCompleteAssCheckpoint' $saved.tree -Image
    Entry-Stop;$script:gridIdentity=$null
    $profilePath=Join-Path $outputPath 'profile/user/config.json';$persisted=[IO.File]::ReadAllText($profilePath)|ConvertFrom-Json
    $persisted.App.Language='zh_CN';$persisted|ConvertTo-Json -Depth 24|Set-Content $profilePath -Encoding utf8NoBOM
    $script:sortingCaptions=@{subtitle='字幕';transit='全选';all='对所有行排序';selected='对选中行排序';text='文本';text_stripped='去除标签的文本';text_length='文本长度';text_stripped_length='去除标签的文本长度'}
    $script:recombineTimingCaptions=@{subtitle='字幕';timing='时间';continuous='使时间连续';'edit/line/recombine'='重组行';'time/continuous/start'='更改开始时间';'time/continuous/end'='更改结束时间';'time/lead/both'='添加开始提前及结束延后'}
    $script:foldingColumnTitles=@('直线','层级','开始时间','结束时间','字/秒','样式','说话人','文本')
    $null=Entry-Start 'sorting-second' '自动化' 'AegisubGac | 无文档';$session.Resize(1920,1000);Entry-Picker $path
    $reopen=Folding-Wait 'sorting-reopened' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64}
    $script:gridIdentity=@{instance=$reopen.state.grid.instance;hwnd=$reopen.state.hwnd;window=$reopen.state.window_id};$reopenIds=@($reopen.state.ass.row_ids)
    $null=RecombineTiming-Check 'sorting-reopened' $reopen $sortedExpected.events $sortedExpected.groups $sortedExpected.foreign 0 @(0) 0 $reopenIds $false
    if($reopen.state.document.can_undo -or $reopen.state.document.can_redo -or @($reopenIds|Sort-Object -Unique).Count -ne 64 -or (Folding-Disk $path $sortedExpected.events $sortedExpected.groups $sortedExpected.foreign 'sorting-reopened') -cne $savedHash) {throw 'Same-profile Chinese restart lost saved source, folding, metadata or clean history.'}
    Entry-Evidence 'EntrySortingChineseSameProfileRestartReopensCompleteSourceWithCleanHistory' $reopen.tree -Image
    $chineseBefore=Sorting-Select $reopen @(9,12) -Range;$chinesePermutation=@(0..8)+@(12,11,10,9)+@(13..63)
    $chineseExpected=Sorting-Expected $sortedExpected.events $reopenIds $chinesePermutation @(9..12) 12 -Sorted -Anchor 9
    $chineseExpected.groups=$sortedExpected.groups;$chineseExpected.foreign=$sortedExpected.foreign
    Sorting-Menu 'text' $true;$chinese=Folding-Wait 'sorting-chinese-text' {param($s) $s.document.committed_revision -eq $chineseBefore.state.document.committed_revision+1}
    $null=Sorting-Check 'sorting-chinese-text' $chinese $chineseExpected $true
    Entry-Evidence 'EntrySortingChineseDefaultXmlMenuContinuesSelectedBlockSort' $chinese.tree -Image
    $single=Sorting-Select $chinese @(11);Entry-TypeTarget (Grid-Field $single 'start') '0:00:20.00'
    $prepareDraft=Grid-Wait 'sorting-recombine-distinct-start-draft' {param($s) $s.document.draft}
    Entry-ClickTarget (Grid-Field $prepareDraft 'start');Entry-Key 'Enter'
    $preparedEvents=@($chineseExpected.events);Grid-EditEvent $preparedEvents 11 1 '0:00:20.00'
    $prepared=Folding-Wait 'sorting-recombine-distinct-start' {param($s) !$s.document.draft -and $s.document.committed_revision -eq $single.state.document.committed_revision+1}
    $null=RecombineTiming-Check 'sorting-recombine-distinct-start' $prepared $preparedEvents $sortedExpected.groups $sortedExpected.foreign 11 @(11) 11 $chineseExpected.ids $true
    $pair=Sorting-Select $prepared @(11,22);RecombineTiming-Menu 'edit/line/recombine'
    $recombinedEvents=@($preparedEvents[0..10])+@($preparedEvents[12..63]);Grid-EditEvent $recombinedEvents 21 1 '0:00:20.00'
    $recombinedIds=@($chineseExpected.ids[0..10])+@($chineseExpected.ids[12..63]);$recombinedGroups=@((Folding-Group '202' 29 32 $true))
    $recombined=Folding-Wait 'sorting-continued-recombine' {param($s) $s.grid.total_source_rows -eq 63}
    $null=RecombineTiming-Check 'sorting-continued-recombine' $recombined $recombinedEvents $recombinedGroups $sortedExpected.foreign 21 @(21) 21 $recombinedIds $true
    $null=RecombineTiming-History 'sorting-continued-recombine-undo' 'Ctrl+Z' $preparedEvents $sortedExpected.groups $sortedExpected.foreign 22 @(11,22) $chineseExpected.ids $true
    $recombined=RecombineTiming-History 'sorting-continued-recombine-redo' 'Ctrl+Y' $recombinedEvents $recombinedGroups $sortedExpected.foreign 21 @(21) $recombinedIds $true
    Entry-Evidence 'EntrySortingAfterRestartContinuesRecombineWithSurvivorIdentityAndHistory' $recombined.tree -Image
    RecombineTiming-Menu 'time/continuous/start';$finalEvents=@($recombinedEvents);Grid-EditEvent $finalEvents 21 1 '0:00:22.00'
    $final=Folding-Wait 'sorting-continued-timing' {param($s) $s.document.committed_revision -eq $recombined.state.document.committed_revision+1}
    $null=RecombineTiming-Check 'sorting-continued-timing' $final $finalEvents $recombinedGroups $sortedExpected.foreign 21 @(21) 21 $recombinedIds $true
    $null=RecombineTiming-History 'sorting-continued-timing-undo' 'Ctrl+Z' $recombinedEvents $recombinedGroups $sortedExpected.foreign 21 @(21) $recombinedIds $true
    $final=RecombineTiming-History 'sorting-continued-timing-redo' 'Ctrl+Y' $finalEvents $recombinedGroups $sortedExpected.foreign 21 @(21) $recombinedIds $true
    Entry-Evidence 'EntrySortingAfterRecombineContinuesNativeDirectTimingAndHistory' $final.tree -Image
    Entry-Key 'Ctrl+S';$final=Folding-Wait 'sorting-final-save' {param($s) !$s.document.modified}
    $null=RecombineTiming-Check 'sorting-final-save' $final $finalEvents $recombinedGroups $sortedExpected.foreign 21 @(21) 21 $recombinedIds $false
    $null=Folding-Disk $path $finalEvents $recombinedGroups $sortedExpected.foreign 'sorting-final-save'
    Entry-Evidence 'EntrySortingCombinedContinuationNormalSaveAndBothNormalExits' $final.tree -Image
    Entry-Stop
}
