#requires -Version 7.0
[CmdletBinding()]
param([ValidateRange(1,64)][int]$Jobs=6,[switch]$SourceOnly)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
Push-Location $root
try{
    $src=Join-Path $root '.build/gre-source'
    $base='6b1d9928daae3867beddb1110a99468b4b09cf34'
    $bundle=Join-Path $root 'fork/gre-4.8.bundle'
    $head=(git bundle list-heads $bundle refs/heads/gre-4.8) -split ' ' |Select-Object -First 1
    if($LASTEXITCODE -or $head -notmatch '^[a-f0-9]{40}$'){throw 'Missing GRE branch'}
    if(!(Test-Path "$src/.git")){
        git clone --origin upstream --depth 1 --single-branch --branch 4.8-stable https://github.com/godotengine/godot.git $src
        if($LASTEXITCODE -or (git -C $src rev-parse HEAD) -ne $base){throw 'Unexpected Godot baseline'}
        git -C $src fetch $bundle refs/heads/gre-4.8
        if($LASTEXITCODE){throw 'Cannot read GRE branch'}
        git -C $src switch -c gre-4.8 $head
        if($LASTEXITCODE){throw 'Cannot check out GRE'}
    }
    if((git -C $src rev-parse HEAD) -ne $head){
        if((git -C $src branch --show-current) -ne 'gre-4.8' -or (git -C $src status --porcelain -uno)){
            throw 'Local fork has changes or is on another branch. Preserving your source checkout.'
        }
        git -C $src fetch $bundle refs/heads/gre-4.8
        if($LASTEXITCODE){throw 'Cannot read GRE branch'}
        git -C $src merge --ff-only $head
        if($LASTEXITCODE -or (git -C $src rev-parse HEAD) -ne $head){throw 'Local fork differs from bundled branch. Preserving your source checkout.'}
    }
    if($SourceOnly){return}
    $python="$root/.build/gre-python"
    if(!(Test-Path "$python/tools/python.exe")){
        $null=New-Item -ItemType Directory -Force $python
        Invoke-WebRequest 'https://api.nuget.org/v3-flatcontainer/python/3.12.9/python.3.12.9.nupkg' -OutFile "$python/python.zip"
        if((Get-FileHash "$python/python.zip").Hash -ne 'B7240E3117D94DC2446C4B1250E31306ADC817934706937D0992C78F937487BA'){throw 'Unexpected Python archive'}
        [IO.Compression.ZipFile]::ExtractToDirectory("$python/python.zip",$python)
    }
    & "$python/tools/python.exe" -m pip --disable-pip-version-check install --no-cache-dir scons==4.9.1 zstandard==0.24.0
    if($LASTEXITCODE){throw 'SCons setup failed'}
    & "$root/tools/build.ps1" -Jobs ([Math]::Min($Jobs,16)) -SkipProbe
    & "$root/tools/link-gre-xray.ps1"
    & "$root/tools/build-gre-core.ps1"
    $mesa=& "$root/tools/gre-mesa.ps1"
    $oldPath=$env:PATH
    try{
        $env:PATH="$python/tools;$python/tools/Scripts;$oldPath"
        Set-Location $src
        & "$python/tools/python.exe" -m SCons platform=windows target=editor arch=x86_64 optimize=none debug_symbols=no scu_build=yes scu_limit=10 d3d12=yes "mesa_libs=$mesa" accesskit=no angle=no "-j$Jobs"
        if($LASTEXITCODE){throw 'GRE build failed'}
    }finally{$env:PATH=$oldPath}
    if(!(Test-Path bin/_sc_)){$null=New-Item -ItemType File bin/_sc_}
    & "$root/tools/build-gre-orchestrator.ps1" -Jobs $Jobs
}finally{Pop-Location}
