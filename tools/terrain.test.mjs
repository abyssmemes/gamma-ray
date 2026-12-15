import test from 'node:test';
import assert from 'node:assert/strict';
import {compileTerrain,validateTerrain,scene} from './terrain.mjs';
import {verifyCut,verifyTerrain} from './verify-terrain.mjs';

test('The terrain cut must agree in physics and both render paths and use the selected sources',()=>{
  const log=[
    '* Gamma cut: 922 native faces, 12800.0000 square metres',
    '* Gamma cut: 1014 transition triangles',
    '* Gamma R4 cut: 1044 transition triangles',
    '* Gamma R4 cut: normal buffer 10 faces 941 area 10819.0171',
    '* Gamma R4 cut: normal buffer 11 faces 301 area 1980.9829',
    '* Gamma R4 cut: fast buffer 8 faces 237 area 695.2621',
    '* Gamma R4 cut: fast buffer 9 faces 1005 area 12104.7379',
    '* Gamma cut: 12800 columns, 1792 edge pairs, max delta 0.002728',
  ].join('\n');
  assert.equal(verifyCut(log).edgeDeltaMm,2.73);
  for(const value of ['12800.0000','1980.9829','695.2621','0.002728','1044','1014'])
    assert.throws(()=>verifyCut(log.replace(value,'100')));
  assert.throws(()=>verifyCut(log,true),/sources/);
  const joined=log+'\n* Gamma link: Zaton 216 544 Jupiter 160 576 samples 16641+16641 lift 3.700 3.984';
  assert.equal(verifyCut(joined,true).link,true);
  assert.throws(()=>verifyCut(joined),/sources/);
});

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
  function csv(reverse,corrupt=false,link=false){
    const lines=['tick,actor,x,y,z,cameraY,package,localFace,surface,box,sector,contacts,cached,draws,probes'];
    if(link)lines[0]+=',ya,yb,yc';
    for(let tick=0;tick<=176;tick++){
      const z=reverse?450+tick*.25:494-tick*.25,x=255.7+.341*(z-494),p=z>480?0:z>464?1:2;
      const u=(x-216)*2,v=([544,480,464][p]-z)*2,col=Math.floor(u),row=Math.floor(v);
      const f=u-col,g=v-row,top=f+g<=1,a=row*129+col;
      const height=id=>sample[p].readFloatLE(20+id*12);
      const y=top?height(a)*(1-f-g)+height(a+1)*f+height(a+129)*g:
        height(a+130)*(f+g-1)+height(a+1)*(1-g)+height(a+129)*(1-f);
      const id=(row*128+col)*2+Number(!top);
      const box=z===480?3:z===464?6:1<<p;
      const delta=link?2.2:0;
      const rowData=[tick,0,x,y+delta,z,y+delta+1.6,p,id+(corrupt&&tick===64?22:0),y+delta,box,115,7,7,tick,1024];
      if(link)rowData.push(...(top?[a,a+1,a+129]:[a+129,a+1,a+130]).map(i=>height(i)+delta));
      lines.push(rowData.join(','));
    }
    return lines.join('\n');
  }
  for(const reverse of [false,true]){
    assert.equal(verifyTerrain(csv(reverse),sample,reverse).maxGroundMm<=1,true);
    assert.throws(()=>verifyTerrain(csv(reverse,true),sample,reverse),/outside local/);
    const linked=csv(reverse,false,true);
    assert.ok(verifyTerrain(linked,sample,reverse,'Straight',true).maxGroundMm<=1);
    assert.throws(()=>verifyTerrain(linked,sample,reverse),/trace/);
    assert.throws(()=>verifyTerrain(linked.replace(/,[\d.]+$/m,',100'),sample,reverse,'Straight',true),/vertex height/);
  }
});
