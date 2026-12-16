import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,readFileSync,writeFileSync,rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {packScene} from './pack-scene.mjs';
import {bakeProbes} from './pack-probes.mjs';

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
    bakeProbes(file,origin,size);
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
