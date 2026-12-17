import {readFileSync} from 'node:fs';
import {join} from 'node:path';
import {pathToFileURL} from 'node:url';

// The standalone legs use different tick origins. Check the actual actor
// position across the joins as well as within each trace.
export function through(log,files){
  if((log.match(/Gamma pass: new actor on Zaton road/g)||[]).length!==1||
     !log.includes('Gamma pass: arrived')||!log.includes('Gamma transit: arrived')||
     !log.includes('Gamma crossing: blocked probes 0')||log.includes('Gamma tour:'))
    throw Error('Missing continuous route markers');
  const stages=[-1,1,0,5,2];
  let phase=0,last=null,distance=0,maximum=0,count=0,unsupported=0;
  const joins=[];
  for(const [i,file] of files.entries()){
    const lines=file.trim().split(/\r?\n/);
    const columns=lines.shift().split(',');
    if(lines.length<2)throw Error('Empty route');
    let lastTick=null;
    for(const line of lines){
      const row=line.split(',');
      function field(key){
        const v=row[columns.indexOf(key)];
        if(!v||!Number.isFinite(+v))throw Error('Invalid field '+key);
        return +v;
      }
      const p={id:field('actor'),x:field('x'),y:field('y'),z:field('z')};
      const tick=field(i?'tick':'frame');
      const owner=field(i?'package':'owner');
      if(lastTick!==null&&tick!==lastTick+1)throw Error('Missing input tick '+tick);
      if(last){
        const step=Math.hypot(p.x-last.x,p.y-last.y,p.z-last.z);
        if(p.id!==last.id||step>1)throw Error('Discontinuity at leg '+i+' tick '+tick);
        if(lastTick===null)joins.push(step);
        maximum=Math.max(maximum,step);
        distance+=step;
      }else if(owner!==-1||Math.abs(p.z+348)>2)throw Error('Not on Zaton');
      if(owner===-99)unsupported++;
      if(phase+1<stages.length&&owner===stages[phase+1])++phase;
      last=p;lastTick=tick;count++;
    }
    if(i===1){
      const final=lines.at(-1).split(',');
      if(+final[columns.indexOf('total')]-Number(final[columns.indexOf('node')])>2)
        throw Error('Outside the approach');
    }
    if(i===2&&+lines.at(-1).split(',')[columns.indexOf('package')]!==2)throw Error('Outside Pripyat');
  }
  if(files.length!==3||phase!==4||distance<2000||joins.length!==2)throw Error('Missing region');
  return {actor:last.id,frames:count,metres:distance,maxStep:maximum,joins,stages,unsupported};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const read=name=>readFileSync(join(process.argv[2],name),'utf8');
  console.log(JSON.stringify(through(read('engine.log'),['pass','transit','crossing'].map(k=>read('gamma-'+k+'.csv')))));
}
