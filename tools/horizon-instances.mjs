// Compile shared local meshes and one optional, batched distance mesh per cell.
import {resolve,dirname} from 'node:path';

const empty=()=>({min:[Infinity,Infinity,Infinity],max:[-Infinity,-Infinity,-Infinity]});
// Cached entries live only as long as the corresponding source mesh.
const reductions=new WeakMap(),bounds=new WeakMap();
function corners(list){
  if(!bounds.has(list)){
    const box=empty(),points=[];
    for(const v of list)include(box,v.p);
    for(let i=0;i<8;i++)points.push(box.min.map((v,j)=>i&(1<<j)?box.max[j]:v));
    bounds.set(list,points);
  }
  return bounds.get(list);
}
function include(bounds,p){
  for(let i=0;i<3;i++){
    bounds.min[i]=Math.min(bounds.min[i],p[i]);
    bounds.max[i]=Math.max(bounds.max[i],p[i]);
  }
}
function check(value,reason){if(!value)throw Error(reason);}
function cross(a,b,c){
  const [x,y,z]=b.map((v,i)=>v-a[i]),[u,v,w]=c.map((v,i)=>v-a[i]);
  return [y*w-z*v,z*u-x*w,x*v-y*u];
}
// Cluster coincident positions together across UV and normal seams. Retain
// all per-corner shading attributes. Never manufacture a bounding-box mesh.
export function simplify(full,scale){
  const box=empty();
  for(const v of full)include(box,v.p);
  const span=Math.max(...box.max.map((v,i)=>v-box.min[i]));
  let best=full;
  for(const step of [.12,.24,.45]){
    const pitch=Math.min(span/10,step/scale);
    if(!(pitch>0))break;
    const buckets=new Map(),pos=new Map();
    for(const {p} of full){
      if(pos.has(p))continue;
      const key=p.map((x,i)=>Math.round((x-box.min[i])/pitch)).join(',');
      if(!buckets.has(key))buckets.set(key,{sum:[0,0,0],points:new Set()});
      const b=buckets.get(key),label=p.join(',');
      if(!b.points.has(label)){
        b.points.add(label);
        for(let j=0;j<3;j++)b.sum[j]+=p[j];
      }
      pos.set(p,b);
    }
    for(const b of buckets.values())b.mean=b.sum.map(v=>v/b.points.size);
    const reduced=[];
    for(let i=0;i<full.length;i+=3){
      const face=full.slice(i,i+3),old=face.map(v=>v.p),now=old.map(p=>pos.get(p).mean);
      if(new Set(now).size!==3)continue;
      const a=cross(...old),b=cross(...now);
      if(a[0]*b[0]+a[1]*b[1]+a[2]*b[2]<=1e-12)continue;
      for(let j=0;j<3;j++)reduced.push({...face[j],p:now[j]});
    }
    if(reduced.length&&reduced.length<best.length)best=reduced;
    if(best.length<full.length*.42)break;
  }
  return best;
}

export function instancePlan(file,cells,load){
  const meshes=[],groups=[],ids=new Map(),levels=new Set();
  let placements=0;
  for(const [key,items] of [...cells].sort(([a],[b])=>a-b)){
    const group={key,items,far:0xffffffff,...empty()};
    groups.push(group);
    let count=0,far=0;
    for(const item of items){
      const {scale=1,yaw=0,position:p}=item;
      check(Number.isFinite(yaw)&&Math.abs(yaw)<=360000&&scale>=.0001&&scale<=1000&&Number.isFinite(scale),'Invalid transform');
      const full=load(item.mesh);
      const path=resolve(dirname(file),item.mesh);
      const {family,level}=item.lod??{};
      check(item.lod===undefined||(Number.isInteger(family)&&family>0&&family<=255&&
        Number.isInteger(level)&&level>=0&&level<=2),'Invalid detail family or level');
      const detail=item.lod===undefined?0:family*4+level;
      if(!ids.has(path)){
        check(!detail||!levels.has(detail),'Duplicate detail level');
        levels.add(detail);
        ids.set(path,meshes.length);
        meshes.push({name:item.mesh,vertices:full.length,detail});
      }
      item.id=ids.get(path);
      check(meshes[item.id].detail===detail,'Inconsistent detail level');
      const a=yaw*Math.PI/180;
      item.rotation=[Math.fround(Math.cos(a)*scale),Math.fround(Math.sin(a)*scale)];
      item.position=p.map(Math.fround);
      count+=full.length;
      const reduced=distanceMesh(item,full,load);
      far+=reduced.length;
      const [c,s]=item.rotation,magnitude=Math.hypot(c,s);
      const grow=vertices=>{
        for(const [x,y,z] of corners(vertices)){
          const delta=[c*x-s*z,magnitude*y,-s*x-c*z];
          check(delta.every(v=>Math.abs(v)<=256.001),'Split large meshes into local pieces');
          const world=delta.map((v,i)=>v+item.position[i]);
          check(world.every(v=>Math.abs(v)<=10000),'Invalid world coordinates');
          include(group,world);
        }
      };
      grow(full);
      if(full!==reduced)grow(reduced);
      ++placements;
    }
    if(far<count&&far<=196608){
      group.far=meshes.length;
      meshes.push({group,vertices:far});
    }
  }
  check(meshes.length<=4096&&placements<=65536,'Too many mesh resources or placements');
  return {meshes,groups,placements};
}
function distanceMesh(item,full,load){
  if(item.proxy===false)return full;
  if(item.proxy==null){
    const scale=item.scale??1;
    if(!reductions.has(full))reductions.set(full,new Map());
    const cache=reductions.get(full);
    if(!cache.has(scale)){
      if(cache.size===4)cache.delete(cache.keys().next().value);
      cache.set(scale,simplify(full,scale));
    }
    return cache.get(scale);
  }
  const proxy=load(item.proxy);
  check(proxy.length<full.length,'Proxy must use fewer triangles');
  return proxy;
}
export function emitInstances(plan,index,load,bake,append){
  const {groups,meshes,placements}=plan;
  index.write('GRM3');index.writeUInt32LE(meshes.length,4);
  index.writeUInt32LE(groups.length,8);index.writeUInt32LE(placements,12);
  let offset=16,triangles=0,proxies=0,runs=0;
  function entry(key,count,other,box){
    for(const v of [key,count,other]){index.writeUInt32LE(v,offset);offset+=4;}
    for(const v of [...box.min,...box.max]){index.writeFloatLE(v,offset);offset+=4;}
  }
  for(const [id,mesh] of meshes.entries()){
    const bounds=empty();
    let blocks;
    if(mesh.group){
      blocks=mesh.group.items.map(item=>bake(distanceMesh(item,load(item.mesh),load),bounds,item));
      proxies+=mesh.vertices/3;
    }else{
      blocks=[bake(load(mesh.name),bounds,{position:[0,0,0]})];
      triangles+=mesh.vertices/3;
    }
    const ids=new Set();
    let vertices=0;
    for(const block of blocks){
      vertices+=block.length/32;
      for(let j=28;j<block.length;j+=96)ids.add(block.readUInt32LE(j));
    }
    check(vertices===mesh.vertices,'Input changed during compilation');
    runs+=ids.size;
    check(runs<=65536,'Too many material batches');
    entry(id,mesh.vertices,ids.size+(mesh.detail??0)*65536,bounds);
    append(blocks,true);
  }
  for(const group of groups){
    entry(group.key,group.items.length,group.far,group);
    for(const item of group.items){
      index.writeUInt32LE(item.id,offset);offset+=4;
      for(const v of [...item.position,...item.rotation]){index.writeFloatLE(v,offset);offset+=4;}
    }
  }
  check(offset===index.length,'GRM3 index layout');
  return {cells:groups.length,meshes:meshes.length,placements,triangles,proxies};
}
