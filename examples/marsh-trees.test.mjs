import test from 'node:test';
import assert from 'node:assert/strict';
import {growTree} from './marsh-trees.mjs';

for(const birch of [true,false]){
  test((birch?'Birch':'Willow')+' has roots, a three-dimensional crown and a single GRM3 mesh budget',()=>{
    const sectors=new Set();
    let vertices=0,low=0,high=0;
    growTree((mat,a,b,c,uv,normals)=>{
      vertices+=3;
      for(const p of [a,b,c]){
        assert.ok(p.every(Number.isFinite));
        low=Math.min(low,p[1]);high=Math.max(high,p[1]);
        if(mat==='autumn'){
          // Measure positions relative to the leaning central stem.
          const x=p[0]-(birch?-.203:.16)*p[1],z=p[2];
          if(Math.hypot(x,z)>1)sectors.add(Math.floor(Math.atan2(z,x)*4/Math.PI));
        }
      }
      if(normals)for(const n of normals)assert.ok(Math.abs(1-Math.hypot(...n))<1e-6);
      const [[u,v],[s,t],[x,y]]=uv;
      assert.ok(Math.abs((s-u)*(y-v)-(x-u)*(t-v))>1e-10);
    },birch);
    assert.ok(low<0&&high>12);
    assert.equal(sectors.size,8);
    assert.ok(vertices<=196608);
  });
}
