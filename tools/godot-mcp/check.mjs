import {createHash} from 'node:crypto';
import assert from 'node:assert/strict';
import {fileURLToPath} from 'node:url';
import {Client} from '@modelcontextprotocol/sdk/client/index.js';
import {StdioClientTransport} from '@modelcontextprotocol/sdk/client/stdio.js';
const client=new Client({name:'gamma-ray-bridge-test',version:'0.1.0'});
await client.connect(new StdioClientTransport({command:process.execPath,args:[fileURLToPath(new URL('./server.mjs',import.meta.url))]}));
async function call(name,args={},expected=true){
  const raw=await client.callTool({name,arguments:args},undefined,{timeout:330000});
  const answer=JSON.parse(raw.content[0].text);
  if(!answer.ok && expected)throw Error(answer.error);
  if(expected&&args.frame){
    const image=raw.content[1];
    assert.equal(image.mimeType,'image/jpeg');
    assert.equal(createHash('sha256').update(Buffer.from(image.data,'base64')).digest('hex'),answer.frame_sha256);
  }
  assert.equal(answer.ok,expected,JSON.stringify(answer));
  return answer;
}
try{
  const {tools}=await client.listTools();
  assert.equal(tools.length,13);
  if(process.argv.includes('--environment')){
    const env=await call('gamma_environment');
    assert.equal(Object.keys(env.values).length,113);
    console.log('GammaRuntime',env.mode,'113 fields',env.revision);
  }
  const start=await call('gamma_inspect');
  console.log('MCP',tools.map(t=>t.name),start.mode,start.areas);
  if(process.argv.includes('--live'))assert.equal(start.mode,'editor');
  const a=start.areas[0];
  const stale=await call('gamma_set_patrol_area',{id:a.id,center:a.center,size:a.size,speed:a.speed,connected:true,revision:'0'.repeat(64)},false);
  assert.match(stale.error,/Scene changed/);
  const published=await call('gamma_export_patrol',{revision:start.revision});
  assert.equal(published.code,start.code);
  const game=process.argv.includes('--game');
  const frame=process.argv.includes('--frame');
  const args={revision:published.revision,frame};
  if(game||frame){
    const r=game?await call('gamma_check_patrol',args):null;
    const report=await call('gamma_last_report',args);
    if(game)assert.deepEqual(r,report);
    assert.equal(report.modified+report.unchanged,24);
    assert.equal(report.timing.samples,80);
    await call('gamma_last_report',{revision:'0'.repeat(64)},false);
    console.log('R4',report.modified,'modified',report.unchanged,'unchanged',report.timing,report.frame_sha256);
  }
  console.log('Export',published.output,published.revision,published.code);
}finally{await client.close();}
