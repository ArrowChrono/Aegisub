$script:endpointBatchCases=@{
    settings=@('EntryAssSettingsRealExportTypedAcceptanceAndRejectionBoundaries','EntryAssSettingsProjectSavePristineRebindAndNormalClose','EntryAssSettingsSameProfileRestartRealFormExportAndContinuedEdit')
    underline=@('EntryEndpointPreferencesLiteralStyleDraftAndSpellingMatrix','EntryEndpointRowRebindAndExactGlobalMetadataHistory','EntryEndpointSaveRestartSyntaxOffAndNormalClose')
    composition=@('EntryEndpointCompositionNumericMouseKeyAndStepPreferences','EntryEndpointCompositionBodyBlockCalltipWordMenusAndMetadataHistory','EntryEndpointCompositionStylePreferencesDraftsAndRebind','EntryEndpointCompositionRealAssSettingsProjectSaveAndPristineRebind','EntryEndpointCompositionSameProfileRestartExportAndContinuedEditing')
}
function Assert-EndpointBatchReport($Report,[string]$Directory,[string]$Mode) {
    $expected=@($endpointBatchCases[$Mode])
    if(!$expected.Count -or $Report.status -cne 'passed' -or $Report.scenario -cne ('real-entry-endpoint-'+$Mode) -or $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or
       $Report.assertions -isnot [array] -or ($Report.assertions -join ',') -cne ($expected -join ',') -or $Report.failures -isnot [array] -or $Report.failures.Count -or
       $Report.launches.Count -ne 2 -or ($Report.launches.phase -join ',') -cne ('endpoint-'+$Mode+',endpoint-'+$Mode+'-restart') -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 2 -or
       $Report.business_elapsed_ms -isnot [long] -or $Report.business_elapsed_ms -lt 0 -or $Report.business_elapsed_ms -ge 300000 -or
       $Report.cleanup_elapsed_ms -isnot [long] -or $Report.cleanup_elapsed_ms -lt 0 -or $Report.cleanup_elapsed_ms -ge 20000){throw 'Endpoint batch report lacks exact cases, two normal lifetimes or its separate fixed deadlines.'}
    $closes=@(Get-Content (Join-Path $Directory 'block-move-owned-close.jsonl')|ForEach-Object {ConvertFrom-Json $_})
    if($closes.Count -ne 2){throw 'Endpoint batch lacks two mapped normal-close receipts.'}
    for($index=0;$index -lt 2;$index++) {
        $close=$closes[$index];$launch=$Report.launches[$index]
        if($close.phase -cne $launch.phase -or $close.process_id -ne $launch.process_id -or $close.hwnd -isnot [long] -or $close.hwnd -le 0 -or !$close.window_id -or
           $close.normal_exit -isnot [bool] -or !$close.normal_exit -or $close.disposed -isnot [bool] -or !$close.disposed -or $close.exit_code -ne 0 -or $launch.exit_code -ne 0 -or
           $close.completed_elapsed_ms -ge 300000 -or $close.timeout_ms -le 0 -or $close.timeout_ms -gt 5000){throw 'Endpoint close did not bind actual window/process identity and normal exit.'}
    }
    $proof=Get-Content (Join-Path $Directory 'endpoint-batch-lifetimes.json') -Raw|ConvertFrom-Json
    foreach($key in 'source_unchanged','full_saved_bytes_verified','full_config_verified','full_hotkeys_verified') {if($proof.$key -isnot [bool] -or !$proof.$key){throw ('Endpoint batch lacks '+$key)}}
    if($proof.reseeded -isnot [bool] -or $proof.reseeded -or $proof.mode -cne $Mode -or $proof.extra_native_input -ne 0 -or $proof.native_diagnostics -ne 0 -or $proof.cdb -ne 0){throw 'Endpoint batch exceeded its fixed scope or no-reseed contract.'}
    if($proof.stopped_syntax_delta -isnot [bool] -or $proof.stopped_syntax_delta -ne ($Mode -ceq 'underline')){throw 'Endpoint batch stopped-profile matrix differs from its declared mode.'}
    if($Mode -cin @('settings','composition')) {
        $jobIndex=0
        foreach($id in @(('endpoint-'+$Mode+'-a-accepted'),('endpoint-'+$Mode+'-a-failed'),('endpoint-'+$Mode+'-a-cancelled'),('endpoint-'+$Mode+'-restart-a-execute'))) {
            $job=Get-Content (Join-Path $Directory ($id+'-job.json')) -Raw|ConvertFrom-Json
            $gate=Get-Content (Join-Path $Directory ($id+'-gate.json')) -Raw|ConvertFrom-Json
            $launch=$Report.launches[$(if($jobIndex -lt 3){0}else{1})]
            $outcome=if($jobIndex -in @(0,3)){'exported'}else{'cancelled'}
            if($job.id -cne $id -or $job.process_id -ne $launch.process_id -or !$job.dialog_id -or $job.actual_dialog_id -cne $job.dialog_id -or !$job.owner_window_id -or $job.owner_hwnd -le 0 -or
               $job.actual_outcome -cne $outcome -or $job.busy_observed -isnot [bool] -or !$job.busy_observed -or $job.busy_true_observed -isnot [bool] -or !$job.busy_true_observed -or
               $job.busy_at_completion -isnot [bool] -or $job.busy_at_completion -or $job.owner_matches -isnot [bool] -or !$job.owner_matches){throw 'Endpoint A job lacks observed busy/idle and exact job/process/owner association.'}
            if($gate.id -cne $id -or $gate.gate_seconds -ne 15 -or $gate.busy_true_observed -isnot [bool] -or !$gate.busy_true_observed -or $gate.released -isnot [bool] -or !$gate.released -or
               $gate.wait_started_elapsed_ms -isnot [long] -or $gate.released_elapsed_ms -isnot [long] -or $gate.wait_started_elapsed_ms -lt $job.started_elapsed_ms -or
               $gate.released_elapsed_ms -lt $gate.wait_started_elapsed_ms -or $gate.released_elapsed_ms-$gate.wait_started_elapsed_ms -ge 15000 -or $gate.released_elapsed_ms -gt $job.completed_elapsed_ms -or
               $gate.busy_snapshot_sequence -isnot [long] -or $gate.busy_snapshot_sequence -le 0 -or $gate.busy_snapshot_sequence -ne $job.busy_snapshot_sequence -or
               $gate.owner.Handle -ne $job.owner_hwnd -or $gate.owner.ProcessId -ne $launch.process_id -or $gate.progress.ProcessId -ne $launch.process_id -or $gate.progress.Handle -le 0 -or $gate.progress.Handle -eq $gate.owner.Handle -or
               $gate.progress.Owner -ne $gate.owner.Handle -or $gate.owner.Enabled -isnot [bool] -or $gate.owner.Enabled -or $gate.owner.Visible -isnot [bool] -or !$gate.owner.Visible -or
               $gate.progress.Enabled -isnot [bool] -or !$gate.progress.Enabled -or $gate.progress.Visible -isnot [bool] -or !$gate.progress.Visible){throw 'Endpoint A gate lacks exact busy release, fifteen-second bound or current-process owned modal identity.'}
            $literal=[Convert]::ToBase64String([Text.UTF8Encoding]::new($false,$true).GetBytes($id))
            if($gate.request_base64 -cne $literal -or $gate.started_base64 -cne $literal -or $gate.release_base64 -cne $literal){throw 'Endpoint A gate request/start/release do not all bind the exact job literal.'}
            $jobIndex++
        }
    }
}
function EndpointBatch-SavedFile([string]$Path,$Events,[string]$Id,[bool]$Settings) {
    $project=@()
    if($Settings){$project=@('Export Filters: ASS settings Ω','Export Encoding: Unicode (UTF-8)','Automation Settings ASS settings #CE#A9: assText:#E5#80#BC#CE#A9#F0#9F#98#80#3A#7C#23#2Ctail#20#20|assInteger:42|assDecimal:0.3|assEnabled:1|assFail:0|assCancel:0')}
    $lines=@('[Script Info]')+@($script:blockInfo)+@('','[Aegisub Project Garbage]')+$project+@('','[V4+ Styles]',$script:blockStyleFormat)+@($script:gridStyles)+@('','[Graphics]','filename: block-move-payload.bin','!!!!','','','[Events]',$script:blockEventFormat)+@($Events)+@('','[Aegisub Extradata]','Data: 0,block-move/unrelated,eretained payload','Data: 1,_aegi_folddata,e0;1;101','Data: 2,_aegi_folddata,e1;1;101')
    $expected=[Text.UTF8Encoding]::new($false).GetBytes(([string][char]0xfeff)+($lines -join "`r`n")+"`r`n")
    $actual=[IO.File]::ReadAllBytes($Path)
    [IO.File]::WriteAllBytes((Join-Path $outputPath ($Id+'-expected.ass')),$expected)
    [IO.File]::WriteAllBytes((Join-Path $outputPath ($Id+'-actual.ass')),$actual)
    if([Convert]::ToBase64String($expected) -cne [Convert]::ToBase64String($actual)){throw 'Endpoint project ASS differs from the independent full-byte header/project/style/event/attachment/extradata oracle.'}
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput)) -cne $script:gridInputBytes){throw 'Endpoint batch changed its original input fixture.'}
    if($Settings){AssSettings-ProjectFile $Path $Id}
    return [Convert]::ToBase64String($actual)
}
function EndpointBatch-BodyTools($Before,$Events) {
    $at=Block-Caret $Before 7;$changed=@($Events);Block-SetBody $changed 0 $blockOracle.composition.menu
    $at=Block-Move $at 'Left' $blockOracle.composition.menu 6 6 $changed;$Events=@($changed)
    $at=Block-Caret $at 6;$changed=@($Events);Block-SetBody $changed 0 $blockOracle.composition.keyboard
    $at=Block-Move $at 'Left' $blockOracle.composition.keyboard 4 4 $changed;$Events=@($changed)
    $body=$blockOracle.composition.keyboard;$parameter=$body.IndexOf('120',[StringComparison]::Ordinal);$at=Block-Caret $at ($parameter+1) ($parameter+2)
    $at=Calltip-Wait $at '\pos(X,Y)' 5 6 ($body.IndexOf('pos'))
    $null=Entry-Request 'IO' $at.state.window_id '!Type:9';$body=$blockOracle.composition.calltip;Block-SetBody $Events 0 $body
    $at=Grid-Wait 'endpoint-combined-calltip' {param($state) $state.grid.fields.body.text -ceq $body -and $state.grid.calltip.revision -eq $state.document.revision}
    $at=Calltip-Wait $at '\pos(X,Y)' 5 6 ($body.IndexOf('pos'))
    $menu=Spelling-Open $at 'speling' -Keyboard
    if('spelling' -cnotin $menu.state.inline_spelling.menu.suggestions){throw 'Endpoint composition spelling menu lacks the independent candidate.'}
    Entry-ClickTarget (Spelling-MenuItem $menu 'spelling');$body=$blockOracle.composition.spelling;Block-SetBody $Events 0 $body
    $at=Grid-Wait 'endpoint-combined-spelling' {param($state) $state.grid.fields.body.text -ceq $body -and !$state.inline_spelling.menu.visible -and !$state.inline_spelling.menu.source_text};Grid-Content $at $Events 0 @(0)
    $menu=Thesaurus-Open $at 'orbit' ($body.IndexOf('orbit')) 'Shift+F10';$body=$blockOracle.composition.thesaurus;Block-SetBody $Events 0 $body;$at=Thesaurus-Apply $menu 0 0 $body $Events
    $prior=@($Events);$typed=Numeric-Expected $Events @(0) 'layer' 17 @();$at=Numeric-Type $at 'layer' '17' $typed
    Entry-TypeTarget (Grid-Field $at 'effect') 'Composed Ω';Entry-Key 'Enter'
    $expected=Numeric-Expected $Events @(0) 'layer' 17 @();Grid-EditEvent $expected 0 8 'Composed Ω'
    $at=Grid-Wait 'endpoint-combined-metadata' {param($state) ($state.ass.events -join "`n") -ceq ($expected -join "`n")}
    $at=Numeric-History $at 'Ctrl+Z' $prior $true $true $true;$at=Numeric-History $at 'Ctrl+Y' $expected $true $true $false
    return $at
}
function Entry-Scenario {
    if($workerTimeout -ne 300 -or $supervisorTimeout -ne 325 -or !$EndpointBatch){throw 'Endpoint batch requires its declared fixed scenario and cleanup deadlines.'}
    $settings=$EndpointBatch -cin @('settings','composition');$underline=$EndpointBatch -cin @('underline','composition')
    $cases=@($endpointBatchCases[$EndpointBatch]);$firstPhase='endpoint-'+$EndpointBatch;$restartPhase=$firstPhase+'-restart'
    [ordered]@{mode=$EndpointBatch;worker_seconds=300;cleanup_seconds=20;supervisor_seconds=325;maximum_launches=2;maximum_focused_attempts=2;maximum_composition_attempts=1;maximum_mode_attempts=1;automatic_retry=$false;case_ids=$cases;extra_native_input=0;native_diagnostics=0;cdb=0}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'endpoint-batch-plan.json') -Encoding utf8NoBOM
    $script:calltipSizes=@{};$script:thesaurusInteraction=0;$seed=Block-Seed;$seed.Subtitle.'Edit Box'.'Margin Spin Step'=1
    if($underline){$seed=Endpoint-Seed $seed}
    if($settings){$seed=AssSettings-Seed $seed}
    $seed|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $accepted=ConvertFrom-Json ($seed|ConvertTo-Json -Depth 100) -AsHashtable -Depth 100
    $seed|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'endpoint-batch-seed-config.json') -Encoding utf8NoBOM
    $hotkeys=Block-HotkeyRows
    $script:blockOracle=Get-Content (Join-Path $repo 'tests/smoke/fixtures/gacui/block-move-oracle.json') -Raw|ConvertFrom-Json -AsHashtable -Depth 30
    $script:thesaurusOracle=Get-Content (Join-Path $repo 'tests/smoke/fixtures/gacui/inline-thesaurus-oracle.json') -Raw|ConvertFrom-Json -AsHashtable -Depth 30
    $fixture=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/numeric-step.ass.in'));$lines=$fixture -split '\r?\n'
    $events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'});$original=@($events)
    $script:gridStyles=@($lines|Where-Object {$_ -cmatch '^Style:'});$script:blockInfo=@(($fixture -split '\[V4\+ Styles\]')[0] -split '\r?\n'|Where-Object {$_ -cmatch '^[^\[;\s][^:]*:'})
    $script:blockStyleFormat=@($lines|Where-Object {$_ -cmatch '^Format: Name'})[0];$script:blockEventFormat=@($lines|Where-Object {$_ -cmatch '^Format: Layer'})[0]
    $script:gridInput=Join-Path $outputPath 'endpoint-batch-input.ass';[IO.File]::WriteAllText($gridInput,$fixture);$script:gridInputBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput))
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$gridInput)
    $null=Entry-Start $firstPhase -ReadyTitle 'AegisubGac | endpoint-batch-input.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $at=Grid-WaitDocumentBinding 'endpoint-initial' $gridInput 10;$at=Thesaurus-WaitState 'en_US' 'Ready'
    $script:gridIdentity=@{instance=$at.state.grid.instance;hwnd=$at.state.hwnd;window=$at.state.window_id};Grid-Content $at $events 0 @(0)
    if($at.state.document.modified -or $at.state.document.can_undo -or $at.state.document.can_redo -or $at.state.document.draft -or $at.state.grid.margin_spin_step -ne 1){throw 'Endpoint batch did not start from its pristine known document/profile.'}
    if($EndpointBatch -ceq 'composition') {
        $up=Numeric-Expected $events @(0) 'layer' 6 @();$at=Numeric-Step $at 'layer' 'up' $up -Mouse;$at=Numeric-Step $at 'layer' 'down' $events
        $at=Numeric-History $at 'Ctrl+Z' $events $false $false $true
        $at=Block-Row $at 1;Entry-Key 'Shift+Up'
        $at=Grid-Wait 'endpoint-composition-multi-selection' {param($state) $state.document.active_row -eq 0 -and ($state.document.selected_rows -join ',') -ceq '0,1'}
        $null=Entry-Request 'IO' $at.state.window_id '!KeyDown:Ctrl'
        try {Grid-Focus $at 0} finally {$null=Entry-Request 'IO' $at.state.window_id '!KeyUp:Ctrl'}
        $at=Grid-Wait 'endpoint-composition-active-outside' {param($state) $state.document.active_row -eq 0 -and ($state.document.selected_rows -join ',') -ceq '1'}
        $metadataOnly=Numeric-Expected $events @(1) 'layer' 8 @();$at=Numeric-Type $at 'layer' '8' $metadataOnly
        Grid-Content $at $metadataOnly 0 @(1)
        $bodyBoth=@($metadataOnly);Block-SetBody $bodyBoth 0 '你😀 selected plus active';Block-SetBody $bodyBoth 1 '你😀 selected plus active'
        Entry-TypeTarget (Grid-Field $at 'body') '你😀 selected plus active'
        $at=Grid-Wait 'endpoint-composition-body-selected-plus-active' {param($state) ($state.ass.events -join "`n") -ceq ($bodyBoth -join "`n")}
        Grid-Content $at $bodyBoth 0 @(1)
        $at=Numeric-History $at 'Ctrl+Z' $metadataOnly $true $true $true
        $at=Numeric-History $at 'Ctrl+Z' $events $false $false $true
        [ordered]@{metadata_targets=@(1);body_targets=@(0,1);active_outside_selection=0;selected=@(1);metadata_expected=$metadataOnly;body_expected=$bodyBoth;restored_expected=$events}|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'endpoint-composition-scope-oracle.json') -Encoding utf8NoBOM
        $at=Block-Row $at 0
        $accepted.Subtitle.'Edit Box'.'Margin Spin Step'=7;$at=Numeric-Preference 7 'Apply' 7 $accepted
        $next=Numeric-Expected $events @(0) 'margin_left' 19 @(19,-23,34);$at=Numeric-Step $at 'margin_left' 'up' $next -Mouse;$events=@($next)
        $at=Numeric-Preference 11 'Cancel' 7 $accepted
        $next=Numeric-Expected $events @(0) 'margin_right' -30 @(19,-30,34);$at=Numeric-Step $at 'margin_right' 'down' $next;$events=@($next)
        Entry-Evidence $cases[0] $at.tree -Image
        $at=EndpointBatch-BodyTools $at $events;$events=@($at.state.ass.events)
        Entry-Evidence $cases[1] $at.tree -Image
    }
    if($underline) {
        $at=Block-Row $at 1;Entry-Key 'Shift+Up'
        $at=Grid-Wait 'endpoint-style-multi-selection' {param($state) $state.document.active_row -eq 0 -and ($state.document.selected_rows -join ',') -ceq '0,1'}
        $at=Endpoint-Prepare $at;$at=Endpoint-StyleMatrix $at -Image
        $accepted.Colour.Subtitle.Syntax.Underline.'Drawing Endpoint'=$true
        Entry-Evidence $cases[$(if($EndpointBatch -ceq 'composition'){2}else{0})] $at.tree -Image
        $at=Endpoint-FinishDrafts $at;$at=Endpoint-Rebind $at;$at=Endpoint-History $at;$events=@($script:endpointPreparedEvents)
        if($EndpointBatch -ceq 'underline'){Entry-Evidence $cases[1] $at.tree -Image}
    }
    if($settings) {
        $at=Block-Row $at 0
        $at=AssSettings-BeforeSave $at ($firstPhase+'-a')
        if($EndpointBatch -ceq 'settings'){Entry-Evidence $cases[0] $at.tree -Image}
        if((Config-Diff $accepted (Calltip-Config)).Count){throw 'Actual Lua Export changed unrelated complete profile configuration.'}
    }
    $at=Block-Row $at 0;$beforeSave=$at;$savedPath=Join-Path $outputPath 'endpoint-batch-saved Ω😀.ass'
    Entry-Picker $savedPath -SaveAs
    $saved=Grid-Wait 'endpoint-first-save' {param($state) $state.document.path -ceq $savedPath -and !$state.document.modified -and !$state.document.draft}
    Grid-Content $saved $events 0 @(0);Block-SaveState $saved $beforeSave 'endpoint-first-save';$savedBytes=EndpointBatch-SavedFile $savedPath $events 'endpoint-first-save' $settings
    Entry-Picker $gridInput;$pristine=Grid-WaitDocumentBinding 'endpoint-pristine-rebind' $gridInput 10;Grid-Content $pristine $original 0 @(0)
    if($pristine.state.inline_thesaurus.document_source_id -ceq $saved.state.inline_thesaurus.document_source_id){throw 'Pristine rebind retained the old document owner.'}
    if($settings){$pristine=AssSettings-PristineRebind $pristine ($firstPhase+'-pristine')}
    if($underline -and $pristine.state.endpoint_style.literal_ranges.Count){throw 'Pristine document rebind retained a drawing literal decoration.'}
    Entry-Picker $savedPath;$saved=Grid-WaitDocumentBinding 'endpoint-saved-rebind' $savedPath 10;Grid-Content $saved $events 0 @(0)
    if($underline){Endpoint-Assert $saved $true $true 'endpoint-saved-rebind'}
    Block-Stop;Block-HotkeyMap $hotkeys
    if((Config-Diff $accepted (Calltip-Config)).Count){throw 'First normal close changed the complete accepted endpoint profile.'}
    if($EndpointBatch -cne 'underline'){Entry-Evidence $cases[$(if($EndpointBatch -ceq 'composition'){3}else{1})] $saved.tree}
    $persisted=Calltip-Config
    if($EndpointBatch -ceq 'underline'){$persisted=Endpoint-StoppedSyntax $false}
    $script:gridIdentity=$null;$script:thesaurusInteraction=0
    $arguments=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$savedPath)
    $null=Entry-Start $restartPhase -ReadyTitle 'AegisubGac | endpoint-batch-saved Ω😀.ass' -Arguments $arguments -ExpectedAutomationModals 3;$session.Resize(1450,1000)
    $reopened=Grid-WaitDocumentBinding 'endpoint-restart' $savedPath 10;$reopened=Thesaurus-WaitState 'en_US' 'Ready';Grid-Content $reopened $events 0 @(0)
    $script:gridIdentity=@{instance=$reopened.state.grid.instance;hwnd=$reopened.state.hwnd;window=$reopened.state.window_id}
    if($reopened.state.document.modified -or $reopened.state.document.can_undo -or $reopened.state.document.can_redo -or $reopened.state.document.draft -or (Config-Diff $persisted (Calltip-Config)).Count){throw 'Same-profile restart reseeded configuration or retained stale history/drafts.'}
    if($settings){$reopened=AssSettings-AfterRestart $reopened ($restartPhase+'-a')}
    if($EndpointBatch -ceq 'underline') {
        $reopened=Endpoint-Capture $reopened $false $true 'endpoint-restart-syntax-off-on'
        $reopened=Endpoint-Preferences $reopened $false 'Apply' $false -Image
        $reopened=Endpoint-Preferences $reopened $true 'Apply' $true -Image
        if((Config-Diff $persisted (Calltip-Config)).Count){throw 'Syntax-off endpoint matrix changed complete persisted configuration.'}
    } elseif($underline){Endpoint-Assert $reopened $true $true 'endpoint-composition-restart'}
    $left=if($EndpointBatch -ceq 'composition'){26}else{13};$right=if($EndpointBatch -ceq 'composition'){-23}else{-24};$initialRight=if($EndpointBatch -ceq 'composition'){-30}else{-23}
    $next=Numeric-Expected $events @(0) 'margin_left' $left @($left,$initialRight,34);$reopened=Numeric-Step $reopened 'margin_left' 'up' $next -Mouse;$events=@($next)
    $next=Numeric-Expected $events @(0) 'margin_right' $right @($left,$right,34);$reopened=Numeric-Step $reopened 'margin_right' $(if($EndpointBatch -ceq 'composition'){'up'}else{'down'}) $next;$events=@($next)
    $beforeSave=$reopened;Entry-Key 'Ctrl+S'
    $saved=Grid-Wait 'endpoint-restart-save' {param($state) !$state.document.modified -and $state.document.revision -gt $beforeSave.state.document.revision -and $state.inline_spelling.revision -eq $state.document.revision}
    Grid-Content $saved $events 0 @(0);Block-SaveState $saved $beforeSave 'endpoint-restart-save';$savedBytes=EndpointBatch-SavedFile $savedPath $events 'endpoint-restart-save' $settings
    if($underline){Endpoint-Assert $saved ($EndpointBatch -cne 'underline') $true 'endpoint-final-saved'}
    Block-Stop;Block-HotkeyMap $hotkeys
    if((Config-Diff $persisted (Calltip-Config)).Count){throw 'Second normal close changed complete persisted endpoint configuration.'}
    [ordered]@{mode=$EndpointBatch;reseeded=$false;stopped_syntax_delta=($EndpointBatch -ceq 'underline');source_unchanged=([Convert]::ToBase64String([IO.File]::ReadAllBytes($gridInput)) -ceq $gridInputBytes);full_saved_bytes_verified=$true;full_config_verified=$true;full_hotkeys_verified=$true;extra_native_input=0;native_diagnostics=0;cdb=0;launches=$result.launches}|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'endpoint-batch-lifetimes.json') -Encoding utf8NoBOM
    Entry-Evidence $cases[-1] $saved.tree
}
