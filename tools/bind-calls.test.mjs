import test from 'node:test';
import assert from 'node:assert/strict';
import {bindingCosts} from './bind-calls.mjs';

const report={detail:{parts:{binder:{busiest:{tick:9,calls:20,us:120}}}}};
const log=[
  '* Gamma binder batch: frame 8 entries 4 calls 1 lost 0',
  '* Gamma binder call: frame 8 calls 1 total 300 select 50 peak 300 object.other',
  '* Gamma binder batch: frame 9 entries 20 calls 15 lost 0',
  '* Gamma binder call: frame 9 calls 10 total 30 select 11 peak 5 object.read',
  '* Gamma binder call: frame 9 calls 1 total 43 select 4 peak 43 global.update',
  '* Gamma binder call: frame 9 calls 4 total 22 select 5 peak 8 object.read'
].join('\r\n');
test('Group native methods by label on the busiest binder frame',()=>{
  const result=bindingCosts(report,log);
  assert.equal(result.us,95);
  assert.equal(result.remainderUs,25);
  assert.equal(result.methods.length,2);
  assert.deepEqual(result.methods[0],{name:'object.read',calls:14,us:52,selectUs:16,peakUs:8});
});
test('Reject incomplete, ambiguous or overlapping native dispatch measurements',()=>{
  for(const wrong of [log+log,'',log.replace('15 lost 0','15 lost 1'),log.replace('entries 20','entries 21'),
    log.replace('calls 15','calls 14'),log.replace('peak 8','peak 4'),log.replace('select 11','select 31'),
    log.replace('total 43 select 4 peak 43','total 99 select 4 peak 99')])
    assert.throws(()=>bindingCosts(report,wrong));
  assert.throws(()=>bindingCosts({},log));
});
