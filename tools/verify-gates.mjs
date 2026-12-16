import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

const events=(log,re)=>[...log.matchAll(re)].map(m=>m.slice(1).map(Number));
function only(log,re){
  const rows=events(log,re);
  assert.equal(rows.length,1,'Expected one '+re);
  return rows[0];
}
function changes(log){
  return events(log,/Gamma access: change (\d+) link (\d+) open (\d+) mask (\d+) tick (\d+) waited (\d+)/g);
}
function holds(log){
  return events(log,/Gamma access: hold link (\d+) tick (\d+) near (\d+) delivered (\d+) waited (\d+)/g);
}
export function verifyGates(save,resume){
  assert(!save.includes('! Gamma access:')&&save.includes('Gamma pass: access saved')&&
    save.includes('Game gamma_gate_check.scop is successfully saved'),'Missing gate save');
  const [tick,waited,mask,x,y,z]=only(save,/Gamma access: checkpoint tick (\d+) waited (\d+) mask (\d+) actor ([-\d.]+) ([-\d.]+) ([-\d.]+)/g);
  assert(tick>60&&waited>=20&&mask===3&&z>=-423&&z<=-419&&!save.includes('Gamma access: cross'),'Bad initial wait');
  assert.deepEqual(changes(save),[[1,1,0,1,60,0],[2,2,0,3,60,0]]);
  assert.deepEqual(holds(save),[[1,tick,1,0,1]]);
  const result={tick,waited,mask};
  if(resume===undefined)return result;
  assert(!resume.includes('! Gamma access:')&&resume.includes('Game gamma_gate_check is successfully loaded')&&
    resume.includes('Gamma pass: access ready'),'Missing resumed gate check');
  const [t,w,m,a,b,c]=only(resume,/Gamma access: restored tick (\d+) waited (\d+) mask (\d+) actor ([-\d.]+) ([-\d.]+) ([-\d.]+)/g);
  assert.deepEqual([t,w,m],[tick,waited,mask]);
  assert(Math.hypot(a-x,b-y,c-z)<.35,'Stale player state');
  const cmds=changes(resume),stops=holds(resume);
  assert.deepEqual(cmds.map(row=>row.slice(0,4)),[[3,1,1,2],[4,2,1,0],[5,1,0,1],[6,2,0,3],[7,2,1,1],[8,1,1,0]]);
  const crossings=events(resume,/Gamma access: cross (\d+) link (\d+) tick (\d+) held (\d+) waited (\d+) delivered (\d+)/g);
  assert.equal(stops.length,4);
  assert.equal(crossings.length,4);
  const [length]=only(resume,/Gamma nav: path \d+ gates \d+ \d+ length ([\d.]+)/g);
  const arrival=Math.ceil(Math.round(length*1000)/80);
  let total=waited;
  for(let i=0;i<4;i++){
    const [seq,link,step,held,wait,completed]=crossings[i];
    const [id,start,near,done,first]=stops[i];
    const open=cmds[[0,1,4,5][i]];
    assert.equal(seq,i+1);
    assert.equal(link,[1,2,2,1][i]);
    assert.equal(near,[1,0,0,1][i]);
    assert(id===link&&start+1===step&&held>=20&&first===total+1,'Gate was crossed while closed');
    assert(open[4]===start&&open[5]===wait&&wait===total+held,'Wait or command mismatch');
    assert(done===completed&&completed===(i<2?0:arrival),'Incorrect completion');
    assert(i?start>crossings[i-1][2]:start===tick,'Route progress changed during restore');
    total=wait;
  }
  const [end,rev,delivered,far,near]=only(resume,/Gamma access: final tick (\d+) changes (\d+) delivered (\d+) far (\d+) near (\d+)/g);
  assert.deepEqual([end,rev,delivered,far,near],[crossings[3][2],8,1,1,1]);
  return {...result,end,total,delivered,crossed:crossings.length};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href)
  console.log(JSON.stringify(verifyGates(...process.argv.slice(2).map(path=>readFileSync(path,'utf8')))));
