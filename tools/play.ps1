#requires -Version 7.0
[CmdletBinding()]
param(
    [string]$GamePath,
    [switch]$NewGame,
    [switch]$PrepareOnly,
    [switch]$CreateShortcut,
    [switch]$Road,
    [switch]$Seam,
    [switch]$Terrain,
    [switch]$Jupiter,
    [switch]$Atlas,
    [switch]$Unified,
    [switch]$HorizonR4,
    [switch]$Movie,
    [switch]$ZoneTour,
    [switch]$ZoneTiming,
    [ValidateSet('Minimum','Low','Default','High','Extreme')][string]$Preset,
    [ValidateSet(720,1080,1440)][int]$Height=720,
    [switch]$TrailCheck,
    [switch]$ThroughCheck,
    [switch]$DoorSurvey,
    [switch]$GroveSurvey,
    [switch]$GroveDrive,
    [switch]$GroveTurn,
    [switch]$LocalPacks,
    [switch]$GunslingerAssets,
    [switch]$GroveDay,
    [switch]$CpuGroves,
    [switch]$X8Stairs,
    [switch]$StairCheck,
    [switch]$ThroughMovie,
    [switch]$JupiterCheck,
    [switch]$TrailMovie,
    [switch]$Yanov,
    [switch]$Population,
    [switch]$GodotRules,
    [switch]$GodotCheck,
    [switch]$GodotFrame,
    [switch]$ZoneIndex,
    [switch]$NavCheck,
    [switch]$LowScratch,
    [ValidateRange(1,30)][int]$NavCycles,
    [switch]$TrimHeap,
    [switch]$HeapOwners,
    [ValidateRange(0,65535)][int]$HeapTraceBytes=0,
    [ValidateSet('0','1','2','3','4','5','6','7','8','auto')][string]$NavWorkers='0',
    [switch]$CourierCheck,
    [switch]$WorldSave,
    [switch]$WorldResume,
    [switch]$WorldReturn,
    [switch]$WorldReject,
    [switch]$GateSave,
    [switch]$GateResume,
    [switch]$GateReplay,
    [switch]$StableTiming,
    [switch]$ThreadProbe,
    [switch]$LegacyRelease,
    [switch]$SpawnStacks,
    [switch]$BindCalls,
    [switch]$IndexedSounds,
    [switch]$CheckSounds,
    [ValidateRange(1,1000)][int]$LuaGcStep=40,
    [switch]$ResidentsCheck,
    [switch]$ContactCheck,
    [ValidatePattern('^[a-zA-Z0-9_][a-zA-Z0-9_-]{0,63}$')][string]$LoadSlot,
    [switch]$ResumeJourney,
    [switch]$Reverse,
    [switch]$FromBlender,
    [switch]$Lower,
    [switch]$Capture,
    [switch]$NoGeometryCache,
    [ValidateSet('Left','Right')][string]$Side,
    [string]$StartId,
    [switch]$ReplayPick,
    [switch]$EditorCheck,
    [switch]$Smoke
)
$ErrorActionPreference='Stop'
if($StableTiming -and !$GateReplay){throw '-StableTiming requires -GateReplay'}
if($GateReplay){
    if($PrepareOnly -or $CreateShortcut -or $ThreadProbe){throw 'Run -GateReplay separately'}
    $GateResume=$true
}
if($LowScratch){
    if($ResumeJourney -or $NavCycles -or $ThreadProbe -or $PrepareOnly){throw 'Run -LowScratch separately'}
    $NavCheck=$true
}
if($TrimHeap -and !$NavCycles){throw '-TrimHeap requires -NavCycles'}
if($HeapOwners -and ($NavCycles -lt 2 -or $TrimHeap)){throw 'Use -HeapOwners with -NavCycles 2 or more without -TrimHeap'}
if($HeapTraceBytes -and !$HeapOwners){throw '-HeapTraceBytes requires -HeapOwners'}
if($NavCycles){
    if($ResumeJourney -or $ThreadProbe -or $PrepareOnly){throw 'Run -NavCycles separately from other checks'}
    $NavCheck=$true
    if(!$PSBoundParameters.ContainsKey('NavWorkers')){$NavWorkers='4'}
    if($NavWorkers -in '0','auto'){throw '-NavCycles needs an explicit nonzero worker count'}
}
if($Preset -and !($ZoneTiming -or $ZoneTour -or $Movie)){throw 'Preset requires a tour or timing run'}
if($ZoneTiming){
    if($Movie -or $TrailMovie -or $TrailCheck -or $Capture){throw 'Timing must run without capture or trail controls'}
    $ZoneTour=$true
}
if($GroveTurn){$GroveDrive=$true}
if($GroveDrive){$GroveSurvey=$true;$GroveDay=$true}
if($GroveDay -and !$GroveSurvey){throw 'GroveDay only changes the diagnostic survey'}
if($GroveSurvey){
    if($StairCheck -or $DoorSurvey -or $ThroughCheck -or $ThroughMovie -or $JupiterCheck -or $TrailCheck -or $TrailMovie -or $ZoneTour -or $Movie -or $ZoneTiming -or $Capture){throw 'Run -GroveSurvey separately'}
    $Smoke=$true
    $Unified=$true
}
if($StairCheck){
    if($DoorSurvey -or $ThroughCheck -or $ThroughMovie -or $JupiterCheck -or $TrailCheck -or $TrailMovie -or $ZoneTour -or $Movie -or $ZoneTiming -or $Capture){throw 'Run -StairCheck separately'}
    $X8Stairs=$true
    $Smoke=$true
}
if($X8Stairs){
    if($DoorSurvey){throw 'Survey the original landing before enabling stairs'}
    $Unified=$true
}
if($DoorSurvey){
    if($ThroughCheck -or $ThroughMovie -or $JupiterCheck -or $TrailCheck -or $TrailMovie -or $ZoneTour -or $Movie -or $ZoneTiming -or $Capture){throw 'Run -DoorSurvey separately'}
    $Unified=$true
    $Smoke=$true
}
if($ThroughMovie){$ThroughCheck=$true}
if($ThroughCheck -or $JupiterCheck){
    if($ZoneTour -or $Movie -or $TrailMovie -or $Capture -or $Reverse -or ($ThroughCheck -and $JupiterCheck)){throw 'Run the continuous route separately'}
    $TrailCheck=$true
    if($ThroughMovie){$Capture=$true}
}
if($TrailMovie){$TrailCheck=$true;$Capture=$true}
if($TrailCheck){$Unified=$true;$Smoke=$true}
if($Movie){$ZoneTour=$true}
if($ZoneTour){$Unified=$true;$Smoke=$true;$Capture=!$ZoneTiming}
$profileDisplay=($GunslingerAssets -or $LocalPacks) -and $PSBoundParameters.ContainsKey('Height')
if($PSBoundParameters.ContainsKey('Height') -and !$Smoke -and !$profileDisplay){throw 'Height requires a diagnostic session or a local visual profile'}
if($Unified){$Yanov=$true}
if($GodotFrame){$GodotCheck=$true}
if($GodotCheck){
    if($NavCheck -or $ZoneTour -or $Unified -or $WorldRuns -or $CourierCheck -or $Capture -or $LoadSlot -or $CreateShortcut){throw 'Run -GodotCheck separately'}
    $GodotRules=$true
    $Smoke=$true
}
if($GodotRules){$Population=$true}
if($Population){$Yanov=$true}
if($ZoneIndex){$Atlas=$true}
if(!$ThreadProbe -and !$Yanov -and $PSBoundParameters.ContainsKey('LuaGcStep')){throw '-LuaGcStep requires -Yanov or -ThreadProbe'}
if($LegacyRelease -and !$ThreadProbe){throw '-LegacyRelease requires -ThreadProbe'}
if($SpawnStacks -and !$ThreadProbe){throw '-SpawnStacks requires -ThreadProbe'}
if($BindCalls -and (!$ThreadProbe -or $SpawnStacks)){throw 'Run -BindCalls with -ThreadProbe separately from -SpawnStacks'}
if(($IndexedSounds -or $CheckSounds) -and (!$ThreadProbe -or ($IndexedSounds -and $CheckSounds))){throw 'Choose one sound lookup diagnostic with -ThreadProbe'}
if($ThreadProbe){
    if($Capture){throw 'Run -ThreadProbe without screenshots'}
    $Yanov=$true
    $Reverse=$true
    $Smoke=$true
}
if($Jupiter){$Terrain=$true}
if($ResumeJourney){$NavCheck=$true}
$worldRuns=@($WorldSave,$WorldResume,$WorldReturn,$WorldReject,$ResidentsCheck,$ContactCheck,$GateSave,$GateResume).Where({$_.IsPresent}).Count
if($LoadSlot -and (!$Yanov -or $worldRuns -or $Smoke -or $NewGame -or $CourierCheck -or $NavCheck -or $CreateShortcut)){
    throw 'Use -Yanov -LoadSlot name without other tests or -NewGame'
}
if($worldRuns){
    if($worldRuns -gt 1 -or $NavCheck -or $CourierCheck -or $Reverse -or ($Capture -and !($ResidentsCheck -or $ContactCheck)) -or $CreateShortcut){
        throw 'Run world save and restore separately from other tests'
    }
    $Yanov=$true
    $Smoke=$true
}
if($CourierCheck){
    if($NavCheck -or $Reverse -or $CreateShortcut){throw 'Run -CourierCheck separately from other checks'}
    $Yanov=$true
    $Smoke=$true
}
if($NavCheck){
    if($Capture -or $Reverse -or $CreateShortcut){throw '-NavCheck runs the simulation without camera controls'}
    $Yanov=$true
    $Smoke=$true
}
if($PSBoundParameters.ContainsKey('NavWorkers') -and !($NavCheck -or ($Yanov -and (!$Smoke -or $worldRuns -or $CourierCheck)))){
    throw '-NavWorkers requires a Yanov session with navigation'
}
if($Yanov){$Atlas=$true}
if($Atlas -and ($Terrain -or $Road -or $Seam)){throw 'Choose Atlas or one of the smaller routes'}
if($Atlas){$NewGame=$true}
if(($Seam -and $Road) -or ($Terrain -and ($Seam -or $Road))){throw 'Choose one route'}
if($Reverse -and !(($Terrain -or $Yanov) -and $Smoke)){throw '-Reverse requires -Terrain or -Yanov and -Smoke'}
if($FromBlender -and !($Seam -or $Terrain)){throw '-FromBlender requires -Seam or -Terrain'}
if($Lower -and !$Seam){throw '-Lower requires -Seam'}
if($Capture -and !($Smoke -and ($Seam -or $Terrain -or $Atlas))){throw '-Capture requires a seam, terrain or Atlas smoke test'}
if($NoGeometryCache -and !$Smoke){throw '-NoGeometryCache requires -Smoke'}
if($Side -and !($Smoke -and ($Seam -or $Terrain))){throw '-Side requires a seam or terrain smoke test'}
if($CreateShortcut -and ($Smoke -or $PrepareOnly)){throw 'Choose either shortcut creation or a test run'}
if($StartId -and !$Road){throw '-StartId requires -Road'}
if($ReplayPick -and !($Road -and $Smoke)){throw '-ReplayPick requires -Road -Smoke'}
if($EditorCheck -and !($Road -and $Smoke)){throw '-EditorCheck requires -Road -Smoke'}
$root=Split-Path $PSScriptRoot
$data="$root\Advanced-X-Ray\Game\CallOfPripyat"
$bin="$root\.build\axr\OutputDirectory\Binaries\Release"
$work="$root\.build\cop"
if($Yanov){
    if(!$GamePath -and (Test-Path "$work\resources")){$GamePath=Split-Path (Get-Item "$work\resources").LinkTarget}
    $work="$root\.build\yanov"
}
$surveyRoot="$root\.build\cop"
$runtimeData="$data\gamedata"
if($GunslingerAssets){$LocalPacks=$true}
if($LocalPacks){
    if(!$Yanov){throw 'Use -LocalPacks with a Yanov or unified run'}
    $surveyRoot="$root\.build\local-packs\profile"
    $runtimeData="$surveyRoot\gamedata"
    if(!(Test-Path "$surveyRoot\manifest.json")){throw 'Prepare the optional local content profile first'}
    $work="$root\.build\yanov-packs"
}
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
    $src=if($dir -eq 'gamedata'){$runtimeData}else{"$game\$dir"}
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
if($GunslingerAssets){
    $library="$root\.build\local-packs\guns"
    $files=Get-Content -Raw -LiteralPath "$library-manifest.json" | ConvertFrom-Json
    $archives=Get-ChildItem -LiteralPath $library -Force
    if($files.Count -ne 22 -or $archives.Count -ne 22){throw 'Incomplete Gunslinger visual archives'}
    foreach($archive in $archives){
        if($archive.LinkType -or $archive.PSIsContainer -or $archive.Name -notmatch '^guns_data_(camanims|hands|meshes(_[a-z]+)?|textures_(common|wpn_[a-z_0-9]+))\.db$' -or
            $archive.Length -ne ($files | Where-Object name -EQ $archive.Name).size){throw "Unexpected archive $archive"}
    }
    $link="$work\gamma_visual"
    if(!(Test-Path -LiteralPath $link)){$null=New-Item -ItemType Junction -Path $link -Target $library}
    if((Get-Item -LiteralPath $link).LinkTarget -ne $library){throw 'Unexpected visual archive mount'}
    $lines=Get-Content -LiteralPath "$data\fsgame.ltx"
    $lines | ForEach-Object {
        if($_ -match '^\$game_data\$\s*='){'$arch_dir_gamma$ = false| false| $fs_root$| gamma_visual\'}
        $_
    } | Set-Content -LiteralPath "$work\gamma-visual.ltx" -Encoding ascii
}
if($GodotRules){
    $bridge="$root/.build/godot-bridge"
    if(!(Test-Path -LiteralPath "$bridge/yanov.json")){throw 'Export the route and patrol graph with Gamma-Ray Editor first'}
    $manifest=Get-Content -Raw -LiteralPath "$bridge/yanov.json" | ConvertFrom-Json
    $godotWeather=$manifest.PSObject.Properties.Name -contains 'weather' -and !!$manifest.weather
    if($godotWeather){
        Copy-Item -LiteralPath "$bridge/gamma-weather.grw" -Destination $work
        if((Get-FileHash "$work/gamma-weather.grw").Hash -ne $manifest.weather){throw 'Weather profile does not match the exported scene'}
    }
    Copy-Item -LiteralPath "$bridge/gamma-patrol.grbp","$bridge/yanov.route" -Destination $work
    if($manifest.version -ne 1 -or (Get-FileHash "$work/gamma-patrol.grbp").Hash -ne $manifest.rules -or (Get-FileHash "$work/yanov.route").Hash -ne $manifest.route){
        throw 'Route and patrol rules do not match the export manifest. Export again.'
    }
}
elseif($Yanov){Copy-Item -LiteralPath "$root/worlds/yanov.route" -Destination "$work/yanov.route"}
if($Unified){
    node "$root/tools/zone-build.mjs" "$surveyRoot/gamma-regions.csv" "$work/gamma-zones.gru"
    if($LASTEXITCODE){throw 'Run -ZoneIndex -Smoke first or inspect the survey'}
}
if($X8Stairs){
    node "$root/tools/zone-stairs.mjs" "$work/gamma-zones.gru" "$work/gamma-door-samples.csv" "$work/gamma-stairs.grs"
    if($LASTEXITCODE){throw 'Run -DoorSurvey first or inspect the landing samples'}
}
$cfg=if($Smoke){'gamma-smoke.ltx'}elseif($profileDisplay){"gamma-local-$Height.ltx"}else{'user.ltx'}
if($Smoke -or !(Test-Path "$work\mfs_userdata\$cfg")){
    $display=@('renderer renderer_r4')
    if($Preset){$display+="_preset $Preset"}
    $display+@('rs_fullscreen off',"vid_mode $([int]($Height*16/9))x$Height",'snd_volume_music 0','snd_volume_eff 0','rs_v_sync off','keypress_on_start 0') |
        Set-Content -Encoding ascii -LiteralPath "$work\mfs_userdata\$cfg"
}
if($Terrain){
    $NewGame=$true
    $terrainPrefix=if($FromBlender){"$work/gamma-sculpt-"}else{"$work/gamma-land-"}
    $terrainOptions=@($work)
    if($FromBlender){$terrainOptions+="$root/.build/terrain/edited.json"}
    node "$PSScriptRoot/terrain.mjs" @terrainOptions
    if($LASTEXITCODE){throw 'Terrain compilation failed'}
}
if($Seam){
    $NewGame=$true
    node "$PSScriptRoot/seam.mjs" $work "$root/.build/bridge"
    if($LASTEXITCODE){throw 'Bridge generation failed'}
    if($FromBlender){
        foreach($i in 0..2){
            if(!(Test-Path "$work/gamma-custom-$i.grp")){throw 'Export the scene first with tools/bridge.ps1 -Export'}
        }
    }
}
if($Road){
    $NewGame=$true
    $catalog=if($Smoke){'gamma-road-test.grc'}else{'gamma-road.grc'}
    $scenePath="$root/worlds/road.json"
    if($EditorCheck){$scenePath="$root/.build/editor-test/road.json"}
    elseif(!$Smoke -and (Test-Path -LiteralPath "$work/road.json")){$scenePath="$work/road.json"}
    $options=@($scenePath,"$work/$catalog")
    if($StartId){$options+=$StartId}
    node "$PSScriptRoot/road.mjs" @options
    if($LASTEXITCODE){throw 'Road compilation failed'}
    if($EditorCheck -and !$StartId -and !$ReplayPick){
        $edited="$root/.build/editor-test"
        $chosen=(Get-Content -Raw -LiteralPath "$edited/gamma-road.start").Trim()
        if((Get-FileHash "$edited/gamma-road.grc").Hash -ne (Get-FileHash "$work/$catalog").Hash){
            throw 'Editor export differs from the recompiled road'
        }
        if($chosen -ne ((Get-Content "$work/$catalog" -First 1) -split ' ')[4]){
            throw 'Editor start differs from catalog'
        }
    }
}
if($PrepareOnly){Write-Host "Prepared $work";return}
foreach($file in 'AdvancedXRay.exe','xrGame.dll','xrRender_R4.dll','xrParticles.dll'){
    if(!(Test-Path -LiteralPath "$bin\$file")){throw "Build $file first"}
}
$arguments="-ltx $cfg -gamma_trace -nosound -noprefetch"
if($Road){$arguments+=' -gamma_road'}
if($Seam){$arguments+=' -gamma_seam'}
if($Terrain){$arguments+=' -gamma_land'}
if($Jupiter){$arguments+=' -gamma_link'}
if($GunslingerAssets){$arguments+=' -gamma_guns_assets -fsltx gamma-visual.ltx'}
if($Atlas){$arguments+=' -gamma_atlas'}
if($Unified){$arguments+=' -gamma_unified'}
if($HorizonR4){$arguments+=' -gamma_scatter'}
if($Movie){$arguments+=' -gamma_movie'}
if($TrailMovie){$arguments+=' -gamma_trail_film'}
if($X8Stairs){$arguments+=' -gamma_stairs'}
if($GroveTurn){$arguments+=' -gamma_grove_turn'}
if($GroveDrive){$arguments+=' -gamma_grove_drive'}
if($GroveDay){$arguments+=' -gamma_grove_day'}
if($CpuGroves){$arguments+=' -gamma_cpu_groves'}
if($GroveSurvey){$arguments+=' -gamma_zone_tour -gamma_grove_survey -ss_jpg'}
if($StairCheck){$arguments+=' -gamma_zone_tour -gamma_stair_check -ss_jpg'}
if($DoorSurvey){$arguments+=' -gamma_zone_tour -gamma_door_survey'}
if($ThroughMovie){$arguments+=' -gamma_through_movie'}
if($ThroughCheck -or $JupiterCheck){$arguments+=' -gamma_through'}
if($JupiterCheck){$arguments+=' -gamma_jupiter_check'}
if($TrailCheck){$arguments+=' -gamma_zone_tour -gamma_trail_check'}
if($ZoneTour){$arguments+=' -gamma_zone_tour'}
if($ZoneTiming){$arguments+=' -gamma_zone_timing'}
if($Yanov){$arguments+=' -gamma_yanov'}
if($Population){$arguments+=' -gamma_population'}
if($GodotRules){
    $arguments+=' -gamma_godot_rules'
    if($godotWeather){$arguments+=' -gamma_godot_weather'}
}
if($GodotCheck){$arguments+=' -gamma_godot_check'}
if($ZoneIndex){$arguments+=' -gamma_zone_index'}
if($ThreadProbe){$arguments+=' -gamma_threads'}
if($LegacyRelease){$arguments+=' -gamma_legacy_release'}
if($SpawnStacks){$arguments+=' -gamma_spawn_stacks'}
if($BindCalls){$arguments+=' -gamma_bind_calls'}
if($IndexedSounds){$arguments+=' -gamma_index_sounds'}
if($CheckSounds){$arguments+=' -gamma_check_sounds'}
if($PSBoundParameters.ContainsKey('LuaGcStep')){$arguments+=" -gamma_gcstep $LuaGcStep"}
if($NavCheck){$arguments+=' -gamma_nav'}
if($LowScratch){$arguments+=' -gamma_low_scratch'}
if($PSBoundParameters.ContainsKey('NavWorkers') -or $NavCycles){$arguments+=" -gamma_workers $($NavWorkers.ToLowerInvariant())"}
if($NavCycles){$arguments+=" -gamma_cycles $NavCycles"}
if($TrimHeap){$arguments+=' -gamma_trim_heap'}
if($HeapOwners){$arguments+=' -gamma_owners'}
if($HeapTraceBytes){$arguments+=" -gamma_trace_bytes $HeapTraceBytes"}
if($CourierCheck){$arguments+=' -gamma_body'}
if($WorldSave){$arguments+=' -gamma_world_save'}
if($GateSave){$arguments+=' -gamma_gate_save'}
if($GateResume){$arguments+=' -gamma_gate_resume'}
if($GateReplay){$arguments+=' -gamma_replay_world'}
if($StableTiming){$arguments+=' -gamma_stable_timing'}
if($WorldResume){$arguments+=' -gamma_world_resume'}
if($WorldReturn){$arguments+=' -gamma_world_return'}
if($WorldReject){$arguments+=' -gamma_stale_save'}
if($ResidentsCheck){$arguments+=' -gamma_world_residents'}
if($ContactCheck){$arguments+=' -gamma_world_contact'}
if($ResumeJourney){$arguments+=' -gamma_resume_journey'}
if($Reverse){$arguments+=' -gamma_reverse'}
if($FromBlender){$arguments+=' -gamma_custom'}
if($Lower){$arguments+=' -gamma_lower'}
if($Capture -or $GodotFrame){$arguments+=' -gamma_capture -ss_jpg'}
if($NoGeometryCache){$arguments+=' -no_cdb_cache'}
if($Side){$arguments+=' -gamma_'+$Side.ToLowerInvariant()}
if($Road -and $StartId -and !$Smoke){$arguments+=' -gamma_catalog_start'}
if($ReplayPick){$arguments+=' -gamma_replay_pick'}
if($Smoke){$arguments+=' -i -gamma_smoke'}
if($NewGame -or $Smoke){$arguments+=' -nogameintro'}else{$arguments+=' -nointro'}
if($WorldResume -or $WorldReturn -or $WorldReject -or $ResidentsCheck -or $ContactCheck -or $GateResume -or $LoadSlot){
    $slotName=if($LoadSlot){$LoadSlot}elseif($GateResume){'gamma_gate_check'}elseif($WorldReturn -or $ResidentsCheck -or $ContactCheck){'gamma_station_check'}else{'gamma_pass_check'}
    $inputSlot="$work/mfs_userdata/savedgames/$slotName.scop"
    if(!(Test-Path -LiteralPath $inputSlot -PathType Leaf)){throw "Missing Yanov slot $slotName"}
    if($WorldReject){
        $priorHash=(Get-FileHash -LiteralPath $inputSlot).Hash
        $probeSlot="$work/mfs_userdata/savedgames/gamma_rejected_check.scop"
        if(Test-Path -LiteralPath $probeSlot){throw 'Rejection test requires an unused gamma_rejected_check slot'}
        $preview=[IO.Path]::ChangeExtension($probeSlot,'dds')
        $previewTime=[IO.File]::GetLastWriteTimeUtc($preview)
    }
    $arguments+=" -start server($slotName/single/alife/load) client(localhost)"
}
elseif($NewGame -or $Smoke){$arguments+=' -start server(all/single/alife/new) client(localhost)'}
if($CreateShortcut){
    $null=New-Item -ItemType Directory -Path "$root\out" -Force
    $name=if($Lower){'Gamma-Ray - Gallery'}elseif($Seam){'Gamma-Ray - Bridge'}elseif($Road){'Gamma-Ray - Crossing'}elseif($NewGame){'Gamma-Ray - Zaton'}else{'Gamma-Ray'}
    if($Terrain){$name='Gamma-Ray - Watershed'}
    if($Jupiter){$name='Gamma-Ray - Zaton to Jupiter'}
    if($Atlas){$name='Gamma-Ray - Atlas'}
    if($Yanov){$name='Gamma-Ray - Yanov Pass'}
    if($Unified){$name='Gamma-Ray - Zone R4'}
    if($LocalPacks){$name+=' - Autumn'}
    if($GunslingerAssets){$name+=' - Gunslinger Assets'}
    if($FromBlender){$name+=' (Blender)'}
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
    $timeout=if($ThroughCheck){600}else{[Math]::Max(300,30*$NavCycles)}
    while(!$process.WaitForExit(1500)){
        $process.Refresh()
        if($process.MainWindowTitle -match 'Fatal error|BugTrap' -or ([datetime]::UtcNow-$started).TotalSeconds -gt $timeout){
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
    if($GodotCheck){
        $log=Get-ChildItem "$work/mfs_userdata/logs" -Filter '*.log' | Sort-Object LastWriteTime -Descending | Select-Object -First 1
        if(!$log -or $log.LastWriteTimeUtc -lt $started){throw 'No new game log'}
        $nodeBin=if($env:GAMMA_NODE_BIN){$env:GAMMA_NODE_BIN}else{(Get-Command node.exe).Source}
        if($godotWeather -and !(Select-String -LiteralPath $log.FullName -SimpleMatch 'Gamma weather: GRW3')){throw 'R4 did not acknowledge the exported weather'}
        $photoArgs=@()
        if($GodotFrame){
            $shots=@(Get-ChildItem "$work/mfs_userdata/screenshots" -File -Filter '*_(zaton).jpg' |
                Where-Object LastWriteTimeUtc -ge $started)
            if($shots.Count -ne 1){throw "Expected one new R4 screenshot, found $($shots.Count)"}
            $photoArgs+= $shots[0].FullName
        }
        & $nodeBin "$PSScriptRoot/verify-godot-patrol.mjs" $log.FullName "$work/gamma-patrol.grbp" "$root/.build/godot-bridge/verification.json" @photoArgs
        if($LASTEXITCODE){throw 'Godot patrol verification failed'}
        return
    }
    if($GroveSurvey){
        $out="$root/.build/zone-tours/groves-$($started.ToString('yyyyMMdd-HHmmss'))"
        $null=New-Item -ItemType Directory -Force $out
        $ids=if($GroveDrive){8500..8739}else{8400..8411}
        foreach($id in $ids){
            $photo=Get-Item "$work/mfs_userdata/screenshots/gr-zone-$id.jpg"
            if($photo.LastWriteTimeUtc -lt $started){throw "No fresh grove frame $id"}
            Copy-Item -LiteralPath $photo.FullName -Destination $out
        }
        $log=Get-ChildItem "$work/mfs_userdata/logs" -Filter '*.log'|Sort-Object LastWriteTime -Descending|Select-Object -First 1
        Copy-Item -LiteralPath $log.FullName -Destination "$out/engine.log"
        $mode=if($CpuGroves){'--cpu'}else{'--gpu'}
        if($LocalPacks){
            $assetArgs=@()
            if($GunslingerAssets){$assetArgs+='--guns'}
            node "$root/tools/verify-zone-packs.mjs" "$out/engine.log" @assetArgs
            if($LASTEXITCODE){throw 'Local pack or texture validation failed'}
        }
        if($GroveDrive){Write-Host "Grove drive $out";return}
        node "$root/tools/verify-groves.mjs" "$out/engine.log" --survey --paging $mode
        if($LASTEXITCODE){throw 'Grove inventory or gate failed'}
        Write-Host "Grove report $out"
        return
    }
    if($StairCheck){
        $trace=Get-Item "$work/gamma-stair-walk.csv"
        if($trace.LastWriteTimeUtc -lt $started){throw 'Missing stair trace'}
        $log=Get-ChildItem "$work/mfs_userdata/logs" -Filter '*.log'|Sort-Object LastWriteTime -Descending|Select-Object -First 1
        if($log.LastWriteTimeUtc -lt $started){throw 'Missing stair log'}
        node "$root/tools/verify-stair.mjs" $trace.FullName $log.FullName
        if($LASTEXITCODE){throw 'Stair verification failed'}
        $out="$root/.build/zone-tours/stairs-$($started.ToString('yyyyMMdd-HHmmss'))"
        $null=New-Item -ItemType Directory -Force $out
        Copy-Item -LiteralPath $log.FullName -Destination "$out/engine.log"
        Copy-Item -LiteralPath $trace.FullName -Destination "$out/walk.csv"
        foreach($id in 8005,8016,8042,8150,8250){
            $photo=Get-Item "$work/mfs_userdata/screenshots/gr-zone-$id.jpg"
            if($photo.LastWriteTimeUtc -lt $started){throw "No fresh stair frame $id"}
            Copy-Item -LiteralPath $photo.FullName -Destination $out
        }
        Write-Host "Stair report $out"
        return
    }
    if($DoorSurvey){
        $survey=Get-Item "$work/gamma-door-samples.csv"
        if($survey.LastWriteTimeUtc -lt $started -or $survey.Length -lt 1000){throw 'Missing threshold survey'}
        Write-Host "Door survey $($survey.FullName)"
        return
    }
    if($ThroughCheck -or $JupiterCheck){
        $log=Get-ChildItem "$work/mfs_userdata/logs" -Filter '*.log'|Sort-Object LastWriteTime -Descending|Select-Object -First 1
        $middle=Get-Item "$work/gamma-transit.csv"
        if($middle.LastWriteTimeUtc -lt $started -or !(Select-String -LiteralPath $log.FullName -SimpleMatch 'Gamma transit: arrived')){throw 'Jupiter transit stalled'}
        if($JupiterCheck){Write-Host 'Jupiter linked';return}
    }
    if($TrailCheck){
        $walk=Get-Item "$work/gamma-crossing.csv"
        if($walk.LastWriteTimeUtc -lt $started){throw 'Missing crossing'}
        $samples=Import-Csv -LiteralPath $walk.FullName
        $samples[-1]|Format-List
        if([int]$samples[-1].row -ne [int]$samples[-1].total -or $samples[-1].package -ne '2'){throw 'Trail stalled before Pripyat'}
        $last=$null
        foreach($entry in $samples){
            if($entry.package -eq '-99'){throw "Missing ground at crossing tick $($entry.tick)"}
            if($last -and ($last.actor -ne $entry.actor -or [Math]::Abs([double]$entry.z-[double]$last.z) -gt 1)){throw 'Unexpected crossing discontinuity'}
            $last=$entry
        }
        $folder="$root/.build/zone-tours/trail-$($started.ToString('yyyyMMdd-HHmmss'))"
        $null=New-Item -ItemType Directory -Path $folder
        Copy-Item -LiteralPath $walk.FullName,$trace.FullName -Destination $folder
        $log=Get-ChildItem "$work/mfs_userdata/logs" -Filter '*.log'|Sort-Object LastWriteTime -Descending|Select-Object -First 1
        Copy-Item -LiteralPath $log.FullName -Destination "$folder/engine.log"
        $mode=if($CpuGroves){'--cpu'}else{'--gpu'}
        node "$root/tools/verify-groves.mjs" "$folder/engine.log" --paging $mode
        if($LASTEXITCODE){throw 'Grove inventory or gate failed'}
        if(!(Select-String -LiteralPath $log.FullName -SimpleMatch 'Gamma crossing: blocked probes 0')){throw 'Obstructed walking lane'}
        if($ThroughCheck){
            foreach($name in 'pass','transit'){
                $file=Get-Item "$work/gamma-$name.csv"
                if($file.LastWriteTimeUtc -lt $started){throw "Stale $name"}
                Copy-Item -LiteralPath $file.FullName -Destination $folder
            }
            $report=node "$PSScriptRoot/verify-through.mjs" $folder
            if($LASTEXITCODE){throw 'Continuous walk failed'}
            Set-Content -LiteralPath "$folder/route.json" -Value $report -Encoding utf8
            Write-Host $report
        }
        if($TrailMovie -or $ThroughMovie){
            $count=(Select-String -LiteralPath $log.FullName -Pattern 'Gamma crossing: movie (\d+) frames').Matches[0].Groups[1].Value -as [int]
            if($count -lt 1900 -or ($ThroughMovie -and ($count -lt 4000 -or $count -ge 9000))){throw "Short or truncated recording $count"}
            $inputPath="$work/mfs_userdata/screenshots"
            for($i=1000;$i -lt 1000+$count;$i++){
                $jpg=Get-Item -LiteralPath ("$inputPath/gr-zone-{0:D4}.jpg" -f $i)
                if($jpg.LastWriteTimeUtc -lt $started){throw "Stale crossing photo $i"}
            }
            & "$root/.build/media/node_modules/@ffmpeg-installer/win32-x64/ffmpeg.exe" -v error -framerate 24 -start_number 1000 -i "$inputPath/gr-zone-%04d.jpg" -frames:v $count -an -c:v libx264 -crf 17 -preset fast -pix_fmt yuv420p -movflags +faststart "$folder/crossing.mp4"
            if($LASTEXITCODE){throw 'Crossing encoding'}
        }
        Write-Host "Trail output $folder"
        return
    }
    if($ZoneTour){
        $log=Get-ChildItem "$work/mfs_userdata/logs" -Filter '*.log'|Sort-Object LastWriteTime -Descending|Select-Object -First 1
        $marks=@(Select-String -LiteralPath $log.FullName -Pattern 'Gamma tour:'|ForEach-Object {$_.Line})
        $marks|Write-Host
        $path="$work/mfs_userdata/screenshots"
        $shots=if($Movie){432}else{6}
        $mode=if($HorizonR4){'horizon'}else{'base'}
        $out="$root/.build/zone-tours/$mode-$($started.ToString('yyyyMMdd-HHmmss'))"
        $null=New-Item -ItemType Directory -Force $out
        Copy-Item -LiteralPath $log.FullName -Destination "$out/engine.log"
        Copy-Item -LiteralPath $trace.FullName -Destination "$out/frames.csv"
        if($ZoneTiming){
            $times=Get-Item "$work/gamma-timing.csv"
            if($times.LastWriteTimeUtc -lt $started){throw 'Stale timing'}
            Copy-Item -LiteralPath $times.FullName -Destination "$out/timing.csv"
        }else{
            foreach($i in 0..($shots-1)){
                $f=Get-Item -LiteralPath ("$path/gr-zone-{0:D4}.jpg" -f $i)
                if($f.LastWriteTimeUtc -lt $started){throw 'Stale tour capture'}
                Copy-Item -LiteralPath $f.FullName -Destination $out
            }
        }
        Copy-Item -LiteralPath "$work/mfs_userdata/$cfg" -Destination "$out/graphics.ltx"
        if($Preset -and !(Select-String -LiteralPath "$out/graphics.ltx" -Pattern "^_preset $Preset\s*$")){throw 'Quality preset mismatch'}
        if($HorizonR4 -and (Select-String -LiteralPath $log.FullName -Pattern 'Gamma shader incompatible|Gamma: near scatter unavailable|Gamma (shadow|geometry): (fallback|read unavailable)')){throw 'Zone renderer fell back, inspect engine.log'}
        Write-Host "Tour output $out"
        if($marks.Count -ne 6){throw 'Incomplete zone tour'}
        for($i=0;$i -lt 6;$i++){
            if($marks[$i] -notmatch 'actor (\d+) zone (\d+) package (-?\d+) expected (-?\d+).*error ([\d.]+)'){throw 'Missing contact'}
            if(!$i){$actor=$Matches[1]}
            if($Matches[1] -ne $actor -or [int]$Matches[2] -ne $i -or $Matches[3] -ne $Matches[4] -or [double]$Matches[5] -gt .65){throw "Contact failed $i"}
        }
        if($ZoneTiming){
            $samples=Import-Csv -LiteralPath "$out/timing.csv"
            if($samples.Count -ne 1440){throw 'Incomplete timing trace'}
            $cpu=@(Select-String -LiteralPath $log.FullName -Pattern 'Gamma CPU zone (\d+): ([.\d]+) ms per frame ([.\d]+) percent')
            $canopy=Select-String -LiteralPath $log.FullName -Pattern 'Gamma canopy cost: (\d+) samples median ([.\d]+) ms p95 ([.\d]+) ms'|Select-Object -Last 1
            $report=foreach($i in 0..5){
                $times=$cpu|Where-Object {[int]$_.Matches[0].Groups[1].Value -eq $i}|Select-Object -Last 1
                $zone=@($samples | Where-Object {[int]$_.zone -eq $i})
                if($zone.Count -ne 240){throw "Missing samples $i"}
                $us=for($k=0;$k -lt $zone.Count;++$k){
                    $entry=$zone[$k]
                    if([int]$entry.height -ne $Height -or [int]$entry.width -ne ($Height*16/9)){throw "Actual resolution $($entry.width)x$($entry.height)"}
                    if([int]$entry.frame -ne ($k+1) -or [int]$entry.us -le 0){throw 'Invalid interval'}
                    [int]$entry.us
                }
                $us=@($us|Sort-Object)
                [pscustomobject]@{
                    Region=@('Zaton','Jupiter','Pripyat','Underpass','X8','Causeway')[$i]
                    Mode="$($entry.width)x$Height"
                    Preset=if($Preset){$Preset}else{'Startup'}
                    FPS=[math]::Round(1e6/($us|Measure-Object -Average).Average,1)
                    P95ms=[math]::Round($us[227]/1000,2)
                    P99ms=[math]::Round($us[237]/1000,2)
                    Over16ms=@($us|Where-Object {$_ -gt 16667}).Count
                    VRAMMiB=if([long]$entry.budget_bytes){[math]::Round([long]$entry.vram_bytes/1MB)}else{$null}
                    CpuMs=if($times){$times.Matches[0].Groups[2].Value}
                    CpuPct=if($times){$times.Matches[0].Groups[3].Value}
                    CanopyMs=if($i -eq 5 -and $canopy){$canopy.Matches[0].Groups[2].Value}
                }
            }
            $report|Export-Csv -LiteralPath "$out/summary.csv" -NoTypeInformation
            $report|Format-Table
        }
        if($Movie){
            & "$root/.build/media/node_modules/@ffmpeg-installer/win32-x64/ffmpeg.exe" -v error -framerate 24 -i "$out/gr-zone-%04d.jpg" -an -c:v libx264 -crf 17 -pix_fmt yuv420p -movflags +faststart "$out/zones.mp4"
            if($LASTEXITCODE){throw 'Tour encoding'}
        }
        return
    }
    if($worldRuns){
        $log=Get-ChildItem "$work/mfs_userdata/logs" -File -Filter '*.log' |
            Where-Object LastWriteTimeUtc -ge $started | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
        if(!$log){throw 'Missing fresh world log'}
        if($GateSave -or $GateResume){
            $gateLog="$work/gamma-gate-save.log"
            if($GateSave){
                $slot=Get-Item -LiteralPath "$work/mfs_userdata/savedgames/gamma_gate_check.scop"
                if(!$slot.Length -or $slot.LastWriteTimeUtc -lt $started){throw 'No fresh gate checkpoint'}
                node "$PSScriptRoot/verify-gates.mjs" $log.FullName
                if(!$LASTEXITCODE){Copy-Item -LiteralPath $log.FullName -Destination $gateLog}
            }else{
                node "$PSScriptRoot/verify-gates.mjs" $gateLog $log.FullName
            }
            if($LASTEXITCODE){throw 'Route access verification failed'}
            if($GateReplay){
                foreach($leaf in 'gamma-replay-route.csv','gamma-replay-world.csv','gamma-replay-objects.csv'){
                    $data=Get-Item -LiteralPath "$work/$leaf"
                    if(!$data.Length -or $data.LastWriteTimeUtc -lt $started){throw "Missing fresh trace $leaf"}
                }
                if(Select-String -Path $log.FullName -SimpleMatch '! Gamma replay:'){throw 'Invalid A-Life trace'}
            }
            return
        }
        if($ResidentsCheck -or $ContactCheck){
            if($ContactCheck){
                $contact=Get-Item "$work/gamma-contact.csv"
                if($contact.LastWriteTimeUtc -lt $started){throw 'Missing fresh contact trace'}
                node "$PSScriptRoot/verify-contact.mjs" $contact.FullName $log.FullName
                if($LASTEXITCODE){throw 'Resident physics contact failed'}
            }else{
                node "$PSScriptRoot/verify-residents.mjs" $log.FullName
                if($LASTEXITCODE){throw 'Resident visibility check failed'}
            }
            if($Capture){
                $shots=@(Get-ChildItem "$work/mfs_userdata/screenshots" -File -Filter '*_(zaton).jpg' |
                    Where-Object LastWriteTimeUtc -ge $started)
                if($shots.Count -ne 1){throw 'Expected one fresh station capture'}
                $imageName=if($ContactCheck){'contact.jpg'}else{'residents.jpg'}
                Copy-Item -LiteralPath $shots[0].FullName -Destination "$work/$imageName"
            }
            return
        }
        if($WorldReject){
            $messages=Get-Content -LiteralPath $log.FullName -Raw
            if($messages -notmatch 'Gamma save: invalid state or route revision' -or
               $messages -notmatch 'Gamma save: no validated world, save skipped' -or
               $messages -notmatch 'Gamma pass: restore rejected' -or $messages -match 'Gamma save: restored' -or
               (Test-Path -LiteralPath $probeSlot) -or (Get-FileHash -LiteralPath $inputSlot).Hash -ne $priorHash -or
               [IO.File]::GetLastWriteTimeUtc($preview) -ne $previewTime){
                throw 'Failed to reject incompatible save safely'
            }
            Write-Host 'Stale route rejected. Source slot and preview unchanged, no invalid slot created.'
            return
        }
        $evidence="$work/gamma-world-save.log"
        $station="$work/gamma-world-station.log"
        if(!$WorldReturn){
            $saved=if($WorldSave){'gamma_pass_check'}else{'gamma_station_check'}
            $slot=Get-Item -LiteralPath "$work/mfs_userdata/savedgames/$saved.scop"
            if($slot.LastWriteTimeUtc -lt $started -or !$slot.Length){throw 'No fresh native save'}
        }
        if($WorldSave){
            node "$PSScriptRoot/verify-world-save.mjs" $log.FullName
            if(!$LASTEXITCODE){Copy-Item -LiteralPath $log.FullName -Destination $evidence}
        }elseif($WorldResume){
            node "$PSScriptRoot/verify-world-save.mjs" $evidence $log.FullName
            if(!$LASTEXITCODE){Copy-Item -LiteralPath $log.FullName -Destination $station}
        }else{
            node "$PSScriptRoot/verify-world-save.mjs" $evidence $station $log.FullName
        }
        if($LASTEXITCODE){throw 'World save verification failed'}
        if($WorldReturn){
            node "$PSScriptRoot/verify-residents.mjs" $station $log.FullName
            if($LASTEXITCODE){throw 'Station residents did not survive the restart'}
        }
    }
    elseif($CourierCheck){
        $log=Get-ChildItem "$work/mfs_userdata/logs" -File -Filter '*.log' |
            Where-Object LastWriteTimeUtc -ge $started | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
        if(!$log){throw 'Missing fresh courier log'}
        node "$PSScriptRoot/verify-courier.mjs" $log.FullName
        if($LASTEXITCODE){throw 'Courier verification failed'}
        if($Capture){
            $out="$root/.build/courier"
            $null=New-Item -ItemType Directory -Force -Path $out
            $shots=@(Get-ChildItem "$work/mfs_userdata/screenshots" -File -Filter '*_(zaton).jpg' |
                Where-Object LastWriteTimeUtc -ge $started | Sort-Object LastWriteTimeUtc)
            if($shots.Count -ne 2){throw "Expected two courier captures, found $($shots.Count)"}
            Copy-Item -LiteralPath $shots[0].FullName -Destination "$out/outbound.jpg"
            Copy-Item -LiteralPath $shots[1].FullName -Destination "$out/return.jpg"
        }
    }
    elseif($NavCheck){
        $journey=Get-Item "$work\gamma-journey.csv"
        $log=Get-ChildItem "$work/mfs_userdata/logs" -File -Filter '*.log' |
            Where-Object LastWriteTimeUtc -ge $started | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
        if(!$log){throw 'Missing fresh navigation log'}
        $search=Select-String -Path $log.FullName -Pattern 'Gamma nav: workers ([0-8]) terminals (\d+) (\d+) search_us (\d+) verified 1$'
        $expectedSearches=[Math]::Max(1,$NavCycles)
        $scratch=@(Select-String -Path $log.FullName -Pattern 'Gamma nav: scratch paired ([01]) peak (\d+) allocations (\d+) frees (\d+) denied (\d+) live 0 held 0$')
        if($scratch.Count -ne $expectedSearches){throw 'Missing scratch allocation report or leaked storage'}
        foreach($row in $scratch){
            $values=$row.Matches[0].Groups
            if($values[3].Value -ne $values[4].Value -or [long]$values[2].Value -le 0 -or
                [int]$values[1].Value -ne [int](!$LowScratch) -or [long]$values[5].Value -ne [int]$LowScratch.IsPresent -or
                ($LowScratch -and [long]$values[2].Value -gt 8MB)){throw 'Invalid search budget or allocation balance'}
        }
        Write-Host $scratch[0].Line
        if(@($search).Count -ne $expectedSearches){
            throw 'Navigation search missing, duplicated or run in the wrong mode'
        }
        foreach($entry in $search){
            if($NavWorkers -ne 'auto' -and $entry.Matches[0].Groups[1].Value -ne $NavWorkers){throw 'Wrong navigation worker count'}
            Write-Host $entry.Line
        }
        if($NavCycles){
            $heapMode=if($TrimHeap){'--trim'}else{'--heap'}
            node "$PSScriptRoot/verify-pool.mjs" $log.FullName $NavCycles "$work/gamma-pool.json" $heapMode --draws --compiler --spatial --indices --scheduler --history --rain --models
            if($LASTEXITCODE){throw 'World worker lifetime verification failed'}
            if($HeapOwners){
                $owners=Get-Item -LiteralPath "$work/gamma-owners.csv"
                if($owners.LastWriteTimeUtc -lt $started -or !$owners.Length -or
                   (Select-String -Path $log.FullName -SimpleMatch '! Gamma heap:')){throw 'Incomplete memory ownership report'}
                node "$PSScriptRoot/verify-owners.mjs" $owners.FullName $NavCycles "$work/gamma-owners.json"
                if($LASTEXITCODE){throw 'Invalid memory ownership report'}
                $callers=Get-Item -LiteralPath "$work/gamma-callers.csv"
                if($callers.LastWriteTimeUtc -lt $started -or !$callers.Length){throw 'Missing current stack report'}
                $filter=Select-String -Path $log.FullName -Pattern 'Gamma allocation filter: bytes (\d+)$'
                if(@($filter).Count -ne 1 -or [int]$filter.Matches[0].Groups[1].Value -ne $HeapTraceBytes){throw 'Wrong allocation size filter'}
                node "$PSScriptRoot/verify-callers.mjs" $work $NavCycles "--bytes=$HeapTraceBytes"
                if($LASTEXITCODE){throw 'Invalid allocation stack report'}
            }
        }
        if($ResumeJourney){
            $status=Select-String -Path $log.FullName -Pattern 'Gamma nav: resumed revision (\d+) initial (\d+) end (\d+) repeated 0$'
            if(!$status -or !(Select-String -Path $log.FullName -SimpleMatch 'Gamma pass: navigation ready')){
                throw 'Could not resume the courier from the previous session'
            }
            $checkpoint=(Get-Content "$work/gamma-journey.sav" -Raw).Trim().Split(' ')
            $pending=(Get-Content "$work/gamma-pending.sav" -Raw).Trim().Split(' ')
            $job=Select-String -Path $log.FullName -Pattern 'Gamma nav: task (\d+) pending (\d+) completed (\d+) replay 1$'
            if(!$job -or $checkpoint[0] -ne 'GRJ3' -or $pending[0] -ne 'GRJ3' -or
                $pending[2] -ne $checkpoint[2] -or $pending[9] -ne '0' -or
                $job.Matches[0].Groups[1].Value -ne $checkpoint[7] -or
                $job.Matches[0].Groups[2].Value -ne $pending[4] -or
                $job.Matches[0].Groups[3].Value -ne $checkpoint[9] -or
                [int]$pending[4]+1 -ne [int]$checkpoint[9]){throw 'Inconsistent delivery replay'}
            Write-Host $job.Line
            $last=(Get-Content $journey.FullName -Tail 1).Split(',')
            $groups=$status.Matches[0].Groups
            if($groups[1].Value -ne $checkpoint[2] -or $groups[2].Value -ne $checkpoint[4] -or $groups[3].Value -ne $last[0]){
                throw 'Checkpoint and resumed journey do not match'
            }
            Write-Host $status.Line
            return
        }
        if($journey.LastWriteTimeUtc -lt $started){throw 'Missing fresh navigation trace'}
        node "$PSScriptRoot/verify-nav.mjs" $journey.FullName $log.FullName
        if($LASTEXITCODE){throw 'Yanov navigation verification failed'}
    }
    elseif($Yanov){
        $pass=Get-Item "$work\gamma-pass.csv"
        $log=Get-ChildItem "$work/mfs_userdata/logs" -File -Filter '*.log' |
            Where-Object LastWriteTimeUtc -ge $started | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
        if(!$log -or $pass.LastWriteTimeUtc -lt $started){throw 'Missing fresh Yanov trace or log'}
        if($Population -and !(Select-String -LiteralPath $log.FullName -SimpleMatch 'Gamma population: route ready')){throw 'Population inactive'}
        $mode=if($Reverse){'Reverse'}else{'Forward'}
        node "$PSScriptRoot/verify-pass.mjs" $pass.FullName $log.FullName $trace.FullName "$work/yanov.route" $mode
        if($LASTEXITCODE){throw 'Yanov walk failed'}
        if($ThreadProbe){
            $profile=Get-Item "$work/gamma-threads.csv"
            if($profile.LastWriteTimeUtc -lt $started){throw 'Missing fresh thread trace'}
            $jobs=Get-Item "$work/gamma-jobs.csv"
            if($jobs.LastWriteTimeUtc -lt $started){throw 'Missing fresh callback trace'}
            $handlers=Get-Item "$work/gamma-main.csv"
            $heap=Get-Item "$work/gamma-lua.csv"
            if($handlers.LastWriteTimeUtc -lt $started -or $heap.LastWriteTimeUtc -lt $started){throw 'Missing fresh main or Lua trace'}
            node "$PSScriptRoot/thread-report.mjs" $profile.FullName $trace.FullName $pass.FullName "$work/thread-report.json" $jobs.FullName $handlers.FullName $heap.FullName $LuaGcStep
            if($LASTEXITCODE){throw 'Incomplete thread or memory trace'}
            if($CheckSounds -or $IndexedSounds){
                $pattern='Gamma sound index: lookups (\d+) hits (\d+) checks (\d+) errors (\d+) collections (\d+) slots (\d+)'
                $audit=@(Select-String -LiteralPath $log.FullName -Pattern $pattern)
                if($audit.Count -ne 1){throw 'Expected exactly one sound collection report'}
                $fields=$audit[0].Matches[0].Groups
                $lookups=[long]$fields[1].Value
                $hits=[long]$fields[2].Value
                $collections=[long]$fields[5].Value
                $slots=[long]$fields[6].Value
                $expectedChecks=if($CheckSounds){$lookups}else{0}
                if($hits -le 0 -or $collections -le 0 -or $hits+$collections -ne $lookups -or
                    [long]$fields[3].Value -ne $expectedChecks -or [long]$fields[4].Value -ne 0 -or
                    $slots*3 -lt $collections*4 -or ($slots -band ($slots-1))){
                    throw "Inconsistent sound collection index. $($audit[0].Line)"
                }
                Write-Host $audit[0].Line
            }
            if($SpawnStacks){
                node "$PSScriptRoot/spawn-stacks.mjs" "$work/thread-report.json" $log.FullName "$work/spawn-stacks.json"
                if($LASTEXITCODE){throw 'Incomplete peak spawn stack profile'}
            }
            if($BindCalls){
                node "$PSScriptRoot/bind-calls.mjs" "$work/thread-report.json" $log.FullName "$work/bind-calls.json"
                if($LASTEXITCODE){throw 'Incomplete Lua dispatch profile'}
            }
        }
        if($Reverse){
            node "$PSScriptRoot/verify-residents.mjs" $log.FullName
            if($LASTEXITCODE){throw 'Yanov resident round trip failed'}
        }
        if($Capture){
            $out="$root/.build/pass"
            $null=New-Item -ItemType Directory -Force -Path $out
            $shots=@(Get-ChildItem "$work/mfs_userdata/screenshots" -File -Filter '*_(zaton).jpg' |
                Where-Object LastWriteTimeUtc -ge $started | Sort-Object LastWriteTimeUtc)
            if($shots.Count -ne 7){throw "Expected seven pass captures, found $($shots.Count)"}
            foreach($i in 0..6){Copy-Item -LiteralPath $shots[$i].FullName -Destination "$out/walk-$i.jpg"}
        }
    }
    elseif($Atlas){
        $walk=Get-Item "$work\gamma-atlas.csv"
        $log=Get-ChildItem "$work/mfs_userdata/logs" -File -Filter '*.log' |
            Where-Object LastWriteTimeUtc -ge $started | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
        if(!$log -or $walk.LastWriteTimeUtc -lt $started){throw 'Missing fresh Atlas trace or log'}
        node "$PSScriptRoot/verify-atlas.mjs" $walk.FullName $log.FullName
        if($LASTEXITCODE){throw 'Atlas verification failed'}
        if($Capture){
            $out="$root/.build/atlas"
            $null=New-Item -ItemType Directory -Force -Path $out
            $shots=@(Get-ChildItem "$work/mfs_userdata/screenshots" -File -Filter '*_(zaton).jpg' |
                Where-Object LastWriteTimeUtc -ge $started | Sort-Object LastWriteTimeUtc)
            if($shots.Count -ne 3){throw "Expected three Atlas captures, found $($shots.Count)"}
            foreach($i in 0..2){Copy-Item -LiteralPath $shots[$i].FullName -Destination "$out/site-$i.jpg"}
        }
    }
    if($Terrain){
        $walk=Get-Item "$work\gamma-land.csv"
        if($walk.LastWriteTimeUtc -lt $started){throw 'No fresh terrain trace'}
        $direction=if($Reverse){'Reverse'}else{'Forward'}
        $angle=if($Side){[cultureinfo]::InvariantCulture.TextInfo.ToTitleCase($Side.ToLowerInvariant())}else{'Straight'}
        $log=Get-ChildItem "$work/mfs_userdata/logs" -File -Filter '*.log' |
            Where-Object LastWriteTimeUtc -ge $started | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
        if(!$log){throw 'Missing terrain load log'}
        $mode=if($Jupiter){'Jupiter'}else{'Watershed'}
        node "$PSScriptRoot/verify-terrain.mjs" $walk.FullName $terrainPrefix $direction $angle $mode $log.FullName
        if($LASTEXITCODE){throw 'Terrain verification failed'}
    }
    if($Seam){
        $walk=Get-Item "$work\gamma-seam.csv"
        if($walk.LastWriteTimeUtc -lt $started){throw 'No fresh seam trace'}
        $layer=if($Lower){'Gallery'}else{'Bridge'}
        $angle=if($Side){(Get-Culture).TextInfo.ToTitleCase($Side.ToLowerInvariant())}else{'Straight'}
        $prefix=if($FromBlender){"$work/gamma-custom-"}else{"$work/gamma-seam-"}
        node "$PSScriptRoot/verify-seam.mjs" $walk.FullName $layer $angle $prefix
        if($LASTEXITCODE){throw 'Seam verification failed'}
    }
    if($Road){
        $walk=Get-Item "$work\gamma-road.csv"
        if($walk.LastWriteTimeUtc -lt $started){throw 'No fresh road trace'}
        $pick=(Get-Content -Raw "$work\gamma-road-test.start").Trim()
        if(!$ReplayPick -and $pick -ne ((Get-Content "$work/$catalog" -First 1) -split ' ')[4]){
            throw 'Saved selection does not match catalog start'
        }
        node "$PSScriptRoot/verify-road.mjs" $scenePath $walk.FullName $pick
        if($LASTEXITCODE){throw 'Road verification failed'}
    }
}
