# Compile offline. Standalone programs without a modern SDK retain the raster path.
function Build-GammaRayQuery([string]$Output){
    $kits=Join-Path ${env:ProgramFiles(x86)} 'Windows Kits/10/bin'
    $compiler=Get-ChildItem "$kits/*/x64/dxc.exe" -ErrorAction SilentlyContinue |
        Sort-Object { [version]$_.Directory.Parent.Name } -Descending | Select-Object -First 1
    $file=Join-Path $Output 'GammaRayQuery.inc'
    if(!$compiler){
        Write-Warning 'DXC unavailable, DXR disabled'
        Set-Content -LiteralPath $file -Encoding ascii -Value '// DXR unavailable'
        return
    }
    & $compiler.FullName -T cs_6_5 -E main -O3 -Qstrip_debug -Qstrip_reflect -Vn gammaShadowQuery -Fh "$file.tmp" "$PSScriptRoot/../engine/GammaRayQuery.hlsl"
    if($LASTEXITCODE){throw 'DXR shadow query compilation failed'}
    $code="#define GAMMA_INLINE_DXR 1`n"+(Get-Content -Raw -LiteralPath "$file.tmp")
    if(!(Test-Path $file) -or (Get-Content -Raw -LiteralPath $file) -ne $code){
        Set-Content -LiteralPath $file -Encoding ascii -NoNewline -Value $code
    }
    Remove-Item -LiteralPath "$file.tmp"
}
