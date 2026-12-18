#requires -Version 7.0
param([Parameter(Mandatory)][string[]]$Level)
$ErrorActionPreference='Stop'
$paths=@(foreach($item in $Level){(Resolve-Path -LiteralPath $item).Path})
Push-Location (Split-Path $PSScriptRoot)
try{
    $null=New-Item -ItemType Directory -Force .build
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    & $env:ComSpec /d /c "call `"$vc`" >nul && cl /nologo /std:c++17 /EHsc /O2 /UNDEBUG /Fo.build/check-level12.obj /Fe.build/check-level12.exe tools/check-level12.cpp"
    if($LASTEXITCODE){throw "compile"}
    & .build/check-level12.exe @paths
    if($LASTEXITCODE){throw 'Level decoder test failed'}
}finally{Pop-Location}
