#requires -Version 7.0
[CmdletBinding()]
param([string]$GamePath)
$ErrorActionPreference='Stop'
$work=Join-Path $PSScriptRoot '../.build/yanov'
$report=Join-Path $work 'navigation-workers.json'
$reference=$null
$measurements=foreach($mode in '0','1','2','4','auto'){
    $params=@{NavWorkers=$mode;NavCheck=$true}
    if($GamePath){$params.GamePath=$GamePath}
    & "$PSScriptRoot/play.ps1" @params | Out-Host
    $log=Get-ChildItem "$work/mfs_userdata/logs" -File -Filter '*.log' |
        Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
    $search=Select-String -Path $log.FullName -Pattern 'Gamma nav: workers ([0-8]) terminals (\d+) (\d+) search_us (\d+) verified 1$'
    if(@($search).Count -ne 1){throw "Missing worker probe $mode"}
    $fields=$search.Matches[0].Groups
    $hashes=foreach($file in 'gamma-journey.csv','gamma-journey.sav','gamma-pending.sav'){
        (Get-FileHash -LiteralPath "$work/$file" -Algorithm SHA256).Hash
    }
    $signature=@($fields[2].Value,$fields[3].Value)+$hashes -join '/'
    if(!$reference){$reference=$signature}
    if($signature -ne $reference){throw "Route or checkpoint diverged with NavWorkers=$mode"}
    [pscustomobject]@{mode=$mode;workers=[int]$fields[1].Value;searchUs=[long]$fields[4].Value;
        zaton=[int]$fields[2].Value;jupiter=[int]$fields[3].Value;trace=$hashes[0];checkpoint=$hashes[1];pending=$hashes[2]}
}
# Load the last automatic checkpoint on the main thread only.
$resume=@{ResumeJourney=$true;NavWorkers='0'}
if($GamePath){$resume.GamePath=$GamePath}
& "$PSScriptRoot/play.ps1" @resume | Out-Host
$pressure=@{LowScratch=$true;NavWorkers='4'}
if($GamePath){$pressure.GamePath=$GamePath}
& "$PSScriptRoot/play.ps1" @pressure | Out-Host
$limited=foreach($file in 'gamma-journey.csv','gamma-journey.sav','gamma-pending.sav'){
    (Get-FileHash -LiteralPath "$work/$file" -Algorithm SHA256).Hash
}
if(($limited -join '/') -ne ($hashes -join '/')){throw 'Memory pressure changed the route or checkpoint'}
$measurements | ConvertTo-Json | Set-Content -LiteralPath $report -Encoding utf8
$measurements | Format-Table mode,workers,searchUs,zaton,jupiter
