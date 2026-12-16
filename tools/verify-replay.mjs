import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {readFileSync,writeFileSync} from 'node:fs';
import {join} from 'node:path';
import {pathToFileURL} from 'node:url';
import {verifyGates} from './verify-gates.mjs';
import {explain} from './replay-objects.mjs';

const worldHeader='frame,tick,waited,closed,changes,objects,links,humans,online,identities,ownership,positions,graph,goals,presence';
const pathHeader='frame,attempt,tick,waited,closed,changes,travel,near,task,crossed,delivered,far,returned,x,y,z,checksum';
const sha=text=>createHash('sha256').update(text).digest('hex');
function rows(text,header,numbers){
  const [first,...lines]=text.trim().split(/\r?\n/);
  assert.equal(first,header);
  assert(lines.length,'Empty trace');
  const names=header.split(',');
  return lines.map(line=>{
    const fields=line.split(',');
    assert.equal(fields.length,names.length);
    return Object.fromEntries(names.map((name,i)=>{
      const value=fields[i];
      if(i>=numbers){
        assert(/^[0-9a-f]{16}$/.test(value),'Invalid 64-bit digest');
        return [name,value];
      }
      assert(/^-?\d+$/.test(value)&&Number.isSafeInteger(+value),'Invalid '+name);
      assert(+value>=0||['x','y','z'].includes(name),'Negative '+name);
      return [name,+value];
    }));
  });
}

export function stateChecksum(row,revision){
  const id=0x59414e01;
  let h=2166136261;
  for(const v of [revision,id,row.tick,row.travel,row.near,id+1,id,row.task,row.closed,row.changes,row.waited])
    h=Math.imul(h^v,16777619)>>>0;
  return h;
}
export function verifySteps(route,world,gates,revision){
  let tick=gates.tick,waited=gates.waited,frame=0,previous;
  assert(route.length&&world.length>=2&&world[0].frame===0&&route[0].frame===1);
  for(const [i,r] of route.entries()){
    assert.equal(r.attempt,i+1,'Lost route step');
    if(r.frame!==frame){
      assert.equal(r.frame,++frame,'Skipped input frame');
      const snapshot=world[frame];
      assert(snapshot&&snapshot.frame===frame,'Missing native snapshot');
      assert.deepEqual([snapshot.tick,snapshot.waited],[tick,waited],'Snapshot is out of phase');
    }
    const snapshot=world[frame];
    assert(r.changes>=2&&r.changes<=8&&r.closed<=3&&r.near<=1);
    assert.equal(r.changes,snapshot.changes);
    assert.equal(r.closed,snapshot.closed);
    assert(r.tick!==tick||r.closed>0,'Waiting with both links open');
    assert((r.tick===tick+1&&r.waited===waited)||(r.tick===tick&&r.waited===waited+1),'Invalid route step');
    assert.equal(r.travel,r.tick*80);
    assert.equal(r.checksum,stateChecksum(r,revision),'Invalid courier state');
    assert.equal(r.delivered,Number(r.task>0));
    assert(r.delivered<=1&&r.task<=r.tick&&r.crossed<=4&&r.far<=1&&r.returned<=r.far);
    if(previous){
      for(const k of ['crossed','delivered','far','returned'])assert(r[k]>=previous[k]&&r[k]<=previous[k]+1);
      if(previous.task)assert.equal(r.task,previous.task);
      const mm=Math.hypot(r.x-previous.x,r.y-previous.y,r.z-previous.z);
      assert(mm<83&&(r.tick!==tick||mm===0),'Courier position discontinuity');
    }
    previous=r;
    tick=r.tick;waited=r.waited;
  }
  assert.equal(frame+1,world.length,'Extra native frame');
  assert.deepEqual([tick,waited,previous.crossed,previous.delivered,previous.far,previous.returned],
    [gates.end,gates.total,gates.crossed,gates.delivered,1,1]);
}

export function readTiming(log,expected){
  const markers=[...log.matchAll(/Gamma replay: stable timing ([^\s]+)/g)];
  if(!markers.length&&expected===undefined)return undefined;
  assert.equal(markers.length,1,'Expected one replay timing marker');
  assert.match(markers[0][1],/^[01]$/);
  const stable=markers[0][1]==='1';
  if(expected!==undefined)assert.equal(stable,expected,'Wrong replay timing policy');
  return stable;
}
export function requestedWorkers(mode){
  const match=/^(0-repeat|[0-8]|auto)(?:-cycle(?:[2-9]|10))?$/.exec(mode);
  assert(match,'Invalid replay mode');
  return match[1]==='0-repeat'?'0':match[1];
}
export function readHover(log,stableTiming){
  const events=[];
  for(const [,line] of log.matchAll(/Gamma replay: hover\b([^\r\n]*)/g)){
    assert(stableTiming,'Unexpected controlled height event');
    const m=/^ ([a-f0-9]{16}) frame (\d+) next (\d+) height_um (-?\d+)$/.exec(line.trimEnd());
    assert(m&&m[1]!=='0000000000000000','Invalid height event');
    const [frame,next,heightUm]=m.slice(2).map(Number);
    assert([frame,next,heightUm].every(Number.isSafeInteger)&&frame<=0xffffffff&&next<=0xffffffff);
    assert(heightUm>=-2147483648&&heightUm<=2147483647);
    events.push({id:m[1],frame,next,heightUm});
  }
  return events;
}
export function inspectReplay(save,log,worldText,routeText,mode,expectedTiming){
  const gates=verifyGates(save,log);
  const stableTiming=readTiming(log,expectedTiming);
  assert(!log.includes('! Gamma replay:')&&log.includes('Gamma replay: xr seed 45401'),'Unseeded or invalid replay');
  const nav=log.match(/Gamma nav: workers (\d+) terminals (\d+) (\d+) search_us \d+ verified \d/);
  const requested=requestedWorkers(mode);
  assert(nav&&+nav[1]<=8&&(requested==='auto'||+requested===+nav[1]),'Wrong worker count');
  const restored=log.match(/Gamma registry: loaded objects (\d+) links (\d+) actor (\d+) inventory (\d+) time (\d+) hash (\d+)/);
  assert(restored,'No restored registry');
  assert(save.includes('Gamma registry: saved '+restored[0].split('loaded ')[1]),'Unrelated checkpoint');
  const revision=Number(log.match(/Gamma replay: revision (\d+)/)?.[1]);
  assert(revision>0,'Missing route revision');
  const world=rows(worldText,worldHeader,9);
  const route=rows(routeText,pathHeader,17);
  assert.equal(world[0].objects,+restored[1]);
  assert.equal(world[0].links,+restored[2]);
  for(const r of world)assert(r.objects&&r.links&&r.humans&&r.links<r.objects&&r.humans<=r.objects&&r.online<=r.objects);
  verifySteps(route,world,gates,revision);
  const crossings=[...log.matchAll(/Gamma access: cross (\d+) link \d+ tick (\d+) held \d+ waited (\d+) delivered (\d+)/g)];
  const actual=route.filter((r,i)=>r.crossed!==(route[i-1]?.crossed??0));
  assert.deepEqual(actual.map(r=>[r.crossed,r.tick,r.waited,r.task]),crossings.map(m=>m.slice(1).map(Number)));
  return {mode,stableTiming,workers:+nav[1],terminals:nav.slice(2),revision,objects:world[0].objects,links:world[0].links,
    frames:world.length-1,steps:route.length,restored:sha(JSON.stringify(world[0])),
    route:sha(JSON.stringify(route)),native:sha(JSON.stringify(world)),hover:readHover(log,stableTiming),world};
}

export function compareReplay(reference,current){
  for(const field of ['stableTiming','terminals','revision','steps','frames','restored','route'])
    assert.deepEqual(current[field],reference[field],'Replay differs in '+field+' for '+current.mode);
  const drift={};
  // Keep the event index distinct from the world frame. Some choices are
  // made during precache, before the first live snapshot.
  const aEvents=reference.hover??[],bEvents=current.hover??[];
  for(let i=0;i<Math.max(aEvents.length,bEvents.length);i++){
    if(JSON.stringify(aEvents[i])!==JSON.stringify(bEvents[i])){
      drift.hover??={firstEvent:i+1,count:0};
      ++drift.hover.count;
    }
  }
  for(let i=1;i<reference.world.length;i++){
    const a=reference.world[i],b=current.world[i];
    for(const key of Object.keys(a)){
      if(a[key]===b[key])continue;
      drift[key]??={first:i,count:0};
      ++drift[key].count;
    }
  }
  return drift;
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const [root,slot,...modes]=process.argv.slice(2);
  const expectedTiming=['--stable','--normal'].includes(modes.at(-1))?modes.pop()==='--stable':undefined;
  assert(modes.length>=2);
  const save=readFileSync(join(root,'checkpoint.log'),'latin1');
  const summary={checkpoint:sha(readFileSync(slot)),seeds:{xr:45401,simulator:45402,spawn:45403},runs:[],matches:true};
  let reference;
  for(const mode of modes){
    const read=name=>readFileSync(join(root,mode,name),'latin1');
    const result=inspectReplay(save,read('engine.log'),read('gamma-replay-world.csv'),read('gamma-replay-route.csv'),mode,expectedTiming);
    if(result.stableTiming)summary.seeds.quickStepBase=45404;
    result.csv=read('gamma-replay-objects.csv');
    reference??=result;
    const drift=compareReplay(reference,result);
    const {world,csv,...info}=result;
    const details=explain(reference,result,drift);
    if(Object.keys(drift).length)summary.matches=false;
    summary.runs.push({...info,drift,details});
  }
  writeFileSync(join(root,'report.json'),JSON.stringify(summary,null,2)+'\n');
  console.log(JSON.stringify(summary.runs.map(({mode,workers,frames,steps,drift})=>({mode,workers,frames,steps,drift}))));
  if(!summary.matches)process.exitCode=2;
}
