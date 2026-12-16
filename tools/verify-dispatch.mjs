import assert from 'node:assert/strict';
import {readFileSync,writeFileSync} from 'node:fs';
import {join} from 'node:path';
import {pathToFileURL} from 'node:url';

// Counts at the start of notification, before a callback can alter a
// collection. Exclude level load and teardown from the timing comparison.
export function dispatchSample(log,walk,main,frames,legacy){
  const args=log.match(/^command line (.+)$/mi)?.[1].trim().split(/\s+/);
  assert(args?.includes('-gamma_threads')&&args.includes('-gamma_yanov'),'Missing profile flags');
  assert.equal(args.includes('-gamma_legacy_release'),legacy,'Incorrect dispatch mode');
  const markers=[...log.matchAll(/Gamma release: direct (\d+) forwarded (\d+) override (\d+)/g)];
  assert.equal(markers.length,legacy?0:1,'Missing or duplicate release audit');
  let audit;
  if(!legacy){
    const [,direct,forwarded,override]=markers[0];
    assert(+direct>0&&+override===1,'Default path or override probe failed');
    audit={direct:+direct,forwarded:+forwarded};
  }
  const data=text=>text.trimEnd().split(/\r?\n/).slice(1).map(line=>line.split(','));
  const ticks=new Set(data(walk).map(row=>+row[0]));
  const times=new Map(data(frames).map(row=>[+row[0],+row[3]]));
  const batches=new Map();
  const pattern=/Gamma release batch: frame (\d+) retiring (\d+) active (\d+) sleeping (\d+)/g;
  for(const match of log.matchAll(pattern)){
    const [tick,count,active,sleeping]=match.slice(1).map(Number);
    if(!ticks.has(tick))continue;
    assert(count>0&&active+sleeping>=count,'Invalid release batch');
    const item=batches.get(tick)??{tick,calls:0,retiring:0,pairs:0};
    ++item.calls;
    item.retiring+=count;
    item.pairs+=count*(active+sleeping);
    assert(Number.isSafeInteger(item.pairs));
    batches.set(tick,item);
  }
  for(const [tick,kind,name,us,calls] of data(main)){
    if(!ticks.has(+tick)||kind!=='part'||name!=='release')continue;
    const row=batches.get(+tick);
    assert(row&&row.calls===+calls&&row.releaseUs===undefined,'Missing or duplicate batch timing');
    row.releaseUs=+us;
    row.frameUs=times.get(+tick);
    assert(row.releaseUs>=0&&row.frameUs>=row.releaseUs,'Invalid frame timing');
    row.nsPerPair=Math.round(row.releaseUs*1000/row.pairs);
  }
  const samples=[...batches.values()];
  assert(samples.length&&samples.every(row=>row.releaseUs!==undefined),'Unmeasured notification batch');
  const largest=samples.reduce((a,b)=>a.pairs>=b.pairs?a:b);
  return {legacy,audit,largest,samples};
}

export function summarizeDispatch(runs){
  assert.equal(runs.length,6);
  const result={};
  for(const legacy of [true,false]){
    const group=runs.filter(run=>run.legacy===legacy);
    assert.equal(group.length,3);
    const median=f=>group.map(f).sort((a,b)=>a-b)[1];
    result[legacy?'legacy':'direct']={
      largestReleaseUs:median(r=>r.largest.releaseUs),largestFrameUs:median(r=>r.largest.frameUs),
      nsPerPair:median(r=>r.largest.nsPerPair),pairs:median(r=>r.largest.pairs),
      p95Us:median(r=>r.total.p95),p99Us:median(r=>r.total.p99),over50ms:median(r=>r.over50ms)};
  }
  return result;
}

if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const root=process.argv[2];
  const runs=[];
  for(const legacy of [true,false])for(let index=1;index<=3;++index){
    const dir=join(root,(legacy?'legacy':'direct')+'-'+index);
    const read=file=>readFileSync(join(dir,file),'latin1');
    const report=JSON.parse(read('thread-report.json'));
    const run=dispatchSample(read('engine.log'),read('gamma-pass.csv'),read('gamma-main.csv'),read('gamma-frames.csv'),legacy);
    assert.equal(report.detail.lua.step,40);
    assert.equal(run.samples.length,report.detail.parts.release.frames);
    runs.push({...run,index,total:report.us.total,over50ms:report.over50ms});
  }
  const medians=summarizeDispatch(runs);
  writeFileSync(join(root,'comparison.json'),JSON.stringify({medians,runs},null,2)+'\n');
  console.log(JSON.stringify(medians));
}
