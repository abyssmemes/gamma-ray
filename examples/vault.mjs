// Original waterworks, dimensions in metres. No game data required.
import {mkdirSync,writeFileSync,readFileSync,mkdtempSync,copyFileSync,unlinkSync,rmdirSync} from 'node:fs';
import {resolve,join} from 'node:path';
import {imagePNG} from './lookout-materials.mjs';
import {pack} from '../tools/pack-horizon.mjs';
import {bakeProbes} from '../tools/pack-probes.mjs';
import {packScene} from '../tools/pack-scene.mjs';
import {passage} from './passage.mjs';
const connected=process.argv.includes('--passage');
const dir=resolve(connected?'out/Gamma-Ray-Descent/vault':'out/Gamma-Ray-Vault');
const src=resolve(connected?'.build/descent/model':'.build/vault/model');
for(const d of [src,join(dir,'scenes'),join(dir,'terrain')])mkdirSync(d,{recursive:true});
const write=(name,bytes)=>writeFileSync(join(src,name),bytes);
let seed=38832;
const rand=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
const range=(a,b)=>a+(b-a)*rand(),choose=a=>a[Math.floor(rand()*a.length)];
const {cos,sin,PI,hypot}=Math,tau=2*PI;
const add=(p,d,k=1)=>p.map((x,i)=>x+d[i]*k);
const unit=p=>p.map(x=>x/hypot(...p));
const cross=([x,y,z],[a,b,c])=>[y*c-z*b,z*a-x*c,x*b-y*a];
const byte=x=>Math.min(255,Math.max(0,Math.round(x)));
const objects=[];
const num=x=>+x.toFixed(6);
let lines,last;
function tri(m,a,b,c,uv=[[0,0],[1,0],[1,1]],normal){
  const g=cross(add(b,a,-1),add(c,a,-1));
  if(hypot(...g)<1e-7)return;
  const n=normal||unit(g);
  if(m!==last){lines.push('usemtl '+m);last=m;}
  for(const p of [a,b,c])lines.push('v '+num(p[0])+' '+num(p[1])+' '+num(-p[2]));
  for(const [u,v] of uv)lines.push('vt '+num(u)+' '+num(v));
  const smooth=Array.isArray(n[0]);
  for(const v of smooth?n:[n])lines.push('vn '+num(v[0])+' '+num(v[1])+' '+num(-v[2]));
  lines.push(smooth?'f -3/-3/-3 -2/-2/-2 -1/-1/-1':'f -3/-3/-1 -2/-2/-1 -1/-1/-1');
}
function quad(m,a,b,c,d,u=1,v=1,n){
  tri(m,a,b,c,[[0,0],[u,0],[u,v]],n);
  tri(m,a,c,d,[[0,0],[u,v],[0,v]],n);
}
function box(m,p,w,h,d,angle=0){
  const q=[];
  for(const j of [-1,1])for(const [i,k] of [[-1,-1],[1,-1],[1,1],[-1,1]])
    q.push(add(p,[(w*i*cos(angle)+d*k*sin(angle))*.5,j*h*.5,(d*k*cos(angle)-w*i*sin(angle))*.5]));
  for(const face of [[0,1,2,3],[7,6,5,4],[0,4,5,1],[1,5,6,2],[2,6,7,3],[3,7,4,0]])
    {
    const [a,b,c,d]=face.map(i=>q[i]);
    quad(m,a,b,c,d,hypot(...add(a,b,-1))/2,hypot(...add(c,b,-1))/2);
  }
}
function rod(m,a,b,r,s=r,k=5){
  const d=unit(add(b,a,-1));
  const u=unit(cross(d,Math.abs(d[1])>.9?[1,0,0]:[0,1,0])),v=cross(d,u);
  const edge=t=>add(u.map(x=>x*cos(t)),v,sin(t));
  for(let j=0;j<k;j++){
    const e=edge(tau*j/k),f=edge(tau*(j+1)/k);
    quad(m,add(a,e,r),add(a,f,r),add(b,f,s),add(b,e,s),.34,1,unit(add(e,f)));
  }
}
function mesh(name,fn){
  lines=['mtllib vault.mtl'];last='';
  fn();write(name+'.obj',lines.join('\n'));
  lines=null;
}

function place(name,x=0,y=0,z=0,scale=1,yaw=0){
  objects.push({mesh:name+'.obj',proxy:false,position:[x-74,y,z-780],scale,yaw});
}
function part(name,fn){mesh(name,fn);place(name);}
const lights=[];
function lamp(x,y,z,r,c,p){lights.push([x-74,y,z-780,r,...c,p].map(num).join(' '));}
const cyan=[.042,.54,1],red=[1,.044,.012],tube=[.68,.88,1];
let mtl='';
function material(key,kd,rough=.8,metal=0,ke=[],maps=''){
  mtl+='newmtl '+key+'\nKd '+kd.join(' ')+'\nPr '+rough+'\nPm '+metal+'\n'+
       (ke.length?'Ke '+ke.join(' ')+'\n':'')+maps;
}
function paint(key,coating,colour,roughness,metal){
  const n=512,b=Buffer.alloc(n*n*3),normal=Buffer.alloc(n*n*3),r=Buffer.alloc(n*n);
  const height=new Float32Array(n*n),lut=Float32Array.from({length:n*n},rand);
  function noise(u,v,k){
    const x=u*k,y=v*k,i=x|0,j=y|0;
    const f=x-i,g=y-j,a=f*f*(3-2*f),h=g*g*(3-2*g);
    const ix=i%k,iy=j%k,m=(i+1)%k,l=(j+1)%k;
    return ((1-a)*lut[iy*n+ix]+a*lut[iy*n+m])*(1-h)+((1-a)*lut[l*n+ix]+a*lut[l*n+m])*h;
  }
  for(let y=0;y<n;y++)for(let x=0;x<n;x++){
    const i=y*n+x,u=x/n,v=y/n,t=rand()-.5;
    const mottled=.43*noise(u,v,4)+.25*noise(u,v,9)+.15*noise(u,v,21)+.1*noise(u,v,64)+.07*noise(u,v,130);
    const lichen=.3*noise(v,u,5)+.32*noise(u,v,23)+.2*noise(v,u,100)+.18*noise(u,v,180);
    const edge=Math.min(1-Math.abs((4*u%1)*2-1),1-Math.abs((4*v%1)*2-1));
    let shade=.55+.85*mottled+.55*t+.24*(noise(u,v,90)-.5);
    let peeled=lichen+.33*mottled+.09*t>.765,shape=0,base=colour;
    if(coating==='floor'){
      shape=Math.min(1,Math.max(0,edge*33+.5*t-.24));
      shade*=.38+shape*.64;
      if(mottled<.36)shade*=.53;
    }else if(coating==='steel'){
      if(peeled)base=[122,65,31];
      shape=peeled?-.24:.13;
      shade*=.27+1.31*lichen;
    }else{
      if(peeled)base=[102,91,76];
      const run=noise(u,(v*.1+.17*noise(u,v,4)),56);
      shade*=Math.max(.21,.54+.75*lichen-.57*Math.max(0,run-.5));
      shape=peeled?-.64:.04;
    }
    height[i]=shape+.29*t+.68*mottled+.72*lichen;
    for(let j=0;j<3;j++)b[3*i+j]=byte(base[j]*shade);
    r[i]=byte(255*(roughness+.35*(mottled-.5)+.21*t+.13*peeled));
  }
  for(let y=0;y<n;y++)for(let x=0;x<n;x++){
    const i=y*n+x,scale=coating==='floor'?56:48;
    normal[3*i]=byte(128+scale*(height[y*n+(x+n-1)%n]-height[y*n+(x+1)%n]));
    normal[3*i+1]=byte(128+scale*(height[(y+1)%n*n+x]-height[(y+n-1)%n*n+x]));
    normal[3*i+2]=250;
  }
  write(key+'.png',imagePNG(n,n,3,b));write(key+'-n.png',imagePNG(n,n,3,normal));write(key+'-r.png',imagePNG(n,n,1,r));
  material(key,[.82,.82,.82],1,metal,[],'map_Kd '+key+'.png\nnorm '+key+'-n.png\nmap_Pr '+key+'-r.png\n');
}
paint('plaster','wall',[173,166,140],.79,0);
paint('paint','wall',[77,108,84],.63,0);
paint('floor','floor',[117,116,103],.47,0);
paint('pump','steel',[57,92,87],.48,.44);
paint('rust','steel',[93,74,53],.62,.59);
paint('iron','steel',[67,70,69],.52,.75);
paint('oxide','steel',[148,49,25],.6,.55);
material('joint',[.028,.026,.028],.62,.28);
material('brass',[.52,.28,.058],.37,.64);
material('red',[.8,.12,.04],.35,.1,[6,.22,.048]);
material('tube',[.52,.86,.96],.24,.1,[2.8,4.3,5.3]);
// One radial UV chart for a cap. Tiny dew beads share the normal field
// with radial creases. A separate mask lets only the thin edges transmit.
for(const key of ['cap','stem','gill']){
  const n=512,base=Buffer.alloc(3*n*n),em=Buffer.alloc(3*n*n),normal=Buffer.alloc(3*n*n);
  const z=new Float32Array(n*n),droplet=new Float32Array(n*n);
  for(let k=0;k<390;k++){
    const a=rand()*tau,r=Math.sqrt(rand())*244;
    const cx=256+cos(a)*r,cy=256+sin(a)*r,d=range(.75,4.6);
    for(let y=Math.floor(cy-d);y<cy+d;y++)for(let x=Math.floor(cx-d);x<cx+d;x++){
      const h=1-((x-cx)**2+(y-cy)**2)/(d*d);
      if(h>0)droplet[y*n+x]=Math.sqrt(h);
    }
  }
  for(let y=0;y<n;y++)for(let x=0;x<n;x++){
    const i=y*n+x,u=(x-256)/248,v=(y-256)/248,r=hypot(u,v),a=Math.atan2(v,u);
    const gills=.5+.5*sin(81*a+sin(a*13)+1.8*sin(r*13+a*5));
    const vein=sin(184*a+12*r+sin(20*a))*.5+.5;
    const marbling=.5+.21*sin(16*u+sin(32*v))+.17*cos(21*v+sin(51*u))+.16*rand();
    const bead=droplet[i],edge=Math.min(1,r)**5;
    let value=.031+.114*marbling**2+.63*edge*(.47+.43*gills+.26*vein);
    if(key==='gill')value=.16+.78*gills**3+.12*vein;
    if(key==='stem')value=(.3+.23*sin(56*u+2*v)+.38*marbling)*(.5+.55*(1-v));
    z[i]=.26*marbling+.36*gills*r+.2*vein+bead*3.8;
    const color=[.07,.29,.35];
    for(let j=0;j<3;j++){
      base[3*i+j]=byte(255*(color[j]*marbling+.59*bead));
      em[3*i+j]=byte(255*(value+.41*bead));
    }
  }
  for(let i=0;i<n*n;i++){
    normal[3*i]=byte(128+(z[i]-z[(i+1)%z.length])*42);
    normal[3*i+1]=byte(128+(z[(i+n)%z.length]-z[i])*42);
    normal[3*i+2]=245;
  }
  write(key+'.png',imagePNG(n,n,3,base));write(key+'-e.png',imagePNG(n,n,3,em));write(key+'-n.png',imagePNG(n,n,3,normal));
  material(key,[.36,.51,.75],.27,0,key==='cap'?[.18,1.89,3.21]:key==='gill'?[.086,.73,1.54]:[.026,.126,.19],
    'map_Kd '+key+'.png\nnorm '+key+'-n.png\nmap_Ke '+key+'-e.png\n');
}
material('rim',[.13,.36,.52],.15,.06,[.048,.53,1.24]);
material('rock',[.21,.18,.145],.85);
material('bark',[.094,.062,.038],.46,.05,[],'map_Kd rust.png\nnorm plaster-n.png\n');
material('peat',[.16,.12,.055],.7,0,[],'map_Kd plaster.png\nnorm paint-n.png\n');
material('humus',[.12,.103,.061],.36,0,[],'map_Kd paint.png\nnorm plaster-n.png\n');
material('mycelium',[.39,.47,.32],.31,0,[.005,.016,.014]);
material('neon',[.48,.036,.79],.24,.04,[12.6,.089,16.4],'gr_neon 1\n');
material('pilot',[.013,.54,.66],.21,.05,[.10,5.25,7.35],'gr_neon 1\n');
material('enamel',[.015,.011,.023],.35,.56);
material('copper',[.57,.204,.072],.31,.68);
if(connected){
  const shared=mtl.split(/(?=newmtl )/).filter(s=>/^newmtl (paint|plaster|iron|rust|floor)\n/.test(s))
    .map(s=>s.replace('newmtl ','newmtl lock_')).join('')+
    'newmtl lock_glow\nKd .8 .49 .14\nKe 2.5 1.05 .18\nPr .42\n';
  write('lock.mtl',shared);
  mtl+=shared;
}
write('vault.mtl',mtl);
function ring(m,c,r,a,b,k=20){
  let prev;
  for(let i=0;i<=k;i++){
    const p=add(add(c,a,r*cos(tau*i/k)),b,r*sin(tau*i/k));
    if(prev)rod(m,prev,p,r*.064,r*.064,6);
    prev=p;
  }
}
const X=[1,0,0],Y=[0,1,0],Z=[0,0,1];

function wheel(x,y,z,r){
  ring('oxide',[x,y,z],r,Y,Z);
  for(let i=0;i<5;i++)rod('oxide',[x,y,z],[x,y+r*cos(i*tau/5),z+r*sin(i*tau/5)],r*.052);
  rod('brass',[x-.035,y,z],[x+.04,y,z],r*.17,r*.17,8);
}
function pipe(x,y,z1,z2,r){
  rod('rust',[x,y,z1],[x,y,z2],r,r,18);
  for(let z=z1+.41;z<z2;z+=2.98){
    rod('iron',[x,y,z-.042],[x,y,z+.042],r*1.31,r*1.31,20);
    for(const s of [-1,1]){
      const p=z+s*.041;
      for(let j=0;j<9;j++){
        const q=[x+r*1.15*cos(tau*j/9),y+r*1.15*sin(tau*j/9),p];
        rod('rust',q,add(q,Z,.021*s),.016,.016,6);
      }
    }
  }
}
function cage(x,y,z,sign){
  box('iron',[x+sign*.12,y,z],.12,.4,.24);
  rod('red',[x,y-.12,z],[x,y+.12,z],.102,.102,16);
  for(const a of [-1,1])rod('iron',[x,y+a*.12,z],[x,y+a*.166,z],.129,.112,16);
  for(let i=0;i<9;i++){
    let p=[x+.116*cos(tau*i/9),y,z+.116*sin(tau*i/9)];
    rod('joint',add(p,Y,-.14),add(p,Y,.14),.008);
  }
  ring('iron',[x,y,z],.12,X,Z,12);
}
function wall(side,z,length){
  const x=2.96*side;
  box('paint',[x,.68,z],.32,2.11,length);
  box('plaster',[x,3.1,z],.32,2.73,length);
  box('iron',[x-.153*side,1.72,z],.04,.034,length);
  box('rust',[x-.125*side,.16,z],.14,.12,length);
}
for(const [index,lo,hi] of [[0,0,9],[1,9,20],[2,20,32]]){
  const middle=(lo+hi)/2;
  part('bay'+index,()=>{
    wall(-1,middle,hi-lo);wall(1,middle,hi-lo);
    box('plaster',[0,4.32,middle],5.64,.24,hi-lo);
    box('floor',[0,index===1?-.45:0,middle],5.64,.2,hi-lo);
    if(index===1){
      box('iron',[1.965,-.022,middle],1.67,.165,hi-lo);
      for(let z=9;z<20;z+=.104)box('rust',[1.964,.078,z],1.676,.046,.064);
      for(let z=10;z<20;z+=2.3){
        rod('oxide',[1.16,-.2,z],[1.16,1.07,z],.034,.034,9);
        box('iron',[1.16,.145,z],.15,.07,.18);
      }
      for(const y of [.59,1.06])for(const [a,b] of [[10,14.6],[16.9,19.25]])
        rod('oxide',[1.16,y,a],[1.16,y,b],.034,.034,10);
    }
    for(let z=lo+1.7;z<hi;z+=3.5){
      for(const s of [-1,1]){
        box('paint',[s*2.72,.86,z],.36,1.78,.41);
        box('plaster',[s*2.72,2.96,z],.36,2.42,.41);
        box('plaster',[s*2.6,3.84,z],.71,.63,.47);
        box('iron',[s*2.39,1.34,z],.58,.09,.138);
        rod('iron',[s*2.67,.89,z],[s*2.21,1.34,z],.043);
      }
      box('plaster',[0,4.06,z],5.35,.27,.47);
      box('iron',[-1.26,3.41,z],1.51,.067,.11);
      for(const x of [-1.89,-.63])rod('iron',[x,3.43,z],[x,4,z],.019);
    }
    for(const [x,y,r] of [[-1.65,3.68,.206],[-1.21,3.58,.124],[-.91,3.55,.07],[-2.32,1.54,.117],[-2.32,2.02,.153]])
      pipe(x,y,lo,hi,r);
    for(let k=0;k<7;k++){
      let prev;
      for(let i=0;i<=52;i++){
        const f=i/52,z=lo+(hi-lo)*f;
        const p=[1.2+.109*k+.093*sin(k+19*f),3.84-(.22+.16*sin(k*3.9)+.043*k)*Math.abs(sin(PI*f*3)),z];
        if(i)rod(k===4?'oxide':'joint',prev,p,.017,.017,5);
        prev=p;
      }
    }
    for(let i=0;i<88;i++){
      const pos=[(i%2?1:-1)*range(1.96,2.71),.105,range(lo,hi)];
      const r=range(.02,.142);
      rod(i%3?'rock':'plaster',pos,add(pos,[.15,.67,.17],r),r,r*.53,5);
      box('rock',pos,r,r*.89,r*.89,range(-1,1));
    }
  });
}
part('arches',()=>{
  for(let z of [9,20]){
    for(let s of [-1,1])box('plaster',[s*2.47,1.93,z],.78,4.12,.59);
    box('plaster',[0,3.83,z],4.2,.78,.58);
    for(let k=0;k<24;k++){
      let points=[];
      for(let i of [k,k+1]){
        const a=PI*i/24;
        points.push([cos(a)*2.08,1.64+sin(a)*1.93,z-.32]);
        points.push([cos(a)*2.37,1.64+sin(a)*2.2,z-.32]);
      }
      const [a,b,c,d]=points,back=p=>add(p,Z,.64);
      quad('plaster',a,b,d,c,.21,.22);quad('plaster',back(c),back(d),back(b),back(a),.2,.22);
      quad('paint',a,c,back(c),back(a),.15,.31);
      if(k%3===0)box('rust',b,.08,.08,.12);
      rod('rust',add(a,Z,-.04),add(c,Z,-.04),.047);
    }
  }
  for(let z of connected?[32.24]:[-.24,32.24])box('plaster',[0,2,z],5.77,4.35,.48);
  for(let z of [2.7,14,25.3]){
    box('iron',[0,3.34,z],1.64,.13,.34);
    for(let x of [-.62,.62])rod('joint',[x,3.36,z],[x,4.18,z],.013);
    for(let offs of [-.068,.068])rod('tube',[-.736,3.238,z+offs],[.736,3.238,z+offs],.036,.036,10);
    for(let x=-.74;x<=.76;x+=.117)box('iron',[x,3.181,z],.013,.017,.307);
    for(const s of [-1,1])box('iron',[0,3.193,z+.14*s],1.58,.038,.019);
  }
  cage(2.27,2.59,7.5,1);cage(2.28,2.59,16.65,1);cage(-2.26,2.52,27.4,-1);
  lamp(2.03,2.46,16.65,4.5,red,4.45);lamp(-2.05,2.49,27.4,4.4,red,2.95);
  lamp(.3,3,25.3,6.8,[.38,.82,.75],4.51);
  for(const z of [5.2,11.9,17.2,21.18,28.9])lamp(-1.12,2.91,z,3.65,[.41,.62,.74],.52);
  lamp(.09,.36,30.85,4.22,[1,.081,.018],2.92);
  lamp(-1.52,.42,8.61,3.2,[.15,.49,.65],.96);
  lamp(-.19,2.97,14,4.35,[.37,.57,.69],1.41);
});
mesh('compressor',()=>{
  box('iron',[0,.05,0],1.07,.35,1.42);
  box('pump',[0,.65,0],.94,1.24,1.12);
  rod('rust',[0,1.08,0],[0,3.87,0],.22,.22,18);
  for(let y of [1.84,2.84,3.55])rod('iron',[0,y-.07,0],[0,y+.07,0],.317,.317,20);
  for(let [x,r,len] of [[0,.79,.48],[.48,.873,.123],[.6,.79,.11],[.71,.33,.15],[.86,.178,.11]])
    rod('pump',[x,1.12,0],[x+len,1.12,0],r,r*.96,28);
  for(let i=0;i<19;i++){
    const a=tau*i/19,y=1.12+.816*cos(a),z=.816*sin(a);
    rod('rust',[.61,y,z],[.661,y,z],.036,.036,6);
  }
  rod('iron',[.62,1.12,0],[.722,1.12,0],.75,.01,32);
  wheel(.91,1.12,0,.36);
});
for(const [x,z] of [[-2.15,11.1],[-2.15,14.15],[-2.15,17.45],[-2.3,29.4]])place('compressor',x,0,z);
mesh('fuse',()=>{
  box('pump',[0,0,0],.26,1.29,1.04);
  box('iron',[-.147,0,0],.046,1.18,.93);
  for(let i=-1;i<=1;i++){
    const z=i*.273;
    box('joint',[-.18,.27,z],.05,.211,.216);
    box('plaster',[-.211,.282,z],.024,.136,.172);
    rod('oxide',[-.227,.215,z],[-.227,.34,z+.056*i],.007);
    rod('brass',[-.227,-.056,z],[-.18,-.056,z],.039);
    box('joint',[-.213,-.315,z],.144,.179,.112);
    rod('joint',[0,.625,z],[0,2.68,z],.032);
  }
});
for(const z of [3.2,6.46,13.2,22.6,26.6,28.1])place('fuse',2.565,1.64,z);

function mushroom(p,h,tilt,dir){
  const r=h*range(.33,.68),slope=range(-.23,.22);
  let top,prev=p;
  for(let k=1;k<=5;k++){
    const a=k/5;
    top=add(p,[tilt*a*cos(dir),1,tilt*a*sin(dir)],a*h);
    rod(k===5?'gill':'stem',prev,top,h*(.103-.009*k),h*(.096-.009*k),9);
    prev=top;
  }
  const point=(t,f,y)=>add(top,[cos(t)*f*(1+.092*sin(3*t+h*19)+.043*sin(7*t+h*11)),y+f*(slope*cos(t)+.091*sin(5*t+dir)+.034*sin(11*t)),sin(t)*f],r);
  const rings=[[0,.621],[.17,.611],[.33,.574],[.5,.525],[.68,.416],[.82,.294],[.93,.183],[.982,.079],[1,.014],[.995,-.006],[.953,.013],[.806,.112],[.11,.014]];
  const uv=(a,f)=>[.5+.48*f*cos(a),.5+.48*f*sin(a)];
  const count=h>.48?42:24;
  for(let i=0;i<count;i++){
    let t=i*tau/count,b=(i+1)*tau/count;
    for(let j=1;j<rings.length;j++){
      const q=rings[j-1],v=rings[j],m=j<9?'cap':j===9?'rim':'gill';
      const [A,B,C,D]=[point(t,...q),point(b,...q),point(b,...v),point(t,...v)];
      const [u1,u2,u3,u4]=[uv(t,q[0]),uv(b,q[0]),uv(b,v[0]),uv(t,v[0])];
      const normal=(a,f)=>unit([cos(a)*f*f,Math.sqrt(1-f*f)*.94+.048,sin(a)*f*f]);
      const n=[normal(t,q[0]),normal(b,q[0]),normal(b,v[0]),normal(t,v[0])];
      tri(m,A,B,C,[u1,u2,u3],j<=9?[n[0],n[1],n[2]]:undefined);
      tri(m,A,C,D,[u1,u3,u4],j<=9?[n[0],n[2],n[3]]:undefined);
    }
    rod('rim',point(t,.89,.035),point(t,.1,-.02),.007*r,.017*r,3);
    if(i%5===0)rod('rim',point(t,.976,.005),point(t,.976,-range(.035,.179)),.014*r,.003*r,4);
  }
}
for(let j=0;j<4;j++)mesh('colonies'+j,()=>{
  for(let i=0;i<8;i++){
    const a=tau*i/8,d=i===0?0:range(.19,.47);
    mushroom([cos(a)*d,0,sin(a)*d],i===0?.57:range(.12,.4),range(.16,.69),a);
  }
});
for(const [i,[x,y,z,r]] of [[-2.34,.1,2.6,.53],[-2.2,.1,4.65,1.32],[-2.24,.8,4.55,.66],
  [-2.28,.11,5.88,.64],[-2.34,.1,8.22,1.15],[2.2,.1,8.19,.61],[-1.74,0,10.21,1],
  [-1.64,.03,12.72,.91],[-1.61,.02,15.83,1.17],[-1.49,.03,18.88,.72],
  [2.43,.12,11.87,.53],[2.47,.1,15.99,.92],[2.45,.1,17.45,.54],[-2.22,.1,21.3,.69],
  [-2.22,.11,23.55,1.38],[-2.3,.1,24.46,.72],[2.33,.11,24.6,.67],[2.19,.11,27.76,.72],
  [-1.48,.11,30.79,1.14],[1.82,.11,30.34,.86]].entries()){
  place('colonies'+i%4,x,y,z,r,i*57);
  lamp(x-Math.sign(x)*.13,y+r*.37,z,r*2.34,cyan,.67*r);
}
part('hardware',()=>{
  for(const z of [4.56,23.55])box('rust',[-2.47,.759,z],.543,.083,.879);
  for(const z of [5.68,16.65,28.27]){
    box('joint',[2.781,1.29,z],.095,2.64,1.9);
    box('pump',[2.68,1.31,z],.135,2.45,1.69);
    for(let y of [.43,1.05,1.72,2.27])box('iron',[2.565,y,z],.108,.083,1.36);
    for(let s of [-1,1])box('rust',[2.568,1.26,z+s*.662],.11,2.23,.112);
    rod('rust',[2.34,1.32,z],[2.64,1.32,z],.09);
    wheel(2.332,1.32,z,.304);
  }
  for(let z of [1.3,7.1,12.2,20.8,25.75]){
    rod('rust',[-2.32,.03,z],[-2.32,3.85,z],.094,.094,11);
    rod('rust',[-2.32,1.32,z],[-2.026,1.32,z],.067);
    wheel(-2.026,1.32,z,.218);
  }
  for(let j=0;j<8;j++)box('floor',[0,.18+j*.18,29.15+j*.34],3.1,.185,.345);
  for(let side of [-1,1]){
    const x=side*1.45;
    for(let i=0;i<8;i+=2)rod('rust',[x,.24+.18*i,29.15+i*.34],[x,1.191+.18*i,29.15+i*.34],.029);
    rod('rust',[x,1.19,29.15],[x,2.45,31.53],.043);
  }
  box('iron',[0,2.58,31.91],2.31,2.58,.16);
  for(let s of [-1,1])box('pump',[.524*s,2.64,31.796],1.023,2.33,.137);
  box('red',[0,3.903,31.746],.53,.133,.082);
  lamp(0,3.66,31.48,4.6,red,2.3);
});
// Geometry follows the pipe seams, damp walls and the bases of the colonies.
// The irregular ribbons share their ring vertices and never face the camera.
function cable(m,points,r,end=.2,sides=5){
  let previous,axis;
  for(let i=0;i<points.length;i++){
    const p=points[i],t=i/(points.length-1);
    const along=unit(add(points[Math.min(i+1,points.length-1)],points[Math.max(0,i-1)],-1));
    if(!axis)axis=Math.abs(along[0])>.81?Y:X;
    const v=unit(cross(along,axis));axis=cross(v,along);
    const radius=r*(1+(end-1)*t)*(.93+.07*cos(i*2.4));
    const loop=Array.from({length:sides},(_,j)=>add(add(p,axis,radius*cos(tau*j/sides)),v,radius*sin(tau*j/sides)));
    if(previous)for(let j=0;j<sides;j++){
      const next=(j+1)%sides;
      quad(m,previous[j],previous[next],loop[next],loop[j],.06,.11);
    }
    previous=loop;
  }
}
function lump(m,c,r,n=7){
  const outer=[],top=[];
  for(let i=0;i<n;i++){
    const a=tau*i/n,scale=range(.68,1.19),x=cos(a)*scale*r[0],z=sin(a)*scale*r[2];
    outer.push(add(c,[x,-r[1]*.22,z]));
    top.push(add(c,[x*.76,r[1]*range(.39,1.11),z*.76]));
  }
  const tip=add(c,[r[0]*.14,r[1],r[2]*.16]);
  for(let j=0;j<n;j++){
    let k=(j+1)%n;
    quad(m,outer[j],top[j],top[k],outer[k],.27,.18);
    tri(m,top[j],tip,top[k],[[0,0],[.11,.12],[.22,0]]);
  }
}
for(let j=0;j<3;j++){
  mesh('bed'+j,()=>{
    for(let i=0;i<34;i++){
      const a=range(0,tau),d=range(.05,.63),r=range(.06,.26)*(1.3-d);
      lump(choose(['humus','humus','peat','rust']),[cos(a)*d,.008,sin(a)*d],[r,range(.026,.126),r*.8]);
    }
    for(let i=0;i<25;i++){
      const a=range(0,tau),len=range(.29,.91);
      const stalk=Array.from({length:9},(_,k)=>{
        const t=k/8,b=a+.15*sin(t*9+i);
        return [cos(b)*t*len,.012+.066*(1-t)+.016*sin(i+t*12),sin(b)*t*len];
      });
      cable(i%6===0?'mycelium':'bark',stalk,range(.009,.029),.06);
    }
  });
  mesh('creep'+j,()=>{
    for(let i=0;i<15;i++){
      let z=range(-.65,.65),h=range(1.05,3.98),w=range(.02,.09);
      const main=[];
      for(let l=0;l<=16;l++){
        let t=l/16;
        const p=[.12+.087*cos(t*15+i)+.2*(1-t)**5,h*t,z+.14*sin(t*8+i)+.044*sin(28*t)];
        main.push(p);
        if(l%4===1){
          let d=choose([-1,1]);
          const arm=Array.from({length:6},(_,k)=>add(p,[.071*sin(k+i),k*.073+.058*sin(k*1.9),k*d*.073]));
          cable(i%5===1?'mycelium':'bark',arm,w*.38,.045,4);
        }
      }
      cable(i%3===1?'humus':'bark',main,w,.09);
    }
    for(let i=0;i<35;i++){
      let z=range(-.56,.56),y=range(.12,2.27),r=range(.04,.19);
      lump(choose(['peat','bark','humus']),[.083,y,z],[r*1.35,r*.84,r]);
    }
  });
  mesh('spall'+j,()=>{
    for(let i=0;i<48;i++){
      let r=range(.013,.138);
      lump(choose(['plaster','rock','iron','peat']),[range(-.47,.47),.005,range(-.74,.74)],[r,range(.12,.56)*r,r*.68],5);
    }
  });
}
for(let i=0;i<objects.length;i++){
  const obj=objects[i];
  if(!obj.mesh.startsWith('colonies'))continue;
  const [x,y,z]=obj.position;
  if(y>.5)continue;
  place('bed'+i%3,x+74,y,z+780,obj.scale*1.1,range(0,360));
}
for(const [s,z,r] of [[-1,2.6,.89],[-1,4.45,1.12],[-1,5.42,.81],[1,7.9,.94],[-1,8.23,1.2],
    [1,11.58,.84],[-1,14.8,1.08],[1,18.88,.96],[-1,21.34,1.05],[-1,23.61,1.13],
    [1,24.57,.92],[-1,26.83,1.22],[1,30.28,.93]]){
  place('creep'+Math.floor(rand()*3),2.78*s,.08,z,r,s>0?180:0);
}
for(let i=0;i<35;i++){
  const z=range(.6,31.3),wet=z>9&&z<20;
  const x=wet?2.14:choose([-1,1])*range(1.24,2.45);
  if(z>29&&Math.abs(x)<1.8)continue;
  place('spall'+i%3,x,.102,z,range(.38,1.25),range(0,360));
}
// Hanging insulation and broken service runs interrupt the long, parallel bays.
part('repairs',()=>{
  for(const [z,s,drop] of [[3.8,-1,.63],[8.57,1,1.31],[10.48,-1,.86],[15.92,1,.94],[19.3,-1,1.36],[24.91,1,1.03],[28.32,-1,.7]]){
    for(let i=0;i<5;i++){
      const first=range(.18,1.46),hang=drop*range(.68,1.36),dz=range(.01,.6);
      const guide=Array.from({length:19},(_,k)=>{
        const t=k/18;
        return [s*(first+(2.7-first)*t),3.98-hang*4*t*(1-t)-.29*t,z+dz*t+.09*sin(5*t+i)];
      });
      cable(i===2?'rust':'joint',guide,range(.009,.026),1);
    }
    for(let i=0;i<16;i++){
      const a=range(1.29,2.71),l=range(.12,1.34),b=range(-.49,.47);
      const root=Array.from({length:7},(_,k)=>[s*a+.049*sin(k*.81+i),4.23-l*k/6,z+b+.04*cos(k+i)]);
      cable(i%3===0?'humus':'bark',root,range(.009,.043),.035,4);
    }
  }
  for(const [x,z,sign] of [[-1.42,6.62,-1],[1.41,21.65,1],[-1.42,26.5,-1]]){
    for(let j=0;j<3;j++){
      let a=range(.26,.63);
      const path=Array.from({length:29},(_,i)=>{
        let t=i/28;
        return [x+sign*(a*cos(t*6.9+j*.36)+.5-.4*t),.12+.008*j,z+sin(t*7.5)*.65+2.1*(t-.5)];
      });
      cable('joint',path,.016,1,6);
    }
  }
  for(const [s,z] of [[1,3.9],[-1,7.74],[1,12.51],[-1,19.34],[-1,22.66],[1,27.18]]){
    if(z===12.51){
      box('joint',[2.756,3.54,z],.105,.94,1.63);
      box('tube',[2.681,3.54,z],.063,.76,1.46);
      for(let i=-3;i<=3;i++)box('iron',[2.611,3.54+i*.121,z],.112,.046,1.5);
      for(let i of [-1,1])box('iron',[2.611,3.54,z+.76*i],.17,.88,.088);
      continue;
    }
    box('joint',[2.775*s,2.6,z],.09,.64,1.32);
    for(let i=0;i<11;i++)box('rust',[s*2.71,2.32+i*.056,z],.085,.021,1.23);
    for(let i of [-1,1])box('iron',[s*2.7,2.604,z+.64*i],.1,.7,.052);
  }
});
// Suspended pump-house lettering. Tube centre lines are in local sign
// coordinates. Standoffs, backing, ceramic caps and conductors have depth.
part('pump-sign',()=>{
  const cx=-.34,y=2.87,z=18;
  const P=(u,v,d=0)=>[cx+u,y+v,z+d];
  box('iron',P(0,0,.098),2.87,.66,.123);
  box('enamel',P(0,0,.028),2.81,.61,.036);
  for(const s of [-1,1]){
    box('rust',P(0,.307*s,.008),2.85,.027,.052);
    box('rust',P(1.41*s,0,.008),.031,.62,.052);
    rod('iron',P(.94*s,.31,.11),P(.94*s,1.31,.11),.018,.018,8);
    box('rust',P(.94*s,.34,.11),.12,.083,.17);
    for(const t of [-1,1])rod('brass',P(s*1.34,t*.23,.016),P(s*1.34,t*.23,-.017),.017,.017,8);
  }
  // Bend a continuous glass tube on the face of the panel. Use radial
  // normals across each section so the hot core follows the view angle.
  function glass(m,path,r=.0105,depth=-.067){
    let previous;
    for(let i=0;i<path.length;i++){
      const [x,y]=path[i];
      const [dx,dy]=unit([...add(path[Math.min(i+1,path.length-1)],path[Math.max(i-1,0)],-1),0]);
      const ring=Array.from({length:12},(_,j)=>{
        const a=tau*j/12,n=[-dy*cos(a),dx*cos(a),sin(a)];
        return [add(P(x,y,depth),n,r),n];
      });
      if(previous)for(let j=0;j<ring.length;j++){
        const k=(j+1)%ring.length;
        const [a,b,c,d]=[previous[j],previous[k],ring[k],ring[j]];
        tri(m,a[0],b[0],c[0],undefined,[a[1],b[1],c[1]]);
        tri(m,a[0],c[0],d[0],undefined,[a[1],c[1],d[1]]);
      }
      previous=ring;
    }
    for(const [x,y] of [path[0],path.at(-1)]){
      rod('iron',P(x,y,.025),P(x,y,depth+.007),.018,r,7);
      rod('enamel',P(x,y,depth+.015),P(x,y,depth),r*1.28,r*1.18,8);
    }
  }
  function rounded(path){
    const out=[path[0]];
    for(let i=1;i<path.length-1;i++){
      const p=path[i],a=add(path[i-1],p,-1),b=add(path[i+1],p,-1);
      const radius=Math.min(.035,hypot(...a)*.42,hypot(...b)*.42);
      for(let j=0;j<=5;j++){
        const t=j/5;
        out.push(add(add(p,a,radius*(1-t)**2/hypot(...a)),b,radius*t*t/hypot(...b)));
      }
    }
    out.push(path.at(-1));
    return out;
  }
  const letters={
    'Н':[[[0,1],[0,0]],[[1,.01],[1,.99]],[[.12,.47],[.88,.47]]],
    'А':[[[0,0],[.03,.79],[.31,1],[.99,1],[.99,0]],[[.12,.414],[.86,.414]]],
    'С':[[[1,.82],[1,.97],[.33,.97],[0,.76],[0,.10],[.18,0],[.96,0],[1,.13]]],
    'О':[[[.59,.98],[.29,.98],[0,.79],[0,.10],[.18,0],[.71,0],[1,.19],[1,.89],[.84,.98],[.73,.98]]],
    'Я':[[[1,0],[1,.98],[.28,.98],[0,.82],[0,.54],[.21,.43],[.86,.43]],[[.61,.37],[.02,0]]]
  };
  for(let i=0;i<16;i++)box('iron',P(-1.18+i*.157,0,-.001),.006,.53,.011);
  [...'НАСОСНАЯ'].forEach((letter,i)=>{
    const x=-1.147+i*.287;
    for(const path of letters[letter]){
      const line=rounded(path.map(([u,v])=>[x+.195*u+.047*v,.323*v-.137]));
      glass('neon',line);
    }
  });
  // One broken luminous rail and a cool pair of wayfinding chevrons.
  glass('neon',[[-1.18,-.213],[-.39,-.213],[-.31,-.19],[.74,-.19]],.0055);
  for(let i=0;i<3;i++)glass('pilot',[[.823+.075*i,-.214],[.857+.075*i,-.18]],.006);
  for(let i=0;i<2;i++)glass('pilot',rounded([[-1.32+i*.067,.13],[-1.265+i*.067,.04],[-1.32+i*.067,-.05]]),.009);
  for(const u of [-1.34,-.92,-.4,.25,.92,1.32]){
    box('iron',P(u,.293,-.017),.074,.051,.033);
    rod('brass',P(u,.295,-.04),P(u,.295,-.022),.009,.009,7);
  }
  for(let i=0;i<4;i++){
    const u=1.16+.05*i;
    cable('joint',[P(u,.17,-.02),P(u+.01,.092,-.037),P(u+.06,.031-i*.035,-.048),P(1.49,.02-i*.037,-.07)],.007,1);
  }
  cable('joint',[P(-1.21,.33,.03),P(-1.34,.51,.01),P(-1.16,.81,-.017),P(-.91,.85,-.02),P(-.85,.64,.017),P(-.94,.43,.038)],.013,1);
  for(const s of [-1,1])box('iron',P(1.436*s,0,.018),.035,.47,.205);
  box('pump',P(1.57,.06,.04),.253,.29,.214);
  for(const v of [-.024,.038,.1,.162])box('iron',P(1.57,v,-.077),.19,.021,.021);
  cable('joint',[[1.59,3.67,18.46],[1.59,3.39,18.44],[1.48,3.17,18.28],[1.23,3.05,18.04]],.032,.89,9);
  // Match the arc emitter in VaultEvents.
  cable('joint',[[1.21,2.81,18],[1.204,2.63,17.94],[1.12,2.47,17.9],[1.045,2.42,17.87]],.025,.76,8);
  cable('oxide',[[1.46,2.86,18.06],[1.53,2.68,17.94],[1.47,2.42,17.83],[1.29,2.33,17.845],[1.16,2.35,17.86]],.021,.83,8);
  for(let k=0;k<4;k++){
    rod('copper',[1.045,2.42,17.87],[1.073,2.38+.011*k,17.86-.005*k],.003);
    rod('copper',[1.16,2.35,17.86],[1.104,2.356+.009*k,17.85+.004*k],.003);
  }
});
for(const x of [-1.43,-.34,.75])lamp(x,2.83,17.69,3.9,[.81,.014,1],2.12);
lamp(-1.73,2.88,17.79,1.46,[.014,.58,.94],.69);
if(connected)passage({mesh,place,box,rod,lamp,below:true});
write('vault.json',JSON.stringify({version:3,objects}));
const temp=mkdtempSync(join(src,'packed-'));
const scene=join(temp,'marsh.grm');
packScene(join(src,'vault.json'),scene);
bakeProbes(scene,connected?[-11,-1,-99]:[-10,-1,-98],connected?[3,2,7]:[2,2,6],{reflections:[[-74,1.7,-775,4,3,5],[-74,1.7,-765.5,4,3,5.5],[-74,1.7,-754,4,3,6]]});
writeFileSync(scene+'.lights',lights.join('\n')+'\n');
writeFileSync(scene+'.air',[
    'room -76.81 -0.42 -780 -71.19 4.21 -771 1',
    'room -76.81 -0.42 -771 -71.19 4.21 -760 1',
    'room -76.81 -0.42 -760 -71.19 4.21 -748 1',
    'door 0 1 2 -76 0 -771 -72 3.4 -771 1 0.65',
    'door 1 2 2 -76 0 -760 -72 3.4 -760 1 -0.33'
].join('\n')+'\n');
write('basin.r16',Buffer.alloc(33*33*2));
pack(join(src,'basin.r16'),join(temp,'basin.grh'),.01,-.52);
for(const file of ['marsh.grm','marsh.grm.gri','marsh.grm.grs','marsh.grm.air','marsh.grm.lights','basin.grh']){
  copyFileSync(join(temp,file),join(dir,file==='basin.grh'?'terrain':'scenes',file));
  unlinkSync(join(temp,file));
}
rmdirSync(temp);
const schema=readFileSync(new URL('../engine/GammaWeather.inc',import.meta.url),'utf8').trim().split(/\r?\n/);
const profile=Buffer.alloc(4+schema.length*4);profile.write('GRW3');
const look={Intensity:0,Ambient:13,Cloud:0,Exposure:2,Contrast:111,Saturation:89,Bloom:46,
    Mist:91,Haze:43,SeaLevel:0,Falloff:6,FogRed:16,FogGreen:21,FogBlue:26,Shafts:0,
    Speed:3,Gusts:10,Turbulence:20,Rain:0,Drizzle:0,Leaves:0,Dust:88,Pollen:0,Wet:57,
    SkyPower:0,BeamPower:0,BandLight:0,StartHour:0,DayMinutes:0,FrontSeconds:0,
    MoonPower:0,NightSky:8,Bounce:93,CloudShade:0};
schema.forEach((line,i)=>{
    const [name,lo,hi,...defs]=line.slice(6,-1).split(',');
    const value=look[name]??+defs.at(-1);
    if(value<+lo||value>+hi)throw Error(name+' '+value);
    profile.writeInt32LE(value,4+i*4);
});
writeFileSync(join(dir,'environment.grw'),profile);
writeFileSync(join(dir,'underground.flag'),'Gamma-Ray | Mushroom Vaults\n');
console.log('Pump station',objects.length,'placements,',lights.length,'clustered lights',dir);
