$script:video02Stages=@('B1-paused','B2-active-held','B3-natural-completion','B4-explicit-stop','B5-endpoints','B6-escape-cancel','B7-teardown')
$script:video02Trace=@()
$script:video02Baseline=$null
$script:video02Source=$null

function Check-Process {
    if($watch.ElapsedMilliseconds -ge 180000 -or [Environment]::TickCount64 -ge $SupervisorDeadlineTick-20000) {throw [TimeoutException]::new('VIDEO-02 exceeded its immutable 180-second business deadline.')}
    if($session -and $session.Process.HasExited) {throw 'VIDEO-02 process exited before normal teardown.'}
}
function Video02-Require($Object,[string]$Name,[type]$Type) {
    if($null -eq $Object -or $Name -cnotin $Object.PSObject.Properties.Name -or $Object.$Name -isnot $Type) {throw ('VIDEO-02 observation lacks typed '+$Name)}
}
function Video02-Last($Sample) {return [long]$Sample.state.diagnostic_trace.events.Count}
function Video02-Events($Sample,[long]$After) {return @($Sample.state.diagnostic_trace.events|Where-Object sequence -GT $After)}
function Video02-Version($Version) {
    foreach($name in 'provider','content','request') {Video02-Require $Version $name ([long]);if($Version.$name -lt 0 -or ($name -ceq 'provider' -and $Version.$name -eq 0)){throw 'VIDEO-02 delivery tuple contains an invalid version.'}}
    return "$($Version.provider):$($Version.content):$($Version.request)"
}
function Video02-Editor($Sample) {
    $fields=[ordered]@{}
    foreach($name in ($Sample.state.grid.fields.PSObject.Properties.Name|Sort-Object -CaseSensitive)) {$fields[$name]=$Sample.state.grid.fields.$name.text}
    return ([ordered]@{document=$Sample.state.document;ass=$Sample.state.ass;anchor=$Sample.state.grid.anchor_row;fields=$fields}|ConvertTo-Json -Depth 25 -Compress)
}
function Video02-Observe([string]$Id) {
    $sample=Grid-Observe ('video02-'+$Id);$s=$sample.state;$trace=$s.diagnostic_trace
    Video02-Require $s 'observed_at_us' ([long]);Video02-Require $trace 'enabled' ([bool]);Video02-Require $trace 'overflow' ([bool]);Video02-Require $trace 'events' ([array]);Video02-Require $trace 'capacity' ([long])
    if(!$trace.enabled -or $trace.overflow -or $trace.events.Count -gt $trace.capacity -or $trace.events.Count -lt $script:video02Trace.Count) {throw 'VIDEO-02 diagnostic trace is disabled, overflowing or truncated.'}
    $previous=0L
    for($i=0;$i -lt $trace.events.Count;$i++) {
        $e=$trace.events[$i];Video02-Require $e 'sequence' ([long]);Video02-Require $e 'timestamp_us' ([long]);Video02-Require $e 'kind' ([string])
        if($e.sequence -ne $i+1 -or $e.timestamp_us -lt $previous -or $e.timestamp_us -gt $s.observed_at_us) {throw 'VIDEO-02 trace lost causal sequence or its monotonic clock domain.'}
        if($i -lt $script:video02Trace.Count -and ($e|ConvertTo-Json -Depth 8 -Compress) -cne ($script:video02Trace[$i]|ConvertTo-Json -Depth 8 -Compress)) {throw 'VIDEO-02 changed an already published trace event.'}
        $previous=$e.timestamp_us
    }
    $script:video02Trace=@($trace.events)
    if($s.playback.error -or $s.video.failed -or $s.video.open_error -or $s.video.last_frame_error -or $s.video.subtitles_error) {throw 'VIDEO-02 observed a terminal playback/decode/presentation error.'}
    if($script:video02Source) {
        foreach($kind in 'video','audio') {
            if(!$s.$kind.loaded -or $s.$kind.opening -or $s.$kind.path -cne $script:video02Source.path -or $s.$kind.source_generation -ne $script:video02Source.($kind+'_generation')) {throw ('VIDEO-02 replaced its owned '+$kind+' source.')}
        }
    }
    if($script:video02Baseline -and (Video02-Editor $sample) -cne $script:video02Baseline) {throw 'VIDEO-02 changed the complete post-waveform-focus document/history/selection/metadata/draft baseline.'}
    return $sample
}
function Video02-Wait([string]$Id,[scriptblock]$Condition,[int]$Milliseconds=10000) {
    $deadline=[Math]::Min(180000,$watch.ElapsedMilliseconds+$Milliseconds)
    do {$sample=Video02-Observe $Id;if(&$Condition $sample.state){return $sample}} while($watch.ElapsedMilliseconds -lt $deadline)
    throw ('VIDEO-02 asynchronous condition exceeded its bounded deadline: '+$Id)
}
function Video02-WaveformNode($Main,$Bounds,$ClipBounds) {
    $matches=@(Entry-Nodes $main|Where-Object {$node=$_.node;$node.control -ceq 'CustomControl' -and $node.bounds -and @('x1','y1','x2','y2'|Where-Object {$node.bounds.$_ -ne $Bounds.$_}).Count -eq 0})
    $owners=@($matches|Where-Object {
        $candidate=$_
        @($matches|Where-Object {
            $other=$_
            ![object]::ReferenceEquals($candidate.node,$other.node) -and
                @($candidate.ancestors|Where-Object {[object]::ReferenceEquals($_,$other.node)}).Count -ne 1
        }).Count -eq 0
    })
    if($owners.Count -ne 1) {throw 'VIDEO-02 waveform custom controls do not form one unambiguous owner chain.'}
    $target=$owners[0]
    foreach($bounds in @($ClipBounds)+@($target.ancestors.bounds|Where-Object {$_ -and $_.x2 -gt $_.x1 -and $_.y2 -gt $_.y1})) {
        if(!(Entry-Visible $target.node ([pscustomobject]@{bounds=$bounds}))) {throw 'VIDEO-02 waveform is clipped by its current owner or ancestor.'}
    }
    return $target.node
}
function Video02-Waveform($Sample) {
    $s=$Sample.state;$w=$s.waveform;$main=Entry-Window $Sample.tree;$native=Entry-NativeWindow $Sample $main
    foreach($name in 'enabled','focused','dragging') {Video02-Require $w $name ([bool])}
    foreach($name in 'width','height','viewport_start_ms','viewport_end_ms','duration_ms','gesture_id') {Video02-Require $w $name ([long])}
    if(!$w.enabled -or !$native.window.Enabled -or $w.host.window_id -cne $main.windowId -or $w.host.hwnd -ne $native.hwnd -or $w.host.process_id -ne $session.Process.Id -or !$w.host.display_host_matches -or
       $w.width -ne $w.bounds.x2-$w.bounds.x1 -or $w.height -ne $w.bounds.y2-$w.bounds.y1 -or $w.width -le 2 -or $w.height -le 24 -or $w.viewport_end_ms -le $w.viewport_start_ms -or $w.duration_ms -le 0) {throw 'VIDEO-02 waveform has no live enabled native owner or valid allocation/viewport.'}
    $node=Video02-WaveformNode $main $w.bounds @($w.clip_bounds,$w.native_client_bounds,$main.bounds)
    if(!(Grid-InMainClient (Grid-MainClient $Sample) $w.bounds)) {throw 'VIDEO-02 waveform escapes the independently read native client.'}
    return [pscustomobject]@{window=$main;node=$node;native=$native;waveform=$w}
}
function Video02-TimeAt($Waveform,[int]$X) {
    return [long][Math]::Min($Waveform.duration_ms,[Math]::Max(0,[Math]::Round($Waveform.viewport_start_ms+[double]$X*($Waveform.viewport_end_ms-$Waveform.viewport_start_ms)/$Waveform.width,0,[MidpointRounding]::AwayFromZero)))
}
function Video02-PointAtCommand($Target,[int]$X) {
    $w=$Target.waveform;$dpi=[long]$Target.native.dpi;$y=[int][Math]::Floor(($w.bounds.y1+$w.bounds.y2)/2)
    $deviceX=[long][Math]::Floor($X*$dpi/96.0);$deviceY=[long][Math]::Floor($y*$dpi/96.0);$deliveredX=[int][Math]::Floor($deviceX*96.0/$dpi);$deliveredY=[int][Math]::Floor($deviceY*96.0/$dpi);$localX=$deliveredX-$w.bounds.x1
    if($X -le $w.bounds.x1 -or $X -ge $w.bounds.x2-1 -or $localX -le 0 -or $localX -ge $w.width-1 -or $deliveredY -le $w.bounds.y1 -or $deliveredY -ge $w.bounds.y2-1) {throw 'VIDEO-02 input roundtrip escapes the actual waveform interior.'}
    $ms=Video02-TimeAt $w $localX
    return [pscustomobject]@{x=$X;y=$y;device_x=$deviceX;device_y=$deviceY;delivered_x=$deliveredX;delivered_y=$deliveredY;local_x=$localX;milliseconds=$ms;mapped_frame=[int][Math]::Ceiling($ms/40.0);frame=[int][Math]::Min(79,[Math]::Ceiling($ms/40.0))}
}
function Video02-Point($Target,[long]$Milliseconds,[switch]$Exact) {
    $w=$Target.waveform;$nominal=$w.bounds.x1+[int][Math]::Round(($Milliseconds-$w.viewport_start_ms)*$w.width/($w.viewport_end_ms-$w.viewport_start_ms),0,[MidpointRounding]::AwayFromZero)
    if($nominal -lt $w.bounds.x1+4 -or $nominal -ge $w.bounds.x2-4) {throw 'VIDEO-02 requested point is outside the current waveform interior.'}
    $points=@(for($x=$nominal-2;$x -le $nominal+3;$x++){Video02-PointAtCommand $Target $x})
    $point=$points|Sort-Object @{Expression={[Math]::Abs($_.milliseconds-$Milliseconds)}},x|Select-Object -First 1
    if($Exact -and $point.milliseconds -ne $Milliseconds) {throw 'VIDEO-02 exact endpoint is not representable by this fresh DPI/viewport allocation.'}
    return $point
}
function Video02-CheckMouse([string]$Id,[string]$ExpectedKind,$point,$events,$receipt) {
    $gesture=@($events|Where-Object {$_.kind -cin @('Press','HeldMove','Release','Cancel')})
    if($ExpectedKind) {
        $expectedKinds=if($ExpectedKind -ceq 'Release'){@('HeldMove','Release')}else{@($ExpectedKind)}
        if(($gesture.kind -join ',') -cne ($expectedKinds -join ',') -or @($gesture|Where-Object {$_.target_ms -ne $point.milliseconds -or $_.gesture_id -le 0}).Count -or @($gesture.gesture_id|Sort-Object -Unique).Count -ne 1) {throw ('VIDEO-02 real input has no exact delivered gesture receipt: '+$Id)}
        $event=$gesture[-1];$receipt.gesture_id=$event.gesture_id
        for($i=0;$i -lt $gesture.Count;$i++) {
            $delivered=$gesture[$i];$limit=if($i+1 -lt $gesture.Count){$gesture[$i+1].sequence}else{[long]::MaxValue};$causal=@($events|Where-Object {$_.sequence -gt $delivered.sequence -and $_.sequence -lt $limit})
            $mapped=@($causal|Where-Object kind -CEQ 'WorkspaceSeek')
            if($delivered.routes_seek) {
                if($mapped.Count -ne 1 -or $mapped[0].sequence -le $delivered.sequence -or $mapped[0].gesture_id -ne $delivered.gesture_id -or $mapped[0].target_ms -ne $point.milliseconds -or $mapped[0].mapped_frame -ne $point.mapped_frame -or
                   $mapped[0].video_generation -ne $script:video02Source.video_generation -or $mapped[0].audio_generation -ne $script:video02Source.audio_generation) {throw 'VIDEO-02 routed input lost the independent START mapping, gesture ID or source identity.'}
                $seeks=@($causal|Where-Object kind -CEQ 'PlaybackSeek')
                if($seeks.Count -ne 1 -or $seeks[0].sequence -le $mapped[0].sequence -or $seeks[0].requested_frame -ne $point.mapped_frame) {throw 'VIDEO-02 workspace mapping did not precede the real transport seek.'}
            } elseif($mapped.Count) {throw 'VIDEO-02 unrouted gesture unexpectedly sought video.'}
        }
    } elseif($gesture.Count) {throw ('VIDEO-02 inert input unexpectedly created a gesture event: '+$Id)}
    return [pscustomobject]@{event=$(if($gesture.Count){$gesture[-1]}else{$null});gestures=$gesture}
}
function Video02-Mouse([string]$Id,[ValidateSet('MiddleDown','MouseMove','MiddleUp')][string]$Action,[long]$Milliseconds,[string]$ExpectedKind='',[switch]$Exact) {
    $before=Video02-Observe ($Id+'-before');$target=Video02-Waveform $before;$point=Video02-Point $target $Milliseconds -Exact:$Exact
    $receipt=[ordered]@{id=$Id;stage=$script:video02Stage;driver='Controls-IO';kind=$Action;before_sequence=$before.state.sequence;before_trace_sequence=(Video02-Last $before);process_id=$session.Process.Id;window_id=$target.window.windowId;hwnd=$target.native.hwnd;bounds=$target.node.bounds;viewport_start_ms=$target.waveform.viewport_start_ms;viewport_end_ms=$target.waveform.viewport_end_ms;width=$target.waveform.width;dpi=$target.native.dpi;point=$point;target_ms=$point.milliseconds;mapped_frame=$point.mapped_frame;expected_displayed_frame=$point.frame;http_request_sequence=$sequence+1;after_sequence=$null;after_trace_sequence=$null;gesture_id=$null}
    $result.video02_inputs+=,$receipt
    $null=Entry-Request 'IO' $target.window.windowId ('!'+$Action+':'+$point.x+','+$point.y)
    $after=Video02-Observe ($Id+'-after');$receipt.after_sequence=$after.state.sequence;$receipt.after_trace_sequence=Video02-Last $after
    $events=@(Video02-Events $after $receipt.before_trace_sequence);$checked=Video02-CheckMouse $Id $ExpectedKind $point $events $receipt
    return [pscustomobject]@{before=$before;after=$after;receipt=$receipt;event=$checked.event;gestures=$checked.gestures;point=$point;events=$events}
}
function Video02-B3Trace($Sample,[long]$BeforeTrace,$Points,[switch]$Completed) {
    $events=@(Video02-Events $Sample $BeforeTrace);$gestures=@($events|Where-Object {$_.kind -cin @('Press','HeldMove','Release','Cancel')})
    if($Points.Count -ne 2 -or ($gestures.kind -join ',') -cne 'Press,HeldMove' -or $gestures[0].gesture_id -ne $gestures[1].gesture_id -or @($events|Where-Object {$_.kind -ceq 'PlaybackFinish' -and $_.cause -ceq 'NaturalCompletion' -and $_.sequence -lt $gestures[1].sequence}).Count) {throw 'VIDEO-02 B3 did not deliver its ordered held pair before natural completion.'}
    $inputs=@(for($i=0;$i -lt 2;$i++) {
        $limit=if($i -eq 0){$gestures[1].sequence}else{[long]::MaxValue};$part=@($events|Where-Object {$_.sequence -ge $gestures[$i].sequence -and $_.sequence -lt $limit})
        $checked=Video02-CheckMouse ('B3-group-'+$i) @('Press','HeldMove')[$i] $Points[$i] $part @{}
        $seek=@($part|Where-Object kind -CEQ 'PlaybackSeek');$begin=@($part|Where-Object kind -CEQ 'PlaybackBegin')
        if(!$checked.event.routes_seek -or $seek.Count -ne 1 -or $seek[0].phase -cnotin @('WaitingForVideo','WaitingForAudio','Playing') -or $begin.Count -ne 1 -or $begin[0].sequence -le $seek[0].sequence -or $begin[0].cause -cne 'ActiveRestart' -or $begin[0].requested_frame -ne $Points[$i].mapped_frame -or $begin[0].requested_range_end_ms -ne $script:video02RangeEnd) {throw 'VIDEO-02 B3 routed input was not Active with its own exact restart target and range.'}
        [pscustomobject]@{event=$checked.event;gestures=$checked.gestures;point=$Points[$i];events=$part;begin=$begin[0]}
    })
    $proof=[pscustomobject]@{press=$inputs[0];move=$inputs[1];before_trace_sequence=$BeforeTrace;points=$Points;finish=$null;stop=$null;audio_start=$null;playing=$null}
    if($Completed) {
        $tail=@(Video02-Events $Sample $proof.move.event.sequence)
        $finish=@($tail|Where-Object {$_.kind -ceq 'PlaybackFinish' -and $_.cause -ceq 'NaturalCompletion'});$stop=@($tail|Where-Object {$_.kind -ceq 'PlaybackStop' -and $_.cause -ceq 'NaturalCompletion'})
        $starts=@($tail|Where-Object kind -CEQ 'PlaybackAudioStart');$playing=@($tail|Where-Object {$_.kind -ceq 'PlaybackPhase' -and $_.next_phase -ceq 'Playing'})
        if($finish.Count -ne 1 -or $stop.Count -ne 1 -or $starts.Count -ne 1 -or $playing.Count -ne 1 -or $proof.move.begin.sequence -ge $starts[0].sequence -or $starts[0].sequence -ge $playing[0].sequence -or $playing[0].sequence -ge $finish[0].sequence -or $finish[0].sequence -ge $stop[0].sequence -or $stop[0].phase -cne 'Finishing') {throw 'VIDEO-02 B3 final Begin has no ordered AudioStart, Playing acknowledgement, natural Finish and Stop.'}
        $start=$starts[0];$ack=$playing[0];$first=$Points[1].mapped_frame*40*48;$end=$script:video02RangeEnd*48
        if($start.expected_audio_id -le 0 -or $start.target_frame -ne $Points[1].mapped_frame -or $ack.target_frame -ne $Points[1].mapped_frame -or $ack.expected_audio_id -ne $start.expected_audio_id -or $ack.observed_audio_id -ne $start.expected_audio_id -or !$ack.audio_clock -or !$ack.uses_audio -or !$ack.observed_audio_playing -or $ack.observed_audio_starting -or $ack.observed_audio_stopping -or $ack.observed_audio_completed -or $null -eq $ack.observed_audio_sampled_at_us -or $ack.observed_audio_sampled_at_us -gt $ack.timestamp_us -or $ack.observed_audio_current_sample -lt $first -or $ack.observed_audio_current_sample -ge $end -or $finish[0].expected_audio_id -ne $start.expected_audio_id -or $finish[0].observed_audio_id -ne $start.expected_audio_id -or !$finish[0].observed_audio_completed) {throw 'VIDEO-02 B3 completion lost the final restart acknowledged audio owner.'}
        foreach($event in @($start,$ack,$finish[0])) {
            if($event.video_generation -ne $script:video02Source.video_generation -or $event.audio_generation -ne $script:video02Source.audio_generation -or $event.observed_video_generation -ne $script:video02Source.video_generation -or $event.observed_audio_generation -ne $script:video02Source.audio_generation -or $event.start_ms -ne $Points[1].mapped_frame*40 -or $event.range_end_ms -ne $script:video02RangeEnd -or $event.observed_audio_range_start_sample -ne $first -or $event.observed_audio_range_end_sample -ne $end) {throw 'VIDEO-02 B3 final restart changed its acknowledged source or bounded range.'}
        }
        if($Sample.state.playback.phase -cne 'Stopped' -or $Sample.state.playback.audio_clock -or $Sample.state.audio.playback.id -ne 0 -or $Sample.state.audio.playback.playing -or $Sample.state.audio.playback.starting -or $Sample.state.audio.playback.stopping -or !$Sample.state.waveform.dragging -or $Sample.state.waveform.gesture_id -ne $proof.press.event.gesture_id) {throw 'VIDEO-02 natural completion lacks completed Stop while the original gesture remains held.'}
        $proof.finish=$finish[0];$proof.stop=$stop[0];$proof.audio_start=$start;$proof.playing=$ack
    }
    return $proof
}
function Video02-B3HeldPair {
    $before=Video02-Observe 'B3-group-before';$reference=Video02-Waveform $before;$w=$reference.waveform;$points=@();$receipts=@()
    foreach($input in @(@{id='B3-press';kind='MiddleDown';ms=800},@{id='B3-held-before-wait';kind='MouseMove';ms=960})) {
        Check-Process;$tree=Entry-Tree;$controlsSequence=$sequence;$main=Entry-Window $tree;$hwnd=$session.ValidateOwnedWindow($reference.native.hwnd)
        $inventory=@([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle));$native=@($inventory|Where-Object {$_.Handle -eq $hwnd -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled -and $_.Class -ceq 'VczhWindow'})
        $nativeClientBounds=$session.OwnedClientBounds($hwnd);$dpi=$session.OwnedWindowDpi($hwnd)
        if($main.windowId -cne $reference.window.windowId -or $session.ValidateEntryWindow($main.windowId) -ne $hwnd -or $native.Count -ne 1 -or $dpi -ne $reference.native.dpi -or @('Left','Top','Right','Bottom'|Where-Object {$nativeClientBounds.$_ -ne $reference.native.client.$_}).Count -or !(Grid-InMainClient ([pscustomobject]@{client=$nativeClientBounds;dpi=$dpi}) $w.bounds)) {throw 'VIDEO-02 B3 compact input changed its independently verified native owner or allocation.'}
        $node=Video02-WaveformNode $main $w.bounds @($main.bounds)
        $target=[pscustomobject]@{window=$main;node=$node;native=[pscustomobject]@{dpi=$dpi};waveform=$w};$point=Video02-Point $target $input.ms
        $receipt=[ordered]@{id=$input.id;stage=$script:video02Stage;driver='Controls-IO';kind=$input.kind;grouped_shared_workflow=$true;shared_before_sequence=$before.state.sequence;shared_after_sequence=$null;before_trace_sequence=(Video02-Last $before);after_trace_sequence=$null;viewport_reference_sequence=$before.state.sequence;viewport_start_ms=$w.viewport_start_ms;viewport_end_ms=$w.viewport_end_ms;controls_request_sequence=$controlsSequence;http_request_sequence=$sequence+1;process_id=$session.Process.Id;window_id=$main.windowId;hwnd=$hwnd;dpi=$dpi;native_client=$nativeClientBounds;bounds=$node.bounds;point=$point;gesture_id=$null;gesture_sequence=$null}
        $result.video02_inputs+=,$receipt;$receipts+=,$receipt;$points+=,$point
        $null=Entry-Request 'IO' $main.windowId ('!'+$input.kind+':'+$point.x+','+$point.y)
    }
    $after=Video02-Observe 'B3-group-after';$afterTarget=Video02-Waveform $after
    foreach($field in @('bounds','clip_bounds','native_client_bounds','width','height','viewport_start_ms','viewport_end_ms','duration_ms','host')) {if(($w.$field|ConvertTo-Json -Depth 5 -Compress) -cne ($afterTarget.waveform.$field|ConvertTo-Json -Depth 5 -Compress)) {throw 'VIDEO-02 B3 viewport reference changed during the compact input group.'}}
    $proof=Video02-B3Trace $after (Video02-Last $before) $points
    for($i=0;$i -lt 2;$i++) {$receipts[$i].shared_after_sequence=$after.state.sequence;$receipts[$i].after_trace_sequence=Video02-Last $after;$receipts[$i].gesture_id=@($proof.press,$proof.move)[$i].event.gesture_id;$receipts[$i].gesture_sequence=@($proof.press,$proof.move)[$i].event.sequence}
    return $proof
}

function Video02-StationaryPopups($Sample,$Target) {
    $receipts=@()
    foreach($popup in $Sample.tree.Popups) {
        $controls=@(Entry-Nodes $popup|Where-Object {$_.node.control})
        $labels=@($controls|Where-Object {$_.node.control -ceq 'Label'})
        if($popup.composition.control -cne 'Tooltip' -or $popup.title -cne '' -or $controls.Count -ne 2 -or $labels.Count -ne 1 -or !(Entry-Visible $labels[0].node $popup)) {throw 'VIDEO-02 stationary input refuses a popup other than the passive label-only Tooltip.'}
        $native=Entry-NativeWindow $Sample $popup
        if($native.hwnd -eq $Target.native.hwnd -or $native.window.Class -cne 'VczhWindow' -or !$native.window.Enabled -or $native.window.ProcessId -ne $session.Process.Id -or
           $native.window.Owner -ne $Target.native.hwnd -or $native.window.Parent -ne $Target.native.hwnd) {throw 'VIDEO-02 passive Tooltip has a foreign native owner, parent or role.'}
        $receipts+=@{window_id=$popup.windowId;hwnd=$native.hwnd;process_id=$native.window.ProcessId;owner=$native.window.Owner;parent=$native.window.Parent;root_control='Tooltip';content_control='Label';bounds=$popup.bounds}
    }
    return ,$receipts
}
function Video02-StationaryPair {
    $before=Video02-Observe 'B1-native-pair-before';$target=Video02-Waveform $before;$point=Video02-Point $target 800
    if($before.state.playback.phase -cne 'Stopped' -or $before.state.audio.playback.id -ne 0 -or $target.waveform.dragging -or $target.waveform.gesture_id -ne 0 -or $target.native.window.Class -cne 'VczhWindow') {throw 'VIDEO-02 native stationary pair requires its idle original main window without a held gesture.'}
    $passivePopups=Video02-StationaryPopups $before $target
    $nativeReceipt=[ResizeProbeDesktop+EntryMiddleReceipt]::new()
    $receipt=[ordered]@{id='B1-stationary-native-pair';stage='B1-paused';driver='owned-native-window-messages';kind='MiddleDown-MiddleUp';before_sequence=$before.state.sequence;before_trace_sequence=(Video02-Last $before);process_id=$session.Process.Id;window_id=$target.window.windowId;hwnd=$target.native.hwnd;bounds=$target.node.bounds;dpi=$target.native.dpi;point=$point;native=$nativeReceipt;passive_popups=@($passivePopups);passive_popups_retired=$null;after_sequence=$null;after_trace_sequence=$null;gesture_id=$null}
    $result.video02_inputs+=,$receipt
    $deadline=[long][Math]::Min($SupervisorDeadlineTick-20000,[Environment]::TickCount64+(180000-$watch.ElapsedMilliseconds))
    try {$session.PostEntryMiddlePair([long]$target.native.hwnd,$point.x,$point.y,[uint32]$target.native.dpi,$deadline,$nativeReceipt)}
    finally {$receipt|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'video02-B1-native-pair-receipt.json') -Encoding utf8NoBOM}
    if($nativeReceipt.DownPosted -ne $true -or $nativeReceipt.UpPosted -ne $true -or $nativeReceipt.DeliveredX -ne $point.delivered_x -or $nativeReceipt.DeliveredY -ne $point.delivered_y) {throw 'VIDEO-02 native stationary pair did not post both exact owned coordinate messages.'}
    $after=Video02-Observe 'B1-native-pair-after';$receipt.after_sequence=$after.state.sequence;$receipt.after_trace_sequence=Video02-Last $after
    if(@($after.tree.Popups).Count) {throw 'VIDEO-02 native middle-down did not retire the observed passive Tooltip before the stationary pair completed.'}
    $receipt.passive_popups_retired=$true
    $events=@(Video02-Events $after (Video02-Last $before));$gestures=@($events|Where-Object {$_.kind -cin @('Press','HeldMove','Release','Cancel')});$mapped=@($events|Where-Object kind -CEQ 'WorkspaceSeek');$seeks=@($events|Where-Object kind -CEQ 'PlaybackSeek')
    if(($gestures.kind -join ',') -cne 'Press,Release' -or $gestures[0].gesture_id -le 0 -or $gestures[0].gesture_id -ne $gestures[1].gesture_id -or !$gestures[0].routes_seek -or $gestures[1].routes_seek -or $gestures[0].moved -or $gestures[1].moved -or
       @($gestures|Where-Object target_ms -NE $point.milliseconds).Count -or $mapped.Count -ne 1 -or $seeks.Count -ne 1 -or $mapped[0].gesture_id -ne $gestures[0].gesture_id -or $mapped[0].mapped_frame -ne $point.mapped_frame -or $mapped[0].target_ms -ne $point.milliseconds -or
       $mapped[0].video_generation -ne $script:video02Source.video_generation -or $mapped[0].audio_generation -ne $script:video02Source.audio_generation -or $seeks[0].requested_frame -ne $point.mapped_frame -or
       $gestures[0].sequence -ge $mapped[0].sequence -or $mapped[0].sequence -ge $seeks[0].sequence -or $seeks[0].sequence -ge $gestures[1].sequence -or
       @($events|Where-Object {$_.kind -cin @('PlaybackBegin','PlaybackAudioStart')}).Count -or $after.state.waveform.dragging -or $after.state.waveform.gesture_id -ne 0 -or $after.state.playback.phase -cne 'Stopped' -or $after.state.audio.playback.id -ne 0) {throw 'VIDEO-02 stationary native press/release did not produce exactly one paused seek without movement, audio start or retained capture gesture.'}
    $receipt.gesture_id=$gestures[0].gesture_id;$receipt|ConvertTo-Json -Depth 10|Set-Content (Join-Path $outputPath 'video02-B1-native-pair-receipt.json') -Encoding utf8NoBOM
    return [pscustomobject]@{before=$before;after=$after;point=$point;gesture_id=$gestures[0].gesture_id;events=$events}
}
function Video02-ReplaceBody([string]$Text) {
    $sample=Video02-Observe 'body-replacement-focus'
    Entry-ClickTarget (Grid-Field $sample 'body')
    $commands=@('!KeyPress:Ctrl+A','!KeyPress:Delete',('!Type:'+$Text))
    for($i=0;$i -lt $commands.Count;$i++) {
        $sample=Video02-Observe ('body-replacement-input-'+$i);$target=Grid-Field $sample 'body';$native=Entry-NativeWindow $sample $target.window
        if(!$sample.state.grid.fields.body.focused -or !$native.window.Enabled) {throw 'VIDEO-02 body replacement lost its focused editor or enabled native owner.'}
        if($i -eq 2 -and $sample.state.grid.fields.body.text -cne '') {throw 'VIDEO-02 body replacement must observe an empty body before typing a brace-prefixed value.'}
        $null=Entry-Request 'IO' $target.window.windowId $commands[$i]
    }
}
function Video02-Key([string]$Id,[string]$Key) {
    $before=Video02-Observe ($Id+'-before');$target=Video02-Waveform $before
    if(!$target.waveform.focused -or $before.state.video.keyboard_context -cne 'Audio') {throw 'VIDEO-02 command does not own the live Audio keyboard context.'}
    $receipt=[ordered]@{id=$Id;stage=$script:video02Stage;kind='KeyPress';key=$Key;before_sequence=$before.state.sequence;before_trace_sequence=(Video02-Last $before);process_id=$session.Process.Id;window_id=$target.window.windowId;hwnd=$target.native.hwnd;bounds=$target.node.bounds;http_request_sequence=$sequence+1}
    $result.video02_inputs+=,$receipt;$null=Entry-Request 'IO' $target.window.windowId ('!KeyPress:'+$Key)
    $after=Video02-Observe ($Id+'-after')
    return [pscustomobject]@{before=$before;after=$after;events=@(Video02-Events $after $receipt.before_trace_sequence);receipt=$receipt}
}
function Video02-Pixels($State,[int]$Frame,[string]$Directory) {
    $v=$State.video
    if($v.frame_width -ne 320 -or $v.frame_height -ne 180 -or !$v.filename -or [IO.Path]::GetFileName($v.filename) -cne $v.filename) {throw 'VIDEO-02 guarded RGBA export is missing or has invalid dimensions.'}
    $bytes=[IO.File]::ReadAllBytes((Join-Path $Directory ('profile/artifacts/'+$v.filename)))
    if($bytes.Length -ne 320*180*4) {throw 'VIDEO-02 guarded RGBA export is incomplete.'}
    $probes=@(for($bit=0;$bit -lt 8;$bit++) {@{x=20+40*$bit;y=60;expected=$(if(($Frame -shr $bit) -band 1){224}else{32})}})+@(@{x=160;y=140;expected=96})
    foreach($probe in $probes) {foreach($channel in 0..2) {if([Math]::Abs([int]$bytes[4*(320*$probe.y+$probe.x)+$channel]-$probe.expected) -gt 4) {throw ('VIDEO-02 independent frame/source barcode mismatch at frame '+$Frame)}}}
}
function Video02-Delivery($Sample,[int]$Frame) {
    $v=$Sample.state.video;$events=$Sample.state.diagnostic_trace.events;$version=Video02-Version $v.accepted_version
    if(!$v.current_frame_drawn -or $v.frame_pending -or $v.playback_request_pending -or $v.subtitles_pending -or !$v.subtitles_ready -or
       $v.requested_frame -ne $Frame -or $v.displayed_frame -ne $Frame -or $v.frame_number -ne $Frame -or $v.drawn_frame_number -ne $Frame -or
       $v.upload_revision -ne $v.drawn_revision -or $v.drawn_revision -le 0 -or 'submitted_version' -cnotin $v.PSObject.Properties.Name -or
       ($null -ne $v.submitted_version -and (Video02-Version $v.submitted_version) -cne $version) -or (Video02-Version $v.uploaded_version) -cne $version -or (Video02-Version $v.drawn_version) -cne $version) {throw 'VIDEO-02 current source/request/accepted/uploaded/drawn tuple or revision differs.'}
    $matching=@($events|Where-Object {$null -ne $_.version -and (Video02-Version $_.version) -ceq $version -and $_.frame_number -eq $Frame})
    $requested=@($matching|Where-Object kind -CEQ 'VideoRequested');$accepted=@($matching|Where-Object kind -CEQ 'VideoAccepted');$uploaded=@($matching|Where-Object {$_.kind -ceq 'VideoUploaded' -and $_.upload_revision -eq $v.upload_revision});$drawn=@($matching|Where-Object {$_.kind -ceq 'VideoDrawn' -and $_.drawn_revision -eq $v.drawn_revision})
    if($requested.Count -ne 1 -or $accepted.Count -ne 1 -or $uploaded.Count -ne 1 -or !$drawn.Count -or
       $requested[0].sequence -ge $uploaded[0].sequence -or $uploaded[0].sequence -ge $accepted[0].sequence -or $accepted[0].sequence -ge $drawn[0].sequence -or
       $accepted[0].frame_revision -ne $v.frame_revision -or $accepted[0].source_generation -ne $v.source_generation -or $accepted[0].current_source_generation -ne $v.source_generation -or
       $requested[0].source_generation -ne $v.source_generation) {throw 'VIDEO-02 has no causal request/upload/accept/draw chain for the exact source, tuple and revision.'}
    Video02-Pixels $Sample.state $Frame $outputPath
}
function Video02-Drawn([string]$Id,[int]$Frame,[switch]$Playing,$InitialSample=$null) {
    $condition={param($s) $s.video.current_frame_drawn -and !$s.video.frame_pending -and !$s.video.playback_request_pending -and !$s.video.subtitles_pending -and ($Frame -lt 0 -or ($s.video.drawn_frame_number -eq $Frame -and $s.video.requested_frame -eq $Frame)) -and (!$Playing -or ($s.playback.phase -ceq 'Playing' -and $s.playback.audio_clock -and $s.audio.playback.playing -and !$s.audio.playback.starting -and !$s.audio.playback.stopping))}
    $sample=$InitialSample
    if($null -eq $sample -or !(&$condition $sample.state)) {$sample=Video02-Wait $Id $condition}
    if($Frame -lt 0) {$Frame=[int]$sample.state.video.drawn_frame_number}
    Video02-Delivery $sample $Frame
    $file='video02-'+$Id+'.json';$sample.state|ConvertTo-Json -Depth 25|Set-Content (Join-Path $outputPath $file) -Encoding utf8NoBOM
    $result.video02_checkpoints+=@{id=$Id;stage=$script:video02Stage;file=$file;sequence=$sample.state.sequence;expected_frame=$Frame;playing=$Playing.IsPresent;trace_sequence=(Video02-Last $sample);source_generation=$sample.state.video.source_generation}
    return $sample
}
function Video02-ProveGate([string]$Id,$Sample,$Begin,[int]$Frame) {
    if($Begin.requested_frame -ne $Frame -or $Begin.requested_range_end_ms -ne $script:video02RangeEnd) {throw 'VIDEO-02 transport Begin substituted the independently mapped target or original range.'}
    $a=$Sample.state.audio.playback;$events=@(Video02-Events $Sample $Begin.sequence);$playing=@($events|Where-Object {$_.kind -ceq 'PlaybackPhase' -and $_.next_phase -ceq 'Playing'})
    $firstSample=$Frame*40*48
    if($playing.Count -ne 1 -or @($events|Where-Object kind -CEQ 'PlaybackBegin').Count -or $a.id -le 0 -or $playing[0].expected_audio_id -ne $a.id -or $playing[0].observed_audio_id -ne $a.id -or !$playing[0].audio_clock -or !$playing[0].uses_audio -or
       $a.first -ne $firstSample -or $a.end -ne $script:video02RangeEnd*48 -or $a.current -lt $a.first -or $a.current -ge $a.end -or $a.position_sampled_at_us -le 0 -or $a.position_sampled_at_us -gt $Sample.state.observed_at_us) {throw 'VIDEO-02 playback has no matching acknowledged sampled audio-clock/range identity for this Begin.'}
    $videoGate=@($events|Where-Object {$_.kind -ceq 'PlaybackPhase' -and $_.next_phase -ceq 'WaitingForVideo'});$audioGate=@($events|Where-Object {$_.kind -ceq 'PlaybackPhase' -and $_.next_phase -ceq 'WaitingForAudio'});$audioStart=@($events|Where-Object kind -CEQ 'PlaybackAudioStart')
    if($videoGate.Count -ne 1 -or $audioGate.Count -ne 1 -or $audioStart.Count -ne 1 -or $videoGate[0].sequence -ge $audioGate[0].sequence -or $audioGate[0].sequence -ge $audioStart[0].sequence -or $audioStart[0].sequence -ge $playing[0].sequence -or
       $audioGate[0].target_frame -ne $Frame -or $audioStart[0].target_frame -ne $Frame -or $audioStart[0].expected_audio_id -ne $a.id -or $playing[0].target_frame -ne $Frame -or $playing[0].video_generation -ne $script:video02Source.video_generation -or $playing[0].audio_generation -ne $script:video02Source.audio_generation -or
       $playing[0].observed_video_generation -ne $script:video02Source.video_generation -or $playing[0].observed_audio_generation -ne $script:video02Source.audio_generation -or !$playing[0].observed_audio_playing -or $playing[0].observed_audio_starting -or $playing[0].observed_audio_stopping -or
       $playing[0].observed_audio_completed -or $null -eq $playing[0].observed_audio_sampled_at_us -or $playing[0].observed_audio_sampled_at_us -gt $playing[0].timestamp_us -or $playing[0].observed_audio_range_start_sample -ne $firstSample -or $playing[0].observed_audio_range_end_sample -ne $script:video02RangeEnd*48 -or
       $playing[0].observed_audio_current_sample -lt $firstSample -or $playing[0].observed_audio_current_sample -ge $script:video02RangeEnd*48) {throw 'VIDEO-02 actual draw/audio gates did not precede the matching acknowledged audio clock.'}
    $requests=@($events|Where-Object {$_.kind -cin @('VideoRequested','VideoReusedAccepted') -and $_.sequence -lt $audioGate[0].sequence});$allBeforeAudio=@($Sample.state.diagnostic_trace.events|Where-Object sequence -LT $audioGate[0].sequence)
    $accepted=@($allBeforeAudio|Where-Object kind -CEQ 'VideoAccepted');$drawn=@($allBeforeAudio|Where-Object kind -CEQ 'VideoDrawn')
    if(!$requests.Count -or !$accepted.Count -or !$drawn.Count) {throw 'VIDEO-02 audio gate has no delivery identity issued or reused by this Begin.'}
    $request=$requests[-1];$accept=$accepted[-1];$draw=$drawn[-1];$version=Video02-Version $request.version
    $uploads=@($allBeforeAudio|Where-Object {$_.kind -ceq 'VideoUploaded' -and (Video02-Version $_.version) -ceq $version -and $_.upload_revision -eq $draw.drawn_revision})
    if($request.frame_number -ne $Frame -or $request.source_generation -ne $script:video02Source.video_generation -or $request.current_source_generation -ne $script:video02Source.video_generation -or
       $accept.frame_number -ne $Frame -or $accept.source_generation -ne $script:video02Source.video_generation -or $accept.current_source_generation -ne $script:video02Source.video_generation -or (Video02-Version $accept.version) -cne $version -or
       $draw.frame_number -ne $Frame -or (Video02-Version $draw.version) -cne $version -or $draw.upload_revision -ne $draw.drawn_revision -or $uploads.Count -ne 1 -or $uploads[0].frame_number -ne $Frame -or
       $uploads[0].sequence -ge $accept.sequence -or $accept.sequence -ge $draw.sequence -or
       ($request.kind -ceq 'VideoRequested' -and $request.sequence -ge $uploads[0].sequence) -or ($request.kind -ceq 'VideoReusedAccepted' -and ($accept.sequence -ge $request.sequence -or $request.frame_revision -ne $accept.frame_revision))) {throw 'VIDEO-02 this Begin did not gate audio on its current requested/reused source, tuple, upload, acceptance and draw.'}
    $result.video02_gates+=@{id=$Id;begin_sequence=$Begin.sequence;target_frame=$Frame;range_end_ms=$script:video02RangeEnd;delivery_kind=$request.kind;delivery_sequence=$request.sequence;version=$request.version;upload_sequence=$uploads[0].sequence;accepted_sequence=$accept.sequence;frame_revision=$accept.frame_revision;draw_sequence=$draw.sequence;drawn_revision=$draw.drawn_revision;audio_start_sequence=$audioStart[0].sequence;audio_id=$a.id;playing_sequence=$playing[0].sequence;ack_sampled_at_us=$playing[0].observed_audio_sampled_at_us;observation_sequence=$Sample.state.sequence}
}
function Video02-Playing([string]$Id) {
    $key=Video02-Key ($Id+'-play-command') 'Ctrl+Shift+F7';$begins=@($key.events|Where-Object kind -CEQ 'PlaybackBegin')
    if($begins.Count -ne 1) {throw 'VIDEO-02 configured video/play/line did not issue exactly one transport Begin.'}
    $sample=Video02-Wait ($Id+'-audio-clock') {param($s) $s.playback.phase -ceq 'Playing' -and $s.playback.audio_clock -and $s.audio.playback.playing -and !$s.audio.playback.starting -and !$s.audio.playback.stopping -and $null -ne $s.audio.playback.position_sampled_at_us}
    Video02-ProveGate $Id $sample $begins[0] 10
    return $sample
}
function Video02-Stopped([string]$Id) {
    return Video02-Wait $Id {param($s) $s.playback.phase -ceq 'Stopped' -and !$s.playback.audio_clock -and $s.audio.playback.id -eq 0 -and !$s.audio.playback.playing -and !$s.audio.playback.starting -and !$s.audio.playback.stopping}
}
function Video02-Stage([string]$Id,$Sample,[hashtable]$Evidence=@{}) {
    if($Id -cne $script:video02Stages[$result.video02_stages.Count]) {throw 'VIDEO-02 stage order differs from the fixed seven-stage contract.'}
    $file='video02-stage-'+$Id+'.json';$Sample.state|ConvertTo-Json -Depth 25|Set-Content (Join-Path $outputPath $file) -Encoding utf8NoBOM
    $result.video02_stages+=@{id=$Id;status='passed';file=$file;sequence=$Sample.state.sequence;trace_sequence=(Video02-Last $Sample);evidence=$Evidence};$result.assertions+=$Id
}
function Video02-Run {
    $result.video02_inputs=@();$result.video02_checkpoints=@();$result.video02_gates=@();$result.video02_stages=@();$result.acceptance_status='partial';$result.capture_loss=@{status='unrun';reason='The supported window-scoped IO driver has no capture-loss input; no direct cancellation method was substituted.'}
    $result.budget=@{business_seconds=180;cleanup_seconds=15;supervisor_seconds=200;outer_seconds=205;http_seconds=3;automatic_retries=0}
    $result.physical_audio_tested=$false;$result.physical_screen_scanout_tested=$false;$result.global_input=$false;$result.real_clipboard=$false
    $config=Get-Content (Join-Path $repo 'src/libresrc/default_config.json') -Raw|ConvertFrom-Json -AsHashtable
    $config.App.Language='en_US';$config.App.'First Start'=$false;$config.App.Auto.Save=$false;$config.App.Auto.'Save on Every Change'=$false;$config.App.Auto.Backup=$false;$config.App.Auto.'Load Linked Files'=0
    $config.Discord.Enabled=$false;$config.Audio.Auto.Commit=$false;$config.Audio.Auto.Focus=$true;$config.Audio.Auto.Scroll=$false;$config.Audio.Spectrum=$false;$config.Audio.Provider='ffmpegsource';$config.Audio.Cache.Type=1
    $config.Video.Provider='ffmpegsource';$config.Video.'Open Audio'=$false;$config.Video.'Script Resolution Mismatch'=0;$config.Video.'Subtitle Sync'=$false;$config.Video.Detached.Enabled=$false
    $config.Video.'Secondary Subtitles'.Enabled=$false;$config.Video.'Secondary Subtitles'.'Auto Load From Video'=$false;$config.Path.Last.Subtitles=$outputPath;$config.Path.Last.Video=$outputPath;$config.Path.Last.Audio=$outputPath
    $config|ConvertTo-Json -Depth 30|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    $keys=Get-Content (Join-Path $repo 'src/libresrc/default_hotkey.json') -Raw|ConvertFrom-Json -AsHashtable
    foreach($context in $keys.Values) {foreach($chords in $context.Values) {if(@($chords|Where-Object {$_ -cin @('Ctrl-Shift-F7','Ctrl-Shift-F8')}).Count) {throw 'VIDEO-02 seeded commands conflict with the complete default hotkey map.'}}}
    $keys.Audio['video/play/line']=@('Ctrl-Shift-F7');$keys.Audio['video/stop']=@('Ctrl-Shift-F8')
    $keys|ConvertTo-Json -Depth 20|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $result.configured_hotkeys=@{context='Audio';play_line=@{command='video/play/line';key='Ctrl+Shift+F7'};stop=@{command='video/stop';key='Ctrl+Shift+F8'};complete_defaults_seeded=$true;default_parity_claimed=$false}
    $source=Join-Path $repo 'tests/fixtures/media-seek/cfr-aac.mp4';$hash='5705BE9DD458028C9D2EB41401B5156B358FABAAC80D13D5AFC9B13E590F8800'
    if((Get-FileHash -Algorithm SHA256 -LiteralPath $source).Hash -cne $hash) {throw 'VIDEO-02 owned CFR/AAC fixture differs from its committed independent oracle.'}
    $media=Join-Path $outputPath 'video02-cfr-aac.mp4';Copy-Item -LiteralPath $source -Destination $media
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/artifacts/video02.trace-enable'),'')
    $script:video02Stage='setup';$null=Entry-Start 'video02';$session.Resize(1600,1000)
    Entry-Picker $media -Video;Entry-Picker $media -Audio
    $loaded=Video02-Wait 'owned-media-ready' {param($s) $s.video.loaded -and !$s.video.opening -and $s.audio.loaded -and !$s.audio.opening -and $s.audio.sample_rate -eq 48000 -and $s.audio.total_samples -eq 165088 -and $s.waveform.enabled -and $s.waveform.duration_ms -gt 3200} 20000
    if($loaded.state.video.frame_count -ne 80 -or $loaded.state.video.selected_provider -cne 'FFmpegSource' -or $loaded.state.audio.selected_provider -cne 'FFmpegSource') {throw 'VIDEO-02 selected provider, frame count or audio timeline differs from the independent fixture.'}
    $script:video02Source=@{path=$media;sha256=$hash;video_generation=$loaded.state.video.source_generation;audio_generation=$loaded.state.audio.source_generation;generator='tests/fixtures/media-seek/generate.py';frames=80;sample_rate=48000;timeline_samples=165088}
    $result.video02_source=$script:video02Source
    $target=Video02-Waveform $loaded;$reachable=@()
    for($x=$target.waveform.bounds.x1+4;$x -lt $target.waveform.bounds.x2-4;$x++) {$point=Video02-PointAtCommand $target $x;if($point.milliseconds -ge 2400 -and $point.milliseconds -le 3000 -and $point.milliseconds%10 -eq 0){$reachable+=$point.milliseconds}}
    $endpoints=@($reachable|Sort-Object -Unique)
    if($endpoints.Count -lt 2) {throw 'VIDEO-02 fixture needs two independently representable exact range endpoints.'}
    $sourceEnd=$endpoints[-2];$draftEnd=$endpoints[-1];$sourceEndText=[TimeSpan]::FromMilliseconds($sourceEnd).ToString('h\:mm\:ss\.ff');$draftEndText=[TimeSpan]::FromMilliseconds($draftEnd).ToString('h\:mm\:ss\.ff')
    $template=Get-Content (Join-Path $repo 'tests/smoke/fixtures/gacui/entry-visual-workflow.ass.in') -Raw
    $header=(@($template -split '\r?\n'|Where-Object {$_ -notmatch '^(Dialogue|Comment):'}) -join "`n").TrimEnd();$script:gridStyles=@($header -split '\r?\n'|Where-Object {$_ -cmatch '^Style:'})
    $events=@("Dialogue: 2,0:00:00.40,$sourceEndText,Default,Actor Ω,12,23,34,fx,{\pos(-1000,-1000)}VIDEO-02 café 日本語",'Dialogue: 1,0:00:00.80,0:00:01.60,Note,Second,4,5,6,,{\pos(-1000,-1000)}Second retained line','Comment: 0,0:00:01.20,0:00:02.00,Default,Comment,0,0,0,,Retained comment Ω','Dialogue: 0,0:00:02.00,0:00:03.00,Default,Fourth,7,8,9,,{\pos(-1000,-1000)}Fourth retained line')
    $document=Join-Path $outputPath 'video02-owner.ass';[IO.File]::WriteAllText($document,$header+"`n"+($events -join "`n")+"`n",[Text.UTF8Encoding]::new($false));$sourceBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($document));Copy-Item -LiteralPath $document -Destination (Join-Path $outputPath 'video02-initial.ass')
    Entry-Picker $document;$bound=Grid-WaitDocumentBinding 'video02-document' $document 4;Grid-Content $bound $events 0 @(0)
    if($PickerReadinessDiagnostic) {
        $result.scenario='real-entry-picker-readiness-diagnostic';$result.acceptance_status='diagnostic_only'
        $result.picker_readiness=[ordered]@{source_media_loaded=$true;document_rows=$bound.state.grid.total_rows;document_modified=$bound.state.document.modified;binding_checkpoint=('grid-'+$bound.state.sequence+'-video02-document.json')}
        Entry-Stop
        $result.assertions=@('VideoAudioSubtitlePickersReadyAndDocumentBound');return
    }
    $script:gridIdentity=@{instance=$bound.state.grid.instance;hwnd=$bound.state.hwnd;window=$bound.state.window_id}
    Video02-ReplaceBody '{\pos(-1000,-1000)}Unsaved history café 日本語 Ω'
    $edited=Video02-Wait 'body-history' {param($s) $s.document.modified -and $s.document.can_undo -and $s.grid.fields.body.text -ceq '{\pos(-1000,-1000)}Unsaved history café 日本語 Ω'}
    $editedEvents=@($events);Grid-EditEvent $editedEvents 0 9 '{\pos(-1000,-1000)}Unsaved history café 日本語 Ω';Grid-Content $edited $editedEvents 0 @(0)
    Entry-TypeTarget (Grid-Field $edited 'end') $draftEndText
    $draft=Video02-Wait 'independent-timing-draft' {param($s) $s.document.draft -and [TimeSpan]::Parse($s.grid.fields.end.text).TotalMilliseconds -eq $draftEnd}
    $null=Video02-Mouse 'focus-waveform' 'MouseMove' 800
    $focused=Video02-Wait 'post-focus-baseline' {param($s) $s.waveform.focused -and $s.video.keyboard_context -ceq 'Audio'}
    $committedEvents=@($editedEvents);Grid-EditEvent $committedEvents 0 2 $draftEndText
    if($focused.state.document.draft) {
        if((Video02-Editor $focused) -cne (Video02-Editor $draft)) {throw 'VIDEO-02 focus changed a timing draft without an explicit committed end transaction.'}
        $script:video02RangeEnd=$sourceEnd;$focusOutcome='draft-preserved'
    } else {
        Grid-Content $focused $committedEvents 0 @(0)
        if($focused.state.document.revision -le $draft.state.document.revision -or !$focused.state.document.modified -or !$focused.state.document.can_undo) {throw 'VIDEO-02 focus timing commit has no distinct document/history revision.'}
        $script:video02RangeEnd=$draftEnd;$focusOutcome='exact-end-committed'
    }
    $result.focus_boundary=@{outcome=$focusOutcome;source_end_ms=$sourceEnd;draft_end_ms=$draftEnd;applied_end_ms=$script:video02RangeEnd;before_sequence=$draft.state.sequence;after_sequence=$focused.state.sequence;before_document=$draft.state.document;after_document=$focused.state.document}
    $script:video02Baseline=Video02-Editor $focused;[IO.File]::WriteAllText((Join-Path $outputPath 'video02-post-focus-baseline.json'),$script:video02Baseline)

    $script:video02Stage='B1-paused';$pair=Video02-StationaryPair
    $at=Video02-Drawn 'B1-paused-drawn' $pair.point.frame;$null=Video02-Stopped 'B1-remains-stopped';Video02-Stage 'B1-paused' $at @{gesture_id=$pair.gesture_id;driver='owned-native-window-messages';immediate_seek_count=1;stationary_release_seek_count=0}
    $null=Entry-CaptureImage 'video02-B1-paused' $at.tree

    $script:video02Stage='B2-active-held';$playing=Video02-Playing 'B2';$press=Video02-Mouse 'B2-press' 'MiddleDown' 820 'Press'
    $pressSeek=@($press.events|Where-Object kind -CEQ 'PlaybackSeek')
    if($pressSeek.Count -ne 1 -or $pressSeek[0].phase -cne 'Playing' -or !$pressSeek[0].audio_clock -or !$pressSeek[0].uses_audio -or $pressSeek[0].expected_audio_id -ne $playing.state.audio.playback.id -or $pressSeek[0].observed_audio_id -ne $pressSeek[0].expected_audio_id -or
       !$pressSeek[0].observed_audio_playing -or $pressSeek[0].observed_audio_starting -or $pressSeek[0].observed_audio_stopping -or $pressSeek[0].observed_audio_completed -or $null -eq $pressSeek[0].observed_audio_sampled_at_us -or $pressSeek[0].observed_audio_sampled_at_us -gt $pressSeek[0].timestamp_us -or
       $pressSeek[0].video_generation -ne $script:video02Source.video_generation -or $pressSeek[0].audio_generation -ne $script:video02Source.audio_generation -or $pressSeek[0].observed_video_generation -ne $script:video02Source.video_generation -or $pressSeek[0].observed_audio_generation -ne $script:video02Source.audio_generation -or
       $pressSeek[0].observed_audio_range_start_sample -ne 400*48 -or $pressSeek[0].observed_audio_range_end_sample -ne $script:video02RangeEnd*48 -or $pressSeek[0].observed_audio_current_sample -lt 400*48 -or $pressSeek[0].observed_audio_current_sample -ge $script:video02RangeEnd*48) {throw 'VIDEO-02 B2 first press was not delivered during actual Playing with its original acknowledged audio ownership; the short fixture is infeasible for this run.'}
    $sameTarget=Video02-Waveform $press.after;$samePoints=@(for($x=$press.point.x+1;$x -le $press.point.x+4;$x++){Video02-PointAtCommand $sameTarget $x});$samePoint=$samePoints|Where-Object {$_.local_x -gt $press.point.local_x -and $_.frame -eq $press.point.frame}|Select-Object -First 1
    if(!$samePoint) {throw 'VIDEO-02 same-frame held move has no representable distinct native point.'}
    $same=Video02-Mouse 'B2-held-same-frame' 'MouseMove' $samePoint.milliseconds 'HeldMove' -Exact
    if($same.point.frame -ne $press.point.frame -or $same.point.local_x -le $press.point.local_x) {throw 'VIDEO-02 same-frame move did not deliver a distinct position within the same START frame.'}
    $reverse=Video02-Mouse 'B2-held-reverse' 'MouseMove' 600 'HeldMove';$release=Video02-Mouse 'B2-release' 'MiddleUp' 680 'Release'
    $gesture=@($press,$same,$reverse,$release)
    $restarts=0
    foreach($input in $gesture) {for($i=0;$i -lt $input.gestures.Count;$i++) {
        $delivered=$input.gestures[$i];$limit=if($i+1 -lt $input.gestures.Count){$input.gestures[$i+1].sequence}else{[long]::MaxValue};$causal=@($input.events|Where-Object {$_.sequence -gt $delivered.sequence -and $_.sequence -lt $limit})
        $restart=@($causal|Where-Object {$_.kind -ceq 'PlaybackBegin' -and $_.cause -ceq 'ActiveRestart'});$gate=@($causal|Where-Object {$_.kind -ceq 'PlaybackPhase' -and $_.next_phase -ceq 'WaitingForVideo'})
        if($delivered.gesture_id -ne $press.event.gesture_id -or !$delivered.routes_seek -or $restart.Count -ne 1 -or $restart[0].requested_frame -ne $input.point.mapped_frame -or $restart[0].requested_range_end_ms -ne $script:video02RangeEnd -or $gate.Count -ne 1 -or $gate[0].sequence -le $restart[0].sequence) {throw 'VIDEO-02 active routed seek did not re-enter its actual video gate with the exact independently mapped target, original range and same gesture identity.'}
        $restarts+=$restart.Count
    }}
    $releaseBegins=@($release.events|Where-Object {$_.kind -ceq 'PlaybackBegin' -and $_.sequence -gt $release.event.sequence})
    if($releaseBegins.Count -ne 1) {throw 'VIDEO-02 final Release has no unique subsequent Begin distinct from the SDK pre-release HeldMove.'}
    $at=Video02-Wait 'B2-release-real-audio-clock' {param($s) $s.playback.phase -ceq 'Playing' -and $s.playback.audio_clock -and $s.audio.playback.playing -and !$s.audio.playback.starting -and !$s.audio.playback.stopping -and @($s.diagnostic_trace.events|Where-Object {$_.sequence -gt $releaseBegins[0].sequence -and $_.kind -ceq 'PlaybackPhase' -and $_.next_phase -ceq 'Playing'}).Count -eq 1}
    Video02-ProveGate 'B2-final-release' $at $releaseBegins[0] $release.point.mapped_frame
    $active=Video02-Drawn 'B2-current-playing-drawn' -1 -Playing -InitialSample $at
    if($active.state.audio.playback.id -ne $at.state.audio.playback.id -or $active.state.audio.playback.first -ne $release.point.mapped_frame*40*48 -or $active.state.audio.playback.end -ne $script:video02RangeEnd*48) {throw 'VIDEO-02 active barcode checkpoint belongs to another playback range or audio owner.'}
    $null=Entry-CaptureImage 'video02-B2-current-playing' $active.tree
    $stop=Video02-Key 'B2-bounded-stop' 'Ctrl+Shift+F8';$at=Video02-Stopped 'B2-stopped';Video02-Stage 'B2-active-held' $at @{gesture_id=$press.event.gesture_id;first_seek_phase=$pressSeek[0].phase;observed_restart_count=$restarts;physical_interruption_inferred=$false;audio_id_before=$playing.state.audio.playback.id;io_release_delivered_phases=@($release.gestures.kind);release_target_frame=$release.point.mapped_frame;actual_checkpoint_frame=$active.state.video.drawn_frame_number;actual_checkpoint_sequence=$active.state.sequence}

    $script:video02Stage='B3-natural-completion';$null=Video02-Playing 'B3';$group=Video02-B3HeldPair;$press=$group.press;$move=$group.move
    $at=Video02-Stopped 'B3-completed-without-new-input';$completion=Video02-B3Trace $at $group.before_trace_sequence $group.points -Completed;$finish=@($completion.finish);$stop=@($completion.stop)
    $finalFrame=[int][Math]::Ceiling($script:video02RangeEnd/40.0)-1;$at=Video02-Drawn 'B3-natural-final' $finalFrame
    $release=Video02-Mouse 'B3-release-after-completed-stop' 'MiddleUp' 720 'Release'
    if($release.event.gesture_id -ne $press.event.gesture_id -or $release.event.sequence -le $stop[0].sequence -or !$release.event.routes_seek -or @($release.events|Where-Object kind -CEQ 'PlaybackBegin').Count) {throw 'VIDEO-02 release after completed Stop resurrected the retired range.'}
    $at=Video02-Drawn 'B3-paused-release-drawn' $release.point.frame;Video02-Stage 'B3-natural-completion' $at @{gesture_id=$press.event.gesture_id;finish_sequence=$finish[0].sequence;stop_sequence=$stop[0].sequence;release_sequence=$release.event.sequence;move_during_finishing='not-delivered'}

    $script:video02Stage='B4-explicit-stop';$playing=Video02-Playing 'B4';$press=Video02-Mouse 'B4-press' 'MiddleDown' 800 'Press';$move=Video02-Mouse 'B4-held-move' 'MouseMove' 880 'HeldMove';$key=Video02-Key 'B4-explicit-video-stop' 'Ctrl+Shift+F8'
    $stop=@($key.events|Where-Object {$_.kind -ceq 'PlaybackStop' -and $_.cause -ceq 'UserStop'})
    if($stop.Count -ne 1 -or $stop[0].phase -cnotin @('WaitingForVideo','WaitingForAudio','Playing') -or $stop[0].range_end_ms -ne $script:video02RangeEnd -or
       $stop[0].video_generation -ne $script:video02Source.video_generation -or $stop[0].audio_generation -ne $script:video02Source.audio_generation -or $stop[0].observed_video_generation -ne $script:video02Source.video_generation -or $stop[0].observed_audio_generation -ne $script:video02Source.audio_generation) {throw 'VIDEO-02 real video/stop route has no explicit UserStop receipt.'}
    $at=Video02-Stopped 'B4-audio-ownership-revoked';$cancel=@((Video02-Events $at (Video02-Last $move.after))|Where-Object kind -CEQ 'Cancel');$held=$at.state.waveform.dragging
    if(!$held -and ($cancel.Count -ne 1 -or $cancel[0].gesture_id -ne $press.event.gesture_id)) {throw 'VIDEO-02 explicit-stop focus/capture retirement has no causal cancellation receipt.'}
    $release=Video02-Mouse 'B4-release-after-stop' 'MiddleUp' 640 $(if($held){'Release'}else{''})
    if(@($release.events|Where-Object kind -CEQ 'PlaybackBegin').Count -or $release.after.state.playback.phase -cne 'Stopped' -or $release.after.state.audio.playback.id -ne 0) {throw 'VIDEO-02 post-Stop release restarted transport or audio ownership.'}
    $at=Video02-Drawn 'B4-paused-drawn' $(if($held){$release.point.frame}else{$at.state.video.requested_frame});Video02-Stage 'B4-explicit-stop' $at @{stop_sequence=$stop[0].sequence;gesture_retained=$held;cancellations=@($cancel);revoked_audio_id=$stop[0].expected_audio_id}

    $script:video02Stage='B5-endpoints';$null=Video02-Playing 'B5';$press=Video02-Mouse 'B5-exact-exclusive-end' 'MiddleDown' $script:video02RangeEnd 'Press' -Exact
    $rangeStop=@($press.events|Where-Object {$_.kind -ceq 'PlaybackStop' -and $_.cause -ceq 'RangeExit'})
    if($rangeStop.Count -ne 1 -or $rangeStop[0].range_end_ms -ne $script:video02RangeEnd) {throw 'VIDEO-02 exact exclusive-end seek did not retire the bounded range.'}
    $null=Video02-Stopped 'B5-end-stopped';$null=Video02-Drawn 'B5-exact-end-drawn' $press.point.frame
    $outside=Video02-Mouse 'B5-outside-range' 'MouseMove' 3350 'HeldMove';$null=Video02-Drawn 'B5-source-clamped-drawn' 79
    $inside=Video02-Mouse 'B5-return-inside' 'MouseMove' 800 'HeldMove';$null=Video02-Drawn 'B5-return-inside-drawn' $inside.point.frame;$release=Video02-Mouse 'B5-release' 'MiddleUp' 840 'Release'
    foreach($input in @($outside,$inside,$release)) {if($input.event.gesture_id -ne $press.event.gesture_id -or @($input.events|Where-Object kind -CEQ 'PlaybackBegin').Count -or $input.after.state.playback.phase -cne 'Stopped' -or $input.after.state.audio.playback.id -ne 0) {throw 'VIDEO-02 endpoint/outside/return seek extended or resurrected the bounded range.'}}
    $at=Video02-Drawn 'B5-final-paused-drawn' $release.point.frame;Video02-Stage 'B5-endpoints' $at @{exclusive_end_ms=$script:video02RangeEnd;range_stop_sequence=$rangeStop[0].sequence;outside_target_ms=$outside.point.milliseconds;outside_clamped_frame=79}

    $script:video02Stage='B6-escape-cancel';$press=Video02-Mouse 'B6-press' 'MiddleDown' 1000 'Press';$move=Video02-Mouse 'B6-held-move' 'MouseMove' 1200 'HeldMove';$before=Video02-Drawn 'B6-issued-seek-drawn' $move.point.frame;$key=Video02-Key 'B6-escape' 'Esc'
    $cancel=@($key.events|Where-Object {$_.kind -ceq 'Cancel' -and $_.cancel_cause -ceq 'Escape'})
    if($cancel.Count -ne 1 -or $cancel[0].gesture_id -ne $press.event.gesture_id -or $key.after.state.waveform.dragging -or $key.after.state.waveform.gesture_id -ne 0) {throw 'VIDEO-02 Escape did not retire the live seek gesture.'}
    $late=Video02-Mouse 'B6-late-release' 'MiddleUp' 1600
    if(@($late.events|Where-Object {$_.kind -cin @('WorkspaceSeek','PlaybackSeek','PlaybackBegin','VideoRequested')}).Count -or $late.after.state.video.requested_frame -ne $before.state.video.requested_frame -or $late.after.state.video.frame_revision -ne $before.state.video.frame_revision -or (Video02-Version $late.after.state.video.accepted_version) -cne (Video02-Version $before.state.video.accepted_version)) {throw 'VIDEO-02 cancelled late release changed the already-issued seek or resurrected transport.'}
    $at=Video02-Drawn 'B6-cancel-retains-issued-draw' $move.point.frame;Video02-Stage 'B6-escape-cancel' $at @{gesture_id=$press.event.gesture_id;cancel_sequence=$cancel[0].sequence;capture_loss=$result.capture_loss}
    $null=Entry-CaptureImage 'video02-B6-cancel' $at.tree

    $script:video02Stage='B7-teardown';$script:video02Baseline=$null
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($document)) -cne $sourceBytes -or (Get-FileHash -Algorithm SHA256 -LiteralPath $media).Hash -cne $hash) {throw 'VIDEO-02 seek stages mutated their original subtitle or media fixture.'}
    $save=Video02-Key 'B7-save-existing-document' 'Ctrl+S'
    $at=Video02-Wait 'B7-save-checkpoint' {param($s) $s.document.path -ceq $document -and !$s.document.modified -and !$s.document.draft -and $s.document.revision -gt $save.before.state.document.revision}
    Grid-Content $at $committedEvents 0 @(0)
    $savedBytes=[IO.File]::ReadAllBytes($document);$savedLines=[Text.UTF8Encoding]::new($false,$true).GetString($savedBytes).TrimStart([char]0xfeff) -split '\r?\n'
    if((@($savedLines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'}) -join "`n") -cne ($committedEvents -join "`n") -or (@($savedLines|Where-Object {$_ -cmatch '^Style:'}) -join "`n") -cne ($script:gridStyles -join "`n")) {throw 'VIDEO-02 explicit teardown Save did not write the complete independent body/timing/style checkpoint.'}
    [IO.File]::WriteAllBytes((Join-Path $outputPath 'video02-checkpoint.ass'),$savedBytes)
    $native=Entry-NativeWindow $at $at.tree.MainWindow
    if(!$native.window.Enabled -or $native.hwnd -ne $at.state.hwnd -or $native.window.ProcessId -ne $session.Process.Id) {throw 'VIDEO-02 teardown lost the original enabled owned main HWND.'}
    $close=[ordered]@{process_id=$session.Process.Id;window_id=$at.state.window_id;hwnd=$native.hwnd;sequence=$at.state.sequence;close_posted=$false;normal_exit=$false;exit_code=$null;disposed=$false}
    $result.video02_close=$close;$session.CloseOwnedWindow([long]$native.hwnd);$close.close_posted=$true
    $remaining=[int][Math]::Min(5000,180000-$watch.ElapsedMilliseconds);if($remaining -le 0){throw 'VIDEO-02 exhausted its normal-close deadline.'}
    $exit=$session.WaitForExit($remaining);$close.exit_code=$exit;$result.launches+=@{phase=$phase;process_id=$session.Process.Id;exit_code=$exit}
    if($exit -ne 0) {throw 'VIDEO-02 normal teardown exited nonzero.'}
    $close.normal_exit=$true;$session.Dispose();$close.disposed=$true;$script:session=$null;$script:base=$null;Check-Process
    Video02-Stage 'B7-teardown' $at @{close=$close;source_unchanged_through_seek_stages=$true;explicit_save_command='subtitle/save';before_save_sequence=$save.before.state.sequence;saved_checkpoint='video02-checkpoint.ass';initial_checkpoint='video02-initial.ass'}
}
function Entry-Scenario {Video02-Run}
function Assert-Video02Report($Report,[string]$Directory) {
    foreach($name in 'assertions','video02_stages','video02_inputs','video02_checkpoints','video02_gates','launches','failures') {Video02-Require $Report $name ([array])}
    foreach($name in 'business_elapsed_ms','cleanup_elapsed_ms') {Video02-Require $Report $name ([long])}
    if($Report.scenario -cne 'real-entry-video02' -or $Report.status -cne 'passed' -or !$Report.normal_exit -or $Report.business_elapsed_ms -ge 180000 -or $Report.cleanup_elapsed_ms -ge 15000 -or
       ($Report.assertions -join ',') -cne ($script:video02Stages -join ',') -or ($Report.video02_stages.id -join ',') -cne ($script:video02Stages -join ',') -or
       @($Report.video02_stages|Where-Object status -CNE 'passed').Count -or $Report.launches.Count -ne 1 -or $Report.launches[0].exit_code -ne 0 -or $Report.failures.Count -or
       ($Report.video02_gates.id -join ',') -cne 'B2,B2-final-release,B3,B4,B5' -or @($Report.video02_checkpoints|Where-Object {$_.id -ceq 'B2-current-playing-drawn' -and $_.playing -eq $true}).Count -ne 1 -or
       $Report.capture_loss.status -cne 'unrun' -or $Report.acceptance_status -cne 'partial' -or !$Report.video02_close.normal_exit -or !$Report.video02_close.disposed -or $Report.video02_close.process_id -ne $Report.launches[0].process_id) {throw 'VIDEO-02 report lacks its exact bounded stage, unsupported-route or normal-teardown evidence.'}
    foreach($checkpoint in $Report.video02_checkpoints) {
        if([IO.Path]::GetFileName($checkpoint.file) -cne $checkpoint.file) {throw 'VIDEO-02 checkpoint escaped its run directory.'}
        $state=Get-Content (Join-Path $Directory $checkpoint.file) -Raw|ConvertFrom-Json
        if(!$state.success -or $state.sequence -ne $checkpoint.sequence -or $state.process_id -ne $Report.launches[0].process_id -or $state.video.source_generation -ne $checkpoint.source_generation -or !$state.video.current_frame_drawn -or
           $state.video.requested_frame -ne $checkpoint.expected_frame -or $state.video.drawn_frame_number -ne $checkpoint.expected_frame -or $state.video.upload_revision -ne $state.video.drawn_revision -or
           (Video02-Version $state.video.accepted_version) -cne (Video02-Version $state.video.uploaded_version) -or (Video02-Version $state.video.accepted_version) -cne (Video02-Version $state.video.drawn_version)) {throw 'VIDEO-02 retained checkpoint lost its current source/frame/tuple/revision identity.'}
        Video02-Pixels $state $checkpoint.expected_frame $Directory
    }
}

function Assert-PickerReadinessDiagnosticReport($Report,[string]$Directory) {
    $timelines=@(Get-ChildItem -LiteralPath $Directory -Filter 'picker-timeline-*.json')
    if($Report.scenario -cne 'real-entry-picker-readiness-diagnostic' -or $Report.acceptance_status -cne 'diagnostic_only' -or
       $Report.status -cne 'passed' -or !$Report.normal_exit -or $Report.launches.Count -ne 1 -or $Report.launches[0].exit_code -ne 0 -or
       $Report.business_elapsed_ms -ge 180000 -or $Report.cleanup_elapsed_ms -ge 15000 -or $Report.failures.Count -or
       ($Report.assertions -join ',') -cne 'VideoAudioSubtitlePickersReadyAndDocumentBound' -or $timelines.Count -ne 3) {throw 'Picker readiness diagnostic lacks bounded setup and normal-exit evidence.'}
    $checkpoint=$Report.picker_readiness.binding_checkpoint
    if([IO.Path]::GetFileName($checkpoint) -cne $checkpoint){throw 'Picker checkpoint escaped its run directory.'}
    $state=Get-Content (Join-Path $Directory $checkpoint) -Raw|ConvertFrom-Json
    if(!$state.success -or $state.document.loading -or $state.document.modified -or $state.grid.total_rows -ne 4 -or
       $state.process_id -ne $Report.launches[0].process_id -or [IO.Path]::GetFileName($state.document.path) -cne 'video02-owner.ass' -or
       !$state.video.loaded -or $state.video.opening -or !$state.audio.loaded -or $state.audio.opening) {throw 'Picker setup lacks completed media and original four-row document binding.'}
    $titles=@()
    foreach($file in $timelines) {
        $samples=@(Get-Content -LiteralPath $file.FullName -Raw|ConvertFrom-Json)
        $last=$samples[-1];$ready=@($last.windows|Where-Object {$_.Class -ceq '#32770' -and $_.Visible -and $_.Enabled})
        if($ready.Count -ne 1 -or $last.elapsed_ms -ge 5000){throw 'Picker timeline does not end in unique readiness within five seconds.'}
        $owners=@($last.windows|Where-Object {$_.Handle -eq $ready[0].Owner -and $_.Handle -eq $state.hwnd -and $_.ProcessId -eq $state.process_id -and $_.Visible -and !$_.Enabled})
        if($ready[0].ProcessId -ne $state.process_id -or $owners.Count -ne 1){throw 'Picker readiness timeline lost the original disabled main owner.'}
        $titles+=$ready[0].Text
    }
    if(($titles|Sort-Object) -join '|' -cne 'Open ASS / SSA / SRT / TTXT / TXT / MicroDVD / Matroska subtitles|Open audio|Open video'){throw 'Picker readiness diagnostic omitted a setup route.'}
}
