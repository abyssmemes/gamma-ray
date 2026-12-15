// Local metres: x across the road, y up, s along the route (initial view on Zaton).
import {mkdirSync,writeFileSync,renameSync} from 'node:fs';
import {join} from 'node:path';
import {pathToFileURL} from 'node:url';
export const cuts=[-4,4,9,16];
export const levels=[20.55,24.2];
export const toWorld=([x,y,s])=>[255.703-.96*x-.28*s,y,549+.28*x-.96*s].map(Math.fround);
export const colors=['545653','847c6d','763f2c','d59943','394340','a4a28a'];
export function mesh(index){
  const a=cuts[index], b=cuts[index+1], [floor,top]=levels;
  const vertices=[], faces=[];
  // Omit the hidden end caps at shared edges so a moving body never hits a vertical lip.
  function block(x0,x1,y0,y1,z0,z1,mat,continuous=false){
    if(!(x0<x1&&y0<y1&&z0<z1))throw Error('Degenerate block');
    const i=vertices.length;
    for(const z of [z0,z1])for(const y of [y0,y1])for(const x of [x0,x1])vertices.push(toWorld([x,y,z]));
    function quad(p,q,r,t){faces.push([p+i,q+i,r+i,mat],[p+i,r+i,t+i,mat]);}
    quad(2,6,7,3);quad(0,1,5,4);
    quad(0,4,6,2);quad(1,3,7,5);
    if(!continuous||index===0)quad(0,2,3,1);
    if(!continuous||index===2)quad(4,5,7,6);
  }
  const span=(x0,x1,y0,y1,m)=>block(x0,x1,y0,y1,a,b,m,true);
  span(-4.5,4.5,top-.38,top,0);
  span(-4.5,4.5,floor-.25,floor,1);
  for(const sign of [-1,1]){
    const pair=(u,v)=>sign>0?[u,v]:[-v,-u];
    span(...pair(4.02,4.48),top,top+.24,1);
    span(...pair(4.15,4.27),top+.94,top+1.04,2);
    span(...pair(4.17,4.25),top+.53,top+.6,4);
    span(...pair(3.67,4.35),top-.75,top-.38,4);
    for(let s=a+.5;s<b;s+=2){
      block(...pair(4.12,4.3),top+.24,top+.94,s-.075,s+.075,2);
      block(...pair(4.10,4.32),top+.76,top+.89,s-.085,s+.085,3);
    }
    // A covered gallery with a pair of openings in the side walls.
    if(index===1){
      for(const [l,r] of [[a,a+.95],[b-.95,b]])block(...pair(3.5,4.4),floor,top-.75,l,r,1);
      block(...pair(3.5,4.4),floor,floor+.95,a+.95,b-.95,1);
      block(...pair(3.5,4.4),floor+2.35,top-.75,a+.95,b-.95,1);
    }else{
      block(...pair(3.62,4.3),floor-2,top-.75,a+.5,a+1.2,1);
      block(...pair(3.62,4.3),floor-2,top-.75,b-1.2,b-.5,1);
    }
  }
  return {vertices,faces};
}
export function encode(index,{vertices,faces}){
  const bytes=Buffer.alloc(16+vertices.length*12+faces.length*16);
  bytes.write('GRP2');bytes.writeUInt32LE(index,4);
  bytes.writeUInt32LE(vertices.length,8);bytes.writeUInt32LE(faces.length,12);
  let p=16;
  for(const v of vertices)for(const x of v){bytes.writeFloatLE(x,p);p+=4;}
  for(const f of faces)for(const x of f){bytes.writeUInt32LE(x,p);p+=4;}
  return bytes;
}
export function build(dir,exportDir){
  mkdirSync(dir,{recursive:true});
  const obj=['mtllib Crossing.mtl'],mtl=[];
  colors.forEach((hex,i)=>mtl.push('newmtl surface'+i,'Kd '+hex.match(/../g).map(x=>parseInt(x,16)/255).join(' ')));
  let offset=1;
  for(let i=0;i<3;i++){
    const part=mesh(i),file=join(dir,'gamma-seam-'+i+'.grp');
    writeFileSync(file+'.tmp',encode(i,part));
    renameSync(file+'.tmp',file);
    obj.push('o span_'+i);
    for(const [x,y,z] of part.vertices)obj.push('v '+[x,y,-z].join(' '));
    let last=-1;
    for(const [a,b,c,m] of part.faces){
      if(last!==m)obj.push('usemtl surface'+m);
      last=m;
      obj.push('f '+[a+offset,c+offset,b+offset].join(' '));
    }
    offset+=part.vertices.length;
  }
  if(exportDir){
    mkdirSync(exportDir,{recursive:true});
    writeFileSync(join(exportDir,'Crossing.obj'),obj.join('\n')+'\n');
    writeFileSync(join(exportDir,'Crossing.mtl'),mtl.join('\n')+'\n');
  }
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href)
  build(process.argv[2]||'.build/cop',process.argv[3]);
