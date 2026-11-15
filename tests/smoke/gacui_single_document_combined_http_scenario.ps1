$script:singleDocumentCases=@(
    'EntrySingleDocumentRestoresExternalWithCurrentPairedDraw',
    'EntrySingleDocumentCatalogReloadAndSaveAsRebasePreservePrimary',
    'EntrySingleDocumentNormalRestartAndEmbeddedSelectionPersist',
    'EntrySingleDocumentHiddenRestartAndChangedMediaRequireReselection'
)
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
            $s.secondary.drawn_frame_number -eq $s.video.drawn_frame_number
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
        $Report.assertions -isnot [array] -or ($Report.assertions -join ',') -cne ($singleDocumentCases -join ',') -or $Report.failures -isnot [array] -or $Report.failures.Count){throw 'Single-document combined report lacks its exact assertions, typed exit or failure inventory.'}
    $phases=@('single-first','single-external-restart','single-embedded-restart','single-replaced-restart')
    if($Report.launches.Count -ne 4 -or ($Report.launches.phase -join ',') -cne ($phases -join ',') -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 4 -or
        @($Report.launches|Where-Object {$_.exit_code -ne 0 -or $_.process_id -isnot [long] -or $_.process_id -le 0}).Count){throw 'Combined workflow did not complete four distinct normal process lifetimes.'}
    for($i=0;$i -lt 4;$i++) {
        $proof=@(Import-Csv -LiteralPath (Join-Path $Directory ('desktop-isolation-'+$phases[$i]+'.tsv')) -Delimiter "`t")
        if($proof.Count -ne 1 -or $proof[0].pid -cne [string]$Report.launches[$i].process_id -or $proof[0].receives_input -cne '0' -or $proof[0].uoi_io_query_succeeded -cne '1' -or $proof[0].desktop_prefix_verified -cne '1'){throw 'Combined lifetime lost its actual non-input desktop receipt.'}
    }
    if($Report.source_receipts.Count -ne 5 -or @(@('rebased_external','embedded_fields_saved','hidden_restart_preserved','changed_source_rejected')|Where-Object {$Report.$_ -isnot [bool] -or !$Report.$_}).Count){throw 'Combined source/rebase/hidden/identity evidence is incomplete.'}
    foreach($r in $Report.source_receipts) {
        foreach($f in 'process_id','sequence','hwnd','source_revision','video_generation','video_open_revision'){if($r.$f -isnot [long] -or $r.$f -le 0){throw 'Combined source receipt has an untyped or missing identity.'}}
        if($r.hidden -isnot [bool] -or $r.current_frame_drawn -isnot [bool] -or $r.drawn_source_revision -isnot [long] -or $r.drawn_source_revision -lt 0 -or (!$r.hidden -and (!$r.current_frame_drawn -or $r.source_revision -ne $r.drawn_source_revision))){throw 'Combined source receipt lacks current paired draw or explicit hidden state.'}
    }
}
function SingleDocument-Fixtures {
    $configuration=Get-Content (Join-Path $repo 'src/libresrc/default_config.json') -Raw|ConvertFrom-Json -AsHashtable
    $configuration.App.Language='en_US';$configuration.App.'First Start'=$false;$configuration.App.'Save UI State'=$true
    $configuration.App.Auto.Save=$false;$configuration.App.Auto.Backup=$false;$configuration.App.Auto.'Save on Every Change'=$false;$configuration.App.Auto.'Load Linked Files'=1
    $configuration.Discord.Enabled=$false;$configuration.Video.'Open Audio'=$false;$configuration.Video.'Script Resolution Mismatch'=0;$configuration.Video.'Subtitle Sync'=$false
    $configuration.Video.'Secondary Subtitles'.Enabled=$true;$configuration.Video.'Secondary Subtitles'.'Auto Load From Video'=$false
    $configuration.Subtitle.'Edit Box'.'Display Height'=180;$configuration.'Subtitle Format'.SRT.'Default Style Catalog'='single-document'
    $configuration|ConvertTo-Json -Depth 25|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'edit/undo'=@('Ctrl-Z');'edit/redo'=@('Ctrl-Y');'video/jump'=@('Ctrl-G');'video/secondary_subtitles/open/from_video'=@('F8');'video/secondary_subtitles/toggle'=@('F9')}}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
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
    $fixtures=SingleDocument-Fixtures
    $primary=$fixtures.primary;$saved=$fixtures.saved;$video=$fixtures.video;$secondary=$fixtures.secondary
    $first=SingleDocument-Start 'single-first' $primary
    $external=SingleDocument-Source 'single-external-initial' $secondary 'External combined Ω' 1
    Project-PreserveMain $external $first
    Entry-Evidence $singleDocumentCases[0] $external.tree -Image

    $body='Edited combined primary Ω';Entry-TypeTarget (Grid-Field $external 'body') $body
    $dirty=Grid-Wait 'single-primary-edit' {param($s) $s.document.modified -and $s.document.can_undo -and $s.grid.fields.body.text -ceq $body}
    Entry-Key 'Ctrl+Z';$null=Grid-Wait 'single-undo' {param($s) $s.grid.fields.body.text -ceq 'Primary combined Ω' -and $s.document.can_redo}
    Entry-Key 'Ctrl+Y';$dirty=Grid-Wait 'single-redo' {param($s) $s.grid.fields.body.text -ceq $body -and $s.document.modified -and !$s.document.can_redo}
    $sourceRevision=$dirty.state.secondary.source_revision;SingleDocument-Catalog 44
    $reloaded=Grid-Wait 'single-catalog-reloaded' {param($s) $s.secondary.source_revision -gt $sourceRevision -and $s.secondary.current_frame_drawn -and $s.secondary.drawn_source_revision -eq $s.secondary.source_revision -and @($s.secondary.ass.styles|Where-Object {$_ -cmatch '^Style: Default,Arial,44,'}).Count -eq 1}
    Project-PreserveMain $reloaded $dirty
    Entry-Picker $saved -SaveAs
    $written=Grid-Wait 'single-save-as' {param($s) $s.document.path -ceq $saved -and !$s.document.modified -and $s.document.revision -gt $dirty.state.document.revision}
    $properties=SingleDocument-Project $saved
    SingleDocument-Require ($properties['Secondary Subtitles File'] -ceq '../../external/captions.srt' -and [IO.File]::ReadAllText($saved).Contains($body)) 'Actual Save As did not write the rebased reference and exact primary edit.'
    $result.rebased_external=$true;Entry-Evidence $singleDocumentCases[1] $written.tree -Image;Entry-Stop

    $restart=SingleDocument-Start 'single-external-restart' $saved
    $restored=SingleDocument-Source 'single-external-restarted' $secondary 'External combined Ω' 1
    SingleDocument-Require ($restored.state.grid.fields.body.text -ceq $body) 'Normal restart did not adopt the saved primary body.'
    Entry-Key 'F8';SingleDocument-TrackChoice 'single-embedded-choice' $restored
    $selected=Grid-Wait 'single-embedded-loaded' {param($s) $s.secondary.loaded -and $s.secondary.path -ceq $video -and !$s.secondary.frame_pending}
    Project-PreserveMain $selected $restored
    Entry-Key 'Ctrl+G';$null=Entry-Wait {param($t) @($t.SubWindows|Where-Object title -ceq 'Jump to').Count -eq 1}
    Entry-TypeTarget (Entry-Field 'Frame:' 'Jump to') '10';Entry-Click 'OK' 'Jump to'
    $embedded=SingleDocument-Source 'single-embedded-selected' $video 'UTF8 first Ω\N日本語 😀' 4
    Entry-Key 'F9';$hidden=Grid-Wait 'single-embedded-hidden' {param($s) !$s.secondary.current_frame_drawn -and $s.secondary.path -ceq $video}
    $beforeSave=$hidden.state.document.revision;Entry-Key 'Ctrl+S'
    $savedEmbedded=Grid-Wait 'single-embedded-saved' {param($s) $s.document.revision -gt $beforeSave -and !$s.document.modified}
    $properties=SingleDocument-Project $saved
    SingleDocument-Require ($properties['Secondary Subtitles Source'] -ceq 'embedded' -and $properties['Secondary Subtitles Track'] -ceq '3' -and
        $properties['Secondary Subtitles Codec'] -ceq 'S_TEXT/UTF8' -and $properties['Secondary Subtitles File Identity'] -cmatch '^v1:[0-9]+:[0-9]+:[0-9]+$' -and !$properties.ContainsKey('Secondary Subtitles File')) 'Actual Save did not write the optional verified embedded selection.'
    $result.embedded_fields_saved=$true;$result.saved_identity=$properties['Secondary Subtitles File Identity']
    Entry-Evidence $singleDocumentCases[2] $savedEmbedded.tree -Image;Entry-Stop

    SingleDocument-Require (!(Entry-Config).Video.'Secondary Subtitles'.Enabled) 'Normal close did not persist the hidden secondary preference.'
    $null=SingleDocument-Start 'single-embedded-restart' $saved
    $hiddenRestored=SingleDocument-Source 'single-embedded-hidden-restart' $video 'UTF8 first Ω\N日本語 😀' 4 -Hidden
    $result.hidden_restart_preserved=$true;Entry-Key 'F9'
    $shown=SingleDocument-Source 'single-embedded-reshown' $video 'UTF8 first Ω\N日本語 😀' 4
    SingleDocument-Require ($shown.state.grid.fields.body.text -ceq $body -and !$shown.state.document.modified) 'Embedded restore or showing changed the primary document.'
    Entry-Stop;SingleDocument-MutateVideo $video
    $last=SingleDocument-Start 'single-replaced-restart' $saved -ExpectSourceError
    $rejected=Grid-Wait 'single-stale-identity-rejected' {param($s) $s.secondary.path -ceq $saved -and !$s.document.modified -and $s.grid.fields.body.text -ceq $body}
    $result.changed_source_rejected=$true;Entry-Evidence $singleDocumentCases[3] $rejected.tree -Image;Entry-Stop
}
