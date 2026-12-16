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
test('Separate unused templates from pooled and checked out instances at every menu',()=>{
  const marker='* Gamma models: bases 15 idle 13 refs 4 registered 4 pooled 4 queued 0 invalid 0\r\n'+
    '* Gamma meshes: buffers 26 bytes 12000 idle 9000 rigs 530 idle_rigs 410 linked 0\r\n';
  const sample=log.replaceAll('workers 0\r\n','workers 0\r\n'+marker).replace('bytes 12000','bytes 11600');
  const read=text=>verifyPool(text,2,['--models']);
  assert.equal(read(sample).sessions[0].models.instances,0);
  const live=sample.replace('pooled 4','pooled 3');
  assert.equal(verifyPool(live,2).sessions[0].models.instances,1);
  assert.throws(()=>read(live),/checked out/);
  assert.throws(()=>read(sample.replace('refs 4','refs 5')),/Unaccounted/);
  assert.deepEqual(read(sample).modelRanges.meshBytes,{min:11600,max:12000,delta:400});
  for(const [from,to] of [['queued 0','queued 2'],['invalid 0','invalid 1'],['pooled 4','pooled 5'],['refs 4','refs 1'],
    ['idle 13','idle 16'],['buffers 26','buffers 0'],['idle 9000','idle 12001'],['idle_rigs 410','idle_rigs 531']])
    assert.throws(()=>read(sample.replace(from,to)));
  assert.throws(()=>read(log));
  assert.throws(()=>read(sample.replace(marker,'')));
});
test('Rain buffers and both splash lists are reset even across a dry level',()=>{
  const line='* Gamma R4: rain slots 64 drops 0 before 7168 after 0 active 0\r\n';
  const sample=log.replaceAll('workers 0\r\n','workers 0\r\n'+line)
    .replace('drops 0 before 7168','drops 40 before 10000');
  const read=text=>verifyPool(text,2,['--rain']);
  assert.deepEqual(read(sample).sessions.map(s=>s.rain.drops),[40,0]);
  for(const bad of [log,sample.replace('slots 64','slots 32'),sample.replace('after 0','after 64'),
    sample.replace('active 0','active 1'),sample.replace('before 7168','before 0')])
    assert.throws(()=>read(bad));
});
test('Persist all console rows including the tail across multiple disconnects',()=>{
  let text='render é\r\n'.repeat(4200),retired=0;
  for(const n of [1,2]){
    const [start,menu]=world(n).split('* Gamma pool: menu');
    text+=start;
    const rows=text.split('\n').length-1-retired;
    let hash=2166136261;
    for(const b of Buffer.from(text,'latin1'))hash=Math.imul(hash^b,16777619)>>>0;
    retired+=rows-4096;
    text+='* Gamma history: rows '+rows+' kept 4096 retired '+retired+' before 65536 after 32768 disk '+text.length+' hash '+hash+'\r\n';
    text+='* Gamma pool: menu'+menu;
  }
  const read=s=>verifyPool(s,2,['--history']);
  assert.equal(read(text).sessions[1].history.retired,retired);
  for(const bad of [log,text.replace('render é','render e'),text.replace('kept 4096','kept 4097'),
    text.replace('after 32768','after 65536'),text.replace('retired 110','retired 109'),text+'! Gamma history: failure'])
    assert.throws(()=>read(bad));
});
test('A disconnect drains scheduled work and returns the storage of all empty queues',()=>{
  const line='* Gamma scheduler: pending 102 cancelled 80 regular 0 realtime 0 left 0 before 4096 after 0\r\n';
  const rows=log.replaceAll('workers 0\r\n','workers 0\r\n'+line);
  const read=text=>verifyPool(text,2,['--scheduler']);
  assert.deepEqual(read(rows).sessions[1].scheduler,{pending:102,cancelled:80,before:4096});
  for(const field of ['regular','realtime','left','after'])
    assert.throws(()=>read(rows.replace(field+' 0',field+' 1')));
  for(const invalid of [log,rows.replace('pending 102','pending 0'),rows.replace('before 4096','before 0'),
    rows+line,rows+'! Gamma scheduler: active update at disconnect'])assert.throws(()=>read(invalid));
});
test('Every requested lifecycle check must run even when the build has no matching events',()=>{
  for(const flag of ['--heap','--trim','--indices','--spatial','--draws','--compiler','--typo'])
    assert.throws(()=>verifyPool(log,2,[flag]));
});
test('Navigation stops before the level indices are destroyed',()=>{
  const line='* Gamma indices: cover points 100 scratch 1024 retained 0\r\n* Gamma indices: moving live 0 retained 0\r\n';
  const sample=log.replaceAll('workers 0\r\n','workers 0\r\n'+line);
  const read=text=>verifyPool(text,2,['--indices']);
  assert.deepEqual(read(sample).sessions[1].indices,{coverPoints:100,scratch:1024});
  for(const bad of [log,sample.replace('100 scratch','0 scratch'),sample.replace('1024','256'),
    sample.replace('moving live 0','moving live 2'),sample.replace('retained 0','retained 1'),
    line+sample.replace(line,'')])assert.throws(()=>read(bad));
});
test('Both spatial pools must relinquish empty buffers at each disconnect',()=>{
  const scene='* Gamma spatial: scene cached 93 live 0 invalid 0 before 800 after 0\r\n';
  const physics='* Gamma spatial: physics cached 12 live 0 invalid 0 before 96 after 0\r\n';
  const sample=log.replaceAll('workers 0\r\n','workers 0\r\n'+scene+physics);
  const check=text=>verifyPool(text,2,['--spatial']);
  assert.deepEqual(check(sample).sessions[1].spatial.physics,{cached:12,live:0,before:96});
  for(const bad of [log,sample.replace(physics,''),sample.replace('invalid 0','invalid 1'),sample.replace('live 0','live 1'),
    sample.replace('after 0','after 8'),sample.replace('before 800','before 0'),sample.replace('before 96','before 95'),
    sample.replace(scene+physics,physics+scene)])assert.throws(()=>check(bad));
});
test('Shader compiler collection stays balanced at each unload',()=>{
  const text=log.replaceAll('workers 0\r\n','workers 0\r\n* Gamma R4: compiler before 500 first 400 after 300 stack 0 us 170\r\n');
  assert.equal(verifyPool(text,2).sessions[1].shaderVm.afterKiB,300);
  for(const invalid of [log,text.replace('stack 0','stack 1'),text.replace('first 400','first 0')])
    assert.throws(()=>verifyPool(invalid,2,['--compiler']));
});
test('R4 releases populated draw tables once per world after the worker barrier',()=>{
  const rows=log.replaceAll('workers 0\r\n','workers 0\r\n* Gamma R4: pass storage before 1024 after 0\r\n');
  assert.equal(verifyPool(rows,2,['--draws']).sessions[1].drawBytes,1024);
  for(const bad of [log,rows.replace('1024','0'),rows.replace('after 0','after 64'),rows.replace('pass storage','missing')])
    assert.throws(()=>verifyPool(bad,2,['--draws']));
});
const detailed=log.replace(/\* Gamma pool: (loaded|menu) (\d+)/g,(prefix,stage,world)=>{
  const n=Number(world);
  return [
    '* Gamma heap: '+stage+' '+n+' small -5 medium '+n+' large 100 blocks 5 alloc '+(n+5)+' free '+n+' resize 3 fail 0',
    '* Gamma pages: '+stage+' '+n+' private 65536 mapped 8192 heap 1 allocated 5000 committed 8000 handles 55',
    prefix
  ].join('\r\n');
});
test('Keep signed allocator deltas separate from heap occupancy and process usage',()=>{
  const report=verifyPool(detailed,2,['--heap']);
  assert.equal(report.sessions[0].menu.xrBytes,96);
  assert.equal(report.menuDelta.xrBytes,1);
  assert.equal(report.menuDelta.bytes,0);
  assert.equal(report.menuDelta.handles,0);
  const partial=detailed.replace('heap 1 allocated 5000 committed 8000','heap 0 allocated 0 committed 0');
  assert.equal(verifyPool(partial,2,['--heap']).sessions[0].loaded.heapAllocated,null);
});
test('Require coherent heap boundaries and monotonic operation counts',()=>{
  for(const bad of [log,detailed.replace('blocks 5','blocks 4'),detailed.replace('resize 3','resize 4'),
    detailed.replace('pages: menu 1','pages: menu 2'),detailed.replace('allocated 5000','allocated 9000'),
    detailed.replace('handles 55','handles 0'),detailed.replace('small -5','small 99999999999999999999')])
    assert.throws(()=>verifyPool(bad,2,['--heap']));
});
test('Measure heap optimization within a single menu, retaining negative deltas',()=>{
  const sample=detailed.replace(/(\* Gamma heap: menu (\d+)[^\n]*\n[^\n]*\n\* Gamma pool: menu [^\r\n]*)/g,(all,line,n)=>
    line.replaceAll('menu','before').replace('1100000000',n==='1'?'1100000100':'1099999970').replace('committed 8000','committed 9000')+
    '\n* Gamma pool: trim '+n+' ok 1 error 0 us 250\n'+line);
  const report=verifyPool(sample,2,['--trim']);
  assert.equal(report.trim.privateSaved.min,-30);
  assert.equal(report.trim.privateSaved.max,100);
  assert.equal(report.trim.committedSaved.median,1000);
  assert.equal(report.trim.us.samples,2);
  for(const bad of [detailed,sample.replace('trim 1','trim 2'),sample.replace('ok 1','ok 0'),
    sample.replace('error 0','error 1'),sample.replace('before 1','before 2')])
    assert.throws(()=>verifyPool(bad,2,['--trim']));
});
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
