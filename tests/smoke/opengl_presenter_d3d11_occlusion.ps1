#requires -Version 7.0
param(
    [Parameter(Mandatory)] [string] $PresenterExe,
    [Parameter(Mandatory)] [string] $Artifacts
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms
[void][System.Windows.Forms.Application]::SetHighDpiMode('PerMonitorV2')

# Screen coordinates for frame 20 of the initial 960x540 canvas at (100, 100).
# A white window over the white overlay must fail even though its color matches.
$cases = @(
    @{ Name = 'blue'; X = 340; Y = 505; Sample = 'bottom-left blue quadrant' }
    @{ Name = 'red'; X = 340; Y = 235; Sample = 'top-left red quadrant' }
    @{ Name = 'green'; X = 820; Y = 235; Sample = 'top-right green quadrant' }
    @{ Name = 'yellow'; X = 820; Y = 505; Sample = 'bottom-right yellow quadrant' }
    @{ Name = 'overlay'; X = 450; Y = 450; Sample = 'animated overlay' }
    @{ Name = 'stamp'; X = 580; Y = 370; Sample = 'frame stamp' }
)
$cover = [System.Windows.Forms.Form]::new()
try {
    $cover.FormBorderStyle = 'None'
    $cover.StartPosition = 'Manual'
    $cover.ShowInTaskbar = $false
    $cover.BackColor = [Drawing.Color]::White
    # Apply TopMost after handle creation so the form stays above the presenter.
    $cover.Show()
    $cover.TopMost = $true
    foreach ($case in $cases) {
        $dir = New-Item -ItemType Directory -Path (Join-Path $Artifacts $case.Name)
        $cover.SetBounds($case.X - 10, $case.Y - 10, 20, 20)
        $cover.Refresh()
        $log = Join-Path $dir 'stderr.log'
        $app = Start-Process -FilePath $PresenterExe -ArgumentList "native `"$dir`"" -NoNewWindow -PassThru -RedirectStandardError $log
        try {
            $timer = [Diagnostics.Stopwatch]::StartNew()
            while (!$app.WaitForExit(50)) {
                [System.Windows.Forms.Application]::DoEvents()
                if ($timer.Elapsed.TotalSeconds -gt 30) {
                    $app.Kill()
                    throw "Presenter timed out in $dir"
                }
            }
            $errorText = Get-Content -LiteralPath $log -Raw
            if ($app.ExitCode -ne 1 -or $errorText -notmatch "occluded.*$($case.Sample).*pid=$PID\b") {
                throw "Expected $($case.Name) occlusion in $dir, got exit $($app.ExitCode) and '$errorText'"
            }
            $image = Get-Item -LiteralPath (Join-Path $dir 'cycle-0-frame-20.ppm')
            if ($image.Length -lt 960 * 540 * 3 -or (Test-Path (Join-Path $dir 'result.json'))) {
                throw "Expected a failure screenshot and no success report in $dir"
            }
            Write-Output "PASS: $($case.Name) occlusion"
        }
        finally {
            $app.Dispose()
        }
    }
}
finally {
    $cover.Dispose()
}
