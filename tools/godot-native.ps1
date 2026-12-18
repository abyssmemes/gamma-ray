#requires -Version 7.0
param([switch]$Sdk,[switch]$BuiltIn)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$build="$root/.build/godot-native"
$exe="$root/.build/godot48-standard/Godot_v4.8-stable_win64_console.exe"
$project=if($Sdk){"$root/sdk"}else{"$root/godot"}
& "$root/tools/install-godot-addons.ps1" -Target $project
$out="$root/sdk/native"
if(!$Sdk){
    $out="$root/godot/native"
    # Keep the mod project self-contained. The SDK owns this generated addon.
    $tasks="$root/godot/ai/tasks/gamma_ray"
    $null=New-Item -ItemType Directory -Force -Path $tasks
    Copy-Item -Path "$root/sdk/ai/tasks/gamma_ray/*.gd*" -Destination $tasks -Force
    $addon="$root/godot/addons/gamma_core"
    $null=New-Item -ItemType Directory -Force -Path $addon
    foreach($file in (Get-ChildItem -LiteralPath "$root/sdk/addons/gamma_core" -File)){
        $path=Join-Path $addon $file.Name
        if(!(Test-Path -LiteralPath $path) -or (Get-FileHash $path).Hash -ne (Get-FileHash $file.FullName).Hash){
            Copy-Item -LiteralPath $file.FullName -Destination $path -Force
        }
    }
}
if($BuiltIn){return}
$null=New-Item -ItemType Directory -Path $build,$out -Force
$hashes=foreach($file in 'GammaGodot.cpp','GammaEnvironmentSchema.h','GammaViewBridge.h','GammaPatrolRules.h','GammaVideo.h','GammaWeather.inc'){(Get-FileHash "$root/engine/$file").Hash}
$key=($hashes|ForEach-Object {$_.Substring(0,8)}) -join ''
$library="gamma-$key.dll"
if(!(Test-Path "$out/$library")){
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if(!$vs){throw 'Visual Studio 2022 C++ x64 required for the Gamma-Ray extension'}
    $vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    Push-Location $build
    try{
        & $exe --headless --dump-gdextension-interface *> sdk.log
        if($LASTEXITCODE){throw "Could not generate GDExtension headers"}
        & $env:ComSpec /d /c "call `"$vc`" >nul && cl /nologo /LD /EHsc /MT /O2 /std:c++17 /I. ..\..\engine\GammaGodot.cpp /Fe:$library"
        if($LASTEXITCODE){throw 'GammaRuntime compilation failed'}
        Copy-Item -LiteralPath "$build/$library" -Destination "$out/$library"
    }finally{Pop-Location}
}
$descriptor=@"
[configuration]
entry_symbol = "gamma_initialize"
compatibility_minimum = "4.8"
reloadable = false

[libraries]
windows.x86_64 = "res://native/$library"
"@
$path="$out/gamma.gdextension"
if(!(Test-Path $path) -or (Get-Content -LiteralPath $path -Raw).Trim() -ne $descriptor.Trim()){
    Set-Content -LiteralPath $path -Value $descriptor -Encoding utf8
}
