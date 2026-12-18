import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

// Check transitions, not just the final number of uploads. The six-view
// timing route leaves enough time to retire and revisit all three sets.
function resources(log,kind){
  const seen=new Map(['pripyat','jupiter_underground','labx8'].map(name=>[name,
    {state:'bound',bytes:0,meshes:0,restores:0}]));
  const index=new Map();
  const prefix='Gamma '+kind+': ';
  const resources=log.split(/\r?\n/).filter(l=>l.includes(prefix)).map(l=>l.split(prefix)[1]);
  let urgent=0;
  for(const line of resources){
    if(/^(read unavailable|fallback)/.test(line))throw Error(kind+' restore failed');
    if(line.startsWith('urgent '))++urgent;
    const descriptor=line.match(/^indexed (\w+) (\d+) meshes (\d+) bytes eligible 1$/);
    if(descriptor)index.set(descriptor[1],{count:+descriptor[2],bytes:+descriptor[3]});
    const row=line.match(/^(retired|restored|bound) (\w+) (\d+)/);
    if(!row)continue;
    const [,op,name,value]=row,region=seen.get(name);
    if(!region||+value<=0)throw Error('Invalid '+kind+' resource '+name);
    if(op==='bound'){
      if(region.state!=='restored'||(region.meshes&&region.meshes!==+value))
        throw Error('Unexpected binding '+name);
      region.meshes=+value;
      ++region.restores;
    }else{
      if(region.state!==(op==='retired'?'bound':'retired')||(region.bytes&&region.bytes!==+value))
        throw Error('Unbalanced '+kind+' buffers '+name);
      region.bytes=+value;
    }
    region.state=op;
  }

  for(const [name,r] of seen)if(!r.restores||r.state==='restored')throw Error('Incomplete stream '+name);
  if(kind==='geometry')for(const [name,r] of seen){
    const spec=index.get(name);
    if(!spec||spec.count!==r.meshes||spec.bytes!==r.bytes)throw Error('Incomplete geometry '+name);
  }
  return {urgent,regions:Object.fromEntries(seen)};
}
export function verifyResidency(log,full=false){
  if(!log.includes('Gamma thresholds: 3 bidirectional pairs'))throw Error('Missing GRU thresholds');
  let preload=0;
  for(const [,zone,mask] of log.matchAll(/Gamma thresholds: camera (\d+) preload (\d+)/g)){
    if(+mask&(1<<+zone))throw Error('Preloading current region');
    if(+mask)++preload;
  }
  if(!preload)throw Error('No adjacent region requested');
  const result={preload,...resources(log,'shadow')};
  if(full||log.includes('Gamma geometry:'))result.geometry=resources(log,'geometry');
  if(full||log.includes('Gamma CDB:')){
    const pages=new Map();
    for(const [,zone,bytes] of log.matchAll(/Gamma CDB: mapped (\d+) bytes (\d+)/g))
      pages.set(+zone,{bytes:+bytes,cold:0,warm:0});
    for(const [,op,id,before,after,ok] of log.matchAll(/Gamma CDB: (warm|cold) (\d+) samples (\d+) -> (\d+) ok (\d+)/g)){
      const zone=pages.get(+id);
      if(!zone||+ok!==1)throw Error('Invalid physics residency '+id);
      if(op==='cold'&&+before>+after)++zone.cold;
      if(op==='warm'&&+after>0)++zone.warm;
    }
    for(let i=0;i<5;i++){
      const zone=pages.get(i);
      if(!zone?.bytes||!zone.cold||(i>0&&!zone.warm))throw Error('Incomplete physics residency '+i);
    }
    result.collision=Object.fromEntries(pages);
  }
  return result;
}

// Camera cuts may demand an immediate fallback. A physical crossing must
// finish binding all of Pripyat before the camera enters the region.
export function verifyWalkResidency(log){
  if(/Gamma geometry: (urgent|fallback|read unavailable)|Gamma shadow: (fallback|read unavailable)/.test(log))
    throw Error('Synchronous mesh demand or restore failure on foot');
  const retired=log.indexOf('Gamma geometry: retired pripyat ');
  const restored=log.indexOf('Gamma geometry: restored pripyat ');
  const bound=log.indexOf('Gamma geometry: bound pripyat ');
  const entered=log.indexOf('Gamma atlas: camera 2 sector ');
  if(!(retired>=0&&restored>retired&&bound>restored&&entered>bound))
    throw Error('Pripyat geometry was not bound ahead of the player');
  const indexed=log.match(/Gamma geometry: indexed pripyat (\d+) meshes (\d+) bytes eligible 1/);
  if(!indexed||!log.includes('Gamma geometry: restored pripyat '+indexed[2]+' bytes')||
     !log.includes('Gamma geometry: bound pripyat '+indexed[1]+'\n'))
    throw Error('Incomplete Pripyat binding');
  for(const i of [1,2]){
    const cold=log.indexOf('Gamma CDB: cold '+i+' ');
    const warm=log.indexOf('Gamma CDB: warm '+i+' ');
    if(!(cold>=0&&warm>cold)||/Gamma CDB: .* ok 0/.test(log))throw Error('Missing collision recovery '+i);
  }
  return {meshes:+indexed[1],bytes:+indexed[2],urgent:0};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const log=readFileSync(process.argv[2],'utf8').replaceAll('\r\n','\n');
  console.log(JSON.stringify(process.argv.includes('--walk')?verifyWalkResidency(log):verifyResidency(log,process.argv.includes('--full'))));
}
