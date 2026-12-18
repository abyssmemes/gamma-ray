import {McpServer} from '@modelcontextprotocol/sdk/server/mcp.js';
import {StdioServerTransport} from '@modelcontextprotocol/sdk/server/stdio.js';
import {z} from 'zod';
import {request,checkRuntime,lastReport} from './connection.mjs';
const server=new McpServer({name:'gamma-ray-godot',version:'0.4.0'});
const revision=z.string().regex(/^[a-f0-9]{64}$/).describe('Revision from the latest inspect operation');
const vector=z.array(z.number().finite().min(-50000).max(50000)).length(3);
function operation(name,op,description,inputSchema={}){
  server.registerTool(name,{description,inputSchema,annotations:{readOnlyHint:op==='inspect'||op==='environment',destructiveHint:false,openWorldHint:false}},
    async args=>{
      let result;
      try{result=await request({...args,op});}
      catch(e){result={ok:false,error:String(e.message)};}
      return {content:[{type:'text',text:JSON.stringify(result)}],isError:!result.ok};
    });
}
operation('gamma_inspect','inspect','Read the open Yanov patrol scene, or its saved version when Godot is closed. Includes coordinates, connections, export preview and revision.');
operation('gamma_environment','environment','Get the 96 Horizon environment parameters, 17 video settings, raw integer limits and revision of the current environment.');
operation('gamma_set_environment','set_environment','Apply environment overrides, optionally starting with a weather preset (0 dawn, 1 mist, 2 rain, 3 autumn, 4 marsh). Requires gamma_environment revision. Offline edits save immediately. Live edits are undoable.',{
  revision,r4:z.boolean().optional().describe('Apply the supported subset of this profile on the next R4 export'),preset:z.number().int().min(0).max(4).optional(),
  changes:z.record(z.string().regex(/^[A-Za-z][A-Za-z0-9]*$/),z.number().int().min(-100000).max(100000))
});
operation('gamma_publish_environment','publish_environment','Write GRW3 and GRV1 into the local Horizon preview folder. Requires gamma_environment revision. Does not touch the ordinary demo.',{revision});
operation('gamma_open_marsh','open_marsh','Open the imported editable Marsh scene in a separate 3D tab without saving the current scene.');
operation('gamma_open_yanov','open','Open the Yanov scene in the running Gamma-Ray Godot editor.');
operation('gamma_set_patrol_area','set','Create or update one axis-aligned patrol zone in Godot metres. Reversible in the running editor. Offline edits are saved to the Yanov scene.',{
  revision,id:z.string().regex(/^[a-z][a-z0-9_]{0,31}$/),
  center:vector.describe('Godot X,Y,Z. Engine Z is inverted.'),
  size:z.array(z.number().min(0.002).max(100000)).length(3),
  speed:z.number().int().min(10).max(250),connected:z.boolean().describe('Link Inside to Patrol speed')
});
operation('gamma_reimport_route','reimport','Refresh the Yanov survey, preserving all local area IDs, links and overrides by station. Reject conflicts. Offline changes save immediately.',{revision});
operation('gamma_set_waypoint','waypoint','Change X or height Y at a station from inspect. Reset returns both axes to the survey. Offline changes save immediately.',{
  revision,station:z.string().regex(/^\d{3,4}(\.\d{1,6})?$/),x:z.number().finite().optional(),y:z.number().finite().optional(),reset:z.boolean().optional()
});
operation('gamma_save_scene','save','Save the current Yanov scene in the running editor, including its other unsaved edits.',{revision});
operation('gamma_export_patrol','export','Publish the route, patrol graph and manifest to .build/godot-bridge for the native Gamma-Ray runtime. Does not save the scene.',{revision});
function measurement(name,description,reader,readOnlyHint){
  server.registerTool(name,{description,inputSchema:{revision,frame:z.boolean().optional().describe('Include R4 JPEG. Disabled by default.')},
    annotations:{readOnlyHint,destructiveHint:false,openWorldHint:false}},async ({revision,frame})=>{
    try{
      const {image,...result}=await reader(revision,frame);
      const content=[{type:'text',text:JSON.stringify(result)}];
      if(image)content.push({type:'image',mimeType:'image/jpeg',data:image.toString('base64')});
      return {content,isError:!result.ok};
    }catch(e){return {content:[{type:'text',text:JSON.stringify({ok:false,error:e.message})}],isError:true};}
  });
}
measurement('gamma_check_patrol','Windows test. Export this graph and route, launch Gamma-Ray R4 without audio and measure the first step of 24 patrols and 80 frames of CPU-side timings. Allow 5 minutes.',checkRuntime,false);
measurement('gamma_last_report','Read a matching patrol result and 80-frame CPU timings from the latest R4 test without starting the game. Image available only for a capture run.',lastReport,true);
await server.connect(new StdioServerTransport());
