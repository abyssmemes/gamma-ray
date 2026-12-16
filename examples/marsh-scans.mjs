import {readFileSync} from 'node:fs';
import {png} from '../tools/materials.mjs';
import {imagePNG} from './lookout-materials.mjs';

// Only the first primitive in each hash-pinned model. Y up, -Z forward like the OBJ loader.
function mesh(root,write,key,id){
  // Each model has tightly packed little-endian attributes.
  const gltf=JSON.parse(readFileSync(root+id+'_1k.gltf','utf8'));
  const buffer=readFileSync(root+id+'.bin');
  const {attributes:a,indices}=gltf.meshes[0].primitives[0];
  const [p,t,n,f]=[a.POSITION,a.TEXCOORD_0,a.NORMAL,indices].map((index,i)=>{
    const {bufferView,componentType}=gltf.accessors[index];
    const {byteOffset=0,byteLength,byteStride}=gltf.bufferViews[bufferView];
    if(componentType!==(i===3?5123:5126)||byteStride)throw Error('Unexpected format of '+id);
    const Type=i===3?Uint16Array:Float32Array;
    return new Type(buffer.buffer,buffer.byteOffset+byteOffset,byteLength/Type.BYTES_PER_ELEMENT);
  });
  const obj=['mtllib wetland.mtl','usemtl '+key];
  for(let i=0;i<p.length/3;++i){
    obj.push('v '+p.slice(i*3,i*3+3).join(' '),'vn '+n.slice(i*3,i*3+3).join(' '),
      'vt '+t[i*2]+' '+(1-t[i*2+1]));
  }
  for(let i=0;i<f.length;i+=3){
    const a=2*f[i],b=2*f[i+1],c=2*f[i+2];
    if(Math.abs((t[b]-t[a])*(t[c+1]-t[a+1])-(t[c]-t[a])*(t[b+1]-t[a+1]))<=1e-10)continue;
    obj.push('f '+[a,b,c].map(k=>Array(3).fill(1+k/2).join('/')).join(' '));
  }
  write(key+'.obj',obj.join('\n'));
}
export function scans(write){
  const root='.build/marsh-cc0/';
  const entries={fernScan:'fern_02',deadwood:'dry_branches_medium_01',betula:'betula',typha:'typha',stump:'tree_stump_01',willowBark:'bark_willow',soil:'forest_floor',oxide:'rust_coarse_01',plank:'weathered_planks'};
  for(const [key,id] of Object.entries(entries)){
    if(['stump','fernScan','deadwood'].includes(key))mesh(root,write,key,id);
    const diffuse=root+id+'_diff_1k.png';
    if(key==='fernScan'){
      const leaves=png(diffuse),mask=png(root+id+'_alpha_1k.png');
      if(leaves.channels!==4||leaves.w!==mask.w||leaves.h!==mask.h)throw Error('Expected RGBA fern');
      for(let i=0;i<leaves.w*leaves.h;i++)leaves.data[i*4+3]=mask.data[i*mask.channels];
      write(key+'.png',imagePNG(leaves.w,leaves.h,4,leaves.data));
    }else write(key+'.png',readFileSync(diffuse));
    const {w,h,channels,data}=png(root+id+'_nor_gl_1k.png');
    for(let i=0;i<data.length;i+=channels){
      // JPEG quantisation can push grazing normals just below the hemisphere.
      data[i+2]=Math.max(data[i+2],128);
    }
    write(key+'-n.png',imagePNG(w,h,channels,data));
  }
  return Object.keys(entries);
}
