// Offline GRM1 compiler. Bake opaque geometry into independently readable cells.
import {openSync,closeSync,readFileSync,writeSync,unlinkSync} from 'node:fs';
import {resolve,dirname} from 'node:path';
import {pathToFileURL} from 'node:url';

function requireValue(ok,message){if(!ok)throw Error(message);}
function lines(file,fn){
  const text=readFileSync(file,'utf8').replace(/^\uFEFF/,'');
  for(const [i,line] of text.split(/\r?\n/).entries()){
    const [op,...args]=line.split('#')[0].trim().split(/\s+/);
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
function model(path){
  const points=[],normals=[],tris=[],palette=new Map();
  let material={color:[.6,.6,.6],ks:0,ns:0};
  lines(path,(op,a)=>{
    if(op==='mtllib'){
      let current;
      lines(resolve(dirname(path),a.join(' ')),(k,b)=>{
        if(k==='newmtl'){
          current={ks:0,ns:0};
          palette.set(b.join(' '),current);
        }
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
    }
    if(op==='v')points.push(triple(a));
    if(op==='vn')normals.push(unit(triple(a)));
    if(op!=='f')return;
    requireValue(a.length>=3&&a.length<=64,'Expected a convex polygon');
    const face=a.map(token=>{
      const [v,,n]=token.split('/');
      return {p:index(points,v),n:n?index(normals,n):null};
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
      for(const {p,n} of [face[0],face[i],face[i+1]])tris.push({p,n:n??normal,material});
    }
  });
  requireValue(tris.length>0&&tris.length<=196608,'Empty or oversized OBJ');
  return tris;
}
function bake(list,cell,item){
  const {position,scale=1,yaw=0}=item;
  requireValue(Number.isFinite(scale)&&scale>0&&Number.isFinite(yaw),'Invalid transform');
  const angle=yaw*Math.PI/180,c=Math.cos(angle),s=Math.sin(angle);
  // Blender OBJ at Y up, -Z forward. Convert to Horizon at Y up, +Z forward.
  const rotate=([x,y,z])=>[c*x-s*z,y,-s*x-c*z];
  const bytes=Buffer.alloc(list.length*20);
  let off=0;
  for(const {p,n,material} of list){
    rotate(p).forEach((v,i)=>{
      const value=Math.fround(v*scale+position[i]);
      requireValue(Math.abs(value)<=10000&&Math.abs(value-position[i])<=256,'Split large meshes into local pieces');
      cell.min[i]=Math.min(cell.min[i],value);
      cell.max[i]=Math.max(cell.max[i],value);
      bytes.writeFloatLE(value,off);off+=4;
    });
    for(const v of rotate(n))bytes[off++]=Math.round(127.5*(v+1));
    bytes[off++]=Math.round(255*Math.sqrt(material.ns/1000));
    for(const v of material.color)bytes[off++]=Math.round(255*v);
    bytes[off++]=Math.round(255*material.ks);
  }
  return bytes;
}
export function packScene(file,output){
  const scene=JSON.parse(readFileSync(file,'utf8').replace(/^\uFEFF/,''));
  requireValue(scene.version===1&&Array.isArray(scene.objects)&&scene.objects.length,'Expected v1 scene with objects');
  const cells=new Map(),models=new Map();
  function load(name){
    requireValue(typeof name==='string'&&/\.obj$/i.test(name),'Expected OBJ file');
    const path=resolve(dirname(file),name);
    if(!models.has(path)){
      if(models.size===8)models.delete(models.keys().next().value);
      models.set(path,model(path));
    }
    return models.get(path);
  }
  for(const item of scene.objects){
    const p=item.position;
    requireValue(Array.isArray(p)&&p.length===3&&p.every(Number.isFinite)&&Math.abs(p[1])<=10000&&
      [p[0],p[2]].every(x=>x>=-8192&&x<8192),'Invalid world position');
    const key=Math.floor((p[2]+8192)/256)*64+Math.floor((p[0]+8192)/256);
    if(!cells.has(key))cells.set(key,[]);
    cells.get(key).push(item);
  }
  // Bake just one group at a time. The directory is published last.
  const index=Buffer.alloc(8+cells.size*36);
  index.write('GRM1');index.writeUInt32LE(cells.size,4);
  let offset=8,triangles=0,proxies=0,cursor=index.length,complete=false;
  const fd=openSync(output,'wx');
  function append(buffers){
    const block=Buffer.concat(buffers);
    requireValue(writeSync(fd,block,0,block.length,cursor)===block.length,'Partial scene write');
    cursor+=block.length;
  }
  try{
    for(const [key,items] of [...cells].sort(([a],[b])=>a-b)){
      const cell={min:Array(3).fill(Infinity),max:Array(3).fill(-Infinity)};
      const near=[],far=[];
      let count=0,distant=0;
      for(const item of items){
        const full=load(item.mesh);
        count+=full.length;
        requireValue(count<=196608,'Cell exceeds 65536 triangles');
        const detail=bake(full,cell,item);
        near.push(detail);
        if(item.proxy!=null){
          const proxy=load(item.proxy);
          requireValue(proxy.length<full.length,'Proxy must use fewer triangles');
          far.push(bake(proxy,cell,item));
          distant+=proxy.length;
        }else{
          far.push(detail);
          distant+=full.length;
        }
      }
      if(distant===count)distant=0;
      for(const v of [key,count,distant]){index.writeUInt32LE(v,offset);offset+=4;}
      for(const v of [...cell.min,...cell.max]){index.writeFloatLE(v,offset);offset+=4;}
      append(near);
      if(distant)append(far);
      triangles+=count/3;proxies+=distant/3;
    }
    requireValue(writeSync(fd,index,0,index.length,0)===index.length,'Partial directory write');
    complete=true;
  }finally{
    closeSync(fd);
    if(!complete)unlinkSync(output);
  }
  return {cells:cells.size,triangles,proxies};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  if(process.argv.length!==4)throw Error('node tools/pack-scene.mjs scene.json output.grm');
  console.log(packScene(process.argv[2],process.argv[3]));
}
