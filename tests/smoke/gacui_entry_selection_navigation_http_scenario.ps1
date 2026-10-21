$script:selectionMenuSequence=0
function Selection-State($Sample,[bool]$Back,[bool]$Forward,[int]$PinnedId=0,[int]$PinnedRow=-1,[bool]$Available=$true) {
    $n=$Sample.state.grid.selection_navigation
    foreach($field in 'can_back','can_forward') {Folding-RequireField $n $field ([bool])}
    if($n.PSObject.Properties.Name -cnotcontains 'anchor') {throw 'Selection anchor observation must explicitly distinguish unset null from a missing field.'}
    if($n.can_back -ne $Back -or $n.can_forward -ne $Forward) {throw 'Independent selection history availability disagrees with the literal navigation oracle.'}
    if($PinnedId -eq 0) {
        if($null -ne $n.anchor) {throw 'Selection anchor should be unset, not a range-selection or content-history bookmark.'}
    } else {
        $a=$n.anchor
        foreach($field in 'line_id','row') {Folding-RequireField $a $field ([long])}
        Folding-RequireField $a 'available' ([bool])
        if($a.line_id -ne $PinnedId -or $a.row -ne $PinnedRow -or $a.available -ne $Available) {throw 'Pinned selection anchor lost its exact source identity, last-known row or live/deleted state.'}
    }
}
function Selection-MenuReady($State,$Tree,[string]$Caption,[string]$Command,[string]$Id) {
    $navigation=$State.grid.selection_navigation
    if($navigation.PSObject.Properties.Name -cnotcontains 'menu_native') {throw 'Selection menu readiness lacks its explicit native owner observation.'}
    $native=$navigation.menu_native;$reason='ready';$popup=$null;$item=$null;$actualClient=$null;$actualDpi=$null
    if($null -eq $native) {$reason='native-menu-not-open'} else {
        foreach($field in 'window_id') {Folding-RequireField $native $field ([string])}
        foreach($field in 'hwnd','process_id','dpi') {Folding-RequireField $native $field ([long])}
        foreach($field in 'visible','enabled') {Folding-RequireField $native $field ([bool])}
        foreach($bounds in $native.logical_client,$native.device_client,$native.root_bounds) {
            foreach($field in 'x1','y1','x2','y2') {Folding-RequireField $bounds $field ([long])}
        }
        foreach($field in 'x','y') {Folding-RequireField $native.minimum $field ([long])}
        if($native.hwnd -le 0 -or $native.process_id -ne $session.Process.Id) {throw 'Selection popup native observation belongs to a foreign or invalid process/window.'}
        $popups=@($Tree.Popups|Where-Object windowId -CEQ $native.window_id)
        if($popups.Count -gt 1) {throw 'Selection popup Controls identity is duplicated.'}
        if($popups.Count -ne 1) {$reason='controls-popup-not-published'} else {
            $popup=$popups[0]
            $hits=@(Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -ceq $Caption})
            if($hits.Count -gt 1) {throw 'Selection popup command caption is not unique.'}
            if($hits.Count -ne 1) {$reason='command-caption-not-published'} else {
                $owners=@((@($hits[0].ancestors)+@($hits[0].node))|Where-Object control -CEQ 'MenuItemButton')
                if($owners.Count -ne 1) {throw 'Selection command caption lacks its unique native menu-item owner.'}
                $item=$owners[0]
                $actual=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.Handle -eq $native.hwnd -and $_.ProcessId -eq $session.Process.Id})
                if($actual.Count -gt 1) {throw 'Selection popup HWND is duplicated in its owned desktop inventory.'}
                if($actual.Count -ne 1) {$reason='native-window-not-published'} else {
                    $actualClient=$session.OwnedClientBounds([long]$native.hwnd);$actualDpi=$session.OwnedWindowDpi([long]$native.hwnd)
                    $b=$item.bounds;$root=$popup.composition.bounds;$logical=$native.logical_client;$device=$native.device_client
                    if(!$native.visible -or !$native.enabled -or !$actual[0].Visible -or !$actual[0].Enabled) {$reason='native-menu-not-visible-enabled'}
                    elseif($native.dpi -ne $actualDpi -or $actualDpi -le 0) {$reason='native-dpi-not-current'}
                    elseif($actualClient.Left -ne $device.x1 -or $actualClient.Top -ne $device.y1 -or $actualClient.Right -ne $device.x2 -or $actualClient.Bottom -ne $device.y2) {$reason='native-client-not-current'}
                    elseif(!(Folding-SameBounds $logical $popup.bounds)) {$reason='native-logical-client-versus-controls'}
                    elseif(!(Folding-SameBounds $native.root_bounds $root)) {$reason='native-root-versus-controls'}
                    elseif(!(Folding-SameBounds $root $logical)) {$reason='composition-root-versus-logical-client'}
                    elseif([long][Math]::Floor((($device.x2-$device.x1)*96)/$actualDpi) -ne ($popup.bounds.x2-$popup.bounds.x1) -or
                        [long][Math]::Floor((($device.y2-$device.y1)*96)/$actualDpi) -ne ($popup.bounds.y2-$popup.bounds.y1)) {$reason='native-device-versus-controls-exact-dpi'}
                    elseif($logical.x2 -le $logical.x1 -or $logical.y2 -le $logical.y1 -or $device.x2 -le $device.x1 -or $device.y2 -le $device.y1) {$reason='nonpositive-client-allocation'}
                    elseif($native.minimum.x -gt ($root.x2-$root.x1) -or $native.minimum.y -gt ($root.y2-$root.y1)) {$reason='minimum-exceeds-root-allocation'}
                    elseif(!(Entry-Visible $item $popup) -or $b.x2 -le $b.x1 -or $b.y2 -le $b.y1 -or $b.x1 -lt $root.x1 -or $b.y1 -lt $root.y1 -or $b.x2 -gt $root.x2 -or $b.y2 -gt $root.y2) {$reason='complete-command-item-not-contained'}
                    elseif($b.x1*$actualDpi -lt $device.x1*96 -or $b.y1*$actualDpi -lt $device.y1*96 -or $b.x2*$actualDpi -gt $device.x2*96 -or $b.y2*$actualDpi -gt $device.y2*96) {$reason='complete-command-item-outside-native-client'}
                    elseif($Command -ceq 'grid/selection/anchor' -and !(Folding-SameBounds $native.item_bounds $b)) {$reason='native-anchor-item-versus-controls'}
                    else {
                        foreach($ancestor in $hits[0].ancestors) {
                            if([object]::ReferenceEquals($ancestor,$item)) {break}
                            $a=$ancestor.bounds
                            if($a.x2 -le $a.x1 -or $a.y2 -le $a.y1 -or $b.x1 -lt $a.x1 -or $b.y1 -lt $a.y1 -or $b.x2 -gt $a.x2 -or $b.y2 -gt $a.y2) {$reason='command-item-clipped-by-ancestor';break}
                        }
                    }
                }
            }
        }
    }
    [ordered]@{id=$Id;sequence=$State.sequence;command=$Command;caption=$Caption;process_id=$State.process_id;controls_window_id=$popup.windowId;controls_window=$popup.bounds;controls_root=$popup.composition.bounds;controls_item=$item.bounds;menu_native=$native;actual_native_client=$actualClient;actual_dpi=$actualDpi;reason=$reason;ready=($reason -ceq 'ready')}|ConvertTo-Json -Depth 10 -Compress|Add-Content (Join-Path $outputPath 'selection-menu-readiness.jsonl') -Encoding utf8NoBOM
    return $reason -ceq 'ready'
}
function Selection-Menu([string]$Command) {
    $script:selectionMenuSequence++;$id='selection-menu-'+$selectionMenuSequence
    $sample=Grid-Observe ($id+'-before');$state=$sample.state.grid.fold_commands.$Command
    foreach($field in 'exists','enabled') {Folding-RequireField $state $field ([bool])}
    if(!$state.exists -or !$state.enabled) {throw ('Selection command is unavailable before actual native menu input: '+$Command)}
    $caption=switch($Command) {
        'grid/selection/back' {'Back in Selection History'}
        'grid/selection/forward' {'Forward in Selection History'}
        'grid/line/next' {'Next Line'}
        'grid/line/prev' {'Previous Line'}
        'grid/selection/anchor' {
            $anchor=$sample.state.grid.selection_navigation.anchor
            if($null -eq $anchor) {'Anchor Current Line'}
            elseif($anchor.available) {'Return to Anchor (line '+($anchor.row+1)+')'}
            else {'Clear Unavailable Anchor (line '+($anchor.row+1)+')'}
        }
        default {throw 'Unknown selection workflow route.'}
    }
    Entry-ClickTarget (Folding-MenuTarget 'Subtitle' ($id+'-bar') -MenuBar)
    $null=Grid-Wait ($id+'-popup-ready') {param($s) Selection-MenuReady $s (Entry-Tree) $caption $Command $id}
    Entry-ClickTarget (Folding-MenuTarget $caption ($id+'-item'))
    if($Command -cnotin $result.commands) {$result.commands+=$Command}
}
function Selection-ContentBoundary($After,$Before) {
    foreach($field in 'committed_revision','modified','can_undo','can_redo') {
        if($After.state.document.$field -ne $Before.state.document.$field) {throw ('Selection navigation changed content history: '+$field)}
    }
    $afterEvents=@($After.state.ass.events|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'});$beforeEvents=@($Before.state.ass.events|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
    if(($afterEvents -join "`n") -cne ($beforeEvents -join "`n") -or
        ($After.state.ass.row_ids -join ',') -cne ($Before.state.ass.row_ids -join ',')) {throw 'Selection navigation mutated complete source content or dialogue identity.'}
}
function Selection-Check([string]$Id,$Sample,$Events,$Groups,[int[]]$Foreign,[int[]]$Ids,[int]$Active,[int[]]$Selected,[int]$RangeAnchor,[bool]$Dirty) {
    $null=Structural-Check $Sample $Events $Groups $Foreign $Active $Selected $RangeAnchor $Ids $Dirty
    [ordered]@{id=$Id;active=$Active;selected=@($Selected);range_anchor=$RangeAnchor;navigation=$Sample.state.grid.selection_navigation;row_ids=@($Ids);events=@($Events);groups=@($Groups);modified=$Dirty}|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ($Id+'-oracle.json')) -Encoding utf8NoBOM
    return $Sample
}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@()
    $script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Audio=@{Auto=@{Commit=$false}};Subtitle=@{Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $keys=@{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'edit/undo'=@('Ctrl-Z');'edit/redo'=@('Ctrl-Y');'grid/selection/back'=@('Ctrl-Shift-F11');'grid/fold/collapse'=@('Ctrl-Shift-F4');'grid/fold/expand'=@('Ctrl-Shift-F3')}}
    $keys|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $raw=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-structural-editing.ass.in'))
    $lines=$raw -split '\r?\n';$events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'}|ForEach-Object {$_ -creplace '(,)(\{(?:=\d+)+\})','$1'})
    if($events.Count -ne 64) {throw 'Selection fixture must retain its complete sixty-four-row source inventory.'}
    $script:foldingStyles=@($lines|Where-Object {$_ -cmatch '^Style:'});$script:foldingInfo=@(($raw -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -match '^[^\[;\s][^:]*:'})
    $script:foldingAttachments=@("filename: structural-payload.bin`r`n!!!!`r`n")
    $path=Join-Path $outputPath 'selection navigation 日本語 Ω.ass';[IO.File]::WriteAllText($path,$raw)
    $groups=@((Folding-Group '101' 3 5 $true),(Folding-Group '202' 11 13 $false))
    $inputHash=Folding-Disk $path $events $groups @(0,3) 'selection-input'
    [ordered]@{scenario_deadline_seconds=600;maximum_run_attempts=1;events=@($events);initial_groups=@($groups);sort_start_permutation=@(2,1,0)+@(3..63);persistent_navigation=$false}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'selection-literal-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'selection-first';$session.Resize(1920,1000);Entry-Picker $path
    $initial=Folding-Wait 'selection-initial' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64}
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id};$ids=@($initial.state.ass.row_ids)
    $null=Selection-Check 'selection-initial' $initial $events $groups @(0,3) $ids 0 @(0) 0 $false
    Selection-State $initial $false $false
    foreach($command in 'grid/selection/back','grid/selection/forward','grid/selection/anchor','grid/line/next','grid/line/prev') {
        Folding-RequireField $initial.state.grid.fold_commands.$command 'exists' ([bool])
        if(!$initial.state.grid.fold_commands.$command.exists) {throw ('Missing native selection route: '+$command)}
    }
    Entry-Evidence 'EntrySelectionInitialCompleteMultilingualAssAndIndependentEmptyState' $initial.tree -Image

    $one=Structural-Select $initial @(1);Selection-Menu 'grid/selection/anchor'
    $pinned=Folding-Wait 'selection-pinned';Selection-State $pinned $true $false $ids[1] 1
    Selection-ContentBoundary $pinned $initial
    $range=Structural-Select $pinned @(6,3) -Range
    $null=Selection-Check 'selection-range' $range $events $groups @(0,3) $ids 3 @(3..6) 6 $false
    Selection-Menu 'grid/selection/back';$back=Folding-Wait 'selection-back' {param($s) $s.document.active_row -eq 6}
    $null=Selection-Check 'selection-back' $back $events $groups @(0,3) $ids 6 @(6) 6 $false
    Selection-State $back $true $true $ids[1] 1;Selection-ContentBoundary $back $range
    Selection-Menu 'grid/selection/forward';$forward=Folding-Wait 'selection-forward' {param($s) $s.document.active_row -eq 3}
    $null=Selection-Check 'selection-forward' $forward $events $groups @(0,3) $ids 3 @(3) 3 $false
    Selection-State $forward $true $false $ids[1] 1;Selection-ContentBoundary $forward $range
    Selection-Menu 'grid/selection/back';$back=Folding-Wait 'selection-before-branch' {param($s) $s.document.active_row -eq 6}
    $branch=Structural-Select $back @(7);Selection-State $branch $true $false $ids[1] 1
    Selection-Menu 'grid/selection/anchor';$returned=Folding-Wait 'selection-anchor-return' {param($s) $s.document.active_row -eq 1}
    $null=Selection-Check 'selection-anchor-return' $returned $events $groups @(0,3) $ids 1 @(1) 1 $false
    Selection-State $returned $true $false;Selection-ContentBoundary $returned $initial
    Selection-Menu 'grid/selection/back';$returnBack=Folding-Wait 'selection-return-back' {param($s) $s.document.active_row -eq 7}
    Selection-State $returnBack $true $true
    Entry-Evidence 'EntrySelectionRangeBackForwardBranchAndOneShotAnchorDoNotEditContent' $returnBack.tree -Image

    Selection-Menu 'grid/line/prev';$previous=Folding-Wait 'selection-previous' {param($s) $s.document.active_row -eq 6}
    Selection-Menu 'grid/line/next';$next=Folding-Wait 'selection-next' {param($s) $s.document.active_row -eq 7}
    $null=Selection-Check 'selection-next' $next $events $groups @(0,3) $ids 7 @(7) 7 $false
    $foldHeader=Structural-Select $next @(3)
    Selection-Menu 'grid/line/next';$skip=Folding-Wait 'selection-next-skips-fold' {param($s) $s.document.active_row -eq 6}
    $null=Selection-Check 'selection-next-skips-fold' $skip $events $groups @(0,3) $ids 6 @(6) 6 $false
    Selection-Menu 'grid/line/prev';$next=Folding-Wait 'selection-prev-skips-fold' {param($s) $s.document.active_row -eq 3}
    $null=Selection-Check 'selection-prev-skips-fold' $next $events $groups @(0,3) $ids 3 @(3) 3 $false
    Selection-ContentBoundary $next $initial
    Entry-ClickTarget (Grid-Field $next 'end');Entry-Key 'Ctrl+Shift+F11'
    $next=Folding-Wait 'selection-end-editor-hotkey-positive-control' {param($s) $s.document.active_row -eq 6}
    $null=Selection-Check 'selection-end-editor-hotkey-positive-control' $next $events $groups @(0,3) $ids 6 @(6) 6 $false
    Selection-State $next $true $true;Selection-ContentBoundary $next $initial
    Entry-Evidence 'EntrySelectionExactNextPreviousAreNoncreatingVisibleNavigation' $next.tree

    $zero=Structural-Select $next @(0);Selection-Menu 'grid/selection/anchor';$zeroPin=Folding-Wait 'selection-pin-before-sort'
    Selection-State $zeroPin $true $false $ids[0] 0
    Entry-ClickTarget (Folding-MenuTarget 'Subtitle' 'selection-sort-bar' -MenuBar)
    Entry-ClickTarget (Folding-MenuTarget 'Select All' 'selection-sort-transit') -Hover
    Entry-ClickTarget (Folding-MenuTarget 'Sort all lines' 'selection-sort-parent') -Hover
    Entry-ClickTarget (Folding-MenuTarget 'Start Time' 'selection-sort-leaf')
    $result.commands+='grid/sort/start'
    $permutation=@(2,1,0)+@(3..63);$sortedEvents=@($permutation|ForEach-Object {$events[$_]});$sortedIds=@($permutation|ForEach-Object {$ids[$_]})
    $sorted=Folding-Wait 'selection-sorted' {param($s) $s.document.active_row -eq 2 -and $s.document.modified}
    $null=Selection-Check 'selection-sorted' $sorted $sortedEvents $groups @(2,3) $sortedIds 2 @(2) 2 $true
    Selection-State $sorted $true $false $ids[0] 2
    Entry-Key 'Ctrl+Z';$sortUndo=Folding-Wait 'selection-sort-undo' {param($s) !$s.document.modified}
    $null=Selection-Check 'selection-sort-undo' $sortUndo $events $groups @(0,3) $ids 0 @(0) 0 $false
    Selection-State $sortUndo $true $false $ids[0] 0
    Entry-Key 'Ctrl+Y';$sorted=Folding-Wait 'selection-sort-redo' {param($s) $s.document.modified}
    Selection-State $sorted $true $false $ids[0] 2
    Entry-Evidence 'EntrySelectionPinnedIdentityTracksSortAndContentUndoRedo' $sorted.tree -Image

    Entry-ClickTarget (Folding-MenuTarget 'Subtitle' 'selection-delete-bar' -MenuBar)
    Entry-ClickTarget (Folding-MenuTarget 'Delete Lines' 'selection-delete-leaf')
    $deletedEvents=@($sortedEvents[0..1])+@($sortedEvents[3..63]);$deletedIds=@($sortedIds[0..1])+@($sortedIds[3..63]);$deletedGroups=@((Folding-Group '101' 2 4 $true),(Folding-Group '202' 10 12 $false))
    $deleted=Folding-Wait 'selection-deleted-pin' {param($s) $s.grid.total_source_rows -eq 63}
    $null=Selection-Check 'selection-deleted-pin' $deleted $deletedEvents $deletedGroups @(2) $deletedIds 2 @(2) 2 $true
    Selection-State $deleted $true $false $ids[0] 2 $false
    Entry-Key 'Ctrl+Z';$restored=Folding-Wait 'selection-delete-undo' {param($s) $s.grid.total_source_rows -eq 64}
    Selection-State $restored $true $false $ids[0] 2
    Entry-Key 'Ctrl+Y';$deleted=Folding-Wait 'selection-delete-redo' {param($s) $s.grid.total_source_rows -eq 63}
    Selection-Menu 'grid/selection/anchor';$cleared=Folding-Wait 'selection-missing-anchor-cleared'
    Selection-State $cleared $true $false;Selection-ContentBoundary $cleared $deleted
    Entry-Key 'Ctrl+Z';$restored=Folding-Wait 'selection-delete-final-undo' {param($s) $s.grid.total_source_rows -eq 64}
    $null=Selection-Check 'selection-delete-final-undo' $restored $sortedEvents $groups @(2,3) $sortedIds 2 @(2) 2 $true
    Selection-State $restored $true $false
    Entry-Evidence 'EntrySelectionDeletedPinUnavailableRevivesOnUndoAndMissingClearNeverRetargets' $restored.tree -Image

    $header=Structural-Select $restored @(3);Folding-Key 'expand'
    $revealedGroups=@((Folding-Group '101' 3 5 $true -EffectiveCollapsed $false),(Folding-Group '202' 11 13 $false))
    $expanded=Folding-Wait 'selection-fold-expanded' {param($s) $s.grid.folding.source_to_display[4] -ge 0}
    $hiddenTarget=Structural-Select $expanded @(4);Selection-Menu 'grid/selection/anchor';$hiddenPin=Folding-Wait 'selection-hidden-target-pinned'
    Selection-State $hiddenPin $true $false $ids[4] 4
    Folding-Key 'collapse';$collapsed=Folding-Wait 'selection-hidden-pin' {param($s) $s.grid.folding.source_to_display[4] -lt 0}
    Selection-State $collapsed $true $false $ids[4] 4
    Selection-Menu 'grid/selection/anchor';$revealed=Folding-Wait 'selection-hidden-return' {param($s) $s.document.active_row -eq 4 -and $s.grid.folding.source_to_display[4] -ge 0}
    $null=Selection-Check 'selection-hidden-return' $revealed $sortedEvents $revealedGroups @(2,3) $sortedIds 4 @(4) 4 $true
    Selection-State $revealed $true $false;Selection-ContentBoundary $revealed $collapsed;Folding-ActiveVisible $revealed 4
    Entry-Evidence 'EntrySelectionHiddenPinnedTargetRevealsThroughItsActualSelectionOwner' $revealed.tree -Image

    Entry-TypeTarget (Grid-Field $revealed 'end') '0:00:11.50'
    $draft=Grid-Wait 'selection-valid-timing-draft' {param($s) $s.document.draft}
    foreach($command in 'grid/selection/back','grid/selection/forward','grid/line/next','grid/line/prev') {
        $actual=$draft.state.grid.fold_commands.$command
        foreach($field in 'exists','enabled') {Folding-RequireField $actual $field ([bool])}
        if(!$actual.exists -or $actual.enabled) {throw ('Timing draft must disable selection-changing route: '+$command)}
    }
    Entry-Key 'Ctrl+Shift+F11';$guarded=Grid-Wait 'selection-refused-draft-navigation' {param($s) $s.document.draft}
    Structural-NoMutation $guarded $draft
    Selection-Menu 'grid/selection/anchor';$draftPin=Grid-Wait 'selection-pin-with-draft' {param($s) $s.document.draft}
    Selection-State $draftPin $true $false $ids[4] 4
    Selection-Menu 'grid/selection/anchor';$draftClear=Grid-Wait 'selection-clear-with-draft' {param($s) $s.document.draft}
    Selection-State $draftClear $true $false;Structural-NoMutation $draftClear $draft
    Entry-ClickTarget (Grid-Field $draftClear 'end');Entry-Key 'Enter'
    $finalEvents=@($sortedEvents);Grid-EditEvent $finalEvents 4 2 '0:00:11.50'
    $committed=Folding-Wait 'selection-draft-explicit-commit' {param($s) !$s.document.draft -and $s.document.committed_revision -gt $draft.state.document.committed_revision}
    $null=Selection-Check 'selection-draft-explicit-commit' $committed $finalEvents $revealedGroups @(2,3) $sortedIds 4 @(4) 4 $true
    Entry-Evidence 'EntrySelectionTimingDraftBlocksNavigationButPinClearPreserveDraftUntilExplicitCommit' $committed.tree -Image

    Selection-Menu 'grid/selection/anchor';$savePin=Folding-Wait 'selection-pin-before-save';Selection-State $savePin $true $false $ids[4] 4
    Entry-Key 'Ctrl+S';$saved=Folding-Wait 'selection-normal-save' {param($s) !$s.document.modified}
    $null=Selection-Check 'selection-normal-save' $saved $finalEvents $revealedGroups @(2,3) $sortedIds 4 @(4) 4 $false
    Selection-State $saved $true $false $ids[4] 4
    $null=Folding-Disk $path $finalEvents $revealedGroups @(2,3) 'selection-saved'
    if((Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash -ceq $inputHash) {throw 'Combined selection workflow failed to persist its actual content edit.'}
    Entry-Evidence 'EntrySelectionSaveRetainsSessionHistoryAndPinWithoutSerializingNavigation' $saved.tree -Image
    Entry-Stop;$script:gridIdentity=$null
    $null=Entry-Start 'selection-second';$session.Resize(1920,1000);Entry-Picker $path
    $reopened=Folding-Wait 'selection-reopened' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq 64}
    $script:gridIdentity=@{instance=$reopened.state.grid.instance;hwnd=$reopened.state.hwnd;window=$reopened.state.window_id};$newIds=@($reopened.state.ass.row_ids)
    $null=Selection-Check 'selection-reopened' $reopened $finalEvents $groups @(2,3) $newIds 0 @(0) 0 $false
    Selection-State $reopened $false $false
    if($reopened.state.document.can_undo -or $reopened.state.document.can_redo) {throw 'Fresh process restored session-local content history.'}
    Selection-Menu 'grid/line/next';$continued=Folding-Wait 'selection-restart-next' {param($s) $s.document.active_row -eq 1}
    $null=Selection-Check 'selection-restart-next' $continued $finalEvents $groups @(2,3) $newIds 1 @(1) 1 $false
    Selection-State $continued $true $false
    Entry-Evidence 'EntrySelectionSameProfileRestartClearsHistoryAndPinAndContinuesSavedComposition' $continued.tree -Image
    Entry-Stop
}
