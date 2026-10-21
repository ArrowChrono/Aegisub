function Mkv-TrackDialog([string]$Id) {
    $labels=$script:matroskaLabels
    $tree=Entry-Wait {
        param($t)
        $windows=@($t.SubWindows|Where-Object title -ceq 'Multiple subtitle tracks found')
        if($windows.Count -gt 1){throw 'Matroska track readiness observed multiple modal Controls identities.'}
        if(!$windows.Count -or !$windows[0].composition){return $false}
        $candidate=$windows[0]
        $ownerHandle=$session.ValidateEntryWindow($t.MainWindow.windowId)
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
        $track=@($tops|Where-Object {$_.Class -ceq 'VczhWindow' -and $_.Text -ceq 'Multiple subtitle tracks found'})
        $owners=@($tops|Where-Object {$_.Handle -eq $ownerHandle})
        if($track.Count -ne 1 -or !$track[0].Enabled -or $track[0].Owner -ne $ownerHandle -or $owners.Count -ne 1 -or $owners[0].Enabled){throw 'Matroska track readiness lost its actual owned enabled modal or disabled main-window identity.'}
        $items=@(Entry-Nodes $candidate|Where-Object {(Entry-NodeText $_.node) -cin $labels}|Sort-Object {$_.node.bounds.y1})
        if($items.Count -ne $labels.Count -or (@($items|ForEach-Object {Entry-NodeText $_.node}) -join "`n") -cne ($labels -join "`n")){return $false}
        foreach($item in $items) {
            foreach($clip in @($candidate.bounds)+@($item.ancestors|ForEach-Object bounds)) {
                if(!(Entry-Visible $item.node ([pscustomobject]@{bounds=$clip}))){return $false}
            }
        }
        return $true
    }
    $window=Entry-Window $tree 'Multiple subtitle tracks found';$main=Entry-Window $tree;$mainHandle=$session.ValidateEntryWindow($main.windowId)
    $native=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
    $dialogs=@($native|Where-Object {$_.Class -ceq 'VczhWindow' -and $_.Text -ceq 'Multiple subtitle tracks found' -and $_.Enabled -and $_.Owner -eq $mainHandle})
    $owners=@($native|Where-Object {$_.Handle -eq $mainHandle -and !$_.Enabled})
    if($dialogs.Count -ne 1 -or $owners.Count -ne 1){throw 'Matroska track choice must be an enabled actual owned modal over the disabled same main window.'}
    $dialogHandle=$session.ValidateOwnedWindow($dialogs[0].Handle)
    $targets=@(@{name='message';target=(Entry-Caption $window 'Choose which track to read:')})
    foreach($label in $labels){$targets+=@{name=$label;target=(Entry-Caption $window $label)}}
    $targets+=@(@{name='accept';target=(Entry-Caption $window 'OK')},@{name='cancel';target=(Entry-Caption $window 'Cancel')})
    $choices=@($targets|Where-Object {$_.name -cin $labels}|Sort-Object {$_.target.node.bounds.y1})
    if(($choices.name -join "`n") -cne ($labels -join "`n")){throw 'Actual Matroska track list does not expose the exact ordered supported text-track choices.'}
    $lists=@($choices[0].target.ancestors|Where-Object control -match 'TextList')
    if($lists.Count -ne 1){throw 'Matroska track labels must belong to one actual TextList.'}
    foreach($choice in $choices) {
        if(@($choice.target.ancestors|Where-Object {[object]::ReferenceEquals($_,$lists[0])}).Count -ne 1){throw 'Matroska track labels do not share one actual list owner.'}
    }
    $nativeClient=$session.OwnedClientBounds($dialogHandle);$dpi=$session.OwnedWindowDpi($dialogHandle)
    $nativeBounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$nativeClient.Right*96/$dpi);y2=[long][Math]::Truncate([long]$nativeClient.Bottom*96/$dpi)}
    $checks=@()
    foreach($entry in $targets) {
        $target=$entry.target
        if($target -isnot [pscustomobject] -or $null -eq $target.node.bounds -or !$target.window.windowId){throw ('Matroska track target lacks an actual Controls node/window: '+$entry.name)}
        $clips=@(@{source='Controls window';bounds=$window.bounds},@{source='native client';bounds=$nativeBounds})
        for($i=0;$i -lt $target.ancestors.Count;$i++){$clips+=@{source=('ancestor '+$i+' '+$target.ancestors[$i].control);bounds=$target.ancestors[$i].bounds}}
        foreach($clip in $clips){$checks+=@{target=$entry.name;target_bounds=$target.node.bounds;clip=$clip.source;clip_bounds=$clip.bounds;contained=(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip.bounds}))}}
    }
    $tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($Id+'-track-dialog.json')) -Encoding utf8NoBOM
    [ordered]@{process_id=$session.Process.Id;controls_sequence=$sequence;window_id=$window.windowId;dialog=$dialogs[0];owner=$owners[0];native_client_physical=$nativeClient;dpi=$dpi;native_client_logical=$nativeBounds;checks=$checks}|
        ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ($Id+'-track-geometry.json')) -Encoding utf8NoBOM
    Entry-CaptureImage ($Id+'-track-modal') $tree -Title 'Multiple subtitle tracks found'
    $failed=@($checks|Where-Object {!$_.contained})
    if($failed.Count){$first=$failed[0];throw ('Matroska track target '+$first.target+' '+($first.target_bounds|ConvertTo-Json -Compress)+' is clipped by '+$first.clip+' '+($first.clip_bounds|ConvertTo-Json -Compress))}
    $pending=Grid-Observe ($Id+'-track-pending')
    if(!$pending.state.document.loading){throw 'Matroska track choice must remain part of the active asynchronous subtitle load.'}
    return [pscustomobject]@{tree=$tree;window=$window;choices=@($choices|ForEach-Object target);pending=$pending}
}
function Mkv-Choose($Dialog,[ValidateRange(0,7)][int]$Index) {
    if($Index -ge $Dialog.choices.Count){throw 'Matroska scenario selected an absent supported track.'}
    Entry-ClickTarget $Dialog.choices[$Index]
    Entry-Click 'OK' 'Multiple subtitle tracks found'
}
function Mkv-Ass($Ass,$Oracle) {
    foreach($field in 'events','styles','info','extradata','attachments'){Folding-RequireField $Ass $field ([array])}
    foreach($field in 'events','styles','info') {
        if(($Ass.$field -join "`n") -cne ($Oracle.$field -join "`n")){throw ('Complete imported Matroska '+$field+' differs from the independent literal track oracle.')}
    }
    if($Ass.attachments.Count -ne 0 -or $Ass.extradata.Count -ne $Oracle.extradata.Count){throw 'Matroska import changed its complete extradata or attachment inventory.'}
    for($i=0;$i -lt $Oracle.extradata.Count;$i++) {
        $actual=$Ass.extradata[$i];$expected=$Oracle.extradata[$i]
        Folding-RequireField $actual 'id' ([long]);Folding-RequireField $actual 'key' ([string]);Folding-RequireField $actual 'value' ([string])
        if($actual.id -ne $expected.id -or $actual.key -cne $expected.key -or $actual.value -cne $expected.value){throw 'Matroska import changed a complete codec-private extradata entry.'}
    }
}
function Mkv-EditorBinding($Sample,$Oracle) {
    $s=$Sample.state;$active=$s.document.active_row
    if($active -isnot [long] -or $active -lt 0 -or $active -ge $Oracle.events.Count -or $active -ge $s.ass.events.Count -or
        $Oracle.editor_bodies -isnot [array] -or $Oracle.editor_bodies.Count -ne $Oracle.events.Count){throw 'Matroska editor binding has no exact active row in its complete independent body oracle.'}
    $parts=$Oracle.events[$active].Split(',',10)
    if($parts.Count -ne 10){throw 'Matroska editor binding has an incomplete literal event oracle.'}
    $expectedBody=$Oracle.editor_bodies[$active];$fields=$s.grid.fields;$main=$Sample.tree.MainWindow
    foreach($name in 'body','actor','style','start','end') {
        Folding-RequireField $fields.$name 'enabled' ([bool]);Folding-RequireField $fields.$name 'text' ([string])
    }
    $bodies=@(Entry-Nodes $main|Where-Object {$_.node.elementDocument -and
        @($_.ancestors|Where-Object control -ceq 'MultilineTextBox').Count -and
        (Entry-NodeText $_.node) -ceq $expectedBody -and (Entry-Visible $_.node $main)})
    if($bodies.Count -gt 1){throw 'Matroska actual native multiline editor body is not unique.'}
    $enabled=@($fields.body,$fields.actor,$fields.style,$fields.start,$fields.end|Where-Object {!$_.enabled}).Count -eq 0
    $expectedStart=if($s.grid.time_mode -eq 1){$Oracle.times[$active][0]}else{$parts[1]}
    $expectedEnd=if($s.grid.time_mode -eq 1){$Oracle.times[$active][1]}else{$parts[2]}
    $matches=$fields.body.text -ceq $expectedBody -and $fields.actor.text -ceq $parts[4] -and $fields.style.text -ceq $parts[3] -and
        $fields.start.text -ceq $expectedStart -and $fields.end.text -ceq $expectedEnd
    return [pscustomobject]@{ready=(!$s.document.loading -and $enabled -and $matches -and $bodies.Count -eq 1);enabled=$enabled;fields_match_literal=$matches;native_body_matches=($bodies.Count -eq 1);expected_body=$expectedBody}
}
function Mkv-Content($Sample,[string]$Path,$Oracle,[switch]$Adopted) {
    Mkv-Ass $Sample.state.ass $Oracle
    $mode=if([IO.Path]::GetExtension($Path) -ieq '.ass'){0}else{1}
    if($Sample.state.document.path -cne $Path -or $Sample.state.grid.time_mode -ne $mode -or $Sample.state.grid.total_source_rows -ne $Oracle.events.Count -or
        $Sample.state.grid.total_rows -ne $Oracle.events.Count -or $Sample.state.grid.folding.groups.Count -ne 0 -or $Sample.state.ass.row_ids.Count -ne $Oracle.events.Count -or
        @($Sample.state.ass.row_ids|Sort-Object -Unique).Count -ne $Oracle.events.Count -or !(Mkv-EditorBinding $Sample $Oracle).ready){throw 'Matroska full source rows, identities, Exact mode, path or actual editor binding differs.'}
    if($Adopted -and ($Sample.state.document.modified -or $Sample.state.document.draft -or $Sample.state.document.can_undo -or $Sample.state.document.can_redo -or
        $Sample.state.document.active_row -ne 0 -or ($Sample.state.document.selected_rows -join ',') -cne '0' -or $Sample.state.grid.anchor_row -ne 0 -or
        $Sample.state.grid.selection_navigation.can_back -or $Sample.state.grid.selection_navigation.can_forward -or $null -ne $Sample.state.grid.selection_navigation.anchor)){throw 'Matroska adoption retained old document editing state.'}
}
function Mkv-Disk([string]$Path,$Oracle,[string]$Id) {
    $lines=[Text.UTF8Encoding]::new($false,$true).GetString([IO.File]::ReadAllBytes($Path)).TrimStart([char]0xfeff) -split '\r?\n'
    $section='';$info=@();$attachments=@();$extra=@()
    foreach($line in $lines) {
        if($line -match '^\['){$section=$line}
        elseif($section -ceq '[Script Info]' -and $line -match '^[^;\s][^:]*:'){$info+=$line}
        elseif($section -cin @('[Fonts]','[Graphics]') -and $line){$attachments+=$line}
        elseif($section -ceq '[Aegisub Extradata]' -and $line -match '^Data:') {
            if($line -cne 'Data: 0,intake.key,epayload'){throw 'Converted ASS disk contains unexpected extradata bytes.'}
            $extra+=[pscustomobject]@{id=[long]0;key='intake.key';value='payload'}
        }
    }
    Mkv-Ass ([pscustomobject]@{events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'});styles=@($lines|Where-Object {$_ -cmatch '^Style:'});info=$info;extradata=$extra;attachments=$attachments}) $Oracle
    [ordered]@{id=$Id;relative_path=[IO.Path]::GetRelativePath($outputPath,$Path);events=$Oracle.events;styles=$Oracle.styles;info=$Oracle.info;sha256=(Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash}|
        ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath ($Id+'-disk.json')) -Encoding utf8NoBOM
}
function Mkv-ImportReadiness($Sample,[string]$Path,[string[]]$Order,$Oracle,[string[]]$PreviousOrder,$Identity) {
    $s=$Sample.state
    foreach($field in 'loading','modified','draft'){Folding-RequireField $s.document $field ([bool])}
    Folding-RequireField $s.document 'path' ([string]);Folding-RequireField $s.grid 'subtitle_recent' ([array])
    $entries=@($s.grid.subtitle_recent)
    for($i=0;$i -lt $entries.Count;$i++) {
        foreach($field in 'exists','enabled'){Folding-RequireField $entries[$i] $field ([bool])}
        foreach($field in 'path','command'){Folding-RequireField $entries[$i] $field ([string])}
        if(!$entries[$i].exists -or $entries[$i].command -cne ('recent/subtitle/'+$i)){throw 'Matroska publication changed an existing indexed MRU identity.'}
    }
    $currentOrder=$entries.path -join "`n"
    if($currentOrder -cne ($Order -join "`n") -and $currentOrder -cne ($PreviousOrder -join "`n")){throw 'Matroska publication produced an unexpected MRU inventory rather than the exact old or final order.'}
    if($s.document.path -cne $Path) {
        if($Identity){throw 'Accepted Matroska publication changed its pinned source path.'}
        return [pscustomobject]@{ready=$false;identity=$null;boundary='awaiting adopted source'}
    }
    Mkv-Ass $s.ass $Oracle
    foreach($field in 'revision','committed_revision'){Folding-RequireField $s.document $field ([long])}
    Folding-RequireField $s.ass 'row_ids' ([array]);Folding-RequireField $s.grid 'time_mode' ([long])
    foreach($id in $s.ass.row_ids){if($id -isnot [long]){throw 'Matroska publication row identity must be explicitly typed.'}}
    if($s.ass.row_ids.Count -ne $Oracle.events.Count -or @($s.ass.row_ids|Sort-Object -Unique).Count -ne $Oracle.events.Count -or $s.document.modified -or $s.document.draft){throw 'Matroska adopted source changed its complete identities or clean state before final publication.'}
    $candidate=[pscustomobject]@{revision=$s.document.revision;committed_revision=$s.document.committed_revision;row_ids=($s.ass.row_ids -join ',')}
    if($Identity -and ($candidate.revision -ne $Identity.revision -or $candidate.committed_revision -ne $Identity.committed_revision -or $candidate.row_ids -cne $Identity.row_ids)){throw 'Matroska final publication changed its pinned adopted revision or row identities.'}
    if($s.grid.time_mode -notin @(0,1)){throw 'Matroska publication reported an unexpected time-mode discriminator.'}
    foreach($field in 'body','actor','style','start','end') {
        Folding-RequireField $s.grid.fields.$field 'enabled' ([bool]);Folding-RequireField $s.grid.fields.$field 'text' ([string])
    }
    $expectedMode=if([IO.Path]::GetExtension($Path) -ieq '.ass'){0}else{1}
    $ready=!$s.document.loading -and $s.grid.time_mode -eq $expectedMode -and $currentOrder -ceq ($Order -join "`n") -and
        @($entries|Where-Object {!$_.enabled}).Count -eq 0 -and (Mkv-EditorBinding $Sample $Oracle).ready
    return [pscustomobject]@{ready=$ready;identity=$candidate;boundary=$(if($ready){'complete final publication'}else{'awaiting final mode, fields, enabled routes and literal native binding'})}
}
function Mkv-WaitContent([string]$Id,[string]$Path,[string[]]$Order,$Oracle,[string[]]$PreviousOrder) {
    $deadline=[Diagnostics.Stopwatch]::StartNew();$identity=$null
    do {
        $sample=Grid-Observe $Id
        $readiness=Mkv-ImportReadiness $sample $Path $Order $Oracle $PreviousOrder $identity
        $identity=$readiness.identity
        if(!$readiness.ready){continue}
        Recent-Store $sample $Order -Disk
        $owners=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Handle -eq $sample.state.hwnd -and $_.Visible -and $_.Class -ceq 'VczhWindow'})
        if($owners.Count -ne 1 -or !$owners[0].Enabled){throw 'Final Matroska content publication did not restore its exact native enabled owner.'}
        return $sample
    } while($deadline.Elapsed.TotalSeconds -lt 20)
    throw ('Matroska content did not publish exact final mode, fields and routes within twenty seconds: '+$Id)
}
function Mkv-WaitImport([string]$Id,[string]$Path,[string[]]$Order,[string]$JobId,$Oracle,[string[]]$PreviousOrder) {
    if($JobId -cin $result.progress_jobs.id){throw 'A Matroska accepted-import job identity was reused.'}
    $record=[ordered]@{id=$JobId;process_id=$session.Process.Id;source=[IO.Path]::GetRelativePath($outputPath,$Path);observed_progress_controls=$false;progress_windows=@();normal_adoption=$false;no_pending_progress=$false}
    $deadline=[Diagnostics.Stopwatch]::StartNew();$identity=$null
    do {
        $sample=Grid-Observe $Id
        $progress=@($sample.tree.SubWindows|Where-Object title -ceq 'Parsing Matroska')
        if($progress.Count -gt 1){throw 'Matroska import exposed multiple progress Controls identities.'}
        if($progress.Count) {
            $record.observed_progress_controls=$true
            $record.progress_windows+=@{window_id=$progress[0].windowId;bounds=$progress[0].bounds;controls_sequence=$sequence;process_id=$session.Process.Id}
        }
        $readiness=Mkv-ImportReadiness $sample $Path $Order $Oracle $PreviousOrder $identity
        $identity=$readiness.identity
        if(!$readiness.ready){continue}
        Recent-Store $sample $Order -Disk
        $tree=Entry-Tree
        if(@($tree.SubWindows|Where-Object title -ceq 'Parsing Matroska').Count){throw 'Matroska adopted a document before retiring its progress window.'}
        $native=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Class -ceq 'VczhWindow'})
        $owners=@($native|Where-Object {$_.Handle -eq $sample.state.hwnd})
        if(@($native|Where-Object Text -ceq 'Parsing Matroska').Count -or $owners.Count -ne 1 -or !$owners[0].Enabled){throw 'Completed Matroska import retained native progress or failed to restore its actual owner.'}
        $record.normal_adoption=$true;$record.no_pending_progress=$true
        $result.progress_jobs+=$record
        return $sample
    } while($deadline.Elapsed.TotalSeconds -lt 20)
    throw ('Matroska import did not finish within the existing twenty-second adoption boundary: '+$JobId)
}
function Mkv-RawTimes($Sample,$Times,[string]$Id) {
    if($Sample.state.grid.time_mode -ne 1 -or $Times.Count -ne $Sample.state.ass.events.Count){throw 'Matroska raw-time oracle requires the complete Exact-mode source.'}
    $current=$Sample;$actual=@()
    for($i=0;$i -lt $Times.Count;$i++) {
        $current=Structural-Select $current @($i)
        if($current.state.document.active_row -ne $i -or $current.state.grid.fields.start.text -cne $Times[$i][0] -or $current.state.grid.fields.end.text -cne $Times[$i][1]){throw ('Matroska exact raw millisecond packet-timestamp oracle differs at row '+$i)}
        $actual+=@{row=$i;start=$current.state.grid.fields.start.text;end=$current.state.grid.fields.end.text;row_id=$current.state.ass.row_ids[$i]}
    }
    $actual|ConvertTo-Json -Depth 4|Set-Content (Join-Path $outputPath ($Id+'-raw-times.json')) -Encoding utf8NoBOM
    $current=Structural-Select $current @(0)
    if(($current.state.ass|ConvertTo-Json -Depth 12 -Compress) -cne ($Sample.state.ass|ConvertTo-Json -Depth 12 -Compress) -or
        $current.state.document.modified -or $current.state.document.draft -or $current.state.document.can_undo -or $current.state.document.can_redo){throw 'Raw packet-timestamp inspection changed the complete imported source or editing history.'}
    return $current
}

function Mkv-Fixture {
    $path=Join-Path $outputPath 'container 日本語 Ω.mkv'
    Copy-Item -LiteralPath (Join-Path $repo 'tests/fixtures/subtitle-intake/multi-ass-utf8.mkv') -Destination $path
    $ass=[pscustomobject]@{
        info=@('Title: Embedded Matroska fixture Ω','ScriptType: v4.00+','PlayResX: 1280','PlayResY: 720','WrapStyle: 2','ScaledBorderAndShadow: yes','UnknownField: retained embedded metadata')
        styles=@('Style: Default,Arial,27,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,1,2,11,22,33,1','Style: Review,Noto Sans,31,&H00112233,&H000000FF,&H00000000,&H00000000,-1,0,0,0,110,95,1,0,1,3,2,8,44,55,66,1')
        events=@('Dialogue: 3,0:00:01.23,0:00:03.45,Default,語り手,11,22,33,review,{=0}{\i1}你好 Ω\N日本語 😀','Dialogue: 7,0:00:04.56,0:00:06.78,Review,Reviewer,44,55,66,note,café & literal {x}','Dialogue: 0,0:00:07.89,0:00:09.01,Default,,0,0,0,,مرحبا tail','Dialogue: 2,0:00:10.12,0:00:11.34,Review,歌手,77,88,99,carry,{\bord2}Final 🌏, comma')
        editor_bodies=@('{\i1}你好 Ω\N日本語 😀','café & literal {x}','مرحبا tail','{\bord2}Final 🌏, comma')
        extradata=@([pscustomobject]@{id=[long]0;key='intake.key';value='payload'})
        times=@(@('0:00:01.230','0:00:03.450'),@('0:00:04.560','0:00:06.780'),@('0:00:07.890','0:00:09.010'),@('0:00:10.120','0:00:11.340'))
    }
    $utf8=[pscustomobject]@{
        info=@('Title: Default Aegisub file','ScriptType: v4.00+','WrapStyle: 0','ScaledBorderAndShadow: yes','PlayResX: 640','PlayResY: 480','LayoutResX: 640','LayoutResY: 480','YCbCr Matrix: None')
        styles=@('Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1')
        events=@('Dialogue: 0,0:00:00.13,0:00:01.88,Default,,0,0,0,,UTF8 first Ω\N日本語 😀','Dialogue: 0,0:00:02.35,0:00:04.57,Default,,0,0,0,,literal braces {x} & café','Dialogue: 0,0:00:06.79,0:00:08.90,Default,,0,0,0,,مرحبا tail','Dialogue: 0,0:00:10.01,0:00:11.24,Default,,0,0,0,,Final UTF8 🌏, comma')
        editor_bodies=@('UTF8 first Ω\N日本語 😀','literal braces {x} & café','مرحبا tail','Final UTF8 🌏, comma')
        extradata=@()
        times=@(@('0:00:00.125','0:00:01.875'),@('0:00:02.345','0:00:04.567'),@('0:00:06.789','0:00:08.901'),@('0:00:10.013','0:00:11.237'))
    }
    $script:matroskaLabels=@('1 (S_TEXT/ASS jpn): ASS review Ω','2 (S_TEXT/UTF8 eng): UTF8 notes')
    return [pscustomobject]@{path=$path;bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($path));ass=$ass;utf8=$utf8}
}
function Mkv-Source($Fixture) {
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($Fixture.path)) -cne $Fixture.bytes){throw 'Matroska import/edit/ASS conversion changed the original complete container bytes.'}
}
function Mkv-Startup([string]$Phase,$Fixture,[string[]]$Order) {
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$Fixture.path)
    $result.startup_inputs+=@{phase=$Phase;arguments=$arguments;expected_modals=2;operand=$Fixture.path}
    $native=Entry-Start $Phase -Arguments $arguments -ExpectMatroskaTrack
    $tree=Entry-Tree;$main=Entry-Window $tree
    if($session.ValidateEntryWindow($main.windowId) -ne $native.owner.Handle -or $session.MainWindow.ToInt64() -ne $native.owner.Handle){throw 'Startup Matroska track Controls did not bind the verified native main window.'}
    $script:gridIdentity=$null;$dialog=Mkv-TrackDialog ($Phase+'-initial');$empty=$dialog.pending
    if($empty.state.process_id -ne $native.process_id -or $empty.state.hwnd -ne $native.owner.Handle -or $empty.state.document.path -cne '' -or
        $empty.state.ass.events.Count -ne 0 -or $empty.state.ass.row_ids.Count -ne 0 -or $empty.state.grid.total_source_rows -ne 0 -or
        $empty.state.document.modified -or $empty.state.document.draft -or $empty.state.document.can_undo -or $empty.state.document.can_redo){throw 'Startup Matroska track pending load adopted content before acceptance or changed its empty owner.'}
    $script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    Folding-RequireField $empty.state.grid 'subtitle_recent' ([array]);$entries=@($empty.state.grid.subtitle_recent)
    if($entries.Count -ne $Order.Count -or ($entries.path -join "`n") -cne ($Order -join "`n")){throw 'Pending Matroska track changed full MRU order or paths.'}
    for($i=0;$i -lt $entries.Count;$i++) {
        foreach($field in 'exists','enabled'){Folding-RequireField $entries[$i] $field ([bool])}
        if(!$entries[$i].exists -or $entries[$i].enabled -or $entries[$i].command -cne ('recent/subtitle/'+$i)){throw 'Pending Matroska track must retain exact existing indexed routes disabled by its owned modal.'}
    }
    $mru=Get-Content (Join-Path $outputPath 'profile/user/mru.json') -Raw|ConvertFrom-Json;Folding-RequireField $mru 'Subtitle' ([array])
    if($mru.Subtitle.Count -ne $Order.Count -or ($mru.Subtitle -join "`n") -cne ($Order -join "`n")){throw 'Pending Matroska track changed full persisted MRU.'}
    return $dialog
}
function Entry-Scenario {
    $result.progress_jobs=@();$result.commands=@();$result.fold_commands=@();$result.startup_inputs=@();$script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=Get-Content (Join-Path $repo 'src/libresrc/default_config.json') -Raw|ConvertFrom-Json -AsHashtable
    $config.App.Language='en_US';$config.App.'First Start'=$false;$config.App.Auto.Save=$false;$config.App.Auto.'Save on Every Change'=$false;$config.App.Auto.Backup=$true;$config.App.Auto.'Load Linked Files'=0
    $config.Discord.Enabled=$false;$config.Limits.MRU=10;$config.Audio.Auto.Commit=$false;$config.Subtitle.'Default Resolution'.Auto=$false;$config.Subtitle.'Default Resolution'.Width=640;$config.Subtitle.'Default Resolution'.Height=480
    $config.Subtitle.Grid.'Show Folding Column'=$true;$config.Subtitle.Grid.'Hide Overrides'=0;$config.Subtitle.Grid.'Focus Allow'=$true;$config.Subtitle.'Edit Box'.'Display Height'=180
    $config.'Subtitle Format'.SRT=@{'Default Style Catalog'=''}
    $config|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S')}}|ConvertTo-Json -Depth 7|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $fixture=Mkv-Fixture;$baseFixture=Recent-Fixture (Join-Path $outputPath 'Matroska previous owner.ass') 'Matroska previous';$saved=Join-Path $outputPath 'Matroska converted.ass';$startupSaved=Join-Path $outputPath 'Matroska startup saved.ass'
    [ordered]@{scenario_deadline_seconds=600;maximum_run_attempts=1;task_attempt_budget=3;labels=$script:matroskaLabels;ass=$fixture.ass;utf8=$fixture.utf8;
        oracle_source='Authored tests/fixtures/subtitle-intake/embedded.ass and embedded.srt; literal raw packet times independently checked in every native row';
        progress_observation='Only actual fresh Controls are recorded if observed; full adoption and no pending progress are mandatory. Deterministic runner cancellation/error covered by component progress smoke';
        choice_model='component-covered request ID/default index; native selects actual exact track label and distinguishes complete literal content';save_destination='ASS'}|
        ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'matroska-literal-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'matroska-first';$session.Resize(1920,1000)
    $null=Entry-Wait {param($tree) $b=$tree.MainWindow.bounds;($b.x2-$b.x1) -eq 1920 -and ($b.y2-$b.y1) -eq 1000}
    $empty=Grid-Wait 'matroska-empty';$b=$empty.tree.MainWindow.bounds
    if(($b.x2-$b.x1) -ne 1920 -or ($b.y2-$b.y1) -ne 1000){throw 'Initial Matroska owner snapshot does not match its exact resized allocation.'}
    $script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    Entry-Picker $baseFixture.path;$result.commands+='subtitle/open';$order=@($baseFixture.path);$initial=Recent-WaitAdopt 'matroska-owner' $baseFixture.path $order -Clean;Recent-Content $initial $baseFixture -Clean
    $null=Structural-Select $initial @(1,2);Selection-Menu 'grid/selection/anchor';$body='Matroska retained owner café Ω😀'
    Entry-TypeTarget (Grid-Field (Grid-Wait 'matroska-owner-pinned') 'body') $body;$dirty=Grid-Wait 'matroska-owner-edited' {param($s) $s.document.modified}
    Entry-ClickTarget (Grid-Field $dirty 'body');Entry-Key 'Ctrl+Home';for($i=0;$i -lt 5;$i++){Entry-Key 'Shift+Right'}
    $dirty=Grid-Wait 'matroska-owner-caret' {param($s) $s.document.bookmark.selection_start -eq 0 -and $s.document.bookmark.selection_end -eq 5}
    Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.50';$pending=Grid-Wait 'matroska-owner-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'}
    $configBefore=Visual-ConfigBytes;Entry-Picker $fixture.path;Recent-Decision $pending 7 'matroska-open-cancel-discard' -NextPrompt
    $dialog=Mkv-TrackDialog 'matroska-open-cancel';Entry-Click 'Cancel' 'Multiple subtitle tracks found';$kept=Recent-WaitAdopt 'matroska-open-cancel-retained' $baseFixture.path $order
    Recent-Preserve $kept $pending;Visual-Bookmark $kept $body 0 5;Recent-Store $kept $order -Disk;Mkv-Source $fixture
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled Matroska track choice changed complete profile configuration.'}
    Entry-Evidence 'EntryMatroskaTrackCancelRetainsFullDirtyOwnerMruAndConfiguration' $kept.tree -Image
    Entry-Picker $fixture.path;Recent-Decision $kept 7 'matroska-open-accept-discard' -NextPrompt;$dialog=Mkv-TrackDialog 'matroska-open-accept';Mkv-Choose $dialog 0
    $order=@($fixture.path,$baseFixture.path);$imported=Mkv-WaitImport 'matroska-open-adopted' $fixture.path $order 'matroska-ass-open' $fixture.ass @($baseFixture.path);Mkv-Content $imported $fixture.path $fixture.ass -Adopted
    $imported=Mkv-RawTimes $imported $fixture.ass.times 'matroska-ass';Recent-Store $imported $order -Disk;Mkv-Source $fixture
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Accepted Matroska track choice unexpectedly persisted configuration.'}
    Entry-Evidence 'EntryMatroskaAssTrackAdoptsCompletePrivateMetadataAndExactEvents' $imported.tree -Image
    Entry-TypeTarget (Grid-Field $imported 'body') 'Converted Matroska Ω😀';$edited=Grid-Wait 'matroska-conversion-edited' {param($s) $s.document.modified}
    Entry-TypeTarget (Grid-Field $edited 'end') '0:00:03.753';$pending=Grid-Wait 'matroska-conversion-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:03.753'}
    $result.commands+='subtitle/save';Entry-Key 'Ctrl+S';Recent-FinishSaveChooser $saved 'matroska-save-cancel' -Cancel
    $kept=Recent-WaitAdopt 'matroska-save-retained' $fixture.path $order;Recent-Preserve $kept $pending;Recent-Store $kept $order -Disk;Mkv-Source $fixture
    if(Test-Path -LiteralPath $saved){throw 'Cancelled Matroska conversion created its destination.'}
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled Matroska conversion changed complete configuration.'}
    Entry-Key 'Ctrl+S';Recent-FinishSaveChooser $saved 'matroska-save-accept';$order=@($saved,$fixture.path,$baseFixture.path)
    $convertedOracle=$fixture.ass|ConvertTo-Json -Depth 8|ConvertFrom-Json;$convertedOracle.events[0]='Dialogue: 3,0:00:01.23,0:00:03.75,Default,語り手,11,22,33,review,{=0}Converted Matroska Ω😀';$convertedOracle.editor_bodies[0]='Converted Matroska Ω😀';$convertedOracle.times[0][1]='0:00:03.753'
    $converted=Mkv-WaitContent 'matroska-converted' $saved $order $convertedOracle @($fixture.path,$baseFixture.path)
    Mkv-Content $converted $saved $convertedOracle;Mkv-Disk $saved $convertedOracle 'matroska-converted';Recent-Store $converted $order -Disk;Mkv-Source $fixture
    Entry-Evidence 'EntryMatroskaCancellableAssConversionPreservesSourceAndFullDisk' $converted.tree -Image
    $configBefore=Visual-ConfigBytes;$null=Recent-Popup $order 1;$dialog=Mkv-TrackDialog 'matroska-recent-cancel';Entry-Click 'Cancel' 'Multiple subtitle tracks found'
    $kept=Recent-WaitAdopt 'matroska-recent-retained' $saved $order;Recent-Preserve $kept $converted;Recent-Store $kept $order -Disk
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled Recent Matroska track choice changed complete configuration.'}
    Entry-Evidence 'EntryMatroskaActualRecentRepromptsAndCancelRetainsCompleteOwner' $kept.tree -Image
    $null=Recent-Popup $order 1;$dialog=Mkv-TrackDialog 'matroska-recent-accept';Mkv-Choose $dialog 1
    $order=@($fixture.path,$saved,$baseFixture.path);$alternate=Mkv-WaitImport 'matroska-recent-utf8' $fixture.path $order 'matroska-utf8-recent' $fixture.utf8 @($saved,$fixture.path,$baseFixture.path);Mkv-Content $alternate $fixture.path $fixture.utf8 -Adopted
    $alternate=Mkv-RawTimes $alternate $fixture.utf8.times 'matroska-utf8';Recent-Store $alternate $order -Disk
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Recent track acceptance unexpectedly persisted a choice.'}
    Entry-Evidence 'EntryMatroskaRecentUtf8TrackUsesIndependentDefaultsAndExactTimes' $alternate.tree -Image
    Mkv-Source $fixture;Recent-NoPicker
    if($result.progress_jobs.Count -ne 2 -or @((Entry-Tree).SubWindows|Where-Object title -ceq 'Parsing Matroska').Count){throw 'Completed first-process Matroska imports retained pending progress or lost an accepted job boundary.'}
    Entry-Evidence 'EntryMatroskaCompletedImportsRetireProgressAndRestoreNativeOwner' $alternate.tree -Image
    Entry-Stop;$script:gridIdentity=$null;$configBefore=Visual-ConfigBytes
    $dialog=Mkv-Startup 'matroska-startup-cancel' $fixture $order;Entry-Click 'Cancel' 'Multiple subtitle tracks found';$empty=Recent-WaitAdopt 'matroska-startup-cancelled' '' $order -Clean
    if($empty.state.ass.events.Count -or $empty.state.ass.row_ids.Count -or $empty.state.grid.total_source_rows){throw 'Cancelled startup track adopted a default-only or partial source.'}
    Recent-Store $empty $order -Disk
    $cancelTree=Entry-Tree;$cancelOwners=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Handle -eq $empty.state.hwnd -and $_.Visible -and $_.Class -ceq 'VczhWindow'})
    if($cancelOwners.Count -ne 1 -or !$cancelOwners[0].Enabled -or @($cancelTree.SubWindows|Where-Object title -cin @('Multiple subtitle tracks found','Parsing Matroska')).Count){throw 'Startup track cancellation did not restore its enabled empty native owner or retire its pending modal.'}
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled startup track changed complete configuration.'}
    $session.Resize(1920,1000);$null=Entry-Wait {param($tree) $b=$tree.MainWindow.bounds;($b.x2-$b.x1) -eq 1920 -and ($b.y2-$b.y1) -eq 1000};Entry-Picker $saved;$order=@($saved,$fixture.path,$baseFixture.path)
    $recovered=Mkv-WaitContent 'matroska-startup-recovered' $saved $order $convertedOracle @($fixture.path,$saved,$baseFixture.path);Mkv-Content $recovered $saved $convertedOracle -Adopted;Recent-Store $recovered $order -Disk
    Entry-Evidence 'EntryMatroskaStartupTrackCancelRetainsEmptyOwnerAndRecoversAss' $recovered.tree -Image
    Entry-Stop;$script:gridIdentity=$null;$dialog=Mkv-Startup 'matroska-startup-accept' $fixture $order;Mkv-Choose $dialog 1
    $order=@($fixture.path,$saved,$baseFixture.path);$startup=Mkv-WaitImport 'matroska-startup-adopted' $fixture.path $order 'matroska-utf8-startup' $fixture.utf8 @($saved,$fixture.path,$baseFixture.path);Mkv-Content $startup $fixture.path $fixture.utf8 -Adopted
    $session.Resize(1920,1000);$null=Entry-Wait {param($tree) $b=$tree.MainWindow.bounds;($b.x2-$b.x1) -eq 1920 -and ($b.y2-$b.y1) -eq 1000}
    $startup=Grid-Wait 'matroska-startup-resized';$b=$startup.tree.MainWindow.bounds
    if(($b.x2-$b.x1) -ne 1920 -or ($b.y2-$b.y1) -ne 1000){throw 'Startup Matroska evidence/input snapshot does not match its exact resized allocation.'}
    Mkv-Content $startup $fixture.path $fixture.utf8 -Adopted;$startup=Mkv-RawTimes $startup $fixture.utf8.times 'matroska-startup';Recent-Store $startup $order -Disk
    Entry-Evidence 'EntryMatroskaStartupAcceptedTrackAdoptsCompleteExactSource' $startup.tree -Image
    Entry-TypeTarget (Grid-Field $startup 'body') 'Startup Matroska saved Ω😀';$null=Grid-Wait 'matroska-startup-edited' {param($s) $s.document.modified}
    Entry-Key 'Ctrl+S';Recent-FinishSaveChooser $startupSaved 'matroska-startup-save';$order=@($startupSaved,$fixture.path,$saved,$baseFixture.path)
    $finalOracle=$fixture.utf8|ConvertTo-Json -Depth 8|ConvertFrom-Json;$finalOracle.events[0]='Dialogue: 0,0:00:00.13,0:00:01.88,Default,,0,0,0,,Startup Matroska saved Ω😀';$finalOracle.editor_bodies[0]='Startup Matroska saved Ω😀'
    $final=Mkv-WaitContent 'matroska-startup-final' $startupSaved $order $finalOracle @($fixture.path,$saved,$baseFixture.path)
    Mkv-Content $final $startupSaved $finalOracle;Mkv-Disk $startupSaved $finalOracle 'matroska-startup-final';Recent-Store $final $order -Disk;Mkv-Source $fixture
    Entry-Evidence 'EntryMatroskaStartupEditAssSaveAndThreeNormalProcessesCompose' $final.tree -Image
    $result.uia_client=Stop-IsolatedDesktopUia
    if(!$result.uia_client.normal_exit -or $result.uia_client.aborted -or $result.uia_client.timed_out -or !$result.uia_client.output_drained -or $result.uia_client.exit_code -ne 0 -or $result.uia_client.requests -ne 2){throw 'Matroska requires one complete normal two-request native dirty-prompt client.'}
    Entry-Stop
}
