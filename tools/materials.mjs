// Offline only. Two packed RGBA8 planes, plus an optional sRGB emission map.
import {readFileSync} from 'node:fs';
import {inflateSync,crc32} from 'node:zlib';
import {resolve,dirname} from 'node:path';

function check(ok,reason){if(!ok)throw Error(reason);}
function paeth(x,y,z){
  const p=x+y-z,a=Math.abs(p-x),b=Math.abs(p-y),c=Math.abs(p-z);
  return a<=b&&a<=c?x:b<=c?y:z;
}
export function png(path){
  const bytes=readFileSync(path);
  const valid=condition=>check(condition,'Expected 8-bit non-interlaced PNG, grayscale/RGB(A), powers of two up to 2048: '+path);
  valid(bytes.subarray(0,8).toString('hex')==='89504e470d0a1a0a');
  let w,h,channels,end=false;
  const parts=[];
  for(let i=8;i+12<=bytes.length;){
    const n=bytes.readUInt32BE(i),type=bytes.toString('ascii',i+4,i+8),start=i+8;
    valid(start+n+4<=bytes.length&&crc32(bytes.subarray(i+4,start+n))===bytes.readUInt32BE(start+n));
    if(type==='IHDR'){
      valid(i===8&&n===13);
      w=bytes.readUInt32BE(start);h=bytes.readUInt32BE(start+4);
      channels=({0:1,2:3,4:2,6:4})[bytes[start+9]];
      valid(channels&&bytes[start+8]===8&&!bytes[start+10]&&!bytes[start+11]&&!bytes[start+12]&&
        [w,h].every(v=>v>0&&v<=2048&&!(v&(v-1))));
    }else if(type==='IDAT')parts.push(bytes.subarray(start,start+n));
    else if(type==='IEND'){end=true;break;}
    i=start+n+4;
  }
  valid(end&&channels&&parts.length);
  const stride=w*channels,length=h*(stride+1);
  const raw=inflateSync(Buffer.concat(parts),{maxOutputLength:length});
  valid(raw.length===length);
  const data=Buffer.alloc(stride*h);
  let k=0;
  for(let y=0;y<h;y++){
    const filter=raw[k++];
    valid(filter<=4);
    for(let x=0;x<stride;x++){
      const p=y*stride+x,a=x>=channels?data[p-channels]:0,b=y?data[p-stride]:0;
      const c=x>=channels&&y?data[p-stride-channels]:0;
      data[p]=raw[k++]+(filter===0?0:filter===1?a:filter===2?b:filter===3?(a+b)>>1:paeth(a,b,c));
    }
  }
  return {w,h,channels,data};
}
const names=['map_Kd','norm','map_Pr','map_Pm','map_AO','map_Ke'];
export function property(mat,library,key,args){
  if(key==='gr_wind'||key==='gr_canopy'||key==='gr_cutout'||key==='gr_porous'||key==='gr_grass'||key==='gr_neon'){
    check(args.length===1&&/^[01]$/.test(args[0]),'Expected 0 or 1 for '+key);
    mat[key.slice(3)]=args[0]==='1';
  }else if(key==='Pr'||key==='Pm'){
    const v=Number(args[0]);
    check(Number.isFinite(v)&&v>=0&&v<=1,'Expected '+key+' in [0,1]');
    mat[key]=v;
  }else if(key==='Ke'){
    check(args.length===3&&args.every(v=>Number(v)>=0&&Number(v)<=64),'Expected RGB emission in [0,64]');
    mat.Ke=args.map(Number);
  }else{
    if(['map_Bump','map_bump','bump'].includes(key))key='norm';
    if(!names.includes(key))return;
    check(args.length&&!args[0].startsWith('-'),'Use a plain PNG path after '+key);
    mat.maps??={};
    mat.maps[key]=resolve(dirname(library),args.join(' '));
  }
}
const linear=Array.from({length:256},(_,i)=>i<=10?i/3294.6:((i/255+.055)/1.055)**2.4);
const srgb=x=>Math.round(255*(x<=.0031308?12.92*x:1.055*x**(1/2.4)-.055));
const encode=v=>Math.round(127.5*(v+1));
function planes(images,w,h,cutout){
  const [base,normal,rough,metal,ao,glow]=images;
  const data=Buffer.alloc(w*h*4*(glow?3:2)),b=w*h*4;
  if(normal)check(normal.channels>=3,'Expected tangent-space RGB normal map');
  for(let i=0;i<w*h;i++){
    const p=4*i;
    for(let j=0;j<3;j++){
      data[p+j]=base?base.data[i*base.channels+(base.channels>=3?j:0)]:255;
      if(glow)data[b*2+p+j]=glow.data[i*glow.channels+(glow.channels>=3?j:0)];
    }
    data[p+3]=cutout?base.data[i*4+3]:ao?ao.data[i*ao.channels]:255;
    if(normal){
      const k=i*normal.channels,x=normal.data[k]-127.5,y=normal.data[k+1]-127.5,z=normal.data[k+2]-127.5;
      check(z>=-.5,'Normal map must point out of the surface');
      const n=Math.hypot(x,y,z);
      data[b+p]=encode(x/n);data[b+p+1]=encode(y/n);
    }else data[b+p]=data[b+p+1]=128;
    data[b+p+2]=rough?rough.data[i*rough.channels]:255;
    data[b+p+3]=metal?metal.data[i*metal.channels]:255;
  }
  return data;
}
// Preserve the silhouette at the shared colour/shadow threshold. Scale
// only the emitted mip. Feed the unscaled mean into the next reduction.
function alphaCoverage(data,n){
  let visible=0;
  for(let i=0;i<n;i++)visible+=data[4*i+3]>=97;
  return visible/n;
}
function matchCoverage(data,n,target){
  if(n<64||target===0||target===1)return data;
  const bins=new Uint32Array(256);
  for(let i=0;i<n;i++)bins[data[4*i+3]]++;
  const wanted=Math.round(target*n);
  let sum=0,best=97,error=n+1;
  for(let i=255;i>0;i--){
    sum+=bins[i];
    const diff=Math.abs(sum-wanted);
    if(diff<error||(diff===error&&Math.abs(i-97)<Math.abs(best-97))){
      best=i;error=diff;
    }
  }
  if(best===97)return data;
  const scaled=Buffer.from(data),factor=Math.min(3,96.5/(best-.5));
  for(let i=3;i<n*4;i+=4)scaled[i]=Math.min(255,Math.round(data[i]*factor));
  return scaled;
}
function downsample(src,w,h,cutout){
  const xsize=Math.max(w>>1,1),ysize=Math.max(h>>1,1),b=w*h*4,d=xsize*ysize*4;
  const result=Buffer.alloc(d*(src.length/b));
  for(let y=0;y<ysize;y++)for(let x=0;x<xsize;x++){
    const p=(y*xsize+x)*4,i=(y*w+x)*8,r=w>1?4:0,t=h>1?w*4:0;
    let nx=0,ny=0,nz=0,ao=0,rough2=0,metal=0;
    for(const off of [i,i+r,i+t,i+r+t]){
      const a=src[b+off]/127.5-1,c=src[b+off+1]/127.5-1;
      nx+=a;ny+=c;nz+=Math.sqrt(Math.max(0,1-a*a-c*c));
      ao+=src[off+3];rough2+=src[b+off+2]**2;metal+=src[b+off+3];
    }
    const length=Math.max(1e-6,Math.hypot(nx,ny,nz));
    result[p+3]=Math.round(ao/4);
    result[d+p]=encode(nx/length);result[d+p+1]=encode(ny/length);
    result[d+p+2]=Math.round(Math.sqrt(rough2/4));result[d+p+3]=Math.round(metal/4);
    for(let plane=0;plane*b<src.length;plane+=2)for(let j=0;j<3;j++){
      const k=plane*b+i+j;
      if(cutout&&ao>0){
        // Transparent padding contributes no colour to a partially covered leaf.
        const alpha=o=>src[i+o+3];
        result[plane*d+p+j]=srgb((linear[src[k]]*alpha(0)+linear[src[k+r]]*alpha(r)+
          linear[src[k+t]]*alpha(t)+linear[src[k+r+t]]*alpha(r+t))/ao);
      }else result[plane*d+p+j]=srgb((linear[src[k]]+linear[src[k+r]]+linear[src[k+t]]+linear[src[k+r+t]])/4);
    }
  }
  return result;
}
export class Materials {
  ids=new Map();
  items=[];
  id(mat){
    const signature=JSON.stringify(mat);
    if(!this.ids.has(signature)){
      check(this.items.length<4096,'Too many materials');
      this.ids.set(signature,this.items.length);
      this.items.push(mat);
    }
    return this.ids.get(signature);
  }
  write(append){
    const count=Buffer.alloc(4);count.writeUInt32LE(this.items.length);
    append([count]);
    for(const mat of this.items){
      const images=names.map(name=>mat.maps?.[name]?(this.images?.get(mat.maps[name])??png(mat.maps[name])):null);
      if(mat.wind||mat.canopy)check(images[0],"Wind requires a diffuse map");
      if(mat.grass)check(mat.wind&&!mat.canopy,"Grass requires gr_wind without gr_canopy");
      if(mat.porous)check(images[0],"Porous material requires a diffuse map");
      if(mat.cutout)check(images[0]?.channels===4&&!images[4],'Cutout needs RGBA without separate AO');
      const first=images.find(Boolean);
      let w=first?.w??0,h=first?.h??0;
      check(images.every(m=>!m||m.w===w&&m.h===h),'All maps in one material must have the same dimensions');
      let pixels=first?planes(images,w,h,mat.cutout):null;
      const coverage=mat.cutout?alphaCoverage(pixels,w*h):0;
      // An offline limit drops only the highest mip levels. Use the same
      // colour/alpha filter as the rest of the chain.
      if(mat.maxDimension!==undefined){
        const d=mat.maxDimension;
        check(Number.isInteger(d)&&d>=1&&d<=2048&&!(d&(d-1)),'Invalid material limit');
        while(Math.max(w,h)>d){
          pixels=downsample(pixels,w,h,mat.cutout);
          w=Math.max(1,w>>1);h=Math.max(1,h>>1);
        }
      }
      const header=Buffer.alloc(32);
      header.writeUInt32LE(w,0);header.writeUInt32LE(h,4);
      const flags=(mat.cutout?64:0)|(mat.wind?128:0)|(mat.canopy?256:0)|(mat.porous?512:0)|(mat.grass?1024:0)|(mat.neon?2048:0);
      header.writeUInt32LE(images.reduce((mask,m,i)=>m?mask|(1<<i):mask,flags),8);
      const rough=mat.Pr??(images[2]?1:mat.ns?(2/(mat.ns+2))**.25:.7);
      const metal=mat.Pm??(images[3]?1:0);
      const emission=mat.Ke??(images[5]?[1,1,1]:[0,0,0]);
      if(mat.neon)check(emission.some(v=>v>0),'Neon requires nonzero emission');
      [rough,metal,...emission].forEach((v,i)=>header.writeFloatLE(v,12+i*4));
      append([header]);
      if(!first)continue;
      // Start at the retained resolution.
      for(;;){
        append([mat.cutout?matchCoverage(pixels,w*h,coverage):pixels]);
        if(w===1&&h===1)break;
        pixels=downsample(pixels,w,h,mat.cutout);
        w=Math.max(1,w>>1);h=Math.max(1,h>>1);
      }
    }
  }
}
