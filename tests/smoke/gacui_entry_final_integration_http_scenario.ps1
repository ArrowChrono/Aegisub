$script:integratedCases=@(
    'EntryIntegratedNoMediaToolbarShortcutRestoresOwnerAndMenu',
    'EntryIntegratedPendingTimingAspectAliasesRestoreOwnerAndDrawnFrame',
    'EntryIntegratedPendingTimingDragClipAndNonePreserveEditor',
    'EntryIntegratedLanguageCancelPreservesDraftConfigAndRuntimeLocale')
$script:integratedOrderedCases=@($integratedCases[0])+@($dailyCases[0..3])+@($integratedCases[1..3])+@($mergedDailyCases[4..8])
function Integrated-Hotkeys($Hotkeys) {
    foreach($binding in @(@('app/toggle/toolbar','Ctrl-F1'),@('video/aspect/full','Ctrl-F2'),@('video/aspect/wide','Ctrl-F3'),
        @('video/aspect/cinematic','Ctrl-F5'),@('video/aspect/default','Ctrl-F6'),@('video/tool/drag','Ctrl-F7'),@('video/tool/clip','Ctrl-F8'))) {
        $Hotkeys.Default[$binding[0]]=@($binding[1])
    }
    Language-InitializeCatalogs
}
function Integrated-Command($Sample,[string]$Name,[bool]$Enabled,[bool]$Checked=$false) {
    $state=$Sample.state.grid.integrated.commands.$Name
    if($state.exists -isnot [bool] -or !$state.exists -or $state.enabled -isnot [bool] -or $state.enabled -ne $Enabled -or
       $state.checked -isnot [bool] -or $state.checked -ne $Checked){throw ('Integrated command state differs from its actual owner: '+$Name)}
}
function Integrated-Record([string]$Command,[long]$InputSequence,$Sample) {
    $script:integratedActions.Add([ordered]@{command=$Command;input_sequence=$InputSequence;observation_sequence=$Sample.state.sequence;process_id=$Sample.state.process_id;window_id=$Sample.state.window_id;committed_revision=$Sample.state.document.committed_revision;draft=$Sample.state.document.draft})
}
function Integrated-ToolbarMenu($Sample,[bool]$Visible) {
    Integrated-Command $Sample 'app/toggle/toolbar' $true
    $state=$Sample.state.grid.integrated;$caption=if($Visible){'Hide Toolbar'}else{'Show Toolbar'}
    if($state.toolbar_visible -isnot [bool] -or $state.toolbar_visible -ne $Visible -or $state.toolbar_option -isnot [bool] -or $state.toolbar_option -ne $Visible -or
       $state.commands.'app/toggle/toolbar'.label -cne $caption){throw 'Toolbar option, actual visibility and dynamic menu caption disagree.'}
    $view=Grid-Observe 'integrated-view-menu'
    Entry-ClickTarget (Language-Target $view '' 'View' -Action)
    $identity=@{owner=$view.state.window_id;window=$null;hwnd=$null;native=$null};$deadline=[Diagnostics.Stopwatch]::StartNew();$target=$null
    do {
        Check-Process
        if($deadline.ElapsedMilliseconds -ge 5000){break}
        $opened=Grid-Observe ('integrated-toolbar-menu-'+$Visible)
        if($deadline.ElapsedMilliseconds -ge 5000){break}
        $hit=Daily-Candidate $opened $caption $identity
        if($hit){$target=Language-Target $opened '' $caption $hit.window -Action -Pending -Native $identity.native}
        if($target){break}
        Start-Sleep -Milliseconds 40
    } while($deadline.ElapsedMilliseconds -lt 5000)
    if(!$target -or $deadline.ElapsedMilliseconds -ge 5000){throw [TimeoutException]::new('Toolbar menu did not complete its original five-second native layout deadline.')}
    if($opened.state.grid.integrated.commands.'app/toggle/toolbar'.native_enabled -isnot [bool] -or !$opened.state.grid.integrated.commands.'app/toggle/toolbar'.native_enabled){throw 'Actual rendered toolbar command is disabled without media.'}
    Check-Process
    if($deadline.ElapsedMilliseconds -ge 5000){throw [TimeoutException]::new('Toolbar menu target exceeded its original input deadline.')}
    $null=Entry-Request 'IO' $opened.state.window_id '!KeyPress:Esc'
    $null=Entry-Wait {param($t) $t.Popups.Count -eq 0}
}
function Integrated-NoMedia($Before) {
    $script:integratedActions=[Collections.Generic.List[object]]::new()
    if($Before.state.video.loaded -or $Before.state.audio.loaded){throw 'Initial toolbar shortcut must execute without loaded media.'}
    Language-Locale $Before 'en_US' 'en_US'
    Integrated-ToolbarMenu $Before $true
    foreach($visible in $false,$true) {
        Entry-Key 'Ctrl+F1';$inputSequence=$sequence
        $after=Grid-Wait ('integrated-toolbar-'+$visible) {param($s) $s.grid.integrated.toolbar_visible -eq $visible -and $s.grid.integrated.toolbar_option -eq $visible}
        Language-Preserve $after $Before;Integrated-ToolbarMenu $after $visible
        if($after.state.grid.integrated.toolbar_id -ne $Before.state.grid.integrated.toolbar_id -or $after.state.video.loaded -or $after.state.audio.loaded){throw 'Toolbar shortcut replaced its actual owner or opened media.'}
        Integrated-Record 'app/toggle/toolbar' $inputSequence $after
    }
    $restored=Grid-Observe 'integrated-toolbar-restored';Language-Preserve $restored $Before
    Entry-Evidence $integratedCases[0] $restored.tree -Image
    return $restored
}
function Integrated-Aspect($Sample,[int]$Mode,[double]$Ratio) {
    if($Sample.state.video.aspect_mode -ne $Mode -or $Sample.state.video.aspect_ratio -ne $Ratio){throw 'Aspect alias did not update the existing video aspect owner exactly.'}
    $names=@('default','full','wide','cinematic','custom')
    for($i=0;$i -lt $names.Count;$i++) {
        $alias='video/aspect/'+$names[$i];$canonical='video/ar/'+$names[$i]
        Integrated-Command $Sample $alias $true ($i -eq $Mode)
        Integrated-Command $Sample $canonical $true ($i -eq $Mode)
        $a=$Sample.state.grid.integrated.commands.$alias;$c=$Sample.state.grid.integrated.commands.$canonical
        if($a.item_id -le 0 -or $a.item_id -ne $c.item_id -or $a.native_selected -isnot [bool] -or $a.native_selected -ne ($i -eq $Mode)){throw 'Aspect alias does not share its canonical actual radio menu item.'}
    }
}
function Integrated-Tools($Sample,[int]$Mode) {
    if($Sample.state.video.visual_mode -ne $Mode -or $Sample.state.video.visual_pending -isnot [bool] -or $Sample.state.video.visual_pending){throw 'Pure visual-tool selection created a preview or failed to update its existing owner.'}
    $buttons=@($Sample.state.grid.integrated.visual_tools)
    if($buttons.Count -ne 3){throw 'Integrated visual tool rail is incomplete.'}
    for($i=0;$i -lt 3;$i++){if($buttons[$i].selected -isnot [bool] -or $buttons[$i].selected -ne ($i -eq $Mode)){throw 'Existing visual-tool rail radio state differs from its owner.'}}
    Integrated-Command $Sample 'video/tool/drag' $true ($Mode -eq 1)
    Integrated-Command $Sample 'video/tool/clip' $true ($Mode -eq 2)
    if($Sample.state.grid.integrated.commands.'video/tool/cross'.exists -isnot [bool] -or $Sample.state.grid.integrated.commands.'video/tool/cross'.exists){throw 'Final integration unexpectedly introduced an unproven Cross mapping.'}
}
function Integrated-NoneReady($State) {
    $tool=$State.grid.integrated.visual_tools[0];$b=$tool.bounds
    if(!$tool.enabled -or !$tool.visible -or $b.x1 -ge $b.x2 -or $b.y1 -ge $b.y2){return $false}
    foreach($ancestor in $tool.ancestors){if(!(Entry-Visible ([pscustomobject]@{bounds=$b}) ([pscustomobject]@{bounds=$ancestor}))){return $false}}
    if($tool.window_id -cne $State.window_id -or $tool.window_id -cne $State.video.host.window_id){throw 'None tool is not hosted by the current actual video/main window.'}
    $handle=$session.ValidateEntryWindow($tool.window_id);$client=$session.OwnedClientBounds($handle);$dpi=$session.OwnedWindowDpi($handle)
    if($handle -ne $State.hwnd -or $dpi -le 0){throw 'None tool lost its actual native owner or DPI.'}
    return [long]$b.x1*$dpi -ge [long]$client.Left*96 -and [long]$b.y1*$dpi -ge [long]$client.Top*96 -and
        [long]$b.x2*$dpi -le [long]$client.Right*96 -and [long]$b.y2*$dpi -le [long]$client.Bottom*96
}
function Integrated-Pending($Before) {
    if(!$Before.state.document.draft -or $Before.state.grid.fields.end.text -cne '0:00:01.77'){throw 'Final command composition requires the original applied-selection export timing draft.'}
    Integrated-Aspect $Before 0 (640.0/480.0);Integrated-Tools $Before 0
    foreach($preset in @(@(1,'Ctrl+F2',(4.0/3.0)),@(2,'Ctrl+F3',(16.0/9.0)),@(3,'Ctrl+F5',2.35),@(0,'Ctrl+F6',(640.0/480.0)))) {
        Entry-Key $preset[1];$inputSequence=$sequence
        $mode=[int]$preset[0];$null=Grid-Wait ('integrated-aspect-'+$mode) {param($s) $s.video.aspect_mode -eq $mode}
        $after=Daily-Drawn ('integrated-aspect-drawn-'+$mode) 26
        Integrated-Aspect $after $mode ([double]$preset[2]);Language-Preserve $after $Before
        if($after.state.video.source_generation -ne $Before.state.video.source_generation -or $after.state.audio.source_generation -ne $Before.state.audio.source_generation){throw 'Aspect preset replaced accepted media.'}
        Integrated-Record ('video/aspect/'+@('default','full','wide','cinematic')[$mode]) $inputSequence $after
    }
    Entry-Evidence $integratedCases[1] $after.tree
    foreach($tool in @(@(1,'Ctrl+F7','video/tool/drag'),@(2,'Ctrl+F8','video/tool/clip'))) {
        Entry-Key $tool[1];$inputSequence=$sequence;$mode=[int]$tool[0]
        $after=Grid-Wait ('integrated-tool-'+$mode) {param($s) $s.video.visual_mode -eq $mode}
        Integrated-Tools $after $mode;Language-Preserve $after $Before
        Integrated-Record $tool[2] $inputSequence $after
    }
    $target=Grid-Wait 'integrated-none-ready' {param($s) Integrated-NoneReady $s}
    Entry-ClickTarget (Grid-Target $target $target.state.grid.integrated.visual_tools[0].bounds);$inputSequence=$sequence
    $after=Grid-Wait 'integrated-none-restored' {param($s) $s.video.visual_mode -eq 0}
    Integrated-Tools $after 0;Language-Preserve $after $Before
    Integrated-Record 'existing-visual-none-button' $inputSequence $after
    Entry-Evidence $integratedCases[2] $after.tree
    Language-Locale $after 'en_US' 'en_US';$bytes=Language-ConfigBytes
    $dialog=Language-Open 'en_US' -Menu;Language-Preserve $dialog $Before
    $selected=Language-Select $dialog 'zh_CN';Language-Preserve $selected $Before;Language-Locale $selected 'en_US' 'en_US'
    Entry-CaptureImage 'integrated-language-pending-cancel' (Entry-Tree) $script:languageTitle
    $cancelled=Language-Answer 'en_US' $false;Language-Preserve $cancelled $Before;Language-Locale $cancelled 'en_US' 'en_US'
    if((Language-ConfigBytes) -cne $bytes){throw 'Final Language Cancel changed persisted configuration bytes.'}
    Integrated-Aspect $cancelled 0 (640.0/480.0);Integrated-Tools $cancelled 0
    Entry-Evidence $integratedCases[3] $cancelled.tree
    return $cancelled
}
function Integrated-Restart($Sample) {
    Language-Locale $Sample 'en_US' 'en_US';Integrated-Aspect $Sample 0 (640.0/480.0);Integrated-Tools $Sample 0
    if($Sample.state.grid.integrated.toolbar_visible -isnot [bool] -or !$Sample.state.grid.integrated.toolbar_visible -or
       $Sample.state.grid.integrated.toolbar_option -isnot [bool] -or !$Sample.state.grid.integrated.toolbar_option){throw 'Same-profile final restart did not retain the restored toolbar option and actual owner.'}
    $script:integratedRestart=[ordered]@{process_id=$Sample.state.process_id;language=$Sample.state.language;aspect_mode=$Sample.state.video.aspect_mode;aspect_ratio=$Sample.state.video.aspect_ratio;visual_mode=$Sample.state.video.visual_mode;toolbar_visible=$Sample.state.grid.integrated.toolbar_visible}
}
function Integrated-Finish {
    [ordered]@{actions=@($script:integratedActions);restart=$script:integratedRestart;language_cancel_only=$true;reseeded=$false}|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'integrated-proof.json') -Encoding utf8NoBOM
    Check-Process
}
function Assert-IntegratedReport($Report,[string]$Directory) {
    Assert-MergedDailyReport $Report $Directory 'real-entry-final-integration' $script:integratedOrderedCases
    if($Report.elapsed_ms -isnot [long] -or $Report.elapsed_ms -lt 0 -or $Report.elapsed_ms -ge 300000){throw 'Final integrated report exceeded its original 300-second whole-run deadline.'}
    $proof=Get-Content -LiteralPath (Join-Path $Directory 'integrated-proof.json') -Raw|ConvertFrom-Json
    $commands=@('app/toggle/toolbar','app/toggle/toolbar','video/aspect/full','video/aspect/wide','video/aspect/cinematic','video/aspect/default','video/tool/drag','video/tool/clip','existing-visual-none-button')
    if($proof.actions -isnot [array] -or ($proof.actions.command -join ',') -cne ($commands -join ',') -or $proof.restart.process_id -ne $Report.launches[1].process_id -or
       $proof.restart.language.configured -cne 'en_US' -or $proof.restart.language.sdk_locale -cne 'en-US' -or $proof.restart.language.gettext_cancel -cne 'Cancel' -or $proof.restart.language.numeric_locale -cne 'C' -or
       $proof.restart.visual_mode -ne 0 -or $proof.restart.aspect_mode -ne 0 -or $proof.restart.aspect_ratio -ne (640.0/480.0) -or
       $proof.restart.toolbar_visible -isnot [bool] -or !$proof.restart.toolbar_visible -or $proof.language_cancel_only -isnot [bool] -or !$proof.language_cancel_only -or $proof.reseeded -isnot [bool] -or $proof.reseeded){throw 'Final proof lacks exact command order and independent same-profile runtime state.'}
    $previous=0
    foreach($action in $proof.actions) {
        if($action.input_sequence -isnot [long] -or $action.input_sequence -le $previous -or $action.process_id -ne $Report.launches[0].process_id){throw 'Final command receipt lacks ordered actual input identity.'}
        $previous=$action.input_sequence
    }
}
