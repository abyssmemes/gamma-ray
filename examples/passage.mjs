// Metres along the walk from the shore. Both cells contain the same
// dogleg. Neither outside sky nor the bottom of the stairs sees the seam.
export function passage({mesh,place,box,rod,below,lamp}){
  const p=([x,y,z])=>below?[x-6.8,y+3.7,z-15]:[-x,y+.26,-z];
  const b=(m,x,y,z,w,h,d)=>box('lock_'+m,p([x,y,z]),w,h,d);
  const r=(m,a,c,t)=>rod('lock_'+m,p(a),p(c),t,t,10);
  function wall(x,z,w,d){
    b('paint',x,.57,z,w,1.22,d);
    b('plaster',x,2.12,z,w,1.88,d);
    b('iron',x,1.18,z,w+.008,.044,d+.008);
    b('rust',x,.095,z,w+.014,.15,d+.014);
  }
  mesh('sluice',()=>{
    // Upper airlock. Weathered lintel, open blast door and a caged light.
    for(const s of [-1,1]){
      wall(1.81*s,3.56,1.62,.4);
      b('iron',s*1.012,1.24,3.34,.13,2.5,.19);
      for(let i=0;i<7;i++)b('rust',s*1.012,.18+i*.35,3.232,.048,.048,.05);
      b('plaster',s*2.45,1.47,4.26,.42,3.16,1.52);
      b('rust',s*2.29,1.44,3.28,.083,2.92,.13);
      for(const y of [.4,2.13])b('iron',s*2.29,y,3.22,.19,.08,.19);
    }
    b('plaster',0,2.78,3.56,2,.56,.4);
    b('iron',0,2.48,3.34,2.15,.13,.18);
    b('floor',0,-.11,3,2.28,.22,1.17);
    b('rust',0,-.025,2.41,2.28,.055,.042);
    b('plaster',0,3.13,4.04,5.46,.19,2.59);
    b('iron',0,3.06,2.74,5.54,.085,.09);
    b('iron',0,2.73,3.27,1.19,.28,.13);
    b('glow',0,2.73,3.19,.98,.108,.06);
    for(let i=-4;i<=4;i++)b('iron',i*.11,2.73,3.14,.018,.24,.038);
    b('iron',-.89,1.18,4.46,.1,2.36,1.65);
    for(let k=0;k<5;k++)b('rust',-.82,.21+.47*k,4.46,.065,.08,1.54);
    for(let k=0;k<18;k++){
      const rim=i=>[-.74,1.26+.25*Math.sin(i*Math.PI/9),4.54+.25*Math.cos(i*Math.PI/9)];
      r('rust',rim(k),rim(k+1),.026);
      if(k%3===0)r('rust',[-.74,1.26,4.54],rim(k),.014);
    }
    wall(-1.13,5.38,.26,3.24);wall(1.13,4.38,.26,1.24);
    wall(4.53,4.87,7.06,.26);wall(2.27,7.13,7.06,.26);
    wall(7.93,6.6,.26,3.2);wall(5.67,7.6,.26,1.2);
    for(const [x,z,w,d] of [[0,4.29,2,1.42],[6.8,7.6,2,1.2],...Array.from({length:4},(_,i)=>[.1+2.2*i,6,2.2,2])]){
      b('floor',x,-.1,z,w,.2,d);
      b('plaster',x,3.16,z,w,.22,d);
    }
    for(const z of [5.35,5.56,6.69])r('iron',[-1,2.77,z],[7.8,2.77,z],.075);
    for(const x of [-.55,1.53,3.4,5.27,7.35]){
      b('iron',x,2.67,6,.08,.082,2);
      for(const z of [5.2,6.8])b('rust',x,2.87,z,.04,.4,.05);
      if(x<0||x>7)continue;
      b('iron',x,2.6,6,.3,.1,.92);
      b('glow',x,2.54,6,.107,.035,.71);
      for(const z of [5.72,6,6.28])b('iron',x,2.51,z,.27,.026,.046);
    }
    // Directional chevrons on the two blind turns.
    for(const [x,z,s] of [[0,6.96,1],[6.8,5.04,-1]]){
      b('iron',x,1.62,z,1.06,.5,.048);
      for(const dx of [-.3,0,.3])for(const dy of [-.14,.14])
        r('glow',[x+dx-.085*s,1.62+dy,z-.04*s],[x+dx+.085*s,1.62,z-.04*s],.021);
    }
    for(const z of [5.09,6.91])for(const y of [.42,.7]){
      r('rust',[1.24,y,z],[5.56,y,z],.053);
      for(const x of [1.4,2.3,3.4,4.5,5.4])b('iron',x,y,z,.069,.16,.16);
    }
  });
  place('sluice');
  if(!below)return;
  mesh('stairwell',()=>{
    for(let i=0;i<20;i++){
      const z=8.37+.34*i,y=-.18*(i+1);
      b('floor',6.8,y-.145,z,2.18,.29,.34);
      b('rust',6.8,y-.015,z+.16,2,.043,.043);
      for(const x of [5.67,7.93]){
        b('paint',x,y+.65,z,.26,1.38,.34);
        b('plaster',x,y+2.42,z,.26,2.16,.34);
      }
      b('plaster',6.8,y+3.41,z,2,.22,.34);
    }
    for(const x of [5.93,7.67]){
      r('rust',[x,1,8.2],[x,-2.6,15],.044);
      for(let i=0;i<20;i+=3)r('iron',[x,-.18*i-.2,8.24+i*.34],[x,1-.18*i,8.24+i*.34],.025);
    }
    for(const x of [4.89,8.71])b('plaster',x,-1.7,14.98,1.82,4.42,.04);
    b('plaster',6.8,.08,14.98,2,.87,.04);
    for(const i of [2,9,16]){
      const z=8.37+.34*i,y=2.68-.18*i;
      b('iron',6.8,y,z,1.24,.11,.31);
      b('glow',6.8,y-.069,z,1.06,.06,.077);
      lamp(0,y+3.35,z-15,3.7,i===9?redLight:[.27,.64,.72],3.5);
    }
  });
  place('stairwell');
}
const redLight=[1,.098,.036];
