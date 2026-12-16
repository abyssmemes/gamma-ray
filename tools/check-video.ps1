#requires -Version 7.0
# Standalone menu and timing policy. No scene, GPU device or game window.
param([string]$Preview)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$build=Join-Path $root '.build/video-unit'
$null=New-Item -ItemType Directory -Force -Path $build
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$envScript=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

Push-Location $build
try{
    & $env:ComSpec /d /c "call `"$envScript`" >nul && cl /nologo /utf-8 /EHsc /std:c++17 /I`"$root/engine`" `"$root/tools/check-video.cpp`" /link user32.lib gdi32.lib shell32.lib"
    if($LASTEXITCODE){throw 'Menu unit compilation failed'}
    if($Preview){./check-video.exe $Preview}else{./check-video.exe}
    if($LASTEXITCODE){throw 'Menu unit failed'}
}finally{Pop-Location}
