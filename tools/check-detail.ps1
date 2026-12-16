#requires -Version 7.0
# GRM3 selection and a tiny offscreen DX11 coverage draw.
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$build=Join-Path $root '.build/detail-unit'
$null=New-Item -ItemType Directory -Force -Path $build
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$envScript=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

Push-Location $root
try{
    node tools/horizon-shaders.mjs "$build/GammaHorizon.inc" "$build/GammaBridge.inc"
    if($LASTEXITCODE){throw 'Shader preparation failed'}
}finally{Pop-Location}
Push-Location $build
try{
    & $env:ComSpec /d /c "call `"$envScript`" >nul && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /UNDEBUG /I. /I`"$root/engine`" `"$root/tools/check-detail.cpp`" /link d3d11.lib d3dcompiler.lib user32.lib gdi32.lib"
    if($LASTEXITCODE){throw 'LOD test compilation failed'}
    ./check-detail.exe
    if($LASTEXITCODE){throw 'LOD test failed'}
}finally{Pop-Location}
