import {test} from 'node:test';
import assert from 'node:assert/strict';
import {verifyGroves} from './verify-groves.mjs';
const base=`Gamma gate: clipped 42 faces
Gamma gate: main IB1 trimmed 2
Gamma gate: shadow IB0 trimmed 1
Gamma groves: 2000 north 8000 south, 7000 solid trunks, 11 basins
Gamma trail: 10000 native vegetation instances in 600 cells
Gamma trail: uploads 25 drops 3 drawn 99`;
const gpu=base+'\nGamma canopy: 7000 GPU crowns, 448016 bytes\nGamma canopy: 1020 submissions, peak 2100 indirect trees';
test('require actual GPU work in a survey, allow an explicit control',()=>{
  assert.equal(verifyGroves(gpu,{survey:true}).peak,2100);
  assert.equal(verifyGroves(base,{cpu:true}).gpuBytes,0);
  assert.throws(()=>verifyGroves(base));
  assert.throws(()=>verifyGroves(gpu,{cpu:true}));
  for(const v of [0,7001])assert.throws(()=>verifyGroves(gpu.replace('2100',String(v)),{survey:true}));
});
test('reject a lost instance, empty forest, stale buffer or unopened gate',()=>{
  for(const [a,b] of [['10000','9999'],['2000 north','1 north'],['448016','1'],['shadow IB','other']])
    assert.throws(()=>verifyGroves(gpu.replace(a,b)));
});
