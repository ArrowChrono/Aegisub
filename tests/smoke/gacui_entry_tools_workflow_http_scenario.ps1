$script:toolsSequence=0
$script:toolsInputSequence=0
$script:toolsIdentity=$null
$script:toolsBusyCorpusFileCount=24
$script:toolsBusyCorpusDialogueCount=8192

function Tools-Observe([string]$Id) {
    Check-Process
    $main=Entry-Window (Entry-Tree);$script:toolsSequence++
    Entry-SubmitWorkflowObservation $toolsSequence $main.windowId -Grid
    $path=Join-Path $outputPath 'profile/artifacts/workflow.result'
    do {
        Check-Process;$tree=Entry-Tree
        if(Test-Path -LiteralPath $path) {
            $s=(Entry-ReadWorkflowObservation $path)|ConvertFrom-Json -Depth 100
            if($s.sequence -ne $toolsSequence -or !$s.success -or $s.error -or !$s.grid -or !$s.tools -or
                $s.process_id -ne $session.Process.Id -or $s.window_id -cne $main.windowId -or $s.hwnd -ne $session.ValidateEntryWindow($main.windowId)) {throw 'Fresh tools observation failed its sequence/process/native-owner contract.'}
            $s|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ("tools-$toolsSequence-$Id.json")) -Encoding utf8NoBOM
            if($script:toolsIdentity -and ($s.window_id -cne $toolsIdentity.window -or $s.hwnd -ne $toolsIdentity.hwnd -or $s.grid.instance -cne $toolsIdentity.grid)) {throw 'Combined tools workflow replaced the original main native window or editor instance.'}
            if(!$s.tools.clipboard.owned) {throw 'Tools workflow must use the owned clipboard rather than the system clipboard.'}
            return [pscustomobject]@{state=$s;tree=$tree}
        }
        Start-Sleep -Milliseconds 40
    } while($true)
}
function Tools-Wait([string]$Id,[scriptblock]$Condition) {
    do {
        $sample=Tools-Observe $Id
        if(&$Condition $sample.state) {return $sample}
        Start-Sleep -Milliseconds 40
    } while($true)
}
function Tools-Native($Sample,$Window,[long]$ExpectedHwnd=0) {
    if('native_windows' -cnotin $Sample.state.tools.PSObject.Properties.Name) {throw 'Fresh tools observation omitted its actual native-window identity map.'}
    $mapped=@($Sample.state.tools.native_windows|Where-Object window_id -CEQ $Window.windowId)
    if($mapped.Count -ne 1) {throw 'Controls tools window does not identify exactly one actual native-window mapping in this observation.'}
    foreach($field in 'window_id','hwnd','process_id','visible','enabled') {if($field -cnotin $mapped[0].PSObject.Properties.Name) {throw ('Native tools identity mapping omitted a required field: '+$field)}}
    if(($mapped[0].hwnd -isnot [int] -and $mapped[0].hwnd -isnot [long]) -or $mapped[0].hwnd -le 0 -or $mapped[0].process_id -ne $session.Process.Id -or
        $mapped[0].visible -isnot [bool] -or !$mapped[0].visible -or $mapped[0].enabled -isnot [bool] -or !$mapped[0].enabled) {throw 'Mapped tools window is not an actual enabled visible current-process native window.'}
    $hwnd=$session.ValidateOwnedWindow([long]$mapped[0].hwnd)
    if($hwnd -ne $mapped[0].hwnd) {throw 'Owned-desktop validation changed the mapped tools native-window identity.'}
    if($ExpectedHwnd -and $hwnd -ne $ExpectedHwnd) {throw 'Controls/native tools identity differs from the current read-only publication.'}
    $inventory=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
    $native=@($inventory|Where-Object {$_.Handle -eq $hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled})
    if($native.Count -ne 1) {throw 'Tools input requires one visible enabled current-process native window.'}
    $current=$native[0];$visited=@{};$chain=@()
    do {
        if($visited.ContainsKey([string]$current.Handle) -or $chain.Count -ge $inventory.Count) {throw 'Tools native owner chain contains a cycle.'}
        $visited[[string]$current.Handle]=$true;$chain+=$current
        if($current.Handle -eq $Sample.state.hwnd) {break}
        $parents=@($inventory|Where-Object {$_.Handle -eq $current.Owner -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled})
        if($parents.Count -ne 1) {throw 'Modeless tools window does not reach its enabled original native owner.'}
        $current=$parents[0]
    } while($true)
    return [pscustomobject]@{hwnd=$hwnd;mapping=$mapped[0];client=$session.OwnedClientBounds($hwnd);dpi=$session.OwnedWindowDpi($hwnd);owners=$chain}
}
function Tools-Geometry($Sample,$Target,[long]$ExpectedHwnd=0) {
    $proof=Tools-Native $Sample $Target.window $ExpectedHwnd;$b=$Target.node.bounds
    if(!(Entry-Visible $Target.node $Target.window) -or $b.x1 -lt 0 -or $b.y1 -lt 0 -or
        $b.x2*$proof.dpi -gt ($proof.client.Right-$proof.client.Left)*96 -or $b.y2*$proof.dpi -gt ($proof.client.Bottom-$proof.client.Top)*96) {throw 'Complete tools input allocation is outside its actual matched native client.'}
    foreach($ancestor in $Target.ancestors) {
        $a=$ancestor.bounds
        if($a.x2 -le $a.x1 -or $a.y2 -le $a.y1 -or $b.x1 -lt $a.x1 -or $b.y1 -lt $a.y1 -or $b.x2 -gt $a.x2 -or $b.y2 -gt $a.y2) {throw 'Actual tools input target is clipped by its Controls ancestor.'}
    }
    $script:toolsInputSequence++
    [ordered]@{input=$toolsInputSequence;workflow_sequence=$Sample.state.sequence;controls_sequence=$sequence;process_id=$session.Process.Id;window_id=$Target.window.windowId;hwnd=$proof.hwnd;native_mapping=$proof.mapping;control=$Target.node.control;bounds=$b;native_client=$proof.client;dpi=$proof.dpi;owner_chain=$proof.owners}|ConvertTo-Json -Depth 9 -Compress|Add-Content (Join-Path $outputPath 'tools-input-readiness.jsonl') -Encoding utf8NoBOM
    return $Target
}
function Tools-Target($Sample,[string]$Surface,[string]$Name,$Field=$null) {
    $s=$Sample.state.tools.$Surface;$t=if($null -ne $Field){$Field}else{$s.targets.$Name}
    if(!$s.open -or !$t -or !$t.enabled) {throw ('The real tools control is not enabled: '+$Surface+'.'+$Name)}
    $windows=@(@($Sample.tree.MainWindow)+@($Sample.tree.SubWindows)+@($Sample.tree.Popups)|Where-Object windowId -CEQ $s.window_id)
    if($windows.Count -ne 1) {throw 'Observed tool does not have exactly one current Controls window.'}
    foreach($edge in 'x1','y1','x2','y2') {if($edge -cnotin $t.bounds.PSObject.Properties.Name -or ($t.bounds.$edge -isnot [int] -and $t.bounds.$edge -isnot [long])) {throw ('Published native target has no integer bound: '+$edge)}}
    $nodes=@(Entry-Nodes $windows[0]|Where-Object {
        if($_.node.control -cne $t.control) {return $false}
        foreach($edge in 'x1','y1','x2','y2') {
            if($edge -cnotin $_.node.bounds.PSObject.Properties.Name -or ($_.node.bounds.$edge -isnot [int] -and $_.node.bounds.$edge -isnot [long])) {throw ('Actual Controls target has no integer bound: '+$edge)}
            if($_.node.bounds.$edge -ne $t.bounds.$edge) {return $false}
        }
        return $true
    })
    if($nodes.Count -ne 1) {throw ('Published tool target is not exactly one actual native Controls node: '+$Surface+'.'+$Name)}
    return Tools-Geometry $Sample $nodes[0] $s.hwnd
}
function Tools-Click([string]$Surface,[string]$Name) {
    $s=Tools-Observe ('input-'+$Surface+'-'+$Name)
    Entry-ClickTarget (Tools-Target $s $Surface $Name)
}
function Tools-Text([string]$Surface,[string]$Name,[string]$Value) {
    $s=Tools-Observe ('text-'+$Surface+'-'+$Name)
    Entry-TypeTarget (Tools-Target $s $Surface $Name) $Value
}
function Tools-Key([string]$Surface,[string]$Key) {
    $s=Tools-Observe ('key-'+$Surface);$owner=$s.state.tools.$Surface
    $w=@(@($s.tree.MainWindow)+@($s.tree.SubWindows)|Where-Object windowId -CEQ $owner.window_id)
    if(!$owner.open -or $w.Count -ne 1) {throw 'A tool keyboard target must identify its current actual window.'}
    $null=Tools-Native $s $w[0] $owner.hwnd
    $null=Entry-Request 'IO' $owner.window_id ('!KeyPress:'+$Key)
}
function Tools-Menu([string]$Menu,[string]$Item) {
    foreach($caption in @($Menu,$Item)) {
        $bar=$caption -ceq $Menu
        $resolved=@{}
        $null=Tools-Wait ('menu-'+$caption.Replace(' ','-').Replace('.','')) {
            param($state)
            $sample=[pscustomobject]@{state=$state;tree=(Entry-Tree)}
            $windows=if($bar){@($sample.tree.MainWindow)}else{@($sample.tree.Popups)}
            $type=if($bar){'MenuBarButton'}else{'MenuItemButton'}
            $hits=@(foreach($w in $windows) {Entry-Nodes $w|Where-Object {(Entry-NodeText $_.node) -ceq $caption -and @((@($_.ancestors)+@($_.node))|Where-Object control -CEQ $type).Count -eq 1}})
            if($hits.Count -gt 1) {throw 'Real tools menu caption is ambiguous.'}
            if($hits.Count -ne 1) {return $false}
            $owners=@((@($hits[0].ancestors)+@($hits[0].node))|Where-Object control -CEQ $type)
            if($owners.Count -ne 1) {throw 'Real tools menu caption has no unique owning menu control.'}
            $target=@(Entry-Nodes $hits[0].window|Where-Object {[object]::ReferenceEquals($_.node,$owners[0])})
            if($target.Count -ne 1 -or !(Entry-Visible $target[0].node $target[0].window)) {return $false}
            $resolved.target=Tools-Geometry $sample $target[0]
            return $true
        }
        Entry-ClickTarget $resolved.target
    }
}
function Tools-ChooseFile([string]$Path,[switch]$Directory) {
    $before=Tools-Observe 'before-source-picker';$owner=$before.state.tools.inventory
    Tools-Click 'inventory' $(if($Directory){'choose'}else{'files'});$resolved=$null
    do {
        Check-Process;$tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle))
        $dialogs=@($tops|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Class -ceq '#32770' -and $_.Owner -eq $owner.hwnd -and $_.Visible -and $_.Enabled})
        if($dialogs.Count -gt 1) {throw 'Inventory file selection has multiple current native choosers.'}
        if($dialogs.Count -eq 1) {
            $children=@([AttachmentShellInput]::Children($dialogs[0].Handle))
            $edits=@($children|Where-Object {$_.Class -ceq 'Edit' -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled})
            $buttons=@($children|Where-Object {$_.Class -ceq 'Button' -and $_.ProcessId -eq $session.Process.Id -and $_.Id -eq 1 -and $_.Visible -and $_.Enabled})
            $owners=@($tops|Where-Object {$_.Handle -eq $owner.hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and !$_.Enabled})
            if($edits.Count -eq 1 -and $buttons.Count -eq 1 -and $owners.Count -eq 1) {$resolved=@{dialog=$dialogs[0];edit=$edits[0];button=$buttons[0];owner=$owners[0]};break}
        }
        Start-Sleep -Milliseconds 40
    } while($true)
    [AttachmentShellInput]::TypePath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$resolved.dialog.Handle,$resolved.owner.Handle,$resolved.edit.Handle,$Path)
    $actual=[AttachmentShellInput]::ReadPath($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$resolved.dialog.Handle,$resolved.owner.Handle,$resolved.edit.Handle)
    if($actual -cne $Path) {throw 'Inventory file picker did not read back its complete independent source filename.'}
    [ordered]@{process_id=$session.Process.Id;inventory_window_id=$owner.window_id;inventory_hwnd=$owner.hwnd;picker=$resolved.dialog;edit=$resolved.edit;button=$resolved.button;requested_filename=$Path;actual_filename=$actual}|ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath ('tools-source-picker-'+$toolsSequence+'.json')) -Encoding utf8NoBOM
    [AttachmentShellInput]::Click($session.OwnedDesktopHandle,[uint32]$session.Process.Id,$resolved.dialog.Handle,$resolved.owner.Handle,$resolved.button.Handle,$resolved.button.Id)
    do {Check-Process;$tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle));if(!@($tops|Where-Object {$_.Handle -eq $resolved.dialog.Handle -and $_.Visible}).Count) {break};Start-Sleep -Milliseconds 40} while($true)
}
function Tools-Content($Sample,$Events,$Baseline,[switch]$NewRows) {
    $a=$Sample.state.ass
    if(($a.events -join "`n") -cne ($Events -join "`n")) {throw 'Complete ASS events differ from the independently specified tools oracle.'}
    foreach($field in 'styles','info','extradata','attachments') {
        if(($a.$field|ConvertTo-Json -Depth 30 -Compress) -cne ($Baseline.$field|ConvertTo-Json -Depth 30 -Compress)) {throw ('Tools changed non-target complete ASS metadata: '+$field)}
    }
    foreach($field in 'automation_scripts','export_filters','export_encoding','style_storage','audio_file','video_file','timecodes_file','keyframes_file','secondary_subtitles_file','video_zoom','ar_value','ar_mode','video_position','automation_settings') {
        if(($a.project_properties.$field|ConvertTo-Json -Depth 30 -Compress) -cne ($Baseline.project_properties.$field|ConvertTo-Json -Depth 30 -Compress)) {throw ('Tools changed unrelated project metadata: '+$field)}
    }
    if(!$NewRows -and ($a.row_ids -join ',') -cne ($Baseline.row_ids -join ',')) {throw 'Tools replaced stable subtitle line identities.'}
    if($Sample.state.document.draft -or $Sample.state.document.loading) {throw 'Combined tools assertions require a committed, loaded subtitle document.'}
}
function Tools-Disk([string]$Path,$Events,$Baseline,[string]$Id) {
    $bytes=[IO.File]::ReadAllBytes($Path);$raw=[Text.UTF8Encoding]::new($false,$true).GetString($bytes).TrimStart([char]0xfeff);$lines=$raw -split '\r?\n'
    if((@($lines|Where-Object {$_ -match '^(Dialogue|Comment):'}) -join "`n") -cne ($Events -join "`n") -or (@($lines|Where-Object {$_ -match '^Style:'}) -join "`n") -cne ($Baseline.styles -join "`n")) {throw 'Saved tools ASS differs from the complete independent event/style oracle.'}
    foreach($info in $Baseline.info) {if($info -cnotin $lines) {throw 'Normal save lost an original Script Info field.'}}
    [IO.File]::WriteAllBytes((Join-Path $outputPath ($Id+'.ass')),$bytes)
    return [Convert]::ToBase64String($bytes)
}
function Tools-Inventory($Sample,[string]$Family,[string]$Path,[int]$Threshold=5,[int]$Count=2,[int]$BaseCount=1) {
    $i=$Sample.state.tools.inventory;$r=$i.result
    if(!$i.open -or $i.busy -or !$i.can_copy -or $i.published_generation -ne $i.generation -or !$r -or !$r.complete -or $r.result -ne 0 -or $r.low_frequency_threshold -ne $Threshold -or
        $r.fonts.Count -ne 2 -or $r.files.Count -ne 1 -or $r.files[0].status -cne 'ok' -or $r.files[0].input -cne $Path -or
        $r.inputs.Count -ne 1 -or $r.inputs[0].path -cne $Path) {throw 'Inventory did not publish exactly the current complete saved-file source.'}
    foreach($pair in @(@($Family,$Count),@('Tools Base Missing C8F4D7A21',$BaseCount))) {
        $rows=@($r.fonts|Where-Object display_name -CEQ $pair[0]);$low=[int]$pair[1] -lt $Threshold
        $reasons=@('missing_font')+$(if($low){@('low_usage')}else{@()})
        if($rows.Count -ne 1) {throw 'Exact font inventory lost or duplicated an independently named missing family.'}
        $row=$rows[0]
        if($row.usage_count -ne $pair[1] -or !$row.missing_font -or $row.display_state -cne 'missing_font' -or $row.is_low_usage -ne $low -or
            $null -ne $row.localized_name -or $null -ne $row.english_name -or $null -ne $row.missing_codepoints -or $row.warnings.Count -ne 0 -or
            ($row.ass_names -join ',') -cne $pair[0] -or ($row.reasons.code -join ',') -cne ($reasons -join ',') -or $row.sources.Count -ne 1 -or
            $row.sources[0].input -cne $Path -or $row.sources[0].usage_count -ne $pair[1]) {throw 'Saved ASS font inventory violates the exact count, missing-font, threshold, reason or source oracle.'}
    }
}
function Tools-Ranges([string]$Text,[string]$Needle) {
    $offset=0;$ranges=@()
    while(($at=$Text.IndexOf($Needle,$offset,[StringComparison]::Ordinal)) -ge 0) {
        $start=[Text.Encoding]::UTF8.GetByteCount($Text.Substring(0,$at))
        $ranges+=[ordered]@{start=$start;end=$start+[Text.Encoding]::UTF8.GetByteCount($Needle)};$offset=$at+$Needle.Length
    }
    return $ranges
}
function Tools-DirectoryInventory($Sample,[string]$Directory,[string]$Root,[string]$Nested,[bool]$Recursive,[int]$Threshold) {
    $i=$Sample.state.tools.inventory;$r=$i.result;$count=if($Recursive){6}else{5};$baseCount=if($Recursive){2}else{1}
    if(!$i.open -or $i.busy -or !$i.can_copy -or $i.published_generation -ne $i.generation -or !$r.complete -or $r.result -ne 0 -or $r.recursive -ne $Recursive -or
        $r.low_frequency_threshold -ne $Threshold -or $r.inputs.Count -ne 1 -or $r.inputs[0].path -cne $Directory -or $r.inputs[0].kind -cne 'directory' -or
        $r.files.Count -ne $(if($Recursive){2}else{1}) -or @($r.files|Where-Object status -CNE 'ok').Count -or $r.fonts.Count -ne 2) {throw 'Directory inventory did not publish the exact recursive/threshold front-end request.'}
    $expectedFiles=if($Recursive){@($Root,$Nested)}else{@($Root)}
    if((@($r.files.input|Sort-Object -CaseSensitive) -join "`n") -cne (@($expectedFiles|Sort-Object -CaseSensitive) -join "`n")) {throw 'Directory inventory included an unexpected source or omitted its nested source.'}
    foreach($pair in @(@('Tools Missing A8F4D7A21',$count,5),@('Tools Base Missing C8F4D7A21',$baseCount,1))) {
        $rows=@($r.fonts|Where-Object display_name -CEQ $pair[0]);$low=$Threshold -gt 0 -and $pair[1] -lt $Threshold
        $reasons=@('missing_font')+$(if($low){@('low_usage')}else{@()})
        if($rows.Count -ne 1) {throw 'Directory inventory lost its independently named family.'}
        $row=$rows[0]
        if($row.usage_count -ne $pair[1] -or !$row.missing_font -or $row.display_state -cne 'missing_font' -or $row.is_low_usage -ne $low -or
            ($row.reasons.code -join ',') -cne ($reasons -join ',') -or $row.sources.Count -ne $expectedFiles.Count) {throw 'Directory inventory violated exact per-family usage, threshold equality or complete reason ordering.'}
        $rootSource=@($row.sources|Where-Object input -CEQ $Root)
        if($rootSource.Count -ne 1 -or $rootSource[0].usage_count -ne $pair[2]) {throw 'Directory root source count differs from its independent ASS interval oracle.'}
        if($Recursive) {$nestedSource=@($row.sources|Where-Object input -CEQ $Nested);if($nestedSource.Count -ne 1 -or $nestedSource[0].usage_count -ne 1) {throw 'Nested source count differs from its independent ASS interval oracle.'}}
    }
}
function Tools-UnchangedPublication($Sample,$Before,[string]$Boundary) {
    $current=$Sample.state.tools.inventory;$prior=$Before.state.tools.inventory
    foreach($field in 'generation','published_generation','scan_count') {
        if(($current.$field -isnot [int] -and $current.$field -isnot [long]) -or ($prior.$field -isnot [int] -and $prior.$field -isnot [long]) -or $current.$field -ne $prior.$field) {throw ('An unrelated parent-directory evidence write changed the exact inventory publication identity at '+$Boundary+': '+$field)}
    }
    if($current.busy -or !$current.can_copy -or $current.source_text -cne $prior.source_text) {throw ('Unrelated parent-directory evidence changed ready inventory/source ownership at '+$Boundary)}
    return [ordered]@{boundary=$Boundary;workflow_sequence=$Sample.state.sequence;controls_sequence=$sequence;generation=$current.generation;published_generation=$current.published_generation;scan_count=$current.scan_count;source_text=$current.source_text;busy=$current.busy;can_copy=$current.can_copy}
}
function Tools-BatchInventory($Sample,[string]$Directory,[string[]]$Files,[string]$Family,[int]$Threshold=5) {
    $i=$Sample.state.tools.inventory;$r=$i.result
    if($Files.Count -ne $toolsBusyCorpusFileCount -or !$i.open -or $i.busy -or !$i.can_copy -or $i.published_generation -ne $i.generation -or !$r.complete -or $r.result -ne 0 -or
        $r.recursive -or $r.low_frequency_threshold -ne $Threshold -or $r.inputs.Count -ne 1 -or $r.inputs[0].path -cne $Directory -or $r.inputs[0].kind -cne 'directory' -or
        $r.files.Count -ne $toolsBusyCorpusFileCount -or @($r.files|Where-Object status -CNE 'ok').Count -or $r.fonts.Count -ne 2 -or
        (@($r.files.input|Sort-Object -CaseSensitive) -join "`n") -cne (@($Files|Sort-Object -CaseSensitive) -join "`n")) {throw 'Busy-close recovery did not publish exactly the bounded accepted 24-file directory.'}
    foreach($pair in @(@($Family,($toolsBusyCorpusFileCount*$toolsBusyCorpusDialogueCount),$toolsBusyCorpusDialogueCount),@('Tools Base Missing C8F4D7A21',$toolsBusyCorpusFileCount,1))) {
        $rows=@($r.fonts|Where-Object display_name -CEQ $pair[0])
        if($rows.Count -ne 1) {throw 'Busy-close batch lost or duplicated an independently named font family.'}
        $row=$rows[0]
        if($row.usage_count -ne $pair[1] -or !$row.missing_font -or $row.display_state -cne 'missing_font' -or $row.is_low_usage -or
            $null -ne $row.localized_name -or $null -ne $row.english_name -or $null -ne $row.missing_codepoints -or $row.warnings.Count -ne 0 -or
            ($row.ass_names -join ',') -cne $pair[0] -or ($row.reasons.code -join ',') -cne 'missing_font' -or $row.sources.Count -ne $toolsBusyCorpusFileCount -or
            (@($row.sources.input|Sort-Object -CaseSensitive) -join "`n") -cne (@($Files|Sort-Object -CaseSensitive) -join "`n")) {throw 'Busy-close batch violates cross-file distinct-time sums, threshold, complete reasons or exact source ownership.'}
        foreach($file in $Files) {
            $sources=@($row.sources|Where-Object input -CEQ $file)
            if($sources.Count -ne 1 -or $sources[0].usage_count -ne $pair[2]) {throw 'A busy-close batch source does not retain its independent per-file event-time count.'}
        }
    }
}
function Tools-Report($Sample,$Original,$Final,[bool]$Applied,[bool]$Stale=$false) {
    $r=$Sample.state.tools.report
    if(!$r.open -or !$r.replacement -or $r.row_count -ne 2 -or $r.occurrence_count -ne 5 -or $r.stale -ne $Stale -or $r.applied -ne $Applied -or $r.rows.Count -ne 2) {throw 'Replace report is not exactly two line aggregates retaining five replacement occurrences.'}
    for($j=0;$j -lt 2;$j++) {
        $index=@(0,2)[$j];$row=$r.rows[$j];$originalText=$Original[$index].Split(',',10)[9];$finalText=$Final[$index].Split(',',10)[9]
        $ranges=Tools-Ranges $originalText 'Tools Missing A8F4D7A21';$after=Tools-Ranges $finalText 'Tools Replacement Missing B8F4D7A21'
        if($row.line -ne $index+1 -or $row.original -cne $originalText -or $row.final -cne $finalText -or
            $row.ranges.Count -ne $ranges.Count -or $row.final_ranges.Count -ne $after.Count -or
            (!$Stale -and ($row.grey -or !$row.jump_enabled))) {throw 'Line aggregate lost its complete frozen fields, ordered raw byte ranges or live navigation state.'}
        foreach($pair in @(@($row.ranges,$ranges),@($row.final_ranges,$after))) {
            for($k=0;$k -lt $pair[1].Count;$k++) {
                foreach($edge in 'start','end') {if($edge -cnotin $pair[0][$k].PSObject.Properties.Name -or ($pair[0][$k].$edge -isnot [int] -and $pair[0][$k].$edge -isnot [long]) -or $pair[0][$k].$edge -ne $pair[1][$k].$edge) {throw 'Line aggregate lost an exact named raw UTF-8 range endpoint.'}}
            }
        }
    }
}
function Tools-Query([string]$Needle,[string]$Replacement) {
    Tools-Text 'query' 'find' $Needle;Tools-Text 'query' 'replace' $Replacement
    foreach($pair in @(@('regex',$false),@('unicodeEscapes',$false),@('matchCase',$true),@('skipComments',$true),@('skipTags',$false),@('allRows',$true),@('textField',$true))) {
        $s=Tools-Observe ('query-flag-'+$pair[0]);if([bool]$s.state.tools.query.fields.($pair[0]) -ne $pair[1]) {Tools-Click 'query' $pair[0]}
    }
    $null=Tools-Wait 'query-readback' {param($s) $s.tools.query.fields.find -ceq $Needle -and $s.tools.query.fields.replace -ceq $Replacement -and !$s.tools.query.fields.regex -and $s.tools.query.fields.matchCase -and $s.tools.query.fields.skipComments -and !$s.tools.query.fields.skipTags -and $s.tools.query.fields.allRows -and $s.tools.query.fields.textField}
}
function Tools-Case([string]$Id,$Sample,[string]$Dialog='') {
    if($Dialog) {Entry-CaptureImage ($Id+'-dialog') $Sample.tree $Dialog}
    Entry-Evidence $Id $Sample.tree -Image
}
function Tools-Clipboard([string]$Surface,[string]$Button,[string]$Expected) {
    $before=Tools-Observe 'before-copy'
    if($before.state.tools.clipboard.text -ceq $Expected) {throw 'Clipboard oracle must differ before its real copy operation.'}
    Tools-Click $Surface $Button
    return Tools-Wait ('copy-'+$Surface+'-'+$Button) {param($s) $s.tools.clipboard.owned -and $s.tools.clipboard.text -ceq $Expected}
}
function Tools-Bookmark($Sample,[string]$Body,[int]$Start,[int]$End) {
    $main=$Sample.tree.MainWindow;$field=$Sample.state.grid.fields.body.bounds
    if($main.windowId -cne $Sample.state.window_id){throw 'Tools body Controls do not belong to the observed main window.'}
    $native=@(Entry-Nodes $main|Where-Object {
        if(!$_.node.elementDocument){return $false}
        $viewers=@($_.ancestors|Where-Object control -ceq 'DocumentViewer')
        if($viewers.Count -ne 1){return $false};$viewer=$viewers[0]
        foreach($axis in 'x1','y1','x2','y2'){if($viewer.bounds.$axis -ne $field.$axis){return $false}}
        (Entry-BodyText $_.node) -ceq $Body -and (Entry-Visible $_.node $main) -and
            (Entry-Visible $_.node ([pscustomobject]@{bounds=$viewer.bounds})) -and (Entry-Visible $viewer $main)
    })
    if($native.Count -ne 1 -or $native[0].node.element -cnotmatch '^Document:Selection\(0,(\d+)\)-\(0,(\d+)\)') {throw 'Navigated native body does not expose its exact UTF-16 selection.'}
    $positions=@([int]$Matches[1],[int]$Matches[2])|Sort-Object;$b=$Sample.state.document.bookmark
    if($positions[0] -ne $Start -or $positions[1] -ne $End -or $b.selection_start -ne $Start -or $b.selection_end -ne $End -or $b.insertion_point -ne $End) {throw 'Report navigation differs from the independent UTF-16 first-range bookmark oracle.'}
}
function Tools-Fragment([int]$Row,[string]$Field,[int]$Length,[string]$Expected) {
    $sample=Tools-Observe ('fragment-'+$Field);$target=Tools-Target $sample 'inventory' ('field-'+$Field) $sample.state.tools.inventory.fields[$Row].$Field
    Entry-ClickTarget $target;Tools-Key 'inventory' 'Home'
    for($j=0;$j -lt $Length;$j++) {Tools-Key 'inventory' 'Shift+Right'}
    $before=Tools-Observe 'before-fragment-copy'
    if($before.state.tools.clipboard.text -ceq $Expected) {throw 'Fragment copy must replace a different owned clipboard value.'}
    Tools-Key 'inventory' 'Ctrl+C'
    return Tools-Wait ('fragment-copy-'+$Field) {param($s) $s.tools.clipboard.owned -and $s.tools.clipboard.text -ceq $Expected}
}
function Tools-RefreshFragment([int]$Row,[string]$Field,[int]$Length,[string]$Expected,[string]$Family,[string]$Path) {
    $sample=Tools-Observe ('refresh-fragment-'+$Field);$target=Tools-Target $sample 'inventory' ('field-'+$Field) $sample.state.tools.inventory.fields[$Row].$Field
    Entry-ClickTarget $target;Tools-Key 'inventory' 'Home'
    for($j=0;$j -lt $Length;$j++) {Tools-Key 'inventory' 'Shift+Right'}
    $before=Tools-Observe ('before-fragment-refresh-'+$Field)
    if($before.state.tools.clipboard.text -ceq $Expected) {throw 'Refresh fragment proof requires a different prior clipboard value.'}
    Tools-Key 'inventory' 'F5'
    $fresh=Tools-Wait ('fragment-fresh-publication-'+$Field) {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.scan_count -gt $before.state.tools.inventory.scan_count -and $s.tools.inventory.generation -gt $before.state.tools.inventory.generation -and $s.tools.inventory.published_generation -eq $s.tools.inventory.generation}
    Tools-Inventory $fresh $Family $Path
    Tools-Key 'inventory' 'Ctrl+C'
    $copied=Tools-Wait ('fragment-copy-after-refresh-'+$Field) {param($s) $s.tools.clipboard.owned -and $s.tools.clipboard.text -ceq $Expected}
    Tools-Inventory $copied $Family $Path
    [ordered]@{field=$Field;row=$Row;expected_fragment=$Expected;before_workflow_sequence=$before.state.sequence;fresh_workflow_sequence=$fresh.state.sequence;copy_workflow_sequence=$copied.state.sequence;before_scan_count=$before.state.tools.inventory.scan_count;fresh_scan_count=$fresh.state.tools.inventory.scan_count;fresh_generation=$fresh.state.tools.inventory.generation;fresh_published_generation=$fresh.state.tools.inventory.published_generation;clipboard_before=$before.state.tools.clipboard.text;clipboard_after=$copied.state.tools.clipboard.text;input='Home, Shift+Right, F5, fresh publication, Ctrl+C without refocusing cell'}|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath ('tools-'+$Field+'-fragment-refresh.json')) -Encoding utf8NoBOM
    return $copied
}
function Run-ToolsWorkflow {
    $old='Tools Missing A8F4D7A21';$new='Tools Replacement Missing B8F4D7A21';$baseFamily='Tools Base Missing C8F4D7A21'
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Subtitle=@{Grid=@{'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'edit/undo'=@('Ctrl-Z');'edit/redo'=@('Ctrl-Y')}}|ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-tools-workflow.ass.in'))
    $events=@($template -split '\r?\n'|Where-Object {$_ -match '^(Dialogue|Comment):'})
    for($j=$events.Count;$j -lt 48;$j++) {$events+= 'Dialogue: '+($j%5)+',0:00:10.00,0:00:11.00,Default,Filler '+$j+',4,5,6,offscreen-'+$j+',{\p1}m 0 0 l 10 0 10 10{\p0}'}
    $header=(@($template -split '\r?\n'|Where-Object {$_ -notmatch '^(Dialogue|Comment):'}) -join "`n").TrimEnd()
    $savedSources=Join-Path $outputPath 'saved-sources';$null=New-Item -ItemType Directory -Path $savedSources
    $path=Join-Path $savedSources 'tools saved source Ω.ass';$other=Join-Path $savedSources 'tools unrelated source 日本語.ass'
    [IO.File]::WriteAllText($path,$header+"`n"+($events -join "`n")+"`n")
    $otherEvents=@($events[1]);[IO.File]::WriteAllText($other,$header+"`n"+($otherEvents -join "`n")+"`n")
    $directory=Join-Path $outputPath 'inventory source Ω';$nestedDirectory=Join-Path $directory 'nested 日本語'
    $null=New-Item -ItemType Directory -Path $nestedDirectory
    $directoryRoot=Join-Path $directory 'root.ass';$directoryNested=Join-Path $nestedDirectory 'nested.ass'
    $directoryEvents=@($events)
    foreach($time in @(@('12','13'),@('14','15'),@('16','17'))) {$directoryEvents+='Dialogue: 0,0:00:'+$time[0]+'.00,0:00:'+$time[1]+'.00,Default,Directory extra,0,0,0,,{\fn'+$old+'}A'}
    [IO.File]::WriteAllText($directoryRoot,$header+"`n"+($directoryEvents -join "`n")+"`n")
    [IO.File]::WriteAllText($directoryNested,$header+"`n"+(@($events[0],$events[1]) -join "`n")+"`n")
    $original=@($events);$final=@($events);foreach($j in @(0,2)) {$final[$j]=$final[$j].Replace($old,$new)}
    $busyDirectory=Join-Path $savedSources 'busy inventory Ω';$null=New-Item -ItemType Directory -Path $busyDirectory
    $busyTimes=@(for($line=0;$line -le $toolsBusyCorpusDialogueCount+1;$line++) {[TimeSpan]::FromSeconds($line).ToString('h\:mm\:ss\.ff',[Globalization.CultureInfo]::InvariantCulture)})
    $busyBodies=@(
        ('{\fn'+$new+'\an7}Episode @EPISODE@ café 😀 {\c&H00FF00&}日本語 é'),
        ('{\fn'+$new+'\q2}Episode @EPISODE@ مرحبا بالعالم {\bord2}Ω multilingual dialogue'),
        ('{\fn'+$new+'\fs24}Episode @EPISODE@ Español mañana {\shad1}한국어 Ελληνικά'),
        ('{\fn'+$new+'\pos(50,60)}Episode @EPISODE@ Русский текст {\c&H0000FF&}हिन्दी 字幕')
    )
    $busyTemplate=[Text.StringBuilder]::new();$null=$busyTemplate.Append($header).Append("`n")
    for($line=0;$line -lt $toolsBusyCorpusDialogueCount;$line++) {
        $null=$busyTemplate.Append('Dialogue: ').Append($line%3).Append(',').Append($busyTimes[$line]).Append(',').Append($busyTimes[$line+1]).Append(',Default,Episode @EPISODE@,11,22,33,corpus-').Append($line).Append(',').Append($busyBodies[$line%$busyBodies.Count]).Append(' line ').Append($line).Append("`n")
    }
    $null=$busyTemplate.Append('Dialogue: 9,').Append($busyTimes[$toolsBusyCorpusDialogueCount]).Append(',').Append($busyTimes[$toolsBusyCorpusDialogueCount+1]).Append(',Note,Corpus note,17,18,19,note,Episode @EPISODE@ Base é 日本語 مرحبا').Append("`n")
    $busyCorpus=$busyTemplate.ToString()
    $busyFiles=@(for($j=0;$j -lt $toolsBusyCorpusFileCount;$j++) {
        $busyPath=Join-Path $busyDirectory ('source '+$j.ToString('D2')+' 日本語.ass')
        [IO.File]::WriteAllText($busyPath,$busyCorpus.Replace('@EPISODE@',$j.ToString('D2')))
        $busyPath
    })
    [ordered]@{file_count=$toolsBusyCorpusFileCount;renderable_target_dialogues_per_file=$toolsBusyCorpusDialogueCount;note_dialogues_per_file=1;total_target_usage=$toolsBusyCorpusFileCount*$toolsBusyCorpusDialogueCount;total_base_usage=$toolsBusyCorpusFileCount;target_family=$new;base_family=$baseFamily;first_interval=@($busyTimes[0],$busyTimes[1]);last_target_interval=@($busyTimes[$toolsBusyCorpusDialogueCount-1],$busyTimes[$toolsBusyCorpusDialogueCount]);note_interval=@($busyTimes[$toolsBusyCorpusDialogueCount],$busyTimes[$toolsBusyCorpusDialogueCount+1]);files=$busyFiles}|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath 'tools-busy-corpus-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'tools-first';$session.Resize(1920,1080);Entry-Picker $path
    $initial=Tools-Wait 'initial-document' {param($s) !$s.document.loading -and $s.document.path -ceq $path -and $s.ass.events.Count -eq 48 -and $s.grid.fields.body.enabled -and $s.grid.fields.body.text -ceq $events[0].Split(',',10)[9]}
    $script:toolsIdentity=@{window=$initial.state.window_id;hwnd=$initial.state.hwnd;grid=$initial.state.grid.instance};$baseline=$initial.state.ass
    Tools-Content $initial $original $baseline
    if($initial.state.document.modified -or $initial.state.document.can_undo -or $initial.state.document.can_redo -or $initial.state.grid.realized_rows -ge 48) {throw 'Tools fixture did not start as a clean long document with bounded realized rows.'}
    $originalDisk=Tools-Disk $path $original $baseline 'tools-original-disk'
    Tools-Menu 'File' 'Font Usage List...';$opened=Tools-Wait 'inventory-open' {param($s) $s.tools.inventory.open}
    $inventoryInstance=$opened.state.tools.inventory.instance
    Tools-Menu 'File' 'Font Usage List...';Tools-Menu 'Edit' 'Find and Replace...'
    $opened=Tools-Wait 'real-entries' {param($s) $s.tools.query.open -and $s.tools.inventory.open}
    if($opened.state.tools.inventory.instance -cne $inventoryInstance -or @($opened.tree.SubWindows|Where-Object title -CEQ 'Font Usage List').Count -ne 1 -or $opened.state.tools.inventory.result) {throw 'Inventory real entry is not an independent empty-source modeless singleton.'}
    Tools-Content $opened $original $baseline;Tools-Case 'EntryToolsInitialCompleteSourceAndRealModelessEntrypoints' $opened 'Font Usage List'
    Tools-ChooseFile $directory -Directory
    $inventory=Tools-Wait 'directory-inventory' {param($s) $s.tools.inventory.result -and !$s.tools.inventory.busy -and $s.tools.inventory.scan_count -gt 0}
    if($inventory.state.tools.inventory.recursive) {Tools-Click 'inventory' 'recursive';$inventory=Tools-Wait 'nonrecursive-inventory' {param($s) !$s.tools.inventory.busy -and !$s.tools.inventory.result.recursive}}
    Tools-DirectoryInventory $inventory $directory $directoryRoot $directoryNested $false 5
    if($inventory.state.tools.inventory.source_text -cne $directory) {throw 'The parent-evidence filter baseline does not identify its accepted directory source.'}
    $parentBaseline=$inventory;$parentSamples=@()
    $parentEvidence=Join-Path ([IO.Path]::GetDirectoryName($directory)) 'unrelated inventory parent evidence Ω.txt'
    [IO.File]::WriteAllText($parentEvidence,"Non-ASS parent evidence Ω 日本語`n")
    for($j=0;$j -lt 3;$j++) {
        $parentSample=Tools-Observe ('unrelated-parent-evidence-'+$j)
        Tools-DirectoryInventory $parentSample $directory $directoryRoot $directoryNested $false 5
        $parentSamples+=Tools-UnchangedPublication $parentSample $parentBaseline ('fresh-parent-observation-'+$j)
    }
    foreach($threshold in @(0,5,6,5)) {
        Tools-Text 'inventory' 'threshold' ([string]$threshold);Tools-Key 'inventory' 'Enter'
        $inventory=Tools-Wait ('threshold-'+$threshold) {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.result.low_frequency_threshold -eq $threshold}
        Tools-DirectoryInventory $inventory $directory $directoryRoot $directoryNested $false $threshold;Tools-Content $inventory $original $baseline
        $parentSamples+=Tools-UnchangedPublication $inventory $parentBaseline ('normal-threshold-interaction-'+$threshold)
        if($inventory.state.document.revision -ne $initial.state.document.revision -or $inventory.state.document.can_undo -or $inventory.state.document.modified) {throw 'Independent inventory controls changed subtitle history.'}
    }
    [ordered]@{evidence_file=[IO.Path]::GetRelativePath($outputPath,$parentEvidence);source_directory=$directory;baseline_workflow_sequence=$parentBaseline.state.sequence;baseline_generation=$parentBaseline.state.tools.inventory.generation;baseline_scan_count=$parentBaseline.state.tools.inventory.scan_count;observations=$parentSamples;verification='exact stable publication across three fresh Controls observations and four real threshold interactions; no fixed sleep as a completion oracle'}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'tools-unrelated-parent-evidence-filter.json') -Encoding utf8NoBOM
    $directoryScan=$inventory.state.tools.inventory.scan_count;Tools-Click 'inventory' 'recursive'
    $inventory=Tools-Wait 'recursive-inventory' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.result.recursive -and $s.tools.inventory.scan_count -gt $directoryScan}
    Tools-DirectoryInventory $inventory $directory $directoryRoot $directoryNested $true 5
    Tools-Click 'inventory' 'recursive';$null=Tools-Wait 'recursive-disabled' {param($s) !$s.tools.inventory.busy -and !$s.tools.inventory.result.recursive}
    Tools-ChooseFile $path;$inventory=Tools-Wait 'disk-inventory' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.result.inputs.Count -eq 1 -and $s.tools.inventory.result.inputs[0].path -ceq $path}
    Tools-Inventory $inventory $old $path
    $inventorySource=$inventory.state.tools.inventory.generation;$sourceText=$inventory.state.tools.inventory.source_text;$baselineScan=$inventory.state.tools.inventory.scan_count
    Tools-Case 'EntryToolsDiskInventoryExactOracleAndIndependentOwner' $inventory 'Font Usage List'
    Tools-Query $old $new;Tools-Click 'query' 'replaceAll'
    $replaced=Tools-Wait 'line-aggregated-replace' {param($s) $s.tools.report.open -and $s.document.modified}
    Tools-Content $replaced $final $baseline;Tools-Report $replaced $original $final $true
    if($replaced.state.document.revision -ne $initial.state.document.revision+1 -or $replaced.state.document.committed_revision -ne $initial.state.document.committed_revision+1 -or !$replaced.state.document.can_undo -or $replaced.state.document.can_redo) {throw 'Five replacements did not form one atomic history transaction.'}
    Tools-Case 'EntryToolsReplaceAllAggregatesEveryOccurrencePerSubtitleRow' $replaced 'Replace results'
    $unsaved=Tools-Observe 'unsaved-disk-boundary';Tools-Inventory $unsaved $old $path;Tools-Content $unsaved $final $baseline
    if($unsaved.state.tools.inventory.generation -ne $inventorySource -or $unsaved.state.tools.inventory.scan_count -ne $baselineScan -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($path)) -cne $originalDisk) {throw 'Unsaved replacement leaked into inventory publication or wrote disk.'}
    Tools-Case 'EntryToolsUnsavedReplacementPreservesDiskInventoryAndSources' $unsaved
    Entry-Key 'Ctrl+S'
    $saved=Tools-Wait 'saved-watcher-publication' {param($s) !$s.document.modified -and !$s.tools.inventory.busy -and $s.tools.inventory.scan_count -gt $baselineScan}
    Tools-Content $saved $final $baseline;Tools-Inventory $saved $new $path
    if($saved.state.tools.inventory.generation -le $inventorySource -or $saved.state.tools.inventory.source_text -cne $sourceText -or !$saved.state.document.can_undo -or $saved.state.document.can_redo) {throw 'Normal save did not publish a fresh inventory request epoch, replaced input ownership, or discarded replacement history.'}
    $savedDisk=Tools-Disk $path $final $baseline 'tools-normal-save';$savedScan=$saved.state.tools.inventory.scan_count;$savedGeneration=$saved.state.tools.inventory.generation
    Tools-Case 'EntryToolsNormalSavePublishesFreshWatcherInventory' $saved 'Font Usage List'
    Tools-Click 'report' 'list';Tools-Key 'report' 'Home';Tools-Key 'report' 'Down';Tools-Key 'report' 'Enter'
    $jump=Tools-Wait 'aggregate-navigation' {param($s) $s.document.active_row -eq 2}
    $first=$final[2].Split(',',10)[9].IndexOf($new,[StringComparison]::Ordinal)
    Tools-Bookmark $jump $final[2].Split(',',10)[9] $first ($first+$new.Length)
    Tools-Click 'report' 'list';Tools-Key 'report' 'Home';Tools-Key 'report' 'Shift+End'
    $copy=Tools-Clipboard 'report' 'copy' (($original[0].Split(',',10)[9],$original[2].Split(',',10)[9]) -join "`n")
    $orderedNames=@($baseFamily,$new)|Sort-Object -CaseSensitive
    $copy=Tools-Clipboard 'inventory' 'copyNames' ($orderedNames -join "`r`n")
    $full=@(foreach($name in $orderedNames) {$uses=if($name -ceq $new){'2 uses'}else{'1 use'};$name+"`t"+$uses+"`t"+'Not found; Low usage'}) -join "`r`n"
    $copy=Tools-Clipboard 'inventory' 'copyFull' $full
    $copy=Tools-RefreshFragment 0 'name' 5 'Tools' $new $path
    $copy=Tools-RefreshFragment 0 'summary' 3 '1 u' $new $path
    Tools-Content $copy $final $baseline;Tools-Report $copy $original $final $true
    $savedScan=$copy.state.tools.inventory.scan_count;$savedGeneration=$copy.state.tools.inventory.generation
    Tools-Case 'EntryToolsReportNavigationAndOwnedClipboardFormats' $copy 'Replace results'
    Entry-Key 'Ctrl+Z';$undo=Tools-Wait 'replacement-undo' {param($s) $s.document.can_redo -and !$s.document.can_undo}
    Tools-Content $undo $original $baseline;Tools-Report $undo $original $final $false;Tools-Inventory $undo $new $path
    if(!$undo.state.document.modified) {throw 'Undo across the saved replacement checkpoint should dirty the in-memory source.'}
    Tools-Click 'report' 'list';Tools-Key 'report' 'Home';Tools-Key 'report' 'Enter'
    $undo=Tools-Wait 'original-report-navigation' {param($s) $s.document.active_row -eq 0}
    $first=$original[0].Split(',',10)[9].IndexOf($old,[StringComparison]::Ordinal)
    Tools-Bookmark $undo $original[0].Split(',',10)[9] $first ($first+$old.Length)
    Entry-Key 'Ctrl+Y';$redo=Tools-Wait 'replacement-redo' {param($s) !$s.document.can_redo -and $s.document.can_undo}
    Tools-Content $redo $final $baseline;Tools-Report $redo $original $final $false $true;Tools-Inventory $redo $new $path
    if($redo.state.document.modified -or $redo.state.tools.report.targets.copy.enabled -or $redo.state.tools.inventory.scan_count -ne $savedScan -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($path)) -cne $savedDisk) {throw 'Redo lost the saved checkpoint, revived stale report copy, or rewrote/rescanned disk.'}
    Tools-Case 'EntryToolsUndoRestoresOriginalNavigationAndRedoMarksReportStale' $redo 'Replace results'
    Entry-Picker $other;$rebound=Tools-Wait 'document-rebound' {param($s) !$s.document.loading -and $s.document.path -ceq $other -and $s.ass.events.Count -eq 1}
    Tools-Content $rebound $otherEvents $baseline -NewRows;Tools-Inventory $rebound $new $path
    if(!$rebound.state.tools.report.stale -or $rebound.state.tools.inventory.instance -cne $inventoryInstance -or $rebound.state.tools.inventory.generation -ne $savedGeneration -or $rebound.state.tools.inventory.source_text -cne $sourceText -or $rebound.state.document.can_undo -or $rebound.state.document.can_redo) {throw 'Document rebind retained old history or hijacked independent inventory source ownership.'}
    Tools-Case 'EntryToolsDocumentRebindPreservesIndependentInventorySources' $rebound
    $unavailableBefore=$rebound.state.tools.inventory.scan_count;$clipboardBefore=$rebound.state.tools.clipboard.text;$retired=$path+'.retired'
    [IO.File]::Move($path,$retired)
    $unavailable=Tools-Wait 'source-unavailable' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.scan_count -gt $unavailableBefore -and !$s.tools.inventory.can_copy}
    if($unavailable.state.tools.inventory.result.fonts.Count -ne 0 -or $unavailable.state.tools.inventory.targets.copyNames.enabled -or $unavailable.state.tools.inventory.targets.copyFull.enabled -or $unavailable.state.tools.clipboard.text -cne $clipboardBefore) {throw 'Unavailable input exposed or copied a stale saved-file inventory.'}
    Entry-CaptureImage 'tools-unavailable-source' $unavailable.tree 'Font Usage List'
    [IO.File]::Move($retired,$path);$recoveryBefore=$unavailable.state.tools.inventory.scan_count
    $recovered=Tools-Wait 'source-restored' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.scan_count -gt $recoveryBefore -and $s.tools.inventory.can_copy}
    Tools-Inventory $recovered $new $path
    if($recovered.state.tools.inventory.generation -le $savedGeneration -or $recovered.state.tools.inventory.source_text -cne $sourceText -or $recovered.state.document.path -cne $other -or $recovered.state.document.modified) {throw 'Watcher recovery did not publish a fresh request epoch or changed source ownership or unrelated active document.'}
    $recoveredScan=$recovered.state.tools.inventory.scan_count
    $externalEvents=@($final)+@('Dialogue: 0,0:00:20.00,0:00:21.00,Default,External watcher actor,7,8,9,watcher,External visible Ω')
    [IO.File]::WriteAllText($path,$header+"`n"+($externalEvents -join "`n")+"`n")
    $written=Tools-Wait 'recovered-watcher-real-write' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.scan_count -gt $recoveredScan -and @($s.tools.inventory.result.fonts|Where-Object {$_.display_name -ceq $baseFamily -and $_.usage_count -eq 2}).Count -eq 1}
    Tools-Inventory $written $new $path 5 2 2
    $writtenScan=$written.state.tools.inventory.scan_count;[IO.File]::WriteAllBytes($path,[Convert]::FromBase64String($savedDisk))
    $recovered=Tools-Wait 'recovered-watcher-final-restoration' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.scan_count -gt $writtenScan -and @($s.tools.inventory.result.fonts|Where-Object {$_.display_name -ceq $baseFamily -and $_.usage_count -eq 1}).Count -eq 1}
    Tools-Inventory $recovered $new $path
    if($recovered.state.document.path -cne $other -or $recovered.state.document.modified -or $recovered.state.tools.inventory.source_text -cne $sourceText -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($path)) -cne $savedDisk) {throw 'The recovered live watcher did not preserve independent document/source ownership and restored saved bytes.'}
    Tools-Case 'EntryToolsUnavailableSourceDisablesOldCopyAndWatcherRecovers' $recovered 'Font Usage List'
    $beforeCloseScan=$recovered.state.tools.inventory.scan_count
    Tools-Click 'query' 'cancel';Tools-Click 'report' 'close';Tools-Click 'inventory' 'close'
    $closed=Tools-Wait 'all-tools-closed' {param($s) !$s.tools.query.open -and !$s.tools.report.open -and !$s.tools.inventory.open}
    [IO.File]::WriteAllText($path,$header+"`n"+($externalEvents -join "`n")+"`n")
    Tools-Menu 'File' 'Font Usage List...'
    $reopened=Tools-Wait 'inventory-reopened-fresh-source' {param($s) $s.tools.inventory.open -and !$s.tools.inventory.busy -and $s.tools.inventory.scan_count -gt $beforeCloseScan -and @($s.tools.inventory.result.fonts|Where-Object {$_.display_name -ceq $baseFamily -and $_.usage_count -eq 2}).Count -eq 1}
    Tools-Inventory $reopened $new $path 5 2 2
    if($reopened.state.tools.inventory.source_text -cne $sourceText) {throw 'Normal inventory reopen discarded or replaced the retained source selection.'}
    $reopenedScan=$reopened.state.tools.inventory.scan_count;[IO.File]::WriteAllBytes($path,[Convert]::FromBase64String($savedDisk))
    $reopened=Tools-Wait 'reopened-watcher-restored-saved-source' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.scan_count -gt $reopenedScan -and @($s.tools.inventory.result.fonts|Where-Object {$_.display_name -ceq $baseFamily -and $_.usage_count -eq 1}).Count -eq 1}
    Tools-Inventory $reopened $new $path
    $beforeBusyGeneration=$reopened.state.tools.inventory.generation
    Tools-ChooseFile $busyDirectory -Directory
    $busy=Tools-Wait 'accepted-directory-scan-busy-before-close' {
        param($s)
        $i=$s.tools.inventory
        if(!$i.open -or $i.source_text -cne $busyDirectory -or $i.generation -le $beforeBusyGeneration) {return $false}
        if($i.busy) {return $true}
        if($i.can_copy -and $i.published_generation -eq $i.generation -and $i.result.inputs.Count -eq 1 -and $i.result.inputs[0].path -ceq $busyDirectory) {throw 'The bounded 24-file directory completed before the required accepted-busy close boundary was observed; an idle close is not a substitute.'}
        return $false
    }
    if($busy.state.tools.inventory.can_copy) {throw 'Accepted busy batch must not copy an old publication.'}
    $busyTarget=Tools-Target $busy 'inventory' 'close'
    $busyClose=[ordered]@{process_id=$busy.state.process_id;window_id=$busy.state.tools.inventory.window_id;hwnd=$busy.state.tools.inventory.hwnd;instance=$busy.state.tools.inventory.instance;accepted_source=$busyDirectory;accepted_files=$busyFiles;observed_workflow_sequence=$busy.state.sequence;observed_controls_sequence=$sequence;observed_busy=$busy.state.tools.inventory.busy;observed_generation=$busy.state.tools.inventory.generation;observed_scan_count=$busy.state.tools.inventory.scan_count;observed_source_text=$busy.state.tools.inventory.source_text;observed_published_generation=$busy.state.tools.inventory.published_generation;close_target=$busyTarget.node.bounds;close_io_sequence=$sequence+1;close_started_tick_ms=[Environment]::TickCount64;close_queued_tick_ms=$null;closed_workflow_sequence=$null;closed_inventory=$null;reopened_workflow_sequence=$null}
    $busyReceipt=Join-Path $outputPath 'tools-accepted-busy-close-reopen.json'
    $busyClose|ConvertTo-Json -Depth 8|Set-Content $busyReceipt -Encoding utf8NoBOM
    Entry-ClickTarget $busyTarget
    if($sequence -ne $busyClose.close_io_sequence) {throw 'Busy-close receipt does not identify its unique actual native close IO request.'}
    $busyClose.close_queued_tick_ms=[Environment]::TickCount64
    $busyClose|ConvertTo-Json -Depth 8|Set-Content $busyReceipt -Encoding utf8NoBOM
    $closedBusy=Tools-Wait 'accepted-busy-inventory-closed' {param($s) !$s.tools.inventory.open}
    foreach($field in 'busy','generation','published_generation','scan_count','source_text','instance','can_copy','status_text') {if($field -cnotin $closedBusy.state.tools.inventory.PSObject.Properties.Name) {throw ('Closed inventory observation omitted its actual lifecycle field: '+$field)}}
    if($closedBusy.state.tools.inventory.busy -isnot [bool] -or $closedBusy.state.tools.inventory.can_copy -isnot [bool] -or $closedBusy.state.tools.inventory.can_copy -or
        $closedBusy.state.tools.inventory.source_text -cne $busyDirectory -or $closedBusy.state.tools.inventory.instance -cne $busyClose.instance) {throw 'Accepted-busy close lost its actual retained source/instance state or exposed clipboard access.'}
    $busyClose.closed_workflow_sequence=$closedBusy.state.sequence
    $busyClose.closed_inventory=$closedBusy.state.tools.inventory
    $busyClose|ConvertTo-Json -Depth 8|Set-Content $busyReceipt -Encoding utf8NoBOM
    Tools-Menu 'File' 'Font Usage List...'
    $reopenedBusy=Tools-Wait 'accepted-busy-inventory-reopened-published' {param($s) $s.tools.inventory.open -and !$s.tools.inventory.busy -and $s.tools.inventory.can_copy -and $s.tools.inventory.source_text -ceq $busyDirectory -and $s.tools.inventory.generation -gt $busyClose.observed_generation -and $s.tools.inventory.scan_count -gt $busyClose.observed_scan_count -and $s.tools.inventory.published_generation -eq $s.tools.inventory.generation}
    Tools-BatchInventory $reopenedBusy $busyDirectory $busyFiles $new
    if($reopenedBusy.state.tools.inventory.instance -cne $busyClose.instance) {throw 'Busy close/reopen replaced the retained per-editor inventory instance instead of retiring its old job.'}
    $busyClose.reopened_workflow_sequence=$reopenedBusy.state.sequence
    $busyClose|ConvertTo-Json -Depth 8|Set-Content $busyReceipt -Encoding utf8NoBOM
    Entry-CaptureImage 'tools-accepted-busy-close-reopen' $reopenedBusy.tree 'Font Usage List'
    $batchFragment=Tools-Fragment 0 'name' 5 'Tools';Tools-BatchInventory $batchFragment $busyDirectory $busyFiles $new
    Tools-Key 'inventory' 'F5'
    $focusBusy=Tools-Wait 'batch-refresh-busy-before-threshold-focus' {
        param($s)
        $i=$s.tools.inventory
        if(!$i.open -or $i.source_text -cne $busyDirectory -or $i.generation -le $reopenedBusy.state.tools.inventory.generation) {return $false}
        if($i.busy) {return $true}
        if($i.can_copy -and $i.scan_count -gt $reopenedBusy.state.tools.inventory.scan_count -and $i.published_generation -eq $i.generation) {throw 'The bounded batch refresh completed before the required busy user-focus transition; an idle transition is not a substitute.'}
        return $false
    }
    Entry-ClickTarget (Tools-Target $focusBusy 'inventory' 'threshold')
    $focusFresh=Tools-Wait 'batch-refresh-completes-after-threshold-focus' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.can_copy -and $s.tools.inventory.scan_count -gt $reopenedBusy.state.tools.inventory.scan_count -and $s.tools.inventory.published_generation -eq $s.tools.inventory.generation}
    Tools-BatchInventory $focusFresh $busyDirectory $busyFiles $new
    Tools-Key 'inventory' 'Ctrl+A'
    $null=Entry-Request 'IO' $focusFresh.state.tools.inventory.window_id '!Type:6'
    Tools-Key 'inventory' 'Enter'
    $focusEdited=Tools-Wait 'threshold-retains-user-keyboard-focus-after-publication' {param($s) $s.tools.inventory.threshold -ceq '6' -and $s.tools.inventory.result.low_frequency_threshold -eq 6 -and !$s.tools.inventory.busy}
    Tools-BatchInventory $focusEdited $busyDirectory $busyFiles $new 6
    Tools-Content $focusEdited $otherEvents $baseline -NewRows
    [ordered]@{source=$busyDirectory;busy_workflow_sequence=$focusBusy.state.sequence;busy_generation=$focusBusy.state.tools.inventory.generation;fresh_workflow_sequence=$focusFresh.state.sequence;fresh_scan_count=$focusFresh.state.tools.inventory.scan_count;edited_workflow_sequence=$focusEdited.state.sequence;actual_threshold=$focusEdited.state.tools.inventory.threshold;published_threshold=$focusEdited.state.tools.inventory.result.low_frequency_threshold;input='F5, observed busy, actual threshold click, fresh publication, Ctrl+A Type6 Enter without refocusing'}|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath 'tools-refresh-user-threshold-focus.json') -Encoding utf8NoBOM
    Tools-Text 'inventory' 'threshold' '5';Tools-Key 'inventory' 'Enter'
    $focusRestored=Tools-Wait 'batch-focus-threshold-restored' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.threshold -ceq '5' -and $s.tools.inventory.result.low_frequency_threshold -eq 5}
    Tools-BatchInventory $focusRestored $busyDirectory $busyFiles $new
    Tools-ChooseFile $path
    $returnedSource=Tools-Wait 'busy-reopen-return-main-saved-source' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.can_copy -and $s.tools.inventory.result.inputs.Count -eq 1 -and $s.tools.inventory.result.inputs[0].path -ceq $path}
    Tools-Inventory $returnedSource $new $path
    Entry-Picker $path;$returned=Tools-Wait 'return-saved-source' {param($s) !$s.document.loading -and $s.document.path -ceq $path -and $s.ass.events.Count -eq 48}
    Tools-Content $returned $final $baseline -NewRows
    if($returned.state.document.modified -or $returned.state.document.can_undo -or $returned.state.document.can_redo) {throw 'Normal reopening retained discarded document history.'}
    Tools-Inventory $returned $new $path
    Entry-Stop
    if((Tools-Disk $path $final $baseline 'tools-first-exit') -cne $savedDisk -or $result.launches.Count -ne 1 -or $result.launches[0].exit_code -ne 0) {throw 'First normal exit changed saved source or did not exit cleanly.'}
    Entry-Evidence 'EntryToolsNormalToolCloseReopenAndFirstNormalExit' $returned.tree
    $script:toolsIdentity=$null;$null=Entry-Start 'tools-second';$session.Resize(1920,1080);Entry-Picker $path
    $restart=Tools-Wait 'restart-saved-source' {param($s) !$s.document.loading -and $s.document.path -ceq $path -and $s.ass.events.Count -eq 48}
    $script:toolsIdentity=@{window=$restart.state.window_id;hwnd=$restart.state.hwnd;grid=$restart.state.grid.instance};$restartBaseline=$restart.state.ass
    Tools-Content $restart $final $baseline -NewRows
    if($restart.state.document.modified -or $restart.state.document.can_undo -or $restart.state.document.can_redo -or $restart.state.tools.query.open -or $restart.state.tools.report.open -or $restart.state.tools.inventory.open) {throw 'Same-profile fresh process did not load complete saved ASS with clean tool/document history.'}
    Tools-Case 'EntryToolsSameProfileRestartSavedContentCleanHistory' $restart
    Tools-Menu 'File' 'Font Usage List...';$null=Tools-Wait 'restart-inventory-entry' {param($s) $s.tools.inventory.open};Tools-ChooseFile $path
    $restart=Tools-Wait 'restart-inventory-publication' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.can_copy};Tools-Inventory $restart $new $path
    Tools-Menu 'Edit' 'Find and Replace...';$null=Tools-Wait 'restart-query-entry' {param($s) $s.tools.query.open};Tools-Query $new $old;Tools-Click 'query' 'findAll'
    $found=Tools-Wait 'restart-real-find-all' {param($s) $s.tools.report.open -and !$s.tools.report.replacement}
    if($found.state.tools.report.row_count -ne 5 -or $found.state.document.modified -or $found.state.document.can_undo) {throw 'Restart real Find All failed its five per-occurrence read-only report contract.'}
    Tools-Click 'query' 'replaceAll';$again=Tools-Wait 'restart-real-replace-all' {param($s) $s.document.modified -and $s.tools.report.replacement}
    Tools-Content $again $original $restartBaseline
    Entry-Key 'Ctrl+Z';$restored=Tools-Wait 'restart-replace-undo' {param($s) !$s.document.modified -and !$s.document.can_undo -and $s.document.can_redo}
    Tools-Content $restored $final $restartBaseline;Tools-Inventory $restored $new $path;Entry-Key 'Ctrl+S'
    $finalState=Tools-Observe 'restart-final-normal-save';Tools-Content $finalState $final $restartBaseline
    Entry-CaptureImage 'tools-second-final' $finalState.tree;Entry-Stop
    if($result.launches.Count -ne 2 -or @($result.launches|Where-Object exit_code -NE 0).Count -or (Tools-Disk $path $final $baseline 'tools-both-exits') -cne $savedDisk) {throw 'Both normal process lifetimes did not preserve the final saved source.'}
    Entry-Evidence 'EntryToolsRestartRealFindAllUndoSaveAndBothNormalExits' $finalState.tree
}
function Entry-Scenario {Run-ToolsWorkflow}
