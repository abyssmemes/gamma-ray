import {readFileSync} from 'node:fs';
import {pathToFileURL} from 'node:url';
import {levels,cuts,gallery} from './seam.mjs';
export const headerLine='tick,actor,x,y,z,s,lateral,cameraY,package,surface,ceiling,boxMask,visible,sector,draws,occlusion,cameraS,cameraU,cameraSector,exterior,interior,view,probes';
function check(ok,message){if(!ok)throw Error(message);}
export function verifySeam(csv,layer,side='Straight'){
  check(['Gallery','Bridge'].includes(layer)&&['Straight','Left','Right'].includes(side),'Unknown route');
  const floor=levels[Number(layer==='Bridge')];
  const [header,...lines]=csv.trim().split(/\r?\n/);
  check(header===headerLine,'Invalid CSV header');
  const keys=header.split(',');
  const rows=lines.map(line=>{
    const fields=line.split(',');
    check(fields.length===keys.length&&fields.every(x=>x.trim()!==''&&Number.isFinite(+x)),'Invalid trace');
    return Object.fromEntries(keys.map((key,i)=>[key,+fields[i]]));
  });
  check(rows.length>30&&Math.abs(rows[0].s)<.2&&rows.at(-1).s>=11,'Incomplete walk');
  const first=rows[0];
  let checks=0,maxError=0,previous,visible=0,portals=0;
  const {interior,exterior}=first;
  const sectors=[];
  check(Number.isInteger(interior)&&Number.isInteger(exterior)&&interior>=0&&exterior>=0&&interior!==exterior,'Missing indoor sector');
  const visited=new Set(),boxes=new Set();
  for(const r of rows){
    const at=' at frame '+r.tick;
    check(r.actor===first.actor&&r.exterior===exterior&&r.interior===interior,'Actor or sector table changed'+at);
    check(r.probes===15,'Missing opening or wall'+at);
    check(r.sector===(layer==='Gallery'&&r.package===1?interior:exterior),'Wrong floor sector'+at);
    const inRoom=r.cameraS>=gallery.start&&r.cameraS<gallery.end&&Math.abs(r.cameraU)<gallery.width&&
      r.cameraY>=gallery.floor&&r.cameraY<gallery.ceiling;
    if(Math.min(Math.abs(r.cameraS-gallery.start),Math.abs(r.cameraS-gallery.end))>.0001)
      check(r.cameraSector===(inRoom?interior:exterior),'Wrong camera sector'+at);
    if(r.cameraSector!==sectors.at(-1))sectors.push(r.cameraSector);
    // The visibility pass completes after the simulation sample. Check the last rendered frame.
    if(previous){
      check((r.view&12)===(previous.cameraSector===interior?4:8),'Wrong active R4 sector'+at);
      if(previous.cameraSector===interior&&previous.cameraS<gallery.end-.25)
        check((r.view&3)===3&&!!(r.view&32),'Lost exterior through exit'+at);
    }
    portals|=r.view>>4;
    check(r.package>=0&&r.package<3&&r.s>=cuts[r.package]-.002&&r.s<=cuts[r.package+1]+.002,'Wrong package'+at);
    check(Math.abs(r.surface-floor)<.002&&Math.abs(r.y-floor)<.12,'Lost ground'+at);
    if(r.tick-first.tick>30)maxError=Math.max(maxError,Math.abs(r.y-floor));
    check((r.boxMask&(1<<r.package))!==0,'No contact candidates'+at);
    check(r.cameraY>floor+1&&r.cameraY<floor+2.1,'Camera outside layer'+at);
    if(layer==='Gallery')check(Math.abs(r.ceiling-23.82)<.002 && r.cameraY<r.ceiling,'Missing ceiling'+at);
    else check(r.ceiling===-100,'Unexpected ceiling'+at);
    if(r.occlusion!==-1){check(r.occlusion===1,'Occlusion probe failed'+at);checks++;}
    if(previous){
      check(previous.tick+1===r.tick&&Math.hypot(r.x-previous.x,r.y-previous.y,r.z-previous.z)<.75,'Discontinuity'+at);
      check(r.draws>=previous.draws,'GPU counter reset'+at);
    }
    visible|=r.visible;visited.add(r.package);boxes.add(r.boxMask);previous=r;
  }
  check(checks>=2&&visible===7&&previous.draws>first.draws,'Missing visibility, occlusion or GPU samples');
  check(sectors.join()=== (layer==='Gallery'?[exterior,interior,exterior]:[exterior]).join(),'Wrong sector sequence');
  if(layer==='Gallery')check((portals&3)===3,'Missing entrance or exit traversal');
  check([...visited].join('')==='012'&&boxes.has(3)&&boxes.has(6),'Missing cross-package contact');
  const at=s=>rows.find(r=>r.s>=s);
  const a=at(3),b=at(5);
  const angle=Math.atan2(b.lateral-a.lateral,b.s-a.s)*180/Math.PI;
  check(side==='Left'?angle<-15:side==='Right'?angle>15:Math.abs(angle)<10,'Wrong crossing angle');
  return {layer,side,frames:rows.length,angleDeg:+angle.toFixed(1),sectors,portals,probes:checks,
    maxFloorErrorMm:Math.round(maxError*1000),draws:previous.draws-first.draws};
}
if(process.argv[1]&&import.meta.url===pathToFileURL(process.argv[1]).href){
  const [, ,file,layer,side]=process.argv;
  console.log(JSON.stringify(verifySeam(readFileSync(file,'utf8'),layer,side)));
}
