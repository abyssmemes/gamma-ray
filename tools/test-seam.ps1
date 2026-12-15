#requires -Version 7.0
[CmdletBinding()]
param([switch]$Capture,[switch]$FromBlender)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$report="$root/.build/seam-runs"
if($FromBlender){$report+='/blender'}
$null=New-Item -ItemType Directory -Force -Path $report
$portals=0
foreach($layer in 'Bridge','Gallery'){
    foreach($direction in 'Straight','Left','Right'){
        $options=@{Seam=$true;Smoke=$true;Lower=($layer -eq 'Gallery');FromBlender=$FromBlender.IsPresent}
        if($direction -ne 'Straight'){$options.Side=$direction}
        elseif($Capture){$options.Capture=$true}
        $started=[datetime]::UtcNow
        & "$PSScriptRoot/play.ps1" @options
        Copy-Item -LiteralPath "$root/.build/cop/gamma-seam.csv" -Destination "$report/$layer-$direction.csv"
        if($layer -eq 'Gallery'){
            foreach($sample in (Import-Csv "$report/$layer-$direction.csv")){
                $portals=$portals -bor ([int]$sample.view -shr 4)
            }
        }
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
if($portals -ne 15){throw "Expected both doors and windows during traversal, mask $portals"}
Write-Host "Six crossings passed. All four portals traversed. See $report"
