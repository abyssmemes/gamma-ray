// Deterministic, tileable surface samples for the lookout. No external assets.
import {deflateSync,crc32} from 'node:zlib';
function chunk(type,data){
  const out=Buffer.alloc(12+data.length);
  out.writeUInt32BE(data.length);out.write(type,4);data.copy(out,8);
  out.writeUInt32BE(crc32(out.subarray(4,-4)),out.length-4);
  return out;
}
export function imagePNG(w,h,channels,bytes){
  const head=Buffer.alloc(13);
  head.writeUInt32BE(w);head.writeUInt32BE(h,4);head[8]=8;head[9]=channels===4?6:channels===3?2:0;
  const row=w*channels,scan=Buffer.alloc(h*(row+1));
  for(let y=0;y<h;y++)bytes.copy(scan,y*(row+1)+1,row*y,row*(y+1));
  return Buffer.concat([Buffer.from('89504e470d0a1a0a','hex'),chunk('IHDR',head),
    chunk('IDAT',deflateSync(scan,{level:2})),chunk('IEND',Buffer.alloc(0))]);
}
const frac=x=>x-Math.floor(x),wave=x=>Math.sin(2*Math.PI*x);
const byte=x=>Math.max(0,Math.min(255,Math.round(x)));
function hash(i,j){
  let a=Math.imul(i,15374537)^Math.imul(j,19349663);
  a=Math.imul(a^(a>>>16),0x7feb352d);
  return ((a^(a>>>15))>>>0)/4294967296;
}
export function finish(write,name,n,kind){
  const size=n*n,relief=new Float32Array(size),maps={
    map_Kd:Buffer.alloc(size*3),norm:Buffer.alloc(size*3),map_Pr:Buffer.alloc(size),map_AO:Buffer.alloc(size)
  };
  if(kind==='roof')maps.map_Pm=Buffer.alloc(size);
  for(let i=0;i<size;i++){
    const x=i%n,y=Math.floor(i/n),u=x/n,v=y/n;
    const grit=hash(x,y)-.5,wash=wave(2*u+wave(v))*.4+wave(3*v+wave(u))*.4;
    let rgb,ao,h,rough;
    if(kind==='stone'){
      const a=v*10+.03*wash+.023*grit,row=Math.floor(a),b=u*5+.5*(row&1)+.02*wash+.018*grit;
      const edge=Math.min(Math.min(frac(a),1-frac(a)),2*Math.min(frac(b),1-frac(b)));
      const k=Math.min(1,edge*9),tone=hash((Math.floor(b)+5)%5,(row+10)%10);
      const value=110+tone*80+grit*31+wash*16;
      rgb=[value+9,value+4,value-6].map(t=>t*k+84*(1-k));
      ao=.54+k*.46;h=.052*k+.012*grit+.01*tone;rough=.87+.13*grit;
    }else if(kind==='roof'){
      const rib=frac(u*9),joint=frac(v*3);
      const seam=Math.min(rib,1-rib),fold=Math.max(0,1-seam*14);
      const exposed=seam<.012||joint<.013||grit+.42*wash>.742;
      const value=1+.09*wash+.09*grit+.07*wave(19*u);
      rgb=exposed?[143,137,126]:[171*value,63*value,39*value];
      ao=.98-.3*fold;h=.09*fold+.02*joint;rough=exposed?.31:.54+.11*wash+.09*grit;
      maps.map_Pm[i]=exposed?230:8;
    }else{
      const board=v*13,row=Math.floor(board),a=hash(row,17);
      const grain=wave(180*v+1.6*wave(u+2*v)+.64*wave(7*u+3*v));
      const edge=Math.min(frac(board),1-frac(board));
      const k=Math.min(1,edge*22);
      const value=(.71+.37*a+.075*grain+.1*grit+.07*wash)*(.46+.54*k);
      rgb=[178*value,105*value,53*value];
      ao=.49+.51*k;h=.024*k+.004*grain+.005*grit;rough=.69+.16*grain;
    }
    relief[i]=h;
    maps.map_Kd.set(rgb.map(byte),3*i);
    maps.map_AO[i]=byte(255*ao);maps.map_Pr[i]=byte(255*rough);
  }
  const at=(x,y)=>relief[((n+y)%n)*n+(x+n)%n];
  for(let y=0;y<n;y++)for(let x=0;x<n;x++){
    const a=(at(x-1,y)-at(x+1,y))*n/10,b=(at(x,y+1)-at(x,y-1))*n/10;
    const scale=127.5/Math.hypot(a,b,1);
    maps.norm.set([byte(127.5+a*scale),byte(127.5+b*scale),byte(127.5+scale)],3*(y*n+x));
  }
  return Object.entries(maps).map(([key,buffer])=>{
    const path=name+'-'+key+'.png';
    write(path,imagePNG(n,n,buffer.length/size,buffer));
    return key+' '+path;
  }).join('\n');
}
