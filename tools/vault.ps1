#requires -Version 7.0
param([switch]$Recompile,[switch]$Verify,[switch]$Benchmark)
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try {
    $build='.build/vault'
    $out='out/Gamma-Ray-Vault'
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
    & $env:ComSpec /d /c "call `"$envScript`" >nul && rc /nologo /fo $build/marsh.res $build/marsh.rc && cl /nologo /utf-8 /EHsc /std:c++17 /O2 /MT /DNDEBUG /DGAMMA_MARSH_DEMO $($sr.Cxx) /I$build engine/GammaHorizon.cpp $build/marsh.res /Fo$build/marsh.obj /Fe$build/Vault.exe /link /SUBSYSTEM:WINDOWS user32.lib $($sr.Link)"
    if($LASTEXITCODE){throw 'Vault compilation failed'}

    if(!$Recompile){
        node examples/vault.mjs
        if($LASTEXITCODE){throw 'Vault packing failed'}
    }
    if(!(Test-Path -LiteralPath "$out/scenes/marsh.grm.air")){throw 'Build the vault data first'}
    foreach($dll in $sr.Files){Copy-Item -LiteralPath $dll -Destination $out -Force}
    Copy-Item -LiteralPath "$build/Vault.exe" -Destination "$out/Vault.exe" -Force
    Copy-Item -LiteralPath 'examples/marsh-audio/marsh.sfx' -Destination "$out/marsh.sfx"
    Copy-Item -LiteralPath 'examples/marsh-audio/SOURCES.md' -Destination "$out/SOUND-SOURCES.txt"
    if(Test-Path -LiteralPath 'design/vault.md'){Copy-Item -LiteralPath 'design/vault.md' -Destination "$out/README.txt"}
    function Invoke-VaultCheck([string]$Arguments,[switch]$Smoke){
        $info=[Diagnostics.ProcessStartInfo]::new("$PWD/$out/Vault.exe",$Arguments)
        $info.UseShellExecute=$false
        $info.WindowStyle='Hidden'
        $info.WorkingDirectory="$PWD/$out"
        if($Smoke){$info.Environment['GAMMA_MARSH_SMOKE']='1'}
        $process=[Diagnostics.Process]::Start($info)
        if(!$process.WaitForExit(150000)){$process.Kill();throw "Vault timeout $Arguments"}
        if($process.ExitCode){
            if(Test-Path -LiteralPath "$out/horizon-error.log"){Get-Content -LiteralPath "$out/horizon-error.log"}
            throw "Vault $Arguments exited with code $($process.ExitCode)"
        }
        Write-Host "Vault passed $Arguments"
    }
    if($Verify){
        Invoke-VaultCheck '--810p' -Smoke
        Invoke-VaultCheck '--verify'
        foreach($view in 'water','air','clear'){
            Move-Item -LiteralPath "$out/vault-$view.bmp" -Destination "$build/vault-$view.bmp" -Force
        }
        Invoke-VaultCheck '--sound-check'
    }
    if($Benchmark){
        foreach($size in 1080,1440){
            $begin=[datetime]::UtcNow
            Invoke-VaultCheck "--benchmark --${size}p"
            foreach($ext in 'json','bmp'){
                $file=Get-Item -LiteralPath "$out/bench-$size.$ext"
                if($file.LastWriteTimeUtc -lt $begin){throw "Stale benchmark for $size"}
                Move-Item -LiteralPath $file.FullName -Destination "$build/bench-$size.$ext" -Force
            }
            $result=Get-Content "$build/bench-$size.json" -Raw | ConvertFrom-Json
            if($result.denied -or $result.height -ne $size -or $result.limiterFps -gt 144){throw 'Benchmark configuration'}
            $result.shots | Format-Table name,fps,gpuMs,p95GpuMs,samples
        }
    }
    Write-Host "$PWD/$out/Vault.exe"
}finally{Pop-Location}
