import {readFileSync,writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

export function horizonShaders(){
  // Keep individual literals below MSVC's limit and retain per-file shader diagnostics.
  return Buffer.from(['GammaHorizon','GammaForest','GammaScene','GammaPBR','GammaInstances','GammaRipples','GammaAir','GammaRelight','GammaParticles','GammaClouds'].map(name=>{
    const source=readFileSync('engine/'+name+'.hlsl','utf8');
    // Keep each literal below MSVC's limit and avoid concatenating the
    // entire shader library into a single compiler string token.
    const text='\n#line 1 "'+name+'.hlsl"\n'+source.replaceAll('\r\n','\n')+'\n';
    return text.match(/[\s\S]{1,4096}/gu).map(chunk=>'R"gr('+chunk+')gr",\n').join('');
  }).join(''));
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  writeFileSync(process.argv[2],horizonShaders());
}
