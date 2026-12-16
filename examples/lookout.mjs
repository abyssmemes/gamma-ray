// Original geometry for the Horizon static streaming example. All dimensions in metres.
import {mkdtempSync,writeFileSync,mkdirSync} from 'node:fs';
import {join,resolve} from 'node:path';
import {packScene} from '../tools/pack-scene.mjs';
import {finish} from './lookout-materials.mjs';

const base=resolve('.build/horizon');
mkdirSync(base,{recursive:true});
const dir=mkdtempSync(join(base,'lookout-'));
const write=(name,value)=>writeFileSync(join(dir,name),value,{flag:'wx'});
const materials={
  slate:[.19,.22,.23],timber:[.24,.118,.06],iron:[.075,.087,.09],cedar:[.56,.235,.086],
  roof:[.55,.085,.04],glass:[.085,.21,.26],ivory:[.89,.79,.54],lamp:[1,.68,.25]
};
const finishes={
  slate:finish(write,'masonry',512,'stone'),
  timber:finish(write,'larch',1024,'wood'),
  roof:finish(write,'enamel',512,'roof'),
  glass:'Pm 0.48\nPr 0.08',
  iron:'Pm 0.9\nPr 0.36',
  lamp:'Ke 2 0.77 0.26'
};
write('station.mtl',Object.entries(materials).map(([name,rgb])=>{
  if(['timber','slate','roof'].includes(name))rgb=[1,1,1];
  return 'newmtl '+name+'\nKd '+rgb.join(' ')+'\n'+(finishes[name]??'Pr 0.68');
}).join('\n'));
function tower(proxy,cabin=false){
  const lines=['mtllib station.mtl'];
  let v=0,t=0;
  function solid(material,points,faces){
    lines.push('usemtl '+material);
    for(const p of points)lines.push('v '+p.map(x=>+x.toFixed(4)).join(' '));
    for(const face of faces){
      const [p,q,r]=face.map(i=>points[i]);
      const a=q.map((x,i)=>x-p[i]),b=r.map((x,i)=>x-p[i]);
      const axes=[[0,1],[2,1],[0,2]];
      const area=([i,j])=>Math.abs(a[i]*b[j]-a[j]*b[i]);
      const [s,h]=axes.sort((i,j)=>area(j)-area(i))[0];
      const tile=material==='timber'?3:4;
      for(const i of face)lines.push('vt '+points[i][s]/tile+' '+points[i][h]/tile);
      lines.push('f '+face.map(i=>(v+1+i)+'/'+(++t)).join(' '));
    }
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
  if(cabin){
    box('slate',0,-.6,0,8,4,5.8);
    box('timber',0,3.05,0,7.85,3.4,5.6);
    for(const side of [-1,1]){
      box('roof',0,5.6,side*1.7,8.95,.18,3.92,-side*.49,1);
      box('ivory',0,4.69,side*3.4,9,.19,.15);
      solid('timber',[[side*3.925,4.72,-3.18],[side*3.925,4.72,3.18],[side*3.925,6.45,0]],[[0,1,2]]);
    }
    box('iron',0,6.54,0,9,.19,.24);
    box('slate',2.3,6.53,-.84,.76,2.9,.8);
    box('iron',2.3,8,-.84,1,.21,1.03);
    if(!proxy){
      for(const x of [-2.5,-.54,1.47]){
        box('ivory',x,3.32,2.84,1.36,1.68,.15);
        box('glass',x,3.32,2.95,1.18,1.52,.08);
        box('ivory',x,3.32,3,.061,1.54,.07);
        box('ivory',x,3.59,3,1.2,.06,.065);
        box('cedar',x,2.42,2.94,1.56,.12,.36);
      }
      box('cedar',3.03,2.65,2.87,1.15,2.5,.17);
      box('iron',3.03,4.2,3.04,.4,.36,.3);
      box('lamp',3.03,4.15,3.2,.25,.21,.14);
      for(const x of [-3.88,3.88])box('cedar',x,3.09,2.8,.21,3.44,.24);
      for(let i=0;i<7;i++)box('slate',3.03,1.32-.195*i,3.1+.3*i,1.76,.2,.34);
    }
    return lines.join('\n');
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
write('cabin.obj',tower(false,true));write('cabin-far.obj',tower(true,true));
objects.push({mesh:'cabin.obj',proxy:'cabin-far.obj',position:[-81,75.6,-765],yaw:-19});
const village=process.argv.includes('--village');
if(village){
  // Repeated cabins without artist proxies exercise automated distance groups.
  const sites=[
    [-109,59.7,-706],[-118,54.8,-685],[-114,51.7,-654],[-128,44.6,-638],[-142,38.5,-617],
    [-101,56.3,-648],[-92,55.4,-619],[-84,59.5,-631],[-48,72.9,-690],[-69,64.2,-655],
    [-74,59.7,-621],[-160,24.1,-560],[-110,44,-590],[-126,33,-560],[-95,21.5,-450],
    [-443,7.9,-244],[-560,46.9,-202],[-600,66.5,-165],[-627,83.1,-141],[-848,127.8,-278],
    [-920,142.8,-318],[210,121.2,-370],[90,42.7,-265],[100,117.1,-552],[125,131.9,-651],
    [133,147.6,-712],[84,118.4,-677],[195,194,-767],[16,108.9,-832],[-27,93,-871],
    [-109,70.2,-948],[96,107,-1300],[-86,26.6,-1380],[-166,46.2,-1110],[410,349.4,-1100],
    [-120,111.2,490],[477,36.9,140],[583,181,-152],
  ];
  sites.forEach((position,i)=>objects.push({mesh:'cabin.obj',position,yaw:i*39,scale:.9+(i%4)*.08}));
}
write('scene.json',JSON.stringify({version:village?3:2,objects},null,2));
const file=join(dir,village?'village.grm':'materials.grm');
packScene(join(dir,'scene.json'),file);
console.log(file);
