#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$GamePath,
    [switch]$NewGame,
    [switch]$PrepareOnly,
    [switch]$CreateShortcut,
    [switch]$Smoke
)
$ErrorActionPreference='Stop'
if($CreateShortcut -and ($Smoke -or $PrepareOnly)){throw 'Choose either shortcut creation or a test run'}
$root=Split-Path $PSScriptRoot
$data="$root\Advanced-X-Ray\Game\CallOfPripyat"
$bin="$root\.build\axr\OutputDirectory\Binaries\Release"
$work="$root\.build\cop"
if(!$GamePath -and (Test-Path "$work\resources")){
    $mount=Get-Item -LiteralPath "$work\resources"
    if($mount.LinkType -eq 'Junction'){$GamePath=Split-Path $mount.LinkTarget}
}
if(!$GamePath){throw 'Use -GamePath with the folder of Call of Pripyat 1.6.02 for the first run'}
$game=(Get-Item -LiteralPath $GamePath).FullName
$exe=Join-Path $bin 'AdvancedXRay.exe'
if(Get-Process -Name AdvancedXRay -ErrorAction SilentlyContinue | Where-Object Path -EQ $exe){
    throw 'Gamma-Ray is already running from this build directory'
}
$version=(Get-Item -LiteralPath "$game\bin\xrEngine.exe").VersionInfo.FileVersion
if($version -notmatch '^1\.6\.0?2\b'){throw "Expected original Call of Pripyat 1.6.02, found $version"}
foreach($asset in 'resources\configs.db','resources\resources.db0','levels\levels.db0','patches\xpatch_02.db'){
    if(!(Test-Path -LiteralPath "$game\$asset" -PathType Leaf)){throw "Missing game data $asset"}
}
$null=New-Item -ItemType Directory -Path "$work\mfs_userdata\logs" -Force
# Only mount the archive directories. All writes use the project's private data root.
foreach($dir in 'levels','localization','resources','patches','mp','gamedata'){
    $src=if($dir -eq 'gamedata'){"$data\gamedata"}else{"$game\$dir"}
    if($dir -eq 'mp' -and !(Test-Path -LiteralPath $src)){continue}
    $dst=Join-Path $work $dir
    if(Test-Path -LiteralPath $dst){
        $item=Get-Item -LiteralPath $dst
        if($item.LinkType -ne 'Junction' -or $item.LinkTarget -ne $src){
            throw "Existing path $dst does not point at $src"
        }
    } else {
        $null=New-Item -ItemType Junction -Path $dst -Target $src
    }
}
Copy-Item -LiteralPath "$data\fsgame.ltx" -Destination "$work\fsgame.ltx"
$cfg=if($Smoke){'gamma-smoke.ltx'}else{'user.ltx'}
if($Smoke -or !(Test-Path "$work\mfs_userdata\$cfg")){
    @('renderer renderer_r4','rs_fullscreen off','vid_mode 1280x720','snd_volume_music 0','snd_volume_eff 0','rs_v_sync off','keypress_on_start 0') |
        Set-Content -Encoding ascii -LiteralPath "$work\mfs_userdata\$cfg"
}
if($PrepareOnly){Write-Host "Prepared $work";return}
foreach($file in 'AdvancedXRay.exe','xrGame.dll','xrRender_R4.dll','xrParticles.dll'){
    if(!(Test-Path -LiteralPath "$bin\$file")){throw "Build $file first"}
}
$arguments="-ltx $cfg -gamma_trace -nosound -noprefetch"
if($Smoke){$arguments+=' -i -gamma_smoke'}
if($NewGame -or $Smoke){$arguments+=' -nogameintro'}else{$arguments+=' -nointro'}
if($NewGame -or $Smoke){$arguments+=' -start server(all/single/alife/new) client(localhost)'}
if($CreateShortcut){
    $null=New-Item -ItemType Directory -Path "$root\out" -Force
    $name=if($NewGame){'Gamma-Ray - Zaton'}else{'Gamma-Ray'}
    $path="$root\out\$name.lnk"
    $shell=New-Object -ComObject WScript.Shell
    $link=$shell.CreateShortcut($path)
    $link.TargetPath=$exe
    $link.Arguments=$arguments
    $link.WorkingDirectory=$work
    $link.IconLocation="$root\branding\gamma-ray.ico,0"
    $link.Description='Gamma-Ray x64 / DX11'
    $link.Save()
    $check=$shell.CreateShortcut($path)
    if($check.TargetPath -ne $exe -or $check.WorkingDirectory -ne $work -or $check.Arguments -ne $arguments){
        throw "Unexpected shortcut properties in $path"
    }
    Write-Host "Ready: $path"
    return
}
if($Smoke){
    $started=[datetime]::UtcNow
    $process=Start-Process -FilePath $exe -WorkingDirectory $work -ArgumentList $arguments -WindowStyle Hidden -PassThru
} else {
    $process=Start-Process -FilePath $exe -WorkingDirectory $work -ArgumentList $arguments -PassThru
}
Write-Host "Gamma-Ray PID $($process.Id). Logs in $work\mfs_userdata\logs"
Write-Host "Frame trace $work\gamma-frames.csv"
if($Smoke){
    while(!$process.WaitForExit(1500)){
        $process.Refresh()
        if($process.MainWindowTitle -match 'Fatal error|BugTrap' -or ([datetime]::UtcNow-$started).TotalSeconds -gt 300){
            $reason=if($process.MainWindowTitle -match 'Fatal error|BugTrap'){'engine error'}else{'timeout'}
            if(!$process.HasExited){$process.Kill()}
            throw "Zaton smoke test failed ($reason). Check $work\mfs_userdata\logs"
        }
    }
    if($process.ExitCode -ne 0){throw "Engine exit code $($process.ExitCode)"}
    $trace=Get-Item -LiteralPath "$work\gamma-frames.csv"
    if($trace.LastWriteTimeUtc -lt $started){throw 'No fresh trace'}
    $frames=@(Import-Csv $trace.FullName | Where-Object {
        $_.world.TrimEnd('\','/') -eq 'zaton' -and $_.renderer -eq '4' -and
        $_.paused -eq '0' -and [int]$_.objects -gt 0 -and [long]$_.frame_us -gt 0
    })
    if($frames.Count -lt 120){throw "Expected 120 active Zaton frames on R4, got $($frames.Count)"}
    for($i=1;$i -lt $frames.Count;$i++){
        if([long]$frames[$i].tick -le [long]$frames[$i-1].tick){throw 'Non-monotonic frame number'}
    }
    Write-Host "Zaton smoke test passed. $($frames.Count) active R4 frames, $($frames[-1].objects) client objects on last frame."
}
