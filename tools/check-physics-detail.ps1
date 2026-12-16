#requires -Version 7.0
# Compile just the changed ODE unit, using the staged AXR Release object cache.
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$axr=Join-Path $root '.build/axr'
$ode=Join-Path $axr 'SourcesAXR/3rd party/ode'
$cache=Join-Path $axr 'OutputDirectory/Intermediate/Release/ode'
if(!(Test-Path -LiteralPath "$cache/ode.obj")){ throw 'Requires an existing AXR Release ODE build' }
$build=Join-Path $root '.build/physics-unit'
$null=New-Item -ItemType Directory -Force -Path $build
$vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$envScript=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
Push-Location $build
try{
    node "$root/tools/stage.mjs"
    if($LASTEXITCODE){throw 'AXR staging failed'}
    $other=Get-ChildItem -LiteralPath $cache -Filter *.obj -File | Where-Object Name -ne 'quickstep.obj'
    $other | ForEach-Object {'"'+$_.FullName+'"'} | Set-Content -LiteralPath 'ode-input.rsp' -Encoding ascii
    $flags='/nologo /std:c++17 /O2 /MD /DWIN32 /D_WINDOWS /D_USRDLL /DdSINGLE /DMSVC /DdNODEBUG /D_SECURE_SCL=0'
    $includes='/I"'+$ode+'\include" /I"'+$root+'\engine"'
    $quick='cl '+$flags+' '+$includes+' /DNDEBUG /c "'+$ode+'\ode\src\quickstep.cpp"'
    $linker='link /nologo /dll /out:ode.dll /implib:ode.lib /def:"'+$ode+'\config\msvcdefs.def" @ode-input.rsp quickstep.obj user32.lib'
    $test='cl '+$flags+' '+$includes+' /EHsc /UNDEBUG "'+$root+'\tools\check-physics-detail.cpp" ode.lib'
    & $env:ComSpec /d /c ('call "'+$envScript+'" >nul && '+$quick+' && '+$linker+' && '+$test)
    if($LASTEXITCODE){throw 'Physics detail build failed'}
    ./check-physics-detail.exe
    if($LASTEXITCODE){throw "Solver test failed ($LASTEXITCODE)"}
}finally{Pop-Location}
