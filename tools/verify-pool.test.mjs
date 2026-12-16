import test from 'node:test';
import assert from 'node:assert/strict';
import {verifyPool} from './verify-pool.mjs';

function world(n){
  return [
    '* Gamma nav: workers 4 terminals 702133 667861 search_us 12000 verified 1',
    '* Gamma nav: approach_us 2200 candidates 396 812',
    '* Gamma nav: journey revision 4016913710 ticks 20302 saves 6 delivered 1 far 1 near 1',
    '* Gamma pool: loaded '+n+' private 4200000000 resident 2800000000 dxgi 1 local 2150000000 budget 6765895680',
    '* Gamma pass: navigation ready frame 150 progress 0.00',
    '* Gamma pool: closed '+n+' entered 1 exited 1 published 0 workers 0',
    '* Gamma pool: menu '+n+' private 1100000000 resident 700000000 dxgi 1 local 400000000 budget 6765895680'
  ].join('\r\n')+'\r\n';
}
const log=world(1)+world(2);
test('Measure memory at stable world and menu boundaries, preserve unavailable DXGI',()=>{
  const r=verifyPool(log,2);
  assert.equal(r.sessions.length,2);
  assert.equal(r.sessions[0].loaded.budget,6765895680);
  assert.equal(r.sessions[1].menu.local,400000000);
  const absent=log.replaceAll(/dxgi 1 local \d+ budget \d+/g,'dxgi 0 local 0 budget 0');
  assert.equal(verifyPool(absent,2).sessions[0].loaded.budget,null);
});
test('Reject missed shutdown, stale results, changed route or invalid statistics',()=>{
  for(const bad of [world(1),log+world(3),world(2)+world(1),
    log.replace('entered 1','entered 0'),log.replace('exited 1','exited 0'),log.replace('published 0','published 1'),
    log.replace('workers 0','workers 1'),log.replace('menu 1','menu 2'),log.replace('loaded 2','loaded 1'),
    log.replace('budget 6765895680','budget 0'),log.replace('dxgi 1','dxgi 0'),
    log.replace('private 4200000000','private 0'),log.replace('workers 4','workers 2'),
    log.replace('revision 4016913710','revision 4016913711'),log.replace('396 812','394 812'),
    log.replace('verified 1','verified 0'),log+'! Gamma nav: rejected'])
    assert.throws(()=>verifyPool(bad,2));
});
