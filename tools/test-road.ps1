#requires -Version 7.0
[CmdletBinding()]
param([switch]$AllStarts,[switch]$Edited)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$scenePath="$root/worlds/road.json"
if($Edited){
    & "$PSScriptRoot/edit-road.ps1" -Verify
    $scenePath="$root/.build/editor-test/road.json"
}
$scene=Get-Content -LiteralPath $scenePath -Raw -Encoding utf8 | ConvertFrom-Json
$report="$root/.build/road-runs"
$null=New-Item -ItemType Directory -Force -Path $report
function Invoke-RoadRun([string]$Name,[string]$Start,[switch]$Replay) {
    & "$PSScriptRoot/play.ps1" -Road -Smoke -StartId $Start -ReplayPick:$Replay -EditorCheck:$Edited
    Copy-Item -LiteralPath "$root/.build/cop/gamma-road.csv" -Destination "$report/$Name.csv"
    Copy-Item -LiteralPath "$root/.build/cop/gamma-frames.csv" -Destination "$report/$Name.frames.csv"
}
$others=@($scene.entities | Where-Object { $_.uuid -ne $scene.finish -and $_.uuid -ne $scene.start })
if ($AllStarts) {
    foreach($marker in $others) {
        Invoke-RoadRun -Name $marker.uuid -Start $marker.uuid
    }
}
# The second launch has a different authored default. It must still use the editor selection.
Invoke-RoadRun -Name 'first'
Invoke-RoadRun -Name 'replay' -Start $others[0].uuid -Replay
$first=(Import-Csv "$report/first.csv" | Select-Object -First 1)
$second=(Import-Csv "$report/replay.csv" | Select-Object -First 1)
if($first.start -ne $scene.start -or $second.start -ne $first.start){throw 'Selection did not survive a restart'}
$drift=[math]::Sqrt([math]::Pow(([double]$first.x-[double]$second.x),2)+
    [math]::Pow(([double]$first.y-[double]$second.y),2)+[math]::Pow(([double]$first.z-[double]$second.z),2))
if($drift -gt 0.05){throw "Position changed after restart ($drift m)"}
Write-Host "Start restored after restart. Drift $([math]::Round($drift,4)) m. Traces in $report"
