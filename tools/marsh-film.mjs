// Capture actual offscreen DX11 frames. The encoder is a local, optional tool.
import {spawn} from 'node:child_process';
import {resolve,join} from 'node:path';
import {existsSync} from 'node:fs';
import {pipeline} from 'node:stream/promises';
import {once} from 'node:events';

if(!process.argv[2])throw Error('node tools/marsh-film.mjs <project> [ffmpeg.exe] [--showcase|--front|--air|--scout|--detail|--bark|--light|--contact|--birch|--cycle|--lantern|--rain|--mist|--water|--reeds|--reeds-raw|--wind|--wind-camera|--wind-motion|--deck|--deck-base|--deck-ao|--deck-transfer|--grove] [--still]');
const root=resolve(process.argv[2]);
const exe=resolve('.build/axr/OutputDirectory/Binaries/Release/AdvancedXRay.exe');
const landing=['-74','1.78','-780','-29','-39','51'];
const poses=new Map([
  ['--showcase',['Showcase']],
  ['--front',['Front']],
  ['--scout',['Scout']],
  ['--deck',['Deck',...landing]],
  ['--deck-base',['DeckBase',...landing]],
  ['--deck-ao',['DeckAO',...landing]],
  ['--deck-transfer',['DeckTransfer',...landing]],
  ['--cycle',['Cycle']],
  ['--mist',['Mist']],
  ['--reeds',['Reeds','-74','1.78','-780','-2','-3','50']],
  ['--reeds-raw',['ReedsRaw','-74','1.78','-780','-2','-3','50']],
  ['--water',['Water','-74','1.78','-780','6','-9','41']],
  ['--grove',['Grove','-74.3','1.78','-780.65','-169','-4','53']],
  ['--rain',['Rain','-74','1.78','-780','-1','-12','43']],
  ['--air',['Air','-74','1.78','-780','-21','-10','33']],
  ['--lantern',['Lantern','-74','1.78','-780','-22','-8','39']],
  ['--birch',['Birch','-72.03','1.78','-779.64','40','-5','53']],
  ['--bark',['Bark','-75.2','1.78','-778.25','-33','5','34']],
  ['--detail',['Foliage','-72.54','1.78','-779.1','39','-4','39']],
  ['--wind',['Wind','-72.54','1.78','-779.1','39','-4','39']],
  ['--wind-motion',['WindMotion','-72.54','1.78','-779.1','39','-4','39']],
  ['--wind-camera',['WindCamera','-72.54','1.78','-779.1','39','-4','39']],
  ['--contact',['Contact','-72.54','1.78','-779.1','39','-4','39']],
  ['--light',['Light','-74','1.78','-780','-21','2','39']]
]);
const args=process.argv.slice(3);
const still=args.includes('--still');
const selected=args.filter(a=>poses.has(a));
if(selected.length>1)throw Error('Choose one camera per take');
if(args.some(a=>a.startsWith('--')&&a!=='--still'&&!poses.has(a)))throw Error('Unknown camera option');
const [name,...pose]=poses.get(selected[0])??['Marsh'];
const view=pose.length?['--view',...pose]:[];
const longTake=name==='Showcase'||name==='Scout'||name==='Front';
const frameCount=name==='Scout'?180:name==='Front'?36*24:longTake?180*24:192;
if(longTake){
  if(still)throw Error('The showcase has its own camera track');
  view.push(selected[0]);
}else if(name==='Air')view.push('--air');
else if(name.startsWith('Deck')||name==='Reeds'||name==='ReedsRaw'||name==='Lantern'||name==='Rain'||name==='Mist'||name==='Grove'||name==='Water'){
  if(still)view.push('--still');
  view.push(name==='Grove'?'--mist':selected[0]);
}else if(name==='Cycle')view.push('--cycle');
else if(['Contact','Wind','WindCamera','WindMotion'].includes(name))view.push(selected[0]);
else if(still)view.push('--still');
else if(name==='Birch')view.push('--orbit');
const ffmpeg=resolve(args.find(a=>!a.startsWith('--'))??'.build/media/node_modules/@ffmpeg-installer/win32-x64/ffmpeg.exe');
const files=['terrain/basin.grh','scenes/marsh.grm','environment.grw'].map(name=>join(root,name));
const dest=join(root,name+(still?'-fixed':'')+'.mp4');
for(const path of [exe,ffmpeg,...files])if(!existsSync(path))throw Error('Missing '+path);
if(existsSync(dest))throw Error('Take already exists: '+dest);
const enc=spawn(ffmpeg,['-v','error','-n','-f','rawvideo','-pixel_format','rgba','-video_size','1440x810',
  '-framerate','24','-i','pipe:0','-an','-c:v','libx264','-threads','5','-preset',longTake?'veryfast':'fast','-crf',longTake?'16':'15',
  '-pix_fmt','yuv420p','-movflags','+faststart',dest],{stdio:['pipe','ignore','inherit'],windowsHide:true});
const renderer=spawn(exe,['-gamma_horizon_film',...files,...view],{cwd:root,stdio:['ignore','pipe','inherit'],windowsHide:true});
if(name==='Showcase'){
  let next=30;
  renderer.stdout.on('data',()=>{
    if(renderer.stdout.bytesRead>=next*24*1440*810*4){
      console.log('Horizon '+next+' / 180 s');next+=30;
    }
  });
}
try{
  const [[a],[b]]=await Promise.all([once(renderer,'close'),once(enc,'close'),pipeline(renderer.stdout,enc.stdin)]);
  if(a||b||renderer.stdout.bytesRead!==1440*810*4*frameCount)throw Error('Incomplete take: '+a+'/'+b);
  console.log(dest);
}finally{
  if(renderer.exitCode===null)renderer.kill();
  if(enc.exitCode===null)enc.kill();
}
