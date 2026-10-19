function Collector-Pristine($State, [long] $Revision) {
    if (!$State.pristine -or $State.revision -ne $Revision -or $State.modified -or $State.can_undo -or $State.errors.Count -ne 0 -or $State.attachment_count -ne 4) {
        throw 'Font Collector mutated subtitle events/attachments/history or reported an unexpected owner error.'
    }
}
function Collector-Capture {
    $before = Wait-State { param($s) $s.collector_open -and !$s.running }
    Resample-Key 'start' '!KeyPress:F12'
    $null = Wait-State { param($s) $s.captures.Count -eq ($before.captures.Count + 1) }
}
function Collector-Run {
    $before = Wait-State { param($s) $s.collector_open -and !$s.running }
    $run = $before.busy_run_count + 1
    Resample-Click 'start'
    $state = Wait-State { param($s) $s.busy_run_count -eq $run }
    $nextProbe = 0
    $probes = 0
    while ($true) {
        Check-Process
        Collector-Pristine $state $before.revision
        if (!$state.collector_open -or $state.collector_pending -or $state.generation -ne $before.generation -or
            $state.busy_run_count -ne $run -or !$state.busy_verified -or $state.owner_enabled) {
            throw 'Active collector changed its modal owner, generation or collection run.'
        }
        if ($state.running) {
            foreach ($name in @('mode0','mode1','mode2','mode3','matcher0','matcher1','destination','browse','start','close')) {
                if ($state.controls.$name.enabled) { throw "Busy collector enabled $name before completion." }
            }
        } elseif ($state.log -notmatch 'Search complete\.' -or !$state.controls.start.enabled -or
            !$state.controls.close.enabled -or $state.controls.mode3.enabled) {
            throw 'Completed collector did not report completion, restore wx controls or keep deferred ZIP disabled.'
        }
        if ($watch.ElapsedMilliseconds -ge $nextProbe -or !$state.running) {
            $id = Resample-WindowId $state.targets.start
            if ($id -cne [string]$before.targets.start.window_id) { throw 'Live Controls response changed the collector native host.' }
            Check-Process
            $probes++
            [ordered]@{ run = $run; generation = $state.generation; running = $state.running;
                scene_elapsed_ms = $watch.ElapsedMilliseconds; controls_request = $script:requestNumber; probes = $probes } |
                ConvertTo-Json -Compress | Add-Content -LiteralPath (Join-Path $outputPath "collector-wait-$run.jsonl") -Encoding utf8NoBOM
            $nextProbe = $watch.ElapsedMilliseconds + 1000
        }
        if (!$state.running) { return $state }
        Start-Sleep -Milliseconds 100
        $state = Wait-State { param($s) $true }
    }
}
function Collector-VerifyFiles($State, [string] $Folder) {
    $paths = @([regex]::Matches($State.log, "Found font: '[^']+' at '([^']+)'") | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)
    if ($paths.Count -lt 2) { throw 'prerequisite_missing: representative Windows multi-font catalog did not resolve two distinct real font files.' }
    $manifest = foreach ($source in $paths) {
        $destination = Join-Path $Folder ([IO.Path]::GetFileName($source))
        if (!(Test-Path -LiteralPath $source -PathType Leaf) -or !(Test-Path -LiteralPath $destination -PathType Leaf)) { throw 'Collector log/file-system source or destination is absent.' }
        $original = Get-FileHash -LiteralPath $source -Algorithm SHA256
        $copied = Get-FileHash -LiteralPath $destination -Algorithm SHA256
        if ($original.Hash -cne $copied.Hash) { throw 'Copied real font bytes differ from the resolved platform source.' }
        [ordered]@{ file = [IO.Path]::GetFileName($source); sha256 = $copied.Hash; bytes = (Get-Item -LiteralPath $destination).Length }
    }
    $manifest | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $Folder 'font-manifest.json') -Encoding utf8NoBOM
}
function Collector-Scenario {
    $baseState = Wait-State { param($s) !$s.collector_open -and $s.geometry_ready -and $s.targets.collector }
    $revision = $baseState.revision
    Collector-Pristine $baseState $revision
    $input = Join-Path $outputPath 'collector-input.ass'
    $hash = (Get-FileHash -LiteralPath $input -Algorithm SHA256).Hash
    Resample-Click 'collector'
    $initial = Wait-State { param($s) $s.collector_open -and $s.geometry_ready -and $s.controls.mode0.selected }
    if ($initial.owner_enabled -or $initial.controls.destination.enabled -or $initial.controls.browse.enabled -or $initial.controls.mode3.enabled -or !$initial.controls.mode2.enabled) { throw 'Initial wx availability/destination/modal policy differs.' }
    Collector-Capture
    $checked = Collector-Run
    Collector-Pristine $checked $revision
    if ($checked.log -notmatch "Found font: 'Arial'" -or $checked.log -notmatch "Found font: 'Courier New'") { throw 'prerequisite_missing: actual Windows Arial/Courier New catalog required.' }
    if ($checked.log -notmatch "Missing font: 'Aegisub Definitely Missing HTTP Font'" -or $checked.log -notmatch "Missing style: 'AbsentStyle'") { throw 'Real font/style diagnostics did not preserve wx diagnostic scope.' }
    $folder = Join-Path $outputPath 'collected-fonts'
    if (Test-Path -LiteralPath $folder) { throw 'Availability-only action unexpectedly created its destination.' }
    $result.assertions += 'Read-only availability resolves actual Arial/Courier New variants, missing font/style diagnostics; real ASS font attachments and document history remain pristine; busy controls and native Close disabled'
    Resample-Click 'mode1'
    $null = Wait-State { param($s) $s.controls.mode1.selected -and $s.controls.destination.enabled -and $s.controls.browse.enabled }
    Resample-Type 'destination' 'collected-fonts'
    $copied = Collector-Run
    Collector-Pristine $copied $revision
    if ($copied.log -notmatch 'Done\. All fonts copied\.') { throw 'Folder copy did not report actual successful collection.' }
    Collector-VerifyFiles $copied $folder
    Collector-Capture
    $repeat = Collector-Run
    if ($repeat.log -notmatch 'already exists on destination') { throw 'Repeated collection did not preserve existing-file diagnostics.' }
    Collector-VerifyFiles $repeat $folder
    $result.assertions += 'Real multi-font folder output hashes match independently read platform source files; second run recognizes existing files without corrupting bytes'
    Resample-Click 'matcher1'
    Resample-Click 'mode0'
    $libass = Collector-Run
    Collector-Pristine $libass $revision
    if ($libass.log -notmatch '(?i)libass') { throw 'Selected libass matcher did not identify its actual provider.' }
    Resample-Click 'mode2'
    $script = Collector-Run
    Collector-Pristine $script $revision
    if ($script.controls.destination.enabled -or $script.controls.browse.enabled -or $script.log -notmatch 'Done\. All fonts copied\.') { throw 'Subtitle-folder collection destination or real-copy result differs.' }
    Collector-VerifyFiles $script $outputPath
    Collector-Capture
    Resample-Click 'close'
    $null = Wait-State { param($s) !$s.collector_open -and !$s.collector_pending -and $s.owner_enabled }
    Resample-Click 'collector'
    $reopened = Wait-State { param($s) $s.collector_open -and $s.generation -eq 2 -and $s.controls.mode2.selected -and $s.controls.matcher1.selected }
    Collector-Pristine $reopened $revision
    Resample-Key 'start' '!KeyPress:Esc'
    $final = Wait-State { param($s) !$s.collector_open -and !$s.collector_pending -and $s.owner_enabled }
    Collector-Pristine $final $revision
    if ((Get-FileHash -LiteralPath $input -Algorithm SHA256).Hash -cne $hash) { throw 'Read-only collector changed the source ASS bytes.' }
    $result.assertions += 'Actual libass matcher and subtitle-folder copy; persisted action/matcher survive modal close/reopen; Escape restores owner; source ASS SHA256 and four real font attachments unchanged'
}
