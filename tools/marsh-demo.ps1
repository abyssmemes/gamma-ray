#requires -Version 7.0
[CmdletBinding()]
param([switch]$SdkRenderer,[switch]$Studio,[switch]$Verify,[switch]$Recompile,[switch]$Lighting,[switch]$Benchmark,[switch]$MistCheck,[switch]$MaterialCheck,[switch]$StabilityCheck,[switch]$WindCheck,[switch]$BacklightCheck,[switch]$TreeCheck,[switch]$SunsetCheck,[switch]$MotionCheck,[switch]$FocusCheck,[switch]$CanopyCheck,[switch]$SoundCheck)
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try {
    $build='.build/marsh-demo'
    $out='out/Gamma-Ray-Marsh'
    $null=New-Item -ItemType Directory -Force -Path $build,$out
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if(!$vs){throw 'Visual Studio 2022 C++ x64 required'}
    $envScript=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    node tools/horizon-shaders.mjs "$build/GammaHorizon.inc"
    if($LASTEXITCODE){throw 'Shader staging failed'}
    Set-Content -LiteralPath "$build/marsh.rc" -Value '1 ICON "branding/gamma-ray.ico"' -Encoding ascii
    . "$PSScriptRoot/ray-query.ps1"
    Build-GammaRayQuery $build
    . "$PSScriptRoot/temporal.ps1"
    $sr=Get-GammaTemporalBuild (Get-Location).Path
    & $env:ComSpec /d /c "call `"$envScript`" >nul && rc /nologo /fo $build/marsh.res $build/marsh.rc && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /MT /DNDEBUG /DGAMMA_MARSH_DEMO $($sr.Cxx) /I$build engine/GammaHorizon.cpp $build/marsh.res /Fo$build/marsh.obj /Fe$build/Marsh.exe /link /SUBSYSTEM:WINDOWS user32.lib $($sr.Link)"
    if($LASTEXITCODE){throw 'Marsh compilation failed'}
    if($SdkRenderer){
        $null=New-Item -ItemType Directory -Force 'sdk/native'
        Copy-Item -LiteralPath "$build/Marsh.exe" -Destination 'sdk/native/GammaStudio.exe' -Force
        return
    }
    if($Studio){
        if(!(Test-Path -LiteralPath "$out/scenes/marsh.grm.gri")){throw 'Prepare the Marsh scene before launching the SDK preview'}
        Copy-Item -LiteralPath "$build/Marsh.exe" -Destination "$out/GammaStudio.exe" -Force
        foreach($dll in $sr.Files){if(!(Test-Path "$out/$(Split-Path $dll -Leaf)")){Copy-Item -LiteralPath $dll -Destination $out}}
        return
    }
    if(!$Recompile){
        if(!(Test-Path -LiteralPath 'tools/marsh-geometry/node_modules/meshoptimizer/index.js')){
            npm ci --prefix tools/marsh-geometry --no-audit --no-fund --ignore-scripts
            if($LASTEXITCODE){throw 'Tree simplifier installation failed'}
        }
        node tools/marsh-assets.mjs
        if($LASTEXITCODE){throw 'Marsh asset preparation failed'}
        $project=node examples/marsh.mjs --scans --walk
        if($LASTEXITCODE){throw 'Marsh packing failed'}
        foreach($dir in @('terrain','scenes')){
            $null=New-Item -ItemType Directory -Force -Path "$out/$dir"
        }
        foreach($file in @('scenes/marsh.grm','scenes/marsh.grm.gri','scenes/marsh.grm.grs','terrain/basin.grh','environment.grw')){
            Copy-Item -LiteralPath "$project/$file" -Destination "$out/$file"
        }
    }
    if(!(Test-Path -LiteralPath "$out/scenes/marsh.grm.gri")){throw 'Build the scene first without -Recompile'}
    foreach($dll in $sr.Files){Copy-Item -LiteralPath $dll -Destination $out -Force}
    Copy-Item -LiteralPath "$build/Marsh.exe" -Destination "$out/Marsh.exe"
    Copy-Item -LiteralPath 'design/marsh-demo.md' -Destination "$out/README.txt"
    Copy-Item -LiteralPath 'examples/marsh-audio/marsh.sfx' -Destination "$out/marsh.sfx"
    Copy-Item -LiteralPath 'examples/marsh-audio/SOURCES.md' -Destination "$out/SOUND-SOURCES.txt"
    if($SoundCheck){
        $test=Start-Process -FilePath "$PWD/$out/Marsh.exe" -ArgumentList '--sound-check' -WindowStyle Hidden -PassThru -Wait
        if($test.ExitCode){
            if(Test-Path "$out/horizon-error.log"){Get-Content "$out/horizon-error.log"}
            throw "Sound check failed with code $($test.ExitCode)"
        }
        Write-Host 'XAudio2, PCM bank, layers, steps, landing, wildlife, gusts and delayed thunder passed'
    }
    foreach($size in 810,1080,1440){
        $launcher='@start "" "%~dp0Marsh.exe" --'+$size+'p'
        Set-Content -LiteralPath "$out/Marsh-$size.cmd" -Encoding ascii -Value $launcher
    }
    if($Benchmark){
        foreach($size in 1080,1440){
            $begin=[datetime]::UtcNow
            $proc=Start-Process -FilePath "$PWD/$out/Marsh.exe" -ArgumentList "--benchmark --${size}p" -PassThru -WindowStyle Hidden
            if(!$proc.WaitForExit(150000)){$proc.Kill();throw "Benchmark ${size}p timed out"}
            if($proc.ExitCode){
                if(Test-Path -LiteralPath "$out/horizon-error.log"){Get-Content "$out/horizon-error.log"}
                throw "Benchmark ${size}p failed with code $($proc.ExitCode)"
            }
            foreach($ext in 'json','bmp'){
                $file=Get-Item -LiteralPath "$out/bench-$size.$ext"
                if($file.LastWriteTimeUtc -lt $begin){throw "Stale benchmark for $size"}
                Move-Item -LiteralPath $file.FullName -Destination "$build/bench-$size.$ext" -Force
            }
            $result=Get-Content "$build/bench-$size.json" -Raw | ConvertFrom-Json
            if($result.denied -or $result.height -ne $size -or $result.limiterFps -gt 144){throw 'Benchmark configuration'}
            Write-Host "$($result.width)x$size, limiter $($result.limiterFps) FPS"
            $result.shots | Format-Table name,fps,gpuMs,p95GpuMs,samples
        }
    }
    if($CanopyCheck){
        $info=[Diagnostics.ProcessStartInfo]::new("$PWD/$out/Marsh.exe","--benchmark --1440p")
        $info.UseShellExecute=$false
        $info.WindowStyle='Hidden'
        $info.Environment['GAMMA_CANOPY_CHECK']='1'
        $proc=[Diagnostics.Process]::Start($info)
        if(!$proc.WaitForExit(150000)){$proc.Kill();throw 'Canopy check timed out'}
        if($proc.ExitCode){
            if(Test-Path "$out/horizon-error.log"){Get-Content "$out/horizon-error.log"}
            throw "Canopy check failed with code $($proc.ExitCode)"
        }
        foreach($name in 'canopy.csv','canopy-0.bmp','canopy-1.bmp','canopy-2.bmp'){
            Move-Item -LiteralPath "$out/$name" -Destination "$build/$name" -Force
        }
        $report=Import-Csv "$build/canopy.csv"
        $report | Format-Table
        $main=$report | Where-Object { $_.view -eq 0 -and $_.pass -eq 0 }
        if($report.Count -ne 9 -or !$main -or [double]$main.mean -lt 17 -or [double]$main.mean -gt 21 -or
           [int]$main.mid -gt 6500 -or [int]$main.nearby -lt 7000){
            throw 'Night canopy contrast or silhouette regression'
        }
    }
    if($FocusCheck){
        $info=[Diagnostics.ProcessStartInfo]::new("$PWD/$out/Marsh.exe","--benchmark --1440p")
        $info.UseShellExecute=$false
        $info.WindowStyle='Hidden'
        $info.Environment['GAMMA_AUTOFOCUS']='1'
        $proc=[Diagnostics.Process]::Start($info)
        if(!$proc.WaitForExit(120000)){$proc.Kill();throw 'Focus check timed out'}
        if($proc.ExitCode){
            if(Test-Path "$out/horizon-error.log"){Get-Content "$out/horizon-error.log"}
            throw "Focus check failed with code $($proc.ExitCode)"
        }
        Move-Item -LiteralPath "$out/autofocus.csv" -Destination "$build/autofocus.csv" -Force
        $report=Import-Csv "$build/autofocus.csv"
        $report | Format-Table
        foreach($name in 'rail','birch'){
            $row=$report | Where-Object view -eq $name
            $expected=if($name -eq 'rail'){1.04}else{2.38}
            if(!$row -or [Math]::Abs([double]$row.metres-$expected) -gt .16 -or
               [double]$row.radius -lt 9 -or [double]$row.subjectContrast -lt .86 -or
               [double]$row.backgroundContrast -gt .62 -or [double]$row.released -gt .1){
                throw "Autofocus regression in $name"
            }
            foreach($suffix in '.bmp','-off.bmp'){
                $file="autofocus-$name$suffix"
                Move-Item -LiteralPath "$out/$file" -Destination "$build/$file" -Force
            }
        }
    }
    if($MotionCheck){
        $info=[Diagnostics.ProcessStartInfo]::new("$PWD/$out/Marsh.exe","--benchmark --1440p")
        $info.UseShellExecute=$false
        $info.WindowStyle='Hidden'
        $info.Environment['GAMMA_MOTION_CHECK']='1'
        $proc=[Diagnostics.Process]::Start($info)
        if(!$proc.WaitForExit(120000)){$proc.Kill();throw 'Motion check timed out'}
        if($proc.ExitCode){
            if(Test-Path "$out/horizon-error.log"){Get-Content "$out/horizon-error.log"}
            throw "Motion check failed with code $($proc.ExitCode)"
        }
        foreach($file in 'motion.csv','motion-pan.bmp','motion-walk.bmp'){
            Move-Item -LiteralPath "$out/$file" -Destination "$build/$file" -Force
        }
        $report=Import-Csv "$build/motion.csv"
        $report | Format-Table
        $rows=@{}
        foreach($row in $report){$rows["$($row.shot)-$($row.layer)"]=$row}
        foreach($key in 'still-water','still-far','pan-water','pan-far','walk-water','walk-far','edge-water'){
            $row=$rows[$key]
            if(!$row -or [int]$row.samples -lt 10000 -or [int]$row.builds -ne 8){throw "Invalid mirror route $key"}
        }
        # Guard both stability and detail at fixed QHD settings.
        if([double]$rows['still-water'].cacheRms -gt .6 -or [double]$rows['pan-water'].cacheRms -gt 1.85 -or
           [double]$rows['edge-water'].cacheRms -gt 2.5 -or [double]$rows['walk-water'].cacheRms -gt 2.5 -or [double]$rows['pan-far'].variation -gt 4.3 -or
           [double]$rows['pan-far'].contrast -lt 14.5){throw 'Motion stability or contrast regression'}
    }
    if($SunsetCheck){
        $info=[Diagnostics.ProcessStartInfo]::new("$PWD/$out/Marsh.exe","--benchmark --1440p")
        $info.UseShellExecute=$false
        $info.WindowStyle='Hidden'
        $info.Environment['GAMMA_DUSK']='1'
        $proc=[Diagnostics.Process]::Start($info)
        if(!$proc.WaitForExit(120000)){$proc.Kill();throw 'Sunset check timed out'}
        if($proc.ExitCode){
            if(Test-Path "$out/horizon-error.log"){Get-Content "$out/horizon-error.log"}
            throw "Sunset check failed with code $($proc.ExitCode)"
        }
        $shots=@{}
        $report=Import-Csv "$out/dusk.csv"
        foreach($shot in $report){$shots[$shot.name]=$shot}
        foreach($name in 'landing','channel','gold','low','honey','rose','after','night','lantern','day'){
            if(!$shots.ContainsKey($name)){throw "Missing dusk view $name"}
            Move-Item -LiteralPath "$out/dusk-$name.bmp" -Destination "$build/dusk-$name.bmp" -Force
        }
        Move-Item -LiteralPath "$out/dusk.csv" -Destination "$build/dusk.csv" -Force
        $report |Format-Table
        if([int]$shots.gold.bright -lt 10000 -or [int]$shots.low.bright -lt 5000 -or [int]$shots.after.energy -ne 0){throw 'Sunset glint regression'}
        if([int]$shots.lantern.bright -lt 250 -or [int]$shots.night.unlitBright -gt 50 -or
           [int]$shots.lantern.unlitBright -gt 50 -or [int]$shots.day.bright -lt 3000){throw 'Rain light regression'}
    }
    if($TreeCheck){
        $info=[Diagnostics.ProcessStartInfo]::new("$PWD/$out/Marsh.exe","--benchmark --810p")
        $info.UseShellExecute=$false
        $info.WindowStyle='Hidden'
        $info.Environment['GAMMA_TREE_MOTION']='1'
        $proc=[Diagnostics.Process]::Start($info)
        if(!$proc.WaitForExit(120000)){$proc.Kill();throw 'Tree motion check timed out'}
        if($proc.ExitCode){
            if(Test-Path "$out/horizon-error.log"){Get-Content "$out/horizon-error.log"}
            throw "Tree motion check failed with code $($proc.ExitCode)"
        }
        Move-Item -LiteralPath "$out/tree-motion.json" -Destination "$build/tree-motion.json" -Force
        Get-Content "$build/tree-motion.json" -Raw | ConvertFrom-Json | Format-List
    }
    if($BacklightCheck){
        $info=[Diagnostics.ProcessStartInfo]::new("$PWD/$out/Marsh.exe","--benchmark --1440p")
        $info.UseShellExecute=$false
        $info.WindowStyle='Hidden'
        $info.Environment['GAMMA_BACKLIGHT']='1'
        $proc=[Diagnostics.Process]::Start($info)
        if(!$proc.WaitForExit(120000)){$proc.Kill();throw 'Backlight check timed out'}
        if($proc.ExitCode){
            if(Test-Path "$out/horizon-error.log"){Get-Content "$out/horizon-error.log"}
            throw "Backlight check failed with code $($proc.ExitCode)"
        }
        foreach($name in '0.bmp','1.bmp','2.bmp','3.bmp','4.bmp','5.bmp','direct.bmp','motion.json'){
            Move-Item -LiteralPath "$out/backlight-$name" -Destination "$build/backlight-$name" -Force
        }
        Move-Item -LiteralPath "$out/backlight.csv" -Destination "$build/backlight.csv" -Force
        $shots=Import-Csv -LiteralPath "$build/backlight.csv"
        $motion=Get-Content -Raw "$build/backlight-motion.json" | ConvertFrom-Json
        $shots|Format-Table shot,blocked,trunk,opening,air
        $motion|Format-List
        if($shots.Count -ne 6 -or [double]$shots[1].blocked -lt .8 -or [double]$shots[5].blocked -gt .1){throw 'Occlusion coverage'}
        if([double]$shots[1].air -lt 125 -or ([double]$shots[1].opening-[double]$shots[1].trunk) -lt 45 -or [double]$shots[4].air -lt 60){throw 'Backlight contrast'}
        if(!$motion.sun -or !$motion.bank -or $motion.sun -gt .004 -or $motion.bank -gt .003){throw 'Moving fog instability'}
    }
    if($WindCheck){
        $info=[Diagnostics.ProcessStartInfo]::new("$PWD/$out/Marsh.exe","--benchmark --1440p")
        $info.UseShellExecute=$false
        $info.WindowStyle='Hidden'
        $info.Environment['GAMMA_WIND_LIGHT']='1'
        $proc=[Diagnostics.Process]::Start($info)
        if(!$proc.WaitForExit(120000)){$proc.Kill();throw 'Wind light check timed out'}
        if($proc.ExitCode){
            if(Test-Path "$out/horizon-error.log"){Get-Content "$out/horizon-error.log"}
            throw "Wind light check failed with code $($proc.ExitCode)"
        }
        foreach($file in 'wind-light.json','wind-light.bmp','wind-leaves.bmp','wind-live.pgm','wind-fixedFar.pgm','wind-fixedBoth.pgm','wind-particles.pgm'){
            Move-Item -LiteralPath "$out/$file" -Destination "$build/$file" -Force
        }
        $result=Get-Content "$build/wind-light.json" -Raw |ConvertFrom-Json
        $result.views |Format-Table mode,updates,rms,peak,onRefresh,between
        if(!$result.resetChecks -or $result.walkFrames -ne 24 -or $result.views.Count -ne 4){throw 'Incomplete wind check'}
        if($result.views[0].onRefresh -gt .37 -or $result.views[3].rms -gt .7){throw 'Wind light regression'}
    }
    if($StabilityCheck){
        $info=[Diagnostics.ProcessStartInfo]::new("$PWD/$out/Marsh.exe","--benchmark --1440p")
        $info.UseShellExecute=$false
        $info.WindowStyle='Hidden'
        $info.Environment['GAMMA_STABILITY_CHECK']='1'
        $proc=[Diagnostics.Process]::Start($info)
        if(!$proc.WaitForExit(120000)){$proc.Kill();throw 'Lighting stability check timed out'}
        if($proc.ExitCode){
            if(Test-Path "$out/horizon-error.log"){Get-Content "$out/horizon-error.log"}
            throw "Lighting stability check failed with code $($proc.ExitCode)"
        }
        foreach($file in 'stability.json','stable-water.bmp','stable-rail.bmp','stable-mist.bmp','stable-lantern.bmp','stable-unshadowed.bmp','stable-zoom.bmp'){
            Move-Item -LiteralPath "$out/$file" -Destination "$build/$file" -Force
        }
        $result=Get-Content "$build/stability.json" -Raw |ConvertFrom-Json
        if($result.height -ne 1440 -or $result.views.Count -ne 5){throw 'Unexpected stability configuration'}
        node tools/check-lantern.mjs "$build/stable-zoom.bmp"
        if($LASTEXITCODE){throw 'Lantern scattering regression'}
        $result.views |Format-Table name,mean,rms,smoothRms,spikesPerMillion
        foreach($view in $result.views){
            if($view.smoothRms -gt 1 -or $view.spikesPerMillion -gt 15000){throw "Lighting shimmer in $($view.name)"}
        }
    }
    if($MaterialCheck){
        $info=[Diagnostics.ProcessStartInfo]::new("$PWD/$out/Marsh.exe","--benchmark --1440p")
        $info.UseShellExecute=$false
        $info.WindowStyle='Hidden'
        $info.Environment['GAMMA_MATERIAL_STATS']='1'
        $proc=[Diagnostics.Process]::Start($info)
        if(!$proc.WaitForExit(150000)){$proc.Kill();throw 'Material check timed out'}
        if($proc.ExitCode){
            if(Test-Path "$out/horizon-error.log"){Get-Content "$out/horizon-error.log"}
            throw "Material check failed with code $($proc.ExitCode)"
        }
        foreach($ext in 'bmp','json'){
            Move-Item -LiteralPath "$out/bench-1440.$ext" -Destination "$build/material-1440.$ext" -Force
        }
        $result=Get-Content "$build/material-1440.json" -Raw|ConvertFrom-Json
        if($result.denied -or $result.windViews -ne 4 -or !$result.shots[0].materialReplay.grass.visible.pixels){throw 'Missing visibility samples'}
        if(!$result.shadowDepthEqual -or !$result.shadowCacheHits -or !$result.shadowWindTexels){throw 'Missing shadow comparison'}
        Write-Host "D16 matches full redraw. Cache hits $($result.shadowCacheHits), wind changed $($result.shadowWindTexels) texels"
        $result.shots|Format-Table name,earlyCandidates,earlyRejected,@{n='GrassMs';e={$_.materialReplay.grass.visible.gpuMs}},@{n='CutoutMs';e={$_.materialReplay.cutout.visible.gpuMs}}
        Write-Host "Pixel-exact colour and depth in $($result.windViews) wind views. Additional rejections $($result.windRejected) / $($result.windCandidates)"
    }
    if($MistCheck){
        $info=[Diagnostics.ProcessStartInfo]::new("$PWD/$out/Marsh.exe","--benchmark --1440p")
        $info.UseShellExecute=$false
        $info.WindowStyle='Hidden'
        $info.Environment['GAMMA_AIR_CHECK']='1'
        $proc=[Diagnostics.Process]::Start($info)
        if(!$proc.WaitForExit(150000)){$proc.Kill();throw 'Mist check timed out'}
        if($proc.ExitCode){
            if(Test-Path "$out/horizon-error.log"){Get-Content "$out/horizon-error.log"}
            throw "Mist check failed with code $($proc.ExitCode)"
        }
        foreach($i in 0..3){
            foreach($suffix in '','-direct'){
                $file="mist-$i$suffix.bmp"
                Move-Item -LiteralPath "$out/$file" -Destination "$build/$file" -Force
            }
        }
        foreach($ext in 'bmp','json'){
            Move-Item -LiteralPath "$out/bench-1440.$ext" -Destination "$build/mist-1440.$ext" -Force
        }
        $result=Get-Content "$build/mist-1440.json" -Raw |ConvertFrom-Json
        if($result.denied -or $result.height -ne 1440 -or $result.shots[1].name -ne 'zoom'){throw 'Unexpected mist configuration'}
        $result.shots |Format-Table name,fps,gpuMs,@{n='volumeMs';e={$_.ms.volume}}
        node tools/check-mist.mjs $build
        if($LASTEXITCODE){throw 'Mist lattice regression'}
    }
    if($Lighting){
        $lab=node tools/lighting-lab.mjs
        if($LASTEXITCODE){throw 'Gallery packing failed'}
        $lab | Set-Content -LiteralPath "$build/gallery-path.txt"
        $proc=Start-Process -FilePath "$lab/Marsh.exe" -ArgumentList '--verify-light' -WindowStyle Hidden -PassThru
        if(!$proc.WaitForExit(60000)){$proc.Kill();throw 'Gallery timed out'}
        if(Test-Path -LiteralPath "$lab/gallery.json"){Get-Content -LiteralPath "$lab/gallery.json"}
        if($proc.ExitCode){
            if(Test-Path -LiteralPath "$lab/horizon-error.log"){Get-Content -LiteralPath "$lab/horizon-error.log"}
            throw 'Gallery failed'
        }
    }
    if($Verify){
        # Exercise the no-argument Explorer path including swap chain and first present.
        $info=[Diagnostics.ProcessStartInfo]::new("$PWD/$out/Marsh.exe")
        $info.UseShellExecute=$false
        $info.WindowStyle='Hidden'
        $info.Environment['GAMMA_MARSH_SMOKE']='1'
        $launch=[Diagnostics.Process]::Start($info)
        if(!$launch.WaitForExit(150000)){$launch.Kill();throw 'Marsh startup timeout'}
        if($launch.ExitCode){throw "Marsh startup failed with code $($launch.ExitCode)"}
        $proc=Start-Process -FilePath "$PWD/$out/Marsh.exe" -ArgumentList '--verify' -PassThru -WindowStyle Hidden
        if(!$proc.WaitForExit(45000)){$proc.Kill();throw 'Marsh probe timed out'}
        if($proc.ExitCode){
            if(Test-Path "$out/horizon-error.log"){Get-Content "$out/horizon-error.log"}
            throw "Marsh probe failed with code $($proc.ExitCode)"
        }
        if(Test-Path -LiteralPath "$out/detail.json"){
            Move-Item -LiteralPath "$out/walk-crown.bmp" -Destination "$build/walk-crown.bmp" -Force
            Move-Item -LiteralPath "$out/detail.json" -Destination "$build/detail.json" -Force
            Get-Content -LiteralPath "$build/detail.json"
            Move-Item -LiteralPath "$out/crowns.json" -Destination "$build/crowns.json" -Force
            Get-Content -LiteralPath "$build/crowns.json"
        }
        $header=[IO.File]::OpenRead("$out/scenes/marsh.grm.gri")
        try{$header.Position=3;$gri2=$header.ReadByte() -eq 50}finally{$header.Dispose()}
        if($gri2){
            foreach($view in 'open-probes','guarded-probes','sky-access'){
                Move-Item -LiteralPath "$out/walk-$view.bmp" -Destination "$build/walk-$view.bmp" -Force
            }
        }
        foreach($view in @('start','cloud-bank','lens-off','lens-on','visibility','transfer','deck-base','deck','deck-ao','deck-transfer','spatial','taa','motion','no-mist','no-mirror','day','drizzle','rain','fog','storm','night','unshadowed','shadowed','jetty','back','return')){
            Move-Item -LiteralPath "$out/walk-$view.bmp" -Destination "$build/walk-$view.bmp" -Force
        }
        Move-Item -LiteralPath "$out/local-light.json" -Destination "$build/local-light.json" -Force
        Move-Item -LiteralPath "$out/temporal.json" -Destination "$build/temporal.json" -Force
        Move-Item -LiteralPath "$out/motion.json" -Destination "$build/motion.json" -Force
        Move-Item -LiteralPath "$out/contact.json" -Destination "$build/contact.json" -Force
        Move-Item -LiteralPath "$out/clouds.json" -Destination "$build/clouds.json" -Force
        Get-Content -LiteralPath "$build/clouds.json"
        Get-Content -LiteralPath "$build/contact.json"
        Get-Content -LiteralPath "$build/motion.json"
        Get-Content -LiteralPath "$build/temporal.json"
        Get-Content -LiteralPath "$build/local-light.json"
        Write-Host 'Marsh walk and weather probe passed'
    }
    Write-Host "$PWD/$out/Marsh.exe"
}finally{Pop-Location}
