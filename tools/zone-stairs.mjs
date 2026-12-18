// Select actual landings outside the lift, in world coordinates.
import {readFileSync,writeFileSync} from 'node:fs';
import {resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';

export function stairs(layout,survey) {
  const links=layout.trim().split(/\r?\n/).filter(l=>l.startsWith('threshold ')).map(l=>l.split(' ').slice(1).map(Number));
  const id=links.findIndex(([a,b])=>a===2&&b===4);
  assert(id>=0,'Missing X8 link');
  const [,,ax,ay,az,bx,by,bz]=links[id];
  assert(Math.hypot(ax-bx,az-bz)<.5,'Lift shafts are misaligned');
  const x=(ax+bx)/2,z=az-3;
  const ends=[new Map(),new Map()];
  for(const line of survey.split(/\r?\n/)) {
    const [link,side,zone,u,v,y,ny,m,s]=line.split(',').map(Number);
    if(link!==id||Math.abs(x-u)>.68||Math.abs(z-v)>.38)continue;
    assert(zone===(side?4:2)&&[u,v,y,ny,m,s].every(Number.isFinite),'Invalid landing sample');
    const key=u+','+v;
    if(!ends[side].has(key))ends[side].set(key,[]);
    ends[side].get(key).push({y,ny,m,s});
  }
  const [[top,a],[bottom,b]]=ends.map((rays,i)=>{
    assert(rays.size>=15,'Insufficient lift approach samples');
    const floor=[...rays.values()].map(column=>{
      const p=column.find(h=>h.ny>.95&&h.m===11&&Math.abs(h.y-(i?by:ay+7.45))<.3);
      assert(p&&!column.some(h=>h.y>p.y+.20&&h.y<p.y+2.25),'Blocked lift approach');
      return p;
    }).sort((a,b)=>a.y-b.y);
    assert(floor.at(-1).y-floor[0].y<.025&&floor.every(h=>h.s===floor[0].s),'Uneven landing or sector split');
    return [floor[Math.floor(floor.length/2)].y,floor[0].s];
  });
  const flights=2*Math.round((top-bottom)/4);
  assert(flights>=2&&flights<=128&&(top-bottom)/flights>=1.8&&(top-bottom)/flights<=2.2,'Unsupported rise');
  return `GRS 1 ${x} ${z} ${top} ${bottom} ${flights} ${a} ${b}\n`;
}
if(process.argv[1]&&resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  const [layout,survey,path]=process.argv.slice(2);
  const result=stairs(readFileSync(layout,'utf8'),readFileSync(survey,'utf8'));
  writeFileSync(path,result);
  console.log(result.trim());
}
