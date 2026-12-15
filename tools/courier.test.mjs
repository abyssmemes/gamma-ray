import {test} from 'node:test';
import assert from 'node:assert/strict';
import {verifyCourier} from './verify-courier.mjs';

const log=`* Gamma nav: path 1380 gates 171 1069 length 812.046
* Gamma courier: waiting at 10150 (-30.00 3.50 -1060.00)
* Gamma courier: task held 10150
* Gamma courier: corridor 20302 steps deliveries 1
* Gamma courier: cycles 1 1 1 1
* Gamma courier: retire poses 1877 animation 1875 draws 7207
* Gamma courier: cycles 1 1 1 1
* Gamma courier: waiting at 20288 (-118.03 19.72 -347.90)
* Gamma courier: retire poses 1403 animation 1371 draws 6307
* Gamma courier: id 1497452033 tick 20288 created 2 retired 2 deliveries 1
* Gamma pass: body ready frame 3508 progress 0.00`;

test('one courier with two separate animated visits',()=>{
  assert.equal(verifyCourier(log.replaceAll('\n','\r\n')).visits.length,2);
});
for(const [old,value] of [
  ['task held 10150','task held 10151'],['20302','20200'],['cycles 1','cycles 0'],['draws 6307','draws 0'],
  ['animation 1875','animation 0'],['1497452033','2'],['tick 20288','tick 20289'],
  ['retired 2','retired 1'],['retired 2 deliveries 1','retired 2 deliveries 2'],
  ['body ready','body failed'],['waiting at','cycles 1 1 1 1\n* Gamma courier: waiting at']
])test('reject invalid courier log at '+old,()=>{
  assert.throws(()=>verifyCourier(log.replace(old,value)),assert.AssertionError);
});
