// The scanned walking scene. Everything below lives in bank coordinates.
// Keep its random sequence independent of the rest of the marsh.
export function shoreline({place,mesh,rod,tri,box,iron,wood,objects}){
  let state=94811;
  const random=()=>((state=Math.imul(1664525,state)+1013904223>>>0)/4294967296);
  const range=(a,b)=>a+random()*(b-a);
  const {cos,sin,PI}=Math;
  // Separate the two banks in depth. In particular, leave sky either side
  // of the upper wheel but hide its feet and the bases of the buildings.
  for(const o of objects){
    const dx=o.position[0]+74,dz=o.position[2]+780;
    const x=dx*cos(.14)-dz*sin(.14),z=dx*sin(.14)+dz*cos(.14);
    if(o.mesh==='pads.obj'){
      o.scale*=.63;
      o.position[1]=-.001;
    }
    if(o.mesh==='block.obj'&&x>0){
      o.scale*=.81;
      o.yaw-=18;
      if(x<50)o.position[0]-=4.8;
    }
    if(o.mesh==='wheel.obj'){o.yaw+=14;o.scale*=.95;}
    if(o.mesh==='splinters.obj')o.scale*=.92;
    if(z>6&&z<24&&x/z>-.1&&x/z<.65&&o.mesh==='thicket.obj')o.scale*=.74;
  }
  // The two trunk scans share a profile. Offset the smaller fork to
  // open a narrow backlit slit and keep its root and crown aligned.
  for(const o of objects){
    const dx=o.position[0]+74,dz=o.position[2]+780;
    const x=dx*cos(.14)-dz*sin(.14),z=dx*sin(.14)+dz*cos(.14);
    if(Math.abs(x+3.56)<.01&&Math.abs(z-4.52)<.01){
      o.position[0]+=.51;o.position[2]+=.84;o.scale*=.81;
    }
  }
  for(const [x,z,h] of [[.287,46,10.4],[.326,48,8.4],[.369,52,9.3],[.711,53,11.6],
    [.739,53,10.3],[.779,51,8.4],[.803,57,11.3],[.145,39,8.8],[.117,38,7.6]]){
    place('poplar',x*z,-.25,z,h/15,random()*360);
  }
  for(let i=0;i<64;i++){
    const z=range(34,57),ratio=range(.04,.94);
    const h=range(.084,.15)+.02*cos(31*ratio);
    place(i%3?'alder':'copse',z*ratio,-.27,z,z*h/10.8,random()*360);
  }
  // Layered groups of upright poplars rather than an even row of spires.
  for(const [x,z,h] of [[.361,55,9.4],[.708,54,13.3],[.747,50,10.3],[.143,39,8.5]]){
    for(let j=0;j<5;j++)place('poplar',x*z+range(-.58,.58),-.18,z+range(-1,1),h*range(.051,.066),360*random());
  }
  for(let i=0;i<26;i++){
    const z=range(27,39),x=z*range(.18,.89),k=x/z;
    const h=range(.114,.165)+.023*cos(28*k);
    place('copse',x,-.1,z,(h*z+1.35)/10,2*Math.floor(180*random()));
  }
  // A low crescent of half-submerged roots and reeds across the channel.
  // The gap on the right follows the receding water, even from the pier.
  for(let j=0;j<27;j++){
    const x=range(-2.7,4.8),z=14.2+.17*x*x+range(-1.55,1.55);
    place('sedge',x,-.12,z,range(.57,1.06),random()*360);
    if(j%5===1)place('bank',x,-.39,z,1.55,random()*360);
  }
  for(const [x,z,s] of [[-2.18,8.3,.79],[-1.09,8.9,.66],[-.49,9.4,.46],
    [2.95,6.5,.63],[2.41,4.58,.75],[2.13,3.45,.91],[1.67,2.15,.84],[1.46,1.61,.54]]){
    place('rush0',x,-.11,z,s,random()*360);
    place('arcs',x+.14,-.09,z,s*.85,random()*360);
  }
  // Thin elliptical mats of duckweed. Satellites follow the same current
  // as their parent patch, leaving broad, uninterrupted reflective areas.
  mesh('duckweed',()=>{
    for(let i=0;i<345;i++){
      const t=random()*2*PI,k=random()**.7;
      const x=k*cos(t),z=k*sin(t)*.35+sin(x*5)*.075;
      const size=range(.012,.043)*(1-.37*k);
      const y=range(.002,.006);
      const point=a=>[x+cos(a)*size,y+.001*sin(a),z+.78*sin(a)*size];
      const mat=random()<.64?'floating_pad':random()<.55?'floating_olive':'floating_moss';
      for(let j=1;j<6;j++)tri(mat,point(0),point(j*.86),point((j+1)*.86),undefined,[0,1,0]);
    }
  });
  for(const [x,z,s] of [[-.04,3.65,.37],[.55,3.06,.48],[1.02,2.59,.43],[-.85,5.74,1.13],
    [1.68,4.82,.76],[-.55,6.77,.64],[.12,5.12,.39],[1.95,7.09,1.07],[2.86,8.8,1.04]]){
    for(let i=0;i<6;i++){
      const d=range(-.86,.86)*s;
      place('duckweed',x+d,0,z-.18*d+range(-.55,.54)*s,s*range(.21,.71),range(-40,79));
    }
  }
  for(const [x,z,s] of [[-3.19,3.05,.93],[-2.93,4.15,.87],[1.34,1.85,.68],[1.93,2.57,.56]]){
    place('arcs',x,-.24,z,s,random()*360);
  }
  for(let i=0;i<12;i++){
    const z=range(7,18);
    place('silver',-range(.23,.49)*z,-.37,z,range(.41,.88),random()*360);
  }
  mesh('wreck',()=>{
    // Damp little fans of bracket fungi growing out of the left trunk.
    for(const [x,y,z,r] of [[-3.68,1.46,3.49,.106],[-3.64,1.36,3.48,.071],
      [-3.72,1.32,3.48,.083],[-3.52,1.29,3.46,.053]]){
      const at=(j,t)=>[x+1.34*r*Math.sin(j*.157)*t,y+.032*(1-t*t)+.003*sin(j*3.7),
        z-r*(.95+Math.cos(j*.157))*t];
      for(let j=-10;j<10;j++){
        const a=at(j,.92),b=at(j+1,.92),u=at(j,1),v=at(j+1,1);
        tri('bronze',[x,y+.035,z+.31],a,b);
        tri('straw',a,u,v);tri('straw',a,v,b);
        tri('peat',[x,y-.035,z+.29],u,v);
      }
    }
    // Torn ends of the right rail lean down into the water.
    rod(iron,[-.83,-.13,3.78],[-.71,.79,3.58],.026,.023,11);
    rod(iron,[-.52,-.16,4.28],[-.54,.52,4.14],.026,.021,10);
    rod(iron,[-.71,.79,3.58],[-.54,.52,4.14],.024,.021,10);
    for(let i=0;i<7;i++){
      const x=range(-.92,-.51),z=range(3.48,4.16),s=range(.35,.8);
      box(wood,[x,.045+i*.008,z],s,.034,range(.029,.093),range(-.82,.13));
    }
    for(let i=0;i<24;i++){
      const a=range(-1.82,-.52),z=range(3.9,4.4);
      rod('twig',[a,-.055,z],[a+range(-.13,.13),range(.08,.39),z+.14],.009,.002,4);
    }
  });
  place('wreck');
  // Broken strips of bark, moss and fallen leaves snagged in the margins.
  mesh('wrack',()=>{
    for(let j=0;j<180;j++){
      const x=range(-.5,.5),z=range(-.12,.12),h=range(0,.013),r=range(.009,.05);
      const c=random()<.7?'moss':'olive';
      for(let i=0;i<5;i++){
        const a=i*2*PI/5,b=(i+1)*2*PI/5;
        tri(c,[x,h+r*.78,z],[x+cos(a)*r,h,z+sin(a)*r*.64],[x+cos(b)*r,h,z+sin(b)*r*.64],undefined,[0,1,0]);
      }
    }
  });
  for(const [x,z,s] of [[-2.27,1.5,.74],[-2.24,2.1,.93],[1.72,1.3,.76],[2.05,1.87,.97],[2.47,2.58,.94]]){
    place('deadwood',x,.13,z,s*.82,random()*360);
    place('fernScan',x,.12,z,s*.67,random()*360);
  }
}
