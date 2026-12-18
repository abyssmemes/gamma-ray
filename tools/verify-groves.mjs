import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
import assert from 'node:assert/strict';

export function verifyGroves(log,{cpu=false,survey=false,paging=false}={}){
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
    const inventory=log.match(/Gamma stands: (\d+) complete tree sources, (\d+) bushes, (\d+) mesh batches/);
    const layout=log.match(/Gamma canopy layout: (\d+) parts (\d+) commands/);
    const resident=log.match(/Gamma canopy paging: (\d+) peak parts (\d+) updates (\d+) cells retired (\d+) shrinks/);
    assert(inventory&&+inventory[1]>0&&+inventory[2]>0,'Missing complete native tree groups');
    assert(layout&&+layout[1]>=trunks*2&&+layout[2]===+inventory[3]&&+layout[2]>0,'Missing mesh part or indirect command');
    assert(gpu&&+gpu[1]===trunks&&+gpu[2]===+layout[1]*100+(+layout[2]*20+4),'Invalid GPU tree stream capacity');
    if(paging){
      assert(resident&&+resident[1]>0&&+resident[1]<=+layout[1]&&+resident[2]>0,'Invalid GPU resident set');
      if(survey)assert(+resident[1]<+layout[1]&&+resident[3]>0,'No GPU stand eviction');
    }
    assert(!log.includes('Gamma canopy: CPU fallback'));
    if(survey)assert(issued&&+issued[1]>0&&+issued[2]>0&&+issued[2]<=trunks,'No measured indirect draws');
  }else assert(!gpu,'CPU control used indirect crowns');
  const pages=log.match(/Gamma near trees: (\d+) placements (\d+) peak (\d+) created (\d+) retired (\d+) on demand (\d+) live/);
  if(paging)assert(pages,'No near tree accounting');
  let near;
  if(pages){
    const [,total,peak,built,retired,demand,live]=pages.map(Number);
    assert(total===instances&&peak>0&&peak<=instances&&built>=peak,'Invalid near population');
    assert(live===built-retired&&live<=peak&&demand<=built,'Near tree accounting mismatch');
    if(survey&&!cpu)assert(peak<instances&&retired>0,'Near trees remained fully resident');
    near={peak,built,retired,demand,live};
  }
  return {north,south,trunks,basins,instances,cells,near,gpuBytes:gpu?+gpu[2]:0,peak:issued?+issued[2]:null};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href)
  console.log(verifyGroves(readFileSync(process.argv[2],'utf8'),{
    cpu:process.argv.includes('--cpu'),survey:process.argv.includes('--survey'),paging:process.argv.includes('--paging')
  }));
