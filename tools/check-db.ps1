#requires -Version 7.0
param([string[]]$Root)
$ErrorActionPreference='Stop'
$paths=@(foreach($item in $Root){(Resolve-Path -LiteralPath $item).Path})
Push-Location (Split-Path $PSScriptRoot)
try{
    $null=New-Item -ItemType Directory -Force .build
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    & $env:ComSpec /d /c "call `"$vc`" >nul && cl /nologo /std:c++17 /EHsc /O2 /UNDEBUG /Fo.build/check-db.obj /Fe.build/check-db.exe tools/check-db.cpp"
    if($LASTEXITCODE){throw "compile"}
    & .build/check-db.exe @paths
    if($LASTEXITCODE){throw 'Database reader test failed'}
}finally{Pop-Location}
