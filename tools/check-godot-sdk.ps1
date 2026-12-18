#requires -Version 7.0
param([switch]$Horizon,[switch]$Terrain,[switch]$Portable)
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try{
    $dir=Join-Path $PWD.Path ('.build/sdk-test-'+[guid]::NewGuid().ToString('N').Substring(0,8))
    $null=New-Item -ItemType Directory -Path $dir
    if($Portable){
        $editor="$dir/Редактор GRE"
        [IO.Compression.ZipFile]::ExtractToDirectory("$PWD/out/GRE-win64.zip",$editor)
        $launcher="$editor/Gamma Ray Editor.exe"
        $exe="$editor/Engine/Gamma Ray Engine.exe"
        $dir="$dir/Мой проект"
        if(Test-Path "$editor/Engine/Template/native/GammaStudio.exe"){throw 'Unexpected child renderer'}
        $argsNew=@('--import','--new',"`"$dir`"")
        $process=Start-Process -FilePath $launcher -WindowStyle Hidden -ArgumentList $argsNew -PassThru
        if(!$process.WaitForExit(90000) -or $process.ExitCode -or (Select-String -LiteralPath "$editor/import.log" -Pattern 'ERROR:')){throw 'Project creation failed'}
        $hash=(Get-FileHash -LiteralPath "$dir/project.godot").Hash
        $process=Start-Process -FilePath $launcher -WindowStyle Hidden -ArgumentList $argsNew -PassThru
        if(!$process.WaitForExit(10000) -or !$process.ExitCode -or $hash -ne (Get-FileHash -LiteralPath "$dir/project.godot").Hash){throw 'Project overwrite guard failed'}
    }else{
        Copy-Item -LiteralPath sdk/project.godot,sdk/ai,sdk/addons,sdk/branding,sdk/native -Destination $dir -Recurse
        $exe=Join-Path $PWD.Path '.build/gre-source/bin/godot.windows.editor.x86_64.exe'
        if(!(Test-Path $exe)){$exe=Join-Path $PWD.Path '.build/godot48-standard/Godot_v4.8-stable_win64.exe'}
    }
    $plugin=Join-Path $dir 'addons/gamma_core/plugin.gd'
    $source=(Get-Content -LiteralPath $plugin -Raw).Replace('    set_process(true)',"    set_process(true)`n    exercise.call_deferred()")
    Set-Content -LiteralPath $plugin -Value ($source+"`n"+(Get-Content -LiteralPath tools/godot-mcp/sdk-test.gd -Raw))
    @'
[gd_scene format=3]

[sub_resource type="PlaneMesh" id="Ground"]
size = Vector2(24, 24)

[sub_resource type="SphereMesh" id="Ball"]
radius = 0.8
height = 1.6

[node name="Studio" type="Node3D"]

[node name="Ground" type="MeshInstance3D" parent="."]
mesh = SubResource("Ground")

[node name="Sphere" type="MeshInstance3D" parent="."]
position = Vector3(0, 0.8, 0)
mesh = SubResource("Ball")
'@ | Set-Content -LiteralPath "$dir/studio.tscn"
    Write-Host $dir
    $limit=if($Horizon -or $Terrain){'11000'}else{'1200'}
    $arguments=@('--editor','--path',"`"$dir`"",'--audio-driver','Dummy','--windowed','--resolution','1560x955','--max-fps','40','--quit-after',$limit,'--log-file',"`"$dir.log`"",'res://studio.tscn')
    if($Terrain){
        $models=Get-Content -Raw -LiteralPath "$PWD/.build/godot-native/pair.grh.plants"
        $arguments+=@('--','--test-package',"`"$models`"","`"$PWD/.build/godot-native/pair.grh`"")
    }elseif($Horizon){
        $arguments+=@('--','--test-package',"`"$PWD/out/Gamma-Ray-Marsh/scenes/marsh.grm`"","`"$PWD/out/Gamma-Ray-Marsh/terrain/basin.grh`"")
    }
    $proc=Start-Process -FilePath $exe -WindowStyle Hidden -PassThru -ArgumentList $arguments
    $null=$proc.WaitForExit(270000)
    Get-Content "$dir.log" -First 20
    $text=Get-Content -LiteralPath "$dir.log" -Raw
    if(!$proc.HasExited -or $proc.ExitCode -or $text -match 'ERROR:' -or $text -notmatch 'SDK OK'){throw 'SDK check failed'}
    if($Portable -and ($Horizon -or $Terrain) -and $text -notmatch 'IN PROCESS HORIZON OK'){throw 'Horizon did not render in process'}
    if($Terrain){Copy-Item -LiteralPath "$dir/../horizon.png" -Destination 'out/Gamma-Ray-Terrain3D.png'}
    elseif($Horizon){Copy-Item -LiteralPath "$dir/../horizon.png" -Destination 'out/Gamma-Ray-SDK-Horizon.png'}
    Copy-Item -LiteralPath "$dir/../inspector.png" -Destination 'out/Gamma-Ray-SDK.png'
}finally{Pop-Location}
