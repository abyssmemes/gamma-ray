import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

// Check transitions, not just the final number of uploads. The six-view
// timing route leaves enough time to retire and revisit all three sets.
export function verifyResidency(log){
  const seen=new Map(['pripyat','jupiter_underground','labx8'].map(name=>[name,
    {state:'bound',bytes:0,meshes:0,restores:0}]));
  if(!log.includes('Gamma thresholds: 3 bidirectional pairs'))throw Error('Missing GRU thresholds');
  if(/Gamma shadow: (read unavailable|fallback)/.test(log))throw Error('Shadow restore failed');
  let preload=0;
  for(const line of log.split(/\r?\n/)){
    const hint=line.match(/Gamma thresholds: camera (\d+) preload (\d+)/);
    if(hint&&+hint[2]){
      if(+hint[2]&(1<<+hint[1]))throw Error('Preloading current region');
      preload++;
    }
    const row=line.match(/Gamma shadow: (retired|restored|bound) (\w+) (\d+)/);
    if(!row)continue;
    const [,op,name,value]=row,region=seen.get(name);
    if(!region||+value<=0)throw Error('Invalid shadow resource '+name);
    if(op==='bound'){
      if(region.state!=='restored'||(region.meshes&&region.meshes!==+value))
        throw Error('Unexpected binding '+name);
      region.meshes=+value;
      ++region.restores;
    }else{
      if(region.state!==(op==='retired'?'bound':'retired')||(region.bytes&&region.bytes!==+value))
        throw Error('Unbalanced shadow buffers '+name);
      region.bytes=+value;
    }
    region.state=op;
  }
  if(!preload)throw Error('No adjacent region requested');
  for(const [name,r] of seen)if(!r.restores||r.state==='restored')throw Error('Incomplete stream '+name);
  return {preload,regions:Object.fromEntries(seen)};
}

if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href)
  console.log(JSON.stringify(verifyResidency(readFileSync(process.argv[2],'utf8'))));
