// A regular surface crossing four independently streamed cluster boundaries.
import assert from 'node:assert/strict';
import {writeFileSync,readFileSync,mkdtempSync} from 'node:fs';
import {join} from 'node:path';
import {packScene} from './pack-scene.mjs';
const dir=mkdtempSync(join(process.argv[2],'page-data-'));
const rows=[];
for(let y=0;y<=32;y++)for(let x=0;x<=32;x++)rows.push('v '+x/16+' '+y/16+' 0');
for(let y=0;y<32;y++)for(let x=0;x<32;x++){
  const a=1+x+y*33;
  rows.push('f '+[a,a+1,a+34,a+33].join(' '));
}
writeFileSync(join(dir,'plane.obj'),rows.join('\n'));
const description=join(dir,'pages.json'),file=join(dir,'pages.grm');
writeFileSync(description,JSON.stringify({version:3,virtualGeometry:true,objects:[
  {mesh:'plane.obj',position:[0,0,35],yaw:39,scale:1.625}
]}));
const stats=packScene(description,file);
assert.equal(stats.cells,4);
assert.equal(stats.triangles,2048);
assert.ok(stats.proxies>0&&stats.proxies<2048);
const data=readFileSync(file);
const words=i=>data.readUInt32LE(i);
const base=16+36*words(4);
let offset=base+60*words(8);
const coords=[];
for(let i=0;i<words(4);i++){
  const count=words(16+36*i+4);
  assert.ok(count<=1536);
  const points=[];
  for(let j=0;j<count;j++,offset+=32)points.push([data.readFloatLE(offset),data.readFloatLE(offset+4)]);
  coords.push(points);
}
function boundary(vertices){
  const edges=new Map();
  let area=0;
  for(let i=0;i<vertices.length;i+=3){
    const [[a,b],[c,d],[e,f]]=vertices.slice(i,i+3);
    const twice=(c-a)*(f-b)-(e-a)*(d-b);
    assert.ok(Math.abs(twice)>1e-8);
    area+=Math.abs(twice)/2;
    for(let j=0;j<3;j++){
      const key=[vertices[i+j].join(','),vertices[i+(j+1)%3].join(',')].sort().join('|');
      edges.set(key,(edges.get(key)??0)+1);
    }
  }
  assert.ok(Math.abs(area-1)<.00001);
  assert.ok([...edges.values()].every(v=>v<=2));
  return [...edges].filter(([,n])=>n===1).map(([k])=>k).sort();
}
for(let i=0;i<4;i++){
  let p=base+60*i;
  assert.ok(words(p)>=0x80000000);
  assert.deepEqual(boundary(coords[words(p+36)]),boundary(coords[words(p+8)]));
}
console.log(file);
