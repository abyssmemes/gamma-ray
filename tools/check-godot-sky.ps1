#requires -Version 7.0
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try{
$root=$PWD.Path
$dir=(Join-Path $root (".build/g0-window-"+[Guid]::NewGuid().ToString('N').Substring(0,8)))
$null=New-Item -ItemType Directory -Path "$dir/godot","$dir/worlds","$dir/.build/godot-bridge" -Force
Copy-Item -LiteralPath godot/addons,godot/project.godot,godot/branding,godot/native -Destination "$dir/godot" -Recurse
$null=New-Item -ItemType Directory -Path "$dir/godot/worlds" -Force
Copy-Item -LiteralPath godot/worlds/yanov.tscn,godot/worlds/marsh.scn -Destination "$dir/godot/worlds"
Copy-Item -LiteralPath worlds/yanov.route -Destination "$dir/worlds"
@'
extends RefCounted

const MARSH_FACTOR := 0.55

func patrol_speed(base_speed: float, in_marsh: bool) -> float:
    if in_marsh:
        return base_speed * MARSH_FACTOR
    return base_speed
'@ | Set-Content -LiteralPath "$dir/godot/patrol_example.gd" -Encoding utf8
$plugin="$dir/godot/addons/gamma_ray/plugin.gd"
$panel="$dir/godot/addons/gamma_ray/sky_panel.gd"
$source=(Get-Content -LiteralPath $panel -Raw).Replace('res://../out/Gamma-Ray-Marsh/', 'res://../../../out/Gamma-Ray-Marsh/')
Set-Content -LiteralPath $panel -Value $source
$model="$dir/godot/addons/gamma_ray/environment.gd"
$src=(Get-Content -LiteralPath $model -Raw).Replace('res://../out/Gamma-Ray-Marsh/', 'res://../../../out/Gamma-Ray-Marsh/')
Set-Content -LiteralPath $model -Value $src
$geometry="$dir/godot/addons/gamma_ray/placements.gd"
$data=(Get-Content -LiteralPath $geometry -Raw).Replace('res://../out/Gamma-Ray-Marsh/', 'res://../../../out/Gamma-Ray-Marsh/')
Set-Content -LiteralPath $geometry -Value $data
$test=Get-Content -Raw -LiteralPath tools/godot-mcp/sky-test.gd
$code=(Get-Content -Raw -LiteralPath $plugin).Replace('    if capture_ui and launch_frames>72', "    exercise_environment()`n    if false and launch_frames>72")
Set-Content -LiteralPath $plugin -Value ($code+"`n"+$test)
Write-Host $dir
$sdkDir="$PWD\.build\godot48-standard"
$exe=Join-Path $sdkDir 'Godot_v4.8-stable_win64_console.exe'
$exe=$exe.Replace('_console.exe','.exe')
$folder="$dir\.build\godot-bridge"
$process=Start-Process -FilePath $exe -WindowStyle Hidden -PassThru -ArgumentList @('--editor','--path',"`"$dir/godot`"",'--audio-driver','Dummy','--windowed','--resolution','1710x982','--max-fps','40','--quit-after','10000','--log-file',"`"$folder/visual.log`"",'res://worlds/yanov.tscn','--','--gamma-home','--gamma-ui-check','--gamma-environment')
if(!$process.WaitForExit(290000)){throw "Editor verification timed out in $dir"}
$log=Get-Content -LiteralPath "$folder/visual.log" -Raw
if($process.ExitCode -or $log -match 'ERROR:|SCRIPT ERROR' -or $log -notmatch 'ENVIRONMENT UI OK' -or $log -notmatch 'SCRIPT EDIT \+ SAVE OK'){
    throw $log.Substring([Math]::Max(0,$log.Length-1300))
}
foreach($name in 'studio','fog','particles','script'){
    $label=@{studio='Environment';fog='Fog';particles='Particles';script='Script'}[$name]
    Copy-Item -LiteralPath "$folder/$name.png" -Destination "out/Gamma-Ray-$label.png"
}
Write-Host $log
} finally {Pop-Location}
