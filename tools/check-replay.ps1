#requires -Version 7.0
[CmdletBinding()]
param([string]$GamePath,[switch]$StableTiming,[ValidateRange(1,10)][int]$Cycles=1)
$ErrorActionPreference='Stop'
$work=Join-Path $PSScriptRoot '../.build/yanov'
$root=Join-Path $PSScriptRoot ("../.build/gate-replay/"+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$slot=Join-Path $work 'mfs_userdata/savedgames/gamma_gate_check.scop'
$log=Join-Path $work 'gamma-gate-save.log'
$common=@{}
if($GamePath){$common.GamePath=$GamePath}
if(!(Test-Path -LiteralPath $slot) -or !(Test-Path -LiteralPath $log)){
    & "$PSScriptRoot/play.ps1" @common -GateSave
}
$stamp=(Get-FileHash -LiteralPath $slot).Hash
$null=New-Item -ItemType Directory -Path $root -Force
Copy-Item -LiteralPath $log -Destination "$root/checkpoint.log"
$modes=foreach($cycle in 1..$Cycles){
    foreach($base in '0','0-repeat','1','2','4','auto'){
        if($cycle -eq 1){$base}else{"$base-cycle$cycle"}
    }
}
Write-Host "Replay evidence in $root"
foreach($mode in $modes){
    $start=[DateTime]::UtcNow
    $workers=$mode -replace '-cycle\d+$','' -replace '^0-repeat$','0'
    & "$PSScriptRoot/play.ps1" @common -GateReplay -NavWorkers $workers -StableTiming:$StableTiming
    if((Get-FileHash -LiteralPath $slot).Hash -ne $stamp){throw 'Gate checkpoint changed during replay'}
    $dir=Join-Path $root $mode
    $null=New-Item -ItemType Directory -Path $dir -Force
    foreach($leaf in 'gamma-replay-world.csv','gamma-replay-route.csv','gamma-replay-objects.csv'){
        Copy-Item -LiteralPath "$work/$leaf" -Destination $dir
    }
    $run=Get-ChildItem "$work/mfs_userdata/logs" -File -Filter '*.log' |
        Where-Object LastWriteTimeUtc -ge $start | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
    if(!$run){throw 'Missing current replay log'}
    Copy-Item -LiteralPath $run.FullName -Destination "$dir/engine.log"
}
$timing=if($StableTiming){'--stable'}else{'--normal'}
node "$PSScriptRoot/verify-replay.mjs" $root $slot @modes $timing
if($LASTEXITCODE -eq 2){throw "Native A-Life simulation diverged. See $root/report.json"}
if($LASTEXITCODE){throw 'Invalid checkpoint replay'}
Write-Host "All modes agree. Report in $root/report.json"
