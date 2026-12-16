// A controlled two-storey receiver for the real Horizon DX11 path.
import {mkdirSync,mkdtempSync,writeFileSync,readFileSync,copyFileSync} from 'node:fs';
import {join,resolve} from 'node:path';
import {packScene} from './pack-scene.mjs';
import {bakeProbes} from './pack-probes.mjs';

const base=resolve('.build/marsh-demo');
const dir=mkdtempSync(join(base,'light-'));
for(const d of ['terrain','scenes'])mkdirSync(join(dir,d));
copyFileSync('out/Gamma-Ray-Marsh/Marsh.exe',join(dir,'Marsh.exe'));
copyFileSync('out/Gamma-Ray-Marsh/terrain/basin.grh',join(dir,'terrain/basin.grh'));
const write=(name,data)=>writeFileSync(join(dir,name),data);
const obj=['mtllib gallery.mtl'];
write('gallery.mtl',['newmtl plaster','Kd .46 .46 .46','Pr .93','newmtl rail','Kd .14 .10 .07',
  'Pr .62','newmtl timber','Kd .35 .21 .1','Pr .69','newmtl soil','Kd .19 .13 .07','Pr .97',
  'newmtl road','Kd .18 .18 .18','Pr .82','newmtl steel','Kd .53 .53 .53','Pr .4','Pm .95','newmtl trim','Kd .52 .23 .06','Pr .71'].join('\n'));
function box(x0,y0,z0,x1,y1,z1,mat='plaster'){
  obj.push('usemtl '+mat);
  for(const z of [z0,z1])for(const y of [y0,y1])for(const x of [x0,x1])obj.push('v '+[x,y,-z].join(' '));
  for(const face of [[0,1,3,2],[4,6,7,5],[0,4,5,1],[2,3,7,6],[0,2,6,4],[1,5,7,3]])
    obj.push('f '+face.map(i=>i-8).join(' '));
}
box(-10,0,-8,10,.2,14);
box(-4,3.2,-7,4,3.4,0);
box(-4,.2,-7,4,3.2,-6.85);
for(const x of [-4,3.85])box(x,.2,-7,x+.15,3.2,0);
// Small window, full-height door and a solid partition below the upper deck.
for(const [x0,x1] of [[-4,-3],[-2.15,-.76],[.76,4]])box(x0,.2,-.14,x1,3.2,0);
box(-3,.2,-.14,-2.15,1.25,0);
box(-3,2.24,-.14,-2.15,3.2,0);
box(-.76,2.68,-.14,.76,3.2,0);
box(-3.1,1.17,-.24,-2.05,1.25,.07,'trim');
box(-4,.2,-5.9,-3.94,2.9,-1,'trim');
// A constant-height worktop continues through the window to the exterior.
// Its surface sees sky through the opening, unlike the floor under the sill.
box(-2.96,1.28,-5.8,-2.18,1.32,2.2);
for(const z of [-5.7,-2,.17,2])box(-2.83,.2,z,-2.75,1.28,z+.08,'rail');
for(let i=0;i<16;i++)box(1.6,.2,i*.36,3.65,3.4-i*.2,(i+1)*.36);
for(const x of [1.6,3.6])for(let i=0;i<=16;i+=4)
  box(x,3.4-i*.2,i*.36,x+.055,4.42-i*.2,i*.36+.055,'rail');
box(-5,.42,1,-1.25,.53,1.1,'rail');
for(const [i,key] of ['timber','soil','road','steel'].entries())
  box(-4+2*i,.2,8,-2+2*i,.26,10,key);
// Thin square beam over a single matte receiver and a contact post.
box(-5,.2,4,-4.9,2.25,4.1,'rail');
box(-5,2.14,4,-1.25,2.25,4.1,'rail');
box(-1.35,.2,4,-1.25,2.25,4.1,'rail');
write('gallery.obj',obj.join('\n'));
obj.length=1;
box(-.36,0,-.08,.36,1.95,.08,'rail');
write('panel.obj',obj.join('\n'));
obj.length=1;
// Stationary reference body with a segmented right arm and blended elbow.
for(const x of [-.63,-.42])box(x,0,-.08,x+.14,.8,.08,'rail');
box(-.68,.79,-.11,-.22,1.43,.11,'trim');
box(-.56,1.43,-.10,-.34,1.72,.10,'rail');
box(-.81,.72,-.06,-.68,1.41,.06,'rail');
box(-.27,.86,-.06,.06,.92,.06,'rail');
for(const [a,b] of [[.92,.99],[.99,1.47],[1.47,1.62]])box(-.065,a,-.065,.065,b,.065,'rail');
write('arm.obj',obj.join('\n'));
write('scene.json',JSON.stringify({version:3,objects:[
  {mesh:'gallery.obj',position:[-74,0,-780],proxy:false},
  {mesh:'panel.obj',position:[-70.65,.2,-784],proxy:false},
  {mesh:'arm.obj',position:[-72,.2,-783],proxy:false}
]}));
const file=join(dir,'scenes/marsh.grm');
packScene(join(dir,'scene.json'),file);
bakeProbes(file,[-11,-1,-99],[4,3,4]);
const profile=readFileSync('out/Gamma-Ray-Marsh/environment.grw');
const values={Azimuth:0,Elevation:55,Intensity:170,Ambient:115,Cloud:0,CloudShade:0,BandLight:0,
  Haze:0,Mist:0,BeamPower:0,SkyPower:0,DayMinutes:0,FrontSeconds:0,Speed:0,
  Dust:0,Pollen:0,Rain:0,Drizzle:0,Leaves:0,Wet:0,LampPower:0,Bounce:100};
const schema=readFileSync('engine/GammaWeather.inc','utf8').trim().split(/\r?\n/);
schema.forEach((line,i)=>{
  const key=line.split('(')[1].split(',')[0];
  if(Object.hasOwn(values,key))profile.writeInt32LE(values[key],4+i*4);
});
write('environment.grw',profile);
console.log(dir);
