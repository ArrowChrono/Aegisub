$script:structuralMenuSequence=0
function Structural-Menu([string]$Caption,[string]$Command,[switch]$Join) {
    $script:structuralMenuSequence++;$id='structural-menu-'+$structuralMenuSequence
    $before=Grid-Observe ($id+'-before')
    $state=$before.state.grid.fold_commands.$Command
    foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
    if(!$state.exists -or !$state.enabled) {throw ('Real structural command is unavailable before default menu input: '+$Command)}
    Entry-ClickTarget (Folding-MenuTarget 'Subtitle' ($id+'-bar') -MenuBar)
    if($Join) {
        $transit=Folding-MenuTarget 'Select All' ($id+'-transit')
        $transitProof=[IO.File]::ReadAllText((Join-Path $outputPath ($id+'-transit-target.json')))|ConvertFrom-Json
        Entry-ClickTarget $transit -Hover
        $afterTransit=Grid-Observe ($id+'-after-transit');Structural-NoMutation $afterTransit $before
        $parent=Folding-MenuTarget 'Join Lines' ($id+'-parent')
        $parentProof=[IO.File]::ReadAllText((Join-Path $outputPath ($id+'-parent-target.json')))|ConvertFrom-Json
        if($parent.window.windowId -cne $transit.window.windowId -or $parentProof.window_id -cne $transitProof.window_id -or
            $parentProof.hwnd -ne $transitProof.hwnd -or $parentProof.process_id -ne $transitProof.process_id -or
            $parentProof.dpi -ne $transitProof.dpi -or !(Folding-SameBounds $parentProof.popup_bounds $transitProof.popup_bounds)) {throw 'Named Join pointer transit changed its actual popup identity, DPI or complete Controls allocation.'}
        foreach($edge in 'Left','Top','Right','Bottom') {
            if($parentProof.native_client.$edge -ne $transitProof.native_client.$edge) {throw 'Named Join pointer transit changed its actual native client extent.'}
        }
        [ordered]@{id=$id;window_id=$parentProof.window_id;hwnd=$parentProof.hwnd;process_id=$parentProof.process_id;dpi=$parentProof.dpi;native_client=$parentProof.native_client;transit_caption='Select All';parent_caption='Join Lines';before_sequence=$before.state.sequence;after_transit_sequence=$afterTransit.state.sequence;document_unchanged=$true;source_unchanged=$true;selection_and_history_unchanged=$true;gesture='named same-popup leaf hover followed by Join parent hover';physical_os_hover_acceptance=$false}|ConvertTo-Json -Depth 5 -Compress|Add-Content (Join-Path $outputPath 'structural-menu-transits.jsonl') -Encoding utf8NoBOM
        Entry-ClickTarget $parent -Hover
        $captions=@('Concatenate','With \N','Keep First','As Karaoke')
        $tree=Entry-Wait {param($t) @(foreach($p in $t.Popups) {Entry-Nodes $p|Where-Object {(Entry-NodeText $_.node) -cin $captions}}).Count -eq 4}
        $items=@(foreach($p in $tree.Popups) {Entry-Nodes $p|Where-Object {(Entry-NodeText $_.node) -cin $captions}})|Sort-Object {$_.node.bounds.y1}
        if((@($items|ForEach-Object {Entry-NodeText $_.node}) -join ',') -cne ($captions -join ',')) {throw 'The default Join submenu lost its complete ordered mode inventory.'}
    }
    Entry-ClickTarget (Folding-MenuTarget $Caption ($id+'-item'))
    if($Command -cnotin $result.commands) {$result.commands+=$Command}
}
function Structural-Select($Sample,[int[]]$Rows,[switch]$Range) {
    if(!$Rows.Count) {throw 'Structural selection requires at least one independently specified source row.'}
    Grid-Focus $Sample $Rows[0]
    for($i=1;$i -lt $Rows.Count;$i++) {
        $target=Folding-Wait 'selection-target';$modifier=if($Range){'Shift'}else{'Ctrl'}
        $null=Entry-Request 'IO' $target.state.window_id ('!KeyDown:'+$modifier)
        try {Grid-Focus $target $Rows[$i]} finally {$null=Entry-Request 'IO' $target.state.window_id ('!KeyUp:'+$modifier)}
    }
    return Folding-Wait 'selected'
}
function Structural-Check($Sample,$Events,$Groups,[int[]]$Foreign,[int]$Active,[int[]]$Selected,[int]$Anchor,[int[]]$Ids,[bool]$Dirty) {
    $null=Folding-Check $Sample $Events $Groups $Foreign $Active $Selected $Anchor $true $Ids
    if($Sample.state.document.modified -ne $Dirty -or $Sample.state.document.draft) {throw 'Structural operation lost the committed draft or expected dirty checkpoint.'}
    $culture=[Globalization.CultureInfo]::InvariantCulture;$activeParts=$Events[$Active].Split(',',10)
    if(!$Sample.state.grid.fields.end.enabled -or [TimeSpan]::Parse($Sample.state.grid.fields.end.text,$culture) -ne [TimeSpan]::Parse($activeParts[2],$culture)) {throw 'The actual native End editor is stale relative to the independent active ASS timing oracle.'}
    foreach($row in $Sample.state.grid.rows) {
        $labels=@($row.labels|Where-Object {!($_.text -cin @('>','v') -and $_.bounds.x1 -ge $row.bounds.x1 -and $_.bounds.x2 -le $Sample.state.grid.columns[0].bounds.x2)}|Sort-Object {$_.bounds.x1})
        $parts=$Events[$row.index].Split(',',10)
        if([TimeSpan]::Parse($labels[2].text,$culture) -ne [TimeSpan]::Parse($parts[1],$culture) -or
            [TimeSpan]::Parse($labels[3].text,$culture) -ne [TimeSpan]::Parse($parts[2],$culture)) {throw 'Actual native grid Start/End labels are stale relative to the complete independent ASS oracle.'}
    }
    return $Sample
}
function Structural-History([string]$Id,[string]$Key,$Events,$Groups,[int[]]$Foreign,[int]$Active,[int[]]$Selected,[int[]]$Ids,[bool]$Dirty) {
    $sample=Folding-History $Id $Key $Events $Groups $Foreign $Active $Selected $Active $true $Ids
    return Structural-Check $sample $Events $Groups $Foreign $Active $Selected $Active $Ids $Dirty
}
function Structural-Commands($Sample,[bool]$Join,[bool]$Swap,[bool]$Split,[bool]$All) {
    $expected=@{'edit/line/join/concatenate'=$Join;'edit/line/join/with_line_breaks'=$Join;'edit/line/join/keep_first'=$Join;'edit/line/join/as_karaoke'=$Join;'grid/swap'=$Swap;'edit/line/split/by_whitespace'=$Split;'subtitle/select/all'=$All}
    foreach($name in $expected.Keys) {
        $actual=$Sample.state.grid.fold_commands.$name
        foreach($field in 'exists','enabled') {Folding-RequireField $actual $field ([bool])}
        if(!$actual.exists -or $actual.enabled -ne $expected[$name]) {throw ('Structural command arity/availability guard is incorrect: '+$name)}
    }
}
function Structural-NoMutation($After,$Before) {
    if(($After.state.document|ConvertTo-Json -Depth 8 -Compress) -cne ($Before.state.document|ConvertTo-Json -Depth 8 -Compress) -or
        ($After.state.ass|ConvertTo-Json -Depth 12 -Compress) -cne ($Before.state.ass|ConvertTo-Json -Depth 12 -Compress) -or $After.state.grid.anchor_row -ne $Before.state.grid.anchor_row) {throw 'No-op structural command changed content, identity, selection, draft, bookmark or history.'}
}
function Structural-SplitIds($Sample,[int[]]$BeforeIds,[int]$Row,[int]$Added) {
    $ids=@($Sample.state.ass.row_ids)
    if($ids.Count -ne $BeforeIds.Count+$Added -or @($ids|Sort-Object -Unique).Count -ne $ids.Count -or
        (@($ids[0..$Row])+@($ids[($Row+$Added+1)..($ids.Count-1)]) -join ',') -cne ($BeforeIds -join ',') -or
        @($ids[($Row+1)..($Row+$Added)]|Where-Object {$_ -in $BeforeIds}).Count) {throw 'Whitespace split did not preserve every source identity and allocate distinct fresh fragment identities.'}
    return ,$ids
}
function Entry-Scenario {
    $result.commands=@()
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Subtitle=@{Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $fixture=Join-Path $repo 'tests/smoke/fixtures/gacui/entry-structural-editing.ass.in'
    $raw=[IO.File]::ReadAllText($fixture);$lines=$raw -split '\r?\n'
    $script:foldingStyles=@($lines|Where-Object {$_ -cmatch '^Style:'})
    $script:foldingInfo=@(($raw -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -match '^[^\[;\s][^:]*:'})
    $script:foldingAttachments=@("filename: structural-payload.bin`r`n!!!!`r`n")
    $eventLines=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'})
    if(@($eventLines|Where-Object {$_ -cmatch '^[ \t\n\v\f\r]|[ \t\n\v\f\r]$'}).Count) {throw 'The independent fixture oracle requires event lines unchanged by the existing ASCII boundary-whitespace reader trim.'}
    $events=@($eventLines|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
    if($events.Count -ne 64) {throw 'Structural fixture row inventory changed without updating its independent workflow oracle.'}
    $groups=@((Folding-Group '101' 3 5 $true),(Folding-Group '202' 11 13 $false))
    $path=Join-Path $outputPath 'structural-edited Ω.ass';[IO.File]::WriteAllText($path,$raw)
    $inputHash=Folding-Disk $path $events $groups @(0,3) 'structural-input'
    $null=Entry-Start 'structural-first';$session.Resize(1920,1000);Entry-Picker $path
    $initial=Folding-Wait 'initial-structural' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64}
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id};$ids=@($initial.state.ass.row_ids)
    $null=Structural-Check $initial $events $groups @(0,3) 0 @(0) 0 $ids $false
    if($initial.state.document.can_undo -or $initial.state.document.can_redo -or $initial.state.grid.visible_rows -ge $initial.state.grid.total_rows) {throw 'Representative folded source must begin clean and extend beyond its native visible viewport.'}
    Structural-Commands $initial $false $false $true $true
    Entry-Evidence 'EntryStructuralInitialMultilingualFoldedSourceAndCompleteAss' $initial.tree -Image

    Structural-Menu 'Select All' 'subtitle/select/all'
    $all=Folding-Wait 'menu-select-all' {param($s) $s.document.selected_rows.Count -eq 64}
    $null=Structural-Check $all $events $groups @(0,3) 0 @(0..63) 0 $ids $false
    if($all.state.document.can_undo -or $all.state.document.can_redo) {throw 'Whole-document row selection created content history.'}
    $selected=Structural-Select $all @(2);Entry-Key 'Ctrl+A'
    $all=Folding-Wait 'grid-control-a' {param($s) $s.document.selected_rows.Count -eq 64}
    $null=Structural-Check $all $events $groups @(0,3) 2 @(0..63) 2 $ids $false
    $selected=Structural-Select $all @(2);Entry-TypeTarget (Grid-Field $selected 'end') '0:00:06.35'
    $selectionDraft=Grid-Wait 'select-all-timing-draft' {param($s) $s.document.draft}
    Structural-Menu 'Select All' 'subtitle/select/all'
    $draftAll=Grid-Wait 'select-all-preserves-timing-draft' {param($s) $s.document.selected_rows.Count -eq 64}
    $null=Folding-Check $draftAll $events $groups @(0,3) 2 @(0..63) 2 $true $ids
    if(!$draftAll.state.document.draft -or $draftAll.state.grid.fields.end.text -cne $selectionDraft.state.grid.fields.end.text -or
        $draftAll.state.document.committed_revision -ne $selectionDraft.state.document.committed_revision -or $draftAll.state.document.modified -or $draftAll.state.document.can_undo) {throw 'Same-active whole-document selection changed or implicitly committed the staged timing draft.'}
    $single=Structural-Select $all @(0);Entry-ClickTarget (Grid-Field $single 'body');Entry-Key 'Ctrl+A'
    $bodyAll=Folding-Wait 'body-control-a' {param($s) $s.document.bookmark.selection_start -eq 0 -and $s.document.bookmark.selection_end -eq $events[0].Split(',',10)[9].Length}
    $null=Structural-Check $bodyAll $events $groups @(0,3) 0 @(0) 0 $ids $false
    Entry-Evidence 'EntryStructuralDefaultSelectAllIncludesHiddenAndOffscreenRowsButPreservesTextInput' $bodyAll.tree -Image
    Entry-Key 'End'

    $single=Structural-Select (Folding-Wait 'text-selection-ended') @(0);Structural-Commands $single $false $false $true $true
    $three=Structural-Select $single @(0,1,2);Structural-Commands $three $true $false $true $true
    $pair=Structural-Select $three @(0,2);Structural-Commands $pair $true $true $true $true
    $null=Structural-Check $pair $events $groups @(0,3) 2 @(0,2) 2 $ids $false
    Entry-TypeTarget (Grid-Field $pair 'end') '0:00:00.50'
    $invalid=Grid-Wait 'invalid-timing-guards' {param($s) $s.document.draft}
    Structural-Commands $invalid $false $false $false $false
    $null=Folding-Check $invalid $events $groups @(0,3) 2 @(0,2) 2 $true $ids
    if($invalid.state.document.committed_revision -ne $pair.state.document.committed_revision -or $invalid.state.document.modified -or $invalid.state.document.can_undo) {throw 'Invalid native timing draft changed committed source or history before a structural command.'}
    Entry-TypeTarget (Grid-Field $invalid 'end') '0:00:05.80'
    $pair=Folding-Wait 'valid-timing-restored' {param($s) !$s.document.draft}
    $null=Structural-Check $pair $events $groups @(0,3) 2 @(0,2) 2 $ids $false
    Structural-Commands $pair $true $true $true $true
    Entry-Evidence 'EntryStructuralSwapAndJoinArityGuardsUseRealSelection' $pair.tree
    $swapEvents=@($events);$swapEvents[0]=$events[2];$swapEvents[2]=$events[0]
    $swapIds=@($ids);$swapIds[0]=$ids[2];$swapIds[2]=$ids[0]
    Structural-Menu 'Swap Lines' 'grid/swap'
    $swap=Folding-Wait 'swap-noncontiguous' {param($s) $s.document.revision -gt $pair.state.document.revision}
    $null=Structural-Check $swap $swapEvents $groups @(2,3) 0 @(0,2) 0 $swapIds $true
    $null=Structural-History 'swap-undo' 'Ctrl+Z' $events $groups @(0,3) 2 @(0,2) $ids $false
    $swap=Structural-History 'swap-redo' 'Ctrl+Y' $swapEvents $groups @(2,3) 0 @(0,2) $swapIds $true
    Entry-Evidence 'EntryStructuralNoncontiguousSwapPreservesIdsMetadataFoldingAndUndoRedo' $swap.tree -Image
    $restored=Structural-History 'swap-restored' 'Ctrl+Z' $events $groups @(0,3) 2 @(0,2) $ids $false

    $first=$events[0].Split(',',10)[9];$second=$events[2].Split(',',10)[9]
    $joinedGroups=@((Folding-Group '101' 2 4 $true),(Folding-Group '202' 10 12 $false));$joinedIds=@($ids[0..1])+@($ids[3..63])
    $modes=@(
        @{caption='Concatenate';command='concatenate';text=($first+' '+$second);case='EntryStructuralJoinConcatenatePreservesFirstMetadataAndHistory'},
        @{caption='With \N';command='with_line_breaks';text=($first+'\N'+$second);case='EntryStructuralJoinAssLineBreaksPreservesFirstMetadataAndHistory'},
        @{caption='Keep First';command='keep_first';text=$first;case='EntryStructuralJoinKeepFirstPreservesFirstMetadataAndHistory'},
        @{caption='As Karaoke';command='as_karaoke';text=('{\k125}'+$first+'{\k430}'+$second);case='EntryStructuralJoinKaraokePreservesFirstMetadataAndHistory'}
    )
    foreach($mode in $modes) {
        $pair=Structural-Select $restored @(0,2);$joined=@($events[0..1])+@($events[3..63]);Grid-EditEvent $joined 0 2 '0:00:05.80';Grid-EditEvent $joined 0 9 $mode.text
        Structural-Menu $mode.caption ('edit/line/join/'+$mode.command) -Join
        $join=Folding-Wait ('join-'+$mode.command) {param($s) $s.grid.total_source_rows -eq 63}
        $null=Structural-Check $join $joined $joinedGroups @(0,2) 0 @(0) 0 $joinedIds $true
        $null=Structural-History ($mode.command+'-undo') 'Ctrl+Z' $events $groups @(0,3) 2 @(0,2) $ids $false
        $join=Structural-History ($mode.command+'-redo') 'Ctrl+Y' $joined $joinedGroups @(0,2) 0 @(0) $joinedIds $true
        Entry-Evidence $mode.case $join.tree
        $restored=Structural-History ($mode.command+'-restored') 'Ctrl+Z' $events $groups @(0,3) 2 @(0,2) $ids $false
    }
    $range=Structural-Select $restored @(2,6) -Range
    $null=Structural-Check $range $events $groups @(0,3) 6 @(2..6) 2 $ids $false
    $hidden=@($events[0..2])+@($events[7..63]);Grid-EditEvent $hidden 2 2 '0:00:13.80';Grid-EditEvent $hidden 2 9 ((@($events[2..6]|ForEach-Object {$_.Split(',',10)[9]})) -join '\N')
    $hiddenIds=@($ids[0..2])+@($ids[7..63]);$hiddenGroups=@((Folding-Group '202' 7 9 $false))
    Structural-Menu 'With \N' 'edit/line/join/with_line_breaks' -Join
    $joinedHidden=Folding-Wait 'join-hidden-fold' {param($s) $s.grid.total_source_rows -eq 60}
    $null=Structural-Check $joinedHidden $hidden $hiddenGroups @(0) 2 @(2) 2 $hiddenIds $true
    $null=Structural-History 'hidden-join-undo' 'Ctrl+Z' $events $groups @(0,3) 6 @(2..6) $ids $false
    $joinedHidden=Structural-History 'hidden-join-redo' 'Ctrl+Y' $hidden $hiddenGroups @(0) 2 @(2) $hiddenIds $true
    Entry-Evidence 'EntryStructuralHiddenSourceRangeJoinRepairsFoldBoundariesAndUndoRestoresThem' $joinedHidden.tree -Image
    $restored=Structural-History 'hidden-join-restored' 'Ctrl+Z' $events $groups @(0,3) 6 @(2..6) $ids $false

    $tokens=@('{\i1}café','東京','😀','Ω');$parts=$events[1].Split(',',10)
    $fragments=@(foreach($token in $tokens) {$copy=@($parts);$copy[9]=$token;$copy -join ','})
    $splitEvents=@($events[0])+$fragments+@($events[2..63]);$splitGroups=@((Folding-Group '101' 6 8 $true),(Folding-Group '202' 14 16 $false))
    $mixed=Structural-Select $restored @(1,7)
    Structural-Menu 'Split lines by whitespace' 'edit/line/split/by_whitespace'
    $split=Folding-Wait 'unicode-split' {param($s) $s.grid.total_source_rows -eq 67};$splitIds=Structural-SplitIds $split $ids 1 3
    $null=Structural-Check $split $splitEvents $splitGroups @(0,6) 10 @(1,2,3,4,10) 10 $splitIds $true
    $null=Structural-History 'unicode-split-undo' 'Ctrl+Z' $events $groups @(0,3) 7 @(1,7) $ids $false
    $split=Structural-History 'unicode-split-redo' 'Ctrl+Y' $splitEvents $splitGroups @(0,6) 10 @(1,2,3,4,10) $splitIds $true
    Entry-Evidence 'EntryStructuralUnicodeWhitespaceSplitPreservesTimingMetadataIdsAndFoldProjection' $split.tree -Image
    $restored=Structural-History 'unicode-split-restored' 'Ctrl+Z' $events $groups @(0,3) 7 @(1,7) $ids $false
    $noop=Structural-Select $restored @(6,7);Structural-Menu 'Split lines by whitespace' 'edit/line/split/by_whitespace'
    $afterNoop=Folding-Wait 'whitespace-only-and-singleton-noop';Structural-NoMutation $afterNoop $noop
    Entry-Evidence 'EntryStructuralWhitespaceOnlyAndSingletonSplitCreateNoHistory' $afterNoop.tree

    $pair=Structural-Select $afterNoop @(0,2);Entry-TypeTarget (Grid-Field $pair 'end') '0:00:06.35'
    $draft=Grid-Wait 'join-pending-timing' {param($s) $s.document.draft}
    $null=Folding-Check $draft $events $groups @(0,3) 2 @(0,2) 2 $true $ids
    $timed=@($events);Grid-EditEvent $timed 0 1 '0:00:01.50';Grid-EditEvent $timed 0 2 '0:00:06.35';Grid-EditEvent $timed 2 2 '0:00:06.35'
    Entry-Key 'Enter';$committed=Folding-Wait 'timing-explicitly-committed' {param($s) !$s.document.draft -and $s.document.committed_revision -gt $draft.state.document.committed_revision}
    $null=Structural-Check $committed $timed $groups @(0,3) 2 @(0,2) 2 $ids $true
    $persistJoin=@($timed[0..1])+@($timed[3..63]);Grid-EditEvent $persistJoin 0 9 ($first+'\N'+$second)
    Structural-Menu 'With \N' 'edit/line/join/with_line_breaks' -Join
    $joined=Folding-Wait 'committed-timing-before-join' {param($s) !$s.document.draft -and $s.grid.total_source_rows -eq 63}
    $null=Structural-Check $joined $persistJoin $joinedGroups @(0,2) 0 @(0) 0 $joinedIds $true
    $null=Structural-History 'draft-join-undo' 'Ctrl+Z' $timed $groups @(0,3) 2 @(0,2) $ids $true
    $null=Structural-History 'draft-timing-undo' 'Ctrl+Z' $events $groups @(0,3) 2 @(0,2) $ids $false
    $null=Structural-History 'draft-timing-redo' 'Ctrl+Y' $timed $groups @(0,3) 2 @(0,2) $ids $true
    $joined=Structural-History 'draft-join-redo' 'Ctrl+Y' $persistJoin $joinedGroups @(0,2) 0 @(0) $joinedIds $true
    Entry-Evidence 'EntryStructuralPendingTimingCommitAndJoinHaveDistinctUndoRedoBoundaries' $joined.tree
    $selectSplit=Structural-Select $joined @(1);Entry-ClickTarget (Grid-Field $selectSplit 'body');Entry-Key 'Ctrl+End'
    $activeSplit=Folding-Wait 'active-split-bookmark' {param($s) $s.document.bookmark.insertion_point -eq $persistJoin[1].Split(',',10)[9].Length}
    Structural-Menu 'Split lines by whitespace' 'edit/line/split/by_whitespace'
    $finalEvents=@($persistJoin[0])+$fragments+@($persistJoin[2..62]);$finalGroups=@((Folding-Group '101' 5 7 $true),(Folding-Group '202' 13 15 $false))
    $final=Folding-Wait 'combined-structural-final' {param($s) $s.grid.total_source_rows -eq 66};$finalIds=Structural-SplitIds $final $joinedIds 1 3
    $null=Structural-Check $final $finalEvents $finalGroups @(0,5) 1 @(1,2,3,4) 1 $finalIds $true
    Visual-Bookmark $final $tokens[0] 0 0
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $inputHash) {throw 'Structural commands wrote the ASS before normal Save.'}
    Entry-Key 'Ctrl+S';$saved=Folding-Wait 'structural-normal-save' {param($s) !$s.document.modified}
    $null=Structural-Check $saved $finalEvents $finalGroups @(0,5) 1 @(1,2,3,4) 1 $finalIds $false
    $savedHash=Folding-Disk $path $finalEvents $finalGroups @(0,5) 'structural-normal-save'
    $null=Structural-History 'saved-split-undo' 'Ctrl+Z' $persistJoin $joinedGroups @(0,2) 1 @(1) $joinedIds $true
    $saved=Structural-History 'saved-split-redo' 'Ctrl+Y' $finalEvents $finalGroups @(0,5) 1 @(1,2,3,4) $finalIds $false
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $savedHash) {throw 'Undo/Redo rewrote the saved structural checkpoint.'}
    Entry-Evidence 'EntryStructuralCombinedNormalSaveRetainsCompleteAssAndSavedCheckpoint' $saved.tree -Image
    Entry-Stop;$script:gridIdentity=$null

    $null=Entry-Start 'structural-second';$session.Resize(1920,1000);Entry-Picker $path
    $reopen=Folding-Wait 'structural-reopened' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 66}
    $script:gridIdentity=@{instance=$reopen.state.grid.instance;hwnd=$reopen.state.hwnd;window=$reopen.state.window_id};$reopenIds=@($reopen.state.ass.row_ids)
    $null=Structural-Check $reopen $finalEvents $finalGroups @(0,5) 0 @(0) 0 $reopenIds $false
    if($reopen.state.document.can_undo -or $reopen.state.document.can_redo -or @($reopenIds|Sort-Object -Unique).Count -ne 66 -or (Folding-Disk $path $finalEvents $finalGroups @(0,5) 'structural-reopened-disk') -cne $savedHash) {throw 'Fresh process did not reopen exactly the complete saved source with clean history and unique row identities.'}
    Entry-Evidence 'EntryStructuralFreshProcessReopensSavedFoldsMetadataAndCleanHistory' $reopen.tree -Image
    $oldBody=$finalEvents[0].Split(',',10)[9];Entry-ClickTarget (Grid-Field $reopen 'body');Entry-Key 'Ctrl+End';$null=Entry-Request 'IO' $reopen.state.window_id '!Type: Ω😀'
    $continued=@($finalEvents);Grid-EditEvent $continued 0 9 ($oldBody+' Ω😀')
    $edited=Folding-Wait 'structural-reopened-unicode-edit' {param($s) $s.document.modified}
    $null=Structural-Check $edited $continued $finalGroups @(0,5) 0 @(0) 0 $reopenIds $true
    Visual-Bookmark $edited ($oldBody+' Ω😀') ($oldBody.Length+4) ($oldBody.Length+4)
    $null=Structural-History 'continued-undo' 'Ctrl+Z' $finalEvents $finalGroups @(0,5) 0 @(0) $reopenIds $false
    $redo=Structural-History 'continued-redo' 'Ctrl+Y' $continued $finalGroups @(0,5) 0 @(0) $reopenIds $true
    Entry-Key 'Ctrl+S';$final=Folding-Wait 'continued-normal-save' {param($s) !$s.document.modified}
    $null=Structural-Check $final $continued $finalGroups @(0,5) 0 @(0) 0 $reopenIds $false
    $null=Folding-Disk $path $continued $finalGroups @(0,5) 'structural-continued-save'
    Entry-Evidence 'EntryStructuralReopenedUnicodeEditUndoRedoNormalSaveAndBothNormalExits' $final.tree -Image
    Entry-Stop
}
