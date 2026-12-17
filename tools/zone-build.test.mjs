import {test} from 'node:test';
import assert from 'node:assert/strict';
import {compile} from './zone-build.mjs';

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
