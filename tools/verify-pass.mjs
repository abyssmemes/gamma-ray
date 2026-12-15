import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

function check(value,reason){if(!value)throw Error(reason);}
export function readRoute(text){
  const [tag,...lines]=text.trim().split(/\r?\n/);
  check(tag==='GRY1'&&lines.length>=5&&lines.length<128,'Invalid Yanov guide');
  const points=lines.map(line=>line.trim().split(/\s+/).map(Number));
  let last=0;
  for(const row of points){
    const [s,x,y]=row;
    check(row.length===3&&s>last&&x>-130&&x<-20&&y>0&&y<80,'Invalid pass waypoint');
    last=s;
  }
  check(points[0][0]===348&&last===1060,'Wrong endpoints');
  return s=>{
    if(s<=348)return points[0].slice(1);
    if(s>=1060)return points.at(-1).slice(1);
    const i=points.findIndex(row=>row[0]>=s)-1;
    const a=points[i],b=points[i+1],p=points[Math.max(0,i-1)],q=points[Math.min(points.length-1,i+2)];
    const span=b[0]-a[0],t=(s-a[0])/span,k=t*t*(3-2*t);
    return [1,2].map(j=>a[j]*(1-k)+b[j]*k+span*t*(1-t)*
      ((1-t)*(b[j]-p[j])/(b[0]-p[0])-t*(q[j]-a[j])/(q[0]-a[0])));
  };
}
export function verifyPass(csv,log,frames,route,reverse=false){
  const sample=readRoute(route);
  check((log.match(/Gamma pass: new actor on Zaton road/g)||[]).length===1&&
    !log.includes('Gamma atlas: site ')&&log.includes('Gamma pass: '+(reverse?'returned':'arrived')+' frame '),'Missing continuous traversal');
  const cuts=[...log.matchAll(/Gamma pass: cut (\d) faces (\d+) area ([\d.]+)/g)];
  check(cuts.length===2&&cuts.every((m,i)=>+m[1]===i&&+m[2]>0&&Math.abs(+m[3]-[10608,17165.821][i])<.1),'Incorrect ground cut');
  const area={normal:0,fast:0};
  for(const [,key,n] of log.matchAll(/Gamma R4 cut: (normal|fast) buffer \d+ faces \d+ area ([-\d.]+)/g))area[key]+=+n;
  check(Object.values(area).every(v=>Math.abs(v-27773.821)<.1)&&/Gamma pass: visual rim and fragments [1-9]/.test(log),'R4 boundary mismatch');
  check(log.includes('Gamma atlas: details Jupiter')&&(!reverse||log.includes('Gamma atlas: details Zaton')),'Wrong regional foliage');
  const active=new Set();
  for(const line of frames.trim().split(/\r?\n/).slice(1)){
    const [tick,world,objects,us,renderer,paused]=line.split(',');
    if(/^"zaton\\?"$/i.test(world)&&+objects>0&&+us>0&&renderer==='4'&&paused==='0')active.add(+tick);
  }
  const [header,...lines]=csv.trim().split(/\r?\n/);
  check(header==='frame,ms,actor,x,y,z,camX,camY,camZ,dirX,dirZ,owner,face,ground,material,sector,box,contacts,cached,draws','Invalid trace');
  let prev,walk=0,step=0,camera=0,offset=0,maxPassGap=0,furthest=0;
  const ownership=[],sectors=[],masks=new Set();
  for(const line of lines){
    const fields=line.split(',');
    check(fields.length===20&&fields.every(v=>v.trim()&&Number.isFinite(+v)),'Corrupt walk sample');
    const r=fields.map(Number);
    const [tick,ms,actor,x,y,z,cx,cy,cz,,,owner,face,ground,mat,sector,box]=r;
    const s=-z,at=' at '+tick;
    check(active.has(tick),'Level unloaded or paused'+at);
    if(prev){
      check(tick===prev[0]+1&&ms===prev[1]+33&&actor===prev[2],'Frame, clock or actor changed'+at);
      const d=Math.hypot(x-prev[3],y-prev[4],z-prev[5]);
      walk+=d;step=Math.max(step,d);
      camera=Math.max(camera,Math.hypot(cx-prev[6],cy-prev[7],cz-prev[8]));
      check(d<.42&&camera<.55,'Position or camera jump'+at);
    }else check(Math.hypot(x+119,z+348)<.3&&mat===4,'Wrong Zaton spawn');
    const [guideX]=sample(s);
    offset=Math.max(offset,Math.abs(guideX-x));
    check(offset<4&&face>=0&&cy-y>1&&cy-y<2.2,'Lost road or camera'+at);
    const expected=s<=444?-1:s>=888?0:1;
    check(owner===expected&&(box&(1<<(owner+1)))!==0,'Collision ownership mismatch'+at);
    check([115,268].includes(sector)&&Math.abs(y-ground)<.28,'Lost support or invalid sector'+at);
    if(owner===1){
      maxPassGap=Math.max(maxPassGap,Math.abs(y-ground));
      check(maxPassGap<.09,'Lost support on new terrain'+at);
    }
    if(ownership.at(-1)!==owner)ownership.push(owner);
    if(sectors.at(-1)!==sector)sectors.push(sector);
    masks.add(box);
    furthest=Math.max(furthest,s);
    prev=r;
  }
  check(ownership.join()===(reverse?'-1,1,0,1,-1':'-1,1,0')&&masks.has(5)&&masks.has(6),'Missing seam');
  check(sectors.join()===(reverse?'115,268,115':'115,268')&&furthest>1059.5,'Missing Yanov visit');
  check(reverse?Math.hypot(prev[3]+119,prev[5]+348)<2:Math.hypot(prev[3]+30,prev[5]+1060)<2,'Invalid destination');
  check(prev[17]===3&&prev[18]===3&&prev[19]>100,'Missing physical contacts, cache or draws');
  return {frames:lines.length,walkM:+walk.toFixed(2),maxStepM:+step.toFixed(3),maxCameraM:+camera.toFixed(3),
    maxRoadGapMm:Math.ceil(maxPassGap*1000),maxOffsetM:+offset.toFixed(2),ownership,sectors};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href)
  console.log(JSON.stringify(verifyPass(...process.argv.slice(2,6).map(file=>readFileSync(file,'utf8')),process.argv[6]==='Reverse')));
