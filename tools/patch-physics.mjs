// AXR 823d7af7. Keep generated edits pinned to the known consumers and
// fail staging if a triangle lookup can bypass the package resolver.
export function patchPhysics(patch){
  function edit(name,transform){
    patch(name,[[/^[\s\S]*$/,source=>{
      const result=transform(source);
      if(result===source||/GetStatic(Tris|Verts)\s*\(/.test(result))
        throw Error('Unconverted static geometry in '+name);
      return result;
    }]]);
  }
  const ph='../xrPhysics/',tri=ph+'tri-colliderknoopc/';
  edit(ph+'ExtendedGeom.h',s=>s
    .replace('#include "PHObject.h"','#include "PHObject.h"\n#include "../xrCDB/GammaSpatial.h"')
    .replace(/xr_vector<int>\s+cashed_tries/,'xr_vector<GammaSpatial::FaceRef> cashed_tries'));

  // The vertex and side flags only propagate within one mesh. Two packages
  // can both have vertex 0 without sharing an edge or suppressing a contact.
  edit(tri+'dcTriListCollider.h',s=>s
    .replace('#include "dcTriangle.h"','#include "dcTriangle.h"\n#include "../../xrCDB/GammaSpatial.h"')
    .replaceAll('xr_vector<int>::iterator','xr_vector<GammaSpatial::FaceRef>::iterator')
    .replace(/^[ \t]*\/\/.*GetStaticTris.*$/gm,'')
    .replace(/,CDB::TRI\*\s+T_array/g,'')
    .replaceAll('u32* verts=T_array[*LI].verts;',
      'if(!LI->sharesMesh(*I))continue;\n        const u32* verts=LI->triangle()->verts;'));
  for(const file of ['dTriCylinder.cpp','dTriSphere.cpp']){
    edit(tri+file,s=>s
      .replace(/CDB::TRI\*\s+T_array\s+= inl_ph_world\(\)\.ObjectSpace\(\)\.GetStaticTris\(\);/,'')
      .replace(/,T_array\s*\)/g,')'));
  }

  // Persistent collision candidates use (model, local face). The two saved
  // negative-contact pointers in dxGeomUserData remain valid for this level.
  edit(tri+'dSortTriPrimitive.h',s=>s
    .replace(/const Triangle &pos_tri,\s*const Fvector\*\s+V_array\s*\)/,
      'const Triangle &pos_tri, const Fvector* V_array, bool sameMesh)')
    .replace(/bool common([012]) =\s*([^;]+);/g,'bool common$1 = sameMesh && ($2);')
    .replace(/CDB::TRI\*\s+T_array\s*=[^;]+;\s*const Fvector\*\s+V_array\s*=[^;]+;\s*if\(no_last_pos\|\|!last_box\.contains\(box\)\)/,
      'auto* owner=inl_ph_world().ObjectSpace().GetStaticModel();\n'+
      '    const bool reuse=!no_last_pos && last_box.contains(box);\n    if(!reuse)')
    .replace('data->cashed_tries.push_back(Res->id);',
      'auto face=GammaSpatial::resolve(owner,Res->id);\n'+
      '            VERIFY(face.model);\n            if(face.model)data->cashed_tries.push_back(face);')
    .replace('bool spushing_neg=*pushing_neg;',
      'const auto* solidVerts=*pushing_neg?GammaSpatial::verticesFor(owner,data->neg_tri):nullptr;\n'+
      '    const auto* passableVerts=*pushing_b_neg?GammaSpatial::verticesFor(owner,data->b_neg_tri):nullptr;\n'+
      '    if(!solidVerts)*pushing_neg=false;\n    if(!passableVerts)*pushing_b_neg=false;\n'+
      '    bool spushing_neg=*pushing_neg;')
    .replace('CalculateTri(data->neg_tri,p,neg_tri,V_array);',
      'const Fvector* V_array=solidVerts;\n        CalculateTri(data->neg_tri,p,neg_tri,V_array);')
    .replace('CalculateTri(data->b_neg_tri,p,b_neg_tri,V_array);',
      'const Fvector* V_array=passableVerts;\n        CalculateTri(data->b_neg_tri,p,b_neg_tri,V_array);')
    .replace('gl_cl_tries_state.resize(', 'gl_cl_tries_state.clear_not_free();\n    gl_cl_tries_state.resize(')
    .replace('CDB::TRI* T = T_array + *I;',
      'CDB::TRI* T=I->triangle();\n        const Fvector* V_array=I->vertices();')
    .replace('if(!b_pushing&&(!intersect||no_last_pos))',
      'const int previousContacts=ret;\n                if(!b_pushing&&(!intersect||no_last_pos))')
    .replace(/if\(no_last_pos\)\s*pos_tries.push_back\(tri\);/,
      'if(ret>previousContacts && I->package>=0)GammaSpatial::recordSupport(I->package,reuse);\n'+
      '                if(no_last_pos)pos_tries.push_back(tri);')
    .replace(/(for\(i=pos_tries\.begin\(\);pos_tries\.end\(\) != i;\+\+i\)\s*\{)\s*VERIFY/g,
      '$1\n                const Fvector* V_array=GammaSpatial::verticesFor(owner,i->T);\n                VERIFY')
    .replace(/negative_tri_set_ignored_by_positive_tri\( (b_)?neg_tri, \*i, V_array \)/g,
      (_,prefix)=>'negative_tri_set_ignored_by_positive_tri( '+(prefix||'')+
        'neg_tri, *i, V_array, V_array==GammaSpatial::verticesFor(owner,'+(prefix||'')+'neg_tri.T) )'));

  // CDB results already carry the three positions and material in world space.
  for(const [file,lookup] of [['../Layers/xrRender/DetailManager_Decompress.cpp','xrc.r_begin()[tid]'],
                              ['../Layers/xrRenderPC_R4/light_GI.cpp','*R']]){
    edit(file,s=>(file.includes('DetailManager_Decompress')?s
      .replace('#include "DetailManager.h"','#include "DetailManager.h"\n#include "../../xrCDB/GammaPass.h"\n#include "../../xrEngine/IGame_Level.h"')
      .replace('// Position (Y)',String.raw`if(strstr(Core.Params,"-gamma_yanov")&&g_pGameLevel&&Item_P.z<-350&&Item_P.z>-998){
                auto* path=GammaPass::road(g_pGameLevel->ObjectSpace.GetStaticModel());
                if(path&&_abs(Item_P.x-path->sample(-Item_P.z).x)<(Item_P.z<-433&&Item_P.z>-902?3.55f:1.9f))continue;
            }
            // Position (Y)`):s)
      .replace(/CDB::TRI\*\s+tris\s*=[^;]+;\s*Fvector\*\s+verts\s*=[^;]+;/,'')
      .replace(/CDB::TRI&\s+T\s*= tris\[[^;]+;/,'auto& T='+lookup+';')
      .replace(/Fvector\s+Tv\[3\]\s*=\s*\{ verts\[[^;]+;/,'Fvector* Tv=T.verts;'));
  }
  edit('../Layers/xrRender/WallmarksEngine.cpp',s=>s
    .replace(/CDB::TRI\* tris\s*=\s*g_pGameLevel->ObjectSpace.GetStaticTris\(\);/,
      'auto* model=g_pGameLevel->ObjectSpace.GetStaticModel();')
    .replace(/CDB::TRI\*\s+T\s*= tris\+xrc\.r_begin\(\)\[t\]\.id;/,
      'const auto& result=xrc.r_begin()[t];\n            auto* T=GammaSpatial::resolve(model,result.id).triangle();')
    .replace('pVerts[T->verts[0]],pVerts[T->verts[1]],pVerts[T->verts[2]]',
             'result.verts[0],result.verts[1],result.verts[2]')
    .replace(/#include\s+"stdafx\.h"/i,'$&\n#include "../../xrCDB/GammaSpatial.h"'));

  // These CoP callers all consume the same static query result. Resolve the
  // hit before any material, decal, visibility or foot placement lookup.
  const game='../xrGame/';
  const files=['Feel_Vision.cpp','xr_efflensflare.cpp','../Layers/xrRender/ParticleEffectDef.cpp',
    ...['Actor_Feel','CustomRocket','Explosive','HUDTarget','HudItem','Level','Level_Bullet_Manager',
        'Level_bullet_manager_firetrace','PHMovementControl','ai/monsters/poltergeist/poltergeist_ability',
        'entity_alive','ik_foot_collider','physics_game','visual_memory_manager','wallmark_manager']
      .map(name=>game+name+'.cpp')];
  for(const file of files){
    const depth=file.split('/').length-(file.startsWith('../')?2:0);
    const include='../'.repeat(depth)+'xrCDB/GammaSpatial.h';
    edit(file,s=>{
      const base='Level().ObjectSpace.GetStaticModel()';
      const g='g_pGameLevel->ObjectSpace.GetStaticModel()';
      const model=file.startsWith(game)?base:g;
      const resolve=id=>'GammaSpatial::resolve('+model+','+id+')';
      s=s.replace(/#include\s+"(?:stdafx|pch_script)\.h"/i,'$&\n#include "'+include+'"');
      if(!s.includes(include))throw Error('Missing include in '+file);
      if(file===game+'Level.cpp'){
        if(!/void CLevel::OnFrame\s*\(\)/.test(s)||!s.includes('m_ph_commander_scripts->update'))
          throw Error('Missing level update hook');
        s=s.replace(/void CLevel::OnFrame\s*\(\)/,'#include "GammaAtlasObjects.inl"\n$&')
          .replace(/m_ph_commander_scripts->update\s*\(\);/,'$&\n    GammaAtlasRefresh(*this);');
      }
      if(file.endsWith('/wallmark_manager.cpp')){
        s=s.replace(/CDB::TRI\*\s+T_array\s*=[^;]+;\s*Fvector\*\s+V_array\s*=[^;]+;/,'')
          .replace(/CDB::TRI\*\s+_t\s*= T_array \+ Res->id;/,
            'auto face='+resolve('Res->id')+';\n        auto* _t=face.triangle();\n        auto* V_array=face.vertices();');
      }
      if(file.endsWith('/ik_foot_collider.cpp')){
        s=s.replace(/Level\( \)\.ObjectSpace\.GetStaticModel\(\)->get_tris_count\(\) > ([\w.]+)/g,
            (_,id)=>resolve(id)+'.model')
          .replace(/Level\(\)\.ObjectSpace\.GetStaticVerts\(\);(\s*tri_plane)/,
            'GammaSpatial::verticesFor('+base+',&tri);$1');
      }
      // Some call sites declare the vertex buffer first. Always bind it to
      // the same hit even if a previous ray visited another package.
      s=s.replace(/Fvector\*\s+pVerts\s*=\s*Level\(\)\.ObjectSpace\.GetStaticVerts\(\);(?=\s*CDB::TRI\*\s+pTri\s*=[^;]+\+\s*([\w.]+);)/g,
        (_,id)=>'Fvector* pVerts='+resolve(id)+'.vertices();');
      s=s.replace(/(?:Level\(\s*\)\.|g_pGameLevel->)ObjectSpace\.GetStaticTris\(\s*\)\s*\+\s*([\w.]+)/g,
        (_,id)=>resolve(id)+'.triangle()');
      const triName=file.endsWith('/CustomRocket.cpp')?'l_pUD->neg_tri':
        file.endsWith('/ik_foot_collider.cpp')?'tri':
        /\/(wallmark_manager|entity_alive)\.cpp$/.test(file)?'pTri':'T';
      return s.replace(/(?:Level\(\s*\)\.|g_pGameLevel->)ObjectSpace\.GetStaticVerts\(\s*\)/g,
        'GammaSpatial::verticesFor('+model+','+triName+')');
    });
  }
}
