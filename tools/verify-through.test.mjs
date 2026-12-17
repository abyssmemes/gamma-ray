import {test} from 'node:test';
import assert from 'node:assert/strict';
import {through} from './verify-through.mjs';

const log=['Gamma pass: new actor on Zaton road','Gamma pass: arrived',
  'Gamma transit: arrived','Gamma crossing: blocked probes 0'].join('\n');
function route(){
  return [0,1,2].map(i=>{
    const header=(i?'tick':'frame')+',actor,x,y,z,node,total,'+(i?'package':'owner');
    const lines=[header];
    for(let j=0;j<1000;j++){
      const z=-348-(i*1000+j)*.8;
      const owner=i===0?(j<200?-1:j<800?1:0):i===1?0:j===999?2:5;
      lines.push([j+1,0,0,0,z,j,999,owner].join(','));
    }
    return lines.join('\n');
  });
}
test('Both route joins and the real destination are required',()=>{
  const traces=route(),result=through(log,traces);
  assert.equal(result.frames,3000);
  assert.ok(result.joins.every(v=>Math.abs(v-.8)<.001));
  assert.throws(()=>through(log,[traces[0],traces[1].split('\n').filter((_,i)=>i!==1).join('\n'),traces[2]]),/Discontinuity/);
  assert.throws(()=>through(log,[traces[0],traces[1],traces[2].slice(0,-1)+'5']),/Outside Pripyat/);
  assert.throws(()=>through(log+'\nGamma tour: jupiter',traces),/route markers/);
  assert.throws(()=>through(log,[traces[0],traces[1].replace('\n58,0,','\n58,5,'),traces[2]]),/Discontinuity/);
});
