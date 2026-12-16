import test from 'node:test';
import assert from 'node:assert/strict';
import {stateChecksum,verifySteps,compareReplay,readTiming} from './verify-replay.mjs';

const revision=4016913710;
const gates={tick:10,waited:12,total:13,end:13,crossed:1,delivered:1};
const world=[{frame:0},{frame:1,tick:10,waited:12,closed:3,changes:2},{frame:2,tick:10,waited:13,closed:2,changes:3}];
const route=[0,1,2,3].map(n=>{
  const tick=10+n;
  const row={tick,attempt:n+1,frame:n?2:1,waited:13,travel:tick*80,closed:n?2:3,changes:n?3:2,
    near:n===1?0:1,task:n>1?12:0,crossed:n?1:0,delivered:+(n>1),far:+(n>=1),returned:+(n>1),
    x:100,y:20,z:tick*80};
  return {...row,checksum:stateChecksum(row,revision)};
});
test('Preserve stationary waits and allow several steps during one input frame',()=>{
  verifySteps(route,world,gates,revision);
  for(const bad of [route.slice(1),route.slice(0,3),route.map((s,i)=>i===1?{...s,frame:3}:s),
    route.map((s,i)=>i===1?{...s,checksum:0}:s),route.map((s,i)=>i===2?{...s,z:500}:s)])
    assert.throws(()=>verifySteps(bad,world,gates,revision));
  assert.throws(()=>verifySteps(route,world.slice(0,-1),gates,revision));
  assert.throws(()=>verifySteps(route,world,gates,revision+1));
});
const sample={mode:'0',world:world.map(w=>({...w,ownership:'06c354c5a7b1e0c5',positions:'c740989f91224a9b'})),
  terminals:['702133','667861'],revision,steps:4,frames:2,restored:'restore',route:'delivery'};
test('Reject mixed timing policies, stale builds and duplicate markers',()=>{
  const marker='* Gamma replay: stable timing ';
  assert.equal(readTiming(''),undefined);
  assert.equal(readTiming(marker+'0',false),false);
  assert.equal(readTiming(marker+'1\r\n',true),true);
  for(const bad of ['',marker+'0',marker+'11',marker+'1\n'+marker+'1'])
    assert.throws(()=>readTiming(bad,true));
  assert.throws(()=>compareReplay({...sample,stableTiming:true},{...sample,stableTiming:false}));
});
test('Locate the first misaligned native frame in each category',()=>{
  const other=structuredClone(sample);
  other.mode='auto';
  assert.deepEqual(compareReplay(sample,other),{});
  other.world[1].positions='c740989f91224a9c';
  other.world[2].positions='c740989f91224a9c';
  other.world[2].ownership='16c354c5a7b1e0c5';
  assert.deepEqual(compareReplay(sample,other),{positions:{first:1,count:2},ownership:{first:2,count:1}});
  for(const key of ['terminals','revision','steps','frames','restored','route'])
    assert.throws(()=>compareReplay(sample,{...sample,[key]:'changed'}));
});
