#requires -Version 7.0
# Generate a private runtime mount. Never copy game data into the SDK.
param([string]$Game,[string]$Engine)
$ErrorActionPreference="Stop"
$root=Split-Path $PSScriptRoot
$mount=Join-Path $root '.build/gre-cop'
if(!$Game){
    $link=Get-Item -LiteralPath "$root/.build/cop/levels"
    if(!$link.LinkTarget){throw 'Specify -Game with the installed classic game directory'}
    $Game=Split-Path $link.LinkTarget
}
$Game=(Resolve-Path -LiteralPath $Game).Path
$data="$root\Advanced-X-Ray\Game\CallOfPripyat"
foreach($name in 'levels\levels.db0','resources\configs.db','resources\resources.db0','patches\xpatch_02.db'){
    if(!(Test-Path -LiteralPath "$Game\$name")){throw "Missing classic game data $name"}
}
$path="$mount\fsgame.ltx"
if($path.Length -gt 220 -or $path -match '[^\x21-\x7e]'){throw 'GRE native X-Ray mount needs a short ASCII workspace path without spaces'}
$null=New-Item -ItemType Directory -Force -Path $mount,"$mount/mfs_userdata"
foreach($name in 'gamedata','levels','mp','resources','patches','localization'){
    $source=if($name -eq 'gamedata'){"$data\gamedata"}else{"$Game\$name"}
    if($name -eq 'mp' -and !(Test-Path -LiteralPath $source)){continue}
    $dest=Join-Path $mount $name
    if(Test-Path -LiteralPath $dest){
        $item=Get-Item -LiteralPath $dest
        if($item.LinkType -ne 'Junction' -or $item.LinkTarget -ne $source){throw "Keeping existing mount $dest"}
    }else{
        $null=New-Item -ItemType Junction -Path $dest -Target $source
    }
}
if(!(Test-Path -LiteralPath $path)){Copy-Item -LiteralPath "$data\fsgame.ltx" -Destination $path}
$cfg="$mount/mfs_userdata/gamma-gre.ltx"
if(!(Test-Path -LiteralPath $cfg)){
    @('renderer renderer_r4','rs_fullscreen off','vid_mode 1280x720','snd_volume_music 0','snd_volume_eff 0','rs_v_sync off','keypress_on_start 0')|Set-Content -LiteralPath $cfg -Encoding ascii
}
if($Engine){
    if(!(Test-Path -LiteralPath "$Engine/GammaXR/GammaXR.dll")){throw 'Missing GammaXR runtime'}
    Set-Content -LiteralPath "$Engine/GammaXR/local.txt" -Encoding ascii -Value $path
}
Write-Output $path
