// Original small environment study. Local +Z looks down the channel.
import {mkdirSync,mkdtempSync,writeFileSync,readFileSync} from 'node:fs';
import {resolve,join} from 'node:path';
import {randomUUID} from 'node:crypto';
import {imagePNG} from './lookout-materials.mjs';
import {pack} from '../tools/pack-horizon.mjs';
import {bakeProbes} from '../tools/pack-probes.mjs';
import {packScene} from '../tools/pack-scene.mjs';
import {reedMaps,shoreReeds} from './marsh-typha.mjs';
import {foliageMaps,birchShell,dryLeaf} from './marsh-foliage.mjs';
import {shoreline} from './marsh-shoreline.mjs';
import {growTree,growGrove} from './marsh-trees.mjs';
import {scans} from './marsh-scans.mjs';
import {mossBark} from './marsh-moss.mjs';
import {wetlandResources} from '../tools/cop-nature.mjs';

import {passage} from './passage.mjs';
const connected=process.argv.includes('--passage');
const walking=process.argv.includes('--walk');
const root=resolve('out');
mkdirSync(root,{recursive:true});
const resources=process.argv.includes('--cop')?wetlandResources():null;
const dir=connected?mkdtempSync(resolve('.build/descent/shore-')):mkdtempSync(join(root,resources?'Marsh-CoP-':'Marsh-'));
const src=join(dir,'source');
for(const d of [src,join(dir,'scenes'),join(dir,'terrain')])mkdirSync(d);
const write=(name,bytes)=>writeFileSync(join(src,name),bytes,{flag:'wx'});
const scanned=process.argv.includes('--scans')?scans(write):[];
const height=scanned.length?foliageMaps(write):null;
let seed=38832;
const rand=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
const range=(a,b)=>a+(b-a)*rand(),choose=a=>a[Math.floor(rand()*a.length)];
const {cos,sin,PI,hypot}=Math,tau=2*PI;
const add=(p,d,k=1)=>p.map((x,i)=>x+d[i]*k);
const unit=p=>p.map(x=>x/hypot(...p));
const cross=([x,y,z],[a,b,c])=>[y*c-z*b,z*a-x*c,x*b-y*a];
const byte=x=>Math.min(255,Math.max(0,Math.round(x)));
const materials={
  bark:[.25,.18,.14],ash:[.31,.29,.24],birch:[.92,.9,.84],moss:[.15,.16,.047],
  leaf:[.54,.31,.054],bronze:[.25,.145,.046],olive:[.14,.145,.033],fern:[.058,.126,.04],
  peat:[.061,.046,.035],straw:[.53,.36,.112],rush:[.182,.156,.049],pad:[.46,.58,.087],
  rust:[.225,.09,.042],steel:[.084,.082,.07],timber:[.44,.315,.215],slab:[.227,.241,.23],
  pane:[.027,.044,.049],amber:[.84,.45,.104],lamp:[1,.16,.021],cloth:[.15,.082,.058]
};
materials.silverBark=[1,.98,.96];
materials.socket=[.52,.42,.29];materials.brass=[.49,.306,.135];
// Floating leaves have a rough, absorbent surface. Keep the glossy wet
// response of the boards and shoreline materials separate.
const pads=['moss','olive','pad','pad','bronze'].map(name=>{
  const id='floating_'+name;
  materials[id]=materials[name].map(c=>c*.75);
  return id;
});
materials.lichen=[.32,.39,.235];materials.flake=[.21,.32,.29];
for(const type of ['silverBark','bark','birch','timber','slab']){
  const n=256,base=Buffer.alloc(n*n*3),detail=Buffer.alloc(n*n*3);
  for(let y=0;y<n;y++)for(let x=0;x<n;x++){
    const i=(y*n+x)*3;
    const u=(type==='timber'?y:x)*tau/n,v=(type==='timber'?x:y)*tau/n;
    const rough=rand()-.5,grain=sin(29*u+4*sin(3*v+u)+1.5*sin(v*11+5*u)+rough*3);
    const mark=sin(19*v+.19*sin(4*u)+.6*sin(9*v+u)+rough*1.18);
    let l=145+rough*60+grain*46+33*sin(9*u+.7*sin(3*v));
    if(type==='birch'||type==='silverBark')l=mark>.87&&sin(4*u+7*v)>.29||sin(3*u+2*v)+sin(8*v+2*u)+rough*.5>1.73?41+rough*49:174+19*mark+rough*64;
    if(type==='slab')l=183+rough*31+grain*17+10*sin(14*v);
    base.fill(byte(l),i,i+3);
    detail[i]=byte(128+grain*25+rough*31);detail[i+1]=byte(128+mark*20);detail[i+2]=241;
  }
  write(type+'.png',imagePNG(n,n,3,base));write(type+'-n.png',imagePNG(n,n,3,detail));
}

const grass=['reedGold','reedDull','reedTip','reedGreen'];
materials.reedGold=[.28,.165,.041];materials.reedDull=[.14,.12,.034];
materials.reedTip=[.097,.033,.015];materials.reedGreen=[.082,.103,.024];
write('reed.png',imagePNG(1,1,3,Buffer.from([255,255,255])));
for(const key of scanned)materials[key]=[.86,.82,.72];
if(height){
  if(walking)materials.soil=[.42,.41,.35];
  materials.birchScan=[.58,.54,.58];materials.autumn=[.95,.94,.36];materials.litter=[.51,.44,.19];
  materials.typha=[.64,.38,.19];
  materials.twig=[.19,.125,.078];
  materials.reedStalk=[.4,.44,.26];materials.reedDry=[.72,.41,.14];materials.catkin=[.66,.48,.37];
  reedMaps(write);
}
const forest=walking&&height&&!resources;
if(forest){
  materials.slab=[.56,.58,.54];
  materials.pane=[.035,.043,.041];
  materials.amber=[1,.55,.083];
  materials.concrete=[.34,.35,.32];
  const {woodland}=await import('../tools/marsh-geometry/woodland.mjs');
  woodland(write,materials);
}
const iron=scanned.length?'oxide':'rust',wood=scanned.length?'plank':'timber';
const living=scanned.length?'willowBark':'mossBark';
const growth=mossBark(join(src,scanned.length?'willowBark':'bark'),write);
if(!scanned.length)materials[living]=materials.bark;
let lockMaterials='';
if(connected){
  const model=resolve('.build/descent/model');
  lockMaterials=readFileSync(join(model,'lock.mtl'),'utf8');
  for(const match of lockMaterials.matchAll(/^(?:map_Kd|norm|map_Pr) (\S+)/gm))
    write(match[1],readFileSync(join(model,match[1])));
}
write('wetland.mtl',lockMaterials+Object.entries(materials).map(([name,rgb])=>{
  if(name===living)return 'newmtl '+name+'\nKd '+rgb.join(' ')+
    '\nPr 1\nmap_Kd mossBark-base.png\nnorm mossBark-normal.png\nmap_Pr mossBark-rough.png\nmap_AO mossBark-ao.png\ngr_canopy 1';
  if(/^(small|island)(Trunk|Branch|Leaf)$/.test(name)){
    const flags=name.endsWith('Leaf')?'gr_wind 1\ngr_cutout 1':'gr_porous 1';
    return 'newmtl '+name+'\nKd '+rgb.join(' ')+'\nPr .93\nmap_Kd '+name+'.png\nnorm '+name+'-n.png\ngr_canopy 1\n'+flags;
  }
  const blade=name==='reedStalk'||name==='reedDry';
  const roughness=forest&&name==='plank'?.61:blade?1:name==='catkin'?.97:['steel','pane','pad','timber','plank'].includes(name)?.49:.84;
  let text='newmtl '+name+'\nKd '+rgb.join(' ')+'\nPr '+roughness;
  if(['silverBark','bark','birch','timber','slab',...scanned].includes(name))text+='\nmap_Kd '+name+'.png\nnorm '+name+'-n.png';
  if(name==='rust'||name==='steel'||name==='oxide')text+=forest&&name==='oxide'?'\nPm .35':'\nPm .69';
  if(blade)text+='\nmap_Kd blade.png\nmap_Pr blade-rough.png\ngr_wind 1';
  if(['catkin','twig','soil'].includes(name))text+='\ngr_porous 1';
  if(name==='catkin')text+='\nmap_Kd catkin.png\ngr_wind 1';
  if(name==='typha')text+='\ngr_wind 1';
  if(pads.includes(name))text+='\nmap_Kd reed.png\ngr_porous 1';
  if(name==='birchScan')text+='\nmap_Kd birchScan.png\nnorm birchScan-n.png\nmap_AO birchScan-ao.png\ngr_porous 1';
  if(['birchScan','silverBark','twig','autumn'].includes(name))text+='\ngr_canopy 1';
  if(name==='autumn'||name==='litter')text+='\nmap_Kd autumn.png\nnorm autumn-n.png\ngr_cutout 1';
  if(name==='autumn')text+='\ngr_wind 1';
  if(name==='twig'||name==='ash')text+='\nmap_Kd bark.png\nnorm bark-n.png';
  if(name==='fernScan')text+='\ngr_cutout 1\ngr_wind 1';
  if(grass.includes(name))text+='\nmap_Kd reed.png\ngr_wind 1';
  if(blade||name==='catkin'||name==='typha'||grass.includes(name))text+='\ngr_grass 1';
  if(name==='lamp')text+='\nKe 2.9 1.34 .39';
  if(name==='brass')text+='\nPm .73';
  return text;
}).join('\n'));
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
    quad(m,...face.map(i=>q[i]),1,1);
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
  lines=['mtllib wetland.mtl'];last='';
  fn();write(name+'.obj',lines.join('\n'));
  lines=null;
}
function place(name,x=0,y=0,z=0,scale=1,yaw=0){
  // Keep a curving channel between the emergent plants. Leave the bank
  // at the camera intact and recess the right-hand shelf downstream.
  if(z>3.6&&z<26&&x>0&&['sedge','cop/sedge','cop/small','typha','reeds0','reeds1','reeds2','cop/thorn'].includes(name)){
    x=Math.max(x,z*(.72+.12*sin(z*.47))+.46);
  }
  const a=.14;
  objects.push({mesh:name+'.obj',proxy:false,position:[-74+x*cos(a)+z*sin(a),y,-780+z*cos(a)-x*sin(a)],scale,yaw:a*180/PI+yaw});
}
function blade(m,a,b,w,sway){
  const mid=add(add(a,add(b,a,-1),.56),sway);
  const left=[w,0,w*.31];
  quad(m,add(a,left,-.42),add(a,left,.42),add(mid,left),add(mid,left,-1));
  tri(m,add(mid,left,-1),add(mid,left),b);
}
mesh('jetty',()=>{
  const center=z=>-1.45-.055*(z-2)+.1*sin(1.7*z);
  const rail=z=>[center(z)-.73+.18*Math.max(0,z-2.45),1.59-.46*Math.max(0,z-2.3),z-.23];
  for(let i=0;i<24;i++){
    const z=i*.271+.3,x=center(z);
    if(i===17||i===21)continue;
    const w=range(1.43,1.89),h=.188+.028*sin(i)+range(-.042,.043)-Math.max(0,z-3.27)*.36;
    const ang=range(-.29,-.026)+(i===13?.49:i===12?-.41:i===9?.13:0);
    const at=(u,v,y)=>[x+u*cos(ang)+v*sin(ang),h+y+.027*u,z-u*sin(ang)+v*cos(ang)];
    if(forest&&[2,3,5,7,9,10,11].includes(i)){
      const side=i%3===0?1:-1;
      place('wrack',...at(side*(w*.5-.14),.02,-.006),.34+.09*sin(i),ang*180/PI);
    }
    const p=rand()*.5,q=Math.floor(rand()*6)/6;
    const split=forest?.046*sin(i*59):0;
    const a=at(-w*.5,-.115,0),b=at(-w*.5,.115,0),c=at(w*.5+split,.115,0),d=at(w*.5-split,-.115,0);
    const lower=v=>add(v,[0,-.091,0]);
    const top=[0,1,0];
    tri(wood,a,b,c,[[p,q],[p,q+.14],[p+.73,q+.14]],top);
    tri(wood,a,c,d,[[p,q],[p+.73,q+.14],[p+.73,q]],top);
    for(const [u,v] of [[a,b],[b,c],[c,d],[d,a]])quad(wood,u,lower(u),lower(v),v,.09,.71);
    for(let j=0;j<8;j++){
      const t=range(-.68,.74),s=range(-.11,.11);
      tri('peat',at(t,s,.003),at(t-.23,s,.003),at(t,s+.007,.003));
    }
    for(let j=0;j<25;j++){
      const t=(rand()<.5?-1:1)*range(.18,.86),s=range(-.14,.14),o=at(t,s,.006+rand()*.014),rot=rand()*tau;
      const v=[.057*cos(rot),.009*rand(),.057*sin(rot)],u=[-v[2],.01,v[0]];
      const mat=choose(['olive','peat','bronze','leaf','peat','moss']);
      if(height)dryLeaf(tri,o,v.map(x=>x*(forest?1.3:1.9)),[-v[2]*.54,0,v[0]*.54],[0,.095,0],j,true);
      else for(const k of [-1,1])tri(mat,o,add(add(o,v),u,k*.56),add(o,v,1.84),undefined,top);
    }
  }
  // Cage and bracket around the first world light of the marsh preset.
  // Leave the outer cage open around a turned frosted bulb.
  const socket=[-1.2*cos(.14)-2.9*sin(.14),1.3,2.9*cos(.14)-1.2*sin(.14)];
  const post=rail(2.53),elbow=add(post,[0,.27,0]);
  const hook=add(socket,[0,.39,0]);
  rod(iron,post,elbow,.027,.023,10);
  rod(iron,elbow,hook,.021,.014,10);
  rod('steel',add(socket,[0,.12,0]),hook,.008,.007,7);
  const up=h=>add(socket,[0,h,0]);
  // Lathe profiles in millimetres. Interpolate normals around the axis.
  function turn(m,profile){
    const at=(a,y,r)=>add(socket,[cos(a)*r*.001,y*.001,sin(a)*r*.001]);
    for(let i=1;i<profile.length;i++){
      const [y,r]=profile[i-1],[h,s]=profile[i];
      const normal=a=>unit([cos(a)*(h-y),r-s,sin(a)*(h-y)]);
      for(let j=0;j<36;j++){
        const a=tau*j/36,b=tau*(j+1)/36;
        const p=at(a,y,r),q=at(a,h,s),u=at(b,h,s),v=at(b,y,r);
        const n=normal(a),k=normal(b);
        const st=(l,t)=>[l/36,t*.006];
        tri(m,p,q,u,[st(j,y),st(j,h),st(j+1,h)],[n,n,k]);
        tri(m,p,u,v,[st(j,y),st(j+1,h),st(j+1,y)],[n,k,k]);
      }
    }
  }
  turn(iron,[[82,27],[81,97],[78,105],[79,110],[85,109],[89,101],[103,82],[122,44],[131,35],[135,15]]);
  turn('steel',[[132,27],[141,25],[145,13],[148,7]]);
  turn(iron,[[-122,2],[-117,31],[-107,46],[-101,69],[-97,78],[-89,80],[-85,73],[-80,24],[-77,1]]);
  turn('brass',[[80,109],[82,111],[84,109]]);
  turn('brass',[[-98,78],[-95,81],[-93,81],[-91,79]]);
  turn('socket',[[42,15],[49,20],[53,19],[56,22],[61,22],[64,19],[69,22],[78,22],[84,27]]);
  turn('brass',[[28,13],[31,16],[36,15],[38,17],[41,16],[45,17]]);
  turn('lamp',[[-42,1],[-40,10],[-35,19],[-27,25],[-18,29],[-8,30],[2,28],[12,23],[21,16],[30,13],[32,13]]);
  for(const y of [-62,63]){
    for(let i=0;i<32;i++){
      const edge=k=>add(up(y*.001),[.066*cos(k*tau/32),0,.066*sin(k*tau/32)]);
      rod('steel',edge(i),edge(i+1),.0019,.0019,5);
    }
  }
  for(let i=0;i<6;i++){
    const d=[.065*cos(i*tau/6-.28),0,.065*sin(i*tau/6-.28)];
    rod(iron,add(up(-.092),d),add(up(.091),d),.004,.004,5);
  }
  for(const z of [1,2.53,4.15,5.72]){
    const b=rail(z),a=add(b,[range(-.13,.12),-1.72,-.04]);
    rod(iron,a,b,.039,.039,12);
    rod(iron,add(b,[0,-.072,0]),b,.048,.048,12);
    if(z>5)break;
    const mid=rail(z+.78),end=rail(z+1.58);
    rod(iron,b,mid,.039,.041,16);rod(iron,mid,end,.041,.04,16);
    const dir=unit(add(mid,b,-1));
    rod(iron,add(b,dir,-.05),add(b,dir,.067),.049,.05,14);
    rod('steel',add(b,dir,.065),add(b,dir,.078),.05,.05,14);
    // Chipped paint, broken up in clusters around the damp top of the rail.
    const u=unit(cross(dir,[0,1,0])),v=cross(dir,u);
    const keep=seed;
    const distance=hypot(...add(mid,b,-1));
    const surface=(k,h)=>add(add(add(b,dir,h*distance),u,.043*cos(k)),v,.043*sin(k));
    for(let i=0;i<28;i++){
      const t=rand(),a=range(PI*.67,PI*1.97);
      const m=choose(['lichen','flake','moss','rust']);
      for(let j=0;j<17;j++){
        const angle=a+range(-.31,.31),s=t+range(-.037,.037);
        const span=range(.038,.19);
        const k=range(.001,.0048);
        const middle=surface(angle,s);
        const rim=Array.from({length:6},(_,n)=>surface(angle+span*.55*cos(n*tau/6)*range(.6,1),s+k*sin(n*tau/6)));
        for(let l=0;l<6;l++)tri(m,middle,rim[l],rim[(l+1)%6]);
      }
    }
    seed=keep;
  }
});
place('jetty');
function branch(start,dir,len,r,level,wood){
  let prev=start;
  for(let seg=0;seg<3;seg++){
    dir=unit(add(dir,[range(-.18,.18),range(-.045,.19),range(-.17,.17)]));
    const next=add(prev,dir,len/3);
    rod(wood,prev,next,r*(1-.17*seg),r*(.83-.17*seg),level>1?7:4);
    if(level>0&&seg>=1){
      const angle=rand()*tau;
      const side=unit(add(dir,[cos(angle)*1.42,range(-.4,.91),sin(angle)*1.42]));
      branch(next,side,len*range(.45,.79),r*.48,level-1,wood);
    }else if(!level&&rand()<.62){
      const size=range(.035,.085);
      blade(choose(['bronze','olive','leaf']),next,add(next,[range(-.11,.11),-.145,.07]),size,[.02,0,.025]);
    }
    prev=next;
  }
}
for(const [type,name] of [['bark','alder'],['birch','silver'],['ash','willow']]){
  mesh(name,()=>{
    const birch=type==='birch',radius=birch?.24:.43;
    let p=[0,-.68,0],d=[birch?.186:.236,1,0];
    for(let j=0;j<11;j++){
      d=unit(add(d,[range(-.145,.145),.12,range(-.055,.055)]));
      const q=add(p,d,1.24),r=radius*(1-.074*j);
      rod(type==='bark'&&scanned.length?'willowBark':birch?'silverBark':type,p,q,r*(j===0?1.6:1),r-.074*radius,16);
      if(j<3)for(let i=0;i<6;i++){
        const a=rand()*tau,e=[cos(a),0,sin(a)];
        rod(birch?'silverBark':type,add(p,e,r*.87),add(q,e,.82*r),r*.18,r*.083,5);
      }
      if(j>=2){
        const a=j*2.39;
        branch(add(p,d,.36),unit([cos(a),range(.15,.91),sin(a)]),range(1.55,3.37),r*.4,3,type);
      }
      p=q;
    }
    for(let j=0;j<8;j++){
      const angle=j*tau/8;
      rod(type,[0,.8,0],[cos(angle)*1.29,-.13,sin(angle)*1.29],radius*.5,.057);
    }
  });
}
// The two foreground trunks have dedicated bark geometry.
place('willow',-3.88,0,5.6,1.04,87);
if(!height)place('silver',5.41,0,4.63,1.28,15);
mesh('arch',()=>{
  branch([-3.42,2.56,3.54],unit([.81,.54,.6]),3.45,.146,4,'bark');
  branch([2.85,4.23,2.74],unit([-.73,.34,.89]),2.3,.036,4,'ash');
});
if(!height)place('arch');
for(let i=0;i<28;i++)place('copse',-12-i*.64,0,9+i*.36,1+sin(i)*.31,i*62);
mesh('copse',()=>{
  let p=[0,-.6,0];
  for(let j=0;j<6;j++){
    const q=add(p,[range(-.26,.26),1.9,range(-.22,.22)]);
    rod('ash',p,q,.28-j*.042,.238-j*.042,5);
    if(j>1)for(let i=0;i<3;i++){
      const a=rand()*tau;
      branch(p,unit([cos(a),.83,sin(a)]),2.3,.071,1,'bark');
    }
    p=q;
  }
});
for(let j=0;j<128;j++){
  const z=range(8,89),side=rand()<.64?-1:1;
  const x=side*(range(1,15)+z*(side>0?.78:.3));
  place(j<11?choose(['alder','silver','willow']):'copse',x,0,z,range(.69,1.56),rand()*360);
}
for(let j=0;j<3;j++)mesh('reeds'+j,()=>{
  for(let i=0;i<62;i++){
    const x=range(-1.1,1.1),z=range(-.9,.9),h=range(.26,1.33);
    const a=[x,-.21,z],b=[x+range(-.21,.21),h,z+range(-.14,.14)];
    const mat=choose(['rush','straw','olive','rush','bronze']);
    if(i%8===0){
      if(forest){
        const axis=unit(add(b,a,-1)),len=.16+.037*sin(i*2+j),r=.016+.003*cos(i+j);
        const at=t=>add(b,axis,len*t);
        rod('reedStalk',a,at(1.45),.008,.003,5);
        rod('catkin',b,at(.09),.005,r,8);
        rod('catkin',at(.09),at(.92),r,r*.89,8);
        rod('catkin',at(.92),at(1),r*.89,.004,8);
      }else{
        rod('rush',a,b,.012,.008,3);
        rod('bronze',b,add(b,[0,.235,.01]),.033,.024,5);
      }
    }
    for(let k=0;k<3;k++){
      const side=range(-.5,.5);
      const surface=forest?(mat==='rush'||mat==='olive'?'reedStalk':'reedDry'):mat;
      blade(surface,a,add(b,[side,range(-.37,.05),range(-.52,.52)]),range(.005,.021),[-side*.16,.17,.035]);
    }
  }
});
for(let j=0;j<21;j++)place('reeds'+j%3,-9-j*.55,0,8+j*.43,.88,j*17);
for(let i=0;i<96;i++){
  const z=range(5,41),x=rand()>.52?-z*.48-range(.72,4.5):z*.65+range(.36,5);
  place('reeds'+i%3,x,0,z,range(.6,1.42),range(-45,45));
}
for(let i=0;i<28;i++)place('reeds'+i%3,range(-14,22),0,range(27,42),range(.95,1.85),range(-26,26));
for(let i=0;i<13;i++)place('reeds'+i%3,range(3.65,5.85),0,range(2.8,7.7),range(.59,1.19),range(-60,60));
for(let i=0;i<7;i++)place('reeds'+i%3,range(-5,-2.6),0,range(2.8,6),range(.52,1.16),range(-60,60));
mesh('pads',()=>{
  for(let i=0;i<198;i++){
    const a=tau*rand(),r=rand(),x=r*cos(a),z=r*sin(a)*.63;
    const y=.01+.028*rand(),o=[x,y,z],size=range(.006,.029),base=tau*rand();
    const mat=choose(pads);
    const at=t=>add(o,[size*cos(t),.001+.002*sin(t),size*sin(t)]);
    for(let k=0;k<7;k++)tri(mat,o,at(base+k*.83),at(base+(k+1)*.83),undefined,[0,1,0]);
  }
});
for(let j=0;j<33;j++){
  const z=range(2,23);
  place('pads',range(-.48,.78)*z,0,z,range(.24,1.06),360*rand());
}
mesh('wheel',()=>{
  const n=22,r=11.8,at=(k,r,z)=>[cos(tau*k/n)*r,15+sin(tau*k/n)*r,z];
  for(let j=0;j<n;j++){
    const a=at(j,r,0);
    for(const z of [-.8,.8]){
      rod('steel',at(j,r,z),at(j+1,r,z),.114);
      rod('rust',[0,15,z],at(j,r,z),.064,.046,4);
      rod('steel',at(j,3,z),at(j+1,3,z),.077);
      rod('rust',at(j,3,z),at(j+2,r,z),.043,.026,3);
    }
    rod('rust',at(j,r,-1.1),at(j,r,1.1),.083);
    box('amber',add(a,[0,-1.08,0]),1.59,.84,2.1);
    box('amber',add(a,[0,.16,0]),1.97,.27,2.32);
    box('rust',add(a,[0,.31,0]),1.6,.16,1.97);
    for(const i of [-1,1])rod('steel',add(a,[i*.71,-1,-1]),add(a,[i*.71,.15,-1]),.055);
  }
  for(const z of [-1.6,1.6])for(const i of [-1,1])rod('steel',[i*5.7,-.53,z],[0,15,z],.41,.24,7);
  rod('rust',[0,15,-2.5],[0,15,2.5],1,1,12);
});
place('wheel',39,0,72,.69,-10);
mesh('block',()=>{
  box('slab',[0,7.5,0],23,16,8);
  box('slab',[4,15.64,.5],5,1.3,3);
  if(forest){
    box('concrete',[0,15.59,0],23.42,.24,8.3);
    box('concrete',[-7,15.83,0],2.1,.96,2.3);
    for(let k=0;k<7;k++){
      const x=-9.1+3.1*k;
      box('concrete',[x,7.66,-4.06],.14,15.42,.13);
      if(k%2)box('pane',[x,15.95,1.1],.27,1.38,.26);
    }
    for(const side of [-1,1])for(let j=0;j<6;j++)for(const z of [-2,1.6])
      box('pane',[11.56*side,j*2.32+1.6,z],.2,1.37,1.58);
  }
  rod('steel',[4,16,0],[4,18.6,0],.066);
  for(let i=0;i<11;i++)for(let j=0;j<6;j++){
    box('pane',[i*2-10,j*2.32+1.6,-4.09],1.16,1.25,.17);
    if(i%4===1)box(forest?'concrete':'slab',[i*2-10,j*2.32+1.27,-4.42],1.88,.79,.78);
  }
});
for(const [x,z,s,a] of [[34,94,.83,6],[82,104,.92,16],[-14,106,.86,-34],[91,96,walking?.82:1.9,-5],[-34,87,1,14]])
  place('block',x,0,z,s,a);
mesh('poplar',()=>{
  rod('ash',[0,-.7,0],[0,14,0],.38,.045);
  for(let j=0;j<25;j++){
    const a=rand()*tau,y=range(1,12),x=range(.43,1.55)*cos(a),z=range(.54,1.3)*sin(a);
    rod('ash',[0,y,0],[x,y+3,z],.07,.025,3);
    for(let i=0;i<8;i++){
      const p=[x+range(-.42,.42),y+range(1.4,3.1),z+rand()*.48];
      blade(choose(['moss','olive','bronze','ash']),p,add(p,[.11,range(1,2.5),.21]),.32,[.16,0,.13]);
    }
  }
});
for(let i=0;i<72;i++){
  const x=range(-61,79);
  place('poplar',x,0,range(42,58),range(.21,Math.abs(x-27)<6?.26:.78),range(-88,88));
}
if(resources){
  for(const o of objects){
    if(o.mesh==='copse.obj'){o.mesh='cop/tall.obj';o.scale*=.42;}
    else if(o.mesh.startsWith('reeds')){
      o.mesh=rand()<.22?'cop/sedge.obj':'cop/small.obj';o.scale*=.37;
    }else if(o.mesh==='poplar.obj'){
      o.mesh='cop/tall.obj';o.scale*=.41;
    }else if(o.mesh==='willow.obj'){
      o.mesh='cop/dry.obj';o.scale*=1.47;
    }
  }
  for(let j=0;j<16;++j)place('cop/thorn',choose([-1,1])*range(7,10),0,range(5,14),range(.45,.92),rand()*360);
  place('cop/dry',-4.97,0,9.52,1.13,-12);
  place('cop/dry',6.95,0,5.7,.91,75);
  for(let i=0;i<9;i++){
    place('cop/small',range(2.71,3.64),-.08,range(2.6,4.4),range(.28,.47),rand()*360);
    place('cop/small',range(-4.2,-3.3),-.08,range(3.25,5.9),range(.31,.58),rand()*360);
  }
  place('cop/thorn',3.31,-.51,3.97,.41,128);
}
// Irregular banks break the reflection. The scanned stump is shared across placements.
mesh('bank',()=>{
  const grid=[];
  for(let j=-10;j<=10;j++){
    const row=[];
    for(let i=-10;i<=10;i++){
      const x=i*.16,z=j*.16;
      row.push([x,.305-.148*(x*x+z*z)+range(-.048,.052),z]);
    }
    grid.push(row);
  }
  for(let z=0;z<20;z++)for(let x=0;x<20;x++){
    const a=grid[z][x],b=grid[z+1][x],c=grid[z+1][x+1],d=grid[z][x+1];
    for(const face of [[a,b,c],[a,c,d]])tri(scanned.length?'soil':'peat',...face,face.map(p=>[p[0]*.62,p[2]*.62]));
  }
});
for(const [x,z,s] of [[-3.02,2.3,1.34],[-3.77,4.1,1.37],[3.55,2.96,1.39],[4.63,5.74,1.78],[-6,9,2.2],[8,11,2.73]]){
  place('bank',x,-.24,z,s,rand()*360);
  if(scanned.length)place('stump',x*.9,.087,z-.28,s*.7,rand()*360);
}
mesh('sedge',()=>{
  for(let i=0;i<68;i++){
    const a=[range(-.63,.63),-.14,range(-.66,.66)];
    const angle=tau*rand(),r=range(.24,.98),h=range(.45,1.34);
    const mat=choose(['reedGold','reedDull','reedGreen','reedDull','reedGreen']);
    if(!height&&i%19===0){
      const b=add(a,[.16*cos(angle),h+.17,.18*sin(angle)]);
      rod('reedDull',a,b,.009,.006,4);
      rod('reedTip',b,add(b,[.018,.24,.023]),.03,.022,7);
      rod('reedDull',b,add(b,[.021,.35,.028]),.006,.002,3);
    }
    const pt=t=>add(a,[r*cos(angle)*t*t,h*(t-1.35*t*t*t*.51),r*sin(angle)*t*t]);
    const edge=(t,k)=>add(pt(t),[-sin(angle),.28,cos(angle)],k*.016*(1-t*t));
    for(let j=0;j<8;j++){
      const l=j/8,b=(j+1)/8;
      quad(mat,edge(l,-1),edge(l,1),edge(b,1),edge(b,-1));
    }
  }
});
for(let i=0;i<38;i++){
  const z=range(3.5,19),side=i%2?1:-1;
  place('sedge',side*range(.68,1.04)*z,0,z,range(.93,1.51),rand()*360);
}
place('sedge',2.37,0,2.72,1.15,0);
place('sedge',2.87,0,3.81,1.26,90);
place('sedge',-3.12,0,4.22,1.58,36);
for(let i=0;i<52;i++){
  const x=range(-25,39),z=range(28,42);
  place(resources?'cop/tall':'copse',x,-.24,z,range(.127,Math.abs(x/z-.54)<.14?.129:.224),rand()*360);
}
for(let i=0;i<47;i++){
  const z=range(11,29);
  place(resources?'cop/sedge':'reeds1',range(-.32,.18)*z,0,z,range(.144,.32),rand()*360);
}
for(let i=0;i<9;i++)place(resources?'cop/dry':'alder',range(-6,-2.75),.03,range(7,18),range(.85,1.42),rand()*360);
for(let i=0;i<14;i++)place('pads',range(-1.03,1.96),0,range(2.3,6.8),range(.45,.94),rand()*360);
// Continuous rings share their silhouette and UV seam through each bend.
function trunk(name,mat,radius,lean){
  mesh(name,()=>{
    const count=26,rows=49;
    function point(j,k,offset=0){
      const y=j*.168-.35,a=k*tau/count;
      const groove=sin(a*9+y*.86)*.036+.048*cos(a*5-y*.44)+.09*sin(a*3+j*.16);
      const r=radius*(1+groove+.69*Math.exp(-Math.max(y,0)*2)-.079*y)+offset;
      return [lean*y+.069*sin(y*1.84)+r*cos(a),y,.105*sin(y*1.43)+r*sin(a)];
    }
    const uv=(j,k)=>[k/count+(lean>0?.043*sin(j*.32):0),j*.094];
    function outward(j,k){
      const up=add(point(j+.1,k),point(j-.1,k),-1);
      const around=add(point(j,k+.1),point(j,k-.1),-1);
      return unit(cross(up,around));
    }
    for(let j=0;j<rows;j++)for(let k=0;k<count;k++){
      const a=point(j,k),b=point(j+1,k),c=point(j+1,k+1),d=point(j,k+1);
      const na=outward(j,k),nb=outward(j+1,k),nc=outward(j+1,k+1),nd=outward(j,k+1);
      tri(mat,a,b,c,[uv(j,k),uv(j+1,k),uv(j+1,k+1)],[na,nb,nc]);
      tri(mat,a,c,d,[uv(j,k),uv(j+1,k+1),uv(j,k+1)],[na,nc,nd]);
    }
    // Interpolate on the rendered triangles so even the smallest clumps stay
    // attached to the coarse trunk. Use the bark material and its original UVs.
    if(lean>0){
      const saved=seed;
      function surface(j,k){
        const a=Math.floor(j),b=Math.floor(k),s=j-a,t=k-b;
        const blend=f=>{
          const start=f(a,b),end=f(a+1,b+1),side=s>t?f(a+1,b):f(a,b+1);
          return start.map((v,i)=>v*(1-Math.max(s,t))+end[i]*Math.min(s,t)+side[i]*Math.abs(s-t));
        };
        return {p:blend(point),uv:blend(uv),n:unit(blend(outward))};
      }
      // Raised bark plates inherit the trunk UVs. Embed the outside
      // margins in the support mesh and vary the ridge along each strip.
      for(let strip=0;strip<64;strip++){
        const base=range(.8,23),angle=range(0,count),phase=rand()*tau;
        const span=range(1.1,6.3),width=range(.11,.48),rise=range(.012,.046);
        let previous;
        for(let row=0;row<=8;row++){
          const t=row/8,j=base+t*span;
          const middle=angle+.18*sin(4*t+phase)+.09*cos(7*t+phase);
          const w=width*(.2+.8*sin(t*PI))*(1+.17*sin(11*t+phase));
          const line=[-1,0,1].map(side=>{
            const a=surface(j,middle+side*w);
            const tangent=unit(cross(a.n,[0,1,0]));
            const depth=side?-.004:rise*sin(t*PI)*(1+.21*cos(9*t+phase))-.002;
            a.p=add(a.p,a.n,depth);
            a.n=unit(add(a.n,tangent,side*.58));
            return a;
          });
          if(previous)for(let k=0;k<2;k++){
            const q=[previous[k],line[k],line[k+1],previous[k+1]];
            for(const f of [[0,1,2],[0,2,3]])
              tri(mat,...f.map(i=>q[i].p),f.map(i=>q[i].uv),f.map(i=>q[i].n));
          }
          previous=line;
        }
      }
      seed=saved;
      let clusters=0;
      for(let i=0;i<1800&&clusters<112;i++){
        const j=range(2,22),k=range(0,count);
        const center=surface(j,k);
        if(growth(...center.uv)<.76)continue;
        const size=range(.07,.21),height=range(.004,.015);
        const ring=[];
        for(let q=0;q<7;q++){
          const angle=tau*q/7,r=size*range(.75,1.14);
          const edge=surface(j+r*cos(angle),k+r*1.24*sin(angle));
          const tangent=unit(add(edge.p,center.p,-1));
          edge.p=add(edge.p,edge.n,-.0015);
          edge.n=unit(add(edge.n,tangent,.46));
          ring.push(edge);
        }
        center.p=add(center.p,center.n,height);
        for(let q=0;q<ring.length;q++){
          const a=ring[q],b=ring[(q+1)%ring.length];
          tri(mat,center.p,a.p,b.p,[center.uv,a.uv,b.uv],[center.n,a.n,b.n]);
        }
        clusters++;
      }
      seed=saved;
    }
    for(let j=0;j<126;j++){
      const y=range(3,27),t=range(11,25);
      const p=point(y,t,.003);
      if(lean<0){
        // Curl small flakes back from the light side of the trunk.
        if(j%5===0)quad(mat,p,point(y,t+.67,.016),point(y+.18,t+.72,.02),point(y+.22,t,.004),.04,.025);
      }else if(j%29===0){
        // Layered shelf fungi. The broad lip is attached to the bark at the back.
        const angle=t*tau/count,rx=.058+.041*sin(j*1.71)**2;
        const cap=(u,v)=>{
          const a=PI*(u-.5),length=v*rx*(1+.042*sin(11*a));
          return add(p,[1.42*length*cos(angle+a),.026*(1-v*v)+.004*sin(6*a)*v,1.42*length*sin(angle+a)]);
        };
        for(let k=0;k<18;k++){
          const a=k/18,b=(k+1)/18;
          for(let m=0;m<4;m++){
            const lo=m/4,hi=(m+1)/4;
            quad(m===3?'bronze':'peat',cap(a,lo),cap(b,lo),cap(b,hi),cap(a,hi),1,1,[0,1,0]);
          }
          const lower=v=>add(cap(v,1),[0,-.012,0]);
          quad('bronze',cap(a,1),cap(b,1),lower(b),lower(a));
          tri('peat',add(p,[0,-.024,0]),lower(a),lower(b));
        }
      }
    }
  });
}
trunk('ancient',living,.406,.16);
if(height)mesh('pale',()=>birchShell(tri,height));
else trunk('pale','silverBark',.27,-.215);
place('ancient',-3.88,0,3.81,.94,0);
place('ancient',-3.56,0,4.52,.72,29);
place('pale',3.67,0,3.11,1,0);
if(height){
  mesh('birchCrown',()=>growTree(tri,true));
  mesh('willowCrown',()=>growTree(tri,false));
  place('willowCrown',-3.88,0,3.81,.94,0);
  place('willowCrown',-3.56,0,4.52,.72,29);
  for(let i=0;i<2;i++)mesh('rush'+i,()=>shoreReeds(tri,i,(x,z)=>lines.push('#gr_root '+num(x)+' '+num(-z))));
  place('rush0',2.38,0,2.84,.99,122);
  place('rush1',3.34,0,3.55,.96,34);
  place('rush1',-3.19,0,4.42,1.01,127);
  place('rush0',-3.12,0,5.68,.88,-59);
  place('rush1',3.27,0,4.99,1.06,235);
  place('birchCrown',3.67,0,3.11,1,0);
  place('pale',-10.22,0,14.4,.64,72);
  place('pale',13.73,0,15.4,.59,156);
  place('birchCrown',-10.22,0,14.4,.64,72);
  place('birchCrown',13.73,0,15.4,.59,156);
  // Stagger side stands behind the foreground trees. Preserve the sightline
  // down the water and the original seed for reeds and ground cover.
  const saved=seed;
  for(const side of [-1,1]){
    for(let j=0;j<18;j++){
      const x=side*range(15,36),z=range(-16,9);
      place(resources?'cop/tall':'copse',x,-.3,z,range(.29,.54),rand()*360);
    }
    for(let j=0;j<9;j++){
      const x=side*range(7.5,14),z=range(-6,6.5);
      place(resources?'cop/dry':'alder',x,-.14,z,range(.8,1.39),rand()*360);
    }
  }
  seed=saved;
  for(const args of [[5.39,-.19,9.35,.82,55],[6.9,-.25,12.3,.8,171],
    [4.86,-.21,7.6,.74,280],[-4.32,-.2,10.15,.76,33],[-5.8,-.21,11.12,.89,124],
    [4.54,-.21,8.34,.74,221],[-2.68,-.21,10.55,.68,84]])place('typha',...args);
}
mesh('twigs',()=>{
  function shoot(p,d,r,steps){
    for(let i=0;i<steps;i++){
      d=unit(add(d,[range(-.15,.15),range(-.17,.18),range(-.24,.24)]));
      const b=add(p,d,range(.116,.23));
      const k=1-i/steps;
      rod(height?'twig':'bark',p,b,r*k+.002,r*(k-1/steps)+.002,5);
      if(steps>5&&i%3===1){
        shoot(b,unit(add(d,[range(-.64,.26),range(-.93,.93),range(-.95,.78)])),r*k*.54,Math.floor(steps*.53));
      }else if(steps<6&&rand()<.18){
        const c=add(b,[.015,-.08,.012]),v=add(c,[.02,-.066,0]);
        const m=choose(['olive','bronze','peat','leaf']);
        if(height){
          const angle=b[0]*34+b[1]*27;
          const size=.121+.032*sin(angle*2.6);
          const axis=unit([.29*sin(angle),-1,.32*cos(angle)]);
          const across=unit(cross(axis,[.86*sin(angle),0,.66+.34*cos(angle)]));
          dryLeaf(tri,b,axis.map(x=>x*size),across.map(x=>x*size*.32),cross(across,axis).map(x=>x*size),Math.floor(Math.abs(angle)*41));
        }else for(const side of [-1,1])quad(m,b,add(c,[.028*side,.032,.009]),add(c,[.032*side,-.005,.015]),v);
      }
      p=b;
    }
  }
  for(let j=0;j<6;j++){
    const p=[-2.88,range(3.2,4.32),range(3.86,4.36)];
    shoot(p,unit([1,range(-.08,.44),range(.16,.7)]),range(.023,.063),20);
  }
  shoot([2.94,3.45,2.93],unit([-.85,.36,.41]),.033,14);
});
place('twigs',-.24,.66,0);
mesh('arcs',()=>{
  for(let i=0;i<108;i++){
    const p=[range(-.66,.66),-.13,range(-.54,.53)];
    const h=range(.45,1.74),dx=range(-.81,.81),dz=range(-.59,.59),k=range(.31,.73);
    const m=choose(['reedGold','reedDull','reedGreen','reedGold']);
    function at(t,side){
      const w=.013*side*(1.1-t);
      return add(p,[dx*t+w,h*t*(1.77-k*t*t*2)+w*.54,dz*t+.038*sin(t*6)]);
    }
    for(let j=0;j<11;j++){
      const t=j/11,u=(j+1)/11;
      quad(m,at(t,-1),at(t,1),at(u,1),at(u,-1));
    }
  }
});
if(!height)place('arcs',2.39,0,2.81,1.06,8);
place('arcs',3.52,0,4.21,1.08,46);
place('arcs',-3.24,0,3.57,.95,9);
place('arcs',-2.74,0,5.47,1.35,-21);
place('arcs',-3.55,0,5.93,1.48,7);
for(let j=0;j<19;j++){
  const z=range(11,24);
  place('arcs',range(-.24,.135)*z,0,z,range(.76,1.1),rand()*360);
}
if(scanned.length){
  for(const [x,z,s] of [[-2.25,2.02,.81],[-2.61,2.39,1.22],[-2.79,3.08,1.13],[-3.37,3.59,.95],
      [-3.57,4.12,1.16],[2.42,2.41,1.13],[2.79,3.24,1.31],[3.05,2.75,.98],[3.36,2.99,1.43]]){
    place('fernScan',x,.166,z,s,rand()*360);
    place('deadwood',x,.14,z,.79,rand()*360);
  }
  for(let j=0;j<11;j++){
    const z=range(2.16,4.29),x=-.35-z*.4+range(-.52,.47);
    place('deadwood',x,.21,z,range(.24,.55),rand()*360);
  }
}
// Sparse gaps high in the canopy, dense undergrowth below the skyline.
for(let i=0;i<53;i++){
  const z=range(16,34),x=z*range(-.39,.188);
  place(resources?'cop/tall':'copse',x-.7,-.37,z,range(.128,.254),rand()*360);
}
for(let i=0;i<92;i++){
  const z=range(32,57),x=z*range(.03,.89);
  place(resources?'cop/tall':'copse',x,-.28,z,range(.105,.169),rand()*360);
}
for(let i=0;i<12;i++){
  const z=range(5.6,11.3);
  const x=range(-2.61,-.87),s=range(.89,1.39),a=rand()*360;
  if(walking&&!resources){
    place('copse',x-1.4,0,z,s*.57,a);
    place('arcs',x-.64,0,z,s,a);
    place('sedge',x-.5,0,z,s,a);
  }else place(resources?'cop/dry':'willow',x,0,z,s,a);
}
for(let i=0;i<18;i++){
  const z=range(3.1,11.7);
  place('pads',z*(i%3===0?.58:range(-.12,.15)),0,z,range(.24,.69),rand()*360);
}
const savedSeed=seed;
mesh('spires',()=>{
  rod('ash',[0,-.4,0],[0,15,0],.23,.028,8);
  for(let j=0;j<117;j++){
    const a=j*2.4,y=range(1.5,13.3),h=range(1.15,3.27);
    const d=range(.47,1.57)*(1-.47*y/15),x=d*cos(a),z=d*sin(a);
    rod('bark',[0,y,0],[x,y+h,z],.043,.008,3);
    for(let i=0;i<21;i++){
      const t=range(.53,1.12),b=[x*t+range(-.27,.27),y+h*t,z*t+range(-.27,.27)];
      blade(choose(['reedGreen','reedDull','reedGreen']),b,add(b,[.07,range(.17,.53),-.03]),range(.067,.17),[.044,0,.093]);
    }
  }
});
seed=savedSeed;
place('spires',32.6,0,44,.825,60);
place('spires',13,0,52,.71,17);
place('arcs',.39,0,8.45,.65,74);
place('arcs',-1.61,0,4.92,1.41,84);
place('arcs',1.73,0,9.85,.68,47);
place('arcs',5.11,0,8.2,.87,55);
place('arcs',6.38,0,10.1,1.12,46);
place('arcs',5.72,0,8.91,.59,108);
// Imported marsh clusters are asymmetric. Move the entire clump out of
// the channel using the actual projected blade tips after yaw and scale.
if(resources)for(const obj of objects){
  if(!['cop/sedge.obj','cop/small.obj','cop/thorn.obj'].includes(obj.mesh))continue;
  const c=cos(.14),s=sin(.14),dx=obj.position[0]+74,dz=obj.position[2]+780;
  const x=dx*c-dz*s,z=dx*s+dz*c;
  if(z<3||z>26||x<=0)continue;
  const a=obj.yaw*PI/180-.14,co=cos(a)*obj.scale,si=sin(a)*obj.scale;
  let shift=0;
  for(const {p} of resources.meshes.get(obj.mesh)){
    const px=x+co*p[0]-si*p[2];
    const pz=z-si*p[0]-co*p[2];
    const limit=pz*(.655+.072*cos(.68*pz));
    shift=Math.max(shift,limit-px);
  }
  obj.position[0]+=shift*c;obj.position[2]-=shift*s;
}
mesh('overhang',()=>{
  const points=[[-3.36,-.19,4.21],[-2.97,1.24,4.33],[-2.61,2.47,4.19],[-2.17,3.28,4.13],[-1.82,4.08,4.15],[-1.2,5.28,4.39]];
  // Interpolate a continuous tube along each fork. Transport the cross section
  // with the tangent so both UVs and normals stay continuous through the bends.
  function limb(path,r0,r1){
    const at=t=>{
      const i=Math.min(path.length-2,Math.floor(t)),s=t-i;
      const a=path[Math.max(0,i-1)],b=path[i],c=path[i+1],d=path[Math.min(i+2,path.length-1)];
      return b.map((v,k)=>v+.5*s*(c[k]-a[k]+s*(2*a[k]-5*v+4*c[k]-d[k]+s*(-a[k]+3*v-3*c[k]+d[k]))));
    };
    const steps=(path.length-1)*10,sides=19;
    let prev,right=[0,0,1],v=0;
    for(let j=0;j<=steps;j++){
      const t=j/10,p=at(t),axis=unit(add(at(Math.min(path.length-1,t+.01)),at(Math.max(0,t-.01)),-1));
      const front=unit(cross(axis,right));right=unit(cross(front,axis));
      if(j)v+=hypot(...add(p,at(t-.1),-1))*.78;
      const ring=[];
      for(let k=0;k<=sides;k++){
        const a=k*tau/sides,dir=add(right.map(x=>x*cos(a)),front,sin(a));
        const r=(r1+(r0-r1)*(1-j/steps))*(1+.074*sin(5*a+t*1.6)+.054*cos(a*8-t)+.02*sin(11*a+t*6));
        ring.push({p:add(p,dir,r),n:dir,uv:[k/sides,v]});
        if(j&&k){
          const q=[prev[k-1],prev[k],ring[k],ring[k-1]];
          for(const f of [[0,1,2],[0,2,3]])tri(height?'willowBark':'bark',...f.map(i=>q[i].p),f.map(i=>q[i].uv),f.map(i=>q[i].n));
        }
      }
      prev=ring;
    }
  }
  limb(points,.255,.078);
  const b=[points[3],[-1.22,3.46,4.36],[-.47,3.94,4.75],[.31,4.19,5.2],[1.18,4.34,5.68],[2.3,4.49,5.86],[3.44,4.73,6.28]];
  for(let i=0;i<6;i++){
    if(i===0)limb(b,.092,.009);
    branch(b[i+1],unit([1,range(-.17,.57),range(-.29,.71)]),range(.58,1.33),.02,2,'bark');
  }
});
place('overhang');
place('twigs',.49,.74,.26,.95,4);
place('twigs',.51,1.47,5.96,.82,176);
mesh('splinters',()=>{
  for(let i=0;i<3;i++)box(wood,[-.74+i*.065,.054+i*.029,3.22+.18*i],.96-i*.13,.065,.118,range(-.56,.16));
});
place('splinters');
// A short, walkable spit leading to the existing boards. Keep the original
// composition and seed intact for the material/lighting regression captures.
if(walking){
  // Fine, multi-stemmed thickets break up the treeline at the water.
  mesh('thicket',()=>{
    for(let i=0;i<31;i++){
      const a=rand()*tau,r=range(.22,1.56),h=range(.74,2.92);
      const p=[.26*cos(a),-.12,.26*sin(a)],q=[r*cos(a),h,r*sin(a)];
      rod('bark',p,q,.022,.004,4);
      for(let j=0;j<7;j++){
        const u=add(p,add(q,p,-1),range(.4,.97)),v=add(u,[range(-.43,.43),range(.12,.54),range(-.34,.34)]);
        rod('bark',u,v,.007,.0015,3);
        if(j%2){
          const mat=choose(['olive','bronze','rush']); // Preserve bank placement seed.
          if(height)dryLeaf(tri,v,[.11,-.06,.05],[-.012,0,.032],[0,.10,0],i+j,false,true);
          else blade(mat,v,add(v,[.11,-.06,.05]),.035,[.014,.016,0]);
        }
      }
    }
  });
  for(let i=0;i<52;i++){
    const z=range(10,35),x=range(-.78,.83)*z;
    if(z>21||x<-.15*z||x>.55*z)place('thicket',x,0,z,range(.65,1.6),rand()*360);
  }
  for(let j=0;j<42;j++){
    const x=range(-29,52),z=range(31,48);
    place('spires',x,0,z,range(.26,.63),rand()*360);
  }
  for(let j=0;j<12;j++)place('thicket',range(-4.3,-2.6),.03,range(5.5,12),range(.68,1.12),rand()*360);
  // Give the mist three distinct banks to cross. Keep the channel open
  // and leave the wheel visible between the tips of the distant treeline.
  const beforeBanks=seed;
  for(const obj of objects){
    if(!['poplar.obj','spires.obj'].includes(obj.mesh))continue;
    const dx=obj.position[0]+74,dz=obj.position[2]+780;
    const x=dx*cos(.14)-dz*sin(.14),z=dx*sin(.14)+dz*cos(.14);
    if(z>25&&x/z>.18&&x/z<.46)obj.scale*=.63;
  }
  for(let j=0;j<20;j++){
    const z=range(13,23),x=-range(.09,.35)*z;
    place('thicket',x,0,z,range(.82,1.42),rand()*360);
    if(j%4===0)place('copse',x-.7,0,z,range(.4,.75),rand()*360);
  }
  for(let j=0;j<14;j++){
    const z=range(7,11),x=range(-2.83,-1.34);
    place('sedge',x,.03,z,range(.72,1.28),rand()*360);
    if(j%3===0)place('thicket',x-.33,-.05,z,range(.75,1.23),rand()*360);
  }
  for(let j=0;j<30;j++){
    const x=range(-2,28),z=range(31,48);
    place('thicket',x,.05,z,range(1.02,1.94),rand()*360);
  }
  for(let j=0;j<8;j++)place('pads',range(-1.1,.32),0,range(3.2,7.1),range(.46,1),rand()*360);
  place('arcs',-1.84,0,5.24,1.25,-41);
  place('arcs',-1.42,0,6.71,.91,111);
  place('arcs',2.81,0,3.34,1.23,127);
  seed=beforeBanks;
  mesh('landing',()=>{
    const floor=(x,z)=>{
      const bank=Math.max(z-.62,Math.abs(x)-4.3,-7-z);
      const edge=Math.max(0,bank+.14*sin(x*2.7)+.09*sin(z*3));
      return [x,.145+.028*sin(x*3.7+z)*sin(z*4)+.016*cos(z*11-x)+.03*sin(x+z*.62)-.46*edge,z];
    };
    const mat=scanned.length?'soil':'peat';
    for(let j=-42;j<10;j++)for(let i=-28;i<28;i++){
      const a=floor(i/5,j/5),b=floor(i/5,(j+1)/5),c=floor((i+1)/5,(j+1)/5),d=floor((i+1)/5,j/5);
      for(const face of [[a,b,c],[a,c,d]])tri(mat,...face,face.map(p=>[p[0]*.51+.072*sin(p[2]*3),p[2]*.51+.062*cos(p[0]*2.7)]));
    }
    for(let i=0;i<860;i++){
      const x=range(-4,4),z=range(-7,.6),p=floor(x,z),a=rand()*tau,r=range(.045,.14);
      p[1]+=.011;
      const u=[cos(a)*r,0,sin(a)*r],v=[-sin(a)*r*.55,0,cos(a)*r*.55];
      if(height)dryLeaf(tri,p,u,v,[0,.05,0],i,true);
      else tri(choose(['peat','olive','bronze']),p,add(p,u),add(p,v));
    }
  });
  place('landing');
  for(let j=0;j<23;j++){
    const rear=j>=14,x=rear?(j-18)*1.48:(j%2?1:-1)*range(4.3,5.7),z=rear?range(-9,-7):-Math.floor(j/2)*1.18;
    place('bank',x,-.16,z,1.45,rand()*360);
    const birch=j%3===0,s=range(.61,1.03),yaw=rand()*360;
    if(j%2||rear){
      place(height?(birch?'pale':'ancient'):(birch?'silver':'willow'),x,0,z,s,yaw);
      if(height)place(birch?'birchCrown':'willowCrown',x,0,z,s,yaw);
    }
    place('sedge',x*.84,.11,z*.86,range(.76,1.25),yaw);
    if(height)place('fernScan',x*.85,.12,z*.88,.87,yaw);
    if(height)place('rush'+j%2,x*.93,.08,z*.92,.82,yaw);
  }
  for(let i=0;i<52;i++){
    const side=i%2?1:-1,z=range(-6.7,-.86);
    const x=side*range(1.62,3.99)+.51*sin(z*.83);
    place('sedge',x,.115,z,range(.31,.84),rand()*360);
    if(i%3===1&&height)place('fernScan',x,.145,z,range(.44,.84),rand()*360);
    if(i%4===0&&height)place('deadwood',x,.17,z,range(.39,.82),rand()*360);
  }
  for(let i=0;i<30;i++){
    place('thicket',range(-10,10),.04,range(-12,-6.9),range(.57,1.3),rand()*360);
    place('thicket',(i%2?1:-1)*range(4.8,9),0,range(-10,1),range(.61,1.22),rand()*360);
  }
  for(let i=0;i<42;i++)place('copse',range(-19,19),-.12,range(-30,-9),range(.81,1.44),rand()*360);
}
// Bake relative to the walkable shore. Vary geometry without changing the
// placement stream, sharing one mesh per species, detail tier and seed.
if(forest){
  shoreline({place,mesh,tri,rod,box,wood,iron,objects});
  const species=new Map([['copse','alder'],['alder','alder'],['willow','alder'],
    ['silver','birch'],['poplar','poplar'],['spires','poplar']]);
  const made=new Set();
  for(const o of objects){
    const kind=species.get(o.mesh.replace(/\.obj$/,''));
    if(!kind)continue;
    const [x,,z]=o.position;
    const distance=Math.max(0,hypot(x+74,z+780)-6.5)/o.scale;
    const tier=distance<13?0:distance<37?1:2;
    const variant=Math.floor(Math.abs(o.yaw))%2;
    if(kind==='alder'){
      o.mesh=(variant?'small':'island')+'-'+tier+'.obj';
      o.lod={family:variant?1:2,level:tier};
      continue;
    }
    const name=['grove',kind,tier,variant].join('-');
    if(!made.has(name)){
      mesh(name,()=>growGrove(tri,variant,tier,kind));
      made.add(name);
    }
    o.mesh=name+'.obj';
  }
}
if(connected){
  // Clear only the footprint of the new structure, after the seeded scatter.
  for(let i=objects.length-1;i>=0;i--){
    const {position:[x,,z]}=objects[i];
    const u=-(x+74)*cos(.14)+(z+780)*sin(.14),v=-(x+74)*sin(.14)-(z+780)*cos(.14);
    if(v>2.15&&v<10&&u>-2.9&&u<9.2)objects.splice(i,1);
  }
  passage({mesh,place,box,rod,below:false});
}
write('marsh.json',JSON.stringify({version:3,objects},null,2));
packScene(join(src,'marsh.json'),join(dir,'scenes','marsh.grm'),resources);
bakeProbes(join(dir,'scenes','marsh.grm'),[-12,-1,-100],[5,3,5],{reflections:[
  [-74,1.6,-780,9,7,9],[-74,1.6,-772,10,8,10]
]});
write('basin.r16',Buffer.alloc(33*33*2));
pack(join(src,'basin.r16'),join(dir,'terrain','basin.grh'),.01,-.7);
const schema=readFileSync(new URL('../engine/GammaWeather.inc',import.meta.url),'utf8').trim().split(/\r?\n/);
const profile=Buffer.alloc(4+schema.length*4);profile.write('GRW3');
schema.forEach((line,i)=>profile.writeInt32LE(Number(line.slice(0,-1).split(',').at(-1)),4+i*4));
if(forest){
  // Keep the grading local to the exhibit. SDK defaults are unchanged.
  const look={BeamPower:55,BeamWidth:39,SkyPower:306,Bank:132,Falloff:8,Mist:192,Haze:159,
    FogRed:45,FogGreen:51,FogBlue:45,BandR:108,BandG:133,BandB:51,BandLight:124,
    Ambient:63,Contrast:112,CloudShade:89,Drizzle:16,Ripples:68,Saturation:88};
  schema.forEach((line,i)=>{
    const key=line.split('(')[1].split(',')[0];
    if(Object.hasOwn(look,key))profile.writeInt32LE(look[key],4+i*4);
  });
}
writeFileSync(join(dir,'environment.grw'),profile);
writeFileSync(join(dir,'project.gamma.json'),JSON.stringify({version:1,id:'p_'+randomUUID().replaceAll('-',''),
  name:'Топь',tags:['horizon','weather'],forest:true,terrain:'basin.grh',scene:'marsh.grm'},null,2));
console.log(dir);
