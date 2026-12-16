import test from 'node:test';
import assert from 'node:assert/strict';
import {summarizeStacks} from './spawn-stacks.mjs';

const report={detail:{spawnPeak:{tick:500,calls:99,phases:{binder:{us:34000}}}}};
const log=[
  '* Gamma spawn stacks: frame 490 rows 1 dropped 0',
  '* Gamma spawn sample: frame 490 weight 12 state I unrelated',
  '* Gamma spawn stacks: frame 500 rows 3 dropped 0',
  '* Gamma spawn sample: frame 500 weight 2 state I run a:50|entry a:4',
  '* Gamma spawn sample: frame 500 weight 1 state C native|run a:50',
  '* Gamma spawn sample: frame 500 weight 1 state I run a:50|other b:1'
].join('\r\n');
test('Only weight LuaJIT samples at the busiest measured spawn batch',()=>{
  const result=summarizeStacks(report,log);
  assert.equal(result.tick,500);
  assert.equal(result.packets,99);
  assert.equal(result.samples,4);
  assert.deepEqual(result.states,{I:3,C:1});
  assert.deepEqual(result.leaves,{'run a:50':3,native:1});
  assert.equal(result.paths['run a:50|entry a:4'],2);
});
test('Reject lost, ambiguous, empty and truncated spawn traces',()=>{
  for(const bad of [log.replace('3 dropped 0','3 dropped 1'),log+log,
    log.replace('weight 2','weight 0'),log.replace('rows 3','rows 4'),'',
    '* Gamma spawn stacks: frame 500 rows 0 dropped 0'])
    assert.throws(()=>summarizeStacks(report,bad));
  assert.throws(()=>summarizeStacks({},log));
});
