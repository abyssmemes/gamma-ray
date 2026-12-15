// Build two independent height fields and a Hermite transition strip.
// The common grid is quantized only after interpolation, in world metres.
import {mkdirSync,readFileSync,writeFileSync,renameSync} from 'node:fs';
import {join} from 'node:path';
import {pathToFileURL} from 'node:url';
import {encode} from './seam.mjs';

export const scene=JSON.parse(readFileSync(new URL('../worlds/terrain.json',import.meta.url),'utf8'));
const check=(ok,msg)=>{if(!ok)throw Error(msg);};
const mix=(a,b,t)=>a+(b-a)*t;
const smooth=t=>t*t*(3-2*t);
function hermite(a,b,da,db,t){
  return mix(a,b,smooth(t))+t*(1-t)*((1-t)*da-t*db);
}
function cubic(list,t){
  const last=list.length-1,q=t*last,i=Math.min(last-1,Math.floor(q));
  const a=list[i],b=list[i+1];
  return hermite(a,b,i===0?b-a:(b-list[i-1])*.5,i+1===last?b-a:(list[i+2]-a)*.5,q-i);
}
export function compileTerrain(w=scene){
  const {step,west,east,north,south}=w;
  check(w.version===1&&west===216&&east===280&&step===.5&&north.z===544&&south.z===464&&
    north.size===64&&south.size===64,'Unsupported Zaton terrain layout');
  const bounds=[north.z,north.z-north.size,south.z,south.z-south.size];
  const cols=1+(east-west)/step;
  function source(tile){
    const grid=tile.heights;
    check(Array.isArray(grid)&&grid.length>=2&&grid.length<=129&&grid.every(r=>Array.isArray(r)&&
      r.length>=2&&r.length<=129&&r.length===grid[0].length&&r.every(h=>Number.isFinite(h)&&h>=-12&&h<40)),
      'Invalid controls for '+tile.name);
    const columns=Array.from({length:cols},(_,x)=>grid.map(row=>cubic(row,x/(cols-1))));
    const sculpt=tile.offsets;
    if(sculpt!==undefined)check(Array.isArray(sculpt)&&sculpt.length===129&&sculpt.every(r=>
      Array.isArray(r)&&r.length===cols&&r.every(v=>Number.isFinite(v)&&Math.abs(v)<=12)),
      'Invalid sculpt offsets for '+tile.name);
    return (i,z)=>cubic(columns[i],(tile.z-z)/tile.size)+(sculpt?.[Math.round((tile.z-z)/step)][i]??0);
  }
  const upper=source(north),lower=source(south),length=bounds[1]-bounds[2];
  const field=[];
  for(let j=0;j<=(bounds[0]-bounds[3])/step;j++){
    const z=bounds[0]-j*step,t=Math.min(1,Math.max(0,(bounds[1]-z)/length));
    const row=[];
    for(let i=0;i<cols;i++){
      const x=west+i*step;
      let h;
      if(z>=bounds[1])h=upper(i,z);
      else if(z<=bounds[2])h=lower(i,z);
      else{
        const a=upper(i,bounds[1]),b=lower(i,bounds[2]);
        const da=(a-upper(i,bounds[1]+step))/step;
        const db=(lower(i,bounds[2]-step)-b)/step;
        // Keep a one-sample tangent on each side. Central-difference normals
        // on an authored edge then depend only on that source, so changing
        // the ridge cannot invalidate the far tile's boundary lighting.
        const span=length-2*step;
        h=hermite(a+da*step,b-db*step,da*span,db*span,(bounds[1]-z-step)/span);
      }
      // Shared microrelief uses absolute coordinates, including on boundary rows.
      const relief=.062*Math.sin(.59*x+.48*z)+.046*Math.sin(.33*x-.98*z)+.024*Math.cos(1.7*x+.9*z);
      row.push({p:[x,Math.fround(h+relief),z],blend:Math.fround(smooth(t))});
    }
    field.push(row);
  }
  const last=field.length-1;
  for(let j=0;j<=last;j++)for(let i=0;i<cols;i++){
    const a=Math.max(0,i-1),b=Math.min(cols-1,i+1),c=Math.max(0,j-1),d=Math.min(last,j+1);
    const nx=(field[j][a].p[1]-field[j][b].p[1])/((b-a)*step);
    const nz=(field[d][i].p[1]-field[c][i].p[1])/((d-c)*step);
    const size=Math.hypot(nx,1,nz);
    field[j][i].normal=[nx,1,nz].map(n=>Math.fround(n/size));
  }
  const parts=[0,1,2].map(index=>{
    const start=(bounds[0]-bounds[index])/step,end=(bounds[0]-bounds[index+1])/step;
    const vertices=[],attributes=[],faces=[];
    for(let j=start;j<=end;j++)for(let i=0;i<cols;i++){
      const v=field[j][i];
      vertices.push(v.p);
      attributes.push([...v.normal,v.blend]);
      if(j===end||i===cols-1)continue;
      const a=(j-start)*cols+i,b=a+1,c=a+cols,d=c+1;
      faces.push([a,b,c,6],[c,b,d,6]);
    }
    const geo=encode(index,{vertices,faces});
    geo.write('GRT1');
    const shading=Buffer.alloc(vertices.length*16);
    attributes.forEach((attr,j)=>attr.forEach((n,k)=>shading.writeFloatLE(n,16*j+4*k)));
    return Buffer.concat([geo,shading]);
  });
  validateTerrain(parts);
  return parts;
}

export function validateTerrain(parts){
  check(parts.length===3,'Expected three terrain packages');
  const width=129;
  const sections=parts.map((b,i)=>{
    const rows=i===1?33:129,nv=width*rows,nt=(width-1)*(rows-1)*2;
    const faces=16+nv*12,attrs=faces+nt*16;
    check(b.length===attrs+nv*16&&b.toString('ascii',0,4)==='GRT1'&&b.readUInt32LE(4)===i&&
      b.readUInt32LE(8)===nv&&b.readUInt32LE(12)===nt,'Malformed terrain package '+i);
    const y=k=>b.readFloatLE(20+12*k);
    for(let k=0;k<nv;k++){
      const u=attrs+k*16,x=b.readFloatLE(16+k*12),z=b.readFloatLE(24+k*12);
      const [nx,ny,nz,blend]=[0,4,8,12].map(o=>b.readFloatLE(u+o));
      check(x===216+(k%width)*.5&&z===[544,480,464][i]-Math.floor(k/width)*.5&&y(k)>-16&&y(k)<45&&
        ny>0&&Math.abs(Math.hypot(nx,ny,nz)-1)<1e-5&&blend>=0&&blend<=1,'Invalid terrain vertex '+k);
    }
    for(let f=0;f<nt;f++){
      const cell=f>>1,a=cell+Math.floor(cell/128),off=faces+16*f;
      const expected=f%2?[a+width,a+1,a+width+1,6]:[a,a+1,a+width,6];
      check(expected.every((n,j)=>n===b.readUInt32LE(off+4*j)),'Broken terrain topology at '+f);
    }
    return {b,nv,attrs,y};
  });
  let gradeDelta=0;
  for(let i=1;i<3;i++){
    const left=sections[i-1],right=sections[i];
    for(let x=0;x<width;x++){
      const k=left.nv-width+x;
      for(const [p,q,n] of [[16+k*12,16+x*12,12],[left.attrs+k*16,right.attrs+x*16,16]])
        check(left.b.subarray(p,p+n).equals(right.b.subarray(q,q+n)),'Split boundary at '+i+'/'+x);
      const delta=Math.abs(left.y(k-width)-2*left.y(k)+right.y(x+width))/.5;
      gradeDelta=Math.max(gradeDelta,delta);
    }
  }
  check(gradeDelta<.22,'Abrupt grade change at seam');
  return {edges:2,samples:width*2,gradeDelta,triangles:sections.map(p=>p.b.readUInt32LE(12))};
}
export function buildTerrain(dir,source){
  const parts=compileTerrain(source?JSON.parse(readFileSync(source,'utf8')):scene);
  const prefix=source?'gamma-sculpt-':'gamma-land-';
  mkdirSync(dir,{recursive:true});
  parts.forEach((data,i)=>{
    const path=join(dir,prefix+i+'.grt');
    writeFileSync(path+'.tmp',data);renameSync(path+'.tmp',path);
  });
  return validateTerrain(parts);
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href)
  console.log(buildTerrain(process.argv[2]||'.build/cop',process.argv[3]));
