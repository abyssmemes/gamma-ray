import assert from 'node:assert/strict';
import test from 'node:test';
import {shoreline} from './marsh-shoreline.mjs';

// Check the procedural additions without downloads, packing or a GPU.
function sample(){
  const x=-3.56,z=4.52,c=Math.cos(.14),s=Math.sin(.14);
  const objects=['ancient.obj','willowCrown.obj'].map(mesh=>({
    mesh,position:[-74+x*c+z*s,0,-780+z*c-x*s],scale:.72,yaw:29
  }));
  const bounds={},instances=[];
  let current;
  function point(p){
    assert.ok(p.length===3&&p.every(Number.isFinite));
    current.low=Math.min(current.low,p[1]);current.high=Math.max(current.high,p[1]);
  }
  shoreline({
    objects,wood:'plank',iron:'oxide',
    mesh(name,create){
      assert.ok(!bounds[name]);
      current=bounds[name]={low:Infinity,high:-Infinity,vertices:0};
      create();
      assert.ok(current.vertices>0&&current.vertices<=196608);
    },
    rod(m,a,b,r0,r1,n){point(a);point(b);current.vertices+=6*n;},
    tri(m,a,b,c){point(a);point(b);point(c);current.vertices+=3;},
    box(m,p){point(p);current.vertices+=36;},
    place(mesh,x=0,y=0,z=0,scale=1,yaw=0){
      assert.ok([x,y,z,scale,yaw].every(Number.isFinite)&&scale>0);
      instances.push({mesh,x,y,z,scale,yaw});
    }
  });
  return {instances,objects,bounds};
}

test('Marsh shoreline repeats and keeps crowns and stems together',()=>{
  const a=sample();
  assert.deepEqual(a,sample());
  const [root,crown]=a.objects;
  assert.deepEqual(root.position,crown.position);
  assert.equal(root.scale,crown.scale);
  assert.ok(root.scale<.72);
});

test('Floating patches stay on the water and the broken rail crosses it',()=>{
  const {instances,bounds}=sample();
  const plants=instances.filter(i=>i.mesh==='duckweed');
  assert.ok(plants.length>0);
  for(const i of plants){
    assert.ok(i.y+i.scale*bounds.duckweed.low>0);
    assert.ok(i.y+i.scale*bounds.duckweed.high<.01);
  }
  assert.ok(bounds.wreck.low<0&&bounds.wreck.high>.5);
});
