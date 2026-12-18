#requires -Version 7.0
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$tools=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs=& $tools -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$vc=Join-Path $vs 'VC/Auxiliary/Build/vcvars64.bat'
& "$PSScriptRoot/build-r4-post.ps1"
$inc="$root/.build/axr/SourcesAXR/Layers/xrRenderPC_R4"
$lab="$root/.build/gre-light-test"
$null=New-Item -ItemType Directory -Path $lab -Force
Push-Location $lab
try{
    & $env:ComSpec /d /c "call `"$vc`" >nul && cl /nologo /std:c++17 /EHsc /O2 /UNDEBUG /I`"$inc`" `"$root/tools/check-r4-light.cpp`" `"$root/engine/GammaLightR4.cpp`" d3d11.lib"
    if($LASTEXITCODE){throw 'compile'}
    ./check-r4-light.exe
    if($LASTEXITCODE){throw "R4 light test failed $LASTEXITCODE"}
}finally{Pop-Location}
