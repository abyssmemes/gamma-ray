#requires -Version 7.0
# Test the actual R4 pass over synthetic G-buffer values.
param([switch]$Water,[switch]$Light)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$build=Join-Path $root '.build/r4-scatter-unit'
$null=New-Item -ItemType Directory -Force -Path $build
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$envScript=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

Push-Location $root
try{
    node tools/horizon-shaders.mjs "$build/GammaHorizon.inc" "$build/GammaBridge.inc" "$build/GammaScatterR4.inc" "$build/GammaVolumeR4.inc" "$build/GammaWaterR4.inc" "$build/GammaSurfaceR4.inc" "$build/GammaCloudsR4.inc"
    if($LASTEXITCODE){throw 'Shader stage failed'}
}finally{Pop-Location}
Push-Location $build
try{
    & $env:ComSpec /d /c "call `"$envScript`" >nul && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /UNDEBUG /I. /I`"$root/engine`" `"$root/tools/check-scatter-r4.cpp`" `"$root/engine/GammaCloudsR4.cpp`" /link d3d11.lib d3dcompiler.lib user32.lib gdi32.lib"
    if($LASTEXITCODE){throw 'R4 scatter test compilation failed'}
    $options=@(if($Water){'water'};if($Light){'light'})
    ./check-scatter-r4.exe "$root/Advanced-X-Ray/Game/CallOfPripyat/gamedata/shaders/r3/combine_1.ps" @options
    if($LASTEXITCODE){throw 'R4 scatter test failed'}
}finally{Pop-Location}
