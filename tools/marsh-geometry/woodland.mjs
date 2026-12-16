// Only for the two pinned Poly Haven glTFs. They are Y-up, have one
// untransformed mesh and store tightly packed, little-endian attributes.
import {readFileSync} from 'node:fs';
import {MeshoptSimplifier as simplify} from 'meshoptimizer';
import {png} from '../materials.mjs';
import {imagePNG} from '../../examples/lookout-materials.mjs';

const root='.build/marsh-cc0/';
await simplify.ready;

function load(id,parts){
  const model=JSON.parse(readFileSync(root+id+'_1k.gltf','utf8'));
  const bytes=readFileSync(root+id+'.bin');
  const read=index=>{
    const a=model.accessors[index],v=model.bufferViews[a.bufferView];
    const Type={5123:Uint16Array,5125:Uint32Array,5126:Float32Array}[a.componentType];
    if(!Type||v.byteStride||a.byteOffset||a.sparse)throw Error('Unexpected layout in '+id);
    return new Type(bytes.buffer,bytes.byteOffset+(v.byteOffset||0),v.byteLength/Type.BYTES_PER_ELEMENT);
  };
  return Object.fromEntries(model.meshes[0].primitives.map(({attributes:a,indices,material})=>{
    const tex=model.materials[material].pbrMetallicRoughness.baseColorTexture;
    const transform=tex.extensions?.KHR_texture_transform;
    const uv=read(a['TEXCOORD_'+(tex.texCoord??0)]);
    if(transform){
      if(transform.rotation||transform.texCoord!==undefined)throw Error('Unexpected UV transform');
      for(let i=0;i<uv.length;i++)uv[i]=uv[i]*transform.scale[i%2]+transform.offset[i%2];
    }
    return [parts[material],{p:read(a.POSITION),n:read(a.NORMAL),uv,f:new Uint32Array(read(indices))}];
  }));
}

// Sample whole connected leaf surfaces for a sparse late-autumn crown.
// Keep the original leaf UV islands, instead of reducing them to loose faces.
function samples({p,f}){
  const parent=Uint32Array.from({length:p.length/3},(_,i)=>i);
  const find=i=>{
    while(i!==parent[i]){parent[i]=parent[parent[i]];i=parent[i];}
    return i;
  };
  for(let i=0;i<f.length;i+=3){
    const a=find(f[i]);
    parent[find(f[i+1])]=a;parent[find(f[i+2])]=a;
  }
  const groups=new Map();
  for(let i=0;i<f.length;i+=3){
    const k=find(f[i]);
    if((Math.imul(k,2654435761)>>>0)%41)continue;
    if(!groups.has(k))groups.set(k,[]);
    groups.get(k).push(f[i],f[i+1],f[i+2]);
  }
  return [...groups.values()];
}

function reduce({p,uv,f},triangles){
  return simplify.simplifyWithAttributes(f,p,3,uv,2,[.012,.012],null,
    triangles*3,1,['Permissive','Prune'])[0];
}

// Reattach retained leaves to the reduced crown. Discard any whose parent
// twig has disappeared too far away. A leaf cluster gets one rigid offset.
function attach(groups,leaves,branches,indices,target){
  const anchors=[...new Set(indices)],p=leaves.p,b=branches.p;
  const offsets=new Map(),faces=[];
  for(const group of groups){
    const a=3*group[0];
    let best=.12**2,hit=-1;
    for(const vertex of anchors){
      const j=3*vertex;
      const d=(p[a]-b[j])**2+(p[a+1]-b[j+1])**2+(p[a+2]-b[j+2])**2;
      if(d<best){best=d;hit=j;}
    }
    if(hit===-1)continue;
    const delta=[0,1,2].map(k=>b[hit+k]-p[a+k]);
    for(const i of group)offsets.set(i,delta);
    faces.push(...group);
    if(faces.length>=3*target)break;
  }
  if(!faces.length)throw Error('Empty tree crown');
  return {faces,offsets};
}

function exportTree(write,name,parts,scale){
  const lines=['mtllib wetland.mtl'];
  let vertices=0;
  for(const [key,{p,n,uv},faces,offsets] of parts){
    lines.push('usemtl '+key);
    const remap=new Map();
    let written=0;
    function emit(i){
      if(!remap.has(i)){
        const d=offsets?.get(i)||[0,0,0];
        lines.push('v '+scale.map((s,k)=>(p[i*3+k]+d[k])*s).join(' '),
          'vn '+scale.map((s,k)=>n[i*3+k]/s).join(' '),'vt '+uv[i*2]+' '+(1-uv[i*2+1]));
        remap.set(i,++vertices);
      }
      const j=remap.get(i);
      return j+'/'+j+'/'+j;
    }
    for(let i=0;i<faces.length;i+=3){
      const a=2*faces[i],b=2*faces[i+1],c=2*faces[i+2];
      if(Math.abs((uv[b]-uv[a])*(uv[c+1]-uv[a+1])-(uv[c]-uv[a])*(uv[b+1]-uv[a+1]))<=1e-10)continue;
      lines.push('f '+[emit(a/2),emit(b/2),emit(c/2)].join(' '));
      written++;
    }
    if(written<faces.length/3*.9)throw Error('Missing UV coverage in '+name+' '+key);
  }
  write(name+'.obj',lines.join('\n'));
}

function textures(write,key,path,leaves){
  const base=png(path+'_diff_1k.png'),normal=png(path+'_nor_gl_1k.png');
  if(leaves){
    const mask=png(path+'_alpha_1k.png');
    if(base.channels!==4||mask.w!==base.w||mask.h!==base.h)throw Error('Invalid leaf atlas');
    for(let i=0;i<base.w*base.h;i++)base.data[4*i+3]=mask.data[i*mask.channels];
  }
  for(let i=2;i<normal.data.length;i+=normal.channels)normal.data[i]=Math.max(normal.data[i],128);
  for(const [suffix,img] of [['',base],['-n',normal]])
    write(key+suffix+'.png',imagePNG(img.w,img.h,img.channels,img.data));
}

export function woodland(write,materials){
  for(const [id,key,parts,scale,branch] of [
    ['tree_small_02','small',['Branch','Leaf','Trunk'],[1.66,2.37,1.66],'_branch'],
    ['island_tree_01','island',['Trunk','Leaf','Branch'],[1.42,2.19,1.42],'_branches']
  ]){
    const tree=load(id,parts),groups=samples(tree.Leaf);
    for(const [part,suffix] of [['Trunk',''],['Branch',branch],['Leaf','_leaves']]){
      textures(write,key+part,root+id+suffix,part==='Leaf');
      materials[key+part]=part==='Leaf'?[.92,.49,.16]:[.65,.60,.52];
    }
    for(const [tier,trunk,branchCount,leafCount] of [[0,4400,8100,2800],[1,1800,4300,2050],[2,820,2380,1240]]){
      const limbs=reduce(tree.Branch,branchCount);
      const {faces,offsets}=attach(groups,tree.Leaf,tree.Branch,limbs,leafCount);
      exportTree(write,key+'-'+tier,[
        [key+'Trunk',tree.Trunk,reduce(tree.Trunk,trunk)],
        [key+'Branch',tree.Branch,limbs],
        [key+'Leaf',tree.Leaf,faces,offsets]
      ],scale);
    }
  }
}
