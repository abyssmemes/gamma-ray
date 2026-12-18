#requires -Version 7.0
param([switch]$RayTracing,[string]$ShaderCache)
Push-Location (Split-Path $PSScriptRoot)
try{
$ErrorActionPreference='Stop'
$root=$PWD.Path
$dir=(Join-Path $root (".build/g0-window-"+[Guid]::NewGuid().ToString('N').Substring(0,8)))
$null=New-Item -ItemType Directory -Path "$dir/godot","$dir/worlds","$dir/.build/godot-bridge" -Force
Copy-Item -LiteralPath godot/addons,godot/ai,godot/worlds,godot/project.godot,godot/branding,godot/native -Destination "$dir/godot" -Recurse
Copy-Item -LiteralPath worlds/yanov.route -Destination "$dir/worlds"
foreach($name in 'environment','placements'){
    $script="$dir/godot/addons/gamma_ray/$name.gd"
    $source=(Get-Content -LiteralPath $script -Raw).Replace('res://../out/Gamma-Ray-Marsh/','res://../../../out/Gamma-Ray-Marsh/')
    Set-Content -LiteralPath $script -Value $source
}
$plugin="$dir/godot/addons/gamma_ray/plugin.gd"
$code=(Get-Content -Raw -LiteralPath $plugin).Replace('    if capture_ui and launch_frames>72', "    check_viewport()`n    if false and launch_frames>72")
Set-Content -LiteralPath $plugin -Value ($code+"`n"+(Get-Content -Raw -LiteralPath tools/godot-mcp/viewport-test.gd))
Write-Host $dir
$exe=Join-Path $root '.build/gre-source/bin/godot.windows.editor.x86_64.exe'
$folder="$dir\.build\godot-bridge"
if($ShaderCache){
    $null=New-Item -ItemType Directory -Force -Path "$folder/horizon/shader-cache"
    Get-ChildItem -LiteralPath $ShaderCache -File -Filter *.dxbc |Copy-Item -Destination "$folder/horizon/shader-cache"
}
# Match the viewport's cold shader compilation window on a first DXR launch.
$frameLimit='10400'
$arguments=@('--editor','--path',"`"$dir/godot`"",'--audio-driver','Dummy','--windowed','--resolution','1730x980','--max-fps','40','--quit-after',$frameLimit,'--log-file',"`"$folder/visual.log`"",'res://worlds/yanov.tscn','--','--gamma-home','--gamma-ui-check','--gamma-3d')
if($RayTracing){$arguments+='--viewport-ray-test'}
$process=Start-Process -FilePath $exe -WindowStyle Hidden -PassThru -ArgumentList $arguments
$timeout=270000
$null=$process.WaitForExit($timeout)
Write-Host $process.HasExited $process.ExitCode
Get-Content "$folder/visual.log" -Tail 10
$content=Get-Content -LiteralPath "$folder/visual.log" -Raw
if(!$process.HasExited -or $process.ExitCode -or $content -match 'ERROR:' -or $content -notmatch 'VIEWPORT OK'){throw 'Viewport verification failed'}
$report=Get-Content -Raw -LiteralPath "$folder/horizon/viewport-$($process.Id)/render.json" | ConvertFrom-Json
if($report.width -ne 1280 -or $report.height -ne 720){throw 'Invalid viewport size'}
if($RayTracing){
    $report|Select-Object backend,traced,reflections,gi,fog|Format-List
    if($report.backend -ne 12 -or $report.traced -lt 1 -or $report.reflections -lt 1 -or $report.gi -lt 1 -or $report.fog -lt 1){throw 'Missing viewport ray passes'}
    Copy-Item -LiteralPath "$folder/Horizon-3D.png" -Destination "$root/out/Gamma-Ray-Horizon-3D-DXR.png"
    return
}
foreach($mode in 'Godot','Color','Clay','Horizon-3D','Horizon-Light'){
    Copy-Item -LiteralPath "$folder/$mode.png" -Destination "$root/out/Gamma-Ray-$mode.png"
}
}finally{Pop-Location}
