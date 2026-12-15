import test from 'node:test';
import assert from 'node:assert/strict';
import {mesh,encode,cuts,toWorld,levels,colors} from './seam.mjs';
import {verifySeam} from './verify-seam.mjs';

test('Three GRP2 packages are deterministic and all indexed faces have area',()=>{
  for(let i=0;i<3;i++){
    const data=mesh(i), bytes=encode(i,data);
    assert.deepEqual(bytes,encode(i,mesh(i)));
    assert.equal(bytes.toString('ascii',0,4),'GRP2');
    assert.equal(bytes.readUInt32LE(4),i);
    assert.equal(bytes.length,16+12*bytes.readUInt32LE(8)+16*bytes.readUInt32LE(12));
    for(const [i,j,k,m] of data.faces){
      const [p,q,r]=[i,j,k].map(x=>data.vertices[x]);
      const [a,b,c]=q.map((v,n)=>v-p[n]),[x,y,z]=r.map((v,n)=>v-p[n]);
      assert.ok(Math.hypot(b*z-c*y,c*x-a*z,a*y-b*x)>1e-5);
      assert.ok(colors[m]);
    }
  }
});

test('Both levels meet exactly at both boundaries, without a vertical cap inside the road',()=>{
  for(let i=1;i<=2;i++){
    const s=cuts[i];
    for(const part of [mesh(i-1),mesh(i)]){
      for(const y of levels){
        for(const x of [-4.5,4.5])assert.ok(part.vertices.some(v=>v.every((n,j)=>n===toWorld([x,y,s])[j])));
      }
      for(const face of part.faces){
        const pts=face.slice(0,3).map(n=>part.vertices[n]);
        if(pts.every(([x,,z])=>Math.abs(-.28*(x-255.703)-.96*(z-549)-s)<.001)){
          assert.ok(pts.every(([x,,z])=>Math.abs(-.96*(x-255.703)+.28*(z-549))>3));
        }
      }
    }
  }
});

function trace(change=()=>{}){
  const rows=['tick,actor,x,y,z,s,lateral,cameraY,package,surface,ceiling,boxMask,visible,sector,draws,occlusion'];
  for(let i=0;i<=110;i++){
    const s=i/10,[x,y,z]=toWorld([0,24.2,s]);
    const p=s<4?0:s<9?1:2;
    const box=Math.abs(s-4)<.4?3:Math.abs(s-9)<.4?6:1<<p;
    const row=[i,0,x,y,z,s,0,25.8,p,24.2,-100,box,7,115,i+1,1];
    change(row,i);
    rows.push(row.join(','));
  }
  return rows.join('\n');
}
test('Acceptance rejects holes, wrong floors, missing visibility, sector changes and unrendered geometry',()=>{
  assert.equal(verifySeam(trace(),'Bridge').frames,111);
  for(const [column,value] of [[1,99],[3,19],[7,22],[8,0],[9,20.55],[10,23.82],[11,0],[13,42],[15,0]]){
    assert.throws(()=>verifySeam(trace((row,i)=>{if(i===50)row[column]=value;}),'Bridge'));
  }
  for(const col of [12,14])assert.throws(()=>verifySeam(trace(r=>r[col]=0),'Bridge'));
  assert.throws(()=>verifySeam(trace(),'Gallery'));
  assert.throws(()=>verifySeam(trace(),'Bridge','Left'));
});
