// Compile the outdoor test scene for the native Gamma-Ray road overlay.
import {readFileSync,writeFileSync,renameSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
import {compile} from '../world-lab/world.mjs';
import {createHash} from 'node:crypto';

const uuid=/^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/;
const requireValue=(ok,message)=>{if(!ok)throw Error(message)};
const same=(a,b)=>a.every((n,i)=>n===b[i]);

export function catalog(scene, selection=scene.start){
  const {locate}=compile(scene);
  requireValue(scene.level==='zaton' && scene.world==='crossing','Expected the Zaton crossing scene');
  const {entities,regions,navTiles,links,passages}=scene;
  requireValue(regions.length===2 && navTiles.length===2 && passages.length===1,'Expected two regions, two graphs and one passage');
  requireValue(entities.length>=4 && entities.length<=64 && links.length<=128,'Road size');
  const byId=new Map();
  for (const point of entities){
    requireValue(typeof point.uuid==='string' && uuid.test(point.uuid) && !byId.has(point.uuid),'Invalid or duplicate UUID '+point.id);
    requireValue(Math.abs(point.position[1])<1000,'Invalid height');
    byId.set(point.uuid,point);
  }
  requireValue(byId.has(selection)&&byId.has(scene.finish)&&selection!==scene.finish,'Invalid road start or destination');
  const graph=new Map(entities.map(e=>[e.uuid,new Set()]));
  const cross=passages[0];
  let crossings=0;
  const edges=links.map(pair=>{
    requireValue(Array.isArray(pair)&&pair.length===2,'Expected an edge between two markers');
    const [a,b]=pair;
    const x=byId.get(a),y=byId.get(b);
    requireValue(x&&y&&a!==b&&!graph.get(a).has(b),'Invalid edge '+a+' / '+b);
    const p=x.position,q=y.position;
    const length=Math.hypot(...p.map((c,i)=>c-q[i]));
    requireValue(length>0 && length<=5,'Road edge length '+a+' / '+b);
    graph.get(a).add(b);
    graph.get(b).add(a);
    if(locate(p).tile!==locate(q).tile){
      requireValue(same(p,cross.a)&&same(q,cross.b)||same(p,cross.b)&&same(q,cross.a),'Undeclared passage');
      crossings++;
    }
    return [x.uuid,y.uuid];
  });
  const visited=new Set([entities[0].uuid]);
  for(const id of visited)for(const next of graph.get(id))visited.add(next);
  requireValue(visited.size===entities.length && crossings===1,'Disconnected road or missing passage');
  requireValue(edges.length===entities.length-1 && graph.get(scene.finish).size===1 &&
    Array.from(graph.values()).every(e=>e.size<=2),'Expected a single linear road');
  const lines=[
    ['GR1',scene.world,scene.level,scene.chunkSize,selection,scene.finish],
    ...regions.map(r=>['region',r.id,...r.rect]),
    ...navTiles.map(t=>['tile',t.id,...t.rect]),
    ...entities.map(e=>['node',e.uuid,e.id,...e.position]),
    ...edges.map(pair=>['edge',...pair])
  ];
  const text=lines.map(line=>line.join(' ')).join('\n')+'\nend\n';
  return {text,hash:createHash('sha256').update(text).digest('hex'),locate};
}

export function build(input,output,selection){
  const scene=JSON.parse(readFileSync(input,'utf8'));
  const result=catalog(scene,selection);
  writeFileSync(output+'.tmp',result.text);
  renameSync(output+'.tmp',output);
  return result.hash;
}
if(process.argv[1] && import.meta.url===pathToFileURL(process.argv[1]).href){
  const [, ,input,output,start]=process.argv;
  if(!input||!output)throw Error('node tools/road.mjs scene.json output.grc [start-uuid]');
  console.log('Road SHA256',build(input,output,start));
}
