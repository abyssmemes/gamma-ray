// Higher orders of an isotropic layer, in linear radiance per unit
// incident irradiance. RGB and the cloud term belong to the caller.
float2 gammaFluxIndex(float tau,float elevation){
    return float2(sqrt(saturate(tau*.125)),saturate(abs(elevation)))*float2(63,15);
}
float gammaFluxResponse(float2 flux,float elevation,float rayY){
    return saturate(abs(elevation))*.31830989*lerp(flux.x,flux.y,saturate(.5+.5*rayY));
}
