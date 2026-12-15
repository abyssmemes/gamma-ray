import test from 'node:test';
import assert from 'node:assert/strict';
import {verifyContact} from './verify-contact.mjs';

const target='9007199254740993';
const log='* Gamma residents: enter '+target+' slot 31\n* Gamma contact: target '+target+
  '\n* Gamma Lua: use '+target+' handled 1\n* Gamma pass: contact ready';
const header='frame,target,x,y,z,nx,ny,nz,range,angle,key,contact,joints,depth';
const rows=Array.from({length:110},(_,i)=>{
  const back=i>=55,hit=!back&&i>=30;
  const x=.69+.1*(back?i-55:hit?0:30-i);
  return [35+i,target,x,3,0,0,3,0,x,0,back?2:1,hit?target:'0',hit?3:0,hit?.002:0];
});
function trace(data){return [header,...data.map(row=>row.join(','))].join('\r\n');}
test('A held contact can be released by backing away',()=>{
  assert.equal(verifyContact(trace(rows),log).contacts,75);
});
test('Only the contacted resident can receive the use event, once',()=>{
  for(const messages of [log.replace('handled 1','handled 0'),log.replace('use '+target,'use 23'),
    log.replace('Lua: use','Lua: ignored'),log+'\n* Gamma Lua: use '+target+' handled 1'])
    assert.throws(()=>verifyContact(trace(rows),messages));
});
for(const [name,change] of [
  ['missing frame',data=>data.splice(12,1)],
  ['wrong target',data=>data[31][11]='9007199254740992'],
  ['different floor',data=>data[33][6]=9],
  ['penetration',data=>data[35][2]=data[35][8]=.25],
  ['excessive depth',data=>data[38][13]=.16],
  ['stale impulse',data=>data[109][13]=.02],
  ['no retreat',data=>data.splice(56)],
  ['position jump',data=>data[35][3]+=1],
  ['no actual joints',data=>data.forEach(row=>{row[11]='0';row[12]=row[13]=0;})]
])test('Reject '+name,()=>{
  const data=structuredClone(rows);
  change(data);
  assert.throws(()=>verifyContact(trace(data),log));
});
