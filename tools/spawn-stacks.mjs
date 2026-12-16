import assert from 'node:assert/strict';
import {readFileSync,writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

export function summarizeStacks(report,log){
  const peak=report.detail?.spawnPeak;
  assert(peak?.calls>=4&&peak.phases?.binder,'Missing spawn burst with a measured binder');
  const batches=[],rows=[];
  for(const line of log.split(/\r?\n/)){
    const batch=line.match(/Gamma spawn stacks: frame (\d+) rows (\d+) dropped (\d+)/);
    if(batch&&+batch[1]===peak.tick)batches.push({rows:+batch[2],lost:+batch[3]});
    const row=line.match(/Gamma spawn sample: frame (\d+) weight (\d+) state (\S) (.+)/);
    if(row&&+row[1]===peak.tick){
      const path=row[4].trim().split('|');
      assert(+row[2]>0&&path[0],'Invalid stack sample');
      rows.push({weight:+row[2],state:row[3],path});
    }
  }
  assert.equal(batches.length,1,'Expected one sampled event batch at peak spawn');
  assert.equal(batches[0].lost,0,'Sample buffer overflow');
  assert(rows.length>0&&rows.length===batches[0].rows,'Missing stack samples');
  function totals(key){
    const counts=new Map();
    for(const r of rows)counts.set(key(r),(counts.get(key(r))??0)+r.weight);
    return Object.fromEntries([...counts].sort((a,b)=>b[1]-a[1]));
  }
  return {tick:peak.tick,packets:peak.calls,samples:rows.reduce((n,r)=>n+r.weight,0),
    states:totals(r=>r.state),leaves:totals(r=>r.path[0]),paths:totals(r=>r.path.join('|'))};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const result=summarizeStacks(JSON.parse(readFileSync(process.argv[2],'utf8')),readFileSync(process.argv[3],'latin1'));
  writeFileSync(process.argv[4],JSON.stringify(result,null,2)+'\n');
  console.log(result.tick,result.samples,Object.entries(result.leaves).slice(0,5));
}
