import test from 'node:test';
import assert from 'node:assert/strict';
import {compileTerrain,validateTerrain,scene} from './terrain.mjs';
import {verifyTerrain} from './verify-terrain.mjs';

const sample=compileTerrain();
test('Two independent grids and their transition share exact attributes at both borders',()=>{
  const report=validateTerrain(sample);
  assert.deepEqual(report.triangles,[32768,8192,32768]);
  assert.equal(report.samples,258);
  assert.ok(report.gradeDelta<.05);
  assert.deepEqual(sample,compileTerrain());
});
test('Editing the ridge rebuilds the transition, preserving the independent southern grid',()=>{
  const edited=structuredClone(scene);
  edited.north.offsets=Array.from({length:129},(_,j)=>Array.from({length:129},(_,i)=>
    .48*Math.exp(-(((i-70)/19)**2+((j-128)/16)**2))));
  const output=compileTerrain(edited);
  assert.ok(!output[0].equals(sample[0]));
  assert.ok(!output[1].equals(sample[1]));
  assert.ok(output[2].equals(sample[2]));
  assert.throws(()=>validateTerrain([output[0],sample[1],sample[2]]),/Split boundary/);
});
test('A changed normal, gap, missing triangle or invalid height fails compilation',()=>{
  const transition=Buffer.from(sample[1]);
  const firstNormal=16+129*33*12+8192*16;
  transition.writeFloatLE(-transition.readFloatLE(firstNormal),firstNormal);
  assert.throws(()=>validateTerrain([sample[0],transition,sample[2]]),/Split boundary/);
  const broken=Buffer.from(sample[0]);
  broken.writeUInt32LE(9,16+129*129*12);
  assert.throws(()=>validateTerrain([broken,sample[1],sample[2]]),/topology/);
  const changed=structuredClone(scene);changed.south.heights[0][2]=NaN;
  assert.throws(()=>compileTerrain(changed),/Invalid controls/);
  const wrong=structuredClone(scene);wrong.north.offsets=[[]];
  assert.throws(()=>compileTerrain(wrong),/Invalid sculpt/);
});
test('The verifier follows the local triangle across both terrain seams in both directions',()=>{
  function csv(reverse,corrupt=false){
    const lines=['tick,actor,x,y,z,cameraY,package,localFace,surface,box,sector,contacts,cached,draws,probes'];
    for(let tick=0;tick<=176;tick++){
      const z=reverse?450+tick*.25:494-tick*.25,x=255.7+.341*(z-494),p=z>480?0:z>464?1:2;
      const u=(x-216)*2,v=([544,480,464][p]-z)*2,col=Math.floor(u),row=Math.floor(v);
      const f=u-col,g=v-row,top=f+g<=1,a=row*129+col;
      const height=id=>sample[p].readFloatLE(20+id*12);
      const y=top?height(a)*(1-f-g)+height(a+1)*f+height(a+129)*g:
        height(a+130)*(f+g-1)+height(a+1)*(1-g)+height(a+129)*(1-f);
      const id=(row*128+col)*2+Number(!top);
      const box=z===480?3:z===464?6:1<<p;
      lines.push([tick,0,x,y,z,y+1.6,p,id+(corrupt&&tick===64?22:0),y,box,115,7,7,tick,1024].join(','));
    }
    return lines.join('\n');
  }
  for(const reverse of [false,true]){
    assert.equal(verifyTerrain(csv(reverse),sample,reverse).maxGroundMm<=1,true);
    assert.throws(()=>verifyTerrain(csv(reverse,true),sample,reverse),/outside local/);
  }
});
