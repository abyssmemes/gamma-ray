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
    $desc=Get-Content sdk/native/gamma.gdextension -Raw
    if($desc -notmatch 'res://native/(gamma-[A-F0-9]+\.dll)'){throw 'Run tools/godot.ps1 -Sdk first'}
    Copy-Item -LiteralPath sdk/native/gamma.gdextension,sdk/native/GammaStudio.exe,"sdk/native/$($Matches[1])" -Destination "$dir/native"
    function Write-GammaPackage([string]$File,[string]$Folder){
        $dest=Join-Path $PWD.Path "out/$File.zip"
        $tmp=Join-Path $PWD.Path ".build/$File-$([guid]::NewGuid()).zip"
        [IO.Compression.ZipFile]::CreateFromDirectory($Folder,$tmp)
        Move-Item -LiteralPath $tmp -Destination $dest -Force
        Write-Host $dest
    }
    & "$PWD/tools/install-godot-addons.ps1" -Target $dir
    Write-GammaPackage 'Gamma-Ray-SDK-win64' $dir
    $null=New-Item -ItemType Directory "$dir/examples"
    Copy-Item -LiteralPath godot/examples/atmosphere,godot/examples/patrol -Destination "$dir/examples" -Recurse
    $exe=Join-Path $PWD.Path '.build/godot48-standard/Godot_v4.8-stable_win64_console.exe'
    & $exe --headless --editor --path $dir --import *> "$dir-import.log"
    if($LASTEXITCODE -or (Select-String -Path "$dir-import.log" -Pattern 'ERROR:')){throw "SDK import failed. See $dir-import.log"}
    & $exe --headless --path $dir --script "$PWD/tools/godot-mcp/package-test.gd" --quit-after 60 *> "$dir.log"
    Get-Content "$dir.log" -First 12
    if($LASTEXITCODE -or !(Select-String -Path "$dir.log" -SimpleMatch 'EXAMPLES OK') -or (Select-String -Path "$dir.log" -Pattern 'ERROR:')){throw 'Example pack check failed'}
    $release="$dir-pack"
    $null=New-Item -ItemType Directory "$release/examples/atmosphere" -Force
    Copy-Item -Path "$dir/examples/atmosphere/*.tres","$dir/examples/atmosphere/*.tscn","$dir/examples/atmosphere/*.json" -Destination "$release/examples/atmosphere"
    Copy-Item -LiteralPath godot/examples/README.md -Destination "$release/examples/README.md"
    Write-GammaPackage 'Gamma-Ray-Environment-Examples' $release
    Copy-Item -LiteralPath godot/examples/patrol -Destination "$release/examples" -Recurse
    Write-GammaPackage 'Gamma-Ray-Examples' $release
}finally{Pop-Location}
