import test from 'node:test';
import assert from 'node:assert/strict';
import {verifyNavigation} from './verify-nav.mjs';

const log=[
  '* Gamma nav: region 0 vertices 1851251 cell 0.7000',
  '* Gamma nav: region 2 vertices 1486320 cell 0.7000',
  '* Gamma nav: path 1380 gates 171 1069 length 812.000',
  '* Gamma nav: task 1497452034 assignee 1497452033 completed 10150',
  '* Gamma nav: journey revision 1234 ticks 20300 saves 6 delivered 1 far 1 near 1',
  '* Gamma pass: navigation ready',
].join('\n');
const lines=['tick,id,travelMm,x,y,z,nearby,delivered,reloads'];
for(let i=1;i<=20300;i++){
  const f=Math.min(i,20300-i)/10150;
  lines.push([i,0x59414e01,80*i,-119+89*f,5,-348-712*f,Number(f<.1),Number(i>=10150),
    Math.min(6,Math.floor(i/3000))].join(','));
}
const csv=lines.join('\n');
test('Task completion must match the courier, assignment and first station tick',()=>{
  for(const field of ['1497452034','1497452033','10150'])
    assert.throws(()=>verifyNavigation(csv,log.replace(field,'42')),/Invalid task record/);
});
test('Navigation audit counts one complete logical return',()=>{
  assert.equal(verifyNavigation(csv,log).deliveries,1);
});
test('Navigation audit rejects a lost gate, discontinuity, stale delivery, duplicate identity or missed tick',()=>{
  assert.throws(()=>verifyNavigation(csv,log.replace('171 1069','1069 171')));
  for(const [index,field,value] of [[10152,7,0],[5,0,7],[21,1,2],[50,3,70],[10110,8,1]]){
    const row=lines[index].split(',');row[field]=value;
    assert.throws(()=>verifyNavigation(csv.replace(lines[index],row.join(',')),log));
  }
});
