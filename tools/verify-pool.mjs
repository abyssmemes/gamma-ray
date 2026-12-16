import {readFileSync,writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
import assert from 'node:assert/strict';

export function verifyPool(log,count){
  assert(Number.isInteger(count)&&count>0&&count<=30,'Invalid world count');
  assert(!/! Gamma (?:nav|pool):/.test(log),'Navigation error');
  const events=log.split(/\r?\n/).filter(line=>/Gamma (?:pool:|nav: (?:workers|approach_us|journey revision)|pass: navigation ready)/.test(line));
  function expect(pattern){
    const line=events.shift();
    const m=line?.match(pattern);
    assert(m,'Expected '+pattern+' at '+line);
    return m.slice(1).map(Number);
  }
  const sessions=[];
  function memory(stage,n){
    const [index,bytes,resident,dxgi,local,budget]=expect(new RegExp('Gamma pool: '+stage+' (\\d+) private (\\d+) resident (\\d+) dxgi ([01]) local (\\d+) budget (\\d+)$'));
    assert.equal(index,n);
    assert([bytes,resident,local,budget].every(Number.isSafeInteger)&&bytes>0&&resident>0);
    if(dxgi)assert(budget>0,'Missing DXGI budget');
    else assert(local===0&&budget===0,'Inconsistent DXGI data');
    return {bytes,resident,local:dxgi?local:null,budget:dxgi?budget:null};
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
  return {count,...reference,sessions};
}

if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const report=verifyPool(readFileSync(process.argv[2],'latin1'),Number(process.argv[3]));
  writeFileSync(process.argv[4],JSON.stringify(report,null,2)+'\n');
  const {sessions,...summary}=report;
  console.log(JSON.stringify({...summary,first:sessions[0],last:sessions.at(-1)}));
}
