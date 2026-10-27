function Entry-Video02FailureDebuggerPlan($Target,[string]$ExpectedExecutable,[long]$NowTick,[long]$CleanupElapsedMs,[long]$SupervisorDeadline) {
    $plan=[ordered]@{status='no_owned_target';process_id=$null;target_started_utc=$null;collector_deadline_tick=$null;wait_deadline_tick=$null;commands=$null;arguments=$null}
    if(!$Target){return [pscustomobject]$plan}
    if($Target.HasExited){$plan.status='target_exited';return [pscustomobject]$plan}
    if(![string]::Equals($Target.MainModule.FileName,$ExpectedExecutable,[StringComparison]::OrdinalIgnoreCase)){throw 'Failure debugger target differs from the owned entry executable.'}
    $budget=[long][Math]::Min(8000,[Math]::Min(15000-$CleanupElapsedMs-7000,$SupervisorDeadline-$NowTick-7000))
    if($budget -le 2000){$plan.status='deadline_exhausted';return [pscustomobject]$plan}
    $plan.status='ready';$plan.process_id=$Target.Id;$plan.target_started_utc=$Target.StartTime.ToUniversalTime().ToString('O')
    $plan.collector_deadline_tick=$NowTick+$budget;$plan.wait_deadline_tick=$NowTick+[Math]::Min(6000,$budget-2000)
    $plan.commands='.lastevent; .effmach; lmv m AegisubGac; ~; ~* kn 0n64; .dump /m "failure.dmp"; .detach; q'
    $plan.arguments=@('-pd','-p',[string]$plan.process_id,'-y',[IO.Path]::GetDirectoryName($ExpectedExecutable),'-cf','failure.cdb','-logo','failure-cdb.log')
    return [pscustomobject]$plan
}
function Entry-CaptureVideo02FailureDebugger($Record) {
    $startedTick=[Environment]::TickCount64;$debugger=$null;$started=$false;$stdout=$null;$stderr=$null;$plan=$null
    $Record.mode='video02_bounded_minidump';$Record.collector_max_ms=8000;$Record.wait_max_ms=6000;$Record.cleanup_reserved_ms=7000
    $Record.output_complete=$null;$Record.debugger_exited=$null
    try {
        if(!$video02CleanupWatch){throw 'VIDEO-02 failure collection requires its already-started cleanup deadline.'}
        $target=if($session){$session.Process}else{$null}
        $plan=Entry-Video02FailureDebuggerPlan $target $executablePath $startedTick $video02CleanupWatch.ElapsedMilliseconds $SupervisorDeadlineTick
        $Record.status=$plan.status;$Record.process_id=$plan.process_id;$Record.target_started_utc=$plan.target_started_utc
        if($plan.status -cne 'ready'){return $Record}
        $Record.collector_deadline_tick=$plan.collector_deadline_tick;$Record.wait_deadline_tick=$plan.wait_deadline_tick
        $Record.timeout_ms=$plan.wait_deadline_tick-$startedTick;$Record.collector_budget_ms=$plan.collector_deadline_tick-$startedTick
        [IO.File]::WriteAllText((Join-Path $outputPath 'failure.cdb'),$plan.commands,[Text.Encoding]::ASCII)
        $start=[Diagnostics.ProcessStartInfo]::new($FailureDebugger)
        $start.WorkingDirectory=$outputPath;$start.UseShellExecute=$false;$start.CreateNoWindow=$true;$start.WindowStyle=[Diagnostics.ProcessWindowStyle]::Hidden
        $start.RedirectStandardOutput=$true;$start.RedirectStandardError=$true
        foreach($argument in $plan.arguments){$start.ArgumentList.Add($argument)}
        if($target.HasExited){$Record.status='target_exited';return $Record}
        if($target.Id -ne $plan.process_id -or $target.StartTime.ToUniversalTime().ToString('O') -cne $plan.target_started_utc -or
           ![string]::Equals($target.MainModule.FileName,$executablePath,[StringComparison]::OrdinalIgnoreCase)){throw 'Owned failure debugger target identity changed before attach.'}
        if([Environment]::TickCount64 -ge $plan.wait_deadline_tick){$Record.status='deadline_exhausted';return $Record}
        $debugger=[Diagnostics.Process]::new();$debugger.StartInfo=$start
        if(!$debugger.Start()){throw 'Failure debugger did not start.'}
        $started=$true;$Record.debugger_process_id=$debugger.Id
        $stdout=$debugger.StandardOutput.ReadToEndAsync();$stderr=$debugger.StandardError.ReadToEndAsync()
        $remaining=[int][Math]::Max(0,$plan.wait_deadline_tick-[Environment]::TickCount64)
        if($remaining -gt 0 -and $debugger.WaitForExit($remaining)){$Record.exit_code=$debugger.ExitCode;$Record.status='completed'}
        else {$Record.status='timed_out'}
    } catch {$Record.status='capture_failed';$Record.error=$_.Exception.Message}
    finally {
        if($debugger) {
            try {
                if($started -and !$debugger.HasExited) {
                    $Record.forced_collector_termination=$true;$Record.target_execution_after_capture='unknown_after_forced_collector_exit'
                    $debugger.Kill()
                    $remaining=[int][Math]::Max(0,[Math]::Min(1000,$plan.collector_deadline_tick-[Environment]::TickCount64))
                    if($remaining -gt 0){$null=$debugger.WaitForExit($remaining)}
                }
                if($started){$Record.debugger_exited=$debugger.HasExited}
                if($stdout -and $stderr) {
                    $remaining=[int][Math]::Max(0,$plan.collector_deadline_tick-[Environment]::TickCount64)
                    if($remaining -gt 0){$null=[Threading.Tasks.Task]::WaitAll([Threading.Tasks.Task[]]@($stdout,$stderr),$remaining)}
                    $Record.output_complete=$stdout.IsCompletedSuccessfully -and $stderr.IsCompletedSuccessfully
                    $transport=''
                    if($stdout.IsCompletedSuccessfully){$transport+=$stdout.Result}
                    if($stderr.IsCompletedSuccessfully){$transport+=$stderr.Result}
                    [IO.File]::WriteAllText((Join-Path $outputPath 'failure-cdb-transport.log'),$transport)
                    $Record.dump_complete=if($transport -cmatch '(?m)^Dump successfully written\r?$'){$true}elseif($Record.output_complete){$false}else{$null}
                    $Record.detached=if($transport -cmatch '(?m)^Detached\r?$'){$true}elseif($Record.output_complete){$false}else{$null}
                }
            } catch {
                $Record.collector_cleanup_error=$_.Exception.Message
                if($Record.status -cne 'timed_out'){$Record.status='capture_failed'}
            } finally {$debugger.Dispose()}
        }
        $Record.dump_present=Test-Path -LiteralPath (Join-Path $outputPath 'failure.dmp') -PathType Leaf
        $Record.collector_elapsed_ms=[Environment]::TickCount64-$startedTick
        if($plan -and $plan.collector_deadline_tick -and [Environment]::TickCount64 -gt $plan.collector_deadline_tick){$Record.collector_deadline_exceeded=$true;if($Record.status -ceq 'completed'){$Record.status='timed_out'}}
        if($Record.status -ceq 'completed' -and ($Record.exit_code -ne 0 -or !$Record.output_complete -or !$Record.dump_present -or $Record.dump_complete -ne $true -or $Record.detached -ne $true)){$Record.status='capture_failed'}
        $Record.finished_elapsed_ms=$watch.ElapsedMilliseconds
        $Record|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath 'failure-debugger.json') -Encoding utf8NoBOM
    }
    return $Record
}
function Entry-CaptureFailureDebugger {
    $record=[ordered]@{status='not_requested';process_id=$null;phase=$phase;last_request_sequence=$sequence;started_elapsed_ms=$watch.ElapsedMilliseconds;started_utc=[DateTime]::UtcNow.ToString('O');timeout_ms=$null;exit_code=$null;dump_present=$false;dump_complete=$null;detached=$null;forced_collector_termination=$false;target_execution_after_capture='not_observed'}
    if(!$FailureDebugger) {return $record}
    if($Video02Workflow) {return Entry-CaptureVideo02FailureDebugger $record}
    if(!$session) {$record.status='no_owned_target';return $record}
    if($session.Process.HasExited) {$record.status='target_exited';return $record}
    $record.process_id=$session.Process.Id
    $budget=[Math]::Min(45000,$SupervisorDeadlineTick-[Environment]::TickCount64-3000)
    if($budget -le 0) {$record.status='deadline_exhausted';return $record}
    $record.timeout_ms=$budget
    $debugger=$null;$started=$false
    try {
        $target=$session.Process
        if(![string]::Equals($target.MainModule.FileName,$executablePath,[StringComparison]::OrdinalIgnoreCase)) {throw 'Failure debugger target differs from the owned entry executable.'}
        $record.target_started_utc=$target.StartTime.ToUniversalTime().ToString('O')
        $commands='.lastevent; .effmach; lmv m AegisubGac; ~* kn 24; .dump /ma "failure.dmp"; .detach; q'
        [IO.File]::WriteAllText((Join-Path $outputPath 'failure.cdb'),$commands,[Text.Encoding]::ASCII)
        $start=[Diagnostics.ProcessStartInfo]::new($FailureDebugger)
        $start.WorkingDirectory=$outputPath;$start.UseShellExecute=$false;$start.CreateNoWindow=$true
        $start.RedirectStandardOutput=$true;$start.RedirectStandardError=$true
        foreach($argument in @('-pd','-p',[string]$record.process_id,'-y',[IO.Path]::GetDirectoryName($executablePath),'-cf','failure.cdb','-logo','failure-cdb.log')) {$start.ArgumentList.Add($argument)}
        $debugger=[Diagnostics.Process]::new();$debugger.StartInfo=$start
        if(!$debugger.Start()) {throw 'Failure debugger did not start.'}
        $started=$true
        $record.debugger_process_id=$debugger.Id
        $stdout=$debugger.StandardOutput.ReadToEndAsync();$stderr=$debugger.StandardError.ReadToEndAsync()
        if(!$debugger.WaitForExit([int]$budget)) {
            $record.status='timed_out'
            $record.forced_collector_termination=$true;$record.target_execution_after_capture='unknown_after_forced_collector_exit'
            $debugger.Kill();$null=$debugger.WaitForExit(1000)
        } else {$record.exit_code=$debugger.ExitCode;$record.status='completed'}
        if(!$stdout.Wait(1000) -or !$stderr.Wait(1000)) {throw 'Failure debugger output did not finish within its collection deadline.'}
        $transport=$stdout.Result+$stderr.Result
        [IO.File]::WriteAllText((Join-Path $outputPath 'failure-cdb-transport.log'),$transport)
        $record.dump_present=Test-Path -LiteralPath (Join-Path $outputPath 'failure.dmp') -PathType Leaf
        $record.dump_complete=$transport -cmatch '(?m)^Dump successfully written\r?$'
        $record.detached=$transport -cmatch '(?m)^Detached\r?$'
        if($record.status -ceq 'completed' -and ($record.exit_code -ne 0 -or !$record.dump_present -or !$record.dump_complete -or !$record.detached)) {$record.status='capture_failed'}
    } catch {$record.status='capture_failed';$record.error=$_.Exception.Message}
    finally {
        if($debugger) {
            if($started -and !$debugger.HasExited) {
                $record.forced_collector_termination=$true;$record.target_execution_after_capture='unknown_after_forced_collector_exit'
                $debugger.Kill();$null=$debugger.WaitForExit(1000)
            }
            $debugger.Dispose()
        }
        $record.finished_elapsed_ms=$watch.ElapsedMilliseconds
        $record|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath 'failure-debugger.json') -Encoding utf8NoBOM
    }
    return $record
}
