#requires -Version 7.0
Push-Location (Split-Path $PSScriptRoot)
try{
$ErrorActionPreference='Stop'
$root=$PWD.Path
$dir=(Join-Path $root (".build/g0-window-"+[Guid]::NewGuid().ToString('N').Substring(0,8)))
$null=New-Item -ItemType Directory -Path "$dir/godot","$dir/worlds","$dir/.build/godot-bridge" -Force
Copy-Item -LiteralPath godot/addons,godot/worlds,godot/project.godot,godot/branding,godot/native -Destination "$dir/godot" -Recurse
Copy-Item -LiteralPath worlds/yanov.route -Destination "$dir/worlds"
$plugin="$dir/godot/addons/gamma_ray/plugin.gd"
$code=(Get-Content -Raw -LiteralPath $plugin).Replace('    if capture_ui and launch_frames>72', "    check_scene_switch()`n    if capture_ui and launch_frames>72").Replace('        capture_ui = false','        pass')
Set-Content -LiteralPath $plugin -Value ($code+"`n"+(Get-Content -Raw -LiteralPath tools/godot-mcp/world-test.gd))
Write-Host $dir
$sdkDir="$PWD\.build\godot48-standard"
$exe=Join-Path $sdkDir 'Godot_v4.8-stable_win64_console.exe'
$exe=$exe.Replace('_console.exe','.exe')
$folder="$dir\.build\godot-bridge"
$process=Start-Process -FilePath $exe -WindowStyle Hidden -PassThru -ArgumentList @('--editor','--path',"`"$dir/godot`"",'--audio-driver','Dummy','--windowed','--resolution','1610x960','--max-fps','40','--quit-after','114','--log-file',"`"$folder/visual.log`"",'res://worlds/yanov.tscn','--','--gamma-home','--gamma-ui-check','--gamma-environment')
$null=$process.WaitForExit(95000)
Write-Host $process.HasExited $process.ExitCode


Get-Content "$folder/visual.log" -Tail 5
$content=Get-Content -LiteralPath "$folder/visual.log" -Raw
if(!$process.HasExited -or $process.ExitCode -or $content -match 'ERROR:' -or $content -notmatch 'WORLD VIEW OK' -or $content -notmatch 'MARSH EDIT OK'){throw 'World verification failed'}
}finally{Pop-Location}
