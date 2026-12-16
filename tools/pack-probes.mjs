// Bake local diffuse transfer, never the time of day. Units are metres.
import {readFileSync,writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

const axes=[[1,0,0],[-1,0,0],[0,1,0],[0,-1,0],[0,0,1],[0,0,-1]];
const byte=x=>Math.round(255*Math.max(0,Math.min(1,x)));
const linear=x=>x<=10?x/3294.6:((x/255+.055)/1.055)**2.4;
function check(ok){if(!ok)throw Error('Invalid GRM3 or probe volume');}

function surfaces(buf,min,max,emit){
  const u=i=>buf.readUInt32LE(i),f=i=>buf.readFloatLE(i);
  const meshes=[],materials=[];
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
        if(m)emit(vertex(k),vertex(k+32),vertex(k+64),m.map((v,a)=>v*buf[k+16+a]/255));
      }
    }
  }
  check(p===start);
  return hash;
}

export function bakeProbes(scene,origin,size){
  check(origin.length===3&&size.length===3&&origin.every(v=>Number.isInteger(v)&&Math.abs(v)<=1250)&&
    size.every(v=>Number.isInteger(v)&&v>=1&&v<=64));
  const count=size[0]*size[1]*size[2];
  check(count<=512);
  const min=origin.map(b=>8*b-5),max=min.map((v,i)=>v+size[i]*8+10);
  // Sparse 25 cm voxels with a halo for rays leaving the authored region.
  const sx=(max[0]-min[0])*4,sy=(max[1]-min[1])*4,sz=(max[2]-min[2])*4;
  const grid=new Uint32Array(sx*sy*sz),cells=[null];
  function triangle(a,b,c,rgb){
    if(a.some((v,i)=>Math.max(v,b[i],c[i])<min[i]||Math.min(v,b[i],c[i])>=max[i]))return;
    const [u,v,w]=b.map((x,i)=>x-a[i]),[l,m,n]=c.map((x,i)=>x-a[i]);
    const x=v*n-w*m,y=w*l-u*n,z=u*m-v*l,length=Math.hypot(x,y,z);
    if(length<.0006)return;
    const steps=Math.ceil(7*Math.max(Math.hypot(u,v,w),Math.hypot(l,m,n),Math.hypot(u-l,v-m,w-n)));
    check(steps<=8192);
    const surface=[...rgb,x/length,y/length,z/length];
    let id=0;
    for(let i=0;i<=steps;i++)for(let j=0;j<=steps-i;j++){
      const X=Math.floor(4*(a[0]-min[0]+(i*u+j*l)/steps));
      const Y=Math.floor(4*(a[1]-min[1]+(i*v+j*m)/steps));
      const Z=Math.floor(4*(a[2]-min[2]+(i*w+j*n)/steps));
      if(X<0||Y<0||Z<0||X>=sx||Y>=sy||Z>=sz)continue;
      const slot=X+sx*(Y+sy*Z);
      if(!grid[slot])grid[slot]=id||=cells.push(surface)-1;
    }
  }
  const hash=surfaces(readFileSync(scene),min,max,triangle);
  const data=Buffer.alloc(32+count*24576);
  data.write('GRI1');data.writeUInt32LE(hash,4);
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
  let out=32,hits=0;
  for(let block=0;block<count;block++){
    const bx=block%size[0],by=Math.floor(block/size[0])%size[1],bz=Math.floor(block/(size[0]*size[1]));
    for(let i=0;i<512;i++){
      const index=22+32*bx+4*(i&7)+sx*(22+32*by+4*((i>>3)&7)+sy*(22+32*bz+4*(i>>6)));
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
  writeFileSync(scene+'.gri',data);
  return {bricks:count,hits,bytes:data.length};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const [, ,scene,...bounds]=process.argv;
  if(bounds.length!==6)throw Error('Usage: node tools/pack-probes.mjs scene.grm bx by bz nx ny nz (8 m bricks)');
  console.log(bakeProbes(scene,bounds.slice(0,3).map(Number),bounds.slice(3).map(Number)));
}
