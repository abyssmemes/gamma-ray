// Survey a local DoctorX installation through the same VFS as Gamma-Ray.
// PDA rectangles are schematic. Preserve metre scale and reserve space for joins.
import {spawnSync} from 'node:child_process';
import {readdirSync,writeFileSync} from 'node:fs';
import {resolve} from 'node:path';
import {pathToFileURL} from 'node:url';

function request(root,query){
  const exe=resolve('.build/axr/OutputDirectory/Binaries/Release/AdvancedXRay.exe');
  const input='|'+query.join('|')+'|';
  if(input.length>4095)throw Error('Survey request too large');
  const proc=spawnSync(exe,['-gamma_smoke','-gamma_nature'],{cwd:root,input,windowsHide:true,timeout:60000});
  if(proc.error||proc.status!==0)throw Error('Local X-Ray survey failed '+(proc.error??proc.status));
  const out=new Map,b=proc.stdout;
  for(let i=0;i<b.length;){
    const n=b.readUInt32LE(i);i+=4;
    const id=b.toString('ascii',i,i+n);i+=n;
    const size=b.readUInt32LE(i);i+=4;
    if(!n||n>128||size>b.length-i||out.has(id))throw Error('Bad survey record '+id);
    out.set(id,b.subarray(i,i+size));i+=size;
  }
  return out;
}

export function survey(root){
  const ids=readdirSync(resolve(root,'database/maps')).filter(f=>/^[a-z][a-z0-9_]{0,62}\.db$/.test(f)).map(f=>f.slice(0,-3)).sort();
  const records=request(root,['atlas',...ids]),rects=request(root,['atlas_rects']);
  const floats=(b,start,count)=>Array.from({length:count},(_,i)=>b.readFloatLE(start+4*i));
  return ids.filter(id=>id!=='fake_start').map(id=>{
    const b=records.get(id),r=rects.get(id);
    if(b?.length!==44||r?.length!==16||b.readUInt32LE(0)!==4)throw Error('Incomplete level '+id);
    const vertices=b.readUInt32LE(4),faces=b.readUInt32LE(8),bounds=floats(b,12,6),rect=floats(r,0,4);
    const bytes=b.readUInt32LE(36),flags=b.readUInt32LE(40);
    if(!faces||vertices<3||36+12*vertices+16*faces!==bytes||bytes>512*1024*1024||
        ![...bounds,...rect].every(Number.isFinite)||bounds.slice(0,3).some((v,i)=>v>=bounds[i+3]))throw Error('Invalid CFORM '+id);
    return {id,faces,vertices,bytes,bounds,rect,flags};
  });
}

export function arrange(rows,gap=128){
  if(!rows.length||rows.length>256||!Number.isFinite(gap)||gap<0)throw Error('Bad layout inputs');
  const base=rows.find(r=>r.id==='zaton')??rows[0];
  const center=(r,k)=>(r.rect[k]+r.rect[k+2])/2;
  const axes=[0,2];
  const zones=rows.map(r=>{
    const below=/^l\d+u_|^labx8$|^jupiter_underground$/.test(r.id);
    const goal=axes.map((axis,k)=>Math.round((center(r,k)-center(base,k))*(k?-4.5:4.5)));
    const half=axes.map(i=>(r.bounds[i+3]-r.bounds[i])/2);
    return {...r,below,goal,half,pos:goal.slice()};
  });
  // Keep original ordering along the least costly separating axis. A final
  // pairwise test prevents a failed fit from emitting an overlapping world.
  const pairs=[];
  for(let i=0;i<zones.length;i++)for(const b of zones.slice(i+1)){
    const a=zones[i];
    if(a.below===b.below)pairs.push([a,b]);
  }
  const separation=(a,b)=>a.half.map((v,k)=>v+b.half[k]+gap+2-Math.abs(a.pos[k]-b.pos[k]));
  for(let pass=0;pass<512;pass++){
    let worst=0;
    for(const [a,b] of pairs){
      const d=separation(a,b);
      const k=d[0]<d[1]?0:1;
      if(d[k]<=0)continue;
      const direction=a.pos[k]<b.pos[k]?-1:1;
      a.pos[k]+=direction*d[k]*0.5;
      b.pos[k]-=direction*d[k]*0.5;
      worst=Math.max(worst,d[k]);
    }
    if(worst<0.01)break;
  }
  if(pairs.some(([a,b])=>Math.min(...separation(a,b))>0.5))throw Error('Overlapping map envelopes');
  const anchor=zones.find(z=>z.id===base.id);
  const origin=axes.map((i,k)=>anchor.pos[k]-(base.bounds[i]+base.bounds[i+3])/2);
  const floor=Math.min(...zones.filter(z=>!z.below).map(z=>z.bounds[1]))-80;
  const lines=['GRU 2'];
  for(const z of zones){
    const offset=[0,z.below?Math.floor(floor-z.bounds[4]):0,0];
    for(let k=0;k<2;k++){
      const i=axes[k];
      offset[i]=Math.round(z.pos[k]-origin[k]-(z.bounds[i]+z.bounds[i+3])/2);
    }
    const bounds=z.bounds.map((v,i)=>v+offset[i%3]);
    if(!bounds.every(x=>Number.isFinite(x)&&Math.abs(x)<=50000))throw Error('Out of range '+z.id);
    lines.push(['region',z.id,...offset,...bounds].join(' '));
  }
  return lines.join('\n')+'\n';
}

if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const root=resolve('.build/cotz'), rows=survey(root);
  const layout=arrange(rows);
  writeFileSync(resolve(root,'survey.json'),JSON.stringify(rows,null,2));
  writeFileSync(resolve(root,'preview.gru'),layout);
  console.log(rows.length,'regions,',rows.reduce((n,r)=>n+r.faces,0),'CFORM triangles');
}
