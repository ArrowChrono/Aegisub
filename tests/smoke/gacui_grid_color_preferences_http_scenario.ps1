if ($GridColor) { Set-Content (Join-Path $outputPath 'grid-color-mode.txt') 'native grid color config fence' -Encoding utf8NoBOM }
function GridColor-Page {
    $s=Wait-State {param($s) $true}
    if (!$s.open) {$null=Open-Preferences}
    $null=Select-Preview 'colors' 7 'Colors'
    return Ensure-Target 'previewValue149'
}
function GridColor-Scope([string] $Raw) {
    $config=$Raw | ConvertFrom-Json -AsHashtable
    $null=$config.Colour.'Subtitle Grid'.Background.Remove('Inframe')
    return $config | ConvertTo-Json -Depth 100 -Compress
}
function GridColor-Value($State,[int[]] $Rgb) {
    if (($State.options.grid_inframe_background -join ',') -cne ($Rgb -join ',')) {throw 'Runtime grid in-frame color differs from independent RGB literal.'}
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json
    if ($config.Colour.'Subtitle Grid'.Background.Inframe -cne ('rgb('+($Rgb -join ', ')+')')) {throw 'Persisted grid in-frame color differs from independent RGB literal.'}
}
function GridColor-Stable($State,$Baseline,[int[]] $Rgb,[switch] $AllowNewRows) {
    Grid-Unchanged $State $Baseline
    if (!(Frame-OverlaysReady $State)) {throw 'Color-only refresh changed literal frame interval or selected/comment suppression.'}
    foreach ($row in $State.grid.rows) {
        $key="$($row.selected),$($row.comment)"
        if (($row.tint -join ',') -cne ((@($Rgb)+@(64)) -join ',') -or $row.comment -ne ($row.row % 8 -eq 3) -or
            $row.theme_selected -ne $row.selected -or $row.theme_focused -ne $row.background_focused -or
            $row.theme_state -ne $row.background_state -or ($row.foreground -join ',') -cne $script:frameForeground[$key]) {throw 'Color Apply changed alpha64, suppression, foreground or native selection/focus theme.'}
        if (!$AllowNewRows) {
            $old=@($Baseline.grid.rows | Where-Object row -eq $row.row)
            if ($old.Count -ne 1 -or !$row.native_id -or $row.native_id -cne $old[0].native_id) {throw 'Color-only operation rebuilt or replaced an already-realized native grid row.'}
        }
    }
    Grid-Font $State 'Tahoma' 11
    if (!$AllowNewRows -and ($State.grid.first -ne $Baseline.grid.first -or $State.grid.position -ne $Baseline.grid.position -or
        $State.grid.total -ne $Baseline.grid.total -or $State.grid.page -ne $Baseline.grid.page)) {throw 'Color-only Apply changed native viewport/scroll metrics.'}
}
function GridColor-Capture($State,[string] $Label) {
    $s=Frame-Capture $State $Label
    $s | ConvertTo-Json -Depth 16 | Set-Content (Join-Path $outputPath ($Label+'.json')) -Encoding utf8NoBOM
    return $s
}
function Run-GridColor {
    $defaults=@(255,253,234);$chosen=@(31,117,203)
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    if (!$s.options.grid_frame_highlight -or $s.video.loaded) {throw 'Independent grid-color startup requires enabled highlight and no video.'}
    GridColor-Value $s $defaults
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath));Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and $s.grid.rows.Count -gt 0};Same-Document $s $script:gridEvents
    Native-Click 'gridRow5';$null=Wait-State {param($s) $s.active -eq 5}
    Native-Click 'gridRow7' 'Left' 'ctrl';$s=Wait-State {param($s) $s.active -eq 7 -and ($s.grid.selected -join ',') -ceq '5,7'}
    $script:frameForeground=@{}
    foreach ($row in $s.grid.rows) {$script:frameForeground["$($row.selected),$($row.comment)"]=$row.foreground -join ','}
    Frame-Menu 'dummyOpen';$null=Wait-State {param($s) $s.video.dummy_open -and $s.targets.dummywidth -and $s.targets.dummywidth.bounds.x2 -gt $s.targets.dummywidth.bounds.x1}
    foreach ($entry in @(@('dummywidth','640'),@('dummyheight','360'),@('dummyfps','25'),@('dummyframes','80'))) {Text $entry[0] $entry[1]}
    $null=Wait-State {param($s) $s.dummy_fields.accept_enabled -and $s.dummy_fields.fps -ceq '25' -and $s.dummy_fields.frames -ceq '80'}
    Click 'dummyaccept';$s=Wait-State {param($s) !$s.video.dummy_open -and $s.video.loaded -and !$s.video.opening -and $s.video.provider -ceq 'Dummy' -and $s.video.frames -eq 80 -and $s.video.drawn}
    $s=Frame-Jump 10
    Text 'start' '0:00:00.43';Text 'end' '0:00:00.77';Text 'actor' 'Pending Actor Ω';Text 'effect' 'Pending Effect café';Text 'layer' '-';Text 'margin' 'oops'
    $baseline=Grid-FocusBodySelection
    if (!$baseline.draft -or $baseline.owner_fields.margin -cne 'oops' -or $baseline.owner_fields.body -cne 'Frame row 7 Ω😀') {throw 'Complex color-only invalid metadata and UTF16 draft baseline was not reached.'}
    $baseline=Grid-FocusSplitter $true $baseline
    GridColor-Stable $baseline $baseline $defaults
    $raw=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    $null=GridColor-Page;$null=AudioColors-Picker 'previewValue149' @(5,6,7) -Cancel
    $s=Wait-State {param($s) $s.open}
    if ($s.fields.apply_enabled) {throw 'Native picker Cancel dirtied Preferences.'}
    GridColor-Value $s $defaults;GridColor-Stable $s $baseline $defaults
    $null=AudioColors-Picker 'previewValue149' $chosen
    $s=Wait-State {param($s) $s.fields.apply_enabled};GridColor-Value $s $defaults;GridColor-Stable $s $baseline $defaults
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    if ((Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw) -cne $raw) {throw 'Preferences Cancel changed complete persisted configuration bytes.'}
    GridColor-Stable $s $baseline $defaults
    $before=GridColor-Capture $s 'GridColorPickerAndPreferencesCancelPreserveDefaultPixels'
    $sample=@($before.grid.rows | Where-Object overlay | Select-Object -First 1)
    if ($sample.Count -ne 1 -or !@($before.grid.rows | Where-Object {$_.selected -and !$_.overlay}).Count -or !@($before.grid.rows | Where-Object {$_.comment -and !$_.overlay}).Count) {throw 'Representative frame lacks highlighted, selected-suppressed or comment-suppressed realized rows.'}
    $sampleRow=$sample[0].row;$beforePixel=Frame-Pixel $before $sampleRow
    $fences=$s.default_config_fences;Click 'defaultConfigFence';$s=Wait-State {param($s) $s.default_config_fences -eq ($fences+1)}
    $scope=GridColor-Scope (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw)
    $tool=$s.color_options | ConvertTo-Json -Depth 8 -Compress
    $null=GridColor-Page;$null=AudioColors-Picker 'previewValue149' $chosen
    Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and ($s.options.grid_inframe_background -join ',') -ceq '31,117,203'}
    GridColor-Value $s $chosen;GridColor-Stable $s $baseline $chosen
    if (($s.color_options | ConvertTo-Json -Depth 8 -Compress) -cne $tool -or (GridColor-Scope (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw)) -cne $scope) {throw 'Color-only Apply wrote outside exactly Subtitle Grid/Background/Inframe.'}
    Click 'cancel';$s=Wait-State {param($s) !$s.open};GridColor-Stable $s $baseline $chosen
    $after=GridColor-Capture $s 'GridColorApplyUpdatesExistingRowsAndFinalComposition'
    $afterPixel=Frame-Pixel $after $sampleRow
    for ($channel=0;$channel -lt 3;$channel++) {
        $expectedDelta=($chosen[$channel]-$defaults[$channel])*64.0/255.0
        if ([Math]::Abs(($afterPixel[$channel]-$beforePixel[$channel])-$expectedDelta) -gt 2) {throw 'Fresh final-composition RGB delta does not equal independent native alpha64 blend oracle.'}
    }
    [ordered]@{row=$sampleRow;before_rgb=$beforePixel;after_rgb=$afterPixel;default_rgba=@(255,253,234,64);chosen_rgba=@(31,117,203,64)} | ConvertTo-Json | Set-Content (Join-Path $outputPath 'grid-color-pixel-contrast.json') -Encoding utf8NoBOM
    $s=GridColor-Page;GridColor-Value $s $chosen
    if ($s.fields.apply_enabled) {throw 'Reopened applied color is unexpectedly pending.'}
    $null=AudioColors-Picker 'previewValue149' @(211,73,19)
    $generation=$s.generation;$restoreRaw=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo';$s=Wait-State {param($s) !$s.confirm}
    if ($s.generation -ne $generation -or !$s.fields.apply_enabled -or (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw) -cne $restoreRaw) {throw 'Restore No discarded pending color, recreated dialog or wrote configuration.'}
    GridColor-Value $s $chosen;GridColor-Stable $s $baseline $chosen
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled -and ($s.options.grid_inframe_background -join ',') -ceq '255,253,234'}
    GridColor-Value $s $defaults;GridColor-Stable $s $baseline $defaults;Check-Readonly $s
    $raw=Disk-Defaults
    [IO.File]::WriteAllText((Join-Path $outputPath 'restore-immediate-config.json'),$raw)
    Click 'cancel';$s=Wait-State {param($s) !$s.open};GridColor-Stable $s $baseline $defaults
    $restored=GridColor-Capture $s 'GridColorRestoreYesImmediatelyRestoresDefaultComposition'
    if (((Frame-Pixel $restored $sampleRow) -join ',') -cne ($beforePixel -join ',')) {throw 'Restore Yes did not restore exact default final-composition sample RGB.'}
    Grid-Scroll 8;$s=Wait-State {param($s) $s.grid.first -ge 10 -and (Frame-OverlaysReady $s)}
    GridColor-Stable $s $baseline $defaults -AllowNewRows
    $null=GridColor-Capture $s 'GridColorNewRealizedRowsInheritRestoredDefault'
    Click 'discardDraft';$s=Wait-State {param($s) !$s.draft};Same-Document $s $script:gridEvents
    Click 'finish'
    if ($session.WaitForExit(5000) -ne 0) {throw 'Grid color fixture did not close normally.'}
    $actual=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if (($actual -join "`n") -cne ($script:gridEvents -join "`n")) {throw 'Final saved ASS differs from all 160 independent source events.'}
    $fixture=Get-Content (Join-Path $outputPath 'fixture-result.txt') -Raw
    if ($fixture -notmatch 'STATUS passed' -or $fixture -notmatch 'normal_exit=true') {throw 'Grid color report lacks successful native fixture shutdown.'}
    $result.assertions+='Native Grid In frame background RGB picker Cancel/Preferences Cancel/Apply/reopen/Restore NoYes; independent alpha64 final-composition RGB delta; already-realized native row identity, selected/comment suppression, foreground/theme, complete 160 ASS events, invalid draft/UTF16 caret/history/selection/IDs/source/columns/viewport preserved; new realized row defaults and exact restored pixels'
    $result.normal_exit=$true;$result.status='passed'
}
