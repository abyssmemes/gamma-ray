import assert from 'node:assert/strict';
import test from 'node:test';
import {verifyResidents} from './verify-residents.mjs';

const entry='* Gamma residents: enter 9007199254740993 slot 55 distance 62.23 feet -34.25 4.66 -1070.32';
const leave='* Gamma residents: leave 9007199254740993 poses 812 draws 125';
const start='* Gamma residents: offline 29';
const end='* Gamma residents: spread 2 separation 1.100 step 0.000\n* Gamma residents: peak 1 created 1 retired 1 moved 0 draws 125';
const station=[start,entry,'* Gamma pass: station saved frame 3980',leave,end].join('\n');
const back=[start,entry,leave,'* Gamma pass: returned frame 6310',end].join('\n');
test('Residents are released on departure and identified across processes',()=>{
  assert.equal(verifyResidents(station,back).restored,1);
  assert.equal(verifyResidents(back).visits,1);
});
test('A different resident cannot substitute for a saved ID',()=>{
  assert.throws(()=>verifyResidents(station,back.replaceAll('9007199254740993','9007199254740992')));
});
test('Detect a repeated ID, recycled slot and long distance activation',()=>{
  for(const extra of [entry,entry.replace('0993','0994'),entry.replace('55','56')])
    assert.throws(()=>verifyResidents(back.replace(entry,entry+'\n'+extra)));
  assert.throws(()=>verifyResidents(back.replace('62.23','125.1')));
});
test('Detect missing poses, no rendering, leaks, and counters that disagree with events',()=>{
  for(const bad of [back.replace('poses 812','poses 0'),back.replaceAll('draws 125','draws 0'),
    back.replace(leave,''),back.replace('peak 1','peak 2'),back.replace(end,''),
    back.replace(leave,'* Gamma pass: returned\n'+leave)])assert.throws(()=>verifyResidents(bad));
});
test('Reject overlap, an oversized step and shots without a visible resident',()=>{
  for(const bad of [back.replace('1.100','0.15'),back.replace('0.000','0.600'),
    back.replace('returned','residents ready')])assert.throws(()=>verifyResidents(bad));
});
