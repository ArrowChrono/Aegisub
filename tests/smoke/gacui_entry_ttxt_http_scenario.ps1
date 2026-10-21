function Ttxt-Event([string]$Start,[string]$End,[string]$Body) {
    return 'Dialogue: 0,'+$Start+','+$End+',Default,,0,0,0,,'+$Body
}
function Ttxt-Fixtures {
    $legacy=Join-Path $outputPath 'legacy 日本語 Ω.ttxt';$modern=Join-Path $outputPath 'modern café 😀.TTXT'
    $legacyXml=@'
<?xml version="1.0" encoding="UTF-8"?>
<TextStream version="1.0">
  <TextStreamHeader width="720" height="100"><TextSampleDescription><FontTable><FontTableEntry fontName="Ignored XML font"/></FontTable></TextSampleDescription></TextStreamHeader>
  <TextSample sampleTime="00:00:01.000" text="'Legacy café Ω😀''日本語 &amp; 東京'"/>
  <TextSample sampleTime="00:00:03.250" text=""/>
  <TextSample sampleTime="00:00:04.000" text="'العربية'"/>
  <TextSample sampleTime="00:00:05.500" text="'Русский, текст'"/>
  <TextSample sampleTime="00:00:07.750" text=""/>
  <TextSample sampleTime="00:00:09.000" text="'{\b1}Literal ASS tag'"/>
  <TextSample sampleTime="00:00:10.250" text="'Ελληνικά'"/>
  <TextSample sampleTime="00:00:12.500" text=""/>
  <TextSample sampleTime="00:00:14.000" text="'한국어'"/>
  <TextSample sampleTime="00:00:16.750" text="'ไทย'"/>
  <TextSample sampleTime="00:00:18.500" text=""/>
  <TextSample sampleTime="00:00:20.000" text="'Last explicit terminator'"/>
  <TextSample sampleTime="00:00:22.250" text=""/>
</TextStream>
'@
    $modernXml=@'
<?xml version="1.0" encoding="UTF-16"?>
<TextStream version="1.1">
  <TextStreamHeader width="1920" height="1080"><TextSampleDescription fontSize="99"/></TextStreamHeader>
  <TextSample sampleTime="00:00:01.000" xml:space="preserve">{\i1}Modern café Ω😀</TextSample>
  <TextSample sampleTime="00:00:02.250" xml:space="preserve">日本語 &amp; 東京
second line</TextSample>
  <TextSample sampleTime="00:00:04.500"/>
  <TextSample sampleTime="00:00:06.000">العربية</TextSample>
  <TextSample sampleTime="00:00:07.250">Русский, текст</TextSample>
  <TextSample sampleTime="00:00:09.500"/>
  <TextSample sampleTime="00:00:11.000">Ελληνικά</TextSample>
  <TextSample sampleTime="00:00:12.250">한국어</TextSample>
  <TextSample sampleTime="00:00:14.500"/>
  <TextSample sampleTime="00:00:16.000">ไทย</TextSample>
  <TextSample sampleTime="00:00:17.250">עברית</TextSample>
  <TextSample sampleTime="00:00:19.500"/>
  <TextSample sampleTime="00:00:21.000">हिन्दी</TextSample>
  <TextSample sampleTime="00:00:22.250">Quoted &quot;entities&quot; &lt;literal&gt;</TextSample>
  <TextSample sampleTime="00:00:24.500"/>
  <TextSample sampleTime="00:00:26.000">Apostrophe's text</TextSample>
  <TextSample sampleTime="00:00:27.250">Punctuation, comma, retained</TextSample>
  <TextSample sampleTime="00:00:29.500"/>
  <TextSample sampleTime="00:00:31.000">{\b1}{\i1}Adjacent tags</TextSample>
  <TextSample sampleTime="00:00:32.250">Unclosed { tag</TextSample>
  <TextSample sampleTime="00:00:34.500"/>
  <TextSample sampleTime="00:00:36.000">Final pair Ω😀</TextSample>
  <TextSample sampleTime="00:00:37.250">Final sample terminated</TextSample>
  <TextSample sampleTime="00:00:39.500"/>
</TextStream>
'@
    [IO.File]::WriteAllText($legacy,$legacyXml,[Text.UTF8Encoding]::new($false));[IO.File]::WriteAllText($modern,$modernXml,[Text.UnicodeEncoding]::new($false,$true))
    $legacyEvents=@(
        (Ttxt-Event '0:00:01.00' '0:00:03.25' 'Legacy café Ω😀\N日本語 & 東京'),(Ttxt-Event '0:00:04.00' '0:00:05.50' 'العربية'),
        (Ttxt-Event '0:00:05.50' '0:00:07.75' 'Русский, текст'),(Ttxt-Event '0:00:09.00' '0:00:10.25' '{\b1}Literal ASS tag'),
        (Ttxt-Event '0:00:10.25' '0:00:12.50' 'Ελληνικά'),(Ttxt-Event '0:00:14.00' '0:00:16.75' '한국어'),
        (Ttxt-Event '0:00:16.75' '0:00:18.50' 'ไทย'),(Ttxt-Event '0:00:20.00' '0:00:22.25' 'Last explicit terminator'))
    $modernEvents=@(
        (Ttxt-Event '0:00:01.00' '0:00:02.25' '{\i1}Modern café Ω😀'),(Ttxt-Event '0:00:02.25' '0:00:04.50' '日本語 & 東京\Nsecond line'),
        (Ttxt-Event '0:00:06.00' '0:00:07.25' 'العربية'),(Ttxt-Event '0:00:07.25' '0:00:09.50' 'Русский, текст'),
        (Ttxt-Event '0:00:11.00' '0:00:12.25' 'Ελληνικά'),(Ttxt-Event '0:00:12.25' '0:00:14.50' '한국어'),
        (Ttxt-Event '0:00:16.00' '0:00:17.25' 'ไทย'),(Ttxt-Event '0:00:17.25' '0:00:19.50' 'עברית'),
        (Ttxt-Event '0:00:21.00' '0:00:22.25' 'हिन्दी'),(Ttxt-Event '0:00:22.25' '0:00:24.50' 'Quoted "entities" <literal>'),
        (Ttxt-Event '0:00:26.00' '0:00:27.25' "Apostrophe's text"),(Ttxt-Event '0:00:27.25' '0:00:29.50' 'Punctuation, comma, retained'),
        (Ttxt-Event '0:00:31.00' '0:00:32.25' '{\b1}{\i1}Adjacent tags'),(Ttxt-Event '0:00:32.25' '0:00:34.50' 'Unclosed { tag'),
        (Ttxt-Event '0:00:36.00' '0:00:37.25' 'Final pair Ω😀'),(Ttxt-Event '0:00:37.25' '0:00:39.50' 'Final sample terminated'))
    return [pscustomobject]@{legacy=$legacy;modern=$modern;legacy_events=$legacyEvents;modern_events=$modernEvents;legacy_bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($legacy));modern_bytes=[Convert]::ToBase64String([IO.File]::ReadAllBytes($modern))}
}
function Ttxt-SourceUnchanged($Fixture) {
    if([Convert]::ToBase64String([IO.File]::ReadAllBytes($Fixture.legacy)) -cne $Fixture.legacy_bytes -or
       [Convert]::ToBase64String([IO.File]::ReadAllBytes($Fixture.modern)) -cne $Fixture.modern_bytes) {throw 'TTXT read/edit/save changed an original XML source.'}
}
function Ttxt-Ass($Ass,[string[]]$Events) {
    foreach($field in 'events','styles','info','extradata','attachments') {Folding-RequireField $Ass $field ([array])}
    $style='Style: Default,Arial,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,2,2,2,10,10,10,1'
    $info=@('Title: Default Aegisub file','ScriptType: v4.00+','WrapStyle: 0','ScaledBorderAndShadow: yes','PlayResX: 640','PlayResY: 480','LayoutResX: 640','LayoutResY: 480','YCbCr Matrix: None')
    if(($Ass.events -join "`n") -cne ($Events -join "`n") -or $Ass.styles.Count -ne 1 -or $Ass.styles[0] -cne $style -or
       ($Ass.info -join "`n") -cne ($info -join "`n") -or $Ass.extradata.Count -ne 0 -or $Ass.attachments.Count -ne 0) {throw 'Complete imported ASS events/default style/metadata/empty attachments/extradata differ from the independent TTXT oracle.'}
}
function Ttxt-Content($Sample,[string]$Path,[string[]]$Events,[switch]$Adopted) {
    Ttxt-Ass $Sample.state.ass $Events
    if($Sample.state.document.path -cne $Path -or $Sample.state.grid.total_source_rows -ne $Events.Count -or $Sample.state.grid.total_rows -ne $Events.Count -or
       $Sample.state.grid.folding.groups.Count -ne 0 -or $Sample.state.ass.row_ids.Count -ne $Events.Count -or
       @($Sample.state.ass.row_ids|Sort-Object -Unique).Count -ne $Events.Count) {throw 'TTXT adoption changed path, complete row inventory or independent row identities.'}
    if($Adopted -and ($Sample.state.document.modified -or $Sample.state.document.draft -or $Sample.state.document.can_undo -or $Sample.state.document.can_redo -or
       $Sample.state.document.active_row -ne 0 -or ($Sample.state.document.selected_rows -join ',') -cne '0' -or $Sample.state.grid.anchor_row -ne 0 -or
       $Sample.state.grid.selection_navigation.can_back -or $Sample.state.grid.selection_navigation.can_forward -or $null -ne $Sample.state.grid.selection_navigation.anchor)) {throw 'TTXT adoption did not reset the previous document-scoped editing state.'}
    $extension=[IO.Path]::GetExtension($Path)
    $expectedMode=if($extension -ieq '.ttxt'){1}elseif($extension -ieq '.ass'){0}else{throw 'TTXT scenario has an unexpected source extension.'}
    Folding-RequireField $Sample.state.grid 'time_mode' ([long])
    $parts=$Events[$Sample.state.document.active_row].Split(',',10);$expectedStart=$parts[1];$expectedEnd=$parts[2]
    if($expectedMode -eq 1){$expectedStart+='0';$expectedEnd+='0'}
    if($Sample.state.grid.time_mode -ne $expectedMode -or $Sample.state.grid.fields.start.text -cne $expectedStart -or $Sample.state.grid.fields.end.text -cne $expectedEnd) {throw 'Imported TTXT must use Exact millisecond fields; converted/reopened ASS must use ASS centisecond fields.'}
    if(!(Grid-EditorBinding $Sample).ready) {throw 'Imported TTXT source did not bind the enabled actual native body editor.'}
}
function Ttxt-Disk([string]$Path,[string[]]$Events,[string]$Id) {
    $lines=[Text.UTF8Encoding]::new($false,$true).GetString([IO.File]::ReadAllBytes($Path)).TrimStart([char]0xfeff) -split '\r?\n'
    $section='';$info=@();$attachments=@();$extra=@()
    foreach($line in $lines) {
        if($line -match '^\[') {$section=$line}
        elseif($section -ceq '[Script Info]' -and $line -match '^[^;\s][^:]*:') {$info+=$line}
        elseif($section -cin @('[Fonts]','[Graphics]') -and $line) {$attachments+=$line}
        elseif($section -ceq '[Aegisub Extradata]' -and $line -match '^Data:') {$extra+=$line}
    }
    Ttxt-Ass ([pscustomobject]@{events=@($lines|Where-Object {$_ -cmatch '^(Dialogue|Comment):'});styles=@($lines|Where-Object {$_ -cmatch '^Style:'});info=$info;extradata=$extra;attachments=$attachments}) $Events
    [ordered]@{id=$Id;relative_path=[IO.Path]::GetRelativePath($outputPath,$Path);events=$Events;sha256=(Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash}|ConvertTo-Json -Depth 5|Set-Content (Join-Path $outputPath ($Id+'-disk.json')) -Encoding utf8NoBOM
}
function Entry-Scenario {
    $result.commands=@();$result.fold_commands=@();$script:foldingColumnTitles=@('Line','Layer','Start','End','CPS','Style','Actor','Text')
    $config=@{App=@{Language='en_US';'First Start'=$false;Auto=@{Save=$false;'Save on Every Change'=$false;Backup=$false;'Load Linked Files'=0}};Discord=@{Enabled=$false};Limits=@{MRU=10};Audio=@{Auto=@{Commit=$false}};Subtitle=@{'Default Resolution'=@{Auto=$false;Width=640;Height=480};Grid=@{'Show Folding Column'=$true;'Hide Overrides'=0;'Hide Overrides Char'='◇😀';'Focus Allow'=$true};'Edit Box'=@{'Display Height'=180}};'Subtitle Format'=@{TTXT=@{'Default Style Catalog'=''}}}
    $config|ConvertTo-Json -Depth 12|Set-Content (Join-Path $outputPath 'profile/user/config.json') -Encoding utf8NoBOM
    @{Default=@{'subtitle/open'=@('Ctrl-O');'subtitle/save'=@('Ctrl-S');'recent/subtitle/1'=@('Ctrl-Shift-F4');'recent/subtitle/2'=@('Ctrl-Shift-F5');'grid/tags/simplify'=@('Ctrl-Shift-F8')}}|ConvertTo-Json -Depth 7|Set-Content (Join-Path $outputPath 'profile/user/hotkey.json') -Encoding utf8NoBOM
    $fixture=Ttxt-Fixtures;$baseFixture=Recent-Fixture (Join-Path $outputPath 'previous folded owner.ass') 'TTXT previous'
    $saved=Join-Path $outputPath 'converted pending Ω.ass';$bad=Join-Path $outputPath 'malformed.ttxt';$unknown=Join-Path $outputPath 'unknown version.ttxt'
    [IO.File]::WriteAllText($bad,'<TextStream version="1.1"><TextSample>broken');[IO.File]::WriteAllText($unknown,'<TextStream version="2.0"><TextSample sampleTime="00:00:01.000">unknown</TextSample></TextStream>')
    [ordered]@{scenario_deadline_seconds=600;maximum_run_attempts=1;task_attempt_budget=3;legacy_events=$fixture.legacy_events;modern_events=$fixture.modern_events;legacy_encoding='UTF-8';modern_encoding='UTF-16LE BOM';source_headers_not_imported=$true;save_destination='ASS'}|ConvertTo-Json -Depth 6|Set-Content (Join-Path $outputPath 'ttxt-literal-oracle.json') -Encoding utf8NoBOM
    $null=Entry-Start 'ttxt-first';$session.Resize(1920,1000)
    $empty=Grid-Wait 'ttxt-no-document';$script:gridIdentity=@{instance=$empty.state.grid.instance;hwnd=$empty.state.hwnd;window=$empty.state.window_id}
    Entry-Picker $baseFixture.path;$order=@($baseFixture.path);$initial=Recent-WaitAdopt 'ttxt-previous-owner' $baseFixture.path $order -Clean;Recent-Content $initial $baseFixture -Clean
    $result.commands+='subtitle/open';$selected=Structural-Select $initial @(1,2);Selection-Menu 'grid/selection/anchor'
    $ownedBody='Owned TTXT refusal café Ω😀';Entry-TypeTarget (Grid-Field (Grid-Wait 'ttxt-pinned') 'body') $ownedBody
    $dirty=Grid-Wait 'ttxt-owner-body' {param($s) $s.document.modified -and $s.document.can_undo}
    Entry-ClickTarget (Grid-Field $dirty 'body');Entry-Key 'Ctrl+Home';for($i=0;$i -lt 5;$i++){Entry-Key 'Shift+Right'}
    $dirty=Grid-Wait 'ttxt-owner-caret' {param($s) $s.document.bookmark.selection_start -eq 0 -and $s.document.bookmark.selection_end -eq 5}
    Entry-TypeTarget (Grid-Field $dirty 'end') '0:00:07.50';$dirty=Grid-Wait 'ttxt-owner-timing' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:07.50'}
    Entry-Picker $fixture.legacy;Recent-Decision $dirty 2 'ttxt-dirty-cancel'
    $kept=Recent-WaitAdopt 'ttxt-after-cancel' $baseFixture.path $order;Recent-Preserve $kept $dirty;Visual-Bookmark $kept $ownedBody 0 5;Recent-Store $kept $order -Disk;Ttxt-SourceUnchanged $fixture
    Entry-Evidence 'EntryTtxtDirtyPickerCancelRetainsCompleteFoldedOwner' $kept.tree -Image
    foreach($candidate in @(@{path=$bad;id='xml'},@{path=$unknown;id='version'})) {
        Entry-Picker $candidate.path;Recent-Decision $kept 7 ('ttxt-'+$candidate.id+'-discard') -NextPrompt;Recent-Error $kept ('ttxt-'+$candidate.id+'-error')
        $failed=Recent-WaitAdopt ('ttxt-'+$candidate.id+'-retained') $baseFixture.path $order;Recent-Preserve $failed $kept;Visual-Bookmark $failed $ownedBody 0 5;Recent-Store $failed $order -Disk;Recent-NoPicker
    }
    Entry-Evidence 'EntryTtxtMalformedXmlAndUnknownVersionRetainOwnerAndMru' $failed.tree -Image
    Entry-Picker $fixture.legacy;Recent-Decision $failed 7 'ttxt-legacy-discard'
    $order=@($fixture.legacy,$baseFixture.path);$legacy=Recent-WaitAdopt 'ttxt-legacy-adopted' $fixture.legacy $order -Clean;Ttxt-Content $legacy $fixture.legacy $fixture.legacy_events -Adopted;Recent-Store $legacy $order -Disk;Ttxt-SourceUnchanged $fixture
    Entry-Evidence 'EntryTtxtLegacy10QuotedLinesAndEmptySamplesAdoptCompleteSource' $legacy.tree -Image
    Entry-Picker $fixture.modern;$order=@($fixture.modern,$fixture.legacy,$baseFixture.path)
    $modern=Recent-WaitAdopt 'ttxt-modern-adopted' $fixture.modern $order -Clean;Ttxt-Content $modern $fixture.modern $fixture.modern_events -Adopted;Recent-Store $modern $order -Disk;Ttxt-SourceUnchanged $fixture
    Entry-Evidence 'EntryTtxtModern11Utf16EntitiesAndNewlinesAdoptCompleteSource' $modern.tree -Image
    Entry-TypeTarget (Grid-Field $modern 'body') '{\i1}Converted café Ω😀';$edited=Grid-Wait 'ttxt-conversion-body' {param($s) $s.document.modified}
    Entry-TypeTarget (Grid-Field $edited 'end') '0:00:04.750';$pending=Grid-Wait 'ttxt-conversion-pending' {param($s) $s.document.draft -and $s.grid.time_mode -eq 1 -and $s.grid.fields.start.text -ceq '0:00:01.000' -and $s.grid.fields.end.text -ceq '0:00:04.750'}
    $result.commands+='subtitle/save';Entry-Key 'Ctrl+S';Recent-FinishSaveChooser $saved 'ttxt-conversion-cancel' -Cancel
    $refused=Recent-WaitAdopt 'ttxt-conversion-cancelled' $fixture.modern $order;Recent-Preserve $refused $pending;Recent-Store $refused $order -Disk;Ttxt-SourceUnchanged $fixture
    if(Test-Path -LiteralPath $saved){throw 'Cancelled TTXT SaveAs created its destination.'}
    Entry-Key 'Ctrl+S';Recent-FinishSaveChooser $saved 'ttxt-conversion-accept';$order=@($saved,$fixture.modern,$fixture.legacy,$baseFixture.path)
    $converted=Recent-WaitAdopt 'ttxt-converted-ass' $saved $order -Clean;$convertedEvents=@($fixture.modern_events);$convertedEvents[0]=Ttxt-Event '0:00:01.00' '0:00:04.75' '{\i1}Converted café Ω😀'
    Ttxt-Content $converted $saved $convertedEvents;Recent-Store $converted $order -Disk;Ttxt-Disk $saved $convertedEvents 'ttxt-converted';Ttxt-SourceUnchanged $fixture
    Entry-Evidence 'EntryTtxtSaveRequiresCancellableAssConversionAndKeepsXmlSources' $converted.tree -Image
    $result.commands+='recent/subtitle/1';Entry-Key 'Ctrl+Shift+F4';$order=@($fixture.modern,$saved,$fixture.legacy,$baseFixture.path)
    $reopened=Recent-WaitAdopt 'ttxt-recent-modern' $fixture.modern $order -Clean;Ttxt-Content $reopened $fixture.modern $fixture.modern_events -Adopted;Recent-NoPicker
    $result.commands+='recent/subtitle/2';Entry-Key 'Ctrl+Shift+F5';$order=@($fixture.legacy,$fixture.modern,$saved,$baseFixture.path)
    $reopened=Recent-WaitAdopt 'ttxt-recent-legacy' $fixture.legacy $order -Clean;Ttxt-Content $reopened $fixture.legacy $fixture.legacy_events -Adopted;Recent-NoPicker
    Entry-Key 'Ctrl+Shift+F5';$order=@($saved,$fixture.legacy,$fixture.modern,$baseFixture.path)
    $reopened=Recent-WaitAdopt 'ttxt-recent-converted' $saved $order -Clean;Ttxt-Content $reopened $saved $convertedEvents -Adopted;Recent-Store $reopened $order -Disk;Recent-NoPicker;Ttxt-SourceUnchanged $fixture
    Entry-Evidence 'EntryTtxtRecentDistinguishesOriginalVersionsFromConvertedAss' $reopened.tree -Image
    $result.uia_client=Stop-IsolatedDesktopUia
    if(!$result.uia_client.normal_exit -or $result.uia_client.aborted -or $result.uia_client.timed_out -or !$result.uia_client.output_drained -or $result.uia_client.exit_code -ne 0 -or $result.uia_client.requests -ne 6){throw 'TTXT requires one complete normal six-request prompt-client lifecycle.'}
    Entry-Stop;$script:gridIdentity=$null
    $null=Entry-Start 'ttxt-second';$session.Resize(1920,1000)
    $restart=Recent-WaitAdopt 'ttxt-restart-empty' '' $order;$script:gridIdentity=@{instance=$restart.state.grid.instance;hwnd=$restart.state.hwnd;window=$restart.state.window_id};Recent-Store $restart $order -Disk
    Entry-Key 'Ctrl+Shift+F5';$order=@($fixture.modern,$saved,$fixture.legacy,$baseFixture.path)
    $reopened=Recent-WaitAdopt 'ttxt-restart-original' $fixture.modern $order -Clean;Ttxt-Content $reopened $fixture.modern $fixture.modern_events -Adopted
    Entry-Key 'Ctrl+Shift+F4';$order=@($saved,$fixture.modern,$fixture.legacy,$baseFixture.path)
    $reopened=Recent-WaitAdopt 'ttxt-restart-converted' $saved $order -Clean;Ttxt-Content $reopened $saved $convertedEvents -Adopted;Recent-NoPicker
    $result.commands+='grid/tags/simplify';Entry-Key 'Ctrl+Shift+F8';$simplified=Grid-Wait 'ttxt-restart-tags' {param($s) $s.grid.override_mode -eq 1};Recent-Preserve $simplified $reopened
    $row=@($simplified.state.grid.rows|Where-Object index -eq 0);$labels=@($row[0].labels|Sort-Object {$_.bounds.x1})
    if($row.Count -ne 1 -or $labels.Count -ne 8 -or $labels[7].text -cne '◇😀Converted café Ω😀'){throw 'TTXT conversion/restart/GRID-03 did not compose at the actual native grid label.'}
    Entry-TypeTarget (Grid-Field $simplified 'end') '0:00:05.25';$draft=Grid-Wait 'ttxt-restart-timing' {param($s) $s.document.draft -and $s.grid.fields.end.text -ceq '0:00:05.25'}
    Entry-ClickTarget (Grid-Field $draft 'end');Entry-Key 'Enter';$committed=Grid-Wait 'ttxt-restart-committed' {param($s) $s.document.modified -and !$s.document.draft}
    Entry-Key 'Ctrl+S';$final=Recent-WaitAdopt 'ttxt-restart-saved' $saved $order -Clean;$convertedEvents[0]=Ttxt-Event '0:00:01.00' '0:00:05.25' '{\i1}Converted café Ω😀'
    Ttxt-Content $final $saved $convertedEvents;Ttxt-Disk $saved $convertedEvents 'ttxt-final-saved';Recent-Store $final $order -Disk;Ttxt-SourceUnchanged $fixture
    Entry-Evidence 'EntryTtxtSameProfileRestartRecentTagsTimingAndFullAssSaveCompose' $final.tree -Image
    Entry-Stop
}
