function Micro-Fixture {
    $path=Join-Path $outputPath 'frames 日本語 Ω.sub';$embedded=Join-Path $outputPath 'embedded café 😀.sub'
    $lines=@('{25}{49}Café Ω😀|日本語','{50}{74}{y:i}literal tag','{75}{99}العربية, comma','ignored non-MicroDVD line',
        '[120][149]Русский|한국어','{150}{174}ไทย עברית','{240}{299}Line with {\b1} ASS','{300}{349}漢字 & <literal>','{480}{599}Final हिन्दी')
    [IO.File]::WriteAllText($path,($lines -join "`r`n"),[Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText($embedded,('{1}{1}25.000000'+"`r`n"+($lines -join "`r`n")),[Text.UTF8Encoding]::new($false))
    $pal=@((Ttxt-Event '0:00:00.98' '0:00:01.98' 'Café Ω😀\N日本語'),(Ttxt-Event '0:00:01.98' '0:00:02.98' '{y:i}literal tag'),
        (Ttxt-Event '0:00:02.98' '0:00:03.98' 'العربية, comma'),(Ttxt-Event '0:00:04.78' '0:00:05.98' 'Русский\N한국어'),
        (Ttxt-Event '0:00:05.98' '0:00:06.98' 'ไทย עברית'),(Ttxt-Event '0:00:09.58' '0:00:11.98' 'Line with {\b1} ASS'),
        (Ttxt-Event '0:00:11.98' '0:00:13.98' '漢字 & <literal>'),(Ttxt-Event '0:00:19.18' '0:00:23.98' 'Final हिन्दी'))
    $ntsc=@((Ttxt-Event '0:00:01.02' '0:00:02.07' 'Café Ω😀\N日本語'),(Ttxt-Event '0:00:02.07' '0:00:03.11' '{y:i}literal tag'),
        (Ttxt-Event '0:00:03.11' '0:00:04.15' 'العربية, comma'),(Ttxt-Event '0:00:04.98' '0:00:06.24' 'Русский\N한국어'),
        (Ttxt-Event '0:00:06.24' '0:00:07.28' 'ไทย עברית'),(Ttxt-Event '0:00:09.99' '0:00:12.49' 'Line with {\b1} ASS'),
        (Ttxt-Event '0:00:12.49' '0:00:14.58' '漢字 & <literal>'),(Ttxt-Event '0:00:20.00' '0:00:25.00' 'Final हिन्दी'))
    $palRaw=@(@('0:00:00.980','0:00:01.980'),@('0:00:01.980','0:00:02.980'),@('0:00:02.980','0:00:03.980'),@('0:00:04.780','0:00:05.980'),
        @('0:00:05.980','0:00:06.980'),@('0:00:09.580','0:00:11.980'),@('0:00:11.980','0:00:13.980'),@('0:00:19.180','0:00:23.980'))
    $ntscRaw=@(@('0:00:01.022','0:00:02.065'),@('0:00:02.065','0:00:03.107'),@('0:00:03.107','0:00:04.150'),@('0:00:04.984','0:00:06.236'),
        @('0:00:06.236','0:00:07.278'),@('0:00:09.989','0:00:12.492'),@('0:00:12.492','0:00:14.577'),@('0:00:19.999','0:00:25.004'))
    return [pscustomobject]@{path=$path;embedded=$embedded;pal=$pal;ntsc=$ntsc;pal_raw=$palRaw;ntsc_raw=$ntscRaw;
        source_bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($path));embedded_bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($embedded))}
}
function Micro-Source($Fixture) {
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($Fixture.path)) -cne $Fixture.source_bytes -or
        [Convert]::ToBase64String([IO.File]::ReadAllBytes($Fixture.embedded)) -cne $Fixture.embedded_bytes){throw 'MicroDVD import/conversion changed an original source.'}
}
function Micro-Choices {
    return @('15.000 FPS','23.976 FPS (Decimated NTSC)','24.000 FPS (FILM)','25.000 FPS (PAL)','29.970 FPS (NTSC)',
        '30.000 FPS','50.000 FPS (PAL x2)','59.940 FPS (NTSC x2)','60.000 FPS','119.880 FPS (NTSC x4)','120.000 FPS')
}
function Micro-FpsDialog([string]$Id) {
    $labels=Micro-Choices
    $tree=Entry-Wait {
        param($t)
        $windows=@($t.SubWindows|Where-Object title -ceq 'FPS')
        if($windows.Count -gt 1){throw 'FPS readiness observed multiple modal Controls identities.'}
        if(!$windows.Count -or !$windows[0].composition){return $false}
        $candidate=$windows[0]
        $ownerHandle=$session.ValidateEntryWindow($t.MainWindow.windowId)
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
        $fps=@($tops|Where-Object {$_.Class -ceq 'VczhWindow' -and $_.Text -ceq 'FPS'})
        $owners=@($tops|Where-Object {$_.Handle -eq $ownerHandle})
        if($fps.Count -ne 1 -or !$fps[0].Enabled -or $fps[0].Owner -ne $ownerHandle -or $owners.Count -ne 1 -or $owners[0].Enabled){throw 'FPS readiness lost its actual owned enabled modal or disabled main-window identity.'}
        $items=@(Entry-Nodes $candidate|Where-Object {(Entry-NodeText $_.node) -cin $labels}|Sort-Object {$_.node.bounds.y1})
        if($items.Count -ne $labels.Count -or (@($items|ForEach-Object {Entry-NodeText $_.node}) -join "`n") -cne ($labels -join "`n")){return $false}
        foreach($item in $items) {
            foreach($clip in @($candidate.bounds)+@($item.ancestors|ForEach-Object bounds)) {
                if(!(Entry-Visible $item.node ([pscustomobject]@{bounds=$clip}))){return $false}
            }
        }
        return $true
    }
    $window=Entry-Window $tree 'FPS';$main=Entry-Window $tree;$mainHandle=$session.ValidateEntryWindow($main.windowId)
    $native=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
    $dialogs=@($native|Where-Object {$_.Class -ceq 'VczhWindow' -and $_.Text -ceq 'FPS' -and $_.Enabled -and $_.Owner -eq $mainHandle})
    $owners=@($native|Where-Object {$_.Handle -eq $mainHandle -and !$_.Enabled})
    if($dialogs.Count -ne 1 -or $owners.Count -ne 1){throw 'FPS choice must be an enabled actual owned modal over the disabled same main window.'}
    $dialogHandle=$session.ValidateOwnedWindow($dialogs[0].Handle)
    $targets=@(@{name='message';target=(Entry-Caption $window 'Please choose the appropriate FPS for the subtitles:')})
    foreach($label in $labels){$targets+=@{name=$label;target=(Entry-Caption $window $label)}}
    $targets+=@(@{name='accept';target=(Entry-Caption $window 'OK')},@{name='cancel';target=(Entry-Caption $window 'Cancel')})
    $choices=@($targets|Where-Object {$_.name -cin $labels}|Sort-Object {$_.target.node.bounds.y1})
    if(($choices.name -join "`n") -cne ($labels -join "`n")){throw 'Actual FPS list does not expose the exact ordered eleven no-video choices.'}
    $lists=@($choices[0].target.ancestors|Where-Object control -match 'TextList')
    if($lists.Count -ne 1){throw 'FPS labels must belong to one actual TextList.'}
    foreach($choice in $choices) {
        if(@($choice.target.ancestors|Where-Object {[object]::ReferenceEquals($_,$lists[0])}).Count -ne 1){throw 'FPS labels do not share one actual list owner.'}
    }
    $nativeClient=$session.OwnedClientBounds($dialogHandle);$dpi=$session.OwnedWindowDpi($dialogHandle)
    $nativeBounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$nativeClient.Right*96/$dpi);y2=[long][Math]::Truncate([long]$nativeClient.Bottom*96/$dpi)}
    $checks=@()
    foreach($entry in $targets) {
        $target=$entry.target
        if($target -isnot [pscustomobject] -or $null -eq $target.node.bounds -or !$target.window.windowId){throw ('FPS target lacks an actual Controls node/window: '+$entry.name)}
        $clips=@(@{source='Controls window';bounds=$window.bounds},@{source='native client';bounds=$nativeBounds})
        for($i=0;$i -lt $target.ancestors.Count;$i++){$clips+=@{source=('ancestor '+$i+' '+$target.ancestors[$i].control);bounds=$target.ancestors[$i].bounds}}
        foreach($clip in $clips){$checks+=@{target=$entry.name;target_bounds=$target.node.bounds;clip=$clip.source;clip_bounds=$clip.bounds;contained=(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip.bounds}))}}
    }
    $tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($Id+'-fps-dialog.json')) -Encoding utf8NoBOM
    [ordered]@{process_id=$session.Process.Id;controls_sequence=$sequence;window_id=$window.windowId;dialog=$dialogs[0];owner=$owners[0];native_client_physical=$nativeClient;dpi=$dpi;native_client_logical=$nativeBounds;checks=$checks}|
        ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath ($Id+'-fps-geometry.json')) -Encoding utf8NoBOM
    Entry-CaptureImage ($Id+'-fps-modal') $tree -Title 'FPS'
    $failed=@($checks|Where-Object {!$_.contained})
    if($failed.Count){$first=$failed[0];throw ('FPS target '+$first.target+' '+($first.target_bounds|ConvertTo-Json -Compress)+' is clipped by '+$first.clip+' '+($first.clip_bounds|ConvertTo-Json -Compress))}
    $pending=Grid-Observe ($Id+'-fps-pending')
    if(!$pending.state.document.loading){throw 'FPS choice must remain part of the active asynchronous subtitle load.'}
    return [pscustomobject]@{tree=$tree;window=$window;first=$choices[0].target;pending=$pending}
}
function Micro-Choose($Dialog,[ValidateSet(1,3)][int]$Index) {
    Entry-ClickTarget $Dialog.first;Entry-Key 'Home' 'FPS'
    for($i=0;$i -lt $Index;$i++){Entry-Key 'Down' 'FPS'}
    Entry-Click 'OK' 'FPS'
}
function Micro-Content($Sample,[string]$Path,[string[]]$Events,[switch]$Adopted) {
    Ttxt-Ass $Sample.state.ass $Events
    $mode=if([IO.Path]::GetExtension($Path) -ieq '.sub'){1}else{0}
    if($Sample.state.document.path -cne $Path -or $Sample.state.grid.time_mode -ne $mode -or $Sample.state.grid.total_source_rows -ne $Events.Count -or
        $Sample.state.grid.total_rows -ne $Events.Count -or $Sample.state.grid.folding.groups.Count -ne 0 -or $Sample.state.ass.row_ids.Count -ne $Events.Count -or
        @($Sample.state.ass.row_ids|Sort-Object -Unique).Count -ne $Events.Count -or !(Grid-EditorBinding $Sample).ready){throw 'MicroDVD full source rows, identities, Exact mode, path or editor binding differs.'}
    if($Adopted -and ($Sample.state.document.modified -or $Sample.state.document.draft -or $Sample.state.document.can_undo -or $Sample.state.document.can_redo -or
        $Sample.state.document.active_row -ne 0 -or ($Sample.state.document.selected_rows -join ',') -cne '0' -or $Sample.state.grid.anchor_row -ne 0 -or
        $Sample.state.grid.selection_navigation.can_back -or $Sample.state.grid.selection_navigation.can_forward -or $null -ne $Sample.state.grid.selection_navigation.anchor)){throw 'MicroDVD adoption retained old document editing state.'}
}
function Micro-RawTimes($Sample,$Times,[string]$Id) {
    if($Sample.state.grid.time_mode -ne 1 -or $Times.Count -ne $Sample.state.ass.events.Count){throw 'MicroDVD raw-time oracle requires the complete Exact-mode source.'}
    $current=$Sample;$actual=@()
    for($i=0;$i -lt $Times.Count;$i++) {
        $current=Structural-Select $current @($i)
        if($current.state.document.active_row -ne $i -or $current.state.grid.fields.start.text -cne $Times[$i][0] -or $current.state.grid.fields.end.text -cne $Times[$i][1]){throw ('MicroDVD exact raw millisecond frame-boundary oracle differs at row '+$i)}
        $actual+=@{row=$i;start=$current.state.grid.fields.start.text;end=$current.state.grid.fields.end.text;row_id=$current.state.ass.row_ids[$i]}
    }
    $actual|ConvertTo-Json -Depth 4|Set-Content (Join-Path $outputPath ($Id+'-raw-times.json')) -Encoding utf8NoBOM
    $current=Structural-Select $current @(0)
    if(($current.state.ass|ConvertTo-Json -Depth 12 -Compress) -cne ($Sample.state.ass|ConvertTo-Json -Depth 12 -Compress) -or
        $current.state.document.modified -or $current.state.document.draft -or $current.state.document.can_undo -or $current.state.document.can_redo){throw 'Raw frame-boundary inspection changed the complete imported source or editing history.'}
    return $current
}
function Micro-Startup([string]$Phase,$Fixture,[string[]]$Order) {
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$Fixture.path)
    $result.startup_inputs+=@{phase=$Phase;arguments=$arguments;expected_modals=2;operand=$Fixture.path}
    $native=Entry-Start $Phase -Arguments $arguments -ExpectFpsChoice
    $tree=Entry-Tree;$main=Entry-Window $tree
    if($session.ValidateEntryWindow($main.windowId) -ne $native.owner.Handle -or $session.MainWindow.ToInt64() -ne $native.owner.Handle){throw 'Startup FPS Controls did not bind the verified native main window.'}
    $script:gridIdentity=$null;$dialog=Micro-FpsDialog ($Phase+'-initial');$empty=$dialog.pending
    if($empty.state.process_id -ne $native.process_id -or $empty.state.hwnd -ne $native.owner.Handle -or $empty.state.document.path -cne '' -or
        $empty.state.ass.events.Count -ne 0 -or $empty.state.ass.row_ids.Count -ne 0 -or $empty.state.grid.total_source_rows -ne 0 -or
        $empty.state.document.modified -or $empty.state.document.draft -or $empty.state.document.can_undo -or $empty.state.document.can_redo){throw 'Startup FPS pending load adopted content before acceptance or changed its empty owner.'}
    $script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    Folding-RequireField $empty.state.grid 'subtitle_recent' ([array]);$entries=@($empty.state.grid.subtitle_recent)
    if($entries.Count -ne $Order.Count -or ($entries.path -join "`n") -cne ($Order -join "`n")){throw 'Pending FPS changed full MRU order or paths.'}
    for($i=0;$i -lt $entries.Count;$i++) {
        foreach($field in 'exists','enabled'){Folding-RequireField $entries[$i] $field ([bool])}
        if(!$entries[$i].exists -or $entries[$i].enabled -or $entries[$i].command -cne ('recent/subtitle/'+$i)){throw 'Pending FPS must retain exact existing indexed routes disabled by its owned modal.'}
    }
    $mru=Get-Content (Join-Path $outputPath 'profile/user/mru.json') -Raw|ConvertFrom-Json;Folding-RequireField $mru 'Subtitle' ([array])
    if($mru.Subtitle.Count -ne $Order.Count -or ($mru.Subtitle -join "`n") -cne ($Order -join "`n")){throw 'Pending FPS changed full persisted MRU.'}
    return $dialog
}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@();$result.startup_inputs=@();$script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=Get-Content (Join-Path $repo 'src/libresrc/default_config.json') -Raw|ConvertFrom-Json -AsHashtable
    $config.App.Language='en_US';$config.App.'First Start'=$false;$config.App.Auto.Save=$false;$config.App.Auto.'Save on Every Change'=$false;$config.App.Auto.Backup=$false;$config.App.Auto.'Load Linked Files'=0
    $config.Discord.Enabled=$false;$config.Limits.MRU=10;$config.Audio.Auto.Commit=$false;$config.Subtitle.'Default Resolution'.Auto=$false;$config.Subtitle.'Default Resolution'.Width=640;$config.Subtitle.'Default Resolution'.Height=480
    $config.Subtitle.Grid.'Show Folding Column'=$true;$config.Subtitle.Grid.'Hide Overrides'=0;$config.Subtitle.Grid.'Focus Allow'=$true;$config.Subtitle.'Edit Box'.'Display Height'=180
    $config.'Subtitle Format'.MicroDVD=@{'Default Style Catalog'=''}
    $config|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S')}}|ConvertTo-Json -Depth 7|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $fixture=Micro-Fixture;$baseFixture=Recent-Fixture (Join-Path $outputPath 'MicroDVD previous owner.ass') 'MicroDVD previous';$saved=Join-Path $outputPath 'MicroDVD converted.ass';$startupSaved=Join-Path $outputPath 'MicroDVD startup saved.ass'
    [ordered]@{scenario_deadline_seconds=600;maximum_run_attempts=1;task_attempt_budget=3;fps_choices=(Micro-Choices);pal_events=$fixture.pal;ntsc_events=$fixture.ntsc;pal_raw=$fixture.pal_raw;ntsc_raw=$fixture.ntsc_raw;
        timing_oracle_source='libaegisub/common/vfr.cpp TimeAtFrame START/END; 25/1 and 24000/1001 rational frame midpoint constants; ASS rounds at5ms';default_choice_and_request_id='component-covered; native Controls does not expose selected index or request id';save_destination='ASS'}|
        ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'microdvd-literal-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'microdvd-first';$session.Resize(1920,1000)
    $empty=Grid-Wait 'microdvd-empty';$script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    Entry-Picker $baseFixture.path;$result.commands+='subtitle/open';$order=@($baseFixture.path);$initial=Recent-WaitAdopt 'microdvd-owner' $baseFixture.path $order -Clean;Recent-Content $initial $baseFixture -Clean
    $null=Structural-Select $initial @(1,2);Selection-Menu 'grid/selection/anchor';$body='MicroDVD retained owner café Ω😀'
    Entry-TypeTarget (Grid-Field (Grid-Wait 'microdvd-owner-pinned') 'body') $body;$dirty=Grid-Wait 'microdvd-owner-edited' {param($s) $s.document.modified}
    Entry-ClickTarget (Grid-Field $dirty 'body');Entry-Key 'Ctrl+Home';for($i=0;$i -lt 5;$i++){Entry-Key 'Shift+Right'}
    $dirty=Grid-Wait 'microdvd-owner-caret' {param($s) $s.document.bookmark.selection_start -eq 0 -and $s.document.bookmark.selection_end -eq 5}
    Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.50';$pending=Grid-Wait 'microdvd-owner-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'}
    $configBefore=Visual-ConfigBytes;Entry-Picker $fixture.path;Recent-Decision $pending 7 'microdvd-open-cancel-discard' -NextPrompt
    $dialog=Micro-FpsDialog 'microdvd-open-cancel';Entry-Click 'Cancel' 'FPS';$kept=Recent-WaitAdopt 'microdvd-open-cancel-retained' $baseFixture.path $order
    Recent-Preserve $kept $pending;Visual-Bookmark $kept $body 0 5;Recent-Store $kept $order -Disk;Micro-Source $fixture
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled FPS choice changed complete profile configuration.'}
    Entry-Evidence 'EntryMicrodvdFpsCancelRetainsFullDirtyOwnerMruAndConfiguration' $kept.tree -Image
    Entry-Picker $fixture.path;Recent-Decision $kept 7 'microdvd-open-accept-discard' -NextPrompt;$dialog=Micro-FpsDialog 'microdvd-open-accept';Micro-Choose $dialog 3
    $order=@($fixture.path,$baseFixture.path);$imported=Recent-WaitAdopt 'microdvd-open-adopted' $fixture.path $order -Clean;Micro-Content $imported $fixture.path $fixture.pal -Adopted
    $imported=Micro-RawTimes $imported $fixture.pal_raw 'microdvd-pal';Recent-Store $imported $order -Disk;Micro-Source $fixture
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Accepted FPS choice unexpectedly persisted configuration.'}
    Entry-Evidence 'EntryMicrodvdAcceptedPalFullEventsAndEveryRawFrameBoundary' $imported.tree -Image
    Entry-TypeTarget (Grid-Field $imported 'body') 'Converted MicroDVD Ω😀';$edited=Grid-Wait 'microdvd-conversion-edited' {param($s) $s.document.modified}
    Entry-TypeTarget (Grid-Field $edited 'end') '0:00:04.753';$pending=Grid-Wait 'microdvd-conversion-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:04.753'}
    $result.commands+='subtitle/save';Entry-Key 'Ctrl+S';Recent-FinishSaveChooser $saved 'microdvd-save-cancel' -Cancel
    $kept=Recent-WaitAdopt 'microdvd-save-retained' $fixture.path $order;Recent-Preserve $kept $pending;Recent-Store $kept $order -Disk;Micro-Source $fixture
    if(Test-Path -LiteralPath $saved){throw 'Cancelled MicroDVD conversion created its destination.'}
    Entry-Key 'Ctrl+S';Recent-FinishSaveChooser $saved 'microdvd-save-accept';$order=@($saved,$fixture.path,$baseFixture.path)
    $converted=Recent-WaitAdopt 'microdvd-converted' $saved $order -Clean;$convertedEvents=@($fixture.pal);$convertedEvents[0]=Ttxt-Event '0:00:00.98' '0:00:04.75' 'Converted MicroDVD Ω😀'
    Micro-Content $converted $saved $convertedEvents;Ttxt-Disk $saved $convertedEvents 'microdvd-converted';Recent-Store $converted $order -Disk;Micro-Source $fixture
    Entry-Evidence 'EntryMicrodvdCancellableAssConversionPreservesSourcesAndFullDisk' $converted.tree -Image
    $configBefore=Visual-ConfigBytes;$null=Recent-Popup $order 1;$dialog=Micro-FpsDialog 'microdvd-recent-cancel';Entry-Click 'Cancel' 'FPS'
    $kept=Recent-WaitAdopt 'microdvd-recent-retained' $saved $order;Recent-Preserve $kept $converted;Recent-Store $kept $order -Disk
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled Recent FPS choice changed complete configuration.'}
    Entry-Evidence 'EntryMicrodvdActualRecentRepromptsAndCancelRetainsCompleteOwner' $kept.tree -Image
    $null=Recent-Popup $order 1;$dialog=Micro-FpsDialog 'microdvd-recent-accept';Micro-Choose $dialog 1
    $order=@($fixture.path,$saved,$baseFixture.path);$alternate=Recent-WaitAdopt 'microdvd-recent-ntsc' $fixture.path $order -Clean;Micro-Content $alternate $fixture.path $fixture.ntsc -Adopted
    $alternate=Micro-RawTimes $alternate $fixture.ntsc_raw 'microdvd-ntsc';Recent-Store $alternate $order -Disk
    if((Visual-ConfigBytes) -cne $configBefore){throw 'Recent FPS acceptance unexpectedly persisted a choice.'}
    Entry-Evidence 'EntryMicrodvdRecentAlternateFpsChangesEveryIndependentTimestamp' $alternate.tree -Image
    Entry-Picker $fixture.embedded;$order=@($fixture.embedded,$fixture.path,$saved,$baseFixture.path)
    $embedded=Recent-WaitAdopt 'microdvd-embedded' $fixture.embedded $order -Clean;Micro-Content $embedded $fixture.embedded $fixture.pal -Adopted
    $embedded=Micro-RawTimes $embedded $fixture.pal_raw 'microdvd-embedded';Recent-Store $embedded $order -Disk;Recent-NoPicker;Micro-Source $fixture
    if(@((Entry-Tree).SubWindows|Where-Object title -ceq 'FPS').Count){throw 'Embedded numeric FPS unexpectedly exposed a choice modal.'}
    Entry-Evidence 'EntryMicrodvdEmbeddedNumericFpsBypassesChoiceAndAdoptsFullSource' $embedded.tree -Image
    Entry-Stop;$script:gridIdentity=$null;$configBefore=Visual-ConfigBytes
    $dialog=Micro-Startup 'microdvd-startup-cancel' $fixture $order;Entry-Click 'Cancel' 'FPS';$empty=Recent-WaitAdopt 'microdvd-startup-cancelled' '' $order -Clean
    if($empty.state.ass.events.Count -or $empty.state.ass.row_ids.Count -or $empty.state.grid.total_source_rows){throw 'Cancelled startup FPS adopted a default-only or partial source.'}
    Recent-Store $empty $order -Disk;if((Visual-ConfigBytes) -cne $configBefore){throw 'Cancelled startup FPS changed complete configuration.'}
    $session.Resize(1920,1000);Entry-Picker $saved;$order=@($saved,$fixture.embedded,$fixture.path,$baseFixture.path)
    $recovered=Recent-WaitAdopt 'microdvd-startup-recovered' $saved $order -Clean;Micro-Content $recovered $saved $convertedEvents -Adopted;Recent-Store $recovered $order -Disk
    Entry-Evidence 'EntryMicrodvdStartupFpsCancelRetainsEmptyOwnerMruAndRecoversAss' $recovered.tree -Image
    Entry-Stop;$script:gridIdentity=$null;$dialog=Micro-Startup 'microdvd-startup-accept' $fixture $order;Micro-Choose $dialog 1
    $order=@($fixture.path,$saved,$fixture.embedded,$baseFixture.path);$startup=Recent-WaitAdopt 'microdvd-startup-adopted' $fixture.path $order -Clean;Micro-Content $startup $fixture.path $fixture.ntsc -Adopted
    $session.Resize(1920,1000);$null=Entry-Wait {param($tree) $b=$tree.MainWindow.bounds;($b.x2-$b.x1) -eq 1920 -and ($b.y2-$b.y1) -eq 1000}
    $startup=Grid-Wait 'microdvd-startup-resized';$b=$startup.tree.MainWindow.bounds
    if(($b.x2-$b.x1) -ne 1920 -or ($b.y2-$b.y1) -ne 1000){throw 'Startup MicroDVD evidence/input snapshot does not match its exact resized allocation.'}
    Micro-Content $startup $fixture.path $fixture.ntsc -Adopted;$startup=Micro-RawTimes $startup $fixture.ntsc_raw 'microdvd-startup';Recent-Store $startup $order -Disk
    Entry-Evidence 'EntryMicrodvdStartupAcceptedFpsAdoptsEveryExactTimestamp' $startup.tree -Image
    Entry-TypeTarget (Grid-Field $startup 'body') 'Startup MicroDVD saved Ω😀';$null=Grid-Wait 'microdvd-startup-edited' {param($s) $s.document.modified}
    Entry-Key 'Ctrl+S';Recent-FinishSaveChooser $startupSaved 'microdvd-startup-save';$order=@($startupSaved,$fixture.path,$saved,$fixture.embedded,$baseFixture.path)
    $final=Recent-WaitAdopt 'microdvd-startup-final' $startupSaved $order -Clean;$finalEvents=@($fixture.ntsc);$finalEvents[0]=Ttxt-Event '0:00:01.02' '0:00:02.07' 'Startup MicroDVD saved Ω😀'
    Micro-Content $final $startupSaved $finalEvents;Ttxt-Disk $startupSaved $finalEvents 'microdvd-startup-final';Recent-Store $final $order -Disk;Micro-Source $fixture
    Entry-Evidence 'EntryMicrodvdStartupEditAssSaveAndThreeNormalProcessesCompose' $final.tree -Image
    $result.uia_client=Stop-IsolatedDesktopUia
    if(!$result.uia_client.normal_exit -or $result.uia_client.aborted -or $result.uia_client.timed_out -or !$result.uia_client.output_drained -or $result.uia_client.exit_code -ne 0 -or $result.uia_client.requests -ne 2){throw 'MicroDVD requires one complete normal two-request native dirty-prompt client.'}
    Entry-Stop
}
