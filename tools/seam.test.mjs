import test from 'node:test';
import assert from 'node:assert/strict';
import {mesh,encode,cuts,toWorld,levels,colors,roomText,gallery} from './seam.mjs';
import {verifySeam,headerLine,decodePackages} from './verify-seam.mjs';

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

function trace(change=()=>{},lower=false){
  const rows=[headerLine];
  for(let i=0;i<=110;i++){
    const s=i/10,[x,y,z]=toWorld([0,24.2,s]);
    const p=s<4?0:s<9?1:2;
    const box=Math.abs(s-4)<.4?3:Math.abs(s-9)<.4?6:1<<p;
    const sector=lower&&p===1?118:115;
    const view=!lower?9:i<=40?27:i<=90?39:9;
    const mask=(2<<p)-1;
    const row=[i,0,x,lower?20.55:y,z,s,0,lower?22:25.8,p,lower?20.55:24.2,lower?23.82:-100,box,7,sector,i+1,1,s,0,sector,115,118,view,15,
      100,30,100+p*10+2,2,mask,mask];
    change(row,i);
    rows.push(row.join(','));
  }
  return rows.join('\n');
}
test('Equal local face IDs stay separate and geometric hits cannot substitute for solver contacts',()=>{
  const run=verifySeam(trace(),'Bridge');
  assert.equal(run.cached,7);
  assert.equal(run.terrainFaces,100);
  for(const [col,value] of [[23,130],[24,4],[25,99],[26,-1],[27,1],[28,0]]){
    assert.throws(()=>verifySeam(trace((row,i)=>{if(i===60)row[col]=value;}),'Bridge'));
  }
  assert.throws(()=>verifySeam(trace(r=>r[28]=0),'Bridge'),/cached contacts/);
  assert.throws(()=>verifySeam(trace(r=>r[25]=102),'Bridge'),/Overlapping package/);
});
test('The reported local triangle must contain the feet in the original GRP2 mesh',()=>{
  const buffers=[0,1,2].map(i=>encode(i,mesh(i)));
  const packs=decodePackages(buffers);
  const path=wrong=>trace((row,i)=>{
    const p=row[8];
    const local=Number(row[5]<(cuts[p]+cuts[p+1])/2);
    row[24]=packs.reduce((n,pack)=>n+pack.faces.length,0);
    row[26]=wrong&&i===49?1-local:local;
    row[25]=row[23]+packs[p].offset+row[26];
  });
  assert.equal(verifySeam(path(false),'Bridge','Straight',packs).contacts,7);
  assert.throws(()=>verifySeam(path(true),'Bridge','Straight',packs),/outside GRP2/);
  assert.throws(()=>decodePackages([...buffers].reverse()),/identity/);
  assert.throws(()=>decodePackages([buffers[0].subarray(0,33),...buffers.slice(1)]),/size/);
});
test('An occupied room needs an independent camera sector and a visible exit',()=>{
  assert.deepEqual(verifySeam(trace(undefined,true),'Gallery').sectors,[115,118,115]);
  for(const [column,value] of [[13,115],[18,115],[20,115],[21,9],[21,6],[22,11]]){
    assert.throws(()=>verifySeam(trace((r,i)=>{if(i===55)r[column]=value;},true),'Gallery'));
  }
});
test('Invalid portal dimensions and skewed axes stop compilation',()=>{
  assert.ok(roomText().startsWith('GRV1 '));
  for(const edit of [{width:0},{windowStart:2},{windowEnd:10},{sill:19},{lintel:25},{forward:[1,1]}])
    assert.throws(()=>roomText({...gallery,...edit}));
});
test('Acceptance rejects holes, wrong floors, missing visibility, sector changes and unrendered geometry',()=>{
  assert.equal(verifySeam(trace(),'Bridge').frames,111);
  for(const [column,value] of [[1,99],[3,19],[7,22],[8,0],[9,20.55],[10,23.82],[11,0],[13,42],[15,0]]){
    assert.throws(()=>verifySeam(trace((row,i)=>{if(i===50)row[column]=value;}),'Bridge'));
  }
  for(const col of [12,14])assert.throws(()=>verifySeam(trace(r=>r[col]=0),'Bridge'));
  assert.throws(()=>verifySeam(trace(),'Gallery'));
  assert.throws(()=>verifySeam(trace(),'Bridge','Left'));
});
