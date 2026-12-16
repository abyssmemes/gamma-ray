import assert from 'node:assert/strict';
import test from 'node:test';
import {releaseReport,checkReleases} from './verify-releases.mjs';
const header='world,module,offset,bytes,blocks\n';
const csv=header+'2,xrCore.dll,22,32,3\n3,xrGame.dll,32,8,2\n';
const tsv='module\toffset\tsymbol\tfile\tline\nxrCore.dll\t22\tOther\tA.cpp\t1\nxrGame.dll\t32\tCUIInventoryItem::InitFromXml\tB.cpp\t2\n';

test('Only flag targeted sites from an earlier session',()=>{
  checkReleases(releaseReport(csv,tsv,3));
  for(const name of ['CFileReader::CFileReader','COMotion::Load','CEnvelope::Load_2',
    'CUIInventoryItem::InitFromXml','CObjectAnimator::LoadMotions','xr_fixed_map<dx10State *,R_dsgraph::mapNormalTextures>',
    'luabind::detail::returns<adopt_dx10sampler>::call','proxy_functor_void_caller<adopt_compiler const *>']){
    const report=releaseReport(csv,tsv.replace('Other',name),3);
    assert.throws(()=>checkReleases(report),/Older Yanov/);
  }
});
test('Missing or stale symbols cannot mask retention',()=>{
  for(const text of [tsv.replace('22','27'),tsv.replace('Other',''),tsv+'xrCore.dll\t22\tDuplicate\tA.cpp\t1\n',
    tsv+'xrGame.dll\t44\tExtra\tC.cpp\t7\n'])assert.throws(()=>releaseReport(csv,text,3));
  assert.throws(()=>releaseReport(csv,tsv,2));
});
