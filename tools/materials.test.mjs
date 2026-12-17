import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,readFileSync,writeFileSync,existsSync,rmSync} from 'node:fs';
import {join} from 'node:path';
import {tmpdir} from 'node:os';
import {imagePNG} from '../examples/lookout-materials.mjs';
import {packScene} from './pack-scene.mjs';

function setup(t){
  const dir=mkdtempSync(join(tmpdir(),'gamma-pbr-'));
  t.after(()=>rmSync(dir,{recursive:true,force:true}));
  const file=join(dir,'source.json'),out=join(dir,'scene.grm');
  const write=(path,value)=>writeFileSync(join(dir,path),value);
  const objects=[-40,40].map(x=>({mesh:'wall.obj',position:[x,0,0]}));
  write('source.json',JSON.stringify({version:2,objects}));
  const obj='mtllib wall.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nvt 1 0\nvt 0 1\nusemtl brick\n';
  const draw='f 1/1 2/2 3/3';
  write('wall.obj',obj+draw);
  write('wall.mtl','newmtl brick\nKd 1 1 1\nPm 0.5\nmap_Kd base.png\nnorm normal.png\nmap_Pr r.png\nmap_Pm m.png\nmap_AO ao.png\nmap_Ke e.png\n');
  const base=imagePNG(2,1,3,Buffer.from([0,0,0,255,255,255]));
  write('base.png',base);
  write('normal.png',imagePNG(2,1,3,Buffer.from([128,128,255,128,128,255])));
  write('r.png',imagePNG(2,1,1,Buffer.from([0,255])));
  write('m.png',imagePNG(2,1,1,Buffer.from([10,90])));
  write('ao.png',imagePNG(2,1,1,Buffer.from([250,50])));
  write('e.png',imagePNG(2,1,3,Buffer.from([255,0,0,0,255,0])));
  return {out,pack:()=>packScene(file,out),write,base,obj};
}
test('GRM2 shares one PBR chain across cells, preserves UV, linear light and roughness energy',t=>{
  const {pack,out}=setup(t);
  assert.deepEqual(pack(),{cells:2,triangles:2,proxies:0});
  const b=readFileSync(out),offset=8+2*36;
  assert.equal(b.toString('ascii',0,4),'GRM2');
  assert.equal(b.readFloatLE(offset+32+20),1);
  assert.equal(b.readFloatLE(offset+64+24),1);
  const end=offset+6*32;
  assert.deepEqual([0,4,8,12].map(i=>b.readUInt32LE(end+i)),[1,2,1,63]);
  assert.equal(b.readFloatLE(end+20),.5);
  const data=b.subarray(end+36);
  assert.equal(data.length,36);
  assert.deepEqual([...data.subarray(0,16)],[0,0,0,250,255,255,255,50,128,128,0,10,128,128,255,90]);
  assert.deepEqual([...data.subarray(24)],[188,188,188,150,128,128,180,50,188,188,0,0]);
});
test('porosity is a material flag and does not allocate another texture plane',t=>{
  const {pack,out,write}=setup(t);
  write('wall.mtl','newmtl brick\ngr_porous 2');
  assert.throws(pack,/0 or 1/);
  write('wall.mtl','newmtl brick\ngr_porous 1');
  assert.throws(pack,/requires a diffuse map/);
  write('wall.mtl','newmtl brick\nmap_Kd base.png\ngr_porous 1\nmap_Pr r.png');
  pack();
  const b=readFileSync(out),pos=8+2*36+6*32+4;
  assert.equal(b.readUInt32LE(pos+8),512|1|4);
  assert.equal(b.length-pos-32,3*8);
});
test('Neon uses a standalone untextured emission descriptor',t=>{
  const {write,pack,out}=setup(t);
  const pos=8+2*36+6*32+4;
  const neon='newmtl brick\ngr_neon 1\n';
  write('wall.mtl',neon);
  assert.throws(pack,/nonzero emission/);
  write('wall.mtl',neon+'Ke 12 0.1 16');
  pack();
  const b=readFileSync(out);
  assert.equal(b.readUInt32LE(pos+8),2048);
  assert.equal(b.readFloatLE(pos+28),16);
  assert.equal(b.length,pos+32);
});
test('Neon with a radiance map keeps its mip chain',t=>{
  const {write,pack,out}=setup(t);
  const pos=8+2*36+6*32+4;
  write('wall.mtl','newmtl brick\ngr_neon 1\nmap_Ke e.png');
  pack();
  const c=readFileSync(out);
  assert.equal(c.readUInt32LE(pos+8),2048|32);
  assert.equal(c.length-pos-32,3*12);
});
test('GRM3 grass packs per-stem pivots in local centimetres and reserves zero for unmarked meshes',t=>{
  const {pack,out,write,obj}=setup(t);
  write('source.json',JSON.stringify({version:3,objects:[{mesh:'wall.obj',position:[4,0,2],yaw:45,scale:2,proxy:false}]}));
  const plant='newmtl brick\nmap_Kd base.png\ngr_grass 1\n';
  const face='f 1/1 2/2 3/3\n';
  write('wall.mtl',plant);
  assert.throws(pack,/requires gr_wind/);
  write('wall.mtl',plant+'gr_wind 1\ngr_canopy 1');
  assert.throws(pack,/without gr_canopy/);
  write('wall.mtl',plant+'gr_wind 1');
  write('wall.obj',obj+'#gr_root 1.28 0\n'+face);
  assert.throws(pack,/root X Z/);
  write('wall.obj',obj+'#gr_root -.29 .16\n'+face+'#gr_root 0 -1.27\n'+face+'#gr_root\n'+face);
  pack();
  const data=readFileSync(out),base=16+36+36+24;
  for(let i=0;i<9;i++){
    const start=base+i*32;
    assert.deepEqual([data[start+15],data[start+19]],[[99,112],[128,255],[0,0]][Math.floor(i/3)]);
  }
  assert.equal(data.readUInt32LE(base+9*32+4+8),1024|128|1);
});
test('bad UV, damaged PNG and inconsistent resolutions do not leave a partial GRM',t=>{
  const {pack,out,write,base,obj}=setup(t);
  const bad=Buffer.from(base);bad[bad.length-1]^=1;
  write('base.png',bad);
  assert.throws(pack,/PNG/);
  write('base.png',imagePNG(1,1,1,Buffer.from([255])));
  assert.throws(pack,/same dimensions/);
  write('wall.obj',obj+'f 1/1 2/1 3/1');
  assert.throws(pack,/Degenerate normal map/);
  write('wall.obj',obj+'f 1 2 3');
  assert.throws(pack,/needs UVs/);
  assert.equal(existsSync(out),false);
});
