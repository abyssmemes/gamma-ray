#requires -Version 7.0
# Synthetic plane, bounded geometry cache and DX11 page feedback.
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$build=Join-Path $root '.build/pages-unit'
$null=New-Item -ItemType Directory -Force -Path $build
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$envScript=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

Push-Location $root
try{
    $sample=node tools/check-pages.mjs "$build"
    if($LASTEXITCODE){throw 'Cluster packing failed'}
    # Exercise the SDK catalogue with the same synthetic package as the engine.
    $compiler="$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
    $files=Get-ChildItem -LiteralPath "$root/editor" -Filter '*.cs' -File
    $catalogue=Join-Path $build 'ReadPages.exe'
    & $compiler /nologo /target:exe /platform:x64 /codepage:65001 /main:ReadPages /r:System.Web.Extensions.dll /r:System.Windows.Forms.dll /r:System.Drawing.dll "/out:$catalogue" $files.FullName "$root\tools\check-pages.cs"
    if($LASTEXITCODE){throw 'SDK page reader compilation failed'}
    & $catalogue $sample
    if($LASTEXITCODE){throw 'SDK page reader failed'}
    node tools/horizon-shaders.mjs "$build/GammaHorizon.inc" "$build/GammaBridge.inc"
    if($LASTEXITCODE){throw 'Shader preparation failed'}
}finally{Pop-Location}
Push-Location $build
try{
    & $env:ComSpec /d /c "call `"$envScript`" >nul && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /UNDEBUG /I. /I`"$root/engine`" `"$root/tools/check-pages.cpp`" /link d3d11.lib d3dcompiler.lib user32.lib gdi32.lib"
    if($LASTEXITCODE){throw 'Geometry page test compilation failed'}
    ./check-pages.exe $sample
    if($LASTEXITCODE){throw 'Geometry page test failed'}
}finally{Pop-Location}
