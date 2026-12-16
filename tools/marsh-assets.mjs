// CC0 assets from Poly Haven, pinned to these study versions.
import {mkdirSync,readFileSync,writeFileSync,existsSync} from 'node:fs';
import {join,basename} from 'node:path';
import {createHash} from 'node:crypto';
import {prepareFoliage} from './foliage-assets.mjs';
import {execFileSync} from 'node:child_process';

const files={
  "Models/gltf/1k/tree_small_02/tree_small_02_1k.gltf": "63f42b19687332f7b3a5c8b531734d8e",
  "Models/jpg/1k/tree_small_02/tree_small_02_branch_nor_gl_1k.jpg": "00a3eed0d4d28e7e890d9ec6ac0619af",
  "Models/jpg/1k/tree_small_02/tree_small_02_branch_diff_1k.jpg": "88b531469f5dba2fc44ca85df3776e7c",
  "Models/jpg/1k/tree_small_02/tree_small_02_leaves_nor_gl_1k.jpg": "b06c87e73f54d9654f66d67e9de7aa85",
  "Models/jpg/1k/tree_small_02/tree_small_02_leaves_diff_1k.jpg": "315cbc2cebfb399e649ccd39112c109a",
  "Models/jpg/1k/tree_small_02/tree_small_02_nor_gl_1k.jpg": "115a20da8621cd3e034e9b1bbe574746",
  "Models/jpg/1k/tree_small_02/tree_small_02_diff_1k.jpg": "a7287a3f4e7f0d4577cb949b245f5b14",
  "Models/gltf/8k/tree_small_02/tree_small_02.bin": "7a7019a87e6fe0d7475c0fa2e08d8962",
  "Models/jpg/1k/tree_small_02/tree_small_02_leaves_alpha_1k.jpg": "d36f9fbfa91af8dc1bca0cbafee70070",
  "Models/gltf/1k/island_tree_01/island_tree_01_1k.gltf": "fbc0c570ebd71ea88cedc1f9d5edb835",
  "Models/jpg/1k/island_tree_01/island_tree_01_nor_gl_1k.jpg": "3871f67863453a16b866950202fa2b7f",
  "Models/jpg/1k/island_tree_01/island_tree_01_diff_1k.jpg": "8a67489846657df6b859d97e0b80fcf4",
  "Models/jpg/1k/island_tree_01/island_tree_01_leaves_nor_gl_1k.jpg": "a08ffb98b5ffb7dfa682e05a1639c642",
  "Models/jpg/1k/island_tree_01/island_tree_01_leaves_diff_1k.jpg": "1356cbb5a5dd1318f9f2a01eddbf03e1",
  "Models/jpg/1k/island_tree_01/island_tree_01_branches_nor_gl_1k.jpg": "789084affb01f4a22290a848558f5e12",
  "Models/jpg/1k/island_tree_01/island_tree_01_branches_diff_1k.jpg": "7792907fe2b2b748c129a2384192a579",
  "Models/gltf/8k/island_tree_01/island_tree_01.bin": "8271f2d12c2727bd647ce0c242acdcec",
  "Models/jpg/1k/island_tree_01/island_tree_01_leaves_alpha_1k.jpg": "da7ea0a883265115f2c0f5fbc6101f8d",
  "Models/gltf/1k/fern_02/fern_02_1k.gltf": "cf276874d37bfb73c299504a6b355b77",
  "Models/gltf/8k/fern_02/fern_02.bin": "c061e9255f7d36ae9ce0e92ef3e100b2",
  "Models/jpg/1k/fern_02/fern_02_diff_1k.jpg": "82c18a6cfd5ae91c37c0e078f591181c",
  "Models/jpg/1k/fern_02/fern_02_nor_gl_1k.jpg": "43aed63dff79554f6064627515afd9d7",
  "Models/jpg/1k/fern_02/fern_02_alpha_1k.jpg": "f2f725efc89ed87132c8706ca3ad223e",
  "Models/gltf/1k/dry_branches_medium_01/dry_branches_medium_01_1k.gltf": "bd6d60dff97c59a80d770f94f23b566b",
  "Models/gltf/8k/dry_branches_medium_01/dry_branches_medium_01.bin": "10de852c8bf38e3f3ca5fb1d6c8de9d0",
  "Models/jpg/1k/dry_branches_medium_01/dry_branches_medium_01_diff_1k.jpg": "2b01d9d1613c88496250f64828566f7c",
  "Models/jpg/1k/dry_branches_medium_01/dry_branches_medium_01_nor_gl_1k.jpg": "d374fbbd8c4829310104cce0de7cd826",
  "Models/jpg/1k/tree_stump_01/tree_stump_01_diff_1k.jpg": "c71fe60400276a37b8847048cbec3720",
  "Models/jpg/1k/tree_stump_01/tree_stump_01_nor_gl_1k.jpg": "cc2a3c6e4682a521b15cccc61a416bbf",
  "Models/gltf/1k/tree_stump_01/tree_stump_01_1k.gltf": "fedfc620634a8dbaf6345413b13abe1a",
  "Models/gltf/8k/tree_stump_01/tree_stump_01.bin": "acb292727949126b92e58217fd50fca9",
  "Textures/jpg/1k/bark_willow/bark_willow_diff_1k.jpg": "792d4f8467fe360092eee335ee60b698",
  "Textures/jpg/1k/bark_willow/bark_willow_nor_gl_1k.jpg": "91ffa6e3a1ba8cccb714908ef50122d5",
  "Textures/jpg/1k/forest_floor/forest_floor_diff_1k.jpg": "d67f308e4b8be6a65989e8dc76ec40fe",
  "Textures/jpg/1k/forest_floor/forest_floor_nor_gl_1k.jpg": "7cb480d082527766acdf3b6c8cba50f4",
  "Textures/jpg/1k/rust_coarse_01/rust_coarse_01_diff_1k.jpg": "c2d2facc7184f216d15a8f9957d3aa4c",
  "Textures/jpg/1k/rust_coarse_01/rust_coarse_01_nor_gl_1k.jpg": "77f701cbbf5042f6531e7a5af3a4d171",
  "Textures/jpg/1k/weathered_planks/weathered_planks_diff_1k.jpg": "5d7c9e7088bfa54490ba03ba15b660d8",
  "Textures/jpg/1k/weathered_planks/weathered_planks_nor_gl_1k.jpg": "119541f6b143f21f0a6e9774e9208905"
};
const root='.build/marsh-cc0';
mkdirSync(root,{recursive:true});
for(const [path,hash] of Object.entries(files)){
  const file=join(root,basename(path));
  const valid=bytes=>createHash('md5').update(bytes).digest('hex')===hash;
  if(existsSync(file)&&valid(readFileSync(file)))continue;
  const url='https://dl.polyhaven.org/file/ph-assets/'+path;
  const res=await fetch(url,{
    headers:{'User-Agent':'GammaRayDemo/1.0 (github.com/abyssmemes/gamma-ray)'},signal:AbortSignal.timeout(45000)});
  if(!res.ok)throw Error(path+' '+res.status);
  const bytes=Buffer.from(await res.arrayBuffer());
  if(!valid(bytes))throw Error('Asset changed: '+path);
  writeFileSync(file,bytes);
}
await prepareFoliage(root);
execFileSync('pwsh.exe',['-NoProfile','-Command',`
  $ErrorActionPreference='Stop'
  Add-Type -AssemblyName System.Drawing
  foreach($file in Get-ChildItem -LiteralPath .build/marsh-cc0 -Filter '*.jpg'){
    $pic=[Drawing.Bitmap]::FromFile($file.FullName)
    try{
      $n=if($file.Name -match '^(tree_small_02|island_tree_01|typha|LeafSet|fern_02|dry_branches|forest_floor|rust_coarse|tree_stump)'){512}else{1024}
      $small=[Drawing.Bitmap]::new($pic,$n,$n)
      try{$small.Save([IO.Path]::ChangeExtension($file.FullName,'png'),[Drawing.Imaging.ImageFormat]::Png)}
      finally{$small.Dispose()}
    }
    finally{$pic.Dispose()}
  }`],{stdio:'inherit'});
