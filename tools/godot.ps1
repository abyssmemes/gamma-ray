#requires -Version 7.0
[CmdletBinding()]
param([switch]$Open,[switch]$ReinstallDependencies,[switch]$Environment,[switch]$World,[switch]$Horizon,[switch]$Sdk)
$root=Split-Path $PSScriptRoot
$ErrorActionPreference='Stop'
$version='4.8-stable'
$zip='Godot_v4.8-stable_win64.exe.zip'
$archive=Join-Path $root ".build/$zip"
$sdkDir=Join-Path $root '.build/godot48-standard'
$null=New-Item -ItemType Directory -Force $sdkDir
$exe=Join-Path $sdkDir 'Godot_v4.8-stable_win64_console.exe'
if(!(Test-Path $exe)){
    if(!(Test-Path $archive)){
        Invoke-WebRequest "https://github.com/godotengine/godot-builds/releases/download/$version/$zip" -OutFile "$archive.partial"
        Move-Item -LiteralPath "$archive.partial" -Destination $archive
    }
    if((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne 'a7e86c1dcbf8a1846f5f26c3d35a2bdd222459b5fc74c52f13f4422941e38001'){throw 'Unexpected Godot 4.8 archive digest'}
    Expand-Archive -LiteralPath $archive -DestinationPath $sdkDir
}
if(!(Test-Path "$sdkDir/_sc_")){New-Item -Path "$sdkDir/_sc_" -ItemType File|Out-Null}

$versionText=& $exe --version
if($LASTEXITCODE -or $versionText -notmatch '^4\.8\.stable\.official\.6b1d9928d'){throw "Unexpected editor build $versionText"}
$project=Join-Path $root 'godot'
$bridge=Join-Path $root '.build/godot-bridge'
$null=New-Item -ItemType Directory -Path $bridge -Force
& "$root/tools/godot-native.ps1" -Sdk:$Sdk
if($Sdk){
    $project=Join-Path $root 'sdk'
    if(!(Test-Path "$project/native/GammaStudio.exe")){
        & "$root/tools/marsh-demo.ps1" -SdkRenderer
    }
    $null=New-Item -ItemType Directory -Force "$project/branding"
    foreach($art in 'gamma-ray.png','gamma-ray.ico','splash.png'){
        Copy-Item -LiteralPath "$root/branding/$art" -Destination "$project/branding/$art" -Force
    }
}else{
    # Explorer and stdio clients can have a different PATH from the setup shell.
    @{pwsh=(Join-Path $PSHOME 'pwsh.exe');node=(Get-Command node.exe).Source} |
        ConvertTo-Json | Set-Content -LiteralPath "$bridge/host.json" -Encoding utf8
    & node.exe "$root/tools/godot-mcp/prepare.mjs"
    if($LASTEXITCODE){throw 'Could not prepare editor artwork'}
    $service="$root\tools\godot-mcp"
    if($ReinstallDependencies -or !(Test-Path "$service/node_modules/@modelcontextprotocol/sdk/package.json")){
        & npm.cmd --prefix $service ci --ignore-scripts --no-audit --no-fund --cache "$root/.build/npm-cache"
        if($LASTEXITCODE){throw 'Could not prepare the local MCP dependencies'}
    }
    # Import local Marsh assets once. An existing editable scene belongs to its author.
    if((Test-Path "$root/out/Gamma-Ray-Marsh/scenes/marsh.grm") -and !(Test-Path "$project/worlds/marsh.scn")){
        $importer=Start-Process -FilePath $exe.Replace('_console.exe','.exe') -WindowStyle Hidden -PassThru -ArgumentList @(
            '--path',"`"$project`"",'--audio-driver','Dummy','--resolution','800x500',
            '--log-file',"`"$bridge/import.log`"",'--script','res://addons/gamma_ray/import_marsh.gd')
        if(!$importer.WaitForExit(120000) -or $importer.ExitCode -or !(Test-Path "$project/worlds/marsh.scn")){
            throw "Marsh import failed. See $bridge/import.log"
        }
    }
}
# Use only the isolated, self-contained editor. Never change global Godot preferences.
$settings=Join-Path $sdkDir 'editor_data/editor_settings-4.8.tres'
$installed="$sdkDir/editor_data/gamma-initialized"
if(!(Test-Path $installed)){
    & $exe --headless --audio-driver Dummy --path $project --editor --import *> "$bridge/setup.log"
    if($LASTEXITCODE -or (Select-String -Path "$bridge/setup.log" -Pattern 'ERROR:')){throw 'Editor import failed. Inspect .build/godot-bridge/setup.log'}
    if(!(Test-Path $settings)){throw 'Self-contained editor settings not found'}
    $text=Get-Content -LiteralPath $settings -Raw
    $text=$text.Replace('interface/theme/color_preset = "Default"','interface/theme/color_preset = "Custom"').Replace('interface/theme/base_color = Color(0.161, 0.161, 0.161, 1)','interface/theme/base_color = Color(0.137, 0.153, 0.165, 1)').Replace('interface/theme/accent_color = Color(0.337, 0.62, 1, 1)','interface/theme/accent_color = Color(1, 0.51, 0.18, 1)').Replace('interface/editor/localization/editor_language = "auto"','interface/editor/localization/editor_language = "ru"')
    Set-Content -LiteralPath $settings -Value $text -Encoding utf8
    Set-Content -LiteralPath $installed -Value $versionText -Encoding ascii
}
$null=New-Item -ItemType Directory -Path "$root/out" -Force
if($Sdk){
    $path=Join-Path $root 'out/Gamma-Ray SDK.lnk'
    $link=(New-Object -ComObject WScript.Shell).CreateShortcut($path)
    $link.TargetPath=Join-Path $sdkDir 'Godot_v4.8-stable_win64.exe'
    $link.WorkingDirectory=$project
    $link.Arguments='--editor --path "'+$project+'"'
    $link.IconLocation="$root\branding\gamma-ray.ico,0"
    $link.Description='Gamma Ray Editor (GRE)'
    $link.Save()
    Write-Host "Gamma Ray Editor $path"
    if($Open){Start-Process -FilePath $path}
    return
}
$path=Join-Path $root 'out/Gamma-Ray Editor.lnk'
$shell=New-Object -ComObject WScript.Shell
$link=$shell.CreateShortcut($path)
$link.TargetPath=Join-Path $sdkDir 'Godot_v4.8-stable_win64.exe'
$link.WorkingDirectory=$project
$link.Arguments='--editor --path "'+$project+'" res://worlds/yanov.tscn -- --gamma-home'
$link.IconLocation="$root\branding\gamma-ray.ico,0"
$link.Description='Gamma Ray Editor / A-Life'
$link.Save()
$check=$shell.CreateShortcut($path)
if($check.Arguments -ne $link.Arguments -or $check.TargetPath -ne $link.TargetPath){throw 'Invalid editor shortcut'}
$skyPath=Join-Path $root 'out/Gamma-Ray Environment.lnk'
$sky=$shell.CreateShortcut($skyPath)
$sky.TargetPath=$link.TargetPath
$sky.WorkingDirectory=$project
$sky.Arguments=$link.Arguments+' --gamma-environment --gamma-snapshot'
$sky.IconLocation=$link.IconLocation
$sky.Description='Gamma Ray Editor / Horizon'
$sky.Save()
$worldPath=Join-Path $root 'out/Gamma-Ray 3D.lnk'
$view=$shell.CreateShortcut($worldPath)
$view.TargetPath=$link.TargetPath
$view.WorkingDirectory=$project
$view.Arguments=$link.Arguments+' --gamma-3d'
$view.IconLocation=$link.IconLocation
$view.Description='Gamma Ray Editor / 3D'
$view.Save()
$horizonPath=Join-Path $root 'out/Gamma-Ray Horizon.lnk'
$preview=$shell.CreateShortcut($horizonPath)
$preview.TargetPath=$link.TargetPath
$preview.WorkingDirectory=$project
$preview.Arguments=$view.Arguments+' --gamma-horizon'
$preview.IconLocation=$link.IconLocation
$preview.Description='Gamma Ray Editor / 3D / Horizon'
$preview.Save()
if($Environment){$path=$skyPath}
if($World){$path=$worldPath}
if($Horizon){$path=$horizonPath}
Write-Host "Gamma Ray Editor $path"
if($Open){Start-Process -FilePath $path}
