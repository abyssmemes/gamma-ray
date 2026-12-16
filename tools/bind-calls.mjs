import assert from 'node:assert/strict';
import {readFileSync,writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

export function bindingCosts(report,log){
  const frame=report.detail?.parts?.binder?.busiest;
  assert(frame?.calls>=4,'No sufficiently large script binding batch');
  const costs=new Map();
  let expected=0,batches=0,calls=0,us=0;
  for(const line of log.split(/\r?\n/)){
    const batch=line.match(/Gamma binder batch: frame (\d+) entries (\d+) calls (\d+) lost (\d+)/);
    if(batch&&+batch[1]===frame.tick){
      ++batches;
      assert.equal(+batch[2],frame.calls,'Unexpected binder count');
      assert.equal(+batch[4],0,'Profile overflow or unfinished call');
      expected=+batch[3];
    }
    const m=line.match(/Gamma binder call: frame (\d+) calls (\d+) total (\d+) select (\d+) peak (\d+) (.+)/);
    if(!m||+m[1]!==frame.tick)continue;
    const name=m[6].trim(),count=+m[2],total=+m[3],select=+m[4],peak=+m[5];
    assert(name&&Number.isSafeInteger(count)&&count>0&&select<=total&&peak<=total&&total/count<peak+1,
      'Invalid binding measurement');
    const item=costs.get(name)??{name,calls:0,us:0,selectUs:0,peakUs:0};
    item.calls+=count;
    item.us+=total;
    item.selectUs+=select;
    item.peakUs=Math.max(item.peakUs,peak);
    costs.set(name,item);
    calls+=count;
    us+=total;
  }
  assert.equal(batches,1,'Expected one event batch in selected frame');
  assert(expected>0&&calls===expected,'Missing or duplicate binding samples');
  assert(us<=frame.us,'Overlapping dispatch timers');
  return {tick:frame.tick,binders:frame.calls,binderUs:frame.us,calls,us,remainderUs:frame.us-us,
    methods:[...costs.values()].sort((a,b)=>b.us-a.us||b.calls-a.calls)};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const result=bindingCosts(JSON.parse(readFileSync(process.argv[2],'utf8')),readFileSync(process.argv[3],'latin1'));
  writeFileSync(process.argv[4],JSON.stringify(result,null,2)+'\n');
  console.log(result.tick,result.us,result.methods.slice(0,4));
}
