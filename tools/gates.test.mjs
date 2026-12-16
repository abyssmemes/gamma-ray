import test from 'node:test';
import assert from 'node:assert/strict';
import {verifyGates} from './verify-gates.mjs';

const save=`* Gamma access: change 1 link 1 open 0 mask 1 tick 60 waited 0
* Gamma access: change 2 link 2 open 0 mask 3 tick 60 waited 0
* Gamma access: hold link 1 tick 1496 near 1 delivered 0 waited 1
* Gamma access: checkpoint tick 1496 waited 500 mask 3 actor -107.1 24.8 -420.3
* Game gamma_gate_check.scop is successfully saved
* Gamma pass: access saved`;
const resume=`* Game gamma_gate_check is successfully loaded
* Gamma nav: path 1380 gates 171 1069 length 812.046
* Gamma access: restored tick 1496 waited 500 mask 3 actor -107.1 24.81 -420.3
* Gamma access: hold link 1 tick 1496 near 1 delivered 0 waited 501
* Gamma access: change 3 link 1 open 1 mask 2 tick 1496 waited 520
* Gamma access: cross 1 link 1 tick 1497 held 20 waited 520 delivered 0
* Gamma access: hold link 2 tick 8000 near 0 delivered 0 waited 521
* Gamma access: change 4 link 2 open 1 mask 0 tick 8000 waited 540
* Gamma access: change 5 link 1 open 0 mask 1 tick 8000 waited 540
* Gamma access: cross 2 link 2 tick 8001 held 20 waited 540 delivered 0
* Gamma access: change 6 link 2 open 0 mask 3 tick 10155 waited 540
* Gamma access: hold link 2 tick 12301 near 0 delivered 10151 waited 541
* Gamma access: change 7 link 2 open 1 mask 1 tick 12301 waited 560
* Gamma access: cross 3 link 2 tick 12302 held 20 waited 560 delivered 10151
* Gamma access: hold link 1 tick 18805 near 1 delivered 10151 waited 561
* Gamma access: change 8 link 1 open 1 mask 0 tick 18805 waited 580
* Gamma access: cross 4 link 1 tick 18806 held 20 waited 580 delivered 10151
* Gamma access: final tick 18806 changes 8 delivered 1 far 1 near 1
* Gamma pass: access ready`;

test('Two graph links block both directions before and after a native save',()=>{
  assert.equal(verifyGates(save).mask,3);
  assert.equal(verifyGates(save,resume).total,580);
});
for(const [old,value] of [
  ['waited 500','waited 501'],['actor -107.1','actor -119.2'],['mask 3','mask 0'],
  ['held 20','held 19'],['tick 1497','tick 1496'],['cross 2','cross 3'],
  ['change 6','change 5'],['waited 561','waited 560'],['near 0','near 1'],
  ['delivered 10151','delivered 0'],['delivered 1 far','delivered 2 far']
])test('Reject incorrect resumed gate sequence at '+old,()=>{
  assert.throws(()=>verifyGates(save,resume.replace(old,value)));
});
