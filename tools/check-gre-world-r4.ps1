#requires -Version 7.0
param([string]$Exe, [string]$Filesystem)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Exe){$Exe="$root/.build/gre-source/bin/godot.windows.editor.x86_64.exe"}
if(!$Filesystem){$Filesystem="$root/.build/gre-cop/fsgame.ltx"}
$Filesystem=(Resolve-Path -LiteralPath $Filesystem).Path
$lab="$root/.build/gre-unified-"+[guid]::NewGuid().ToString('N').Substring(0,8)
Write-Host $lab
$null=New-Item -ItemType Directory -Path "$lab/addons/gamma_core" -Force
"config_version=5`n[physics]`n3d/physics_engine=`"Jolt Physics`"`njolt_physics_3d/queries/enable_ray_cast_face_index=true"|Set-Content "$lab/project.godot"
Copy-Item "$root/sdk/addons/gamma_core/*" "$lab/addons/gamma_core" -Recurse -Force
Copy-Item -LiteralPath "$root/tools/godot-mcp/step-test.gd" -Destination $lab
Copy-Item -LiteralPath "$root/tools/godot-mcp/gre-world-r4-test.gd" -Destination "$lab/test.gd"
function Invoke-GreLab([string]$label,[string]$options){
    $log="$lab/$label.log"
    $p=Start-Process -FilePath $Exe -WorkingDirectory $lab -WindowStyle Hidden -PassThru -ArgumentList ('--audio-driver Dummy --log-file "'+$log+'" --headless --max-fps 60 '+$options)
    if(!$p.WaitForExit(160000)){$p.Kill();throw 'Timeout'}
    Get-Content $log -Tail 15
    Write-Host "Exit $($p.ExitCode)"
    if($p.ExitCode -or (Select-String -Path $log -Pattern 'ERROR:') -or
        ($label -eq 'world-live' -and !(Select-String -Path $log -Pattern 'LIVE WORLD true'))){throw "$label failed $($p.ExitCode)"}
}
Invoke-GreLab 'import' '--import'
Invoke-GreLab 'world-live' ('--script res://test.gd -- "'+$Filesystem+'"')
