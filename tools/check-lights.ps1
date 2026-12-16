#requires -Version 7.0
# Isolated hardware compute only, without a scene or window.
param([switch]$DX12)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$build=Join-Path $root '.build/light-unit'
$null=New-Item -ItemType Directory -Force -Path $build
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$envScript=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

Push-Location $root
try{
    node tools/horizon-shaders.mjs "$build/GammaHorizon.inc"
    if($LASTEXITCODE){throw 'Shader preparation failed'}
}finally{Pop-Location}
Push-Location $build
try{
    $extra=if($DX12){'/DGAMMA_COMPARE_DX12 d3d12.lib dxgi.lib'}else{''}
    & $env:ComSpec /d /c "call `"$envScript`" >nul && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /UNDEBUG $extra /I. /I`"$root/engine`" `"$root/tools/check-lights.cpp`" /link d3d11.lib d3dcompiler.lib"
    if($LASTEXITCODE){throw 'Light grid test compilation failed'}
    ./check-lights.exe
    if($LASTEXITCODE){throw 'Light grid test failed'}
}finally{Pop-Location}
