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

const named=threads.split('\n').map((line,i)=>line+(i?',15,500,100':',setup_us,move_us,prepare_us')).join('\n');
const jobs=['tick,slot,name,elapsed_us',...rows.flatMap(t=>[
  [t,1,'map',12],[t,2,'visibility',345],[t,3,'other',16],[t,4,'map',23]
].map(r=>r.join(',')))].join('\n');
test('Join callback timings and main-thread spans without counting concurrent time twice',()=>{
  const r=threadReport(named,frames,walk,jobs);
  assert.equal(r.callbacks.map.calls,360);
  assert.equal(r.callbacks.visibility.totalUs,180*345);
  assert.equal(r.callbacks.other.us.p95,16);
  assert.equal(r.areas.jupiter.us.move.median,500);
  const stall=threadReport(named,frames.replace('2200','58000'),walk,jobs).stalls[0];
  assert.equal(stall.slowName,'visibility');
});
test('Reject mismatched labels, lost rows, reordered slots and impossible timings',()=>{
  for(const changed of [jobs.replace('1,1,map','1,2,map'),jobs.replace('1,2,visibility','1,2,?'),
    jobs.replace('1,4,map,23\n',''),jobs.replace('visibility,345','visibility,99'),
    jobs.replace('map,12','map,301')])assert.throws(()=>threadReport(named,frames,walk,changed));
  assert.throws(()=>threadReport(named.replace('15,500,100','15,4000,100'),frames,walk,jobs));
});
