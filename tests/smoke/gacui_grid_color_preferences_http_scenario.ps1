if ($GridColor) { Set-Content (Join-Path $outputPath 'grid-color-mode.txt') 'native grid color config fence' -Encoding utf8NoBOM }
$script:gridColorKeys=@('Standard','Background/Background','Selection','Background/Selection','Collision','Background/Inframe','Background/Comment','Background/Selected Comment','Header','Left Column','Active Border','Lines','CPS Error')
$script:gridColorDefaults=@(@(241,241,241),@(37,37,38),@(241,241,241),@(37,79,120),@(255,173,173),@(91,140,101),@(50,50,62),@(69,64,95),@(45,45,48),@(45,45,48),@(105,183,240),@(67,67,70),@(255,107,107))
$script:gridColorChosen=@(@(29,67,113),@(23,47,71),@(221,233,101),@(43,79,107),@(231,89,41),@(31,117,203),@(59,83,127),@(73,113,151),@(97,149,191),@(107,163,211),@(251,127,67),@(137,181,227),@(191,61,157))
$script:gridColorCases=@('GridColorStartupUsesDefaultPalette','GridColorNativePickerCancelPreservesPalette','GridColorPreferencesCancelPreservesPalette','GridColorDefaultFinalComposition','GridColorApplyAllPaletteSlots','GridColorApplyPreservesUnrelatedOptions','GridColorAppliedFinalComposition','GridColorCpsPartialAndInvalidComposition','GridColorReopenRetainsAppliedPalette','GridColorOkCommitsBorderWithoutDraftLoss','GridColorNewRealizedRowsInheritAppliedPalette','GridColorCpsFreshRowsUseFullErrorColor','GridColorCpsUsesCompleteLongRowBeforeProjectionTruncation','GridColorRestoreNoPreservesPendingPalette','GridColorRestoreYesRestoresDefaultsImmediately','GridColorRestoredFinalComposition','GridColorNewRealizedRowsInheritDefaultPalette','GridColorFinalAssAndNormalExit')
function GridColor-Case([string] $Name) {
    if ($Name -cnotin $script:gridColorCases -or $Name -cin $result.case_ids) {throw 'Grid palette report contains an unplanned or duplicate case ID.'}
    $result.case_ids+=@($Name);$result.assertions+=@($Name);$result.case_count=$result.case_ids.Count
}
function GridColor-Page {
    $s=Wait-State {param($s) $true}
    if (!$s.open) {$null=Open-Preferences}
    $null=Select-Preview 'colors' 7 'Colors'
    return Ensure-Target 'previewValue149'
}
function GridColor-Scope([string] $Raw) {
    $config=$Raw | ConvertFrom-Json -AsHashtable
    foreach ($key in $script:gridColorKeys) {
        $path=$key.Split('/');$owner=$config.Colour.'Subtitle Grid'
        if ($path.Count -eq 2) {$owner=$owner[$path[0]]}
        $null=$owner.Remove($path[-1])
    }
    return $config | ConvertTo-Json -Depth 100 -Compress
}
function GridColor-Value($State,$Palette) {
    if ($State.options.grid_colors.Count -ne 13) {throw 'Runtime grid palette must expose all thirteen descriptor-ordered RGB slots.'}
    $config=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw | ConvertFrom-Json -AsHashtable
    for ($slot=0;$slot -lt 13;$slot++) {
        if (($State.options.grid_colors[$slot] -join ',') -cne ($Palette[$slot] -join ',')) {throw "Runtime grid color slot $slot differs from independent RGB literal."}
        $path=$script:gridColorKeys[$slot].Split('/');$owner=$config.Colour.'Subtitle Grid'
        if ($path.Count -eq 2) {$owner=$owner[$path[0]]}
        if ($owner[$path[-1]] -notmatch '^rgb\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\)$' -or (@([int]$Matches[1],[int]$Matches[2],[int]$Matches[3]) -join ',') -cne ($Palette[$slot] -join ',')) {throw "Persisted grid color slot $slot differs from independent RGB literal."}
    }
    if (($State.options.grid_inframe_background -join ',') -cne ($Palette[5] -join ',')) {throw 'Legacy in-frame snapshot differs from its palette slot.'}
}
function GridColor-Collision([int] $Row) {return $Row -ne 7 -and $Row % 8 -notin @(1,6)}
function GridColor-Background($Row,$Palette,[switch] $Composed) {
    $slot=if ($Row.selected -and $Row.comment) {7} elseif ($Row.selected) {3} elseif ($Row.comment) {6} else {1}
    if ($Composed -and $Row.overlay) {return @(for ($channel=0;$channel -lt 3;$channel++) {[int][Math]::Floor(($Palette[5][$channel]*64.0+$Palette[$slot][$channel]*191.0)/255.0)})}
    return $Palette[$slot]
}
function GridColor-Stable($State,$Baseline,$Palette,[switch] $AllowNewRows) {
    Grid-Unchanged $State $Baseline
    if (!(Frame-OverlaysReady $State)) {throw 'Palette-only refresh changed literal frame interval or selected/comment suppression.'}
    foreach ($row in $State.grid.rows) {
        $foregroundSlot=if (GridColor-Collision $row.row) {4} elseif ($row.selected) {2} else {0}
        if (($row.tint -join ',') -cne ((@($Palette[5])+@(64)) -join ',') -or $row.comment -ne ($row.row % 8 -eq 3) -or
            $row.theme_selected -ne $row.selected -or $row.theme_focused -ne $row.background_focused -or
            $row.theme_state -ne $row.background_state -or ($row.foreground -join ',') -cne ((@($Palette[$foregroundSlot])+@(255)) -join ',')) {throw 'Palette Apply differs from independent alpha64, collision/selection foreground, suppression or native theme oracle.'}
        if (!$AllowNewRows) {
            $old=@($Baseline.grid.rows | Where-Object row -eq $row.row)
            if ($old.Count -ne 1 -or !$row.native_id -or $row.native_id -cne $old[0].native_id) {throw 'Palette-only operation rebuilt or replaced an already-realized native grid row.'}
        }
    }
    Grid-Font $State 'Tahoma' 11
    if (!$AllowNewRows -and ($State.grid.first -ne $Baseline.grid.first -or $State.grid.position -ne $Baseline.grid.position -or
        $State.grid.total -ne $Baseline.grid.total -or $State.grid.page -ne $Baseline.grid.page)) {throw 'Palette-only Apply changed native viewport/scroll metrics.'}
}
function GridColor-Capture($State,[string] $Label) {
    $s=Frame-Capture $State $Label
    $s | ConvertTo-Json -Depth 16 | Set-Content (Join-Path $outputPath ($Label+'.json')) -Encoding utf8NoBOM
    return $s
}
function GridColor-CaptureScale($Bitmap,$State) {
    $capture=$State.capture_native
    if ($capture.source -cne 'direct2d-final-composition' -or $capture.title -cne $State.targets.body.window_title -or
        ($State.logical_client_size -join ',') -cne ($State.capture_size -join ',') -or
        $Bitmap.Width -ne $capture.width -or $Bitmap.Height -ne $capture.height -or
        $Bitmap.Width -ne $State.native_client_size[0] -or $Bitmap.Height -ne $State.native_client_size[1] -or
        $capture.dpi.Count -ne 2 -or $capture.dpi[0] -le 0 -or $capture.dpi[1] -le 0) {
        throw 'Grid palette capture lacks matching owner geometry and native render DPI.'
    }
    # The client size is rounded to whole pixels. Use the render transform for points and edges.
    $scale=@(($capture.dpi[0]/96.0),($capture.dpi[1]/96.0))
    $view=$State.grid.viewport_bounds
    if ($view.Count -ne 4 -or $view[0] -lt 0 -or $view[1] -lt 0 -or
        $view[2]*$scale[0] -gt $Bitmap.Width -or $view[3]*$scale[1] -gt $Bitmap.Height) {
        throw 'The grid viewport extends outside the captured native client.'
    }
    return $scale
}
function GridColor-DevicePixel($Bitmap,[int] $X,[int] $Y) {
    if ($X -lt 0 -or $Y -lt 0 -or $X -ge $Bitmap.Width -or $Y -ge $Bitmap.Height) {throw 'Native palette pixel sample lies outside the fresh captured frame.'}
    $color=$Bitmap.GetPixel($X,$Y);return @([int]$color.R,[int]$color.G,[int]$color.B)
}
function GridColor-Pixel($Bitmap,$Scale,$Point) {
    if ($Point.Count -ne 2) {throw 'Actual native composition pixel sample geometry is missing.'}
    return GridColor-DevicePixel $Bitmap ([Math]::Floor($Point[0]*$Scale[0])) ([Math]::Floor($Point[1]*$Scale[1]))
}
function GridColor-BorderPixel($Bitmap,$Scale,$Bounds,$BackgroundPoint,$Background,$Outline,[string] $Role) {
    if ($Bounds.Count -ne 4 -or $BackgroundPoint.Count -ne 2 -or
        $BackgroundPoint[0] -lt $Bounds[0]+1 -or $BackgroundPoint[0] -ge $Bounds[2]-1 -or $Bounds[3]-$Bounds[1] -le 2) {
        throw 'Actual row border geometry has no straight edge over the background sample column.'
    }
    # GacUI draws a one-DIP rectangle stroke inset by half a DIP. The last
    # device pixel entirely inside the row avoids the next row's top stroke.
    $bottom=$Bounds[3]*$Scale[1]
    $y=[Math]::Floor($bottom)-1
    $x=[Math]::Floor($BackgroundPoint[0]*$Scale[0])
    $coverage=[Math]::Min(1.0,$y+1-($Bounds[3]-1)*$Scale[1])
    if ($coverage -le 0) {throw 'The bottom stroke does not overlap an interior device pixel.'}
    $expected=@(for ($channel=0;$channel -lt 3;$channel++) {
        [int][Math]::Round($Background[$channel]+($Outline[$channel]-$Background[$channel])*$coverage)
    })
    $actual=GridColor-DevicePixel $Bitmap $x $y
    # Allow one quantization level on a partially covered UNORM edge.
    GridColor-PixelEqual $actual $expected $Role $(if ($coverage -lt 1) {1} else {0})
    return [ordered]@{device_sample=@($x,$y);coverage=$coverage;actual=$actual;expected=$expected}
}
function GridColor-PixelEqual($Actual,$Expected,[string] $Role,[int] $Tolerance=0) {
    for ($channel=0;$channel -lt 3;$channel++) {if ([Math]::Abs($Actual[$channel]-$Expected[$channel]) -gt $Tolerance) {throw "Fresh final-composition $Role pixel differs from independent RGB oracle: $($Actual -join ',') / $($Expected -join ',')."}}
}
function GridColor-Glyph($Bitmap,$Scale,$Bounds,$Expected,[string] $Role) {
    if ($Bounds.Count -ne 4 -or $Bounds[2] -le $Bounds[0] -or $Bounds[3] -le $Bounds[1]) {throw 'Actual native text composition bounds are missing.'}
    $x1=[Math]::Max(0,[int][Math]::Ceiling(($Bounds[0]+1)*$Scale[0]));$x2=[Math]::Min($Bitmap.Width-1,[int][Math]::Floor(($Bounds[2]-1)*$Scale[0]))
    $y1=[Math]::Max(0,[int][Math]::Ceiling(($Bounds[1]+1)*$Scale[1]));$y2=[Math]::Min($Bitmap.Height-1,[int][Math]::Floor(($Bounds[3]-1)*$Scale[1]))
    $matches=0
    for ($y=$y1;$y -le $y2;$y++) {for ($x=$x1;$x -le $x2;$x++) {$color=$Bitmap.GetPixel($x,$y);if ([Math]::Abs($color.R-$Expected[0]) -le 2 -and [Math]::Abs($color.G-$Expected[1]) -le 2 -and [Math]::Abs($color.B-$Expected[2]) -le 2) {$matches++;if ($matches -ge 2) {return}}}}
    throw "Fresh final-composition $Role glyph has fewer than two independently colored foreground pixels."
}
function GridColor-Cps([int] $Row) {
    if ($Row -eq 12) {return 25}
    if ($Row % 8 -eq 2) {return -1}
    $duration=if ($Row % 8 -eq 4) {380} else {400}
    return [int][Math]::Floor((10+([string]$Row).Length)*1000.0/$duration)
}
function GridColor-Blank($Bitmap,$Scale,$Bounds,$Expected) {
    $x1=[int][Math]::Ceiling(($Bounds[0]+3)*$Scale[0]);$x2=[int][Math]::Floor(($Bounds[2]-3)*$Scale[0])
    $y1=[int][Math]::Ceiling(($Bounds[1]+3)*$Scale[1]);$y2=[int][Math]::Floor(($Bounds[3]-3)*$Scale[1])
    if ($x2 -le $x1 -or $y2 -le $y1) {throw 'Actual invalid CPS composition has no visible interior.'}
    for ($y=$y1;$y -le $y2;$y++) {for ($x=$x1;$x -le $x2;$x++) {$color=$Bitmap.GetPixel($x,$y);if ([Math]::Abs($color.R-$Expected[0]) -gt 2 -or [Math]::Abs($color.G-$Expected[1]) -gt 2 -or [Math]::Abs($color.B-$Expected[2]) -gt 2) {throw 'Zero-duration CPS composition contains unexpected text or heat-color pixels.'}}}
}
function GridColor-Luminance($Color) {
    $linear=@(foreach ($channel in $Color) {$value=$channel/255.0;if ($value -le 0.04045) {$value/12.92} else {[Math]::Pow(($value+0.055)/1.055,2.4)}})
    return 0.2126*$linear[0]+0.7152*$linear[1]+0.0722*$linear[2]
}
function GridColor-ReadableText($Background) {
    $luminance=GridColor-Luminance $Background
    $blackContrast=($luminance+0.05)/0.05;$whiteContrast=1.05/($luminance+0.05)
    return [pscustomobject]@{foreground=$(if ($blackContrast -ge $whiteContrast) {@(0,0,0)} else {@(255,255,255)});contrast=[Math]::Max($blackContrast,$whiteContrast)}
}
function GridColor-BlankSurface($State,$Palette) {
    $viewport=$State.grid.viewport_bounds;$top=$State.grid.header_bounds[3]
    foreach ($row in $State.grid.rows) {$top=[Math]::Max($top,$row.bounds[3])}
    if ($viewport.Count -ne 4 -or $viewport[2] -le $viewport[0] -or $viewport[3] -le $top) {throw 'Startup native grid has no actual unoccupied viewport below its realized rows.'}
    Add-Type -AssemblyName System.Drawing
    $bitmap=[Drawing.Bitmap]::new((Join-Path $outputPath "preferences-$($State.captureDone).bmp"));$evidence=@()
    try {
        $scale=GridColor-CaptureScale $bitmap $State
        foreach ($fraction in @(0.25,0.5,0.75)) {
            $point=@(($viewport[0]+($viewport[2]-$viewport[0])*$fraction),($top+($viewport[3]-$top)*$fraction))
            $actual=GridColor-Pixel $bitmap $scale $point;GridColor-PixelEqual $actual $Palette[1] 'unoccupied grid surface'
            $evidence+=@([ordered]@{role='unoccupied-grid-surface';viewport=$viewport;top=$top;point=$point;actual=$actual;expected=$Palette[1]})
        }
        $evidence | ConvertTo-Json -Depth 6 | Set-Content (Join-Path $outputPath 'GridColorStartupBlankSurface-pixels.json') -Encoding utf8NoBOM
    } finally {$bitmap.Dispose()}
}
function GridColor-Pixels($State,$Palette,[string] $Label,[switch] $RequireRoles,[switch] $RequireFullCps,[int] $SampleRow=-1) {
    if ($State.grid.viewport_bounds.Count -ne 4 -or $State.grid.viewport_bounds[3] -le $State.grid.header_bounds[3]) {throw 'Actual native grid clipping viewport is missing or has no visible rows.'}
    Add-Type -AssemblyName System.Drawing
    $bitmap=[Drawing.Bitmap]::new((Join-Path $outputPath "preferences-$($State.captureDone).bmp"));$evidence=@()
    try {
        $scale=GridColor-CaptureScale $bitmap $State
        $header=GridColor-Pixel $bitmap $scale $State.grid.header_sample;GridColor-PixelEqual $header $Palette[8] 'header'
        $evidence+=@([ordered]@{role='header';actual=$header;expected=$Palette[8]})
        $roles=@{}
        foreach ($row in $State.grid.rows) {
            if ($row.bounds.Count -ne 4 -or $row.bounds[0] -lt $State.grid.viewport_bounds[0] -or
                $row.bounds[1] -lt [Math]::Max($State.grid.header_bounds[3],$State.grid.viewport_bounds[1]) -or
                $row.bounds[2] -gt $State.grid.viewport_bounds[2] -or $row.bounds[3] -gt $State.grid.viewport_bounds[3]) {continue}
            $background=GridColor-Background $row $Palette -Composed;$actual=GridColor-Pixel $bitmap $scale $row.sample
            GridColor-PixelEqual $actual $background "row $($row.row) background" $(if($row.overlay){2}else{0})
            $left=GridColor-Pixel $bitmap $scale @(($row.left_bounds[0]+3),(($row.left_bounds[1]+$row.left_bounds[3])/2));GridColor-PixelEqual $left $Palette[9] "row $($row.row) left column"
            if (($row.border_bounds -join ',') -cne ($row.bounds -join ',')) {throw 'The native border does not cover the measured row.'}
            $lineSlot=if ($row.row -eq 7) {10} else {11}
            $line=GridColor-BorderPixel $bitmap $scale $row.border_bounds $row.sample $background $Palette[$lineSlot] "row $($row.row) bottom border"
            if ($row.vertical_lines.Count -ne 12) {throw 'Actual realized row must expose all twelve native vertical line compositions.'}
            foreach ($bounds in $row.vertical_lines) {if ($bounds.Count -ne 4 -or $bounds[2]-$bounds[0] -ne 1 -or $bounds[3] -le $bounds[1]) {throw 'Actual native vertical separator geometry is not a nonempty one-DIP rectangle.'}}
            $separator=$null
            foreach ($bounds in ($row.vertical_lines | Sort-Object {$_[0]})) {
                $physicalX=[Math]::Ceiling($bounds[0]*$scale[0])
                if ($physicalX+1 -le $bounds[2]*$scale[0] -and
                    $bounds[0] -ge $State.grid.viewport_bounds[0] -and $bounds[2] -le $State.grid.viewport_bounds[2] -and
                    $bounds[0] -gt $row.bounds[0]+1 -and $bounds[2] -lt $row.bounds[2]-1 -and
                    $bounds[1] -ge [Math]::Max($State.grid.header_bounds[3],$State.grid.viewport_bounds[1]) -and $bounds[3] -le $State.grid.viewport_bounds[3]) {$separator=$bounds;break}
            }
            if ($null -eq $separator) {throw 'Actual native vertical separators contain no fully visible pixel-aligned interior sample.'}
            $verticalPoint=@($physicalX,[Math]::Floor(($separator[1]+$separator[3])*$scale[1]/2))
            $vertical=GridColor-DevicePixel $bitmap $verticalPoint[0] $verticalPoint[1]
            GridColor-PixelEqual $vertical $Palette[11] "row $($row.row) vertical separator"
            $foregroundSlot=if (GridColor-Collision $row.row) {4} elseif ($row.selected) {2} else {0}
            GridColor-Glyph $bitmap $scale $row.text_bounds $Palette[$foregroundSlot] "row $($row.row) text"
            $cps=GridColor-Cps $row.row;$alpha=if ($cps -gt 15 -and $cps -le 100) {[Math]::Min(($cps-15+1)/16.0,1.0)} else {0.0}
            $cpsExpected=@(for ($channel=0;$channel -lt 3;$channel++) {[int][Math]::Floor($background[$channel]+($Palette[12][$channel]-$background[$channel])*$alpha)})
            $cpsForeground=$Palette[$foregroundSlot];$cpsContrast=$null
            if ($alpha -gt 0) {
                $readable=GridColor-ReadableText $cpsExpected;$cpsForeground=$readable.foreground;$cpsContrast=$readable.contrast
                if ($cpsContrast -lt 4.5) {throw 'Highlighted CPS text does not meet minimum readable foreground contrast.'}
            }
            $cpsPixel=GridColor-Pixel $bitmap $scale @(($row.cps_bounds[0]+3),(($row.cps_bounds[1]+$row.cps_bounds[3])/2));GridColor-PixelEqual $cpsPixel $cpsExpected "row $($row.row) CPS background" $(if($row.overlay -and $alpha -eq 0){2}else{0})
            $cpsText=if ($cps -lt 0 -or $cps -gt 100) {''} else {[string]$cps}
            if ($row.cps_text -cne $cpsText) {throw "Actual CPS text row $($row.row) differs from independent character-count and duration oracle."}
            if ($cps -lt 0) {GridColor-Blank $bitmap $scale $row.cps_bounds $background;$roles.cps_invalid=$true} else {GridColor-Glyph $bitmap $scale $row.cps_bounds $cpsForeground "row $($row.row) CPS text";if ($alpha -gt 0 -and $alpha -lt 1) {$roles.cps_partial=$true} elseif ($alpha -eq 1) {$roles.cps_full=$true}}
            if ($row.row -eq 7) {$roles.active=$true}
            $role=if ($row.selected -and $row.comment) {'selected_comment'} elseif ($row.selected) {'selection'} elseif ($row.comment) {'comment'} elseif ($row.overlay) {'inframe'} else {'standard'}
            $roles[$role]=$true;$roles["foreground$foregroundSlot"]=$true
            $evidence+=@([ordered]@{row=$row.row;role=$role;background=$actual;expected_background=$background;left=$left;line=$line.actual;line_device_sample=$line.device_sample;line_coverage=$line.coverage;expected_line=$line.expected;vertical_device_sample=$verticalPoint;vertical=$vertical;foreground=$Palette[$foregroundSlot];cps_text=$cpsText;cps_alpha=$alpha;cps_background=$cpsPixel;expected_cps_background=$cpsExpected;cps_foreground=$cpsForeground;cps_contrast=$cpsContrast})
        }
        if ($RequireRoles) {foreach($role in @('standard','selection','comment','selected_comment','inframe','active','foreground0','foreground2','foreground4','cps_partial','cps_full','cps_invalid')) {if (!$roles.ContainsKey($role)) {throw "Representative native frame lacks palette role $role."}}}
        if ($RequireFullCps -and !$roles.ContainsKey('cps_full')) {throw 'Freshly realized palette rows lack full-strength CPS error pixels.'}
        if (!$evidence.Count -or $evidence.Count -lt 5) {throw 'Palette pixel evidence does not include representative fully visible native rows.'}
        $evidence | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath ($Label+'-pixels.json')) -Encoding utf8NoBOM
        if ($SampleRow -ge 0) {
            $sample=@($evidence | Where-Object { $_.row -eq $SampleRow -and $_.role -eq 'inframe' })
            if ($sample.Count -ne 1) {throw 'The in-frame color comparison row has no fully visible native sample.'}
            return $sample[0].background
        }
    } finally {$bitmap.Dispose()}
}
function GridColor-EnsureLongRow($State) {
    if ($State.grid.viewport_bounds.Count -ne 4 -or $State.grid.viewport_bounds[3] -le $State.grid.header_bounds[3]) {throw 'Actual native grid clipping viewport is missing for long-row realization.'}
    $s=$State
    for ($step=0;$step -lt 16;$step++) {
        $rows=@($s.grid.rows | Where-Object row -eq 12)
        $top=[Math]::Max($s.grid.header_bounds[3],$s.grid.viewport_bounds[1])
        if ($rows.Count -eq 1 -and $rows[0].bounds.Count -eq 4 -and $rows[0].bounds[1] -ge $top -and $rows[0].bounds[3] -le $s.grid.viewport_bounds[3]) {return $s}
        $position=$s.grid.position;$target=Resolve-Target 'grid'
        $null=Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])"
        $direction=if ($rows.Count -eq 1 -and $rows[0].bounds.Count -eq 4 -and $rows[0].bounds[1] -lt $top) {'!MouseWheelUp:1'} elseif ($rows.Count -eq 1 -and $rows[0].bounds.Count -eq 4 -and $rows[0].bounds[3] -gt $s.grid.viewport_bounds[3]) {'!MouseWheelDown:1'} elseif ($s.grid.first -gt 12) {'!MouseWheelUp:1'} else {'!MouseWheelDown:1'}
        $null=Request 'IO' $target.id $direction
        $s=Wait-State {param($s) $s.grid.position -ne $position -and (Frame-OverlaysReady $s)}
    }
    throw 'Native bounded scrolling did not fully realize the complete long-text CPS row.'
}
function GridColor-PickPalette($Palette) {
    for ($slot=0;$slot -lt 13;$slot++) {
        $name='previewValue'+(144+$slot)
        $null=AudioColors-Picker $name $Palette[$slot] -Html
    }
}
function Run-GridColor {
    $result.case_ids=@();$result.case_count=0;$result.expected_case_count=$script:gridColorCases.Count
    $defaults=$script:gridColorDefaults;$chosen=$script:gridColorChosen
    $s=Wait-State {param($s) !$s.open -and $s.geometry_ready}
    if (!$s.options.grid_frame_highlight -or $s.video.loaded) {throw 'Independent grid-color startup requires enabled highlight and no video.'}
    GridColor-Value $s $defaults
    $s=GridColor-Capture $s 'GridColorStartupBlankSurface';GridColor-BlankSurface $s $defaults;GridColor-Case 'GridColorStartupUsesDefaultPalette'
    Click 'load';$null=Wait-State {param($s) $s.file_open -and !$s.file_loading -and $s.targets.fileName}
    Text 'fileName' ([IO.Path]::GetFullPath('input.ass',$outputPath));Click 'fileAccept'
    $s=Wait-State {param($s) $s.loaded -and !$s.loading -and $s.grid.rows.Count -gt 0};Same-Document $s $script:gridEvents
    Native-Click 'gridRow3';$null=Wait-State {param($s) $s.active -eq 3}
    Native-Click 'gridRow5' 'Left' 'ctrl';$null=Wait-State {param($s) $s.active -eq 5 -and ($s.grid.selected -join ',') -ceq '3,5'}
    Native-Click 'gridRow7' 'Left' 'ctrl';$s=Wait-State {param($s) $s.active -eq 7 -and ($s.grid.selected -join ',') -ceq '3,5,7'}
    Frame-Menu 'dummyOpen';$null=Wait-State {param($s) $s.video.dummy_open -and $s.targets.dummywidth -and $s.targets.dummywidth.bounds.x2 -gt $s.targets.dummywidth.bounds.x1}
    foreach ($entry in @(@('dummywidth','640'),@('dummyheight','360'),@('dummyfps','25'),@('dummyframes','80'))) {Text $entry[0] $entry[1]}
    $null=Wait-State {param($s) $s.dummy_fields.accept_enabled -and $s.dummy_fields.fps -ceq '25' -and $s.dummy_fields.frames -ceq '80'}
    Click 'dummyaccept';$s=Wait-State {param($s) !$s.video.dummy_open -and $s.video.loaded -and !$s.video.opening -and $s.video.provider -ceq 'Dummy' -and $s.video.frames -eq 80 -and $s.video.drawn}
    $s=Frame-Jump 10
    Text 'start' '0:00:00.43';Text 'end' '0:00:00.77';Text 'actor' 'Pending Actor Ω';Text 'effect' 'Pending Effect café';Text 'layer' '-';Text 'margin' 'oops'
    $baseline=Grid-FocusBodySelection
    if (!$baseline.draft -or $baseline.owner_fields.margin -cne 'oops' -or $baseline.owner_fields.body -cne 'Frame row 7 Ω😀') {throw 'Complex palette-only invalid metadata and UTF16 draft baseline was not reached.'}
    $baseline=Grid-FocusSplitter $true $baseline;GridColor-Stable $baseline $baseline $defaults
    $raw=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    $null=GridColor-Page;$null=AudioColors-Picker 'previewValue149' @(5,6,7) -Cancel
    $s=Wait-State {param($s) $s.open};if ($s.fields.apply_enabled) {throw 'Native picker Cancel dirtied Preferences.'}
    GridColor-Value $s $defaults;GridColor-Stable $s $baseline $defaults;GridColor-Case 'GridColorNativePickerCancelPreservesPalette'
    GridColor-PickPalette $chosen
    $s=Wait-State {param($s) $s.fields.apply_enabled};GridColor-Value $s $defaults;GridColor-Stable $s $baseline $defaults
    Click 'cancel';$s=Wait-State {param($s) !$s.open}
    if ((Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw) -cne $raw) {throw 'Preferences Cancel changed complete persisted configuration bytes.'}
    GridColor-Stable $s $baseline $defaults;GridColor-Case 'GridColorPreferencesCancelPreservesPalette'
    $before=GridColor-Capture $s 'GridColorPickerAndPreferencesCancelPreserveDefaultPixels'
    $sample=@($before.grid.rows | Where-Object overlay | Select-Object -First 1);if ($sample.Count -ne 1) {throw 'Representative frame lacks an actual in-frame background row.'};$sampleRow=$sample[0].row
    $beforePixel=GridColor-Pixels $before $defaults 'GridColorDefaultFinalComposition' -RequireRoles -SampleRow $sampleRow
    GridColor-Case 'GridColorDefaultFinalComposition'
    $fences=$s.default_config_fences;Click 'defaultConfigFence';$s=Wait-State {param($s) $s.default_config_fences -eq ($fences+1)}
    $scope=GridColor-Scope (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw);$tool=$s.color_options | ConvertTo-Json -Depth 8 -Compress
    $null=GridColor-Page;GridColor-PickPalette $chosen
    Click 'apply';$s=Wait-State {param($s) !$s.fields.apply_enabled -and ($s.options.grid_colors[12] -join ',') -ceq '191,61,157'}
    GridColor-Value $s $chosen;GridColor-Stable $s $baseline $chosen;GridColor-Case 'GridColorApplyAllPaletteSlots'
    if (($s.color_options | ConvertTo-Json -Depth 8 -Compress) -cne $tool -or (GridColor-Scope (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw)) -cne $scope) {throw 'Palette-only Apply wrote outside the thirteen exact Subtitle Grid color keys.'}
    GridColor-Case 'GridColorApplyPreservesUnrelatedOptions'
    Click 'cancel';$s=Wait-State {param($s) !$s.open};GridColor-Stable $s $baseline $chosen
    $after=GridColor-Capture $s 'GridColorApplyUpdatesExistingRowsAndFinalComposition'
    $afterPixel=GridColor-Pixels $after $chosen 'GridColorAppliedFinalComposition' -RequireRoles -SampleRow $sampleRow
    GridColor-Case 'GridColorAppliedFinalComposition';GridColor-Case 'GridColorCpsPartialAndInvalidComposition'
    for ($channel=0;$channel -lt 3;$channel++) {$expectedDelta=(($chosen[5][$channel]-$defaults[5][$channel])*64.0+($chosen[1][$channel]-$defaults[1][$channel])*191.0)/255.0;if ([Math]::Abs(($afterPixel[$channel]-$beforePixel[$channel])-$expectedDelta) -gt 2) {throw 'Fresh final-composition RGB delta does not equal independent native alpha64 over configured standard background oracle.'}}
    [ordered]@{row=$sampleRow;before_rgb=$beforePixel;after_rgb=$afterPixel;default_rgba=@(91,140,101,64);chosen_rgba=@(31,117,203,64);default_background=$defaults[1];chosen_background=$chosen[1]} | ConvertTo-Json | Set-Content (Join-Path $outputPath 'grid-color-pixel-contrast.json') -Encoding utf8NoBOM
    $s=GridColor-Page;GridColor-Value $s $chosen;if ($s.fields.apply_enabled) {throw 'Reopened applied palette is unexpectedly pending.'};GridColor-Case 'GridColorReopenRetainsAppliedPalette'
    $chosen=@($chosen);$chosen[11]=@(179,131,229);$null=Ensure-Target 'previewValue155';$null=AudioColors-Picker 'previewValue155' $chosen[11];Click 'accept'
    $s=Wait-State {param($s) !$s.open -and ($s.options.grid_colors[11] -join ',') -ceq '179,131,229'};GridColor-Value $s $chosen;GridColor-Stable $s $baseline $chosen
    $s=GridColor-Capture $s 'GridColorOkCommitsBorderWithoutDraftLoss';GridColor-Pixels $s $chosen 'GridColorOkCommitsBorderWithoutDraftLoss' -RequireRoles;GridColor-Case 'GridColorOkCommitsBorderWithoutDraftLoss'
    Grid-Scroll 8;$s=Wait-State {param($s) $s.grid.first -ge 10 -and (Frame-OverlaysReady $s)};GridColor-Stable $s $baseline $chosen -AllowNewRows
    $s=GridColor-Capture $s 'GridColorNewRealizedRowsInheritAppliedPalette';GridColor-Pixels $s $chosen 'GridColorNewRealizedRowsInheritAppliedPalette' -RequireFullCps;GridColor-Case 'GridColorNewRealizedRowsInheritAppliedPalette';GridColor-Case 'GridColorCpsFreshRowsUseFullErrorColor'
    $s=GridColor-EnsureLongRow $s;GridColor-Stable $s $baseline $chosen -AllowNewRows
    $s=GridColor-Capture $s 'GridColorCpsUsesCompleteLongRowBeforeProjectionTruncation';GridColor-Pixels $s $chosen 'GridColorCpsUsesCompleteLongRowBeforeProjectionTruncation' -RequireFullCps
    $long=@($s.grid.rows | Where-Object row -eq 12);if ($long.Count -ne 1 -or $long[0].cps_text -cne '25' -or $script:gridEvents[12] -cne ('Dialogue: 0,0:00:00.41,0:03:20.41,Default,Actor,0,0,0,,'+('x'*5000))) {throw 'Complete 5000-character, 200-second ASS row did not retain independent CPS25 after realized text projection.'}
    GridColor-Case 'GridColorCpsUsesCompleteLongRowBeforeProjectionTruncation'
    $target=Resolve-Target 'grid';$null=Request 'IO' $target.id "!MouseMove:$($target.target.center[0]),$($target.target.center[1])";$null=Request 'IO' $target.id '!MouseWheelUp:50'
    $s=Wait-State {param($s) $s.grid.first -eq $baseline.grid.first -and $s.grid.position -eq $baseline.grid.position -and (Frame-OverlaysReady $s)};GridColor-Stable $s $baseline $chosen -AllowNewRows;$baseline=$s
    $s=GridColor-Page;GridColor-Value $s $chosen;if ($s.fields.apply_enabled) {throw 'Reopened OK palette is unexpectedly pending.'}
    $null=AudioColors-Picker 'previewValue149' @(211,73,19);$generation=$s.generation;$restoreRaw=Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmNo';$s=Wait-State {param($s) !$s.confirm}
    if ($s.generation -ne $generation -or !$s.fields.apply_enabled -or (Get-Content (Join-Path $outputPath 'profile/user/config.json') -Raw) -cne $restoreRaw) {throw 'Restore No discarded pending color, recreated dialog or wrote configuration.'}
    GridColor-Value $s $chosen;GridColor-Stable $s $baseline $chosen;GridColor-Case 'GridColorRestoreNoPreservesPendingPalette'
    Click 'restore';$null=Wait-State {param($s) $s.confirm};Click 'confirmYes'
    $s=Wait-State {param($s) !$s.confirm -and $s.open -and $s.generation -eq ($generation+1) -and !$s.fields.apply_enabled -and ($s.options.grid_inframe_background -join ',') -ceq '91,140,101'}
    # Global Restore also resets layout options. Keep the document and palette
    # oracle across the new allocation and resume strict checks after it settles.
    $raw=Disk-Defaults;[IO.File]::WriteAllText((Join-Path $outputPath 'restore-immediate-config.json'),$raw)
    GridColor-Value $s $defaults;GridColor-Stable $s $baseline $defaults -AllowNewRows;Check-Readonly $s;GridColor-Case 'GridColorRestoreYesRestoresDefaultsImmediately'
    Click 'cancel';$s=Wait-State {param($s) !$s.open -and (Frame-OverlaysReady $s)}
    GridColor-Stable $s $baseline $defaults -AllowNewRows
    $baseline=$s
    $restored=GridColor-Capture $s 'GridColorRestoreYesImmediatelyRestoresDefaultComposition'
    $restoredPixel=GridColor-Pixels $restored $defaults 'GridColorRestoredFinalComposition' -RequireRoles -SampleRow $sampleRow
    if (($restoredPixel -join ',') -cne ($beforePixel -join ',')) {throw 'Restore Yes did not restore exact default final-composition sample RGB.'};GridColor-Case 'GridColorRestoredFinalComposition'
    Grid-Scroll 8;$s=Wait-State {param($s) $s.grid.first -ge 10 -and (Frame-OverlaysReady $s)};GridColor-Stable $s $baseline $defaults -AllowNewRows
    $s=GridColor-EnsureLongRow $s;GridColor-Stable $s $baseline $defaults -AllowNewRows
    $s=GridColor-Capture $s 'GridColorNewRealizedRowsInheritRestoredDefault';GridColor-Pixels $s $defaults 'GridColorNewRealizedRowsInheritRestoredDefault' -RequireFullCps;GridColor-Case 'GridColorNewRealizedRowsInheritDefaultPalette'
    Click 'discardDraft';$s=Wait-State {param($s) !$s.draft};Same-Document $s $script:gridEvents
    Click 'finish';if ($session.WaitForExit(5000) -ne 0) {throw 'Grid color fixture did not close normally.'}
    $actual=@(Get-Content (Join-Path $outputPath 'final.ass') | Where-Object {$_ -match '^(Dialogue|Comment):'});if (($actual -join "`n") -cne ($script:gridEvents -join "`n")) {throw 'Final saved ASS differs from all 160 independent source events.'}
    $fixture=Get-Content (Join-Path $outputPath 'fixture-result.txt') -Raw;if ($fixture -notmatch 'STATUS passed' -or $fixture -notmatch 'normal_exit=true') {throw 'Grid color report lacks successful native fixture shutdown.'}
    GridColor-Case 'GridColorFinalAssAndNormalExit'
    if (($result.case_ids -join ',') -cne ($script:gridColorCases -join ',')) {throw 'Grid palette report does not contain every planned ordered case.'}
    $result.normal_exit=$true;$result.status='passed'
}
