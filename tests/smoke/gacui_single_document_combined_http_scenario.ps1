. (Join-Path $PSScriptRoot 'gacui_entry_native_window.ps1')

$script:singleDocumentCases=@(
    'EntrySingleDocumentRestoresExternalWithCurrentPairedDraw',
    'EntrySingleDocumentSwatchCancelCommitAndHistoryCompose',
    'EntrySingleDocumentPlaybackAndOwnedDeviceSubstitutesCompose',
    'EntrySingleDocumentCatalogReloadAndSaveAsRebasePreservePrimary',
    'EntrySingleDocumentQuickSourceRereadAndProviderDrawPreservePrimary',
    'EntrySingleDocumentNormalRestartAndEmbeddedSelectionPersist',
    'EntrySingleDocumentSaveUiOffOmitsSecondarySelectionWithoutChangingPrimary',
    'EntrySingleDocumentHiddenRestartAndChangedMediaRequireReselection',
    'EntrySingleDocumentRefusedAutoloadRetiresPendingSecondaryAfterExplicitVideo',
    'EntrySingleDocumentUiOffNormalRestartDoesNotRestoreSecondarySelection',
    'EntrySingleDocumentQueuedSecondaryRestoreDefersObservedExternalReload',
    'EntrySingleDocumentAdvancedSecondaryPublicationDefersObservedExternalReload',
    'EntrySingleDocumentDeferredExternalReloadRetainsPublishedSecondaryAndMedia'
)
. (Join-Path $PSScriptRoot 'gacui_single_document_text_drag_http_scenario.ps1')
function SingleDocument-Require([bool]$Condition,[string]$Message) {if(!$Condition){throw $Message}}
function SingleDocument-Project([string]$Path) {
    $properties=@{};$inside=$false
    foreach($line in [IO.File]::ReadAllLines($Path,[Text.Encoding]::UTF8)) {
        if($line -match '^\[(.*)\]$') {$inside=$Matches[1] -ceq 'Aegisub Project Garbage';continue}
        if($inside -and $line -match '^([^:]+): ?(.*)$') {
            if($properties.ContainsKey($Matches[1])){throw 'Combined saved project contains a duplicate property.'}
            $properties[$Matches[1]]=$Matches[2]
        }
    }
    return $properties
}
function SingleDocument-RequireUiOffFile([string]$Path,$State) {
    $properties=SingleDocument-Project $Path
    foreach($key in @('Secondary Subtitles File','Secondary Subtitles Source','Secondary Subtitles Track','Secondary Subtitles Codec','Secondary Subtitles File Identity')) {
        SingleDocument-Require (!$properties.ContainsKey($key)) ('Disabled Save UI State retained '+$key)
    }
    $lines=[IO.File]::ReadAllLines($Path,[Text.Encoding]::UTF8)
    SingleDocument-Require ((@($lines|Where-Object {$_ -match '^(Dialogue|Comment):'}) -join "`n") -ceq ($State.ass.events -join "`n") -and
        (@($lines|Where-Object {$_ -match '^Style:'}) -join "`n") -ceq ($State.ass.styles -join "`n")) 'Disabled Save UI State changed the complete ASS events or styles.'
    SingleDocument-Require ($properties.ContainsKey('Video File') -and
        [IO.Path]::GetFullPath($properties['Video File'],[IO.Path]::GetDirectoryName($Path)) -ceq $State.video.path) 'Disabled Save UI State lost the independent associated video reference.'
    return $properties
}
function SingleDocument-DisableSaveUiState($Before) {
    SingleDocument-Require ((Entry-Config).App.'Save UI State' -eq $true) 'The composed UI-off test must start from the enabled policy.'
    $null=Entry-Preferences;Entry-Page 'General'
    Entry-ClickTarget (Entry-Field 'Save UI state in subtitles files' 'Preferences' 'CheckBox')
    Entry-Click 'Apply' 'Preferences'
    $null=Entry-Wait {param($t) (Entry-Config).App.'Save UI State' -eq $false}
    $null=Entry-ClosePreferences
    $after=Grid-Observe 'single-ui-off-applied'
    Project-PreserveMain $after $Before
    return $after
}
function SingleDocument-Catalog([int]$Size) {
    $directory=Join-Path $outputPath 'profile/user/catalog';New-Item $directory -ItemType Directory -Force|Out-Null
    $line='Style: Default,Arial,'+$Size+',&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1'
    $temporary=Join-Path $directory 'single-document.tmp';$path=Join-Path $directory 'single-document.sty'
    [IO.File]::WriteAllText($temporary,$line+"`r`n",[Text.UTF8Encoding]::new($true));[IO.File]::Move($temporary,$path,$true)
}
function SingleDocument-Source([string]$Id,[string]$Path,[string]$Body,[int]$Rows,[switch]$Hidden) {
    $sample=Grid-Wait $Id {
        param($s)
        if(!$s.secondary.loaded -or $s.secondary.path -cne $Path -or $s.secondary.ass.events.Count -ne $Rows -or
            $s.secondary.ass.events[0].Split(',',10)[9] -cne $Body -or $s.secondary.frame_pending){return $false}
        if($Hidden){return !$s.secondary.current_frame_drawn}
        return $s.video.current_frame_drawn -and $s.secondary.current_frame_drawn -and
            $s.secondary.source_revision -gt 0 -and $s.secondary.drawn_source_revision -eq $s.secondary.source_revision -and
            $s.secondary.drawn_video_source_generation -eq $s.video.source_generation -and $s.secondary.drawn_video_open_revision -eq $s.video.open_revision -and
            $s.secondary.drawn_frame_number -eq $s.video.drawn_frame_number -and
            $s.secondary.provider_preference -ceq 'libass' -and $s.secondary.provider -ceq 'libass' -and
            $s.secondary.renderer_revision -gt 0 -and $s.secondary.uploaded_renderer_revision -eq $s.secondary.renderer_revision -and
            $s.secondary.drawn_renderer_revision -eq $s.secondary.renderer_revision
    }
    if(!$Hidden) {
        $geometry=Grid-MainClient $sample
        if(!(Detached-Geometry $sample.state.video $geometry.client $geometry.dpi) -or !(Detached-Geometry $sample.state.secondary $geometry.client $geometry.dpi)){throw 'Combined paired surfaces are clipped by their actual main native host.'}
        Entry-CaptureImage $Id $sample.tree
    }
    $result.source_receipts+=@{id=$Id;process_id=$session.Process.Id;sequence=$sample.state.sequence;window_id=$sample.state.window_id;hwnd=$sample.state.hwnd;path=$sample.state.secondary.path;source_revision=$sample.state.secondary.source_revision;drawn_source_revision=$sample.state.secondary.drawn_source_revision;video_generation=$sample.state.video.source_generation;video_open_revision=$sample.state.video.open_revision;hidden=$Hidden.IsPresent;current_frame_drawn=$sample.state.secondary.current_frame_drawn}
    return $sample
}
function SingleDocument-Start([string]$Phase,[string]$Path,[switch]$ExpectSourceError) {
    $script:gridIdentity=$null
    $arguments=[string[]]@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port,$Path)
    $native=Entry-Start $Phase -Arguments $arguments -ReadyTitle ('AegisubGac | '+[IO.Path]::GetFileName($Path)) -ExpectedAutomationModals 3 -ExpectLoadError:$ExpectSourceError.IsPresent
    if($ExpectSourceError) {
        $baseline=[pscustomobject]@{process_id=$native.process_id;hwnd=$native.owner.Handle;desktop_name=$native.desktop_name}
        $proof=Entry-NativePrompt -BeforeState $baseline -Title 'AegisubGac' -ExpectedMessage 'The saved secondary subtitle source changed; select the track again' -Artifact ($Phase+'-prompt') -Choices @(2) -Choice 2
        if($proof.dialog.Handle -ne $native.load_error.Handle -or $proof.owner_after.Handle -ne $native.owner.Handle){throw 'Combined source rejection changed its actual native dialog or owner.'}
        $result.rejection_receipt=$proof
        $resumed=Entry-Window (Entry-Tree)
        if($session.ValidateEntryWindow($resumed.windowId) -ne $native.owner.Handle){throw 'Combined resumed Controls did not bind the original verified native main window.'}
    }
    $session.Resize(1920,1000)
    $ready=Grid-WaitDocumentBinding ($Phase+'-primary') $Path 1
    SingleDocument-Require (!$ready.state.document.modified -and !$ready.state.document.can_undo -and !$ready.state.document.can_redo) 'Combined fresh lifetime retained dirty state or old history.'
    return $ready
}
function SingleDocument-TrackChoice([string]$Id,$Before) {
    $title='Load embedded subtitles into the secondary subtitle strip';$message='Choose which embedded subtitle track to load into the secondary subtitle strip:'
    $labels=@('2 (S_TEXT/ASS jpn): ASS review Ω','3 (S_TEXT/UTF8 eng): UTF8 notes')
    $tree=Entry-Wait {
        param($t)
        $windows=@($t.SubWindows|Where-Object title -ceq $title);if($windows.Count -ne 1 -or !$windows[0].composition){return $false}
        $owner=$session.ValidateEntryWindow($t.MainWindow.windowId)
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
        $modal=@($tops|Where-Object {$_.Owner -eq $owner -and $_.Enabled -and $_.Class -ceq 'VczhWindow' -and $_.Text -ceq $title})
        if($modal.Count -ne 1 -or @($tops|Where-Object {$_.Handle -eq $owner -and !$_.Enabled}).Count -ne 1){throw 'Combined track selector lost its actual native modal/owner relationship.'}
        $modalClient=$session.OwnedClientBounds($modal[0].Handle);$dpi=$session.OwnedWindowDpi($modal[0].Handle)
        $bounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$modalClient.Right*96/$dpi);y2=[long][Math]::Truncate([long]$modalClient.Bottom*96/$dpi)}
        return $null -ne (Project-ListView $windows[0] $bounds $labels $message)
    }
    $window=Entry-Window $tree $title;$owner=$session.ValidateEntryWindow($tree.MainWindow.windowId)
    $modal=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Owner -eq $owner -and $_.Enabled -and $_.Visible -and $_.Text -ceq $title})
    if($modal.Count -ne 1){throw 'Combined track selector changed native identity before input.'}
    $modalClient=$session.OwnedClientBounds($modal[0].Handle);$dpi=$session.OwnedWindowDpi($modal[0].Handle)
    $bounds=[pscustomobject]@{x1=0;y1=0;x2=[long][Math]::Truncate([long]$modalClient.Right*96/$dpi);y2=[long][Math]::Truncate([long]$modalClient.Bottom*96/$dpi)}
    $view=Project-ListView $window $bounds $labels $message;if(!$view){throw 'Combined exact track labels or realized geometry were lost.'}
    $pending=Grid-Observe ($Id+'-pending');Project-PreserveMain $pending $Before
    SingleDocument-Require (!$pending.state.document.loading) 'Secondary track selection reused the primary reader owner.'
    $result.track_choice=@{process_id=$session.Process.Id;window_id=$window.windowId;hwnd=$modal[0].Handle;owner=$owner;labels=$labels;selected_track=3;geometry_ready=$true}
    Entry-CaptureImage ($Id+'-dialog') $tree -Title $title
    Entry-ClickTarget $view.targets[1];Entry-Click 'OK' $title
}
function SingleDocument-MutateVideo([string]$Path) {
    $stamp=[IO.File]::GetLastWriteTimeUtc($Path);$bytes=[IO.File]::ReadAllBytes($Path);$size=$bytes.Length
    $text=[Text.Encoding]::Latin1.GetString($bytes);$i=$text.IndexOf('UTF8 first ',[StringComparison]::Ordinal)
    if($i -lt 0 -or $text.IndexOf('UTF8 first ',$i+1,[StringComparison]::Ordinal) -ge 0){throw 'Combined media lacks its unique authored UTF8 packet.'}
    [Array]::Copy([Text.Encoding]::ASCII.GetBytes('other'),0,$bytes,$i+5,5);[IO.File]::WriteAllBytes($Path,$bytes);[IO.File]::SetLastWriteTimeUtc($Path,$stamp)
    SingleDocument-Require ((Get-Item -LiteralPath $Path).Length -eq $size -and [IO.File]::GetLastWriteTimeUtc($Path) -eq $stamp) 'Combined replacement changed path/size/mtime rather than just source content.'
}
function Assert-SingleDocumentReport($Report,[string]$Directory) {
    if($Report.status -cne 'passed' -or $Report.scenario -cne 'real-entry-single-document' -or $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or
        $Report.assertions -isnot [array] -or ($Report.assertions -join ',') -cne ($singleDocumentExpectedCases -join ',') -or $Report.failures -isnot [array] -or $Report.failures.Count){throw 'Single-document combined report lacks its exact assertions, typed exit or failure inventory.'}
    if($Report.drag_marker_receipts.Count -ne 3 -or ($Report.drag_marker_receipts.id -join ',') -cne 'single-drag-move,single-drag-copy,single-drag-cancel' -or $Report.drag_history_receipts.Count -ne 2 -or
        ($Report.drag_history_receipts.id -join ',') -cne 'single-drag-move,single-drag-copy'){throw 'Combined body drag lacks its exact marker/history inventory.'}
    foreach($r in $Report.drag_marker_receipts) {
        if($r.process_id -ne $Report.launches[0].process_id -or $r.copy -isnot [bool] -or $r.preview.count -lt $r.preview.height-1 -or $r.before.count -ge $r.preview.count-3 -or $r.clear.count -ge $r.preview.count-3){throw 'Combined body drag lacks actual before/preview/cleared native marker pixels.'}
    }
    foreach($r in $Report.drag_history_receipts) {
        if($r.process_id -ne $Report.launches[0].process_id -or $r.committed_revision -ne $r.before_revision+1 -or
            ($r.before|ConvertTo-Json -Compress) -cne ($r.undone|ConvertTo-Json -Compress) -or ($r.committed|ConvertTo-Json -Compress) -cne ($r.redone|ConvertTo-Json -Compress)){throw 'Combined body drag lacks exact one-transaction global history and bookmarks.'}
    }
    $native=@(Get-Content (Join-Path $Directory 'single-body-drag-native.jsonl')|ForEach-Object {$_|ConvertFrom-Json})
    if($native.Count -ne 10 -or ($native.receipt.Message -join ',') -cne '513,512,514,513,512,514,513,512,31,514' -or
        ($native.receipt.Flags -join ',') -cne '1,1,0,9,9,8,1,1,0,0' -or @($native|Where-Object {$_.receipt.ProcessId -ne $Report.launches[0].process_id -or
            $_.receipt.Delivered -isnot [bool] -or !$_.receipt.Delivered -or $_.receipt.NonInputDesktop -isnot [bool] -or !$_.receipt.NonInputDesktop -or
            $_.receipt.DpiRestored -isnot [bool] -or !$_.receipt.DpiRestored -or $_.receipt.PrimaryError -or $_.receipt.RestoreError -or $_.receipt.FinishedTick -ge $_.receipt.DeadlineTick}).Count){throw 'Combined body drag lacks its exact owned native pointer/cancel/late-release stream.'}
    $phases=@('single-first','single-external-restart','single-embedded-restart','single-replaced-restart','single-declined-autoload','single-ui-off-restart','single-reload-race')
    if($Report.launches.Count -ne 7 -or ($Report.launches.phase -join ',') -cne ($phases -join ',') -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 7 -or
        @($Report.launches|Where-Object {$_.exit_code -ne 0 -or $_.process_id -isnot [long] -or $_.process_id -le 0}).Count){throw 'Combined workflow did not complete seven distinct normal process lifetimes.'}
    for($i=0;$i -lt 7;$i++) {
        $proof=@(Import-Csv -LiteralPath (Join-Path $Directory ('desktop-isolation-'+$phases[$i]+'.tsv')) -Delimiter "`t")
        if($proof.Count -ne 1 -or $proof[0].pid -cne [string]$Report.launches[$i].process_id -or $proof[0].receives_input -cne '0' -or $proof[0].uoi_io_query_succeeded -cne '1' -or $proof[0].desktop_prefix_verified -cne '1'){throw 'Combined lifetime lost its actual non-input desktop receipt.'}
    }
    if($Report.source_receipts.Count -ne 10 -or @(@('rebased_external','embedded_fields_saved','hidden_restart_preserved','changed_source_rejected','ui_state_omitted','ui_off_restart_preserved','association_autoload_declined','declined_source_retired')|Where-Object {$Report.$_ -isnot [bool] -or !$Report.$_}).Count){throw 'Combined source/rebase/hidden/identity evidence is incomplete.'}
    if($Report.quick_source_order.Count -ne 3 -or $Report.owned_services.physical_audio -isnot [bool] -or $Report.owned_services.physical_audio -or $Report.owned_services.system_clipboard -isnot [bool] -or $Report.owned_services.system_clipboard -or !$Report.owned_services.final.silent_player_owned -or !$Report.owned_services.final.row_clipboard_owned -or $Report.owned_services.final.player_wrong_thread -or $Report.owned_services.final.players_created -ne 1 -or $Report.owned_services.final.players_destroyed -ne 1 -or $Report.owned_services.started.first -ne 0 -or $Report.owned_services.started.count -ne 96000 -or $Report.owned_services.video_advanced -le $Report.owned_services.video_playing){throw 'Combined report lacks actual owned player/clipboard, progressive playback or quick-source evidence.'}
    if($Report.autoload_decline.process_id -ne $Report.launches[4].process_id -or $Report.autoload_decline.choice -ne 7 -or !$Report.autoload_decline.dialog_closed -or $Report.ui_off_saved.process_id -ne $Report.launches[2].process_id -or $Report.ui_off_saved.enabled -isnot [bool] -or $Report.ui_off_saved.enabled){throw 'Combined persistence boundaries lack the actual native No choice or applied UI-off policy.'}
    if($Report.reload_race_receipts.Count -ne 3 -or ($Report.reload_race_receipts.id -join ',') -cne 'restore-blocked,advanced-blocked,released-and-reloaded' -or @($Report.reload_race_receipts|Where-Object {$_.process_id -ne $Report.launches[6].process_id -or $_.sequence -isnot [long] -or $_.hwnd -isnot [long]}).Count){throw 'Combined reload race lacks its exact three identity-bound stage receipts.'}
    $race=$Report.reload_race_receipts
    if($race[0].probe.held -cne 'restore' -or !$race[0].probe.scan_current_changed -or $race[0].probe.external_ready -or $race[1].probe.held -cne 'advanced' -or !$race[1].probe.scan_current_changed -or $race[1].probe.external_ready -or $race[2].probe.held -cne 'none' -or $race[2].probe.holds -ne 2 -or $race[2].probe.releases -ne 2 -or $race[2].native_prompt_choice -ne 6 -or !$race[2].native_dialog_closed){throw 'Reload race did not defer actual observed scans and then complete the native reload.'}
    foreach($r in $Report.source_receipts) {
        foreach($f in 'process_id','sequence','hwnd','source_revision','video_generation','video_open_revision'){if($r.$f -isnot [long] -or $r.$f -le 0){throw 'Combined source receipt has an untyped or missing identity.'}}
        if($r.hidden -isnot [bool] -or $r.current_frame_drawn -isnot [bool] -or $r.drawn_source_revision -isnot [long] -or $r.drawn_source_revision -lt 0 -or (!$r.hidden -and (!$r.current_frame_drawn -or $r.source_revision -ne $r.drawn_source_revision))){throw 'Combined source receipt lacks current paired draw or explicit hidden state.'}
    }
}
function SingleDocument-PopupTarget([string]$Caption,[string]$Scope='') {
    $null=Entry-Wait {
        param($t)
        @(foreach($popup in $t.Popups) {
            $nodes=@(Entry-Nodes $popup)
            if(!$Scope -or @($nodes|Where-Object {(Entry-NodeText $_.node) -ceq $Scope}).Count) {
                $nodes|Where-Object {(Entry-NodeText $_.node) -ceq $Caption}
            }
        }).Count -eq 1
    }
    $sample=Grid-Observe ('single-popup-'+$sequence)
    $matches=@(foreach($popup in $sample.tree.Popups) {
        $nodes=@(Entry-Nodes $popup)
        if(!$Scope -or @($nodes|Where-Object {(Entry-NodeText $_.node) -ceq $Scope}).Count) {
            $nodes|Where-Object {(Entry-NodeText $_.node) -ceq $Caption}
        }
    })
    SingleDocument-Require ($matches.Count -eq 1) 'The composed source menu lost its unique fresh Controls target.'
    $target=$matches[0];$native=Entry-NativeWindow $sample $target.window
    SingleDocument-Require ($native.window.Enabled) 'The composed source popup is not enabled.'
    $owner=$native.window.Owner
    for($depth=0;$owner -ne $sample.state.hwnd -and $depth -lt 4;$depth++) {
        $parents=@($native.inventory|Where-Object {$_.Handle -eq $owner -and $_.ProcessId -eq $session.Process.Id -and $_.Visible})
        SingleDocument-Require ($parents.Count -eq 1) 'The composed source popup lost its native owner chain.'
        $owner=$parents[0].Owner
    }
    SingleDocument-Require ($owner -eq $sample.state.hwnd) 'The composed popup is not owned by the actual main window.'
    foreach($clip in @($target.window.bounds)+@($target.ancestors|ForEach-Object bounds)) {
        SingleDocument-Require (Entry-Visible $target.node ([pscustomobject]@{bounds=$clip})) 'The composed source target is clipped by its real ancestor.'
    }
    $b=$target.node.bounds
    SingleDocument-Require ($b.x1 -ge 0 -and $b.y1 -ge 0 -and [long]$b.x2*$native.dpi -le [long]$native.client.Right*96 -and [long]$b.y2*$native.dpi -le [long]$native.client.Bottom*96) 'The composed source target escapes its actual native client.'
    [ordered]@{caption=$Caption;scope=$Scope;sequence=$sample.state.sequence;process_id=$session.Process.Id;window_id=$target.window.windowId;hwnd=$native.hwnd;owner=$native.window.Owner;dpi=$native.dpi;bounds=$b;client=$native.client}|ConvertTo-Json -Depth 7 -Compress|Add-Content (Join-Path $outputPath 'single-source-menu-input.jsonl') -Encoding utf8NoBOM
    return $target
}
function SingleDocument-HoverSubmenu([string]$Caption,[string]$Transit) {
    # Direct listener IO does not supply the parent mouse-leave when a cascade popup closes.
    $leave=SingleDocument-PopupTarget $Transit
    Entry-ClickTarget $leave -Hover
    $parent=SingleDocument-PopupTarget $Caption
    SingleDocument-Require ($parent.window.windowId -ceq $leave.window.windowId) 'The source submenu transit changed its actual popup owner.'
    Entry-ClickTarget $parent -Hover
}
function SingleDocument-QuickSources($Before,[string]$Primary,[string]$External,[string]$Video,[string]$Body) {
    Entry-Click 'Video' '' 'MenuBar'
    SingleDocument-HoverSubmenu 'Secondary Subtitles' 'Open Timecodes File...'
    Entry-ClickTarget (SingleDocument-PopupTarget 'Use Current Script for Secondary Subtitles')
    $null=Entry-Wait {param($t) @($t.Popups).Count -eq 0}
    $current=SingleDocument-Source 'single-quick-current' $Primary $Body 1
    Project-PreserveMain $current $Before
    [IO.File]::WriteAllText($External,"1
00:00:00,000 --> 00:00:03,000
External quick reread Ω

",[Text.UTF8Encoding]::new($false))
    foreach($choice in @(@($External,$External,'External quick reread Ω',1),@(('Video: '+$Video+' — 3 (S_TEXT/UTF8 eng): UTF8 notes'),$Video,'UTF8 first Ω\N日本語 😀',4))) {
        Entry-Click 'Video' '' 'MenuBar'
        SingleDocument-HoverSubmenu 'Secondary Subtitles' 'Open Timecodes File...'
        SingleDocument-HoverSubmenu 'Loaded Secondary Sources' 'Open Secondary Subtitles...'
        Entry-ClickTarget (SingleDocument-PopupTarget $choice[0] $External)
        $null=Entry-Wait {param($t) @($t.Popups).Count -eq 0}
        $selected=SingleDocument-Source $(if($choice[3] -eq 1){'single-quick-external'}else{'single-quick-embedded'}) $choice[1] $choice[2] $choice[3]
        Project-PreserveMain $selected $Before
    }
    $result.quick_source_order=@($Primary,$External,$Video)
    Entry-Evidence $singleDocumentCases[4] $selected.tree -Image
    return $selected
}
function SingleDocument-HasPlaybackDraw($State,$Before,[int]$MinimumFrame) {
    $v=$State.video;$baseline=$Before.video
    return $State.playback.phase -ceq 'Playing' -and !$State.playback.audio_clock -and
        $v.source_generation -eq $baseline.source_generation -and $v.open_revision -eq $baseline.open_revision -and
        $v.drawn_frame_number -ge $MinimumFrame -and $v.frame_number -eq $v.drawn_frame_number -and
        $v.displayed_frame -eq $v.drawn_frame_number -and $v.drawn_revision -gt 0 -and $v.drawn_revision -eq $v.upload_revision -and
        $null -ne $v.drawn_version -and $null -ne $v.uploaded_version -and
        $v.drawn_version.provider -eq $baseline.drawn_version.provider -and $v.drawn_version.content -eq $baseline.drawn_version.content -and
        $v.drawn_version.request -gt $baseline.drawn_version.request -and
        $v.drawn_version.provider -eq $v.uploaded_version.provider -and $v.drawn_version.content -eq $v.uploaded_version.content -and
        $v.drawn_version.request -eq $v.uploaded_version.request
}
function SingleDocument-OwnedServices($Before) {
    $services=$Before.state.services
    SingleDocument-Require ($services.silent_player_owned -and $services.row_clipboard_owned -and $Before.state.tools.clipboard.owned -and !$Before.state.audio.loaded -and !$services.player_wrong_thread -and $services.players_created -eq 0 -and $services.audio_starts.Count -eq 0) 'The real entry did not retain device-free substitutes before using their paths.'
    $frame=$Before.state.video.drawn_frame_number
    Entry-Key 'F6'
    # The next request may legitimately be pending during playback; current-frame acceptance belongs to the stopped boundary.
    $playing=Grid-Wait 'single-video-playing' {param($s) SingleDocument-HasPlaybackDraw $s $Before.state ($frame+2)}
    $advanced=Grid-Wait 'single-video-advanced' {param($s) SingleDocument-HasPlaybackDraw $s $playing.state ($playing.state.video.drawn_frame_number+2)}
    Entry-Key 'F12'
    $stopped=Grid-Wait 'single-video-stopped' {param($s) $s.playback.phase -ceq 'Stopped' -and !$s.video.frame_pending -and !$s.video.playback_request_pending -and $s.video.current_frame_drawn -and $s.secondary.current_frame_drawn -and $s.secondary.drawn_frame_number -eq $s.video.drawn_frame_number}
    Project-PreserveMain $stopped $Before
    SingleDocument-Require ($stopped.state.video.source_generation -eq $Before.state.video.source_generation -and $stopped.state.video.open_revision -eq $Before.state.video.open_revision -and !$stopped.state.playback.error) 'Composed playback replaced its accepted video or ended in an error.'
    Entry-Click 'Edit' '' 'MenuBar'
    Entry-ClickTarget (SingleDocument-PopupTarget 'Copy Lines')
    $copied=Grid-Wait 'single-owned-row-copy' {param($s) $s.services.row_clipboard_writes -eq ($services.row_clipboard_writes+1) -and $s.services.row_clipboard_text -ceq $Before.state.ass.events[0]}
    Project-PreserveMain $copied $Before
    Entry-Picker (Join-Path $repo 'tests/fixtures/media-workflow/primary.mkv') -Audio
    $audio=Grid-Wait 'single-owned-audio-loaded' {param($s) $s.audio.loaded -and !$s.audio.opening -and $s.services.players_created -eq 1}
    SingleDocument-Require ($audio.state.audio.sample_rate -eq 48000 -and $audio.state.audio.total_samples -eq 96000 -and !$audio.state.services.player_wrong_thread) 'The composed audio provider differs from the authored two-second 48kHz mono fixture.'
    Entry-Key 'F7'
    $started=Grid-Wait 'single-owned-audio-started' {param($s) $s.audio.playback.playing -and !$s.audio.playback.starting -and $s.services.audio_starts.Count -eq 1}
    SingleDocument-Require ($started.state.services.audio_starts[0].first -eq 0 -and $started.state.services.audio_starts[0].count -eq 96000 -and !$started.state.services.player_wrong_thread) 'The actual audio command did not reach the worker-owned silent player with its clamped exact range.'
    Entry-Key 'F10'
    $null=Grid-Wait 'single-owned-audio-stopped' {param($s) !$s.audio.playback.playing -and !$s.audio.playback.starting -and !$s.audio.playback.stopping}
    Entry-Menu 'Audio' 'Close audio'
    $retired=Grid-Wait 'single-owned-audio-retired' {param($s) !$s.audio.loaded -and !$s.audio.opening -and $s.services.players_destroyed -eq 1}
    Project-PreserveMain $retired $Before
    SingleDocument-Require (!$retired.state.services.player_wrong_thread -and $retired.state.services.audio_starts.Count -eq 1 -and $retired.state.services.row_clipboard_writes -eq ($services.row_clipboard_writes+1) -and $retired.state.services.row_clipboard_text -ceq $Before.state.ass.events[0] -and $retired.state.tools.clipboard.owned) 'The composed substitute paths leaked a player, repeated playback or lost their owned row clipboard.'
    $result.owned_services=@{process_id=$session.Process.Id;video_before=$Before.state.video.drawn_frame_number;video_playing=$playing.state.video.drawn_frame_number;video_advanced=$advanced.state.video.drawn_frame_number;video_stopped=$stopped.state.video.drawn_frame_number;source_generation=$stopped.state.video.source_generation;video_draws=@($playing.state.video,$advanced.state.video,$stopped.state.video)|ForEach-Object {$_|Select-Object source_generation,open_revision,frame_number,drawn_frame_number,upload_revision,drawn_revision,uploaded_version,drawn_version,current_frame_drawn};audio_rate=$audio.state.audio.sample_rate;audio_samples=$audio.state.audio.total_samples;started=$started.state.services.audio_starts[0];final=$retired.state.services;physical_audio=$false;system_clipboard=$false}
    Entry-Evidence $singleDocumentCases[2] $retired.tree -Image
    return $retired
}
function SingleDocument-EditorCompose($Before) {
    $literal='你😀{\c&H0000FF&\alpha&H80&}Primary combined Ω'
    $accepted='你😀{\c&H00FF00&\alpha&H80&}Primary combined Ω'
    Entry-TypeTarget (Grid-Field $Before 'body') $literal
    $edited=Grid-Wait 'single-editor-rgb-projection' {param($s) $s.grid.fields.body.text -ceq $literal -and $s.grid.body_colors.layout_ready -and $s.grid.body_colors.source_matches_document -and $s.grid.body_colors.swatches.Count -eq 1}
    $revision=$edited.state.document.revision
    Entry-Key 'Ctrl+Home';Entry-Key 'Right';Entry-Key 'Right';Entry-Key 'Right'
    $matched=Grid-Wait 'single-editor-caret-brackets' {param($s) @($s.grid.body_brackets|Where-Object {$_.style_present -and $_.underline}).Count -eq 2}
    SingleDocument-Require ($matched.state.document.revision -eq $revision -and $matched.state.grid.fields.body.text -ceq $literal) 'Caret emphasis wrote the composed document.'
    Entry-Key 'Ctrl+End'
    $baseline=Grid-Wait 'single-editor-clear-brackets' {param($s) @($s.grid.body_brackets|Where-Object underline).Count -eq 0 -and $s.grid.body_colors.layout_ready}
    SingleDocument-Require ($baseline.state.document.bookmark.insertion_point -eq $literal.Length) 'Raw end navigation did not reach the complete UTF-16 body endpoint.'
    foreach($action in @('Cancel','OK')) {
        $current=Grid-Observe ('single-editor-before-'+$action)
        $color=$current.state.grid.body_colors
        SingleDocument-Require ($color.enabled -and $color.layout_ready -and $color.source_matches_document -and $color.source_text -ceq $literal -and $color.revision -eq $current.state.document.revision -and $color.swatches.Count -eq 1) 'The composed swatch target lost its current document/layout identity.'
        $swatch=$color.swatches[0];$area=$swatch.bounds;$field=$current.state.grid.fields.body.bounds;$geometry=Grid-MainClient $current
        SingleDocument-Require ($swatch.r -eq 255 -and $swatch.g -eq 0 -and $swatch.b -eq 0 -and (Grid-InMainClient $geometry $area) -and $area.x1 -ge $field.x1 -and $area.y1 -ge $field.y1 -and $area.x2 -le $field.x2 -and $area.y2 -le $field.y2) 'The composed red swatch has no contained fresh native target.'
        Entry-ClickTarget (Grid-Target $current $area)
        $tree=Entry-Wait {
            param($t)
            $windows=@($t.SubWindows|Where-Object title -ceq 'Primary Color')
            if($windows.Count -ne 1){return $false}
            $owner=$session.ValidateEntryWindow($t.MainWindow.windowId)
            $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible})
            $modals=@($tops|Where-Object {$_.Owner -eq $owner -and $_.Enabled -and $_.Class -ceq 'VczhWindow' -and $_.Text -ceq 'Primary Color'})
            return $modals.Count -eq 1 -and @($tops|Where-Object {$_.Handle -eq $owner -and !$_.Enabled}).Count -eq 1
        }
        Entry-CaptureImage ('single-editor-picker-'+$action) $tree -Title 'Primary Color'
        if($action -ceq 'OK'){Entry-TypeTarget (Entry-Field 'ASS:' 'Primary Color') '&H00FF00&'}
        Entry-Click $action 'Primary Color'
        if($action -ceq 'Cancel') {
            $cancelled=Grid-Wait 'single-editor-cancelled' {param($s) $s.grid.fields.body.enabled -and $s.grid.body_colors.layout_ready}
            Project-PreserveMain $cancelled $baseline
        }
    }
    $committed=Grid-Wait 'single-editor-color-committed' {param($s) $s.grid.fields.body.text -ceq $accepted -and $s.document.can_undo -and $s.grid.body_colors.layout_ready}
    SingleDocument-Require ($committed.state.ass.events.Count -eq 1 -and $committed.state.ass.events[0] -ceq $baseline.state.ass.events[0].Replace($literal,$accepted) -and $committed.state.secondary.path -ceq $Before.state.secondary.path) 'The composed swatch commit changed alpha, primary metadata or the secondary source.'
    Entry-Key 'Ctrl+Z'
    $undone=Grid-Wait 'single-editor-color-undone' {param($s) $s.grid.fields.body.text -ceq $literal -and $s.document.can_redo}
    SingleDocument-Require (($undone.state.document.bookmark|ConvertTo-Json -Compress) -ceq ($baseline.state.document.bookmark|ConvertTo-Json -Compress) -and $undone.state.ass.events[0] -ceq $baseline.state.ass.events[0]) 'The composed color transaction did not restore exact text/alpha/bookmark in one Undo.'
    Entry-Key 'Ctrl+Y'
    $redone=Grid-Wait 'single-editor-color-redone' {param($s) $s.grid.fields.body.text -ceq $accepted -and !$s.document.can_redo -and $s.grid.body_colors.layout_ready}
    SingleDocument-Require ($redone.state.ass.events[0] -ceq $committed.state.ass.events[0]) 'The composed color transaction lost its exact Redo.'
    Entry-Evidence $singleDocumentCases[1] $redone.tree -Image
    return $redone
}
function SingleDocument-RaceCommand([string]$Id,[string]$Action,$Before,[switch]$PromptHandoff) {
    $directory=Join-Path $outputPath 'profile/artifacts';$path=Join-Path $directory 'reload-race.command'
    SingleDocument-Require (!(Test-Path $path)) 'A previous reload-race command was not consumed.'
    $script:reloadRaceCommand++
    [IO.File]::WriteAllText($path,([string]$reloadRaceCommand+' '+$Action),[Text.UTF8Encoding]::new($false))
    if($PromptHandoff) {
        $script:gridSequence++
        Entry-SubmitWorkflowObservation $gridSequence $Before.state.window_id -Grid
        $result.reload_race_handoff_sequence=$gridSequence
        return
    }
    $sample=Grid-Observe $Id
    SingleDocument-Require ($sample.state.reload_race.command_sequence -eq $reloadRaceCommand) 'Reload-race observation did not acknowledge its exact command.'
    return $sample
}
function SingleDocument-RequireRaceSample($Sample) {
    $probe=$Sample.state.reload_race
    foreach($field in 'command_sequence','holds','releases','held_post_thread','held_generation','held_intent','scan_completions','last_scan_post_thread','document_generation','secondary_intent'){Folding-RequireField $probe $field ([long])}
    foreach($field in 'scan_current_changed','secondary_restore','secondary_loading','primary_reader_loading','editor_ready','external_ready','associated_complete','owner_enabled','timeline_pending','timeline_loading','timeline_queued'){Folding-RequireField $probe $field ([bool])}
    foreach($field in 'held','last_scan_held'){Folding-RequireField $probe $field ([string])}
}
function SingleDocument-RaceWait([string]$Id,[string]$Phase,[scriptblock]$Condition,$Before) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process
        $tops=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object ProcessId -EQ $session.Process.Id)
        if(@($tops|Where-Object {$_.Visible -and $_.Text -ceq 'Microsoft Visual C++ Runtime Library'}).Count){throw 'Reload-race target opened a blocking native runtime failure.'}
        $premature=@($tops|Where-Object {$_.Visible -and $_.Class -ceq '#32770' -and $_.Text -ceq 'Subtitle file changed'})
        if($premature.Count) {
            $proof=Entry-NativePrompt -BeforeState $Before.state -Title 'Subtitle file changed' -ExpectedMessage '' -Artifact ('single-race-premature-'+$Phase) -Choices @(6,7) -Choice 7
            $result.reload_race_premature=@{phase=$Phase;process_id=$session.Process.Id;dialog=$proof.dialog.Handle;message=$proof.message;choice=7}
            throw ('Primary external reload overtook the pending secondary '+$Phase+' delivery.')
        }
        try {$sample=Grid-Observe $Id}
        catch {
            $failure=$_
            $dialogs=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle)|Where-Object {$_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Class -ceq '#32770' -and $_.Text -ceq 'Subtitle file changed'})
            if($dialogs.Count) {
                $proof=Entry-NativePrompt -BeforeState $Before.state -Title 'Subtitle file changed' -ExpectedMessage '' -Artifact ('single-race-premature-'+$Phase) -Choices @(6,7) -Choice 7
                $result.reload_race_premature=@{phase=$Phase;process_id=$session.Process.Id;dialog=$proof.dialog.Handle;message=$proof.message;choice=7}
                throw ('Primary external reload overtook the pending secondary '+$Phase+' delivery.')
            }
            throw $failure
        }
        SingleDocument-RequireRaceSample $sample
        if(&$Condition $sample.state){return $sample}
    } while($deadline.Elapsed.TotalSeconds -lt 20)
    throw ('Reload race did not reach its bounded '+$Phase+' delivery boundary: '+$Id)
}
function SingleDocument-ReloadRace([string]$UiOff,[string]$Video,[string]$Body) {
    $directory=Join-Path $outputPath 'profile/artifacts'
    [IO.File]::WriteAllText((Join-Path $directory 'reload-race.enable'),'1')
    $pgs=Join-Path $outputPath 'external/reload-race.sup'
    Copy-Item (Join-Path $repo 'tests/fixtures/subtitle-intake/bitmap-cancel.sup') $pgs
    $primary=Join-Path ([IO.Path]::GetDirectoryName($UiOff)) 'reload-race.ass'
    $raw=[IO.File]::ReadAllText($UiOff)
    SingleDocument-Require ($raw.Split([string[]]@($Body),[StringSplitOptions]::None).Count -eq 2 -and $raw.Split([string[]]@('[Aegisub Project Garbage]'),[StringSplitOptions]::None).Count -eq 2) 'Reload-race fixture lacks its unique original body or project section.'
    $reference=[IO.Path]::GetRelativePath([IO.Path]::GetDirectoryName($primary),$pgs).Replace('\','/')
    $raw=$raw.Replace('[Aegisub Project Garbage]',('[Aegisub Project Garbage]'+"`r`nSecondary Subtitles File: "+$reference))
    [IO.File]::WriteAllText($primary,$raw,[Text.UTF8Encoding]::new($false))
    $script:gridIdentity=$null;$script:reloadRaceCommand=0
    $null=Entry-Start 'single-reload-race';$session.Resize(1920,1000)
    $empty=Grid-Wait 'single-race-empty' {param($s) !$s.document.path -and $s.reload_race.command_sequence -eq 0 -and $s.reload_race.holds -eq 0}
    $null=SingleDocument-RaceCommand 'single-race-armed' 'arm-restore' $empty
    Entry-Picker $primary
    $before=SingleDocument-RaceWait 'single-race-restore-held' 'restore' {param($s) $s.document.path -ceq $primary -and !$s.document.loading -and $s.reload_race.held -ceq 'restore' -and $s.reload_race.secondary_restore -and !$s.reload_race.secondary_loading -and $s.reload_race.editor_ready -and $s.reload_race.owner_enabled -and $s.reload_race.associated_complete -and $s.video.current_frame_drawn} $empty
    SingleDocument-Require (!$before.state.document.modified -and !$before.state.document.can_undo -and !$before.state.document.can_redo -and $before.state.grid.fields.body.text -ceq $Body) 'Restore gating modified or failed to bind the original primary.'
    $firstBody=$Body+' external race one Ω';$finalBody=$Body+' external race two Ω'
    $scanCount=$before.state.reload_race.scan_completions
    [IO.File]::WriteAllText($primary,$raw.Replace($Body,$firstBody),[Text.UTF8Encoding]::new($false))
    $restoreBlocked=SingleDocument-RaceWait 'single-race-restore-scan-blocked' 'restore' {param($s) $s.reload_race.held -ceq 'restore' -and $s.reload_race.scan_completions -gt $scanCount -and $s.reload_race.last_scan_held -ceq 'restore' -and $s.reload_race.scan_current_changed} $before
    Project-PreserveMain $restoreBlocked $before
    $probe=$restoreBlocked.state.reload_race
    SingleDocument-Require (!$probe.external_ready -and $probe.editor_ready -and $probe.owner_enabled -and !$probe.primary_reader_loading -and !$probe.timeline_pending -and !$probe.timeline_loading -and $probe.timeline_queued -and $probe.held_generation -eq $probe.document_generation -and $probe.held_intent -eq $probe.secondary_intent -and $probe.holds -eq 1 -and $probe.releases -eq 0 -and $probe.held_post_thread -eq $restoreBlocked.state.video.host.thread_id -and $probe.last_scan_post_thread -ne $restoreBlocked.state.video.host.thread_id) 'Queued restore was not the reason the real changed-file scan deferred its prompt.'
    $result.reload_race_receipts+=@{id='restore-blocked';process_id=$session.Process.Id;sequence=$restoreBlocked.state.sequence;hwnd=$restoreBlocked.state.hwnd;probe=$restoreBlocked.state.reload_race;primary_revision=$restoreBlocked.state.document.revision}
    Entry-Evidence $singleDocumentCases[10] $restoreBlocked.tree -Image

    $null=SingleDocument-RaceCommand 'single-race-restore-released' 'release' $restoreBlocked
    $advanced=SingleDocument-RaceWait 'single-race-advanced-held' 'advanced' {param($s) $s.reload_race.held -ceq 'advanced' -and !$s.reload_race.secondary_restore -and $s.reload_race.secondary_loading -and $s.reload_race.editor_ready -and $s.reload_race.owner_enabled -and $s.reload_race.associated_complete} $restoreBlocked
    Project-PreserveMain $advanced $before
    $scanCount=$advanced.state.reload_race.scan_completions
    [IO.File]::WriteAllText($primary,$raw.Replace($Body,$finalBody),[Text.UTF8Encoding]::new($false))
    $advancedBlocked=SingleDocument-RaceWait 'single-race-advanced-scan-blocked' 'advanced' {param($s) $s.reload_race.held -ceq 'advanced' -and $s.reload_race.scan_completions -gt $scanCount -and $s.reload_race.last_scan_held -ceq 'advanced' -and $s.reload_race.scan_current_changed} $advanced
    Project-PreserveMain $advancedBlocked $before
    $probe=$advancedBlocked.state.reload_race
    SingleDocument-Require (!$probe.external_ready -and $probe.editor_ready -and $probe.owner_enabled -and !$probe.primary_reader_loading -and !$probe.timeline_pending -and !$probe.timeline_loading -and !$probe.timeline_queued -and $probe.held_generation -eq $probe.document_generation -and $probe.held_generation -eq $restoreBlocked.state.reload_race.held_generation -and $probe.held_intent -eq $probe.secondary_intent -and $probe.held_intent -gt $restoreBlocked.state.reload_race.held_intent -and $probe.holds -eq 2 -and $probe.releases -eq 1 -and $probe.held_post_thread -ne $advancedBlocked.state.video.host.thread_id -and $probe.last_scan_post_thread -ne $advancedBlocked.state.video.host.thread_id) 'Advanced secondary publication was not the reason the changed-file prompt remained deferred.'
    $result.reload_race_receipts+=@{id='advanced-blocked';process_id=$session.Process.Id;sequence=$advancedBlocked.state.sequence;hwnd=$advancedBlocked.state.hwnd;probe=$advancedBlocked.state.reload_race;primary_revision=$advancedBlocked.state.document.revision}
    Entry-Evidence $singleDocumentCases[11] $advancedBlocked.tree -Image

    SingleDocument-RaceCommand 'single-race-final-release' 'release' $advancedBlocked -PromptHandoff
    $message="The subtitle file has been modified by another program.`n`nDo you want to reload it?`n`nReloading only updates the subtitle script. The currently loaded audio, video, timecodes, and keyframes will be kept."
    $proof=Entry-NativePrompt -BeforeState $advancedBlocked.state -Title 'Subtitle file changed' -ExpectedMessage $message -Artifact 'single-race-reload-after-release' -Choices @(6,7) -Choice 6
    $reloaded=Grid-Wait 'single-race-reloaded-and-secondary-drawn' {param($s) $s.document.path -ceq $primary -and !$s.document.loading -and !$s.document.modified -and $s.document.revision -gt $before.state.document.revision -and $s.grid.fields.body.text -ceq $finalBody -and $s.reload_race.held -ceq 'none' -and $s.reload_race.holds -eq 2 -and $s.reload_race.releases -eq 2 -and !$s.reload_race.secondary_loading -and !$s.reload_race.secondary_restore -and $s.video.current_frame_drawn -and $s.secondary.path -ceq $pgs -and !$s.secondary.loaded -and $s.secondary.current_frame_drawn -and $s.secondary.source_revision -gt $before.state.secondary.source_revision -and $s.secondary.drawn_source_revision -eq $s.secondary.source_revision -and $s.secondary.drawn_frame_number -eq $s.video.drawn_frame_number -and $s.secondary.uploaded_renderer_revision -eq $s.secondary.renderer_revision -and $s.secondary.drawn_renderer_revision -eq $s.secondary.renderer_revision}
    SingleDocument-RequireRaceSample $reloaded
    SingleDocument-Require ($reloaded.state.reload_race.command_sequence -eq 3 -and $reloaded.state.reload_race.external_ready) 'The released real reload did not settle its exact command/readiness boundary.'
    SingleDocument-Require ($reloaded.state.ass.events.Count -eq 1 -and $reloaded.state.ass.events[0] -ceq $before.state.ass.events[0].Replace($Body,$finalBody) -and ($reloaded.state.ass.styles -join "`n") -ceq ($before.state.ass.styles -join "`n") -and !$reloaded.state.document.can_undo -and !$reloaded.state.document.can_redo -and $reloaded.state.video.path -ceq $Video -and $reloaded.state.video.source_generation -eq $before.state.video.source_generation -and $reloaded.state.video.open_revision -eq $before.state.video.open_revision -and ($reloaded.state.grid.subtitle_recent.path -join "`n") -ceq ($before.state.grid.subtitle_recent.path -join "`n")) 'Deferred external reload changed an independent media/source identity or failed its exact primary/MRU/history contract.'
    $geometry=Grid-MainClient $reloaded
    SingleDocument-Require ((Detached-Geometry $reloaded.state.video $geometry.client $geometry.dpi) -and (Detached-Geometry $reloaded.state.secondary $geometry.client $geometry.dpi)) 'Reload-race final paired draw is clipped by its actual native host.'
    $result.reload_race_receipts+=@{id='released-and-reloaded';process_id=$session.Process.Id;sequence=$reloaded.state.sequence;hwnd=$reloaded.state.hwnd;probe=$reloaded.state.reload_race;primary_revision=$reloaded.state.document.revision;secondary_source_revision=$reloaded.state.secondary.source_revision;secondary_drawn_revision=$reloaded.state.secondary.drawn_source_revision;video_generation=$reloaded.state.video.source_generation;video_open_revision=$reloaded.state.video.open_revision;secondary_renderer_revision=$reloaded.state.secondary.renderer_revision;secondary_uploaded_revision=$reloaded.state.secondary.uploaded_renderer_revision;video_drawn_frame=$reloaded.state.video.drawn_frame_number;secondary_drawn_frame=$reloaded.state.secondary.drawn_frame_number;native_prompt_hwnd=$proof.dialog.Handle;native_prompt_owner=$proof.owner_after.Handle;native_prompt_choice=6;native_dialog_closed=$proof.dialog_closed}
    Entry-Evidence $singleDocumentCases[12] $reloaded.tree -Image;Entry-Stop
}

function SingleDocument-Fixtures {
    $configuration=Get-Content (Join-Path $repo 'src/libresrc/default_config.json') -Raw|ConvertFrom-Json -AsHashtable
    $configuration.App.Language='en_US';$configuration.App.'First Start'=$false;$configuration.App.'Save UI State'=$true
    $configuration.App.Auto.Save=$false;$configuration.App.Auto.Backup=$false;$configuration.App.Auto.'Save on Every Change'=$false;$configuration.App.Auto.'Load Linked Files'=1;$configuration.App.Auto.'Reload External Changes'=$true
    $configuration.Discord.Enabled=$false;$configuration.Video.'Open Audio'=$false;$configuration.Video.'Script Resolution Mismatch'=0;$configuration.Video.'Subtitle Sync'=$false
    $configuration.Video.'Secondary Subtitles'.Enabled=$true;$configuration.Video.'Secondary Subtitles'.'Auto Load From Video'=$false;$configuration.Video.'Secondary Subtitles'.Provider='libass'
    $configuration.Subtitle.Highlight.'Color Swatches'=$true;$configuration.Subtitle.Highlight.'Color Swatches Click to Edit'=$true
    $configuration.Subtitle.'Edit Box'.'Display Height'=180;$configuration.'Subtitle Format'.SRT.'Default Style Catalog'='single-document'
    $configuration|ConvertTo-Json -Depth 25|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'app/options'=@('Alt-O');'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'edit/undo'=@('Ctrl-Z');'edit/redo'=@('Ctrl-Y');'video/jump'=@('Ctrl-G');'video/secondary_subtitles/open/from_video'=@('F8');'video/secondary_subtitles/toggle'=@('F9');'video/play'=@('F6');'video/stop'=@('F12');'audio/play/line'=@('F7');'audio/stop'=@('F10')}}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    foreach($d in 'project-a','project-b/nested dir','media','external'){New-Item (Join-Path $outputPath $d) -ItemType Directory -Force|Out-Null}
    $primary=Join-Path $outputPath 'project-a/original.ass';$saved=Join-Path $outputPath 'project-b/nested dir/saved.ass';$video=Join-Path $outputPath 'media/video.mkv';$secondary=Join-Path $outputPath 'external/captions.srt'
    Copy-Item (Join-Path $repo 'tests/fixtures/subtitle-intake/currentmulti-ass-utf8.mkv') $video
    [IO.File]::WriteAllText($secondary,"1`r`n00:00:00,000 --> 00:00:03,000`r`nExternal combined Ω`r`n`r`n",[Text.UTF8Encoding]::new($false))
    $ass="[Script Info]`r`nScriptType: v4.00+`r`nPlayResX: 640`r`nPlayResY: 480`r`nLayoutResX: 64`r`nLayoutResY: 48`r`nYCbCr Matrix: TV.601`r`n[Aegisub Project Garbage]`r`nVideo File: ../media/video.mkv`r`nSecondary Subtitles File: ../external/captions.srt`r`n[V4+ Styles]`r`nFormat: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding`r`nStyle: Default,Arial,24,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1`r`n[Events]`r`nFormat: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text`r`nDialogue: 0,0:00:00.00,0:00:03.00,Default,,0,0,0,,Primary combined Ω`r`n"
    [IO.File]::WriteAllText($primary,$ass,[Text.UTF8Encoding]::new($false));SingleDocument-Catalog 24
    return [pscustomobject]@{primary=$primary;saved=$saved;video=$video;secondary=$secondary}
}
function Entry-Scenario {
    $result.source_receipts=@();$result.rebased_external=$false;$result.embedded_fields_saved=$false;$result.hidden_restart_preserved=$false;$result.changed_source_rejected=$false
    $result.ui_state_omitted=$false;$result.ui_off_restart_preserved=$false;$result.association_autoload_declined=$false;$result.declined_source_retired=$false
    $result.reload_race_receipts=@()
    $fixtures=SingleDocument-Fixtures
    $primary=$fixtures.primary;$saved=$fixtures.saved;$video=$fixtures.video;$secondary=$fixtures.secondary
    $first=SingleDocument-Start 'single-first' $primary
    $external=SingleDocument-Source 'single-external-initial' $secondary 'External combined Ω' 1
    Project-PreserveMain $external $first
    Entry-Evidence $singleDocumentCases[0] $external.tree -Image

    $colored=SingleDocument-EditorCompose $external
    $colored=SingleDocument-TextDragCompose $colored
    $coloredBody=$colored.state.grid.fields.body.text
    $oldTail='Primary combined Ω';$tailStart=$coloredBody.Length-3-$oldTail.Length
    SingleDocument-Require ($coloredBody.EndsWith(($oldTail+'你😀'),[StringComparison]::Ordinal)) 'The composed primary body lost the exact tail to replace.'
    Entry-ClickTarget (Grid-Field $colored 'body');Entry-Key 'Ctrl+End';Entry-Key 'Left';Entry-Key 'Left'
    for($i=0;$i -lt $oldTail.Length;$i++){Entry-Key 'Shift+Left'}
    $beforeTyping=Grid-Wait 'single-primary-tail-selected' {param($s) $s.grid.fields.body.text -ceq $coloredBody -and $s.document.bookmark.selection_start -eq $tailStart -and $s.document.bookmark.selection_end -eq $coloredBody.Length-3 -and $s.document.bookmark.insertion_point -eq $tailStart}
    # Preserve the copied Unicode suffix; ASS delimiters would invoke separate auto-close transactions.
    $body='你😀{\c&H00FF00&\alpha&H80&}Edited combined primary Ω你😀'
    $null=Entry-Request 'IO' $beforeTyping.state.window_id '!Type:Edited combined primary Ω'
    $dirty=Grid-Wait 'single-primary-edit' {param($s) $s.document.modified -and $s.document.can_undo -and $s.grid.fields.body.text -ceq $body}
    Entry-Key 'Ctrl+Z';$undone=Grid-Wait 'single-undo' {param($s) $s.grid.fields.body.text -ceq $coloredBody -and $s.document.can_redo}
    SingleDocument-Require (($undone.state.document.bookmark|ConvertTo-Json -Compress) -ceq ($beforeTyping.state.document.bookmark|ConvertTo-Json -Compress) -and $undone.state.ass.events[0] -ceq $beforeTyping.state.ass.events[0]) 'One ordinary-text Undo did not restore the exact ASS event, alpha and selected-tail bookmark.'
    Entry-Key 'Ctrl+Y';$redone=Grid-Wait 'single-redo' {param($s) $s.grid.fields.body.text -ceq $body -and $s.document.modified -and !$s.document.can_redo}
    SingleDocument-Require (($redone.state.document.bookmark|ConvertTo-Json -Compress) -ceq ($dirty.state.document.bookmark|ConvertTo-Json -Compress) -and $redone.state.ass.events[0] -ceq $dirty.state.ass.events[0]) 'One ordinary-text Redo did not restore the exact ASS event, alpha and final bookmark.'
    $dirty=$redone
    $sourceRevision=$dirty.state.secondary.source_revision;SingleDocument-Catalog 44
    $reloaded=Grid-Wait 'single-catalog-reloaded' {param($s) $s.secondary.source_revision -gt $sourceRevision -and $s.secondary.current_frame_drawn -and $s.secondary.drawn_source_revision -eq $s.secondary.source_revision -and @($s.secondary.ass.styles|Where-Object {$_ -cmatch '^Style: Default,Arial,44,'}).Count -eq 1}
    Project-PreserveMain $reloaded $dirty
    $reloaded=SingleDocument-OwnedServices $reloaded
    Entry-Picker $saved -SaveAs
    $written=Grid-Wait 'single-save-as' {param($s) $s.document.path -ceq $saved -and !$s.document.modified -and $s.document.revision -gt $dirty.state.document.revision}
    $properties=SingleDocument-Project $saved
    SingleDocument-Require ($properties['Secondary Subtitles File'] -ceq '../../external/captions.srt' -and [IO.File]::ReadAllText($saved).Contains($body)) 'Actual Save As did not write the rebased reference and exact primary edit.'
    $result.rebased_external=$true;Entry-Evidence $singleDocumentCases[3] $written.tree -Image;Entry-Stop

    $restart=SingleDocument-Start 'single-external-restart' $saved
    $restored=SingleDocument-Source 'single-external-restarted' $secondary 'External combined Ω' 1
    $restored=Grid-Wait 'single-saved-primary-color-restored' {param($s) $s.grid.fields.body.text -ceq $body -and $s.grid.body_colors.enabled -and $s.grid.body_colors.layout_ready -and $s.grid.body_colors.source_matches_document -and $s.grid.body_colors.source_text -ceq $body -and $s.grid.body_colors.revision -eq $s.document.revision -and $s.grid.body_colors.swatches.Count -eq 1 -and $s.grid.body_colors.swatches[0].r -eq 0 -and $s.grid.body_colors.swatches[0].g -eq 255 -and $s.grid.body_colors.swatches[0].b -eq 0}
    Entry-CaptureImage 'single-saved-primary-color-restored' $restored.tree
    Entry-Key 'F8';SingleDocument-TrackChoice 'single-embedded-choice' $restored
    $selected=Grid-Wait 'single-embedded-loaded' {param($s) $s.secondary.loaded -and $s.secondary.path -ceq $video -and !$s.secondary.frame_pending}
    Project-PreserveMain $selected $restored
    Entry-Key 'Ctrl+G';$null=Entry-Wait {param($t) @($t.SubWindows|Where-Object title -ceq 'Jump to').Count -eq 1}
    Entry-TypeTarget (Entry-Field 'Frame:' 'Jump to') '10';Entry-Click 'OK' 'Jump to'
    $embedded=SingleDocument-Source 'single-embedded-selected' $video 'UTF8 first Ω\N日本語 😀' 4
    $embedded=SingleDocument-QuickSources $embedded $saved $secondary $video $body
    Entry-Key 'F9';$hidden=Grid-Wait 'single-embedded-hidden' {param($s) !$s.secondary.current_frame_drawn -and $s.secondary.path -ceq $video}
    $beforeSave=$hidden.state.document.revision;Entry-Key 'Ctrl+S'
    $savedEmbedded=Grid-Wait 'single-embedded-saved' {param($s) $s.document.revision -gt $beforeSave -and !$s.document.modified}
    $properties=SingleDocument-Project $saved
    SingleDocument-Require ($properties['Secondary Subtitles Source'] -ceq 'embedded' -and $properties['Secondary Subtitles Track'] -ceq '3' -and
        $properties['Secondary Subtitles Codec'] -ceq 'S_TEXT/UTF8' -and $properties['Secondary Subtitles File Identity'] -cmatch '^v1:[0-9]+:[0-9]+:[0-9]+$' -and !$properties.ContainsKey('Secondary Subtitles File')) 'Actual Save did not write the optional verified embedded selection.'
    $result.embedded_fields_saved=$true;$result.saved_identity=$properties['Secondary Subtitles File Identity']
    Entry-Evidence $singleDocumentCases[5] $savedEmbedded.tree -Image;Entry-Stop

    SingleDocument-Require (!(Entry-Config).Video.'Secondary Subtitles'.Enabled) 'Normal close did not persist the hidden secondary preference.'
    $null=SingleDocument-Start 'single-embedded-restart' $saved
    $hiddenRestored=SingleDocument-Source 'single-embedded-hidden-restart' $video 'UTF8 first Ω\N日本語 😀' 4 -Hidden
    $result.hidden_restart_preserved=$true;Entry-Key 'F9'
    $shown=SingleDocument-Source 'single-embedded-reshown' $video 'UTF8 first Ω\N日本語 😀' 4
    $palette=Grid-Wait 'single-embedded-restored-palette' {param($s) $s.grid.fields.body.text -ceq $body -and $s.grid.body_colors.enabled -and $s.grid.body_colors.layout_ready -and $s.grid.body_colors.source_matches_document -and $s.grid.body_colors.source_text -ceq $body -and $s.grid.body_colors.revision -eq $s.document.revision -and $s.grid.body_colors.swatches.Count -eq 1 -and $s.grid.body_colors.swatches[0].r -eq 0 -and $s.grid.body_colors.swatches[0].g -eq 255 -and $s.grid.body_colors.swatches[0].b -eq 0}
    Project-PreserveMain $palette $shown
    Entry-CaptureImage 'single-embedded-restored-palette' $palette.tree
    SingleDocument-Require ($palette.state.grid.fields.body.text -ceq $body -and !$palette.state.document.modified) 'Embedded restore or showing changed the primary document.'
    $uiOff=Join-Path ([IO.Path]::GetDirectoryName($saved)) 'ui-off.ass'
    $uiOffBefore=SingleDocument-DisableSaveUiState $palette
    Entry-Picker $uiOff -SaveAs
    $uiOffSaved=Grid-Wait 'single-ui-off-saved' {param($s) $s.document.path -ceq $uiOff -and !$s.document.modified -and $s.document.revision -gt $uiOffBefore.state.document.revision}
    $null=SingleDocument-RequireUiOffFile $uiOff $uiOffBefore.state
    SingleDocument-Require ($uiOffSaved.state.document.can_undo -eq $uiOffBefore.state.document.can_undo -and $uiOffSaved.state.document.can_redo -eq $uiOffBefore.state.document.can_redo -and
        ($uiOffSaved.state.document.bookmark|ConvertTo-Json -Compress) -ceq ($uiOffBefore.state.document.bookmark|ConvertTo-Json -Compress) -and $uiOffSaved.state.secondary.path -ceq $video) 'UI-off Save As changed primary history/bookmark or the live embedded selection.'
    $result.ui_state_omitted=$true;$result.ui_off_saved=@{process_id=$session.Process.Id;enabled=$false;path=[IO.Path]::GetRelativePath($outputPath,$uiOff)}
    Entry-Evidence $singleDocumentCases[6] $uiOffSaved.tree -Image
    Entry-Stop;SingleDocument-MutateVideo $video
    $last=SingleDocument-Start 'single-replaced-restart' $saved -ExpectSourceError
    $rejected=Grid-Wait 'single-stale-identity-rejected' {param($s) $s.secondary.path -ceq $saved -and !$s.document.modified -and $s.grid.fields.body.text -ceq $body}
    $result.changed_source_rejected=$true;Entry-Evidence $singleDocumentCases[7] $rejected.tree -Image;Entry-Stop

    $configuration=Entry-Config;$configuration.App.Auto.'Load Linked Files'=2
    $configuration|ConvertTo-Json -Depth 40|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $script:gridIdentity=$null;$null=Entry-Start 'single-declined-autoload';$session.Resize(1920,1000)
    $empty=Grid-Wait 'single-decline-empty' {param($s) !$s.document.path -and !$s.document.loading}
    Entry-Picker $saved
    $message="Do you want to load/unload the associated files?`n`nLoad video file: $video`nLoad secondary subtitle source: $video"
    $proof=Entry-NativePrompt -BeforeState $empty.state -Title '(Un)Load files?' -ExpectedMessage $message -Artifact 'single-declined-autoload' -Choices @(6,7) -Choice 7
    $null=Grid-WaitDocumentBinding 'single-declined-primary' $saved 1
    $declined=Grid-Wait 'single-associations-declined' {param($s) !$s.document.loading -and !$s.project_input.busy -and !$s.video.loaded -and !$s.video.opening -and !$s.audio.loaded -and !$s.audio.opening -and $s.secondary.loaded -and $s.secondary.path -ceq $saved -and $s.grid.fields.body.text -ceq $body}
    SingleDocument-Require (!$declined.state.document.modified -and !$declined.state.document.can_undo -and !$declined.state.document.can_redo) 'Refusing linked autoload modified the primary document or history.'
    $result.association_autoload_declined=$true
    $result.autoload_decline=@{process_id=$session.Process.Id;owner=$proof.owner_after.Handle;dialog=$proof.dialog.Handle;choice=7;dialog_closed=$proof.dialog_closed;message=$proof.message}
    Entry-Picker $video -Video
    $explicit=SingleDocument-Source 'single-declined-then-explicit-video' $saved $body 1
    Project-PreserveMain $explicit $declined
    $result.declined_source_retired=$true;Entry-Evidence $singleDocumentCases[8] $explicit.tree -Image;Entry-Stop

    $configuration=Entry-Config;$configuration.App.Auto.'Load Linked Files'=1;$configuration.App.Auto.'Reload External Changes'=$true
    $configuration|ConvertTo-Json -Depth 40|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    SingleDocument-Require ((Entry-Config).App.'Save UI State' -eq $false) 'Normal close lost the actually applied UI-off preference.'
    $null=SingleDocument-Start 'single-ui-off-restart' $uiOff
    $withoutSelection=SingleDocument-Source 'single-ui-off-restarted-current-script' $uiOff $body 1
    $null=SingleDocument-RequireUiOffFile $uiOff $withoutSelection.state
    $result.ui_off_restart_preserved=$true;Entry-Evidence $singleDocumentCases[9] $withoutSelection.tree -Image;Entry-Stop
    SingleDocument-ReloadRace $uiOff $video $body
}
