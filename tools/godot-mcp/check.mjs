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
  assert.equal(answer.ok,expected,JSON.stringify(answer));
  return answer;
}
try{
  const {tools}=await client.listTools();
  assert.equal(tools.length,6);
  const start=await call('gamma_inspect');
  console.log('MCP',tools.map(t=>t.name),start.mode,start.areas);
  if(process.argv.includes('--live'))assert.equal(start.mode,'editor');
  const a=start.areas[0];
  const stale=await call('gamma_set_patrol_area',{id:a.id,center:a.center,size:a.size,speed:a.speed,connected:true,revision:'0'.repeat(64)},false);
  assert.match(stale.error,/Scene changed/);
  const published=await call('gamma_export_patrol',{revision:start.revision});
  assert.equal(published.code,start.code);
  if(process.argv.includes('--game')){
    const r=await call('gamma_check_patrol',{revision:published.revision});
    assert.equal(r.modified+r.unchanged,24);
    console.log('R4',r.modified,'modified',r.unchanged,'unchanged');
  }
  console.log('Export',published.output,published.revision,published.code);
}finally{await client.close();}
