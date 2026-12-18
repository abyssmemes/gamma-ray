#requires -Version 7.0
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try{
    $dir=Join-Path $PWD.Path ('.build/gamma-sdk-'+[guid]::NewGuid().ToString('N').Substring(0,8))
    $null=New-Item -ItemType Directory -Force "$dir/addons","$dir/native","$dir/branding","out"
    Copy-Item -LiteralPath sdk/project.godot,sdk/README.md -Destination $dir
    Copy-Item -LiteralPath sdk/ai -Destination $dir -Recurse
    Copy-Item -LiteralPath sdk/addons/gamma_core -Destination "$dir/addons" -Recurse
    Copy-Item -LiteralPath branding/splash.png,branding/gamma-ray.ico,branding/gamma-ray.png -Destination "$dir/branding"
    $fork="$PWD/.build/gre-source/bin/godot.windows.editor.x86_64.exe"
    if(!(Test-Path -LiteralPath $fork)){throw 'Build the GRE fork with tools/build-gre.ps1 first'}
    function Write-GammaPackage([string]$File,[string]$Folder){
        $dest=Join-Path $PWD.Path "out/$File.zip"
        $tmp=Join-Path $PWD.Path ".build/$File-$([guid]::NewGuid()).zip"
        [IO.Compression.ZipFile]::CreateFromDirectory($Folder,$tmp)
        Move-Item -LiteralPath $tmp -Destination $dest -Force
        Write-Host $dest
    }
    & "$PWD/tools/install-godot-addons.ps1" -Target $dir
    & "$PWD/tools/install-gre-orchestrator.ps1" -Target $dir
    # Build a relocatable distribution. Never copy a developer's editor_data or resource cache.
    $stage="$dir-gre"
    $engine="$stage/Engine"
    $null=New-Item -ItemType Directory -Force "$engine/editor_data","$stage/Licenses"
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if(!$vs){throw 'Visual Studio 2022 C++ x64 required to build GRE'}
    $vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    & $env:ComSpec /d /c "call `"$vc`" >nul && rc /nologo /fo .build/gre.res tools/gre.rc && cl /nologo /utf-8 /EHsc /W4 /O2 /MT /std:c++17 engine/GammaEditor.cpp .build/gre.res /Fo.build/gre.obj /Fe.build/gre.exe /link /SUBSYSTEM:WINDOWS shell32.lib"
    if($LASTEXITCODE){throw 'GRE build failed'}
    Copy-Item -LiteralPath .build/gre.exe -Destination "$stage/Gamma Ray Editor.exe"
    Copy-Item -LiteralPath sdk/README.md -Destination $stage
    Copy-Item -LiteralPath $fork -Destination "$engine/Gamma Ray Engine.exe"
    $xr=Join-Path (Split-Path $fork) "GammaXR"
    $null=New-Item -ItemType Directory -Path "$engine/GammaXR"
    foreach($required in 'GammaXR','xrRender_R4','xrGame','xrScripts'){
        if(!(Test-Path -LiteralPath "$xr/$required.dll")){throw "Missing private X-Ray runtime $required"}
    }
    # Do not package a local mount, user data or a game installation.
    Get-ChildItem -LiteralPath $xr -Filter *.dll -File | Copy-Item -Destination "$engine/GammaXR"
    $null=New-Item -ItemType File "$engine/_sc_"
    @'
[gd_resource type="EditorSettings" format=3]

[resource]
interface/editor/localization/editor_language = "ru"
interface/theme/color_preset = "Custom"
interface/theme/base_color = Color(0.137, 0.153, 0.165, 1)
interface/theme/accent_color = Color(1, 0.51, 0.18, 1)
network/connection/network_mode = 0
'@ | Set-Content -LiteralPath "$engine/editor_data/editor_settings-4.8.tres" -Encoding utf8
    $exe=Join-Path $PWD.Path '.build/gre-source/bin/godot.windows.editor.x86_64.console.exe'
    & $exe --headless --path sdk --script "$PWD/tools/godot-mcp/editor-licenses.gd" --quit-after 10 -- "$stage/Licenses" *> "$dir-licenses.log"
    if($LASTEXITCODE -or !(Test-Path "$stage/Licenses/Godot-THIRDPARTY.txt") -or (Select-String -Path "$dir-licenses.log" -Pattern 'ERROR:')){throw 'Editor credits unavailable'}
    Copy-Item -LiteralPath $dir -Destination "$engine/Template" -Recurse
    $templates="$engine/editor_data/export_templates/4.8.stable"
    $null=New-Item -ItemType Directory -Path $templates -Force
    if(!(Test-Path "$dir/addons/orchestrator/orchestrator.windows.64.release.dll")){throw 'Build GRE player and release Orchestrator with tools/build-gre-player.ps1'}
    Copy-Item -LiteralPath "$PWD/.build/gre-source/bin/godot.windows.template_release.x86_64.exe" -Destination "$templates/windows_release_x86_64.exe"
    $candidate="$dir-gre.zip"
    [IO.Compression.ZipFile]::CreateFromDirectory($stage,$candidate,[IO.Compression.CompressionLevel]::Fastest,$false)
    $test="$dir Проверка GRE"
    [IO.Compression.ZipFile]::ExtractToDirectory($candidate,$test)
    $launcher="$test/Gamma Ray Editor.exe"
    $process=Start-Process -FilePath $launcher -PassThru -WindowStyle Hidden -ArgumentList '--import'
    if(!$process.WaitForExit(90000) -or $process.ExitCode -or !(Test-Path "$test/import.log") -or (Select-String -LiteralPath "$test/import.log" -Pattern 'ERROR:')){throw "Portable GRE startup failed. See $test/import.log"}
    $dir="$test/Projects/Workspace"
    $extensions=Get-Content -LiteralPath "$dir/.godot/extension_list.cfg" -Raw
    if($extensions.Contains("native/gamma.gdextension") -or (Test-Path "$dir/native/GammaStudio.exe")){throw 'Unexpected legacy renderer or extension'}
    foreach($item in 'limboai.gdextension','terrain.gdextension','orchestrator.gdextension'){
        if(!$extensions.Contains($item)){throw "Missing extension $item"}
    }
    Write-Host "GRE imported $dir"
    $null=New-Item -ItemType Directory "$dir/examples"
    Copy-Item -LiteralPath godot/examples/atmosphere,godot/examples/patrol -Destination "$dir/examples" -Recurse
    $process=Start-Process -FilePath "$test/Engine/Gamma Ray Engine.exe" -PassThru -WindowStyle Hidden -ArgumentList @('--headless','--path',"`"$dir`"",'--script',"`"$PWD/tools/godot-mcp/package-test.gd`"",'--quit-after','60','--log-file',"`"$test/examples.log`"")
    if(!$process.WaitForExit(45000) -or $process.ExitCode -or !(Select-String -LiteralPath "$test/examples.log" -SimpleMatch 'EXAMPLES OK') -or (Select-String -LiteralPath "$test/examples.log" -Pattern 'ERROR:')){throw "Example pack check failed. See $test/examples.log"}
    Get-Content "$test/examples.log" -First 10
    Move-Item -LiteralPath $candidate -Destination "$PWD/out/GRE-win64.zip" -Force
    Copy-Item -LiteralPath "$PWD/out/GRE-win64.zip" -Destination "$PWD/out/Gamma-Ray-SDK-win64.zip" -Force
    Write-Host "$PWD/out/GRE-win64.zip"
    $release="$dir-pack"
    $null=New-Item -ItemType Directory "$release/examples/atmosphere" -Force
    Copy-Item -Path "$dir/examples/atmosphere/*.tres","$dir/examples/atmosphere/*.tscn","$dir/examples/atmosphere/*.json" -Destination "$release/examples/atmosphere"
    Copy-Item -LiteralPath godot/examples/README.md -Destination "$release/examples/README.md"
    Write-GammaPackage 'Gamma-Ray-Environment-Examples' $release
    Copy-Item -LiteralPath godot/examples/patrol -Destination "$release/examples" -Recurse
    Write-GammaPackage 'Gamma-Ray-Examples' $release
}finally{Pop-Location}
