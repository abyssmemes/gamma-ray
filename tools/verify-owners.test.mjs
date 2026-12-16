import test from 'node:test';
import assert from 'node:assert/strict';
import {owners} from './verify-owners.mjs';

const csv=['world,module,offset,bytes,blocks','2,xrGame.dll,12,123,2','3,xrGame.dll,12,123,2',
  '4,xrGame.dll,12,123,2','4,xrCore.dll,12,123,1','4,xrCore.dll,12,14,2'].join('\n');
test('Group retained allocations by module, caller and originating session',()=>{
  const r=owners(csv,4);
  assert.deepEqual(r.worlds.at(-1),{world:4,bytes:397,blocks:5});
  assert.equal(r.sites.length,2);
  assert.deepEqual(r.repeated,[{module:'xrGame.dll',offset:12,bytes:738,blocks:6}]);
});
test('Reject invalid, duplicated or missing allocation groups',()=>{
  for(const text of [csv.replace('2,xr','1,xr'),csv.replace('12,14','12,123'),csv.replace('12,123','0,123'),
      csv.replace('xrGame.dll','unknown'),csv.replace('123','9007199254740991'),csv.replace('123','-1'),
      csv.replace('123','0'),csv.replace('xrCore.dll','../other.dll'),csv.split('\n').slice(0,3).join('\n')])
    assert.throws(()=>owners(text,4));
});
