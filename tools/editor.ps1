#requires -Version 7.0
[CmdletBinding()]
param([ValidateRange(1,8)][int]$Jobs=2, [switch]$ConfigureOnly)
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try {
    $rev='70897f6a88a0ae4a399f030aa0018f6b99bd3145'
    $src='.build/ix'
    $out='.build/ix-out'
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $cm="$vs\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    if(!(Test-Path $cm)){$cm=(Get-Command cmake.exe).Source}
    if(!(Test-Path "$src/.git")){
        git init -q $src
        if($LASTEXITCODE){throw 'Cannot initialize IX-Ray checkout'}
        git -C $src remote add origin https://github.com/ixray-team/ixray-1.6-stcop.git
        if($LASTEXITCODE){throw 'Cannot set IX-Ray origin'}
        git -C $src sparse-checkout init --cone
        git -C $src sparse-checkout set src cmake sdk
        if($LASTEXITCODE){throw 'Cannot configure sparse checkout'}
    }
    git -C $src rev-parse --verify --quiet HEAD | Out-Null
    if($LASTEXITCODE){
        git -C $src fetch --filter=blob:none --depth=1 origin $rev
        if($LASTEXITCODE){throw 'IX-Ray fetch failed'}
        git -C $src checkout --detach $rev
        if($LASTEXITCODE){throw 'IX-Ray checkout failed'}
    }
    if((git -C $src rev-parse HEAD) -ne $rev){throw "Use a clean IX-Ray checkout at $rev"}
    if(git -C $src status --porcelain --untracked-files=no){throw 'Tracked IX-Ray sources differ from baseline'}
    & $cm -S $src -B $out -G 'Visual Studio 17 2022' -A x64 -DIXRAY_EDITORS=ON -DIXRAY_UTILS=OFF -DIXRAY_PROFILER=OFF -DIXRAY_USE_R1=OFF -DIXRAY_USE_R2=OFF *> .build/ix-config.log
    if($LASTEXITCODE){throw 'IX-Ray configuration failed. See .build/ix-config.log'}
    if(!$ConfigureOnly){
        & $cm --build $out --target LevelEditor --config RelWithDebInfo -- /m:1 /nr:false "/p:CL_MPCount=$Jobs" /v:minimal *> .build/ix-build.log
        if($LASTEXITCODE){throw 'IX-Ray build failed. See .build/ix-build.log'}
        Get-Item "$out/bin/RelWithDebInfo/LevelEditor.exe"
    }
} finally { Pop-Location }
