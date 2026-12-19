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
    ...['ValidateMState','CheckControls'].map(name=>[new RegExp('void CActor::g_cl_'+name+'\\([^\\{]+\\{'),s=>s+
      '\n    extern int GammaActorStance(CPHMovementControl*);\n    const int pose=GammaActorStance(character_physics_support()->get_movement());\n    if(pose==0)mstate_wf&=~mcCrouch;\n    else if(pose>0){\n        mstate_wf|=mcCrouch;\n        if(pose==2)mstate_wf|=mcAccel;else mstate_wf&=~mcAccel;\n    }']),
    [/#include "actor.h"/,s=>s+'\n#include "material_manager.h"'],
    [/this->callback\(GameObject::eOnActorLand\)/,s=>
      'if(strstr(Core.Params,"-gamma_scatter"))GammaAirApi::contact(Position(),material().last_material_idx(),\n'+
      '                .045f*character_physics_support()->get_movement()->GetContactSpeed());\n            '+s]
  ]);
  patch('../xrGame/WeaponFire.cpp',[airHeader,
    [/for\(int i = 0; i < l_cartridge.param_s.buckShot; \+\+i\)/,s=>
      'if(strstr(Core.Params,"-gamma_scatter"))GammaAirApi::fire(P,D);\n    '+s]
  ]);
  // The initial radius is 8 m. Applying the active-light dead band
  // to an unregistered lamp or an omni face quantises authoring data.
  patch('../Layers/xrRender/light.cpp',[
    [/_max\s*\(range\*0\.1f,EPS_L\);/,s=>
      '(!flags.bActive&&(flags.type==POINT||flags.type==OMNIPART))?EPS_L:'+s]
  ]);
  patch('../Layers/xrRender/Blender_Recorder_StandartBinding.cpp',[
    [/class cl_wind_params : public R_constant_setup/,s=>`
#ifdef USE_DX11
#include "../xrRenderPC_R4/GammaPostR4.h"
static struct GammaOpticsBinder : public R_constant_setup {
    void setup(R_constant* C) override {
        const auto settings=GammaPostR4::environment();
        RCache.set_c(C,settings.cloudShade-.68f,settings.ripples-1.f,0.f,0.f);
    }
} gammaOptics;
#endif
`+s],
    [/r_Constant\("wind_params", &binder_wind_params\);/,s=>s+'\n#ifdef USE_DX11\n    r_Constant("gammaWeatherOptics", &gammaOptics);\n#endif']
  ]);
  patch(r4+'xrRender_R4.vcxproj',[
    [/<ClCompile Include="r4\.cpp" \/>/,s=>s+'\n    <ClCompile Include="GammaLightR4.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader><ExceptionHandling>Sync</ExceptionHandling></ClCompile>\n    <ClCompile Include="GammaPostR4.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader><ExceptionHandling>Sync</ExceptionHandling></ClCompile>\n    <ClCompile Include="GammaCloudsR4.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader><ExceptionHandling>Sync</ExceptionHandling></ClCompile>']
  ]);
  // Extract the original format selection once. Both eager and deferred
  // allocation must use the same MSAA, mixed depth and FP16 decisions.
  patch(r4+'r4_rendertarget.h',[
    [/CRenderTarget\s*\(\);(?=\s*~CRenderTarget)/,s=>
      'void GammaCreatePost(u32 samples);\n    unsigned GammaPostSurfaces();\n    '+s]
  ]);
  // Keep the original format, viewport, bloom switch and mip dimensions of
  // each pass. Only the time of allocation changes in an embedded world.
  const post=[];
  const postBlocks=[
    /rt_dof\.create[^;]+;/,
    /rt_smaa_edgetex\.create[^;]+;\s*rt_smaa_blendtex\.create[^;]+;/,
    /rt_sunshafts_0\.create[^;]+;\s*rt_sunshafts_1\.create[^;]+;/,
    /\/\/ RT Blur\s+rt_blur_h_2\.create[\s\S]*?rt_ssfx_bloom_tmp4_2\.create[^;]+;[^\n]*\n\s*\}/
  ];
  function postFunctions(){
    const source=post.join('\n');
    const fields=Array.from(new Set([...source.matchAll(/\b(rt_\w+)\.create/g)].map(m=>m[1])));
    if(fields.length<30)throw Error('Incomplete R4 post-processing allocation');
    return [
      'void CRenderTarget::GammaCreatePost(u32 SampleCount){',
      '    auto vp_params_main_secondary=rt_Generic_0->creationParams;',
      '    const u32 w=vp_params_main_secondary[0].w,h=vp_params_main_secondary[0].h;',
      source,
      '}',
      'unsigned CRenderTarget::GammaPostSurfaces(){',
      '    std::set<ID3DTexture2D*> textures;',
      '    auto add=[&](ref_rt& r){if(r&&r->pSurface)textures.insert(r->pSurface);};',
      fields.map(name=>'    add('+name+');').join('\n'),
      '    return unsigned(textures.size());',
      '}',''
    ].join('\n');
  }
  let allocateGBuffer;
  patch(r4+'r4_rendertarget.cpp',[
    ...postBlocks.map((block,i)=>[block,s=>{
      post.push(s);
      return i===postBlocks.length-1?'if(!deferTargets)GammaCreatePost(SampleCount);':'';
    }]),
    [/rt_Position\.create\(r2_RT_P,[\s\S]*?(?=\/\/ generic\(LDR\) RTs)/,s=>{
      allocateGBuffer=s.replace(/\brt_(\w+)\.create/g,'target.rt_$1.create');
      return 'if(!deferTargets)GammaLevelResidency::createGBuffer(*this,vp_params_main_secondary,SampleCount);\n        ';
    }],
    [/rt_smap_depth\.create\(r2_RT_smap_depth,[^\n]+;/,s=>'if(!deferTargets)'+s],
    [/rt_smap_depth_minmax\.create\(r2_RT_smap_depth_minmax,[^\n]+;/,s=>'if(!deferTargets)'+s],
    [/CRenderTarget::CRenderTarget\s*\(\s*\)\s*\{/,s=>
      '#include "../../xrEngine/GammaPlay.h"\n#include <set>\n'+postFunctions()+'namespace GammaLevelResidency {\n'+
      'static void createGBuffer(CRenderTarget& target,xr_vector<RtCreationParams>& vp_params_main_secondary,u32 SampleCount){\n'+
      allocateGBuffer+'\n}\n}\n#include "GammaTargetsR4.inl"\n'+s+
      '\n    const bool deferTargets=GammaLevelResidency::hasNativeQueue();'],
    [/(\}\s*)(?=CRenderTarget::~CRenderTarget)/,s=>'    if(deferTargets)GammaLevelResidency::reportTargets(*this,"boot");\n'+s],
    [/CRenderTarget::~CRenderTarget\s*\(\s*\)\s*\{/,s=>s+'\n    if(GammaPlayActive)GammaLevelResidency::reportTargets(*this,"end");\n    extern void GammaReleaseVolume();GammaReleaseVolume();\n    extern void GammaReleasePost();GammaReleasePost();']
  ]);
  patch(r4+'r4_rendertarget_accum_direct.cpp',[
    [/#include "..\/..\/xrEngine\/environment.h"/,s=>s+'\n#include "GammaVolumeHostR4.inl"'],
    [/void CRenderTarget::accum_direct\s*\([\s\S]+/,s=>{
      let count=0;
      const changed=s.replace(/m_shadow.mul\s*\(xf_project,\s*xf_invview\);/g,m=>{
        count++;
        return m+'\n            if(sub_phase==SE_SUN_NEAR&&strstr(Core.Params,"-gamma_scatter")&&RImplementation.o.HW_smap)\n'+
          '                GammaVolumeR4::host().update(&xf_project,rt_smap_depth->pTexture->get_SRView(),&fuckingsun->direction);';
      });
      if(count!==3)throw Error('Expected three shadow paths');
      return changed.replace(/void CRenderTarget::accum_direct(?:_f|_cascade)?\s*\([^)]*\)\s*\{/g,
        m=>m+'\n    GammaVolumeR4::SkyBinding gammaSky;');
    }]
  ]);
  patch(r4+'r4_rendertarget_phase_combine.cpp',[
    [/hr = HW\.m_pSwapChain->GetBuffer\([^;]+;\s*HW\.pContext->CopyResource\( t_ss_async, pBuffer \);/,()=> 'extern HRESULT GammaBackBuffer(ID3D11Texture2D**);\n        hr=GammaBackBuffer(&pBuffer);\n        if(SUCCEEDED(hr)){HW.pContext->CopyResource(t_ss_async,pBuffer);pBuffer->Release();}'],
    [/#include "..\/..\/xrEngine\/environment.h"/,s=>s+'\n#include "GammaAirBindR4.inl"\n#include "GammaPostHostR4.inl"\nvoid GammaReleasePost(){GammaPostR4::release();GammaLightR4::release();}'],
    [/if \(ps_r2_ls_flags\.test\(R2FLAG_DOF\)\)\s*phase_dof\(\);/,()=> 'if (!gammaLens && ps_r2_ls_flags.test(R2FLAG_DOF)) phase_dof();'],
    [/vDofKernel\.mul\(kernel_size\);/,s=>'if(gammaLens)kernel_size=0;\n        '+s],
    [/RCache\.set_c\s*\("ssao_kernel_size",\s*fSSAOKernelSize\s*\);/,s=>s+'\n        GammaPostR4::LightBinding gammaLight(rt_Position->pTexture->get_SRView(),rt_Accumulator->pTexture->get_SRView());'],
    [/RImplementation\.r_dsgraph_render_water\(\);/,s=>'{GammaPostR4::WaterBinding water;\n        '+s+'}'],
    [/phase_flares\(\);/,s=>s+'\n    if(!_menu_pp)GammaPostR4::combine(rt_Position?rt_Position->pTexture->get_SRView():nullptr);'],
    [/void\s+CRenderTarget::phase_combine\s*\(\s*\)\s*\{/,s=>s+'\n    GammaVolumeR4::SkyBinding gammaSky;\n    const bool gammaBelow=GammaAtlasR4::sheltered();\n    const bool gammaLens=GammaPlayActive&&g_pGameLevel&&RImplementation.currentViewPort==MAIN_VIEWPORT&&!RImplementation.o.dx10_msaa&&strstr(Core.Params,"-gamma_scatter")&&GammaPostR4::controlsDof();'],
    [/g_pGamePersistent->Environment\(\)\.RenderLast\(\);/,s=>'if(!gammaBelow) '+s],
    [/if \(ps_r_sun_shafts > 0 &&/,s=>s.replace('if (','if (!gammaBelow && ')],
    [/if \(ps_r2_postscreen_flags\.test\(R2FLAG_RAIN_DROPS\)/,s=>s.replace('if (','if (!gammaBelow && ')],
    [/g_pGamePersistent->Environment\(\)\.RenderFlares\(\);/,s=>'if(!gammaBelow) '+s],
    [/RCache.set_Element\s*\(s_combine->E\[0\]\s*\);/,s=>'GammaVolumeR4::Binding gammaVolume;\n        '+s],
    ...['s_combine','s_combine_msaa\\[0\\]','s_combine_msaa\\[i\\]'].map(name=>[
      new RegExp('RCache\\.set_Element\\s*\\(\\s*'+name+'->E\\[0\\]\\s*\\);'),s=>s+'\n        bindGammaAir();'])
  ]);
}
