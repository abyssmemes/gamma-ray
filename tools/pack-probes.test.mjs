import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,readFileSync,writeFileSync,rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {packScene} from './pack-scene.mjs';
import {bakeProbes} from './pack-probes.mjs';
import {imagePNG} from '../examples/lookout-materials.mjs';

test('GRI1 finds the first opaque wall across a brick boundary and honours instance rotation',t=>{
  const dir=mkdtempSync(join(tmpdir(),'gri-'));
  t.after(()=>rmSync(dir,{recursive:true,force:true}));
  const scene=join(dir,'test.json'),file=join(dir,'scene.grm');
  writeFileSync(join(dir,'wall.mtl'),'newmtl red\nKd 1 0 0\nnewmtl green\nKd 0 1 0\n');
  writeFileSync(join(dir,'wall.obj'),[
    'mtllib wall.mtl','v -2 -2 0','v 2 -2 0','v 2 2 0','v -2 2 0','usemtl red','f 1 2 3 4',
    'v -2 -2 -1','v 2 -2 -1','v 2 2 -1','v -2 2 -1','usemtl green','f 5 6 7 8'
  ].join('\n'));
  writeFileSync(scene,JSON.stringify({version:3,objects:[
    {mesh:'wall.obj',position:[0,4,4],yaw:90,proxy:false},
    {mesh:'wall.obj',position:[5,4,4],scale:.5,proxy:false}
  ]}));
  packScene(scene,file);
  const bake=(origin,size)=>{
    bakeProbes(file,origin,size,{legacy:true});
    return readFileSync(file+'.gri');
  };
  const combined=bake([-1,0,0],[2,1,1]);
  assert.equal(combined.toString('ascii',0,4),'GRI1');
  assert.equal(combined.length,32+2*24576);
  const face=(x,y,z,k)=>{
    const at=32+(x>=0?24576:0)+((x&7)+8*y+64*z)*48+k*8;
    return [...combined.subarray(at,at+8)];
  };
  const red=face(-1,4,4,0);
  assert.deepEqual(red.slice(0,3),[255,0,0]);
  assert.ok(red[3]>0&&red[4]<10);
  assert.deepEqual(face(1,4,4,1).slice(0,3),[0,255,0]);
  assert.deepEqual(face(5,4,3,4).slice(0,3),[255,0,0]);
  assert.equal(face(-8,4,4,0)[3],0);
  for(const x of [-1,0]){
    const at=32+(x+1)*24576;
    assert.deepEqual(bake([x,0,0],[1,1,1]).subarray(32),combined.subarray(at,at+24576));
  }
  assert.throws(()=>bake([0,0,0],[64,9,1]),/volume/);
});

// A 3 m high lower storey with a window in the X=0 wall, an open
// upper deck and an orthogonal partition. Crosses the X brick seam.
test('GRI2 partitions a two-storey room, preserves an opening and bakes the same edge halo per brick',t=>{
  const dir=mkdtempSync(join(tmpdir(),'gri2-'));
  t.after(()=>rmSync(dir,{recursive:true,force:true}));
  const scene=join(dir,'room.json'),file=join(dir,'room.grm');
  writeFileSync(join(dir,'room.mtl'),'newmtl wall\nKd .7 .7 .7\n');
  const obj=['mtllib room.mtl','usemtl wall'];
  function panel(a,b,c,d){
    for(const [x,y,z] of [a,b,c,d])obj.push('v '+[x,y,-z].join(' '));
    obj.push('f -4 -3 -2 -1');
  }
  const wall=(z0,z1,lo,hi)=>panel([0,lo,z0],[0,hi,z0],[0,hi,z1],[0,lo,z1]);
  wall(-1,3,0,3);wall(5,9,0,3);wall(3,5,0,1);wall(3,5,2.75,3);
  panel([-8,3,-1],[0,3,-1],[0,3,9],[-8,3,9]);
  panel([-8,0,6.2],[0,0,6.2],[0,3,6.2],[-8,3,6.2]);
  writeFileSync(join(dir,'room.obj'),obj.join('\n'));
  writeFileSync(scene,JSON.stringify({version:3,objects:[{mesh:'room.obj',position:[0,0,0],proxy:false}]}));
  packScene(scene,file);
  function bake(x,n){
    bakeProbes(file,[x,0,0],[n,1,1]);
    return readFileSync(file+'.gri');
  }
  const both=bake(-1,2);
  assert.equal(both.toString('ascii',0,4),'GRI2');
  assert.equal(both.length,32+2*28672);
  const at=(x,y,z)=>32+(x>=0?28672:0)+56*((x&7)+8*y+64*z);
  const edge=(x,y,z,axis)=>both.readUInt16LE(at(x,y,z)+2*axis);
  const sky=(x,y,z)=>255-both[at(x,y,z)+6];
  assert.equal(edge(-1,1,1,0),0x8888); // four blocked edges at half a metre
  assert.equal(edge(-1,1,3,0),0);      // same seam, inside the window
  assert.equal(edge(-1,1,2,0),0x0088); // window jamb
  assert.equal(edge(-3,2,2,1),0x8888); // upper floor
  assert.equal(edge(-3,1,5,2),0xbbbb); // partition at 0.7 m
  assert.ok(sky(-1,1,3)>sky(-1,1,1),'light enters through the window');
  assert.ok(sky(-1,1,3)>sky(-4,1,3),'the back of the room is darker');
  assert.equal(sky(-4,3,3),255);
  for(const x of [-1,0]){
    const begin=32+(x+1)*28672;
    assert.deepEqual(bake(x,1).subarray(32),both.subarray(begin,begin+28672));
  }
});

test('thin woody surfaces do not black out a whole sky voxel',t=>{
  const dir=mkdtempSync(join(tmpdir(),'canopy-'));
  t.after(()=>rmSync(dir,{recursive:true,force:true}));
  const scene=join(dir,'wood.json');
  writeFileSync(join(dir,'wood.png'),imagePNG(1,1,3,Buffer.from([81,71,52])));
  writeFileSync(join(dir,'wood.obj'),[
    'mtllib wood.mtl','usemtl wood','v -1 0 -.04','v 1 0 -.04','v 1 0 .04','v -1 0 .04',
    'vt 0 0','vt 1 0','vt 1 1','vt 0 1','f 1/1 2/2 3/3 4/4'
  ].join('\n'));
  writeFileSync(scene,JSON.stringify({version:3,objects:[{mesh:'wood.obj',position:[2.5,1,2.5],proxy:false}]}));
  function blocked(wood){
    const file=join(dir,'wood-'+wood+'.grm');
    writeFileSync(join(dir,'wood.mtl'),'newmtl wood\nKd 1 1 1\nmap_Kd wood.png\ngr_canopy '+wood+'\n');
    packScene(scene,file);
    bakeProbes(file,[0,0,0],[1,1,1]);
    return readFileSync(file+'.gri')[32+56*(2+64*2)+6];
  }
  const solid=blocked(0),twig=blocked(1);
  assert.ok(twig>0&&twig<solid,'wood retains partial sky visibility');
});
