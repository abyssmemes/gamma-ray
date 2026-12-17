// Hook the legacy compilation units through stage.mjs so every edit is
// applied once to the pinned AXR sources, including in an incremental tree.
export const airHeader=[/#include "stdafx.h"/,s=>s+'\n#include "../xrEngine/GammaAirApi.h"'];
export const airWorld=[
  [/IGame_Level::IGame_Level\s*\(\)/,s=>'#include "GammaAirHost.inl"\n'+s],
  [/void\s+IGame_Level::OnFrame\s*\(\s*\)\s*\{/,s=>s+'\n    GammaAirApi::tick(*this);']
];
export const saveAir=
  '\n        if(strstr(Core.Params,"-gamma_scatter")){\n'+
  '            unsigned words[GammaAirApi::maxWords];unsigned n=GammaAirApi::snapshot(words);\n'+
  '            if(n){stream.open_chunk(GammaAirApi::saveChunk);stream.w(words,n*4);stream.close_chunk();}\n        }';
export const loadAir=
  '\n    if(strstr(Core.Params,"-gamma_scatter")){\n'+
  '        unsigned n=source.find_chunk(GammaAirApi::saveChunk);\n'+
  '        if(source.tell()>source.length()||n>source.length()-source.tell())n=0;\n'+
  '        GammaAirApi::loading(n?source.pointer():nullptr,n);\n    }';
export function patchAir(patch,r4){
  patch('../xrGame/step_manager.cpp',[airHeader,
    [/event_on_step\(\);/,s=>'if(strstr(Core.Params,"-gamma_scatter")&&is_on_ground())\n'+
      '                GammaAirApi::contact(m_object->Position(),m_object->material().last_material_idx(),.07f*m_step_info.params.step[i].power);\n            '+s]
  ]);
  patch('../xrGame/Actor_Movement.cpp',[airHeader,
    [/#include "actor.h"/,s=>s+'\n#include "material_manager.h"'],
    [/this->callback\(GameObject::eOnActorLand\)/,s=>
      'if(strstr(Core.Params,"-gamma_scatter"))GammaAirApi::contact(Position(),material().last_material_idx(),\n'+
      '                .045f*character_physics_support()->get_movement()->GetContactSpeed());\n            '+s]
  ]);
  patch('../xrGame/WeaponFire.cpp',[airHeader,
    [/for\(int i = 0; i < l_cartridge.param_s.buckShot; \+\+i\)/,s=>
      'if(strstr(Core.Params,"-gamma_scatter"))GammaAirApi::fire(P,D);\n    '+s]
  ]);
  patch(r4+'r4_rendertarget_phase_combine.cpp',[
    [/#include "stdafx.h"/,s=>s+'\n#include "GammaAirBindR4.inl"'],
    ...['s_combine','s_combine_msaa\\[0\\]','s_combine_msaa\\[i\\]'].map(name=>[
      new RegExp('RCache\\.set_Element\\s*\\(\\s*'+name+'->E\\[0\\]\\s*\\);'),s=>s+'\n        bindGammaAir();'])
  ]);
}
