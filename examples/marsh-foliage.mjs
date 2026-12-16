import {readModel} from '../tools/foliage-assets.mjs';
import {png} from '../tools/materials.mjs';
import {imagePNG} from './lookout-materials.mjs';

const root='.build/marsh-cc0/';
const {sin,cos,PI,abs,hypot}=Math;
const sat=x=>Math.min(1,Math.max(0,x));
const byte=x=>Math.round(sat(x/255)*255);
const vec=(a,b,t)=>a.map((c,i)=>c+t*b[i]);
const unit=v=>v.map(x=>x/hypot(...v));
const mix=(a,b,f)=>a+(b-a)*f;

// Convert model axes to the same Y-up OBJ used throughout Horizon. Anchor wind at soil height.
function model(write,name){
  const {position:p,normals:n,uv:t,indices:f}=readModel(root+name+'.glb');
  const obj=['mtllib wetland.mtl','usemtl '+name];
  for(let i=0;i<p.length/3;i++){
    obj.push('v '+p[i*3]+' '+(p[i*3+1]+.84)+' '+p[i*3+2],
      'vn '+unit([n[i*3],n[i*3+1],n[i*3+2]]).join(' '),
      'vt '+t[2*i]+' '+(1-t[2*i+1]));
  }
  for(let i=0;i<f.length;i+=3){
    const a=f[i]*2,b=f[i+1]*2,c=f[i+2]*2;
    if(abs((t[b]-t[a])*(t[c+1]-t[a+1])-(t[c]-t[a])*(t[b+1]-t[a+1]))<=1e-10)continue;
    obj.push('f '+[a,b,c].map(k=>Array(3).fill(k/2+1).join('/')).join(' '));
  }
  write(name+'.obj',obj.join('\n'));
}

// Project the clean central parts of two public-domain bark photographs onto
// the cylinder. Recover shallow relief from local contrast, suppressing the
// broad illumination gradient in the original shots.
function bark(save){
  const a=png(root+'norrkila.png'),b=png(root+'silver.png');
  const w=1024,h=2048,channels=3;
  const data=Buffer.alloc(w*h*3),norm=Buffer.alloc(data.length),ao=Buffer.alloc(w*h);
  const luma=new Float32Array(w*h),map=new Float32Array(w*h);
  const at=(x,y)=>(y&(h-1))*w+(x&(w-1));
  const coord=(img,u,v)=>(Math.floor(v*img.h)*img.w+Math.floor(u*img.w))*img.channels;
  for(let y=0;y<h;y++)for(let x=0;x<w;x++){
    const i=y*w+x,u=x/w,v=y/h;
    const t=(v-.306)/.53;
    const s=(u-.615)/.45;
    const blend=sat((.51-abs(s))*8)*sat(Math.min(t,1-t)*8);
    const ax=.522+.61*s;
    const j=coord(a,ax,t);
    const z=v*3+.022*sin(6.283*u)+.008*sin(v*41+u*6.283);
    const k=coord(b,.043+.911*abs((z%2)-1),.18+.574*u);
    const root=sat((v-.72)*4);
    const exposure=1+.73*sat((ax-.52)*3.6)**2;
    for(let c=0;c<3;c++){
      const paper=blend?a.data[j+c]*exposure:0;
      const weathered=b.data[k+c]*[1.39,1.34,1.31][c];
      const rgb=mix(weathered,paper,blend)*(1-root*.45);
      data[i*3+c]=byte((rgb-152)*1.13+145);
    }
    luma[i]=(data[i*3]+2*data[i*3+1]+data[i*3+2])/1020;
  }
  for(let y=0;y<h;y++)for(let x=0;x<w;x++){
    const i=y*w+x;
    let mean=0;
    for(const d of [2,5,12,27]){
      mean+=luma[at(x-d,y)]+luma[at(x+d,y)]+luma[at(x,y-d)]+luma[at(x,y+d)];
    }
    const relief=luma[i]-mean/16;
    map[i]=.38+.57*relief+.06*(luma[i]-.7);
    ao[i]=byte(250+230*Math.min(0,relief)-38*(1-luma[i])**2);
  }
  for(let y=0;y<h;y++)for(let x=0;x<w;x++){
    const normal=unit([2*(map[at(x-1,y)]-map[at(x+1,y)]),2*(map[at(x,y+1)]-map[at(x,y-1)]),1]);
    for(let j=0;j<3;j++)norm[3*(y*w+x)+j]=byte(normal[j]*127.5+127.5);
  }
  save('birchScan',{w,h,channels,data});
  save('birchScan-n',{w,h,channels,data:norm});
  save('birchScan-ao',{w,h,channels:1,data:ao});
  return (u,v)=>map[at(Math.floor(w*u),Math.floor(h*(1-v)))];
}

export function foliageMaps(write){
  model(write,'typha');
  const leaves=png(root+'LeafSet015_1K-JPG_Color.png'),mask=png(root+'LeafSet015_1K-JPG_Opacity.png');
  const normal=png(root+'LeafSet015_1K-JPG_NormalGL.png');
  if(leaves.channels!==4||mask.w!==leaves.w||mask.h!==leaves.h)throw Error('Expected RGBA leaves');
  for(let i=0;i<leaves.w*leaves.h;i++){
    leaves.data[i*4+3]=mask.data[i*mask.channels];
    const z=i*normal.channels+2;
    normal.data[z]=Math.max(128,normal.data[z]);
  }
  const save=(name,img)=>write(name+'.png',imagePNG(img.w,img.h,img.channels,img.data));
  save('autumn',leaves);save('autumn-n',normal);
  return bark(save);
}

// Map the lower trunk continuously. Curl the paper-thin edges away from
// the supporting rings while keeping each strip attached along one edge.
export function birchShell(tri,height){
  const point=(u,v,d=0)=>{
    const a=u*2*PI,y=v*4.6-.14;
    const taper=.42-.035*y+.07*Math.exp(-y*2.7);
    const root=.135*Math.exp(-Math.max(y,0)*2.4)*(.5+.5*cos(7*a+.55*sin(y*4)))**3;
    const grain=a+.077*sin(3*y+2*a)+.036*cos(5*y-4*a);
    const r=taper+root+.025*sin(grain*5-y)+.009*sin(grain*11+y*1.63)+.074*(height(u,v)-.38)+d;
    return [-.059-.203*y+.033*sin(y*2.42)+r*cos(a),y,-.133+.018*sin(3.12*y)+r*sin(a)];
  };
  // Interpolate vertex normals across neighbouring faces, including the UV seam.
  function smooth(u,v){
    const a=vec(point(u,v+.007),point(u,v-.007),-1);
    const b=vec(point(u+.011,v),point(u-.011,v),-1);
    const n=unit([a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]]);
    // Keep the broad light gradient round while the normal map carries
    // the fine grain. Preserve the stronger ridges at soil level.
    const angle=2*PI*u;
    return unit(vec(n,[cos(angle),.203*cos(angle),sin(angle)],.54*sat(6*v)));
  }
  function panel(sample,n,m){
    for(let j=0;j<m;j++)for(let k=0;k<n;k++){
      const q=[[k,j],[k,j+1],[k+1,j+1],[k+1,j]].map(([x,y])=>sample(x/n,y/m));
      const p=q.map(c=>point(...c)),uv=q.map(c=>c.slice(0,2));
      const normals=q.map(([u,v,d=0])=>unit(vec(smooth(u,v),[0,-1,0],d*35)));
      for(const f of [[0,1,2],[0,2,3]])tri('birchScan',...f.map(i=>p[i]),f.map(i=>uv[i]),f.map(i=>normals[i]));
    }
  }
  panel((u,v)=>[u,v],96,198);
  let seed=421;
  const rnd=()=>((seed=Math.imul(1664525,seed)+1013904223>>>0)/4294967296);
  for(let i=0;i<205;i++){
    const u=rnd(),v=.05+.89*rnd(),w=.019+.094*rnd(),h=.006+.024*rnd();
    const tilt=(rnd()-.5)*.014,phase=rnd()*2*PI;
    // Anchor both corners. Turn the lip back down after the crest.
    panel((t,s)=>{
      const curl=.12+sin(t*PI)**.54*(.68+.17*sin(9*t+phase)+.08*cos(22*t));
      return [u+t*w,v+h*s*(1-.45*s*s)*curl+tilt*t+.0007*sin(t*16),
        -.003+.006*s+h*1.94*s*s*curl];
    },8,4);
  }
}

// Fold each leaf along its midrib, then bend and twist towards its tip.
export function dryLeaf(tri,origin,axis,across,normal,index,ground=false,crown=false){
  const [left,right,bottom,top,petiole]=[[19,337,480,19,154],[367,641,468,9,493],[653,987,485,39,816]][index%3];
  const rows=crown?2:ground?4:7,cols=ground||crown?2:4;
  function vertex(x,y){
    const s=x/cols,t=y/rows,k=2*s-1;
    const fold=.135*abs(k)*sin(PI*t)+.144*t*t+.084*k*t;
    const z=ground?fold*.23:fold;
    const p=vec(vec(vec(origin,axis,t),across,k+(mix(left,right,.5)-petiole)*2/(right-left)),normal,z);
    return [p,[mix(left,right,s)/1024,1-mix(bottom,top,t)/1024]];
  }
  for(let x=0;x<cols;x++)for(let y=0;y<rows;y++){
    const q=[vertex(x,y),vertex(x+1,y),vertex(x+1,y+1),vertex(x,y+1)];
    for(const f of [[0,1,2],[0,2,3]])tri(ground?'litter':'autumn',...f.map(i=>q[i][0]),f.map(i=>q[i][1]),ground?[0,1,0]:undefined);
  }
}
