import {readFileSync,readdirSync} from 'node:fs';
import {join,resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';

export function verifyPacks(log,assets,withGuns){
  assert.doesNotMatch(log,/FATAL ERROR|stack trace:|Can't find (motion file|bone)|Can't find texture 'detail\\detail_grnd/);
  const loads=new Set([...log.matchAll(/^Load Texture:.*?gamedata\\(.+\.dds)\r?$/gim)].map(m=>m[1].toLowerCase()));
  const count=folder=>readdirSync(join(assets,folder,'textures'),{recursive:true})
    .filter(f=>loads.has('textures\\'+f.replaceAll('/','\\').toLowerCase())).length;
  const h8=count('h8'),props=count('props/dynamic_replace/gamedata'),nature=count('nature/data/common/gamedata');
  assert(h8>0&&props>0&&nature>0,'No runtime evidence of a local texture set');
  for(const zone of ['jupiter','pripyat','zaton'])
    for(const suffix of ['','_nm'])
      assert(loads.has('levels\\'+zone+'\\level_lods'+suffix+'.dds'),'Wrong LOD atlas for '+zone);
  const exterior=log.match(/Gamma atlas: foliage \d+ \d+ exterior (\d+) (\d+)/);
  for(const i of [0,1]){
    const cut=log.match(new RegExp('Gamma road sector: '+i+' uses (\\d+)'));
    assert(cut&&exterior&&cut[1]===exterior[i+1],'Road sector mismatch');
  }
  const bins=[...log.matchAll(/Gamma visual pack: .*?\\(guns_data_\w+\.db) shared (\d+) private (\d+)/gi)];
  let shared=0,isolated=0;
  if(withGuns){
    assert.equal(new Set(bins.map(b=>b[1])).size,22);
    for(const [,name,n,m] of bins){
      assert(+n + +m>0,name+' empty');
      if(name==='guns_data_hands.db')assert.equal(+n,0);
      shared+=+n;isolated+=+m;
    }
    assert(shared>0&&isolated>0);
  }else assert.equal(bins.length,0);
  return {h8,props,nature,shared,isolated};
}
if(process.argv[1]&&resolve(process.argv[1])===fileURLToPath(import.meta.url))
  console.log(verifyPacks(readFileSync(process.argv[2],'utf8'),fileURLToPath(new URL('../.build/local-packs',import.meta.url)),process.argv.includes('--guns')));
