// Local projects only. The SDK talks to the engine's game filesystem.
import {spawnSync} from 'node:child_process';
import {resolve} from 'node:path';
export function nature(names){
  const exe=resolve('.build/axr/OutputDirectory/Binaries/Release/AdvancedXRay.exe');
  const input='|'+names.join('|')+'|';
  if(input.length>4000)throw Error('Nature request too large');
  const r=spawnSync(exe,['-gamma_smoke','-gamma_nature'],{
    cwd:resolve('.build/cop'),input,windowsHide:true,timeout:12000,maxBuffer:64*1024*1024
  });
  if(r.error)throw r.error;
  if(r.status!==0)throw Error('Classic CoP nature filesystem unavailable, code '+r.status);
  const result=new Map(),b=r.stdout;
  for(let i=0;i<b.length;){
    const n=b.readUInt32LE(i);i+=4;
    const name=b.toString('ascii',i,i+n);i+=n;
    const len=b.readUInt32LE(i);i+=4;
    if(i+len>b.length)throw Error('Truncated response');
    result.set(name,b.subarray(i,i+len));i+=len;
  }
  const shaders=result.get('shaders')?.toString('latin1',4).split('\0');
  const trees=[],parts=result.get('trees');
  if(parts)for(let i=0;i<parts.length;i+=36){
    const [id,material,vb,first,vertices,ib,start,indices,window]=Array.from({length:9},(_,j)=>parts.readUInt32LE(i+j*4));
    trees.push({id,shader:shaders[material],vb,first,vertices,ib,start,indices,window});
  }
  return {result,trees};
}

// Only the DXT1 landscape assets used by this profile are requested.
export function decodeBC1(bytes){
  if(!bytes||bytes.toString('ascii',0,4)!=='DDS '||bytes.toString('ascii',84,88)!=='DXT1')
    throw Error('Expected a local DXT1 landscape texture');
  const h=bytes.readUInt32LE(12),w=bytes.readUInt32LE(16);
  if([w,h].some(v=>v<4||v>2048||(v&(v-1)))||bytes.length<128+w*h/2)throw Error('Invalid BC1 size');
  const data=Buffer.alloc(w*h*4);
  function unpack(s){
    return [Math.round((s>>11)*255/31),Math.round(((s>>5)&63)*255/63),Math.round((s&31)*255/31),255];
  }
  let offset=128;
  for(let y=0;y<h;y+=4)for(let x=0;x<w;x+=4){
    const a=bytes.readUInt16LE(offset),b=bytes.readUInt16LE(offset+2);
    const left=unpack(a),right=unpack(b);
    const mix=t=>left.map((c,i)=>Math.round(c*(1-t)+right[i]*t));
    const colours=[left,right,mix(a>b?1/3:.5),a>b?mix(2/3):[0,0,0,0]];
    let indices=bytes.readUInt32LE(offset+4);
    for(let i=0;i<16;i++){
      data.set(colours[indices&3],4*((y+(i>>2))*w+x+(i&3)));
      indices>>>=2;
    }
    offset+=8;
  }
  return {w,h,channels:4,data};
}
function ranges(data){
  const windows=[];
  for(let i=0,offset=4;i<data.readUInt32LE(0);i++){
    const count=data.readUInt32LE(offset+16);
    if(!count||offset+20+count*8>data.length)throw Error('Invalid Zaton progressive mesh');
    windows.push([data.readUInt32LE(offset+20),3*data.readUInt16LE(offset+24)]);
    offset+=20+count*8;
  }
  return windows;
}
export function wetlandResources(){
  const wanted={
    'cop/sedge.obj':[7222,7223],'cop/small.obj':[8249],
    'cop/dry.obj':[7337,7338],'cop/tall.obj':[7393,7394],'cop/thorn.obj':[7458,7459]
  };
  const catalog=nature(['catalog']).trees;
  const parts=Object.values(wanted).flat().map(id=>{
    const t=catalog.find(s=>s.id===id);
    if(!t?.shader.startsWith('flora\\')||!t.shader.includes('/trees\\'))throw Error('Expected classic Zaton flora '+id);
    return t;
  });
  const substitutes={timber:'wood\\wood_old.dds',bark:'trees\\trees_bark_sux_mox.dds',birch:'trees\\trees_bark_a_02.dds'};
  const diffuse=t=>t.shader.split('/')[1]+'.dds';
  const {result}=nature(['trees',...parts.map(t=>'tree'+t.id),...new Set([...parts.map(diffuse),...Object.values(substitutes)])]);
  const windows=ranges(result.get('windows'));
  const meshes=new Map(),images=new Map();
  for(const [name,b] of result)if(name.endsWith('.dds'))images.set('cop:'+name,decodeBC1(b));
  function vertices(t){
    const vb=result.get('vb'+t.id),ib=result.get('ib'+t.id),decl=result.get('decl'+t.id);
    if(vb.length!==32*t.vertices||decl[4]!==2||decl[34]!==24||decl[36]!==7)throw Error('Unsupported foliage vertex declaration');
    const [start,count]=t.window===0xffffffff?[0,t.indices]:windows[t.window];
    if(start+count>t.indices||count%3)throw Error('Invalid foliage window');
    const leaf=t.shader.includes('leaf_wave');
    const tree=wanted['cop/dry.obj'].includes(t.id)||wanted['cop/tall.obj'].includes(t.id);
    const material={color:leaf?[.85,.77,.55]:[.72,.71,.65],ks:0,ns:0,Pr:leaf?.71:.9,canopy:tree,
      maps:{map_Kd:'cop:'+diffuse(t)},cutout:leaf,wind:leaf,maxDimension:leaf?512:undefined};
    const points=Array.from({length:t.vertices},(_,i)=>{
      const k=i*32;
      const p=[vb.readFloatLE(k),vb.readFloatLE(k+4),-vb.readFloatLE(k+8)];
      const n=[vb[k+14]/127.5-1,vb[k+13]/127.5-1,1-vb[k+12]/127.5];
      const uv=[(vb.readInt16LE(k+24)+vb[k+19]/255)/2048,1-(vb.readInt16LE(k+26)+vb[k+23]/255)/2048];
      return {p,n,uv,material};
    });
    return Array.from({length:count},(_,i)=>{
      const v=points[ib.readUInt16LE((start+i)*2)];
      if(!v)throw Error('Invalid Zaton flora index');
      return v;
    });
  }
  for(const [name,ids] of Object.entries(wanted))meshes.set(name,ids.flatMap(id=>vertices(parts.find(t=>t.id===id))));
  return {meshes,images,substitutes};
}
