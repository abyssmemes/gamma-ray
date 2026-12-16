// Bake local diffuse transfer, never the time of day. Units are metres.
import {readFileSync,writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

import {reflectionCubes} from './reflection-cubes.mjs';

const axes=[[1,0,0],[-1,0,0],[0,1,0],[0,-1,0],[0,0,1],[0,0,-1]];
const byte=x=>Math.round(255*Math.max(0,Math.min(1,x)));
const linear=x=>x<=10?x/3294.6:((x/255+.055)/1.055)**2.4;
function check(ok){if(!ok)throw Error('Invalid GRM3 or probe volume');}

function surfaces(buf,min,max,emit){
  const u=i=>buf.readUInt32LE(i),f=i=>buf.readFloatLE(i);
  const meshes=[],materials=[],canopy=[];
  const start=16+36*(u(4)+u(8))+24*u(12);
  check(buf.toString('ascii',0,4)==='GRM3'&&start<buf.length);
  let hash=2166136261;
  for(let i=0;i<start;i++)hash=Math.imul(hash^buf[i],16777619)>>>0;
  let off=start,p=16;
  for(let i=0;i<u(4);i++,p+=36){
    const count=u(p+4);
    check(u(p)===i&&!(count%3));
    meshes.push({off,count});
    off+=32*count;
  }
  const total=u(off);off+=4;
  for(let i=0;i<total;i++){
    let w=u(off),h=u(off+4);
    const flags=u(off+8),stride=flags&32?12:8,metal=f(off+16);
    off+=32;
    if(w&&h)for(;;){
      off+=w*h*stride;
      check(off<=buf.length);
      if(w===1&&h===1)break;
      w=Math.max(1,w>>1);h=Math.max(1,h>>1);
    }
    const t=off-stride,diffuse=1-metal*(flags&8?buf[t+7]/255:1);
    canopy.push(!!(flags&256));
    materials.push(flags&(64|128|1024)?null:[0,1,2].map(j=>diffuse*(flags&1?linear(buf[t+j]):1)));
  }
  check(off===buf.length);
  for(let g=0;g<u(8);g++){
    const count=u(p+4),outside=min.some((x,i)=>f(p+24+i*4)<x||f(p+12+i*4)>max[i]);
    p+=36;
    if(outside){p+=count*24;continue;}
    for(let i=0;i<count;i++,p+=24){
      const mesh=meshes[u(p)],x=f(p+4),y=f(p+8),z=f(p+12),c=f(p+16),s=f(p+20),scale=Math.hypot(c,s);
      function vertex(k){return [x+c*f(k)+s*f(k+8),y+scale*f(k+4),z+c*f(k+8)-s*f(k)];}
      for(let j=0;j<mesh.count;j+=3){
        const k=mesh.off+j*32,m=materials[u(k+28)];
        if(m)emit(vertex(k),vertex(k+32),vertex(k+64),m.map((v,a)=>v*buf[k+16+a]/255),canopy[u(k+28)]);
      }
    }
  }
  check(p===start);
  return hash;
}

// Intersect the 1 m lattice edges against actual triangles, independently
// of the coarse voxel surface used for radiance. Keep a positive halo so
// the last cell in a brick has the same data when baked in isolation.
function separators(origin,size){
  const base=origin.map(x=>x*8+.5),dims=size.map(x=>x*8+1);
  const step=[1,dims[0],dims[0]*dims[1]];
  const edges=step.map(()=>new Uint8Array(step[2]*dims[2]));
  function insert(a,b,c){
    for(let axis=0;axis<3;axis++){
      const u=(axis+1)%3,v=(axis+2)%3;
      const left=Math.max(0,Math.ceil(Math.min(a[u],b[u],c[u])-base[u]));
      const right=Math.min(dims[u]-1,Math.floor(Math.max(a[u],b[u],c[u])-base[u]));
      if(left>right)continue;
      const bottom=Math.max(0,Math.ceil(Math.min(a[v],b[v],c[v])-base[v]));
      const top=Math.min(dims[v]-1,Math.floor(Math.max(a[v],b[v],c[v])-base[v]));
      if(bottom>top)continue;
      const bu=b[u]-a[u],bv=b[v]-a[v],cu=c[u]-a[u],cv=c[v]-a[v];
      const det=bu*cv-bv*cu;
      if(Math.abs(det)<1e-9)continue;
      for(let j=bottom;j<=top;j++)for(let i=left;i<=right;i++){
        const x=i+base[u]-a[u],y=j+base[v]-a[v];
        const s=(x*cv-y*cu)/det,t=(y*bu-x*bv)/det;
        if(Math.min(s,t,1-s-t)<-1e-7)continue;
        const h=a[axis]-base[axis]+s*(b[axis]-a[axis])+t*(c[axis]-a[axis]);
        const k=Math.floor(h);
        if(k<0||k>=dims[axis]-1)continue;
        const index=i*step[u]+j*step[v]+k*step[axis];
        // Zero denotes a clear edge. Use the nearest crossing from the
        // lower end when several surfaces cut one edge.
        const code=1+Math.round(14*(h-k));
        edges[axis][index]=Math.min(edges[axis][index]||15,code);
      }
    }
  }
  function store(data,out,x,y,z){
    const index=x+y*step[1]+z*step[2];
    for(let axis=0;axis<3;axis++){
      const e=edges[axis],u=step[(axis+1)%3],v=step[(axis+2)%3];
      data.writeUInt16LE(e[index]|(e[index+u]<<4)|(e[index+v]<<8)|(e[index+u+v]<<12),out+axis*2);
    }
  }
  return {insert,store};
}

export function bakeProbes(scene,origin,size,{legacy=false,reflections=[]}={}){
  check(origin.length===3&&size.length===3&&origin.every(v=>Number.isInteger(v)&&Math.abs(v)<=1250)&&
    size.every(v=>Number.isInteger(v)&&v>=1&&v<=64));
  const count=size[0]*size[1]*size[2];
  check(count<=512);
  // Sky visibility must see across a room, beyond the shorter bounce radius.
  const halo=legacy?5:9,first=4*halo+2;
  const min=origin.map(b=>8*b-halo),max=min.map((v,i)=>v+size[i]*8+2*halo);
  // Sparse 25 cm voxels with a halo for rays leaving the authored region.
  const sx=(max[0]-min[0])*4,sy=(max[1]-min[1])*4,sz=(max[2]-min[2])*4;
  const grid=new Uint32Array(sx*sy*sz),cells=[null];
  const barriers=legacy?null:separators(origin,size);
  const coverage=legacy?null:new Uint8Array(grid.length);
  function triangle(a,b,c,rgb,wood){
    if(a.some((v,i)=>Math.max(v,b[i],c[i])<min[i]||Math.min(v,b[i],c[i])>=max[i]))return;
    const [u,v,w]=b.map((x,i)=>x-a[i]),[l,m,n]=c.map((x,i)=>x-a[i]);
    const x=v*n-w*m,y=w*l-u*n,z=u*m-v*l,length=Math.hypot(x,y,z);
    if(length<.0006)return;
    if(barriers)barriers.insert(a,b,c);
    const steps=Math.ceil(7*Math.max(Math.hypot(u,v,w),Math.hypot(l,m,n),Math.hypot(u-l,v-m,w-n)));
    check(steps<=8192);
    // Projected area of a twig is much smaller than its 25 cm voxel.
    // Half the surface area approximates its silhouette from either side.
    // A solid wall always closes a touched voxel, independent of thickness.
    const samples=(steps+1)*(steps+2)/2;
    const opacity=wood?Math.min(255,Math.round(255*length*.25/(.25*.25*samples))):255;
    const surface=[...rgb,x/length,y/length,z/length];
    let id=0;
    for(let i=0;i<=steps;i++)for(let j=0;j<=steps-i;j++){
      const X=Math.floor(4*(a[0]-min[0]+(i*u+j*l)/steps));
      const Y=Math.floor(4*(a[1]-min[1]+(i*v+j*m)/steps));
      const Z=Math.floor(4*(a[2]-min[2]+(i*w+j*n)/steps));
      if(X<0||Y<0||Z<0||X>=sx||Y>=sy||Z>=sz)continue;
      const slot=X+sx*(Y+sy*Z);
      if(coverage)coverage[slot]=Math.min(255,coverage[slot]+opacity);
      if(!grid[slot])grid[slot]=id||=cells.push(surface)-1;
    }
  }
  const hash=surfaces(readFileSync(scene),min,max,triangle);
  const data=Buffer.alloc(32+count*512*(legacy?48:56));
  data.write(legacy?'GRI1':'GRI2');data.writeUInt32LE(hash,4);
  [...origin,...size].forEach((v,i)=>data.writeInt32LE(v,8+4*i));
  const cones=axes.map((axis,i)=>{
    const side=axes.filter((_,j)=>(i>>1)!==(j>>1));
    return [[0,0,0],...side].map(t=>{
      const d=axis.map((v,j)=>v+.62*t[j]);
      return Array.from({length:16},(_,k)=>{
        const [x,y,z]=d.map(v=>Math.round(v*(k+1)/Math.hypot(...d)));
        return x+sx*(y+sy*z);
      });
    });
  });
  // Equal-weight cosine hemisphere, fixed in world space. A roof cuts
  // off the sky even if it is too far to contribute much bounced light.
  const rays=Array.from({length:64},(_,i)=>{
    const t=(i+.5)/64,angle=i*2.39996323;
    const dx=Math.sqrt(t)*Math.cos(angle),dy=Math.sqrt(1-t),dz=Math.sqrt(t)*Math.sin(angle);
    return Array.from({length:32},(_,j)=>Math.round(dx*(j+1))+sx*(Math.round(dy*(j+1))+sy*Math.round(dz*(j+1))));
  });
  let out=32,hits=0;
  for(let block=0;block<count;block++){
    const bx=block%size[0],by=Math.floor(block/size[0])%size[1],bz=Math.floor(block/(size[0]*size[1]));
    for(let i=0;i<512;i++){
      const index=first+32*bx+4*(i&7)+sx*(first+32*by+4*((i>>3)&7)+sy*(first+32*bz+4*(i>>6)));
      if(barriers){
        barriers.store(data,out,bx*8+(i&7),by*8+((i>>3)&7),bz*8+(i>>6));
        let blocked=0;
        for(const ray of rays){
          let transmission=1,previous=0;
          for(const offset of ray){
            if(offset===previous)continue;
            previous=offset;
            transmission*=1-coverage[index+offset]/255;
            if(!transmission)break;
          }
          blocked+=1-transmission;
        }
        data[out+6]=byte(blocked/rays.length);
        data[out+7]=1; // Valid even when the sky is completely clear.
        out+=8;
      }
      for(let face=0;face<6;face++,out+=8){
        const axis=axes[face];
        let r=0,g=0,b=0,x=0,y=0,z=0,sum=0,d=0;
        for(const offsets of cones[face])for(let j=0;j<16;j++){
          const id=grid[index+offsets[j]];
          if(!id)continue;
          const a=cells[id],weight=(16-j)/16;
          const sign=a[3]*axis[0]+a[4]*axis[1]+a[5]*axis[2]>0?-weight:weight;
          r+=weight*a[0];g+=weight*a[1];b+=weight*a[2];
          x+=sign*a[3];y+=sign*a[4];z+=sign*a[5];
          sum+=weight;d+=weight*(j+1)*.25;
          break;
        }
        if(!sum)continue;
        hits++;
        const len=Math.max(.001,Math.hypot(x,y,z));
        data.set([byte(r/sum),byte(g/sum),byte(b/sum),byte(sum/5),
          byte(.5+.5*x/len),byte(.5+.5*y/len),byte(.5+.5*z/len),byte(d/sum/4)],out);
      }
    }
  }
  if(reflections.length){
    const cubes=reflectionCubes(hash,reflections,{min,sx,sy,sz,grid,cells,coverage});
    writeFileSync(scene+'.grs',cubes);
  }
  writeFileSync(scene+'.gri',data);
  return {bricks:count,hits,bytes:data.length};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const [, ,scene,...bounds]=process.argv;
  if(bounds.length!==6)throw Error('Usage: node tools/pack-probes.mjs scene.grm bx by bz nx ny nz (8 m bricks)');
  console.log(bakeProbes(scene,bounds.slice(0,3).map(Number),bounds.slice(3).map(Number)));
}
