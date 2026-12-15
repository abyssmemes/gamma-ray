import test from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {readRoute,verifyPass} from './verify-pass.mjs';

const route=readFileSync(new URL('../worlds/yanov.route',import.meta.url),'utf8');
const at=readRoute(route);

test('Yanov road controls keep their native endpoints and a walkable grade',()=>{
  assert.deepEqual(at(348),[-119,19.72]);
  assert.deepEqual(at(1060),[-30,3]);
  for(let s=444;s<=888;s+=.25){
    const [x,y]=at(s);
    assert.ok(x>-124&&x<-72);
    assert.ok(Math.abs(y-at(s-.25)[1])<.1);
  }
  for(const bad of [route.replace('GRY1','GRY2'),route.replace('478 -99','465 -99'),route.replace('1060','1059')])
    assert.throws(()=>readRoute(bad));
});

const log=[
  '* Gamma pass: cut 0 faces 271 area 10608.000',
  '* Gamma pass: cut 1 faces 667 area 17165.821',
  '* Gamma R4 cut: normal buffer 10 faces 685 area 10608.0000',
  '* Gamma R4 cut: normal buffer 8 faces 1315 area 17165.8206',
  '* Gamma R4 cut: fast buffer 8 faces 657 area 10151.6832',
  '* Gamma R4 cut: fast buffer 9 faces 28 area 456.3168',
  '* Gamma R4 cut: fast buffer 6 faces 1315 area 17165.8206',
  '* Gamma pass: visual rim and fragments 16263',
  '* Gamma pass: new actor on Zaton road',
  '* Gamma atlas: details Jupiter',
  '* Gamma pass: arrived frame 6091',
].join('\n');
const samples=['frame,ms,actor,x,y,z,camX,camY,camZ,dirX,dirZ,owner,face,ground,material,sector,box,contacts,cached,draws'];
const active=['tick,world,objects,frame_us,renderer,paused'];
for(let s=348;s<=1060;s+=.125){
  const i=samples.length,[x,y]=at(s);
  const owner=s<=444?-1:s>=888?0:1;
  const box=s===444?5:s===888?6:1<<(owner+1);
  samples.push([i,i*33,0,x,y,-s,x,y+1.6,-s,0,-1,owner,14,y,4,s<618?115:268,box,3,3,i].join(','));
  active.push(i+',"zaton\\",1695,4230,4,0');
}
const trace=samples.join('\n'),frames=active.join('\n');
test('Yanov trace rejects skipped frames, a second actor, world changes and teleportation',()=>{
  assert.deepEqual(verifyPass(trace,log,frames,route).ownership,[-1,1,0]);
  const edit=(k,v)=>{
    const row=samples[1234].split(',');
    row[k]=v;
    return trace.replace(samples[1234],row.join(','));
  };
  for(const [k,v] of [[0,1235],[1,0],[2,1],[3,12],[6,12],[11,-1],[13,0],[15,268],[16,2]])
    assert.throws(()=>verifyPass(edit(k,v),log,frames,route));
  assert.throws(()=>verifyPass(trace,log,frames.replace(active[1244],''),route));
  assert.throws(()=>verifyPass(trace,log+'\n* Gamma atlas: site 1',frames,route));
  assert.throws(()=>verifyPass(trace,log.replace('10151.6832','1'),frames,route));
  assert.throws(()=>verifyPass(trace,log,frames,route,true));
});
