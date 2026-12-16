import {readFileSync,writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
import assert from 'node:assert/strict';

export function verifyPool(log,count,flags=[]){
  const supported=['--heap','--trim','--draws','--compiler','--spatial','--indices','--scheduler','--history','--rain','--models'];
  assert(Array.isArray(flags)&&flags.every(f=>supported.includes(f)),'Unknown pool check');
  assert(Number.isInteger(count)&&count>0&&count<=30,'Invalid world count');
  assert(!/! Gamma (?:nav|pool|scheduler|history):/.test(log),'World lifecycle error');
  const events=log.split(/\r?\n/).filter(line=>/Gamma (?:pool:|heap:|pages:|indices:|scheduler:|history:|models:|meshes:|spatial: (?:scene|physics) cached|R4: (?:pass storage|rain slots|compiler)|nav: (?:workers|approach_us|journey revision)|pass: navigation ready)/.test(line));
  const modelAudit=flags.includes('--models')||events.some(e=>/Gamma (?:models|meshes):/.test(e));
  const rainAudit=flags.includes('--rain')||events.some(e=>/Gamma R4: rain slots/.test(e));
  let rainSlots;
  const historyAudit=flags.includes('--history')||events.some(e=>/Gamma history:/.test(e));
  let offset=0,hash=2166136261,lineCount=0,archived=0;
  const schedulerAudit=flags.includes('--scheduler')||events.some(e=>/Gamma scheduler:/.test(e));
  const indexAudit=flags.includes('--indices')||events.some(e=>/Gamma indices:/.test(e));
  const spatialAudit=flags.includes('--spatial')||events.some(e=>/Gamma spatial:/.test(e));
  const compiler=flags.includes('--compiler')||events.some(e=>/Gamma R4: compiler/.test(e));
  const draws=flags.includes('--draws')||events.some(e=>/Gamma R4: pass storage/.test(e));
  const trimming=flags.includes('--trim')||events.some(e=>/Gamma pool: trim /.test(e));
  const detailed=trimming||flags.includes('--heap')||events.some(e=>/Gamma (?:heap|pages):/.test(e));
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
    let indices;
    if(indexAudit){
      const [coverPoints,scratch]=expect(/Gamma indices: cover points (\d+) scratch (\d+) retained 0$/);
      assert(coverPoints>0&&scratch>=coverPoints*8&&scratch%8===0,'Missing cover storage');
      expect(/Gamma indices: moving live 0 retained 0$/);
      indices={coverPoints,scratch};
    }
    let drawBytes;
    if(draws){
      [drawBytes]=expect(/Gamma R4: pass storage before (\d+) after 0$/);
      assert(drawBytes>0,'No draw storage measured');
    }
    let rain;
    if(rainAudit){
      const [slots,drops,before]=expect(/Gamma R4: rain slots (\d+) drops (\d+) before (\d+) after 0 active 0$/);
      rainSlots??=slots;
      assert(slots>0&&slots===rainSlots&&before>=slots+drops,'Rain storage was not recreated');
      rain={slots,drops,before};
    }
    let shaderVm;
    if(compiler){
      const [beforeKiB,firstKiB,afterKiB,us]=expect(/Gamma R4: compiler before (\d+) first (\d+) after (\d+) stack 0 us (\d+)$/);
      assert(beforeKiB&&firstKiB&&afterKiB,'Missing Lua compiler measurements');
      shaderVm={beforeKiB,firstKiB,afterKiB,us};
    }
    let scheduler;
    if(schedulerAudit){
      const [pending,cancelled,before]=expect(/Gamma scheduler: pending (\d+) cancelled (\d+) regular 0 realtime 0 left 0 before (\d+) after 0$/);
      assert(pending&&cancelled&&before,'Scheduler was not exercised');
      scheduler={pending,cancelled,before};
    }
    let spatial;
    if(spatialAudit){
      spatial={};
      for(const name of ['scene','physics']){
        const [cached,live,before]=expect(new RegExp('Gamma spatial: '+name+' cached (\\d+) live (\\d+) invalid 0 before (\\d+) after 0$'));
        assert.equal(live,0,'Live spatial objects at disconnect in '+name);
        assert(before%8===0,'Unaligned spatial pointer storage');
        spatial[name]={cached,live,before};
      }
      assert(spatial.scene.before>0,'Scene did not exercise spatial storage');
    }
    let history;
    if(historyAudit){
      const [rows,kept,retired,before,after,disk,sum]=expect(/Gamma history: rows (\d+) kept (\d+) retired (\d+) before (\d+) after (\d+) disk (\d+) hash (\d+)$/);
      assert(rows>0&&kept===Math.min(rows,4096)&&retired===archived+rows-kept,'Invalid console history window');
      assert(before>=rows*8&&after>=kept*8&&after<=4096*8,'Invalid log pointer capacity');
      assert(disk>offset&&disk<=log.length&&log.slice(disk-2,disk)==='\r\n','Invalid log boundary');
      for(;offset<disk;++offset){
        const byte=log.charCodeAt(offset);
        if(byte===10)++lineCount;
        hash=Math.imul(hash^byte,16777619)>>>0;
      }
      assert.equal(lineCount,retired+kept,'Missing log records');
      assert.equal(hash,sum,'Changed or truncated log prefix');
      archived=retired;
      history={rows,kept,retired,before,after,disk,hash};
    }
    let models;
    if(modelAudit){
      const [bases,idle,refs,registered,pooled]=expect(/Gamma models: bases (\d+) idle (\d+) refs (\d+) registered (\d+) pooled (\d+) queued 0 invalid 0$/);
      const [buffers,meshBytes,idleMeshBytes,rigEstimate,idleRigEstimate,linked]=expect(/Gamma meshes: buffers (\d+) bytes (\d+) idle (\d+) rigs (\d+) idle_rigs (\d+) linked (\d+)$/);
      assert(idle<=bases&&refs>=bases-idle&&pooled<=registered&&registered<=refs,'Invalid model references');
      if(flags.includes('--models')){
        assert.equal(registered,pooled,'Model instances still checked out at the Yanov menu');
        assert.equal(refs,registered,'Unaccounted model references at the Yanov menu');
      }
      assert((bases===idle)===(refs===0),'Inconsistent idle bases');
      assert((buffers===0)===(meshBytes===0)&&idleMeshBytes<=meshBytes&&idleRigEstimate<=rigEstimate,'Invalid model bytes');
      if(!idle)assert(!idleMeshBytes&&!idleRigEstimate,'Storage without idle bases');
      if(!refs)assert(idleMeshBytes===meshBytes&&idleRigEstimate===rigEstimate,'Missing idle storage');
      if(!bases)assert(!buffers&&!rigEstimate&&!linked,'Storage without model templates');
      models={bases,idle,refs,registered,pooled,instances:registered-pooled,untracked:refs-registered,
        buffers,meshBytes,idleMeshBytes,rigEstimate,idleRigEstimate,linked};
    }
    let trim;
    if(trimming){
      const before=memory('before',n);
      const [index,us]=expect(/Gamma pool: trim (\d+) ok 1 error 0 us (\d+)$/);
      assert.equal(index,n);
      trim={before,us};
    }
    const menu=memory('menu',n);
    if(trim){
      trim.privateSaved=trim.before.bytes-menu.bytes;
      trim.committedSaved=menu.heapCommitted===null||trim.before.heapCommitted===null?null:
        trim.before.heapCommitted-menu.heapCommitted;
    }
    assert(searchUs>0&&approachUs>0&&north>0&&south>0&&ticks>0);
    const signature={workers,zaton,jupiter,north,south,revision,ticks};
    reference??=signature;
    assert.deepEqual(signature,reference,'World result diverged');
    sessions.push({closed,loaded,menu,searchUs,approachUs,trim,drawBytes,rain,shaderVm,spatial,indices,scheduler,history,models});
  }
  assert.equal(events.length,0,'Unexpected lifecycle event');
  const report={count,...reference,sessions};
  if(modelAudit){
    report.modelRanges={};
    for(const key of Object.keys(sessions[0].models)){
      const values=sessions.map(s=>s.models[key]);
      report.modelRanges[key]={min:Math.min(...values),max:Math.max(...values),delta:values.at(-1)-values[0]};
    }
  }
  if(trimming){
    const measure=key=>{
      const values=sessions.map(row=>row.trim[key]).filter(x=>x!==null).sort((a,b)=>a-b);
      return values.length?{samples:values.length,min:values[0],median:values[Math.ceil(values.length/2)-1],max:values.at(-1)}:null;
    };
    report.trim={us:measure('us'),privateSaved:measure('privateSaved'),committedSaved:measure('committedSaved')};
  }
  if(detailed&&count>1){
    const start=sessions[0].menu,end=sessions.at(-1).menu;
    report.menuDelta=Object.fromEntries(Object.keys(start).map(k=>[k,start[k]===null||end[k]===null?null:end[k]-start[k]]));
  }
  return report;
}

if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const report=verifyPool(readFileSync(process.argv[2],'latin1'),Number(process.argv[3]),process.argv.slice(5));
  writeFileSync(process.argv[4],JSON.stringify(report,null,2)+'\n');
  const {sessions,...summary}=report;
  console.log(JSON.stringify({...summary,first:sessions[0],last:sessions.at(-1)}));
}
