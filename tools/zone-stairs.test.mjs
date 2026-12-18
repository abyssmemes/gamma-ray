import {test} from 'node:test';
import assert from 'node:assert/strict';
import {stairs} from './zone-stairs.mjs';
const layout='threshold 2 4 10 -7 103 10 -120 103';
const sample=(side,x,z,y)=>[0,side,side?4:2,x,z,y,1,11,side?621:437].join(',');
const rows=[];
for(const i of [0,1])for(let x=-2;x<=2;x++)for(let z=-1;z<=1;z++)
  rows.push(sample(i,10+x*.25,100+z*.25,i?-119.77:.4));
const csv=rows.join('\n');
test('choose surveyed tread elevations and both real sector IDs',()=>{
  assert.equal(stairs(layout,csv),'GRS 1 10 100 0.4 -119.77 60 437 621\n');
});
test('refuse a ceiling, incomplete survey, displaced shaft or bad floor',()=>{
  assert.throws(()=>stairs(layout,csv+'\n'+sample(1,10,100,-118)),/Blocked/);
  assert.throws(()=>stairs(layout,rows.slice(1).join('\n')),/Insufficient/);
  assert.throws(()=>stairs(layout.replace('10 -120','12 -120'),csv),/misaligned/);
  assert.throws(()=>stairs(layout,csv.replace('0.4,1','0.5,1')),/Uneven/);
});
