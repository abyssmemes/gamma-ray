// Stream the actual standalone executable, including its event-timed stereo mix.
// No desktop recording, system volume changes or background music.
import {spawn,execFileSync} from 'node:child_process';
import {join,resolve,dirname} from 'node:path';
import {statSync,existsSync,mkdirSync,mkdtempSync,unlinkSync,rmdirSync} from 'node:fs';
import {once} from 'node:events';
import {pipeline} from 'node:stream/promises';
const [folder,file,resolution='1080',option]=process.argv.slice(2);
const h=Number(resolution),w=h*16/9,scout=option==='--scout',water=option==='--water'||option==='--neon';
if(!folder||!file||![720,810,900,1080,1440].includes(h)||(option&&!scout&&!water))throw Error('node tools/record-demo.mjs <folder> <output.mp4|sheet.jpg> [height] [--scout|--water|--neon]');
const root=resolve(folder),dest=resolve(file);
const exe=join(root,existsSync(join(root,'Vault.exe'))?'Vault.exe':'Marsh.exe');
const ffmpeg=resolve(process.env.GAMMA_FFMPEG||'.build/media/node_modules/@ffmpeg-installer/win32-x64/ffmpeg.exe');
if(water&&!existsSync(join(root,'Vault.exe')))throw Error('The water take requires Vault.exe');
const fps=water?60:24,seconds=option==='--neon'?28:water?8:180,frames=scout?180:seconds*fps;
for(const p of [ffmpeg,exe,join(root,'marsh.sfx')])if(!existsSync(p))throw Error('Missing '+p);
if(existsSync(dest))throw Error('Output already exists: '+dest);
mkdirSync(dirname(dest),{recursive:true});
const work=scout?'':mkdtempSync(resolve('.build/capture-'));
const temporary=join(work,'image.mp4'),pcm=join(work,'sound.pcm');
const dxr=process.env.GAMMA_DXR==='1'?{GAMMA_BACKEND:'dx12',GAMMA_CAPTURE_DXR_REQUIRED:'1'}:{};
const options=scout?['-vf',"select='not(mod(n+1,10))',scale=512:288,tile=3x6",'-frames:v','1','-q:v','2',dest]:
  ['-an','-c:v','libx264','-threads','6','-preset','veryfast','-crf','16','-pix_fmt','yuv420p',temporary];
const encoder=spawn(ffmpeg,['-loglevel','error','-n','-f','rawvideo','-pixel_format','rgba','-video_size',w+'x'+h,
   '-framerate',String(fps),'-i','pipe:0',...options],{stdio:['pipe','ignore','inherit'],windowsHide:true});
const renderer=spawn(exe,['--record',option||'--showcase','--'+h+'p'],{cwd:root,env:{...process.env,...dxr,GAMMA_CAPTURE_PCM:pcm},stdio:['ignore','pipe','inherit'],windowsHide:true});
const interval=water?2:30;
let next=interval;
renderer.stdout.on('data',()=>{
  if(renderer.stdout.bytesRead>=w*h*4*frames*next/seconds){
    console.log(next+' / '+seconds+' s');next+=interval;
  }
});
try{
  const [[a],[b]]=await Promise.all([once(renderer,'close'),once(encoder,'close'),pipeline(renderer.stdout,encoder.stdin).catch(e=>{
    // Node on Windows can report close immediately after the last pipe write.
    if(e.code!=='ERR_STREAM_PREMATURE_CLOSE'||renderer.stdout.bytesRead!==frames*w*h*4)throw e;
  })]);
  if(a||b||renderer.stdout.bytesRead!==frames*w*h*4)throw Error('Incomplete take '+a+' / '+b+' / '+renderer.stdout.bytesRead);
}finally{
  if(renderer.exitCode===null)renderer.kill();
  if(encoder.exitCode===null)encoder.kill();
}
if(!scout){
  if(statSync(pcm).size!==24000*4*seconds)throw Error('Wrong audio duration');
  execFileSync(ffmpeg,['-v','error','-n','-i',temporary,'-f','s16le','-ar','24000','-ac','2','-i',pcm,
    '-c:v','copy','-c:a','aac','-ar','48000','-b:a','192k','-movflags','+faststart',dest],{windowsHide:true});
  unlinkSync(temporary);unlinkSync(pcm);rmdirSync(work);
}
console.log(dest);
