import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
import {catalog} from './road.mjs';

function requireValue(ok,message){ if(!ok)throw Error(message); }
const distance=(a,b)=>Math.hypot(...a.map((n,i)=>n-b[i]));
const changes=values=>values.filter((v,i)=>!i||v!==values[i-1]);

// Recompute all addresses from authoring data, separately from the C++ loader.
export function verify(scene,csv,selected=scene.start) {
  const {locate}=catalog(scene,selected);
  const nodes=new Map(scene.entities.map(n=>[n.uuid,n]));
  const start=nodes.get(selected), finish=nodes.get(scene.finish);
  const path=[start], seen=new Set([start.uuid]);
  const search=at=>{
    if(at===finish) return true;
    for (const link of scene.links) {
      if (!link.includes(at.uuid)) continue;
      const next=nodes.get(link.find(id=>id!==at.uuid));
      if (seen.has(next.uuid)) continue;
      seen.add(next.uuid); path.push(next);
      if(search(next))return true;
      path.pop();
    }
    return false;
  };
  requireValue(search(start),'No path');
  const lines=csv.trim().split(/\r?\n/);
  requireValue(lines.shift()==='tick,actor,x,y,z,region,tile,chunkX,chunkZ,start,pathNodes','Road CSV header');
  requireValue(lines.length>=12,'Short trace');
  let actor,prev,firstError,closest=0,worstStep=0;
  const regions=[],tiles=[],chunks=[];
  for (const line of lines) {
    const fields=line.split(',');
    const [tick,id,x,y,z,region,tile,cx,cz,uuid,count]=fields;
    const pos=[+x,+y,+z];
    requireValue(fields.length===11 && [tick,id,count].every(n=>/^\d+$/.test(n)) &&
      [x,y,z].every(n=>n.length&&Number.isFinite(+n)),'Malformed road row');
    const where=locate(pos);
    requireValue(where.region===region && where.tile===tile && where.chunk===cx+','+cz,'Address mismatch at '+tick);
    requireValue(uuid===selected && +count===path.length,'Selection or route mismatch at '+tick);
    if(!prev) {
      actor=id;
      firstError=distance(pos,start.position);
      requireValue(firstError<=0.15,'Spawn missed the selected point');
    } else {
      requireValue(id===actor && +tick===prev.tick+1,'Actor or tick discontinuity at '+tick);
      worstStep=Math.max(worstStep,distance(pos,prev.pos));
      requireValue(worstStep<=1,'Position jump at '+tick);
    }
    if(closest<path.length && distance(pos,path[closest].position)<0.6)closest++;
    prev={pos,tick:+tick};
    regions.push(region);tiles.push(tile);chunks.push(where.chunk);
  }
  requireValue(closest===path.length && distance(prev.pos,finish.position)<0.6,'Missed route markers');
  for (const [key,observed] of [['region',regions],['tile',tiles]]) {
    const expected=changes(path.map(n=>locate(n.position)[key]));
    requireValue(changes(observed).join('/')===expected.join('/'),'Unexpected '+key+' transition');
  }
  return {actor,selected,spawnErrorM:+firstError.toFixed(4),maxStepM:+worstStep.toFixed(4),
    samples:lines.length,markers:closest,regions:changes(regions),graphs:changes(tiles),chunks:changes(chunks)};
}

if(process.argv[1] && import.meta.url===pathToFileURL(process.argv[1]).href) {
  const [scene,trace,pick]=process.argv.slice(2);
  console.log(JSON.stringify(verify(JSON.parse(readFileSync(scene,'utf8')),readFileSync(trace,'utf8'),pick)));
}
