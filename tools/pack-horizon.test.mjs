import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtempSync,writeFileSync,readFileSync,rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {pack} from './pack-horizon.mjs';

test('GRH1 preserves shared boundaries, coarse samples and the outer halo',()=>{
  const dir=mkdtempSync(join(tmpdir(),'gamma-height-'));
  try{
    const src=join(dir,'ramp.r16'),out=join(dir,'ramp.grh');
    const raw=Buffer.alloc(65*65*2);
    for(let i=0;i<65*65;++i)raw.writeUInt16LE(i,2*i);
    writeFileSync(src,raw);
    assert.equal(pack(src,out,.05,-10).pages,5);
    const data=readFileSync(out);
    const point=(tile,x,z)=>data.readUInt16LE(16+2*(tile*37*37+(z+2)*37+x+2));
    assert.equal(data.toString('ascii',0,4),'GRH1');
    for(let z=0;z<=32;++z){
      for(let k=-2;k<=2;++k)assert.equal(point(1,32+k,z),point(2,k,z));
      assert.equal(point(1,z,32),point(3,z,0));
    }
    assert.equal(point(0,20,24),point(4,8,16));
    assert.equal(point(1,-2,-1),0);
    assert.equal(point(4,34,34),65*65-1);
    assert.throws(()=>pack(src,out,.05,-10),/EEXIST/);
    writeFileSync(src,Buffer.alloc(128));
    assert.throws(()=>pack(src,out,.05,-10),/R16/);
  }finally{rmSync(dir,{recursive:true,force:true});}
});
