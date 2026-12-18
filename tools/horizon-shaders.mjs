import {readFileSync,writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

export function materialShader(name){
  const source=readFileSync('engine/'+name+'.hlsl','utf8');
  return source.replace('#include "GammaContactR4.hlsl"',()=>
    readFileSync('engine/GammaContactR4.hlsl','utf8')).replace('#include "GammaCloudProjection.hlsl"',()=>
    readFileSync('engine/GammaCloudProjection.hlsl','utf8')).replace('#include "GammaSpecular.hlsl"',()=>
    readFileSync('engine/GammaSpecular.hlsl','utf8')).replace('#include "GammaWaterOptics.hlsl"',()=>
    readFileSync('engine/GammaWaterOptics.hlsl','utf8')).replace('#include "GammaMaterialFilter.hlsl"',()=>
    readFileSync('engine/GammaMaterialFilter.hlsl','utf8')).replace('#include "GammaFlux.hlsl"',()=>
    readFileSync('engine/GammaFlux.hlsl','utf8')).replace('#include "GammaScatterTransport.hlsl"',()=>
    readFileSync('engine/GammaScatterTransport.hlsl','utf8')).replace('#include "GammaRoomFootprint.hlsl"',()=>{
      const text=readFileSync('engine/GammaRoomFootprint.hlsl','utf8');
      return name==='GammaScatterR4'?text.replaceAll('airWalls.x','gammaLocalCount.z')
        .replaceAll('roomMin','gammaLocalMin').replaceAll('roomMax','gammaLocalMax'):text;
    });
}
export function horizonShaders(){
  // Keep individual literals below MSVC's limit and retain per-file shader diagnostics.
  return Buffer.from(['GammaHorizon','GammaForest','GammaScene','GammaPBR','GammaInstances','GammaRipples','GammaAir','GammaRelight','GammaParticles','GammaClouds'].map(name=>{
    const source=materialShader(name);
    // Keep each literal below MSVC's limit and avoid concatenating the
    // entire shader library into a single compiler string token.
    const text='\n#line 1 "'+name+'.hlsl"\n'+source.replaceAll('\r\n','\n')+'\n';
    return text.match(/[\s\S]{1,4096}/gu).map(chunk=>'R"gr('+chunk+')gr",\n').join('');
  }).join(''));
}
export function cloudsR4Shaders(){
  return Buffer.from('R"gr(\n'+materialShader('GammaClouds')+'\n)gr"\n');
}
export function surfaceR4Shaders(){
  return Buffer.from('R"gr(\n'+materialShader('GammaSurfaceR4')+'\n)gr"\n');
}
export function waterR4Shaders(){
  return Buffer.from('R"gr(\n'+materialShader('GammaWaterR4')+'\n)gr"\n');
}
export function volumeR4Shaders(){
  return Buffer.from('R"gr(\n'+materialShader('GammaVolumeR4')+'\n)gr"\n');
}
export function scatterR4Shaders(){
  const film=materialShader('GammaAir').match(/float3 filmic\(float3 c\)\{[\s\S]*?\n\}/);
  if(!film)throw Error('Missing Horizon tone curve');
  const shared='Texture2D<float4> gammaSceneRadiance:register(t44);\nfloat4 gammaSceneGrade,gammaSceneLight;\n'+
    film[0].replace('filmic','gammaSceneFilm').replaceAll('grade.','gammaSceneGrade.');
  return Buffer.from('R"gr(\n'+shared+'\n'+materialShader('GammaScatterR4')+'\n)gr"\n');
}
export function bridgeShaders(){
  return Buffer.from('R"gr(\n'+materialShader('GammaBridge')+'\n)gr"\n');
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  writeFileSync(process.argv[2],horizonShaders());
  if(process.argv[3])writeFileSync(process.argv[3],bridgeShaders());
  if(process.argv[4])writeFileSync(process.argv[4],scatterR4Shaders());
  if(process.argv[5])writeFileSync(process.argv[5],volumeR4Shaders());
  if(process.argv[6])writeFileSync(process.argv[6],waterR4Shaders());
  if(process.argv[7])writeFileSync(process.argv[7],surfaceR4Shaders());
  if(process.argv[8])writeFileSync(process.argv[8],cloudsR4Shaders());
}

// Horizon's optical response, aperture filter, focus controller and GTAO
// integral are shared. R4 supplies view-space metres instead of reversed Z.
export function postR4Shaders(){
  const source=materialShader('GammaAir').replaceAll('\r\n','\n');
  function section(a,b){
    const i=source.indexOf(a),j=source.indexOf(b,i+1);
    if(i<0||j<0)throw Error('Horizon shader section missing: '+a);
    return source.slice(i,j);
  }
  const lens=section('RWTexture2D<float> nextLens','// Scatter a small share')
    .replace('groupshared float centreDepth', '#ifdef GRE_AUTOFOCUS\ngroupshared float centreDepth')
    .replace('float2 lensSettings()', '#endif\nfloat2 lensSettings()')
    .replace('register(t41)','register(t5)')
    .replace('register(u6)','register(u0)')
    .replace('int taps=optics.y<0?18:48;', 'int taps=quality>=3?28:quality>=2?18:10;')
    .replace('frameFilter,halfUV(tap),0','frameFilter,halfUV(tap),clamp(log2(max(1,radius*.23)),0,2)')
    .trimEnd();
  if(!lens.includes('GRE_R4_LENS')||!lens.includes('log2(max(1,radius'))throw Error('Horizon lens changed');
  return Buffer.from(materialShader('GammaPostR4')
    .replace('// SHARED_OPTICS',()=>lens)
    .replace('// SHARED_FILMIC',()=>section('float3 filmic(', '// Film lens.'))
    .replace('// SHARED_CONTACT',()=>section('float sideIntegral(', 'ContactLight groundTruthAO(')));
}

export function lightR4Shaders(){
  const h=materialShader('GammaAir');
  const from=h.indexOf('float sideIntegral('),to=h.indexOf('ContactLight groundTruthAO(',from);
  if(from<0||to<0)throw Error('Horizon contact integral missing');
  return Buffer.from(materialShader('GammaLightR4').replace('// DX12_GRAPHICS',()=>materialShader('GammaLightGraphics')).replace('// SHARED_CONTACT',()=>h.slice(from,to)));
}

export function frame12Shaders(){
  const h=materialShader('GammaAir').replaceAll('\r\n','\n');
  const start=h.indexOf('float3 filmic('),end=h.indexOf('// Film lens.',start);
  if(start<0||end<0)throw Error('Horizon lens changed');
  return Buffer.from(materialShader('GammaFrame12').replace('// HORIZON_FILMIC',()=>h.slice(start,end)));
}
