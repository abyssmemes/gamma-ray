#requires -Version 7.0
[CmdletBinding()]
param([switch]$Export,[string]$Scene,[string]$Blender)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Scene){$Scene="$root\out\Gamma-Watershed.blend"}
$Scene=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Scene)
if(!$Blender){
    $Blender=(Get-Command blender.exe -ErrorAction SilentlyContinue).Source
    if(!$Blender){
        $Blender=Get-ChildItem "$env:ProgramFiles\Blender Foundation\Blender *\blender.exe" |
            Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
    }
}
if(!$Blender){throw 'Specify blender.exe using -Blender'}
$work="$root\.build\terrain"
node "$PSScriptRoot/terrain.mjs" $work
if($LASTEXITCODE){throw 'Terrain compilation failed'}
$argsLine='--background --factory-startup --disable-autoexec --python-exit-code 1 '
if($Export){
    if(!(Test-Path -LiteralPath $Scene -PathType Leaf)){throw "Missing terrain scene $Scene"}
    $argsLine+='"'+$Scene+'" --python tools/terrain-blender.py -- export .build/terrain/candidate.json'
}else{
    if(Test-Path -LiteralPath $Scene){throw 'Scene exists. Use -Export or give a new name with -Scene'}
    $argsLine+='--python tools/terrain-blender.py -- create "'+$Scene+'"'
}
$p=Start-Process -FilePath $Blender -ArgumentList $argsLine -WorkingDirectory $root -WindowStyle Hidden -PassThru -Wait -RedirectStandardOutput "$work/blender.log" -RedirectStandardError "$work/blender-error.log"
Get-Content "$work/blender.log" -Tail 12
if($p.ExitCode){
    Get-Content "$work/blender-error.log" -Tail 10
    throw "Blender exited with $($p.ExitCode)"
}
if($Export){
    node "$PSScriptRoot/terrain.mjs" "$root\.build\cop" "$work/candidate.json"
    if($LASTEXITCODE){throw 'Terrain validation failed'}
    [IO.File]::Move("$work\candidate.json","$work\edited.json",$true)
}
