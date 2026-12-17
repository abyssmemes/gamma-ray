import {plan} from './zone-plan.mjs';
import {readFileSync,writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

const recipe=JSON.parse(readFileSync(new URL('../worlds/cop-zones.json',import.meta.url),'utf8'));

// Stable region IDs are shared with xrCDB. Subsurface spaces are parked
// below the outdoor terrain so a vertical ray never hits a second sky.
export function compile(text){
  const {zones,links}=plan(text);
  const corridor=links.find(l=>l.from==='jupiter'&&l.to==='pripyat');
  if(corridor.source!=='ai-fringe'||!corridor.tiles)throw Error('Missing navigable shores');
  const records=['GRU 1'];
  const ids=['zaton','jupiter','pripyat','jupiter_underground','labx8'];
  const shifts={};
  for(const id of recipe.interior){
    const {relativeTo,offset}=recipe.interiorPlacement[id];
    if(!recipe.surface.includes(relativeTo)||offset.length!==3||!offset.every(Number.isFinite))
      throw Error('Bad interior placement '+id);
    shifts[id]=offset.map((v,i)=>v+zones[relativeTo].origin[i]);
    if(Math.hypot(...shifts[id])>=8192)throw Error('Interior origin out of range');
  }
  const boxes=[];
  for(const name of ids){
    const z=zones[name],o=shifts[name]??z.origin;
    const b=z.bounds.map((v,i)=>v+o[i%3]-z.origin[i%3]);
    if(boxes.some(other=>[0,1,2].every(i=>b[i+3]>=other[i]&&b[i]<=other[i+3])))throw Error('Overlapping region '+name);
    boxes.push(b);
    records.push([name,...o,...b].join(' '));
  }
  records.push(['trail',...corridor.entry,...corridor.exit].join(' '));
  for(const l of links.filter(l=>l.kind==='stairs')){
    if(!l.entry||!l.exit)throw Error('Missing portal '+l.from+' / '+l.to);
    const transform=(name,p)=>p.map((v,i)=>v+(shifts[name]?.[i]??0));
    records.push(['threshold',ids.indexOf(l.from),ids.indexOf(l.to),
      ...transform(l.from,l.entry),...transform(l.to,l.exit)].join(' '));
  }
  return records.join('\n')+'\n';
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const [source,output]=process.argv.slice(2);
  if(!source||!output?.endsWith('.gru'))throw Error('Expected a GRZ1 survey and .gru output');
  writeFileSync(output,compile(readFileSync(source,'utf8')));
}
