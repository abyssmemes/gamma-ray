import {readFileSync,writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
import assert from 'node:assert/strict';

export function verifyPool(log,count,requireHeap=false){
  assert(Number.isInteger(count)&&count>0&&count<=30,'Invalid world count');
  assert(!/! Gamma (?:nav|pool):/.test(log),'Navigation error');
  const events=log.split(/\r?\n/).filter(line=>/Gamma (?:pool:|heap:|pages:|nav: (?:workers|approach_us|journey revision)|pass: navigation ready)/.test(line));
  const detailed=requireHeap||events.some(e=>/Gamma (?:heap|pages):/.test(e));
  function expect(pattern){
    const line=events.shift();
    const m=line?.match(pattern);
    assert(m,'Expected '+pattern+' at '+line);
    const fields=m.slice(1).map(Number);
    assert(fields.every(Number.isSafeInteger),'Invalid counter');
    return fields;
  }
  const sessions=[];
  let previous;
  function retention(stage,n){
    const [i,small,medium,large,blocks,alloc,free,resize,failed]=expect(new RegExp('Gamma heap: '+stage+' (\\d+) small (-?\\d+) medium (-?\\d+) large (-?\\d+) blocks (-?\\d+) alloc (\\d+) free (\\d+) resize (\\d+) fail (\\d+)$'));
    const [j,privatePages,mapped,ok,allocated,committed,handles]=expect(new RegExp('Gamma pages: '+stage+' (\\d+) private (\\d+) mapped (\\d+) heap ([01]) allocated (\\d+) committed (\\d+) handles (\\d+)$'));
    assert(i===n&&j===n&&alloc>0&&alloc-free===blocks,'Heap sample mismatch');
    assert(handles&&privatePages&&(ok?committed>=allocated:!allocated&&!committed),'Invalid process memory');
    if(previous)for(const key of ['alloc','free','resize','failed'])
      assert({alloc,free,resize,failed}[key]>=previous[key],'Decreasing operation counter');
    previous={alloc,free,resize,failed};
    return {xrBytes:small+medium+large,small,medium,large,blocks,...previous,privatePages,mapped,handles,
      heapAllocated:ok?allocated:null,heapCommitted:ok?committed:null};
  }
  function memory(stage,n){
    const extra=detailed?retention(stage,n):{};
    const [index,bytes,resident,dxgi,local,budget]=expect(new RegExp('Gamma pool: '+stage+' (\\d+) private (\\d+) resident (\\d+) dxgi ([01]) local (\\d+) budget (\\d+)$'));
    assert.equal(index,n);
    assert([bytes,resident,local,budget].every(Number.isSafeInteger)&&bytes>0&&resident>0);
    if(dxgi)assert(budget>0,'Missing DXGI budget');
    else assert(local===0&&budget===0,'Inconsistent DXGI data');
    return {bytes,resident,local:dxgi?local:null,budget:dxgi?budget:null,...extra};
  }
  let reference;
  for(let n=1;n<=count;n++){
    const [workers,zaton,jupiter,searchUs]=expect(/Gamma nav: workers ([1-8]) terminals (\d+) (\d+) search_us (\d+) verified 1$/);
    const [approachUs,north,south]=expect(/Gamma nav: approach_us (\d+) candidates (\d+) (\d+)$/);
    const [revision,ticks]=expect(/Gamma nav: journey revision (\d+) ticks (\d+) saves 6 delivered 1 far 1 near 1$/);
    const loaded=memory('loaded',n);
    expect(/Gamma pass: navigation ready frame 150 /);
    const [closed]=expect(/Gamma pool: closed (\d+) entered 1 exited 1 published 0 workers 0$/);
    assert.equal(closed,n);
    const menu=memory('menu',n);
    assert(searchUs>0&&approachUs>0&&north>0&&south>0&&ticks>0);
    const signature={workers,zaton,jupiter,north,south,revision,ticks};
    reference??=signature;
    assert.deepEqual(signature,reference,'World result diverged');
    sessions.push({closed,loaded,menu,searchUs,approachUs});
  }
  assert.equal(events.length,0,'Unexpected lifecycle event');
  const report={count,...reference,sessions};
  if(detailed&&count>1){
    const start=sessions[0].menu,end=sessions.at(-1).menu;
    report.menuDelta=Object.fromEntries(Object.keys(start).map(k=>[k,start[k]===null||end[k]===null?null:end[k]-start[k]]));
  }
  return report;
}

if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const report=verifyPool(readFileSync(process.argv[2],'latin1'),Number(process.argv[3]),process.argv[5]==='--heap');
  writeFileSync(process.argv[4],JSON.stringify(report,null,2)+'\n');
  const {sessions,...summary}=report;
  console.log(JSON.stringify({...summary,first:sessions[0],last:sessions.at(-1)}));
}
