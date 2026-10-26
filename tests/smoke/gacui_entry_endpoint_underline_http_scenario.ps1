$script:endpointLiteral='你😀{\p1}m 0 0 b 10 20 30 40 50 60{\p0}尾'
$script:endpointBody=$script:endpointLiteral+' speling'
$script:endpointRanges=@(
    [ordered]@{name='endpoint_x';text='50 ';start_byte=32;end_byte=35;start_utf16=28;end_utf16=31},
    [ordered]@{name='endpoint_y';text='60';start_byte=35;end_byte=37;start_utf16=31;end_utf16=33},
    [ordered]@{name='control_y';text='40';start_byte=29;end_byte=31;start_utf16=25;end_utf16=27})

function Endpoint-Seed($Seed) {
    if($workerTimeout -ne 300){throw 'Endpoint acceptance requires the declared non-resetting 300-second scenario deadline.'}
    if(!$Seed.Colour.Subtitle.Syntax.Contains('Underline')){$Seed.Colour.Subtitle.Syntax.Underline=@{}}
    $Seed.Colour.Subtitle.Syntax.Underline.'Drawing Endpoint'=$false
    $Seed.Subtitle.Highlight.Syntax=$true
    [ordered]@{worker_seconds=300;cleanup_seconds=20;uses_original_watch=$true;extra_native_input=0;native_diagnostics=0;cdb=0;literal=$endpointLiteral;ranges=$endpointRanges;spelling_literal='speling';spelling_start_utf16=40;spelling_end_utf16=47}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'endpoint-input-contract.json') -Encoding utf8NoBOM
    return $Seed
}
function Endpoint-Remaining {
    Check-Process
    $remaining=$workerTimeout*1000-$watch.ElapsedMilliseconds
    if($remaining -le 0){throw [TimeoutException]::new('Endpoint acceptance exceeded the original scenario deadline.')}
    return $remaining
}
function Endpoint-Observe([string]$Id) {
    $null=Endpoint-Remaining
    $sample=Grid-Observe $Id
    if('endpoint_style' -cnotin $sample.state.PSObject.Properties.Name){throw 'Fresh workflow observation omitted endpoint_style.'}
    return $sample
}
function Endpoint-Wait([string]$Id,[scriptblock]$Condition) {
    $started=$watch.ElapsedMilliseconds
    do {
        $sample=Endpoint-Observe $Id
        if(&$Condition $sample.state){return $sample}
        if($watch.ElapsedMilliseconds-$started -ge 5000){throw ('Endpoint UI response exceeded five seconds: '+$Id)}
        Start-Sleep -Milliseconds 40
    } while((Endpoint-Remaining) -gt 0)
    throw ('Endpoint acceptance exceeded its original deadline: '+$Id)
}
function Endpoint-Preserve($After,$Before,[string]$Id) {
    $a=$After.state;$b=$Before.state
    $changes=Config-Diff (ConvertFrom-Json ($b.document|ConvertTo-Json -Depth 18) -AsHashtable) (ConvertFrom-Json ($a.document|ConvertTo-Json -Depth 18) -AsHashtable)
    $assChanges=Config-Diff (ConvertFrom-Json ($b.ass|ConvertTo-Json -Depth 35) -AsHashtable) (ConvertFrom-Json ($a.ass|ConvertTo-Json -Depth 35) -AsHashtable)
    if($changes.Count -or $assChanges.Count -or $a.process_id -ne $b.process_id -or $a.window_id -cne $b.window_id -or $a.hwnd -ne $b.hwnd -or $a.grid.instance -cne $b.grid.instance -or
       $a.inline_spelling.document_source_id -cne $b.inline_spelling.document_source_id -or $a.grid.anchor_row -ne $b.grid.anchor_row){throw ('Pure endpoint presentation changed complete document/source/ASS/history/selection: '+$Id)}
    foreach($field in 'body','start','end','duration','actor','effect','style','layer','margin_left','margin_right','margin_vertical'){
        if($a.grid.fields.$field.text -cne $b.grid.fields.$field.text){throw ('Pure endpoint presentation changed raw field '+$field+': '+$Id)}
    }
    foreach($field in 'layer','margin_left','margin_right','margin_vertical','actor','effect','start','end'){
        foreach($key in 'text','anchor','caret'){
            if(($a.endpoint_style.fields.$field.$key|ConvertTo-Json -Depth 8 -Compress) -cne ($b.endpoint_style.fields.$field.$key|ConvertTo-Json -Depth 8 -Compress)){throw ('Pure endpoint presentation changed native '+$field+'/'+$key+': '+$Id)}
        }
    }
    foreach($key in 'body_anchor','body_caret','body_local_undo','body_local_redo'){
        if(($a.endpoint_style.$key|ConvertTo-Json -Depth 18 -Compress) -cne ($b.endpoint_style.$key|ConvertTo-Json -Depth 18 -Compress)){throw ('Pure endpoint presentation changed native caret/history state '+$key+': '+$Id)}
    }
}
function Endpoint-SpellingProjection($Sample) {
    $s=$Sample.state;$p=$s.inline_spelling;$checkpoint=$script:endpointProjectionCheckpoint
    foreach($revision in @($p.revision,$s.document.revision)){
        if($revision -isnot [long] -and $revision -isnot [int]){throw 'Endpoint spelling provenance requires actual numeric revision stamps.'}
    }
    if($p.revision -eq $s.document.revision){
        $null=Spelling-State $Sample
        if($checkpoint){$checkpoint.retired=$true}
        $mode='current-projection'
    } else {
        if(!$checkpoint -or $checkpoint.retired){throw 'Endpoint spelling projection is not current and has no live verified metadata checkpoint.'}
        $before=$checkpoint.before
        foreach($key in 'process_id','window_id','hwnd'){
            if($s.$key -cne $before.$key){throw ('Retained endpoint projection changed its concrete owner: '+$key)}
        }
        if($s.grid.instance -cne $before.grid.instance){throw 'Retained endpoint projection changed its concrete editor owner.'}
        foreach($key in 'revision','committed_revision','loading','modified','can_undo','can_redo','active_row','selected_rows','path'){
            if(($s.document.$key|ConvertTo-Json -Depth 8 -Compress) -cne ($checkpoint.metadata_document.$key|ConvertTo-Json -Depth 8 -Compress)){throw ('Retained endpoint projection escaped the verified numeric metadata checkpoint: '+$key)}
        }
        foreach($key in 'endpoint_option','syntax_option'){
            if($s.endpoint_style.$key -isnot [bool] -or $s.endpoint_style.$key -ne $before.endpoint_style.$key){throw 'An accepted display-option change requires a fresh current projection, not the retained metadata checkpoint.'}
        }
        $actualProjection=@{};$anchoredProjection=@{}
        foreach($key in 'provider_present','enabled','available','syntax_enabled','language','source_text','viewer_text','checker_id','source_id','document_source_id','revision','line_id','misspellings'){
            if($key -cnotin $p.PSObject.Properties.Name){throw ('Retained endpoint projection omitted a provenance field: '+$key)}
            $actualProjection[$key]=$p.$key;$anchoredProjection[$key]=$before.inline_spelling.$key
        }
        if((Config-Diff (ConvertFrom-Json ($anchoredProjection|ConvertTo-Json -Depth 30) -AsHashtable -Depth 30) (ConvertFrom-Json ($actualProjection|ConvertTo-Json -Depth 30) -AsHashtable -Depth 30)).Count){throw 'Retained endpoint projection differs from its strictly current pre-raw body checkpoint.'}
        if($p.source_id -cne $p.document_source_id -or $p.line_id -ne $s.ass.row_ids[$s.document.active_row] -or $p.source_text -cne $s.grid.fields.body.text -or $p.viewer_text -cne $s.endpoint_style.viewer_text){throw 'Retained endpoint projection no longer names the actual document line and viewer text.'}
        if((Config-Diff $checkpoint.expected_ass (ConvertFrom-Json ($s.ass|ConvertTo-Json -Depth 50) -AsHashtable -Depth 50)).Count){throw 'Retained endpoint projection has changes outside the independent numeric metadata ASS oracle.'}
        $mode='retained-after-verified-numeric-metadata'
    }
    [ordered]@{sequence=$s.sequence;mode=$mode;projection_revision=$p.revision;document_revision=$s.document.revision;checkpoint_present=[bool]$checkpoint;checkpoint_retired=$(if($checkpoint){[bool]$checkpoint.retired}else{$null});anchor_sequence=$(if($checkpoint){$checkpoint.before.sequence}else{$null});anchor_revision=$(if($checkpoint){$checkpoint.before.inline_spelling.revision}else{$null});metadata_sequence=$(if($checkpoint){$checkpoint.metadata_sequence}else{$null});metadata_revision=$(if($checkpoint){$checkpoint.metadata_document.revision}else{$null});source_id=$p.source_id;line_id=$p.line_id;checker_id=$p.checker_id;language=$p.language}|ConvertTo-Json -Depth 8 -Compress|Add-Content (Join-Path $outputPath 'endpoint-projection-lineage.jsonl') -Encoding utf8NoBOM
    return $p
}
function Endpoint-Assert($Sample,[bool]$Syntax,[bool]$Enabled,[string]$Id) {
    $s=$Sample.state;$p=$s.endpoint_style
    $null=Endpoint-SpellingProjection $Sample
    if($p.endpoint_option -isnot [bool] -or $p.syntax_option -isnot [bool] -or $p.endpoint_option -ne $Enabled -or $p.syntax_option -ne $Syntax -or $s.inline_spelling.syntax_enabled -ne $Syntax -or
       $p.viewer_text -cne $endpointBody -or $s.grid.fields.body.text -cne $endpointBody){throw ('Endpoint options or actual viewer do not match the independent scenario literal: '+$Id)}
    if($p.literal_ranges -isnot [array] -or $p.literal_ranges.Count -ne 3){throw 'Endpoint observation omitted a fixed independent literal range.'}
    foreach($expected in $endpointRanges){
        $ranges=@($p.literal_ranges|Where-Object name -CEQ $expected.name)
        if($ranges.Count -ne 1){throw 'An endpoint/control literal range is duplicated or absent.'}
        $range=$ranges[0]
        foreach($key in 'text','start_byte','end_byte','start_utf16','end_utf16'){if($range.$key -cne $expected[$key]){throw ('Actual endpoint range differs from hand-written oracle: '+$expected.name+'/'+$key)}}
        $wanted=$Syntax -and $Enabled -and $expected.name -cne 'control_y'
        if($range.style.underline -isnot [bool] -or $range.style.underline -ne $wanted){throw ('Resolved underline differs from endpoint/syntax truth table: '+$expected.name+'/'+$Id)}
    }
    if(!$s.inline_spelling.enabled -or !$s.inline_spelling.available -or $p.spelling_style.underline -isnot [bool] -or $p.spelling_style.underline -ne $Syntax){throw ('Endpoint policy broke independent spelling or its established syntax gate: '+$Id)}
    if($p.body_local_undo -or $p.body_local_redo){throw 'Endpoint projection created body-local history.'}
    [ordered]@{id=$Id;sequence=$s.sequence;process_id=$s.process_id;window_id=$s.window_id;hwnd=$s.hwnd;source_id=$s.inline_spelling.document_source_id;line_id=$s.ass.row_ids[$s.document.active_row];syntax=$Syntax;endpoint=$Enabled;literal=$endpointLiteral;expected=$endpointRanges;actual=$p;document=$s.document;ass=$s.ass}|ConvertTo-Json -Depth 40|Set-Content (Join-Path $outputPath ($Id+'-endpoint-state.json')) -Encoding utf8NoBOM
}
function Endpoint-Capture($Before,[bool]$Syntax,[bool]$Enabled,[string]$Id) {
    Endpoint-Assert $Before $Syntax $Enabled ($Id+'-before-draw')
    Entry-CaptureImage $Id $Before.tree
    $after=Endpoint-Observe ($Id+'-after-draw')
    Endpoint-Preserve $after $Before ($Id+'-draw')
    Endpoint-Assert $after $Syntax $Enabled ($Id+'-after-draw')
    return $after
}
function Endpoint-PreferencesTarget($Sample,[string]$Name) {
    $p=$Sample.state.endpoint_style.preferences
    if(!$p.open -or !$p.window_id){throw 'Endpoint input requires its actual open Preferences owner.'}
    $windows=@($Sample.tree.SubWindows|Where-Object windowId -CEQ $p.window_id)
    if($windows.Count -ne 1){throw 'Endpoint Preferences does not identify one actual Controls window.'}
    $window=$windows[0];$observed=$p.targets.$Name
    if(!$observed -or !$observed.enabled -or !$observed.visible){throw ('Endpoint Preferences target is not enabled and visible: '+$Name)}
    $b=$observed.bounds
    $targets=@(Entry-Nodes $window|Where-Object {$_.node.control -ceq $observed.control -and $_.node.bounds.x1 -eq $b.x1 -and $_.node.bounds.y1 -eq $b.y1 -and $_.node.bounds.x2 -eq $b.x2 -and $_.node.bounds.y2 -eq $b.y2})
    if($targets.Count -ne 1){throw ('Endpoint preference has no unique current Controls identity: '+$Name)}
    $target=$targets[0];$native=Entry-NativeWindow $Sample $window
    if(!$native.window.Enabled -or $native.window.Owner -ne $Sample.state.hwnd){throw 'Endpoint Preferences lost its enabled native modal/owner.'}
    foreach($clip in @($window.bounds)+@($target.ancestors|ForEach-Object bounds)){
        if(!(Entry-Visible $target.node ([pscustomobject]@{bounds=$clip}))){throw ('Endpoint preference target is clipped by its real ancestor: '+$Name)}
    }
    if($b.x2 -le $b.x1 -or $b.y2 -le $b.y1 -or [long]$b.x1*$native.dpi -lt 0 -or [long]$b.y1*$native.dpi -lt 0 -or [long]$b.x2*$native.dpi -gt [long]$native.client.Right*96 -or [long]$b.y2*$native.dpi -gt [long]$native.client.Bottom*96){throw 'Endpoint preference target escapes its actual native client.'}
    [ordered]@{sequence=$Sample.state.sequence;controls_sequence=$sequence;process_id=$Sample.state.process_id;window_id=$window.windowId;hwnd=$native.hwnd;owner=$native.window.Owner;dpi=$native.dpi;native_client=$native.client;target=$Name;bounds=$b;ancestors=@($target.ancestors|ForEach-Object bounds)}|ConvertTo-Json -Depth 10 -Compress|Add-Content (Join-Path $outputPath 'endpoint-preferences-geometry.jsonl') -Encoding utf8NoBOM
    return $target
}
function Endpoint-ShowRestore {
    $started=$watch.ElapsedMilliseconds
    do {
        $sample=Endpoint-Observe 'endpoint-restore-target';$p=$sample.state.endpoint_style.preferences
        $windows=@($sample.tree.SubWindows|Where-Object windowId -CEQ $p.window_id)
        if($windows.Count -ne 1){throw 'Palette Restore lost its actual Preferences window.'}
        $window=$windows[0];$b=$p.targets.restoreEditorColors.bounds
        $targets=@(Entry-Nodes $window|Where-Object {$_.node.control -ceq 'Button' -and $_.node.bounds.x1 -eq $b.x1 -and $_.node.bounds.y1 -eq $b.y1 -and $_.node.bounds.x2 -eq $b.x2 -and $_.node.bounds.y2 -eq $b.y2})
        if($targets.Count -ne 1){throw 'Palette Restore lost its stable actual button identity.'}
        $target=$targets[0];$clipped=@($target.ancestors|Where-Object {$_.control -ceq 'ScrollView' -and !(Entry-Visible $target.node ([pscustomobject]@{bounds=$_.bounds}))})
        if(!$clipped.Count){return Endpoint-PreferencesTarget $sample 'restoreEditorColors'}
        $viewport=$clipped[0].bounds
        if($b.x1 -lt $viewport.x1 -or $b.x2 -gt $viewport.x2){throw 'Palette Restore is horizontally clipped; vertical input cannot repair its allocation.'}
        $scroll=[pscustomobject]@{node=[pscustomobject]@{bounds=$viewport};window=$window}
        if(!(Entry-Visible $scroll.node $window)){throw 'The actual palette ScrollView escapes its Preferences window.'}
        $point=Entry-Point $scroll
        $null=Entry-Request 'IO' $window.windowId ('!MouseMove:'+($point -join ','))
        $null=Entry-Request 'IO' $window.windowId $(if($b.y1 -lt $viewport.y1){'!MouseWheelUp:3'}else{'!MouseWheelDown:3'})
        if($watch.ElapsedMilliseconds-$started -ge 5000){throw 'Actual palette Restore did not enter its viewport within five seconds.'}
    } while((Endpoint-Remaining) -gt 0)
    throw 'Palette Restore exceeded the original scenario deadline.'
}
function Endpoint-Preferences($Before,[bool]$Draft,[ValidateSet('Cancel','Apply','OK')][string]$Action,[bool]$Accepted,[switch]$Restore,[switch]$Image) {
    $null=Endpoint-Remaining
    $configPath=Join-Path $outputPath 'profile/user/config.json'
    $configBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath));$expected=Calltip-Config
    $old=$Before.state.endpoint_style.endpoint_option;$syntax=$Before.state.endpoint_style.syntax_option
    if($Action -ceq 'Cancel' -and $Accepted -ne $old){throw 'Cancel oracle must preserve the actually accepted endpoint option.'}
    if($Action -cne 'Cancel' -and $Accepted -ne $Draft){throw 'Apply/OK oracle must accept exactly the pending endpoint option.'}
    if($Action -ceq 'Apply' -and $Draft -eq $old){throw 'Apply acceptance requires a real pending bool change, not a disabled button.'}
    if($Restore -and $Action -cne 'Cancel'){throw 'Entry palette Restore is deliberately cancelled; its independent fifteen-color Apply oracle belongs to the direct Preferences fixture.'}
    $null=Entry-Preferences;Entry-Page 'Colors'
    $sample=Endpoint-Observe 'endpoint-preferences-open'
    $target=Endpoint-PreferencesTarget $sample 'drawingEndpointUnderline'
    if($sample.state.endpoint_style.preferences.targets.drawingEndpointUnderline.text -cne 'Underline drawing curve endpoints'){throw 'Endpoint preference does not expose its independent literal caption.'}
    if($sample.state.endpoint_style.preferences.selected -isnot [bool] -or $sample.state.endpoint_style.preferences.selected -ne $old -or $sample.state.endpoint_style.preferences.changed){throw 'Fresh Preferences did not capture the accepted typed baseline.'}
    if($Draft -ne $old){Entry-ClickTarget $target}
    $pending=Endpoint-Wait 'endpoint-preferences-pending' {param($s) $s.endpoint_style.preferences.open -and $s.endpoint_style.preferences.selected -eq $Draft -and $s.endpoint_style.preferences.changed -eq ($Draft -ne $old)}
    Endpoint-Preserve $pending $Before 'pending-preferences'
    Endpoint-Assert $pending $syntax $old 'endpoint-preferences-pending'
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath)) -cne $configBytes){throw 'Pending endpoint checkbox rewrote the full persisted configuration.'}
    if($Restore){
        $restoreTarget=Endpoint-ShowRestore;Entry-ClickTarget $restoreTarget
        $pending=Endpoint-Wait 'endpoint-palette-restore-pending' {param($s) $s.endpoint_style.preferences.selected -eq $Draft -and $s.endpoint_style.preferences.changed}
        Endpoint-Preserve $pending $Before 'palette-restore-pending';Endpoint-Assert $pending $syntax $old 'endpoint-palette-restore-pending'
        if([Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath)) -cne $configBytes){throw 'Unaccepted palette Restore rewrote persisted configuration.'}
    }
    if($Image){Entry-CaptureImage ('endpoint-preferences-pending-'+$pending.state.sequence) $pending.tree 'Preferences'}
    Entry-Click $Action 'Preferences'
    if($Action -ceq 'Apply'){
        $applied=Endpoint-Wait 'endpoint-preferences-applied' {param($s) $s.endpoint_style.preferences.open -and !$s.endpoint_style.preferences.changed -and $s.endpoint_style.endpoint_option -eq $Accepted}
        Endpoint-Preserve $applied $Before 'applied-preferences';Endpoint-Assert $applied $syntax $Accepted 'endpoint-preferences-applied'
        $null=Entry-ClosePreferences
    } else {$null=Entry-Wait {param($t) !@($t.SubWindows|Where-Object title -CEQ 'Preferences').Count}}
    $after=Endpoint-Wait 'endpoint-preferences-returned' {param($s) !$s.endpoint_style.preferences.open -and $s.endpoint_style.endpoint_option -eq $Accepted}
    Endpoint-Preserve $after $Before 'returned-preferences';Endpoint-Assert $after $syntax $Accepted 'endpoint-preferences-returned'
    $expected.Colour.Subtitle.Syntax.Underline.'Drawing Endpoint'=$Accepted
    if((Config-Diff $expected (Calltip-Config)).Count){throw 'Endpoint transaction changed the complete independent configuration outside its one bool.'}
    if($Action -ceq 'Cancel' -and [Convert]::ToBase64String([IO.File]::ReadAllBytes($configPath)) -cne $configBytes){throw 'Cancelled endpoint transaction changed persisted configuration bytes.'}
    [ordered]@{action=$Action;draft=$Draft;accepted=$Accepted;palette_restore_pending=$Restore.IsPresent;before=$Before.state.sequence;pending=$pending.state.sequence;after=$after.state.sequence;window_id=$pending.state.endpoint_style.preferences.window_id;generation=$pending.state.endpoint_style.preferences.generation;full_config=$expected;source_unchanged=$true;drafts_unchanged=$true;native_carets_unchanged=$true}|ConvertTo-Json -Depth 40 -Compress|Add-Content (Join-Path $outputPath 'endpoint-preferences-transactions.jsonl') -Encoding utf8NoBOM
    if($Image){$after=Endpoint-Capture $after $syntax $Accepted ('endpoint-body-'+$after.state.sequence)}
    return $after
}
function Endpoint-Prepare($Before) {
    if($Before.state.document.draft -or $Before.state.document.active_row -notin @($Before.state.document.selected_rows)){throw 'Endpoint preparation requires a clean timing projection and selected active row before its explicit numeric step.'}
    $script:endpointBeforePreparationEvents=@($Before.state.ass.events)
    $events=@($Before.state.ass.events);$parts=$events[$Before.state.document.active_row].Split(',',10);$layer=[int]$parts[0].Split(':')[1].Trim()
    if($layer -ge [int]::MaxValue){throw 'Endpoint preparation requires a representative non-boundary Layer Up request.'}
    $stepped=Numeric-Expected $events @($Before.state.document.selected_rows) 'layer' ($layer+1) @()
    $at=Numeric-Step $Before 'layer' 'up' $stepped -Mouse;$events=@($stepped)
    $rows=@(@($at.state.document.selected_rows)+@($at.state.document.active_row)|Sort-Object -Unique)
    foreach($row in $rows){Block-SetBody $events $row $endpointBody}
    Entry-TypeTarget (Grid-Field $at 'body') $endpointBody
    $at=Endpoint-Wait 'endpoint-literal-input' {param($s) ($s.ass.events -join "`n") -ceq ($events -join "`n") -and $s.grid.fields.body.text -ceq $endpointBody}
    Grid-Content $at $events $at.state.document.active_row @($at.state.document.selected_rows)
    $null=Spelling-State $at
    $projectionBeforeRaw=$at.state
    $script:endpointBeforeRawEvents=@($events);$script:endpointBeforeRawDocument=$at.state.document
    $raw=Numeric-Expected $events @($at.state.document.selected_rows) 'layer' 42 @()
    $expectedProjectionAss=ConvertFrom-Json ($at.state.ass|ConvertTo-Json -Depth 50) -AsHashtable -Depth 50
    $expectedProjectionAss.events=@($raw)
    $at=Numeric-Type $at 'layer' '+0042' $raw;$events=@($raw)
    $script:endpointProjectionCheckpoint=@{before=$projectionBeforeRaw;metadata_document=$at.state.document;metadata_sequence=$at.state.sequence;expected_ass=$expectedProjectionAss;retired=$false}
    [ordered]@{before=$projectionBeforeRaw;verified_metadata_document=$at.state.document;verified_metadata_sequence=$at.state.sequence;independent_expected_ass=$expectedProjectionAss;revision_arithmetic=$false}|ConvertTo-Json -Depth 60|Set-Content (Join-Path $outputPath 'endpoint-projection-checkpoint.json') -Encoding utf8NoBOM
    Entry-ClickTarget (Numeric-Target $at 'layer');Entry-Key 'Home';Entry-Key 'Right';Entry-Key 'Right';Entry-Key 'Right';Entry-Key 'Right';Entry-Key 'Shift+Left';Entry-Key 'Shift+Left'
    $at=Endpoint-Wait 'endpoint-raw-numeric-reverse-caret' {param($s) $s.endpoint_style.fields.layer.anchor.column -eq 4 -and $s.endpoint_style.fields.layer.caret.column -eq 2}
    $at=Numeric-Type $at 'margin_right' '-'
    Entry-TypeTarget (Grid-Field $at 'actor') 'Pending endpoint Ω'
    $at=Endpoint-Wait 'endpoint-actor-draft' {param($s) $s.grid.fields.actor.text -ceq 'Pending endpoint Ω'}
    Entry-TypeTarget (Grid-Field $at 'effect') 'Pending endpoint effect'
    $at=Endpoint-Wait 'endpoint-effect-draft' {param($s) $s.grid.fields.effect.text -ceq 'Pending endpoint effect'}
    Entry-TypeTarget (Grid-Field $at 'end') 'invalid time'
    $at=Endpoint-Wait 'endpoint-invalid-timing-draft' {param($s) $s.grid.fields.end.text -ceq 'invalid time' -and $s.document.draft}
    $at=Block-Caret $at 33 25
    $at=Endpoint-Observe 'endpoint-drafts-established'
    Grid-Content $at $events $at.state.document.active_row @($at.state.document.selected_rows)
    if($at.state.grid.fields.layer.text -cne '+0042' -or $at.state.endpoint_style.fields.layer.anchor.column -ne 4 -or $at.state.endpoint_style.fields.layer.caret.column -ne 2 -or
       $at.state.grid.fields.margin_right.text -cne '-' -or $at.state.grid.fields.actor.text -cne 'Pending endpoint Ω' -or $at.state.grid.fields.effect.text -cne 'Pending endpoint effect' -or !$at.state.document.draft){throw 'Endpoint setup did not retain its already committed raw numeric and independent drafts.'}
    $script:endpointPreparedEvents=@($events)
    [ordered]@{before=$Before.state.sequence;after=$at.state.sequence;explicit_step_before_drafts=$true;body_targets=$rows;metadata_targets=@($at.state.document.selected_rows);expected_events=$events;raw_layer='+0042';committed_layer=42;native_layer_anchor=4;native_layer_caret=2;body_anchor=33;body_caret=25}|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'endpoint-preparation.json') -Encoding utf8NoBOM
    Endpoint-Assert $at $at.state.endpoint_style.syntax_option $at.state.endpoint_style.endpoint_option 'endpoint-drafts-established'
    return $at
}
function Endpoint-StyleMatrix($Before,[switch]$Image) {
    $at=$Before;$syntax=$at.state.endpoint_style.syntax_option;$accepted=$at.state.endpoint_style.endpoint_option
    Endpoint-Assert $at $syntax $accepted 'endpoint-matrix-initial'
    $at=Endpoint-Preferences $at (!$accepted) 'Cancel' $accepted -Image:$Image
    $at=Endpoint-Preferences $at (!$accepted) 'Apply' (!$accepted) -Image:$Image
    $at=Endpoint-Preferences $at $accepted 'Apply' $accepted -Image:$Image
    $at=Endpoint-Preferences $at $true 'OK' $true
    $at=Endpoint-Preferences $at $false 'Cancel' $true -Restore -Image:$Image
    Endpoint-Preserve $at $Before 'repeated-endpoint-matrix'
    Endpoint-Assert $at $syntax $true 'endpoint-matrix-final'
    return $at
}
function Endpoint-FinishDrafts($Before) {
    $script:endpointHistoryBeforeEvents=@($script:endpointPreparedEvents)
    $script:endpointHistoryBeforeDocument=$Before.state.document
    $expected=Numeric-Expected $script:endpointPreparedEvents @($Before.state.document.selected_rows) 'layer' 41 @()
    $after=Numeric-Step $Before 'layer' 'down' $expected
    if($after.state.document.draft -or $after.state.grid.fields.layer.text -cne '41' -or $after.state.grid.fields.margin_right.text -ceq '-' -or $after.state.grid.fields.actor.text -ceq 'Pending endpoint Ω' -or $after.state.grid.fields.effect.text -ceq 'Pending endpoint effect'){
        throw 'Successful explicit keyboard step did not retain its established full-refresh boundary after pure-style checks.'
    }
    $script:endpointPreparedEvents=@($expected)
    [ordered]@{before=$Before.state.sequence;after=$after.state.sequence;route='ordinary numeric Down';committed_layer=41;timing_and_other_drafts_reprojected_by_explicit_step=$true;expected_events=$expected}|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'endpoint-explicit-step-after-style.json') -Encoding utf8NoBOM
    Endpoint-Assert $after $after.state.endpoint_style.syntax_option $after.state.endpoint_style.endpoint_option 'endpoint-after-explicit-step'
    return $after
}
function Endpoint-Rebind($Before,[int]$PlainRow=7,[string]$PlainText='{\i1}{\i1}') {
    if($Before.state.document.draft){throw 'Endpoint row rebind follows Endpoint-FinishDrafts; it cannot bypass invalid timing through programmatic selection.'}
    $row=$Before.state.document.active_row
    if($PlainRow -eq $row -or $Before.state.ass.events[$PlainRow].Split(',',10)[9] -cne $PlainText){throw 'Endpoint row-rebind oracle requires its independently declared plain markup row.'}
    $plain=Block-Row $Before $PlainRow;$plain=Endpoint-Observe 'endpoint-plain-row-rebind'
    if($plain.state.endpoint_style.literal_ranges.Count -or $plain.state.grid.fields.body.text -cne $PlainText){throw 'Plain-row rebind retained the drawing presentation/source.'}
    foreach($span in $plain.state.inline_spelling.syntax){if($span.style.underline -isnot [bool] -or $span.style.underline){throw 'Plain markup row retained an old endpoint underline.'}}
    $after=Block-Row $plain $row;$after=Endpoint-Observe 'endpoint-drawing-row-rebind'
    foreach($key in 'committed_revision','modified','can_undo','can_redo'){if($after.state.document.$key -ne $Before.state.document.$key){throw ('Row rebind changed global history/content flag '+$key)}}
    if(($after.state.ass|ConvertTo-Json -Depth 35 -Compress) -cne ($Before.state.ass|ConvertTo-Json -Depth 35 -Compress) -or
       $after.state.inline_spelling.document_source_id -cne $Before.state.inline_spelling.document_source_id -or $after.state.document.draft){throw 'Row rebind changed complete ASS/source or retained an invalid timing draft.'}
    Endpoint-Assert $after $after.state.endpoint_style.syntax_option $after.state.endpoint_style.endpoint_option 'endpoint-drawing-row-rebind'
    [ordered]@{before=$Before.state.sequence;plain=$plain.state.sequence;after=$after.state.sequence;plain_row=$PlainRow;plain_literal=$PlainText;drafts_already_reprojected_by_explicit_step=$true;ass_unchanged=$true;source_unchanged=$true}|ConvertTo-Json|Set-Content (Join-Path $outputPath 'endpoint-rebind.json') -Encoding utf8NoBOM
    return $after
}
function Endpoint-History($Before) {
    if($Before.state.document.draft){throw 'Endpoint exact history check follows the explicit step and row rebind, not pending invalid timing.'}
    Entry-ClickTarget (Grid-Field $Before 'body');Entry-Key 'Ctrl+Z'
    $undo=Endpoint-Wait 'endpoint-global-undo' {param($s) $s.document.revision -gt $Before.state.document.revision -and ($s.ass.events -join "`n") -ceq ($script:endpointBeforeRawEvents -join "`n")}
    Grid-Content $undo $script:endpointBeforeRawEvents $script:endpointBeforeRawDocument.active_row @($script:endpointBeforeRawDocument.selected_rows)
    foreach($key in 'modified','can_undo'){if($undo.state.document.$key -ne $script:endpointBeforeRawDocument.$key){throw ('Coalesced numeric Undo differs at its independent before-raw checkpoint: '+$key)}}
    if(!$undo.state.document.can_redo -or $undo.state.document.draft){throw 'Coalesced numeric Undo did not retain exactly its redo boundary.'}
    Endpoint-Assert $undo $undo.state.endpoint_style.syntax_option $undo.state.endpoint_style.endpoint_option 'endpoint-exact-global-undo'
    Entry-ClickTarget (Grid-Field $undo 'body');Entry-Key 'Ctrl+Y'
    $after=Endpoint-Wait 'endpoint-global-redo' {param($s) $s.document.revision -gt $undo.state.document.revision -and ($s.ass.events -join "`n") -ceq ($script:endpointPreparedEvents -join "`n")}
    Grid-Content $after $script:endpointPreparedEvents $Before.state.document.active_row @($Before.state.document.selected_rows)
    foreach($key in 'modified','can_undo'){if($after.state.document.$key -ne $Before.state.document.$key){throw ('Coalesced numeric Redo differs at its independent final checkpoint: '+$key)}}
    if($after.state.document.can_redo -or $after.state.document.draft){throw 'Coalesced numeric Redo retained an extra history entry or draft.'}
    if($after.state.inline_spelling.document_source_id -cne $Before.state.inline_spelling.document_source_id -or $after.state.grid.instance -cne $Before.state.grid.instance){throw 'Endpoint history changed the document or editor owner.'}
    Endpoint-Assert $after $after.state.endpoint_style.syntax_option $after.state.endpoint_style.endpoint_option 'endpoint-exact-global-redo'
    [ordered]@{before=$Before.state.sequence;undo=$undo.state.sequence;redo=$after.state.sequence;expected_undo=$script:endpointBeforeRawEvents;expected_redo=$script:endpointPreparedEvents;metadata_coalescing_preserved_across_pure_style=$true}|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'endpoint-exact-history.json') -Encoding utf8NoBOM
    return $after
}
function Endpoint-StoppedSyntax([bool]$Enabled) {
    if($session){throw 'Syntax matrix profile delta requires a fully closed owned process.'}
    $before=Calltip-Config;$after=ConvertFrom-Json ($before|ConvertTo-Json -Depth 100) -AsHashtable -Depth 100
    $after.Subtitle.Highlight.Syntax=$Enabled
    $changes=Config-Diff $before $after
    if($changes.Count -ne 1 -or $changes[0].path -cne '/Subtitle/Highlight/Syntax' -or $changes[0].after -isnot [bool] -or $changes[0].after -ne $Enabled){throw 'Stopped syntax matrix delta did not change exactly the one independent bool.'}
    $after|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    if((Config-Diff $after (Calltip-Config)).Count){throw 'Stopped syntax matrix configuration did not round-trip exactly.'}
    [ordered]@{while_process_stopped=$true;reseeded=$false;changes=$changes;full_before=$before;full_after=$after}|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'endpoint-stopped-syntax-delta.json') -Encoding utf8NoBOM
    return $after
}
