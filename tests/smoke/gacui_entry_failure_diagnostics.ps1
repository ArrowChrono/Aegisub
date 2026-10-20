function Entry-CaptureFailureDebugger {
    $record=[ordered]@{status='not_requested';process_id=$null;phase=$phase;last_request_sequence=$sequence;started_elapsed_ms=$watch.ElapsedMilliseconds;started_utc=[DateTime]::UtcNow.ToString('O');timeout_ms=$null;exit_code=$null;dump_present=$false;dump_complete=$null;detached=$null;forced_collector_termination=$false;target_execution_after_capture='not_observed'}
    if(!$FailureDebugger) {return $record}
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
