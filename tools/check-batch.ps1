#requires -Version 7.0
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try {
    $null=New-Item -ItemType Directory -Force -Path '.build'
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $envScript=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    & $env:ComSpec /d /c "call `"$envScript`" >nul && cl /nologo /EHsc /std:c++17 /W4 /O2 /UNDEBUG tools\check-batch.cpp /Fo.build\check-batch.obj /Fe.build\check-batch.exe"
    if($LASTEXITCODE){throw 'Batch test compilation failed'}
    $test=Start-Process -FilePath "$PWD\.build\check-batch.exe" -WindowStyle Hidden -PassThru -RedirectStandardOutput "$PWD\.build\check-batch.log"
    if(!$test.WaitForExit(15000)){
        $test.Kill()
        throw 'Batch test timeout'
    }
    if($test.ExitCode){throw "Batch test failure $($test.ExitCode)"}
    Get-Content .build/check-batch.log
} finally { Pop-Location }
