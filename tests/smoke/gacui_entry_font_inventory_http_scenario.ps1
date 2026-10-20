. (Join-Path $PSScriptRoot 'gacui_entry_tools_workflow_http_scenario.ps1')

$script:inventoryFamily='Aegisub GDI Variant Fixture'
$script:inventoryLoadCount=0
$script:inventoryRemoveCount=0

function Inventory-FontResource($Sample,[bool]$Loaded) {
    $f=$Sample.state.font_resource
    if(!$f -or $f.loaded -isnot [bool] -or $f.loaded -ne $Loaded -or
        $f.load_count -ne $inventoryLoadCount -or $f.remove_count -ne $inventoryRemoveCount) {throw 'Private font resource receipt does not match the exact successful owned add/remove operations.'}
}
function Inventory-FontAction([ValidateSet('font-add','font-remove')][string]$Action) {
    Check-Process
    $main=Entry-Window (Entry-Tree);$script:toolsSequence++
    Entry-SubmitWorkflowObservation $toolsSequence $main.windowId -FontAction $Action
    $path=Join-Path $outputPath 'profile/artifacts/workflow.result'
    do {
        Check-Process;$tree=Entry-Tree
        if(Test-Path -LiteralPath $path) {
            $s=(Entry-ReadWorkflowObservation $path)|ConvertFrom-Json -Depth 100
            if($s.sequence -ne $toolsSequence -or !$s.success -or $s.error -or !$s.grid -or !$s.tools -or
                $s.process_id -ne $session.Process.Id -or $s.window_id -cne $main.windowId -or $s.hwnd -ne $session.ValidateEntryWindow($main.windowId)) {throw 'Private font mutation has no fresh current-process native-owner workflow receipt.'}
            if($Action -ceq 'font-add') {$script:inventoryLoadCount++} else {$script:inventoryRemoveCount++}
            $sample=[pscustomobject]@{state=$s;tree=$tree}
            Inventory-FontResource $sample ($Action -ceq 'font-add')
            $s|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ("font-inventory-$toolsSequence-$Action.json")) -Encoding utf8NoBOM
            return $sample
        }
        Start-Sleep -Milliseconds 40
    } while($true)
}
function Inventory-Document($Sample) {
    Tools-Content $Sample $inventoryEvents $inventoryBaseline
    if($Sample.state.document.path -cne $inventoryDocument -or $Sample.state.document.modified -or
        $Sample.state.document.can_undo -or $Sample.state.document.can_redo -or $Sample.state.tools.query.open -or $Sample.state.tools.report.open) {throw 'Read-only inventory work changed the independently owned active document, clean history, or other tool state.'}
    foreach($pair in @(@($inventorySource,$inventorySourceBytes),@($inventoryDocument,$inventoryDocumentBytes))) {
        if([Convert]::ToBase64String([IO.File]::ReadAllBytes($pair[0])) -cne $pair[1]) {throw 'Font inventory or native catalog mutation changed independent saved subtitle bytes.'}
    }
}
function Inventory-Row($Sample,[string]$Family) {
    $rows=@($Sample.state.tools.inventory.result.fonts|Where-Object {($_.ass_names -join ',') -ceq $Family})
    if($rows.Count -ne 1) {throw ('The actual inventory must contain exactly one independently requested family: '+$Family)}
    return $rows[0]
}
function Inventory-Check($Sample,[string]$Source,[bool]$Registered,[int]$Threshold=1,[string[]]$Files=@(),[int]$PrivatePerFile=2) {
    Inventory-Document $Sample;Inventory-FontResource $Sample $Registered
    if(!$Files.Count) {$Files=@($Source)}
    $i=$Sample.state.tools.inventory;$r=$i.result
    foreach($field in 'generation','published_generation','scan_count','catalog_generation','snapshot_catalog_generation') {
        if(($i.$field -isnot [int] -and $i.$field -isnot [long]) -or $i.$field -lt 0) {throw ('Inventory omitted an actual nonnegative publication identity: '+$field)}
    }
    if(!$i.open -or $i.busy -or !$i.can_copy -or $i.published_generation -ne $i.generation -or $i.snapshot_catalog_generation -ne $i.catalog_generation -or
        $i.source_text -cne $Source -or !$r -or !$r.complete -or $r.result -ne 0 -or $r.matcher -cne 'platform' -or $r.provider -cne 'gdi-dwrite' -or
        $r.low_frequency_threshold -ne $Threshold -or $r.fonts.Count -ne 2 -or $r.files.Count -ne $Files.Count -or $r.inputs.Count -ne 1 -or $r.inputs[0].path -cne $Source -or
        @($r.files|Where-Object status -CNE 'ok').Count -or (@($r.files.input|Sort-Object -CaseSensitive) -join "`n") -cne (@($Files|Sort-Object -CaseSensitive) -join "`n")) {throw 'Font inventory is not exactly the complete current source/request/catalog publication.'}
    foreach($entry in @(@('Arial',1),@($inventoryFamily,$PrivatePerFile))) {
        $row=Inventory-Row $Sample $entry[0];$count=[int]$entry[1]*$Files.Count;$low=$Threshold -gt 0 -and $count -lt $Threshold
        $isPrivate=$entry[0] -ceq $inventoryFamily;$missing=$isPrivate -and !$Registered
        $codes=@($(if($missing){'missing_font'}elseif($isPrivate){'missing_glyphs'}),$(if($low){'low_usage'}))|Where-Object {$null -ne $_}
        $displayState=if($missing){'missing_font'}elseif($isPrivate){'missing_glyphs'}elseif($low){'low_usage'}else{'normal'}
        if($row.usage_count -ne $count -or $row.missing_font -isnot [bool] -or $row.missing_font -ne $missing -or $row.is_low_usage -ne $low -or
            $row.display_state -cne $displayState -or ($row.reasons.code -join ',') -cne ($codes -join ',') -or $row.warnings.Count -ne 0 -or $row.sources.Count -ne $Files.Count) {throw ('Resolved/missing/glyph/count/complete-reason oracle failed for '+$entry[0])}
        foreach($file in $Files) {
            $sourceRows=@($row.sources|Where-Object input -CEQ $file)
            if($sourceRows.Count -ne 1 -or $sourceRows[0].usage_count -ne $entry[1]) {throw 'Per-file interval usage count included an unused, comment, empty or drawing-only font.'}
        }
        if($missing) {
            if($null -ne $row.missing_codepoints -or $null -ne $row.localized_name -or $null -ne $row.english_name -or $row.display_name -cne $inventoryFamily) {throw 'An unresolved family fabricated known glyph coverage or installed family metadata.'}
        } else {
            $expectedCodepoints=if($isPrivate){'66'}else{''}
            if($null -eq $row.missing_codepoints -or ($row.missing_codepoints -join ',') -cne $expectedCodepoints -or
                ($null -ne $row.localized_name -and $row.localized_name -cne $entry[0]) -or $row.english_name -cne $entry[0] -or
                $row.display_name -cne ($entry[0]+'<'+$entry[0]+'>') -or $row.requests.Count -ne $Files.Count) {throw 'Installed font metadata or known deduplicated cmap coverage differs from the independent Arial/CC0 fixture oracle.'}
            foreach($request in $row.requests) {
                if($request.input -cnotin $Files -or $request.ass_name -cne $entry[0] -or $request.effective_weight -ne 400 -or $request.italic -or
                    $request.matched_name -cne $entry[0] -or [string]::IsNullOrWhiteSpace($request.matched_full_name) -or
                    $request.matched_weight -ne 400 -or $request.matched_bold -or $request.matched_italic -or $request.memory_only -isnot [bool] -or
                    (!$request.memory_only -and !$request.paths.Count)) {throw 'The real regular font request lacks correct matched identity, weight, style, or physical/memory provenance.'}
                if($isPrivate) {
                    if($request.matched_full_name -cne $inventoryFamily) {throw 'Private registered font resolved to a fallback or another face, not the CC0 regular fixture.'}
                    foreach($fontPath in $request.paths) {if([IO.Path]::GetFullPath($fontPath) -cne [IO.Path]::GetFullPath((Join-Path $outputPath 'profile/artifacts/font-catalog/regular.ttf'))) {throw 'Private font physical provenance is not the owned fixture registration.'}}
                }
            }
        }
    }
}
function Inventory-Notify($Sample,[switch]$Main) {
    $hwnd=if($Main){$Sample.state.hwnd}else{$Sample.state.tools.inventory.hwnd}
    if(!$Main) {$null=Tools-Native $Sample (Entry-Window $Sample.tree '字体使用清单') $hwnd}
    $session.NotifyFontChangeOwnedWindow([long]$hwnd)
    [ordered]@{workflow_sequence=$Sample.state.sequence;process_id=$Sample.state.process_id;hwnd=$hwnd;message='WM_FONTCHANGE';scope='owned-window-only';loaded=$Sample.state.font_resource.loaded;catalog_generation=$Sample.state.tools.inventory.catalog_generation}|ConvertTo-Json -Compress|Add-Content (Join-Path $outputPath 'font-inventory-native-notifications.jsonl') -Encoding utf8NoBOM
}
function Inventory-Fresh($Before,[string]$Id,[string]$Source,[bool]$Registered,[int]$Threshold=1,[string[]]$Files=@(),[int]$PrivatePerFile=2) {
    $sample=Tools-Wait $Id {
        param($s)
        $i=$s.tools.inventory
        if($i.catalog_generation -gt $Before.state.tools.inventory.catalog_generation -and $i.can_copy -and $i.snapshot_catalog_generation -ne $i.catalog_generation) {throw 'A stale catalog snapshot became copyable during native font invalidation.'}
        return $i.open -and !$i.busy -and $i.can_copy -and $i.generation -gt $Before.state.tools.inventory.generation -and
            $i.scan_count -gt $Before.state.tools.inventory.scan_count -and $i.catalog_generation -gt $Before.state.tools.inventory.catalog_generation -and
            $i.published_generation -eq $i.generation -and $i.snapshot_catalog_generation -eq $i.catalog_generation
    }
    Inventory-Check $sample $Source $Registered $Threshold $Files $PrivatePerFile
    return $sample
}
function Inventory-Chinese($Sample) {
    $i=$Sample.state.tools.inventory;$arial=Inventory-Row $Sample 'Arial';$private=Inventory-Row $Sample $inventoryFamily
    $expectedSummaries=@{$arial.display_name='1 次 · 低频';$private.display_name='2 次 · 缺字'}
    foreach($field in $i.fields) {
        if(!$expectedSummaries.ContainsKey($field.name.text) -or $field.summary.text -cne $expectedSummaries[$field.name.text]) {throw ('Chinese row count/status must be complete, without English suffixes: '+$field.summary.text)}
    }
    if($i.fields.Count -ne 2 -or $i.status_text -cne '') {throw 'Ready Chinese inventory has unexpected rows or a stale busy/error status.'}
    foreach($pair in @(@('choose','选择目录…'),@('files','选择 ASS 文件…'),@('recursive','递归子目录'),@('copyNames','复制字体名称清单'),@('copyFull','复制完整清单'),@('close','关闭'))) {
        if($i.targets.($pair[0]).text -cne $pair[1]) {throw ('Actual Chinese inventory chrome does not match its independent translation: '+$pair[0])}
    }
    $privateField=@($i.fields|Where-Object {$_.name.text -ceq $private.display_name})
    if($privateField.Count -ne 1) {throw 'Chinese private-font tooltip has no unique actual row.'}
    $expected=$private.display_name+"`n2 次`n原因：低频；缺字：B U+0042`nASS 请求名称："+$inventoryFamily+
        "`nGDI 返回/匹配名称："+$inventoryFamily+"`n匹配字体字重：400`n来源：`n"+$inventorySource+' · 行 21–22'
    $request=$private.requests[0]
    if(($request.lines -join ',') -cne '21,22') {throw 'Source request lines differ from the explicit fixture text positions 21 and 22.'}
    if($request.paths.Count) {$expected+="`n匹配文件："+($request.paths -join '；')}
    if($privateField[0].name.tooltip -cne $expected -or $privateField[0].summary.tooltip -cne $expected) {throw 'Actual name/summary tooltip lost complete Chinese reasons, request/match/weight/source details or disclosed an English detail label.'}
    Entry-ClickTarget (Tools-Target $Sample 'inventory' 'private-name-tooltip' $privateField[0].name) -Hover
    $tooltipProof=@{}
    $shown=Tools-Wait 'chinese-tooltip-actually-shown' {
        param($s)
        $tree=Entry-Tree
        $tips=@(foreach($popup in $tree.Popups) {Entry-Nodes $popup|Where-Object {(Entry-NodeText $_.node) -ceq $expected -and (Entry-Visible $_.node $_.window)}})
        if($tips.Count -gt 1) {throw 'Chinese tooltip text appeared in multiple actual popup windows.'}
        if($tips.Count -eq 1) {$tooltipProof.tree=$tree;$tooltipProof.window_id=$tips[0].window.windowId;$tooltipProof.controls_sequence=$sequence}
        return $tips.Count -eq 1
    }
    $tooltipProof.tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'font-inventory-visible-tooltip-controls.json') -Encoding utf8NoBOM
    [ordered]@{workflow_sequence=$shown.state.sequence;controls_sequence=$tooltipProof.controls_sequence;window_id=$tooltipProof.window_id;actual_visible_text=$expected}|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath 'font-inventory-visible-tooltip.json') -Encoding utf8NoBOM
    [ordered]@{workflow_sequence=$shown.state.sequence;expected=$expected;actual_name_tooltip=$privateField[0].name.tooltip;actual_summary_tooltip=$privateField[0].summary.tooltip;source_lines=@(21,22);required_missing_codepoints=@(66);known_present_codepoints=@(32,65)}|ConvertTo-Json -Depth 7|Set-Content (Join-Path $outputPath 'font-inventory-chinese-tooltip-oracle.json') -Encoding utf8NoBOM
    return $shown
}
function Entry-Scenario {
    $config=@{App=@{Language='zh_CN';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Tool=@{'Font Usage Inventory'=@{Recursive=$false;'Low Frequency Threshold'=1}};Subtitle=@{Grid=@{'Hide Overrides'=0;'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'edit/undo'=@('Ctrl-Z');'edit/redo'=@('Ctrl-Y')}}|ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/entry-font-inventory.ass.in'))
    $sourceEvents=@($template -split '\r?\n'|Where-Object {$_ -match '^(Dialogue|Comment):'})
    $header=(@($template -split '\r?\n'|Where-Object {$_ -notmatch '^(Dialogue|Comment):'}) -join "`n").TrimEnd()
    $directory=Join-Path $outputPath 'font inventory sources 字体';$null=New-Item -ItemType Directory -Path $directory
    $script:inventorySource=Join-Path $directory 'font inventory source.ass';$script:inventoryDocument=Join-Path $directory 'independent editor source.ass'
    [IO.File]::WriteAllText($inventorySource,$template)
    $script:inventoryEvents=@('Dialogue: 0,0:00:11.00,0:00:12.00,Default,Independent editor,7,8,9,owner,Independent ASCII editor source')
    [IO.File]::WriteAllText($inventoryDocument,$header+"`n"+($inventoryEvents -join "`n")+"`n")
    $script:inventorySourceBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($inventorySource));$script:inventoryDocumentBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($inventoryDocument))
    $busyDirectory=Join-Path $directory 'busy catalog sources';$null=New-Item -ItemType Directory -Path $busyDirectory
    $corpus=[Text.StringBuilder]::new();$null=$corpus.Append($header).Append("`n")
    $null=$corpus.Append($sourceEvents[0]).Append("`n")
    $busyBody=('A{\c&H00FF00&\bord2\shad1}B{\c&HFFFFFF&\bord1\pos(50,60)}B{\an7\q2}A'*4)
    for($line=0;$line -lt $toolsBusyCorpusDialogueCount;$line++) {
        $start=[TimeSpan]::FromSeconds($line+20).ToString('h\:mm\:ss\.ff',[Globalization.CultureInfo]::InvariantCulture)
        $end=[TimeSpan]::FromSeconds($line+21).ToString('h\:mm\:ss\.ff',[Globalization.CultureInfo]::InvariantCulture)
        $null=$corpus.Append('Dialogue: ').Append($line%3).Append(',').Append($start).Append(',').Append($end).Append(',Private,Corpus @EPISODE@,11,22,33,interval-').Append($line).Append(',').Append($busyBody).Append("`n")
    }
    $busyFiles=@(for($j=0;$j -lt $toolsBusyCorpusFileCount;$j++) {$file=Join-Path $busyDirectory ('catalog '+$j.ToString('D2')+'.ass');[IO.File]::WriteAllText($file,$corpus.ToString().Replace('@EPISODE@',$j.ToString('D2')));$file})
    [ordered]@{fixture='tests/fixtures/gdi-fonts/regular.ttf';license='CC0';cmap=@(32,65);input_text='ABB';expected_missing_codepoints=@(66);private_usage_per_file=2;arial_usage_per_file=1;ignored='unused style, comment, empty, tags-only, drawing-only';busy_file_count=$toolsBusyCorpusFileCount;busy_private_intervals_per_file=$toolsBusyCorpusDialogueCount;busy_total_private_usage=$toolsBusyCorpusFileCount*$toolsBusyCorpusDialogueCount;files=$busyFiles}|ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath 'font-inventory-independent-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'font-inventory' '自动化' 'AegisubGac | 无文档';$session.Resize(1920,1080);Entry-Picker $inventoryDocument
    $initial=Tools-Wait 'independent-editor-loaded' {param($s) !$s.document.loading -and $s.document.path -ceq $inventoryDocument -and $s.ass.events.Count -eq 1 -and $s.grid.fields.body.text -ceq $inventoryEvents[0].Split(',',10)[9]}
    $script:inventoryBaseline=$initial.state.ass;$script:toolsIdentity=@{window=$initial.state.window_id;hwnd=$initial.state.hwnd;grid=$initial.state.grid.instance}
    Inventory-Document $initial;Inventory-FontResource $initial $false
    Tools-Menu '文件' '字体使用清单…';$opened=Tools-Wait 'chinese-real-entry' {param($s) $s.tools.inventory.open}
    $instance=$opened.state.tools.inventory.instance;Tools-Menu '文件' '字体使用清单…'
    $opened=Tools-Observe 'chinese-modeless-singleton'
    if(@($opened.tree.SubWindows|Where-Object title -CEQ '字体使用清单').Count -ne 1 -or $opened.state.tools.inventory.instance -cne $instance -or $opened.state.tools.inventory.result -or $opened.state.tools.inventory.can_copy) {throw 'The real Chinese File entry is not an empty-source modeless per-editor singleton.'}
    $null=Tools-Native $opened (Entry-Window $opened.tree '字体使用清单') $opened.state.tools.inventory.hwnd
    Inventory-Document $opened;Tools-Case 'EntryFontInventoryChineseEntrypointAndDocumentOwnership' $opened '字体使用清单'
    Tools-ChooseFile $inventorySource
    $absent=Tools-Wait 'installed-arial-and-absent-fixture' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.can_copy -and $s.tools.inventory.result.inputs[0].path -ceq $inventorySource}
    Inventory-Check $absent $inventorySource $false
    Tools-Case 'EntryFontInventoryInstalledArialAndAbsentPrivateFontOracle' $absent '字体使用清单'
    $added=Inventory-FontAction 'font-add';Inventory-Document $added
    if($added.state.tools.inventory.catalog_generation -ne $absent.state.tools.inventory.catalog_generation -or $added.state.tools.inventory.generation -ne $absent.state.tools.inventory.generation) {throw 'Private registration mutated the cache instead of waiting for an actual native font notification.'}
    Inventory-Notify $added
    $resolved=Inventory-Fresh $absent 'native-add-fresh-glyph-snapshot' $inventorySource $true
    Tools-Case 'EntryFontInventoryNativeAddPublishesResolvedGlyphOracle' $resolved '字体使用清单'
    $removed=Inventory-FontAction 'font-remove';Inventory-Notify $removed
    $missing=Inventory-Fresh $resolved 'native-remove-fresh-missing-snapshot' $inventorySource $false
    Tools-Case 'EntryFontInventoryNativeRemoveRetiresResolvedCatalogSnapshot' $missing '字体使用清单'
    foreach($transition in @(@('font-add',$true,'EntryFontInventoryClosedAddReopenRefreshesCatalog'),@('font-remove',$false,'EntryFontInventoryClosedRemoveReopenRefreshesCatalog'))) {
        $before=Tools-Observe 'before-closed-catalog-change';Tools-Click 'inventory' 'close'
        $closed=Tools-Wait 'inventory-closed-before-native-change' {param($s) !$s.tools.inventory.open}
        if($closed.state.tools.inventory.can_copy) {throw 'Closed inventory exposes stale clipboard operations.'}
        $changed=Inventory-FontAction $transition[0];Inventory-Notify $changed -Main
        $closed=Tools-Observe 'native-font-change-while-closed';Inventory-Document $closed
        if($closed.state.tools.inventory.open -or $closed.state.tools.inventory.can_copy) {throw 'A real font notification reopened or enabled a closed inventory.'}
        Tools-Menu '文件' '字体使用清单…'
        $reopened=Inventory-Fresh $before 'closed-change-real-reopen-refresh' $inventorySource $transition[1]
        if($reopened.state.tools.inventory.instance -cne $instance) {throw 'Real reopen replaced the retained per-editor inventory instance.'}
        Tools-Case $transition[2] $reopened '字体使用清单'
    }
    Tools-ChooseFile $busyDirectory -Directory
    $batch=Tools-Wait 'real-directory-initial-publication' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.can_copy -and $s.tools.inventory.result.inputs[0].path -ceq $busyDirectory}
    Inventory-Check $batch $busyDirectory $false 1 $busyFiles $toolsBusyCorpusDialogueCount
    Tools-Key 'inventory' 'F5'
    $busy=Tools-Wait 'accepted-directory-refresh-busy' {
        param($s)
        $i=$s.tools.inventory
        if($i.generation -le $batch.state.tools.inventory.generation) {return $false}
        if($i.busy) {return $true}
        if($i.can_copy -and $i.published_generation -eq $i.generation) {throw 'The real bounded workload completed before its required busy catalog mutation; idle is not a substitute.'}
        return $false
    }
    if(!$busy.state.tools.inventory.busy -or $busy.state.tools.inventory.can_copy -or $busy.state.tools.inventory.source_text -cne $busyDirectory -or
        $busy.state.tools.inventory.status_text -cne '正在更新…') {throw 'The catalog mutation did not begin at a proved current-source accepted busy boundary with a Chinese updating status.'}
    $mutation=Inventory-FontAction 'font-add'
    if(!$mutation.state.tools.inventory.busy -or $mutation.state.tools.inventory.generation -ne $busy.state.tools.inventory.generation -or
        $mutation.state.tools.inventory.catalog_generation -ne $busy.state.tools.inventory.catalog_generation) {throw 'The actual private-font registration did not occur during the observed old-catalog job; idle is not a substitute.'}
    Inventory-Notify $mutation
    $fresh=Inventory-Fresh $busy 'busy-old-catalog-job-retired' $busyDirectory $true 1 $busyFiles $toolsBusyCorpusDialogueCount
    [ordered]@{busy_workflow_sequence=$busy.state.sequence;busy_generation=$busy.state.tools.inventory.generation;busy_catalog=$busy.state.tools.inventory.catalog_generation;mutation_sequence=$mutation.state.sequence;fresh_sequence=$fresh.state.sequence;fresh_generation=$fresh.state.tools.inventory.generation;fresh_catalog=$fresh.state.tools.inventory.catalog_generation;fresh_snapshot_catalog=$fresh.state.tools.inventory.snapshot_catalog_generation;observed_busy=$busy.state.tools.inventory.busy;copy_while_busy=$busy.state.tools.inventory.can_copy}|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath 'font-inventory-busy-catalog-retirement.json') -Encoding utf8NoBOM
    Tools-Case 'EntryFontInventoryBusyCatalogMutationRejectsOldJob' $fresh '字体使用清单'
    Tools-ChooseFile $inventorySource
    $returned=Tools-Wait 'return-original-font-source' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.can_copy -and $s.tools.inventory.result.inputs[0].path -ceq $inventorySource}
    Inventory-Check $returned $inventorySource $true
    Tools-Text 'inventory' 'threshold' '5';Tools-Key 'inventory' 'Enter'
    $chinese=Tools-Wait 'chinese-count-priority-and-reasons' {param($s) !$s.tools.inventory.busy -and $s.tools.inventory.result.low_frequency_threshold -eq 5}
    Inventory-Check $chinese $inventorySource $true 5
    $chinese=Inventory-Chinese $chinese;Inventory-Document $chinese
    Tools-Case 'EntryFontInventoryChineseCountsReasonsStatusAndTooltip' $chinese '字体使用清单'
    $private=Inventory-Row $chinese $inventoryFamily;$arial=Inventory-Row $chinese 'Arial'
    $orderedNames=@($private.display_name,$arial.display_name)|Sort-Object -CaseSensitive
    $copy=Tools-Clipboard 'inventory' 'copyNames' ($orderedNames -join "`r`n")
    $full=@(foreach($name in $orderedNames) {if($name -ceq $private.display_name){$name+"`t2 次`t缺字：B U+0042；低频"}else{$name+"`t1 次`t低频"}}) -join "`r`n"
    $copy=Tools-Clipboard 'inventory' 'copyFull' $full
    $privateIndex=@(0..($copy.state.tools.inventory.fields.Count-1)|Where-Object {$copy.state.tools.inventory.fields[$_].name.text -ceq $private.display_name})
    if($privateIndex.Count -ne 1) {throw 'Selectable Chinese summary has no unique current private-font row.'}
    $copy=Tools-Fragment $privateIndex[0] 'summary' 3 '2 次';Inventory-Check $copy $inventorySource $true 5
    Tools-Case 'EntryFontInventoryChineseClipboardAndSelectableSummary' $copy '字体使用清单'
    $removed=Inventory-FontAction 'font-remove';Inventory-Notify $removed
    $final=Inventory-Fresh $copy 'final-private-font-checked-removal' $inventorySource $false 5
    if($inventoryLoadCount -ne 3 -or $inventoryRemoveCount -ne 3) {throw 'The bounded workflow did not check all three private font registration/removal pairs.'}
    Tools-Click 'inventory' 'close';$closed=Tools-Wait 'normal-final-tool-close' {param($s) !$s.tools.inventory.open}
    Inventory-Document $closed;Inventory-FontResource $closed $false
    Entry-CaptureImage 'font-inventory-final-clean-editor' $closed.tree;Entry-Stop
    if($result.launches.Count -ne 1 -or $result.launches[0].phase -cne 'font-inventory' -or $result.launches[0].exit_code -ne 0 -or
        [Convert]::ToBase64String([IO.File]::ReadAllBytes($inventorySource)) -cne $inventorySourceBytes -or
        [Convert]::ToBase64String([IO.File]::ReadAllBytes($inventoryDocument)) -cne $inventoryDocumentBytes) {throw 'Normal exit failed or changed a saved independent subtitle source.'}
    Entry-Evidence 'EntryFontInventoryNormalExitChecksPrivateRemovalAndSources' $closed.tree
}
