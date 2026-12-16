import assert from 'node:assert/strict';
import {readFileSync,writeFileSync} from 'node:fs';
import {join} from 'node:path';
import {pathToFileURL} from 'node:url';
import {owners} from './verify-owners.mjs';

const site=(module,offset)=>module.toLowerCase()+'+'+offset;
function count(value){
  assert(/^\d+$/.test(value)&&Number.isSafeInteger(+value),'Invalid stack counter');
  return +value;
}

export function callers(allocations,stacks,cycles,symbolText,extraSize=0){
  assert(Number.isInteger(extraSize)&&extraSize>=0&&extraSize<65536,'Invalid extra block size');
  const selected=bytes=>bytes>=65536||bytes===extraSize;
  owners(allocations,cycles);
  const remaining=new Map();
  const key=(world,module,offset,size)=>[world,site(module,offset),size].join('/');
  for(const line of allocations.trim().split(/\r?\n/).slice(1)){
    const [world,module,offset,bytes,blocks]=line.split(',');
    if(selected(+bytes))remaining.set(key(world,module,offset,bytes),+blocks);
  }
  const symbols=new Map();
  if(symbolText!==undefined){
    const [header,...lines]=symbolText.trimEnd().split(/\r?\n/);
    assert.equal(header,'module\toffset\tsymbol\tfile\tline');
    for(const row of lines){
      const [module,offset,name,file,line]=row.split('\t');
      const id=site(module,count(offset));
      assert(name&&!symbols.has(id),'Missing or duplicate symbol');
      symbols.set(id,{name,file,line:count(line)});
    }
  }
  const [header,...rows]=stacks.trim().split(/\r?\n/);
  assert.equal(header,'group,module,offset,frame,world,bytes,blocks');
  const groups=[],seen=new Set();
  for(const row of rows){
    const fields=row.split(',');
    assert.equal(fields.length,7);
    const module=fields[1];
    const [group,offset,frame,world,bytes,blocks]=[0,2,3,4,5,6].map(i=>count(fields[i]));
    assert(/^(?:unknown|[\w .-]+\.(?:dll|exe))$/i.test(module));
    assert.equal(offset===0,module==='unknown');
    assert(offset<=0xffffffff&&frame<12&&bytes&&selected(bytes)&&blocks&&Number.isSafeInteger(bytes*blocks));
    if(!frame){
      assert.equal(group,groups.length+1,'Repeated or skipped stack group');
      const k=key(world,module,offset,bytes);
      const left=remaining.get(k);
      assert(left>=blocks,'Stack has no matching live allocation');
      if(left===blocks)remaining.delete(k);
      else remaining.set(k,left-blocks);
      groups.push({group,world,bytes,blocks,total:bytes*blocks,frames:[]});
    }
    const item=groups.at(-1);
    assert(item&&item.group===group&&item.world===world&&item.bytes===bytes&&item.blocks===blocks);
    assert.equal(item.frames.length,frame,'Missing stack frame');
    const id=site(module,offset);
    seen.add(id);
    item.frames.push({module,offset,...symbols.get(id)});
  }
  assert.equal(remaining.size,0,'Selected blocks missing from stack report');
  for(const id of symbols.keys())assert(seen.has(id),'Stale symbol file');
  groups.sort((a,b)=>b.total-a.total||a.group-b.group);
  return {cycles,extraSize,sites:seen.size,resolved:symbols.size,groups};
}

export function checkSupplyDescriptors(report){
  // In the Yanov fixture the descriptor is private to spawn_supplies.
  // A frame in another spawn path is not evidence of the same lifetime.
  for(const group of report.groups){
    if(group.bytes&&group.bytes===report.extraSize){
      for(const frame of group.frames.slice(0,3))
        if(frame.module.toLowerCase()==='xrgame.dll')assert(frame.name,'Missing game symbol for selected size');
    }
    const names=group.frames.map(frame=>frame.name??'');
    if(names[0]==='CSE_Abstract::set_name_replace'||names[0]?.endsWith('::server_object'))
      assert(names.length>=3,'Incomplete inventory caller chain');
    if(!names.includes('CLevel::spawn_item')||!names.includes('CInventoryOwner::spawn_supplies'))continue;
    assert(!names.some(name=>name==='CSE_Abstract::set_name_replace'||name.endsWith('::server_object')),
      'Retained temporary inventory descriptor or name in world '+group.world+' ('+group.total+' bytes)');
  }
}

export function checkRainBuffers(report){
  for(const group of report.groups){
    const names=group.frames.map(frame=>frame.name??'');
    const allocated=names.some(name=>name.includes('vector<CEffect_Rain::Item')||
      name.includes('vector<CEffect_Rain::Particle'));
    const owner=names.includes('dxRainRender::Render')||names.includes('CEffect_Rain::p_create');
    assert(!(allocated&&owner),'Retained weather storage from world '+group.world);
  }
}

export function checkIndices(report){
  // An allocation can be attributed to a folded vector implementation. Use
  // all available frames, including those from the most recent world.
  for(const group of report.groups){
    for(const frame of group.frames){
      assert(!/CQuadTree<(?:CCoverPoint|moving_object)>/.test(frame.name??''),
        'Level index retained '+group.total+' bytes from world '+group.world);
    }
  }
}

if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const [root,cycles,...options]=process.argv.slice(2);
  const sizes=options.filter(x=>x.startsWith('--bytes='));
  assert(sizes.length<2,'Duplicate size selection');
  const extraSize=sizes.length?count(sizes[0].slice(8)):0;
  const read=name=>readFileSync(join(root,'gamma-'+name),'latin1');
  const report=callers(read('owners.csv'),read('callers.csv'),Number(cycles),
    options.includes('--symbols')?read('callers.tsv'):undefined,extraSize);
  writeFileSync(join(root,'gamma-callers.json'),JSON.stringify(report,null,2)+'\n');
  if(options.includes('--indices')||options.includes('--supplies')||options.includes('--rain')){
    assert(options.includes('--symbols'),'Lifetime audit requires symbol resolution');
    assert(report.groups.length===0||report.resolved>0,'No stack symbols available');
    if(options.includes('--indices'))checkIndices(report);
    if(options.includes('--supplies'))checkSupplyDescriptors(report);
    if(options.includes('--rain'))checkRainBuffers(report);
  }
  console.log(JSON.stringify({groups:report.groups.length,sites:report.sites,resolved:report.resolved}));
}
