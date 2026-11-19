if ($CharacterCounter) {
    [IO.File]::WriteAllText((Join-Path $outputPath 'character-counter-mode.txt'),'real character counter Preferences and native paint workflow')
    $header=@(Get-Content 'tests/smoke/fixtures/gacui/preferences.ass.in' | Where-Object {$_ -notmatch '^(Dialogue|Comment):'})
    if(@($header | Where-Object {$_ -ceq '[V4+ Styles]'}).Count -ne 1 -or @($header | Where-Object {$_ -ceq '[Events]'}).Count -ne 1 -or @($header | Where-Object {$_ -ceq '[Aegisub Project Garbage]'}).Count) {throw 'Independent Character Counter input header must have unique Styles/Events sections and no project-garbage section.'}
    # The pinned core ASS writer inserts its empty project-properties section
    # after Script Info and before Styles. All other nonempty header records
    # are preserved literally from the independent input fixture, not a save.
    $script:characterCounterFinalHeader=@(foreach($line in $header) {if($line -ceq '[V4+ Styles]') {'[Aegisub Project Garbage]'};$line})
    $script:characterCounterTexts=@('A{\i1}B😀\N中 z,!{\p1}m 0 0 l 9 9{\p0}','ABCDE','ABCDEF','ABCDEFGHIJKLMNOP','ABCDEFGHIJKLMNOPQRSTUVWXYZ1234','ABCDEFGHIJKLMNOPQRSTUVWXYZ12345','A B,😀!','No duration 😀')
    $script:characterCounterEnds=@('0:00:01.40','0:00:01.40','0:00:01.40','0:00:02.00','0:00:02.00','0:00:02.00','0:00:01.20','0:00:01.00')
    $script:characterCounterEvents=@(for($row=0;$row -lt 180;$row++) {"Dialogue: 0,0:00:01.00,$($script:characterCounterEnds[$row%8]),Default,Actor,0,0,0,,$($script:characterCounterTexts[$row%8])"})
    @($header)+$script:characterCounterEvents | Set-Content (Join-Path $outputPath 'input.ass') -Encoding utf8NoBOM
    $script:characterCounterEvents | Set-Content (Join-Path $outputPath 'source-events.txt') -Encoding utf8NoBOM
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    $config.Subtitle['Character Limit']=40
    $config.Subtitle.'Character Counter'['CPS Warning Threshold']=15
    $config.Subtitle.'Character Counter'['CPS Error Threshold']=30
    $config.Subtitle.'Character Counter'['Show Decimal CPS']=$false
    if(!$config.Subtitle.ContainsKey('Grid')) {$config.Subtitle.Grid=@{}}
    $config.Subtitle.Grid['Font Face']='Tahoma';$config.Subtitle.Grid['Font Size']=8
    $config | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
}
$script:characterCounterCases=@(
    'CharacterCounterNativeCorpusIntegerAndThresholdBoundaries',
    'CharacterCounterComplexMultiselectionDraftAndCaret',
    'CharacterCounterNativeControlsAndNumericBounds',
    'CharacterCounterCancelPreservesCompleteConfigAndOwner',
    'CharacterCounterLimitEqualIsClear',
    'CharacterCounterLimitExceededHasNativeWarning',
    'CharacterCounterLimitZeroDisablesAndClearsWarning',
    'CharacterCounterLimitIncreaseRecoversWithoutBodyReload',
    'CharacterCounterDecimalRefreshesExistingNativeRows',
    'CharacterCounterWarningEqualityAndFractionalGradient',
    'CharacterCounterErrorEqualityUsesFullNativeError',
    'CharacterCounterReversedThresholdsRemainAllowed',
    'CharacterCounterWhitespaceFlagRefreshesBothConsumers',
    'CharacterCounterPunctuationFlagRefreshesBothConsumers',
    'CharacterCounterBothFlagsCountRenderedUnicodeNotOverrides',
    'CharacterCounterNewScrolledRowsUseCurrentOptions',
    'CharacterCounterOKCommitsWithoutDraftLoss',
    'CharacterCounterOnlyOwnedConfigKeysChange',
    'CharacterCounterRestoreNoRetainsPendingForm',
    'CharacterCounterRestoreYesPersistsDefaultsAndScope',
    'CharacterCounterRestoreThenCancelKeepsLiveDefaults',
    'CharacterCounterFirstExitPreservesCompleteASS',
    'CharacterCounterRestartLoadsPersistedOptionsAndNativeConsumers',
    'CharacterCounterFinalASSAndTwoNormalExits'
)
function CharacterCounter-Case([string] $Id,$State) {
    if($Id -cnotin $script:characterCounterCases -or $Id -cin $result.case_ids) {throw 'Character Counter case is unplanned or duplicated.'}
    $result.case_ids+=@($Id);$result.case_count=$result.case_ids.Count
    Preferences-Evidence $Id $State
}
function CharacterCounter-Owner($State) {
    foreach($name in @('source','events','source_events','revision','committed_revision','modified','can_undo','can_redo','draft','owner_fields','time_fields','body_caret','selection','active','anchor','grid','styles','attachments','event_times','script_info','script_info_entries','project_references')) {
        if($name -cnotin $State.PSObject.Properties.Name) {throw "Required Character Counter owner field '$name' is missing."}
    }
    if($null -eq $State.grid -or $State.styles -isnot [array] -or $State.attachments -isnot [array] -or $State.script_info_entries -isnot [array]) {throw 'Character Counter owner grid and complete array-valued styles, attachments and script-info entries must be explicitly observed.'}
    foreach($name in @('document_ids','selected','columns','manual_columns')) {
        if($name -cnotin $State.grid.PSObject.Properties.Name) {throw "Required Character Counter native grid field '$name' is missing."}
    }
    Grid-Columns $State
    $snapshot=(Backup-Snapshot $State) | ConvertFrom-Json -AsHashtable
    $snapshot.manual_columns=@($State.grid.manual_columns)
    # CPS content is remeasured and Text receives the remaining width.
    foreach($name in 'CPS','Text') {
        $column=[Array]::IndexOf($State.grid.header_titles,$name)
        if(!$State.grid.manual_columns[$column]) {$snapshot.columns[$column]=$null}
    }
    return [ordered]@{snapshot=($snapshot | ConvertTo-Json -Depth 30 -Compress);committed_revision=$State.committed_revision;styles=$State.styles;attachments=$State.attachments;event_times=$State.event_times;script_info=$State.script_info;script_info_entries=$State.script_info_entries;project_references=$State.project_references} | ConvertTo-Json -Depth 40 -Compress
}
function CharacterCounter-Unchanged($State) {
    $actual=CharacterCounter-Owner $State
    if($actual -cne $script:characterCounterOwner) {
        [ordered]@{expected=($script:characterCounterOwner | ConvertFrom-Json);actual=($actual | ConvertFrom-Json)} | ConvertTo-Json -Depth 45 | Set-Content (Join-Path $outputPath 'character-counter-owner-failure.json') -Encoding utf8NoBOM
        throw 'Character Counter Preferences changed complete ASS, styles, attachments, history, revisions, selection, IDs, metadata draft or UTF16 caret.'
    }
}
function CharacterCounter-Scope([string] $Raw) {
    $config=$Raw | ConvertFrom-Json -AsHashtable
    $null=$config.Subtitle.Remove('Character Limit')
    foreach($key in @('CPS Warning Threshold','CPS Error Threshold','Show Decimal CPS','Ignore Whitespace','Ignore Punctuation')) {$null=$config.Subtitle.'Character Counter'.Remove($key)}
    return $config | ConvertTo-Json -Depth 100 -Compress
}
function CharacterCounter-Options($State,[int] $Limit,[int] $Warning,[int] $Error,[bool] $Decimal,[bool] $Whitespace=$true,[bool] $Punctuation=$true) {
    foreach($pair in @(@('character_limit',$Limit),@('cps_warning_threshold',$Warning),@('cps_error_threshold',$Error))) {
        if($null -eq $State.options.($pair[0]) -or $State.options.($pair[0]) -ne $pair[1]) {throw "Live Character Counter $($pair[0]) differs from an independent integer literal."}
    }
    if($State.options.show_decimal_cps -isnot [bool] -or $State.options.show_decimal_cps -ne $Decimal -or $State.options.flags[4] -ne $Whitespace -or $State.options.flags[5] -ne $Punctuation) {throw 'Live Character Counter bool options differ or are missing.'}
    $config=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) | ConvertFrom-Json -AsHashtable
    $counter=$config.Subtitle.'Character Counter'
    if($config.Subtitle['Character Limit'] -ne $Limit -or $counter['CPS Warning Threshold'] -ne $Warning -or $counter['CPS Error Threshold'] -ne $Error -or $counter['Show Decimal CPS'] -isnot [bool] -or $counter['Show Decimal CPS'] -ne $Decimal -or $counter['Ignore Whitespace'] -ne $Whitespace -or $counter['Ignore Punctuation'] -ne $Punctuation) {throw 'Immediately persisted Character Counter values differ from independent literals.'}
}
function CharacterCounter-Page {
    $s=Wait-State {param($s) $s.geometry_ready}
    if(!$s.open) {$null=Open-Preferences}
    Click 'page:interface'
    return Ensure-Target 'characterLimit'
}
function CharacterCounter-Form([int] $Limit,[int] $Warning,[int] $Error,[bool] $Decimal,[bool] $Whitespace=$true,[bool] $Punctuation=$true) {
    $s=CharacterCounter-Page
    foreach($entry in @(@('characterLimit','character_limit',$Limit),@('cpsWarningThreshold','cps_warning_threshold',$Warning),@('cpsErrorThreshold','cps_error_threshold',$Error))) {
        if([string]$s.fields.($entry[1]).text -cne [string]$entry[2]) {
            Text $entry[0] ([string]$entry[2])
            $s=Wait-State {param($s) [string]$s.fields.($entry[1]).text -ceq [string]$entry[2]}
        }
    }
    if($s.fields.show_decimal_cps -ne $Decimal) {Click 'showDecimalCps';$s=Wait-State {param($s) $s.fields.show_decimal_cps -eq $Decimal}}
    if($s.fields.ignoreWhitespace -ne $Whitespace) {Click 'ignoreWhitespace';$s=Wait-State {param($s) $s.fields.ignoreWhitespace -eq $Whitespace}}
    if($s.fields.ignorePunctuation -ne $Punctuation) {Click 'ignorePunctuation';$s=Wait-State {param($s) $s.fields.ignorePunctuation -eq $Punctuation}}
    return $s
}
function CharacterCounter-Apply([int] $Limit,[int] $Warning,[int] $Error,[bool] $Decimal,[bool] $Whitespace=$true,[bool] $Punctuation=$true,[switch] $OK) {
    $s=CharacterCounter-Form $Limit $Warning $Error $Decimal $Whitespace $Punctuation
    if($OK) {Click 'accept';$s=Wait-State {param($s) !$s.open -and $s.options.character_limit -eq $Limit -and $s.options.cps_warning_threshold -eq $Warning -and $s.options.cps_error_threshold -eq $Error -and $s.options.show_decimal_cps -eq $Decimal}}
    else {Click 'apply';$null=Wait-State {param($s) !$s.fields.apply_enabled -and $s.options.character_limit -eq $Limit -and $s.options.cps_warning_threshold -eq $Warning -and $s.options.cps_error_threshold -eq $Error -and $s.options.show_decimal_cps -eq $Decimal};Click 'cancel';$s=Wait-State {param($s) !$s.open}}
    CharacterCounter-Options $s $Limit $Warning $Error $Decimal $Whitespace $Punctuation
    CharacterCounter-Unchanged $s
    return $s
}
# These are independent corpus counts, not a reimplementation of the production
# tokenizer/Unicode counter. Pattern 0 contains overrides, a hard line break,
# a supplementary-plane grapheme, CJK, whitespace, punctuation and ASS drawing
# commands. The drawing must not enter either count.
function CharacterCounter-Count([int] $Pattern,[bool] $Whitespace,[bool] $Punctuation) {
    if($Pattern -eq 0) {return 5+$(if($Whitespace){0}else{1})+$(if($Punctuation){0}else{2})}
    if($Pattern -eq 6) {return 3+$(if($Whitespace){0}else{1})+$(if($Punctuation){0}else{2})}
    if($Pattern -eq 7) {return 11+$(if($Whitespace){0}else{2})}
    return @(5,5,6,16,30,31,3)[$Pattern]
}
function CharacterCounter-Max([bool] $Whitespace,[bool] $Punctuation) {
    return [Math]::Max(3,2+$(if($Whitespace){0}else{1})+$(if($Punctuation){0}else{2}))
}
function CharacterCounter-Cps([int] $Row,[bool] $Decimal,[bool] $Whitespace,[bool] $Punctuation) {
    if($Row%8 -eq 7) {return -1.0}
    $duration=@(400,400,400,1000,1000,1000,200,0)[$Row%8]
    $pattern=if($Row -eq 1 -and $script:characterCounterEditedSelection) {0} else {$Row%8}
    $value=(CharacterCounter-Count $pattern $Whitespace $Punctuation)*1000.0/$duration
    if(!$Decimal) {$value=[Math]::Floor($value)}
    return $value
}
function CharacterCounter-Grid($State,[int] $Warning,[int] $Error,[bool] $Decimal,[bool] $Whitespace=$true,[bool] $Punctuation=$true,$Previous=$null) {
    $seen=@{}
    foreach($row in $State.grid.rows) {
        $cps=CharacterCounter-Cps $row.row $Decimal $Whitespace $Punctuation
        $text=if($cps -lt 0) {''} elseif($Decimal) {$cps.ToString('F1',[Globalization.CultureInfo]::InvariantCulture)} else {[string][int]$cps}
        if($row.cps_text -cne $text) {throw "Native row $($row.row) CPS text '$($row.cps_text)' differs from independent '$text'."}
        if($Previous) {
            $old=@($Previous.grid.rows | Where-Object row -eq $row.row)
            if($old.Count -ne 1 -or !$row.native_id -or $row.native_id -ne $old[0].native_id) {throw 'Option-only refresh rebuilt existing native row identities.'}
        }
        $seen[[int]($row.row%8)]=$true
    }
    if($State.grid.rows.Count -lt 5) {throw 'Character Counter requires representative realized native grid rows.'}
    if($Previous -and ($State.grid.position -ne $Previous.grid.position -or $State.grid.first -ne $Previous.grid.first -or $State.grid.page -ne $Previous.grid.page)) {throw 'Option-only refresh moved the native grid viewport.'}
}
function CharacterCounter-Capture($State,[string] $Id) {
    $before=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    $done=$before.captureDone;$triggers=$before.capture_native.triggers;$keyUps=$before.capture_native.key_ups
    $title=[string]$before.targets.body.window_title
    Key 'body' 'F10'
    $s=Wait-State {param($s) $s.captureDone -eq ($done+1) -and $s.capture_native.triggers -eq ($triggers+1) -and $s.capture_native.key_ups -gt $keyUps -and $s.capture_native.title -ceq $title -and $s.capture_native.source -ceq 'direct2d-final-composition'}
    $path=Join-Path $outputPath ('preferences-'+$s.captureDone+'.bmp')
    Copy-Item -LiteralPath $path -Destination (Join-Path $outputPath ($Id+'.bmp'))
    $bytes=[IO.File]::ReadAllBytes($path)
    if($bytes.Length -lt 54 -or $bytes[0] -ne 66 -or $bytes[1] -ne 77 -or [BitConverter]::ToUInt16($bytes,28) -ne 32 -or [BitConverter]::ToInt32($bytes,18) -ne $s.capture_native.width -or [Math]::Abs([BitConverter]::ToInt32($bytes,22)) -ne $s.capture_native.height -or $bytes.Length -ne (54+[int64]$s.capture_native.width*$s.capture_native.height*4)) {throw 'Fresh Character Counter capture is not the complete actual renderer BGRA texture.'}
    $result.screenshots+=@([ordered]@{case=$Id;image=$Id+'.bmp';state=(Preferences-EvidenceFile $Id);source=$s.capture_native.source;width=$s.capture_native.width;height=$s.capture_native.height})
    return $s
}
function CharacterCounter-Pixels($State,[string] $Id,[int] $Limit,[int] $Warning,[int] $Error,[bool] $Decimal,[bool] $Whitespace=$true,[bool] $Punctuation=$true,[switch] $RequireCorpus) {
    Add-Type -AssemblyName System.Drawing
    $bitmap=[Drawing.Bitmap]::new((Join-Path $outputPath ($Id+'.bmp')))
    try {
        $scale=GridColor-CaptureScale $bitmap $State
        $maximum=CharacterCounter-Max $Whitespace $Punctuation
        $warningColor=@(100,35,35)
        if($State.counter -cne [string]$maximum -or ($State.counter_error_color -join ',') -cne ($warningColor -join ',')) {throw 'Actual label text or independent GacUI dark default error RGB differs.'}
        $warn=$Limit -gt 0 -and $maximum -gt $Limit
        $rgba=if($warn) {(@($warningColor)+@(255)) -join ','} else {'0,0,0,0'}
        if(($State.counter_background -join ',') -cne $rgba) {throw 'Actual character label background failed strict greater-than/zero-disabled transition.'}
        $bounds=$State.counter_bounds
        if($bounds.Count -ne 4 -or $bounds[2]-$bounds[0] -lt 5 -or $bounds[3]-$bounds[1] -lt 5) {throw 'Actual character label has no usable native paint bounds.'}
        $point=@(($bounds[0]+1),($bounds[1]+1));$pixel=GridColor-Pixel $bitmap $scale $point
        if($warn) {GridColor-PixelEqual $pixel $warningColor 'character limit warning'}
        elseif($null -eq $script:characterCounterClearPixel) {$script:characterCounterClearPixel=$pixel;if(($pixel -join ',') -ceq ($warningColor -join ',')) {throw 'Initial transparent label is already error-colored.'}}
        else {GridColor-PixelEqual $pixel $script:characterCounterClearPixel 'cleared character limit warning'}
        # The pinned DarkSkin LabelTemplate uses TextNormal (#F1F1F1), unlike
        # grid CPS glyphs whose colors are independently calculated below.
        GridColor-Glyph $bitmap $scale $bounds @(241,241,241) 'actual character-count label'
        $evidence=@([ordered]@{role='character-counter';text=$State.counter;limit=$Limit;maximum=$maximum;warning=$warn;actual=$pixel;actual_rgba=$State.counter_background})
        $patterns=@{}
        foreach($row in $State.grid.rows) {
            if($row.bounds.Count -ne 4 -or $row.bounds[1] -lt [Math]::Max($State.grid.header_bounds[3],$State.grid.viewport_bounds[1]) -or $row.bounds[3] -gt $State.grid.viewport_bounds[3]) {continue}
            $cps=CharacterCounter-Cps $row.row $Decimal $Whitespace $Punctuation
            $alpha=if($cps -gt $Warning) {[Math]::Min(($cps-$Warning+1)/([Math]::Max($Warning,$Error)-$Warning+1),1.0)} else {0.0}
            $background=if($row.selected) {@(37,79,120)} else {@(37,37,38)}
            # Every fixture row starts at 1.00, before active row 0's 1.40 end;
            # equal-start collision semantics also include zero-duration rows.
            $foreground=if($row.row -ne $State.active) {@(255,173,173)} else {@(241,241,241)}
            $expectedBackground=@(for($channel=0;$channel -lt 3;$channel++) {[int][Math]::Floor($background[$channel]+(@(255,107,107)[$channel]-$background[$channel])*$alpha)})
            $expectedForeground=$foreground;$contrast=$null
            if($alpha -gt 0) {
                $readable=GridColor-ReadableText $expectedBackground;$expectedForeground=$readable.foreground;$contrast=$readable.contrast
                if($contrast -lt 4.5) {throw 'Highlighted native CPS glyph does not meet minimum readable foreground contrast.'}
            }
            $actual=GridColor-Pixel $bitmap $scale @(($row.cps_bounds[0]+3),(($row.cps_bounds[1]+$row.cps_bounds[3])/2))
            GridColor-PixelEqual $actual $expectedBackground "row $($row.row) CPS heat background"
            if(($row.foreground -join ',') -cne ((@($foreground)+@(255)) -join ',')) {throw 'Native row foreground differs from independent overlapping fixture intervals/active selection.'}
            if($cps -lt 0) {GridColor-Blank $bitmap $scale $row.cps_bounds $background} else {GridColor-Glyph $bitmap $scale $row.cps_bounds $expectedForeground "row $($row.row) actual CPS glyph"}
            $patterns[[int]($row.row%8)]=$true
            $evidence+=@([ordered]@{role='cps';row=$row.row;text=$row.cps_text;cps=$cps;alpha=$alpha;actual_background=$actual;expected_background=$expectedBackground;expected_foreground=$expectedForeground;contrast=$contrast})
        }
        if($RequireCorpus) {foreach($pattern in 0..7) {if(!$patterns.ContainsKey([int]$pattern)) {throw "Native paint evidence omitted representative corpus pattern $pattern."}}}
        if($patterns.Count -lt 4) {throw 'Native paint evidence contains fewer than four fully visible corpus patterns.'}
        $evidence | ConvertTo-Json -Depth 10 | Set-Content (Join-Path $outputPath ($Id+'-pixels.json')) -Encoding utf8NoBOM
    } finally {$bitmap.Dispose()}
}
function CharacterCounter-Prove($State,[string] $Id,[int] $Limit,[int] $Warning,[int] $Error,[bool] $Decimal,[bool] $Whitespace=$true,[bool] $Punctuation=$true,[switch] $RequireCorpus) {
    CharacterCounter-Grid $State $Warning $Error $Decimal $Whitespace $Punctuation
    $s=CharacterCounter-Capture $State $Id
    CharacterCounter-Pixels $s $Id $Limit $Warning $Error $Decimal $Whitespace $Punctuation -RequireCorpus:$RequireCorpus
    CharacterCounter-Case $Id $s
    return $s
}
function CharacterCounter-OpenInput {
    # ResizeCommandsBarOwner queues SetWindowPos. A closed Preferences dialog's
    # geometry_ready does not fence that owner resize, especially after restart.
    # Readiness, the single native click and dialog opening share the original
    # five-second wait; never dispatch against the previous client geometry.
    $loadDispatch=@{clicked=$false}
    $inputDeadline=[Threading.CancellationTokenSource]::new(5000)
    try {
    $null=Wait-State {
        param($s)
        $inputDeadline.Token.ThrowIfCancellationRequested()
        if($s.fixture_pid -ne $session.Process.Id) {return $false}
        if($loadDispatch.clicked) {return ($s.file_open -and !$s.file_loading -and $s.targets.fileName)}
        if($s.logical_client_size.Count -ne 2 -or $s.logical_client_size[0] -ne 1360 -or $s.logical_client_size[1] -ne 1040 -or !$s.targets.load) {return $false}
        $tree=(Request 'Controls' -CancellationToken $inputDeadline.Token) | ConvertFrom-Json
        if($tree.WindowManagement -cne 'MultiWindow') {throw 'Character Counter load requires the native multi-window tree.'}
        $target=$s.targets.load
        $windows=@(@($tree.MainWindow)+@($tree.SubWindows)+@($tree.Popups) | Where-Object {$_.title -ceq $target.window_title})
        if($windows.Count -eq 0) {return $false}
        if($windows.Count -ne 1 -or !$windows[0].windowId -or !$windows[0].composition) {throw 'Character Counter load window identity is ambiguous or missing.'}
        $window=$windows[0]
        if(($window.bounds.x2-$window.bounds.x1) -ne 1360 -or ($window.bounds.y2-$window.bounds.y1) -ne 1040) {return $false}
        $pending=[Collections.Generic.Stack[object]]::new();$pending.Push($window.composition)
        $found=$false
        while($pending.Count) {
            $node=$pending.Pop();$b=$node.bounds
            if($b.x1 -eq $target.bounds.x1 -and $b.y1 -eq $target.bounds.y1 -and $b.x2 -eq $target.bounds.x2 -and $b.y2 -eq $target.bounds.y2) {$found=$true;break}
            foreach($child in $node.children) {$pending.Push($child)}
        }
        if(!$found) {return $false}
        if($target.bounds.x2 -le $target.bounds.x1 -or $target.bounds.y2 -le $target.bounds.y1 -or $target.center[0] -lt 0 -or $target.center[0] -ge 1360 -or $target.center[1] -lt 0 -or $target.center[1] -ge 1040) {throw 'Character Counter load target has invalid client geometry.'}
        [ordered]@{fixture_pid=$s.fixture_pid;window_id=$window.windowId;logical_client=$s.logical_client_size;controls_bounds=$window.bounds;target=$target;single_click_attempt=$true} | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath ('character-counter-load-readiness-'+$s.fixture_pid+'.json')) -Encoding utf8NoBOM
        $loadDispatch.clicked=$true
        $inputDeadline.Token.ThrowIfCancellationRequested()
        $null=Request 'IO' ([string]$window.windowId) "!LeftClick:$($target.center[0]),$($target.center[1])" -CancellationToken $inputDeadline.Token
        return $false
    }
    } finally {$inputDeadline.Dispose()}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath));Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and !$s.file_open -and $s.events.Count -eq 180 -and $s.active -eq 0 -and $s.counter -ceq '3' -and $s.grid.rows.Count -ge 8}
    if(($s.events -join "`n") -cne ($script:characterCounterEvents -join "`n")) {throw 'Native File-Open did not load all 180 independent ASS corpus events.'}
    return $s
}
function CharacterCounter-AssLines([string] $Raw) {
    if($Raw.Length -gt 0 -and $Raw[0] -eq [char]0xFEFF) {$Raw=$Raw.Substring(1)}
    # Only BOM, line endings and truly empty lines are normalized. Whitespace
    # and every other nonempty record, including unknown sections, are strict.
    return ,@($Raw -split '\r\n|\n|\r' | Where-Object {$_.Length -ne 0})
}
function CharacterCounter-Finish([string] $Directory) {
    $expectedFinal=@($script:characterCounterFinalHeader)+$script:characterCounterEvents
    $expectedFinal | Set-Content (Join-Path $outputPath 'expected-final.ass') -Encoding utf8NoBOM
    Click 'finish'
    if($session.WaitForExit(5000) -ne 0) {throw 'Character Counter fixture did not exit normally within five seconds.'}
    $report=[IO.File]::ReadAllText((Join-Path $outputPath 'fixture-result.txt'))
    if(!$report.StartsWith('STATUS passed') -or $report -notmatch 'normal_exit=true') {throw 'Character Counter fixture report did not prove successful normal shutdown.'}
    $events=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($events -join "`n") -cne ($script:characterCounterEvents -join "`n")) {throw 'Final saved ASS differs from the complete independent event oracle.'}
    $expectedLines=CharacterCounter-AssLines ([IO.File]::ReadAllText((Join-Path $outputPath 'expected-final.ass')))
    $actualLines=CharacterCounter-AssLines ([IO.File]::ReadAllText((Join-Path $outputPath 'final.ass')))
    if($actualLines.Count -ne $expectedLines.Count -or ($actualLines -join "`n") -cne ($expectedLines -join "`n")) {throw 'Complete final ASS differs from the independent input-header plus literal empty project section and current 180-event oracle.'}
    $null=New-Item -ItemType Directory -Path (Join-Path $outputPath $Directory) -Force
    foreach($name in @('fixture-result.txt','final.ass','expected-final.ass')) {Copy-Item -LiteralPath (Join-Path $outputPath $name) -Destination (Join-Path $outputPath "$Directory/$name")}
}
function Run-CharacterCounter {
    $result.case_ids=@();$result.case_count=0;$result.expected_case_count=$script:characterCounterCases.Count;$result.screenshots=@()
    $script:characterCounterClearPixel=$null
    $script:characterCounterEditedSelection=$false
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    $session.ResizeCommandsBarOwner(1360,1040,[string]$s.targets.body.window_title)
    $s=CharacterCounter-OpenInput
    CharacterCounter-Options $s 40 15 30 $false
    $s=CharacterCounter-Prove $s 'CharacterCounterNativeCorpusIntegerAndThresholdBoundaries' 40 15 30 $false -RequireCorpus
    Click 'grid';Key 'grid' 'Home';Key 'grid' 'Shift+Down'
    $null=Wait-State {param($s) ($s.grid.selected -join ',') -ceq '0,1'}
    # Select row 0 without losing the multiselection, then create genuine body
    # history plus separate uncommitted timing/metadata and a UTF16 selection.
    Key 'grid' 'Ctrl+Up'
    $s=Wait-State {param($s) $s.active -eq 0 -and ($s.grid.selected -join ',') -ceq '0,1'}
    $body='C'+$script:characterCounterTexts[0].Substring(1)
    # Replace one ordinary character through the native editor. Typing an
    # entire override block would trigger brace completion and separate edits.
    Click 'body';Key 'body' @('Ctrl+Home','Shift+Right')
    $null=Wait-State {param($s) $s.focus.body -and ($s.body_caret -join ',') -ceq '0,0,0,1'}
    $target=Resolve-Target 'body'
    $null=Request 'IO' $target.id '!Type:C'
    $s=Wait-State {param($s) $s.modified -and $s.can_undo -and $s.owner_fields.body -ceq $body}
    # UpdateBody uses the real multiselection consumer: both selected rows are
    # edited, while the remaining 178 corpus events must remain untouched.
    foreach($row in @(0,1)) {$fields=$script:characterCounterEvents[$row] -split ',',10;$fields[9]=$body;$script:characterCounterEvents[$row]=$fields -join ','}
    $script:characterCounterEditedSelection=$true
    $script:characterCounterEvents | Set-Content (Join-Path $outputPath 'final-expected-events.txt') -Encoding utf8NoBOM
    Text 'start' '0:00:01.37';Text 'actor' 'Pending Ω😀';Text 'effect' 'Pending é';Text 'margin' 'oops'
    Click 'body';Key 'body' 'Ctrl+Home';Key 'body' 'Shift+Right';Key 'body' 'Shift+Right'
    $s=Wait-State {param($s) $s.draft -and ($s.body_caret -join ',') -ceq '0,0,0,2'}
    $script:characterCounterOwner=CharacterCounter-Owner $s
    CharacterCounter-Case 'CharacterCounterComplexMultiselectionDraftAndCaret' $s
    $store=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $s=CharacterCounter-Page
    foreach($name in @('characterLimit','cpsWarningThreshold','cpsErrorThreshold','showDecimalCps')) {
        $preview=@($s.previews | Where-Object name -ceq $name)
        if($preview.Count -ne 1 -or !$preview[0].enabled) {throw 'One of the four actual Character Counter controls is not enabled.'}
    }
    foreach($entry in @(@('characterLimit','character_limit'),@('cpsWarningThreshold','cps_warning_threshold'),@('cpsErrorThreshold','cps_error_threshold'))) {
        $id=$entry[0];$field=$entry[1]
        $null=Ensure-Target ($id+'Up');$null=Ensure-Target ($id+'Down')
        if($s.fields.$field.minimum -ne 0 -or $s.fields.$field.maximum -ne 1000 -or $s.fields.$field.step -ne 1 -or !$s.fields.$field.valid) {throw 'Native Character Counter spinner contract is not integer 0..1000, step one.'}
        Text $id '1001';$null=Wait-State {param($s) !$s.fields.$field.valid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
        Text $id '-1';$null=Wait-State {param($s) !$s.fields.$field.valid -and !$s.fields.apply_enabled -and !$s.fields.accept_enabled}
        Text $id '1000';$null=Wait-State {param($s) [string]$s.fields.$field.text -ceq '1000' -and $s.fields.$field.valid -and !$s.fields.$field.up -and $s.fields.$field.down}
        Click ($id+'Up');$null=Wait-State {param($s) [string]$s.fields.$field.text -ceq '1000'}
        Text $id '0';$null=Wait-State {param($s) [string]$s.fields.$field.text -ceq '0' -and $s.fields.$field.valid -and !$s.fields.$field.down -and $s.fields.$field.up}
        Click ($id+'Down');$null=Wait-State {param($s) [string]$s.fields.$field.text -ceq '0'}
    }
    $s=Wait-State {param($s) $s.open -and $s.fields.apply_enabled}
    CharacterCounter-Unchanged $s;CharacterCounter-Options $s 40 15 30 $false
    CharacterCounter-Case 'CharacterCounterNativeControlsAndNumericBounds' $s
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    CharacterCounter-Unchanged $s
    if([IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json')) -cne $store) {throw 'Cancelled numeric form changed complete configuration bytes.'}
    CharacterCounter-Case 'CharacterCounterCancelPreservesCompleteConfigAndOwner' $s
    $s=CharacterCounter-Apply 3 15 30 $false
    $s=CharacterCounter-Prove $s 'CharacterCounterLimitEqualIsClear' 3 15 30 $false
    $s=CharacterCounter-Apply 2 15 30 $false
    $s=CharacterCounter-Prove $s 'CharacterCounterLimitExceededHasNativeWarning' 2 15 30 $false
    $s=CharacterCounter-Apply 0 15 30 $false
    $s=CharacterCounter-Prove $s 'CharacterCounterLimitZeroDisablesAndClearsWarning' 0 15 30 $false
    $null=CharacterCounter-Apply 2 15 30 $false
    $s=CharacterCounter-Apply 4 15 30 $false
    $s=CharacterCounter-Prove $s 'CharacterCounterLimitIncreaseRecoversWithoutBodyReload' 4 15 30 $false
    $previous=$s;$s=CharacterCounter-Apply 4 15 30 $true
    CharacterCounter-Grid $s 15 30 $true $true $true $previous
    $s=CharacterCounter-Prove $s 'CharacterCounterDecimalRefreshesExistingNativeRows' 4 15 30 $true
    $s=CharacterCounter-Apply 4 12 16 $true
    $s=CharacterCounter-Prove $s 'CharacterCounterWarningEqualityAndFractionalGradient' 4 12 16 $true
    $s=CharacterCounter-Apply 4 15 30 $true
    $s=CharacterCounter-Prove $s 'CharacterCounterErrorEqualityUsesFullNativeError' 4 15 30 $true
    $s=CharacterCounter-Apply 4 30 15 $true
    $s=CharacterCounter-Prove $s 'CharacterCounterReversedThresholdsRemainAllowed' 4 30 15 $true
    $s=CharacterCounter-Apply 4 15 30 $true $false $true
    $s=CharacterCounter-Prove $s 'CharacterCounterWhitespaceFlagRefreshesBothConsumers' 4 15 30 $true $false $true
    $s=CharacterCounter-Apply 4 15 30 $true $true $false
    $s=CharacterCounter-Prove $s 'CharacterCounterPunctuationFlagRefreshesBothConsumers' 4 15 30 $true $true $false
    $s=CharacterCounter-Apply 4 15 30 $true $false $false
    $s=CharacterCounter-Prove $s 'CharacterCounterBothFlagsCountRenderedUnicodeNotOverrides' 4 15 30 $true $false $false
    $position=$s.grid.position;Grid-Scroll 18
    $s=Wait-State {param($s) $s.grid.position -gt $position -and $s.grid.first -gt 15}
    CharacterCounter-Unchanged $s
    $s=CharacterCounter-Prove $s 'CharacterCounterNewScrolledRowsUseCurrentOptions' 4 15 30 $true $false $false
    $s=CharacterCounter-Apply 2 12 16 $true $true $true -OK
    $s=CharacterCounter-Prove $s 'CharacterCounterOKCommitsWithoutDraftLoss' 2 12 16 $true
    $applied=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    $changes=Preferences-ConfigDiff $store $applied
    $expectedPaths=@('/Subtitle/Character Limit','/Subtitle/Character Counter/CPS Warning Threshold','/Subtitle/Character Counter/CPS Error Threshold','/Subtitle/Character Counter/Show Decimal CPS')
    if($changes.Count -ne 4 -or (@($changes.path | Sort-Object) -join ',') -cne (@($expectedPaths | Sort-Object) -join ',') -or (CharacterCounter-Scope $store) -cne (CharacterCounter-Scope $applied)) {throw 'Apply/OK changed configuration outside exactly four requested keys.'}
    CharacterCounter-Case 'CharacterCounterOnlyOwnedConfigKeysChange' $s
    $null=CharacterCounter-Form 9 25 35 $false
    $s=Wait-State {param($s) $s.open -and $s.fields.apply_enabled};$generation=$s.generation
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo'
    $s=Wait-State {param($s) !$s.confirm -and $s.open}
    if($s.generation -ne $generation -or [string]$s.fields.character_limit.text -cne '9' -or [string]$s.fields.cps_warning_threshold.text -cne '25' -or [string]$s.fields.cps_error_threshold.text -cne '35' -or $s.fields.show_decimal_cps -or !$s.fields.apply_enabled) {throw 'Restore No failed to preserve the pending numeric/bool form.'}
    CharacterCounter-Unchanged $s;CharacterCounter-Options $s 2 12 16 $true
    CharacterCounter-Case 'CharacterCounterRestoreNoRetainsPendingForm' $s
    $beforeRestore=[IO.File]::ReadAllText((Join-Path $outputPath 'profile/user/config.json'))
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled -and [string]$s.fields.character_limit.text -ceq '40' -and [string]$s.fields.cps_warning_threshold.text -ceq '15' -and [string]$s.fields.cps_error_threshold.text -ceq '30' -and !$s.fields.show_decimal_cps}
    CharacterCounter-Unchanged $s;CharacterCounter-Options $s 40 15 30 $false
    $afterRestore=Disk-Defaults
    [IO.File]::WriteAllText((Join-Path $outputPath 'character-counter-restore-before.json'),$beforeRestore)
    [IO.File]::WriteAllText((Join-Path $outputPath 'character-counter-restore-after.json'),$afterRestore)
    if((Without-LiveOptions $beforeRestore -EditorPalette) -cne (Without-LiveOptions $afterRestore -EditorPalette)) {throw 'Restore changed non-live/unrelated persisted configuration.'}
    CharacterCounter-Case 'CharacterCounterRestoreYesPersistsDefaultsAndScope' $s
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    $s=CharacterCounter-Prove $s 'CharacterCounterRestoreThenCancelKeepsLiveDefaults' 40 15 30 $false
    # Leave nondefault values on disk so the second process proves loading,
    # not merely the coincidence of compiled defaults and saved defaults.
    $s=CharacterCounter-Apply 2 12 16 $true
    Click 'discardDraft';$s=Wait-State {param($s) !$s.draft}
    if(($s.events -join "`n") -cne ($script:characterCounterEvents -join "`n")) {throw 'Discarding metadata draft changed committed body history.'}
    $originalEvents=@(Get-Content (Join-Path $outputPath 'source-events.txt'))
    $finalEvents=@(Get-Content (Join-Path $outputPath 'final-expected-events.txt'))
    if($originalEvents.Count -ne 180 -or $finalEvents.Count -ne 180) {throw 'Undo/Redo requires both complete independent 180-event oracle artifacts.'}
    foreach($binding in @(@('edit/undo','Ctrl-Z'),@('edit/redo','Ctrl-Y'))) {
        if(@($s.hotkey_map | Where-Object {$_[0] -ceq 'Default' -and $_[1] -ceq $binding[0] -and $_[2] -ceq $binding[1]}).Count -ne 1) {throw 'Undo/Redo roundtrip requires the exact actual restored native command hotkey bindings.'}
    }
    Key 'body' 'Ctrl+Z'
    $undo=Wait-State {param($s) !$s.draft -and !$s.modified -and !$s.can_undo -and $s.can_redo -and ($s.events -join "`n") -ceq ($originalEvents -join "`n")}
    $undo | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'character-counter-undo-source-corpus.json') -Encoding utf8NoBOM
    Key 'body' 'Ctrl+Y'
    $s=Wait-State {param($s) !$s.draft -and $s.modified -and $s.can_undo -and !$s.can_redo -and ($s.events -join "`n") -ceq ($finalEvents -join "`n")}
    $s | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'character-counter-redo-final-corpus.json') -Encoding utf8NoBOM
    CharacterCounter-Finish 'first-launch'
    CharacterCounter-Case 'CharacterCounterFirstExitPreservesCompleteASS' $s
    $script:session.Dispose();$script:session=$null
    # Only this fixture's disposable publication files move; all named case
    # snapshots/BMPs remain stable, and the scenario stopwatch is never reset.
    foreach($state in Get-ChildItem -LiteralPath $outputPath -Filter 'state-*.json' -File) {Move-Item -LiteralPath $state.FullName -Destination (Join-Path $outputPath ('first-launch/'+$state.Name))}
    Copy-Item -LiteralPath (Join-Path $outputPath 'first-launch/final.ass') -Destination (Join-Path $outputPath 'input.ass')
    $script:session=[ResizeProbeDesktop]::new($executablePath,[string[]]@(),$outputPath)
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready -and !$s.loaded}
    CharacterCounter-Options $s 2 12 16 $true
    $session.ResizeCommandsBarOwner(1360,1040,[string]$s.targets.body.window_title)
    $s=CharacterCounter-OpenInput
    CharacterCounter-Options $s 2 12 16 $true
    $s=CharacterCounter-Prove $s 'CharacterCounterRestartLoadsPersistedOptionsAndNativeConsumers' 2 12 16 $true -RequireCorpus
    CharacterCounter-Finish 'second-launch'
    CharacterCounter-Case 'CharacterCounterFinalASSAndTwoNormalExits' $s
    if(($result.case_ids -join ',') -cne ($script:characterCounterCases -join ',') -or $result.assertions.Count -ne $script:characterCounterCases.Count) {throw 'Character Counter report omitted or reordered planned cases.'}
    $result.native_fixture_launches=2;$result.normal_exits=2;$result.normal_exit=$true;$result.status='passed'
}
