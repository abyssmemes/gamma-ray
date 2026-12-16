import assert from 'node:assert/strict';

const zero='0000000000000000';
const hex=/^[\da-f]{16}$/;
const digest=n=>n.toString(16).padStart(16,'0');
function add(h,v){
  const x=BigInt(v);
  for(const part of [x&0xffffffffn,x>>32n])
    h=BigInt.asUintN(64,(h^part)*1099511628211n);
  return h;
}
export function fingerprint(objects){
  const start=14695981039346656037n;
  let ids=start,parents=start,positions=start,graph=start,goals=start,presence=start;
  let humans=0,online=0,links=0;
  for(const key of [...objects.keys()].sort()){
    const r=objects.get(key);
    const id=BigInt('0x'+key),parent=BigInt('0x'+r.owner);
    ids=add(add(ids,id),BigInt('0x'+r.section));
    parents=add(add(parents,id),parent);
    positions=add(positions,id);
    if(parent){
      assert(objects.has(r.owner),'Missing item owner');
      ++links;
      positions=add(positions,parent);
    }else{
      for(const v of [r.x,r.y,r.z])positions=add(positions,v>>>0);
      graph=add(add(add(graph,id),r.graph),r.node);
    }
    if(r.kind==='human'){++humans;goals=add(add(goals,id),r.goal);}
    presence=add(add(presence,id),r.online);
    online+=r.online;
  }
  return {objects:objects.size,links,humans,online,identities:digest(ids),ownership:digest(parents),
    positions:digest(positions),graph:digest(graph),goals:digest(goals),presence:digest(presence)};
}
export function decodeObjects(csv,world,targets){
  const [header,...lines]=csv.trimEnd().split(/\r?\n/);
  assert.equal(header,'frame,id,kind,owner,section,x,y,z,graph,node,goal,online');
  const objects=new Map(),snapshots=new Map();
  let cursor=0,prior='';
  for(let frame=0;frame<world.length;frame++){
    prior='';
    while(cursor<lines.length&&lines[cursor].startsWith(frame+',')){
      const fields=lines[cursor++].split(',');
      const [,id,kind,owner,section]=fields;
      assert(hex.test(id)&&id!==zero&&id>prior,'Duplicate or out-of-order ID');
      prior=id;
      if(kind==='removed'){
        assert(fields.length===3&&objects.delete(id),'Unknown removal');
        continue;
      }
      assert(fields.length===12&&hex.test(owner)&&/^[\da-f]{8}$/.test(section)&&['actor','human','other'].includes(kind));
      const [x,y,z,graph,node,goal,online]=fields.slice(5).map((s,i)=>{
        assert(/^-?\d+$/.test(s)&&Number.isSafeInteger(+s));
        assert(i<3?(+s>=-2147483648&&+s<=2147483647):(+s>=0&&+s<=4294967295));
        return +s;
      });
      assert(online<=1);
      objects.set(id,{kind,owner,section,x,y,z,graph,node,goal,online});
    }
    assert.equal(objects.size,world[frame].objects,'Wrong number of objects at frame '+frame);
    if(targets.has(frame)){
      const sums=fingerprint(objects);
      for(const [key,value] of Object.entries(sums))
        assert.equal(value,world[frame][key],'Mismatched '+key+' at frame '+frame);
      snapshots.set(frame,new Map(objects));
    }
  }
  assert.equal(cursor,lines.length,'Unmatched object rows');
  return snapshots;
}
const columns={identities:['section'],ownership:['owner'],positions:['x','y','z','owner'],
  graph:['graph','node'],goals:['kind','goal'],presence:['online']};
export function differences(left,right,category){
  const ids=new Set([...left.keys(),...right.keys()]);
  const fields=columns[category];
  assert(fields);
  let count=0;
  const examples=[];
  const kinds={actor:0,human:0,other:0};
  for(const id of ids){
    const a=left.get(id),b=right.get(id);
    if(a&&b&&fields.every(key=>a[key]===b[key]))continue;
    ++count;
    ++kinds[(a??b).kind];
    const pick=row=>row?Object.fromEntries(fields.map(k=>[k,row[k]])):null;
    if(examples.length<5)examples.push({id,kind:(a??b).kind,section:(a??b).section,expected:pick(a),actual:pick(b)});
  }
  return {count,kinds,examples};
}
export function explain(left,right,drift){
  const categories=Object.keys(columns).filter(k=>drift[k]);
  const targets=new Set([0,left.world.length-1,...categories.map(k=>drift[k].first)]);
  const a=decodeObjects(left.csv,left.world,targets);
  const b=decodeObjects(right.csv,right.world,targets);
  return Object.fromEntries(categories.map(key=>{
    const frame=drift[key].first;
    const result=differences(a.get(frame),b.get(frame),key);
    assert(result.count>0,'Digest difference without changed records');
    return [key,{frame,...result}];
  }));
}
