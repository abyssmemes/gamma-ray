#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$Source=(Join-Path $env:USERPROFILE 'Downloads'),
    [string]$WinRAR=(Join-Path $env:ProgramFiles 'WinRAR/WinRAR.exe'),
    [switch]$GunslingerAssets
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$base=Join-Path $root '.build/local-packs'
$null=New-Item -ItemType Directory -Path $base -Force
function Expand-GammaVisualPack([string]$Name,[string]$Folder,[string]$Selection){
    $archive=(Get-Item -LiteralPath (Join-Path $Source $Name)).FullName
    $dest=Join-Path $base $Folder
    if(Test-Path -LiteralPath $dest){throw "Preserving existing input $dest. Use a clean staging area."}
    $null=New-Item -ItemType Directory -Path $dest
    $options='x -ibck -inul -o- "'+$archive+'" '+$Selection+' "'+$dest+'\"'
    $job=Start-Process -FilePath $WinRAR -ArgumentList $options -Wait -PassThru -WindowStyle Hidden
    if($job.ExitCode){throw "WinRAR failed on $Name with status $($job.ExitCode)"}
}
if(!(Test-Path -LiteralPath "$base/profile/manifest.json")){
    if(!(Test-Path -LiteralPath "$root/.build/cop/gamma-regions.csv")){throw 'Run play.ps1 -ZoneIndex -Smoke on the base game first'}
    Expand-GammaVisualPack 'h8 classic pack COP 1.1.7z' 'h8' '"h8 classic pack COP 1.1\ixr_addons\h8-classic-pack\*"'
    Expand-GammaVisualPack 'STOPack v0.1.rar' 'sto' '*.object *.thm'
    Expand-GammaVisualPack 'Absolute_Nature_4.04_CoP.7z' 'nature' '"data\common\gamedata\*" "data\grass_height\100\*" "data\level_variations\zaton\autumn\*" "data\level_variations\jupiter\autumn\*" "data\level_variations\pripyat\autumn\*" "data\detail_grnd\*" license.rtf readme.rtf'
    Expand-GammaVisualPack 'dynamic_replace.1.7z' 'props' '*.ogf *.thm *.dds'
    node "$PSScriptRoot/zone-packs.mjs"
    if($LASTEXITCODE){throw 'Unable to prepare visual overlay'}
}
if($GunslingerAssets -and !(Test-Path -LiteralPath "$base/guns-manifest.json")){
    node "$PSScriptRoot/guns-data.mjs" "$Source/gunslinger_installer_151124.exe"
    if($LASTEXITCODE){throw 'Unable to prepare visual DB archives'}
}
Get-Content -Raw -LiteralPath "$base/profile/manifest.json" | ConvertFrom-Json | Select-Object totals,objects
