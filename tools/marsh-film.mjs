// Capture actual offscreen DX11 frames. The encoder is a local, optional tool.
import {spawn} from 'node:child_process';
import {resolve,join} from 'node:path';
import {existsSync} from 'node:fs';
import {pipeline} from 'node:stream/promises';
import {once} from 'node:events';

if(!process.argv[2])throw Error('node tools/marsh-film.mjs <project> [ffmpeg.exe]');
const root=resolve(process.argv[2]);
const exe=resolve('.build/axr/OutputDirectory/Binaries/Release/AdvancedXRay.exe');
const ffmpeg=resolve(process.argv[3]??'.build/media/node_modules/@ffmpeg-installer/win32-x64/ffmpeg.exe');
const files=['terrain/basin.grh','scenes/marsh.grm','environment.grw'].map(name=>join(root,name));
const dest=join(root,'Marsh.mp4');
for(const path of [exe,ffmpeg,...files])if(!existsSync(path))throw Error('Missing '+path);
if(existsSync(dest))throw Error('Take already exists: '+dest);
const enc=spawn(ffmpeg,['-v','error','-n','-f','rawvideo','-pixel_format','rgba','-video_size','1440x810',
  '-framerate','24','-i','pipe:0','-an','-c:v','libx264','-threads','4','-preset','fast','-crf','15',
  '-pix_fmt','yuv420p','-movflags','+faststart',dest],{stdio:['pipe','ignore','inherit'],windowsHide:true});
const renderer=spawn(exe,['-gamma_horizon_film',...files],{cwd:root,stdio:['ignore','pipe','inherit'],windowsHide:true});
try{
  const [[a],[b]]=await Promise.all([once(renderer,'close'),once(enc,'close'),pipeline(renderer.stdout,enc.stdin)]);
  if(a||b||renderer.stdout.bytesRead!==1440*810*4*192)throw Error('Incomplete take: '+a+'/'+b);
  console.log(dest);
}finally{
  if(renderer.exitCode===null)renderer.kill();
  if(enc.exitCode===null)enc.kill();
}
