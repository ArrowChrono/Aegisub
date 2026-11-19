function Folding-Group([string]$Id,[int]$Start,[int]$End,[bool]$Collapsed,[nullable[bool]]$EffectiveCollapsed=$null) {
    $group=[pscustomobject]@{id=$Id;start=$Start;end=$End;collapsed=$Collapsed}
    if($null -ne $EffectiveCollapsed) {$group|Add-Member -NotePropertyName effective_collapsed -NotePropertyValue ([bool]$EffectiveCollapsed)}
    return $group
}
function Folding-RequireField($Object,[string]$Name,[type]$Type) {
    if($null -eq $Object -or $null -eq $Object.PSObject.Properties[$Name] -or $Object.$Name -isnot $Type) {throw ('Missing or incorrectly typed folding observation field: '+$Name)}
}
function Folding-Visible([int]$Count,$Groups) {
    return @(for($source=0;$source -lt $Count;$source++) {
        if(!@($Groups|Where-Object {$effective=if($_.PSObject.Properties.Name -ccontains 'effective_collapsed'){$_.effective_collapsed}else{$_.collapsed};$effective -and $source -gt $_.start -and $source -le $_.end}).Count) {$source}
    })
}
function Folding-Content($Sample,$Events,$Groups,[int[]]$UnrelatedRows,[int[]]$Ids=$null) {
    $s=$Sample.state
    foreach($name in 'events','styles','info','row_ids','extradata','attachments') {Folding-RequireField $s.ass $name ([array])}
    if($s.ass.events.Count -ne $Events.Count -or ($s.ass.styles -join "`n") -cne ($script:foldingStyles -join "`n") -or
        ($s.ass.info -join "`n") -cne ($script:foldingInfo -join "`n") -or
        ($s.ass.attachments -join "`n") -cne ($script:foldingAttachments -join "`n")) {throw 'Folding changed complete events, styles, Script Info or attachment payloads.'}
    if($Ids -and ($s.ass.row_ids -join ',') -cne ($Ids -join ',')) {throw 'Folding or history changed source dialogue identities.'}
    $extra=@{}
    foreach($entry in $s.ass.extradata) {
        if($null -eq $entry.id -or $null -eq $entry.key -or $null -eq $entry.value -or $extra.ContainsKey([string]$entry.id)) {throw 'Extradata observation contains a missing field or duplicate ID.'}
        $extra[[string]$entry.id]=$entry
    }
    if(!$extra.ContainsKey('0') -or $extra['0'].key -cne 'folding-workflow/unrelated' -or $extra['0'].value -cne 'retained payload Ω') {throw 'Folding dropped or changed unrelated extradata.'}
    for($row=0;$row -lt $Events.Count;$row++) {
        $parts=$s.ass.events[$row].Split(',',10)
        if($parts.Count -ne 10) {throw 'Observed ASS event has incomplete source fields.'}
        $body=$parts[9];$references=@()
        if($body -cmatch '^\{((?:=\d+)+)\}(.*)$') {$references=@([regex]::Matches($Matches[1],'\d+')|ForEach-Object Value);$body=$Matches[2]}
        $parts[9]=$body
        if(($parts -join ',') -cne $Events[$row]) {throw ('Complete independent ASS event oracle differs at source row '+$row)}
        $markers=@();$foreign=@()
        foreach($reference in $references) {
            if(!$extra.ContainsKey($reference)) {throw 'An event references absent extradata.'}
            $entry=$extra[$reference]
            if($entry.key -ceq '_aegi_folddata') {$markers+= $entry.value} else {$foreign+=$reference}
        }
        $expected=@(foreach($group in $Groups) {
            $state=[int]$group.collapsed
            if($row -eq $group.start) {"0;$state;$($group.id)"}
            if($row -eq $group.end) {"1;$state;$($group.id)"}
        })
        if((($markers|Sort-Object) -join ',') -cne (($expected|Sort-Object) -join ',') -or
            ($foreign -join ',') -cne $(if($row -in $UnrelatedRows){'0'}else{''})) {throw ('Fold boundary or unrelated per-line extradata differs at source row '+$row)}
    }
}
function Folding-Check($Sample,$Events,$Groups,[int[]]$UnrelatedRows,[int]$Active,[int[]]$Selected,[int]$Anchor,[bool]$Show,[int[]]$Ids=$null) {
    Folding-Content $Sample $Events $Groups $UnrelatedRows $Ids
    $s=$Sample.state;$g=$s.grid;$f=$g.folding;$visible=Folding-Visible $Events.Count $Groups
    Folding-RequireField $f 'show_column' ([bool]);Folding-RequireField $f 'groups' ([array]);Folding-RequireField $f 'source_to_display' ([array]);Folding-RequireField $f 'display_to_source' ([array])
    if($g.total_source_rows -ne $Events.Count -or $g.total_rows -ne $visible.Count -or
        ($f.display_to_source -join ',') -cne ($visible -join ',') -or $f.source_to_display.Count -ne $Events.Count) {throw 'Native grid display extent or complete source/display projection is wrong.'}
    for($source=0;$source -lt $Events.Count;$source++) {
        if($f.source_to_display[$source] -ne [Array]::IndexOf([int[]]$visible,$source)) {throw 'Source-to-display map is not the inverse visible projection, including hidden members.'}
    }
    if($f.groups.Count -ne $Groups.Count) {throw 'The independently expected fold group inventory differs.'}
    for($i=0;$i -lt $Groups.Count;$i++) {
        $actual=$f.groups[$i];$expected=$Groups[$i]
        Folding-RequireField $actual 'collapsed' ([bool]);Folding-RequireField $actual 'effective_collapsed' ([bool])
        $effective=if($expected.PSObject.Properties.Name -ccontains 'effective_collapsed'){Folding-RequireField $expected 'effective_collapsed' ([bool]);$expected.effective_collapsed}else{$expected.collapsed}
        if([string]$actual.id -cne [string]$expected.id -or $actual.start -ne $expected.start -or $actual.end -ne $expected.end -or
            $actual.collapsed -ne $expected.collapsed -or $actual.effective_collapsed -ne $effective) {throw 'Fold group identity, interval, persisted state or effective state is wrong.'}
    }
    $hasGutter=$Show -and $Groups.Count -gt 0
    if($f.show_column -ne $Show -or ($hasGutter -and $f.gutter_width -le 0) -or (!$hasGutter -and $f.gutter_width -ne 0) -or
        $s.document.active_row -ne $Active -or ($s.document.selected_rows -join ',') -cne ($Selected -join ',') -or $g.anchor_row -ne $Anchor) {throw 'Gutter allocation or source selection/active/anchor differs from its independent oracle.'}
    $titles=if($g.columns.Count -eq 8){@('Line','Layer','Start','End','CPS','Style','Actor','Text')}else{@('Line','Layer','Start','End','CPS','Style','Actor','Effect','Left','Right','Vert','Text')}
    if(($env:AEGISUB_GRID_BASELINE -ne '1' -and $g.columns.Count -ne 12) -or $g.columns.Count -notin 8,12 -or ($g.columns.title -join ',') -cne ($titles -join ',')) {throw 'Folding changed the content-column schema.'}
    foreach($row in $g.rows) {
        if($row.display_index -lt 0 -or $row.display_index -ge $visible.Count -or $row.index -ne $visible[$row.display_index] -or
            $row.source_index -ne $row.index -or $row.line_id -ne $s.ass.row_ids[$row.index] -or
            $row.selected -ne ($row.index -in $Selected)) {throw 'An actual native row lost display/source identity or source selection styling.'}
        $owner=@($Groups|Where-Object {$row.index -ge $_.start -and $row.index -le $_.end})
        $start=$owner.Count -eq 1 -and $row.index -eq $owner[0].start;$end=$owner.Count -eq 1 -and $row.index -eq $owner[0].end
        $collapsed=$false;if($owner.Count -eq 1) {$collapsed=if($owner[0].PSObject.Properties.Name -ccontains 'effective_collapsed'){$owner[0].effective_collapsed}else{$owner[0].collapsed}}
        $hidden=$(if($collapsed){$owner[0].end-$owner[0].start}else{0})
        foreach($name in 'fold_start','fold_end','collapsed','selected') {Folding-RequireField $row $name ([bool])}
        if($row.fold_start -ne $start -or $row.fold_end -ne $end -or $row.collapsed -ne $collapsed -or $row.hidden_count -ne $hidden -or
            (($Show -and $start) -ne ($row.fold_bounds.x2 -gt $row.fold_bounds.x1))) {throw 'A native row displays incorrect fold boundary, collapse, hidden count or marker allocation.'}
        $labels=@($row.labels|Where-Object {!($_.text -cin @('>','v') -and $_.bounds.x1 -ge $row.bounds.x1 -and $_.bounds.x2 -le $g.columns[0].bounds.x2)}|Sort-Object {$_.bounds.x1})
        $parts=$Events[$row.index].Split(',',10)
        if($labels.Count -ne $titles.Count -or $labels[0].text -cne [string]($row.index+1) -or $labels[1].text -cne $parts[0].Split(' ')[1] -or
            $labels[5].text -cne $parts[3] -or $labels[6].text -cne $parts[4] -or $labels[-1].text -cne $parts[9]) {throw 'A native row lost its ordered content cells or their independent source values.'}
        if($titles.Count -eq 12) {
            $margin=@(foreach($i in 5,6,7){$value=[int]$parts[$i];if($value){[string]$value}else{''}})
            if($labels[7].text -cne $parts[8] -or $labels[8].text -cne $margin[0] -or $labels[9].text -cne $margin[1] -or $labels[10].text -cne $margin[2]) {throw 'Effect and margins do not match their independent ASS fields.'}
        }
    }
    foreach($command in 'create','toggle','expand','collapse','clear','expand/all','collapse/all','clear/all') {
        $state=$g.fold_commands.('grid/fold/'+$command);Folding-RequireField $state 'exists' ([bool]);Folding-RequireField $state 'enabled' ([bool])
        if(!$state.exists) {throw ('Real editor dispatcher lacks fold command: '+$command)}
    }
    return $Sample
}
function Folding-Wait([string]$Id,[scriptblock]$Predicate={param($s) $true}) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        $sample=Grid-Observe $Id;$s=$sample.state
        if($s.document.loading -or !$s.grid.folding -or !$s.ass.events -or !(& $Predicate $s)) {continue}
        $active=$s.document.active_row
        if($active -lt 0 -or $active -ge $s.ass.events.Count) {throw 'Settled folding document has no active source row.'}
        $parts=$s.ass.events[$active].Split(',',10);$body=$parts[9] -creplace '^\{(?:=\d+)+\}','';$fields=$s.grid.fields
        if(!$fields.body.enabled -or !$fields.actor.enabled -or !$fields.style.enabled -or !$fields.end.enabled -or
            $fields.body.text -cne $body -or $fields.actor.text -cne $parts[4] -or $fields.style.text -cne $parts[3]) {continue}
        $main=Entry-Window $sample.tree
        $native=@(Grid-NativeBodies $sample $body)
        if($native.Count -gt 1) {throw 'Settled folding document has multiple native body editors for one active source.'}
        if($native.Count -eq 1) {return $sample}
    } while($deadline.Elapsed.TotalSeconds -lt 20)
    throw ('Folding document and native editor did not settle within twenty seconds: '+$Id)
}
function Folding-ActiveVisible($Sample,[int]$Source) {
    $rows=@($Sample.state.grid.rows|Where-Object index -EQ $Source);$v=$Sample.state.grid.viewport
    if($rows.Count -ne 1 -or !$rows[0].selected) {throw 'Scrolled native viewport does not realize the selected active source row exactly once.'}
    $b=$rows[0].bounds
    if($b.x2 -le $b.x1 -or $b.y2 -le $b.y1 -or $b.x1 -lt $v.x1 -or $b.y1 -lt $v.y1 -or $b.x2 -gt $v.x2 -or $b.y2 -gt $v.y2) {throw 'Native navigation left the selected active row outside the complete actual viewport.'}
}
function Folding-Select($Sample,[int]$First,[int]$Last=$First) {
    Grid-Focus $Sample $First
    if($Last -ne $First) {
        $target=Grid-Observe 'range-target';$rows=@($target.state.grid.rows|Where-Object index -EQ $Last)
        if($rows.Count -ne 1) {throw 'Range endpoint must be independently visible and realized.'}
        $null=Entry-Request 'IO' $target.state.window_id '!KeyDown:Shift'
        try {Grid-Focus $target $Last} finally {$null=Entry-Request 'IO' $target.state.window_id '!KeyUp:Shift'}
    }
}
function Folding-Key([string]$Command) {
    $keys=@{create='Ctrl+Shift+F1';toggle='Ctrl+Shift+F2';expand='Ctrl+Shift+F3';collapse='Ctrl+Shift+F4';clear='Ctrl+Shift+F5';'expand/all'='Ctrl+Shift+F6';'collapse/all'='Ctrl+Shift+F7';'clear/all'='Ctrl+Shift+F8'}
    if(!$keys.ContainsKey($Command)) {throw 'Unknown folding test command.'}
    Entry-Key $keys[$Command]
    if($Command -notin $result.fold_commands) {$result.fold_commands+= $Command}
}
function Folding-SameBounds($First,$Second) {
    foreach($field in 'x1','y1','x2','y2') {
        Folding-RequireField $First $field ([long]);Folding-RequireField $Second $field ([long])
        if($First.$field -ne $Second.$field) {return $false}
    }
    return $true
}
function Folding-CheckboxReady($Sample,$Target,[bool]$Checked,[string]$Id) {
    $menu=$Sample.state.grid.folding;$native=$menu.menu_native;$reason='ready'
    foreach($field in 'menu_item_present','menu_item_enabled','menu_item_visually_enabled','menu_open','menu_checked') {Folding-RequireField $menu $field ([bool])}
    if(!$menu.menu_open) {$reason='native-popup-not-open'}
    elseif(!$menu.menu_item_present -or !$menu.menu_item_enabled -or !$menu.menu_item_visually_enabled) {$reason='checkbox-not-available'}
    else {
        if($menu.menu_checked -ne $Checked) {throw 'The actual native folding checkbox has an incorrect checked state.'}
        Folding-RequireField $menu 'menu_native' ([pscustomobject])
        foreach($field in 'native_visible','native_enabled') {Folding-RequireField $native $field ([bool])}
        Folding-RequireField $native 'window_id' ([string]);Folding-RequireField $native 'hwnd' ([long]);Folding-RequireField $native 'process_id' ([long])
        if($native.window_id -cne [string]$Target.window.windowId -or $native.hwnd -le 0 -or $native.process_id -ne $session.Process.Id) {$reason='native-window-identity'}
        elseif(!$native.native_visible -or !$native.native_enabled) {$reason='native-window-not-available'}
        elseif(!(Folding-SameBounds $native.logical_client $Target.window.bounds)) {$reason='native-client-versus-controls'}
        elseif(!(Folding-SameBounds $native.root_bounds $Target.window.composition.bounds)) {$reason='native-root-versus-controls'}
        elseif(!(Folding-SameBounds $native.item_bounds $Target.node.bounds)) {$reason='native-item-versus-controls'}
        else {
            foreach($bounds in $native.logical_client,$native.device_client,$native.root_bounds,$native.item_bounds) {
                foreach($field in 'x1','y1','x2','y2') {Folding-RequireField $bounds $field ([long])}
                if($bounds.x2 -le $bounds.x1 -or $bounds.y2 -le $bounds.y1) {$reason='nonpositive-native-allocation';break}
            }
            $client=$native.logical_client;$rootBounds=$native.root_bounds;$item=$native.item_bounds
            if($reason -ceq 'ready' -and ($rootBounds.x1 -lt $client.x1 -or $rootBounds.y1 -lt $client.y1 -or $rootBounds.x2 -gt $client.x2 -or $rootBounds.y2 -gt $client.y2 -or
                $item.x1 -lt $rootBounds.x1 -or $item.y1 -lt $rootBounds.y1 -or $item.x2 -gt $rootBounds.x2 -or $item.y2 -gt $rootBounds.y2)) {$reason='clipped-native-allocation'}
        }
    }
    [ordered]@{id=$Id;sequence=$Sample.state.sequence;process_id=$Sample.state.process_id;controls_window_id=$Target.window.windowId;controls_window=$Target.window.bounds;controls_root=$Target.window.composition.bounds;controls_item=$Target.node.bounds;menu_open=$menu.menu_open;menu_item_present=$menu.menu_item_present;menu_item_enabled=$menu.menu_item_enabled;menu_item_visually_enabled=$menu.menu_item_visually_enabled;menu_native=$native;reason=$reason;ready=($reason -ceq 'ready')}|ConvertTo-Json -Depth 8 -Compress|Add-Content (Join-Path $outputPath 'folding-popup-readiness.jsonl') -Encoding utf8NoBOM
    return $reason -ceq 'ready'
}
function Folding-MenuTarget([string]$Caption,[string]$Id,[string]$Command='',[switch]$MenuBar,[switch]$Checkbox,[nullable[bool]]$Checked=$null) {
    $resolved=@{}
    $tree=Entry-Wait {
        param($tree)
        $sample=$null
        if($Checkbox) {$sample=Grid-Observe ($Id+'-ready');$tree=$sample.tree}
        $windows=if($MenuBar){@($tree.MainWindow)}else{@($tree.Popups)}
        $hits=@(foreach($window in $windows) {Entry-Nodes $window|Where-Object {(Entry-NodeText $_.node) -ceq $Caption}})
        if($hits.Count -gt 1) {throw 'Native folding menu caption is not unique in its intended window surface.'}
        if($hits.Count -ne 1) {return $false}
        $hit=$hits[0];$type=if($MenuBar){'MenuBarButton'}else{'MenuItemButton'};$chain=@($hit.ancestors)+@($hit.node)
        $owners=@($chain|Where-Object control -CEQ $type)
        if($owners.Count -ne 1) {throw 'Folding caption is not owned by exactly one native menu control of the required type.'}
        $owner=$owners[0];$b=$owner.bounds;$w=$hit.window
        if(!(Entry-Visible $owner $w)) {return $false}
        foreach($ancestor in $chain) {
            if([object]::ReferenceEquals($ancestor,$owner)) {break}
            $a=$ancestor.bounds
            if($a.x2 -le $a.x1 -or $a.y2 -le $a.y1 -or $b.x1 -lt $a.x1 -or $b.y1 -lt $a.y1 -or $b.x2 -gt $a.x2 -or $b.y2 -gt $a.y2) {return $false}
        }
        $target=[pscustomobject]@{node=$owner;window=$w}
        if($Checkbox -and !(Folding-CheckboxReady $sample $target $Checked $Id)) {return $false}
        $resolved.target=$target;$resolved.tree=$tree
        if($Checkbox) {$resolved.native=$sample.state.grid.folding.menu_native}
        return $true
    }
    $tree=$resolved.tree
    $target=$resolved.target;$before=$target.node.bounds|ConvertTo-Json -Compress;$popupId=[string]$target.window.windowId
    if($Command) {
        $sample=Grid-Observe ($Id+'-enabled')
        $state=$sample.state.grid.fold_commands.('grid/fold/'+$Command)
        Folding-RequireField $state 'enabled' ([bool]);if(!$state.enabled) {throw 'The actual editor fold command is disabled before native menu input.'}
    }
    Entry-CaptureImage $Id $tree -NativeWindow $target.window
    $capture=[IO.File]::ReadAllText((Join-Path $outputPath ($Id+'-capture.json')))|ConvertFrom-Json
    if($capture.success -isnot [bool] -or !$capture.success -or $capture.window_id -cne $popupId -or $capture.process_id -ne $session.Process.Id) {throw 'Folding menu capture does not identify its exact owned native window.'}
    if($Checkbox -and ($capture.hwnd -ne $resolved.native.hwnd -or $capture.process_id -ne $resolved.native.process_id)) {throw 'The captured folding checkbox native identity differs from its verified readiness observation.'}
    $fresh=Entry-Tree;$windows=if($MenuBar){@($fresh.MainWindow)}else{@($fresh.Popups)};$matched=@($windows|Where-Object windowId -CEQ $popupId)
    if($matched.Count -ne 1) {throw 'Native folding menu window identity changed after geometry verification.'}
    $nodes=@(Entry-Nodes $matched[0]|Where-Object {$_.node.control -ceq $target.node.control -and ($_.node.bounds|ConvertTo-Json -Compress) -ceq $before})
    if($nodes.Count -ne 1) {throw 'Native folding menu control geometry changed after verification.'}
    $captions=@(Entry-Nodes $matched[0]|Where-Object {(Entry-NodeText $_.node) -ceq $Caption})
    if($captions.Count -ne 1) {throw 'Fresh native folding popup no longer contains its unique exact caption.'}
    $freshOwners=@((@($captions[0].ancestors)+@($captions[0].node))|Where-Object control -CEQ $target.node.control)
    if($freshOwners.Count -ne 1 -or ![object]::ReferenceEquals($freshOwners[0],$nodes[0].node)) {throw 'The fresh exact folding caption moved to a different native menu control.'}
    $target=[pscustomobject]@{node=$nodes[0].node;window=$matched[0]};$b=$target.node.bounds
    if(!(Entry-Visible $target.node $target.window)) {throw 'The fresh native menu control escaped its matched popup.'}
    foreach($ancestor in $nodes[0].ancestors) {
        $a=$ancestor.bounds
        if($a.x2 -le $a.x1 -or $a.y2 -le $a.y1 -or $b.x1 -lt $a.x1 -or $b.y1 -lt $a.y1 -or $b.x2 -gt $a.x2 -or $b.y2 -gt $a.y2) {throw 'Fresh native folding control geometry is clipped by an actual ancestor.'}
    }
    $inventory=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
    $native=@($inventory|Where-Object {$_.Handle -eq $capture.hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled})
    if($native.Count -ne 1) {throw 'Folding popup is not one actual enabled visible current-process native window.'}
    $mainHandle=$session.ValidateEntryWindow([string]$fresh.MainWindow.windowId)
    if([string]$fresh.MainWindow.windowId -cne $script:gridIdentity.window -or $mainHandle -ne $script:gridIdentity.hwnd) {throw 'Folding popup ownership proof lost the original validated main window.'}
    $owners=@();$visited=@{};$current=$native[0]
    while($true) {
        if($owners.Count -ge $inventory.Count -or $visited.ContainsKey([string]$current.Handle)) {throw 'Native folding popup ownership contains a cycle or exceeds the bounded native inventory.'}
        $visited[[string]$current.Handle]=$true;$owners+=$current
        if($current.Handle -eq $mainHandle) {if(!$current.Enabled) {throw 'The native folding menu main owner is disabled.'};break}
        $parents=@($inventory|Where-Object {$_.Handle -eq $current.Owner -and $_.ProcessId -eq $session.Process.Id -and $_.Visible})
        if($parents.Count -ne 1) {throw 'Native folding popup owner chain does not reach one visible current-process parent.'}
        $current=$parents[0]
    }
    $client=$session.OwnedClientBounds([long]$capture.hwnd);$dpi=$session.OwnedWindowDpi([long]$capture.hwnd)
    if($capture.client_width -ne $client.Right-$client.Left -or $capture.client_height -ne $client.Bottom-$client.Top -or
        $b.x1 -lt 0 -or $b.y1 -lt 0 -or $b.x2*$dpi -gt $capture.client_width*96 -or $b.y2*$dpi -gt $capture.client_height*96) {throw 'The complete actual menu control is not contained by its matched current native client.'}
    [ordered]@{caption=$Caption;window_id=$popupId;hwnd=$capture.hwnd;process_id=$capture.process_id;control=$target.node.control;bounds=$b;popup_bounds=$target.window.bounds;native_client=$client;dpi=$dpi;command=$Command;native_enabled=$native[0].Enabled;native_visible=$native[0].Visible;owner_chain=$owners}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath ($Id+'-target.json')) -Encoding utf8NoBOM
    return $target
}
function Folding-MenuToggle {
    Entry-ClickTarget (Folding-MenuTarget 'Subtitle' 'fold-menu-bar' -MenuBar)
    Entry-ClickTarget (Folding-MenuTarget 'Fold Groups' 'fold-menu-parent') -Hover
    $captions=@('Create Fold Group','Toggle Fold Group','Expand Fold Group','Collapse Fold Group','Clear Fold Group','Expand All Fold Groups','Collapse All Fold Groups','Clear All Fold Groups')
    $tree=Entry-Wait {param($t) @(foreach($p in $t.Popups) {Entry-Nodes $p|Where-Object {(Entry-NodeText $_.node) -cin $captions}}).Count -eq 8}
    $items=@(foreach($p in $tree.Popups) {Entry-Nodes $p|Where-Object {(Entry-NodeText $_.node) -cin $captions}})|Sort-Object {$_.node.bounds.y1}
    if((@($items|ForEach-Object {Entry-NodeText $_.node}) -join ',') -cne ($captions -join ',') -or @($items|Where-Object {!(Entry-Visible $_.node $_.window)}).Count) {throw 'Native Fold Groups submenu changed its reference tool order or presents clipped input targets.'}
    Entry-ClickTarget (Folding-MenuTarget 'Toggle Fold Group' 'fold-command-menu' -Command 'toggle')
    $result.fold_commands+='toggle'
}
function Folding-Gutter($Sample,[int]$Source) {
    $rows=@($Sample.state.grid.rows|Where-Object index -EQ $Source)
    if($rows.Count -ne 1 -or !$rows[0].fold_start) {throw 'Native gutter input requires exactly one realized fold-start row.'}
    $b=$rows[0].fold_bounds;$v=$Sample.state.grid.viewport
    if($b.x1 -lt $v.x1 -or $b.y1 -lt $v.y1 -or $b.x2 -gt $v.x2 -or $b.y2 -gt $v.y2) {throw 'Native fold marker is clipped by the actual grid viewport.'}
    Entry-ClickTarget (Grid-Target $Sample $b)
}
function Folding-FirstColumnReady($State,[string]$Id) {
    $first=$State.grid.columns[0];$header=$first.bounds;$splitter=$first.splitter;$owner=$State.grid.bounds;$viewport=$State.grid.viewport;$client=$State.video.native_client_bounds
    $ready=$first.width -gt 0 -and $header.x2-$header.x1 -eq $first.width -and $header.y2 -gt $header.y1 -and
        $splitter.x2 -gt $splitter.x1 -and $splitter.y2 -gt $splitter.y1 -and $splitter.x1 -eq $header.x2
    if($first.manual -and $first.width -ne 32+$State.grid.folding.gutter_width) {$ready=$false}
    foreach($bounds in $header,$splitter) {
        if($bounds.x1 -lt $owner.x1 -or $bounds.y1 -lt $owner.y1 -or $bounds.x2 -gt $owner.x2 -or $bounds.y2 -gt $owner.y2 -or
            $bounds.x1 -lt $viewport.x1 -or $bounds.y1 -lt $viewport.y1 -or $bounds.x2 -gt $viewport.x2 -or $bounds.y2 -gt $viewport.y2 -or
            $bounds.x1 -lt $client.x1 -or $bounds.y1 -lt $client.y1 -or $bounds.x2 -gt $client.x2 -or $bounds.y2 -gt $client.y2) {$ready=$false}
    }
    [ordered]@{id=$Id;sequence=$State.sequence;manual=$first.manual;model_width=$first.width;gutter_width=$State.grid.folding.gutter_width;header=$header;splitter=$splitter;grid_bounds=$owner;viewport=$viewport;native_client=$client;ready=$ready}|ConvertTo-Json -Depth 5 -Compress|Add-Content (Join-Path $outputPath 'folding-first-column-readiness.jsonl') -Encoding utf8NoBOM
    return $ready
}
function Folding-MinimizeFirstColumn($Before) {
    $column=$Before.state.grid.columns[0];$point=Entry-Point (Grid-Target $Before $column.splitter);$finish=@(($column.bounds.x1+1),$point[1])
    $null=Entry-Request 'IO' $Before.state.window_id ('!MouseMove:'+($point -join ','));$null=Entry-Request 'IO' $Before.state.window_id ('!LeftDown:'+($point -join ','));$null=Entry-Request 'IO' $Before.state.window_id ('!MouseMove:'+($finish -join ','));$null=Entry-Request 'IO' $Before.state.window_id ('!LeftUp:'+($finish -join ','))
    $after=Folding-Wait 'first-column-native-minimum' {param($s) $s.grid.columns[0].manual -and $s.grid.columns[0].width -eq 52 -and $s.grid.folding.gutter_width -eq 20 -and (Folding-FirstColumnReady $s 'minimum')}
    Grid-PreserveEditor $after $Before
    if($after.state.grid.columns[0].width-$after.state.grid.folding.gutter_width -ne 32) {throw 'Native first-column minimum does not retain its exact content allocation.'}
    return $after
}
function Folding-DraftPreserved($After,$Before) {
    if($After.state.document.revision -ne $Before.state.document.revision+1 -or !$After.state.document.draft -or !$After.state.document.modified -or
        $After.state.document.active_row -ne $Before.state.document.active_row -or
        ($After.state.document.selected_rows -join ',') -cne ($Before.state.document.selected_rows -join ',') -or
        ($After.state.document.bookmark|ConvertTo-Json -Compress) -cne ($Before.state.document.bookmark|ConvertTo-Json -Compress) -or
        $After.state.grid.anchor_row -ne $Before.state.grid.anchor_row) {throw 'A fold elsewhere lost the pending draft, source bookmark, selection or single-commit history boundary.'}
    foreach($field in 'body','actor','style','end') {
        if($After.state.grid.fields.$field.text -cne $Before.state.grid.fields.$field.text -or !$After.state.grid.fields.$field.enabled) {throw ('A fold elsewhere replaced the live pending editor field: '+$field)}
    }
}
function Folding-History([string]$Id,[string]$Key,$Events,$Groups,[int[]]$UnrelatedRows,[int]$Active,[int[]]$Selected,[int]$Anchor,[bool]$Show,[int[]]$Ids=$null) {
    $before=Grid-Observe ($Id+'-before');Entry-Key $Key
    $sample=Folding-Wait $Id {param($s) $s.document.revision -eq $before.state.document.revision+1}
    return Folding-Check $sample $Events $Groups $UnrelatedRows $Active $Selected $Anchor $Show $Ids
}
function Folding-InlineStringDecode([string]$Value) {
    $utf8=[Text.UTF8Encoding]::new($false,$true);$bytes=$utf8.GetBytes($Value);$decoded=[Collections.Generic.List[byte]]::new()
    for($i=0;$i -lt $bytes.Length;$i++) {
        [byte]$hex=0
        if($bytes[$i] -eq 0x23 -and $i+2 -lt $bytes.Length -and
            [byte]::TryParse([Text.Encoding]::ASCII.GetString($bytes,$i+1,2),[Globalization.NumberStyles]::AllowHexSpecifier,[Globalization.CultureInfo]::InvariantCulture,[ref]$hex)) {
            $decoded.Add($hex);$i+=2
        } else {$decoded.Add($bytes[$i])}
    }
    return $utf8.GetString($decoded.ToArray())
}
function Folding-Disk([string]$Path,$Events,$Groups,[int[]]$UnrelatedRows,[string]$Id) {
    $raw=[Text.UTF8Encoding]::new($false,$true).GetString([IO.File]::ReadAllBytes($Path)).TrimStart([char]0xfeff);$lines=$raw -split '\r?\n'
    $extra=@(foreach($line in $lines) {if($line -cmatch '^Data: (\d+),([^,]+),e(.*)$') {[pscustomobject]@{id=[long]$Matches[1];key=(Folding-InlineStringDecode $Matches[2]);value=(Folding-InlineStringDecode $Matches[3])}}})
    $info=@();$section='';$attachments=@();$attachment=$null
    foreach($line in $lines) {
        if($line -match '^\[') {$section=$line}
        elseif($section -ceq '[Script Info]' -and $line -match '^[^;\s][^:]*:') {$info+=$line}
        elseif($section -cin @('[Fonts]','[Graphics]') -and $line) {
            if($line -match '^(fontname|filename):') {if($null -ne $attachment) {$attachments+=$attachment};$attachment=$line+"`r`n"}
            else {$attachment+=$line+"`r`n"}
        }
    }
    if($null -ne $attachment) {$attachments+=$attachment}
    $fake=[pscustomobject]@{state=[pscustomobject]@{ass=[pscustomobject]@{events=@($lines|Where-Object {$_ -match '^(Dialogue|Comment):'});styles=@($lines|Where-Object {$_ -match '^Style:'});info=$info;row_ids=@();extradata=$extra;attachments=$attachments}}}
    Folding-Content $fake $Events $Groups $UnrelatedRows
    $hash=(Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash
    [ordered]@{id=$Id;relative_path=[IO.Path]::GetRelativePath($outputPath,$Path);sha256=$hash;events=$Events.Count;groups=$Groups.Count;attachments=$attachments.Count}|ConvertTo-Json|Set-Content (Join-Path $outputPath ($Id+'-disk.json')) -Encoding utf8NoBOM
    return $hash
}
function Folding-Visibility($Before,[bool]$Show) {
    $target=Grid-Target $Before $Before.state.grid.columns[0].bounds;$point=Entry-Point $target
    $null=Entry-Request 'IO' $target.window.windowId ("!RightClick:"+$point[0]+','+$point[1])
    Entry-ClickTarget (Folding-MenuTarget 'Folding column' ('fold-visibility-'+$script:gridSequence) -Checkbox -Checked (!$Show))
    $after=Folding-Wait 'gutter-visibility' {param($s) $s.grid.folding.show_column -eq $Show -and (Folding-FirstColumnReady $s 'visibility')}
    Grid-PreserveEditor $after $Before
    return $after
}
function Folding-Column($Before,[string]$Title,[int]$Logical,[bool]$Show) {
    $target=Grid-Target $Before $Before.state.grid.columns[0].bounds;$point=Entry-Point $target
    $null=Entry-Request 'IO' $target.window.windowId ("!RightClick:"+$point[0]+','+$point[1])
    $caption=if($Show){'    '+$Title}else{'✓  '+$Title}
    Entry-ClickTarget (Folding-MenuTarget $caption ('column-visibility-'+$script:gridSequence))
    $after=Grid-Wait 'column-visibility' {param($s) $s.grid.column_visibility.Count -eq 12 -and $s.grid.column_visibility[$Logical] -eq $Show -and $s.grid.columns.Count -eq $(if($Show){12}else{11})}
    Grid-PreserveEditor $after $Before
    if($after.state.grid.first_visible_row -ne $Before.state.grid.first_visible_row -or @($after.state.grid.columns|Where-Object logical_index -EQ $Logical).Count -ne $(if($Show){1}else{0})) {throw 'Column visibility changed the source anchor or retained a hidden native input column.'}
    return $after
}
function Entry-Scenario {
    $result.fold_commands=@()
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Subtitle=@{Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $keys=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'edit/undo'=@('Ctrl-Z');'edit/redo'=@('Ctrl-Y');'edit/line/duplicate'=@('Ctrl-D');'grid/move/down'=@('Alt-Down');'edit/line/delete'=@('Delete');'gacui/edit/discard'=@('Alt-D')}
    $commands=@('create','toggle','expand','collapse','clear','expand/all','collapse/all','clear/all')
    for($i=0;$i -lt $commands.Count;$i++) {$keys['grid/fold/'+$commands[$i]]=@('Ctrl-Shift-F'+($i+1))}
    @{Default=$keys}|ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-visual-workflow.ass.in'))
    $header=(@($template -split '\r?\n'|Where-Object {$_ -notmatch '^(Dialogue|Comment):'}) -join "`n").TrimEnd()
    $script:foldingStyles=@($header -split '\r?\n'|Where-Object {$_ -match '^Style:'})
    $script:foldingInfo=@(($header -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -match '^[^\[;\s][^:]*:'})
    $script:foldingAttachments=@("filename: folding-payload.bin`r`n!!!!`r`n")
    $events=@(for($i=0;$i -lt 64;$i++) {$(if($i -eq 4){'Comment: '}else{'Dialogue: '})+($i%3)+',0:00:01.00,0:00:03.00,Default,Actor '+$i+',11,12,13,fx'+$i+',{\i1}Fold row '+$i.ToString('D2')+' café 😀'})
    $marked=@($events)
    foreach($pair in @(@(2,'{=0=1}'),@(5,'{=2}'),@(8,'{=3}'),@(10,'{=4}'))) {$parts=$marked[$pair[0]].Split(',',10);$parts[9]=$pair[1]+$parts[9];$marked[$pair[0]]=$parts -join ','}
    $extra="[Aegisub Extradata]`nData: 0,folding-workflow/unrelated,eretained payload Ω`nData: 1,_aegi_folddata,e0;1;101`nData: 2,_aegi_folddata,e1;1;101`nData: 3,_aegi_folddata,e0;0;202`nData: 4,_aegi_folddata,e1;0;202"
    $path=Join-Path $outputPath 'folded-source Ω.ass';$other=Join-Path $outputPath 'ordinary-source.ass'
    [IO.File]::WriteAllText($path,$header+"`n"+($marked -join "`n")+"`n[Graphics]`nfilename: folding-payload.bin`n!!!!`n"+$extra+"`n")
    $otherEvents=@($events[0],$events[1],$events[-1]);[IO.File]::WriteAllText($other,$header+"`n"+($otherEvents -join "`n")+"`n[Graphics]`nfilename: folding-payload.bin`n!!!!`n[Aegisub Extradata]`nData: 0,folding-workflow/unrelated,eretained payload Ω`n")
    $groups=@((Folding-Group '101' 2 5 $true),(Folding-Group '202' 8 10 $false));$original=@($events)
    $inputHash=Folding-Disk $path $events $groups @(2) 'initial-fixture'
    $null=Entry-Start 'folding-first';$session.Resize(1920,1000);Entry-Picker $path
    $initial=Folding-Wait 'initial' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq $events.Count}
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id};$ids=@($initial.state.ass.row_ids)
    $null=Folding-Check $initial $events $groups @(2) 0 @(0) 0 $true $ids
    if($initial.state.document.modified -or $initial.state.document.can_undo -or $initial.state.document.can_redo) {throw 'Persisted folded document did not start with clean history.'}
    if($initial.state.grid.visible_rows -ge $initial.state.grid.total_rows -or $initial.state.grid.realized_rows -ge $initial.state.grid.total_rows) {throw 'Long folding fixture does not exercise a bounded native viewport.'}
    Entry-Evidence 'EntryFoldingPersistedSourceDisplayIdentityAndCompleteAss' $initial.tree -Image
    Grid-Focus $initial 0;Entry-Key 'End';$bottom=Folding-Wait 'scroll-to-source-end' {param($s) $s.document.active_row -eq $events.Count-1 -and $s.grid.first_visible_row -gt 0}
    $null=Folding-Check $bottom $events $groups @(2) ($events.Count-1) @(($events.Count-1)) ($events.Count-1) $true $ids
    Folding-ActiveVisible $bottom ($events.Count-1)
    Entry-Key 'Home';$atTop=Folding-Wait 'scroll-return-home' {param($s) $s.document.active_row -eq 0 -and $s.grid.first_visible_row -eq 0}
    $rows=@($atTop.state.grid.rows|Sort-Object display_index);$rowHeight=$rows[1].bounds.y1-$rows[0].bounds.y1
    if($rowHeight -le 0 -or $atTop.state.grid.view_height -le 0) {throw 'Native page navigation requires actual positive row and viewport geometry.'}
    $pageDisplay=[Math]::Min([Math]::Max(1,[int][Math]::Floor($atTop.state.grid.view_height/$rowHeight)),$atTop.state.grid.total_rows-1);$pageSource=(Folding-Visible $events.Count $groups)[$pageDisplay]
    Entry-Key 'PageDown';$page=Folding-Wait 'native-page-down' {param($s) $s.document.active_row -eq $pageSource -and $s.grid.first_visible_row -gt 0}
    $null=Folding-Check $page $events $groups @(2) $pageSource @($pageSource) $pageSource $true $ids
    Folding-ActiveVisible $page $pageSource
    Entry-Key 'Home';$atTop=Folding-Wait 'page-return-home' {param($s) $s.document.active_row -eq 0 -and $s.grid.first_visible_row -eq 0}
    $null=Folding-Check $atTop $events $groups @(2) 0 @(0) 0 $true $ids
    Grid-Focus $atTop 2;Entry-Key 'Down';$nav=Folding-Wait 'skip-hidden-down' {param($s) $s.document.active_row -eq 6}
    $null=Folding-Check $nav $events $groups @(2) 6 @(6) 6 $true $ids
    Entry-Key 'Up';$nav=Folding-Wait 'skip-hidden-up' {param($s) $s.document.active_row -eq 2}
    Entry-Key 'Home';Entry-Key 'Shift+Down';Entry-Key 'Shift+Down';Entry-Key 'Shift+Down';$nav=Folding-Wait 'hidden-source-range' {param($s) $s.document.active_row -eq 6}
    $null=Folding-Check $nav $events $groups @(2) 6 @(0,1,2,3,4,5,6) 0 $true $ids
    if($nav.state.document.committed_revision -ne $initial.state.document.committed_revision -or $nav.state.document.modified -or
        $nav.state.document.can_undo -or $nav.state.document.can_redo) {throw 'Display navigation or source range selection created committed document history.'}
    Entry-Evidence 'EntryFoldingNativeNavigationAndHiddenSourceRangeSelection' $nav.tree
    Folding-Select $nav 0 1;Folding-Key 'create';$created=Folding-Wait 'create' {param($s) $s.grid.folding.groups.Count -eq 3}
    $newId=[string]$created.state.grid.folding.groups[0].id
    if($newId -notmatch '^[1-9]\d*$' -or $newId -in @('101','202')) {throw 'Created fold did not allocate a fresh positive group ID.'}
    $createdGroups=@((Folding-Group $newId 0 1 $true))+$groups
    $null=Folding-Check $created $events $createdGroups @(2) 0 @(0,1) 0 $true $ids
    $null=Folding-History 'create-undo' 'Ctrl+Z' $events $groups @(2) 1 @(0,1) 1 $true $ids
    $created=Folding-History 'create-redo' 'Ctrl+Y' $events $createdGroups @(2) 0 @(0,1) 0 $true $ids
    Folding-MenuToggle;$expanded=Folding-Wait 'toggle-expanded' {param($s) !$s.grid.folding.groups[0].collapsed};$expandedGroups=@((Folding-Group $newId 0 1 $false))+$groups
    $null=Folding-Check $expanded $events $expandedGroups @(2) 0 @(0,1) 0 $true $ids
    Folding-Key 'expand';$noop=Grid-Observe 'already-expanded-noop'
    if(($noop.state.document|ConvertTo-Json -Depth 8 -Compress) -cne ($expanded.state.document|ConvertTo-Json -Depth 8 -Compress) -or ($noop.state.ass|ConvertTo-Json -Depth 12 -Compress) -cne ($expanded.state.ass|ConvertTo-Json -Depth 12 -Compress)) {throw 'Expanding an expanded group created history or changed content.'}
    Folding-Key 'collapse';$collapsed=Folding-Wait 'collapsed' {param($s) $s.grid.folding.groups[0].collapsed};$null=Folding-Check $collapsed $events $createdGroups @(2) 0 @(0,1) 0 $true $ids
    Entry-Evidence 'EntryFoldingCreateToggleExpandCollapseAndHistory' $collapsed.tree
    Folding-Key 'clear';$cleared=Folding-Wait 'clear-created' {param($s) $s.grid.folding.groups.Count -eq 2};$null=Folding-Check $cleared $events $groups @(2) 0 @(0,1) 0 $true $ids
    Folding-Key 'expand/all';$allExpanded=@((Folding-Group '101' 2 5 $false),(Folding-Group '202' 8 10 $false));$all=Folding-Wait 'expand-all' {param($s) $s.grid.total_rows -eq $events.Count};$null=Folding-Check $all $events $allExpanded @(2) 0 @(0,1) 0 $true $ids
    Folding-Key 'collapse/all';$allCollapsed=@((Folding-Group '101' 2 5 $true),(Folding-Group '202' 8 10 $true));$all=Folding-Wait 'collapse-all' {param($s) $s.grid.total_rows -eq $events.Count-5};$null=Folding-Check $all $events $allCollapsed @(2) 0 @(0,1) 0 $true $ids
    Folding-Key 'clear/all';$all=Folding-Wait 'clear-all' {param($s) $s.grid.folding.groups.Count -eq 0};$null=Folding-Check $all $events @() @(2) 0 @(0,1) 0 $true $ids
    $null=Folding-History 'clear-all-undo' 'Ctrl+Z' $events $allCollapsed @(2) 0 @(0,1) 0 $true $ids
    $null=Folding-History 'collapse-all-undo' 'Ctrl+Z' $events $allExpanded @(2) 0 @(0,1) 0 $true $ids
    $restored=Folding-History 'expand-all-undo' 'Ctrl+Z' $events $groups @(2) 0 @(0,1) 0 $true $ids
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $inputHash) {throw 'Fold commands or history wrote the ASS before normal Save.'}
    Entry-Evidence 'EntryFoldingAllCommandsPreserveCompleteSourceContent' $restored.tree -Image
    Folding-Select $restored 2;$beforeGutter=Grid-Observe 'before-gutter';Folding-Gutter $beforeGutter 2
    $gutter=Folding-Wait 'native-gutter-expanded' {param($s) $s.grid.total_rows -eq $events.Count};$null=Folding-Check $gutter $events $allExpanded @(2) 2 @(2) 2 $true $ids
    $null=Folding-History 'gutter-undo' 'Ctrl+Z' $events $groups @(2) 2 @(2) 2 $true $ids
    $gutter=Folding-History 'gutter-redo' 'Ctrl+Y' $events $allExpanded @(2) 2 @(2) 2 $true $ids
    $gutter=Folding-History 'gutter-restored' 'Ctrl+Z' $events $groups @(2) 2 @(2) 2 $true $ids
    Entry-Evidence 'EntryFoldingNativeGutterClickAndUndoRedo' $gutter.tree -Image
    Folding-Key 'expand';$expanded=Folding-Wait 'select-whole-expanded-group' {param($s) $s.grid.total_rows -eq $events.Count}
    Folding-Select $expanded 2 5;Folding-Key 'collapse';$whole=Folding-Wait 'whole-group-selected' {param($s) $s.grid.total_rows -eq $events.Count-3}
    $null=Folding-Check $whole $events $groups @(2) 2 @(2,3,4,5) 2 $true $ids
    Entry-Key 'Ctrl+D';$duplicate=Folding-Wait 'duplicate-whole-group' {param($s) $s.grid.total_source_rows -eq $events.Count+4}
    $duplicateEvents=@($events[0..5]) + @($events[2..5]) + @($events[6..($events.Count-1)]);$duplicateIds=@($duplicate.state.ass.row_ids)
    if($duplicateIds.Count -ne $events.Count+4 -or @($duplicateIds|Sort-Object -Unique).Count -ne $events.Count+4 -or
        (@($duplicateIds[6..9]|Where-Object {$_ -in $ids}).Count) -or
        (@($duplicateIds[0..5]) + @($duplicateIds[10..($duplicateIds.Count-1)]) -join ',') -cne ($ids -join ',')) {throw 'Whole-fold duplication reused a dialogue ID or replaced source identities.'}
    $copyId=[string]$duplicate.state.grid.folding.groups[1].id
    if($copyId -notmatch '^[1-9]\d*$' -or $copyId -in @('101','202')) {throw 'Whole-fold duplication reused a persisted fold ID.'}
    $duplicateGroups=@((Folding-Group '101' 2 5 $true),(Folding-Group $copyId 6 9 $true),(Folding-Group '202' 12 14 $false))
    $null=Folding-Check $duplicate $duplicateEvents $duplicateGroups @(2,6) 6 @(6,7,8,9) 6 $true $duplicateIds
    $null=Folding-History 'duplicate-undo' 'Ctrl+Z' $events $groups @(2) 2 @(2,3,4,5) 2 $true $ids
    $duplicate=Folding-History 'duplicate-redo' 'Ctrl+Y' $duplicateEvents $duplicateGroups @(2,6) 6 @(6,7,8,9) 6 $true $duplicateIds
    Entry-Evidence 'EntryFoldingWholeGroupDuplicatePreservesIndependentMetadata' $duplicate.tree
    Entry-Key 'Alt+Down';$move=Folding-Wait 'move-whole-group' {param($s) $s.grid.folding.groups[1].start -eq 7}
    $moveEvents=@($duplicateEvents[0..5]) + @($duplicateEvents[10]) + @($duplicateEvents[6..9]) + @($duplicateEvents[11..($duplicateEvents.Count-1)])
    $moveIds=@($duplicateIds[0..5]) + @($duplicateIds[10]) + @($duplicateIds[6..9]) + @($duplicateIds[11..($duplicateIds.Count-1)])
    $moveGroups=@((Folding-Group '101' 2 5 $true),(Folding-Group $copyId 7 10 $true),(Folding-Group '202' 12 14 $false))
    $null=Folding-Check $move $moveEvents $moveGroups @(2,7) 7 @(7,8,9,10) 7 $true $moveIds
    $null=Folding-History 'move-undo' 'Ctrl+Z' $duplicateEvents $duplicateGroups @(2,6) 6 @(6,7,8,9) 6 $true $duplicateIds
    $move=Folding-History 'move-redo' 'Ctrl+Y' $moveEvents $moveGroups @(2,7) 7 @(7,8,9,10) 7 $true $moveIds
    Folding-Select $move 7;Entry-Key 'Delete';$deleted=Folding-Wait 'delete-fold-boundary' {param($s) $s.grid.total_source_rows -eq $events.Count+3}
    $deleteEvents=@($moveEvents[0..6]) + @($moveEvents[8..($moveEvents.Count-1)]);$deleteIds=@($moveIds[0..6]) + @($moveIds[8..($moveIds.Count-1)]);$deleteGroups=@((Folding-Group '101' 2 5 $true),(Folding-Group '202' 11 13 $false))
    $null=Folding-Check $deleted $deleteEvents $deleteGroups @(2) 7 @(7) 7 $true $deleteIds
    $null=Folding-History 'boundary-delete-undo' 'Ctrl+Z' $moveEvents $moveGroups @(2,7) 7 @(7) 7 $true $moveIds
    $null=Folding-History 'boundary-delete-redo' 'Ctrl+Y' $deleteEvents $deleteGroups @(2) 7 @(7) 7 $true $deleteIds
    $null=Folding-History 'boundary-delete-restore' 'Ctrl+Z' $moveEvents $moveGroups @(2,7) 7 @(7) 7 $true $moveIds
    $null=Folding-History 'whole-move-restore' 'Ctrl+Z' $duplicateEvents $duplicateGroups @(2,6) 6 @(6,7,8,9) 6 $true $duplicateIds
    $restored=Folding-History 'whole-duplicate-restore' 'Ctrl+Z' $events $groups @(2) 2 @(2,3,4,5) 2 $true $ids
    Entry-Evidence 'EntryFoldingWholeGroupMoveAndBoundaryDeleteUndoRedo' $restored.tree -Image
    Folding-Select $restored 0;$edit=Grid-Observe 'before-visibility-edit';$body=$events[0].Split(',',10)[9]
    Entry-ClickTarget (Grid-Field $edit 'body');Entry-Key 'Ctrl+End';$null=Entry-Request 'IO' $edit.state.window_id '!Type: Ж😀'
    Grid-EditEvent $events 0 9 ($body+' Ж😀');$edited=Folding-Wait 'visibility-dirty-body' {param($s) $s.grid.fields.body.text -ceq ($body+' Ж😀')}
    Entry-TypeTarget (Grid-Field $edited 'end') '0:00:02.87';$draft=Folding-Wait 'visibility-pending-timing' {param($s) $s.document.draft}
    Folding-Gutter $draft 8;$draftFolded=Folding-Wait 'pending-draft-fold-elsewhere' {param($s) $s.grid.folding.groups[1].collapsed};Folding-DraftPreserved $draftFolded $draft
    $null=Folding-Check $draftFolded $events $allCollapsed @(2) 0 @(0) 0 $true $ids
    Folding-Gutter $draftFolded 8;$draftRestored=Folding-Wait 'pending-draft-unfold-elsewhere' {param($s) !$s.grid.folding.groups[1].collapsed};Folding-DraftPreserved $draftRestored $draftFolded
    $null=Folding-Check $draftRestored $events $groups @(2) 0 @(0) 0 $true $ids
    $minimum=Folding-MinimizeFirstColumn $draftRestored;$minimumWidth=$minimum.state.grid.columns[0].width;$gutterWidth=$minimum.state.grid.folding.gutter_width
    for($round=0;$round -lt 2;$round++) {
        $hidden=Folding-Visibility $minimum $false;$null=Folding-Check $hidden $events $groups @(2) 0 @(0) 0 $false $ids
        if(!$hidden.state.grid.columns[0].manual -or $hidden.state.grid.columns[0].width -ne $minimumWidth-$gutterWidth) {throw 'Hiding the gutter changed the native minimum manual content width.'}
        $minimum=Folding-Visibility $hidden $true;$null=Folding-Check $minimum $events $groups @(2) 0 @(0) 0 $true $ids
        if(!$minimum.state.grid.columns[0].manual -or $minimum.state.grid.columns[0].width -ne $minimumWidth) {throw 'Repeated show/hide accumulated native first-column minimum width drift.'}
    }
    if($minimum.state.grid.columns.Count -eq 12) {
        if($minimum.state.grid.column_visibility.Count -ne 12) {throw 'The twelve-column grid did not publish its visibility state.'}
        $withoutLine=Folding-Column $minimum 'Line' 0 $false
        if($withoutLine.state.grid.columns[0].logical_index -ne 1 -or $withoutLine.state.grid.folding.gutter_width -ne $gutterWidth -or $withoutLine.state.grid.folding.gutter_bounds.x2 -le $withoutLine.state.grid.folding.gutter_bounds.x1) {throw 'Hiding Line lost the native fold gutter on the first visible column.'}
        $minimum=Folding-Column $withoutLine 'Line' 0 $true
        if(!$minimum.state.grid.columns[0].manual -or $minimum.state.grid.columns[0].width -ne $minimumWidth) {throw 'Hiding and restoring Line lost its session width.'}
        Entry-Evidence 'EntryFoldingHiddenLinePreservesGutterAndManualWidth' $minimum.tree -Image
    }
    $hidden=Folding-Visibility $minimum $false;$null=Folding-Check $hidden $events $groups @(2) 0 @(0) 0 $false $ids
    if(!$hidden.state.document.draft -or $hidden.state.grid.fields.end.text -cne '0:00:02.87') {throw 'Hiding the gutter discarded the pending timing draft.'}
    Visual-Bookmark $hidden ($body+' Ж😀') ($body.Length+4) ($body.Length+4)
    Entry-Evidence 'EntryFoldingHeaderVisibilityPreservesDraftSelectionAndHistory' $hidden.tree -Image
    Entry-Key 'Alt+D';$committed=Folding-Wait 'discard-timing-only' {param($s) !$s.document.draft};$null=Folding-Check $committed $events $groups @(2) 0 @(0) 0 $false $ids
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -cne $inputHash) {throw 'Unsaved row operations, visibility or editing wrote the input ASS.'}
    Entry-Key 'Ctrl+S';$saved=Folding-Wait 'normal-save' {param($s) !$s.document.modified};$null=Folding-Check $saved $events $groups @(2) 0 @(0) 0 $false $ids
    $savedHash=Folding-Disk $path $events $groups @(2) 'normal-save'
    if(!$saved.state.document.can_undo -or $saved.state.document.can_redo) {throw 'Normal Save discarded Undo history or revived a superseded Redo branch.'}
    $undoFold=Folding-History 'saved-draft-unfold-undo' 'Ctrl+Z' $events $allCollapsed @(2) 0 @(0) 0 $false $ids
    if(!$undoFold.state.document.modified) {throw 'Undo before the saved metadata-fold checkpoint did not dirty the document.'}
    $null=Folding-History 'saved-draft-fold-undo' 'Ctrl+Z' $events $groups @(2) 0 @(0) 0 $false $ids
    $undo=Folding-History 'saved-body-undo' 'Ctrl+Z' $original $groups @(2) 0 @(0) 0 $false $ids
    Visual-Bookmark $undo $body $body.Length $body.Length
    $saved=Folding-History 'saved-body-redo' 'Ctrl+Y' $events $groups @(2) 0 @(0) 0 $false $ids
    Visual-Bookmark $saved ($body+' Ж😀') ($body.Length+4) ($body.Length+4)
    $null=Folding-History 'saved-draft-fold-redo' 'Ctrl+Y' $events $allCollapsed @(2) 0 @(0) 0 $false $ids
    $saved=Folding-History 'saved-draft-unfold-redo' 'Ctrl+Y' $events $groups @(2) 0 @(0) 0 $false $ids
    if($saved.state.document.modified -or (Folding-Disk $path $events $groups @(2) 'saved-checkpoint') -cne $savedHash) {throw 'Saved history traversal lost the clean checkpoint or changed disk.'}
    Entry-Evidence 'EntryFoldingNormalSavePreservesCompleteAssAndCheckpoint' $saved.tree -Image
    Entry-Picker $other;$ordinary=Folding-Wait 'replace-with-ordinary' {param($s) $s.document.path -ceq $other -and $s.grid.total_source_rows -eq 3}
    $null=Folding-Check $ordinary $otherEvents @() @() 0 @(0) 0 $false
    if($ordinary.state.document.modified -or $ordinary.state.document.can_undo -or $ordinary.state.document.can_redo) {throw 'Ordinary replacement retained folded-document history.'}
    Entry-Picker $path;$reopen=Folding-Wait 'return-to-saved-folded' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq $events.Count}
    $null=Folding-Check $reopen $events $groups @(2) 0 @(0) 0 $false
    if($reopen.state.document.modified -or $reopen.state.document.can_undo -or $reopen.state.document.can_redo) {throw 'Returning to the saved folded source retained stale history.'}
    Entry-Evidence 'EntryFoldingSameProcessReplacementAndReturnRebindCleanly' $reopen.tree -Image
    if($reopen.state.grid.columns.Count -eq 12) {$reopen=Folding-Column $reopen 'Effect' 7 $false}
    Entry-Stop
    if((Entry-Config).Subtitle.Grid.'Show Folding Column' -isnot [bool] -or (Entry-Config).Subtitle.Grid.'Show Folding Column' -ne $false -or
        (Folding-Disk $path $events $groups @(2) 'first-normal-exit') -cne $savedHash) {throw 'First normal exit did not preserve hidden-gutter preference and complete saved ASS.'}
    if($reopen.state.grid.column_visibility.Count -eq 12) {
        $savedColumns=@((Entry-Config).Subtitle.Grid.Column)
        if($savedColumns.Count -ne 12 -or $savedColumns[7].bool -ne $false -or $savedColumns[11].bool -ne $true) {throw 'Normal exit did not persist all twelve logical column positions.'}
    }
    Entry-Evidence 'EntryFoldingFirstProcessNormalExitPersistsVisibility' $reopen.tree
    $script:gridIdentity=$null;$null=Entry-Start 'folding-second';$session.Resize(1920,1000);Entry-Picker $path
    $restart=Folding-Wait 'fresh-process-folded' {param($s) $s.document.path -ceq $path -and $s.grid.total_source_rows -eq $events.Count}
    $script:gridIdentity=@{instance=$restart.state.grid.instance;hwnd=$restart.state.hwnd;window=$restart.state.window_id};$restartIds=@($restart.state.ass.row_ids)
    if($reopen.state.grid.column_visibility.Count -eq 12) {
        if($restart.state.grid.column_visibility.Count -ne 12) {throw 'The restarted grid did not publish its visibility state.'}
        if($restart.state.grid.column_visibility[7] -or @($restart.state.grid.columns|Where-Object logical_index -EQ 7).Count) {throw 'Same-profile restart did not restore the hidden Effect column.'}
        $restart=Folding-Column $restart 'Effect' 7 $true
        Entry-Evidence 'EntryFoldingColumnVisibilityPersistsAcrossRestart' $restart.tree -Image
    }
    $null=Folding-Check $restart $events $groups @(2) 0 @(0) 0 $false $restartIds
    if($restart.state.document.modified -or $restart.state.document.can_undo -or $restart.state.document.can_redo) {throw 'Fresh process did not consume persisted groups with a clean history.'}
    Folding-Select $restart 2;Entry-Key 'Down';$hiddenNav=Folding-Wait 'hidden-gutter-native-navigation' {param($s) $s.document.active_row -eq 6};$null=Folding-Check $hiddenNav $events $groups @(2) 6 @(6) 6 $false $restartIds
    Folding-Select $hiddenNav 0;$restart=Grid-Observe 'hidden-gutter-selection-restored';$null=Folding-Check $restart $events $groups @(2) 0 @(0) 0 $false $restartIds
    Entry-Evidence 'EntryFoldingFreshProcessLoadsHiddenGutterAndPersistedGroups' $restart.tree -Image
    $shown=Folding-Visibility $restart $true;$null=Folding-Check $shown $events $groups @(2) 0 @(0) 0 $true $restartIds
    Folding-Key 'clear/all';$zero=Folding-Wait 'zero-groups' {param($s) $s.grid.folding.groups.Count -eq 0}
    $null=Folding-Check $zero $events @() @(2) 0 @(0) 0 $true $restartIds
    Folding-Select $zero 3;Entry-Key 'Down';$zero=Folding-Wait 'zero-group-native-navigation' {param($s) $s.document.active_row -eq 4};$null=Folding-Check $zero $events @() @(2) 4 @(4) 4 $true $restartIds
    $restored=Folding-History 'restart-clear-all-undo' 'Ctrl+Z' $events $groups @(2) 0 @(0) 0 $true $restartIds
    if($restored.state.document.modified) {throw 'Undoing the only restart edit did not return to its clean saved checkpoint.'}
    Entry-Evidence 'EntryFoldingZeroGroupsRetainColumnsAndNativeInput' $restored.tree -Image
    Folding-Select $restored 0;$before=Grid-Observe 'restart-before-unicode';$oldBody=$events[0].Split(',',10)[9]
    Entry-ClickTarget (Grid-Field $before 'body');Entry-Key 'Ctrl+End';$null=Entry-Request 'IO' $before.state.window_id '!Type: Ω😀'
    $finalEvents=@($events);Grid-EditEvent $finalEvents 0 9 ($oldBody+' Ω😀');$final=Folding-Wait 'restart-unicode' {param($s) $s.document.modified};$null=Folding-Check $final $finalEvents $groups @(2) 0 @(0) 0 $true $restartIds
    Visual-Bookmark $final ($oldBody+' Ω😀') ($oldBody.Length+4) ($oldBody.Length+4)
    $undo=Folding-History 'restart-unicode-undo' 'Ctrl+Z' $events $groups @(2) 0 @(0) 0 $true $restartIds
    Visual-Bookmark $undo $oldBody $oldBody.Length $oldBody.Length
    if($undo.state.document.modified -or $undo.state.document.can_undo -or !$undo.state.document.can_redo) {throw 'Unicode Undo did not reach the fresh-process saved history boundary.'}
    $final=Folding-History 'restart-unicode-redo' 'Ctrl+Y' $finalEvents $groups @(2) 0 @(0) 0 $true $restartIds
    Visual-Bookmark $final ($oldBody+' Ω😀') ($oldBody.Length+4) ($oldBody.Length+4)
    if((Folding-Disk $path $events $groups @(2) 'restart-before-save') -cne $savedHash) {throw 'Restart unsaved Unicode editing changed the saved ASS.'}
    Entry-Key 'Ctrl+S';$final=Folding-Wait 'restart-normal-save' {param($s) !$s.document.modified};$null=Folding-Check $final $finalEvents $groups @(2) 0 @(0) 0 $true $restartIds
    $finalHash=Folding-Disk $path $finalEvents $groups @(2) 'restart-normal-save';Entry-CaptureImage 'restart-final-saved' $final.tree;Entry-Stop
    if((Folding-Disk $path $finalEvents $groups @(2) 'both-normal-exits') -cne $finalHash -or (Entry-Config).Subtitle.Grid.'Show Folding Column' -ne $true) {throw 'Both normal exits failed to preserve the final source and independent visible-gutter preference.'}
    Entry-Evidence 'EntryFoldingRestartUnicodeUndoRedoSaveAndBothNormalExits' $final.tree
}
