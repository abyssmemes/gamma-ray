import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

// A level's final teardown also releases all remaining representations.
// For a walking return they must already be gone at the destination.
export function residents(log){
  const active=new Map(),slots=new Set(),ids=new Set();
  let peak=0,created=0,retired=0,draws=0,observed=false,finished=false,returned=false;
  let atStation,spacing;
  for(const line of log.split(/\r?\n/)){
    if(line.includes('Gamma pass: station saved'))atStation=new Set(active.keys());
    if(line.includes('Gamma pass: returned')){
      assert.equal(active.size,0,'A southern model stayed active on Zaton');
      returned=true;
    }
    if(!line.includes('Gamma residents:'))continue;
    assert(!finished&&!line.includes('! Gamma residents:'),'Invalid model or second scene');
    let m;
    if((m=line.match(/residents: offline (\d+)$/))){
      assert(!observed&&Number(m[1])>0,'Missing offline humans');
      observed=true;
    }else if((m=line.match(/residents: enter (\d+) slot (\d+) distance ([\d.]+) feet ([-\d.]+) ([-\d.]+) ([-\d.]+)$/))){
      const [,id,slot,d,x,y,z]=m;
      assert(observed&&!returned&&BigInt(id)>=2n**32n&&BigInt(id)<2n**64n&&Number(slot)<65535);
      assert(!active.has(id)&&!slots.has(slot),'Duplicate live representation');
      assert([d,x,y,z].every(n=>Number.isFinite(Number(n)))&&+d<=77.5,'Invalid activation distance');
      active.set(id,slot);slots.add(slot);ids.add(id);
      created++;
      peak=Math.max(peak,active.size);
      assert(peak<=16,'Exceeded resident budget');
    }else if((m=line.match(/residents: leave (\d+) poses (\d+) draws (\d+)$/))){
      const [,id,poses,count]=m;
      assert(active.has(id)&&+poses>0,'Unknown or unposed resident');
      slots.delete(active.get(id));active.delete(id);
      draws+=Number(count);retired++;
    }else if((m=line.match(/residents: spread (\d+) separation ([\d.]+) step ([\d.]+)$/))){
      assert(!spacing&&+m[2]>=.849&&+m[3]<=.101,'Overlapping squad or discontinuous motion');
      spacing={spread:+m[1],separation:+m[2],step:+m[3]};
    }else if((m=line.match(/residents: peak (\d+) created (\d+) retired (\d+) moved (\d+) draws (\d+)$/))){
      assert(spacing,'Missing placement checks');
      spacing.moved=+m[4];
      assert.deepEqual([+m[1],+m[2],+m[3],+m[5]],[peak,created,retired,draws]);
      finished=true;
    }else assert.fail('Unknown resident event '+line);
  }
  assert(finished&&created>0&&created===retired&&draws>0&&!active.size,'No rendered round trip or leaked models');
  return {peak,created,retired,draws,returned,ids,atStation,spacing};
}
export function verifyResidents(outbound,back){
  const a=residents(outbound);
  if(back===undefined){
    if(!a.returned){
      const view=outbound.match(/Gamma pass: visible resident (\d+) distance ([\d.]+) draws (\d+)/);
      assert(view&&a.ids.has(view[1])&&Number(view[3])>0&&outbound.includes('Gamma pass: residents ready'),
        'Expected a full walking return or visible target');
    }
    return {peak:a.peak,visits:a.created,draws:a.draws,...a.spacing};
  }
  const b=residents(back);
  assert(a.atStation?.size&&b.returned,'Missing station checkpoint');
  const restored=[...a.atStation].filter(id=>b.ids.has(id));
  assert(restored.length,'No common resident ID after restore');
  return {peak:Math.max(a.peak,b.peak),visits:a.created+b.created,draws:a.draws+b.draws,restored:restored.length,
    approach:a.spacing,departure:b.spacing};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href)
  console.log(JSON.stringify(verifyResidents(...process.argv.slice(2).map(file=>readFileSync(file,'utf8')))));
