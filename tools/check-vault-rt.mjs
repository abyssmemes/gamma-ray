// Compare linear pipeline variants after tonemapping. Only keep the selected
// uncompressed RGBA frames, never measure differences in an encoded movie.
import {spawn} from 'node:child_process';
import {once} from 'node:events';
import {mkdirSync,writeFileSync} from 'node:fs';
import {resolve} from 'node:path';
const cwd=resolve('out/Gamma-Ray-Vault'),out=resolve('.build/vault/transport');
mkdirSync(out,{recursive:true});
const bytes=1440*810*4;
const shots=[9,40,46,56,63,71,79,95,110];
async function take(mask){
  const renderer=spawn(resolve(cwd,'Vault.exe'),['--record','--scout','--810p'],{
    cwd,env:{...process.env,GAMMA_BACKEND:'dx12',GAMMA_DXR:'1',GAMMA_CAPTURE_DXR_REQUIRED:'1',
      GAMMA_RT_FEATURES:String(mask)},stdio:['ignore','pipe','inherit'],windowsHide:true});
  const done=once(renderer,'close');
  let frame=0,offset=0;
  const frames=new Map(shots.map(i=>[i,Buffer.allocUnsafe(bytes)]));
  for await(const chunk of renderer.stdout){
    for(let start=0;start<chunk.length;){
      const n=Math.min(chunk.length-start,bytes-offset);
      frames.get(frame)?.set(chunk.subarray(start,start+n),offset);
      start+=n;offset+=n;
      if(offset===bytes){offset=0;frame++;}
    }
  }
  if((await done)[0]!==0||frame!==180||offset)throw Error('Incorrect DXR capture for mask '+mask);
  return frames;
}
const baseline=await take(7);
for(const i of shots)writeFileSync(resolve(out,'full-'+i+'.rgba'),baseline.get(i));
const report={};
for(const [bit,name] of [[1,'reflection'],[2,'gi'],[4,'volume']]){
  const without=await take(7^bit);
  let peak=0;
  report[name]={};
  for(const i of shots){
    const a=baseline.get(i),b=without.get(i);
    let changed=0;
    for(let p=0;p<bytes;p+=4){
      const d=Math.max(Math.abs(a[p]-b[p]),Math.abs(a[p+1]-b[p+1]),Math.abs(a[p+2]-b[p+2]));
      if(d>=3)changed++;
    }
    report[name][i]=changed;
    if(changed>peak){
      peak=changed;
      writeFileSync(resolve(out,'without-'+name+'.rgba'),b);
      writeFileSync(resolve(out,'with-'+name+'.rgba'),a);
    }
  }
  console.log(name,report[name]);
  if(peak<500)throw Error('No visible contribution from '+name);
}
writeFileSync(resolve(out,'differences.json'),JSON.stringify(report,null,2)+'\n');
