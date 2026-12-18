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
if(output){
  writeFileSync(output+'.tmp',JSON.stringify({route_hash,packet:readFileSync(packet,'utf8'),modified,unchanged:seen.size-modified,walkers}));
  renameSync(output+'.tmp',output);
}
if(process.env.GAMMA_PROBE_ID){
  console.log('GAMMA_VERIFIED '+JSON.stringify({route_hash,run:process.env.GAMMA_PROBE_ID,packet:readFileSync(packet,'utf8'),modified,unchanged:seen.size-modified}));
}
console.log('Verified movement in micrometres',{modified,unchanged:seen.size-modified});
