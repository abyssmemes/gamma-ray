import test from 'node:test';
import assert from 'node:assert/strict';
import {reflectionCubes} from './reflection-cubes.mjs';

function room(){
  const size=32**3;
  return {min:[-4,-4,-4],sx:32,sy:32,sz:32,grid:new Uint32Array(size),
    cells:[null,[1,0,0],[0,1,0],[0,0,1]],coverage:new Uint8Array(size)};
}
const box=[0,0,0,4,4,4];
test('GRS1 keeps face order, silhouettes, nearest walls and open sky',()=>{
  const world=room();
  for(let y=0;y<32;y++)for(let x=0;x<32;x++){
    for(const [z,id,alpha] of [[4,3,255],[23,1,128],[30,2,255]]){
      const index=x+32*(y+32*z);
      world.grid[index]=id;
      world.coverage[index]=alpha;
    }
  }
  const data=reflectionCubes(397,[box,[0,0,-1,1,1,1]],world);
  assert.equal(data.toString('ascii',0,4),'GRS1');
  assert.equal(data.readUInt32LE(4),397);
  assert.equal(data.readUInt32LE(8),2);
  assert.equal(data.length,64+12*4096);
  const centre=face=>{
    const p=64+face*4096+4*(16+32*16);
    return Array.from(data.subarray(p,p+4));
  };
  assert.deepEqual(centre(4),[128,127,0,255]);
  assert.deepEqual(centre(5),[0,0,255,255]);
  for(const face of [0,1,2,3,10,11])assert.deepEqual(centre(face),[0,0,0,0]);
});
test('GRS1 rejects misplaced or excessive reflection boxes',()=>{
  const scene=room();
  for(const boxes of [[[-4,0,0,4,4,4]],[[0,0,0,1,0,1]],Array(9).fill(box),[]])
    assert.throws(()=>reflectionCubes(0,boxes,scene));
});
