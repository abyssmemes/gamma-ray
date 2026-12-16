import test from 'node:test';
import assert from 'node:assert/strict';
import {dispatchSample,summarizeDispatch} from './verify-dispatch.mjs';

const log='command line -gamma_threads -gamma_yanov -gamma_smoke\r\n'+
  '* Gamma release batch: frame 4 retiring 50 active 500 sleeping 100\r\n'+
  '* Gamma release batch: frame 12 retiring 4 active 50 sleeping 25\r\n'+
  '* Gamma release batch: frame 12 retiring 2 active 48 sleeping 23\r\n'+
  '* Gamma release: direct 10 forwarded 2 override 1\r\n';
const sample=text=>dispatchSample(text,'frame\n12\n13\n','header\n12,part,release,442,2,260\n',
  'tick,world,objects,frame_us\n12,z,71,4000\n',false);

test('Release work excludes startup and accumulates every retiring group in one frame',()=>{
  const r=sample(log);
  assert.deepEqual(r.audit,{direct:10,forwarded:2});
  assert.deepEqual(r.largest,{tick:12,calls:2,retiring:6,pairs:442,releaseUs:442,frameUs:4000,nsPerPair:1000});
  for(const bad of [log.replace('direct 10','direct 0'),log.replace('override 1','override 0'),
    log.replace('frame 12','frame 14'),log.replace('retiring 4','retiring 80'),
    log.replace('-gamma_threads','-gamma_threads -gamma_legacy_release'),log+log])
    assert.throws(()=>sample(bad));
});
test('Release comparison uses equal sample counts and medians per dispatch mode',()=>{
  const runs=[true,false].flatMap(legacy=>[10,18,50].map(t=>({legacy,largest:{releaseUs:t,frameUs:2*t,nsPerPair:t,pairs:3},
    total:{p95:t,p99:t+1},over50ms:0})));
  assert.equal(summarizeDispatch(runs).legacy.largestFrameUs,36);
  assert.equal(summarizeDispatch(runs).direct.p99Us,19);
  assert.throws(()=>summarizeDispatch(runs.slice(1)));
  assert.throws(()=>summarizeDispatch([...runs.slice(1),runs[5]]));
});
