import assert from 'node:assert/strict';
import {readFileSync,writeFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

export function owners(csv,cycles){
  assert(Number.isInteger(cycles)&&cycles>=2&&cycles<=30);
  const [header,...lines]=csv.trim().split(/\r?\n/);
  assert.equal(header,'world,module,offset,bytes,blocks');
  const groups=new Map(),classes=new Set(),worlds=new Map();
  for(const line of lines){
    const fields=line.split(',');
    assert.equal(fields.length,5);
    const module=fields[1];
    assert(/^(?:unknown|[\w .-]+\.(?:dll|exe))$/i.test(module),'Invalid module');
    const [world,offset,size,count]=[0,2,3,4].map(i=>{
      assert(/^\d+$/.test(fields[i])&&Number.isSafeInteger(+fields[i]));
      return +fields[i];
    });
    assert(world>=2&&world<=cycles&&count>0&&size>0&&offset<=0xffffffff);
    assert.equal(offset===0,module==='unknown');
    const bytes=size*count;
    assert(Number.isSafeInteger(bytes));
    const id=module.toLowerCase()+'+'+offset;
    const key=[world,id,size].join('/');
    assert(!classes.has(key),'Duplicate allocation class');
    classes.add(key);
    const entry=groups.get(id)??{module,offset,blocks:0,bytes:0,history:{}};
    const total=worlds.get(world)??{world,blocks:0,bytes:0};
    entry.history[world]??={blocks:0,bytes:0};
    for(const out of [entry,entry.history[world],total]){
      out.blocks+=count;
      out.bytes+=bytes;
      assert(Number.isSafeInteger(out.bytes)&&Number.isSafeInteger(out.blocks));
    }
    groups.set(id,entry);
    worlds.set(world,total);
  }
  assert(worlds.has(cycles),'Missing final cohort');
  const sites=[...groups.values()].sort((a,b)=>b.bytes-a.bytes||b.blocks-a.blocks);
  const repeated=sites.filter(site=>Object.keys(site.history).length>=3&&site.history[cycles-1]&&site.history[cycles-2]);
  return {cycles,worlds:[...worlds.values()].sort((a,b)=>a.world-b.world),sites,
    repeated:repeated.map(({module,offset,bytes,blocks})=>({module,offset,bytes,blocks}))};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const report=owners(readFileSync(process.argv[2],'latin1'),Number(process.argv[3]));
  writeFileSync(process.argv[4],JSON.stringify(report,null,2)+'\n');
  console.log(JSON.stringify({worlds:report.worlds,sites:report.sites.length,repeated:report.repeated.slice(0,5)}));
}
