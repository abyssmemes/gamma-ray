import test from 'node:test';
import assert from 'node:assert/strict';
import {verifyAtlas} from './verify-atlas.mjs';

const log=String.raw`
* Gamma atlas: faces 1875581 1790889 sectors 118 151 shift -1280.000
* Gamma atlas: box -627.400 -24.210 -600.000 802.600 93.952 830.000
* Gamma atlas: box -664.290 -30.791 -1963.842 663.990 84.036 -635.561
* Gamma atlas: Zaton visuals 20340 meshes 7188 trees 5842 lod 3530 groups 3780 portals 495 sectors 118
* Gamma atlas: Jupiter visuals 20880 meshes 8692 trees 5219 lod 3015 groups 3954 portals 530 sectors 151
* Gamma atlas: mounted sectors 269 portals 1025
* Gamma atlas: foliage 16 16 exterior 115 268
* Gamma atlas: Jupiter point lights 55
* Gamma atlas: registry Zaton 1996 Jupiter 2663
Load Texture:levels\jupiter\lmap#7_2.dds
* Gamma atlas: camera 0 sector 115
* Gamma atlas: details Jupiter
* Gamma atlas: camera 1 sector 268
* Gamma atlas: details Zaton
`;

function trace(edit=()=>{}){
  const lines=['tick,actor,site,x,y,z,localZ,cameraY,package,face,ground,sector,box,contacts,cached,nearby,ms'];
  for(const site of [0,1,2,0]){
    for(let i=0;i<=14;i++){
      const z=[550,220,-280][site];
      const sample=[lines.length,1,site,site===1?i*.35:0,10,z-(site?1280:0),z,11.6,
        site?0:-1,5,10,site?268:115,site?2:1,1,1,3,i*100];
      if(site===1&&i===9)edit(sample);
      lines.push(sample.join(','));
    }
  }
  return lines.join('\n');
}
test('Atlas counts both full scenes and follows a single actor across probes',()=>{
  const result=verifyAtlas(trace(),log);
  assert.equal(result.faces,3666470);
  assert.equal(result.trees,11061);
  assert.equal(result.gapM,35.561);
});
test('Atlas rejects missing geometry, stale sectors, lighting, or an empty object registry',()=>{
  for(const value of ['1790889','-635.561','20880','1025','5219','sector 268','2663','jupiter\\lmap#','details Jupiter'])
    assert.throws(()=>verifyAtlas(trace(),log.replace(value,'0')),undefined,value);
});
test('Atlas checks collision ownership, coordinates, sector and ground support independently',()=>{
  for(const [key,wrong] of [[0,300],[1,2],[6,0],[8,-1],[9,1790889],[10,6],[11,115],[12,1]])
    assert.throws(()=>verifyAtlas(trace(row=>row[key]=wrong),log));
});
