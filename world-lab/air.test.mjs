import test from 'node:test';
import assert from 'node:assert/strict';
import {air,gallery} from './air.mjs';
import {cuts} from '../tools/seam.mjs';

test('Dust belongs to the room, direct scattering follows the window or flashlight',()=>{
  const room={interior:1,shelter:1,dustSource:.8,light:1,wind:[2,0]};
  const dark=air(room),beam=air({...room,transmission:1});
  assert.equal(dark.dust,beam.dust);
  assert.equal(dark.dustInLight,0);
  assert.ok(beam.dustInLight>0&&beam.wind[0]<.1);
  assert.ok(air({...room,humidity:1}).dust<dark.dust);
  assert.equal(air({...room,rain:1}).dust,dark.dust);
});

test('Pollen needs a dense flowering patch and recedes during rain',()=>{
  const glade={foliage:.9,bloom:1,light:.7,transmission:1};
  const dry=air(glade),drizzle=air({...glade,rain:.25});
  assert.ok(dry.pollen>drizzle.pollen&&drizzle.pollen>0);
  for(const override of [{rain:1},{foliage:.2},{bloom:0},{interior:1},{shelter:1}]){
    assert.equal(air({...glade,...override}).pollen,0);
  }
  assert.throws(()=>air({...glade,foliage:1.2}));
});

test('Deck and gallery share XZ, materials stay independent across package boundaries',()=>{
  assert.ok(air(gallery(6,0,22)).dust>0);
  assert.equal(air(gallery(6,0,25.8)).dust,0);
  assert.equal(air(gallery(6,0,25.8)).pollen,0);
  assert.equal(air(gallery(6,3.8,22)).dust,0);
  assert.equal(air(gallery(3.9,0,22)).dust,0);
  for(const s of cuts.slice(1,-1)){
    const before=air(gallery(s-.001,0,22)),after=air(gallery(s+.001,0,22));
    assert.ok(Math.abs(before.dust-after.dust)<.001);
  }
});
