import {test} from 'node:test';
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {catalog} from './road.mjs';
import {verify} from './verify-road.mjs';

const sample=()=>JSON.parse(readFileSync(new URL('../worlds/road.json',import.meta.url),'utf8'));

test('Road builds deterministically and uses independent addresses at the seams',()=>{
  const first=catalog(sample());
  assert.deepEqual(first.text,catalog(sample()).text);
  assert.deepEqual(first.locate([255,19,548]),{region:'ridge',tile:'north',chunk:'31,68'});
  assert.deepEqual(first.locate([255,19,547]),{region:'valley',tile:'north',chunk:'31,68'});
  assert.deepEqual(first.locate([255,19,545]),{region:'valley',tile:'north',chunk:'31,68'});
  assert.deepEqual(first.locate([255,19,544.9]),{region:'valley',tile:'south',chunk:'31,68'});
  assert.deepEqual(first.locate([255,19,543.9]),{region:'valley',tile:'south',chunk:'31,67'});
});

test('Point IDs and edges survive rename, reordering and rechunking',()=>{
  const scene=sample(),initial=catalog(scene);
  const edges=c=>c.text.split('\n').filter(line=>line.startsWith('edge '));
  scene.entities[1].id='new_gate';
  scene.entities.reverse();
  scene.chunkSize=16;
  const updated=catalog(scene);
  assert.deepEqual(edges(initial),edges(updated));
  assert.ok(updated.text.includes('node '+scene.start+' new_gate '));
  assert.throws(()=>catalog(scene,scene.finish),/Invalid road start/);
});

test('Invalid references, disconnected markers and undeclared passages stop the build',()=>{
  const dup=sample();dup.entities[1].uuid=dup.entities[0].uuid;
  assert.throws(()=>catalog(dup),/UUID/);
  const lost=sample();lost.links[0][0]='unknown';
  assert.throws(()=>catalog(lost),/Invalid edge/);
  const broken=sample();broken.links.pop();
  assert.throws(()=>catalog(broken),/Disconnected/);
  const seam=sample();seam.entities[3].position[0]+=.1;
  assert.throws(()=>catalog(seam),/Undeclared passage/);
  const cycle=sample();cycle.links.push([cycle.entities[1].uuid,cycle.entities[3].uuid]);
  assert.throws(()=>catalog(cycle),/linear road/);
});

// Synthetic walk for the checker only. Native tests always consume the engine CSV.
function walk(scene){
  const {locate}=catalog(scene),points=scene.entities.slice(1);
  const lines=['tick,actor,x,y,z,region,tile,chunkX,chunkZ,start,pathNodes'];
  function emit(p){
    const {region,tile,chunk}=locate(p);
    lines.push([lines.length,0,...p,region,tile,chunk,scene.start,points.length].join(','));
  }
  for(let i=1;i<points.length;i++){
    const a=points[i-1].position,b=points[i].position;
    for(let j=0;j<5;j++) emit(a.map((n,k)=>n+(b[k]-n)*j/5));
  }
  emit(points.at(-1).position);
  return lines.join('\n');
}

test('Trace verification rejects entity changes, skipped ticks, incorrect regions and early exits',()=>{
  const w=sample(),csv=walk(w);
  assert.deepEqual(verify(w,csv).graphs,['north','south']);
  assert.throws(()=>verify(w,csv.replace('\n8,0,','\n8,1,')),/discontinuity/);
  assert.throws(()=>verify(w,csv.replace('\n8,0,','\n11,0,')),/discontinuity/);
  assert.throws(()=>verify(w,csv.replace('ridge','valley')),/Address mismatch/);
  assert.throws(()=>verify(w,csv.split('\n').slice(0,15).join('\n')),/Missed route/);
  assert.throws(()=>verify(w,csv.replace(w.start,w.finish)),/Selection/);
});
