import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
import assert from 'node:assert/strict';

export function verifyCourier(log){
  const path=log.match(/Gamma nav: path \d+ gates \d+ \d+ length ([\d.]+)/);
  assert(path&&Number(path[1])>700,'Missing Zaton–Yanov route');
  const steps=Math.ceil(2*Math.round(Number(path[1])*1000)/80);
  const lines=log.split(/\r?\n/).filter(line=>line.includes('Gamma courier:')||line.includes('Gamma pass: body'));
  function take(pattern){
    const line=lines.shift();
    const result=line?.match(pattern);
    assert(result,'Unexpected courier transition: '+line);
    return result.slice(1).map(Number);
  }
  const pending=Math.ceil(Math.round(Number(path[1])*1000)/80)-1;
  assert.deepEqual(take(/courier: waiting at (\d+) \(/),[pending]);
  assert.deepEqual(take(/courier: task held (\d+)$/),[pending]);
  assert.deepEqual(take(/courier: corridor (\d+) steps deliveries (\d+)$/),[steps,1]);
  const visits=[];
  let stopped;
  for(let i=0;i<2;i++){
    take(/courier: cycles 1 1 1 1$/);
    if(i===1)[stopped]=take(/courier: waiting at (\d+) \(/);
    const [poses,animated,draws]=take(/courier: retire poses (\d+) animation (\d+) draws (\d+)$/);
    assert(poses>30&&animated>10&&animated<poses&&draws>0,'Missing motion or render submission');
    visits.push({poses,animated,draws});
  }
  const [id,tick,created,retired,deliveries]=take(/courier: id (\d+) tick (\d+) created (\d+) retired (\d+) deliveries (\d+)$/);
  assert.deepEqual([id,tick,created,retired,deliveries],[0x59414e01,stopped,2,2,1]);
  assert(steps-tick>0&&steps-tick<=30,'Courier did not stop near the player');
  take(/Gamma pass: body ready frame \d+/);
  assert.equal(lines.length,0,'Unexpected extra courier events');
  return {id,steps,tick,deliveries,visits};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href)
  console.log(JSON.stringify(verifyCourier(readFileSync(process.argv[2],'utf8'))));
