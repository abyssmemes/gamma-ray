import {test} from 'node:test';
import assert from 'node:assert/strict';
import {summarize} from './frames.mjs';
const header='tick,world,objects,frame_us,renderer,paused\n';
test('Separate gameplay from warm-up, menu and paused frames',()=>{
  const csv=header+[
    '1,"menu",0,500000,4,0','2,"zaton\\",12,999999,4,0',
    '3,"zaton\\",20,6000,4,0','4,"zaton\\",22,51001,4,0',
    '5,"zaton\\",22,100000,4,1','6,"test,zone",1,4000,4,0'
  ].join('\r\n');
  const [zaton,other]=summarize(csv,2);
  assert.deepEqual(zaton,{world:'zaton',renderer:4,activeFrames:3,sampleCount:2,
    firstTick:3,lastTick:4,lastObjects:22,p50ms:6,p95ms:51.001,p99ms:51.001,maxMs:51.001,over50ms:1});
  assert.equal(other.world,'test,zone');
});
test('Reject incomplete or invalid traces and diagnostics without a level',()=>{
  assert.throws(()=>summarize(header+'1,"dx11-probe",0,23,0,0'),/No active/);
  assert.throws(()=>summarize(header+'2,"menu",0,2,4,0\n1,"z",1,3,4,0'),/tick/);
  assert.throws(()=>summarize(header+'1,"z",10,4'),/CSV/);
  assert.throws(()=>summarize(header,0),/sample/);
});
