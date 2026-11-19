$script:gridSequence=0
$script:gridFailureBase=(Get-Item Function:Entry-FailureArtifacts).ScriptBlock
function Entry-FailureArtifacts($Exception) {
    if($env:AEGISUB_GRID_FAILURE_CDB -and $session -and !$session.Process.HasExited) {
        $start=[Diagnostics.ProcessStartInfo]::new($env:AEGISUB_GRID_FAILURE_CDB);$start.UseShellExecute=$false;$start.CreateNoWindow=$true
        $start.RedirectStandardOutput=$true;$start.RedirectStandardError=$true
        foreach($arg in @('-pv','-p',[string]$session.Process.Id,'-y',[IO.Path]::GetDirectoryName($executablePath),'-c','~*k;qd')) {$start.ArgumentList.Add($arg)}
        $debugger=[Diagnostics.Process]::new();$debugger.StartInfo=$start
        try {
            if(!$debugger.Start()) {throw 'Failure-only native stack observer did not start.'}
            $out=$debugger.StandardOutput.ReadToEndAsync();$err=$debugger.StandardError.ReadToEndAsync()
            $timedOut=!$debugger.WaitForExit(15000)
            if($timedOut) {$debugger.Kill();$debugger.WaitForExit()}
            if(!$out.Wait(1000) -or !$err.Wait(1000)) {throw 'Failure-only native stack output exceeded collection deadline.'}
            [IO.File]::WriteAllText((Join-Path $outputPath 'failure-native-stacks.log'),$out.Result+$err.Result)
            $result.failure_native_stacks=@{noninvasive=$true;timed_out=$timedOut;exit_code=$debugger.ExitCode}
        } finally {$debugger.Dispose()}
    }
    & $script:gridFailureBase $Exception
}
function Grid-Observe([string]$Id) {
    $main=Entry-Window (Entry-Tree);$script:gridSequence++
    $directory=Join-Path $outputPath 'profile/artifacts'
    Entry-SubmitWorkflowObservation $gridSequence $main.windowId -Grid
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process;$tree=Entry-Tree;$path=Join-Path $directory 'workflow.result'
        if(Test-Path $path) {
            $s=(Entry-ReadWorkflowObservation $path)|ConvertFrom-Json
            if($s.sequence -ne $gridSequence) {throw 'Grid observation published a stale or foreign sequence.'}
            if($s.sequence -eq $gridSequence) {
                $s|ConvertTo-Json -Depth 22|Set-Content (Join-Path $outputPath ("grid-$gridSequence-$Id.json")) -Encoding utf8NoBOM
                if(!$s.success -or $s.error -or !$s.grid -or $s.window_id -cne $main.windowId -or $s.process_id -ne $session.Process.Id -or $s.hwnd -ne $session.ValidateEntryWindow($main.windowId)) {throw ('Fresh owned grid observation failed: '+$s.error)}
                if($script:gridIdentity -and ($s.grid.instance -cne $gridIdentity.instance -or $s.hwnd -ne $gridIdentity.hwnd -or $s.window_id -cne $gridIdentity.window)) {throw 'Workflow replaced the original native main window or grid instance.'}
                return [pscustomobject]@{state=$s;tree=$tree}
            }
        }
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    throw 'Fresh grid observation exceeded five seconds.'
}
function Grid-Wait([string]$Id,[scriptblock]$Condition={param($s) $true}) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {$sample=Grid-Observe $Id;if(!$sample.state.document.loading -and (& $Condition $sample.state)) {return $sample}} while($deadline.Elapsed.TotalSeconds -lt 20)
    throw ('Grid workflow did not settle within twenty seconds: '+$Id)
}
function Grid-MainClient($Sample) {
    $mainWindowId=[string]$Sample.tree.MainWindow.windowId
    if($mainWindowId -cne $Sample.state.window_id){throw 'Main Controls do not belong to the observed window.'}
    $mainHandle=$session.ValidateEntryWindow($mainWindowId)
    if($mainHandle -ne $Sample.state.hwnd){throw 'Main Controls do not belong to the observed native HWND.'}
    $mainClient=$session.OwnedClientBounds($mainHandle);$mainDpi=$session.OwnedWindowDpi($mainHandle)
    if($mainDpi -le 0 -or $mainClient.Left -ne 0 -or $mainClient.Top -ne 0 -or $mainClient.Right -le 0 -or $mainClient.Bottom -le 0){throw 'Main native client or DPI is invalid.'}
    return [pscustomobject]@{client=$mainClient;dpi=$mainDpi}
}
function Grid-InMainClient($Geometry,$Bounds) {
    return $Bounds.x2 -gt $Bounds.x1 -and $Bounds.y2 -gt $Bounds.y1 -and $Bounds.x1 -ge 0 -and $Bounds.y1 -ge 0 -and
        [long]$Bounds.x2*$Geometry.dpi -le [long]$Geometry.client.Right*96 -and [long]$Bounds.y2*$Geometry.dpi -le [long]$Geometry.client.Bottom*96
}
function Grid-NativeBodies($Sample,[string]$Text) {
    $main=$Sample.tree.MainWindow;$field=$Sample.state.grid.fields.body.bounds;$mainGeometry=Grid-MainClient $Sample
    if($main.windowId -cne $Sample.state.window_id){throw 'Body Controls do not belong to the observed main window.'}
    return @(Entry-Nodes $main|Where-Object {
        if(!$_.node.elementDocument){return $false}
        $viewers=@($_.ancestors|Where-Object control -ceq 'DocumentViewer')
        if($viewers.Count -ne 1){return $false};$viewer=$viewers[0]
        foreach($axis in 'x1','y1','x2','y2'){if($viewer.bounds.$axis -ne $field.$axis){return $false}}
        if((Entry-BodyText $_.node) -cne $Text){return $false}
        if(!(Grid-InMainClient $mainGeometry $_.node.bounds) -or !(Grid-InMainClient $mainGeometry $viewer.bounds)){return $false}
        foreach($bounds in @($main.bounds,$viewer.bounds)) {
            if(!(Entry-Visible $_.node ([pscustomobject]@{bounds=$bounds})) -or !(Entry-Visible $viewer ([pscustomobject]@{bounds=$bounds}))){return $false}
        }
        $_|Add-Member -NotePropertyName viewer -NotePropertyValue $viewer
        return $true
    })
}
function Grid-EditorBinding($Sample) {
    $s=$Sample.state;$active=$s.document.active_row
    if($active -lt 0 -or $active -ge $s.ass.events.Count) {throw 'Replacement document has no valid active ASS row.'}
    $parts=$s.ass.events[$active].Split(',',10)
    if($parts.Count -ne 10) {throw 'Replacement active ASS event is incomplete.'}
    $fields=$s.grid.fields
    $bodies=@(Grid-NativeBodies $Sample $parts[9])
    if($bodies.Count -gt 1) {throw 'Replacement native body is not unique.'}
    $enabled=@($fields.body,$fields.actor,$fields.style,$fields.end | Where-Object {!$_.enabled}).Count -eq 0
    $matches=$fields.body.text -ceq $parts[9] -and $fields.actor.text -ceq $parts[4] -and $fields.style.text -ceq $parts[3]
    return [pscustomobject]@{ready=(!$s.document.loading -and $enabled -and $matches -and $bodies.Count -eq 1);enabled=$enabled;fields_match_active_ass=$matches;native_body_matches=($bodies.Count -eq 1);expected_body=$parts[9]}
}
function Grid-WaitDocumentBinding([string]$Id,[string]$Path,[int]$Rows) {
    $deadline=[Diagnostics.Stopwatch]::StartNew();$identity=$null
    do {
        $sample=Grid-Observe $Id;$s=$sample.state
        $loaded=!$s.document.loading -and $s.document.path -ceq $Path -and $s.grid.total_rows -eq $Rows
        if(!$loaded) {continue}
        $current=@($s.document.revision,$s.document.active_row,$s.ass.row_ids[$s.document.active_row]) -join ':'
        if($null -eq $identity) {$identity=$current}
        elseif($identity -cne $current) {throw 'Replacement document/active-row identity changed without input while awaiting editor binding.'}
        $binding=Grid-EditorBinding $sample
        $native=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object {$_.Handle -eq $s.hwnd -and $_.ProcessId -eq $session.Process.Id})
        if($native.Count -ne 1) {throw 'Replacement lost its original owned native main window.'}
        $binding | Add-Member -NotePropertyName native_main_enabled -NotePropertyValue $native[0].Enabled
        $binding.ready=$binding.ready -and $native[0].Enabled
        [ordered]@{id=$Id;elapsed_ms=$deadline.ElapsedMilliseconds;sequence=$s.sequence;controls_sequence=$sequence;process_id=$s.process_id;window_id=$s.window_id;hwnd=$s.hwnd;grid_instance=$s.grid.instance;document_identity=$current;binding=$binding;fields=$s.grid.fields}|ConvertTo-Json -Depth 6 -Compress|Add-Content (Join-Path $outputPath 'document-binding-readiness.jsonl') -Encoding utf8NoBOM
        if($binding.ready) {return $sample}
    } while($deadline.Elapsed.TotalSeconds -lt 20)
    throw ('Replacement did not bind an enabled native editor within twenty seconds: '+$Id)
}
function Grid-Geometry($Sample) {
    $g=$Sample.state.grid;$titles=if($g.columns.Count -eq 8){@('Line','Layer','Start','End','CPS','Style','Actor','Text')}else{@('Line','Layer','Start','End','CPS','Style','Actor','Effect','Left','Right','Vert','Text')};$textIndex=$titles.Count-1;$total=0;$floor=0
    if(($env:AEGISUB_GRID_BASELINE -ne '1' -and $g.columns.Count -ne 12) -or $g.columns.Count -notin 8,12 -or $g.visible_rows -le 0 -or $g.visible_rows -ge $g.total_rows -or $g.realized_rows -ge $g.total_rows) {throw 'Long document is not using the expected bounded realized grid viewport.'}
    for($i=0;$i -lt $titles.Count;$i++) {
        $c=$g.columns[$i];$b=$c.bounds;$total+=$c.width
        if($c.title -cne $titles[$i] -or $c.width -ne $b.x2-$b.x1 -or $c.width -le 0 -or $c.minimum -le 0) {throw 'Actual native header order or allocation differs from grid publication.'}
        if(!$c.manual) {
            if($c.width -lt $c.minimum) {throw 'Automatic grid column undercut its minimum.'}
            $labels=@($c.labels|Where-Object text -CEQ $titles[$i])
            if($labels.Count -ne 1 -or $labels[0].required_width -le 0 -or $labels[0].bounds.x2-$labels[0].bounds.x1 -lt $labels[0].required_width) {throw 'An automatic native header clips its actual natural glyph extent.'}
        }
        $floor+=$(if(!$c.manual -and $i -in @(5,6,$textIndex)){$c.minimum}else{$c.width})
    }
    $available=$g.view_width-$g.splitter_width
    if(!$g.columns[$textIndex].manual -and $total -ne [Math]::Max($floor,$available)) {throw 'Automatic Text leaves a gap or introduces unnecessary horizontal overflow.'}
    foreach($row in $g.rows) {
        $labels=@($row.labels | Where-Object {
            $gutter=$row.fold_bounds
            !$gutter -or $_.bounds.x1 -ne $gutter.x1 -or $_.bounds.x2 -ne $gutter.x2 -or
                $_.bounds.y1 -ne $gutter.y1 -or $_.bounds.y2 -ne $gutter.y2
        } | Sort-Object {$_.bounds.x1})
        if($labels.Count -ne $titles.Count) {throw 'Realized grid row lost a native cell.'}
        for($i=0;$i -lt 5;$i++) {if(!$g.columns[$i].manual -and $labels[$i].bounds.x2-$labels[$i].bounds.x1 -lt $labels[$i].required_width) {throw 'Automatic numeric cell clips its actual glyphs.'}}
    }
    return $Sample
}
function Grid-Content($Sample,$Events,[int]$Active,[int[]]$Selected) {
    if(($Sample.state.ass.events -join "`n") -cne ($Events -join "`n") -or ($Sample.state.ass.styles -join "`n") -cne ($script:gridStyles -join "`n")) {throw 'Complete live ASS events/styles differ from the independent fixture/edit oracle.'}
    if($Sample.state.document.active_row -ne $Active -or ($Sample.state.document.selected_rows -join ',') -cne ($Selected -join ',') -or
        (@($Sample.state.grid.rows|Where-Object selected|ForEach-Object index) -join ',') -cne (@($Sample.state.grid.rows|Where-Object {$_.index -in $Selected}|ForEach-Object index) -join ',')) {throw 'Document active/selected rows and native selected cells disagree.'}
}
function Grid-NoSizingWork($After,$Before) {
    foreach($field in 'metadata_scanned_rows','metadata_updated_rows','text_measurements') {if($After.state.grid.$field -ne $Before.state.grid.$field) {throw ('Navigation or text unexpectedly performed column-sizing work: '+$field)}}
}
function Grid-PreserveEditor($After,$Before) {
    if(($After.state.document|ConvertTo-Json -Depth 8 -Compress) -cne ($Before.state.document|ConvertTo-Json -Depth 8 -Compress) -or
        ($After.state.ass|ConvertTo-Json -Depth 8 -Compress) -cne ($Before.state.ass|ConvertTo-Json -Depth 8 -Compress) -or $After.state.grid.anchor_row -ne $Before.state.grid.anchor_row -or
        [TimeSpan]::Parse($After.state.grid.fields.end.text,[Globalization.CultureInfo]::InvariantCulture) -ne [TimeSpan]::Parse($Before.state.grid.fields.end.text,[Globalization.CultureInfo]::InvariantCulture)) {throw 'A layout-only operation changed complete document/history, pending timing, bookmark or selection anchor.'}
}
function Grid-Target($Sample,$Bounds) {
    $w=Entry-Window $Sample.tree;$b=$Bounds;$mainGeometry=Grid-MainClient $Sample
    if(!(Grid-InMainClient $mainGeometry $b) -or !(Entry-Visible ([pscustomobject]@{bounds=$b}) $w)) {throw 'Native grid input target is not fully inside the owned client.'}
    return [pscustomobject]@{node=[pscustomobject]@{bounds=$b};window=$w}
}
function Grid-Focus($Sample,[int]$Row) {
    $matches=@($Sample.state.grid.rows|Where-Object index -EQ $Row)
    if($matches.Count -ne 1) {throw 'Expected grid row is not uniquely realized.'}
    $b=$matches[0].bounds;$v=$Sample.state.grid.viewport
    $target=@{x1=[Math]::Max($b.x1,$v.x1)+4;x2=[Math]::Min($b.x2,$v.x2)-4;y1=[Math]::Max($b.y1,$v.y1);y2=[Math]::Min($b.y2,$v.y2)}
    Entry-ClickTarget (Grid-Target $Sample $target)
}
function Grid-Field($Sample,[string]$Name) {
    if($Name -ceq 'body') {
        $bodies=@(Grid-NativeBodies $Sample $Sample.state.grid.fields.body.text)
        if($bodies.Count -ne 1){throw 'Body input requires its unique bound native DocumentViewer.'}
        return Grid-Target $Sample $bodies[0].viewer.bounds
    }
    return Grid-Target $Sample $Sample.state.grid.fields.$Name.bounds
}
function Grid-Widths($Sample) {return ($Sample.state.grid.columns.width -join ',')}
function Grid-Manual($Sample,$Baseline) {
    $textIndex=$Sample.state.grid.columns.Count-1
    for($i=0;$i -lt $Sample.state.grid.columns.Count;$i++) {if($Sample.state.grid.columns[$i].manual -ne ($i -in @(5,$textIndex)) -or ($i -in @(5,$textIndex) -and $Sample.state.grid.columns[$i].width -ne $Baseline.state.grid.columns[$i].width)) {throw 'Font, resize, history or document replacement changed manual column ownership/width.'}}
}
function Grid-EditEvent($Events,[int]$Row,[int]$Field,[string]$Value) {$parts=$Events[$Row].Split(',',10);$parts[$Field]=$Value;$Events[$Row]=$parts -join ','}
function Grid-History([string]$Id,[string]$Key,$Events,[int]$Active,[int[]]$Selected,[bool]$Dirty) {
    $before=Grid-Observe ($Id+'-before');Entry-Key $Key
    $s=Grid-Wait $Id {param($x) $x.document.revision -gt $before.state.document.revision}
    Grid-Content $s $Events $Active $Selected
    if($s.state.document.modified -ne $Dirty -or $s.state.document.draft -or $s.state.grid.anchor_row -ne $Active) {throw 'Undo/Redo did not restore the expected dirty checkpoint, history anchor and committed content.'}
    return Grid-Geometry $s
}
function Grid-ContextTarget($Sample,[string]$Command) {
    $context=$Sample.state.grid.context;$item=$context.commands.$Command
    if(!$context.open -or !$context.visible -or !$context.enabled -or !$item -or !$item.enabled -or $context.process_id -ne $session.Process.Id -or $context.dpi -le 0) {throw 'The current grid context command has no enabled owned native popup.'}
    $popups=@($Sample.tree.Popups|Where-Object windowId -CEQ $context.window_id)
    if($popups.Count -ne 1) {throw 'The grid context popup does not match one Controls window.'}
    $hits=@(Entry-Nodes $popups[0] | Where-Object {
        $b=$_.node.bounds; $target=$item.bounds
        $_.node.control -ceq 'MenuItemButton' -and $b.x1 -eq $target.x1 -and $b.y1 -eq $target.y1 -and $b.x2 -eq $target.x2 -and $b.y2 -eq $target.y2
    })
    if($hits.Count -ne 1 -or !(Entry-Visible $hits[0].node $popups[0])) {throw 'The grid context command has no unique visible native control.'}
    $bounds=$hits[0].node.bounds
    foreach($ancestor in $hits[0].ancestors) {$b=$ancestor.bounds;if($b.x2 -le $b.x1 -or $b.y2 -le $b.y1 -or $bounds.x1 -lt $b.x1 -or $bounds.y1 -lt $b.y1 -or $bounds.x2 -gt $b.x2 -or $bounds.y2 -gt $b.y2){throw 'The grid context target is clipped by an ancestor.'}}
    $client=$session.OwnedClientBounds([long]$context.hwnd);$dpi=$session.OwnedWindowDpi([long]$context.hwnd)
    if($dpi -ne $context.dpi -or $client.Right -ne $context.client.x2 -or $client.Bottom -ne $context.client.y2 -or $bounds.x1 -lt 0 -or $bounds.y1 -lt 0 -or [long]$bounds.x2*$dpi -gt [long]$client.Right*96 -or [long]$bounds.y2*$dpi -gt [long]$client.Bottom*96) {throw 'The complete grid context command is not inside its observed native client.'}
    $inventory=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle));$native=@($inventory|Where-Object {$_.Handle -eq $context.hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled})
    if($native.Count -ne 1) {throw 'The grid context popup is not one enabled current-process native window.'}
    $current=$native[0];$visited=@{}
    while($current.Handle -ne $Sample.state.hwnd) {
        if($visited.ContainsKey([string]$current.Handle) -or $visited.Count -ge $inventory.Count) {throw 'The grid context popup owner chain is cyclic.'}
        $visited[[string]$current.Handle]=$true;$owners=@($inventory|Where-Object {$_.Handle -eq $current.Owner -and $_.ProcessId -eq $session.Process.Id -and $_.Visible})
        if($owners.Count -ne 1) {throw 'The grid context popup is not owned by the current main window.'};$current=$owners[0]
    }
    Entry-CaptureImage 'grid-context-command' $Sample.tree -NativeWindow $popups[0]
    return [pscustomobject]@{node=$hits[0].node;window=$popups[0]}
}
function Grid-File([string]$Path,$Events,[string]$Id) {
    $bytes=[IO.File]::ReadAllBytes($Path);$raw=[Text.UTF8Encoding]::new($false,$true).GetString($bytes).TrimStart([char]0xfeff);$lines=$raw -split '\r?\n'
    if((@($lines|Where-Object {$_ -match '^(Dialogue|Comment):'}) -join "`n") -cne ($Events -join "`n") -or
        (@($lines|Where-Object {$_ -match '^Style:'}) -join "`n") -cne ($script:gridStyles -join "`n")) {throw 'Complete saved ASS differs from the independent event/style oracle.'}
    foreach($info in $script:gridInfo) {if($info -cnotin $lines) {throw 'Saving changed original Script Info.'}}
    if(@($lines|Where-Object {$_ -match '^\[(Fonts|Graphics|Aegisub Extradata)\]$|^(Video File|Audio File|Timecodes File): .+'}).Count) {throw 'Grid workflow introduced unexpected attachments or associated media.'}
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($script:gridInput)) -cne $script:gridInputBytes) {throw 'Normal Save As changed the original long ASS input.'}
    [IO.File]::WriteAllBytes((Join-Path $outputPath ($Id+'.ass')),$bytes)
    return [Convert]::ToBase64String($bytes)
}
function Entry-Scenario {
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=1}};Discord=@{Enabled=$false};Path=@{Last=@{Subtitles=$outputPath}};Subtitle=@{Grid=@{'Font Face'='Tahoma';'Font Size'=11;'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"app/options":["Alt-O"],"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"],"edit/line/delete":["Delete"],"gacui/edit/apply":["Alt-A"]}}')
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-visual-workflow.ass.in'))
    $header=(@($template -split '\r?\n'|Where-Object {$_ -notmatch '^(Dialogue|Comment):'}) -join "`n").TrimEnd()
    $script:gridLongStyle='Longest字幕样式前後Ω';$script:gridEditedStyle='Edited多行样式前後漢字ΩΩΩ';$script:gridLongActor='Longest登场人物🌏Ω'
    $style=(@($template -split '\r?\n'|Where-Object {$_ -match '^Style: Default,'}))[0]
    $extra=@($style.Replace('Style: Default,','Style: '+$gridLongStyle+','),$style.Replace('Style: Default,','Style: '+$gridEditedStyle+','))
    $header=$header.Replace('[Events]',($extra -join "`n")+"`n`n[Events]")
    $script:gridStyles=@($header -split '\r?\n'|Where-Object {$_ -match '^Style:'});$script:gridInfo=@('ScriptType: v4.00+','Title: Entry visual and dictionaries Ω','PlayResX: 320','PlayResY: 180')
    $events=@(for($i=0;$i -lt 320;$i++) {
        if($i -eq 319) {'Dialogue: 2147483647,9:59:58.00,9:59:59.99,'+$gridLongStyle+','+$gridLongActor+',12,23,34,fx,{\i1}Longest row café 🌏'}
        else {'Dialogue: 0,0:00:01.00,0:00:03.00,Default,'+$(if($i%2){'甲'}else{''})+',0,0,0,,{\i1}Grid row '+$i.ToString('D3')+' café 😀'}
    })
    $original=@($events);$script:gridInput=Join-Path $outputPath 'long-input.ass';$other=Join-Path $outputPath 'other.ass';$savedPath=Join-Path $outputPath 'grid-edited Ω😀.ass'
    [IO.File]::WriteAllText($gridInput,$header+"`n"+($events -join "`n"));$script:gridInputBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput))
    $otherEvents=@($events[0],$events[1],$events[2]);[IO.File]::WriteAllText($other,$header+"`n"+($otherEvents -join "`n"))
    $null=Entry-Start 'grid';$session.Resize(1920,1000);Entry-Picker $gridInput
    $initial=Grid-WaitDocumentBinding 'initial' $gridInput 320;$null=Grid-Geometry $initial
    $script:gridIdentity=@{instance=$initial.state.grid.instance;hwnd=$initial.state.hwnd;window=$initial.state.window_id}
    Grid-Content $initial $events 0 @(0)
    if($initial.state.document.modified -or $initial.state.document.can_undo -or $initial.state.document.can_redo -or @($initial.state.grid.rows|Where-Object index -EQ 319).Count -or $initial.state.grid.columns[5].width -le $initial.state.grid.columns[5].minimum -or $initial.state.grid.columns[6].width -le $initial.state.grid.columns[6].minimum) {throw 'Initial clean long document lacks offscreen metadata maxima or automatic columns.'}
    Entry-Evidence 'EntryGridLongDocumentAndOffscreenMetadata' $initial.tree -Image
    if($initial.state.grid.columns.Count -eq 12) {
        if($initial.state.grid.PSObject.Properties.Name -cnotcontains 'context') {throw 'The twelve-column grid did not publish context popup observation.'}
        Grid-Focus $initial 0;Entry-Key 'Shift+Down'
        $beforeContext=Grid-Wait 'context-multiselection' {param($s) $s.document.active_row -eq 1 -and ($s.document.selected_rows -join ',') -ceq '0,1'}
        $row=@($beforeContext.state.grid.rows|Where-Object index -EQ 2);if($row.Count -ne 1){throw 'Context test needs one visible unselected row.'}
        $b=$row[0].bounds;$v=$beforeContext.state.grid.viewport
        $rowTarget=@{x1=[Math]::Max($b.x1,$v.x1)+4;x2=[Math]::Min($b.x2,$v.x2)-4;y1=[Math]::Max($b.y1,$v.y1);y2=[Math]::Min($b.y2,$v.y2)}
        $point=Entry-Point (Grid-Target $beforeContext $rowTarget)
        $null=Entry-Request 'IO' $beforeContext.state.window_id ('!RightClick:'+($point -join ','))
        $opened=Grid-Wait 'context-right-open' {param($s) $s.grid.context.open};Grid-Content $opened $events 1 @(0,1)
        if(($opened.state.ass.row_ids -join ',') -cne ($beforeContext.state.ass.row_ids -join ',')) {throw 'Right-click changed source identities.'}
        Entry-ClickTarget (Grid-ContextTarget $opened 'edit/line/duplicate')
        $duplicated=Grid-Wait 'context-duplicate' {param($s) $s.grid.total_rows -eq 322}
        $duplicateEvents=@($events[0],$events[1],$events[0],$events[1])+@($events[2..319]);Grid-Content $duplicated $duplicateEvents 2 @(2,3)
        if(($duplicated.state.ass.row_ids[0..1] -join ',') -cne ($beforeContext.state.ass.row_ids[0..1] -join ',') -or
            $duplicated.state.ass.row_ids[2] -in $beforeContext.state.ass.row_ids -or $duplicated.state.ass.row_ids[3] -in $beforeContext.state.ass.row_ids -or
            $duplicated.state.ass.row_ids[2] -eq $duplicated.state.ass.row_ids[3]) {throw 'Context duplicate did not duplicate exactly the original selection with new line identities.'}
        Entry-Key 'Ctrl+Z';$undone=Grid-Wait 'context-duplicate-undo' {param($s) $s.document.revision -gt $duplicated.state.document.revision}
        Grid-Content $undone $events 1 @(0,1);if($undone.state.document.modified){throw 'One Undo did not restore the clean multi-selection checkpoint.'}
        $redone=Grid-History 'context-duplicate-redo' 'Ctrl+Y' $duplicateEvents 2 @(2,3) $true
        Entry-Key 'Ctrl+Z';$initial=Grid-Wait 'context-duplicate-restore' {param($s) $s.document.revision -gt $redone.state.document.revision}
        Grid-Content $initial $events 1 @(0,1);if($initial.state.document.modified){throw 'Context history did not return to the clean checkpoint.'}
        Grid-Focus $initial 0;Entry-Key 'Shift+F10';$keyboard=Grid-Wait 'context-keyboard-open' {param($s) $s.grid.context.open}
        Grid-Content $keyboard $events 0 @(0);$null=Grid-ContextTarget $keyboard 'edit/line/duplicate';Entry-Key 'Esc'
        $initial=Grid-Wait 'context-cancel' {param($s) !$s.grid.context.open};Grid-Content $initial $events 0 @(0)
        Entry-Evidence 'EntryGridContextSelectionDuplicateUndoRedoAndCancel' $initial.tree -Image
    }
    Grid-Focus $initial 0;Entry-Key 'End';$bottom=Grid-Wait 'navigate-end' {param($s) $s.document.active_row -eq 319};Grid-NoSizingWork $bottom $initial
    $short=@($events[0..318]);Entry-Key 'Delete';$deleted=Grid-Wait 'delete-longest' {param($s) $s.grid.total_rows -eq 319};$null=Grid-Geometry $deleted;Grid-Content $deleted $short 318 @(318)
    if($deleted.state.grid.columns[5].width -ge $initial.state.grid.columns[5].width -or $deleted.state.grid.columns[6].width -ge $initial.state.grid.columns[6].width) {throw 'Deleting the unique offscreen maxima did not shrink automatic metadata columns.'}
    $restored=Grid-History 'undo-longest-delete' 'Ctrl+Z' $events 319 @(319) $false
    if((Grid-Widths $restored) -cne (Grid-Widths $initial)) {throw 'Deletion Undo failed to restore automatic widths.'}
    $null=Grid-History 'redo-longest-delete' 'Ctrl+Y' $short 318 @(318) $true
    $restored=Grid-History 'restore-longest' 'Ctrl+Z' $events 319 @(319) $false
    Entry-Evidence 'EntryGridLongestDeletionRestoresSelectionAndColumns' $restored.tree -Image
    Grid-Focus $restored 319;Entry-Key 'Home';$top=Grid-Wait 'navigate-home' {param($s) $s.document.active_row -eq 0};Grid-NoSizingWork $top $restored
    $p=Entry-Point (Grid-Target $top $top.state.grid.rows[0].bounds)
    $null=Entry-Request 'IO' $top.state.window_id ('!MouseMove:'+($p -join ','));$null=Entry-Request 'IO' $top.state.window_id '!MouseWheelDown:3'
    $scrolled=Grid-Wait 'native-scroll' {param($s) $s.grid.first_visible_row -gt 0};Grid-NoSizingWork $scrolled $top;Grid-Content $scrolled $events 0 @(0)
    Entry-Key 'Home';$top=Grid-Wait 'scroll-home' {param($s) $s.grid.first_visible_row -eq 0};Grid-NoSizingWork $top $scrolled;$body=$events[0].Split(',',10)[9]
    Entry-ClickTarget (Grid-Field $top 'body');Entry-Key 'Ctrl+End';$beforeText=Grid-Observe 'text-baseline'
    $null=Entry-Request 'IO' $beforeText.state.window_id '!Type: Ж😀';$text=Grid-Wait 'unicode-text' {param($s) $s.document.revision -gt $beforeText.state.document.revision}
    Grid-EditEvent $events 0 9 ($body+' Ж😀');Grid-Content $text $events 0 @(0);Visual-Bookmark $text ($body+' Ж😀') ($body.Length+4) ($body.Length+4);Grid-NoSizingWork $text $beforeText
    $null=Grid-History 'unicode-undo' 'Ctrl+Z' $original 0 @(0) $false
    $text=Grid-History 'unicode-redo' 'Ctrl+Y' $events 0 @(0) $true
    Entry-Evidence 'EntryGridNavigationAndTextAvoidSizingWork' $text.tree -Image
    Grid-Focus $text 0;Entry-Key 'Shift+Down';Entry-Key 'Shift+Down';$multi=Grid-Wait 'multirow-selection' {param($s) ($s.document.selected_rows -join ',') -ceq '0,1,2'};Grid-Content $multi $events 2 @(0,1,2)
    if($multi.state.grid.anchor_row -ne 0) {throw 'Native range selection lost its starting anchor.'}
    $beforeMetadata=@($events);$actor='Edited人物 café 😀Ω'
    Entry-TypeTarget (Grid-Field $multi 'actor') $actor;Entry-Key 'Enter';$actorEdit=Grid-Wait 'multirow-actor' {param($s) $s.document.revision -gt $multi.state.document.revision}
    foreach($row in 0,1,2) {Grid-EditEvent $events $row 4 $actor};Grid-Content $actorEdit $events 2 @(0,1,2)
    if($actorEdit.state.grid.metadata_scanned_rows -ne $multi.state.grid.metadata_scanned_rows -or $actorEdit.state.grid.metadata_updated_rows-$multi.state.grid.metadata_updated_rows -ne 3 -or $actorEdit.state.grid.text_measurements -le $multi.state.grid.text_measurements) {throw 'Known multirow actor edit did not update exactly selected IDs and newly introduced name measurements.'}
    $beforeStyle=@($events);Entry-ClickTarget (Grid-Field $actorEdit 'style')
    $popup=Entry-Wait {param($t) @(foreach($p in $t.Popups){Entry-Nodes $p|Where-Object {(Entry-NodeText $_.node) -ceq $gridEditedStyle}}).Count -eq 1}
    $choice=@(foreach($p in $popup.Popups){Entry-Nodes $p|Where-Object {(Entry-NodeText $_.node) -ceq $gridEditedStyle}})[0];Entry-ClickTarget $choice
    $styleEdit=Grid-Wait 'multirow-style' {param($s) $s.document.revision -gt $actorEdit.state.document.revision};foreach($row in 0,1,2){Grid-EditEvent $events $row 3 $gridEditedStyle};Grid-Content $styleEdit $events 2 @(0,1,2)
    if($styleEdit.state.grid.metadata_scanned_rows -ne $actorEdit.state.grid.metadata_scanned_rows -or $styleEdit.state.grid.metadata_updated_rows-$actorEdit.state.grid.metadata_updated_rows -ne 3) {throw 'Known multirow style edit rescanned document or changed nonselected rows.'}
    $null=Grid-History 'metadata-undo' 'Ctrl+Z' $beforeMetadata 2 @(0,1,2) $true
    $styleEdit=Grid-History 'metadata-redo' 'Ctrl+Y' $events 2 @(0,1,2) $true
    Entry-Evidence 'EntryGridMultirowMetadataCommitsAndUndoRedo' $styleEdit.tree -Image
    Entry-TypeTarget (Grid-Field $styleEdit 'end') '0:00:02.87';$draft=Grid-Wait 'pending-timing' {param($s) $s.document.draft}
    Grid-Content $draft $events 2 @(0,1,2)
    if($draft.state.document.committed_revision -ne $styleEdit.state.document.committed_revision -or $draft.state.grid.fields.end.text -cne '0:00:02.87') {throw 'Staging native timing changed committed history or failed to retain pending text.'}
    $styleEdit=$draft
    $textIndex=$styleEdit.state.grid.columns.Count-1
    foreach($index in 5,$textIndex) {
        $s=Grid-Observe ('splitter-'+$index);$b=$s.state.grid.columns[$index].splitter;$p=Entry-Point (Grid-Target $s $b);$delta=if($index -eq $textIndex){-60}else{30};$end=@(($p[0]+$delta),$p[1])
        $null=Entry-Request 'IO' $s.state.window_id ('!MouseMove:'+($p -join ','));$null=Entry-Request 'IO' $s.state.window_id ('!LeftDown:'+($p -join ','));$null=Entry-Request 'IO' $s.state.window_id ('!MouseMove:'+($end -join ','));$null=Entry-Request 'IO' $s.state.window_id ('!LeftUp:'+($end -join ','))
        $manual=Grid-Wait ('manual-'+$index) {param($x) $x.grid.columns[$index].manual}
        if(($delta -gt 0 -and $manual.state.grid.columns[$index].width -le $s.state.grid.columns[$index].width) -or ($delta -lt 0 -and $manual.state.grid.columns[$index].width -ge $s.state.grid.columns[$index].width)) {throw 'Native splitter gesture failed to resize its column in the requested direction.'}
    }
    Grid-Manual $manual $manual;Grid-Content $manual $events 2 @(0,1,2);Grid-PreserveEditor $manual $styleEdit;Entry-Evidence 'EntryGridNativeManualSplittersPreserveOwnership' $manual.tree -Image
    $sizes=@(@(1100,900),@(1920,1000),@(1100,900),@(1920,1000));$overflow=$false
    foreach($size in $sizes) {
        $previous=Grid-Observe 'resize-before';$session.Resize($size[0],$size[1]);$resized=Grid-Wait ('resize-'+$size[0]) {param($x) $x.video.native_client_bounds.x2 -ne $previous.state.video.native_client_bounds.x2}
        $null=Grid-Geometry $resized;Grid-Manual $resized $manual;Grid-Content $resized $events 2 @(0,1,2);Grid-NoSizingWork $resized $manual;Grid-PreserveEditor $resized $manual
        if(($resized.state.grid.columns.width|Measure-Object -Sum).Sum -gt $resized.state.grid.view_width-$resized.state.grid.splitter_width){$overflow=$true}
    }
    if(!$overflow -or (Grid-Widths $resized) -cne (Grid-Widths $manual)) {throw 'Bounded native resize did not exercise intentional overflow or accumulated width drift.'}
    Entry-Evidence 'EntryGridBoundedResizeRoundTripsPreserveDocument' $resized.tree -Image
    $beforePreferences=$resized;$null=Entry-Preferences;Entry-Page 'Interface';Entry-Form 'Font Size (pt)' '15';Entry-Click 'Apply' 'Preferences';$null=Entry-ClosePreferences
    $font=Grid-Wait 'font-applied' {param($s) $s.grid.font_size -eq 20};Grid-Manual $font $manual;Grid-Content $font $events 2 @(0,1,2);Grid-PreserveEditor $font $beforePreferences
    if(($font.state.document|ConvertTo-Json -Depth 6 -Compress) -cne ($beforePreferences.state.document|ConvertTo-Json -Depth 6 -Compress) -or $font.state.grid.metadata_scanned_rows -ne $resized.state.grid.metadata_scanned_rows -or $font.state.grid.text_measurements -le $resized.state.grid.text_measurements) {throw 'Font preference changed editor state, rescanned metadata or failed to remeasure native names.'}
    Entry-Click 'Exact';$exact=Grid-Wait 'exact-format' {param($s) $s.grid.time_mode -ne $font.state.grid.time_mode};Grid-Manual $exact $manual;$null=Grid-Geometry $exact;Grid-Content $exact $events 2 @(0,1,2);Grid-PreserveEditor $exact $font
    Entry-Click 'ASS';$ass=Grid-Wait 'ass-format' {param($s) $s.grid.time_mode -eq $font.state.grid.time_mode};Grid-Manual $ass $manual
    $null=Entry-Preferences;Entry-Page 'Interface';Entry-Form 'Font Size (pt)' '11';Entry-Click 'Apply' 'Preferences';$null=Entry-ClosePreferences
    $back=Grid-Wait 'font-restored' {param($s) $s.grid.font_size -eq 15};Grid-Manual $back $manual
    if((Grid-Widths $back) -cne (Grid-Widths $manual)) {throw 'Font/time-format roundtrip accumulated adaptive width drift.'}
    Entry-Evidence 'EntryGridPreferencesFontAndTimeModePreserveManualWidths' $back.tree -Image
    $beforeTiming=@($events);Entry-Key 'Alt+A';$applied=Grid-Wait 'apply-retained-timing' {param($s) !$s.document.draft -and $s.document.committed_revision -gt $back.state.document.committed_revision}
    foreach($row in 0,1,2){Grid-EditEvent $events $row 2 '0:00:02.87'};Grid-Content $applied $events 2 @(0,1,2);Grid-Manual $applied $manual
    Entry-Picker $savedPath -SaveAs;$saved=Grid-Wait 'saved' {param($s) !$s.document.modified -and $s.document.path -ceq $savedPath};Grid-Content $saved $events 2 @(0,1,2);Grid-Manual $saved $manual
    $disk=Grid-File $savedPath $events 'normal-save-as'
    $null=Grid-History 'saved-timing-undo' 'Ctrl+Z' $beforeTiming 2 @(0,1,2) $true
    $null=Grid-History 'saved-metadata-undo' 'Ctrl+Z' $beforeMetadata 2 @(0,1,2) $true
    $oldest=Grid-History 'saved-text-undo' 'Ctrl+Z' $original 0 @(0) $true
    if($oldest.state.document.can_undo -or !$oldest.state.document.can_redo) {throw 'Full saved history traversal did not reach the original document state.'}
    $null=Grid-History 'saved-text-redo' 'Ctrl+Y' $beforeMetadata 2 @(0,1,2) $true
    $null=Grid-History 'saved-metadata-redo' 'Ctrl+Y' $beforeTiming 2 @(0,1,2) $true
    $saved=Grid-History 'saved-timing-redo' 'Ctrl+Y' $events 2 @(0,1,2) $false
    if((Grid-File $savedPath $events 'saved-history-disk') -cne $disk -or !$saved.state.document.can_undo -or $saved.state.document.can_redo) {throw 'Saved checkpoint traversal changed disk or history availability.'}
    Entry-Evidence 'EntryGridSaveAsPreservesCompleteAssAndHistory' $saved.tree -Image
    Entry-Picker $other;$replacement=Grid-WaitDocumentBinding 'other-document' $other 3;Grid-Manual $replacement $manual;Grid-Content $replacement $otherEvents 0 @(0)
    if($replacement.state.document.modified -or $replacement.state.document.can_undo -or $replacement.state.document.can_redo -or $replacement.state.grid.columns[6].width -ge $saved.state.grid.columns[6].width) {throw 'Same-instance document replacement retained history or stale automatic actor maxima.'}
    Entry-Picker $savedPath;$reopen=Grid-WaitDocumentBinding 'saved-reopened' $savedPath 320;Grid-Manual $reopen $manual;Grid-Content $reopen $events 0 @(0)
    Visual-Bookmark $reopen $events[0].Split(',',10)[9] 0 0
    if($reopen.state.document.modified -or $reopen.state.document.can_undo -or $reopen.state.document.can_redo -or (Grid-Widths $reopen) -cne (Grid-Widths $saved)) {throw 'Returning to saved document did not restore automatic columns with clean history.'}
    Entry-Evidence 'EntryGridReplacementAndReturnRecomputeAutomaticColumns' $reopen.tree -Image
    $active=$reopen.state.document.active_row;$oldBody=$events[$active].Split(',',10)[9];Entry-ClickTarget (Grid-Field $reopen 'body');Entry-Key 'Ctrl+End';$null=Entry-Request 'IO' $reopen.state.window_id '!Type: Ω😀'
    $finalEvents=@($events);Grid-EditEvent $finalEvents $active 9 ($oldBody+' Ω😀');$edit=Grid-Wait 'reopened-edit' {param($s) $s.document.modified};Grid-Content $edit $finalEvents $active @($active);Grid-NoSizingWork $edit $reopen;Visual-Bookmark $edit ($oldBody+' Ω😀') ($oldBody.Length+4) ($oldBody.Length+4)
    $null=Grid-History 'reopened-undo' 'Ctrl+Z' $events $active @($active) $false;$redo=Grid-History 'reopened-redo' 'Ctrl+Y' $finalEvents $active @($active) $true
    if((Grid-File $savedPath $events 'before-continued-save') -cne $disk) {throw 'Reopened editing changed disk before Save.'}
    Entry-Key 'Ctrl+S';$final=Grid-Wait 'continued-saved' {param($s) !$s.document.modified};Grid-Manual $final $manual;Grid-Content $final $finalEvents $active @($active);$finalDisk=Grid-File $savedPath $finalEvents 'continued-saved'
    Entry-Evidence 'EntryGridReopenedUnicodeUndoRedoSaveAndNormalExit' $final.tree -Image;Entry-Stop
    if((Grid-File $savedPath $finalEvents 'normal-exit') -cne $finalDisk) {throw 'Normal entry shutdown changed final ASS bytes.'}
}
