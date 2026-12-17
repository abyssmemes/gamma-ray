// Convert the engine's survey into authoring data. No model, image, sound
// or scene files are read or written. A graph link is a candidate, never
// sufficient evidence of a walkable entrance.
import {readFileSync,writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
const schema=JSON.parse(readFileSync(new URL('../worlds/cop-zones.json',import.meta.url),'utf8'));
const ids=[...schema.surface,...schema.interior];
const requireValue=(ok,msg)=>{if(!ok)throw Error(msg)};
const vec=(row,count=6)=>{
  requireValue(row.length===count&&row.every(v=>/^-?\d+(\.\d+)?$/.test(v)&&Math.abs(+v)<1e5),'Invalid coordinates');
  return row.map(Number);
};
export function survey(text){
  const lines=text.trim().split(/\r?\n/);
  requireValue(lines.shift()==='GRZ1','Unsupported region survey');
  const end=lines.pop();
  const boxes=new Map,links=[],approaches=[];
  for(const line of lines){
    const [type,from,...tail]=line.split(',');
    requireValue(ids.includes(from),'Unknown location');
    if(type==='bounds'){
      const b=vec(tail);
      requireValue(!boxes.has(from)&&[0,1,2].every(i=>b[i]<b[i+3]),'Invalid region bounds');
      boxes.set(from,b);
    }else if(type==='approach'){
      requireValue(tail.length===3&&['jupiter','pripyat'].includes(from),'Invalid approach');
      approaches.push({from,point:vec(tail,3)});
    }else{
      const to=tail.shift();
      requireValue(['graph','door'].includes(type)&&ids.includes(to)&&to!==from,'Invalid link');
      const p=vec(tail);
      links.push({type,from,to,a:p.slice(0,3),b:p.slice(3)});
    }
  }
  requireValue(boxes.size===ids.length&&end==='end,'+boxes.size+','+links.length+','+approaches.length,'Incomplete survey');
  for(const a of approaches)requireValue(inside(boxes.get(a.from),a.point),'Approach outside level');
  return {boxes,links,approaches};
}
const plus=(a,b)=>a.map((v,i)=>v+b[i]);
const inside=(b,p)=>p.every((x,i)=>x>=b[i]-.5&&x<=b[i+3]+.5);
const length=(a,b)=>Math.hypot(...a.map((x,i)=>x-b[i]));
function candidates(data,from,to){
  const rows=[];
  for(const link of data.links){
    let {a,b,type}=link;
    if(link.from===to&&link.to===from)[a,b]=[b,a];
    else if(link.from!==from||link.to!==to)continue;
    if(!inside(data.boxes.get(from),a)||!inside(data.boxes.get(to),b))continue;
    rows.push({type,a,b});
  }
  return rows.sort((l,r)=>l.type.localeCompare(r.type)||length(l.a,l.b)-length(r.a,r.b)||
    JSON.stringify(l).localeCompare(JSON.stringify(r)));
}
// Reduce each 32 m band to its outer navigable point before pairing the
// two shores. Large height jumps and bends are poor candidates for a trail.
function findTrail(approaches,zones,left,right){
  const rows=[new Map,new Map];
  for(const p of approaches){
    const k=Number(p.from==='pripyat');
    const [x,y,z]=plus(p.point,zones[p.from].origin);
    if(x<left||x>right)continue;
    const bin=Math.floor(x/32),old=rows[k].get(bin);
    if(!old||(k?z>old[2]:z<old[2]))rows[k].set(bin,[x,y,z]);
  }
  let trail,score=Infinity;
  for(const a of rows[0].values())for(const b of rows[1].values()){
    const rise=Math.abs(a[1]-b[1]),dx=Math.abs(a[0]-b[0]);
    if(dx>128||rise*1.5>(a[2]-b[2])*.22)continue;
    const cost=length(a,b)+dx*.75+rise*4;
    if(cost<score){score=cost;trail=[a,b];}
  }
  return trail;
}
// Procedural envelope, in metres. Reserve a dry central strip. Detail belongs
// to individual streamed tiles, and all tiers use the same integer seed.
function corridor(z0,z1,center,startY,endY,seed){
  const tiles=[];
  const count=Math.ceil((z0-z1)/32);
  const y=t=>startY+(endY-startY)*t*t*(3-2*t);
  for(let i=0;i<count;i++){
    const u=i/count,v=(i+1)/count;
    const w=.5-.5*Math.cos(Math.PI*4*(u+v)*.5);
    const [forest,fen]=schema.biomes;
    const tile={seed:(Math.imul(i+seed,2654435761)>>>0),centerX:center,
      z:[z0+(z1-z0)*u,z0+(z1-z0)*v],y:[y(u),y(v)],halfWidth:96,clearHalfWidth:3,
      lodStep:[1,4,16]};
    for(const key of ['canopy','reeds','pools'])tile[key]=forest[key]*(1-w)+fen[key]*w;
    tiles.push(tile);
  }
  return tiles;
}
export function plan(text){
  const data=survey(text),zones={},links=[],review=[];
  const {grid,surface,interior}=schema;
  for(const [i,id] of surface.entries()){
    const box=data.boxes.get(id);
    const offset=i?grid*Math.floor((zones[surface[i-1]].bounds[2]-box[5]-schema.surfaceGaps[i-1])/grid):0;
    const bounds=box.map((x,k)=>k%3===2?x+offset:x);
    requireValue([0,2,3,5].every(k=>Math.abs(bounds[k])<=8192),'Outside Horizon extent');
    zones[id]={space:'surface',origin:[0,0,offset],bounds};
  }
  // Interiors are distinct coordinate spaces. Each threshold has its own
  // transform, allowing the two ends of the underpass to be far apart.
  for(const id of interior)zones[id]={space:id,origin:[0,0,0],bounds:data.boxes.get(id)};
  for(const spec of schema.links){
    const {from,to,kind}=spec;
    const a=zones[from],b=zones[to],key=from+'-'+to;
    const variants=candidates(data,from,to),best=variants[0];
    const item={...spec,bidirectional:true,candidates:variants};
    if(best){
      item.entry=plus(best.a,a.origin);item.exit=plus(best.b,b.origin);
      item.delta=item.exit.map((v,i)=>v-item.entry[i]);
    }
    if(kind==='surface'){
      const left=Math.max(a.bounds[0],b.bounds[0])+96,right=Math.min(a.bounds[3],b.bounds[3])-96;
      requireValue(right>=left,'No common land strip for '+key);
      const trail=spec.existing?null:findTrail(data.approaches,zones,left,right);
      if(trail){
        [item.entry,item.exit]=trail;
        item.delta=item.exit.map((v,i)=>v-item.entry[i]);
        item.source='ai-fringe';
      }
      const mid=item.entry?(item.entry[0]+item.exit[0])/2:(left+right)/2;
      const center=Math.min(right,Math.max(left,mid));
      const top=a.bounds[2],bottom=b.bounds[5];
      item.gap=top-bottom;
      if(!spec.existing){
        // No invented walkable endpoint. A gap without a stock portal is
        // delimited by edge survey lines for the subsequent terrain pass.
        item.sampleEdges=[[center,top],[center,bottom]];
        if(item.entry&&Math.abs(item.entry[1]-item.exit[1])*1.5<=.22*item.gap)
          item.tiles=corridor(top,bottom,center,item.entry[1],item.exit[1],links.length+1);
        else review.push(key+' needs terrain heights');
        review.push(key+' verify edge clearance and grade');
      }else item.biomes=schema.biomes.map(b=>b.id);
    }else{
      if(!best||best.type!=='door')review.push(key+' needs door anchors');
      else review.push(key+' verify facing and floor clearance');
    }
    links.push(item);
  }
  return {version:schema.version,units:'m',zones,links,review};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const [source,destination]=process.argv.slice(2);
  if(!source||!destination)throw Error('Expected survey.csv and a new output.json');
  const result=plan(readFileSync(source,'utf8'));
  writeFileSync(destination,JSON.stringify(result,null,2)+'\n',{flag:'wx'});
  console.log(result.links.length,'links,',result.review.length,'items for terrain survey');
}
