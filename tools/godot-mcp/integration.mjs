import {createHash} from 'node:crypto';
import {readRoute} from '../verify-pass.mjs';
import {Client} from '@modelcontextprotocol/sdk/client/index.js';
import {StdioClientTransport} from '@modelcontextprotocol/sdk/client/stdio.js';
import assert from 'node:assert/strict';
import {cpSync,mkdirSync,mkdtempSync,existsSync,writeFileSync,readFileSync} from 'node:fs';
import {spawn} from 'node:child_process';
import {join} from 'node:path';
import {setTimeout as sleep} from 'node:timers/promises';
import {root,executable} from './connection.mjs';

// Exercise the same transport on a disposable project, never the artist's scene.
const scratch=mkdtempSync(join(root,'.build/g0-'));
const project=join(scratch,'godot');
cpSync(join(root,'godot'),project,{recursive:true,filter:p=>!p.endsWith('.godot')||p.endsWith('project.godot')});
mkdirSync(join(scratch,'worlds'));
cpSync(join(root,'worlds/yanov.route'),join(scratch,'worlds/yanov.route'));
const host=join(scratch,'.build/godot-bridge');
const serverPath=join(root,'tools/godot-mcp/server.mjs');
const client=new Client({name:'test',version:'1'});
await client.connect(new StdioClientTransport({command:process.execPath,args:[serverPath],env:{...process.env,GAMMA_BRIDGE_TEST:scratch}}));
async function call(name,args={},ok=true){
  const raw=await client.callTool({name,arguments:args});
  const r=JSON.parse(raw.content[0].text);
  assert.equal(r.ok,ok,JSON.stringify(r));
  return r;
}
let proc;
try{
  let read=await call('gamma_inspect');
  assert.equal(read.mode,'headless');
  const zone={id:'test_shelter',center:[1,2,30],size:[10,8,20],speed:42,connected:true};
  const made=await call('gamma_set_patrol_area',{...zone,revision:read.revision});
  assert(made.created&&made.saved);
  read=await call('gamma_inspect');
  assert.equal(made.revision,read.revision);
  assert.match(read.code,/patrol_speed test_shelter -4000 -2000 -40000 6000 6000 -20000 42/);
  await call('gamma_set_patrol_area',{...zone,center:[50000,0,0],revision:read.revision},false);
  await call('gamma_export_patrol',{revision:'0'.repeat(64)},false);
  assert.equal((await call('gamma_inspect')).revision,read.revision);
  console.log('Offline scene creation, Z conversion, boundary checks and stale edit rejection OK');
  const plugin=join(project,'addons/gamma_ray/plugin.gd');
  // Test hook exists only in this temporary editor process.
  const harness=readFileSync(join(root,'tools/godot-mcp/editor-test.gd'),'utf8');
  writeFileSync(plugin,readFileSync(plugin,'utf8').replaceAll('\r\n','\n').replace('    refresh()\n    var now','    refresh()\n    verify_undo()\n    var now')+'\n'+harness);
  const exe=executable.replace(/_console\.exe$/i,'.exe');
  proc=spawn(exe,['--headless','--path',project,'--editor','--audio-driver','Dummy','--max-fps','30',
    '--quit-after','1600','res://worlds/yanov.tscn'],{windowsHide:true,timeout:55000});
  let report='';
  for(const out of [proc.stdout,proc.stderr])out.on('data',b=>report+=b);
  for(let i=0;i<150&&!existsSync(join(host,'editor.pid'));i++)await sleep(100);
  assert(existsSync(join(host,'editor.pid')),report);
  await sleep(700);
  const live=await call('gamma_inspect');
  assert.equal(live.mode,'editor');
  assert.equal(live.revision,read.revision);
  const edited=await call('gamma_set_patrol_area',{...zone,connected:false,revision:live.revision});
  assert.equal(edited.saved,false);
  assert(!edited.code.includes(zone.id));
  writeFileSync(join(host,'check.undo'),'');
  for(let i=0;i<70&&!existsSync(join(host,'undo.ok'));i++)await sleep(100);
  assert(existsSync(join(host,'undo.ok')),report);
  const survey=join(scratch,'worlds/yanov.route');
  const src=readFileSync(survey,'utf8').replaceAll('\r\n','\n');
  const sample=readRoute(src);
  const curve=JSON.parse(readFileSync(join(host,'curve.json'),'utf8'));
  assert.equal(curve.length,713);
  const maxError=Math.max(...curve.map(([x,y],i)=>{
    const [a,b]=sample(i+348);
    return Math.hypot(a-x,b-y);
  }));
  assert(maxError<0.0001,'curve mismatch: '+maxError);
  console.log('Plan and profile interaction, 713 Hermite samples OK, maximum deviation (mm)',maxError*1000);
  const step=await call('gamma_set_waypoint',{station:'614',x:-95.5,revision:edited.revision});
  assert.equal(step.mode,'editor');
  assert.equal(step.saved,false);
  assert.notEqual(step.route_hash,edited.route_hash);
  await call('gamma_set_waypoint',{station:'614',y:2,revision:step.revision},false);
  await call('gamma_set_waypoint',{station:'614',x:-93,revision:edited.revision},false);
  writeFileSync(survey,src.replace('614 -94 47.2\n',''));
  const conflict=await call('gamma_reimport_route',{revision:step.revision},false);
  assert.match(conflict.error,/614/);
  writeFileSync(survey,src.replace('355 -115','348 -115'));
  await call('gamma_reimport_route',{revision:step.revision},false);
  assert.equal((await call('gamma_inspect')).revision,step.revision);
  writeFileSync(survey,src.replace('355 -115','351 -117 20\n355 -115').replace('614 -94 47.2','614 -92 47.3'));
  const merged=await call('gamma_reimport_route',{revision:step.revision});
  assert.equal(merged.knots.length,step.knots.length+1);
  const marker=merged.knots.find(k=>k.id==='614');
  assert.equal(marker.x,-95.5);
  assert.equal(marker.original_x,-92);
  assert(Math.abs(marker.y-47.3)<0.00001);
  assert.deepEqual(merged.areas,edited.areas);
  assert.equal((await call('gamma_reimport_route',{revision:merged.revision})).changed,false);
  const saved=await call('gamma_save_scene',{revision:merged.revision});
  assert(saved.saved);
  const result=await call('gamma_export_patrol',{revision:merged.revision});
  const exported=readFileSync(result.route_output,'utf8');
  const manifest=JSON.parse(readFileSync(join(host,'yanov.json'),'utf8'));
  assert.equal(manifest.route,createHash('sha256').update(exported).digest('hex'));
  assert.equal(manifest.rules,createHash('sha256').update(result.code).digest('hex'));
  // No report from a previous road, different graph or damaged capture may be returned.
  const receipt=join(host,'verification.json');
  const fixture={route_hash:result.route_hash,packet:result.code,timing:{samples:80},modified:6,unchanged:18};
  const query={revision:result.revision};
  for(const override of [{route_hash:step.route_hash},{packet:'GRBP1 0\nend\n'}]){
    writeFileSync(receipt,JSON.stringify({...fixture,...override}));
    await call('gamma_last_report',query,false);
  }
  writeFileSync(receipt,JSON.stringify(fixture));
  assert.equal((await call('gamma_last_report',query)).timing.samples,80);
  await call('gamma_last_report',{...query,frame:true},false);
  writeFileSync(receipt,JSON.stringify({...fixture,frame_sha256:'1'.repeat(64)}));
  writeFileSync(join(host,'r4-preview.jpg'),'corrupt');
  await call('gamma_last_report',{...query,frame:true},false);
  console.log('Receipt revision, route, graph and JPEG mismatch checks OK');
  assert.equal(readRoute(exported)(614)[0],-95.5);
  console.log('Waypoint editing, conflict rejection, survey merge, stable area IDs and bundle hashes OK');
  assert.equal(result.code,edited.code);
  assert.equal(readFileSync(result.output,'utf8'),edited.code);
  writeFileSync(join(host,'check.exit'),'');
  for(let i=0;i<60&&proc.exitCode===null;i++)await sleep(100);
  assert.equal(proc.exitCode,0,report);
  assert.doesNotMatch(report,/SCRIPT ERROR|ERROR:|Assertion failed/);
  const final=await call('gamma_inspect');
  assert.equal(final.mode,'headless');
  assert.equal(final.revision,merged.revision);
  const reset=await call('gamma_set_waypoint',{station:'614',reset:true,revision:final.revision});
  assert.equal(reset.knots.find(k=>k.id==='614').x,-92);
  assert(reset.saved);
  const cleared=await call('gamma_set_patrol_area',{id:'marsh',center:[-102,30,600],size:[110,90,180],speed:60,connected:false,revision:reset.revision});
  const disabled=await call('gamma_export_patrol',{revision:cleared.revision});
  assert.equal(disabled.code,'GRBP1 0\nend\n');
  console.log('Disconnected graph',disabled.output);
  console.log('Live editor change, graph disconnect, undo/redo, save, export and reopen OK');
}finally{
  if(proc&&proc.exitCode===null)proc.kill();
  await client.close();
}
