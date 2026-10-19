function Provider-Ready($State,[string]$Provider) {
    if(!(Visual-Drawn $State 'opengl')) {return $false}
    $v=$State.video
    return $v.subtitle_provider_preference -ceq $Provider -and $v.subtitle_provider_name -ceq $Provider -and $v.subtitles_error -ceq ''
}
function Provider-Wait([string]$Id,[scriptblock]$Condition={param($s,$t) $true}) {
    return Visual-Wait $Id {param($s,$t) (Provider-Ready $s $script:providerExpected) -and (& $Condition $s $t)}
}
function Provider-Session($State,$Baseline) {
    if($State.process_id -ne $Baseline.process_id -or $State.hwnd -ne $Baseline.hwnd -or $State.window_id -cne $Baseline.window_id -or
        $State.desktop_name -cne $Baseline.desktop_name -or $State.capturing) {throw 'Provider workflow replaced its original main window, process, desktop or capture owner.'}
    foreach($field in @('path','source_generation','open_revision','selected_provider','decoder_name','timing_revision','renderer_backend','requested_frame','displayed_frame')) {
        if($State.video.$field -cne $Baseline.video.$field) {throw ('Subtitle provider replacement changed the retained video session field: '+$field)}
    }
}
function Provider-Content($Sample,[string]$Body,[string]$End='0:00:00.99') {
    $null=Visual-Body $Sample.tree $Body
    $events=@($script:visualOriginalEvents);$events[0]='Dialogue: 0,0:00:00.00,'+$End+',Default,,0,0,0,,'+$Body
    if(($Sample.state.ass.events -join "`n") -cne ($events -join "`n") -or
        ($Sample.state.ass.styles -join "`n") -cne ($script:visualOriginalStyles -join "`n") -or
        ($Sample.state.ass.info -join "`n") -cne ($script:providerInfo -join "`n")) {throw 'Complete live ASS document differs from the independent event/style/Script Info oracle.'}
    if($script:providerRows -and ($Sample.state.ass.row_ids -join ',') -cne ($script:providerRows -join ',')) {throw 'Editing or renderer replacement changed stable subtitle row identities.'}
    if($Sample.state.document.active_row -ne 0 -or ($Sample.state.document.selected_rows -join ',') -cne '0') {throw 'Provider workflow unexpectedly changed the active or selected subtitle row.'}
}
function Provider-UnsavedDisk([string]$Target) {
    if((Test-Path -LiteralPath $Target) -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($script:visualInput)) -cne $script:visualInputBytes) {throw 'Provider selection or unsaved editing wrote a destination or changed the original ASS bytes.'}
}
function Provider-PixelProof($Sample,[string]$Id) {
    if(!(Provider-Ready $Sample.state $script:providerExpected)) {throw 'Natural image does not belong to the required actual provider and completed current-frame draw.'}
    $bytes=[IO.File]::ReadAllBytes((Join-Path $outputPath ('profile/artifacts/'+$Sample.state.video.filename)))
    $glyphs=0
    for($i=0;$i -lt $bytes.Length;$i+=4) {
        if($bytes[$i+3] -ne 255) {throw 'Natural provider composition is not opaque.'}
        if($bytes[$i] -gt 32 -or $bytes[$i+1] -gt 32 -or $bytes[$i+2] -gt 32) {$glyphs++}
    }
    if($glyphs -lt 200 -or $glyphs -gt 320*180/2) {throw 'Natural frame lacks representative ASS glyphs over the independent black-video fixture.'}
    [ordered]@{observation_sequence=$Sample.state.sequence;provider_preference=$Sample.state.video.subtitle_provider_preference;actual_provider=$Sample.state.video.subtitle_provider_name;
        source_generation=$Sample.state.video.source_generation;subtitle_renderer_revision=$Sample.state.video.subtitle_renderer_revision;frame_revision=$Sample.state.video.frame_revision;
        upload_revision=$Sample.state.video.upload_revision;drawn_revision=$Sample.state.video.drawn_revision;frame=0;width=320;height=180;glyph_pixels=$glyphs;rgba=('profile/artifacts/'+$Sample.state.video.filename)} |
        ConvertTo-Json -Depth 6 | Set-Content (Join-Path $outputPath ($Id+'-pixels.json')) -Encoding utf8NoBOM
    return [Convert]::ToBase64String($bytes)
}
function Provider-Preserved($Sample,$Baseline,[string]$Body,[string]$Pixels,[switch]$Replacement) {
    Provider-Session $Sample.state $Baseline.state
    if(($Sample.state.document | ConvertTo-Json -Depth 10 -Compress) -cne ($Baseline.state.document | ConvertTo-Json -Depth 10 -Compress) -or
        ($Sample.state.ass | ConvertTo-Json -Depth 10 -Compress) -cne ($Baseline.state.ass | ConvertTo-Json -Depth 10 -Compress)) {throw 'Preferences changed the complete document, draft, history, rows or UTF-16 bookmark.'}
    Visual-Bookmark $Sample $Body $Body.Length $Body.Length
    Provider-Content $Sample $Body
    $null=Visual-Timing $Sample '0:00:00.87' '0:00:00.99'
    if($Replacement) {
        if($Sample.state.video.subtitle_renderer_revision -le $Baseline.state.video.subtitle_renderer_revision -or
            $Sample.state.video.frame_revision -le $Baseline.state.video.frame_revision -or
            $Sample.state.video.upload_revision -le $Baseline.state.video.upload_revision -or
            $Sample.state.video.drawn_revision -ne $Sample.state.video.upload_revision) {throw 'Apply did not replace the subtitle renderer and accept then actually draw a newer current frame.'}
    } elseif($Sample.state.video.subtitle_renderer_revision -ne $Baseline.state.video.subtitle_renderer_revision -or
        $Sample.state.video.frame_revision -ne $Baseline.state.video.frame_revision -or
        $Sample.state.video.upload_revision -ne $Baseline.state.video.upload_revision -or (Visual-Pixels $Sample.state) -cne $Pixels) {throw 'Unapplied or cancelled provider selection changed the active renderer or drawn subtitle pixels.'}
}
function Provider-Choose([string]$Provider='') {
    Visual-AdvancedVideo
    $null=Entry-FormReadback 'Video renderer (restart required)' 'OpenGL' -Kind 'ComboBox'
    Entry-ClickTarget (Entry-Field 'Subtitles provider' -Kind 'ComboBox')
    $geometry=@{previous=''}
    $tree=Entry-Wait {
        param($t)
        $rows=@(foreach($p in $t.Popups) {Entry-Nodes $p | Where-Object {(Entry-NodeText $_.node) -ceq 'libass' -or (Entry-NodeText $_.node) -cmatch '^CSRI/.+'}})
        if(@($rows | Where-Object {(Entry-NodeText $_.node) -ceq 'libass'}).Count -ne 1 -or
            @($rows | Where-Object {(Entry-NodeText $_.node) -cmatch '^CSRI/.+'}).Count -lt 1) {return $false}
        $rows=@($rows | Sort-Object {$_.node.bounds.y1})
        if(@($rows | Where-Object {!(Entry-Visible $_.node $_.window) -or $_.window.windowId -cne $rows[0].window.windowId}).Count) {return $false}
        for($i=1;$i -lt $rows.Count;$i++) {if($rows[$i-1].node.bounds.y2 -gt $rows[$i].node.bounds.y1) {return $false}}
        $next=@($rows | ForEach-Object {[ordered]@{provider=(Entry-NodeText $_.node);window=$_.window.windowId;popup=$_.window.bounds;row=$_.node.bounds}}) | ConvertTo-Json -Depth 5 -Compress
        $stable=$next -ceq $geometry.previous;$geometry.previous=$next
        return $stable
    }
    $rows=@(foreach($p in $tree.Popups) {Entry-Nodes $p | Where-Object {(Entry-NodeText $_.node) -ceq 'libass' -or (Entry-NodeText $_.node) -cmatch '^CSRI/.+'}})
    if(!$Provider) {
        $Provider=[string](Entry-NodeText @($rows | Where-Object {(Entry-NodeText $_.node) -cmatch '^CSRI/.+'} | Sort-Object {$_.node.bounds.y1})[0].node)
        $result.csri_provider=$Provider
        $geometry.previous | Set-Content (Join-Path $outputPath 'native-subtitle-provider-catalog.json') -Encoding utf8NoBOM
    }
    $choices=@($rows | Where-Object {(Entry-NodeText $_.node) -ceq $Provider})
    if($choices.Count -ne 1) {throw 'The actual native catalog does not uniquely contain the required installed CSRI provider; absence is not a passing skip.'}
    $choice=$choices[0]
    Entry-CaptureImage ('provider-popup-'+$workflowSequence) $tree -NativeWindow $choice.window
    $current=@(foreach($p in (Entry-Tree).Popups) {Entry-Nodes $p | Where-Object {(Entry-NodeText $_.node) -ceq $Provider}})
    if($current.Count -ne 1 -or $current[0].window.windowId -cne $choice.window.windowId -or ($current[0].node.bounds | ConvertTo-Json -Compress) -cne ($choice.node.bounds | ConvertTo-Json -Compress)) {throw 'Native subtitle-provider popup target changed after client validation.'}
    Entry-ClickTarget $choice
    $null=Entry-Wait {param($t) !$t.Popups.Count}
    $null=Entry-FormReadback 'Subtitles provider' $Provider -Kind 'ComboBox'
    return $Provider
}
function Provider-Drag([string]$Id,[string]$Body,[double]$Dx,[double]$Dy,[string]$End='0:00:00.99') {
    Entry-ClickTarget (Visual-Body (Entry-Tree) $Body);Entry-Key 'Ctrl+End'
    $drag=Visual-Tool 'Drag subtitles' 1;$v=$drag.state.video
    if($Body -cnotmatch '\\pos\(([-0-9.]+),([-0-9.]+)\)') {throw 'Drag oracle requires the fixture explicit ASS position.'}
    $oldX=[double]::Parse($Matches[1],[Globalization.CultureInfo]::InvariantCulture);$oldY=[double]::Parse($Matches[2],[Globalization.CultureInfo]::InvariantCulture)
    $start=Visual-Point $v $oldX $oldY;$finish=Visual-Point $v ($oldX+$Dx) ($oldY+$Dy)
    $dpi=$session.OwnedWindowDpi($drag.state.hwnd)
    $deliveredStart=@($start | ForEach-Object {[Math]::Truncate([Math]::Truncate($_*$dpi/96)*96/$dpi)})
    $deliveredEnd=@($finish | ForEach-Object {[Math]::Truncate([Math]::Truncate($_*$dpi/96)*96/$dpi)})
    $x=$oldX+($deliveredEnd[0]-$deliveredStart[0])*$v.width/$v.logical_width*320/$v.viewport.width
    $y=$oldY+($deliveredEnd[1]-$deliveredStart[1])*$v.height/$v.logical_height*180/$v.viewport.height
    $position=([Math]::Round($x,3).ToString('0.###',[Globalization.CultureInfo]::InvariantCulture))+','+([Math]::Round($y,3).ToString('0.###',[Globalization.CultureInfo]::InvariantCulture))
    $edited=[regex]::Replace($Body,'\\pos\([^)]*\)','');$edited=$edited.Insert($edited.IndexOf('}'),'\pos('+$position+')')
    [ordered]@{dpi=$dpi;requested_start=$start;requested_end=$finish;delivered_start=$deliveredStart;delivered_end=$deliveredEnd;before_body=$Body;expected_body=$edited;surface=$v} |
        ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath ($Id+'-native-drag-oracle.json')) -Encoding utf8NoBOM
    $null=Entry-Request 'IO' $drag.state.window_id ('!MouseMove:'+($start -join ','));$null=Entry-Request 'IO' $drag.state.window_id ('!LeftDown:'+($start -join ','))
    $null=Entry-Request 'IO' $drag.state.window_id ('!MouseMove:'+($finish -join ','))
    $preview=Visual-Wait ($Id+'-preview') {param($s,$t) $s.capturing}
    if($preview.state.capture_hwnd -ne $preview.state.hwnd -or
        ($preview.state.document | ConvertTo-Json -Depth 10 -Compress) -cne ($drag.state.document | ConvertTo-Json -Depth 10 -Compress) -or
        ($preview.state.ass | ConvertTo-Json -Depth 10 -Compress) -cne ($drag.state.ass | ConvertTo-Json -Depth 10 -Compress)) {throw 'Native drag preview changed committed state or captured a foreign owner.'}
    $null=Entry-Request 'IO' $drag.state.window_id ('!LeftUp:'+($finish -join ','))
    $committed=Provider-Wait ($Id+'-commit') {param($s,$t) !$s.capturing -and $s.document.revision -gt $drag.state.document.revision}
    if(!$committed.state.document.modified -or !$committed.state.document.can_undo -or $committed.state.document.can_redo -or $committed.state.document.draft -or
        $committed.state.document.revision -ne $drag.state.document.revision+1 -or $committed.state.document.committed_revision -ne $drag.state.document.committed_revision+1) {throw 'Native Drag did not commit exactly one independent transaction.'}
    Provider-Content $committed $edited $End
    $none=Visual-Tool 'None' 0
    Entry-ClickTarget (Visual-Body $none.tree $edited);Entry-Key 'Ctrl+End'
    $sample=Provider-Wait ($Id+'-body-end')
    Visual-Bookmark $sample $edited $edited.Length $edited.Length
    return [pscustomobject]@{sample=$sample;body=$edited;pixels=(Provider-PixelProof $sample $Id)}
}
function Provider-Append([string]$Id,[string]$Body,[string]$Suffix,[string]$End='0:00:00.99') {
    Entry-ClickTarget (Visual-Body (Entry-Tree) $Body);Entry-Key 'Ctrl+End'
    $before=Provider-Wait ($Id+'-before')
    $null=Entry-Request 'IO' $before.state.window_id ('!Type:'+$Suffix)
    $sample=Provider-Wait $Id {param($s,$t) $s.document.revision -gt $before.state.document.revision}
    $next=$Body+$Suffix
    if(!$sample.state.document.modified -or !$sample.state.document.can_undo -or $sample.state.document.can_redo -or $sample.state.document.draft -or
        $sample.state.document.committed_revision -le $before.state.document.committed_revision -or
        $sample.state.document.revision-$before.state.document.revision -ne $sample.state.document.committed_revision-$before.state.document.committed_revision) {throw 'Native Unicode input did not advance the complete committed document revisions consistently.'}
    Provider-Content $sample $next $End;Visual-Bookmark $sample $next $next.Length $next.Length
    $pixels=Provider-PixelProof $sample $Id
    if($pixels -ceq (Visual-Pixels $before.state)) {throw 'Continued Unicode input did not change actual drawn subtitles.'}
    return [pscustomobject]@{sample=$sample;body=$next;pixels=$pixels}
}
function Provider-Step([string]$Id,[string]$Key,[string]$Body,[string]$Time,[bool]$Dirty,[bool]$Undo,[bool]$Redo,[string]$Pixels='') {
    $before=Provider-Wait ($Id+'-before')
    Entry-Key $Key
    $sample=Provider-Wait $Id {param($s,$t) $s.document.revision -gt $before.state.document.revision}
    $d=$sample.state.document
    if($d.modified -ne $Dirty -or $d.can_undo -ne $Undo -or $d.can_redo -ne $Redo -or $d.draft) {throw 'History traversal lost an independently expected transaction or saved checkpoint.'}
    Provider-Content $sample $Body $Time
    $null=Visual-Timing $sample $Time $Time
    if($Pixels -and (Visual-Pixels $sample.state) -cne $Pixels) {throw 'History traversal restored the wrong actual CSRI subtitle image.'}
    return $sample
}
function Provider-SavedHistory($UndoStates,$RedoStates,[string]$Target,[string]$Body,[string]$Disk) {
    foreach($direction in @('undo','redo')) {
        $states=if($direction -ceq 'undo') {$UndoStates} else {$RedoStates}
        for($index=0;$index -lt $states.Count;$index++) {
            $expected=$states[$index];$last=$index -eq $states.Count-1;$isUndo=$direction -ceq 'undo'
            $time=if($expected.time){$expected.time}else{'0:00:00.99'}
            $id='provider-saved-checkpoint-'+$direction+'-'+$expected.id
            $sample=Provider-Step $id $(if($isUndo){'Ctrl+Z'}else{'Ctrl+Y'}) $expected.body $time ($isUndo -or !$last) (!$isUndo -or !$last) ($isUndo -or !$last) $expected.pixels
            if($expected.end -ge 0) {Visual-Bookmark $sample $expected.body $expected.end $expected.end}
            if($sample.state.document.path -cne $Target -or (Visual-File $Target $Body $id '0:00:00.87') -cne $Disk) {throw 'History traversal changed the accepted Save As path or complete saved ASS bytes.'}
        }
    }
    return $sample
}
function Entry-Scenario {
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=1}};Discord=@{Enabled=$false};
        Path=@{Last=@{Subtitles=$outputPath;Video=$outputPath}};Subtitle=@{Provider='libass';'Edit Box'=@{'Display Height'=180};Grid=@{'Hide Overrides'=0}};
        Video=@{Renderer=@{Backend='opengl'};'Default Zoom'=7;'Script Resolution Mismatch'=0;'Open Audio'=$false}}
    $config | ConvertTo-Json -Depth 20 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"app/options":["Alt-O"],"gacui/edit/apply":["Alt-A"],"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"],"edit/redo":["Ctrl-Y"]}}')
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-visual-workflow.ass.in'))
    $script:visualOriginalEvents=@($template -split '\r?\n' | Where-Object {$_ -match '^(Dialogue|Comment):'})
    $script:visualOriginalStyles=@($template -split '\r?\n' | Where-Object {$_ -match '^Style:'})
    $script:visualInfo=@(($template -split '\[V4\+ Styles\]')[0] -split '\r?\n' | Where-Object {$_ -match '^[^\[;][^:]*:'})
    $body='{\an7\pos(30,35)\fs40}MMMM\N{\fs12}😀 café wrng typo wrng'
    $script:visualInput=Join-Path $outputPath 'input.ass';$target=Join-Path $outputPath 'provider-workflow Ω😀.ass'
    [IO.File]::WriteAllText($visualInput,$template);$script:visualInputBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($visualInput))
    $script:visualVideo=Join-Path $outputPath 'source.y4m'
    $stream=[IO.File]::Create($visualVideo)
    try {
        $stream.Write([Text.Encoding]::ASCII.GetBytes("YUV4MPEG2 W320 H180 F25:1 Ip A1:1 C420jpeg`n"))
        $frame=[byte[]]::new(320*180*3/2);[Array]::Fill[byte]($frame,128);[Array]::Fill[byte]($frame,16,0,320*180)
        $marker=[Text.Encoding]::ASCII.GetBytes("FRAME`n")
        for($i=0;$i -lt 75;$i++) {$stream.Write($marker);$stream.Write($frame)}
    } finally {$stream.Dispose()}
    $script:providerExpected='libass';$script:providerRows=$null;$script:visualGeneration=$null
    $null=Entry-Start 'first';Entry-Picker $visualInput;$null=Entry-Body $body;Entry-Picker $visualVideo -Video
    $initial=Provider-Wait 'libass-initial' {param($s,$t) !$s.document.loading}
    $script:visualGeneration=$initial.state.video.source_generation
    $script:providerInfo=@($initial.state.ass.info);$script:providerRows=@($initial.state.ass.row_ids)
    $null=Entry-Preferences;Entry-Click 'OK' 'Preferences';$null=Entry-Wait {param($t) !@($t.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count}
    $initial=Provider-Wait 'libass-baseline'
    Provider-Content $initial $body
    if($initial.state.document.modified -or $initial.state.document.can_undo -or $initial.state.document.can_redo -or $initial.state.document.draft) {throw 'Real libass source must start at a clean document and history.'}
    $initialPixels=Provider-PixelProof $initial 'libass-initial'
    Entry-Evidence 'EntryProviderInitialLibassRealSourceAndCleanHistory' $initial.tree -Image
    $firstDrag=Provider-Drag 'libass-drag' $body 24 12
    if($firstDrag.pixels -ceq $initialPixels) {throw 'Initial real Drag did not change libass subtitle pixels.'}
    $firstText=Provider-Append 'libass-unicode' $firstDrag.body ' Ж😀'
    Entry-TypeTarget (Visual-Timing $firstText.sample '0:00:00.99' '0:00:00.99') '0:00:00.87'
    $draft=Provider-Wait 'libass-timing-draft' {param($s,$t) $s.document.draft}
    $expectedDraft=$firstText.sample.state.document | ConvertTo-Json -Depth 10 | ConvertFrom-Json;$expectedDraft.draft=$true
    if(($draft.state.document | ConvertTo-Json -Depth 10 -Compress) -cne ($expectedDraft | ConvertTo-Json -Depth 10 -Compress) -or
        ($draft.state.ass | ConvertTo-Json -Depth 10 -Compress) -cne ($firstText.sample.state.ass | ConvertTo-Json -Depth 10 -Compress)) {throw 'Pending timing field changed more than the draft flag before provider selection.'}
    Visual-Bookmark $draft $firstText.body $firstText.body.Length $firstText.body.Length
    $null=Visual-Timing $draft '0:00:00.87' '0:00:00.99';Provider-UnsavedDisk $target
    Entry-Evidence 'EntryProviderPreSwitchNativeDragUnicodeHistoryAndTimingDraft' $draft.tree -Image
    $beforeBytes=Visual-ConfigBytes;$beforeConfig=Entry-Config
    $null=Entry-Preferences;$script:providerCsri=Provider-Choose
    $pending=Provider-Wait 'provider-pending'
    Provider-Preserved $pending $draft $firstText.body $firstText.pixels
    if((Visual-ConfigBytes) -cne $beforeBytes) {throw 'Unapplied subtitle provider selection wrote configuration.'}
    Provider-UnsavedDisk $target
    Entry-Evidence 'EntryProviderPendingSelectionPreservesLiveState' $pending.tree -Image
    $null=Entry-ClosePreferences;$cancelled=Provider-Wait 'provider-cancelled'
    Provider-Preserved $cancelled $draft $firstText.body $firstText.pixels
    if((Visual-ConfigBytes) -cne $beforeBytes) {throw 'Cancel changed the complete original configuration bytes.'}
    Provider-UnsavedDisk $target
    Entry-Evidence 'EntryProviderCancelPreservesCompleteDocumentConfigAndPixels' $cancelled.tree -Image
    $null=Entry-Preferences;$null=Provider-Choose $providerCsri
    if((Visual-ConfigBytes) -cne $beforeBytes) {throw 'Second provider draft persisted before Apply.'}
    Entry-Click 'Apply' 'Preferences';$script:providerExpected=$providerCsri
    $applied=Provider-Wait 'provider-applied'
    Provider-Preserved $applied $draft $firstText.body $firstText.pixels -Replacement
    $beforeConfig.Subtitle.Provider=$providerCsri
    if(((Entry-Config) | ConvertTo-Json -Depth 100 -Compress) -cne ($beforeConfig | ConvertTo-Json -Depth 100 -Compress)) {throw 'Provider Apply changed configuration outside Subtitle/Provider, including the OpenGL backend.'}
    $script:visualAppliedBytes=Visual-ConfigBytes;$appliedBytes=$script:visualAppliedBytes
    [IO.File]::WriteAllBytes((Join-Path $outputPath 'provider-applied-config.json'),[Convert]::FromBase64String($appliedBytes))
    $appliedPixels=Provider-PixelProof $applied 'csri-current-frame'
    $null=Entry-ClosePreferences;$same=Provider-Wait 'provider-applied-owner'
    Provider-Preserved $same $draft $firstText.body $firstText.pixels -Replacement
    if((Visual-Pixels $same.state) -cne $appliedPixels) {throw 'Closing applied Preferences changed the CSRI current-frame image.'}
    Provider-UnsavedDisk $target
    Entry-Evidence 'EntryProviderApplyCsriDrawsCurrentFrameWithoutReplacingSession' $same.tree -Image
    Entry-Key 'Alt+A'
    $timed=Provider-Wait 'csri-apply-existing-draft' {param($s,$t) !$s.document.draft -and $s.document.revision -gt $same.state.document.revision}
    Provider-Content $timed $firstText.body '0:00:00.87';$null=Visual-Timing $timed '0:00:00.87' '0:00:00.87'
    Visual-Bookmark $timed $firstText.body $firstText.body.Length $firstText.body.Length
    if($timed.state.document.revision -ne $same.state.document.revision+1 -or (Visual-Pixels $timed.state) -cne $appliedPixels) {throw 'Explicitly applying the retained timing draft did not make one frame-zero-preserving history transaction.'}
    $null=Provider-Step 'pre-switch-timing-undo' 'Ctrl+Z' $firstText.body '0:00:00.99' $true $true $true $appliedPixels
    $csriDrag=Provider-Step 'pre-switch-unicode-undo' 'Ctrl+Z' $firstDrag.body '0:00:00.99' $true $true $true
    $csriDragPixels=Provider-PixelProof $csriDrag 'csri-pre-switch-drag'
    $csriInitial=Provider-Step 'pre-switch-drag-undo' 'Ctrl+Z' $body '0:00:00.99' $false $false $true
    $csriInitialPixels=Provider-PixelProof $csriInitial 'csri-pre-switch-original'
    if($csriInitialPixels -ceq $csriDragPixels -or $csriDragPixels -ceq $appliedPixels) {throw 'CSRI history traversal did not render the independently distinct original, Drag and Unicode stages.'}
    $null=Provider-Step 'pre-switch-drag-redo' 'Ctrl+Y' $firstDrag.body '0:00:00.99' $true $true $true $csriDragPixels
    $null=Provider-Step 'pre-switch-unicode-redo' 'Ctrl+Y' $firstText.body '0:00:00.99' $true $true $true $appliedPixels
    $timed=Provider-Step 'pre-switch-timing-redo' 'Ctrl+Y' $firstText.body '0:00:00.87' $true $true $false $appliedPixels
    Provider-Session $timed.state $draft.state;Provider-UnsavedDisk $target
    Entry-Evidence 'EntryProviderPreSwitchHistorySurvivesRendererReplacement' $timed.tree -Image
    $secondDrag=Provider-Drag 'csri-drag' $firstText.body 20 10 '0:00:00.87'
    if($secondDrag.pixels -ceq $appliedPixels) {throw 'Continued Drag under CSRI did not change drawn subtitle pixels.'}
    $secondText=Provider-Append 'csri-unicode' $secondDrag.body ' Ω😀' '0:00:00.87'
    $null=Provider-Step 'post-switch-unicode-undo' 'Ctrl+Z' $secondDrag.body '0:00:00.87' $true $true $true $secondDrag.pixels
    $null=Provider-Step 'post-switch-drag-undo' 'Ctrl+Z' $firstText.body '0:00:00.87' $true $true $true $appliedPixels
    $null=Provider-Step 'post-switch-drag-redo' 'Ctrl+Y' $secondDrag.body '0:00:00.87' $true $true $true $secondDrag.pixels
    $continued=Provider-Step 'post-switch-unicode-redo' 'Ctrl+Y' $secondText.body '0:00:00.87' $true $true $false $secondText.pixels
    Provider-Session $continued.state $draft.state;Provider-UnsavedDisk $target
    Entry-Evidence 'EntryProviderPostSwitchDragUnicodeUndoRedo' $continued.tree -Image
    Entry-Picker $target -SaveAs
    $saved=Provider-Wait 'csri-save-as' {param($s,$t) !$s.document.modified -and $s.document.path -ceq $target}
    Provider-Content $saved $secondText.body '0:00:00.87';Visual-Bookmark $saved $secondText.body $secondText.body.Length $secondText.body.Length
    if(!$saved.state.document.can_undo -or $saved.state.document.can_redo -or $saved.state.document.draft -or (Visual-Pixels $saved.state) -cne $secondText.pixels) {throw 'Save As lost history, draft state or actual final CSRI pixels.'}
    $disk=Visual-File $target $secondText.body 'provider-process-a-saved' '0:00:00.87'
    $undoStates=@(
        @{id='post-drag';body=$secondDrag.body;end=$secondDrag.body.Length;pixels=$secondDrag.pixels;time='0:00:00.87'},
        @{id='timing';body=$firstText.body;end=$firstText.body.Length;pixels=$appliedPixels;time='0:00:00.87'},
        @{id='pre-unicode';body=$firstText.body;end=$firstText.body.Length;pixels=$appliedPixels},
        @{id='pre-drag';body=$firstDrag.body;end=$firstDrag.body.Length;pixels=$csriDragPixels},
        @{id='original';body=$body;end=-1;pixels=$csriInitialPixels})
    $redoStates=@($undoStates[3],$undoStates[2],$undoStates[1],$undoStates[0],@{id='saved';body=$secondText.body;end=$secondText.body.Length;pixels=$secondText.pixels;time='0:00:00.87'})
    $saved=Provider-SavedHistory $undoStates $redoStates $target $secondText.body $disk
    Provider-Content $saved $secondText.body '0:00:00.87';Provider-Session $saved.state $draft.state
    Entry-Evidence 'EntryProviderSaveAsPreservesCompleteAssAndSavedCheckpoint' $saved.tree -Image
    $pidA=$session.Process.Id;Entry-Stop
    if((Visual-ConfigBytes) -cne $appliedBytes -or (Visual-File $target $secondText.body 'provider-process-a-exit' '0:00:00.87') -cne $disk) {throw 'Normal process A exit changed the applied provider profile or saved ASS.'}
    Entry-Evidence 'EntryProviderFirstProcessExitsWithProviderAndDocumentIntact' $saved.tree
    $script:visualGeneration=$null;$script:providerRows=$null
    $null=Entry-Start 'second'
    if($session.Process.Id -eq $pidA -or (Entry-Config).Subtitle.Provider -cne $providerCsri -or (Entry-Config).Video.Renderer.Backend -cne 'opengl') {throw 'Process B did not retain the same isolated provider/backend configuration in a new process.'}
    Entry-Picker $target
    $fresh=Provider-Wait 'csri-restart' {param($s,$t) !$s.document.loading -and $s.document.path -ceq $target}
    $script:visualGeneration=$fresh.state.video.source_generation;$script:providerRows=@($fresh.state.ass.row_ids)
    Provider-Content $fresh $secondText.body '0:00:00.87';$null=Visual-Timing $fresh '0:00:00.87' '0:00:00.87'
    if($fresh.state.document.modified -or $fresh.state.document.can_undo -or $fresh.state.document.can_redo -or $fresh.state.document.draft -or
        (Visual-File $target $secondText.body 'provider-process-b-open' '0:00:00.87') -cne $disk) {throw 'Fresh process did not reopen complete saved ASS with a clean history.'}
    $freshPixels=Provider-PixelProof $fresh 'csri-restarted'
    if($freshPixels -cne $secondText.pixels) {throw 'Persisted actual CSRI provider did not redraw the saved subtitle image in process B.'}
    Entry-Evidence 'EntryProviderFreshProcessLoadsActualCsriAndCleanHistory' $fresh.tree -Image
    $thirdText=Provider-Append 'csri-restarted-unicode' $secondText.body ' Λ😀' '0:00:00.87'
    $null=Provider-Step 'csri-restarted-undo' 'Ctrl+Z' $secondText.body '0:00:00.87' $false $false $true $freshPixels
    $redo=Provider-Step 'csri-restarted-redo' 'Ctrl+Y' $thirdText.body '0:00:00.87' $true $true $false $thirdText.pixels
    Visual-Bookmark $redo $thirdText.body $thirdText.body.Length $thirdText.body.Length
    if((Visual-File $target $secondText.body 'provider-process-b-before-save' '0:00:00.87') -cne $disk) {throw 'Restarted editing or Undo/Redo wrote the saved file before Save.'}
    Entry-Key 'Ctrl+S'
    $final=Provider-Wait 'csri-restarted-save' {param($s,$t) !$s.document.modified}
    Provider-Content $final $thirdText.body '0:00:00.87';Provider-Session $final.state $fresh.state
    Visual-Bookmark $final $thirdText.body $thirdText.body.Length $thirdText.body.Length
    if(!$final.state.document.can_undo -or $final.state.document.can_redo -or $final.state.document.draft -or (Visual-Pixels $final.state) -cne $thirdText.pixels) {throw 'Process B Save did not retain its independent edit history and actual CSRI image.'}
    $finalDisk=Visual-File $target $thirdText.body 'provider-process-b-saved' '0:00:00.87'
    Entry-Evidence 'EntryProviderRestartContinuedUnicodeUndoRedoAndSave' $final.tree -Image
    Entry-Stop
    if((Visual-ConfigBytes) -cne $appliedBytes -or (Visual-File $target $thirdText.body 'provider-final-disk' '0:00:00.87') -cne $finalDisk) {throw 'Normal process B exit changed provider configuration or the final complete ASS.'}
    $result.uia_client=Stop-IsolatedDesktopUia
    Entry-Evidence 'EntryProviderBothProcessesExitWithFinalDiskAndProfileIntact' $final.tree
}
