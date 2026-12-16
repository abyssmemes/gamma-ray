// Public CC0 distribution files. Only these pinned, self-contained models are read.
import {readFileSync,existsSync,writeFileSync} from 'node:fs';
import {join} from 'node:path';
import {createHash} from 'node:crypto';
import {execFileSync} from 'node:child_process';

const models={
  typha:['cattail-reeds-clump','64643ea827f82a3129b960f16852ae140f2c956af7c7bb27e3226719d207f5fe'],
  betula:['autumn-yellow-birch-tree','477a515d42d8c47c8030b6be239e2c80efc76ddaa598c7f24abb089d7335bd7b']
};
export function readModel(file){
  const b=readFileSync(file);
  const size=b.readUInt32LE(12);
  if(b.toString('ascii',0,4)!=='glTF'||b.readUInt32LE(4)!==2||b.readUInt32LE(8)!==b.length||
     b.toString('ascii',16,20)!=='JSON'||b.toString('ascii',24+size,27+size)!=='BIN')throw Error('Expected a GLB 2.0 file');
  const g=JSON.parse(b.toString('utf8',20,20+size)),bin=b.subarray(28+size);
  const part=g.meshes[0].primitives[0],a=part.attributes;
  const [position,normals,uv,indices]=[a.POSITION,a.NORMAL,a.TEXCOORD_0,part.indices].map((id,i)=>{
    const spec=g.accessors[id],v=g.bufferViews[spec.bufferView];
    const n=spec.count*[3,3,2,1][i];
    const start=(v.byteOffset??0)+(spec.byteOffset??0);
    if(spec.componentType!==(i===3?5125:5126)||v.byteStride||start+n*4>bin.length)throw Error('Unexpected GLB layout');
    const ArrayType=i===3?Uint32Array:Float32Array;
    return new ArrayType(bin.buffer,bin.byteOffset+start,n);
  });
  const mat=g.materials[part.material];
  function jpeg(index){
    const image=g.images[g.textures[index].source];
    if(image.mimeType!=='image/jpeg')throw Error('Expected embedded JPEG');
    const v=g.bufferViews[image.bufferView];
    return bin.subarray(v.byteOffset,v.byteOffset+v.byteLength);
  }
  return {position,normals,uv,indices,base:jpeg(mat.pbrMetallicRoughness.baseColorTexture.index),
    normal:jpeg(mat.normalTexture.index)};
}

export async function prepareFoliage(root){
  async function cache(name,url,sha){
    const file=join(root,name);
    const matches=b=>createHash('sha256').update(b).digest('hex')===sha;
    if(existsSync(file)&&matches(readFileSync(file)))return file;
    const res=await fetch(url,{headers:{'User-Agent':'GammaRayDemo/1.0 (github.com/abyssmemes/gamma-ray)'},signal:AbortSignal.timeout(45000)});
    if(!res.ok)throw Error(name+' '+res.status);
    const b=Buffer.from(await res.arrayBuffer());
    if(!matches(b))throw Error('Asset changed: '+name);
    writeFileSync(file,b);
    return file;
  }
  for(const [name,[slug,sha]] of Object.entries(models)){
    const path=await cache(name+'.glb','https://mint.gg/free-3d-models/download/'+slug,sha);
    const model=readModel(path);
    writeFileSync(join(root,name+'_diff_1k.jpg'),model.base);
    writeFileSync(join(root,name+'_nor_gl_1k.jpg'),model.normal);
  }
  const commons='https://upload.wikimedia.org/wikipedia/commons/';
  await cache('norrkila.jpg',commons+'e/e5/Birch_trunk_with_bark_in_Norrkila.jpg',
    '63a7135f2d94f5d12e7b4db560a63e3300d129a14ad85d99a32e35573a06a625');
  await cache('silver.jpg',commons+'f/f0/Silver_Birch_Bark.JPG',
    'f3fb78961e21ffafa2f235be015a50d979076b0b648586db76f9c8b4615b5e5b');
  const archive=await cache('leaves.zip','https://ambientcg.com/get?file=LeafSet015_1K-JPG.zip',
    '70fab39c4d25cefcf188e556623e47e9e9267552d0915ce4413891cd72b0e7b8');
  execFileSync('tar.exe',['-xf',archive,'-C',root,...['Color','Opacity','NormalGL'].map(kind=>'LeafSet015_1K-JPG_'+kind+'.jpg')]);
}
