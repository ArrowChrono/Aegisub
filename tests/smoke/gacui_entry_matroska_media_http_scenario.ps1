$script:matroskaMediaCases=@(
    'EntryMatroskaMediaCliRejectsInvalidIntentBeforeProfileOrWindow',
    'EntryMatroskaMediaExplicitVideoDrawsWithEmptyPrimaryOwner',
    'EntryMatroskaMediaOrdinaryTrackCancelRetainsEmptyOwnerAndVideo',
    'EntryMatroskaMediaOrdinaryTrackChoiceAdoptsCompleteSourceAndRetainsVideo',
    'EntryMatroskaMediaDirtyTimingCancelAppliesIndependentAudioBeforeNormalExit',
    'EntryMatroskaMediaExplicitAudioRetainsEmptyOwnerAndSubtitleRecent',
    'EntryMatroskaMediaOpenAndRecentRetainAudioBeforeNormalExit',
    'EntryMatroskaMediaNoVideoFailureRecoversWithoutSubtitleAdoptionAndExits'
)
function MatroskaMedia-Audio($State,[string]$Path) {
    foreach($name in 'loaded','opening'){SoleMedia-Require $State.audio $name ([bool])}
    foreach($name in 'source_generation','open_revision','sample_rate','total_samples'){SoleMedia-Require $State.audio $name ([long])}
    return $State.audio.loaded -and !$State.audio.opening -and $State.audio.path -ceq $Path -and $State.audio.source_generation -gt 0 -and
        $State.audio.open_revision -gt 0 -and $State.audio.sample_rate -eq 48000 -and $State.audio.total_samples -eq 96000
}
function MatroskaMedia-FailureReady($Sample,[string]$Path,[string[]]$Order) {
    $s=$Sample.state;$last=$s.video.last_open
    if($s.document.loading -or $s.project_input.busy -or $s.video.opening -or $s.video.loaded -or $s.audio.loaded -or
        $last.kind -ne 1 -or $last.status -ne 5 -or $last.opened -or !$last.error -or $last.error -cne $s.video.open_error -or
        !$last.error.StartsWith(('Could not open '+$Path+':'),[StringComparison]::Ordinal) -or !$last.error.Contains('video is not in a supported format.')){return $false}
    SoleMedia-Empty $s $Order
    return SoleMedia-VisibleError $Sample.tree $last.error
}
function MatroskaMedia-Retain($After,$Before,[string]$Kind) {
    foreach($field in 'loaded','path','source_generation','open_revision') {
        if($After.state.$Kind.$field -cne $Before.state.$Kind.$field){throw ('Matroska media changed retained '+$Kind+' '+$field)}
    }
}
function MatroskaMedia-Record([string]$Id,$Sample) {
    $file='matroska-media-'+$Id+'-state.json'
    $Sample.state|ConvertTo-Json -Depth 25|Set-Content (Join-Path $outputPath $file) -Encoding utf8NoBOM
    $result.matroska_media_boundaries+=@{id=$Id;phase=$phase;process_id=$session.Process.Id;hwnd=$Sample.state.hwnd;sequence=$Sample.state.sequence;state_file=$file}
}
function MatroskaMedia-Start([string]$Phase,[string]$Path,[string[]]$Order,[int]$Ordering) {
    $script:gridIdentity=$null;$script:projectAfterGeneration=-1
    $common=@('--profile-dir',(Join-Path $outputPath 'profile'),'--automation-port',[string]$Port)
    $arguments=switch($Ordering) {
        0 {@([IO.Path]::GetFileName($Path),'--media')+$common}
        1 {@('--media')+$common+@('--',[IO.Path]::GetFileName($Path))}
        2 {$common+@('--media','--',[IO.Path]::GetFileName($Path))}
    }
    $null=Entry-Start $Phase -Arguments $arguments
    $sample=Project-Wait ($Phase+'-aggregate') @($Path) -AfterGeneration 0
    $script:gridIdentity=@{instance=$sample.state.grid.instance;hwnd=$sample.state.hwnd;window=$sample.state.window_id}
    SoleMedia-Empty $sample.state $Order
    $result.startup_inputs+=@{phase=$Phase;arguments=$arguments;paths=@($Path);process_id=$session.Process.Id;generation=$sample.state.project_input.generation;hwnd=$sample.state.hwnd}
    $session.Resize(1920,1000)
    return $sample
}
function MatroskaMedia-Exit([string]$Id,[string[]]$Order,[string[]]$Videos,[string[]]$Audios) {
    SoleMedia-Exit ('matroska-'+$Id) $Order $Videos $Audios
}
function MatroskaMedia-Fixtures {
    $container=File03-Fixture
    $failed=Join-Path $outputPath 'No video 日本語 Ω.mkv'
    Copy-Item -LiteralPath (Join-Path $repo 'tests/fixtures/subtitle-intake/multi-ass-utf8.mkv') -Destination $failed
    $audio=Join-Path $outputPath 'Audio café 日本語.mka'
    Copy-Item -LiteralPath (Join-Path $repo 'tests/fixtures/media-workflow/primary.mkv') -Destination $audio
    $a=Recent-Fixture (Join-Path $outputPath 'Owner 日本語 Ω.ass') 'Matroska media owner'
    $b=Recent-Fixture (Join-Path $outputPath 'Replacement café.ass') 'Matroska media replacement'
    foreach($fixture in @($a,$b)){$fixture|Add-Member -NotePropertyName raw_events -NotePropertyValue @([IO.File]::ReadAllLines($fixture.path)|Where-Object {$_ -cmatch '^(Dialogue|Comment):'})}
    return [pscustomobject]@{container=$container;failed=$failed;audio=$audio;owner=$a;replacement=$b}
}
function MatroskaMedia-Run {
    $result.commands=@();$result.fold_commands=@();$result.drop_inputs=@();$result.project_jobs=@();$result.project_choices=@();$result.startup_inputs=@()
    $result.matroska_media_boundaries=@();$result.source_receipts=@();$result.cli_rejections=@();$result.track_choices=@()
    $script:recentMenuSequence=0;$script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text');Drop-NativeHelper
    $null=New-Item -ItemType Directory -Force (Join-Path $outputPath 'profile/user')
    $config=Get-Content (Join-Path $repo 'src/libresrc/default_config.json') -Raw|ConvertFrom-Json -AsHashtable
    $config.App.Language='en_US';$config.App.'First Start'=$false;$config.App.Auto.Save=$false;$config.App.Auto.'Save on Every Change'=$false
    $config.App.Auto.Backup=$true;$config.App.Auto.'Load Linked Files'=0;$config.Discord.Enabled=$false;$config.Audio.Auto.Commit=$false
    $config.Video.'Open Audio'=$false;$config.Video.'Script Resolution Mismatch'=0;$config.Video.'Subtitle Sync'=$false;$config.Video.Detached.Enabled=$false
    $config.Video.'Secondary Subtitles'.Enabled=$false;$config.Video.'Secondary Subtitles'.'Auto Load From Video'=$false
    $config.Subtitle.Grid.'Show Folding Column'=$true;$config.Subtitle.Grid.'Hide Overrides'=0;$config.Subtitle.Grid.'Focus Allow'=$true;$config.Subtitle.'Edit Box'.'Display Height'=180
    $config|ConvertTo-Json -Depth 25|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O')}}|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $f=MatroskaMedia-Fixtures
    $paths=@($f.container.path,$f.audio,$f.failed,$f.owner.path,$f.replacement.path)
    $sources=@(foreach($path in $paths){[pscustomobject]@{path=$path;bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($path))}})
    $matrix=@(
        @{id='media-duplicate';args=@('--media','--media',[IO.Path]::GetFileName($f.container.path));message='Duplicate --media'},
        @{id='media-zero';args=@('--media');message='--media requires exactly one recognized audio or video filename'},
        @{id='media-two';args=@('--media',[IO.Path]::GetFileName($f.container.path),[IO.Path]::GetFileName($f.audio));message='--media requires exactly one recognized audio or video filename'},
        @{id='media-mks';args=@('--media','Subtitles 日本語.mks');message='--media requires exactly one recognized audio or video filename'},
        @{id='media-text';args=@('--media','Plain café.txt');message='--media requires exactly one recognized audio or video filename'},
        @{id='media-unknown';args=@('--media','Unknown Ω.mediafixture');message='--media requires exactly one recognized audio or video filename'},
        @{id='media-after-terminator';args=@('--media','--','--media');message='--media requires exactly one recognized audio or video filename'},
        @{id='media-attached-value';args=@('--media=true');message='Unknown command-line argument'}
    )
    foreach($case in $matrix){Startup-Reject $case.id $case.args $case.message}
    $matrix|ConvertTo-Json -Depth 8|Set-Content (Join-Path $outputPath 'matroska-media-cli-matrix.json') -Encoding utf8NoBOM
    $result.assertions+=$matroskaMediaCases[0]
    [ordered]@{scenario_deadline_seconds=600;supervisor_deadline_seconds=610;ctest_deadline_seconds=625;fixtures=$f;audio_rate=48000;audio_samples=96000;source_paths=$paths}|
        ConvertTo-Json -Depth 15|Set-Content (Join-Path $outputPath 'matroska-media-literal-oracle.json') -Encoding utf8NoBOM
    $empty=MatroskaMedia-Start 'matroska-media-video' $f.container.path @() 0
    $empty=SoleMedia-WaitVideo 'matroska-video-empty' $f.container.path $true;SoleMedia-Empty $empty.state @()
    if($empty.state.audio.loaded -or $empty.state.video.subtitle_renderer_revision -ne 0){throw 'Flagged MKV created primary subtitles or automatic audio.'}
    MatroskaMedia-Record 'video-empty' $empty;Entry-Evidence $matroskaMediaCases[1] $empty.tree -Image
    Entry-Picker $f.container.path;$dialog=File03-Track 'matroska-media-track-cancel' 0 -Cancel
    $kept=Recent-WaitAdopt 'matroska-media-cancelled' '' @() -Clean
    $kept=SoleMedia-WaitVideo 'matroska-track-cancelled' $f.container.path $true;SoleMedia-Empty $kept.state @();MatroskaMedia-Retain $kept $empty 'video'
    MatroskaMedia-Record 'track-cancelled' $kept;Entry-Evidence $matroskaMediaCases[2] $kept.tree -Image
    Entry-Picker $f.container.path;$dialog=File03-Track 'matroska-media-track-accept' 0
    $order=@($f.container.path)
    $adopted=Mkv-WaitContent 'matroska-media-adopted' $f.container.path $order $f.container.ass @()
    Mkv-Content $adopted $f.container.path $f.container.ass -Adopted
    $adopted=SoleMedia-WaitVideo 'matroska-video-adopted' $f.container.path $false;MatroskaMedia-Retain $adopted $empty 'video';Mkv-Ass $adopted.state.ass $f.container.ass
    MatroskaMedia-Record 'video-adopted' $adopted;Entry-Evidence $matroskaMediaCases[3] $adopted.tree -Image
    $null=Structural-Select $adopted @(1);$body='Retained Matroska media café Ω😀'
    Entry-TypeTarget (Grid-Field (Folding-Wait 'matroska-edit') 'body') $body
    $dirty=Folding-Wait 'matroska-dirty' {param($s) $s.document.modified -and $s.document.can_undo -and !$s.document.can_redo}
    Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.500'
    $pending=Folding-Wait 'matroska-timing-draft' {param($s) $s.document.draft -and $s.grid.time_mode -eq 1 -and $s.grid.fields.end.text -ceq '0:00:07.500'}
    MatroskaMedia-Record 'dirty-before' $pending
    $drop=@($f.replacement.path,$f.audio);Project-Drop 'matroska-media-dirty-drop' $drop
    Recent-Decision $pending 2 'matroska-media-dirty-cancel'
    $kept=Project-Wait 'matroska-media-dirty-settled' $drop;$kept=SoleMedia-WaitVideo 'matroska-media-retained-video' $f.container.path $false
    Project-PreserveMain $kept $pending;Grid-PreserveEditor $kept $pending;MatroskaMedia-Retain $kept $pending 'video'
    if(!(MatroskaMedia-Audio $kept.state $f.audio) -or $pending.state.audio.loaded){throw 'Cancelled subtitle replacement did not independently adopt explicit MKA audio.'}
    MatroskaMedia-Record 'dirty-after' $kept
    $cancelledBackup=Join-Path $outputPath ('profile/user/autoback/'+[IO.Path]::GetFileNameWithoutExtension($f.replacement.path)+'.ORIGINAL.ass')
    if(Test-Path -LiteralPath $cancelledBackup){throw 'Cancelled replacement created a subtitle backup.'}
    Entry-Picker $f.owner.path;Recent-Decision $kept 7 'matroska-media-discard'
    $order=@($f.owner.path,$f.container.path)
    $restored=Drop-WaitReady 'matroska-media-owner-open' $f.owner.path $order ($f.owner.events[0].Split(',',10)[9]) 0
    Recent-Content $restored $f.owner -Clean;$restored=SoleMedia-WaitVideo 'matroska-media-owner-drawn' $f.container.path $false
    SoleMedia-Content $restored.state $f.owner $order $false;MatroskaMedia-Retain $restored $kept 'video';MatroskaMedia-Record 'video-final' $restored
    $restored.tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($matroskaMediaCases[4]+'.json')) -Encoding utf8NoBOM
    Entry-CaptureImage $matroskaMediaCases[4] $restored.tree
    MatroskaMedia-Exit 'video' $order @($f.container.path) @($f.audio);$result.assertions+=$matroskaMediaCases[4]
    $audio=MatroskaMedia-Start 'matroska-media-audio' $f.audio $order 1
    $audio=Grid-Wait 'matroska-media-audio-ready' {param($s) MatroskaMedia-Audio $s $f.audio}
    SoleMedia-Empty $audio.state $order;if($audio.state.video.loaded){throw 'Flagged MKA adopted its container video slot.'}
    MatroskaMedia-Record 'audio-empty' $audio;Entry-Evidence $matroskaMediaCases[5] $audio.tree -Image
    Entry-Picker $f.replacement.path;$order=@($f.replacement.path,$f.owner.path,$f.container.path)
    $opened=Drop-WaitReady 'matroska-media-audio-open' $f.replacement.path $order ($f.replacement.events[0].Split(',',10)[9]) 0
    Recent-Content $opened $f.replacement -Clean;SoleMedia-Content $opened.state $f.replacement $order $true;MatroskaMedia-Retain $opened $audio 'audio'
    MatroskaMedia-Record 'audio-open' $opened
    $null=Recent-Popup $order 1;$order=@($f.owner.path,$f.replacement.path,$f.container.path)
    $recent=Drop-WaitReady 'matroska-media-audio-recent' $f.owner.path $order ($f.owner.events[0].Split(',',10)[9]) 0
    Recent-Content $recent $f.owner -Clean;SoleMedia-Content $recent.state $f.owner $order $false;MatroskaMedia-Retain $recent $audio 'audio'
    if(!(MatroskaMedia-Audio $recent.state $f.audio) -or $recent.state.video.loaded){throw 'Ordinary Open/Recent did not retain only explicit MKA audio.'}
    MatroskaMedia-Record 'audio-recent' $recent
    $recent.tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($matroskaMediaCases[6]+'.json')) -Encoding utf8NoBOM
    Entry-CaptureImage $matroskaMediaCases[6] $recent.tree
    MatroskaMedia-Exit 'audio' $order @($f.container.path) @($f.audio);$result.assertions+=$matroskaMediaCases[6]
    $failed=MatroskaMedia-Start 'matroska-media-no-video' $f.failed $order 2
    $failureDeadline=[Diagnostics.Stopwatch]::StartNew();$failureReady=$false
    do {
        $failed=Grid-Observe 'matroska-media-provider-failed'
        if(MatroskaMedia-FailureReady $failed $f.failed $order){$failureReady=$true;break}
    }while($failureDeadline.Elapsed.TotalSeconds -lt 20)
    if(!$failureReady){throw 'Matroska media structured failure and visible Controls diagnostic did not settle within twenty seconds.'}
    SoleMedia-Empty $failed.state $order;$last=$failed.state.video.last_open
    if($failed.state.video.loaded -or $failed.state.audio.loaded -or $last.kind -ne 1 -or $last.status -ne 5 -or $last.opened -or
        !$last.error.StartsWith(('Could not open '+$f.failed+':'),[StringComparison]::Ordinal) -or !$last.error.Contains('video is not in a supported format.') -or
        $last.error -cne $failed.state.video.open_error -or !(SoleMedia-VisibleError $failed.tree $last.error)){throw 'Subtitle-only MKV did not publish visible structured Video/NotSupported without subtitle adoption.'}
    MatroskaMedia-Record 'video-failed' $failed
    $failed.tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath 'matroska-media-no-video-controls.json') -Encoding utf8NoBOM
    Project-Drop 'matroska-media-recover' @($f.container.path)
    $recovered=Project-Wait 'matroska-media-recovered-settled' @($f.container.path)
    $recovered=SoleMedia-WaitVideo 'matroska-media-recovered-drawn' $f.container.path $true;SoleMedia-Empty $recovered.state $order
    if($recovered.state.video.open_revision -le $failed.state.video.open_revision -or $recovered.state.video.source_generation -le $failed.state.video.source_generation -or $recovered.state.video.open_error){throw 'Valid media drop did not retire failed provider identity.'}
    MatroskaMedia-Record 'video-recovered' $recovered
    $recovered.tree|ConvertTo-Json -Depth 100|Set-Content (Join-Path $outputPath ($matroskaMediaCases[7]+'.json')) -Encoding utf8NoBOM
    Entry-CaptureImage $matroskaMediaCases[7] $recovered.tree
    MatroskaMedia-Exit 'recovered' $order @($f.container.path) @($f.audio)
    foreach($source in $sources) {
        if([Convert]::ToBase64String([IO.File]::ReadAllBytes($source.path)) -cne $source.bytes){throw 'Matroska media workflow modified an original input.'}
        $result.source_receipts+=@{relative_path=[IO.Path]::GetFileName($source.path);bytes_preserved=$true}
    }
    $result.settings_persisted=$true;$result.uia_client=Stop-IsolatedDesktopUia;$result.assertions+=$matroskaMediaCases[7]
}
function Entry-Scenario {MatroskaMedia-Run}
function Assert-MatroskaMediaReport($Report,[string]$Directory) {
    if($Report.scenario -cne 'real-entry-matroska-media' -or $Report.assertions -isnot [array] -or ($Report.assertions -join "`n") -cne ($matroskaMediaCases -join "`n") -or
        $Report.failures -isnot [array] -or $Report.failures.Count -or $Report.normal_exit -isnot [bool] -or !$Report.normal_exit -or
        $Report.elapsed_ms -isnot [long] -or $Report.elapsed_ms -lt 0 -or $Report.elapsed_ms -gt 600000){throw 'Matroska media case inventory, normal exit or immutable scene budget differs.'}
    $oracle=Get-Content (Join-Path $Directory 'matroska-media-literal-oracle.json') -Raw|ConvertFrom-Json;$f=$oracle.fixtures
    if($oracle.scenario_deadline_seconds -ne 600 -or $oracle.supervisor_deadline_seconds -ne 610 -or $oracle.ctest_deadline_seconds -ne 625 -or $oracle.audio_rate -ne 48000 -or $oracle.audio_samples -ne 96000){throw 'Matroska media literal metadata or deadline contract differs.'}
    $phases=@('matroska-media-video','matroska-media-audio','matroska-media-no-video');$paths=@($f.container.path,$f.audio,$f.failed)
    if($Report.launches -isnot [array] -or $Report.launches.Count -ne 3 -or @($Report.launches.process_id|Sort-Object -Unique).Count -ne 3 -or $Report.startup_inputs.Count -ne 3){throw 'Matroska media requires three distinct normally exited owned processes.'}
    $pids=@{};$hwnds=@{};$profiles=@()
    for($i=0;$i -lt 3;$i++) {
        $launch=$Report.launches[$i];$inputReceipt=$Report.startup_inputs[$i];$phaseName=$phases[$i]
        $spawn=Get-Content (Join-Path $Directory ('spawn-'+$phaseName+'.json')) -Raw|ConvertFrom-Json
        $native=Get-Content (Join-Path $Directory ('startup-'+$phaseName+'-native.json')) -Raw|ConvertFrom-Json
        foreach($name in 'process_id','exit_code'){SoleMedia-Require $launch $name ([long])}
        if($launch.phase -cne $phaseName -or $launch.process_id -le 0 -or $launch.exit_code -ne 0 -or $inputReceipt.phase -cne $phaseName -or
            $inputReceipt.process_id -ne $launch.process_id -or $inputReceipt.generation -ne 1 -or $inputReceipt.hwnd -le 0 -or ($inputReceipt.paths -join "`n") -cne $paths[$i] -or
            ($spawn.arguments -join "`n") -cne ($inputReceipt.arguments -join "`n") -or @($spawn.arguments|Where-Object {$_ -ceq '--media'}).Count -ne 1 -or
            $native.process_id -ne $launch.process_id -or $native.error -or $native.expected_load_error -or $native.expected_automation_modals -ne 2 -or
            $native.readiness_timeout_seconds -ne 5 -or $native.readiness_elapsed_ms -ge 5000 -or $native.modals.Count -ne 2 -or @($native.modals|Where-Object {!$_.seen_closed}).Count -or
            !$native.owner.Enabled -or $native.owner.Handle -ne $inputReceipt.hwnd -or $native.owner.Text -cne 'AegisubGac | No document' -or $null -ne $native.load_error -or $null -ne $native.intake){throw 'Matroska media startup lost actual argv, aggregate, empty owner or native process readiness.'}
        $operand=@($spawn.arguments|Where-Object {$_ -ceq [IO.Path]::GetFileName($paths[$i])})
        if($operand.Count -ne 1 -or [IO.Path]::IsPathRooted($operand[0])){throw 'Matroska media requires actual invocation-relative Unicode operands.'}
        $pids[$phaseName]=$launch.process_id;$hwnds[$phaseName]=$inputReceipt.hwnd;$profiles+=$spawn.profile_directory
    }
    $profileArguments=@(foreach($inputReceipt in $Report.startup_inputs){$inputReceipt.arguments[[array]::IndexOf($inputReceipt.arguments,'--profile-dir')+1]})
    if(@($profiles|Sort-Object -Unique).Count -ne 1 -or @($profileArguments|Sort-Object -Unique).Count -ne 1){throw 'Matroska media lifetimes do not share one actual profile.'}
    for($i=0;$i -lt 3;$i++) {
        $common=@('--profile-dir',$profileArguments[$i],'--automation-port',[string]$Report.startup_inputs[$i].arguments[[array]::IndexOf($Report.startup_inputs[$i].arguments,'--automation-port')+1])
        $expectedArguments=switch($i){0 {@([IO.Path]::GetFileName($paths[$i]),'--media')+$common};1 {@('--media')+$common+@('--',[IO.Path]::GetFileName($paths[$i]))};2 {$common+@('--media','--',[IO.Path]::GetFileName($paths[$i]))}}
        if(($Report.startup_inputs[$i].arguments -join "`n") -cne ($expectedArguments -join "`n")){throw 'Matroska media actual flag, options, terminator or relative operand ordering differs.'}
    }
    $matrix=Get-Content (Join-Path $Directory 'matroska-media-cli-matrix.json') -Raw|ConvertFrom-Json
    $rejectIds=@('media-duplicate','media-zero','media-two','media-mks','media-text','media-unknown','media-after-terminator','media-attached-value')
    if(($Report.cli_rejections.id -join ',') -cne ($rejectIds -join ',') -or ($matrix.id -join ',') -cne ($rejectIds -join ',')){throw 'Matroska media exact early CLI rejection matrix differs.'}
    for($i=0;$i -lt $rejectIds.Count;$i++) {
        $r=$Report.cli_rejections[$i];$raw=Get-Content (Join-Path $Directory ('cli-'+$r.id+'.json')) -Raw|ConvertFrom-Json
        if($r.exit_code -ne 2 -or $r.wrapper_exit_code -ne 2 -or $r.timed_out -or !$r.output_drained -or $r.window_handles.Count -or $r.visible_windows -ne 0 -or $r.profile_created -or
            !$r.stderr.Contains($matrix[$i].message) -or $raw.process_id -ne $r.process_id -or $raw.exit_code -ne 2 -or $raw.timed_out -or !$raw.output_drained -or
            $raw.elapsed_ms -ge 5000 -or $raw.window_handles.Count -or ($raw.arguments -join "`n") -cne ($r.arguments -join "`n") -or (Test-Path -LiteralPath (Join-Path $Directory ('rejected-'+$r.id)))){throw 'Matroska media rejection lacks bounded drained exit 2 with no profile or native window.'}
    }
    $ids=@('video-empty','track-cancelled','video-adopted','dirty-before','dirty-after','video-final','audio-empty','audio-open','audio-recent','video-failed','video-recovered')
    $phaseIndices=@(0,0,0,0,0,0,1,1,1,2,2);$states=@{};$sequence=0
    if(($Report.matroska_media_boundaries.id -join ',') -cne ($ids -join ',')){throw 'Matroska media exact raw state boundary inventory differs.'}
    for($i=0;$i -lt $ids.Count;$i++) {
        $r=$Report.matroska_media_boundaries[$i];$phaseName=$phases[$phaseIndices[$i]]
        $s=Get-Content (Join-Path $Directory $r.state_file) -Raw|ConvertFrom-Json
        if($r.state_file -cne ('matroska-media-'+$ids[$i]+'-state.json') -or $r.phase -cne $phaseName -or $r.process_id -ne $pids[$phaseName] -or $r.hwnd -ne $hwnds[$phaseName] -or
            $r.sequence -le $sequence -or $s.sequence -ne $r.sequence -or !$s.success -or $s.error -or $s.process_id -ne $r.process_id -or $s.hwnd -ne $r.hwnd -or
            $s.document.loading -or $s.project_input.busy -isnot [bool] -or $s.project_input.busy){throw 'Matroska media raw observation is stale, foreign or unsettled.'}
        $states[$ids[$i]]=$s;$sequence=$r.sequence
    }
    SoleMedia-Empty $states['video-empty'] @();SoleMedia-Empty $states['track-cancelled'] @()
    SoleMedia-Empty $states['audio-empty'] @($f.owner.path,$f.container.path)
    $finalOrder=@($f.owner.path,$f.replacement.path,$f.container.path)
    SoleMedia-Empty $states['video-failed'] $finalOrder;SoleMedia-Empty $states['video-recovered'] $finalOrder
    foreach($id in 'video-empty','track-cancelled','video-adopted','dirty-before','dirty-after','video-final','video-recovered') {
        $path=$f.container.path
        if(!(SoleMedia-Video $states[$id] $path ($id -cin @('video-empty','track-cancelled','video-recovered')))){throw ('Matroska media exact actual draw differs: '+$id)}
    }
    $initial=$states['video-empty'];$cancelled=$states['track-cancelled'];$adopted=$states['video-adopted']
    if($initial.audio.loaded -or $initial.video.subtitle_renderer_revision -ne 0){throw 'Flagged MKV has an unexpected audio/primary renderer.'}
    foreach($s in @($cancelled,$adopted)){foreach($field in 'path','source_generation','open_revision'){if($s.video.$field -cne $initial.video.$field){throw 'Ordinary track cancellation/adoption changed accepted startup media.'}}}
    Mkv-Ass $adopted.ass $f.container.ass
    if($adopted.document.path -cne $f.container.path -or $adopted.ass.row_ids.Count -ne 4 -or @($adopted.ass.row_ids|Sort-Object -Unique).Count -ne 4 -or
        $adopted.document.modified -or $adopted.document.draft -or $adopted.document.can_undo -or $adopted.document.can_redo -or ($adopted.document.selected_rows -join ',') -cne '0'){throw 'Ordinary supported track adoption lost complete owner/row/history reset.'}
    $before=$states['dirty-before'];$after=$states['dirty-after'];$dirtyOracle=$f.container.ass|ConvertTo-Json -Depth 12|ConvertFrom-Json
    $parts=$dirtyOracle.events[1].Split(',',10);$parts[9]='Retained Matroska media café Ω😀';$dirtyOracle.events[1]=$parts -join ','
    Mkv-Ass $before.ass $dirtyOracle;Mkv-Ass $after.ass $dirtyOracle
    foreach($field in 'document','ass'){if(($before.$field|ConvertTo-Json -Depth 22 -Compress) -cne ($after.$field|ConvertTo-Json -Depth 22 -Compress)){throw 'Cancelled replacement mutated complete dirty owner/history/selection/content.'}}
    foreach($field in 'body','start','end','actor','style'){if($before.grid.fields.$field.text -cne $after.grid.fields.$field.text){throw 'Cancelled replacement mutated a pending editor draft.'}}
    if(!$before.document.modified -or !$before.document.draft -or !$before.document.can_undo -or $before.document.can_redo -or
        $before.grid.time_mode -ne 1 -or $after.grid.time_mode -ne 1 -or $before.grid.fields.end.text -cne '0:00:07.500' -or
        $before.document.revision -le $adopted.document.revision -or $after.video.source_generation -ne $before.video.source_generation -or $after.video.open_revision -ne $before.video.open_revision -or
        $before.audio.loaded -or !(MatroskaMedia-Audio $after $f.audio)){throw 'Dirty cancellation lacks real edit/timing, retained video or independent new audio adoption.'}
    SoleMedia-Content $states['video-final'] $f.owner @($f.owner.path,$f.container.path) $false
    foreach($id in 'audio-empty','audio-open','audio-recent') {
        $s=$states[$id]
        if(!(MatroskaMedia-Audio $s $f.audio) -or $s.video.loaded -or $s.audio.source_generation -ne $states['audio-empty'].audio.source_generation -or $s.audio.open_revision -ne $states['audio-empty'].audio.open_revision){throw 'MKA Open/Recent lost exact normalized audio metadata or retained identity.'}
    }
    SoleMedia-Content $states['audio-open'] $f.replacement @($f.replacement.path,$f.owner.path,$f.container.path) $true
    SoleMedia-Content $states['audio-recent'] $f.owner $finalOrder $false
    $failed=$states['video-failed'];$recovered=$states['video-recovered'];$last=$failed.video.last_open
    $failureTree=Get-Content (Join-Path $Directory 'matroska-media-no-video-controls.json') -Raw|ConvertFrom-Json
    if($last.kind -ne 1 -or $last.status -ne 5 -or $last.opened -or !$last.error -or
        !$last.error.StartsWith(('Could not open '+$f.failed+':'),[StringComparison]::Ordinal) -or !$last.error.Contains('video is not in a supported format.') -or
        $last.error -cne $failed.video.open_error -or $failed.video.loaded -or $failed.audio.loaded -or
        !(SoleMedia-VisibleError $failureTree $last.error) -or $recovered.video.last_open.status -ne 1 -or !$recovered.video.last_open.opened -or $recovered.video.open_error -or
        $recovered.video.open_revision -le $failed.video.open_revision -or $recovered.video.source_generation -le $failed.video.source_generation){throw 'No-video structured failure, visible diagnostic or same-process recovery differs.'}
    $jobIds=@('matroska-media-video-aggregate','matroska-media-dirty-settled','matroska-media-audio-aggregate','matroska-media-no-video-aggregate','matroska-media-recovered-settled')
    $jobPhases=@(0,0,1,2,2);$jobPaths=@(@($f.container.path),@($f.replacement.path,$f.audio),@($f.audio),@($f.failed),@($f.container.path));$generations=@(1,2,1,1,2)
    if(($Report.project_jobs.id -join ',') -cne ($jobIds -join ',')){throw 'Matroska media exact aggregate job inventory differs.'}
    for($i=0;$i -lt 5;$i++) {
        $job=$Report.project_jobs[$i]
        if($job.busy -or $job.generation -ne $generations[$i] -or $job.process_id -ne $pids[$phases[$jobPhases[$i]]] -or $job.hwnd -ne $hwnds[$phases[$jobPhases[$i]]] -or ($job.paths -join "`n") -cne ($jobPaths[$i] -join "`n")){throw 'Matroska media aggregate completion lost generation/owner/normalized paths.'}
    }
    $stateJobs=@(0,0,0,0,1,1,2,2,2,3,4)
    for($i=0;$i -lt $ids.Count;$i++){if($states[$ids[$i]].project_input.generation -ne $Report.project_jobs[$stateJobs[$i]].generation -or ($states[$ids[$i]].project_input.paths -join "`n") -cne ($jobPaths[$stateJobs[$i]] -join "`n")){throw 'Raw media boundary differs from its actual owned aggregate receipt.'}}
    if(($Report.drop_inputs.id -join ',') -cne 'matroska-media-dirty-drop,matroska-media-recover' -or $Report.project_choices.Count){throw 'Matroska media native drop or disabled-secondary chooser inventory differs.'}
    for($i=0;$i -lt 2;$i++) {
        $drop=$Report.drop_inputs[$i];$job=$Report.project_jobs[@(1,4)[$i]]
        foreach($field in 'posted','ownership_transferred','accept_files','unicode','double_nul'){SoleMedia-Require $drop $field ([bool]);if(!$drop.$field){throw 'Matroska media HDROP lacks actual Unicode ownership transfer.'}}
        if($drop.process_id -ne $job.process_id -or $drop.hwnd -ne $job.hwnd -or $drop.message -ne 0x233 -or $drop.after_controls -le $drop.before_controls -or ($drop.paths -join "`n") -cne ($job.paths -join "`n")){throw 'Matroska media native drop has foreign owner/stale Controls/paths.'}
    }
    foreach($id in 'matroska-media-dirty-cancel','matroska-media-discard') {
        $prompt=Get-Content (Join-Path $Directory ($id+'-native.json')) -Raw|ConvertFrom-Json
        if($prompt.process_id -ne $pids[$phases[0]] -or $prompt.main_hwnd -ne $hwnds[$phases[0]] -or !$prompt.dialog_closed -or !$prompt.choice_queued -or
            $prompt.expected_title -cne 'Unsaved subtitle changes' -or $prompt.requested_choice -ne $(if($id -ceq 'matroska-media-dirty-cancel'){2}else{7}) -or (($prompt.native_choices.native.Id|Sort-Object) -join ',') -cne '2,6,7'){throw 'Dirty Cancel/discard lacks exact owned native/UIA decision evidence.'}
    }
    if(($Report.track_choices.id -join ',') -cne 'matroska-media-track-cancel,matroska-media-track-accept' -or !$Report.track_choices[0].cancel -or $Report.track_choices[1].cancel -or $Report.track_choices[1].index -ne 0){throw 'Ordinary Matroska track choice receipts differ.'}
    foreach($choice in $Report.track_choices) {
        $geometry=Get-Content (Join-Path $Directory ($choice.id+'-track-geometry.json')) -Raw|ConvertFrom-Json
        if($choice.process_id -ne $pids[$phases[0]] -or $geometry.process_id -ne $choice.process_id -or $geometry.owner.Handle -ne $hwnds[$phases[0]] -or $geometry.owner.Enabled -or
            $geometry.dialog.Owner -ne $geometry.owner.Handle -or !$geometry.dialog.Enabled -or @($geometry.checks|Where-Object {!$_.contained}).Count -or $geometry.checks.Count -eq 0){throw 'Track choices lack actual owned modal geometry evidence.'}
    }
    $captureIds=@($matroskaMediaCases[1],'matroska-media-track-cancel-track-modal',$matroskaMediaCases[2],'matroska-media-track-accept-track-modal',$matroskaMediaCases[3],$matroskaMediaCases[4],$matroskaMediaCases[5],
        'subtitle-recent-menu-1-bar','subtitle-recent-menu-1-transit','subtitle-recent-menu-1-parent','subtitle-recent-menu-1-leaf',$matroskaMediaCases[6],$matroskaMediaCases[7])
    if(($Report.captures.id -join ',') -cne ($captureIds -join ',')){throw 'Matroska media exact case/modal/Recent capture inventory differs.'}
    Add-Type -AssemblyName System.Drawing
    for($i=0;$i -lt $captureIds.Count;$i++) {
        $id=$captureIds[$i];$capture=$Report.captures[$i];$phaseName=$phases[$(if($i -lt 6){0}elseif($i -lt 12){1}else{2})]
        $metadata=Get-Content (Join-Path $Directory ($id+'-capture.json')) -Raw|ConvertFrom-Json
        if(!$metadata.success -or $metadata.error_file -cne '' -or $capture.sequence -ne $i+1 -or $metadata.sequence -ne $capture.sequence -or $capture.process_id -ne $pids[$phaseName] -or
            $metadata.process_id -ne $capture.process_id -or $metadata.hwnd -ne $capture.hwnd -or $metadata.window_id -cne $capture.window_id -or !$capture.window_id -or
            $capture.metadata_file -cne ($id+'-capture.json') -or $metadata.filename -cne ('capture-'+$capture.sequence+'.bmp') -or $capture.distinct_colors_lower_bound -lt 8 -or
            $capture.physical_width -ne $metadata.client_width -or $capture.physical_height -ne $metadata.client_height){throw 'Matroska media native capture lost fresh actual owner or dimensions.'}
        if($id -cmatch '^subtitle-recent-menu-1-(bar|transit|parent|leaf)$') {
            $part=$Matches[1];$target=Get-Content (Join-Path $Directory ($id+'-target.json')) -Raw|ConvertFrom-Json
            $caption=switch($part){bar {'File'};transit {'Open Subtitles...'};parent {'Recent'};leaf {'2 '+[IO.Path]::GetFileName($f.owner.path)}}
            $chainLength=switch($part){bar {1};transit {2};parent {2};leaf {3}}
            if($target.caption -cne $caption -or $target.control -cne $(if($part -ceq 'bar'){'MenuBarButton'}else{'MenuItemButton'}) -or $target.process_id -ne $metadata.process_id -or
                $target.hwnd -ne $metadata.hwnd -or $target.window_id -cne $metadata.window_id -or !$target.native_enabled -or !$target.native_visible -or
                $target.owner_chain.Count -ne $chainLength -or $target.owner_chain[0].Handle -ne $metadata.hwnd -or $target.owner_chain[-1].Handle -ne $hwnds[$phaseName]){throw 'Matroska media Recent capture target or owner chain differs.'}
            for($j=0;$j -lt $target.owner_chain.Count;$j++) {
                $owner=$target.owner_chain[$j]
                if($owner.ProcessId -ne $metadata.process_id -or $owner.Class -cne 'VczhWindow' -or !$owner.Visible -or !$owner.Enabled -or ($j+1 -lt $target.owner_chain.Count -and $owner.Owner -ne $target.owner_chain[$j+1].Handle)){throw 'Recent capture contains a disconnected or foreign popup owner.'}
            }
        }elseif($id -cmatch '-track-modal$') {
            $geometry=Get-Content (Join-Path $Directory ($id -creplace '-track-modal$','-track-geometry.json')) -Raw|ConvertFrom-Json
            if($metadata.hwnd -ne $geometry.dialog.Handle -or $metadata.window_id -cne $geometry.window_id){throw 'Track capture does not belong to its actual choice modal.'}
        }elseif($metadata.hwnd -ne $hwnds[$phaseName]){throw 'Case capture does not belong to its exact main HWND.'}
        foreach($extension in 'bmp','png') {
            $stream=[IO.File]::OpenRead((Join-Path $Directory ($id+'.'+$extension)));$bitmap=$null
            try {$bitmap=[Drawing.Bitmap]::new([IO.Stream]$stream);if($bitmap.Width -ne $metadata.client_width -or $bitmap.Height -ne $metadata.client_height){throw 'Matroska media BMP/PNG dimensions differ from actual native capture.'}}
            finally {if($bitmap){$bitmap.Dispose()};$stream.Dispose()}
        }
    }
    $settingsIds=@('video','audio','recovered');$orders=@(@($f.owner.path,$f.container.path),$finalOrder,$finalOrder)
    $videoOrders=@(@($f.container.path),@($f.container.path),@($f.container.path));$audioOrders=@(@($f.audio),@($f.audio),@($f.audio))
    for($i=0;$i -lt 3;$i++) {
        $settings=Get-Content (Join-Path $Directory ('sole-matroska-'+$settingsIds[$i]+'-settings.json')) -Raw|ConvertFrom-Json
        if($settings.config.App.Auto.'Load Linked Files' -ne 0 -or $settings.config.Video.'Open Audio' -or !$settings.config.App.Auto.Backup -or ($settings.mru.Subtitle -join "`n") -cne ($orders[$i] -join "`n") -or
            ($settings.mru.Video -join "`n") -cne ($videoOrders[$i] -join "`n") -or ($settings.mru.Audio -join "`n") -cne ($audioOrders[$i] -join "`n")){throw 'Matroska media exact settings/MRUs differ after a normal process exit.'}
    }
    $diskMru=Get-Content (Join-Path $Directory 'profile/user/mru.json') -Raw|ConvertFrom-Json
    if(($diskMru.Subtitle -join "`n") -cne ($finalOrder -join "`n") -or ($diskMru.Video -join "`n") -cne $f.container.path -or ($diskMru.Audio -join "`n") -cne $f.audio){throw 'Final shared profile MRUs differ from normal-exit receipts.'}
    if($Report.source_receipts.Count -ne 5 -or ($Report.source_receipts.relative_path -join "`n") -cne (@($oracle.source_paths|ForEach-Object {[IO.Path]::GetFileName($_)}) -join "`n") -or @($Report.source_receipts|Where-Object {$_.bytes_preserved -isnot [bool] -or !$_.bytes_preserved}).Count){throw 'Matroska media source preservation receipt inventory differs.'}
    foreach($fixture in @($f.owner,$f.replacement)) {
        $backup=Join-Path $Directory ('profile/user/autoback/'+[IO.Path]::GetFileNameWithoutExtension($fixture.path)+'.ORIGINAL.ass')
        if(!(Test-Path -LiteralPath $backup) -or [Convert]::ToBase64String([IO.File]::ReadAllBytes($backup)) -cne [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $Directory ([IO.Path]::GetFileName($fixture.path)))))){throw 'Ordinary ASS source adoption did not create an exact original-byte backup.'}
    }
    $uia=$Report.uia_client
    if(!$uia.normal_exit -or $uia.aborted -or $uia.timed_out -or !$uia.output_drained -or $uia.exit_code -ne 0 -or $uia.requests -ne 2 -or $Report.settings_persisted -isnot [bool] -or !$Report.settings_persisted){throw 'Matroska media requires two completed dirty decisions and settings after three normal exits.'}
}
