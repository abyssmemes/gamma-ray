// Original geometry for the Horizon static streaming example. All dimensions in metres.
import {mkdtempSync,writeFileSync,mkdirSync} from 'node:fs';
import {join,resolve} from 'node:path';
import {packScene} from '../tools/pack-scene.mjs';

const base=resolve('.build/horizon');
mkdirSync(base,{recursive:true});
const dir=mkdtempSync(join(base,'lookout-'));
const write=(name,value)=>writeFileSync(join(dir,name),value,{flag:'wx'});
const materials={
  slate:[.19,.22,.23],timber:[.24,.118,.06],iron:[.075,.087,.09],cedar:[.56,.235,.086],
  roof:[.55,.085,.04],glass:[.085,.21,.26],ivory:[.89,.79,.54],lamp:[1,.68,.25]
};
write('station.mtl',Object.entries(materials).map(([name,rgb])=>{
  const ks=name==='glass'?.72:name==='iron'?.23:.04;
  return 'newmtl '+name+'\nKd '+rgb.join(' ')+'\nKs '+[ks,ks,ks].join(' ')+'\nNs '+(name==='glass'?600:30);
}).join('\n'));
function tower(proxy){
  const lines=['mtllib station.mtl'];
  let v=0;
  function solid(material,points,faces){
    lines.push('usemtl '+material);
    for(const p of points)lines.push('v '+p.map(x=>+x.toFixed(4)).join(' '));
    for(const face of faces)lines.push('f '+face.map(i=>v+1+i).join(' '));
    v+=points.length;
  }
  function box(m,x,y,z,w,h,d,angle=0,axis=0){
    const points=[];
    for(const j of [-1,1])for(const [i,k] of [[-1,-1],[1,-1],[1,1],[-1,1]]){
      let a=i*w/2,b=j*h/2,c=k*d/2;
      const co=Math.cos(angle),si=Math.sin(angle);
      if(axis)[c,b]=[co*c-si*b,si*c+co*b];
      else [a,b]=[co*a-si*b,si*a+co*b];
      points.push([a+x,b+y,c+z]);
    }
    solid(m,points,[[0,1,2,3],[7,6,5,4],[0,4,5,1],[1,5,6,2],[2,6,7,3],[3,7,4,0]]);
  }
  box('slate',0,-1.4,0,6,6,6);
  box('timber',0,5,0,2.6,7.2,2.6);
  for(const x of [-1,1])for(const z of [-1,1]){
    box('timber',x*2.4,5,z*2.4,.42,7.3,.42);
    if(!proxy)box('slate',x*2.4,1.93,z*2.4,.75,.7,.75);
  }
  box('timber',0,8.7,0,8,.52,8);
  box('cedar',0,9.73,0,5.6,1.55,5.6);
  box('glass',0,11.4,0,5.54,1.85,5.54);
  box('ivory',0,12.48,0,6,.32,6);
  box('iron',0,12.7,0,7.5,.15,7.5);
  solid('roof',[[-3.8,12.75,-3.8],[3.8,12.75,-3.8],[3.8,12.75,3.8],[-3.8,12.75,3.8],[0,15.4,0]],
    [[0,1,2,3],[1,0,4],[2,1,4],[3,2,4],[0,3,4]]);
  box('iron',1.85,14,1,.54,3,.54);
  if(!proxy){
    for(const side of [-1,1])for(const axis of [0,1]){
      const rail=(m,u,y,r,w,h,d)=>axis?box(m,side*r,y,u,d,h,w):box(m,u,y,side*r,w,h,d);
      for(const k of [-1,1]){
        if(axis)box('timber',side*2.4,5.27,k*.06,.23,7.7,.27,k*.68,1);
        else box('timber',k*.06,5.27,side*2.4,.27,7.7,.23,k*.68);
      }
      for(const h of [2.5,5.25,8.25])rail('timber',0,h,2.4,5.3,.25,.27);
      for(const h of [9.4,10.08])rail('iron',0,h,3.85,7.9,.095,.095);
      for(let i=-5;i<=5;i++)rail('iron',i*.76,9.53,3.85,.077,1.12,.077);
      for(let i=-3;i<=3;i++)rail('ivory',i*.91,11.37,2.8,.105,1.95,.15);
      for(const h of [10.5,11.89])rail('ivory',0,h,2.8,5.77,.095,.13);
      for(let i=0;i<7;i++)rail('timber',0,9.1+i*.205,2.81,5.65,.022,.04);
      rail('iron',0,8.35,3.76,7.95,.21,.18);
      rail('ivory',0,8.88,3.99,8,.085,.07);
    }
    box('iron',1.85,15.53,1,.73,.19,.73);
    box('iron',0,16.35,0,.09,2.7,.09);
    box('lamp',0,17.73,0,.2,.24,.2);
    for(let i=0;i<4;i++)box('iron',0,16+i*.37,0,1.4-.21*i,.045,.05);
  }
  return lines.join('\n');
}
write('lookout.obj',tower(false));write('silhouette.obj',tower(true));
const objects=[[-56,80.3,-746],[-194,14.55,-544],[360,83.7,-100],[-600,155.8,40],[-72,91.2,1350]]
  .map((position,i)=>({mesh:'lookout.obj',proxy:'silhouette.obj',position,yaw:19+i*34}));
write('scene.json',JSON.stringify({version:1,objects},null,2));
const file=join(dir,'station.grm');
packScene(join(dir,'scene.json'),file);
console.log(file);
