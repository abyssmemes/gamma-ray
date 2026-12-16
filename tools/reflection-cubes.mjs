// Directional visibility and diffuse reflectance for a local specular
// fallback. Reuse the GRI2 bake grid without baking a particular sky.
const side=32;
function direction(face,u,v){
  return [[1,-v,-u],[-1,-v,u],[u,1,v],[u,-1,-v],[u,-v,1],[-u,-v,-1]][face];
}

export function reflectionCubes(hash,boxes,{min,sx,sy,sz,grid,cells,coverage}){
  if(!coverage||!boxes.length||boxes.length>8)throw Error('GRS1 needs GRI2 and 1–8 boxes');
  const bytes=Buffer.alloc(16+boxes.length*(24+6*side*side*4));
  bytes.write('GRS1');bytes.writeUInt32LE(hash,4);
  bytes.writeUInt32LE(boxes.length,8);bytes.writeUInt32LE(side,12);
  let cursor=16+boxes.length*24;
  const dims=[sx,sy,sz];
  for(const [id,box] of boxes.entries()){
    if(!Array.isArray(box)||box.length!==6||!box.every(Number.isFinite)||
       box.slice(3).some((r,i)=>r<.5||r>64||box[i]-r<min[i]||box[i]+r>min[i]+dims[i]/4))
      throw Error('Reflection box must be inside the bake grid');
    box.forEach((x,i)=>bytes.writeFloatLE(x,16+24*id+4*i));
    const centre=box.slice(0,3).map((x,i)=>(x-min[i])*4);
    for(let f=0;f<6;f++)for(let j=0;j<side;j++)for(let i=0;i<side;i++){
      const d=direction(f,2*(i+.5)/side-1,2*(j+.5)/side-1);
      const p=centre.map(Math.floor),step=d.map(Math.sign);
      const delta=d.map(x=>Math.abs(1/x));
      const next=d.map((x,k)=>(p[k]+(x>0?1:0)-centre[k])/x);
      const end=Math.min(...delta.map((v,k)=>4*v*box[k+3]));
      let t=0,trans=1,r=0,g=0,b=0;
      while(t<end&&trans>.004){
        const cell=p[0]+sx*(p[1]+sy*p[2]);
        if(t>0&&coverage[cell]){
          const rgb=cells[grid[cell]],w=trans*coverage[cell]/255;
          r+=w*rgb[0];g+=w*rgb[1];b+=w*rgb[2];trans-=w;
        }
        t=Math.min(...next);
        // Crossing an edge or corner advances every tied axis.
        for(let k=0;k<3;k++)if(next[k]<=t+1e-8){next[k]+=delta[k];p[k]+=step[k];}
        if(p[0]<0||p[0]>=sx||p[1]<0||p[1]>=sy||p[2]<0||p[2]>=sz)break;
      }
      for(const v of [r,g,b,1-trans])bytes[cursor++]=Math.round(255*Math.min(1,Math.max(0,v)));
    }
  }
  return bytes;
}
