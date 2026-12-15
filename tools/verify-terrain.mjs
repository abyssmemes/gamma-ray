import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
import {validateTerrain} from './terrain.mjs';
const check=(ok,msg)=>{if(!ok)throw Error(msg);};
export function verifyCut(log,link=false){
  const area=+log.match(/Gamma cut: \d+ native faces, ([\d.]+) square metres/)?.[1];
  const projected={normal:0,fast:0};
  for(const [,pass,value] of log.matchAll(/Gamma R4 cut: (normal|fast) buffer \d+ faces \d+ area ([-\d.]+)/g))
    projected[pass]+=+value;
  check([area,...Object.values(projected)].every(n=>Math.abs(n-12800)<.05),'Ground coverage mismatch');
  for(const pass of ['Gamma cut','Gamma R4 cut'])
    check(+log.match(new RegExp(pass+': (\\d+) transition triangles'))?.[1]>832,'Missing transition mesh in '+pass);
  const delta=+log.match(/Gamma cut: 12800 columns, 1792 edge pairs, max delta ([\d.]+)/)?.[1];
  check(delta<.05,'Missing or open perimeter');
  check(log.includes('Gamma link: Zaton 216 544 Jupiter 160 576 samples 16641+16641')===link,'Unexpected map sources');
  return {area,edgeDeltaMm:+(delta*1000).toFixed(2),link};
}
function height(bytes,id,x,z,live){
  const nv=bytes.readUInt32LE(8),nt=bytes.readUInt32LE(12);
  check(Number.isInteger(id)&&id>=0&&id<nt,'Invalid face ID');
  const [a,b,c]=[0,4,8].map((k,j)=>{
    const index=bytes.readUInt32LE(16+nv*12+id*16+k);
    const point=[0,4,8].map(n=>bytes.readFloatLE(16+12*index+n));
    if(live){
      const y=live.heights[j];
      check(y>-16&&y<45&&(!live.seen.has(index)||live.seen.get(index)===y),'Inconsistent vertex height');
      live.seen.set(index,y);
      point[1]=y;
    }
    return point;
  });
  const cross=(u,v,x,z)=>(v[0]-u[0])*(z-u[2])-(v[2]-u[2])*(x-u[0]);
  const det=cross(a,b,c[0],c[2]);
  let result=0;
  for(const [p,q,r] of [[a,b,c],[b,c,a],[c,a,b]]){
    const w=cross(p,q,x,z)/det;
    check(w>=-.001,'Hit outside local face '+id);
    result+=r[1]*w;
  }
  return result;
}
export function verifyTerrain(csv,parts,reverse=false,side='Straight',link=false){
  validateTerrain(parts);
  const [header,...lines]=csv.trim().split(/\r?\n/);
  check(header==='tick,actor,x,y,z,cameraY,package,localFace,surface,box,sector,contacts,cached,draws,probes'+(link?',ya,yb,yc':''),'Invalid land trace');
  const seen=parts.map(()=>new Map());
  const keys=header.split(',');
  const rows=lines.map(line=>{
    const fields=line.split(',');
    check(fields.length===keys.length&&fields.every(x=>x.trim()!==''&&Number.isFinite(+x)),'Invalid land sample');
    return Object.fromEntries(keys.map((k,i)=>[k,+fields[i]]));
  });
  const first=rows[0],last=rows.at(-1),sequence=[],boxes=new Set();
  const progress=r=>reverse?r.z-450:494-r.z;
  check(rows.length>100&&Math.abs(progress(first))<.2&&progress(last)>43.999,'Incomplete traverse');
  let prev,maxGround=0,maxCamera=0,highest=-Infinity,lowest=Infinity;
  for(const r of rows){
    const at=' at '+r.tick;
    check(r.actor===first.actor&&r.sector===first.sector&&r.sector>=0,'Actor or sector changed'+at);
    check(r.probes===1024,'Missing boundary ray'+at);
    check(Number.isInteger(r.package)&&r.package>=0&&r.package<3,'Missing ground package'+at);
    check((r.box&(1<<r.package))!==0,'Missing collision candidates'+at);
    const ground=height(parts[r.package],r.localFace,r.x,r.z,link?{seen:seen[r.package],heights:[r.ya,r.yb,r.yc]}:null);
    check(Math.abs(ground-r.surface)<.001,'Face height mismatch'+at);
    const gap=Math.abs(r.y-ground);
    check(gap<.12&&r.cameraY-r.y>1&&r.cameraY-r.y<2.1,'Lost support or camera'+at);
    if(r.tick-first.tick>40)maxGround=Math.max(maxGround,gap);
    highest=Math.max(highest,ground);lowest=Math.min(lowest,ground);
    if(prev){
      check(prev.tick+1===r.tick&&Math.hypot(prev.x-r.x,prev.z-r.z,prev.y-r.y)<.75,'Frame or position jump'+at);
      const delta=Math.abs(prev.cameraY-r.cameraY);
      maxCamera=Math.max(maxCamera,delta);
      check(delta<.35,'Camera jumped'+at);
    }
    if(sequence.at(-1)!==r.package)sequence.push(r.package);
    boxes.add(r.box);prev=r;
  }
  check(sequence.join()===(reverse?'2,1,0':'0,1,2')&&boxes.has(3)&&boxes.has(6),'Invalid crossing sequence');
  check(last.contacts===7&&last.cached===7&&last.draws>first.draws,'Missing physical contacts, reuse or rendering');
  const angles=[14,30].map(distance=>{
    const a=rows.find(r=>progress(r)>=distance-1),b=rows.find(r=>progress(r)>=distance+1);
    return Math.atan2(b.x-a.x,Math.abs(b.z-a.z))*180/Math.PI;
  });
  const straight=reverse?18.8:-18.8;
  const sign=side==='Left'?1:-1;
  check(side==='Straight'?angles.every(n=>Math.abs(n-straight)<10):
    (angles[0]-straight)*sign>15&&(straight-angles[1])*sign>15,'Incorrect heading');
  return {reverse,side,frames:rows.length,sequence,angles:angles.map(a=>+a.toFixed(1)),
    rangeM:+(highest-lowest).toFixed(3),maxGroundMm:Math.ceil(maxGround*1000),maxCameraMm:Math.ceil(maxCamera*1000),
    contacts:last.contacts,cached:last.cached,edgeRays:first.probes};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const [file,prefix,way,side,mode,log]=process.argv.slice(2);
  const link=mode==='Jupiter';
  const cut=log?verifyCut(readFileSync(log,'utf8'),link):undefined;
  console.log(JSON.stringify({...verifyTerrain(readFileSync(file,'utf8'),
    [0,1,2].map(i=>readFileSync(prefix+i+'.grt')),way==='Reverse',side,link),cut}));
}
