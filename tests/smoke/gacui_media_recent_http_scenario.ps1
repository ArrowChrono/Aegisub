function MediaRecent-Fixtures {
    foreach ($fixture in @(@('recent-tone-a.wav',220),@('recent-tone-b.wav',440))) {
        $stream=[IO.File]::Create((Join-Path $outputPath $fixture[0]))
        $writer=[IO.BinaryWriter]::new($stream)
        try {
            $samples=24000;$rate=12000;$dataBytes=$samples*2
            $writer.Write([Text.Encoding]::ASCII.GetBytes('RIFF'));$writer.Write([int](36+$dataBytes))
            $writer.Write([Text.Encoding]::ASCII.GetBytes('WAVEfmt '));$writer.Write([int]16)
            $writer.Write([int16]1);$writer.Write([int16]1);$writer.Write([int]$rate);$writer.Write([int]($rate*2))
            $writer.Write([int16]2);$writer.Write([int16]16);$writer.Write([Text.Encoding]::ASCII.GetBytes('data'));$writer.Write([int]$dataBytes)
            for ($i=0;$i -lt $samples;$i++) { $writer.Write([int16][Math]::Round(8000*[Math]::Sin(2*[Math]::PI*$fixture[1]*$i/$rate))) }
        } finally { $writer.Dispose() }
    }
}
function MediaRecent-Owner($State) {
    foreach ($field in @('path','revision','can_undo','can_redo','modified','info','styles','events','extradata','event_extradata','event_addresses','rows','ids','active_row','anchor_row','selected_rows','text_selection','draft','draft_range','start_text')) {
        if (($State.$field | ConvertTo-Json -Depth 8 -Compress) -cne ($script:mediaRecentBaseline.$field | ConvertTo-Json -Depth 8 -Compress)) { throw "Recent media changed subtitle owner $field." }
    }
    if ($State.errors.Count) { throw 'Recent media raised an unexpected fixture error.' }
}
function MediaRecent-Dismiss([string] $Target) {
    Export-Key $Target '!KeyPress:ESC'
    $id=Window-Id $false
    $null=Request 'IO' $id '!KeyPress:ESC'
    $null=Export-WaitState { param($s) !$s.audio_menu_open -and !$s.video_menu_open }
}
function MediaRecent-Menu([string] $Type,[string] $Item) {
    $null=Export-WaitState { param($s) $s.owner_enabled -and !$s.file_open -and !$s.message_open -and !$s.audio_menu_open -and !$s.video_menu_open }
    Export-Click ($Type.ToLower()+'Menu')
    $null=Export-WaitState { param($s) $s.targets.$Item }
    Export-Click $Item
}
function MediaRecent-Popup([string] $Type) {
    $prefix=$Type.ToLower()+'Recent'
    $null=Export-WaitState { param($s) $s.owner_enabled -and !$s.file_open -and !$s.message_open -and !$s.audio_menu_open -and !$s.video_menu_open }
    Export-Click ($Type.ToLower()+'Menu')
    $away=Export-Resolve ($Type.ToLower()+'Open')
    $null=Request 'IO' $away.id "!MouseMove:$($away.target.center[0]),$($away.target.center[1])"
    $parent=Export-Resolve $prefix
    if ($parent.id -cne $away.id -or ($parent.target.center -join ',') -ceq ($away.target.center -join ',')) { throw 'Recent hover transition requires distinct rows in the same actual native parent popup.' }
    $null=Request 'IO' $parent.id "!MouseMove:$($parent.target.center[0]),$($parent.target.center[1])"
    return Export-WaitState { param($s) $s.($Type.ToLower()+'_recent_menu').Count -gt 0 }
}
function MediaRecent-AssertPopup($State,[string] $Type,[string[]] $Paths) {
    $field=$Type.ToLower()+'_recent'
    if (($State.$field -join "`n") -cne ($Paths -join "`n")) { throw "$Type MRU order or deduplication mismatch." }
    $items=@($State.($field+'_menu'))
    $expected=@()
    for ($i=0;$i -lt $Paths.Count;$i++) {
        $name=if($Paths[$i].StartsWith('?')){$Paths[$i]}else{[IO.Path]::GetFileName($Paths[$i])}
        $expected+=([string]($i+1)+' '+$name)
    }
    $labels=@($items | ForEach-Object { $_.text.TrimStart('&') } | Sort-Object)
    if (($labels -join "`n") -cne (($expected | Sort-Object) -join "`n") -or @($items | Where-Object { !$_.enabled }).Count) { throw "$Type native popup labels/enabled items differ from wx pseudo-fulltext and file-basename contract." }
    MediaRecent-Owner $State
}
function MediaRecent-Picker([string] $Type,[string] $Name) {
    MediaRecent-Menu $Type ($Type.ToLower()+'Open')
    $picker=Export-WaitState { param($s) $s.file_open -and $s.targets.fileName -and $s.targets.fileOpen }
    $full=[IO.Path]::GetFullPath($Name,$outputPath)
    $entry=if($picker.file_directory){[IO.Path]::GetRelativePath($picker.file_directory,$full)}else{$full}
    Export-Type 'fileName' $entry
    Export-Click 'fileOpen'
    $null=Export-WaitState { param($s) !$s.file_open -and $s.owner_enabled }
}
function MediaRecent-Video([int] $Width,[int] $Height) {
    $null=DummyVideo-Open
    foreach ($entry in @(@('dummyWidth',[string]$Width),@('dummyHeight',[string]$Height),@('dummyFps','25'),@('dummyFrames','96'))) { Export-Type $entry[0] $entry[1] }
    $null=Export-WaitState { param($s) $s.controls.dummyAccept.enabled }
    Export-Click 'dummyAccept'
    return Export-WaitState { param($s) !$s.dummy_open -and $s.video_loaded -and !$s.video_opening -and $s.video_width -eq $Width -and $s.video_height -eq $Height -and $s.video_provider -ceq 'Dummy' -and $s.video_frames -eq 96 -and $s.video_fps -eq 25 -and $s.displayed_frame -ge 0 -and $s.surface_drawn_frame -eq $s.displayed_frame }
}
function MediaRecent-Scenario {
    if ($Transport -cne 'http') { throw 'Recent media requires actual native HTTP automation.' }
    $result.visual_artifacts=@()
    $script:mediaRecentBaseline=Export-WaitState { param($s) $s.geometry_ready -and $s.owner_enabled -and $s.targets.audioMenu -and $s.targets.videoMenu }
    foreach ($type in @('Video','Audio')) {
        $empty=MediaRecent-Popup $type
        $items=@($empty.($type.ToLower()+'_recent_menu'))
        if ($empty.($type.ToLower()+'_recent').Count -or $items.Count -ne 1 -or $items[0].text -cne 'Empty' -or $items[0].enabled) { throw "$type initial Recent Empty is not disabled." }
        Export-Capture ($type.ToLower()+'RecentEmpty') "$type empty disabled real Recent popup"
        MediaRecent-Dismiss ($type.ToLower()+'RecentEmpty')
    }
    Export-Click 'startDraft';Export-Key 'startDraft' '!KeyPress:Ctrl+A';Export-Key 'startDraft' '!Type:0:00:04.25'
    $script:mediaRecentBaseline=Export-WaitState { param($s) $s.draft -and $s.start_text -ceq '0:00:04.25' -and ($s.draft_range -join ',') -ceq '4250,5000' }
    $first=MediaRecent-Video 640 360
    MediaRecent-Owner $first
    $second=MediaRecent-Video 800 450
    MediaRecent-Owner $second
    $paths=@($second.video_path,$first.video_path)
    $popup=MediaRecent-Popup 'Video';MediaRecent-AssertPopup $popup 'Video' $paths
    Export-Capture 'videoRecent1' 'Two accepted Dummy sources with full pseudo filenames in actual Video Recent popup'
    MediaRecent-Dismiss 'videoRecent1'
    $null=DummyVideo-Open;Export-Type 'dummyWidth' '900';Export-Click 'dummyCancel'
    $cancel=DummyVideo-Closed
    if ($cancel.video_generation -ne $second.video_generation -or ($cancel.video_recent -join "`n") -cne ($paths -join "`n")) { throw 'Dummy Cancel changed source generation or Recent history.' }
    MediaRecent-Owner $cancel
    $popup=MediaRecent-Popup 'Video';MediaRecent-AssertPopup $popup 'Video' $paths
    Export-Click 'videoRecent1'
    $reopened=Export-WaitState { param($s) $s.video_loaded -and !$s.video_opening -and $s.video_width -eq 640 -and $s.video_height -eq 360 -and $s.video_provider -ceq 'Dummy' -and $s.video_generation -gt $second.video_generation -and $s.surface_drawn_frame -eq $s.displayed_frame -and $s.displayed_frame -ge 0 }
    if ($reopened.file_created -ne $popup.file_created -or $reopened.video_path -cne $first.video_path) { throw 'Video Recent reopened through a picker or selected the wrong accepted source.' }
    $paths=@($first.video_path,$second.video_path)
    $popup=MediaRecent-Popup 'Video';MediaRecent-AssertPopup $popup 'Video' $paths
    MediaRecent-Dismiss 'videoRecent0'
    Export-Key 'videoMenu' '!KeyPress:Ctrl+Shift+F6'
    $seeded=Export-WaitState { param($s) $s.video_recent.Count -eq 3 }
    $missing=$seeded.video_recent[0]
    if ([IO.Path]::GetFileName($missing) -cne 'missing-video.mkv') { throw 'Explicit missing Video MRU fixture seed mismatch.' }
    $popup=MediaRecent-Popup 'Video';MediaRecent-AssertPopup $popup 'Video' @($missing,$paths[0],$paths[1])
    Export-Click 'videoRecent0'
    $videoFailure=Export-WaitState { param($s) !$s.video_opening -and $s.video_open_status -eq 3 -and $s.video_open_error -and $s.video_error_visible -and $s.video_recent.Count -eq 2 }
    if (!$videoFailure.video_loaded -or $videoFailure.video_path -cne $reopened.video_path -or $videoFailure.video_generation -ne $reopened.video_generation -or $videoFailure.video_width -ne 640 -or $videoFailure.video_height -ne 360 -or $videoFailure.file_created -ne $popup.file_created -or $videoFailure.message_open) { throw 'Missing Video Recent violated accepted-source transaction or unexpectedly used a picker/modal.' }
    $popup=MediaRecent-Popup 'Video';MediaRecent-AssertPopup $popup 'Video' $paths
    Export-Capture 'videoRecent0' 'Video Recent refresh removes only FileNotFound fixture seed and retains both accepted sources'
    MediaRecent-Dismiss 'videoRecent0'
    MediaRecent-Menu 'Video' 'videoClose'
    $videoClosed=Export-WaitState { param($s) !$s.video_loaded }
    if (($videoClosed.video_recent -join "`n") -cne ($paths -join "`n")) { throw 'Video Close discarded Recent history.' }
    foreach ($name in @('recent-tone-a.wav','recent-tone-b.wav')) {
        MediaRecent-Picker 'Audio' $name
        $audio=Export-WaitState { param($s) $s.audio_loaded -and !$s.audio_opening -and [IO.Path]::GetFileName($s.audio_path) -ceq $name -and $s.audio_sample_rate -gt 0 -and $s.audio_total_samples -eq (2*$s.audio_sample_rate) }
        if ($audio.audio_playing -or $audio.audio_starting -or $audio.audio_stopping -or !$audio.audio_provider) { throw 'Audio file picker did not finish with an idle accepted provider.' }
        MediaRecent-Owner $audio
    }
    $audioPaths=@([IO.Path]::GetFullPath('recent-tone-b.wav',$outputPath),[IO.Path]::GetFullPath('recent-tone-a.wav',$outputPath))
    $popup=MediaRecent-Popup 'Audio';MediaRecent-AssertPopup $popup 'Audio' $audioPaths
    Export-Capture 'audioRecent1' 'Two real PCM WAV files in actual Audio Recent basename popup'
    Export-Click 'audioRecent1'
    $audioReopened=Export-WaitState { param($s) $s.audio_loaded -and !$s.audio_opening -and $s.audio_generation -gt $audio.audio_generation -and [IO.Path]::GetFileName($s.audio_path) -ceq 'recent-tone-a.wav' }
    if ($audioReopened.file_created -ne $popup.file_created -or $audioReopened.audio_playing -or $audioReopened.audio_starting -or $audioReopened.audio_stopping) { throw 'Audio Recent used a picker or started playback.' }
    $audioPaths=@($audioPaths[1],$audioPaths[0])
    $popup=MediaRecent-Popup 'Audio';MediaRecent-AssertPopup $popup 'Audio' $audioPaths
    MediaRecent-Dismiss 'audioRecent0'
    Remove-Item -LiteralPath (Join-Path $outputPath 'recent-tone-b.wav')
    $popup=MediaRecent-Popup 'Audio';MediaRecent-AssertPopup $popup 'Audio' $audioPaths
    Export-Click 'audioRecent1'
    $audioFailure=Export-WaitState { param($s) !$s.audio_opening -and $s.audio_open_status -eq 3 -and $s.audio_open_error -and $s.audio_error_visible -and $s.audio_recent.Count -eq 1 }
    if (!$audioFailure.audio_loaded -or $audioFailure.audio_path -cne $audioReopened.audio_path -or $audioFailure.audio_generation -ne $audioReopened.audio_generation -or $audioFailure.audio_provider -cne $audioReopened.audio_provider -or $audioFailure.audio_total_samples -ne $audioReopened.audio_total_samples -or $audioFailure.audio_playing -or $audioFailure.file_created -ne $popup.file_created -or $audioFailure.message_open) { throw 'Missing Audio Recent did not retain its accepted source and idle player transaction.' }
    $popup=MediaRecent-Popup 'Audio';MediaRecent-AssertPopup $popup 'Audio' @($audioPaths[0])
    Export-Capture 'audioRecent0' 'Audio Recent refresh removes missing former accepted WAV while keeping the current provider'
    MediaRecent-Dismiss 'audioRecent0'
    MediaRecent-Menu 'Audio' 'audioClose'
    $final=Export-WaitState { param($s) !$s.audio_loaded -and !$s.audio_opening -and !$s.video_loaded }
    MediaRecent-Owner $final
    if (($final.audio_recent -join "`n") -cne $audioPaths[0] -or ($final.video_recent -join "`n") -cne ($paths -join "`n")) { throw 'Media Close discarded Recent histories.' }
    [ordered]@{ video_dimensions=@(@(640,360),@(800,450)); video_reopen_generation=$reopened.video_generation; video_provider=$reopened.video_provider; drawn_frame=$reopened.surface_drawn_frame; audio_reopen_generation=$audioReopened.audio_generation; audio_provider=$audioReopened.audio_provider; audio_sample_rate=$audioReopened.audio_sample_rate; audio_total_samples=$audioReopened.audio_total_samples; missing_video_fixture_seed='Ctrl+Shift+F6 seeds MRU only, not a user open'; video_failure_status=$videoFailure.video_open_status; audio_failure_status=$audioFailure.audio_open_status; audio_failure_removes_missing_mru=$true; retained_owner_revision=$final.revision; retained_draft=$final.draft_range; final_video_recent_count=$final.video_recent.Count; final_audio_recent_count=$final.audio_recent.Count } |
        ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $outputPath 'media-recent-critical-results.json') -Encoding utf8
    $result.assertions+='Both native disabled Empty popups; two accepted Dummy providers and two generated PCM WAVs populate Recent; Dummy Cancel preserves MRU and source'
    $result.assertions+='Native Recent source reopen without picker, rendered frame/geometry, idle audio provider, promotion without duplication, and Close retains MRU'
    $result.assertions+='FileNotFound Video fixture seed and deleted formerly accepted Audio WAV are removed after actual failed reopen; old accepted sources and complete owner/draft/history retained'
}