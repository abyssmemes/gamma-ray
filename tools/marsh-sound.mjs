// Build the offline CC0 effects bank. No runtime codec, network or music.
import {execFileSync} from 'node:child_process';
import {writeFileSync} from 'node:fs';
import {join} from 'node:path';

const [, ,dir,decoder='ffmpeg']=process.argv;
if(!dir)throw Error('Expected folder containing HQ MP3s listed in examples/marsh-audio/SOURCES.md');
const rate=24000,parts=[Buffer.from('GSF1')];
let current,source;
function clip(name,start,duration,loop=false){
  if(name!==current){
    const pcm=execFileSync(decoder,['-loglevel','error','-i',join(dir,name+'.mp3'),'-ac','1','-ar',String(rate),
      '-af','highpass=f='+(name==='thunder'||name==='roll'?28:65),'-f','f32le','-'],{maxBuffer:20000000});
    current=name;
    source=new Float32Array(pcm.buffer,pcm.byteOffset,pcm.length/4);
  }
  const begin=Math.round(start*rate),length=Math.round(duration*rate);
  const blend=loop?Math.round(Math.min(1,duration*.15)*rate):0;
  const x=source.slice(begin,begin+length);
  if(x.length!==length)throw Error('Short clip '+name);
  for(let i=0;i<blend;i++){
    const angle=i*Math.PI/(2*blend);
    x[i]=x[length-blend+i]*Math.cos(angle)+x[i]*Math.sin(angle);
  }
  const count=length-blend;
  let rms=0,peak=0;
  for(let i=0;i<count;i++){
    if(!loop)x[i]*=Math.min(1,i/72,(count-1-i)/Math.min(3600,count*.17));
    rms+=x[i]*x[i];peak=Math.max(peak,Math.abs(x[i]));
  }
  if(!peak)throw Error('Silent clip '+name);
  const gain=Math.min(.85/peak,(loop?.099:.16)/Math.sqrt(rms/count));
  const data=Buffer.alloc(4+count*2);
  data.writeUInt32LE(count);
  for(let i=0;i<count;i++)data.writeInt16LE(Math.round(32767*x[i]*gain),4+i*2);
  parts.push(data);
}
clip('canopy',23,24,true);
clip('drizzle',2,24,true);
clip('nightRain',5,21,true);
clip('lake',8,19,true);
clip('night',5,24,true);
clip('grass',4,11,true);
clip('crow',0,.63);
clip('drip',0,.45);
clip('monster',0,3.1);
clip('thunder',2.65,13);
clip('roll',1.75,14);
clip('brush',0,.37);
for(const t of [1.78,2.49,3.12,8.81])clip('wood',t,.409);
for(const t of [1.04,2.98,5.98,9.72])clip('dirt',t,.44);
for(const t of [.91,2.59,6.68,10.71])clip('mud',t,.50);
writeFileSync('examples/marsh-audio/marsh.sfx',Buffer.concat(parts));
