function GridCost-Drawn($State, [int] $Frame) {
    $video = $State.video
    return $video.loaded -and !$video.opening -and !$video.failed -and $video.current_frame_drawn -and
        !$video.frame_pending -and !$video.subtitles_pending -and $video.requested_frame -eq $Frame -and
        $video.displayed_frame -eq $Frame -and $video.drawn_frame_number -eq $Frame -and
        $video.upload_revision -eq $video.drawn_revision
}

function Entry-Scenario {
    $config = @{
        App = @{ Language = 'en_US'; 'First Start' = $false; Auto = @{ Save = $false; Backup = $false; 'Save on Every Change' = $false; 'Load Linked Files' = 1 } }
        Discord = @{ Enabled = $false }
        Subtitle = @{ Grid = @{ 'Focus Allow' = $true; 'Highlight Subtitles in Frame' = $true; 'Show Folding Column' = $true } }
        Video = @{ 'Subtitle Sync' = $false }
    }
    $config | ConvertTo-Json -Depth 10 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $keys = @{ Default = @{ 'subtitle/open' = @('Ctrl-O'); 'edit/undo' = @('Ctrl-Z'); 'video/frame/next' = @('Ctrl-F12') } }
    $keys | ConvertTo-Json -Depth 6 | Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM

    $template = Get-Content -Raw -LiteralPath (Join-Path $repo 'tests/smoke/fixtures/gacui/entry-visual-workflow.ass.in')
    $header = (@($template -split '\r?\n' | Where-Object { $_ -notmatch '^(Dialogue|Comment):' }) -join "`n").TrimEnd()
    $script:gridStyles = @($header -split '\r?\n' | Where-Object { $_ -cmatch '^Style:' })
    $result.grid_cost = @()
    $null = Entry-Start 'grid-cost'
    foreach ($rows in 8, 320) {
        $session.Resize(1920, 1000)
        $events = @(for ($i = 0; $i -lt $rows; $i++) {
            $start = if ($i % 2) { '0:00:00.04' } else { '0:00:00.00' }
            "Dialogue: 0,$start,0:00:03.00,Default,Actor $i,11,12,13,Effect,Measurement row $i"
        })
        $events[2] = $events[2].Replace('Measurement row', '{=0}Measurement row')
        $events[5] = $events[5].Replace('Measurement row', '{=1}Measurement row')
        $path = Join-Path $outputPath "measurement-$rows.ass"
        $fold = "[Aegisub Extradata]`nData: 0,_aegi_folddata,e0;1;101`nData: 1,_aegi_folddata,e1;1;101`n"
        [IO.File]::WriteAllText($path, $header + "`n" + ($events -join "`n") + "`n`n" + $fold)
        Entry-Picker $path
        $loaded = Grid-Wait "$rows-load" { param($s) $s.document.path -ceq $path -and $s.grid.total_rows -eq $rows - 3 }
        Grid-Content $loaded $events 0 @(0)
        if (!$loaded.state.grid.folding.groups[0].collapsed) { throw 'The cost fixture must load a collapsed persisted group.' }

        Grid-Focus $loaded 0
        $before = Grid-Observe "$rows-selection-before"
        Entry-Key 'Down'
        $selected = Grid-Wait "$rows-selection-after" { param($s) $s.document.active_row -eq 1 }
        Grid-Content $selected $events 1 @(1)
        Grid-NoSizingWork $selected $before

        Entry-ClickTarget (Grid-Field $selected 'body')
        Entry-Key 'Ctrl+End'
        $before = Grid-Observe "$rows-edit-before"
        $null = Entry-Request 'IO' $before.state.window_id '!Type: Ω'
        $edited = Grid-Wait "$rows-edit-after" { param($s) $s.document.committed_revision -gt $before.state.document.committed_revision }
        $changed = @($events)
        Grid-EditEvent $changed 1 9 'Measurement row 1 Ω'
        Grid-Content $edited $changed 1 @(1)
        Grid-NoSizingWork $edited $before
        Entry-Key 'Ctrl+Z'
        $restored = Grid-Wait "$rows-edit-reverted" { param($s) !$s.document.modified -and $s.document.can_redo }
        Grid-Content $restored $events 1 @(1)

        Entry-Menu 'Video' 'Use Dummy Video...'
        $null = Entry-Wait { param($t) @($t.SubWindows | Where-Object title -CEQ 'Dummy video options').Count -eq 1 }
        Entry-Click 'OK' 'Dummy video options'
        $before = Grid-Wait "$rows-frame-before" { param($s) GridCost-Drawn $s 0 }
        Entry-Key 'Ctrl+F12'
        $frame = Grid-Wait "$rows-frame-after" { param($s) GridCost-Drawn $s 1 }
        if ($frame.state.video.source_generation -ne $before.state.video.source_generation -or $frame.state.video.drawn_revision -le $before.state.video.drawn_revision) {
            throw 'The frame sample must advance the drawn frame of the existing source.'
        }
        Grid-PreserveEditor $frame $before
        Grid-NoSizingWork $frame $before

        $before = Grid-Observe "$rows-resize-before"
        $session.Resize(1510, 930)
        $resized = Grid-Wait "$rows-resize-after" { param($s) $s.video.native_client_bounds.x2 -ne $before.state.video.native_client_bounds.x2 }
        if ($rows -eq 320) { $null = Grid-Geometry $resized }
        foreach ($column in $resized.state.grid.columns) { $null = Grid-Target $resized $column.bounds }
        Grid-PreserveEditor $resized $before
        Grid-NoSizingWork $resized $before
        $geometry = Grid-MainClient $resized
        $result.grid_cost += [ordered]@{ rows = $rows; dpi = $geometry.dpi; renderer = $resized.state.video.renderer_backend }

        $before = Grid-Observe "$rows-fold-before"
        $foldRow = @($before.state.grid.rows | Where-Object { $_.index -eq 2 -and $_.fold_start })
        if ($foldRow.Count -ne 1 -or !$foldRow[0].collapsed) { throw 'Fold timing requires the realized collapsed start row.' }
        Entry-ClickTarget (Grid-Target $before $foldRow[0].fold_bounds)
        $expanded = Grid-Wait "$rows-fold-after" { param($s) $s.grid.total_rows -eq $rows -and !$s.grid.folding.groups[0].collapsed }
        $unfolded = @($events)
        foreach ($boundary in @(@(2, 0), @(5, 1))) {
            $source, $endFlag = $boundary
            $marker = @($expanded.state.ass.extradata | Where-Object { $_.key -ceq '_aegi_folddata' -and $_.value -ceq "$endFlag;0;101" })
            if ($marker.Count -ne 1) { throw 'Expected one persisted expanded fold marker per boundary.' }
            $unfolded[$source] = $events[$source].Replace("{=$endFlag}", "{=$($marker[0].id)}")
        }
        Grid-Content $expanded $unfolded 1 @(1)
        if (($expanded.state.ass.row_ids -join ',') -cne ($before.state.ass.row_ids -join ',')) { throw 'Fold projection changed source line identities.' }
        Entry-Evidence "EntryGridCost${rows}Rows" $expanded.tree
        Entry-Key 'Ctrl+Z'
        $null = Grid-Wait "$rows-fold-reverted" { param($s) !$s.document.modified -and $s.grid.folding.groups[0].collapsed }
        Entry-Menu 'Video' 'Close Video'
        $null = Grid-Wait "$rows-video-closed" { param($s) !$s.video.loaded }
    }
    Entry-Stop
}
