import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {compile, Residency, ghostAt} from './world.mjs';
const sample=()=>JSON.parse(readFileSync(new URL('./sample.world.json',import.meta.url),'utf8'));
const layers=['collision','navigation','entities','surface'];

test('Одна дорога, три независимых пересечения, единый владелец точек на стыке',()=>{
  const {locate,chunkCount}=compile(sample());
  assert.equal(chunkCount,8);
  const positions=[-0.01,0,32,64,128].map(x=>locate([x,0,16]));
  assert.deepEqual(positions.map(p=>p.chunk),['-1,0','0,0','0,0','0,0','1,0']);
  assert.deepEqual(positions.map(p=>p.region),['floodplain','floodplain','plateau','plateau','plateau']);
  assert.deepEqual(positions.map(p=>p.tile),['west','west','west','east','east']);
  assert.equal(locate([-256,0,-128]).chunk,'-2,-1');
  assert.throws(()=>locate([256,0,16]),/outside/);
});

test('Смена размера чанка не меняет регион, навигацию и ID объектов',()=>{
  const data=sample();
  const before=compile(data);
  data.chunkSize=64;
  const after=compile(data);
  assert.equal(after.chunkCount,32);
  const stable=({id,region,tile})=>({id,region,tile});
  assert.deepEqual(before.placements.map(stable),after.placements.map(stable));
  assert.notEqual(before.placements[1].chunk,after.placements[1].chunk);
});

for (const [label,edit,pattern] of [
  ['наложение районов',w=>w.regions[1].rect[0]=31,/overlap/],
  ['зазор между областями AI',w=>w.navTiles[1].rect[0]=65,/gap/],
  ['нет прохода',w=>w.passages=[],/disconnected/],
  ['недоступная ступень',w=>w.passages[0].b[1]=2,/walk passage/],
  ['перепутаны стороны',w=>w.passages[0].from='east',/endpoints/],
  ['повторный ID',w=>w.entities[0].id=w.entities[1].id,/duplicate/],
  ['объект за пределами',w=>w.entities[0].position[0]=300,/outside/]
]) test('Сборка отклоняет ошибку — '+label,()=>{
  const w=sample();
  edit(w);
  assert.throws(()=>compile(w),pattern);
});

test('Поздний ответ и отмена старой задачи не влияют на новый запрос',()=>{
  const r=new Residency(), key='0,0';
  const old=r.request(key);
  r.cancel(old);
  const current=r.request(key);
  r.cancel(old);
  for (const layer of layers) assert.equal(r.finish(old,layer),false);
  for (const layer of layers.slice(1)) r.finish(current,layer);
  r.publish();
  assert.equal(r.canEnter(key),false);
  assert.equal(r.finish(current,'collision'),true);
  assert.equal(r.canEnter(key),false);
  r.publish();
  assert.equal(r.canEnter(key),true);
});

test('Рабочая версия остаётся доступной при замене и отмене, старая выгрузка безопасна',()=>{
  const r=new Residency(), key='1,0';
  const first=r.request(key);
  for (const l of layers) r.finish(first,l);
  r.publish();
  const cancelled=r.request(key);
  r.finish(cancelled,'surface');
  r.publish();
  assert.ok(r.canEnter(key));
  r.cancel(cancelled);
  assert.ok(r.canEnter(key));
  const next=r.request(key);
  for (const l of layers) r.finish(next,l);
  r.publish();
  r.retire(first);
  assert.ok(r.canEnter(key));
  r.retire(next);
  assert.equal(r.canEnter(key),false);
});

test('Фантом проходит стык без загрузки чанка и исчезает при несовпадении ревизии',()=>{
  const {locate}=compile(sample());
  const clip={revision:'abc',frames:[[0,-1,0,16],[100,1,0,16]]};
  const at=(t,rev='abc')=>ghostAt(clip,rev,t,locate,k=>k==='0,0');
  assert.equal(at(10),null);
  assert.deepEqual(at(50),[0,0,16]);
  assert.equal(at(50,'other'),null);
  assert.equal(at(200),null);
  clip.frames[1][0]=0;
  assert.equal(at(0),null);
  clip.frames[1]=[100,100,0,16];
  assert.equal(at(50),null);
});
