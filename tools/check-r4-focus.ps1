#requires -Version 7.0
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$tools=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $tools -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vc=Join-Path $vs 'VC/Auxiliary/Build/vcvars64.bat'
$build=Join-Path $root '.build/gre-focus-check'
$null=New-Item -ItemType Directory -Force -Path $build
& "$PSScriptRoot/build-r4-post.ps1"
Push-Location $build
try {
    $inc="$root/.build/axr/SourcesAXR/Layers/xrRenderPC_R4"
    & $env:ComSpec /d /c "call `"$vc`" >nul && cl /nologo /std:c++17 /O2 /EHsc /UNDEBUG /I`"$inc`" `"$root/tools/check-r4-focus.cpp`" d3d11.lib"
    if($LASTEXITCODE){throw 'Focus test compilation failed'}
    ./check-r4-focus.exe
    if($LASTEXITCODE){throw 'R4 focus check failed'}
} finally {Pop-Location}
