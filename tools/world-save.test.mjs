import test from 'node:test';
import assert from 'node:assert/strict';
import {verifyWorldSave} from './verify-world-save.mjs';

const save=`* Gamma nav: path 1380 gates 171 1069 length 812.046
* Gamma Lua: actor 0000000100000000 regions 2 owner 1
* Gamma save: wrote id 1497452033 tick 356 completed 0 actor -119 19.7 -348
* Game autosave.scop is successfully saved
* Gamma registry: saved objects 11031 links 600 actor 4294967296 inventory 12 time 90000 hash 457
* Gamma save: wrote id 1497452033 tick 10150 completed 0 actor -92.7 46.4 -620.3
* Game gamma_pass_check.scop is successfully saved
* Gamma pass: world saved`;
const resume=`* Gamma save: read 76 bytes
* Gamma Lua: actor 0000000100000000 regions 2 owner 1
* Game gamma_pass_check is successfully loaded
* Gamma registry: slot reuse 70000
* Gamma registry: loaded objects 11031 links 600 actor 4294967296 inventory 12 time 90000 hash 457
* Gamma save: restored id 1497452033 tick 10150 completed 0
* Gamma save: resumed tick 20302 deliveries 1 actor -92.7 46.41 -620.3
* Gamma registry: saved objects 11022 links 592 actor 4294967296 inventory 12 time 96000 hash 622
* Gamma save: wrote id 1497452033 tick 20302 completed 10151 actor -30.1 3.56 -1060
* Game gamma_station_check.scop is successfully saved
* Gamma pass: station saved`;
const back=`* Gamma save: read 80 bytes
* Gamma Lua: actor 0000000100000000 regions 2 owner 1
* Game gamma_station_check is successfully loaded
* Gamma registry: slot reuse 70000
* Gamma registry: loaded objects 11022 links 592 actor 4294967296 inventory 12 time 96000 hash 622
* Gamma save: restored id 1497452033 tick 20302 completed 10151
* Gamma save: resumed tick 20302 deliveries 0 actor -30.1 3.56 -1060
* Gamma save: home id 1497452033 deliveries 0 bodies 1 draws 74
* Gamma pass: returned`;
test('Native slots restore the player, courier and assignment across three sessions',()=>{
  assert.equal(verifyWorldSave(save).pass.tick,10150);
  assert.ok(verifyWorldSave(save,resume).first.drift<.02);
  assert.equal(verifyWorldSave(save,resume,back).draws,74);
});
test('Adjacent persistent IDs above 2^53 stay distinct across the Lua bridge',()=>{
  const wide=save.replace('4294967296','9007199254740993').replace('0000000100000000','0020000000000001');
  assert.equal(verifyWorldSave(wide).pass.registry.actor,'9007199254740993');
  assert.throws(()=>verifyWorldSave(wide.replace('0020000000000001','0020000000000000')));
});
test('Reject missing, duplicated, incomplete and unrelated writes',()=>{
  for(const other of [save+'\n'+save,save.replace('10150','12'),save.replace('gamma_pass_check','other'),save.replace('-620.3','-348')])
    assert.throws(()=>verifyWorldSave(other));
});
for(const [before,after] of [
  ['0000000100000000','0000000100000001'],['regions 2','regions 1'],['owner 1','owner 0'],
  ['slot reuse 70000','slot reuse 7'],['objects 11031','objects 11030'],
  ['links 600','links 601'],['actor 4294967296','actor 4294967297'],
  ['inventory 12','inventory 11'],['time 90000','time 89999'],['hash 457','hash 458'],
  ['time 96000','time 80000'],
  ['read 76','read 0'],['1497452033','2'],['completed 10151','completed 0'],
  ['-620.3','-348'],['deliveries 1','deliveries 0'],['20302','20301'],
  ['station saved','restore failed'],['gamma_pass_check','other']
])test('Reject inconsistent world restore at '+before,()=>{
  assert.throws(()=>verifyWorldSave(save,resume.replace(before,after),back));
});
test('Reject duplicate delivery, actor reset and duplicate or missing bodies at home',()=>{
  for(const other of [back.replace('deliveries 0','deliveries 1'),back.replace('bodies 1','bodies 2'),
    back.replace('draws 74','draws 0'),back.replace('-1060','-348')])
    assert.throws(()=>verifyWorldSave(save,resume,other));
});
