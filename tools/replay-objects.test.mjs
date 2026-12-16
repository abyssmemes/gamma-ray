import test from 'node:test';
import assert from 'node:assert/strict';
import {decodeObjects,differences,fingerprint} from './replay-objects.mjs';

const actor='0000000100000000',item='0000000100000001',zero='0000000000000000';
const row={kind:'actor',owner:zero,section:'12345678',x:-120000,y:5000,z:200,graph:16,node:65,goal:0,online:1};
const child={...row,owner:actor,kind:'other',x:0,y:0,z:0,graph:0,node:0,online:0};
const initial=new Map([[actor,row],[item,child]]);
const next=new Map([[actor,{...row,x:-119999}]]);
const csv=['frame,id,kind,owner,section,x,y,z,graph,node,goal,online',
  [0,actor,...Object.values(row)].join(','),[0,item,...Object.values(child)].join(','),
  [1,actor,...Object.values(next.get(actor))].join(','),'1,'+item+',removed'].join('\n');
const world=[fingerprint(initial),fingerprint(next)];
test('Restore a keyed delta stream and report exact changed coordinates',()=>{
  const decoded=decodeObjects(csv,world,new Set([0,1]));
  assert.deepEqual(decoded.get(0),initial);
  assert.deepEqual(decoded.get(1),next);
  const r=differences(decoded.get(0),decoded.get(1),'positions');
  assert.equal(r.count,2);
  assert.equal(r.kinds.actor,1);
  assert.equal(r.examples[0].actual.x,-119999);
  assert.equal(r.examples[1].actual,null);
});
test('Reject altered coordinates, missing removals, duplicate identifiers and extra frames',()=>{
  for(const changed of [csv.replace('-120000','120000'),csv.replace('1,'+item+',removed',''),
    csv.replace('0,'+item+',other','0,'+actor+',other'),csv.replace('1,'+item+',removed','1,'+actor+',removed'),
    csv+'\n2,'+actor+',removed'])
    assert.throws(()=>decodeObjects(changed,world,new Set([0,1])));
});
test('IDs retain all bits and iteration order never enters a fingerprint',()=>{
  assert.deepEqual(fingerprint(new Map([...initial].reverse())),world[0]);
  assert.notEqual(fingerprint(new Map([['fe00000000000001',row]])).identities,
    fingerprint(new Map([['fe00000000000002',row]])).identities);
});
