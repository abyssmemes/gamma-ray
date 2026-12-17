// GRM1 / GRM2 cells and GRM3 shared meshes with independent distance groups.
import {instancePlan,emitInstances,clusterPages} from './horizon-instances.mjs';
import {Materials,property} from './materials.mjs';
import {openSync,closeSync,readFileSync,writeSync,unlinkSync} from 'node:fs';
import {resolve,dirname} from 'node:path';
import {pathToFileURL} from 'node:url';

function requireValue(ok,message){if(!ok)throw Error(message);}
function lines(file,fn){
  const text=readFileSync(file,'utf8').replace(/^\uFEFF/,'');
  for(const [i,line] of text.split(/\r?\n/).entries()){
    const [op,...args]=line.replace(/^\s*#gr_root\b/,'gr_root').split('#')[0].trim().split(/\s+/);
    if(op)try{fn(op,args);}catch(e){throw Error(file+' line '+(i+1)+' '+e.message);}
  }
}
function triple(values){
  const v=values.map(Number);
  requireValue(v.length===3&&v.every(Number.isFinite),'Expected three coordinates');
  return v;
}
function unit(v){
  const length=Math.hypot(...v);
  requireValue(length>1e-10&&Number.isFinite(length),'Degenerate face or normal');
  return v.map(x=>x/length);
}
const sub=(a,b)=>a.map((v,i)=>v-b[i]);
const cross=([a,b,c],[x,y,z])=>[b*z-c*y,c*x-a*z,a*y-b*x];
const dot=(a,b)=>a.reduce((sum,x,i)=>sum+x*b[i],0);
function index(items,id){
  const value=Number(id);
  const item=items[value>0?value-1:items.length+value];
  requireValue(Number.isInteger(value)&&item,'Invalid OBJ index');
  return item;
}
function model(path,materials,resources){
  const points=[],normals=[],coords=[],tris=[],palette=new Map();
  let material={color:[.6,.6,.6],ks:0,ns:0};
  let root;
  lines(path,(op,a)=>{
    if(op==='gr_root'){
      requireValue(!a.length||a.length===2&&a.every(x=>Math.abs(Number(x))<=1.27),'Expected root X Z within ±1.27 m');
      root=a.length?a.map(Number):undefined;
    }
    if(op==='mtllib'){
      let current;
      const library=resolve(dirname(path),a.join(' '));
      lines(library,(k,b)=>{
        if(k==='newmtl'){
          current={ks:0,ns:0,color:[1,1,1]};
          palette.set(b.join(' '),current);
        }
        if(materials&&current)property(current,library,k,b);
        if(k==='Kd'||k==='Ks'){
          const rgb=triple(b);
          requireValue(current&&rgb.every(x=>x>=0&&x<=1),'Expected Kd or Ks in [0,1]');
          if(k==='Kd')current.color=rgb;
          else current.ks=dot(rgb,[.2126,.7152,.0722]);
        }
        if(k==='Ns'){
          const n=Number(b[0]);
          requireValue(current&&Number.isFinite(n)&&n>=0,'Invalid specular exponent');
          current.ns=Math.min(n,1000);
        }
      });
    }
    if(op==='usemtl'){
      material=palette.get(a.join(' '));
      requireValue(material?.color,'Missing diffuse material '+a.join(' '));
      const local=resources?.substitutes?.[a.join(' ')];
      if(typeof local==='string')material={...material,color:[.78,.76,.71],maps:{map_Kd:'cop:'+local}};
    }
    if(op==='v')points.push(triple(a));
    if(op==='vn')normals.push(unit(triple(a)));
    if(op==='vt'&&materials){
      const uv=a.slice(0,2).map(Number);
      requireValue(uv.length===2&&uv.every(v=>Math.abs(v)<=65536),'Invalid texture coordinate');
      coords.push(uv);
    }
    if(op!=='f')return;
    requireValue(a.length>=3&&a.length<=64,'Expected a convex polygon');
    const face=a.map(token=>{
      const [v,t,n]=token.split('/');
      const uv=materials&&t?index(coords,t):null;
      requireValue(!material.maps||uv,'Textured face needs UVs');
      return {p:index(points,v),n:n?index(normals,n):null,uv};
    });
    const at=i=>face[i%face.length].p;
    const normal=unit(cross(sub(at(1),at(0)),sub(at(2),at(0))));
    for(let i=0;i<face.length;i++){
      const side=sub(at(i+1),at(i));
      requireValue(Math.abs(dot(normal,sub(at(i),at(0))))<.001&&
        face.every(({p})=>dot(cross(side,sub(p,at(i))),normal)>=-1e-6),
        'Triangulate non-planar or concave faces before export');
    }
    for(let i=1;i+1<face.length;i++){
      unit(cross(sub(at(i),at(0)),sub(at(i+1),at(0))));
      const tri=[face[0],face[i],face[i+1]];
      if(material.maps?.norm){
        const [u,v,w]=tri.map(pt=>pt.uv);
        requireValue(Math.abs((v[0]-u[0])*(w[1]-u[1])-(v[1]-u[1])*(w[0]-u[0]))>1e-10,'Degenerate normal map UVs');
      }
      for(const {p,n,uv} of tri)tris.push({p,n:n??normal,material,uv,root});
    }
  });
  requireValue(tris.length>0&&tris.length<=196608,'Empty or oversized OBJ');
  return tris;
}
function bake(list,cell,item,materials){
  const {position,scale=1,yaw=0}=item;
  requireValue(Number.isFinite(scale)&&scale>0&&Number.isFinite(yaw),'Invalid transform');
  const angle=yaw*Math.PI/180,c=Math.cos(angle),s=Math.sin(angle);
  // Blender OBJ at Y up, -Z forward. Convert to Horizon at Y up, +Z forward.
  const rotate=([x,y,z])=>[c*x-s*z,y,-s*x-c*z];
  const bytes=Buffer.alloc(list.length*(materials?32:20));
  let off=0;
  let previous,id;
  for(const {p,n,material,uv,root} of list){
    rotate(p).forEach((v,i)=>{
      const value=Math.fround(v*scale+position[i]);
      requireValue(Math.abs(value)<=10000&&Math.abs(value-position[i])<=256,'Split large meshes into local pieces');
      cell.min[i]=Math.min(cell.min[i],value);
      cell.max[i]=Math.max(cell.max[i],value);
      bytes.writeFloatLE(value,off);off+=4;
    });
    for(const v of rotate(n))bytes[off++]=Math.round(127.5*(v+1));
    // The PBR path has no per-vertex Ns/Ks. Encode a local pivot in cm,
    // reserving zero for imported grass without authored roots. Flip OBJ Z.
    const grass=materials&&material.grass;
    bytes[off++]=grass?(root?128+Math.round(root[0]*100):0):Math.round(255*Math.sqrt(material.ns/1000));
    for(const v of material.color)bytes[off++]=Math.round(255*v);
    bytes[off++]=grass?(root?128-Math.round(root[1]*100):0):Math.round(255*material.ks);
    if(materials){
      if(material!==previous){id=materials.id(material);previous=material;}
      bytes.writeFloatLE(uv?.[0]??0,off);
      bytes.writeFloatLE(uv?.[1]??0,off+4);
      bytes.writeUInt32LE(id,off+8);
      off+=12;
    }
  }
  return bytes;
}
export function packScene(file,output,resources){
  const scene=JSON.parse(readFileSync(file,'utf8').replace(/^\uFEFF/,''));
  requireValue([1,2,3].includes(scene.version)&&Array.isArray(scene.objects)&&scene.objects.length,'Expected v1, v2 or v3 scene with objects');
  const materials=scene.version>=2?new Materials():null;
  if(materials)materials.images=resources?.images;
  const cells=new Map(),models=new Map(),pages=new Map();
  const paged=scene.virtualGeometry===true;
  requireValue(!paged||scene.version===3,'Virtual geometry requires GRM3');
  function load(name){
    if(pages.has(name))return pages.get(name);
    requireValue(typeof name==='string'&&/\.obj$/i.test(name),'Expected OBJ file');
    const path=resolve(dirname(file),name);
    if(!models.has(path)){
      if(models.size===8)models.delete(models.keys().next().value);
      models.set(path,resources?.meshes.get(name)??model(path,materials,resources));
    }
    return models.get(path);
  }
  for(const item of scene.objects){
    const p=item.position;
    requireValue(Array.isArray(p)&&p.length===3&&p.every(Number.isFinite)&&Math.abs(p[1])<=10000&&
      [p[0],p[2]].every(x=>x>=-8192&&x<8192),'Invalid world position');
    const key=Math.floor((p[2]+8192)/256)*64+Math.floor((p[0]+8192)/256);
    if(paged){
      requireValue(item.lod===undefined&&item.proxy===undefined,'Virtual geometry computes its own static hierarchy');
      requireValue(!/^#(?:page|parent|middle)-/i.test(item.mesh),'Reserved cluster resource name');
      const original=load(item.mesh);
      requireValue(!original.some(v=>v.material.wind||v.material.grass||v.material.canopy||v.material.cutout),
        'Only opaque static surfaces support virtual geometry');
      for(const part of clusterPages(original,item.scale)){
        const serial=cells.size;
        requireValue(serial<4096,'Too many geometry clusters');
        const mesh='#page-'+serial+'.obj',proxy=part.parent?'#parent-'+serial+'.obj':false;
        const middle=part.middle?'#middle-'+serial+'.obj':null;
        if(middle)pages.set(middle,part.middle);
        pages.set(mesh,part.vertices);
        if(proxy)pages.set(proxy,part.parent);
        cells.set(0x80000000+key*4096+serial,[{...item,mesh,proxy,middle}]);
      }
      continue;
    }
    if(!cells.has(key))cells.set(key,[]);
    cells.get(key).push(item);
  }
  // Bake just one group at a time. The directory is published last.
  const plan=scene.version===3?instancePlan(file,cells,load):null;
  if(paged){
    const roots=plan.groups.reduce((sum,g)=>sum+plan.meshes[g.far===0xffffffff?g.items[0].id:g.far].vertices*32,0);
    requireValue(roots<=44*1024*1024,'Geometry parents exceed 44 MiB residency');
  }
  const index=Buffer.alloc(plan?16+(plan.meshes.length+cells.size)*36+plan.placements*24:8+cells.size*36);
  index.write(materials?'GRM2':'GRM1');index.writeUInt32LE(cells.size,4);
  let offset=8,triangles=0,proxies=0,cursor=index.length,complete=false;
  const fd=openSync(output,'wx');
  function append(buffers,geometry=false){
    let block=buffers.length===1?buffers[0]:Buffer.concat(buffers);
    if(materials&&geometry){
      // Stable triangle sort gives one draw per material in each cell.
      const ids=Array.from({length:block.length/96},(_,i)=>i);
      ids.sort((i,j)=>block.readUInt32LE(i*96+28)-block.readUInt32LE(j*96+28));
      const sorted=Buffer.allocUnsafe(block.length);
      ids.forEach((i,k)=>block.copy(sorted,k*96,i*96,i*96+96));
      block=sorted;
    }
    requireValue(writeSync(fd,block,0,block.length,cursor)===block.length,'Partial scene write');
    cursor+=block.length;
  }
  try{
    if(plan){
      const result=emitInstances(plan,index,load,(list,bounds,item)=>bake(list,bounds,item,materials),append);
      materials.write(append);
      requireValue(writeSync(fd,index,0,index.length,0)===index.length,'Partial directory write');
      complete=true;
      return result;
    }
    for(const [key,items] of [...cells].sort(([a],[b])=>a-b)){
      const cell={min:Array(3).fill(Infinity),max:Array(3).fill(-Infinity)};
      const near=[],far=[];
      let count=0,distant=0;
      for(const item of items){
        const full=load(item.mesh);
        count+=full.length;
        requireValue(count<=196608,'Cell exceeds 65536 triangles');
        const detail=bake(full,cell,item,materials);
        near.push(detail);
        if(item.proxy!=null){
          const proxy=load(item.proxy);
          requireValue(proxy.length<full.length,'Proxy must use fewer triangles');
          far.push(bake(proxy,cell,item,materials));
          distant+=proxy.length;
        }else{
          far.push(detail);
          distant+=full.length;
        }
      }
      if(distant===count)distant=0;
      for(const v of [key,count,distant]){index.writeUInt32LE(v,offset);offset+=4;}
      for(const v of [...cell.min,...cell.max]){index.writeFloatLE(v,offset);offset+=4;}
      append(near,true);
      if(distant)append(far,true);
      triangles+=count/3;proxies+=distant/3;
    }
    if(materials)materials.write(append);
    requireValue(writeSync(fd,index,0,index.length,0)===index.length,'Partial directory write');
    complete=true;
  }finally{
    closeSync(fd);
    if(!complete)unlinkSync(output);
  }
  return {cells:cells.size,triangles,proxies};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const local=process.argv.length===5&&process.argv[4]==='--cop';
  if(process.argv.length!==4&&!local)throw Error('node tools/pack-scene.mjs scene.json output.grm [--cop]');
  const resources=local?(await import('./cop-nature.mjs')).wetlandResources():null;
  console.log(packScene(process.argv[2],process.argv[3],resources));
}
