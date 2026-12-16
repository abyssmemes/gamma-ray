import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,rmSync,writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {png} from '../tools/materials.mjs';
import {imagePNG} from './lookout-materials.mjs';
import {mossBark} from './marsh-moss.mjs';

test('Moss cover follows wrapped OBJ UVs and changes the PBR channels together',t=>{
  const root=mkdtempSync(join(tmpdir(),'gamma-bark-'));
  t.after(()=>rmSync(root,{recursive:true,force:true}));
  const w=128,h=256;
  const write=(name,bytes)=>writeFileSync(join(root,name),bytes);
  write('test.png',imagePNG(w,h,3,Buffer.alloc(w*h*3,70)));
  write('test-n.png',imagePNG(w,h,3,Buffer.alloc(w*h*3,Buffer.from([128,128,255]))));
  const sample=mossBark(join(root,'test'),write);
  const [base,n,rough,ao,mask]=['base','normal','rough','ao','mask'].map(name=>{
    const map=png(join(root,'mossBark-'+name+'.png'));
    assert.deepEqual([map.w,map.h],[w,h]);
    return map.data;
  });
  let bare=0,dense=0,shaded=0,relief=0;
  for(let i=0;i<w*h;i++){
    const u=(i%w+.5)/w,v=1-(Math.floor(i/w)+.5)/h;
    assert.equal(sample(u-1,v+3),mask[i]/255);
    assert.ok(n[3*i+2]>=128);
    if(mask[i]===255){
      assert.ok(rough[i]>=239);
      if(ao[i]<240)shaded++;
      if(Math.abs(n[3*i]-128)>5)relief++;
      assert.ok(base[3*i+1]>base[3*i+2]);
      dense++;
    }else if(!mask[i]&&rough[i]===212){
      assert.equal(ao[i],255);
      bare++;
    }
  }
  assert.ok(dense>100&&bare>dense&&shaded>100&&relief>100);
});
