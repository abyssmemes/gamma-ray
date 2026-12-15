#requires -Version 7.0
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try {
    $checkout='.build/ix'
    $rev='70897f6a88a0ae4a399f030aa0018f6b99bd3145'
    if(!(Test-Path "$checkout/.git") -or (git -C $checkout rev-parse HEAD) -ne $rev){
        throw 'Prepare the pinned editor with tools/editor.ps1 -ConfigureOnly'
    }
    $file='src/Editors/LevelEditor/Editor/Entry/CustomObject.cpp'
    $source=(git -C $checkout show "$rev`:$file") -join "`n"
    $functions=foreach($method in 'LoadLTX','SaveLTX'){
        $match=[regex]::Match($source,"(?ms)^(?:bool|void)\s+CCustomObject::$method\([^\)]*\)\s*\{.*?^\}")
        if(!$match.Success){throw "Missing $method"}
        $match.Value
    }
    $functions | Set-Content .build/ix-base-object.inl -Encoding utf8
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $envScript=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    & $env:ComSpec /d /c "call `"$envScript`" >nul && cl /nologo /EHsc /std:c++17 /I.build tools\editor-export.cpp /Fo.build\editor-export.obj /Fe.build\editor-export.exe"
    if($LASTEXITCODE){throw 'Export test compilation failed'}
    $result=& .\.build\editor-export.exe
    if($LASTEXITCODE){throw "Failed round trip ($LASTEXITCODE)"}
    $result | Set-Content .build/ix-export.json
    $result
} finally { Pop-Location }
