#requires -Version 7.0
param([ValidateRange(1,32)][int]$Jobs=6,[switch]$OnlyGraphs,[switch]$OnlyPlayer)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$python="$root/.build/gre-python/tools"
$src="$root/.build/gre-source"
if(!(Test-Path "$src/modules/gamma_ray/register_types.cpp") -or !(Test-Path "$root/.build/gre-core/GammaCore.lib")){throw 'Build GRE first with tools/build-gre.ps1'}
if($OnlyGraphs -and $OnlyPlayer){throw 'Choose a single target'}
if(!$OnlyGraphs){
    $mesa=& "$root/tools/gre-mesa.ps1"
    $oldPath=$env:PATH
    Push-Location $src
    try{
        $env:PATH="$python;$python/Scripts;$oldPath"
        & "$python/python.exe" -m SCons platform=windows target=template_release arch=x86_64 optimize=speed_trace debug_symbols=no scu_build=yes scu_limit=10 d3d12=yes "mesa_libs=$mesa" accesskit=no angle=no "-j$Jobs"
        if($LASTEXITCODE){throw 'GRE player build failed'}
    }finally{$env:PATH=$oldPath;Pop-Location}
}
$target="$src/bin/editor_data/export_templates/4.8.stable"
$null=New-Item -ItemType Directory -Force $target
if(!$OnlyGraphs){Copy-Item -LiteralPath "$src/bin/godot.windows.template_release.x86_64.exe" -Destination "$target/windows_release_x86_64.exe" -Force}
if(!$OnlyPlayer){& "$PSScriptRoot/build-gre-orchestrator.ps1" -Jobs $Jobs -Player}
