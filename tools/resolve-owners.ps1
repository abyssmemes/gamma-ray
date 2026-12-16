#requires -Version 7.0
[CmdletBinding()]
param([string]$Report=(Join-Path $PSScriptRoot '../.build/yanov/gamma-owners.csv'))
$ErrorActionPreference='Stop'
$inputPath=(Resolve-Path -LiteralPath $Report).Path
$out=[IO.Path]::ChangeExtension($inputPath,'tsv')
if([IO.Path]::GetExtension($inputPath) -ne '.csv'){throw 'Expected a gamma-owners.csv file'}
Push-Location (Split-Path $PSScriptRoot)
try {
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $envScript=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    & $env:ComSpec /d /c "call `"$envScript`" >nul && cl /nologo /EHsc /std:c++17 /W4 /O2 tools\resolve-owners.cpp /Fo.build\resolve-owners.obj /Fe.build\resolve-owners.exe"
    if($LASTEXITCODE){throw 'Cannot compile the local symbol resolver'}
    $exe=(Resolve-Path '.build/resolve-owners.exe').Path
    Set-Location -LiteralPath '.build/axr/OutputDirectory/Binaries/Release'
    & $exe $inputPath $out
    if($LASTEXITCODE){throw 'Check the local Release PDBs and heap report'}
    Write-Host "Resolved symbols: $out"
} finally { Pop-Location }
