function TextCharset-Oracle([string[]]$Events,[string[]]$Bodies,$Times) {
    return [pscustomobject]@{events=$Events;editor_bodies=$Bodies;times=$Times;extradata=@();attachments=@();
        styles=@('Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1');
        info=@('Title: Default Aegisub file','ScriptType: v4.00+','WrapStyle: 0','ScaledBorderAndShadow: yes','PlayResX: 640','PlayResY: 480','LayoutResX: 640','LayoutResY: 480','YCbCr Matrix: None')}
}
function TextCharset-Fixtures {
    $copies=@{}
    foreach($pair in @(@('txt','legacy-windows1252.txt'),@('sub','legacy-windows1252-no-header.sub'),@('embedded','legacy-windows1252-embedded.sub'),@('ordinary_txt','utf8-bom.txt'),@('ordinary_sub','utf8-bom-no-header.sub'))) {
        $destination=Join-Path $outputPath $pair[1];Copy-Item -LiteralPath (Join-Path $repo ('tests/fixtures/charset-intake/'+$pair[1])) -Destination $destination
        $copies[$pair[0]]=[pscustomobject]@{path=$destination;bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($destination))}
    }
    $txtBodies=@('prologue café €  ','“été” français  ','continued español niño','review = literal Grüße','','','acción','café tail without actor')
    $txtEvents=@((Txt-Event '' 'prologue café €  '),(Txt-Event 'Narrateur' '“été” français  '),(Txt-Event 'Narrateur' 'continued español niño'),(Txt-Event '' 'review = literal Grüße' -Comment),
        (Txt-Event '' '' -Comment),(Txt-Event '' '' -Comment),(Txt-Event 'Second' 'acción'),(Txt-Event 'Second' 'café tail without actor'))
    $txtTimes=@(@('0:00:00.000','0:00:00.000'),@('0:00:00.000','0:00:00.000'),@('0:00:00.000','0:00:00.000'),@('0:00:00.000','0:00:00.000'),
        @('0:00:00.000','0:00:00.000'),@('0:00:00.000','0:00:00.000'),@('0:00:00.000','0:00:00.000'),@('0:00:00.000','0:00:00.000'))
    $subBodies=@('café €\Nfrançais “été”','{y:i}Español niño','Grüße, Straße','Last acción')
    $subEvents=@((Ttxt-Event '0:00:00.98' '0:00:01.98' 'café €\Nfrançais “été”'),(Ttxt-Event '0:00:01.98' '0:00:02.98' '{y:i}Español niño'),
        (Ttxt-Event '0:00:02.98' '0:00:03.98' 'Grüße, Straße'),(Ttxt-Event '0:00:03.98' '0:00:04.98' 'Last acción'))
    $subTimes=@(@('0:00:00.980','0:00:01.980'),@('0:00:01.980','0:00:02.980'),@('0:00:02.980','0:00:03.980'),@('0:00:03.980','0:00:04.980'))
    return [pscustomobject]@{sources=$copies;txt=(TextCharset-Oracle $txtEvents $txtBodies $txtTimes);sub=(TextCharset-Oracle $subEvents $subBodies $subTimes)}
}
function TextCharset-Sources($Fixture) {
    foreach($source in $Fixture.sources.Values) {
        if([Convert]::ToBase64String([IO.File]::ReadAllBytes($source.path)) -cne $source.bytes){throw 'Text charset intake/conversion changed complete original fixture bytes.'}
        if(Test-Path -LiteralPath (Char-BackupPath $source.path)){throw 'Conversion-only TXT/MicroDVD source unexpectedly acquired a writer backup.'}
    }
}
function TextCharset-Pending($Sample,$Before,[string[]]$Order,[bool]$Loading) {
    Folding-RequireField $Sample.state.document 'loading' ([bool])
    if($Sample.state.document.loading -ne $Loading){throw 'Text charset frontend/worker loading phase differs from its exact owner boundary.'}
    Folding-RequireField $Before.state.document 'loading' ([bool])
    $comparisonDocument=$Sample.state.document|ConvertTo-Json -Depth 8|ConvertFrom-Json
    $comparisonDocument.loading=$Before.state.document.loading
    $comparison=[pscustomobject]@{state=[pscustomobject]@{document=$comparisonDocument;ass=$Sample.state.ass;grid=$Sample.state.grid}}
    Recent-Preserve $comparison $Before
    TextCharset-PendingMru $Sample $Order
}
function TextCharset-PendingMru($Sample,[string[]]$Order) {
    Folding-RequireField $Sample.state.grid 'subtitle_recent' ([array])
    $entries=@($Sample.state.grid.subtitle_recent)
    if($entries.Count -ne $Order.Count -or ($entries.path -join "`n") -cne ($Order -join "`n")){throw 'Pending text charset request changed its complete MRU order.'}
    for($i=0;$i -lt $entries.Count;$i++) {
        foreach($field in 'exists','enabled'){Folding-RequireField $entries[$i] $field ([bool])}
        if(!$entries[$i].exists -or $entries[$i].enabled -or $entries[$i].command -cne ('recent/subtitle/'+$i)){throw 'Pending text charset request lost its exact disabled indexed MRU.'}
    }
    $disk=Get-Content (Join-Path $outputPath 'profile/user/mru.json') -Raw|ConvertFrom-Json
    Folding-RequireField $disk 'Subtitle' ([array])
    if(($disk.Subtitle -join "`n") -cne ($Order -join "`n")){throw 'Pending text charset request changed persisted MRU.'}
}
function TextCharset-NoOptions {
    Char-NoChoice;$tree=Entry-Tree
    if(@($tree.SubWindows|Where-Object {$_.title -cin @('Text import options','FPS')}).Count){throw 'Cancelled text route or completed import left a later options stage visible.'}
}
function TextCharset-CancelChoice($Dialog,[string]$Id) {
    $result.charset_choices+=@{id=$Id;process_id=$session.Process.Id;window_id=$Dialog.window.windowId;cancel=$true;label=$null;realized_target_verified=$true;pending_phase=$Dialog.pending_phase;pending_loading=$Dialog.pending.state.document.loading}
    Entry-Click 'Cancel' 'Choose character set'
}
function TextCharset-Options([string]$Id,$Before,[string[]]$Order) {
    $dialog=Txt-Dialog ':' '#' $Id
    $pending=Grid-Observe ($Id+'-frontend-pending');TextCharset-Pending $pending $Before $Order $false;Char-NoChoice
    $result.text_options+=@{id=$Id;process_id=$session.Process.Id;window_id=$dialog.window.windowId;loading=$false}
    return $dialog
}
function TextCharset-Resize([string]$Id,[string]$Path,[string[]]$Order,$Oracle) {
    $session.Resize(1920,1000)
    $null=Entry-Wait {param($tree) $b=$tree.MainWindow.bounds;($b.x2-$b.x1) -eq 1920 -and ($b.y2-$b.y1) -eq 1000}
    $sample=Char-WaitContent $Id $Path $Order $Oracle $Order
    $b=$sample.tree.MainWindow.bounds
    if(($b.x2-$b.x1) -ne 1920 -or ($b.y2-$b.y1) -ne 1000){throw 'Text charset resized content used a stale Controls allocation.'}
    return $sample
}
function TextCharset-Config {
    $config=Get-Content (Join-Path $repo 'src/libresrc/default_config.json') -Raw|ConvertFrom-Json -AsHashtable
    $config.App.Language='en_US';$config.App.'First Start'=$false;$config.App.Auto.Save=$false;$config.App.Auto.'Save on Every Change'=$false;$config.App.Auto.Backup=$true;$config.App.Auto.'Load Linked Files'=0
    $config.Discord.Enabled=$false;$config.Limits.MRU=10;$config.Audio.Auto.Commit=$false;$config.Subtitle.'Default Resolution'.Auto=$false;$config.Subtitle.'Default Resolution'.Width=640;$config.Subtitle.'Default Resolution'.Height=480
    $config.Subtitle.Grid.'Show Folding Column'=$true;$config.Subtitle.Grid.'Hide Overrides'=0;$config.Subtitle.Grid.'Focus Allow'=$true;$config.Subtitle.'Edit Box'.'Display Height'=180
    $config.'Subtitle Format'.MicroDVD=@{'Default Style Catalog'=''};$config.'Subtitle Format'.SRT=@{'Default Style Catalog'=''}
    $config.Tool.Import.Text.'Actor Separator'=':';$config.Tool.Import.Text.'Comment Starter'='#';$config.Tool.Import.Text.'Include Blank'=$false
    $config|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'subtitle/save/as'=@('Ctrl-Shift-S');'subtitle/open/charset'=@('Ctrl-Shift-O')}}|ConvertTo-Json -Depth 7|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@();$result.startup_inputs=@();$result.charset_pickers=@();$result.charset_choices=@();$result.backup_evidence=@();$result.text_options=@();$result.fps_choices=@()
    $script:entryCharsetPickerSequence=0;$script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    TextCharset-Config;$textFixture=TextCharset-Fixtures;$ownerFixture=Recent-Fixture (Join-Path $outputPath 'Text charset previous.ass') 'Text charset previous'
    $txtSaved=Join-Path $outputPath 'Text charset saved.ass';$subSaved=Join-Path $outputPath 'MicroDVD charset saved.ass';$finalSaved=Join-Path $outputPath 'Text charset restart saved.ass'
    [ordered]@{scenario_deadline_seconds=600;maximum_run_attempts=1;initial_task_attempt_budget=3;additional_authorized_attempts=0;task_attempt_budget=3;
        txt=$textFixture.txt;microdvd=$textFixture.sub;initial_settings=@{actor=':';comment='#';blank=$false};accepted_settings=@{actor='=';comment='!!';blank=$true};
        ordering='filename/dirty,frontend TXT charset,TXT options,owned settings,worker,adopt; SUB worker charset,format validation,FPS';component_only='strictASCII and accepted defaults retained on later decoding error'}|
        ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'text-charset-literal-oracle.json') -Encoding utf8NoBOM
    $encodingBefore=Char-EncodingConfiguration
    $null=Entry-Start 'text-charset-first';$session.Resize(1920,1000)
    $null=Entry-Wait {param($tree) $b=$tree.MainWindow.bounds;($b.x2-$b.x1) -eq 1920 -and ($b.y2-$b.y1) -eq 1000}
    $empty=Grid-Wait 'text-charset-empty';$script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    Entry-Picker $ownerFixture.path;$result.commands+='subtitle/open';$order=@($ownerFixture.path);$initial=Recent-WaitAdopt 'text-charset-owner' $ownerFixture.path $order -Clean;Recent-Content $initial $ownerFixture -Clean
    $null=Structural-Select $initial @(1,2);Selection-Menu 'grid/selection/anchor';$retainedBody='Text charset retained café Ω😀'
    Entry-TypeTarget (Grid-Field (Grid-Wait 'text-charset-pinned') 'body') $retainedBody;$dirty=Grid-Wait 'text-charset-dirty' {param($s) $s.document.modified}
    Entry-ClickTarget (Grid-Field $dirty 'body');Entry-Key 'Ctrl+Home';for($i=0;$i -lt 5;$i++){Entry-Key 'Shift+Right'}
    $dirty=Grid-Wait 'text-charset-caret' {param($s) $s.document.bookmark.selection_start -eq 0 -and $s.document.bookmark.selection_end -eq 5}
    Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.50';$pending=Grid-Wait 'text-charset-draft' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'}
    $configurationBefore=Visual-ConfigBytes;Entry-Picker $textFixture.sources.txt.path -Charset -CharsetMenu -Cancel;$result.commands+='subtitle/open/charset'
    $kept=Recent-WaitAdopt 'text-filename-cancel' $ownerFixture.path $order;Recent-Preserve $kept $pending;Visual-Bookmark $kept $retainedBody 0 5;Recent-Store $kept $order -Disk;TextCharset-NoOptions
    Entry-Picker $textFixture.sources.txt.path -Charset -CharsetMenu;Recent-Decision $kept 2 'text-dirty-cancel'
    $kept=Recent-WaitAdopt 'text-dirty-retained' $ownerFixture.path $order;Recent-Preserve $kept $pending;Visual-Bookmark $kept $retainedBody 0 5;TextCharset-NoOptions
    if((Visual-ConfigBytes) -cne $configurationBefore){throw 'Filename/dirty cancellation changed full configuration.'}
    Entry-Evidence 'EntryTextCharsetFilenameAndDirtyCancelPrecedeAnyCharsetOrTextOptions' $kept.tree -Image
    Entry-Picker $textFixture.sources.txt.path -Charset;Recent-Decision $kept 7 'text-charset-discard-cancel' -NextPrompt
    $dialog=Char-Dialog 'text-charset-cancel' -PendingPhase TextFrontend;TextCharset-Pending $dialog.pending $pending $order $false;TextCharset-CancelChoice $dialog 'text-charset-cancel'
    $kept=Recent-WaitAdopt 'text-charset-cancel-retained' $ownerFixture.path $order;Recent-Preserve $kept $pending;Visual-Bookmark $kept $retainedBody 0 5;Recent-Store $kept $order -Disk;TextCharset-NoOptions
    if((Visual-ConfigBytes) -cne $configurationBefore){throw 'TXT charset cancellation changed full configuration.'}
    Entry-Evidence 'EntryTextCharsetTxtCharsetCancelRetainsCompleteDirtyOwnerAndConfiguration' $kept.tree -Image
    Entry-Picker $textFixture.sources.txt.path -Charset;Recent-Decision $kept 7 'text-options-discard-cancel' -NextPrompt
    $dialog=Char-Dialog 'text-options-charset' -PendingPhase TextFrontend;Char-Choose $dialog 'Western (Windows-1252)' 'text-options-charset'
    $options=TextCharset-Options 'text-options-cancel' $pending $order;Txt-Settings $options '=' '!!' -ToggleBlank;Entry-Click 'Cancel' 'Text import options'
    $kept=Recent-WaitAdopt 'text-options-retained' $ownerFixture.path $order;Recent-Preserve $kept $pending;Visual-Bookmark $kept $retainedBody 0 5;Recent-Store $kept $order -Disk;TextCharset-NoOptions
    if((Visual-ConfigBytes) -cne $configurationBefore){throw 'TXT options cancellation committed unaccepted configuration.'}
    Txt-Config ':' '#' $false;TextCharset-Sources $textFixture
    Entry-Evidence 'EntryTextCharsetTxtOptionsCancelRetainsOwnerWithoutStartingWorker' $kept.tree -Image
    Entry-Picker $textFixture.sources.txt.path -Charset;Recent-Decision $kept 7 'text-accept-discard' -NextPrompt
    $dialog=Char-Dialog 'text-accept-charset' -PendingPhase TextFrontend;Char-Choose $dialog 'Western (Windows-1252)' 'text-accept-charset'
    $options=TextCharset-Options 'text-options-accept' $pending $order;Txt-Settings $options '=' '!!' -ToggleBlank;Entry-Click 'OK' 'Text import options'
    $prior=$order;$order=@($textFixture.sources.txt.path)+$order;$txt=Char-WaitContent 'text-cp1252-adopted' $textFixture.sources.txt.path $order $textFixture.txt $prior;Char-Content $txt $textFixture.sources.txt.path $textFixture.txt -Adopted
    $txt=Char-RawTimes $txt $textFixture.txt.times 'text-cp1252';TextCharset-NoOptions;TextCharset-Sources $textFixture
    Entry-Evidence 'EntryTextCharsetCp1252TxtAdoptsFullIndependentLiteralContent' $txt.tree -Image
    $configurationBefore=Visual-ConfigBytes
    Entry-TypeTarget (Grid-Field $txt 'body') 'Converted TXT café € Ω😀';$edited=Grid-Wait 'text-save-dirty' {param($s) $s.document.modified}
    $result.commands+='subtitle/save/as';Entry-Picker $txtSaved -SaveAs -Cancel;$kept=Recent-WaitAdopt 'text-save-cancel' $textFixture.sources.txt.path $order;Recent-Preserve $kept $edited
    if((Test-Path -LiteralPath $txtSaved) -or (Visual-ConfigBytes) -cne $configurationBefore){throw 'Cancelled TXT ASS SaveAs created output or changed complete configuration.'}
    Entry-Picker $txtSaved -SaveAs;$txtOracle=$textFixture.txt|ConvertTo-Json -Depth 12|ConvertFrom-Json;$txtOracle.events[0]=Txt-Event '' 'Converted TXT café € Ω😀';$txtOracle.editor_bodies[0]='Converted TXT café € Ω😀'
    $prior=$order;$order=@($txtSaved)+$order;$txtSavedSample=Char-WaitContent 'text-saved' $txtSaved $order $txtOracle $prior;Char-Content $txtSavedSample $txtSaved $txtOracle;Char-Disk $txtSaved $txtOracle 'text-saved';TextCharset-Sources $textFixture
    Entry-Evidence 'EntryTextCharsetTxtAssSaveCancelAndUtf8SavePreserveOriginalBytes' $txtSavedSample.tree -Image
    Entry-Picker $textFixture.sources.sub.path -Charset;$dialog=Char-Dialog 'sub-charset-cancel';TextCharset-Pending $dialog.pending $txtSavedSample $order $true;TextCharset-CancelChoice $dialog 'sub-charset-cancel'
    $kept=Recent-WaitAdopt 'sub-charset-retained' $txtSaved $order;Recent-Preserve $kept $txtSavedSample;TextCharset-NoOptions
    Entry-Picker $textFixture.sources.sub.path -Charset;$dialog=Char-Dialog 'sub-fps-charset';Char-Choose $dialog 'Western (Windows-1252)' 'sub-fps-charset'
    $fps=Micro-FpsDialog 'sub-fps-cancel';TextCharset-Pending $fps.pending $txtSavedSample $order $true;$result.fps_choices+=@{process_id=$session.Process.Id;window_id=$fps.window.windowId;id='sub-fps-cancel';cancel=$true;index=$null};Entry-Click 'Cancel' 'FPS'
    $kept=Recent-WaitAdopt 'sub-fps-retained' $txtSaved $order;Recent-Preserve $kept $txtSavedSample;Recent-Store $kept $order -Disk;TextCharset-NoOptions;TextCharset-Sources $textFixture
    if((Visual-ConfigBytes) -cne $configurationBefore){throw 'SUB charset/FPS cancellation changed full configuration .'}
    Entry-Evidence 'EntryTextCharsetMicrodvdCharsetAndFpsCancelRetainOwnerAndSnapshots' $kept.tree -Image
    Entry-Picker $textFixture.sources.sub.path -Charset;$dialog=Char-Dialog 'sub-accept-charset';Char-Choose $dialog 'Western (Windows-1252)' 'sub-accept-charset'
    $fps=Micro-FpsDialog 'sub-fps-accept';$result.fps_choices+=@{process_id=$session.Process.Id;window_id=$fps.window.windowId;id='sub-fps-accept';cancel=$false;index=[long]3};Micro-Choose $fps 3
    $prior=$order;$order=@($textFixture.sources.sub.path)+$order;$sub=Char-WaitContent 'sub-cp1252' $textFixture.sources.sub.path $order $textFixture.sub $prior;Char-Content $sub $textFixture.sources.sub.path $textFixture.sub -Adopted;$sub=Char-RawTimes $sub $textFixture.sub.times 'sub-cp1252'
    Entry-TypeTarget (Grid-Field $sub 'body') 'Converted SUB café € Ω😀';$subDirty=Grid-Wait 'sub-save-dirty' {param($s) $s.document.modified}
    Entry-Picker $subSaved -SaveAs -Cancel;$kept=Recent-WaitAdopt 'sub-save-cancel' $textFixture.sources.sub.path $order;Recent-Preserve $kept $subDirty
    if(Test-Path -LiteralPath $subSaved){throw 'Cancelled SUB ASS SaveAs created output.'}
    Entry-Picker $subSaved -SaveAs;$subOracle=$textFixture.sub|ConvertTo-Json -Depth 12|ConvertFrom-Json;$subOracle.events[0]=Ttxt-Event '0:00:00.98' '0:00:01.98' 'Converted SUB café € Ω😀';$subOracle.editor_bodies[0]='Converted SUB café € Ω😀'
    $prior=$order;$order=@($subSaved)+$order;$subSavedSample=Char-WaitContent 'sub-saved' $subSaved $order $subOracle $prior;Char-Disk $subSaved $subOracle 'sub-saved'
    Entry-Picker $textFixture.sources.embedded.path -Charset;$dialog=Char-Dialog 'sub-embedded-charset';Char-Choose $dialog 'Western (Windows-1252)' 'sub-embedded-charset'
    $prior=$order;$order=@($textFixture.sources.embedded.path)+$order;$embedded=Char-WaitContent 'sub-embedded' $textFixture.sources.embedded.path $order $textFixture.sub $prior;Char-Content $embedded $textFixture.sources.embedded.path $textFixture.sub -Adopted;$embedded=Char-RawTimes $embedded $textFixture.sub.times 'sub-embedded';TextCharset-NoOptions;TextCharset-Sources $textFixture
    Entry-Evidence 'EntryTextCharsetCp1252MicrodvdAndEmbeddedFpsUseExactIndependentRawTimes' $embedded.tree -Image
    Entry-Stop;$script:gridIdentity=$null;Txt-Config '=' '!!' $true
    if((Char-EncodingConfiguration) -cne $encodingBefore){throw 'Normal exit persisted an explicit charset override.'}
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$textFixture.sources.ordinary_txt.path)
    $result.startup_inputs+=@{phase='text-charset-restart';arguments=$arguments;operand=$textFixture.sources.ordinary_txt.path;expected_modals=2}
    $native=Entry-Start 'text-charset-restart' -Arguments $arguments -ExpectTextImport
    $firstTree=Entry-Tree;$null=$session.ValidateEntryWindow($firstTree.MainWindow.windowId);$options=Txt-Dialog '=' '!!' 'text-startup-options';Char-NoChoice
    $empty=Grid-Observe 'text-startup-empty';$script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    if($empty.state.hwnd -ne $native.owner.Handle -or $empty.state.document.path -cne '' -or $empty.state.document.loading -or $empty.state.ass.events.Count -or $empty.state.ass.row_ids.Count -or $empty.state.document.modified -or $empty.state.document.draft -or $empty.state.document.can_undo -or $empty.state.document.can_redo){throw 'Ordinary TXT startup crossed frontend options before worker/adoption.'}
    TextCharset-PendingMru $empty $order;Txt-Config '=' '!!' $true
    $result.text_options+=@{id='text-startup-options';process_id=$session.Process.Id;window_id=$options.window.windowId;loading=$false};Entry-Click 'OK' 'Text import options'
    $prior=$order;$order=@($textFixture.sources.ordinary_txt.path)+$order;$restarted=Char-WaitContent 'text-startup-adopted' $textFixture.sources.ordinary_txt.path $order $textFixture.txt $prior;Char-Content $restarted $textFixture.sources.ordinary_txt.path $textFixture.txt -Adopted
    $restarted=TextCharset-Resize 'text-startup-resized' $textFixture.sources.ordinary_txt.path $order $textFixture.txt
    Entry-Picker $textFixture.sources.ordinary_sub.path;$fps=Micro-FpsDialog 'sub-ordinary-fps';$result.fps_choices+=@{process_id=$session.Process.Id;window_id=$fps.window.windowId;id='sub-ordinary-fps';cancel=$false;index=[long]3};Micro-Choose $fps 3
    $prior=$order;$order=@($textFixture.sources.ordinary_sub.path)+$order;$ordinary=Char-WaitContent 'sub-ordinary' $textFixture.sources.ordinary_sub.path $order $textFixture.sub $prior;Char-Content $ordinary $textFixture.sources.ordinary_sub.path $textFixture.sub -Adopted;TextCharset-NoOptions
    $savedBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($txtSaved));Entry-Picker $txtSaved;$prior=$order;$order=@($txtSaved)+@($order|Where-Object {$_ -cne $txtSaved})
    $txtReloadOracle=$txtOracle|ConvertTo-Json -Depth 12|ConvertFrom-Json
    $txtReloadOracle.events[1]='Dialogue: 0,0:00:00.00,0:00:00.00,Default,Narrateur,0,0,0,,“été” français';$txtReloadOracle.editor_bodies[1]='“été” français'
    $recovered=Char-WaitContent 'text-ass-recovered' $txtSaved $order $txtReloadOracle $prior;Char-Backup 'text-ass-recovery' $txtSaved $savedBytes
    $prior=$order;$null=Recent-Popup $order 1;$fps=Micro-FpsDialog 'sub-recent-fps';$result.fps_choices+=@{process_id=$session.Process.Id;window_id=$fps.window.windowId;id='sub-recent-fps';cancel=$false;index=[long]3};Micro-Choose $fps 3
    $order=@($textFixture.sources.ordinary_sub.path)+@($order|Where-Object {$_ -cne $textFixture.sources.ordinary_sub.path});$ordinary=Char-WaitContent 'sub-recent-adopted' $textFixture.sources.ordinary_sub.path $order $textFixture.sub $prior;Char-Content $ordinary $textFixture.sources.ordinary_sub.path $textFixture.sub -Adopted;$ordinary=Char-RawTimes $ordinary $textFixture.sub.times 'sub-recent';TextCharset-NoOptions
    Entry-TypeTarget (Grid-Field $ordinary 'body') 'Restart shared text composition Ω😀';$null=Grid-Wait 'text-final-edited' {param($s) $s.document.modified}
    Entry-Picker $finalSaved -SaveAs;$finalOracle=$textFixture.sub|ConvertTo-Json -Depth 12|ConvertFrom-Json;$finalOracle.events[0]=Ttxt-Event '0:00:00.98' '0:00:01.98' 'Restart shared text composition Ω😀';$finalOracle.editor_bodies[0]='Restart shared text composition Ω😀'
    $prior=$order;$order=@($finalSaved)+$order;$final=Char-WaitContent 'text-final-saved' $finalSaved $order $finalOracle $prior;Char-Content $final $finalSaved $finalOracle;Char-Disk $finalSaved $finalOracle 'text-final';TextCharset-Sources $textFixture;Txt-Config '=' '!!' $true
    $result.encoding_configuration_unchanged=(Char-EncodingConfiguration) -ceq $encodingBefore
    if(!$result.encoding_configuration_unchanged){throw 'Ordinary Open/Recent/startup inherited explicit charset configuration.'}
    Entry-Evidence 'EntryTextCharsetOrdinaryRecentAndStartupDoNotReuseExplicitEncodingAndDefaultsPersist' $final.tree -Image
    $result.uia_client=Stop-IsolatedDesktopUia
    if(!$result.uia_client.normal_exit -or $result.uia_client.aborted -or $result.uia_client.timed_out -or !$result.uia_client.output_drained -or $result.uia_client.exit_code -ne 0 -or $result.uia_client.requests -ne 4){throw 'Text charset requires one exact four-request normal dirty-prompt UIA client.'}
    Entry-Stop;Txt-Config '=' '!!' $true;$result.text_settings_persisted=$true
}
