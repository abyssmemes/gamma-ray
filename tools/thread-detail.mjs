import assert from 'node:assert/strict';

function records(text,header,frames,read){
  const [first,...lines]=text.trim().split(/\r?\n/);
  assert.equal(first,header);
  for(const line of lines){
    const [tick,...parts]=line.split(',');
    assert(/^\d+$/.test(tick),'Invalid frame');
    const row=frames.get(+tick);
    if(row)read(row,parts);
  }
}
function number(value){
  assert(typeof value==='string'&&/^\d+$/.test(value)&&Number.isSafeInteger(+value),'Invalid measurement');
  return +value;
}
function summary(values){
  const sorted=values.slice().sort((a,b)=>a-b);
  const percentile=p=>sorted[Math.ceil(sorted.length*p)-1];
  return {median:percentile(.5),p95:percentile(.95),p99:percentile(.99),max:sorted.at(-1)};
}
export function frameDetail(all,batches,main,heap){
  const frames=new Map(all.map(r=>[r.tick,r]));
  const groups={frame:new Map(),section:new Map()};
  const costs=new Map(),gc=new Map();
  records(main,'tick,kind,name,elapsed_us',frames,(row,fields)=>{
    const [kind,name,elapsed]=fields;
    assert(fields.length===3&&(kind==='frame'||kind==='section')&&name,'Invalid main handler');
    const us=number(elapsed);
    const series=groups[kind];
    if(!series.has(name))series.set(name,[]);
    series.get(name).push(us);
    const pair=costs.get(row.tick)??{frame:0,section:0};
    pair[kind]+=us;
    costs.set(row.tick,pair);
    if(kind==='frame'&&(!row.handler||row.handler.us<us))row.handler={name,us};
    if(kind==='section'&&(!row.section||row.section.us<us))row.section={name,us};
  });
  records(heap,'tick,before_kib,after_kib,step,cycle,elapsed_us',frames,(row,fields)=>{
    const [before,after,step,cycle,us]=fields.map(number);
    assert(fields.length===5&&before&&after&&step>0&&step<=1000&&cycle<=1,'Invalid Lua sample');
    assert(!gc.has(row.tick),'Duplicate Lua sample');
    const jobs=batches.get(row.tick)?.filter(j=>j.name==='lua_gc');
    assert(jobs?.length===1&&us<=jobs[0].us,'Lua sample outside callback');
    row.gc={before,after,step,cycle,us};
    gc.set(row.tick,row.gc);
  });
  const step=all[0]?.gc?.step;
  for(const row of all){
    const cost=costs.get(row.tick);
    assert(row.handler&&cost.frame<=row.move&&cost.section<=cost.frame,'FrameMove coverage mismatch');
    assert(row.gc&&row.gc.step===step,'Missing or changed Lua step');
  }
  const describe=group=>Object.fromEntries([...group].map(([name,list])=>[name,{calls:list.length,us:summary(list)}]));
  const samples=all.map(r=>r.gc);
  const completed=samples.filter(r=>r.cycle);
  return {handlers:describe(groups.frame),sections:describe(groups.section),lua:{
    step,cycles:completed.length,us:summary(samples.map(r=>r.us)),
    cycleUs:completed.length?summary(completed.map(r=>r.us)):null,
    initialKiB:samples[0].before,lastKiB:samples.at(-1).after,
    peakKiB:summary(samples.map(r=>Math.max(r.before,r.after))).max,
    over45ms:samples.filter(r=>r.us>45000).length,
    cycleOver45ms:completed.filter(r=>r.us>45000).length
  }};
}
