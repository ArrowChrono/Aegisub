param(
    [switch] $Cleanup,
    [string] $TestExecutable
)

$ErrorActionPreference = 'Stop'

$fixturePrincipal = '*' + [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$fixtureDenials = [ordered]@{
    'data\file_access_denied' = 'F'
    'data\file_read_only' = 'W'
    'data\dir_access_denied' = 'F'
    'data\dir_read_only' = 'W'
}

function Clear-FixtureDenyRules {
    $failed = foreach ($path in $fixtureDenials.Keys) {
        if (Test-Path -LiteralPath $path) {
            & icacls.exe $path /remove:d $fixturePrincipal | Out-Null
            if ($LASTEXITCODE -ne 0) { $path }
        }
    }
    if ($failed) { throw "Could not remove test fixture deny rules from $($failed -join ', ')" }
}

function Initialize-TestData {
    New-Item -Path 'data' -ItemType 'directory' | Out-Null

    New-Item -Path 'data\file' -ItemType 'file' | Out-Null
    New-Item -Path 'data\dir' -ItemType 'directory' | Out-Null
    New-Item -Path 'data\file_access_denied' -ItemType 'file' | Out-Null
    New-Item -Path 'data\file_read_only' -ItemType 'file' | Out-Null
    New-Item -Path 'data\dir_access_denied' -ItemType 'directory' | Out-Null
    New-Item -Path 'data\dir_read_only' -ItemType 'directory' | Out-Null
    foreach ($path in $fixtureDenials.Keys) {
        & icacls.exe $path /deny "${fixturePrincipal}:$($fixtureDenials[$path])" | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "Could not deny access to test fixture $path" }
    }

    New-Item -Path 'data\mru_ok.json' -ItemType 'file' -Value '{"Video" : ["Entry One", "Entry Two"]}' | Out-Null
    New-Item -Path 'data\mru_invalid.json' -ItemType 'file' -Value '{"Video" : [1, 3]}' | Out-Null

    New-Item -Path 'data\ten_bytes' -ItemType 'file' -Value '1234567890' | Out-Null
    New-Item -Path 'data\touch_mod_time' -ItemType 'file' | Out-Null
    (Get-ChildItem -Path 'data\touch_mod_time').LastWriteTime = (Get-ChildItem -Path 'data\touch_mod_time').LastWriteTime.AddSeconds(-1)

    New-Item -Path 'data\dir_iterator' -ItemType 'directory' | Out-Null
    New-Item -Path 'data\dir_iterator\1.a' -ItemType 'file' | Out-Null
    New-Item -Path 'data\dir_iterator\2.a' -ItemType 'file' | Out-Null
    New-Item -Path 'data\dir_iterator\1.b' -ItemType 'file' | Out-Null
    New-Item -Path 'data\dir_iterator\2.b' -ItemType 'file' | Out-Null

    Copy-Item -Path "${PSScriptRoot}\fixtures\options" -Destination 'data\options' -Recurse

    New-Item -Path 'data\vfr' -ItemType 'directory' | Out-Null
    Copy-Item -Path "${PSScriptRoot}\fixtures\vfr" -Destination 'data\vfr\in' -Recurse
    New-Item -Path 'data\vfr\out' -ItemType 'directory' | Out-Null

    Copy-Item -Path "${PSScriptRoot}\fixtures\keyframe" -Destination 'data\keyframe' -Recurse
}

Clear-FixtureDenyRules
if ($Cleanup) { return }
if (Test-Path -LiteralPath 'data') {
    Remove-Item -LiteralPath 'data' -Recurse -Force
}

$leaveFixturesDenied = $false
try {
    Initialize-TestData
    if ($TestExecutable) {
        & $TestExecutable
        $testExitCode = $LASTEXITCODE
    }
    else {
        # CTest runs the fixture cleanup after the tests that require this setup.
        $leaveFixturesDenied = $true
    }
}
finally {
    if (-not $leaveFixturesDenied) { Clear-FixtureDenyRules }
}

if ($TestExecutable) { exit $testExitCode }
