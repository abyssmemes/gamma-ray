// Data-only reader for the supplied 15.11.2024 installer. Its trailing INI
// index gives the original offsets, byte lengths and checksums of the DBs.
import {readSync,writeSync,fstatSync,openSync,closeSync,mkdirSync,renameSync,existsSync,writeFileSync} from 'node:fs';
import {crc32} from 'node:zlib';
import {join,resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
const destination=fileURLToPath(new URL('../.build/local-packs/guns',import.meta.url));
export function inventory(ini,end){
  const files=[],names=new Set();
  if(!ini.includes('build_id=Build 15.11.2024\r\n')||!ini.includes('files_count=59\r\n'))throw Error('Unsupported build');
  const entries=[...ini.matchAll(/^\[file_(\d+)\]\r\npath=([^\r\n]+)\r\noffset=(\d+)\r\nsize=(\d+)\r\ncrc32=([0-9a-fA-F]{8})\r\n/gm)];
  if(entries.length!==59)throw Error('Incomplete content table');
  let previous=0;
  for(const [index,m] of entries.entries()){
    const [,id,path,pos,bytes,checksum]=m;
    const start=Number(pos),size=Number(bytes);
    if(+id!==index||start<previous||size<1||start+size>end||!Number.isSafeInteger(start+size))throw Error('Invalid payload range');
    previous=start+size;
    const name=path.match(/^patches\\(guns_data_(?:camanims|hands|meshes(?:_[a-z]+)?|textures_(?:common|wpn_[a-z_0-9]+))\.db)$/)?.[1];
    if(!name)continue;
    if(names.has(name))throw Error('Duplicate archive');
    names.add(name);
    files.push({name,start,size,crc:parseInt(checksum,16)});
  }
  if(files.length!==22)throw Error('Unexpected archive list '+files.length);
  return files;
}
function readAt(fd,pos,n){
  const b=Buffer.alloc(n);
  if(readSync(fd,b,0,n,pos)!==n)throw Error('Incomplete package');
  return b;
}
function stage(path){
  if(!path)throw Error('Pass the local installer path');
  if(existsSync(destination))throw Error('Asset library already exists');
  const fd=openSync(path,'r');
  try{
    const end=fstatSync(fd).size-8;
    const start=Number(readAt(fd,end,8).readBigUInt64LE());
    if(!Number.isSafeInteger(start)||start<1||start>=end||end-start>65536)throw Error('Bad index');
    const entries=inventory(readAt(fd,start,end-start).toString('latin1'),start);
    const temp=destination+'-stage-'+process.pid;
    mkdirSync(temp,{recursive:true});
    for(const entry of entries){
      const head=readAt(fd,entry.start,159);
      if(head.readUInt32LE(0)!==666||!head.toString('ascii').includes('entry_point = $fs_root$\\gamedata\\'))throw Error('Bad root '+entry.name);
      const out=openSync(join(temp,entry.name),'wx');
      let sum=0;
      try{
        for(let i=0;i<entry.size;){
          const data=readAt(fd,entry.start+i,Math.min(4194304,entry.size-i));
          if(writeSync(out,data)!==data.length)throw Error('Incomplete output');
          sum=crc32(data,sum);i+=data.length;
        }
        if(sum!==entry.crc)throw Error('CRC mismatch '+entry.name);
      }finally{closeSync(out);}
    }
    writeFileSync(temp+'-manifest.json',JSON.stringify(entries,null,2));
    renameSync(temp,destination);renameSync(temp+'-manifest.json',destination+'-manifest.json');
    console.log('Visual archives',entries.length,'bytes',entries.reduce((s,a)=>s+a.size,0));
  }finally{closeSync(fd);}
}
if(process.argv[1]&&resolve(process.argv[1])===fileURLToPath(import.meta.url))stage(process.argv[2]);
