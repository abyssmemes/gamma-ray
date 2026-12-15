#requires -Version 7.0
[CmdletBinding()]
param([switch]$Export,[string]$Scene,[string]$Blender)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Scene){$Scene="$root\out\Gamma-Bridge.blend"}
$Scene=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Scene)
if(!$Blender){
    $Blender=(Get-Command blender.exe -ErrorAction SilentlyContinue).Source
    if(!$Blender){
        $Blender=Get-ChildItem "$env:ProgramFiles\Blender Foundation\Blender *\blender.exe" |
            Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
    }
}
if(!$Blender){throw 'Specify the path to blender.exe using -Blender'}
$work="$root\.build\bridge"
$null=New-Item -ItemType Directory -Force -Path $work
$argsLine='--background --factory-startup --disable-autoexec --python-exit-code 1 '
if($Export){
    if(!(Test-Path -LiteralPath $Scene -PathType Leaf)){throw "Missing scene $Scene"}
    $argsLine+='"'+$Scene+'" --python tools/export-bridge.py -- .build/cop'
}else{
    if(Test-Path -LiteralPath $Scene){throw 'This scene already exists. Use -Export or specify a new file using -Scene'}
    node "$PSScriptRoot/seam.mjs" "$work/generated" $work
    if($LASTEXITCODE){throw 'Could not generate the bridge'}
    $argsLine+='--python tools/bridge-blender.py -- .build/bridge/Crossing.obj "'+$Scene+'"'
}
$proc=Start-Process -FilePath $Blender -ArgumentList $argsLine -WorkingDirectory $root -WindowStyle Hidden -PassThru -Wait -RedirectStandardOutput "$work/blender.log" -RedirectStandardError "$work/blender-error.log"
Get-Content "$work/blender.log" -Tail 15
if($proc.ExitCode){
    Get-Content "$work/blender-error.log" -Tail 15
    throw "Blender exited with $($proc.ExitCode)"
}
