#requires -Version 7.0
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try{
    $build='.build/gre-core'
    $null=New-Item -ItemType Directory -Force $build
    node tools/horizon-shaders.mjs "$build/GammaHorizon.inc"
    if($LASTEXITCODE){throw 'Shader staging failed'}
    . "$PSScriptRoot/ray-query.ps1"
    Build-GammaRayQuery $build
    & "$PSScriptRoot/build-r4-post.ps1" -FrameOnly
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if(!$vs){throw 'Visual Studio 2022 C++ x64 required to build GRE'}
    $vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    & $env:ComSpec /d /c "call `"$vc`" >nul && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /MT /DNDEBUG /I$build /c engine/GammaEditorCore.cpp /Fo$build/GammaEditorCore.obj && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /MT /DNDEBUG /c engine/GammaXRayLevel.cpp /Fo$build/GammaXRayLevel.obj && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /MT /DNDEBUG /c engine/GammaR4Session.cpp /Fo$build/GammaR4Session.obj && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /MT /DNDEBUG /I$build /sourceDependencies $build/ /c engine/GammaRender12.cpp engine/GammaNative12.cpp engine/GammaDatabase.cpp /Fo$build/ && lib /nologo /out:$build/GammaCore.lib $build/GammaEditorCore.obj $build/GammaXRayLevel.obj $build/GammaR4Session.obj $build/GammaNative12.obj $build/GammaRender12.obj $build/GammaDatabase.obj"
    if($LASTEXITCODE){throw 'Gamma Ray native library build failed'}
    foreach($unit in 'GammaRender12','GammaNative12','GammaDatabase'){
        $deps=(Get-Content -Raw -LiteralPath "$build/$unit.cpp.json"|ConvertFrom-Json).Data.Includes
        if(!$deps -or ($deps -match '[\\/]d3d11[^\\/]*\.h$')){throw "Unexpected D3D11 dependency in $unit"}
    }
}finally{Pop-Location}
