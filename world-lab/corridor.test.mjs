import test from 'node:test';
import assert from 'node:assert/strict';
import CorridorAir from './corridor.js';

const sum=a=>a.reduce((s,x)=>s+x,0);
const inside=(c,a)=>a.reduce((s,x,i)=>s+(i%c.width<c.wall?x:0),0);
const height=(c,a)=>a.reduce((s,x,i)=>s+Math.floor(i/c.width)*x,0)/sum(a);
function run(c,n){
  for(let i=0;i<n;i++)c.step();
  return c;
}

test('Landing raises floor dust, gusts lift yard sand and dust, wet surfaces suppress both sources',()=>{
  const c=new CorridorAir();
  c.land();run(c,10);
  assert.ok(sum(c.dust)>0&&height(c,c.dust)>.5);
  assert.ok(c.grains.some(p=>!p.sand&&p.life&&p.y>1));
  assert.equal(sum(c.sand),0);
  const yard=new CorridorAir();
  yard.gust=90;run(yard,45);
  assert.ok(sum(yard.sand)>0&&sum(yard.dust)>0);
  assert.ok(yard.grains.some(p=>p.sand&&p.life&&p.y>0));
  assert.ok(height(yard,yard.sand)<height(yard,yard.dust));
  assert.equal(inside(yard,yard.dust),0);
  const wet=new CorridorAir();
  wet.wet=true;wet.gust=90;wet.land();run(wet,45);
  assert.equal(sum(wet.dust)+sum(wet.sand),0);
  assert.equal(wet.cursor,0);
});

test('The grain pool is bounded and particles stop at closed doors',()=>{
  const c=new CorridorAir();
  for(let i=0;i<20;i++)c.land();
  assert.equal(c.grains.length,320);
  const p=c.grains[0];
  Object.assign(p,{x:c.wall-.05,y:5,vx:1,vy:0});
  c.moveGrains();
  assert.ok(p.x<c.wall);
  c.door=true;p.vx=1;
  c.moveGrains();
  assert.ok(p.x>=c.wall);
  run(c,90);
  assert.ok(c.grains.every(p=>!p.life));
});

test('A second impulse disperses existing smoke without adding or erasing mass',()=>{
  const a=new CorridorAir(),b=new CorridorAir();
  for(const c of [a,b]){c.pulse();run(c,22)}
  const before=sum(a.smoke);
  a.impulse(40,14,2);
  run(a,10);run(b,10);
  assert.ok(Math.abs(sum(a.smoke)-before*.996**10)<1e-4);
  assert.ok(Math.abs(sum(a.smoke)-sum(b.smoke))<1e-4);
  assert.ok(a.smoke.reduce((s,x,i)=>s+Math.abs(x-b.smoke[i]),0)>1);
});

test('Only cells in the open doorway exchange density across the partition',()=>{
  for(const door of [true,false])for(const row of [5,25]){
    const c=new CorridorAir();
    c.door=door;
    c.smoke[row*c.width+c.wall-1]=1;
    c.step();
    assert.equal(c.smoke[row*c.width+c.wall]>0,door&&row<c.opening);
  }
});

test('A burst accumulates, then clears faster with the door open or extraction enabled',()=>{
  const amounts=[];
  for(const mode of ['closed','door','extract']){
    const c=new CorridorAir();
    c.door=mode==='door';c.extract=mode==='extract';
    c.pulse();run(c,6);
    const first=sum(c.smoke);
    for(let i=1;i<10;i++){c.pulse();run(c,6)}
    const peak=sum(c.smoke);
    assert.ok(peak>first*7);
    run(c,240);
    const left=inside(c,c.smoke);
    assert.ok(left>0&&left<peak);
    if(!c.door)assert.equal(left,sum(c.smoke));
    amounts.push(left);
  }
  assert.ok(amounts[1]<amounts[0]*.75&&amounts[2]<amounts[0]*.25);
});
