function Char-ViewportReadiness($Window,$NativeBounds,[string[]]$Catalog,[string[]]$Labels,[ValidateSet('Head','End')][string]$Viewport,[string]$ExpectedWindow='') {
    if($Window.title -cne 'Choose character set' -or !$Window.windowId -or ($ExpectedWindow -and $Window.windowId -cne $ExpectedWindow)){throw 'Charset viewport changed its exact owned modal identity or title.'}
    $items=@(Entry-Nodes $Window|Where-Object {$_.node.elementText -and @($_.ancestors|Where-Object control -match 'TextList').Count}|Sort-Object {$_.node.bounds.y1})
    $resultView=[pscustomobject]@{ready=$false;reason='awaiting complete realized list layout';rows=@()}
    $listOwner=$null;$previousBottom=$null;$previousIndex=-1;$rowHeight=$null;$viewportClip=$null;$firstTop=$null
    foreach($item in $items) {
        $list=@($item.ancestors|Where-Object control -match 'TextList')
        $background=@($item.ancestors|Where-Object control -ceq 'ListItemBackground')
        if($list.Count -ne 1 -or $background.Count -ne 1){return $resultView}
        if(!$listOwner){$listOwner=$list[0]}elseif(![object]::ReferenceEquals($listOwner,$list[0])){return $resultView}
        $backgroundIndex=[Array]::IndexOf($item.ancestors,$background[0])
        if($backgroundIndex -lt 2){return $resultView}
        $clip=[pscustomobject]@{x1=$Window.bounds.x1;y1=$Window.bounds.y1;x2=$Window.bounds.x2;y2=$Window.bounds.y2}
        foreach($bounds in @($NativeBounds)+@($item.ancestors[0..($backgroundIndex-2)]|ForEach-Object bounds)) {
            if(!$bounds -or $bounds.x2 -le $bounds.x1 -or $bounds.y2 -le $bounds.y1){return $resultView}
            $clip.x1=[Math]::Max($clip.x1,$bounds.x1);$clip.y1=[Math]::Max($clip.y1,$bounds.y1)
            $clip.x2=[Math]::Min($clip.x2,$bounds.x2);$clip.y2=[Math]::Min($clip.y2,$bounds.y2)
        }
        if($clip.x2 -le $clip.x1 -or $clip.y2 -le $clip.y1){return $resultView}
        $allocation=$background[0].bounds
        if(!$allocation -or $allocation.x2 -le $allocation.x1 -or $allocation.y2 -le $allocation.y1){return $resultView}
        if($allocation.y2 -le $clip.y1 -or $allocation.y1 -ge $clip.y2){continue}
        if($viewportClip -and ($clip.x1 -ne $viewportClip.x1 -or $clip.y1 -ne $viewportClip.y1 -or $clip.x2 -ne $viewportClip.x2 -or $clip.y2 -ne $viewportClip.y2)){return $resultView}
        $viewportClip=$clip;$height=$allocation.y2-$allocation.y1
        if($null -ne $rowHeight -and $height -ne $rowHeight){return $resultView};$rowHeight=$height
        $text=Entry-NodeText $item.node;$index=[Array]::IndexOf($Catalog,$text)
        if($index -le $previousIndex -or ($null -ne $previousBottom -and $allocation.y1 -ne $previousBottom)){return $resultView}
        if(!(Entry-Visible $item.node ([pscustomobject]@{bounds=$allocation}))){return $resultView}
        if(($allocation.y1 -ge $clip.y1 -and $allocation.y2 -le $clip.y2) -or $text -cin $Labels) {
            foreach($bounds in @($Window.bounds,$NativeBounds)+@($item.ancestors|ForEach-Object bounds)) {
                if(!(Entry-Visible $item.node ([pscustomobject]@{bounds=$bounds}))){return $resultView}
            }
        }
        if($null -eq $firstTop){$firstTop=$allocation.y1}
        $resultView.rows+=@{text=$text;bounds=$item.node.bounds;allocation=$allocation}
        $previousIndex=$index;$previousBottom=$allocation.y2
    }
    if(!$resultView.rows.Count -or [Math]::Max(0,$firstTop-$viewportClip.y1) -ge $rowHeight -or [Math]::Max(0,$viewportClip.y2-$previousBottom) -ge $rowHeight){return $resultView}
    if($Viewport -ceq 'Head' -and $resultView.rows[0].text -cne 'Local'){return $resultView}
    if($Viewport -ceq 'End' -and $resultView.rows[-1].text -cne 'Western (Windows-1252)'){return $resultView}
    $required=@($resultView.rows.text|Where-Object {$_ -cin $Labels})
    if(($required -join "`n") -cne ($Labels -join "`n")){return $resultView}
    $resultView.ready=$true;$resultView.reason='contiguous actual row allocations cover viewport, ordered catalog labels, same list owner and target ancestor/native clips'
    return $resultView
}
function Char-Dialog([string]$Id,[string[]]$Labels=@('Local','Unicode (UTF-8)','Unicode (UTF-16)','Unicode (UTF-16BE)','Unicode (UTF-16LE)'),[Diagnostics.Stopwatch]$DialogDeadline=$null,[string]$ExpectedWindow='',[ValidateSet('Head','End')][string]$Viewport='Head',[ValidateSet('Worker','TextFrontend')][string]$PendingPhase='Worker') {
    if(!$DialogDeadline){$DialogDeadline=[Diagnostics.Stopwatch]::StartNew()}
    $catalog=@(Get-Content (Join-Path $repo 'libaegisub/include/libaegisub/charsets.def')|ForEach-Object {if($_ -cmatch '^ADD\("([^"]+)"'){$Matches[1]}})
    $viewportState=$null
    $tree=Entry-Wait {
        param($t)
        if($DialogDeadline.Elapsed.TotalSeconds -ge 5){throw 'Charset dialog exceeded its original non-resettable five-second readiness.'}
        $windows=@($t.SubWindows|Where-Object title -ceq 'Choose character set')
        if($windows.Count -gt 1){throw 'Charset viewport readiness observed multiple modal Controls identities.'}
        if(!$windows.Count -or !$windows[0].composition){return $false}
        $candidate=$windows[0]
        if($ExpectedWindow -and $candidate.windowId -cne $ExpectedWindow){throw 'Charset viewport changed its owned modal identity while scrolling.'}
        $ownerHandle=$session.ValidateEntryWindow($t.MainWindow.windowId)
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
        $track=@($tops|Where-Object {$_.Class -ceq 'VczhWindow' -and $_.Text -ceq 'Choose character set'})
        $owners=@($tops|Where-Object {$_.Handle -eq $ownerHandle})
        if($track.Count -ne 1 -or !$track[0].Enabled -or $track[0].Owner -ne $ownerHandle -or $owners.Count -ne 1 -or $owners[0].Enabled){throw 'Charset viewport readiness lost its actual owned enabled modal or disabled main-window identity.'}
        $nativeClientNow=$session.OwnedClientBounds($session.ValidateOwnedWindow($track[0].Handle));$dpiNow=$session.OwnedWindowDpi($track[0].Handle)
        $nativeNow=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$nativeClientNow.Right*96/$dpiNow);y2=[long][Math]::Truncate([long]$nativeClientNow.Bottom*96/$dpiNow)}
        $view=Char-ViewportReadiness $candidate $nativeNow $catalog $Labels $Viewport $ExpectedWindow
        return $view.ready
    }
    $window=Entry-Window $tree 'Choose character set';$main=Entry-Window $tree;$mainHandle=$session.ValidateEntryWindow($main.windowId)
    $native=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
    $dialogs=@($native|Where-Object {$_.Class -ceq 'VczhWindow' -and $_.Text -ceq 'Choose character set' -and $_.Enabled -and $_.Owner -eq $mainHandle})
    $owners=@($native|Where-Object {$_.Handle -eq $mainHandle -and !$_.Enabled})
    if($dialogs.Count -ne 1 -or $owners.Count -ne 1){throw 'Charset viewport choice must be an enabled actual owned modal over the disabled same main window.'}
    $dialogHandle=$session.ValidateOwnedWindow($dialogs[0].Handle)
    $targets=@(@{name='message';target=(Entry-Caption $window "Aegisub could not narrow down the character set to a single one.`nPlease pick one below:")})
    foreach($label in $labels){$targets+=@{name=$label;target=(Entry-Caption $window $label)}}
    $targets+=@(@{name='accept';target=(Entry-Caption $window 'OK')},@{name='cancel';target=(Entry-Caption $window 'Cancel')})
    $choices=@($targets|Where-Object {$_.name -cin $labels}|Sort-Object {$_.target.node.bounds.y1})
    if(($choices.name -join "`n") -cne ($labels -join "`n")){throw 'Actual charset viewport does not expose its exact realized ordered expected labels.'}
    $lists=@($choices[0].target.ancestors|Where-Object control -match 'TextList')
    if($lists.Count -ne 1){throw 'Charset viewport labels must belong to one actual TextList.'}
    foreach($choice in $choices) {
        if(@($choice.target.ancestors|Where-Object {[object]::ReferenceEquals($_,$lists[0])}).Count -ne 1){throw 'Charset viewport labels do not share one actual list owner.'}
    }
    $nativeClient=$session.OwnedClientBounds($dialogHandle);$dpi=$session.OwnedWindowDpi($dialogHandle)
    $nativeBounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$nativeClient.Right*96/$dpi);y2=[long][Math]::Truncate([long]$nativeClient.Bottom*96/$dpi)}
    $viewportState=Char-ViewportReadiness $window $nativeBounds $catalog $Labels $Viewport $ExpectedWindow
    if(!$viewportState.ready){throw 'Charset ready snapshot lost its complete realized viewport invariant before publication.'}
    $checks=@()
    foreach($entry in $targets) {
        $target=$entry.target
        if($target -isnot [pscustomobject] -or $null -eq $target.node.bounds -or !$target.window.windowId){throw ('Charset viewport target lacks an actual Controls node/window: '+$entry.name)}
        $clips=@(@{source='Controls window';bounds=$window.bounds},@{source='native client';bounds=$nativeBounds})
        for($i=0;$i -lt $target.ancestors.Count;$i++){$clips+=@{source=('ancestor '+$i+' '+$target.ancestors[$i].control);bounds=$target.ancestors[$i].bounds}}
        foreach($clip in $clips){$checks+=@{target=$entry.name;target_bounds=$target.node.bounds;clip=$clip.source;clip_bounds=$clip.bounds;contained=(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip.bounds}))}}
    }
    $tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($Id+'-track-dialog.json')) -Encoding utf8NoBOM
    [ordered]@{process_id=$session.Process.Id;controls_sequence=$sequence;window_id=$window.windowId;dialog=$dialogs[0];owner=$owners[0];native_client_physical=$nativeClient;dpi=$dpi;native_client_logical=$nativeBounds;viewport=$viewportState;checks=$checks}|
        ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ($Id+'-track-geometry.json')) -Encoding utf8NoBOM
    Entry-CaptureImage ($Id+'-track-modal') $tree -Title 'Choose character set'
    $failed=@($checks|Where-Object {!$_.contained})
    if($failed.Count){$first=$failed[0];throw ('Charset viewport target '+$first.target+' '+($first.target_bounds|ConvertTo-Json -Compress)+' is clipped by '+$first.clip+' '+($first.clip_bounds|ConvertTo-Json -Compress))}
    $pending=Grid-Observe ($Id+'-track-pending')
    Folding-RequireField $pending.state.document 'loading' ([bool])
    if($pending.state.document.loading -ne ($PendingPhase -ceq 'Worker')){throw 'Charset choice loading state differs from its exact worker or TXT frontend owner phase.'}
    return [pscustomobject]@{tree=$tree;window=$window;choices=@($choices|ForEach-Object target);pending=$pending;deadline=$DialogDeadline;pending_phase=$PendingPhase}
}

function Char-Ass($Ass,$Oracle) {
    foreach($field in 'events','styles','info','extradata','attachments'){Folding-RequireField $Ass $field ([array])}
    foreach($field in 'events','styles','info') {
        if(($Ass.$field -join "`n") -cne ($Oracle.$field -join "`n")){throw ('Complete imported Charset '+$field+' differs from the independent literal track oracle.')}
    }
    if($Ass.attachments.Count -ne 0 -or $Ass.extradata.Count -ne $Oracle.extradata.Count){throw 'Charset import changed its complete extradata or attachment inventory.'}
    for($i=0;$i -lt $Oracle.extradata.Count;$i++) {
        $actual=$Ass.extradata[$i];$expected=$Oracle.extradata[$i]
        Folding-RequireField $actual 'id' ([long]);Folding-RequireField $actual 'key' ([string]);Folding-RequireField $actual 'value' ([string])
        if($actual.id -ne $expected.id -or $actual.key -cne $expected.key -or $actual.value -cne $expected.value){throw 'Charset import changed a complete codec-private extradata entry.'}
    }
}
function Char-EditorBinding($Sample,$Oracle) {
    $s=$Sample.state;$active=$s.document.active_row
    if($active -isnot [long] -or $active -lt 0 -or $active -ge $Oracle.events.Count -or $active -ge $s.ass.events.Count -or
        $Oracle.editor_bodies -isnot [array] -or $Oracle.editor_bodies.Count -ne $Oracle.events.Count){throw 'Charset editor binding has no exact active row in its complete independent body oracle.'}
    $parts=$Oracle.events[$active].Split(',',10)
    if($parts.Count -ne 10){throw 'Charset editor binding has an incomplete literal event oracle.'}
    $expectedBody=$Oracle.editor_bodies[$active];$fields=$s.grid.fields;$main=$Sample.tree.MainWindow
    foreach($name in 'body','actor','style','start','end') {
        Folding-RequireField $fields.$name 'enabled' ([bool]);Folding-RequireField $fields.$name 'text' ([string])
    }
    $bodies=@(Entry-Nodes $main|Where-Object {$_.node.elementDocument -and
        @($_.ancestors|Where-Object control -ceq 'MultilineTextBox').Count -and
        (Entry-NodeText $_.node) -ceq $expectedBody -and (Entry-Visible $_.node $main)})
    if($bodies.Count -gt 1){throw 'Charset actual native multiline editor body is not unique.'}
    $enabled=@($fields.body,$fields.actor,$fields.style,$fields.start,$fields.end|Where-Object {!$_.enabled}).Count -eq 0
    $expectedStart=if($s.grid.time_mode -eq 1){$Oracle.times[$active][0]}else{$parts[1]}
    $expectedEnd=if($s.grid.time_mode -eq 1){$Oracle.times[$active][1]}else{$parts[2]}
    $matches=$fields.body.text -ceq $expectedBody -and $fields.actor.text -ceq $parts[4] -and $fields.style.text -ceq $parts[3] -and
        $fields.start.text -ceq $expectedStart -and $fields.end.text -ceq $expectedEnd
    return [pscustomobject]@{ready=(!$s.document.loading -and $enabled -and $matches -and $bodies.Count -eq 1);enabled=$enabled;fields_match_literal=$matches;native_body_matches=($bodies.Count -eq 1);expected_body=$expectedBody}
}
function Char-Content($Sample,[string]$Path,$Oracle,[switch]$Adopted) {
    Char-Ass $Sample.state.ass $Oracle
    $mode=if([IO.Path]::GetExtension($Path) -ieq '.ass'){0}else{1}
    if($Sample.state.document.path -cne $Path -or $Sample.state.grid.time_mode -ne $mode -or $Sample.state.grid.total_source_rows -ne $Oracle.events.Count -or
        $Sample.state.grid.total_rows -ne $Oracle.events.Count -or $Sample.state.grid.folding.groups.Count -ne 0 -or $Sample.state.ass.row_ids.Count -ne $Oracle.events.Count -or
        @($Sample.state.ass.row_ids|Sort-Object -Unique).Count -ne $Oracle.events.Count -or !(Char-EditorBinding $Sample $Oracle).ready){throw 'Charset full source rows, identities, Exact mode, path or actual editor binding differs.'}
    if($Adopted -and ($Sample.state.document.modified -or $Sample.state.document.draft -or $Sample.state.document.can_undo -or $Sample.state.document.can_redo -or
        $Sample.state.document.active_row -ne 0 -or ($Sample.state.document.selected_rows -join ',') -cne '0' -or $Sample.state.grid.anchor_row -ne 0 -or
        $Sample.state.grid.selection_navigation.can_back -or $Sample.state.grid.selection_navigation.can_forward -or $null -ne $Sample.state.grid.selection_navigation.anchor)){throw 'Charset adoption retained old document editing state.'}
}
function Char-Disk([string]$Path,$Oracle,[string]$Id) {
    $lines=[Text.UTF8Encoding]::new($false,$true).GetString([IO.File]::ReadAllBytes($Path)).TrimStart([char]0xfeff) -split '\r?\n'
    $section='';$info=@();$attachments=@();$extra=@()
    foreach($line in $lines) {
        if($line -match '^\['){$section=$line}
        elseif($section -ceq '[Script Info]' -and $line -match '^[^;\s][^:]*:'){$info+=$line}
        elseif($section -cin @('[Fonts]','[Graphics]') -and $line){$attachments+=$line}
        elseif($section -ceq '[Aegisub Extradata]' -and $line -match '^Data:') {
            if($line -cne 'Data: 0,charset.key,epayload-caf#C3#A9'){throw 'Converted ASS disk contains unexpected extradata bytes.'}
            $extra+=[pscustomobject]@{id=[long]0;key='charset.key';value='payload-café'}
        }
    }
    Char-Ass ([pscustomobject]@{events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'});styles=@($lines|Where-Object {$_ -cmatch '^Style:'});info=$info;extradata=$extra;attachments=$attachments}) $Oracle
    [ordered]@{id=$Id;relative_path=[IO.Path]::GetRelativePath($outputPath,$Path);events=$Oracle.events;styles=$Oracle.styles;info=$Oracle.info;sha256=(Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash}|
        ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath ($Id+'-disk.json')) -Encoding utf8NoBOM
}
function Char-ImportReadiness($Sample,[string]$Path,[string[]]$Order,$Oracle,[string[]]$PreviousOrder,$Identity) {
    $s=$Sample.state
    foreach($field in 'loading','modified','draft'){Folding-RequireField $s.document $field ([bool])}
    Folding-RequireField $s.document 'path' ([string]);Folding-RequireField $s.grid 'subtitle_recent' ([array])
    $entries=@($s.grid.subtitle_recent)
    for($i=0;$i -lt $entries.Count;$i++) {
        foreach($field in 'exists','enabled'){Folding-RequireField $entries[$i] $field ([bool])}
        foreach($field in 'path','command'){Folding-RequireField $entries[$i] $field ([string])}
        if(!$entries[$i].exists -or $entries[$i].command -cne ('recent/subtitle/'+$i)){throw 'Charset publication changed an existing indexed MRU identity.'}
    }
    $currentOrder=$entries.path -join "`n"
    if($currentOrder -cne ($Order -join "`n") -and $currentOrder -cne ($PreviousOrder -join "`n")){throw 'Charset publication produced an unexpected MRU inventory rather than the exact old or final order.'}
    if($s.document.path -cne $Path) {
        if($Identity){throw 'Accepted Charset publication changed its pinned source path.'}
        return [pscustomobject]@{ready=$false;identity=$null;boundary='awaiting adopted source'}
    }
    Char-Ass $s.ass $Oracle
    foreach($field in 'revision','committed_revision'){Folding-RequireField $s.document $field ([long])}
    Folding-RequireField $s.ass 'row_ids' ([array]);Folding-RequireField $s.grid 'time_mode' ([long])
    foreach($id in $s.ass.row_ids){if($id -isnot [long]){throw 'Charset publication row identity must be explicitly typed.'}}
    if($s.ass.row_ids.Count -ne $Oracle.events.Count -or @($s.ass.row_ids|Sort-Object -Unique).Count -ne $Oracle.events.Count -or $s.document.modified){throw 'Charset adopted source changed its complete identities or clean state before final publication.'}
    $candidate=[pscustomobject]@{revision=$s.document.revision;committed_revision=$s.document.committed_revision;row_ids=($s.ass.row_ids -join ',')}
    if($Identity -and ($candidate.revision -ne $Identity.revision -or $candidate.committed_revision -ne $Identity.committed_revision -or $candidate.row_ids -cne $Identity.row_ids)){throw 'Charset final publication changed its pinned adopted revision or row identities.'}
    if($s.grid.time_mode -notin @(0,1)){throw 'Charset publication reported an unexpected time-mode discriminator.'}
    foreach($field in 'body','actor','style','start','end') {
        Folding-RequireField $s.grid.fields.$field 'enabled' ([bool]);Folding-RequireField $s.grid.fields.$field 'text' ([string])
    }
    $expectedMode=if([IO.Path]::GetExtension($Path) -ieq '.ass'){0}else{1}
    $ready=!$s.document.loading -and !$s.document.draft -and $s.grid.time_mode -eq $expectedMode -and $currentOrder -ceq ($Order -join "`n") -and
        @($entries|Where-Object {!$_.enabled}).Count -eq 0 -and (Char-EditorBinding $Sample $Oracle).ready
    return [pscustomobject]@{ready=$ready;identity=$candidate;boundary=$(if($ready){'complete final publication'}else{'awaiting final mode, fields, enabled routes and literal native binding'})}
}
function Char-WaitContent([string]$Id,[string]$Path,[string[]]$Order,$Oracle,[string[]]$PreviousOrder,[switch]$SavingExisting) {
    $deadline=[Diagnostics.Stopwatch]::StartNew();$identity=$null
    do {
        $sample=Grid-Observe $Id
        if($SavingExisting -and !$identity) {
            foreach($field in 'modified','draft'){Folding-RequireField $sample.state.document $field ([bool])}
            if($sample.state.document.modified -or $sample.state.document.draft){continue}
        }
        $readiness=Char-ImportReadiness $sample $Path $Order $Oracle $PreviousOrder $identity
        $identity=$readiness.identity
        if(!$readiness.ready){continue}
        Recent-Store $sample $Order -Disk
        $owners=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Handle -eq $sample.state.hwnd -and $_.Visible -and $_.Class -ceq 'VczhWindow'})
        if($owners.Count -ne 1 -or !$owners[0].Enabled){throw 'Final Charset content publication did not restore its exact native enabled owner.'}
        return $sample
    } while($deadline.Elapsed.TotalSeconds -lt 20)
    throw ('Charset content did not publish exact final mode, fields and routes within twenty seconds: '+$Id)
}
function Char-RawTimes($Sample,$Times,[string]$Id) {
    if($Sample.state.grid.time_mode -ne 1 -or $Times.Count -ne $Sample.state.ass.events.Count){throw 'Charset raw-time oracle requires the complete Exact-mode source.'}
    $current=$Sample;$actual=@()
    for($i=0;$i -lt $Times.Count;$i++) {
        $current=Structural-Select $current @($i)
        if($current.state.document.active_row -ne $i -or $current.state.grid.fields.start.text -cne $Times[$i][0] -or $current.state.grid.fields.end.text -cne $Times[$i][1]){throw ('Charset exact raw millisecond packet-timestamp oracle differs at row '+$i)}
        $actual+=@{row=$i;start=$current.state.grid.fields.start.text;end=$current.state.grid.fields.end.text;row_id=$current.state.ass.row_ids[$i]}
    }
    $actual|ConvertTo-Json -Depth 4|Set-Content (Join-Path $outputPath ($Id+'-raw-times.json')) -Encoding utf8NoBOM
    $current=Structural-Select $current @(0)
    if(($current.state.ass|ConvertTo-Json -Depth 12 -Compress) -cne ($Sample.state.ass|ConvertTo-Json -Depth 12 -Compress) -or
        $current.state.document.modified -or $current.state.document.draft -or $current.state.document.can_undo -or $current.state.document.can_redo){throw 'Raw packet-timestamp inspection changed the complete imported source or editing history.'}
    return $current
}

function Char-Choose($Dialog,[ValidateSet('Western (Windows-1252)','Unicode (UTF-16LE)')][string]$Label,[string]$Id) {
    Entry-ClickTarget $Dialog.choices[0]
    if($Label -ceq 'Western (Windows-1252)'){Entry-Key 'End' 'Choose character set'}
    else {Entry-Key 'Home' 'Choose character set';for($i=0;$i -lt 4;$i++){Entry-Key 'Down' 'Choose character set'}}
    $viewport=if($Label -ceq 'Western (Windows-1252)'){'End'}else{'Head'}
    $target=Char-Dialog ($Id+'-scrolled') @($Label) $Dialog.deadline $Dialog.window.windowId $viewport -PendingPhase $Dialog.pending_phase
    if($Label -ceq 'Western (Windows-1252)') {
        $realized=@(Entry-Nodes $target.window|Where-Object {$_.node.elementText -and @($_.ancestors|Where-Object control -match 'TextList').Count -and (Entry-Visible $_.node $target.window)}|Sort-Object {$_.node.bounds.y1})
        if(!$realized.Count -or (Entry-NodeText $realized[-1].node) -cne $Label){throw 'End navigation did not realize Windows-1252 as the actual last supported charset label.'}
    }
    Entry-ClickTarget $target.choices[0]
    $result.charset_choices+=@{id=$Id;process_id=$session.Process.Id;window_id=$target.window.windowId;cancel=$false;label=$Label;realized_target_verified=$true;pending_phase=$Dialog.pending_phase;pending_loading=$Dialog.pending.state.document.loading}
    Entry-Click 'OK' 'Choose character set'
}
function Char-NoChoice {
    $tree=Entry-Tree
    if(@($tree.SubWindows|Where-Object title -ceq 'Choose character set').Count){throw 'Cancelled or ordinary input unexpectedly exposed a charset override dialog.'}
    $native=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
    if(@($native|Where-Object Text -ceq 'Choose character set').Count){throw 'Unexpected native charset override survived its scoped request.'}
}

function Char-Fixtures {
    $entries=@()
    foreach($pair in @(@('legacy-windows1252.ass','legacy café €.ass'),@('utf16le-no-bom.srt','forced 日本語 Ω.srt'),@('utf8-bom.srt','automatic café 😀.srt'),@('source.srt','automatic UTF8.srt'))) {
        $path=Join-Path $outputPath $pair[1]
        Copy-Item -LiteralPath (Join-Path $repo ('tests/fixtures/charset-intake/'+$pair[0])) -Destination $path
        $entries+=[pscustomobject]@{path=$path;bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($path))}
    }
    $ass=[pscustomobject]@{
        info=@('Title: Explicit charset café €','ScriptType: v4.00+','PlayResX: 1280','PlayResY: 720','WrapStyle: 2','ScaledBorderAndShadow: yes','UnknownField: retained legacy charset metadata')
        styles=@('Style: Default,Arial,27,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,1,2,11,22,33,1','Style: Review,Tahoma,31,&H00112233,&H000000FF,&H00000000,&H00000000,-1,0,0,0,110,95,1,0,1,3,2,8,44,55,66,1')
        events=@('Dialogue: 3,0:00:01.23,0:00:03.45,Default,Narrateur,11,22,33,review,{=0}{\i1}café €\Nfrançais “été”','Dialogue: 7,0:00:04.56,0:00:06.78,Review,Señor,44,55,66,note,Español: niño, acción','Comment: 0,0:00:07.89,0:00:09.01,Default,,0,0,0,,réservé comment','Dialogue: 2,0:00:10.12,0:00:11.34,Review,Sänger,77,88,99,carry,{\bord2}Grüße, Straße')
        editor_bodies=@('{\i1}café €\Nfrançais “été”','Español: niño, acción','réservé comment','{\bord2}Grüße, Straße')
        extradata=@([pscustomobject]@{id=[long]0;key='charset.key';value='payload-café'})
        times=@(@('0:00:01.230','0:00:03.450'),@('0:00:04.560','0:00:06.780'),@('0:00:07.890','0:00:09.010'),@('0:00:10.120','0:00:11.340'))
    }
    $srt=[pscustomobject]@{
        info=@('Title: Default Aegisub file','ScriptType: v4.00+','WrapStyle: 0','ScaledBorderAndShadow: yes','PlayResX: 640','PlayResY: 480','LayoutResX: 640','LayoutResY: 480','YCbCr Matrix: None')
        styles=@('Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1')
        events=@('Dialogue: 0,0:00:00.13,0:00:01.88,Default,,0,0,0,,UTF16 日本語 😀\Nfrançais café €','Dialogue: 0,0:00:02.35,0:00:04.57,Default,,0,0,0,,Español: niño & literal {x}','Dialogue: 0,0:00:06.79,0:00:08.90,Default,,0,0,0,,مرحبا tail','Dialogue: 0,0:00:10.01,0:00:11.24,Default,,0,0,0,,Final UTF16 🌏, comma')
        editor_bodies=@('UTF16 日本語 😀\Nfrançais café €','Español: niño & literal {x}','مرحبا tail','Final UTF16 🌏, comma')
        extradata=@()
        times=@(@('0:00:00.125','0:00:01.875'),@('0:00:02.345','0:00:04.567'),@('0:00:06.789','0:00:08.901'),@('0:00:10.013','0:00:11.237'))
    }
    return [pscustomobject]@{legacy=$entries[0];utf16=$entries[1];bom=$entries[2];utf8=$entries[3];entries=$entries;ass=$ass;srt=$srt}
}
function Char-Sources($Fixture) {
    foreach($entry in $Fixture.entries) {
        if([Convert]::ToBase64String([IO.File]::ReadAllBytes($entry.path)) -cne $entry.bytes){throw 'Explicit charset import/edit/SaveAs changed an original authored source byte.'}
    }
}
function Char-BackupPath([string]$Path) {
    return Join-Path $outputPath ('profile/user/autoback/'+[IO.Path]::GetFileNameWithoutExtension($Path)+'.ORIGINAL'+[IO.Path]::GetExtension($Path))
}
function Char-Backup([string]$Id,[string]$Path,[string]$Bytes) {
    $backup=Char-BackupPath $Path
    if(!(Test-Path -LiteralPath $backup) -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($backup)) -cne $Bytes){throw ('Default-enabled source backup did not preserve exact original bytes: '+$Id)}
    $result.backup_evidence+=@{id=$Id;source=[IO.Path]::GetFileName($Path);backup=[IO.Path]::GetFileName($backup);bytes_match=$true}
}
function Char-EncodingConfiguration {
    $config=Entry-Config
    function Visit-Encoding($Value,[string]$Prefix) {
        foreach($property in $Value.PSObject.Properties) {
            $name=$Prefix+'/'+$property.Name
            if($property.Name -match 'Encoding|Charset'){$script:encodingConfigValues+=$name+'='+($property.Value|ConvertTo-Json -Depth 5 -Compress)}
            if($property.Value -is [pscustomobject]){Visit-Encoding $property.Value $name}
        }
    }
    $script:encodingConfigValues=@();Visit-Encoding $config ''
    return ($script:encodingConfigValues|Sort-Object) -join "`n"
}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@();$result.startup_inputs=@();$result.charset_pickers=@();$result.charset_choices=@();$result.backup_evidence=@()
    $script:entryCharsetPickerSequence=0;$script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=Get-Content (Join-Path $repo 'src/libresrc/default_config.json') -Raw|ConvertFrom-Json -AsHashtable
    $config.App.Language='en_US';$config.App.'First Start'=$false;$config.App.Auto.Save=$false;$config.App.Auto.'Save on Every Change'=$false;$config.App.Auto.Backup=$true;$config.App.Auto.'Load Linked Files'=0
    $config.Discord.Enabled=$false;$config.Limits.MRU=10;$config.Audio.Auto.Commit=$false;$config.Subtitle.'Default Resolution'.Auto=$false;$config.Subtitle.'Default Resolution'.Width=640;$config.Subtitle.'Default Resolution'.Height=480
    $config.Subtitle.Grid.'Show Folding Column'=$true;$config.Subtitle.Grid.'Hide Overrides'=0;$config.Subtitle.Grid.'Focus Allow'=$true;$config.Subtitle.'Edit Box'.'Display Height'=180
    $config.'Subtitle Format'.SRT=@{'Default Style Catalog'=''}
    $config|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'subtitle/save/as'=@('Ctrl-Shift-S');'subtitle/open/charset'=@('Ctrl-Shift-O')}}|ConvertTo-Json -Depth 7|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $fixture=Char-Fixtures;$baseFixture=Recent-Fixture (Join-Path $outputPath 'Charset previous owner.ass') 'Charset previous'
    $saved=Join-Path $outputPath 'Charset legacy saved.ass';$converted=Join-Path $outputPath 'Charset SRT converted.ass'
    [ordered]@{scenario_deadline_seconds=600;maximum_run_attempts=1;initial_task_attempt_budget=3;additional_authorized_attempts=2;task_attempt_budget=5;ass=$fixture.ass;srt=$fixture.srt;
        charset_list='Full supported subset/default Local/requestID component-covered; native actual realized Home/End viewport targets plus literal decoded content';save_destination='UTF-8 ASS';explicit_input_filter='*.ass;*.ssa;*.srt;*.txt;*.sub';ordinary_input='Unchanged auto detection; no remembered override'}|
        ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'charset-literal-oracle.json') -Encoding utf8NoBOM
    $encodingBefore=Char-EncodingConfiguration
    $null=Entry-Start 'charset-first';$session.Resize(1920,1000)
    $null=Entry-Wait {param($tree) $b=$tree.MainWindow.bounds;($b.x2-$b.x1) -eq 1920 -and ($b.y2-$b.y1) -eq 1000}
    $empty=Grid-Wait 'charset-empty';$script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    Entry-Picker $baseFixture.path;$result.commands+='subtitle/open';$order=@($baseFixture.path);$initial=Recent-WaitAdopt 'charset-owner' $baseFixture.path $order -Clean;Recent-Content $initial $baseFixture -Clean
    $null=Structural-Select $initial @(1,2);Selection-Menu 'grid/selection/anchor';$body='Charset retained owner café Ω😀'
    Entry-TypeTarget (Grid-Field (Grid-Wait 'charset-owner-pinned') 'body') $body;$dirty=Grid-Wait 'charset-owner-edited' {param($s) $s.document.modified}
    Entry-ClickTarget (Grid-Field $dirty 'body');Entry-Key 'Ctrl+Home';for($i=0;$i -lt 5;$i++){Entry-Key 'Shift+Right'}
    $dirty=Grid-Wait 'charset-owner-caret' {param($s) $s.document.bookmark.selection_start -eq 0 -and $s.document.bookmark.selection_end -eq 5}
    Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.50';$pending=Grid-Wait 'charset-owner-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'}
    $configBefore=Visual-ConfigBytes;Entry-Picker $fixture.legacy.path -Charset -CharsetMenu -Cancel;$result.commands+='subtitle/open/charset'
    $kept=Recent-WaitAdopt 'charset-picker-cancel-retained' $baseFixture.path $order;Recent-Preserve $kept $pending;Visual-Bookmark $kept $body 0 5;Recent-Store $kept $order -Disk;Char-NoChoice;Char-Sources $fixture
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Explicit filename cancellation changed complete configuration.'}
    Entry-Evidence 'EntryCharsetFilePickerCancelRetainsDirtyOwnerAndDoesNotPrompt' $kept.tree -Image
    Entry-Picker $fixture.legacy.path -Charset -CharsetMenu;Recent-Decision $kept 2 'charset-dirty-cancel'
    $kept=Recent-WaitAdopt 'charset-dirty-cancel-retained' $baseFixture.path $order;Recent-Preserve $kept $pending;Visual-Bookmark $kept $body 0 5;Char-NoChoice;Recent-Store $kept $order -Disk
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled dirty decision changed complete configuration.'}
    Entry-Evidence 'EntryCharsetDirtyDecisionCancelPreventsCharsetPrompt' $kept.tree -Image
    Entry-Picker $fixture.legacy.path -Charset;Recent-Decision $kept 7 'charset-choice-cancel-discard' -NextPrompt
    $dialog=Char-Dialog 'charset-cancel';$result.charset_choices+=@{id='charset-cancel';process_id=$session.Process.Id;window_id=$dialog.window.windowId;cancel=$true;label=$null;realized_target_verified=$true};Entry-Click 'Cancel' 'Choose character set'
    $kept=Recent-WaitAdopt 'charset-choice-cancel-retained' $baseFixture.path $order;Recent-Preserve $kept $pending;Visual-Bookmark $kept $body 0 5;Recent-Store $kept $order -Disk;Char-NoChoice;Char-Sources $fixture
    if((Visual-ConfigBytes) -cne $configBefore -or (Test-Path -LiteralPath (Char-BackupPath $fixture.legacy.path))){throw 'Charset cancellation changed complete configuration or created an accepted-source backup.'}
    Entry-Evidence 'EntryCharsetChoiceCancelRetainsFullDirtyOwnerMruConfiguration' $kept.tree -Image
    Entry-Picker $fixture.legacy.path -Charset;Recent-Decision $kept 7 'charset-ass-accept-discard' -NextPrompt;$dialog=Char-Dialog 'charset-ass';Char-Choose $dialog 'Western (Windows-1252)' 'charset-ass'
    $order=@($fixture.legacy.path,$baseFixture.path);$ass=Char-WaitContent 'charset-ass-adopted' $fixture.legacy.path $order $fixture.ass @($baseFixture.path);Char-Content $ass $fixture.legacy.path $fixture.ass -Adopted;Char-NoChoice;Char-Sources $fixture
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Accepted one-shot ASS charset changed complete configuration.'}
    Entry-Evidence 'EntryCharsetLegacyAssScrolledChoiceAdoptsFullLiteralContent' $ass.tree -Image
    Entry-TypeTarget (Grid-Field $ass 'body') 'Saved legacy café € Ω😀';$edited=Grid-Wait 'charset-ass-edited' {param($s) $s.document.modified}
    Entry-TypeTarget (Grid-Field $edited 'end') '0:00:03.75';$draft=Grid-Wait 'charset-ass-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:03.75'}
    $result.commands+='subtitle/save/as';Entry-Picker $saved -SaveAs -Cancel;$kept=Recent-WaitAdopt 'charset-ass-save-cancelled' $fixture.legacy.path $order;Recent-Preserve $kept $draft;Char-Sources $fixture
    if(Test-Path -LiteralPath $saved){throw 'Cancelled legacy ASS SaveAs created a destination.'}
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled legacy ASS SaveAs changed complete configuration.'}
    Entry-Picker $saved -SaveAs
    $assSaved=$fixture.ass|ConvertTo-Json -Depth 8|ConvertFrom-Json;$assSaved.events[0]='Dialogue: 3,0:00:01.23,0:00:03.75,Default,Narrateur,11,22,33,review,{=0}Saved legacy café € Ω😀';$assSaved.editor_bodies[0]='Saved legacy café € Ω😀'
    $order=@($saved,$fixture.legacy.path,$baseFixture.path);$savedAss=Char-WaitContent 'charset-ass-saved' $saved $order $assSaved @($fixture.legacy.path,$baseFixture.path)
    Char-Content $savedAss $saved $assSaved;Char-Disk $saved $assSaved 'charset-legacy-saved';Char-Sources $fixture;Char-Backup 'legacy-ass' $fixture.legacy.path $fixture.legacy.bytes
    Entry-Evidence 'EntryCharsetLegacyAssSaveAsCancelAndUtf8SavePreserveSourceBackup' $savedAss.tree -Image
    Entry-Picker $fixture.utf16.path -Charset;$dialog=Char-Dialog 'charset-srt';Char-Choose $dialog 'Unicode (UTF-16LE)' 'charset-srt'
    $before=$order;$order=@($fixture.utf16.path)+$order;$srt=Char-WaitContent 'charset-srt-adopted' $fixture.utf16.path $order $fixture.srt $before;Char-Content $srt $fixture.utf16.path $fixture.srt -Adopted
    $srt=Char-RawTimes $srt $fixture.srt.times 'charset-srt';Char-NoChoice;Char-Sources $fixture
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Accepted one-shot SRT charset changed complete configuration.'}
    Entry-Evidence 'EntryCharsetBomlessUtf16SrtChoiceUsesExactIndependentContent' $srt.tree -Image
    Entry-TypeTarget (Grid-Field $srt 'body') 'Converted forced SRT Ω😀';$edited=Grid-Wait 'charset-srt-edited' {param($s) $s.document.modified}
    Entry-TypeTarget (Grid-Field $edited 'end') '0:00:02.753';$draft=Grid-Wait 'charset-srt-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:02.753'}
    Entry-Key 'Ctrl+Shift+S';Recent-FinishSaveChooser $converted 'charset-srt-save-cancel' -Cancel
    $kept=Recent-WaitAdopt 'charset-srt-save-retained' $fixture.utf16.path $order;Recent-Preserve $kept $draft;Char-Sources $fixture
    if(Test-Path -LiteralPath $converted){throw 'Cancelled SRT ASS conversion created a destination.'}
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled SRT conversion changed complete configuration.'}
    Entry-Key 'Ctrl+Shift+S';Recent-FinishSaveChooser $converted 'charset-srt-save-accept'
    $srtSaved=$fixture.srt|ConvertTo-Json -Depth 8|ConvertFrom-Json;$srtSaved.events[0]='Dialogue: 0,0:00:00.13,0:00:02.75,Default,,0,0,0,,Converted forced SRT Ω😀';$srtSaved.editor_bodies[0]='Converted forced SRT Ω😀'
    $before=$order;$order=@($converted)+$order;$conversion=Char-WaitContent 'charset-srt-converted' $converted $order $srtSaved $before;Char-Content $conversion $converted $srtSaved;Char-Disk $converted $srtSaved 'charset-srt-converted';Char-Sources $fixture;Char-Backup 'forced-srt' $fixture.utf16.path $fixture.utf16.bytes
    Entry-Evidence 'EntryCharsetSrtSaveAsCancelAndAssSavePreserveSourceBackup' $conversion.tree -Image
    $before=$order;Entry-Picker $fixture.utf8.path;$order=@($fixture.utf8.path)+$order;$automatic=Char-WaitContent 'charset-ordinary-utf8' $fixture.utf8.path $order $fixture.srt $before;Char-Content $automatic $fixture.utf8.path $fixture.srt -Adopted;Char-NoChoice
    $before=$order;Entry-Picker $fixture.bom.path;$order=@($fixture.bom.path)+$order;$automatic=Char-WaitContent 'charset-ordinary-bom' $fixture.bom.path $order $fixture.srt $before;Char-Content $automatic $fixture.bom.path $fixture.srt -Adopted;Char-NoChoice
    $before=$order;$null=Recent-Popup $order 1;$order=@($fixture.utf8.path,$fixture.bom.path,$converted,$fixture.utf16.path,$saved,$fixture.legacy.path,$baseFixture.path)
    $automatic=Char-WaitContent 'charset-ordinary-recent' $fixture.utf8.path $order $fixture.srt $before;Char-Content $automatic $fixture.utf8.path $fixture.srt -Adopted;$automatic=Char-RawTimes $automatic $fixture.srt.times 'charset-ordinary-recent';Char-NoChoice;Char-Sources $fixture;Char-Backup 'ordinary-bom' $fixture.bom.path $fixture.bom.bytes
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Ordinary auto detection or Recent leaked a persisted explicit charset.'}
    Entry-Evidence 'EntryCharsetOrdinaryAutoDetectAndRecentDoNotInheritOverride' $automatic.tree -Image
    $savedBefore=[Convert]::ToBase64String([IO.File]::ReadAllBytes($saved));Entry-Stop;$script:gridIdentity=$null
    if((Char-EncodingConfiguration) -cne $encodingBefore){throw 'Normal exit persisted an explicit open charset override in encoding configuration.'}
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$saved)
    $result.startup_inputs+=@{phase='charset-restart';arguments=$arguments;operand=$saved;expected_modals=3}
    $null=Entry-Start 'charset-restart' -Arguments $arguments -ReadyTitle ('AegisubGac | '+[IO.Path]::GetFileName($saved)) -ExpectedAutomationModals 3
    $before=$order;$order=@($saved,$fixture.utf8.path,$fixture.bom.path,$converted,$fixture.utf16.path,$fixture.legacy.path,$baseFixture.path)
    $restarted=Char-WaitContent 'charset-restart-adopted' $saved $order $assSaved $before;$script:gridIdentity=@{instance=$restarted.state.grid.instance;hwnd=$restarted.state.hwnd;window=$restarted.state.window_id}
    $session.Resize(1920,1000);$null=Entry-Wait {param($tree) $b=$tree.MainWindow.bounds;($b.x2-$b.x1) -eq 1920 -and ($b.y2-$b.y1) -eq 1000}
    $restarted=Grid-Wait 'charset-restart-resized';$b=$restarted.tree.MainWindow.bounds
    if(($b.x2-$b.x1) -ne 1920 -or ($b.y2-$b.y1) -ne 1000){throw 'Charset restart uses a stale pre-resize Controls snapshot.'}
    Char-Content $restarted $saved $assSaved -Adopted;Recent-Store $restarted $order -Disk;Char-NoChoice;Char-Backup 'restart-saved-ass' $saved $savedBefore
    Entry-TypeTarget (Grid-Field $restarted 'body') 'Restarted saved UTF8 café Ω😀';$null=Grid-Wait 'charset-restart-edited' {param($s) $s.document.modified}
    $result.commands+='subtitle/save';Entry-Key 'Ctrl+S';$finalOracle=$assSaved|ConvertTo-Json -Depth 8|ConvertFrom-Json;$finalOracle.events[0]='Dialogue: 3,0:00:01.23,0:00:03.75,Default,Narrateur,11,22,33,review,{=0}Restarted saved UTF8 café Ω😀';$finalOracle.editor_bodies[0]='Restarted saved UTF8 café Ω😀'
    $final=Char-WaitContent 'charset-restart-saved' $saved $order $finalOracle $order -SavingExisting;Char-Content $final $saved $finalOracle;Char-Disk $saved $finalOracle 'charset-restart-final';Char-Sources $fixture
    $result.encoding_configuration_unchanged=(Char-EncodingConfiguration) -ceq $encodingBefore
    if(!$result.encoding_configuration_unchanged){throw 'Same-profile restart remembered an explicit charset override.'}
    Entry-Evidence 'EntryCharsetRestartSavedAssEditSaveAndTwoNormalProcessesCompose' $final.tree -Image
    $result.uia_client=Stop-IsolatedDesktopUia
    if(!$result.uia_client.normal_exit -or $result.uia_client.aborted -or $result.uia_client.timed_out -or !$result.uia_client.output_drained -or $result.uia_client.exit_code -ne 0 -or $result.uia_client.requests -ne 3){throw 'Charset workflow requires one complete normal three-request dirty-prompt client.'}
    Entry-Stop
    if((Char-EncodingConfiguration) -cne $encodingBefore){throw 'Final normal exit persisted an explicit charset override.'}
}
