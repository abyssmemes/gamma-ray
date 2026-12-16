import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,writeFileSync,readFileSync,rmSync,existsSync} from 'node:fs';
import {join} from 'node:path';
import {tmpdir} from 'node:os';
import {packScene} from './pack-scene.mjs';

function fixture(t){
  const dir=mkdtempSync(join(tmpdir(),'grm3-'));
  t.after(()=>rmSync(dir,{recursive:true,force:true}));
  const scene=join(dir,'scene.json'),out=join(dir,'level.grm');
  // An intact quad with a very small extra feature. Texture coordinates on
  // the main face must survive automatic reduction and the -Z conversion.
  writeFileSync(join(dir,'house.obj'),[
    'v 0 0 1','v 4 0 1','v 4 5 1','v 0 5 1','v .02 0 1','v .02 .01 1',
    'vt 0 0','vt 1 0','vt 1 1','vt 0 1','f 1/1 2/2 3/3 4/4','f 1 5 6'
  ].join('\n'));
  writeFileSync(join(dir,'artist.obj'),'v 0 0 0\nv 4 0 0\nv 0 5 0\nf 1 2 3\n');
  return {out,pack(objects){
    writeFileSync(scene,JSON.stringify({version:3,objects}));
    return packScene(scene,out);
  }};
}
test('one source mesh, two cells, auto group and artist override',t=>{
  const {pack,out}=fixture(t);
  const a={mesh:'house.obj',position:[10,3,50],yaw:90,scale:2};
  const b={mesh:'./house.obj',position:[54,0,37],proxy:'artist.obj'};
  const c={mesh:'house.obj',position:[400,0,40],proxy:false};
  assert.deepEqual(pack([a,b,c]),{cells:2,meshes:2,placements:3,triangles:3,proxies:3});
  const data=readFileSync(out),u=i=>data.readUInt32LE(i);
  assert.equal(data.toString('ascii',0,4),'GRM3');
  assert.deepEqual([4,8,12,20,56].map(u),[2,2,3,9,9]);
  const first=16+2*36,second=first+36+48,start=second+36+24;
  assert.deepEqual([first+4,first+8,second+4,second+8].map(u),[2,1,1,0xffffffff]);
  assert.deepEqual([first+36,first+60,second+36].map(u),[0,0,0]);
  assert.equal(data.readFloatLE(first+56),2);
  assert.equal(data.readFloatLE(start+8),-1);
  assert.equal(data.readFloatLE(start+9*32+32+20),1);
  assert.equal(data.readFloatLE(start+15*32),54);
  assert.equal(u(start+18*32),1);
});
test('resident detail families keep stable mesh and material indices',t=>{
  const {pack,out}=fixture(t);
  const one={mesh:'house.obj',position:[0,0,0],proxy:false,lod:{family:1,level:0}};
  const two={...one,mesh:'artist.obj',lod:{family:1,level:2}};
  assert.throws(()=>pack([one,{...two,lod:one.lod}]),/Duplicate detail/);
  assert.throws(()=>pack([one,{...one,lod:two.lod}]),/Inconsistent detail/);
  assert.throws(()=>pack([{...one,lod:{family:1,level:3}}]),/Invalid detail/);
  pack([one,two]);
  const b=readFileSync(out);
  assert.equal(b.readUInt16LE(26),4);
  assert.equal(b.readUInt16LE(62),6);
  assert.ok(b.readUInt16LE(24)>0);
});

test('repeated placements share a local mesh with no unnecessary far duplicate',t=>{
  const {pack,out}=fixture(t);
  const items=Array.from({length:100},(_,x)=>({mesh:'artist.obj',position:[x,0,0]}));
  assert.deepEqual(pack(items),{cells:1,meshes:1,placements:100,triangles:1,proxies:0});
  assert.equal(readFileSync(out).length,16+36+36+100*24+3*32+4+32);
});
test('reject degenerate scale and a non-reducing authored proxy',t=>{
  const {pack,out}=fixture(t);
  const a={mesh:'house.obj',position:[0,0,0]};
  assert.throws(()=>pack([{...a,scale:0}]),/transform/);
  assert.throws(()=>pack([{...a,proxy:'house.obj'}]),/fewer/);
  assert.equal(existsSync(out),false);
});
