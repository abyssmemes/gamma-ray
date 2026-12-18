import {spawn} from 'node:child_process';
import {readFile,writeFile,rename,unlink,mkdir,stat} from 'node:fs/promises';
import {join,resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
import {createHash,randomUUID} from 'node:crypto';
import {setTimeout as sleep} from 'node:timers/promises';

export const root=resolve(fileURLToPath(new URL('../../',import.meta.url)));
const sandbox=process.env.GAMMA_BRIDGE_TEST;
const work=sandbox?resolve(sandbox):root;
if(sandbox&&!work.startsWith(join(root,'.build/g0-')))throw Error('Unexpected scratch project');
const project=join(work,'godot');
const dir=join(work,'.build/godot-bridge');
export const executable=process.env.GAMMA_GODOT||(process.platform==='win32'
  ?join(root,'.build/godot48-standard/Godot_v4.8-stable_win64_console.exe')
  :process.platform==='darwin'?'/Applications/Godot.app/Contents/MacOS/Godot':'godot');

async function editor(){
  const file=join(dir,'editor.pid');
  try{
    const pid=(await readFile(file,'utf8')).trim();
    if(!/^[1-9]\d*$/.test(pid))throw Error('Editor is starting. Retry.');
    try{process.kill(Number(pid),0);}catch(err){if(err.code==='ESRCH')return null;throw err;}
    if(Date.now()-(await stat(file)).mtimeMs>6500)throw Error('Editor stopped responding. No offline write attempted.');
    return pid;
  }catch(err){if(err.code==='ENOENT')return null;throw err;}
}
async function live(pid,command){
  const ticket=pid+'-'+randomUUID()+'.json';
  const request=join(dir,'in-'+ticket),response=join(dir,'out-'+ticket);
  const expires=Date.now()+10000;
  await writeFile(request+'.tmp',JSON.stringify({...command,deadline:expires/1000}),{flag:'wx'});
  await rename(request+'.tmp',request);
  try{
    while(Date.now()<expires){
      try{return JSON.parse(await readFile(response,'utf8'));}
      catch(e){if(e.code!=='ENOENT')throw e;}
      await sleep(65);
    }
    throw Error('Live request timeout. Inspect the scene before retrying.');
  }finally{
    for(const f of [request,response])await unlink(f).catch(()=>{});
  }
}
async function offline(command){
  if(command.op==='save'||command.op==='open'||command.op==='open_marsh')throw Error('Open the Gamma-Ray editor first. Offline edits already persist.');
  const payload=Buffer.from(JSON.stringify(command)).toString('base64');
  const args=['--headless','--audio-driver','Dummy','--path',project,'--quit-after','120',
    '--script','res://addons/gamma_ray/command.gd','--',payload];
  const text=await new Promise((ok,fail)=>{
    const child=spawn(executable,args,{cwd:root,windowsHide:true,timeout:20000,stdio:['ignore','pipe','pipe']});
    let log='';
    for(const stream of [child.stdout,child.stderr])stream.setEncoding('utf8').on('data',s=>{log=(log+s).slice(-160000);});
    child.once('error',fail);
    child.once('close',()=>ok(log));
  });
  const line=text.split(/\r?\n/).find(s=>s.startsWith('GAMMA_RESULT '));
  if(!line)throw Error(text.slice(-1500)||'Godot did not respond');
  return JSON.parse(line.slice(13));
}

export async function lastReport(revision,frame){
  const scene=await request({op:'inspect'});
  if(!scene.ok)return scene;
  if(revision!==scene.revision)throw Error('Scene changed. Inspect and retry.');
  const report=JSON.parse(await readFile(join(dir,'verification.json'),'utf8'));
  if(report.packet!==scene.code||report.route_hash!==scene.route_hash||(report.weather_hash||'')!==scene.weather_hash||!report.timing)
    throw Error('No measurement matches this route and graph. Run gamma_check_patrol.');
  const {modified,unchanged,timing,frame_sha256}=report;
  return withFrame({ok:true,revision,modified,unchanged,timing,frame_sha256},frame);
}
async function withFrame(report,frame){
  if(!frame)return report;
  if(!report.frame_sha256)throw Error('This run has no image. Use gamma_check_patrol with frame=true.');
  const image=await readFile(join(dir,'r4-preview.jpg'));
  if(createHash('sha256').update(image).digest('hex')!==report.frame_sha256)throw Error('R4 preview changed. Retry.');
  return {...report,image};
}
export async function checkRuntime(revision,frame=false){
  if(process.platform!=='win32'||sandbox)throw Error('The R4 runtime probe requires the Windows game checkout.');
  const exported=await request({op:'export',revision});
  if(!exported.ok)return exported;
  const id=randomUUID();
  const hosts=await readFile(join(dir,'host.json'),'utf8').then(JSON.parse).catch(()=>({}));
  const result=await new Promise((ok,fail)=>{
    // A minimal stdio client can omit PATHEXT. Without .EXE PowerShell
    // detaches Node as a GUI app and returns before verification finishes.
    const env={...process.env,PATHEXT:'.COM;.EXE;.BAT;.CMD',GAMMA_NODE_BIN:process.execPath,GAMMA_PROBE_ID:id};
    const proc=spawn(hosts.pwsh||'pwsh.exe',['-NoProfile','-NonInteractive','-File',join(root,'tools/play.ps1'),frame?'-GodotFrame':'-GodotCheck'],
      {cwd:root,env,windowsHide:true,stdio:['ignore','pipe','pipe']});
    let msg='';
    for(const s of [proc.stdout,proc.stderr])s.setEncoding('utf8').on('data',buf=>{msg=(msg+buf).slice(-24000);});
    proc.on('error',fail);
    proc.on('close',code=>code===0?ok(msg):fail(Error(msg)));
  });
  const receipt=result.split(/\r?\n/).find(line=>line.startsWith('GAMMA_VERIFIED '));
  if(!receipt)throw Error('Missing simulation receipt: '+result.slice(-800));
  const run=JSON.parse(receipt.slice('GAMMA_VERIFIED '.length));
  if(run.run!==id||run.packet!==exported.code||run.route_hash!==exported.route_hash||run.weather_hash!==exported.weather_hash)throw Error('Different simulation receipt: '+JSON.stringify([run.run,id,run.packet,exported.code]));
  return withFrame({ok:true,revision,modified:run.modified,unchanged:run.unchanged,timing:run.timing,frame_sha256:run.frame_sha256},frame);
}

export async function request(command){
  await mkdir(dir,{recursive:true});
  const pid=await editor();
  if(pid)return live(pid,command);
  if(!['set','waypoint','reimport','set_environment'].includes(command.op))return offline(command);
  const lock=join(dir,'writing.lock');
  await writeFile(lock,String(process.pid),{flag:'wx'});
  try{
    if(await editor())throw Error('Editor opened. Inspect before editing.');
    return await offline(command);
  }finally{await unlink(lock);}
}
