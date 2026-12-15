import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

function check(value,why){if(!value)throw Error(why);}
export function verifyNavigation(csv,log){
  const read=re=>{
    const m=log.match(re);
    check(m,'Missing navigation result '+re);
    return m.slice(1).map(Number);
  };
  const [north]=read(/Gamma nav: region 0 vertices (\d+) cell 0.7000/);
  const [south]=read(/Gamma nav: region 2 vertices (\d+) cell 0.7000/);
  const [nodes,from,to,meters]=read(/Gamma nav: path (\d+) gates (\d+) (\d+) length ([\d.]+)/);
  const [revision,ticks]=read(/Gamma nav: journey revision (\d+) ticks (\d+) saves 6 delivered 1 far 1 near 1/);
  check(north===1851251&&south===1486320&&from>1&&to>from&&nodes>to+1&&meters>700&&meters<1200,'Invalid map or gate');
  check(log.includes('Gamma pass: navigation ready')&&!log.includes('! Gamma nav:'),'Navigation failed');
  const [header,...lines]=csv.trim().split(/\r?\n/);
  check(header==='tick,id,travelMm,x,y,z,nearby,delivered,reloads'&&lines.length===ticks,'Invalid navigation trace');
  const length=Math.round(meters*1000);
  const [job,actor,completed]=read(/Gamma nav: task (\d+) assignee (\d+) completed (\d+)/);
  check(job===0x59414e02&&actor===0x59414e01&&completed===Math.ceil(length/80),'Invalid task record');
  check(ticks===Math.ceil(2*length/80),'Wrong journey duration');
  let last,near=1,changes=0,saves=0,atStation=false;
  for(const [i,line] of lines.entries()){
    const raw=line.split(',');
    check(raw.length===9&&raw.every(v=>v.trim()&&Number.isFinite(+v)),'Bad record');
    const [tick,id,progress,x,y,z,nearby,delivered,reloads]=raw.map(Number);
    check(tick===i+1&&id===0x59414e01&&progress===Math.min(tick*80,2*length),'Wrong identity or progress');
    check(delivered===Number(progress>=length),'Wrong delivery state');
    check(reloads===saves||reloads===saves+1,'Lost checkpoint');
    saves=reloads;
    check(nearby===0||nearby===1,'Unknown distance state');
    if(near!==nearby){near=nearby;changes++;}
    if(last)check(Math.hypot(x-last.x,y-last.y,z-last.z)<.1,'Discontinuous position');
    if(Math.abs(progress-length)<80&&Math.hypot(x+30,z+1060)<12)atStation=true;
    last={x,y,z};
  }
  check(near===1&&changes===2&&saves===6&&atStation&&Math.hypot(last.x+119,last.z+348)<12,'Incomplete journey');
  return {nativeNodes:north+south,nodes,from,to,meters,revision,ticks,saves,deliveries:1};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href)
  console.log(JSON.stringify(verifyNavigation(...process.argv.slice(2).map(file=>readFileSync(file,'utf8')))));
