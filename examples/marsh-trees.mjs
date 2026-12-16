// Local, Y-up crowns. Every fork starts at an actual joint on the parent.
// Keep the random stream independent of the rest of the environment.
import {dryLeaf} from './marsh-foliage.mjs';

const {sin,cos,PI,hypot}=Math;
const add=(a,b,k=1)=>a.map((x,i)=>x+b[i]*k);
const scale=(a,k)=>a.map(x=>x*k);
const unit=a=>scale(a,1/hypot(...a));
const cross=([x,y,z],[a,b,c])=>[y*c-z*b,z*a-x*c,x*b-y*a];
const radial=(a,y=0)=>[cos(a),y,sin(a)];

// Parallel-transport the section along a tapering spine. The seam uses the
// same position and normal with separate U coordinates on the last face.
function limb(tri,mat,path,radius,tip,sides,phase,broken=false){
  let last,side=[0,0,1],length=0;
  const tiles=Math.max(.45,2*PI*radius);
  for(let i=0;i<path.length;i++){
    const p=path[i],a=path[Math.max(0,i-1)],b=path[Math.min(path.length-1,i+1)];
    const axis=unit(add(b,a,-1)),across=unit(cross(axis,side));
    side=unit(cross(across,axis));
    const t=i/(path.length-1),r=radius+(tip-radius)*t;
    length+=hypot(...add(p,a,-1));
    const ring=[];
    for(let j=0;j<=sides;j++){
      const u=j/sides,angle=u*2*PI;
      const n=add(scale(side,cos(angle)),across,sin(angle));
      const grain=1+.079*sin(5*angle+t*3+phase)+.04*cos(3*angle-t*2);
      const chip=broken&&i===path.length-1?tip*(.22*sin(5*angle)+.13*cos(7*angle)+.3*sin(angle)):0;
      ring.push({p:add(add(p,n,r*grain),axis,chip),n,uv:[u,phase+(length+chip)/tiles]});
      if(i&&j){
        const quad=[last[j-1],last[j],ring[j],ring[j-1]];
        for(const f of [[0,1,2],[0,2,3]])
          tri(mat,...f.map(k=>quad[k].p),f.map(k=>quad[k].uv),f.map(k=>quad[k].n));
      }
    }
    last=ring;
  }
  if(broken){
    const end=path.at(-1),axis=unit(add(end,path.at(-2),-1));
    const centre=add(end,axis,-tip*.39);
    for(let i=0;i<sides;i++){
      const uv=k=>[.32+.065*cos(k*2*PI/sides),.42+.065*sin(k*2*PI/sides)];
      tri('twig',centre,last[i].p,last[i+1].p,[[.32,.42],uv(i),uv(i+1)]);
    }
  }
}

export function growTree(tri,birch){
  let seed=birch?7134:12171;
  const random=()=>((seed=Math.imul(1664525,seed)+1013904223>>>0)/4294967296);
  const wood=birch?'birchScan':'willowBark';
  const stem=y=>birch?
    [-.059-.203*y+.033*sin(y*2.42),y,-.133+.018*sin(3.12*y)]:
    [.16*y+.069*sin(y*1.84),y,.105*sin(y*1.43)];
  function leaf(p,angle){
    const size=.067+random()*.084;
    const axis=unit(radial(angle,-.62-random()*2.3));
    const across=unit(cross(axis,radial(angle+random()*1.8)));
    dryLeaf(tri,p,scale(axis,size),scale(across,size*.33),scale(cross(across,axis),size),
      Math.floor(random()*3),false,true);
  }
  function fork(base,angle,rise,length,r,level){
    const path=[base],steps=level===2?8:level===1?5:4;
    const lean=random()-.5;
    for(let i=1;i<=steps;i++){
      const t=i/steps;
      const dy=rise+(random()-.5)*.4+(level===2?.42*t:-(birch?1.26:1.85)*t*t);
      const dir=unit(radial(angle+lean*t+.18*sin(i*2.3+angle),dy));
      path.push(add(path[i-1],dir,length/steps));
    }
    limb(tri,level===2?wood:'twig',path,r,r*(level===2?.15:.09),[3,5,10][level],random());
    for(let i=2;i<=steps;i++){
      const azimuth=angle+(i%2?1:-1)*(.38+random()*1.1);
      if(level>0){
        fork(path[i],azimuth,random()*.85-.24,length*(.28+.31*random()),r*(.36-.16*i/steps),level-1);
      }else if(random()<(birch?.68:.38))leaf(path[i],azimuth);
    }
  }
  // The first ring overlaps the bark shell. Start low branches on the
  // shell itself and grow the upper ones from the extended leader.
  const start=birch?4.05:7.45,top=birch?13.5:14.6;
  const spine=Array.from({length:19},(_,i)=>{
    const t=i/18,y=start+(top-start)*t;
    return add(stem(y),[.44*sin(t*5),0,.38*sin(t*8)],t);
  });
  limb(tri,wood,spine,birch?.265:.158,.013,19,0);
  for(let i=0;i<18;i++){
    const t=i/18,base=i<4?stem(2.75+i*(birch?.38:1.28)):spine[i-3];
    const angle=2.39996*i+(birch?2.93:.54)+.26*random();
    const span=(birch?2.85:3.12)*(1-.58*t*t)*(.73+.41*random());
    fork(base,angle,.27+.48*t+.43*random(),span,.108*(1-.75*t),2);
  }
  // Buttresses and short broken limbs break up the near silhouette.
  for(let i=0;i<7;i++){
    const a=2*PI*i/7,reach=.76+random()*.62;
    const path=[stem(.76),add(stem(.43),radial(a),.29),add(stem(.21),radial(a+.06),.51),
      add(stem(.07),radial(a-.12),reach*.73),add(stem(-.15),radial(a-.18),reach)];
    limb(tri,'willowBark',path,.175,.042,11,random());
  }
  const knots=birch?[[1.8,3.78,.09,.405],[2.55,2.98,.061,.49]]:[[1.28,5.12,.084,.52],[2.52,3.85,.115,.47]];
  for(const [y,a,size,reach] of knots){
    const dir=radial(a,.47),p=stem(y);
    const path=[p,add(p,dir,reach*.68),add(p,dir,reach*.85),add(p,dir,reach)];
    limb(tri,'willowBark',path,size*1.52,size*.65,18,random(),true);
  }
}
