#requires -Version 7.0
[CmdletBinding()]
param([switch]$CoP,[switch]$Scans,[switch]$CreateShortcuts,[switch]$Probe)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
Push-Location $root
try{
    if(Get-Process AdvancedXRay,MSBuild -ErrorAction SilentlyContinue){throw 'Close the current engine session first'}
    $exe=Join-Path $root '.build/axr/OutputDirectory/Binaries/Release/AdvancedXRay.exe'
    if(!(Test-Path -LiteralPath $exe)){throw 'Build the engine first'}
    if($CoP -and !(Test-Path -LiteralPath '.build/cop/fsgame.ltx')){throw 'Mount the classic CoP installation first'}
    $options=@()
    if($Scans){
        node tools/marsh-assets.mjs
        if($LASTEXITCODE){throw 'Marsh CC0 asset preparation failed'}
        $options+='--scans'
    }
    if($CoP){$options+='--cop'}
    $project=node examples/marsh.mjs @options
    if($LASTEXITCODE){throw 'Marsh packing failed'}
    $project=(Resolve-Path -LiteralPath $project).Path
    $scene=Join-Path $project 'scenes/marsh.grm'
    $terrain=Join-Path $project 'terrain/basin.grh'
    $profile=Join-Path $project 'environment.grw'
    $marker=Join-Path $project 'project.gamma.json'
    Write-Host $project
    if($CreateShortcuts){
        ./tools/projects.ps1 -CreateShortcut
        $shell=New-Object -ComObject WScript.Shell
        $label=if($CoP){'Marsh CoP'}else{'Marsh'}
        $link=$shell.CreateShortcut("$root\out\Gamma-Ray - $label.lnk")
        $link.TargetPath=$exe
        $link.Arguments='-gamma_horizon "'+$terrain+'" "'+$scene+'" "'+$profile+'"'
        $link.WorkingDirectory=$project
        $link.IconLocation="$root\branding\gamma-ray.ico"
        $link.Save()
        $link=$shell.CreateShortcut("$root\out\Gamma-Ray - $label SDK.lnk")
        $link.TargetPath="$root\.build\projects\GammaProjects.exe"
        $link.Arguments='"'+$root+'" --inspect "'+$marker+'"'
        $link.WorkingDirectory=$root
        $link.Save()
    }
    if($Probe -or !$CreateShortcuts){
        ./tools/horizon.ps1 -Scene $scene -Terrain $terrain -EnvironmentFile $profile -WeatherProbe:$Probe
    }
}finally{Pop-Location}
