import test from 'node:test';
import assert from 'node:assert/strict';
import {threadReport} from './thread-report.mjs';

const rows=Array.from({length:180},(_,i)=>i+1);
const threads=['tick,main,worker,queued,executed,world_us,wake_us,parallel_us,mt_us,main_us,wait_us,private_bytes,working_set,slow_slot,slow_us',
  ...rows.map(t=>[t,12,20,4,4,10,5,410,600,1000,15,t%60?0:100000+t,t%60?0:99000+t,2,345].join(','))].join('\n');
const frames=['tick,world,objects,frame_us,renderer,paused',...rows.map(t=>[t,'zaton',100,2200,4,0].join(','))].join('\n');
const walk=['frame,ms,actor,x,y,z,camX,camY,camZ,dirX,dirZ,owner,face,ground,material,sector,box,contacts,cached,draws',
  ...rows.map(t=>[t,33*t,0,0,0,0,0,0,0,0,0,[0,-1,1][t%3],0,0,0,0,0,0,0,0].join(','))].join('\n');
test('Worker spans overlap main work and memory uses sampled rows only',()=>{
  const r=threadReport(threads,frames,walk);
  assert.equal(r.frames,180);
  assert.equal(r.memory.samples,3);
  assert.equal(r.memory.privatePeak,100180);
  assert.equal(r.executed,720);
  assert.equal(r.areas.pass.frames,60);
  assert.equal(r.us.wait.p99,15);
});
for(const [label,invalid] of [
  ['same thread',threads.replace(',12,20,',',12,12,')],
  ['invalid callback slot',threads.replace(',2,345',',9,345')],
  ['callback exceeds batch',threads.replace(',2,345',',2,600')],
  ['missing dispatch',threads.replace('\n15,','\n500,')],
  ['impossible duration',threads.replace(',410,',',4000,')],
  ['negative interval',threads.replace(',410,',',-100,')],
  ['missing memory sample',threads.replace('100120,99120','0,0')],
  ['duplicate tick',threads.replace('\n100,','\n99,')]
])test('Reject '+label,()=>assert.throws(()=>threadReport(invalid,frames,walk)));
