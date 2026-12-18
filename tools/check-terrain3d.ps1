#requires -Version 7.0
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try{
    $dir="$PWD/.build/godot-native"
    $exe="$PWD/.build/godot48-standard/Godot_v4.8-stable_win64_console.exe"
    # Terrain3D generates mesh thumbnails using a real rendering device.
    $process=Start-Process -FilePath $exe.Replace('_console.exe','.exe') -WindowStyle Hidden -PassThru -ArgumentList @(
        '--path','sdk','--audio-driver','Dummy','--resolution','800x480','--log-file',"`"$dir/terrain-test.log`"",
        '--script',"`"$PWD/tools/godot-mcp/terrain-test.gd`"",'--quit-after','700','--',"`"$dir/pair.grh`"")
    if(!$process.WaitForExit(45000)){throw 'Terrain3D test timed out'}
    Get-Content "$dir/terrain-test.log" -First 14
    if($process.ExitCode -or (Select-String -Path "$dir/terrain-test.log" -Pattern 'ERROR:') -or !(Select-String -Path "$dir/terrain-test.log" -Pattern 'TERRAIN OK') -or !(Select-String -Path "$dir/terrain-test.log" -Pattern 'LIMBO PATROL OK') -or !(Select-String -Path "$dir/terrain-test.log" -Pattern 'REGION STREAM OK')){throw 'Terrain3D integration failed'}
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    & $env:ComSpec /d /c "call `"$vc`" >nul && cl /nologo /EHsc /std:c++17 /Iengine tools\godot-mcp\terrain-test.cpp /Fo.build\godot-native\terrain-test.obj /Fe.build\godot-native\terrain-test.exe"
    if($LASTEXITCODE){throw 'Terrain test compilation failed'}
    & "$dir/terrain-test.exe" "$dir/pair.grh"
    if($LASTEXITCODE){throw 'Native terrain verification failed'}
}finally{Pop-Location}
