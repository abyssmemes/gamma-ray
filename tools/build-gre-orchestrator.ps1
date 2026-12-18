#requires -Version 7.0
param([ValidateRange(1,64)][int]$Jobs=6,[switch]$Player)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$src=Join-Path $root '.build/gre-orch-src'
$patch=Join-Path $root 'fork/orchestrator-gre.diff'
$build=Join-Path $root '.build/orch-ninja48'
$variant='editor'
if($Player){$build+='-player';$variant='template_release'}
$engine=Join-Path $root '.build/gre-source/bin/godot.windows.editor.x86_64.console.exe'
$revision='33c6ed51d88e4cc5bdf309f216beac30093ab1f6'
$bindings='507ed9d840c01a3c5b2a39af8bb4000bfac30bf5'
$py=Join-Path $root '.build/gre-python/tools'
if(!(Test-Path $engine)){throw 'Build GRE first'}
if(!(Test-Path "$src/.git")){
    git init -q $src
    if($LASTEXITCODE){throw 'Cannot create the Orchestrator source tree'}
    git -C $src remote add origin https://github.com/CraterCrash/godot-orchestrator.git
}
if(!(Test-Path "$src/CMakeLists.txt")){
    git -C $src fetch --depth 1 origin $revision
    if($LASTEXITCODE){throw 'Cannot fetch Orchestrator'}
    git -C $src checkout --detach $revision
    if($LASTEXITCODE){throw 'Cannot check out Orchestrator'}
}
if((git -C $src rev-parse HEAD) -ne $revision){throw 'Different Orchestrator checkout, preserving local changes'}
if(!(Test-Path "$src/extern/godot-cpp/src")){
    git -C $src submodule update --init --depth 1 extern/godot-cpp
    if($LASTEXITCODE){throw 'Cannot fetch godot-cpp'}
}
if((git -C "$src/extern/godot-cpp" rev-parse HEAD) -ne $bindings){throw 'Unexpected godot-cpp revision'}
git -C $src apply --reverse --check --quiet $patch 2>$null
if($LASTEXITCODE){
    git -C $src apply --check $patch
    if($LASTEXITCODE){throw 'Incompatible local changes in the Orchestrator checkout'}
    git -C $src apply $patch
    if($LASTEXITCODE){throw 'GRE patch failed'}
}
Get-ChildItem -LiteralPath "$root/engine/blueprints" -File | Where-Object Extension -in ".ini",".torch" | Copy-Item -Destination "$src/src/script/templates/Node" -Force
$dump=Join-Path $root '.build/gre-orch-api'
$null=New-Item -ItemType Directory -Path $dump -Force
Push-Location $dump
$oldPath=$env:PATH
$oldCL=$env:CL
$oldUtf8=$env:PYTHONUTF8
try{
    & $engine --headless --dump-extension-api
    if($LASTEXITCODE){throw 'Cannot dump the native GRE API'}
    $header=(Get-Content extension_api.json -Raw |ConvertFrom-Json -AsHashtable).header
    if($header.version_major -ne 4 -or $header.version_minor -ne 8){throw 'Orchestrator requires the GRE 4.8 API'}
    $api="$src/extern/godot-cpp/gdextension/extension_api-4-8.json"
    if(!(Test-Path -LiteralPath $api) -or (Get-FileHash -LiteralPath $api).Hash -ne (Get-FileHash -LiteralPath extension_api.json).Hash){
        Copy-Item -LiteralPath extension_api.json -Destination $api -Force
    }
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if(!$vs){throw 'Visual Studio 2022 x64 required'}
    $cm="$vs\Common7\IDE\CommonExtensions\Microsoft\CMake"
    $env:PATH="$cm\CMake\bin;$cm\Ninja;$py;$py\Scripts;$oldPath"
    $env:CL="/bigobj $oldCL"
    $env:PYTHONUTF8=1
    $vc="$vs\VC\Auxiliary\Build\vcvars64.bat"
    & $env:ComSpec /d /c "call `"$vc`" >nul && cmake -S `"$src`" -B `"$build`" -G Ninja -DCMAKE_BUILD_TYPE=Release -DGODOTCPP_TARGET=$variant -DGODOTCPP_API_VERSION=4.8 -DPython3_EXECUTABLE=`"$py\python.exe`" -DUSE_CCACHE=OFF && cmake --build `"$build`" --parallel $Jobs"
    if($LASTEXITCODE){throw 'Orchestrator compilation failed'}
}finally{
    $env:PATH=$oldPath
    $env:CL=$oldCL
    $env:PYTHONUTF8=$oldUtf8
    Pop-Location
}
& "$PSScriptRoot/install-gre-orchestrator.ps1" -Target "$root/sdk"
