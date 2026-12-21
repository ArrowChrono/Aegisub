# Loaded by gui-resize-probe.ps1. Keep all actions inside its private host and
# use its stopwatch (the same Windows QPC epoch as trace.ndjson).
function New-GridFixture($path, $header) {
    # Match the historical paired grid benchmark. Keep the matching 640x360
    # header for the one-second video fixture to avoid a resolution prompt.
    if ($Scenario -ne 'VideoPixels') {
        $header = @'
[Script Info]
Title: Subtitle grid paired performance fixture
ScriptType: v4.00+
PlayResX: 1920
PlayResY: 1080

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
'@
    }
    $writer = [IO.StreamWriter]::new($path)
    try {
        $writer.WriteLine($header)
        for ($row = 0; $row -lt $RowCount; ++$row) {
            $start = $row * 2000
            $end = $start + 1700
            $kind = 'Dialogue'
            $prefix = ''
            if ($Scenario -eq 'Pixels') {
                if ($row -lt 4) {
                    $start = @(0, 2000, 5000, 7000)[$row]
                    $end = @(3000, 4000, 8000, 9000)[$row]
                }
                if ($row -eq 5) { $kind = 'Comment' }
            } elseif ($Scenario -eq 'VideoPixels' -and $row -lt 2) {
                # The Y4M fixture is one second long. Seek across a row boundary.
                $start = $row * 500
                $end = $start + 500
            }
            if ($foldFixture -and $row -eq 7) { $prefix = '{=0}' }
            if ($foldFixture -and $row -eq 10) { $prefix = '{=1}' }
            $from = [TimeSpan]::FromMilliseconds($start).ToString('h\:mm\:ss\.ff')
            $to = [TimeSpan]::FromMilliseconds($end).ToString('h\:mm\:ss\.ff')
            $index = if ($RepeatGridText) { 0 } else { $row }
            $text = if ($TextCase -eq 'Ass') { "{\bord2\c&H44CCFF&}字幕行 $index {\b1}bold{\b0}\N" * 64 } else { "字幕行 $index 中文测试 with Latin and مرحبا" }
            if ($TextCase -eq 'Mixed') {
                $text = switch ($index % 7) {
                    0 { 'Ångström é かたかな 한글 字幕' }
                    1 { "Ångström é かたかな 한글 字幕" }
                    2 { 'مرحبا 123 שלום Latin 字幕' }
                    3 { 'שלום 42 字幕 with Arabic مرحبا' }
                    # Zero-width padding keeps the truncation boundary on screen.
                    4 { ("`u{200b}" * 500) + 'ABCDEFGHIJKLhidden tail' }
                    5 { 'ABCDEFGHIJKL...' }
                    6 { '字幕 with Latin, 😀, العربية und Å' }
                }
            }
            $fields = ',0,0,0,'
            if ($Scenario -eq 'Metadata') {
                $actor = if ($row -lt 2) { 'WWWWWWWW' } elseif ($MetadataActors -eq 'Distinct') { 'id{0:D5}' -f $row } else { 'ii' }
                $fields = "$actor,0,0,0,fx"
            }
            $writer.WriteLine("${kind}: 0,$from,$to,Default,$fields,$prefix$text")
        }
        if ($foldFixture) {
            $writer.WriteLine("[Aegisub Extradata]`nData: 0,_aegi_folddata,e0;1;101`nData: 1,_aegi_folddata,e1;1;101")
        }
    } finally { $writer.Dispose() }
}

function Get-ProbeControl($controls, $name) {
    if ($controls.Count -ne 1) { throw "Expected exactly one visible $name, found $($controls.Count)." }
    return $controls[0]
}

function Test-GridSurface($label) {
    $before = Join-Path $outputPath "$label-before.bmp"
    $after = Join-Path $outputPath "$label-full.bmp"
    $colors = $session.CaptureGrid($before)
    if ($colors -le 16) { throw "Blank or unavailable grid surface at $label." }
    $changed = [ResizeProbeDesktop]::CompareSurfaces($previousSurface.path, $before)
    $start = [ResizeProbeDesktop]::ClockNs()
    if ($Scenario -eq 'Metadata') {
        # Both display-mode transitions force a full width calculation.
        $session.PressButton($exactButton)
        $session.PressButton($assButton)
    }
    $session.InvalidateGrid()
    $session.WaitForPaint($grid, $editor, 50)
    $end = [ResizeProbeDesktop]::ClockNs()
    if ($session.CaptureGrid($after) -le 16) { throw "Blank full repaint at $label." }
    $different = [ResizeProbeDesktop]::CompareSurfaces($before, $after, (Join-Path $outputPath "$label-diff.bmp"))
    $previousSurface.path = $after
    return [ordered]@{ label = $label; different_pixels = $different; changed_pixels = $changed; unique_colors = $colors; full_start_ns = $start; full_end_ns = $end }
}

function Measure-GridAction($action, [scriptblock] $send, [hashtable] $details = @{}, [long] $comboEdit = 0) {
    if ($watch.Elapsed.TotalSeconds -ge $TimeoutSeconds) { throw "Grid scenario timed out at $action." }
    $step = [ordered]@{ step = $stepResults.Count; action = $action; y_before = $session.Scroll($scrollbar).Position }
    foreach ($name in $details.Keys) { $step[$name] = $details[$name] }
    $session.BeginInput()
    if ($comboEdit) {
        $step.before = $session.EditText($comboEdit)
        $step.actual = $session.ComboKeyAndWait($comboEdit, $step.key, $grid, $editor, $IntervalMs)
    } else {
        & $send
    }
    $step.start_ns = $session.InputStart
    $step.return_ns = $session.InputEnd
    if (!$step.start_ns -or !$step.return_ns) { throw "No native input dispatched at $action." }
    if (!$comboEdit) { $session.WaitForPaint($grid, $editor, $IntervalMs) }
    $step.end_ns = [ResizeProbeDesktop]::ClockNs()
    $step.y_after = $session.Scroll($scrollbar).Position
    $stepResults.Add($step)
    if ($comboEdit -and $step.actual -cne $step.expected) {
        $result.first_divergence = $step
        throw [IO.InvalidDataException]::new("Step $($step.step) $($step.change) on $($step.field) after VK $($step.key) expected '$($step.expected)', got '$($step.actual)' (was '$($step.before)').")
    }
    if ($VerifyGridSurface) {
        $step.surface = Test-GridSurface ('{0:D3}-{1}' -f $step.step, $action)
    }
}

function Invoke-GridBands {
    if ($height -lt 504) { throw 'Bands needs a grid at least 504 physical pixels high. Increase -BaseHeight.' }
    $bands = @{ full = @(0, $height); contiguous = @(80, 128); sparse = @(80, 104, 480, 504) }
    $result.warmup_start_ns = [ResizeProbeDesktop]::ClockNs()
    foreach ($band in 'full', 'contiguous', 'sparse') {
        $session.InvalidateBands($grid, $width, $bands[$band])
        $session.WaitForPaint($grid, $editor, $IntervalMs)
    }
    $block = 0
    foreach ($band in 'full', 'contiguous', 'sparse', 'sparse', 'contiguous', 'full') {
        $pairs = $bands[$band]
        $pixels = 0
        $rects = for ($i = 0; $i -lt $pairs.Count; $i += 2) {
            $h = $pairs[$i+1] - $pairs[$i]
            $pixels += $width * $h
            "0,$($pairs[$i]),$width,$h"
        }
        ++$block
        for ($sample = 0; $sample -lt 10; ++$sample) {
            Measure-GridAction $band { $session.InvalidateBands($grid, $width, $pairs) } @{
                block = $block; requested_rects = $rects -join ';'; requested_pixels = $pixels
            }
        }
    }
}

function Invoke-GridPixels {
    if ($RowCount -lt 16 -or $height -lt 12 * $lineHeight) { throw 'Pixels needs 16 rows and room to show 11.' }
    $x = [int]($contentWidth / 2)
    Measure-GridAction 'conflict' { $session.Click($grid, $x, (3.5 * $lineHeight), 0) } @{ expected_row = 2 }
    Measure-GridAction 'comment' { $session.Click($grid, $x, (6.5 * $lineHeight), 0) } @{ expected_row = 5 }
    $y = [int](2.5 * $lineHeight)
    Measure-GridAction 'alt-click' { $session.AltClick($grid, $x, $y) } @{ x = $x; y = $y; expected_row = 1; expected_selection = 0 }
    $y = [int](4.5 * $lineHeight)
    Measure-GridAction 'ctrl-click' { $session.Click($grid, $x, $y, 8) } @{ x = $x; y = $y; expected_row = 3; expected_selection = 2 }
    $y = [int](7.5 * $lineHeight)
    Measure-GridAction 'shift-click' { $session.Click($grid, $x, $y, 4) } @{ x = $x; y = $y; expected_row = 6; expected_selection = 4 }
    Measure-GridAction 'drag-preview' {
        $session.Mouse($grid, 0x201, $x, (2.5 * $lineHeight), 1)
        $session.Mouse($grid, 0x200, $x, (7.5 * $lineHeight), 1)
    } @{ expected_drag = 'preview:6'; expected_row = 1 }
    Measure-GridAction 'drag-reverse' {
        $session.Mouse($grid, 0x200, $x, (4.5 * $lineHeight), 1)
    } @{ expected_drag = 'preview:3'; expected_row = 1 }
    Measure-GridAction 'drag-release' {
        $session.Mouse($grid, 0x202, $x, (4.5 * $lineHeight), 0)
    } @{ expected_drag = 'commit:3'; expected_row = 3 }
    Measure-GridAction 'fold-start' { $session.Click($grid, $x, (8.5 * $lineHeight), 0) } @{ expected_row = 7 }
    Measure-GridAction 'skip-fold' { $session.Key($grid, 0x28) } @{ expected_row = 11 }
    Measure-GridAction 'expand' { $session.Click($grid, 4, (8.5 * $lineHeight), 0) }
    Measure-GridAction 'collapse' { $session.Click($grid, 4, (8.5 * $lineHeight), 0) }
    Measure-GridAction 'rapid' { 1..4 | ForEach-Object { $session.Key($grid, 0x28) } } @{ inputs = 4 }
    Measure-GridAction 'page-down' { $session.Key($grid, 0x22) }
    Measure-GridAction 'end' { $session.Key($grid, 0x23) } @{ expected_row = $RowCount - 1 }
    Measure-GridAction 'home' { $session.Key($grid, 0x24) } @{ expected_row = 0 }
    Measure-GridAction 'scroll-page' { $null = $session.ScrollGridPageDown() }
    Measure-GridAction 'edge' { $session.InvalidateBands($grid, $width, @(0, 1, $lineHeight, ($lineHeight + 1))) }
    if ($height -ge 504) {
        Measure-GridAction 'sparse' { $session.InvalidateBands($grid, $width, @(80, 104, 480, 504)) }
    }
}

function Get-GridDialogueLines($path, $count) {
    # Select-Object can abandon a lazy ReadLines enumerator with the file still
    # open. Get-Content closes its reader before the next save replaces the ASS.
    Get-Content -LiteralPath $path -Encoding utf8 | Where-Object { $_.StartsWith('Dialogue:') } | Select-Object -First $count
}

function Test-MultiEdit {
    $result.multi_edit_selection = $MultiEditSelection
    if ($MultiEditSelection -eq 'Scrolled') {
        Measure-GridAction 'scroll-page' { $null = $session.ScrollGridPageDown() }
    }
    $offset = switch ($MultiEditSelection) { 'Adjacent' { 1 } 'Folded' { 8 } default { 4 } }
    $target = $session.Scroll($scrollbar).Position + $offset
    if ($foldFixture) { $target += 3 } # Rows 8 through 10 are hidden.
    if ($target + 1 -ge $RowCount -or ($offset + 2) * $lineHeight -gt $height) { throw 'MultiEdit needs room for the target and a neighbor.' }
    $count = $target + 2
    $inputLines = Get-GridDialogueLines (Join-Path $outputPath 'input.ass') $count
    $texts = @($inputLines | ForEach-Object { $_.Split(',', 10)[9] })
    Measure-GridAction 'ctrl-click' {
        $session.Click($grid, ($contentWidth / 2), (($offset + 1.5) * $lineHeight), 8)
    } @{ expected_row = $target; expected_selection = 2 }
    $session.Click($editor, 3, 8, 0)
    $session.Key($editor, 0x24)
    $session.WaitForPaint($grid, $editor, $IntervalMs)
    foreach ($action in 'type-burst', 'undo', 'redo') {
        if ($action -eq 'type-burst') {
            Measure-GridAction $action { foreach ($key in 65..67) { $session.Key($editor, $key) } } @{ inputs = 3 }
        } else {
            $command = if ($action -eq 'undo') { 'Undo' } else { 'Redo' }
            Measure-GridAction $action { $session.MenuCommand($command) }
        }
        $session.MenuCommand('Save Subtitles')
        $session.WaitForPaint($grid, $editor, 50)
        $lines = Get-GridDialogueLines $fixturePath $count
        foreach ($row in 0..($count - 1)) {
            $expected = if ($action -ne 'undo' -and $row -in 0, $target) { 'abc' + $texts[$target] } else { $texts[$row] }
            if ($lines[$row].Split(',', 10)[9] -cne $expected) { throw "Unexpected saved row $row after $action." }
        }
    }
}

function Test-GridMetadata {
    $controls = @($visible | Where-Object Parent -eq $box.Handle)
    $combos = @($controls | Where-Object Class -eq 'ComboBox' | Sort-Object { $_.Bounds.Left })
    if ($combos.Count -ne 2) { throw 'Expected actor and effect combo boxes.' }
    $actor, $effect = foreach ($combo in $combos) {
        (Get-ProbeControl @($visible | Where-Object { $_.Parent -eq $combo.Handle -and $_.Class -eq 'Edit' }) 'combo edit').Handle
    }
    $comment = (Get-ProbeControl @($controls | Where-Object Text -eq '&Comment') 'comment').Handle
    $exactButton = (Get-ProbeControl @($controls | Where-Object Text -eq 'E&xact') 'exact time').Handle
    $assButton = (Get-ProbeControl @($controls | Where-Object Text -eq 'A&SS') 'ASS time').Handle
    function Set-ProbeField($handle, $key, $change, [string] $expected, [switch] $append) {
        if (!$append) { $session.SelectAll($handle) }
        $field = if ($handle -eq $actor) { 'actor' } else { 'effect' }
        Measure-GridAction 'metadata' -ComboEdit $handle -Details @{
            change = $change; field = $field; key = $key; expected = $expected
        }
    }
    function Select-ProbeRow($row) {
        $session.Click($grid, ($contentWidth / 2), (($row + 1.5) * $lineHeight), 0)
        $session.WaitForPaint($grid, $editor, $IntervalMs)
    }
    Set-ProbeField $actor 65 'shrink-tie' 'a'
    Select-ProbeRow 1
    Set-ProbeField $actor 67 'shrink-last' 'c'
    foreach ($i in 1..7) {
        Set-ProbeField $actor 87 'grow' ('c' + 'w' * $i) -Append
    }
    Select-ProbeRow 0
    foreach ($i in 1..$Steps) {
        $key = 65 + ($i % 2)
        Set-ProbeField $actor $key 'stable' ('ab'[$i % 2])
    }
    Set-ProbeField $effect 88 'effect' 'x'
    Measure-GridAction 'metadata' { $session.PressButton($comment) } @{ change = 'comment' }
    function Assert-SavedMetadata($stage, $actors, $isComment) {
        $session.MenuCommand('Save Subtitles')
        $session.WaitForPaint($grid, $editor, 50)
        $lines = @(Get-Content -LiteralPath $fixturePath -Encoding utf8 | Where-Object { $_ -match '^(Dialogue|Comment):' } | Select-Object -First 3)
        foreach ($row in 0..2) {
            $fields = $lines[$row].Split(',', 10)
            $kind = if ($row -eq 0 -and $isComment) { 'Comment' } else { 'Dialogue' }
            $fx = if ($row -eq 0) { 'x' } else { 'fx' }
            if (!$fields[0].StartsWith($kind) -or $fields[4] -cne $actors[$row] -or $fields[8] -cne $fx) {
                throw [IO.InvalidDataException]::new("Saved row $row after $stage expected $kind, actor '$($actors[$row])', effect '$fx'. Got '$($fields[0])', actor '$($fields[4])', effect '$($fields[8])'.")
            }
        }
    }
    $third = if ($MetadataActors -eq 'Distinct') { 'id00002' } else { 'ii' }
    $actors = @(([char]($key + 32)).ToString(), 'cwwwwwww', $third)
    Assert-SavedMetadata 'comment' $actors $true
    if ($VerifyGridSurface) {
        Measure-GridAction 'undo' { $session.MenuCommand('Undo') }
        Assert-SavedMetadata 'undo' $actors $false
        Measure-GridAction 'redo' { $session.MenuCommand('Redo') }
        Assert-SavedMetadata 'redo' $actors $true
        $session.Click($grid, ($contentWidth / 2), (3.5 * $lineHeight), 8)
        $session.WaitForPaint($grid, $editor, $IntervalMs)
        Set-ProbeField $actor 68 'multiple' 'd'
        Assert-SavedMetadata 'multiple' @('d', 'cwwwwwww', 'd') $true
    }
}

function Invoke-GridScenario {
    $session.Resize($BaseWidth, $BaseHeight)
    $windows = $session.WaitForGridStartup($BaseWidth, $BaseHeight, $watch, $TimeoutSeconds)
    $windows | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath (Join-Path $outputPath 'windows.json')
    $visible = @($windows | Where-Object Visible)
    $grid = $session.GridWindow()
    $box = Get-ProbeControl @($visible | Where-Object Text -eq 'SubsEditBox') 'edit box'
    $editor = (Get-ProbeControl @($visible | Where-Object { $_.Parent -eq $box.Handle -and $_.Text -eq 'stcwindow' }) 'STC').Handle
    $scrollbar = (Get-ProbeControl @($visible | Where-Object { $_.Parent -eq $grid -and $_.Class -eq 'ScrollBar' }) 'grid scrollbar').Handle
    $client = $session.Client($grid)
    $width = $client.Right
    $height = $client.Bottom
    $contentWidth = $width - $session.Client($scrollbar).Right
    # BaseGrid::AdjustScrollbar sets nPage to floor(client height / line height).
    $page = $session.Scroll($scrollbar).Page
    if ($page -le 1) { throw 'Grid scrollbar has no visible page.' }
    $lineHeight = [int][Math]::Floor($height / $page)
    if ($lineHeight - 1 -gt $height / ($page + 1)) {
        throw 'Ambiguous line height from scrollbar. Use a taller -BaseHeight.'
    }
    $result.loaded_modules = @($session.Process.Modules | ForEach-Object ModuleName | Sort-Object)
    $result.scenario = $Scenario
    $result.backend_requested = $Backend
    $result.trace_categories = $env:AEGISUB_PERF_TRACE
    $result.checkout = (git rev-parse HEAD)
    $result.build_config = $BuildConfig
    $result.build_config_source = if ($BuildConfig) { 'parameter' } else { 'unknown' }
    if (!$BuildConfig -and (Split-Path (Split-Path $executablePath) -Leaf) -in 'Debug', 'Release', 'RelWithDebInfo', 'MinSizeRel') {
        $result.build_config = Split-Path (Split-Path $executablePath) -Leaf
        $result.build_config_source = 'directory'
    }
    $result.executable_version = [Diagnostics.FileVersionInfo]::GetVersionInfo($executablePath).ProductVersion
    $result.executable = $executablePath
    $result.repeat_grid_text = [bool]$RepeatGridText
    $result.fixture_sha256 = (Get-FileHash -LiteralPath $fixturePath).Hash
    $result.dpi = [ResizeProbeDesktop]::GetDpiForWindow($session.MainWindow)
    $result.window = @{ width = $BaseWidth; height = $BaseHeight; client = $session.Client($session.MainWindow); editor = $session.Client($editor) }
    $result.grid = @{ width = $width; height = $height; content_width = $contentWidth; line_height = $lineHeight;
        columns = @('line', 'start', 'end', 'cps', 'style', 'text'); fold = $foldFixture; hide_overrides = $HideOverrides;
        grid_font = $config.Subtitle.Grid['Font Face']; grid_pt = $config.Subtitle.Grid['Font Size'];
        editor_font = 'wxSYS_DEFAULT_GUI_FONT'; editor_pt = $config.Subtitle['Edit Box']['Font Size'] }
    if ($Scenario -eq 'Metadata') {
        $result.grid.metadata_actors = $MetadataActors
        $result.grid.columns = @('line_number','layer','start','end','cps','style','actor','effect','margin_left','margin_right','margin_vertical','text')
    }
    if ($VerifyGridSurface) {
        $previousSurface = @{ path = Join-Path $outputPath 'initial.bmp' }
        if ($session.CaptureGrid($previousSurface.path) -le 16) { throw 'Initial grid surface is blank or unavailable.' }
    }
    switch ($Scenario) {
        'Down' {
            $session.Click($grid, ($contentWidth / 2), (1.5 * $lineHeight), 0)
            $session.WaitForPaint($grid, $editor, $IntervalMs)
            for ($i = 1; $i -le $Steps; ++$i) {
                Measure-GridAction 'down' { $session.Key($grid, 0x28) } @{ expected_row = $i }
            }
        }
        'Click' {
            if ($ClickGap -ge $RowCount -or ($ClickGap + 2) * $lineHeight -gt $height) { throw 'ClickGap exceeds visible rows.' }
            for ($i = 0; $i -lt $Steps; ++$i) {
                $row = if ($i % 2) { 0 } else { $ClickGap }
                $x = [int]($contentWidth / 2)
                $y = [int](($row + 1.5) * $lineHeight)
                Measure-GridAction 'click' { $session.Click($grid, $x, $y, 0) } @{ x = $x; y = $y; expected_row = $row }
            }
        }
        'MultiEdit' { Test-MultiEdit }
        'Metadata' {
            try { Test-GridMetadata }
            catch [IO.InvalidDataException] {
                # Preserve the offending edit and let the host close normally to flush its trace.
                $result.verification_error = $_.Exception.Message
                if ($result.first_divergence) {
                    $session.MenuCommand('Save Subtitles')
                    $session.WaitForPaint($grid, $editor, 50)
                }
            }
        }
        'Type' {
            $session.Click($editor, 3, 8, 0)
            $session.Key($editor, 0x24)
            $session.WaitForPaint($grid, $editor, $IntervalMs)
            $typed = ''
            for ($i = 0; $i -lt $Steps; ++$i) {
                $ch = 'abcdefg'[$i % 7]
                $typed += $ch
                Measure-GridAction 'char' { $session.Key($editor, [int][char]::ToUpperInvariant($ch)) } @{ char = [string]$ch }
            }
        }
        'TimeDrag' {
            $sash = Get-ProbeControl @($visible | Where-Object Text -eq 'sashWindow') 'audio sash'
            $panel = Get-ProbeControl @($visible | Where-Object { $_.Parent -eq $sash.Handle -and $_.Text -eq 'panel' }) 'audio panel'
            $audio = (Get-ProbeControl @($visible | Where-Object { $_.Parent -eq $panel.Handle -and $_.Text -eq 'panel' }) 'waveform').Handle
            # Horizontal zoom 0 is 50 px/s. Grab the end of the active line at 1.70 s.
            $y = [int]($session.Client($audio).Bottom / 2)
            $session.Mouse($audio, 0x201, 85, $y, 1)
            for ($i = 0; $i -lt $Steps; ++$i) {
                $x = 91 + [Math]::Abs(10 - ($i % 20))
                Measure-GridAction 'time-drag' { $session.Mouse($audio, 0x200, $x, $y, 1) } @{ x = $x; y = $y; end_ms = $x * 20 }
            }
            $session.Mouse($audio, 0x202, $x, $y, 0)
            if ($VerifyGridSurface) {
                Measure-GridAction 'undo' { $session.MenuCommand('Undo') }
                Measure-GridAction 'redo' { $session.MenuCommand('Redo') }
            }
        }
        'Bands' { Invoke-GridBands }
        'Pixels' { Invoke-GridPixels }
        'VideoPixels' {
            $canvas = Get-ProbeControl @($visible | Where-Object Class -eq 'wxGLCanvas') 'video canvas'
            $slider = Get-ProbeControl @($visible | Where-Object { $_.Parent -eq $canvas.Parent -and $_.Text -eq 'panel' -and $_.Bounds.Top -ge $canvas.Bounds.Bottom }) 'video slider'
            $size = $session.Client($slider.Handle)
            Measure-GridAction 'video-select' { $session.Click($grid, ($contentWidth / 2), (3.5 * $lineHeight), 0) }
            foreach ($fraction in 0.8, 0.2) {
                Measure-GridAction 'video-seek' { $session.Click($slider.Handle, ($size.Right * $fraction), ($size.Bottom / 2), 0) } @{ fraction = $fraction }
            }
        }
    }
    $result.start_ns = $stepResults[0].start_ns
    $result.end_ns = $stepResults[-1].end_ns
    $result.steps = $stepResults.Count
    if ($Scenario -in @('Type', 'TimeDrag', 'Pixels')) {
        # Save only this run's disposable ASS after measurement. Verify that input
        # went through Scintilla/audio timing and reached the subtitle model.
        $session.MenuCommand('Save Subtitles')
        $session.WaitForPaint($grid, $editor, 50)
        $first = Get-GridDialogueLines $fixturePath 1
        $fields = $first.Split(',', 10)
        if ($Scenario -eq 'Type') {
            $original = Get-GridDialogueLines (Join-Path $outputPath 'input.ass') 1
            if ($fields[9] -cne ($typed + $original.Split(',', 10)[9])) { $result.verification_error = 'Typed characters did not reach the saved subtitle intact.' }
        }
        if ($Scenario -eq 'TimeDrag') {
            $result.saved_end = $fields[2]
            if ($fields[2] -ne [TimeSpan]::FromMilliseconds($x * 20).ToString('h\:mm\:ss\.ff')) { $result.verification_error = "Unexpected saved end time $($fields[2])." }
        }
    }
    if ($VerifyGridSurface -and !$result.first_divergence) {
        $result.different_pixels = ($stepResults.surface.different_pixels | Measure-Object -Sum).Sum
        if ($result.different_pixels -and !$result.verification_error) {
            $result.verification_error = 'Grid surface differs from full repaint. See steps.json and the corresponding BMP files.'
        }
    }
}
