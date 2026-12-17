# Return compiler and linker inputs for optional DX12 providers. No SDK or DLL is committed.
function Get-GammaTemporalBuild([string]$Root){
    $base=Join-Path $Root '.build/vendor'
    $flags='';$libs='';$files=@()
    $amd="$base/FSR"
    $nv="$base/DLSS"
    if(Test-Path "$base/XeSS/bin/libxess.dll"){
        $files+="$base/XeSS/bin/libxess.dll"
    }
    if((Test-Path "$amd/upscalers/include/ffx_upscale.h") -and (Test-Path "$amd/signedbin/amd_fidelityfx_loader_dx12.dll") -and (Test-Path "$amd/signedbin/amd_fidelityfx_upscaler_dx12.dll")){
        $flags+=' /D_WINDOWS /DGAMMA_FSR_SDK /I"'+$amd+'"'
        $files+="$amd/signedbin/amd_fidelityfx_loader_dx12.dll","$amd/signedbin/amd_fidelityfx_upscaler_dx12.dll"
    }
    $ngx="$nv/lib/Windows_x86_64"
    if((Test-Path "$nv/include/nvsdk_ngx.h") -and (Test-Path "$ngx/x64/nvsdk_ngx_s.lib") -and (Test-Path "$ngx/rel/nvngx_dlss.dll")){
        $flags+=' /DGAMMA_DLSS_SDK /I"'+$nv+'/include"'
        $libs+=' advapi32.lib "'+$ngx+'/x64/nvsdk_ngx_s.lib"'
        $files+="$ngx/rel/nvngx_dlss.dll"
    }
    [pscustomobject]@{Cxx=$flags;Link=$libs;Files=$files}
}
