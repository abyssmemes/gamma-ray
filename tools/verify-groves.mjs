import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
import assert from 'node:assert/strict';

export function verifyGroves(log,{cpu=false,survey=false}={}){
  const seeds=log.match(/Gamma groves: (\d+) north (\d+) south, (\d+) solid trunks, (\d+) basins/);
  const draw=log.match(/Gamma trail: (\d+) native vegetation instances in (\d+) cells/);
  assert(seeds&&draw,'Missing R4 or collision inventory');
  const [,north,south,trunks,basins]=seeds.map(Number);
  const [,instances,cells]=draw.map(Number);
  assert(north>1000&&south>5000&&trunks>3000&&basins===11,'Sparse or absent biome');
  assert.equal(instances,north+south,'Missing vegetation meshes');
  assert(trunks<=instances&&cells>=100&&cells<=instances);
  assert.match(log,/Gamma gate: clipped [1-9]/);
  for(const pass of ['main','shadow'])
    assert(log.includes('Gamma gate: '+pass+' IB'),'Missing gate in '+pass);
  assert.match(log,/Gamma trail: uploads [1-9]\d* drops \d+ drawn [1-9]/);
  assert.doesNotMatch(log,/Gamma shader:|Gamma (shadow|geometry): (fallback|read unavailable)|FATAL ERROR/);
  const gpu=log.match(/Gamma canopy: (\d+) GPU crowns, (\d+) bytes/);
  const issued=log.match(/Gamma canopy: (\d+) submissions, peak (\d+) indirect trees/);
  if(!cpu){
    assert(gpu&&+gpu[1]===trunks&&+gpu[2]===trunks*64+16,'GPU tree stream not resident');
    assert(!log.includes('Gamma canopy: CPU fallback'));
    if(survey)assert(issued&&+issued[1]>0&&+issued[2]>0&&+issued[2]<=trunks,'No measured indirect draws');
  }else assert(!gpu,'CPU control used indirect crowns');
  return {north,south,trunks,basins,instances,cells,gpuBytes:gpu?+gpu[2]:0,peak:issued?+issued[2]:null};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href)
  console.log(verifyGroves(readFileSync(process.argv[2],'utf8'),{
    cpu:process.argv.includes('--cpu'),survey:process.argv.includes('--survey')
  }));
