import {mkdirSync,copyFileSync,readFileSync,existsSync} from 'node:fs';
import {join,resolve} from 'node:path';

const root=resolve(import.meta.dirname,'../..');
const target=join(root,'godot','branding');
mkdirSync(target,{recursive:true});
for(const name of ['gamma-ray.png','gamma-ray.ico','splash.png']){
  const src=join(root,'branding',name),dest=join(target,name);
  if(!existsSync(dest)||!readFileSync(src).equals(readFileSync(dest))) copyFileSync(src,dest);
}
