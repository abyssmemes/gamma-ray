import {test} from 'node:test';
import assert from 'node:assert/strict';
import {plan} from './zone-plan.mjs';

const names=['zaton','jupiter','pripyat','labx8','jupiter_underground'];
function sample(entries=[]){
  return ['GRZ1',...names.map(id=>'bounds,'+id+',-500,-120,-500,500,145,500'),...entries,
    'end,5,'+entries.filter(r=>!r.startsWith('approach,')).length+','+entries.filter(r=>r.startsWith('approach,')).length].join('\r\n');
}
test('Aligned surface, two routes to the city and independent lower floors',()=>{
  const input=sample(['graph,jupiter,pripyat,1,10,-490,30,15,498',
    'graph,labx8,pripyat,1,2,3,7,11,2',
    'door,labx8,pripyat,4,5,6,2,3,4']);
  const {zones,links}=plan(input);
  assert.equal(Object.keys(zones).length,5);
  assert.equal(links.length,5);
  assert.ok(links[0].gap>=32&&links[0].gap<48&&links[0].existing==='yanov.route');
  assert.ok(links[1].gap>=448&&links[1].gap<464);
  assert.equal(Math.abs(zones.pripyat.origin[2]%16),0);
  const tiles=links[1].tiles;
  assert.ok(tiles.some(t=>t.pools>.4)&&tiles.some(t=>t.canopy>.75));
  for(const [i,row] of tiles.entries()){
    if(i){
      assert.equal(tiles[i-1].z[1],row.z[0]);
      assert.equal(tiles[i-1].y[1],row.y[0]);
    }
    assert.ok(Math.abs(row.y[0]-row.y[1])<=.22*(row.z[0]-row.z[1]));
  }
  assert.equal(zones.labx8.space,'labx8');
  assert.deepEqual(links[4].exit,[4,5,6]);
  assert.deepEqual(links[4].entry,[2,3,zones.pripyat.origin[2]+4]);
  assert.deepEqual(plan(input).links,links);
});
test('Missing entrances remain unresolved, extreme grade is rejected',()=>{
  const r=plan(sample(['graph,jupiter,pripyat,1,-115,-490,30,140,498',
    'door,labx8,pripyat,900,0,0,1,2,3']));
  assert.ok(r.links[1].sampleEdges&&!r.links[1].tiles);
  assert.equal(r.links[4].entry,undefined);
  assert.equal(r.review.filter(s=>s.endsWith('door anchors')).length,3);
});
test('Select facing AI fringes without a stock overland door',()=>{
  const input=sample(['approach,jupiter,-30,1,-420','approach,jupiter,-18,1,-480',
     'approach,pripyat,-17,2,480','approach,pripyat,190,1,490']);
  const edge=plan(input).links[1];
  assert.equal(edge.source,'ai-fringe');
  assert.equal(edge.entry[0],-18);
  assert.equal(edge.exit[0],-17);
  assert.equal(edge.tiles[0].y[0],1);
  assert.equal(edge.tiles.at(-1).y[1],2);
});
test('Reject incomplete, oversized and corrupt metadata',()=>{
  for(const data of [sample().slice(0,-3),sample().replace('labx8','zaton'),
    sample().replace('-120','NaN'),sample().replace('-500','-9001'),
    sample(['door,pripyat,invalid,0,0,0,1,2,3'])])assert.throws(()=>plan(data));
});
