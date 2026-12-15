// Design test for stage 6. Unitless authoring weights, not a GPU particle system.
import {pathToFileURL} from 'node:url';
import {readFileSync} from 'node:fs';
import {levels,cuts,gallery as volume} from '../tools/seam.mjs';
const sat=x=>Math.min(1,Math.max(0,x));
function smooth(a,b,x){
  const t=sat((x-a)/(b-a));
  return t*t*(3-2*t);
}

// A covered gallery has weaker indoor dust than a dusty closed room.
// Sky opacity, indoor classification and visibility to light are independent.
export function air({interior=0,shelter=0,dustSource=0,foliage=0,bloom=0,
  rain=0,humidity=0,light=0,transmission=0,wind=[0,0]}={}){
  const weights=[interior,shelter,dustSource,foliage,bloom,rain,humidity,light,transmission];
  if(!weights.every(x=>Number.isFinite(x)&&x>=0&&x<=1)||
     !Array.isArray(wind)||wind.length!==2||!wind.every(Number.isFinite))throw Error('Invalid air input');
  const dust=interior*dustSource*(1-.75*humidity)*(1-rain*(1-shelter));
  const pollen=smooth(.35,.85,foliage)*bloom*(1-interior)*(1-shelter)*(1-smooth(.02,.72,rain));
  const lit=light*transmission;
  return {dust,pollen,dustInLight:dust*lit,pollenInLight:pollen*lit,
    wind:wind.map(x=>x*(1-.94*interior)*(1-.55*shelter))};
}

// Shared GRV1 geometry, artistic falloff inside the two doorways.
export function gallery(s,u,y){
  const under=s>=cuts[0]&&s<cuts.at(-1)&&Math.abs(u)<4.5&&y>=levels[0]&&y<volume.ceiling;
  const room=under&&Math.abs(u)<volume.width?
    smooth(volume.start,volume.start+1,s)*(1-smooth(volume.end-1,volume.end,s))*.65:0;
  return {interior:room,shelter:+under,dustSource:.8,foliage:0,bloom:0};
}

export function sampleRoute(file){
  const [header,...lines]=readFileSync(file,'utf8').trim().split(/\r?\n/);
  const fields=header.split(',');
  const samples=lines.map(line=>{
    const values=line.split(',').map(Number);
    const [s,u,y]=['cameraS','cameraU','cameraY'].map(k=>values[fields.indexOf(k)]);
    if(![s,u,y].every(Number.isFinite))throw Error('Missing camera coordinates');
    const profile=gallery(s,u,y);
    if(profile.interior>0 && values[fields.indexOf('cameraSector')]!==values[fields.indexOf('interior')])
      throw Error('Dust source outside the R4 room');
    return air({...profile,light:.9,transmission:.85,humidity:.35,wind:[1,0]});
  });
  if(!samples.length)throw Error('Empty camera route');
  return {frames:samples.length,peakDust:Math.max(...samples.map(p=>p.dust)),
    peakPollen:Math.max(...samples.map(p=>p.pollen))};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  for(const path of process.argv.slice(2))console.log(path,sampleRoute(path));
}
