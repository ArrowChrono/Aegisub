function Entry-Preferences {
    Entry-Key 'Alt+O'
    return Entry-Wait {
        param($tree)
        if(@($tree.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count -ne 1) {return $false}
        $window=Entry-Window $tree 'Preferences'
        return @(Entry-Nodes $window | Where-Object {(Entry-NodeText $_.node) -ceq 'OK' -and (Entry-Visible $_.node $window)}).Count -eq 1
    }
}
function Ui-Start([string]$Phase) {
    $null=Entry-Start $Phase
    return Entry-Wait {
        param($tree)
        if(@($tree.SubWindows | Where-Object {$_.title -ceq 'Automation'}).Count) {return $false}
        $main=Entry-Window $tree;$handle=$session.ValidateEntryWindow($main.windowId)
        return @([AttachmentShellInput]::TopWindows($session.OwnedDesktopHandle) | Where-Object {$_.Handle -eq $handle -and $_.ProcessId -eq $session.Process.Id -and $_.Visible -and $_.Enabled}).Count -eq 1
    }
}
function Ui-Checkbox([string]$Caption,[switch]$First) {
    $window=Entry-Window (Entry-Tree) 'Preferences'
    $labels=@(Entry-Nodes $window | Where-Object {(Entry-NodeText $_.node) -ceq $Caption -and (Entry-Visible $_.node $window) -and (Entry-WithinScrollViews $_)} | Sort-Object {$_.node.bounds.y1})
    if(($First -and !$labels.Count) -or (!$First -and $labels.Count -ne 1)) {throw 'Preference checkbox caption is not unique in its actual visible form.'}
    $label=$labels[0];$b=$label.node.bounds
    $boxes=@(Entry-Nodes $window | Where-Object {$_.node.control -ceq 'CheckBox' -and (Entry-Visible $_.node $window) -and (Entry-WithinScrollViews $_) -and $_.node.bounds.x1 -ge $b.x2 -and $_.node.bounds.y1 -le ($b.y1+$b.y2)/2 -and $_.node.bounds.y2 -ge ($b.y1+$b.y2)/2} | Sort-Object {$_.node.bounds.x1})
    if(!$boxes.Count) {throw 'Actual checkbox is missing beside its preference caption.'}
    Entry-ClickTarget $boxes[0]
}
function Ui-ConfigBytes {return [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'profile/user/config.json')))}
function Ui-ConfigLeaves($Node,[string]$Path,$Values) {
    if($Node -is [pscustomobject]) {
        foreach($property in $Node.PSObject.Properties) {Ui-ConfigLeaves $property.Value ($Path+'/'+$property.Name) $Values}
    } else {$Values[$Path]=ConvertTo-Json -InputObject $Node -Depth 40 -Compress}
}
function Ui-ConfigDiff([string]$Before,[string]$After) {
    [IO.File]::WriteAllText((Join-Path $outputPath 'save-ui-apply-before.json'),$Before)
    [IO.File]::WriteAllText((Join-Path $outputPath 'save-ui-apply-after.json'),$After)
    $left=@{};$right=@{}
    Ui-ConfigLeaves ($Before | ConvertFrom-Json) '' $left
    Ui-ConfigLeaves ($After | ConvertFrom-Json) '' $right
    $changes=@(foreach($key in @(@($left.Keys)+@($right.Keys) | Sort-Object -Unique)) {
        if(!$left.ContainsKey($key) -or !$right.ContainsKey($key) -or $left[$key] -cne $right[$key]) {
            [ordered]@{key=$key;before_exists=$left.ContainsKey($key);after_exists=$right.ContainsKey($key);before_json=$left[$key];after_json=$right[$key]}
        }
    })
    ConvertTo-Json -InputObject $changes -Depth 8 | Set-Content (Join-Path $outputPath 'save-ui-apply-key-diff.json') -Encoding utf8NoBOM
}
function Ui-SetSave([bool]$Value) {
    $null=Entry-Preferences;Entry-Page 'General'
    if((Entry-Config).App.'Save UI State' -ne $Value) {Ui-Checkbox 'Save UI state in subtitles files'}
    Entry-Click 'Apply' 'Preferences'
    $null=Entry-Wait {param($t) (Entry-Config).App.'Save UI State' -eq $Value}
    $null=Entry-ClosePreferences
}
function Ui-FirstField([string]$Caption,[string]$Value) {
    $window=Entry-Window (Entry-Tree) 'Preferences'
    $labels=@(Entry-Nodes $window | Where-Object {(Entry-NodeText $_.node) -ceq $Caption -and (Entry-Visible $_.node $window) -and (Entry-WithinScrollViews $_)} | Sort-Object {$_.node.bounds.y1})
    if(!$labels.Count) {throw 'Actual Automatic Save path caption is missing.'}
    $b=$labels[0].node.bounds
    $fields=@(Entry-Nodes $window | Where-Object {$_.node.control -match 'TextBox' -and (Entry-Visible $_.node $window) -and (Entry-WithinScrollViews $_) -and $_.node.bounds.x1 -ge $b.x2 -and $_.node.bounds.y1 -le ($b.y1+$b.y2)/2 -and $_.node.bounds.y2 -ge ($b.y1+$b.y2)/2} | Sort-Object {$_.node.bounds.x1})
    if(!$fields.Count) {throw 'Actual Automatic Save path editor is missing beside its first layout row.'}
    Entry-TypeTarget $fields[0] $Value
}
function Ui-Policies([bool]$EveryChange,[bool]$Recovery) {
    $null=Entry-Preferences;Entry-Page 'Backup'
    $config=Entry-Config
    if($config.App.Auto.'Save on Every Change' -ne $EveryChange) {Ui-Checkbox 'Autosave after every change'}
    if($config.App.Auto.Save -ne $Recovery) {Ui-Checkbox 'Enable' -First}
    if($Recovery) {Entry-Form 'Interval in seconds' '1';Ui-FirstField 'Path' '?user/ui-recovery'}
    Entry-Click 'Apply' 'Preferences'
    $null=Entry-Wait {param($t) $c=Entry-Config; $c.App.Auto.Save -eq $Recovery -and $c.App.Auto.'Save on Every Change' -eq $EveryChange -and (!$Recovery -or ($c.App.Auto.'Save Every Seconds' -eq 1 -and $c.Path.Auto.Save -ceq '?user/ui-recovery'))}
    $null=Entry-ClosePreferences
}
function Ui-Submenu([string]$Menu,[string]$Item) {
    Entry-Click 'Video'
    $tree=Entry-Wait {param($t) @(foreach($w in $t.Popups) {Entry-Nodes $w | Where-Object {(Entry-NodeText $_.node) -ceq $Menu}}).Count -eq 1}
    $target=@(foreach($w in $tree.Popups) {Entry-Nodes $w | Where-Object {(Entry-NodeText $_.node) -ceq $Menu}})[0]
    $leave=Entry-Caption $target.window 'Open Timecodes File...'
    Entry-ClickTarget $leave -Hover;Entry-ClickTarget $target -Hover
    $tree=Entry-Wait {param($t) @(foreach($w in $t.Popups) {Entry-Nodes $w | Where-Object {(Entry-NodeText $_.node) -ceq $Item}}).Count -eq 1}
    $matches=@(foreach($w in $tree.Popups) {Entry-Nodes $w | Where-Object {(Entry-NodeText $_.node) -ceq $Item}})
    Entry-ClickTarget $matches[0]
}
function Ui-JumpTen {
    Entry-Key 'Ctrl+G'
    $null=Entry-Wait {param($t) @($t.SubWindows | Where-Object {$_.title -ceq 'Jump to'}).Count -eq 1}
    Entry-TypeTarget (Entry-Field 'Frame:' 'Jump to') '10'
    Entry-Click 'OK' 'Jump to'
    return Entry-Wait {
        param($t)
        if(@($t.SubWindows | Where-Object {$_.title -ceq 'Jump to'}).Count) {return $false}
        $w=Entry-Window $t;$nodes=@(Entry-Nodes $w)
        $times=@($nodes | Where-Object {$_.node.elementDocument -and (Entry-NodeText $_.node) -ceq '0:00:00.700' -and (Entry-Visible $_.node $w)})
        if($times.Count -ne 1) {return $false}
        $video=@($times[0].ancestors | Where-Object {$_.control -ceq 'CustomControl'} | Select-Object -Last 1)
        if($video.Count -ne 1) {throw 'Displayed frame time has no unique native video region.'}
        $region=@($nodes | Where-Object {@($_.ancestors | Where-Object {[object]::ReferenceEquals($_,$video[0])}).Count})
        return @($region | Where-Object {$_.node.elementDocument -and (Entry-NodeText $_.node) -ceq '10' -and (Entry-Visible $_.node $w)}).Count -eq 1 -and @($region | Where-Object {$_.node.elementText -ceq '50%'}).Count -eq 1
    }
}
function Ui-ObserveLastFrame {
    Entry-Key 'Ctrl+G'
    $null=Entry-Wait {param($t) @($t.SubWindows | Where-Object {$_.title -ceq 'Jump to'}).Count -eq 1}
    $field=Entry-Field 'Frame:' 'Jump to'
    $values=@(Entry-Nodes $field.window | Where-Object {$_.node.elementDocument -and $_.node.bounds.x1 -ge $field.node.bounds.x1 -and $_.node.bounds.x2 -le $field.node.bounds.x2 -and $_.node.bounds.y1 -ge $field.node.bounds.y1 -and $_.node.bounds.y2 -le $field.node.bounds.y2 -and (Entry-NodeText $_.node) -ceq '299'})
    if($values.Count -ne 1) {throw 'Actual native frame control did not expose final frame 299 after selecting the late subtitle.'}
    Entry-Tree | ConvertTo-Json -Depth 100 | Set-Content (Join-Path $outputPath 'every-change-native-frame-299.json') -Encoding utf8NoBOM
    Entry-Click 'Cancel' 'Jump to'
    $null=Entry-Wait {param($t) !@($t.SubWindows | Where-Object {$_.title -ceq 'Jump to'}).Count}
}
function Ui-ObserveScroll([string]$Id) {
    $window=Entry-Window (Entry-Tree)
    $rows=@(Entry-Nodes $window | Where-Object {$_.node.elementText -cmatch '^Ui row \d{3} Ω$' -and $_.node.element -cmatch '^Label:' -and (Entry-Visible $_.node $window)} | Sort-Object {$_.node.bounds.y1})
    if(!$rows.Count) {throw 'Native viewport has no realized source grid row for its scroll oracle.'}
    $first=[int]($rows[0].node.elementText -replace '^Ui row (\d{3}) Ω$','$1')
    if($first -le 0 -or $first -eq 2) {throw 'Native viewport did not move away from its initial saved scroll row.'}
    [ordered]@{first_source_row=$first;rows=@($rows | ForEach-Object {[ordered]@{text=$_.node.elementText;bounds=$_.node.bounds}})} | ConvertTo-Json -Depth 6 | Set-Content (Join-Path $outputPath ($Id+'-native-viewport.json')) -Encoding utf8NoBOM
    return $first
}
function Ui-GridEnd {
    $window=Entry-Window (Entry-Tree)
    $rows=@(Entry-Nodes $window | Where-Object {$_.node.elementText -cmatch '^Ui row \d{3} Ω$' -and $_.node.element -cmatch '^Label:' -and (Entry-Visible $_.node $window)} | Sort-Object {$_.node.bounds.y1})
    if(!$rows.Count) {throw 'Actual native grid has no visible source event label.'}
    Entry-ClickTarget $rows[0];Entry-Key 'End'
    $tree=Entry-Wait {param($t) $w=Entry-Window $t; @(Entry-Nodes $w | Where-Object {$_.node.elementText -ceq 'Ui row 119 Ω' -and (Entry-Visible $_.node $w)}).Count -eq 1}
    $window=Entry-Window $tree
    $rows=@(Entry-Nodes $window | Where-Object {$_.node.elementText -cmatch '^Ui row \d{3} Ω$' -and $_.node.element -cmatch '^Label:' -and (Entry-Visible $_.node $window)} | Sort-Object {$_.node.bounds.y1})
    $rows | ForEach-Object {[ordered]@{text=$_.node.elementText;bounds=$_.node.bounds}} | ConvertTo-Json -Depth 5 | Set-Content (Join-Path $outputPath 'ui-native-visible-grid.json') -Encoding utf8NoBOM
    return $tree
}
function Ui-Map([string]$Raw,[string]$Path,[switch]$WithoutState) {
    $map=[ordered]@{}
    $section=''
    foreach($line in $Raw -split '\r?\n') {
        if($line -match '^\[(.*)\]$') {$section=$Matches[1];continue}
        if($section -ceq 'Aegisub Project Garbage' -and $line -match '^([^:]+):\s*(.*)$') {
            $key=$Matches[1];$value=$Matches[2]
            if($WithoutState -and $key -in $script:uiKeys) {continue}
            if($key -ceq 'Automation Scripts' -and $value.StartsWith('~')) {$value=$value.Substring(1)}
            if($key -in @('Audio File','Video File','Timecodes File','Keyframes File','Secondary Subtitles File','Automation Scripts') -and $value -and $value -notmatch '^\?dummy:') {$value=[IO.Path]::GetFullPath($value,[IO.Path]::GetDirectoryName($Path))}
            $map[$key]=$value
        }
    }
    return $map
}
function Ui-ExpectedEvents([int]$Inserted) {
    $rows=@($script:uiOriginalEvents)
    for($i=0;$i -lt $Inserted;$i++) {$start=120+3*$i;$end=$start+3;$rows+=('Dialogue: 0,0:'+('{0:00}:{1:00}' -f [Math]::Floor($start/60),($start%60))+'.00,0:'+('{0:00}:{1:00}' -f [Math]::Floor($end/60),($end%60))+'.00,Default,,0,0,0,,')}
    return $rows
}
function Ui-AssertFile([string]$Path,[int]$Inserted,[bool]$State,[string]$Id,[switch]$PreserveReferences,[int]$ExpectedActive=-1,[int]$ExpectedScroll=-1,[int]$ExpectedPosition=10) {
    $raw=[IO.File]::ReadAllText($Path)
    $events=@($raw -split '\r?\n' | Where-Object {$_ -match '^(Dialogue|Comment):'})
    if(($events -join "`n") -cne ((Ui-ExpectedEvents $Inserted) -join "`n")) {throw ('Saved ASS complete event sequence differs for '+$Id)}
    $styles=@($raw -split '\r?\n' | Where-Object {$_ -match '^Style:'})
    $data=@($raw -split '\r?\n' | Where-Object {$_ -match '^Data:'})
    if(($styles -join "`n") -cne ($script:uiOriginalStyles -join "`n") -or ($data -join "`n") -cne 'Data: 0,ui.key,ePreserved payload') {throw 'Save UI State changed source styles or used extradata.'}
    $map=Ui-Map $raw $Path
    if($State) {
        foreach($key in $uiKeys) {if(!$map.Contains($key) -or [double]$map[$key] -le 0) {throw ('Required nonzero saved UI state missing: '+$key)}}
        if($ExpectedActive -lt 0) {$ExpectedActive=119+$Inserted}
        if($ExpectedScroll -lt 0) {$ExpectedScroll=$script:uiExpectedScroll}
        if([double]$map['Video Zoom Percent'] -ne 0.5 -or [int]$map['Video Position'] -ne $ExpectedPosition -or [int]$map['Active Line'] -ne $ExpectedActive -or [int]$map['Scroll Position'] -ne $ExpectedScroll) {throw 'Native changed grid/video UI state differs from independent expected values.'}
    } else {foreach($key in $uiKeys) {if($map.Contains($key)) {throw ('Disabled Save UI State still serialized '+$key)}}}
    $other=Ui-Map $raw $Path -WithoutState
    if($PreserveReferences -and (($other | ConvertTo-Json -Compress) -cne $script:uiReferenceOracle)) {throw 'UI-state policy changed independent project/media references or aspect ratio.'}
    [IO.File]::WriteAllText((Join-Path $outputPath ($Id+'.ass')),$raw)
    [ordered]@{id=$Id;state_present=$State;inserted=$Inserted;project=$map;events=$events;styles=$styles;extradata=$data} | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $outputPath ($Id+'-saved.json')) -Encoding utf8NoBOM
    return $raw
}
function Ui-WaitEvents([string]$Path,[int]$Inserted,[Nullable[bool]]$State=$null) {
    $deadline=[Diagnostics.Stopwatch]::StartNew()
    do {
        Check-Process
        if(!(Test-Path -LiteralPath $Path)) {Start-Sleep -Milliseconds 40;continue}
        $raw=[IO.File]::ReadAllText($Path)
        $events=@($raw -split '\r?\n' | Where-Object {$_ -match '^(Dialogue|Comment):'})
        if(($events -join "`n") -ceq ((Ui-ExpectedEvents $Inserted) -join "`n")) {
            if($null -eq $State) {return}
            $map=Ui-Map $raw $Path;$present=@($uiKeys | Where-Object {$map.Contains($_)}).Count
            if(($State -and $present -eq 4) -or (!$State -and $present -eq 0)) {return}
        }
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    throw 'Native save did not write complete expected events within five seconds.'
}
function Entry-Scenario {
    $script:uiKeys=@('Video Zoom Percent','Scroll Position','Active Line','Video Position')
    $config=@{App=@{Language='en_US';'First Start'=$false;'Save UI State'=$true;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Path=@{Last=@{Subtitles=$outputPath;Timecodes=$outputPath}};Video=@{Dummy=@{Last=@{Width=640;Height=480;Length=300};FPS=25.0}}}
    $config | ConvertTo-Json -Depth 20 | Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    [IO.File]::WriteAllText((Join-Path $outputPath 'profile/user/hotkey.json'),'{"Default":{"app/options":["Alt-O"],"subtitle/open":["Ctrl-O"],"subtitle/save":["Ctrl-S"],"edit/undo":["Ctrl-Z"],"video/jump":["Ctrl-G"]}}')
    $template=[IO.File]::ReadAllText((Join-Path $repo 'tests/smoke/fixtures/gacui/preferences.ass.in'))
    $header=($template -split '\r?\n' | Where-Object {$_ -notmatch '^(Dialogue|Comment):'}) -join [Environment]::NewLine
    $script:uiOriginalStyles=@($template -split '\r?\n' | Where-Object {$_ -match '^Style:'})
    $script:uiOriginalEvents=@(for($n=0;$n -lt 120;$n++) {$start='0:'+('{0:00}:{1:00}' -f [Math]::Floor($n/60),($n%60))+'.00';$end='0:'+('{0:00}:{1:00}' -f [Math]::Floor(($n+1)/60),(($n+1)%60))+'.00';$body='Ui row '+('{0:000}' -f $n)+' Ω';if($n -eq 118){$body='{=0}'+$body};'Dialogue: '+($n%3)+','+$start+','+$end+',Default,Actor'+$n+',12,23,34,fx,'+$body})
    $garbage="`n[Aegisub Project Garbage]`nAudio File: ui-audio.wav`nSecondary Subtitles File: ui-secondary.ass`nAutomation Scripts: ~ui-helper.lua`nExport Filters: ui-export`nExport Encoding: UTF-8`nLast Style Storage: UiStyles`nScroll Position: 2`nActive Line: 3`n"
    $data="`n[Aegisub Extradata]`nData: 0,ui.key,ePreserved payload`n"
    [IO.File]::WriteAllText((Join-Path $outputPath 'ui-helper.lua'),'script_name = "Isolated UI-state fixture"'+[Environment]::NewLine)
    $path=Join-Path $outputPath 'document.ass';$target=Join-Path $outputPath 'saved-as.ass'
    [IO.File]::WriteAllText($path,$header+[Environment]::NewLine+($uiOriginalEvents -join [Environment]::NewLine)+$garbage+$data)
    (@('# timecode format v2')+@(for($n=0;$n -lt 300;$n++) {$n*70})) | Set-Content (Join-Path $outputPath 'ui-timecodes.txt') -Encoding utf8NoBOM
    $null=Ui-Start 'first';Entry-Picker $path;$null=Entry-Body 'Ui row 003 Ω';Entry-Dummy
    Entry-Picker (Join-Path $outputPath 'ui-timecodes.txt') -Timecodes;$null=Entry-TimecodeConsumer 700
    Ui-Submenu 'Set Zoom' '50%';Ui-Submenu 'Override AR' 'Custom...'
    $tree=Entry-Wait {param($t) @($t.SubWindows | Where-Object {$_.title -ceq 'Enter aspect ratio'}).Count -eq 1}
    $w=Entry-Window $tree 'Enter aspect ratio';$fields=@(Entry-Nodes $w | Where-Object {$_.node.control -match 'TextBox' -and (Entry-Visible $_.node $w)})
    if($fields.Count -ne 1) {throw 'Native custom aspect form must expose exactly one editor.'}
    Entry-TypeTarget $fields[0] '1.5';Entry-Click 'OK' 'Enter aspect ratio'
    $null=Ui-GridEnd;$script:uiExpectedScroll=Ui-ObserveScroll 'manual-on';$tree=Ui-JumpTen;Entry-Key 'Ctrl+S';Ui-WaitEvents $path 0 $true
    $raw=Ui-AssertFile $path 0 $true 'manual-on'
    $other=Ui-Map $raw $path -WithoutState
    foreach($pair in @(@('Export Filters','ui-export'),@('Export Encoding','UTF-8'),@('Last Style Storage','UiStyles'),@('Video AR Mode','4'))) {if($other[$pair[0]] -cne $pair[1]) {throw 'Manual save did not preserve independent project fields and actual custom aspect.'}}
    if([double]$other['Video AR Value'] -ne 1.5) {throw 'Native custom aspect ratio was not retained as exact numeric 1.5.'}
    $script:uiReferenceOracle=$other | ConvertTo-Json -Compress
    Entry-Evidence 'EntrySaveUiManualOnCapturesChangedNativeGridAndVideoState' $tree -Image
    $null=Entry-Preferences
    Entry-Click 'OK' 'Preferences'
    $null=Entry-Wait {param($t) !@($t.SubWindows | Where-Object {$_.title -ceq 'Preferences'}).Count}
    $seedLeaves=@{};$mergedLeaves=@{}
    Ui-ConfigLeaves ($config | ConvertTo-Json -Depth 20 | ConvertFrom-Json) '' $seedLeaves
    $merged=Entry-Config
    Ui-ConfigLeaves $merged '' $mergedLeaves
    foreach($key in $seedLeaves.Keys) {
        if(!$mergedLeaves.ContainsKey($key) -or $mergedLeaves[$key] -cne $seedLeaves[$key]) {throw ('Initial native OK changed explicitly seeded configuration: '+$key)}
    }
    $merged | ConvertTo-Json -Depth 40 | Set-Content (Join-Path $outputPath 'save-ui-merged-options-baseline.json') -Encoding utf8NoBOM
    $before=Entry-Config;$before.App.PSObject.Properties.Remove('Save UI State');$before=$before | ConvertTo-Json -Depth 40 -Compress
    Ui-SetSave $false
    $after=Entry-Config;$after.App.PSObject.Properties.Remove('Save UI State')
    $after=$after | ConvertTo-Json -Depth 40 -Compress
    Ui-ConfigDiff $before $after
    if($after -cne $before) {throw 'Save UI State Apply changed unrelated configuration keys.'}
    Entry-Key 'Ctrl+S';Ui-WaitEvents $path 0 $false;$null=Ui-AssertFile $path 0 $false 'manual-off' -PreserveReferences
    $null=Entry-Preferences;Entry-Page 'General';$bytes=Ui-ConfigBytes;Ui-Checkbox 'Save UI state in subtitles files';$null=Entry-ClosePreferences
    if((Ui-ConfigBytes) -cne $bytes) {throw 'Cancel changed complete saved configuration.'}
    Entry-Picker $target -SaveAs;Ui-WaitEvents $target 0 $false;$null=Ui-AssertFile $target 0 $false 'save-as-off' -PreserveReferences
    Entry-Evidence 'EntrySaveUiApplyCancelAndSaveAsOmitOnlyFourUiKeys' (Entry-Tree)
    Ui-Policies $true $false
    Entry-Menu 'Subtitle' 'Insert (after)';Ui-WaitEvents $target 1
    $null=Ui-AssertFile $target 1 $false 'every-change-off' -PreserveReferences
    $script:uiRecoveryScroll=Ui-ObserveScroll 'every-change-post-notification';Ui-ObserveLastFrame
    if($script:uiRecoveryScroll -le $script:uiExpectedScroll) {throw 'Post-notification native viewport did not advance beyond the previously captured viewport.'}
    [ordered]@{captured_before_notification=@{scroll=$script:uiExpectedScroll;video_position=10;active_line=120};observed_after_notification=@{scroll=$script:uiRecoveryScroll;video_position=299}} | ConvertTo-Json -Depth 5 | Set-Content (Join-Path $outputPath 'periodic-recovery-independent-oracle.json') -Encoding utf8NoBOM
    Entry-Evidence 'EntrySaveUiEveryChangeOriginalSaveHonorsDisabledPolicy' (Entry-Tree)
    Ui-Policies $false $true
    $sourceBytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($target))
    Entry-Menu 'Subtitle' 'Insert (after)'
    $recoveryDirectory=Join-Path $outputPath 'profile/user/ui-recovery';$deadline=[Diagnostics.Stopwatch]::StartNew();$recovery=$null
    do {
        Check-Process
        $files=@(Get-ChildItem -LiteralPath $recoveryDirectory -Filter '*.AUTOSAVE.ass' -ErrorAction SilentlyContinue)
        if($files.Count -gt 1) {throw 'One dirty revision produced more than one recovery file.'}
        if($files.Count -eq 1) {$candidate=[IO.File]::ReadAllText($files[0].FullName);$rows=@($candidate -split '\r?\n' | Where-Object {$_ -match '^(Dialogue|Comment):'});if(($rows -join "`n") -ceq ((Ui-ExpectedEvents 2) -join "`n")) {$recovery=$files[0];break}}
        Start-Sleep -Milliseconds 40
    } while($deadline.Elapsed.TotalSeconds -lt 5)
    if(!$recovery) {throw 'Real periodic UiTimer did not write the exact dirty revision within five seconds.'}
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($target)) -cne $sourceBytes) {throw 'Periodic recovery overwrote the original source.'}
    $null=Ui-AssertFile $recovery.FullName 2 $true 'periodic-recovery-state' -ExpectedActive 120 -ExpectedScroll $script:uiExpectedScroll -ExpectedPosition 10 -PreserveReferences
    Entry-Evidence 'EntrySaveUiPeriodicRecoveryRetainsUiStateWithoutWritingSource' (Entry-Tree)
    Entry-Key 'Ctrl+Z';Ui-Policies $false $false
    $null=Entry-Preferences;Entry-Page 'General';$bytes=Ui-ConfigBytes;Ui-Checkbox 'Save UI state in subtitles files';Entry-RestoreDefaults 'No'
    if((Ui-ConfigBytes) -cne $bytes) {throw 'Declined Restore changed saved configuration.'}
    Entry-RestoreDefaults 'Yes';Entry-Page 'General'
    if((Entry-Config).App.'Save UI State' -ne $true) {throw 'Restore did not immediately persist true Save UI State default.'}
    $null=Entry-ClosePreferences;Ui-SetSave $false
    Entry-Evidence 'EntrySaveUiRestoreNoPreservesAndYesPersistsTrueDefault' (Entry-Tree)
    Entry-Stop
    [IO.File]::WriteAllText((Join-Path $outputPath 'fresh.ass'),$header+[Environment]::NewLine+($uiOriginalEvents -join [Environment]::NewLine)+$data)
    $null=Ui-Start 'second'
    if((Entry-Config).App.'Save UI State' -ne $false) {throw 'Fresh real process did not retain disabled Save UI State.'}
    Entry-Picker (Join-Path $outputPath 'fresh.ass');$null=Entry-Body 'Ui row 000 Ω';$tree=Ui-GridEnd
    $freshBefore=[Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'fresh.ass')))
    Entry-Key 'Ctrl+S';$null=Entry-Tree;Ui-WaitEvents (Join-Path $outputPath 'fresh.ass') 0 $false
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $outputPath 'fresh.ass'))) -ceq $freshBefore) {throw 'Fresh-process native Save did not actually rewrite its source ASS.'}
    $null=Ui-AssertFile (Join-Path $outputPath 'fresh.ass') 0 $false 'fresh-process-off'
    Entry-Evidence 'EntrySaveUiFreshProcessKeepsDisabledPolicyWithChangedNativeGrid' $tree -Image
    Entry-Stop
}