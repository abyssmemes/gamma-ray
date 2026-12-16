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
  const parents=new Map([['spawn','events'],['event','events'],['update','objects'],['release','objects'],['dispose','objects']]);
  for(const name of ['entity','decode','create','init','callback','ownership'])parents.set(name,'spawn');
  parents.set('load','create');
  for(const name of ['collection','sound_params','sound_insert','community'])parents.set(name,'binder');
  for(const name of ['reload','restore','binder'])parents.set(name,'init');
  const parts=new Map();
  const costs=new Map(),gc=new Map();
  const header='tick,kind,name,elapsed_us';
  const extended=main.startsWith(header+',');
  records(main,extended?header+',calls,peak_us':header,frames,(row,fields)=>{
    const [kind,name,elapsed]=fields;
    assert(fields.length===(extended?5:3)&&name,'Invalid main handler');
    const us=number(elapsed);
    const calls=extended?number(fields[3]):1,peak=extended?number(fields[4]):us;
    const pair=costs.get(row.tick)??{frame:0,section:0,events:0,objects:0,parts:new Map()};
    costs.set(row.tick,pair);
    if(kind==='part'){
      assert(extended&&parents.has(name)&&!pair.parts.has(name),'Invalid or duplicate frame part');
      assert(calls>0&&peak<=us&&us/calls<peak+1,'Inconsistent frame part timing');
      const sample={us,calls,peak};
      pair.parts.set(name,sample);
      if(!parts.has(name))parts.set(name,{calls:0,peak:0,values:[]});
      const item=parts.get(name);
      item.calls+=calls;
      item.peak=Math.max(item.peak,peak);
      item.values.push(us);
      // The most calls need not occur on the slowest frame. Compare the
      // same workload across runs even if an unrelated stall moves the peak.
      if(!item.busiest||calls>item.busiest.calls||calls===item.busiest.calls&&row.tick<item.busiest.tick)
        item.busiest={tick:row.tick,frameUs:row.total,...sample};
      if(parents.has(parents.get(name))){
        row.spawn??={};
        row.spawn[name]=sample;
      }else if(!row.part||row.part.us<us)row.part={name,us,calls,peak};
      return;
    }
    assert((kind==='frame'||kind==='section')&&calls===1&&peak===us,'Invalid main handler');
    const series=groups[kind];
    if(!series.has(name))series.set(name,[]);
    series.get(name).push(us);
    pair[kind]+=us;
    if(kind==='section'&&(name==='objects'||name==='events'))pair[name]+=us;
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
  let spawnPeak;
  for(const row of all){
    const cost=costs.get(row.tick);
    assert(row.handler&&cost.frame<=row.move&&cost.section<=cost.frame,'FrameMove coverage mismatch');
    const remaining=new Map([['events',cost.events],['objects',cost.objects]]);
    for(const [name,sample] of cost.parts)remaining.set(name,sample.us);
    for(const [name,{us,peak}] of cost.parts){
      const parent=parents.get(name);
      assert(remaining.get(parent)>=us,'Frame part outside '+parent);
      if(parents.has(parent))assert(peak<=cost.parts.get(parent).peak,'Peak outside '+parent);
      remaining.set(parent,remaining.get(parent)-us);
    }
    const spawn=cost.parts.get('spawn');
    if(spawn&&(!spawnPeak||spawn.us>spawnPeak.us)){
      spawnPeak={tick:row.tick,frameUs:row.total,...spawn,phases:row.spawn};
      if(row.spawn)spawnPeak.unattributedUs=Object.fromEntries(
        ['spawn','create','init','binder'].filter(k=>remaining.has(k)).map(k=>[k,remaining.get(k)]));
    }
    assert(row.gc&&row.gc.step===step,'Missing or changed Lua step');
  }
  const describe=group=>Object.fromEntries([...group].map(([name,list])=>[name,{calls:list.length,us:summary(list)}]));
  const samples=all.map(r=>r.gc);
  const completed=samples.filter(r=>r.cycle);
  const partStats=Object.fromEntries([...parts].map(([name,{calls,peak,values,busiest}])=>
    [name,{calls,peakUs:peak,frames:values.length,frameUs:summary(values),busiest}]));
  return {handlers:describe(groups.frame),sections:describe(groups.section),parts:partStats,spawnPeak,lua:{
    step,cycles:completed.length,us:summary(samples.map(r=>r.us)),
    cycleUs:completed.length?summary(completed.map(r=>r.us)):null,
    initialKiB:samples[0].before,lastKiB:samples.at(-1).after,
    peakKiB:summary(samples.map(r=>Math.max(r.before,r.after))).max,
    over45ms:samples.filter(r=>r.us>45000).length,
    cycleOver45ms:completed.filter(r=>r.us>45000).length
  }};
}
