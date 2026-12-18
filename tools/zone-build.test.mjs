import {test} from 'node:test';
import assert from 'node:assert/strict';
import {compile} from './zone-build.mjs';
import {verifyResidency,verifyWalkResidency} from './verify-zone-residency.mjs';

import {surveyWithTerrain} from './zone-packs.mjs';
import {inventory} from './guns-data.mjs';

test('map overlays keep the calibrated road ends while taking vertical bounds from CFORM',()=>{
  const input=survey();
  function header(zone){
    const b=Buffer.alloc(36);
    b.writeUInt32LE(4);
    const bounds=input.split('\n').find(s=>s.startsWith('bounds,'+zone+',')).split(',').slice(2).map(Number);
    bounds[4]+=1;
    bounds.forEach((v,i)=>b.writeFloatLE(v,12+4*i));
    return b;
  }
  assert.match(surveyWithTerrain(input,header),/bounds,zaton,.*85\.000000/);
  assert.throws(()=>surveyWithTerrain(input,z=>{const b=header(z);b.writeFloatLE(10,12);return b;}),/horizontal/);
});
test('visual package inventory ignores executables and rejects partial or overlapping payloads',()=>{
  let ini='';
  for(let i=0;i<59;i++){
    const path=i<22?'patches\\guns_data_textures_wpn_x'+i+'.db':'bin\\example.dll';
    ini+='[file_'+i+']\r\npath='+path+'\r\noffset='+(i+1)*100+'\r\nsize=50\r\ncrc32=00000000\r\n';
  }
  ini+='[main]\r\nbuild_id=Build 15.11.2024\r\nfiles_count=59\r\n';
  assert.equal(inventory(ini,6000).length,22);
  assert.throws(()=>inventory(ini.replace('offset=200','offset=101'),6000),/range/);
  assert.throws(()=>inventory(ini.replace('textures_wpn_x1.db','plaintext.db'),6000),/archive list/);
  assert.throws(()=>inventory(ini,5800),/range/);
});

function survey(interiorY=22){
  return [
    'GRZ1',
    'bounds,zaton,-600,-20,-600,600,84,830',
    'bounds,jupiter,-664,-30,-683,664,84,644',
    'bounds,pripyat,-700,-28,-700,700,48,700',
    'bounds,jupiter_underground,-68,-3,-251,91,76,460',
    'bounds,labx8,-121,-37,51,-41,'+interiorY+',119',
    'door,jupiter,jupiter_underground,460,46,-295,-46,8,452',
    'door,jupiter_underground,pripyat,82,35,-222,186,0,-255',
    'door,pripyat,labx8,-78,-7,100,-78,-8,100',
    'approach,jupiter,29,28,-466',
    'approach,pripyat,65,0,409',
    'end,5,3,2'
  ].join('\n');
}
test('SDK emits the engine region order, local-to-world thresholds and causeway',()=>{
  const rows=compile(survey()).trim().split('\n').map(line=>line.split(' '));
  assert.deepEqual(rows.map(r=>r[0]),['GRU','zaton','jupiter','pripyat','jupiter_underground','labx8','trail','threshold','threshold','threshold']);
  assert.deepEqual(rows[4].slice(1,4).map(Number),[320,-160,-2208]);
  assert.deepEqual(rows[6].slice(1).map(Number),[29,28,-1746,65,0,-2711]);
  assert.deepEqual(rows[9].slice(1).map(Number),[2,4,-78,-7,-3020,-78,-120,-3020]);
});
test('Reject overlapping interior and missing destination',()=>{
  assert.throws(()=>compile(survey(110)),/Overlapping/);
  assert.throws(()=>compile(survey().replace('-78,-8,100','-78,-8,200')),/Missing portal/);
});
test('Portal requests and complete shadow resource cycles are required',()=>{
  const line=['Gamma thresholds: 3 bidirectional pairs','Gamma thresholds: camera 4 preload 4'];
  for(const region of ['pripyat','jupiter_underground','labx8']){
    line.push('Gamma shadow: retired '+region+' 32 bytes',
      'Gamma shadow: restored '+region+' 32 bytes','Gamma shadow: bound '+region+' 2');
  }
  const log=line.join('\n');
  assert.equal(verifyResidency(log).regions.pripyat.restores,1);
  assert.throws(()=>verifyResidency(log.replace('preload 4','preload 16')),/current region/);
  assert.throws(()=>verifyResidency(log.replace('restored pripyat 32','restored pripyat 31')),/Unbalanced/);
  assert.throws(()=>verifyResidency(line.slice(0,-1).join('\n')),/Incomplete/);
  assert.throws(()=>verifyResidency(log+'\n! Gamma shadow: fallback labx8'),/failed/);
});
test('The walking route requires a complete native mesh before arrival and two collision restores',()=>{
  const log=['Gamma geometry: indexed pripyat 3 meshes 32 bytes eligible 1',
    'Gamma geometry: retired pripyat 32 bytes','Gamma geometry: restored pripyat 32 bytes',
    'Gamma geometry: bound pripyat 3','Gamma atlas: camera 2 sector 578',
    ...[1,2].flatMap(i=>['Gamma CDB: cold '+i+' samples 2 -> 0 ok 1','Gamma CDB: warm '+i+' samples 0 -> 2 ok 1'])].join('\n');
  assert.equal(verifyWalkResidency(log).meshes,3);
  assert.throws(()=>verifyWalkResidency(log.replace('bound pripyat 3','bound pripyat 2')),/Incomplete/);
  assert.throws(()=>verifyWalkResidency(log+'\nGamma geometry: urgent pripyat'),/Synchronous/);
  assert.throws(()=>verifyWalkResidency(log.replace('warm 1','warm 4')),/collision/);
  assert.throws(()=>verifyWalkResidency('Gamma atlas: camera 2 sector 578\n'+log),/ahead/);
});
