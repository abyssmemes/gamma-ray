import {test} from 'node:test';
import assert from 'node:assert/strict';
import {verifyGroves} from './verify-groves.mjs';
const base=`Gamma gate: clipped 42 faces
Gamma gate: main IB1 trimmed 2
Gamma gate: shadow IB0 trimmed 1
Gamma groves: 2000 north 8000 south, 7000 solid trunks, 11 basins
Gamma trail: 10000 native vegetation instances in 600 cells
Gamma trail: uploads 25 drops 3 drawn 99`;
const gpu=base+'\nGamma canopy: 7000 GPU crowns, 1401004 bytes\nGamma stands: 500 complete tree sources, 30 bushes, 50 mesh batches\nGamma canopy layout: 14000 parts 50 commands\nGamma canopy paging: 5500 peak parts 99 updates 32 cells retired 4 shrinks\nGamma canopy: 1020 submissions, peak 2100 indirect trees';
test('require actual GPU work in a survey, allow an explicit control',()=>{
  assert.equal(verifyGroves(gpu,{survey:true}).peak,2100);
  assert.equal(verifyGroves(base,{cpu:true}).gpuBytes,0);
  assert.throws(()=>verifyGroves(base));
  assert.throws(()=>verifyGroves(gpu,{cpu:true}));
  for(const v of [0,7001])assert.throws(()=>verifyGroves(gpu.replace('2100',String(v)),{survey:true}));
});
test('reconcile creation, retirement and peak memory',()=>{
  const report=gpu+'\nGamma near trees: 10000 placements 1100 peak 7000 created 6200 retired 180 on demand 800 live';
  const options={paging:true,survey:true};
  assert.equal(verifyGroves(report,options).near.peak,1100);
  for(const invalid of [gpu,report.replace('32 cells retired','0 cells retired'),report.replace('5500 peak','14000 peak'),report.replace('50 commands','49 commands'),report.replace('800 live','900 live'),report.replace('1100 peak','700 peak')])
    assert.throws(()=>verifyGroves(invalid,options));
});
test('reject a lost instance, empty forest, stale buffer or unopened gate',()=>{
  for(const [a,b] of [['10000','9999'],['2000 north','1 north'],['1401004','1'],['shadow IB','other']])
    assert.throws(()=>verifyGroves(gpu.replace(a,b)));
});
