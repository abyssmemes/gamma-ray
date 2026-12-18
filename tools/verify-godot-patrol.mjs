import {createHash} from 'node:crypto';
import {join,dirname} from 'node:path';
import assert from 'node:assert/strict';
import {readFileSync,writeFileSync,renameSync} from 'node:fs';
const [logPath,packet,output]=process.argv.slice(2);
const log=readFileSync(logPath,'utf8');
const [head,...rows]=readFileSync(packet,'utf8').trim().split(/\r?\n/);
assert.match(head,/^GRBP1 \d+$/);
assert.equal(rows.pop(),'end');
assert.equal(+head.split(' ')[1],rows.length);
const rules=rows.map(line=>line.split(' ').slice(2).map(Number));
const seen=new Set(),walkers=[];
let modified=0;
for(const row of log.matchAll(/Gamma rule step: (\d+) ([\d.-]+) ([\d.-]+) ([\d.-]+) (\d+) (\d+) (\d+)/g)){
  const [id,x,y,z,percent,ms,delta]=row.slice(1).map(Number);
  assert(!seen.has(id)&&id>=0&&id<24);seen.add(id);
  const pos=[x,y,z].map(n=>Math.sign(n)*Math.round(Math.abs(n)*1000));
  const inside=rules.filter(r=>pos.every((v,i)=>v>=r[i]&&v<r[i+3]));
  const expected=inside.length?Math.min(...inside.map(r=>r[6])):100;
  assert.equal(percent,expected,'wrong area for walker '+id);
  const nominal=950+id*137%500;
  assert(ms>0);
  assert.equal(delta,ms*Math.round(nominal*expected/100),'wrong travel for walker '+id);
  walkers.push({id,x,y,z,percent,ms,delta});
  if(percent!==100)modified++;
}
assert.equal(seen.size,24);
assert.match(log,/Gamma pass: Godot patrol probe finished/);
assert.doesNotMatch(log,/FATAL ERROR|stack trace:|invalid Godot patrol rules/);
const route_hash=createHash('sha256').update(readFileSync(join(dirname(packet),'yanov.route'))).digest('hex');
const hz=Number(log.match(/Gamma patrol timer: (\d+)/)?.[1]);
assert(hz>0,'Missing R4 timing data. Rebuild xrEngine.');
const trace=readFileSync(join(dirname(packet),'gamma-frames.csv'),'utf8');
const times=new Map();
for(const row of trace.trim().split(/\r?\n/)){
  const [tick,level,objects,us,renderer,paused]=row.split(',');
  if(level.startsWith('"zaton')&&+objects>0&&+us>0&&renderer==='4'&&paused==='0')times.set(+tick,+us/1000);
}
const ids=new Set(),frames=[],patrol=[],residents=[];
for(const row of log.matchAll(/Gamma patrol timing: (\d+) (\d+) (\d+)/g)){
  const [tick,move,near]=row.slice(1).map(Number);
  assert(!ids.has(tick)&&times.has(tick),'Missing or repeated active R4 frame '+tick);
  ids.add(tick);
  frames.push(times.get(tick));
  patrol.push(1000*move/hz);
  residents.push(1000*near/hz);
}
assert.equal(ids.size,80);
function stats(ms){
  const sorted=[...ms].sort((a,b)=>a-b);
  const rank=p=>+sorted[Math.ceil(sorted.length*p)-1].toFixed(5);
  return {median_ms:rank(.5),p95_ms:rank(.95),max_ms:rank(1)};
}
const timing={samples:frames.length,first_tick:Math.min(...ids),last_tick:Math.max(...ids),
  frame:stats(frames),patrol:stats(patrol),residents:stats(residents)};
timing.max_tick=[...ids][frames.indexOf(timing.frame.max_ms)];
timing.saves=[];
for(const row of log.matchAll(/Gamma save timing: (\d+) (\d+) (\d+) (\d+)/g)){
  const [tick,pack,compress,write]=row.slice(1).map(Number);
  const ms=qpc=>+(qpc*1000/hz).toFixed(3);
  timing.saves.push({tick,sampled:ids.has(tick),frame_ms:times.get(tick)??null,
    serialize_ms:ms(pack),compress_ms:ms(compress),write_ms:ms(write),total_ms:ms(pack+compress+write)});
}
const profile=log.match(/Gamma weather: GRW3 mist (\d+) haze (\d+) rain (\d+) shafts (\d+)/);
let weather_hash='';
if(profile){
  const grw=readFileSync(join(dirname(packet),'gamma-weather.grw'));
  assert.equal(grw.length,388);
  assert.equal(grw.toString('ascii',0,4),'GRW3');
  assert.deepEqual(profile.slice(1).map(Number),[13,12,24,19].map(i=>grw.readInt32LE(4+i*4)));
  weather_hash=createHash('sha256').update(grw).digest('hex');
}
const report={route_hash,weather_hash,packet:readFileSync(packet,'utf8'),modified,unchanged:seen.size-modified,timing};
if(process.argv[5]){
  const jpg=readFileSync(process.argv[5]);
  assert(jpg.length>1000&&jpg.length<12*1024*1024&&jpg.readUInt16BE(0)===0xffd8&&jpg.readUInt16BE(jpg.length-2)===0xffd9,'Invalid R4 JPEG');
  report.frame_sha256=createHash('sha256').update(jpg).digest('hex');
  const dest=join(dirname(output),'r4-preview.jpg');
  writeFileSync(dest+'.tmp',jpg);
  renameSync(dest+'.tmp',dest);
}
if(output){
  writeFileSync(output+'.tmp',JSON.stringify({...report,walkers}));
  renameSync(output+'.tmp',output);
}
if(process.env.GAMMA_PROBE_ID){
  console.log('GAMMA_VERIFIED '+JSON.stringify({run:process.env.GAMMA_PROBE_ID,...report}));
}
console.log('Verified movement in micrometres',{modified,unchanged:seen.size-modified},timing);
