import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';

const check=(ok,reason)=>{if(!ok)throw Error(reason);};
export function verifyAtlas(csv,log){
  const numbers=re=>{
    const m=log.match(re);
    check(m,'Missing Atlas record '+re);
    return m.slice(1).map(Number);
  };
  const [north,south,base,sectors,shift]=numbers(/Gamma atlas: faces (\d+) (\d+) sectors (\d+) (\d+) shift (-?[\d.]+)/);
  check(north===1875581&&south===1790889&&base===118&&sectors===151,'Incomplete CoP geometry');
  const boxes=[...log.matchAll(/Gamma atlas: box ([-.\d ]+)/g)].map(m=>m[1].split(' ').map(Number));
  check(boxes.length===2&&boxes.every(b=>b.length===6&&b.slice(0,3).every((n,j)=>n<b[j+3])),'Invalid world bounds');
  const gap=boxes[0][2]-boxes[1][5];
  check(shift<0&&shift%16===0&&gap>=32&&gap<48,'Unexpected placement');
  const models=[...log.matchAll(/Gamma atlas: (Zaton|Jupiter) visuals (\d+) meshes (\d+) trees (\d+) lod (\d+) groups (\d+) portals (\d+) sectors (\d+)/g)];
  check(models.length===2&&models[0][1]==='Zaton'&&models[1][1]==='Jupiter','Missing visual hierarchy');
  const totals=n=>models.reduce((v,m)=>v+Number(m[n]),0);
  for(const [i,m] of models.entries()){
    check(+m[2]===[20340,20880][i]&&+m[2]===+m[3]+ +m[4]+ +m[5]+ +m[6]&&
      +m[3]>0&&+m[4]>0&&+m[8]===[base,sectors][i],'Incomplete static objects');
  }
  const [all,portals]=numbers(/Gamma atlas: mounted sectors (\d+) portals (\d+)/);
  check(all===base+sectors&&portals===totals(7)&&portals===1025,'Sector or portal mismatch');
  const [grassA,grassB,outerA,outerB]=numbers(/Gamma atlas: foliage (\d+) (\d+) exterior (\d+) (\d+)/);
  const [camA]=numbers(/Gamma atlas: camera 0 sector (\d+)/);
  const [camB]=numbers(/Gamma atlas: camera 1 sector (\d+)/);
  check(grassA&&grassB&&camA===outerA&&camB===outerB&&camA<base&&camB>=base&&camB<all,'Camera did not see both exteriors');
  check(/Gamma atlas: details Jupiter[\s\S]*Gamma atlas: details Zaton/.test(log),'Foliage did not switch with camera');
  const [lights]=numbers(/Gamma atlas: Jupiter point lights (\d+)/);
  check(lights>0&&/Load Texture:.*[\\/]jupiter[\\/]lmap#/i.test(log),'Missing Jupiter lighting');
  const registry=numbers(/Gamma atlas: registry Zaton (\d+) Jupiter (\d+)/);
  check(registry.every(n=>n>0),'Missing A-Life registry');
  const [header,...lines]=csv.trim().split(/\r?\n/);
  check(header==='tick,actor,site,x,y,z,localZ,cameraY,package,face,ground,sector,box,contacts,cached,nearby,ms','Invalid Atlas trace');
  const keys=header.split(','),runs=[];
  let prev;
  for(const line of lines){
    const fields=line.split(',');
    check(fields.length===keys.length&&fields.every(v=>v.trim()&&Number.isFinite(+v)),'Malformed Atlas sample');
    const r=Object.fromEntries(keys.map((k,i)=>[k,+fields[i]]));
    if(prev)check(r.tick===prev.tick+1&&r.actor===prev.actor,'Actor or session changed');
    if(!prev||r.site!==prev.site)runs.push([]);
    else check(r.ms>=prev.ms,'Clock moved backwards');
    runs.at(-1).push(r);prev=r;
  }
  check(runs.map(run=>run[0].site).join()==='0,1,2,0','Missing round trip');
  for(const run of runs){
    const site=run[0].site,index=+!!site,b=boxes[index];
    check(run.length>=12&&run.at(-1).ms>=1200&&run.at(-1).nearby>0,'Short visit or empty object query');
    for(const r of run){
      if(r.ms<350)continue; // Allow the character capsule and camera to settle.
      check([r.x,r.y,r.z].every((v,k)=>v>=b[k]&&v<=b[k+3])&&Math.abs(r.localZ+shift*index-r.z)<.001,'Invalid world coordinate');
      check(r.package===index-1&&r.box===index+1&&Number.isInteger(r.face)&&r.face>=0&&r.face<[north,south][index],'Wrong collision owner');
      check(r.sector>=(index?base:0)&&r.sector<(index?all:base),'Wrong sector range');
      check(Math.abs(r.y-r.ground)<.25&&r.cameraY-r.y>1&&r.cameraY-r.y<2.2,'Lost ground or camera');
    }
    if(site)check(run.at(-1).contacts===1&&run.at(-1).cached===1,'Missing support or cached contact');
  }
  const distance=(a,b)=>Math.hypot(a.x-b.x,a.z-b.z);
  const walk=distance(runs[1][0],runs[1].at(-1));
  check(walk>2&&walk<10&&distance(runs[0][0],runs[3].at(-1))<.4,'Missing walking or return');
  return {frames:lines.length,walkM:+walk.toFixed(2),shift,gapM:+gap.toFixed(3),faces:north+south,
    visuals:totals(2),trees:totals(4),sectors:all,portals,lights,registry,nearby:runs.map(run=>run.at(-1).nearby)};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href)
  console.log(JSON.stringify(verifyAtlas(...process.argv.slice(2).map(p=>readFileSync(p,'utf8')))));
