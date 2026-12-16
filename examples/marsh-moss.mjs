import {png} from '../tools/materials.mjs';
import {imagePNG} from './lookout-materials.mjs';

const sat=x=>Math.min(1,Math.max(0,x));
const mix=(a,b,t)=>a+t*(b-a);
const smooth=x=>x*x*(3-2*x);
const ramp=(a,b,x)=>smooth(sat((x-a)/(b-a)));
const byte=x=>Math.round(255*sat(x));
const linear=Array.from({length:256},(_,i)=>i<=10?i/3294.6:((i/255+.055)/1.055)**2.4);
const rgb=x=>byte(x<=.0031308?12.92*x:1.055*x**(1/2.4)-.055);
const crust=[.068,.082,.053];

// A periodic field in bark UVs. The same mask drives all channels and the
// raised cushions. The runtime only samples its usual two packed PBR planes.
function noise(u,v,w,h){
  const a=u*w,b=v*h,x=Math.floor(a),y=Math.floor(b);
  function value(i,j){
    let n=Math.imul((i%w+w)%w,374761393)^Math.imul((j%h+h)%h,668265263);
    n=Math.imul(n^(n>>>13),1274126177);
    return ((n^(n>>>16))>>>0)/4294967296;
  }
  const t=smooth(a-x);
  return mix(mix(value(x,y),value(x+1,y),t),mix(value(x,y+1),value(x+1,y+1),t),smooth(b-y));
}

export function mossBark(source,write){
  const base=png(source+'.png'),normal=png(source+'-n.png');
  const {w,h}=base;
  if(w!==normal.w||h!==normal.h||base.channels<3||normal.channels<3)throw Error('Expected matching RGB bark maps');
  const pixels=w*h,mask=Buffer.alloc(pixels),rough=Buffer.alloc(pixels),ao=Buffer.alloc(pixels);
  const colour=Buffer.alloc(3*pixels),norm=Buffer.alloc(3*pixels),relief=new Float32Array(pixels);
  const at=(x,y)=>(x&(w-1))+(y&(h-1))*w;
  const tone=i=>base.data[base.channels*i+1]/255;
  for(let y=0;y<h;y++)for(let x=0;x<w;x++){
    const i=y*w+x,u=(x+.5)/w,v=(y+.5)/h;
    const mean=.25*(tone(at(x-6,y))+tone(at(x+6,y))+tone(at(x,y-9))+tone(at(x,y+9)));
    const groove=Math.min(.16,Math.max(-.16,mean-tone(i)));
    const s=u+.046*(noise(u,v,7,6)-.5),t=v+.037*(noise(v,u,8,9)-.5);
    const broad=noise(s,t,9,4),patch=noise(s,t,23,11),strand=noise(s,t,71,32);
    const tuft=noise(s,t,157,118),fibre=noise(s,t,381,303);
    const growth=.44*broad+.25*patch+.16*strand+.10*tuft+.05*fibre+.48*groove;
    const moss=ramp(.525,.68,growth);
    const lichen=ramp(.64,.81,.57*noise(s,t,32,29)+.26*tuft+.17*fibre)*(1-moss)*.63;
    // Sharper olive tips over a dark soft bed. Resolve these into mipmaps,
    // so the fine flecks cannot alias into isolated bright dots in the distance.
    const tips=noise(s,t,Math.min(w,887),Math.min(h,701));
    const light=sat(.34*tuft+.19*strand+.27*fibre+.20*tips-.65*groove);
    mask[i]=byte(moss);
    const g=.026+.27*light*light+.068*ramp(.65,.93,tips)*tuft;
    const green=[g*(.72+.24*patch),g,g*(.13+.12*tuft)];
    for(let c=0;c<3;c++){
      const old=linear[base.data[base.channels*i+c]];
      colour[i*3+c]=rgb(mix(mix(old,crust[c]*(.6+light),lichen),green[c],moss));
    }
    relief[i]=moss*(.46+.42*tuft+.30*fibre+.21*tips)+.18*lichen;
    rough[i]=byte(mix(.83+.24*groove,.94+.05*fibre,moss)+.06*lichen);
    ao[i]=byte(1-.72*Math.max(0,groove)-.22*moss*(1-light)-.24*moss*(1-moss));
  }
  for(let y=0;y<h;y++)for(let x=0;x<w;x++){
    const i=y*w+x,k=i*normal.channels;
    const slope=1-.66*mask[i]/255;
    const dx=(normal.data[k]/127.5-1)*slope+1.34*(relief[at(x-1,y)]-relief[at(x+1,y)]);
    const dy=(normal.data[k+1]/127.5-1)*slope+1.34*(relief[at(x,y+1)]-relief[at(x,y-1)]);
    const dz=mix(Math.max(.05,normal.data[k+2]/127.5-1),1,mask[i]/255);
    const scale=.5/Math.hypot(dx,dy,dz);
    norm[i*3]=byte(.5+dx*scale);norm[i*3+1]=byte(.5+dy*scale);norm[i*3+2]=byte(.5+dz*scale);
  }
  for(const [name,data] of [['base',colour],['normal',norm],['rough',rough],['ao',ao],['mask',mask]]){
    write('mossBark-'+name+'.png',imagePNG(w,h,data.length/pixels,data));
  }
  return (u,v)=>mask[at(Math.floor(u*w),Math.floor((1-v)*h))]/255;
}
