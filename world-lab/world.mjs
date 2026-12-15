// Executable design model. Single outdoor layer, XZ rectangles, metres.
import { readFileSync } from 'node:fs';
import { pathToFileURL } from 'node:url';

function need(ok, message) {
  if (!ok) throw new Error(message);
}
const contains = ([x0,z0,x1,z1], [x,,z]) => x0 <= x && x < x1 && z0 <= z && z < z1;
const tuple = (p,n) => Array.isArray(p) && p.length === n && p.every(Number.isFinite);
const validId = id => typeof id === 'string' && /^[a-z][a-z0-9_]{0,63}$/.test(id);
const rect = r => tuple(r,4) && r[0] < r[2] && r[1] < r[3];
const overlap = (a,b,i) => Math.min(a[i+2],b[i+2])-Math.max(a[i],b[i]);
function partition(rows, bounds, label) {
  const [x0,z0,x1,z1] = bounds;
  let area = 0;
  for (const [i,row] of rows.entries()) {
    const r = row.rect;
    need(rect(r) && r.every(Number.isSafeInteger) && r[0]>=x0 && r[1]>=z0 &&
      r[2]<=x1 && r[3]<=z1, label+' bounds '+row.id);
    for (const prev of rows.slice(0,i)) {
      need(overlap(prev.rect,r,0)<=0 || overlap(prev.rect,r,1)<=0,
        label+' overlap '+prev.id+' / '+row.id);
    }
    area += (r[2]-r[0])*(r[3]-r[1]);
  }
  need(area === (x1-x0)*(z1-z0), label+' gap');
}
export function compile(input) {
  const w = structuredClone(input);
  need(w?.version === 1 && validId(w.world), 'world version or ID');
  const {bounds, chunkSize:s, navTiles, regions, passages, entities} = w;
  need(Number.isSafeInteger(s) && s>0 && rect(bounds) &&
    bounds.every(n=>Number.isSafeInteger(n) && Math.abs(n)<=1000000 && n%s===0), 'grid bounds');
  const ids = new Set();
  for (const list of [regions,navTiles,passages,entities]) {
    need(Array.isArray(list), 'missing list');
    for (const row of list) {
      need(validId(row?.id) && !ids.has(row.id), 'invalid or duplicate ID '+row?.id);
      ids.add(row.id);
    }
  }
  partition(regions,bounds,'region');
  partition(navTiles,bounds,'nav');
  const nav = new Map(navTiles.map(t=>[t.id,t.rect]));
  const edges = new Map(navTiles.map(t=>[t.id,new Set()]));
  for (const p of passages) {
    const a=nav.get(p.from), b=nav.get(p.to);
    need(a && b && a!==b && tuple(p.a,3) && tuple(p.b,3) && contains(a,p.a) && contains(b,p.b),
      'invalid endpoints '+p.id);
    const dx=overlap(a,b,0), dz=overlap(a,b,1);
    need((dx===0 && dz>0)||(dx>0 && dz===0), 'no common side '+p.id);
    // Verify that the segment actually crosses the common side, away from its corners.
    const axis=dx===0?0:1, other=1-axis;
    const t=(Math.max(a[axis],b[axis])-p.a[2*axis])/(p.b[2*axis]-p.a[2*axis]);
    const hit=p.a[2*other]+t*(p.b[2*other]-p.a[2*other]);
    need(hit>Math.max(a[other],b[other]) && hit<Math.min(a[other+2],b[other+2]) &&
      Math.abs(p.a[1]-p.b[1])<=0.3 && Math.hypot(p.a[0]-p.b[0],p.a[2]-p.b[2])<=2,
      'walk passage '+p.id);
    edges.get(p.from).add(p.to);
    edges.get(p.to).add(p.from);
  }
  const visited=new Set([navTiles[0].id]);
  for (const id of visited) for (const next of edges.get(id)) visited.add(next);
  need(visited.size===nav.size,'disconnected nav tiles');
  function locate(pos) {
    need(tuple(pos,3) && contains(bounds,pos),'position outside world');
    return {
      region: regions.find(r=>contains(r.rect,pos)).id,
      tile: navTiles.find(r=>contains(r.rect,pos)).id,
      chunk: Math.floor(pos[0]/s)+','+Math.floor(pos[2]/s)
    };
  }
  const placements=entities.map(e=>({id:e.id,...locate(e.position)}));
  return {locate, placements, chunkCount: (bounds[2]-bounds[0])/s*((bounds[3]-bounds[1])/s)};
}

// Models publication of asynchronous jobs. Each request has a unique generation.
// Only a simulation tick can publish a complete batch of required data.
export class Residency {
  #current=new Map();
  #published=new Map();
  #generation=0;
  request(chunk) {
    const token=Object.freeze({chunk, generation:++this.#generation});
    this.#current.set(chunk,{token, ready:new Set()});
    return token;
  }
  cancel(token) {
    if (this.#current.get(token.chunk)?.token===token) this.#current.delete(token.chunk);
  }
  finish(token,layer) {
    const record=this.#current.get(token.chunk);
    if (record?.token!==token) return false;
    record.ready.add(layer);
    return true;
  }
  publish() {
    for (const [chunk,r] of this.#current) {
      if (!['collision','navigation','entities','surface'].every(k=>r.ready.has(k))) continue;
      this.#published.set(chunk,r.token);
      this.#current.delete(chunk);
    }
  }
  // Caller must release any simulation pins before retiring the published generation.
  retire(token) {
    if (this.#published.get(token.chunk)===token) this.#published.delete(token.chunk);
  }
  canEnter(chunk) { return this.#published.has(chunk); }
}

// Read-only interpolation for visual traces. No request for simulation or streaming.
export function ghostAt(clip,worldVersion,ms,locate,resident) {
  if (clip?.revision!==worldVersion || !Number.isFinite(ms) || !Array.isArray(clip.frames) ||
      clip.frames.length<2 || clip.frames.length>600) return null;
  const frames=clip.frames;
  if (!frames.every((f,i)=>tuple(f,4) && f[0]>=0 && f[0]<=30000 &&
      (!i || f[0]>frames[i-1][0]))) return null;
  if (ms<frames[0][0] || ms>frames.at(-1)[0]) return null;
  const i=frames.findIndex((f,k)=>k>0 && f[0]>=ms);
  const a=frames[i-1], b=frames[i], t=(ms-a[0])/(b[0]-a[0]);
  if (b[0]-a[0]>250 || Math.hypot(...[1,2,3].map(k=>a[k]-b[k]))>4) return null;
  const point=[1,2,3].map(k=>a[k]+t*(b[k]-a[k]));
  try { return resident(locate(point).chunk)?point:null; }
  catch { return null; }
}

if (process.argv[1] && import.meta.url===pathToFileURL(process.argv[1]).href) {
  try {
    const input=JSON.parse(readFileSync(process.argv[2] ?? new URL('./sample.world.json',import.meta.url),'utf8'));
    const result=compile(input);
    console.log('World', input.world, '| chunks', result.chunkCount);
    console.table(result.placements);
  } catch (e) {
    console.error(e.message);
    process.exitCode=1;
  }
}
