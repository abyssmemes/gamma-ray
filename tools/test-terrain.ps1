#requires -Version 7.0
[CmdletBinding()]
param([switch]$Capture,[switch]$FromBlender,[switch]$Jupiter)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$report="$root/.build/terrain-runs"
if($Jupiter){$report+='/jupiter'}
if($FromBlender){$report+='/blender'}
$null=New-Item -ItemType Directory -Force -Path $report
foreach($way in 'Forward','Reverse'){
    foreach($side in 'Straight','Left','Right'){
        $options=@{Terrain=$true;Smoke=$true;Reverse=($way -eq 'Reverse');FromBlender=$FromBlender.IsPresent}
        if($Jupiter){$options.Jupiter=$true}
        if($side -ne 'Straight'){$options.Side=$side}
        if($Capture -and $side -eq 'Straight' -and $way -eq 'Forward'){$options.Capture=$true}
        $start=[datetime]::UtcNow
        & "$PSScriptRoot/play.ps1" @options
        Copy-Item -LiteralPath "$root/.build/cop/gamma-land.csv" -Destination "$report/$way-$side.csv"
        if($options.Capture){
            $shots=@(Get-ChildItem "$root/.build/cop/mfs_userdata/screenshots" -File -Filter '*_(zaton).jpg' |
                Where-Object LastWriteTimeUtc -ge $start | Sort-Object LastWriteTimeUtc)
            if($shots.Count -ne 2){throw "Expected two terrain captures, found $($shots.Count)"}
            Copy-Item -LiteralPath $shots[0].FullName -Destination "$report/Ridge.jpg"
            Copy-Item -LiteralPath $shots[1].FullName -Destination "$report/Basin.jpg"
        }
    }
}
Write-Host "Both seams passed on six routes. See $report"
