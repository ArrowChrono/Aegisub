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
    $state = Wait-State { param($s) $s.collector_open -and $s.busy_run_count -eq $run -and !$s.running -and $s.busy_verified -and $s.log -match 'Search complete\.' }
    if (!$state.controls.start.enabled -or !$state.controls.close.enabled -or $state.controls.mode3.enabled) { throw 'Completed collector did not restore wx controls or incorrectly enabled deferred ZIP.' }
    return $state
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
