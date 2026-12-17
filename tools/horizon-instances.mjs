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
export function simplify(full,scale,locked=null,divisions=10){
  const box=empty();
  for(const v of full)include(box,v.p);
  const span=Math.max(...box.max.map((v,i)=>v-box.min[i]));
  let best=full;
  for(const step of [.12,.24,.45]){
    const pitch=Math.min(span/divisions,step/scale);
    if(!(pitch>0))break;
    const buckets=new Map(),pos=new Map();
    for(const {p} of full){
      if(pos.has(p))continue;
      if(locked?.has(p.join(','))){pos.set(p,{mean:p});continue;}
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
    let inverted=false;
    for(let i=0;i<full.length;i+=3){
      const face=full.slice(i,i+3),old=face.map(v=>v.p),now=old.map(p=>pos.get(p).mean);
      if(new Set(now).size!==3)continue;
      const a=cross(...old),b=cross(...now);
      if(a[0]*b[0]+a[1]*b[1]+a[2]*b[2]<=1e-12){
        if(locked){inverted=true;break;}
        continue;
      }
      for(let j=0;j<3;j++)reduced.push({...face[j],p:now[j]});
    }
    if(!inverted&&reduced.length&&reduced.length<best.length)best=reduced;
    if(best.length<full.length*.42)break;
  }
  return best;
}

// Split only static triangle sets. Keep all open boundary positions fixed:
// adjacent pages can then be simplified or evicted independently.
export function clusterPages(full,scale=1){
  check(Number.isFinite(scale)&&scale>=.0001&&scale<=1000,'Invalid cluster scale');
  const pages=[];
  const centroid=(t,k)=>(t[0].p[k]+t[1].p[k]+t[2].p[k])/3;
  function split(tris){
    if(tris.length>512){
      const box=empty();
      for(const t of tris)include(box,[0,1,2].map(i=>centroid(t,i)));
      const span=box.max.map((x,i)=>x-box.min[i]),k=span.indexOf(Math.max(...span));
      tris.sort((a,b)=>centroid(a,k)-centroid(b,k));
      const mid=tris.length>>1;
      split(tris.slice(0,mid));split(tris.slice(mid));
      return;
    }
    const edges=new Map(),locked=new Set();
    for(const tri of tris){
      const names=tri.map(v=>v.p.join(','));
      for(let i=0;i<3;i++){
        let a=names[i],b=names[(i+1)%3];
        const sign=a<b?1:-1;
        if(a>b)[a,b]=[b,a];
        const key=a+'|'+b;
        const edge=edges.get(key)??{a,b,count:0,winding:0,material:tri[0].material};
        if(edge.material!==tri[0].material){edge.other=tri[0].material;locked.add(a);locked.add(b);}
        edge.winding+=sign;++edge.count;edges.set(key,edge);
      }
    }
    for(const {a,b,count} of edges.values())if(count!==2){locked.add(a);locked.add(b);}
    const vertices=tris.flat();
    // A refinement must preserve oriented open edges, including every
    // material boundary. Keep the same local coordinates at all depths.
    function safe(coarse){
      if(!coarse.length||coarse.length>=vertices.length)return false;
      const parentEdges=new Map();
      for(let i=0;i<coarse.length;i+=3){
        const names=coarse.slice(i,i+3).map(v=>v.p.join(','));
        if(new Set(names).size!==3)return false;
        for(let j=0;j<3;j++){
          const a=names[j],b=names[(j+1)%3],key=[a,b].sort().join('|');
          const edge=parentEdges.get(key)??{count:0,winding:0,materials:new Set()};
          edge.winding+=a<b?1:-1;++edge.count;
          edge.materials.add(coarse[i].material);parentEdges.set(key,edge);
        }
      }
      for(const [key,e] of edges){
        const p=parentEdges.get(key);
        if(e.count===1){
          if(p?.count!==1||p.winding!==e.winding||!p.materials.has(e.material))return false;
        }else if(e.count!==2||e.winding)return false;
        if(Object.hasOwn(e,'other')&&(!p||!p.materials.has(e.material)||!p.materials.has(e.other)))return false;
      }
      for(const [key,e] of parentEdges){
        if(e.count===1){if(edges.get(key)?.count!==1)return false;}
        else if(e.count!==2||e.winding)return false;
      }
      return true;
    }
    let parent=null,middle=null;
    for(const divisions of [10,14]){
      const reduced=simplify(vertices,scale,locked,divisions);
      if(!safe(reduced))continue;
      if(!parent||reduced.length<parent.length){middle=parent;parent=reduced;}
      else if(reduced.length>parent.length)middle=reduced;
    }
    pages.push({vertices,middle,parent});
  }
  check(full.length&&full.length%3===0,'Invalid triangle list');
  split(Array.from({length:full.length/3},(_,i)=>full.slice(3*i,3*i+3)));
  return pages;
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
  // An optional level must never displace the mandatory mesh directory.
  if(groups[0]?.key>=0x80000000){
    const batches=name=>new Set(load(name).map(v=>v.material)).size;
    let runs=meshes.reduce((sum,m)=>sum+batches(m.name??m.group.items[0].proxy),0);
    for(const group of groups){
      if(meshes.length>=4096)break;
      const item=group.items[0],name=item.middle;
      if(!name||group.far===0xffffffff)continue;
      const vertices=load(name).length,n=batches(name);
      if(runs+n>65536)continue;
      check(meshes[group.far].vertices<vertices&&vertices<meshes[item.id].vertices,'Invalid intermediate geometry');
      group.middle=meshes.length;meshes.push({name,vertices,refinement:true});
      runs+=n;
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
      // Virtual parents and children share the same local coordinate system.
      // Both receive the exact same placement matrix at draw time.
      blocks=mesh.group.items.map(item=>bake(distanceMesh(item,load(item.mesh),load),bounds,
        mesh.group.key>=0x80000000?{position:[0,0,0]}:item));
      proxies+=mesh.vertices/3;
    }else{
      blocks=[bake(load(mesh.name),bounds,{position:[0,0,0]})];
      if(mesh.refinement)proxies+=mesh.vertices/3;
      else triangles+=mesh.vertices/3;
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
    // Untagged parent IDs and UINT_MAX keep the two-level GRM3 encoding.
    const levels=group.middle===undefined?group.far:0x80000000+group.middle*4096+group.far;
    entry(group.key,group.items.length,levels,group);
    for(const item of group.items){
      index.writeUInt32LE(item.id,offset);offset+=4;
      for(const v of [...item.position,...item.rotation]){index.writeFloatLE(v,offset);offset+=4;}
    }
  }
  check(offset===index.length,'GRM3 index layout');
  return {cells:groups.length,meshes:meshes.length,placements,triangles,proxies};
}
