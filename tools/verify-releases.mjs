import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
import {owners} from './verify-owners.mjs';

// Fixed Yanov test, not a generic claim that all file readers or animation
// objects have to be short-lived in every project.
const groups=new Map([
  ['CFileReader::CFileReader','fileBuffers'],
  ['CObjectAnimator::LoadMotions','motions'],
  ['COMotion::Load','envelopes'],
  ['CEnvelope::Load_2','keys'],
  ['CUIInventoryItem::InitFromXml','inventory']
]);

export function releaseReport(csv,tsv,cycles){
  assert(cycles>=3,'Need a warm-up, a preceding world and a final world');
  const report=owners(csv,cycles);
  const [header,...lines]=tsv.trimEnd().split(/\r?\n/);
  assert.equal(header,'module\toffset\tsymbol\tfile\tline');
  const symbols=new Map();
  for(const line of lines){
    const fields=line.split('\t');
    const [module,offset,symbol]=fields;
    const id=module.toLowerCase()+'+'+offset;
    assert(fields.length===5&&symbol&&!symbols.has(id),'Invalid or duplicate symbol');
    symbols.set(id,symbol);
  }
  const remaining=Object.fromEntries([...groups.values()].map(k=>[k,{blocks:0,bytes:0}]));
  remaining.drawTables={blocks:0,bytes:0};
  remaining.compilerTemps={blocks:0,bytes:0};
  for(const row of report.sites){
    const id=row.module.toLowerCase()+'+'+row.offset;
    const symbol=symbols.get(id);
    assert(symbol,'Missing local symbol '+id);
    symbols.delete(id);
    const table=/xr_fixed_map<.*R_dsgraph::map(?:Normal|Matrix)/.test(symbol);
    const compiler=/returns<adopt_dx10sampler>|proxy_functor_void_caller<adopt_compiler /.test(symbol);
    const group=table?'drawTables':compiler?'compilerTemps':groups.get(symbol);
    if(!group)continue;
    for(const [world,usage] of Object.entries(row.history)){
      if(+world===cycles)continue;
      remaining[group].blocks+=usage.blocks;
      remaining[group].bytes+=usage.bytes;
    }
  }
  assert(!symbols.size,'Symbol file does not match the allocation report');
  return {cycles,sites:report.sites.length,remaining};
}
export function checkReleases(report){
  for(const [name,usage] of Object.entries(report.remaining))
    assert.equal(usage.blocks,0,'Older Yanov sessions still hold '+name);
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const report=releaseReport(readFileSync(process.argv[2],'latin1'),readFileSync(process.argv[3],'latin1'),Number(process.argv[4]));
  console.log(JSON.stringify(report));
  checkReleases(report);
}
