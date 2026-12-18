#requires -Version 7.0
param([string]$Exe,[string]$Mount,[switch]$Compatibility,[switch]$GeometryOnly)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Exe){$Exe="$root/.build/gre-source/bin/godot.windows.editor.x86_64.exe"}
if(!$Mount){$Mount="$root/.build/gre-cop/fsgame.ltx"}
if($GeometryOnly -and $Compatibility){throw "Native geometry requires D3D12"}
if(!$GeometryOnly -and !(Test-Path -LiteralPath $Mount)){throw 'Prepare the local R4 lab mount first'}
$lab="$root/.build/native-r4-"+[guid]::NewGuid().ToString('N').Substring(0,8)
Write-Host $lab
$null=New-Item -ItemType Directory -Force "$lab/addons"
Copy-Item -LiteralPath "$root/sdk/addons/gamma_core" -Destination "$lab/addons" -Recurse
'config_version=5'|Set-Content -LiteralPath "$lab/project.godot" -Encoding ascii
function Invoke-GreNativeStage([string]$stage,[string]$arguments){
    $log="$lab/$stage.log"
    $p=Start-Process -FilePath $Exe -WorkingDirectory $lab -PassThru -WindowStyle Hidden -ArgumentList ('--audio-driver Dummy --log-file "'+$log+'" '+$arguments)
    if(!$p.WaitForExit(150000)){$p.Kill();throw "Timeout in $stage"}
    if($p.ExitCode -or !(Test-Path $log) -or (Select-String -LiteralPath $log -Pattern 'ERROR:')){
        throw "Failed $stage. See $log"
    }
}
Invoke-GreNativeStage 'import' '--headless --import'
$driver=if($Compatibility){'--rendering-method gl_compatibility'}else{'--rendering-method forward_plus --rendering-driver d3d12'}
if($GeometryOnly){
    Invoke-GreNativeStage 'geometry' ($driver+' --resolution 640x360 --max-fps 60 --script "'+$root+'/tools/godot-mcp/gre-geometry-test.gd"')
    if(!(Select-String -LiteralPath "$lab/geometry.log" -Pattern 'NATIVE GEOMETRY true')){throw 'Native geometry test failed'}
    Get-Content -LiteralPath "$lab/geometry.log" -Tail 10
    return
}
Invoke-GreNativeStage 'native-world' ($driver+' --resolution 1280x720 --max-fps 60 --script "'+$root+'/tools/godot-mcp/blueprint-native-test.gd" -- "'+$Mount+'"')
$log="$lab/native-world.log"
if(!(Select-String -LiteralPath $log -Pattern 'NATIVE FRAME RESULT true')){throw 'Native frame did not complete'}
if(!$Compatibility -and (!(Select-String -LiteralPath $log -Pattern 'WINDOW DRIVER d3d12') -or !(Select-String -LiteralPath $log -Pattern 'FP16 TEST READBACK'))){throw 'Missing D3D12 presentation or FP16 readback'}
Get-Content -LiteralPath $log -Tail 16
