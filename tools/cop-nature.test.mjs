import test from 'node:test';
import assert from 'node:assert/strict';
import {decodeBC1} from './cop-nature.mjs';
import {Materials,property} from './materials.mjs';

function block(a,b){
  const bytes=Buffer.alloc(136);
  bytes.write('DDS ');bytes.write('DXT1',84);
  bytes.writeUInt32LE(4,12);bytes.writeUInt32LE(4,16);
  bytes.writeUInt16LE(a,128);bytes.writeUInt16LE(b,130);
  bytes.writeUInt32LE(0xe4e4e4e4,132);
  return bytes;
}
test('BC1 preserves punch-through alpha and the opaque four-colour mode',()=>{
  const three=decodeBC1(block(0,65535));
  assert.deepEqual([...three.data.subarray(48,64)],[0,0,0,255,255,255,255,255,128,128,128,255,0,0,0,0]);
  const four=decodeBC1(block(0xf800,31));
  assert.deepEqual([...four.data.subarray(8,16)],[170,0,85,255,85,0,170,255]);
  assert.throws(()=>decodeBC1(block(0,0).subarray(0,135)),/size/);
});
test('wind and cutout share albedo alpha, invalid flags or separate AO are rejected',()=>{
  const mat={maps:{map_Kd:'leaf'}};
  property(mat,'','gr_cutout',['1']);property(mat,'','gr_wind',['1']);
  assert.throws(()=>property(mat,'','gr_wind',['2']),/0 or 1/);
  const bank=new Materials();
  bank.images=new Map([['leaf',decodeBC1(block(0,65535))]]);
  bank.id(mat);
  const frames=[];
  bank.write(parts=>frames.push(...parts));
  assert.equal(frames[1].readUInt32LE(8),193);
  assert.equal(frames[2][15],0);
  // Alpha rounds at each mip: [255, 128] becomes 192.
  assert.equal(frames.at(-1)[3],192);
  mat.maps.map_AO='leaf';
  assert.throws(()=>bank.write(()=>{}),/without separate AO/);
});
test('canopy motion is independent of thin-leaf shading and cutout',()=>{
  const mat={maps:{map_Kd:'wood'}};
  property(mat,'','gr_canopy',['1']);
  assert.throws(()=>property(mat,'','gr_canopy',['2']),/0 or 1/);
  const bank=new Materials(),frames=[];
  bank.images=new Map([['wood',decodeBC1(block(0,65535))]]);
  bank.id(mat);
  bank.write(chunks=>frames.push(...chunks));
  assert.equal(frames[1].readUInt32LE(8),257);
  bank.id({canopy:true});
  assert.throws(()=>bank.write(()=>{}),/diffuse map/);
});
test('a background foliage budget keeps the same filtered alpha and mip tails',()=>{
  function pack(maxDimension){
    const bank=new Materials(),frames=[];
    bank.images=new Map([['leaf',decodeBC1(block(0,65535))]]);
    bank.id({maps:{map_Kd:'leaf'},cutout:true,wind:true,maxDimension});
    bank.write(chunks=>frames.push(...chunks));
    return frames;
  }
  const full=pack(4),half=pack(2);
  assert.equal(half[1].readUInt32LE(0),2);
  assert.equal(half[1].readUInt32LE(4),2);
  assert.deepEqual(half.slice(2),full.slice(3));
  assert.throws(()=>pack(3),/material limit/);
});

test('leaf mips retain cutout area and reject colour from transparent padding',()=>{
  const bank=new Materials(),frames=[];
  const data=Buffer.alloc(16*16*4);
  for(let y=0;y<16;y++)for(let x=0;x<16;x++){
    const inside=x<6||(x<10?x%2===0||y%2===0:x<14&&x%2===0);
    data.set(inside?[20,180,60,255]:[255,0,255,0],(16*y+x)*4);
  }
  bank.images=new Map([['leaf',{data,w:16,h:16,channels:4}]]);
  bank.id({maps:{map_Kd:'leaf'},cutout:true,wind:true});
  bank.write(parts=>frames.push(...parts));
  const half=frames[3];
  let pixels=0;
  for(let i=0;i<64;i++)pixels+=half[i*4+3]>=97;
  // Target 44/64. The nearest attainable coverage is 40/64 instead of
  // 56/64 when all half-covered texels pass the default cutoff.
  assert.equal(pixels,40);
  assert.deepEqual([...half.subarray(20,23)],[20,180,60]);
});
