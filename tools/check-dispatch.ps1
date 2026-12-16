#requires -Version 7.0
[CmdletBinding()]
param([string]$GamePath)
$ErrorActionPreference='Stop'
$work=Join-Path $PSScriptRoot '../.build/yanov'
$root=Join-Path $PSScriptRoot ("../.build/dispatch/"+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff'))
$common=@{ThreadProbe=$true;LuaGcStep=40}
if($GamePath){$common.GamePath=$GamePath}
Write-Host "Release dispatch evidence in $root"
# Alternate the first mode of each pair. The same binaries and timing
# policy are used throughout, with a fresh process for every walk.
foreach($round in 1..3){
    foreach($legacy in @(($round%2 -eq 1),($round%2 -eq 0))){
        $mode=if($legacy){'legacy'}else{'direct'}
        $dir=Join-Path $root "$mode-$round"
        $null=New-Item -ItemType Directory -Path $dir -Force
        $start=[DateTime]::UtcNow
        & "$PSScriptRoot/play.ps1" @common -LegacyRelease:$legacy
        foreach($name in 'gamma-frames.csv','gamma-pass.csv','gamma-threads.csv','gamma-jobs.csv','gamma-main.csv','gamma-lua.csv','thread-report.json'){
            $file=Get-Item -LiteralPath "$work/$name"
            if($file.LastWriteTimeUtc -lt $start){throw "Stale profile $name"}
            Copy-Item -LiteralPath $file.FullName -Destination $dir
        }
        $log=Get-ChildItem "$work/mfs_userdata/logs" -File -Filter '*.log' |
            Where-Object LastWriteTimeUtc -ge $start | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
        if(!$log){throw 'Missing current engine log'}
        Copy-Item -LiteralPath $log.FullName -Destination "$dir/engine.log"
    }
}
node "$PSScriptRoot/verify-dispatch.mjs" $root
if($LASTEXITCODE){throw 'Invalid release comparison'}
Write-Host "Release dispatch report in $root/comparison.json"
