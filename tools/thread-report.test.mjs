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
const gcJobs=jobs.replaceAll(',visibility,',',lua_gc,');
const main=['tick,kind,name,elapsed_us',...rows.flatMap(t=>[
  [t,'section','network',120],[t,'section','objects',100],[t,'frame','CLevel',330],[t,'frame','CInput',80]
].map(row=>row.join(',')))].join('\n');
const heap=['tick,before_kib,after_kib,step,cycle,elapsed_us',...rows.map(t=>
  [t,12345+t,12300+t,10,t%30?0:1,t%30?11:320].join(','))].join('\n');
test('Attribute nested sections separately from handlers and count Lua cycles',()=>{
  const r=threadReport(named,frames.replace('2200','60000'),walk,gcJobs,main,heap);
  assert.equal(r.detail.lua.cycles,6);
  assert.equal(r.detail.lua.cycleUs.p95,320);
  assert.equal(r.detail.lua.peakKiB,12525);
  assert.equal(r.detail.handlers.CLevel.calls,180);
  assert.equal(r.stalls[0].section.name,'network');
  assert.equal(r.stalls[0].handler.name,'CLevel');
  assert.equal(r.stalls[0].gc.us,11);
});
const nested=main.split('\n').map((line,i)=>i?line+',1,'+line.split(',').at(-1):line+',calls,peak_us')
  .concat(['1,section,events,60,1,60','1,part,spawn,55,4,44','1,part,event,5,1,5',
    '1,part,update,12,1,12','1,part,release,19,1,19','1,part,dispose,13,1,13','2,part,update,30,1,30']).join('\n');
test('Attribute frame totals and individual peaks without double-counting the parent',()=>{
  const r=threadReport(named,frames.replace('2200','60000'),walk,gcJobs,nested,heap);
  assert.deepEqual(r.stalls[0].part,{name:'spawn',calls:4,us:55,peak:44});
  assert.equal(r.detail.parts.update.frames,2);
  assert.equal(r.detail.parts.update.frameUs.max,30);
  assert.equal(r.detail.parts.spawn.calls,4);
  assert.equal(r.detail.parts.spawn.peakUs,44);
});
test('Break down spawn costs without adding grandchildren twice or relying on CSV order',()=>{
  const parts=nested+'\n1,part,load,8,2,6\n1,part,init,30,2,20\n1,part,binder,15,2,9\n1,part,create,25,2,17';
  const r=threadReport(named,frames.replace('2200','60000'),walk,gcJobs,parts,heap);
  assert.equal(r.stalls[0].part.us,55);
  assert.deepEqual(r.stalls[0].spawn.load,{us:8,calls:2,peak:6});
  assert.equal(r.detail.parts.binder.peakUs,9);
  const peak=threadReport(named,frames,walk,gcJobs,parts,heap).detail.spawnPeak;
  assert.equal(peak.tick,1);
  assert.equal(peak.us,55);
  assert.deepEqual(peak.unattributedUs,{spawn:0,create:17,init:15,binder:15});
  const audio=threadReport(named,frames,walk,gcJobs,parts+'\n1,part,collection,12,3,7',heap);
  assert.equal(audio.detail.spawnPeak.unattributedUs.binder,3);
  const voice=threadReport(named,frames,walk,gcJobs,parts+'\n1,part,sound_params,2,3,1\n1,part,sound_insert,6,3,3\n1,part,community,3,1,3',heap);
  assert.equal(voice.detail.spawnPeak.unattributedUs.binder,4);
  assert.throws(()=>threadReport(named,frames,walk,gcJobs,parts+'\n1,part,collection,16,3,7',heap));
  for(const bad of [parts+'\n1,part,entity,1,1,1',parts.replace('init,30','reload,30'),
    parts.replace('load,8,2,6','load,20,2,18'),parts+'\n1,part,restore,16,1,16',
    nested+'\n1,part,load,0,1,0'])
    assert.throws(()=>threadReport(named,frames,walk,gcJobs,bad,heap));
});
test('Compare the largest call batch independently of the longest elapsed time',()=>{
  const rows=nested+'\n2,section,events,60,1,60\n2,part,spawn,59,2,35\n2,part,init,50,2,31'+
    '\n2,part,binder,40,2,29\n2,part,collection,20,3,11\n1,part,init,15,2,8'+
    '\n1,part,binder,10,2,7\n1,part,collection,6,3,4';
  const {detail}=threadReport(named,frames,walk,gcJobs,rows,heap);
  assert.equal(detail.spawnPeak.tick,2);
  assert.equal(detail.parts.spawn.busiest.tick,1);
  const batch=detail.parts.collection.busiest;
  assert.deepEqual([batch.tick,batch.calls,batch.us,batch.peak],[1,3,6,4]);
});
test('Reject inconsistent parts, even if they fit within the overall frame',()=>{
  for(const bad of [nested.replace('spawn,55','spawn,56'),nested.replace('update,12','update,12,1'),
    nested.replace('55,4,44','55,0,44'),nested.replace('55,4,44','55,4,56'),nested.replace('55,4,44','55,4,12'),
    nested.replace('part,release','part,missing'),nested.replace('part,release','part,update'),
    nested.replace('events,60,1,60','events,60,1,61'),nested.replace('event,5,1,5','dispose,5,1,5')])
    assert.throws(()=>threadReport(named,frames,walk,gcJobs,bad,heap));
});
test('Reject incomplete or incoherent Lua and main traces',()=>{
  for(const bad of [heap.replace(',10,0,11',',1,0,11'),heap.replace(',10,0,11',',10,2,11'),
    heap.replace(',10,0,11',',10,0,450'),heap.replace('\n2,','\n1,'),heap.split('\n').slice(0,-1).join('\n')])
    assert.throws(()=>threadReport(named,frames,walk,gcJobs,main,bad));
  for(const bad of [main.replace('network,120','network,400'),main.replace('CInput,80','CInput,600'),
    main.replace('frame,CLevel','overflow,missing')])
    assert.throws(()=>threadReport(named,frames,walk,gcJobs,bad,heap));
});
