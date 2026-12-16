import assert from 'node:assert/strict';
import {readFileSync,writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

function stats(values){
  const sorted=values.slice().sort((a,b)=>a-b);
  const rank=p=>sorted[Math.ceil(p*sorted.length)-1];
  return {median:rank(.50),p95:rank(.95),p99:rank(.99),max:sorted.at(-1)};
}
function byTick(text,header){
  const [head,...lines]=text.trim().split(/\r?\n/);
  assert.equal(head,header);
  const map=new Map();
  for(const line of lines){
    const row=line.split(',');
    const tick=Number(row[0]);
    assert(Number.isInteger(tick)&&tick>0&&!map.has(tick),'Duplicate or invalid tick');
    map.set(tick,row);
  }
  return map;
}
export function threadReport(threads,frames,walk){
  const timeline=byTick(threads,'tick,main,worker,queued,executed,world_us,wake_us,parallel_us,mt_us,main_us,wait_us,private_bytes,working_set,slow_slot,slow_us');
  const rendering=byTick(frames,'tick,world,objects,frame_us,renderer,paused');
  const route=byTick(walk,'frame,ms,actor,x,y,z,camX,camY,camZ,dirX,dirZ,owner,face,ground,material,sector,box,contacts,cached,draws');
  const all=[],ram=[];
  let main,worker,previous=0,executed=0,queued=0;
  for(const [tick,sample] of route){
    assert(!previous||previous+1===tick,'Walk has missing frames');
    previous=tick;
    const row=timeline.get(tick),frame=rendering.get(tick);
    assert(row&&frame&&frame[4]==='4'&&frame[5]==='0'&&Number(frame[2])>0,'Missing active R4 frame');
    assert(row.length===15&&row.every(v=>v.length&&Number.isSafeInteger(+v)&&+v>=0),'Corrupt timing');
    const [,m,w,q,e,world,wake,parallel,mt,busy,wait,committed,resident,slot,slowest]=row.map(Number);
    assert(slot<=e&&(!slowest||slot>0)&&slowest<=parallel,'Invalid callback attribution');
    main??=m;worker??=w;
    assert(m>0&&w>0&&m!==w&&main===m&&worker===w,'Wrong thread identity');
    const total=Number(frame[3]);
    assert(Number.isFinite(total)&&total>0&&busy+wait+world<=total+2,'Invalid frame budget');
    assert(wake+parallel+mt<=busy+wait+2,'Worker spans exceed synchronized interval');
    if(committed||resident){
      assert(committed>0&&resident>0,'Incomplete memory sample');
      ram.push({tick,committed,resident});
    }
    queued+=q;executed+=e;
    all.push({tick,owner:Number(sample[11]),total,world,wake,parallel,mt,busy,wait,slot,slowest,executed:e});
  }
  assert(all.length>=120&&ram.length>=2,'Insufficient profile');
  for(let i=1;i<ram.length;i++)assert.equal(ram[i].tick-ram[i-1].tick,60,'Missing memory sample');
  const summarize=rows=>Object.fromEntries(['total','world','wake','parallel','mt','busy','wait','slowest'].map(key=>[key,stats(rows.map(r=>r[key]))]));
  const areas={};
  for(const [name,id] of [['zaton',-1],['pass',1],['jupiter',0]]){
    const rows=all.filter(r=>r.owner===id);
    assert(rows.length,'Missing route region');
    areas[name]={frames:rows.length,us:summarize(rows)};
  }
  return {frames:all.length,main,worker,queued,executed,over50ms:all.filter(r=>r.total>50000).length,
    waitOver1ms:all.filter(r=>r.wait>1000).length,us:summarize(all),areas,
    stalls:all.filter(r=>r.total>50000).sort((a,b)=>b.total-a.total),
    memory:{samples:ram.length,first:ram[0],last:ram.at(-1),privatePeak:Math.max(...ram.map(r=>r.committed)),
      workingSetPeak:Math.max(...ram.map(r=>r.resident))}};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const report=threadReport(...process.argv.slice(2,5).map(path=>readFileSync(path,'utf8')));
  if(process.argv[5])writeFileSync(process.argv[5],JSON.stringify(report,null,2)+'\n');
  const {areas,stalls,...summary}=report;
  console.log(JSON.stringify(summary));
}
