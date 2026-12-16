import test from 'node:test';
import assert from 'node:assert/strict';
import {callers,checkIndices,checkSupplyDescriptors,checkRainBuffers} from './verify-callers.mjs';

const allocations='world,module,offset,bytes,blocks\n2,xrGame.dll,7,65536,3\n3,xrCore.dll,4,65535,2\n';
const stacks='group,module,offset,frame,world,bytes,blocks\n'+
  '1,xrGame.dll,7,0,2,65536,2\n1,xrGame.dll,15,1,2,65536,2\n'+
  '2,xrGame.dll,7,0,2,65536,1\n2,unknown,0,1,2,65536,1\n';
const tsv='module\toffset\tsymbol\tfile\tline\nxrGame.dll\t15\tOwner\towner.cpp\t8\n';

test('Count a large allocation once even when several callers share an allocator',()=>{
  const report=callers(allocations,stacks,3,tsv);
  assert.equal(report.sites,3);
  assert.equal(report.resolved,1);
  assert.deepEqual(report.groups.map(g=>g.total),[131072,65536]);
  assert.equal(report.groups[0].frames[1].name,'Owner');
  assert.equal(report.groups[1].frames[1].name,undefined);
});
test('Reject missing groups, broken chains, excess blocks and stale symbols',()=>{
  for(const bad of [stacks.replace('15,1','15,2'),stacks.replace('7,0','8,0'),
    stacks.replace('65536,2','65536,4'),stacks.replace('15,1,2','15,1,3'),
    stacks.split('2,xrGame.dll,7,0')[0],stacks.replace('2,xrGame.dll','4,xrGame.dll')])
    assert.throws(()=>callers(allocations,bad,3));
  assert.throws(()=>callers(allocations,stacks,3,tsv.replace('15','16')));
});
test('A later frame can identify a retained index in the final world',()=>{
  checkIndices(callers(allocations,stacks,3,tsv));
  for(const name of ['CQuadTree<CCoverPoint>::all','xr_new<CQuadTree<moving_object>,T>']){
    const report=callers(allocations,stacks,3,tsv.replace('Owner',name));
    report.groups[0].world=3;
    assert.throws(()=>checkIndices(report),/131072 bytes from world 3/);
  }
});
test('An exact extra size supplements the large block census',()=>{
  const more=stacks+'3,xrCore.dll,4,0,3,65535,2\n';
  const report=callers(allocations,more,3,undefined,65535);
  assert.equal(report.groups.length,3);
  assert.equal(report.extraSize,65535);
  for(const bytes of [0,536,65536,-1,1.5])assert.throws(()=>callers(allocations,more,3,undefined,bytes));
  assert.throws(()=>callers(allocations,stacks,3,undefined,65535),/missing/);
  assert.equal(callers(allocations,stacks,3,undefined,536).groups.length,2);
});
test('Reject retained temporary descriptors and names only for the affected caller chain',()=>{
  const stack=(...names)=>({groups:[{world:2,total:536,frames:names.map(name=>({name}))}]});
  const chain=['CLevel::spawn_item','CInventoryOwner::spawn_supplies'];
  for(const name of ['Item::server_object','CSE_Abstract::set_name_replace']){
    assert.throws(()=>checkSupplyDescriptors(stack(name,...chain)),/temporary inventory/);
    checkSupplyDescriptors(stack(name,chain[0],'Other'));
    checkSupplyDescriptors(stack(name,'Other',chain[1]));
    assert.throws(()=>checkSupplyDescriptors(stack(name,chain[0])),/Incomplete inventory/);
  }
  checkSupplyDescriptors(stack('Other',...chain));
});
test('No selected survivors requires an empty, reconciled stack table',()=>{
  const csv='world,module,offset,bytes,blocks\n3,xrGame.dll,7,32,1\n';
  const header='group,module,offset,frame,world,bytes,blocks\n';
  const names='module\toffset\tsymbol\tfile\tline\n';
  const empty=callers(csv,header,3,names,536);
  assert.equal(empty.groups.length,0);
  checkSupplyDescriptors(empty);
  assert.throws(()=>callers(csv,header,3,names,32),/missing/);
  assert.throws(()=>callers(csv,header,3,tsv,536),/Stale/);
  const unknown=callers(csv,header+'1,xrGame.dll,7,0,3,32,1\n',3,names,32);
  assert.throws(()=>checkSupplyDescriptors(unknown),/Missing game symbol/);
});
test('Only attribute weather arrays through their allocating owner',()=>{
  const stack=(...names)=>({groups:[{world:4,frames:names.map(name=>({name}))}]});
  for(const [type,owner] of [['Item','dxRainRender::Render'],['Particle','CEffect_Rain::p_create']]){
    const buffer='std::vector<CEffect_Rain::'+type+',xalloc<T>>';
    assert.throws(()=>checkRainBuffers(stack(buffer,owner)),/weather storage/);
    checkRainBuffers(stack(buffer,'Other'));
    checkRainBuffers(stack('GlobalCache',owner));
  }
});
