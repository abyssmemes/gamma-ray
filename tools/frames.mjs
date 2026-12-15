// Summarize a Gamma-Ray frame trace. Keep menu, load and pause out of game samples.
import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

const title='tick,world,objects,frame_us,renderer,paused';
const row=/^(\d+),"((?:[^"]|"")*)",(\d+),(\d+),(-?\d+),([01])$/;
export function summarize(csv, window=120) {
  const lines=csv.trimEnd().split(/\r?\n/);
  if(lines.shift()!==title) throw Error('Expected a Gamma-Ray frame trace');
  if(!Number.isSafeInteger(window)||window<1) throw Error('Invalid sample count');
  const groups=[];
  let last=-1, group;
  for(const [i,line] of lines.entries()) {
    const match=row.exec(line);
    if(!match) throw Error('Invalid CSV at line '+(i+2));
    const [,tick,raw,objects,us,renderer,paused]=match;
    if(+tick<=last) throw Error('Non-monotonic tick at line '+(i+2));
    last=+tick;
    const world=raw.replaceAll('""','"').replace(/[\\/]+$/,'');
    if(!world || ['menu','unknown','dx11-probe'].includes(world) || +paused || !+objects) {
      group=null;
      continue;
    }
    if(!group||group.world!==world||group.renderer!==+renderer) {
      group={world,renderer:+renderer,frames:[]};
      groups.push(group);
    }
    group.frames.push({tick:+tick,us:+us,objects:+objects});
  }
  if(!groups.length) throw Error('No active level frames');
  return groups.map(({world,renderer,frames})=>{
    const tail=frames.slice(-window);
    const ordered=tail.map(f=>f.us).sort((a,b)=>a-b);
    const ms=p=>ordered[Math.ceil(ordered.length*p)-1]/1000;
    return {
      world,renderer,activeFrames:frames.length,sampleCount:tail.length,
      firstTick:tail[0].tick,lastTick:tail.at(-1).tick,lastObjects:tail.at(-1).objects,
      p50ms:ms(.50),p95ms:ms(.95),p99ms:ms(.99),maxMs:ms(1),
      over50ms:ordered.filter(us=>us>50000).length
    };
  });
}
if(process.argv[1] && import.meta.url===pathToFileURL(process.argv[1]).href) {
  const file=process.argv[2]??new URL('../.build/cop/gamma-frames.csv',import.meta.url);
  try {console.log(JSON.stringify(summarize(readFileSync(file,'utf8'),Number(process.argv[3]??120)),null,2));}
  catch(error){console.error(error.message);process.exitCode=1;}
}
