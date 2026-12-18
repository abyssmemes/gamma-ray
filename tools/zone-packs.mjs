// Build a private asset overlay. No installers, executable add-ons, scripts,
// replacement engine libraries, music or spawn tables enter the runtime.
import {readdirSync,statSync,existsSync,readFileSync,openSync,readSync,closeSync,writeFileSync,mkdirSync,copyFileSync,linkSync,renameSync} from 'node:fs';
import {join,dirname,resolve,extname} from 'node:path';
import {fileURLToPath} from 'node:url';
import {compile} from './zone-build.mjs';
const root=fileURLToPath(new URL('../',import.meta.url));
const base=join(root,'.build/local-packs');
const zones=['zaton','jupiter','pripyat'];
function walk(path,fn,prefix=''){
  for(const file of readdirSync(path,{withFileTypes:true})){
    const source=join(path,file.name),rel=prefix+file.name;
    if(file.isSymbolicLink()||file.name.includes(':'))throw Error('Unsupported entry '+source);
    if(file.isDirectory())walk(source,fn,rel+'/');
    else if(file.isFile())fn(rel,source);
  }
}
export function surveyWithTerrain(text,read){
  for(const zone of zones){
    const header=read(zone);
    const bounds=Array.from({length:6},(_,i)=>header.readFloatLE(12+4*i));
    if(header.readUInt32LE()!==4||!bounds.every(Number.isFinite)||bounds[1]>=bounds[4])throw Error('Bad terrain '+zone);
    const line=new RegExp('^bounds,'+zone+',[^\\r\\n]+','m');
    const old=text.match(line)?.[0].split(',').slice(2).map(Number);
    if(!old||[0,2,3,5].some(i=>Math.abs(old[i]-bounds[i])>.01))throw Error('Resurvey horizontal layout for '+zone);
    text=text.replace(line,'bounds,'+zone+','+bounds.map(v=>v.toFixed(6)).join(','));
  }
  compile(text);return text;
}
function build(){
  const pack=join(base,'nature/data'),common=join(pack,'common/gamedata');
  const inputs=new Map,totals={},conflicts=[];
  const runtime=join(base,'profile');
  if(existsSync(runtime))throw Error('Profile already prepared. Keep it or rename the local profile before rebuilding.');
  function mount(label,dir,filter,prefix=''){
    walk(dir,(rel,path)=>{
      if(!filter.test(rel))return;
      const dest=prefix+rel,key=dest.toLowerCase();
      if(inputs.has(key))conflicts.push({dest,old:inputs.get(key).label,label});
      inputs.set(key,{dest,path,label});
      totals[label]=(totals[label]||0)+1;
    });
  }
  const media=/^(meshes|textures)\/.+\.(ogf|omf|dds|thm|seq)$/i;
  mount('AXR',join(root,'Advanced-X-Ray/Game/CallOfPripyat/gamedata'),/./);
  mount('nature',common,/^(levels\/[^/]+\/(?:level\.(?:cform|geomx?|hom|env_mod|fog_vol|ltx|ps_static|wallmarks)|build\.lights|.+\.(?:dds|ogf))|textures\/.+\.(?:dds|thm)|shaders\.xr)$/i);
  for(const z of zones){
    mount('autumn',join(pack,'level_variations',z,'autumn'),/^(level|.+\.dds)$/i,'levels/'+z+'/');
    mount('grass',join(pack,'grass_height/100',z),/^level\.details$/i,'levels/'+z+'/');
    for(const file of ['level','level_lods.dds','level_lods_nm.dds','level.cform','level.geom','level.geomx','level.details']){
      if(!inputs.has('levels/'+z+'/'+file))throw Error('Missing '+z+' '+file);
    }
  }
  mount('ground',join(pack,'detail_grnd'),/\.dds$/i,'textures/detail/');
  for(const region of ['pri','jup'])for(const surface of ['grass','earth']){
    const name='textures/detail/detail_grnd_'+surface;
    const dest=name+'_'+region+'_height.dds';
    if(!inputs.has(dest))inputs.set(dest,{...inputs.get(name+'_height.dds'),dest});
  }
  mount('h8',join(base,'h8'),media);
  mount('props',join(base,'props/dynamic_replace/gamedata'),media);
  const objects=[];
  walk(join(base,'sto/URMC'),(rel,path)=>{
    if(extname(rel).toLowerCase()==='.object')objects.push({rel,bytes:statSync(path).size});
  });
  const count=(label,suffix)=>[...inputs.values()].filter(e=>e.label===label&&e.dest.endsWith(suffix)).length;
  if(count('h8','.ogf')!==123||count('props','.ogf')!==26||objects.length!==199||!inputs.has('shaders.xr'))
    throw Error('Incomplete local packs');
  const survey=surveyWithTerrain(readFileSync(join(root,'.build/cop/gamma-regions.csv'),'utf8'),z=>{
    const file=inputs.get('levels/'+z+'/level.cform').path;
    const fd=openSync(file,'r'),h=Buffer.alloc(36);
    try{if(readSync(fd,h)!==36||36+12*h.readUInt32LE(4)+16*h.readUInt32LE(8)!==statSync(file).size)throw Error('Invalid CFORM '+file);}
    finally{closeSync(fd);}
    return h;
  });
  const stage=join(base,'assembling-'+process.pid);
  mkdirSync(stage);
  for(const {dest,path,label} of inputs.values()){
    const out=join(stage,'gamedata',dest);
    mkdirSync(dirname(out),{recursive:true});
    if(label==='AXR')copyFileSync(path,out);
    else linkSync(path,out);
  }
  writeFileSync(join(stage,'gamma-regions.csv'),survey);
  // IX-Ray fs.ltx resolves $objects$ under rawdata. Give the editor
  // independent, editable copies, never links into the downloaded library.
  const sdk=join(root,'.build/ix/rawdata/objects/URMC');
  walk(join(base,'sto/URMC'),(rel,path)=>{
    if(!/\.(object|thm)$/i.test(rel))return;
    const to=join(sdk,rel);
    mkdirSync(dirname(to),{recursive:true});
    if(!existsSync(to))copyFileSync(path,to);
  });
  writeFileSync(join(stage,'sdk-objects.json'),JSON.stringify({root:'../../ix/rawdata/objects/URMC',objects},null,2));
  writeFileSync(join(stage,'manifest.json'),JSON.stringify({totals,conflicts,objects:objects.length},null,2));
  renameSync(stage,runtime);
  console.log({totals,conflicts:conflicts.length,objects:objects.length});
}
if(process.argv[1]&&resolve(process.argv[1])===fileURLToPath(import.meta.url))build();
