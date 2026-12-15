#requires -Version 7.0
[CmdletBinding()]
param([switch]$Capture)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$report="$root/.build/seam-runs"
$null=New-Item -ItemType Directory -Force -Path $report
foreach($layer in 'Bridge','Gallery'){
    foreach($direction in 'Straight','Left','Right'){
        $options=@{Seam=$true;Smoke=$true;Lower=($layer -eq 'Gallery')}
        if($direction -ne 'Straight'){$options.Side=$direction}
        elseif($Capture){$options.Capture=$true}
        $started=[datetime]::UtcNow
        & "$PSScriptRoot/play.ps1" @options
        Copy-Item -LiteralPath "$root/.build/cop/gamma-seam.csv" -Destination "$report/$layer-$direction.csv"
        if($options.Capture){
            $shot=Get-ChildItem "$root/.build/cop/mfs_userdata/screenshots" -File -Filter '*_(zaton).jpg' |
                Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
            if(!$shot -or $shot.LastWriteTimeUtc -lt $started){
                throw "No capture for $layer"
            }
            Copy-Item -LiteralPath $shot.FullName -Destination "$report/$layer.jpg"
        }
    }
}
Write-Host "Six crossings passed. See $report"
