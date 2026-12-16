import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,readFileSync,writeFileSync,existsSync,rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {packScene} from './pack-scene.mjs';

function fixture(t){
  const dir=mkdtempSync(join(tmpdir(),'gamma-scene-'));
  t.after(()=>rmSync(dir,{recursive:true,force:true}));
  const scene=join(dir,'scene.json'),out=join(dir,'groups.grm');
  const write=(name,data)=>writeFileSync(join(dir,name),data);
  const vertices='v 0 0 1\nv 1 0 1\nv 1 1 1\nv 0 1 1\n';
  write('sample.mtl','newmtl copper\nKd .7 .3 .1\nKs .5 .5 .5\nNs 250');
  write('detail.obj','mtllib sample.mtl\nusemtl copper\n'+vertices+'vn 0 0 1\nf -4//1 -3//1 -2//1 -1//1\n');
  write('proxy.obj',vertices+'f 1 2 3\n');
  function pack(objects){
    writeFileSync(scene,JSON.stringify({version:1,objects}));
    return packScene(scene,out);
  }
  return {out,pack,write};
}
test('sorted cells, mixed proxy group, world transform, vertex material and no overwrite',t=>{
  const {out,pack}=fixture(t);
  const a={mesh:'detail.obj',position:[10,5,20],proxy:'proxy.obj',scale:2,yaw:90};
  const b={mesh:'detail.obj',position:[-1,2,5]};
  const c={mesh:'proxy.obj',position:[32,0,1]};
  assert.deepEqual(pack([a,b,c]),{cells:2,triangles:5,proxies:2});
  const data=readFileSync(out);
  assert.equal(data.toString('ascii',0,4),'GRM1');
  assert.deepEqual([4,8,12,16,44,48,52].map(i=>data.readUInt32LE(i)),[2,2079,6,0,2080,9,6]);
  const start=8+2*36+6*20;
  assert.deepEqual([0,4,8].map(i=>data.readFloatLE(start+i)),[8,5,20]);
  assert.deepEqual([...data.subarray(start+12,start+20)],[0,128,127,128,179,77,26,128]);
  assert.equal(data.length,start+15*20);
  assert.throws(()=>pack([b]),/EEXIST/);
  assert.deepEqual(readFileSync(out),data);
});
test('reject invalid geometry and clean up incomplete output',t=>{
  const {out,pack,write}=fixture(t);
  write('bad.obj','v 0 1 2\nf 1 2 3\n');
  const good={mesh:'detail.obj',position:[0,0,0]};
  assert.throws(()=>pack([good,{mesh:'bad.obj',position:[400,0,0]}]),/index/);
  assert.equal(existsSync(out),false);
  assert.throws(()=>pack([{...good,proxy:good.mesh}]),/fewer/);
  assert.throws(()=>pack([{...good,position:[8192,0,0]}]),/position/);
  assert.equal(existsSync(out),false);
});
