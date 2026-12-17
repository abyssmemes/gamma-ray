#requires -Version 7.0
# Synthetic HDR and motion inputs only.
param([ValidateSet('xess','dlss','fsr')][string[]]$Provider=@('xess'))
. "$PSScriptRoot/temporal.ps1"
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$build=Join-Path $root '.build/upscale-unit'
$null=New-Item -ItemType Directory -Force -Path $build
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$envScript=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'

Push-Location $root
try{
    node tools/horizon-shaders.mjs "$build/GammaHorizon.inc"
    if($LASTEXITCODE){throw 'Shader stage failed'}
}finally{Pop-Location}
$sr=Get-GammaTemporalBuild $root
$previous=$env:GAMMA_UPSCALER
Push-Location $build
try{
    & $env:ComSpec /d /c "call `"$envScript`" >nul && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /MT /UNDEBUG $($sr.Cxx) /I. /I`"$root/engine`" `"$root/tools/check-upscale.cpp`" /link d3d11.lib d3dcompiler.lib user32.lib gdi32.lib $($sr.Link)"
    if($LASTEXITCODE){throw 'Temporal test compilation failed'}
    $null=New-Item -ItemType Directory -Force -Path 'without-runtime'
    Copy-Item -LiteralPath './check-upscale.exe' -Destination 'without-runtime/' -Force
    ./without-runtime/check-upscale.exe --missing
    if($LASTEXITCODE){throw 'Missing temporal runtime fallback failed'}
    foreach($dll in $sr.Files){Copy-Item -LiteralPath $dll -Destination $build -Force}
    foreach($name in $Provider){
        $env:GAMMA_UPSCALER=$name
        ./check-upscale.exe
        if($LASTEXITCODE){throw "$name test failed"}
    }
}finally{$env:GAMMA_UPSCALER=$previous;Pop-Location}
