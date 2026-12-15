import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

function fields(log,pattern){
  const rows=log.split(/\r?\n/).map(line=>line.match(pattern)).filter(Boolean);
  assert.equal(rows.length,1,'Expected exactly one '+pattern);
  return rows[0].slice(1);
}
function sample(log,pattern){
  const data=fields(log,pattern).map(Number);
  assert(data.every(Number.isFinite),'Invalid checkpoint values');
  return data;
}
function registry(log,action){
  const [count,edges,actor,items,time,sum]=fields(log,new RegExp(
    'Gamma registry: '+action+' objects (\\d+) links (\\d+) actor (\\d+) inventory (\\d+) time (\\d+) hash (\\d+)'));
  const objects=Number(count),links=Number(edges),inventory=Number(items),hash=Number(sum);
  assert(objects>=10000&&links>=inventory&&inventory>0&&links<objects&&BigInt(actor)>=2n**32n&&BigInt(time)>0n,
    'Missing A-Life objects, player or attached inventory');
  return {objects,links,actor,inventory,time,hash};
}
function scripting(log,actor){
  const ids=[...log.matchAll(/Gamma Lua: actor ([0-9a-f]{16}) regions 2 owner 1/g)];
  assert(ids.length===1&&!log.includes('! Gamma Lua:')&&
    BigInt('0x'+ids[0][1])===BigInt(actor),'Wrong persistent player identity in Lua');
}
function slot(log,name){
  // Pair a GRW1 record with the following native save, skipping autosaves.
  const writes=[];
  let pending=[];
  for(const line of log.split(/\r?\n/)){
    if(line.includes('Gamma save: wrote')||line.includes('Gamma registry: saved'))pending.push(line);
    if(/Game .*\.scop is successfully saved/.test(line)){
      if(line.includes('Game '+name+'.scop is successfully saved'))writes.push(pending);
      pending=[];
    }
  }
  assert(writes.length===1&&writes[0].length===2,'Missing or ambiguous checkpoint');
  const [id,tick,completed,x,y,z]=sample(writes[0][1],/Gamma save: wrote id (\d+) tick (\d+) completed (\d+) actor ([-\d.]+) ([-\d.]+) ([-\d.]+)/);
  return {name,id,tick,completed,x,y,z,registry:registry(writes[0][0],'saved')};
}
function restore(log,checkpoint,end,expected){
  const {name,id,tick,completed,x,y,z}=checkpoint;
  assert(!log.includes('! Gamma save:')&&!log.includes('new actor on Zaton road'),'Unexpected spawn');
  assert(log.includes('Game '+name+' is successfully loaded'),'Wrong native file');
  assert(log.includes('Gamma registry: slot reuse 70000'),'Missing slot reuse test');
  assert.deepEqual(registry(log,'loaded'),checkpoint.registry);
  scripting(log,checkpoint.registry.actor);
  const [bytes]=sample(log,/Gamma save: read (\d+) bytes/);
  assert(bytes>0&&bytes<=256,'Invalid chunk');
  assert.deepEqual(sample(log,/Gamma save: restored id (\d+) tick (\d+) completed (\d+)/),[id,tick,completed]);
  const [final,deliveries,a,b,c]=sample(log,/Gamma save: resumed tick (\d+) deliveries (\d+) actor ([-\d.]+) ([-\d.]+) ([-\d.]+)/);
  assert(final===end&&deliveries===expected,'Delivery was lost or repeated');
  const drift=Math.hypot(x-a,y-b,z-c);
  assert(drift<.35,'Actor moved on restore by '+drift+' m');
  return {bytes,deliveries,drift};
}
export function verifyWorldSave(save,resume,back){
  assert(!save.includes('! Gamma save:')&&save.includes('Gamma pass: world saved'),'Save did not finish');
  const [meters]=sample(save,/Gamma nav: path \d+ gates \d+ \d+ length ([\d.]+)/);
  const length=Math.round(meters*1000),arrival=Math.ceil(length/80),end=Math.ceil(length*2/80);
  const pass=slot(save,'gamma_pass_check');
  scripting(save,pass.registry.actor);
  assert(length>700000&&pass.id===0x59414e01&&pass.tick===arrival-1&&pass.completed===0,'Expected pending delivery');
  assert(pass.z<=-619&&pass.z>=-625,'Save is outside the pass');
  const result={pass};
  if(resume===undefined)return result;
  result.first=restore(resume,pass,end,1);
  assert(resume.includes('Gamma pass: station saved'),'Station not reached');
  const station=slot(resume,'gamma_station_check');
  assert(station.id===pass.id&&station.tick===end&&station.completed===arrival,'Wrong station state');
  assert(station.registry.actor===pass.registry.actor&&BigInt(station.registry.time)>BigInt(pass.registry.time),
    'Actor identity changed or clock stopped during walk');
  assert(Math.hypot(station.x+30,station.z+1060)<4,'Save is outside Yanov');
  result.station=station;
  if(back===undefined)return result;
  result.second=restore(back,station,end,0);
  const [id,deliveries,bodies,draws]=sample(back,/Gamma save: home id (\d+) deliveries (\d+) bodies (\d+) draws (\d+)/);
  assert(id===pass.id&&!deliveries&&bodies===1&&draws>0&&back.includes('Gamma pass: returned'),'Missing courier on return');
  return {...result,draws};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href)
  console.log(JSON.stringify(verifyWorldSave(...process.argv.slice(2).map(path=>readFileSync(path,'utf8')))));
