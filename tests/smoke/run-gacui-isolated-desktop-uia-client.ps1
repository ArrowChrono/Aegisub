#requires -Version 5.1
$ErrorActionPreference='Stop'
[Console]::InputEncoding=[Text.UTF8Encoding]::new($false)
[Console]::OutputEncoding=[Text.UTF8Encoding]::new($false)
$sequence=0
try {
    while($null -ne ($line=[Console]::ReadLine())) {
        $request=$line | ConvertFrom-Json
        if($request.sequence -ne ($sequence+1)) {throw 'UIA request sequence is not consecutive.'}
        $parameters=@{}
        foreach($property in $request.parameters.PSObject.Properties) {$parameters[$property.Name]=$property.Value}
        & (Join-Path $PSScriptRoot 'assert-gacui-isolated-desktop-uia.ps1') @parameters
        $sequence=$request.sequence
        [Console]::WriteLine((@{sequence=$sequence;status='passed'} | ConvertTo-Json -Compress))
    }
} catch {
    [Console]::Error.WriteLine($_.Exception.ToString())
    exit 1
}
