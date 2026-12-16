// Close range reed clumps. Sizes are in metres. The seed heads use a deformed
// surface of revolution and the blades twist around a rib as they droop.
import {imagePNG} from './lookout-materials.mjs';
const {cos,sin,PI,abs}=Math;
const tau=2*PI;
function randomStream(seed){
  return ()=>((seed=Math.imul(seed,1664525)+1013904223>>>0)/4294967296);
}
export function reedMaps(write){
  const rand=randomStream(1748);
  for(const seed of [false,true]){
    const w=128,h=512,pixels=Buffer.alloc(w*h*3),rough=Buffer.alloc(w*h);
    for(let i=0;i<w*h;i++){
      const x=i%w,y=Math.floor(i/w),u=x/w,v=y/h;
      const hair=sin(2.3*x+.33*sin(y*.034))*.17+.06*cos(x*4.7)+.04*sin(y*.22+x);
      const veins=.78+hair+.14*rand()+.27*Math.exp(-abs(x-64)*.32);
      // Longitudinal fibres, with a smoother keel and rougher dry tip.
      rough[i]=Math.round(255*(.73+.07*(1-v)+.064*sin(u*47+v*3)-.21*hair-.09*Math.exp(-abs(x-64)*.23)));
      const fleck=rand()**5+.42*rand()+.26*sin(x*.75+y*.81);
      const rgb=seed?[117,61,40].map(c=>c*(.46+.84*fleck)):
        [153+92*(1-v),143+44*(1-v),48+41*(1-v)].map(c=>c*veins*(1-.56*v*v));
      for(let k=0;k<3;k++)pixels[3*i+k]=Math.max(0,Math.min(255,Math.round(rgb[k])));
    }
    write(seed?'catkin.png':'blade.png',imagePNG(w,h,3,pixels));
    if(!seed)write('blade-rough.png',imagePNG(w,h,1,rough));
  }
}

export function shoreReeds(tri,variant,root){
  const rand=randomStream(7743+variant*5658),range=(a,b)=>a+(b-a)*rand();
  function patch(m,fn,columns,rows){
    let last;
    for(let j=0;j<=rows;j++){
      const row=[];
      for(let i=0;i<=columns;i++){
        const u=i/columns,v=j/rows;
        row.push({p:fn(u,v),uv:[u,v]});
        if(i&&j){
          const a=last[i-1],b=last[i],c=row[i],d=row[i-1];
          tri(m,a.p,b.p,c.p,[a.uv,b.uv,c.uv]);
          tri(m,a.p,c.p,d.p,[a.uv,c.uv,d.uv]);
        }
      }
      last=row;
    }
  }
  for(let plant=0;plant<10;plant++){
    const x=range(-.61,.61),z=range(-.41,.41);
    root(x,z);
    const h=range(.89,1.65),yaw=rand()*tau,tilt=range(.02,.21);
    if(plant<3){
      const length=range(.14,.234),radius=range(.013,.022);
      function stem(y,u,r){
        const drift=tilt*y*y/h;
        return [x+drift*cos(yaw)+r*cos(u*tau),y,z+drift*sin(yaw)+r*sin(u*tau)];
      }
      patch('reedStalk',(u,t)=>stem(-.16+(h+length+.225)*t,u,.0078-.0038*t),9,15);
      patch('catkin',(u,t)=>{
        const r=radius*(.91+.065*sin(t*4)+.063*sin(7*u*tau+t*6)+.055*rand())*
          (.16+.84*Math.pow(Math.max(0,sin(t*PI)),.12));
        return stem(h+t*length,u,r);
      },18,26);
      for(let j=0;j<202;j++){
        const t=range(.06,.94),u=rand(),r=radius*.93;
        tri('catkin',stem(h+length*t,u,r),stem(h+length*t+.002,u+.02,r),
          stem(h+length*t+.003,u,r+range(.001,.0035)));
      }
    }
    for(let k=0;k<10;k++){
      const angle=yaw+2.39996*k,twist=range(-1.38,1.38);
      const span=range(.18,.81),rise=h*range(.71,1.37),bend=range(.06,.84);
      const width=range(.008,.021),lean=range(-.12,.12);
      const m=rand()<.47?'reedStalk':'reedDry';
      patch(m,(u,t)=>{
        const side=(u*2-1)*width*(1-.98*t**3);
        const keel=abs(side)*(.39-.27*t);
        const a=angle+twist*t,reach=span*t*t+lean*t;
        return [x+cos(angle)*reach+sin(a)*side+cos(a)*keel,
          -.115+rise*(t-bend*t**4)+side*sin(t*4+angle)*.5,
          z+sin(angle)*reach-cos(a)*side+sin(a)*keel];
      },2,21);
    }
  }
}
