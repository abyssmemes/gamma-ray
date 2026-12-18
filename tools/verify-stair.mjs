import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
const [trace,log]=process.argv.slice(2).map(p=>readFileSync(p,'utf8'));
const rows=trace.trim().split(/\r?\n/).slice(1).map(row=>row.split(',').map(Number));
assert(rows.length>120);
const [,actor,,total]=rows[0];
let metres=0,maxStep=0,goal=1;
const support=[],regions=[];
for(const [i,p] of rows.entries()){
  assert(p.length===9&&p.every(Number.isFinite)&&p[1]===actor&&p[3]===total,'Invalid actor or sample');
  assert(p[2]===goal||p[2]===goal+1,'Skipped landing');
  goal=p[2];
  if(support.at(-1)!==p[7])support.push(p[7]);
  if(regions.at(-1)!==p[8])regions.push(p[8]);
  if(i){
    const q=rows[i-1];
    assert.equal(p[0],q[0]+1);
    const distance=Math.hypot(p[4]-q[4],p[5]-q[5],p[6]-q[6]);
    maxStep=Math.max(distance,maxStep);metres+=distance;
  }
}
assert.deepEqual(support,[2,6,4,6,2]);
assert.deepEqual(regions,[2,4,2]);
assert(maxStep<.45&&Math.abs(rows.at(-1)[5]-rows[0][5])<.25);
assert.equal(goal,total);
assert(log.includes(`Gamma stair: reached ${total}/${total} in ${rows.at(-1)[0]} frames`));
for(const name of ['pripyat','labx8'])assert(log.includes('Gamma stair: '+name+' main IB'),name+' visual cut missing');
assert.match(log,/Gamma stair: R4 [1-9]\d* triangles, [1-9]\d* rim/);
assert.doesNotMatch(log,/Gamma shader:|Gamma (shadow|geometry): (fallback|read unavailable)|FATAL ERROR/);
console.log({actor,rows:rows.length,goals:goal,support,regions,metres,maxStep});
