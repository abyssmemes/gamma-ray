// Offline converter. Rows run from -Z to +Z, columns from -X to +X.
import {openSync,closeSync,readFileSync,writeSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

export function pack(input,output,scale,base){
  const src=readFileSync(input);
  const width=Math.sqrt(src.length/2),n=(width-1)/32;
  if(!Number.isInteger(n)||n<1||n>256||(n&(n-1)))
    throw Error('Expected little endian R16 square, 33, 65, 129, ... 8193 samples per side');
  scale=Math.fround(scale);base=Math.fround(base);
  if(!(scale>0&&base>=-10000&&base+65535*scale<=10000))
    throw Error('Invalid elevation range');
  const header=Buffer.alloc(16);
  header.write('GRH1');
  header.writeUInt32LE(width,4);
  header.writeFloatLE(scale,8);
  header.writeFloatLE(base,12);
  const fd=openSync(output,'wx');
  let pages=0;
  const block=Buffer.alloc(37*37*2);
  const write=data=>{if(writeSync(fd,data)!==data.length)throw Error('Partial terrain write');};
  try{
    write(header);
    for(let count=1;count<=n;count*=2){
      const step=n/count;
      for(let z=0;z<count;++z)for(let x=0;x<count;++x){
        let off=0;
        for(let j=-2;j<=34;++j){
          const row=Math.min(width-1,Math.max(0,(32*z+j)*step))*width;
          for(let i=-2;i<=34;++i){
            const col=Math.min(width-1,Math.max(0,(32*x+i)*step));
            const b=2*(row+col);
            block[off++]=src[b];block[off++]=src[b+1];
          }
        }
        write(block);
        ++pages;
      }
    }
  }finally{closeSync(fd);}
  return {width,pages,bytes:header.length+pages*block.length};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  if(process.argv.length!==6)throw Error('node tools/pack-horizon.mjs input.r16 output.grh metresPerUnit baseMetres');
  console.log(pack(process.argv[2],process.argv[3],Number(process.argv[4]),Number(process.argv[5])));
}
