#requires -Version 7.0
param([ValidateRange(1,8)][int]$Count=2,[string]$Exe)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Exe){$Exe="$root/.build/gre-source/bin/godot.windows.editor.x86_64.exe"}
for($i=0;$i -lt $Count;$i++){
    $lab="$root/.build/cold-gre-"+[guid]::NewGuid().ToString('N').Substring(0,8)
    Write-Host $lab
    $null=New-Item -ItemType Directory "$lab/project/addons" -Force
    Copy-Item -LiteralPath "$root/sdk/addons/gamma_core" -Destination "$lab/project/addons" -Recurse
    'config_version=5' | Set-Content "$lab/project/project.godot" -Encoding ascii
    $null=New-Item -ItemType File "$lab/_sc_"
    Copy-Item -LiteralPath $Exe -Destination "$lab/Editor.exe"
    $process=Start-Process -FilePath "$lab/Editor.exe" -WindowStyle Hidden -WorkingDirectory "$lab/project" -PassThru -ArgumentList ('--headless --audio-driver Dummy --log-file "'+$lab+'/import.log" --import')
    if(!$process.WaitForExit(90000)){$process.Kill();throw "Import timeout at $lab"}
    if($process.ExitCode -or !(Test-Path "$lab/project/.godot/global_script_class_cache.cfg") -or
        !(Test-Path "$lab/import.log") -or (Select-String -LiteralPath "$lab/import.log" -Pattern 'ERROR:')){
        throw "Cold import failed at $lab ($($process.ExitCode))"
    }
    Write-Host "Cold import $($i+1) OK"
}
