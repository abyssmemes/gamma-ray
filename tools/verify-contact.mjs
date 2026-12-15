import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

export function verifyContact(trace,log){
  const target=log.match(/Gamma contact: target (\d+)/)?.[1];
  assert(target&&BigInt(target)>=2n**32n&&log.includes('Gamma pass: contact ready'),'Incomplete approach');
  assert(log.includes('Gamma residents: enter '+target+' slot '),'Target not present');
  const uses=[...log.matchAll(/Gamma Lua: use (\d+) handled (\d+)/g)];
  assert(!log.includes('! Gamma Lua:')&&uses.length===1&&uses[0][1]===target&&uses[0][2]==='1',
    'Expected one Lua interaction with the contacted resident');
  const [header,...rows]=trace.trim().split(/\r?\n/);
  assert.equal(header,'frame,target,x,y,z,nx,ny,nz,range,angle,key,contact,joints,depth');
  let previous,first,closest=Infinity,maxStep=0,maxDepth=0,held=0,consecutive=0,peak=0,contacts=0,back=0,clear=0;
  for(const line of rows){
    const fields=line.split(',');
    assert(fields.length===14&&fields.every(x=>x.trim()&&Number.isFinite(+x)),'Bad contact sample');
    const [tick,,x,y,z,nx,ny,nz,distance,,key,,joints,depth]=fields.map(Number);
    assert(fields[1]===target&&[0,1,2].includes(key),'Identity or input changed');
    assert(Math.abs(Math.hypot(x-nx,z-nz)-distance)<.0003&&distance>=.60,'Invalid contact distance');
    assert(Number.isInteger(joints)&&joints>=0&&depth>=0&&depth<.09,'Invalid joint or depth');
    if(previous){
      assert(tick===previous.tick+1,'Gap in trace');
      maxStep=Math.max(maxStep,Math.hypot(x-previous.x,y-previous.y,z-previous.z));
      assert(maxStep<.35&&Math.hypot(nx-previous.nx,nz-previous.nz)<=.101,'Position jump');
    }else first=distance;
    if(joints){
      assert(fields[11]!=='0'&&depth>0,'Missing contact evidence');
    }else assert(fields[11]==='0'&&depth===0,'Stale contact');
    if(key===1&&joints&&fields[11]===target){
      assert(distance<=.85&&Math.abs(ny-y)<1.75,'Spurious contact');
      held++;contacts+=joints;consecutive++;
      peak=Math.max(peak,consecutive);
    }else consecutive=0;
    if(key===2){
      assert(held>=25,'Backing away before sustained collision');
      back++;
      clear=joints?0:clear+1;
    }else assert(!back,'Retreat interrupted');
    closest=Math.min(closest,distance);
    maxDepth=Math.max(maxDepth,depth);
    previous={tick,x,y,z,nx,nz,distance};
  }
  assert(first>2&&peak>=12&&closest<=.75&&back>=40&&clear>=20&&previous.distance>2,'No stable hold and release');
  return {target,frames:rows.length,contacts,held,closest,maxDepth,maxStep:+maxStep.toFixed(3),retreated:previous.distance};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href)
  console.log(JSON.stringify(verifyContact(...process.argv.slice(2).map(file=>readFileSync(file,'utf8')))));
