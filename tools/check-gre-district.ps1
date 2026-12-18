#requires -Version 7.0
param([switch]$CoTZ)
$ErrorActionPreference="Stop"
Push-Location (Split-Path $PSScriptRoot)
$oldReader=$env:GAMMA_XR_READER
$oldMount=$env:GAMMA_XR_MOUNT
try {
    $exe="$PWD/.build/gre-source/bin/godot.windows.editor.x86_64.console.exe"
    $env:GAMMA_XR_READER="$PWD\.build\axr\OutputDirectory\Binaries\Release\AdvancedXRay.exe"
    $env:GAMMA_XR_MOUNT="$PWD\.build\cotz\fsgame.ltx"
    function Test-GammaSdkScript([string]$Name,[string]$Marker,[string[]]$Extra=@()){
        $log="$PWD/.build/gre-$Name.log"
        & $exe --headless --path sdk --script "$PWD/tools/godot-mcp/$Name-test.gd" --max-fps 100 --quit-after 5000 -- @Extra *> $log
        Get-Content -LiteralPath $log -Tail 14
        if($LASTEXITCODE -or !(Select-String -LiteralPath $log -SimpleMatch $Marker) -or (Select-String -LiteralPath $log -SimpleMatch 'ERROR:')){throw "$Name test failed"}
    }
    Test-GammaSdkScript district 'DISTRICT OK'
    if($CoTZ){
        node tools/cotz-atlas.mjs
        if($LASTEXITCODE){throw 'Local survey failed'}
        Test-GammaSdkScript cotz 'COTZ OK' @("$PWD/.build/cotz/preview.gru")
    }
} finally {
    $env:GAMMA_XR_READER=$oldReader
    $env:GAMMA_XR_MOUNT=$oldMount
    Pop-Location
}
