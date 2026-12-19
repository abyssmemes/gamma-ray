// Prepare only the generated AXR tree. Keep legacy source encodings byte-for-byte.
import {execFileSync} from 'node:child_process';
import {existsSync, mkdirSync, readFileSync, writeFileSync, unlinkSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {join} from 'node:path';
import {horizonShaders,bridgeShaders,scatterR4Shaders,volumeR4Shaders,waterR4Shaders,surfaceR4Shaders,cloudsR4Shaders} from './horizon-shaders.mjs';
import {patchAir,airHeader,airWorld,saveAir,loadAir} from './patch-air.mjs';
import {patchPhysics} from './patch-physics.mjs';

process.chdir(fileURLToPath(new URL('..',import.meta.url)));
const revision='823d7af77653d6ecd817d848ca5492dcab061558';
const git=(...args)=>execFileSync('git',['-C','Advanced-X-Ray',...args],{maxBuffer:8*1024*1024});
if(git('rev-parse','HEAD').toString().trim()!==revision)
  throw Error('Expected Advanced-X-Ray '+revision+'. Run git submodule update --init.');
const base='.build/axr', stamp=join(base,'.source');
const dir='SourcesAXR/xrEngine';
mkdirSync(base,{recursive:true});
if(!existsSync(stamp)) {
  const archive='.build/axr.tar';
  git('archive','-o','../'+archive,revision,'SourcesAXR','SDK');
  execFileSync('tar',['-xf',archive,'-C',base]);
  unlinkSync(archive);
  writeFileSync(stamp,revision);
}
if(readFileSync(stamp,'utf8')!==revision) throw Error('Different AXR revision in '+base);
function put(name,buf) {
  const dest=join(base,dir,name);
  if(!existsSync(dest)||!readFileSync(dest).equals(buf)) writeFileSync(dest,buf);
}
// Profile the routine that actually executes. Its position in seqParallel
// changes with visibility, A-Life updates and AI requests.
const jobNames=new Map([
  ['../xrGame/Level.cpp',{'CLevel::script_gc':'lua_gc'}],
  ['../xrGame/alife_update_manager.cpp',{'CALifeUpdateManager::update':'alife'}],
  ['../xrGame/CustomMonster.cpp',{'CCustomMonster::Exec_Visibility':'visibility','CCustomMonster::update_sound_player':'sound_player'}],
  ['../xrGame/ai/stalker/ai_stalker.cpp',{'CAI_Stalker::update_object_handler':'object_handler'}],
  ['../xrGame/map_manager.cpp',{'CMapManager::Update':'map'}],
  ['../xrGame/GametaskManager.cpp',{'CGameTaskManager::UpdateTasks':'tasks'}],
  ['../xrGame/level_sounds.cpp',{'CLevelSoundManager::Update':'level_sound'}],
  ['../xrGame/detail_path_builder.h',{process_impl:'detail_path'}],
  ['../xrGame/level_path_builder.h',{process_impl:'level_path'}],
  ['../Layers/xrRender/HOM.cpp',{'CHOM::MT_RENDER':'occlusion'}]
]);
const namedFiles=new Set();
function frameSection(label,pattern){
  return [pattern,s=>'{const auto gammaStart=GammaThreadTrace::beginSection();\n        '+s+
    '\n        GammaThreadTrace::section("'+label+'",gammaStart);}'];
}
function partScope(name){
  return 'GammaThreadTrace::PartScope gammaPart(GammaThreadTrace::Part::'+name+');';
}
function measureBlock(name,pattern){
  return [pattern,s=>'{ '+partScope(name)+'\n        '+s+'\n    }'];
}
function measureValue(name,pattern){
  return [pattern,s=>'[&](){ '+partScope(name)+' return '+s+'; }()'];
}
function patch(name,edits) {
  const source=join(dir,name).replaceAll('\\','/');
  let src=git('show',revision+':'+source).toString('latin1');
  if(name==='../xrGame/Level.cpp'){
    edits=[...edits,
      [/CLevel::~CLevel\(\)\s*\{/,s=>s+'\n    extern void GammaPlayReleaseLights();GammaPlayReleaseLights();\n    extern void GammaPlayResetTrigger();GammaPlayResetTrigger();\n    extern void GammaReportRelease();GammaReportRelease();'+
        '\n    extern void GammaReportSounds();GammaReportSounds();'],
      [/#include "pch_script.h"/,s=>s+'\n#include "../xrEngine/GammaFrameProfile.h"'],
      [/void CLevel::ProcessGameEvents\s*\(\s*\)\s*\{/,s=>'#include "GammaSpawnStacks.inl"\n#include "../xrScripts/GammaBindTrace.h"\n'+s+
        '\n    GammaSpawnStacks::Batch gammaStacks;\n    GammaBindTrace::Batch gammaCalls(Device.dwFrame);'],
      [/cl_Process_Spawn\(P\);/,s=>'gammaStacks.packet();\n                    '+partScope('Spawn')+'\n                    '+s],
      [/cl_Process_Event\(dest, type, P\);/,s=>partScope('Event')+'\n                    '+s],
      frameSection('network',/ClientReceive\s*\(\s*\);/),
      frameSection('events',/ProcessGameEvents\s*\(\s*\);/),
      frameSection('scripts',/ai\(\)\.script_engine\(\)\.script_process\s*\(ScriptEngine::eScriptProcessorLevel\)->update\(\);/),
      [/void CLevel::OnFrame\s*\(\)/,s=>'#include "../xrEngine/GammaPlayGame.inl"\n'+s],
      [/GammaAtlasRefresh\(\*this\);/,s=>s+'\n        if(GammaPlayActive)GammaPlayPublish(*this);'],
      frameSection('atlas',/GammaAtlasRefresh\(\*this\);/),
      [/lua_gc\s*\(ai\(\)\.script_engine\(\)\.lua\(\), LUA_GCSTEP, psLUA_GCSTEP\);/,()=> '#include "GammaLuaStep.inl"']
    ];
  }
  if(jobNames.has(name)){
    namedFiles.add(name);
    const relative='../'.repeat(name.split('/').length-2)+'xrEngine/GammaWorkTag.h';
    edits=[...edits,[name.endsWith('.h')?/#pragma once/:/#include "(?:stdafx|pch_script)\.h"/i,
      s=>s+'\n#include "'+relative+'"']];
    for(const [fn,label] of Object.entries(jobNames.get(name))){
      edits.push([new RegExp('\\b'+fn+'\\s*\\([^()]*\\)\\s*\\{'),s=>s+'\n    GammaThreadTrace::mark("'+label+'");']);
    }
  }
  for(const [anchor,value] of edits) {
    const matches=src.match(new RegExp(anchor.source,'g'));
    if(matches?.length!==1) throw Error('Expected exactly one anchor in '+name+' for '+anchor);
    src=src.replace(anchor,()=>value(matches[0]));
  }
  put(name,Buffer.from(src,'latin1'));
}
for(const file of ['GammaPlay.h','GammaPlayEngine.inl','GammaPlayStep.inl','GammaPlayDynamics.inl','GammaPlayCharacter.inl','GammaPlayAction.h','GammaPlayAction.inl','GammaPlayEntity.inl','GammaPlayGeometry.inl','GammaPlayGame.inl','GammaPlayLights.inl','GammaPlayInput.inl','GammaPlayR4.inl','GammaDeviceR4.inl'])put(file,readFileSync('engine/'+file));
patch('../Layers/xrRender/ResourceManager.cpp',[
  [/void CResourceManager::DeferredUpload\(\)\s*\{\s*if \(!RDEVICE.b_is_Ready\) return;/,s=>
    '#if defined(R_R4) && RENDER == R_R4\nnamespace GammaLevelResidency { bool deferTextureBatch(); }\n#endif\n'+s+
    '\n#if defined(R_R4) && RENDER == R_R4\n'+
    '    if(GammaLevelResidency::deferTextureBatch()){\n'+
    '        unsigned files=0;\n'+
    '        for(const auto& item:m_textures){\n'+
    '            if(!item.second->flags.bLoaded&&!item.second->pSurface&&item.first[0]!=\'$\')++files;\n'+
    '        }\n'+
    '        Msg("* GRE textures: native registered=%u deferred=%u",unsigned(m_textures.size()),files);\n'+
    '        return;\n    }\n#endif']
]);
// The normal shader binding already calls apply_load. Support direct surface
// reads during the native interval without allocating unrelated resources.
patch('../Layers/xrRenderDX10/dx10SH_Texture.cpp',[
  [/ID3DBaseTexture\*\s*CTexture::surface_get\s*\(\)\s*\{\s*if \(!this\)\s*return nullptr;/,s=>
    '#if defined(R_R4) && RENDER == R_R4\nnamespace GammaLevelResidency { bool deferred(); }\n#endif\n'+s+
    '\n#if defined(R_R4) && RENDER == R_R4\n'+
    '    if(!flags.bLoaded&&!pSurface&&cName.size()&&cName.c_str()[0]!=\'$\'&&GammaLevelResidency::deferred())Load();\n#endif']
]);
patch('../Layers/xrRender/dxRenderDeviceRender.cpp',[
  [/void dxRenderDeviceRender::Clear\(\)\s*\{\s*#ifdef USE_DX11/,s=>s+'\n    if(!RCache.get_ZB())return;'],
  [/void dxRenderDeviceRender::ClearTarget\(\)\s*\{\s*#ifdef USE_DX11/,s=>s+'\n    if(!RCache.get_RT())return;'],
  [/if \(psDeviceFlags.test\(rsClearBB\)\)/,s=>s.replace('if (','if (RCache.get_RT() && ')],
  [/#include "dxRenderDeviceRender.h"/,s=>s+'\n#ifdef USE_DX11\n#include "../../xrEngine/GammaPlayR4.inl"\nnamespace GammaFrame12 {bool submitted(unsigned);}\n#endif'],
  [/HW\.m_pSwapChain->Present\(bUseVSync \? 1 : 0, 0\);/,s=>'if(!GammaPlayActive||!GammaFrame12::submitted(Device.dwFrame)){\n        if(GammaPlayActive){GammaPlayPresent();HW.pContext->Flush();}\n        else '+s+'\n        }']
]);
patch('EngineAPI.cpp',[
  [/#include "EngineAPI.h"/,s=>s+'\n#include "GammaPlay.h"\nstatic HMODULE GammaPlayLoad(const char* file){\n    if(!GammaPlayActive)return LoadLibraryA(file);\n    wchar_t path[MAX_PATH];\n    DWORD n=GetModuleFileNameW(GetModuleHandleW(L"GammaXR.dll"),path,MAX_PATH);\n    if(!n||n>=MAX_PATH)return nullptr;\n    auto* leaf=wcsrchr(path,L\'\\\\\');\n    if(!leaf)return nullptr;\n    leaf[1]=0;\n    for(;*file&&n<MAX_PATH-1;++file,++n){*++leaf=wchar_t(*file);leaf[1]=0;}\n    return *file?nullptr:LoadLibraryExW(path,nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);\n}\n#undef LoadLibrary\n#define LoadLibrary GammaPlayLoad']
]);
put('GammaDiagnostics.cpp',readFileSync('engine/GammaDiagnostics.cpp'));
for(const name of ['GammaWeatherProfile.inl','GammaWeatherR4.inl'])put(name,readFileSync('engine/'+name));
patch('Environment.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaPlay.h"'],
  [/void CEnvironment::OnFrame\s*\(\)/,s=>'#include "GammaWeatherR4.inl"\n'+s],
  [/calculate_dynamic_sun_dir\s*\(\s*\);/,s=>s+'\n    GammaWeatherR4::update(CurrentEnv,wetness_accum);\n    if(GammaPlayActive&&CurrentEnv){\n        const float prior=CurrentEnv->fog_density;\n        GammaPlayActive->lighting(GammaPlayActive->self,&CurrentEnv->sun_color.x,&CurrentEnv->fog_density,&CurrentEnv->ambient.x,&CurrentEnv->fog_color.x);\n        if(CurrentEnv->fog_density!=prior){\n            if(prior>0.f)CurrentEnv->lowland_fog_density*=CurrentEnv->fog_density/prior;\n            CurrentEnv->fog_near=(1.f-CurrentEnv->fog_density)*.85f*CurrentEnv->fog_distance;\n        }\n    }']
]);
for(const file of ['GammaHorizon.cpp','GammaHorizon.h','GammaTerrainPaint.inl','GammaHeightFile.h','GammaGroundPages.h','GammaFramePacer.h','GammaVideo.h','GammaHeadroom.h','GammaRegionPlan.h','GammaMemoryMonitor.inl','GammaLanding.inl','GammaDetail.h','GammaPageFeedback.h','GammaBackend12.h','GammaDevelop12.h','GammaUpscale12.h','GammaWaterTrail.h','GammaLightGrid.h','GammaScattering.h'])put(file,readFileSync('engine/'+file));
put('GammaForest.inl',readFileSync('engine/GammaForest.inl'));
put('GammaScene.inl',readFileSync('engine/GammaScene.inl'));
put('GammaTextures.inl',readFileSync('engine/GammaTextures.inl'));
put('GammaNature.inl',readFileSync('engine/GammaNature.inl'));
for(const name of ['GammaWeather.inc','GammaRayShadows.inl','GammaWeather.inl','GammaClouds.inl','GammaScatterVolume.inl','GammaLocalAir.inl','GammaAirProfile.inl','GammaAirEvents.inl','GammaMarsh.inl','GammaWalk.inl','GammaHud.inl','GammaGpuBudget.inl','GammaProbes.inl','GammaLampShadows.inl'])put(name,readFileSync('engine/'+name));
for(const name of ['GammaGroups.inl','GammaInstanceDraw.inl'])put(name,readFileSync('engine/'+name));
put('GammaHorizon.inc',horizonShaders());
put('GammaThreadTrace.inl',readFileSync('engine/GammaThreadTrace.inl'));
put('GammaWorkTag.h',readFileSync('engine/GammaWorkTag.h'));
put('GammaFrameProfile.h',readFileSync('engine/GammaFrameProfile.h'));
put('../xrGame/GammaSpawnStacks.inl',readFileSync('engine/GammaSpawnStacks.inl'));
put('../xrScripts/GammaBindTrace.h',readFileSync('engine/GammaBindTrace.h'));
put('../xrScripts/GammaBindTrace.inl',readFileSync('engine/GammaBindTrace.inl'));
patch('../xrScripts/luabind/src/class_rep.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "../../GammaBindTrace.inl"'],
  [/int luabind::detail::class_rep::gettable\(lua_State\* L\)\s*\{/,s=>s+
    '\n    static char property;\n    GammaBindTrace::Call gammaCall(&property,"luabind","gettable");'],
  [/int force_static_call = lua_toboolean\(L, lua_upvalueindex\(2\)\);/,s=>s+
    '\n    GammaBindTrace::Call gammaCall(rep,GammaBindTrace::active&&rep->crep?rep->crep->name():"method",rep->name);'],
  [/return o\.call\(L, force_static_call != 0\);/,s=>'gammaCall.invoke();\n            '+s]
]);
patch('../xrScripts/luabind/src/function.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "../../GammaBindTrace.h"'],
  [/bool ambiguous = false;/,s=>'GammaBindTrace::Call gammaCall(rep,"global",rep->name());\n        '+s],
  [/return ov_rep\.call\(L, ov_rep\.fun\);/,s=>'gammaCall.invoke();\n            '+s]
]);
put('../xrGame/GammaSoundIndex.inl',readFileSync('engine/GammaSoundIndex.inl'));
put('../xrGame/GammaSoundLookup.inl',readFileSync('engine/GammaSoundLookup.inl'));
patch('../xrGame/sound_player.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "../xrEngine/GammaFrameProfile.h"'],
  measureBlock('SoundParams',/sound_params\.m_priority\s*=\s*priority;[\s\S]*?sound_params\.m_data\s*=\s*data;/),
  measureBlock('SoundInsert',/m_sounds.insert\s*\(std::make_pair\(internal_type,std::make_pair\(sound_params,pair.second\)\)\);/)
]);
patch('../xrGame/script_game_object_inventory_owner.cpp',[
  [/#include "pch_script.h"/,s=>s+'\n#include "../xrEngine/GammaFrameProfile.h"'],
  [/LPCSTR CScriptGameObject::CharacterCommunity\s*\(\)\s*\{/,s=>s+'\n    '+partScope('Community')]
]);
patch('../xrGame/sound_collection_storage.h',[
  [/OBJECTS\s+m_objects;/,s=>s+'\n#include "GammaSoundIndex.inl"']
]);
patch('../xrGame/sound_collection_storage.cpp',[
  [/#include "object_broker.h"/,s=>s+'\n#include "../xrEngine/GammaFrameProfile.h"'],
  [/CSoundCollectionStorage\s*\*g_sound_collection_storage = 0;/,s=>s+
    '\nvoid GammaReportSounds(){if(g_sound_collection_storage&&strstr(Core.Params,"-gamma_threads"))g_sound_collection_storage->gammaReport();}'],
  [/CSoundCollectionStorage::object\s*\(const CSoundCollectionParams &params\)\s*\{/,s=>s+
    '\n    '+partScope('Collection')+'\n#include "GammaSoundLookup.inl"']
]);
put('../xrGame/GammaLuaStep.inl',readFileSync('engine/GammaLuaStep.inl'));
put('GammaWorld.inl',readFileSync('engine/GammaWorld.inl'));
put('GammaAtlasWalk.inl',readFileSync('engine/GammaAtlasWalk.inl'));
put('GammaPassWalk.inl',readFileSync('engine/GammaPassWalk.inl'));
put('GammaContactCheck.inl',readFileSync('engine/GammaContactCheck.inl'));
for(const name of ['GammaAccess.h','GammaAccess.inl','GammaGateCheck.inl'])put(name,readFileSync('engine/'+name));
put('../xrGame/GammaAccessLua.inl',readFileSync('engine/GammaAccessLua.inl'));
put('GammaNavigation.inl',readFileSync('engine/GammaNavigation.inl'));
put('GammaBatch.h',readFileSync('engine/GammaBatch.h'));
put('GammaBudget.h',readFileSync('engine/GammaBudget.h'));
put('GammaResourceProbe.inl',readFileSync('engine/GammaResourceProbe.inl'));
put('GammaNavSession.inl',readFileSync('engine/GammaNavSession.inl'));
put('GammaJourney.inl',readFileSync('engine/GammaJourney.inl'));
put('GammaCourier.inl',readFileSync('engine/GammaCourier.inl'));
put('GammaPatrolRules.h',readFileSync('engine/GammaPatrolRules.h'));
put('GammaDistrict.h',readFileSync('engine/GammaDistrict.h'));
put('GammaResidents.h',readFileSync('engine/GammaResidents.h'));
put('GammaResidents.inl',readFileSync('engine/GammaResidents.inl'));
put('GammaSave.h',readFileSync('engine/GammaSave.h'));
put('GammaSave.inl',readFileSync('engine/GammaSave.inl'));
for(const name of ['GammaRegistry.h','GammaRegistry.inl','GammaRegistryLua.inl','GammaReplay.inl'])put('../xrGame/'+name,readFileSync('engine/'+name));
patch('../xrGame/level_script.cpp',[
  [/void CLevel::script_register\(lua_State \*L\)/,s=>'#include "GammaRegistryLua.inl"\n'+s],
  [/def\("get_saves_lock_status",\s*get_saves_lock_status\)\s*\];/,s=>s+'\n    if(strstr(Core.Params,"-gamma_yanov"))GammaRegistry::exportScripts(L);']
]);
// Each HUD layer owns exactly one animator. Keep AXR's allocator and make
// the nested motion/envelope teardown run even on constructor failure.
patch('../xrGame/player_hud.h',[
  [/#include "\.\.\/xrEngine\/ObjectAnimator.h"/,s=>s+'\n#include <memory>'],
  [/struct movement_layer\s*\{/,s=>
    'struct GammaAnimatorDelete {\n'+
    '    void operator()(CObjectAnimator* p) const noexcept { xr_delete(p); }\n'+
    '};\n'+s],
  ...['movement_layer','script_layer'].map(name=>[
    new RegExp('struct '+name+'\\s*\\{[^{}]*CObjectAnimator\\* anm;[^{}]*\\{[^{}]*anm = xr_new<CObjectAnimator>\\(\\);'),
    s=>s.replace('CObjectAnimator* anm;', 'std::unique_ptr<CObjectAnimator,GammaAnimatorDelete> anm;')
        .replace('anm = xr_new<CObjectAnimator>();','anm.reset(xr_new<CObjectAnimator>());')
  ])
]);
// These rows are detached and reattached when the selected item changes.
// SetAutoDelete(false) leaves the panel responsible for deleting them.
patch('../xrGame/ui/UIInventoryItemParams.cpp',[
  [/m_textArtefacts\.clear\(\);\s*m_stArtefacts\.clear\(\);/,()=>
    'for(auto*& text : m_textArtefacts) xr_delete(text);\n'+
    '    for(auto*& icon : m_stArtefacts) xr_delete(icon);']
]);
patch('../xrGame/ActorInput.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaRegistry.h"'],
  [/if \(!GameConstants::GetMultiItemPickup\(\)\)\s*m_bPickupMode = true;/,s=>
    'if(strstr(Core.Params,"-gamma_yanov")&&!m_pUsableObject&&!m_pPersonWeLookingAt&&!m_pInvBoxWeLookingAt&&\n'+
    '       !m_pObjectWeLookingAt&&!character_physics_support()->get_movement()->PHCapture()&&GammaRegistry::use())return;\n    '+s]
]);
patch('../xrGame/console_commands.cpp',[
  [/#include "pch_script.h"/,s=>s+'\n#include "../xrEngine/GammaSave.h"'],
  [/if \(g_saves_locked\)/,s=>'if(strstr(Core.Params,"-gamma_yanov")&&!GammaSave::canSave())return;\n        '+s]
]);
// Fixed streams for checkpoint replay only. Live play keeps the AXR seeds.
for(const [file,seed] of [['alife_simulator_base.cpp',45402],['alife_spawn_registry.cpp',45403]]){
  patch('../xrGame/'+file,[
    [/u32\(CPU::QPC\(\) & 0xffffffff\)/,s=>
      '(strstr(Core.Params,"-gamma_replay_world")&&strstr(Core.Params,"-gamma_smoke")&&strstr(Core.Params,"-gamma_gate_resume")?'+seed+'u:'+s+')']
  ]);
}
patch('../xrGame/alife_simulator_base2.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaRegistry.h"'],
  [/\bobjects\(\)\.add\s*\(object\);/,s=>s+'\n    if(strstr(Core.Params,"-gamma_yanov"))GammaRegistry::bind(object->ID);'],
  [/\bobjects\(\)\.remove\s*\(object->ID\);/,s=>s+'\n    if(strstr(Core.Params,"-gamma_yanov"))GammaRegistry::release(object->ID);']
]);
patch('../xrGame/alife_object_registry.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaRegistry.h"'],
  [/\+\+object_count;/,s=>s+'\n    GammaRegistry::capture(object->ID,object->ID_Parent,*object->s_name);']
]);
patch('../xrGame/alife_storage_manager.cpp',[airHeader,
  // Correlate start-of-game saves with frame outliers during an editor probe.
  [/void CALifeStorageManager::save\s*\(LPCSTR save_name_no_check,\s*bool update_name\)\s*\{/,s=>s+
    '\n    const bool gammaMeasureSave = strstr(Core.Params,"-gamma_godot_check")!=nullptr;\n'+
    '    LARGE_INTEGER gammaStart{},gammaPacked{},gammaCompressed{},gammaEnd{};\n'+
    '    if(gammaMeasureSave)QueryPerformanceCounter(&gammaStart);'],
  [/source_count\s*=\s*stream.tell\(\);/,s=>'if(gammaMeasureSave)QueryPerformanceCounter(&gammaPacked);\n        '+s],
  [/dest_count\s*=\s*rtc_compress\([^;]+\);/,s=>s+'\n        if(gammaMeasureSave)QueryPerformanceCounter(&gammaCompressed);'],
  [/FS.w_close\s*\(writer\);/,s=>s+
    '\n    if(gammaMeasureSave){\n'+
    '        QueryPerformanceCounter(&gammaEnd);\n'+
    '        Msg("* Gamma save timing: %u %lld %lld %lld",Device.dwFrame,gammaPacked.QuadPart-gammaStart.QuadPart,\n'+
    '            gammaCompressed.QuadPart-gammaPacked.QuadPart,gammaEnd.QuadPart-gammaCompressed.QuadPart);\n    }'],
  [/#include "script_vars_storage.h"/,s=>s+'\n#include "../xrEngine/GammaSave.h"\n#include "GammaRegistry.inl"'],
  [/objects\(\)\.save\s*\(stream\);/,s=>'if(strstr(Core.Params,"-gamma_yanov"))GammaRegistry::begin();\n        '+s],
  [/objects\(\)\.load\s*\(source\);/,s=>
    'if(strstr(Core.Params,"-gamma_replay_world")&&strstr(Core.Params,"-gamma_smoke")&&strstr(Core.Params,"-gamma_gate_resume")){\n'+
    '        ::Random.seed(45401); Msg("* Gamma replay: xr seed 45401");\n    }\n    '+s+
    '\n    const bool gammaValid=!strstr(Core.Params,"-gamma_yanov")||GammaRegistry::read(source,objects().objects(),time_manager().game_time());'],
  [/xr_strcpy\s*\(g_last_saved_game,\s*save_name\);\s*string_path\s+save;/,()=> 'string_path save;'],
  [/g_ScriptVars\.save\s*\(stream\);/,s=>s+saveAir+'\n        if(strstr(Core.Params,"-gamma_yanov")&&(!GammaRegistry::write(stream,time_manager().game_time())||!GammaSave::write(stream))){\n'+
    '            xr_strcpy(m_save_name,save);\n            return;\n        }\n        xr_strcpy(g_last_saved_game,save_name);'],
  [/g_ScriptVars\.load\s*\(source\);/,s=>s+loadAir+'\n    if(strstr(Core.Params,"-gamma_yanov"))GammaSave::read(source,gammaValid);']
]);
// Keep the original return value, short circuit and order of all callbacks.
patch('IGame_ObjectPool.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaFrameProfile.h"'],
  measureBlock('Load',/O->cNameSect_set\s*\(name\);\s*O->Load\s*\(name\);/)
]);
patch('../xrGame/GameObject.cpp',[
  [/#include "pch_script.h"/,s=>s+'\n#include "../xrEngine/GammaFrameProfile.h"\n#include "../xrScripts/GammaBindTrace.h"'],
  measureBlock('Reload',/reload\s*\(\*cNameSect\(\)\);\s*CScriptBinder::reload\s*\(\*cNameSect\(\)\);\s*reinit\s*\(\);\s*CScriptBinder::reinit\s*\(\);/),
  measureBlock('Restore',/net_Load\s*\(ireader\);/),
  [/return\s*\(CScriptBinder::net_Spawn\(DC\)\);/,s=>'{ '+partScope('Binder')+' GammaBindTrace::Binder gammaBinder;\n        '+s+'\n    }']
]);
const spawnEdits=[
  [/#include "pch_script.h"/,s=>s+'\n#include "../xrEngine/GammaFrameProfile.h"'],
  measureValue('Entity',/F_entity_Create\s*\(\*s_name\)/),
  measureBlock('Decode',/E->Spawn_Read\s*\(P\);\s*if \(E->s_flags.is\(M_SPAWN_UPDATE\)\)\s*E->UPDATE_Read\s*\(P\);/),
  measureValue('Create',/Objects.Create\s*\(\*E->s_name\)/),
  measureValue('Init',/O->net_Spawn\s*\(E\)/),
  measureBlock('Callback',/client_spawn_manager\(\).callback\(O\);/),
  measureBlock('Ownership',/cl_Process_Event\(E->ID_Parent, GE_OWNERSHIP_TAKE, GEN\);/)
];
// Replayed client construction and flock direction use independent streams.
// Nested scopes restore their caller's sequence, including early returns.
for(const [path,method,key,stream] of [
  ['Level_network_spawn.cpp',/void CLevel::g_sv_Spawn\s*\(CSE_Abstract\* E\)\s*\{/,'E->ID',4],
  ['ai/crow/ai_crow.cpp',/void CAI_Crow::shedule_Update\s*\(u32 DT\)\s*\{/,'ID()',5]
]){
  const up=path.startsWith('ai/')?'../../':'';
  patch('../xrGame/'+path,[
    ...(path==='Level_network_spawn.cpp'?spawnEdits:[]),
    [/#include "pch_script.h"/,s=>s+'\n#include "'+up+'GammaRegistry.h"\n#include "'+up+'../xrEngine/GammaReplayClock.h"'],
    [method,s=>s+'\n    GammaReplayClock::Scope gammaStream(Device.dwFrame,'+stream+
      ',GammaReplayClock::active()?GammaRegistry::identity('+key+'):0);']
  ]);
}
// A hovering monster chooses a new deadline and altitude together. Those
// draws must not depend on how much randomness earlier AI updates consumed.
patch('../xrGame/ai/monsters/poltergeist/poltergeist.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "../../../GammaRegistry.h"\n#include "../../../../xrEngine/GammaReplayClock.h"'],
  [/time_height_updated\s*=\s*cur_time\s*\+\s*Random\.randI\([^;]+;\s*target_height\s*=\s*Random\.randF\([^;]+;/,s=>
    'const u64 gammaActor=GammaReplayClock::active()?GammaRegistry::identity(ID()):0;\n'+
    '        GammaReplayClock::Scope gammaHover(Device.dwFrame,6,gammaActor);\n        '+s+
    '\n        if(GammaReplayClock::active())Msg("* Gamma replay: hover %016llx frame %u next %u height_um %d",'+
    'gammaActor,Device.dwFrame,time_height_updated,int(target_height*1000000.f));']
]);
for(const [unit,include,anchor] of [
  ['cover_manager','GammaCoverRelease.inl',/void\s+clear\s*\(\);/],
  ['moving_objects','GammaMovingRelease.inl',/void\s+on_level_load\s*\(\);/]
]){
  put('../xrGame/'+include,readFileSync('engine/'+include));
  patch('../xrGame/'+unit+'.h',[[anchor,s=>s+'\n    void releaseLevelIndex();']]);
  patch('../xrGame/'+unit+'.cpp',[[/^[\s\S]*$/,s=>s+'\n#include "'+include+'"\n']]);
}
patch('../xrGame/ai_space.cpp',[
  [/script_engine\(\)\.unload\s*\(\);/,s=>s+
    '\n    if(!reload&&m_level_graph){\n        m_cover_manager->releaseLevelIndex();\n'+
    '        m_moving_objects->releaseLevelIndex();\n    }']
]);
// With return_item=true the caller owns the temporary server descriptor.
// This branch never sends a spawn packet or transfers it to a registry.
patch('../xrGame/InventoryOwner.cpp',[
  [/bolt->m_can_save\s*=\s*false;/,s=>s+'\n        F_entity_Destroy(abstract);']
]);
put('../xrGame/GammaReleaseDispatch.inl',readFileSync('engine/GammaReleaseDispatch.inl'));
patch('../xrGame/script_binder_object_script.cpp',[
  [/\];\s*\}/,()=>'];\n    extern void GammaRememberRelease(lua_State*);\n    GammaRememberRelease(L);\n}']
]);
patch('../xrGame/script_binder_object_wrapper.cpp',[
  [/void CScriptBinderObjectWrapper::net_Relcase\s*\(CScriptGameObject \*object\)\s*\{\s*luabind::call_member<void>\s*\(this,"net_Relcase",object\);\s*\}/,
    ()=>'#include "GammaReleaseDispatch.inl"']
]);
patch('../xrGame/script_binder.cpp',[
  [/void CScriptBinder::net_Relcase\s*\(CObject \*object\)\s*\{/,s=>s+'\n    if(!m_object)return;']
]);
patch('../xrGame/alife_update_manager.cpp',[airHeader,
  [/#include "stdafx.h"/,s=>s+'\n#include "../xrEngine/GammaSave.h"\n#include "GammaRegistry.h"'],
  [/new_game\s*\(game_name\);/,s=>'GammaAirApi::loading(nullptr,0);\n        if(strstr(Core.Params,"-gamma_yanov")){GammaSave::newGame();GammaRegistry::newGame();}\n        '+s]
]);
patch('../xrCore/LocatorAPI.cpp',[
  [/while \(!hdr->eof\(\)\)\s*\{\s*archive_file_header header/,s=>"// Only mounted when the optional visual profile is selected. The two HUD\n// skeletons use different clip sets. Keep Gunslinger hand data addressable\n// without replacing AXR's native active player_hud bindings.\nconst bool gammaVisual=strstr(Core.Params,\"-gamma_guns_assets\")&&strstr(A.path.c_str(),\"guns_data_\");\nunsigned gammaShared=0,gammaPrivate=0;\n"+s],
  [/strconcat\(full, fs_entry_point, header.name\);/,()=>readFileSync('engine/GammaPackEntry.inl','utf8').trim()],
  [/hdr->close\(\);\s*\}\s*void CLocatorAPI::archive::open/,s=>'if(gammaVisual)Msg("* Gamma visual pack: %s shared %u private %u",A.path.c_str(),gammaShared,gammaPrivate);\n    '+s]
]);
// xrMemory is shared across DLLs. Preserve its exported layout and make
// updates from both navigation workers and the legacy queues atomic.
put('../xrCore/GammaHeap.inl',readFileSync('engine/GammaHeap.inl'));
put('../xrCore/GammaHeap.h',readFileSync('engine/GammaHeap.h'));
for(const file of ['GammaLogWindow.h','GammaLog.inl'])put('../xrCore/'+file,readFileSync('engine/'+file));
patch('../xrCore/log.cpp',[
  [/void FlushLog\s*\(\)\s*\{/,s=>'#include "GammaLog.inl"\n\n'+s],
  [/IWriter \*f\s*=\s*FS\.w_open\(logFName\);\s*if \(f\) \{/,s=>
    'if(LogFile->empty())gammaHistory={};\n'+
    '        if(gammaHistory.retired){\n'+
    '            GammaLog::Digest full;\n'+
    '            if(!gammaWriteLog(LogFile->size(),full))OutputDebugStringA("Gamma-Ray log flush failed\\n");\n'+
    '            logCS.Leave();\n            return;\n        }\n        '+s],
  [/void InitLog\(\)\s*\{/,s=>s+'\n    gammaHistory={};']
]);
put('../xrCore/GammaCensus.h',readFileSync('engine/GammaCensus.h'));
put('../xrCore/GammaCensus.inl',readFileSync('engine/GammaCensus.inl'));
patch('../xrCore/xrMemory.cpp',[
  [/stat_counter\s*=\s*0;/,s=>s+'\n    if(strstr(Core.Params,"-gamma_cycles ")&&strstr(Core.Params,"-gamma_smoke")){extern void GammaEnableHeap();GammaEnableHeap();}']
]);
const countCalls=[
  /stat_calls\+\+;(?=\s*return malloc\(size\);)/,
  /stat_calls\+\+;(?=\s*free\(P\);)/,
  /stat_calls\+\+;(?=\s*return realloc\(P, size\);)/
].map(anchor=>[anchor,()=> 'InterlockedIncrement(reinterpret_cast<volatile LONG*>(&stat_calls));']);
patch('../xrCore/xrMemory_subst_msvc.cpp',[
  ...countCalls,
  [/#include "xrMemory_pure.h"/,s=>s+'\n#include "GammaHeap.inl"'],
  [/return malloc\(size\);/,()=> 'return GammaHeap::allocate(size,_ReturnAddress());'],
  [/\bfree\(P\);/,()=> 'GammaHeap::drop(P);'],
  [/return realloc\(P, size\);/,()=> 'return GammaHeap::resize(P, size,_ReturnAddress());']
]);
patch('Stats.cpp',[
  [/float\s*\(Memory.stat_calls\)/,()=> 'float(u32(InterlockedExchange(reinterpret_cast<volatile LONG*>(&Memory.stat_calls),0)))'],
  [/\s*Memory\.stat_calls\s*=\s*0\s*;/,()=> '']
]);
patch('xr_object_list.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaFrameProfile.h"'],
  [/for \(CObject\*\* i = b; i != e; \+\+i\)\s*SingleUpdate\s*\(\*i\);/,s=>'{'+partScope('Update')+'\n            '+s+'}'],
  [/ZoneScopedN\("net_Relcase"\);/,s=>s+
    '\n            if(GammaThreadTrace::beginSection())Msg("* Gamma release batch: frame %u retiring %u active %u sleeping %u",'+
    'Device.dwFrame,unsigned(destroy_queue.size()),unsigned(objects_active.size()),unsigned(objects_sleeping.size()));'+
    '\n            '+partScope('Release')],
  [/ZoneScopedN\("net_Destroy\/Destroy"\);/,s=>s+'\n            '+partScope('Dispose')]
]);
patch('../xrGame/CharacterPhysicsSupport.cpp',[
  [/void CCharacterPhysicsSupport::ForceTransform\s*\([^}]+?VERIFY\(_valid\(m\)\);/,s=>s+
    '\n    extern bool GammaMotionReposition(CPHMovementControl*,const Fmatrix&);\n    if(GammaMotionReposition(get_movement(),m))return;']
]);
const gammaDrive=(movement,jump)=>[
  '    extern bool GammaMotionRequest(CPHMovementControl*,const Fvector&,float,float,float,bool);',
  '    if(GammaMotionRequest(this,'+movement+','+jump+',fMinCrashSpeed,fMaxCrashSpeed,block_damage_step_end!=u64(-1)&&physics_world()->StepsNum()<block_damage_step_end)){',
  '        fActualVelocity=vVelocity.magnitude();',
  '        gcontact_HealthLost=0;gcontact_Was=false;',
  '        return;',
  '    }',''
].join('\n');
// Preserve the upstream object layout. Split only through the existing shell
// splitter so the original spawn/copy and save logic handles the fragments.
patch('../xrPhysics/PHCharacter.h',[
  [/void\s+SetPLastMaterialIDX\s*\(u16\* p\)/,s=>
    'void GammaSetFloorMaterial(u16 material){*p_lastMaterialIDX=material;}\n'+s]
]);
patch('../xrPhysics/PHJointDestroyInfo.h',[
  [/IC\s+dJointFeedback\*\s*JointFeedback/,s=>'float GammaForce2() const {return m_sq_break_force;}\nfloat GammaTorque2() const {return m_sq_break_torque;}\n'+s]
]);
patch('../xrPhysics/PHShellSplitter.h',[
  [/IC\s+bool\s+Breaked\s*\(\)/,s=>[
    'bool GammaJoint(u16 index,bool fracture){',
    '    if(m_unbreakable||m_has_breaks)return false;',
    '    for(auto& part:m_splitters){',
    '        if(part.m_type!=CPHShellSplitter::splJoint||part.m_joint!=index)continue;',
    '        if(fracture){part.m_breaked=true;m_has_breaks=true;}',
    '        return true;',
    '    }',
    '    return false;',
    '}',s].join('\n')]
]);
patch('../xrGame/PHMovementDynamicActivate.cpp',[
  [/bool CPHMovementControl:: ActivateBoxDynamic[^\{]+\{/,s=>s+
    '\n    extern int GammaMotionResize(CPHMovementControl*,unsigned);\n    const int fit=GammaMotionResize(this,id);\n    if(fit>=0){\n        if(fit){m_dwCurBox=id;aabb.set(boxes[id]);trying_times[id]=u32(-1);}\n        return fit!=0;\n    }']
]);
patch('../xrGame/PHMovementControl.h',[
  [/void\s+AllocateCharacterObject\s*\(CharacterType type\)/,s=>
    'bool GammaUsesGravity()const{return bIsAffectedByGravity!=FALSE;}\n    '+
    'void GammaPublishPose(const Fvector& p,const Fvector& v,bool grounded,float speed){\n'+
    '        vPosition=p;vVelocity=v;fActualVelocity=v.magnitude();fContactSpeed=speed;\n'+
    '        SetEnvironment(grounded?0:2,int(Environment()));\n    }\n    '+s]
]);
patch('../xrGame/movement_manager_physic.cpp',[
  [/if\s*\(!movement_control->PhysicsOnlyMode\(\)\)\s*movement_control->SetCharacterVelocity\(velocity\);[\s\S]*?movement_control->DisableCharacter\(\);\s*movement_control->b_exect_position\s*=\s*true;\s*\}/,s=>
    'extern bool GammaMotionSteer(CPHMovementControl*,const Fvector&,Fvector&);\n'+
    '    if(!GammaMotionSteer(movement_control,velocity,dest_position)){\n    '+s+'\n    }']
]);
const motionHooks=[
  [/#include "phmovementcontrol.h"/,s=>s+'\n'+[
    'bool GammaMotionOwns(const CPHMovementControl*);',
    'void GammaMotionRetire(CPHMovementControl*);',
    'IPHCapture* GammaMotionGrip(CPHMovementControl*);',
    'bool GammaMotionGrab(CPHMovementControl*,CPhysicsShellHolder*);',
    'bool GammaMotionHasFloor(const CPHMovementControl*);',
    'CPHSynchronize* GammaMotionSync(CPHMovementControl*);',
    'bool GammaMotionFloor(CPHMovementControl*,Fvector&);',
    'bool GammaMotionVelocity(CPHMovementControl*,const Fvector&);',
    'bool GammaMotionPosition(CPHMovementControl*,const Fvector&);',
    'bool GammaMotionSweep(CPHMovementControl*,const Fvector&,Fvector&);'
  ].join('\n')],
  [/m_character->update_last_material\s*\(\);/,s=>'if(!GammaMotionHasFloor(this))'+s],
  [/IPHCapture\*\s*CPHMovementControl::\s*PHCapture\s*\(\s*\)\s*\{/,s=>s+'\n    if(auto* grip=GammaMotionGrip(this))return grip;'],
  [/void CPHMovementControl::PHReleaseObject\(\)\s*\{/,s=>s+'\n    if(auto* grip=GammaMotionGrip(this)){grip->Release();return;}'],
  // CharacterExist describes a live gameplay controller. ODE-only methods
  // must continue to test b_exist or skip the owned character explicitly.
  [/return \( m_character && m_character->b_exist \);/,()=> 'return m_character && (m_character->b_exist || GammaMotionOwns(this));'],
  [/if\(!CharacterExist\(\)\)\s*return 0;\s*return m_character;/,()=> 'return (m_character && m_character->b_exist) ? m_character : nullptr;'],
  [/if\(!m_character->b_exist\)\s*return;/,()=> 'if(!m_character->b_exist&&!GammaMotionOwns(this))return;'],
  [/return m_character->IsEnabled\(\)\|\|/,()=> 'return GammaMotionOwns(this)||m_character->IsEnabled()||'],
  [/return m_character->FootRadius\(\);/,s=>'return GammaMotionOwns(this)?0.5f*_min(aabb.x2-aabb.x1,aabb.z2-aabb.z1):m_character->FootRadius();'],
  [/m_character->GetDesiredPosition\(dpos\);/,s=>'if(GammaMotionOwns(this))dpos=vPosition;else '+s],
  [/m_character->SetWheelContactCallback\(callback\);/,s=>'if(m_character->b_exist)'+s],
  ...['CreateCharacter','DisableCharacter','Freeze','UnFreeze','PHCaptureObject','DestroyCharacter','DeleteCharacterObject'].flatMap(name=>
    (name=='PHCaptureObject'?['CPHCaptureBoneCallback','u16']:['']).map(arg=>[
      new RegExp('void\\s+CPHMovementControl::\\s*'+name+'\\s*\\([^\\{]*'+arg+'[^\\{]*\\{'),
      s=>s+'\n    '+(['DestroyCharacter','DeleteCharacterObject'].includes(name)?'GammaMotionRetire(this);':name=='PHCaptureObject'?'if(GammaMotionGrab(this,object))return;':'if(GammaMotionOwns(this))return;')
    ])),
  [/CPHSynchronize\*\s*CPHMovementControl::GetSyncItem\(\)\s*\{/,s=>s+'\n    if(auto* state=GammaMotionSync(this))return state;'],
  [/void\s+CPHMovementControl::GroundNormal\(Fvector & norm\)\s*\{/,s=>s+'\n    if(GammaMotionFloor(this,norm))return;'],
  ...[['GetCharacterPosition','P','vPosition'],['GetDeathPosition','pos','vPosition'],['InterpolatePosition','P','vPosition'],
      ['GetCharacterVelocity','velocity','vVelocity'],['GetSmoothedVelocity','v','vVelocity']].map(([name,out,field])=>
    [new RegExp('void\\s+CPHMovementControl::\\s*'+name+'\\s*\\([^\\{]+\\{'),s=>s+'\n        if(GammaMotionOwns(this)){'+out+'='+field+';return;}']),
  [/void\s+CPHMovementControl::SetPosition\(const Fvector &P\)\s*\{/,s=>s+'\n    if(GammaMotionPosition(this,P))return;'],
  [/void\s+CPHMovementControl::SetCharacterVelocity\s*\(const Fvector& v\)\s*\{/,s=>s+'\n        if(GammaMotionVelocity(this,v))return;'],
  [/void CPHMovementControl::JumpV\(const Fvector &jump_velocity\)\s*\{/,s=>s+'\n    if(GammaMotionVelocity(this,jump_velocity))return;'],
  [/void CPHMovementControl::VirtualMoveTo\([^{]+\{/,s=>s+'\n    if(GammaMotionSweep(this,in_pos,out_pos))return;'],
  [/m_character->IPosition\(new_position\);/,s=>'if(GammaMotionOwns(this))new_position=vPosition;else '+s],
  [/m_character->SetMaximumVelocity\(speed\);/,s=>'if(!GammaMotionOwns(this))'+s],
  [/bool\s+CPHMovementControl::\s*TryPosition\s*\(Fvector& pos\)\s*\{/,s=>s+'\n    Fvector reached;\n    if(GammaMotionSweep(this,pos,reached))return reached.similar(pos,.002f)&&GammaMotionPosition(this,reached);'],
  [/void\s+CPHMovementControl::ActivateBox\s*\(DWORD id, BOOL Check[^{]*\{/,s=>s+
    '\n    extern int GammaMotionResize(CPHMovementControl*,unsigned);\n    const int fit=GammaMotionResize(this,id);\n    if(fit>=0){if(fit){m_dwCurBox=id;aabb.set(boxes[id]);}return;}'],
  [/void\s+CPHMovementControl::EnableCharacter\s*\(\s*\)\s*\{/,s=>s+
    '\n        extern bool GammaMotionOwns(const CPHMovementControl*);\n        if(GammaMotionOwns(this))return;'],
  [/void\s+CPHMovementControl::CollisionEnable\s*\(BOOL enable\)\s*\{/,s=>s+
    '\n        extern bool GammaMotionOwns(const CPHMovementControl*);\n        if(enable&&GammaMotionOwns(this))return;'],
  [/void CPHMovementControl::ApplyImpulse\([^}]+?if\(fis_zero\(P\)\)\s*return;/,s=>s+
    '\n    extern bool GammaMotionImpulse(CPHMovementControl*,const Fvector&,float);\n    if(GammaMotionImpulse(this,dir,P))return;'],
  [/Fvector previous_position \{ vPosition \};/,s=>gammaDrive('Fvector().mul(vAccel,0.1f)','jump')+s],
  [/m_character->SetAcceleration\(dir\);/,s=>gammaDrive('Fvector().mul(dir,speed)','0.f')+s]
];
patch('../xrGame/PhysicsShellHolder.cpp',[
  [/void CPhysicsShellHolder::net_Destroy\(\)\s*\{/,s=>s+'\n    extern void GammaDetachBody(CPhysicsShellHolder*);\n    GammaDetachBody(this);\n    extern void GammaDetachMotion(CPhysicsShellHolder*);\n    GammaDetachMotion(this);']
]);
patch('IGame_Level.cpp',[...airWorld,
  [/BOOL IGame_Level::Load\s*\(/,s=>'#include "GammaPlayGeometry.inl"\n'+s],
  [/ObjectSpace\.Load\(build_callback, serialize_callback, deserialize_callback\);/,s=>'if(!GammaPlayBuildLevel(ObjectSpace))'+s],
  [/#include "stdafx.h"/i,s=>s+'\n#include "GammaFrameProfile.h"'],
  frameSection('objects',/Objects\.Update\s*\(false\);(?=\s*g_hud->OnFrame)/),
  frameSection('hud',/g_hud->OnFrame\s*\(\);/),
  [/IGame_Level::~IGame_Level\s*\(\)\s*\{/,s=>s+'\n    GammaAirApi::reset();\n    extern void GammaReleaseCourier(IGame_Level*);GammaReleaseCourier(this);']
]);
put('../xrGame/GammaZoneIndex.inl',readFileSync('engine/GammaZoneIndex.inl'));
put('../xrGame/GammaAtlasObjects.inl',readFileSync('engine/GammaAtlasObjects.inl'));
patch('../xrGame/HUDManager.cpp',[
  [/void\s+CHUDManager::RenderUI\(\)\s*\{/,s=>s+'\n    if(strstr(Core.Params,"-gamma_zone_tour"))return;']
]);
put('GammaRouteGuide.inl',readFileSync('engine/GammaRouteGuide.inl'));
put('GammaStairWalk.inl',readFileSync('engine/GammaStairWalk.inl'));
put('GammaDoorSurvey.inl',readFileSync('engine/GammaDoorSurvey.inl'));
put('GammaTransit.inl',readFileSync('engine/GammaTransit.inl'));
put('GammaZoneTour.inl',readFileSync('engine/GammaZoneTour.inl'));
patch('../Layers/xrRender/r__screenshot.cpp',[
  [/#ifdef USE_DX11\s*void CRender::ScreenshotImpl/,s=>'namespace GammaFrame12 {bool savePreview(unsigned,unsigned*);}\n'+s],
  [/auto VP = HW.viewPortsRTZB.find\(MAIN_VIEWPORT\);/,s=>[
    '#if defined(R_R4) && RENDER == R_R4',
    '    if(mode==IRender_interface::SM_FOR_GAMESAVE&&name&&save_screenshot_size>0&&save_screenshot_size<=2048){',
    '        const unsigned side=save_screenshot_size,blocks=(side+3)/4;',
    '        xr_vector<unsigned> dds(32+blocks*blocks*2);',
    '        if(GammaFrame12::savePreview(side,dds.data())){',
    '            if(auto* file=FS.w_open(name)){',
    '                file->w(dds.data(),u32(dds.size()*sizeof(unsigned)));FS.w_close(file);',
    '                Msg("* GRE save preview: D3D12 BC1 %ux%u",side,side);',
    '            }else Msg("! GRE save preview: write failed");',
    '            return;',
    '        }',
    '    }',
    '#endif',
    '    '+s,
    '    if(VP==HW.viewPortsRTZB.end()||!VP->second.baseRT){Msg("! R4 capture requested without a rendered view");return;}'
  ].join('\n')],
  [/ID3DTexture2D\*\s*pTex = Target->t_ss_async;\s*HW\.pContext->CopyResource/,s=>
    '#if defined(R_R4) && RENDER == R_R4\n            Target->GammaEnsureTargets();\n#endif\n            '+s],
  [/ID3DTexture2D\*\s*pTex = Target->t_ss_async;\s*D3D_MAPPED_TEXTURE2D/,s=>s.replace(';',';\n    if(!pTex)return;')],
  [/ID3DBlob\* saved = 0;\s*CHK_DX\(D3DX11SaveTextureToMemory\(HW.pContext, pSrcTexture, D3DX11_IFF_JPG/,s=>
    'if(name&&strstr(Core.Params,"-gamma_zone_tour")&&!strncmp(name,"gr-zone-",8)&&strlen(name)==16&&strspn(name+8,"0123456789")==4&&!strcmp(name+12,".jpg"))xr_sprintf(buf,sizeof(buf),"%s",name);\n                    '+s]
]);
put('GammaSeam.inl',readFileSync('engine/GammaSeam.inl'));
put('GammaTerrainWalk.inl',readFileSync('engine/GammaTerrainWalk.inl'));
put('GammaRoad.h',readFileSync('engine/GammaRoad.h'));
put('../xrCDB/GammaSpatial.h',readFileSync('engine/GammaSpatial.h'));
put('../xrCDB/GammaRoom.h',readFileSync('engine/GammaRoom.h'));
put('../xrCDB/GammaCauseway.inl',readFileSync('engine/GammaCauseway.inl'));
put('../xrCDB/GammaCollisionPages.inl',readFileSync('engine/GammaCollisionPages.inl'));
put('../xrCDB/GammaSpatial.inl',readFileSync('engine/GammaSpatial.inl'));
put('../xrCDB/GammaSpatialRelease.inl',readFileSync('engine/GammaSpatialRelease.inl'));
patch('../xrCDB/ISpatial.h',[
  [/~ISpatial_DB\(\);/,s=>s+'\n    void releaseCachedItems(const char* label);']
]);
patch('../xrCDB/ISpatial.cpp',[
  [/void\s+ISpatial_DB::initialize\(/,s=>'#include "GammaSpatialRelease.inl"\n\n'+s]
]);
for(const name of ['GammaContact.h','GammaContact.inl'])put('../xrCDB/'+name,readFileSync('engine/'+name));
put('../xrPhysics/GammaActorContact.inl',readFileSync('engine/GammaActorContact.inl'));
patch('../xrPhysics/PHActorCharacter.cpp',[
  [/#include "PhysicsCommon.h"/,s=>s+'\n#include "PHWorld.h"\n#include "../xrCDB/xr_area.h"\n#include "../xrCDB/GammaContact.h"'],
  [/inherited::PhTune\(\s*step\s*\);/,s=>s+'\n#include "GammaActorContact.inl"']
]);
for(const name of ['GammaAtlas.h','GammaAtlas.inl','GammaShaft.inl','GammaBiome.h','GammaBiome.inl'])put('../xrCDB/'+name,readFileSync('engine/'+name));
for(const name of ['GammaPass.h','GammaPass.inl'])put('../xrCDB/'+name,readFileSync('engine/'+name));
put('../xrCDB/GammaLand.h',readFileSync('engine/GammaLand.h'));
put('../xrCDB/GammaLand.inl',readFileSync('engine/GammaLand.inl'));
put('../xrCDB/GammaLink.inl',readFileSync('engine/GammaLink.inl'));
for(const name of ['GammaReplace.inl','GammaCut.h'])put('../xrCDB/'+name,readFileSync('engine/'+name));
put('../xrSound/GammaOcclusion.h',readFileSync('engine/GammaOcclusion.h'));
put('../xrSound/GammaOcclusion.inl',readFileSync('engine/GammaOcclusion.inl'));
patch('../xrSound/SoundRender_Emitter.cpp',[
  [/memset\(occluder, 0, sizeof\(Fvector\)\);/,()=>'memset(occluder, 0, sizeof(occluder));']
]);
patch('../xrSound/SoundRender_Core_Processor.cpp',[
  [/#include "SoundRender_Source.h"/,s=>s+'\n#include "GammaOcclusion.inl"'],
  [/range = dir\.magnitude\s*\(\);\s*dir\.div\s*\(range\);\s*if \(0 != geom_MODEL\)/,s=>
    s.replace('dir.div','if(range<=EPS)return occ_value;\n\tdir.div')],
  [/bool bNeedFullTest = true;[\s\S]*?if \(0 != geom_SOM\)/,()=>
    'if(GammaAudio::obstruction(geom_DB,geom_MODEL,base,dir,range,occ)!=GammaAudio::Hit::Clear)\n'+
    '            occ_value=psSoundOcclusionScale;\n        if (0 != geom_SOM)']
]);
patch('../xrCDB/xr_area_raypick.cpp',[
  [/CDB::TRI&\s+T\s*=\s*Static\.get_tris\(\) \[ R->id \];[\s\S]*?cache->verts\[2\]\.set\s*\(V\[T\.verts\[2\]\]\);/,
    ()=>'for(int i=0;i<3;i++)cache->verts[i]=R->verts[i];']
]);
patch('../xrPhysics/PHSimpleCharacter.cpp',[
  [/Fvector pos;GetPosition\( pos \);pos.y \+= material_pick_upset;/,()=>
    'Fvector pos;\n    if(!b_exist&&PhysicsRefObject())pos=PhysicsRefObject()->ObjectPosition();\n'+
    '    else GetPosition(pos);\n    pos.y+=material_pick_upset;'],
  [/#include "CalculateTriangle.h"/,s=>s+'\n#include "../xrCDB/GammaSpatial.h"'],
  [/CalculateInitTriangle\( inl_ph_world\(\)\.ObjectSpace\(\)\.GetStaticTris\(\)\+tri_id,[^\n]+\n\s*Fvector\* verts=inl_ph_world\(\)\.ObjectSpace\(\)\.GetStaticVerts\(\);/,()=>
    'auto face=GammaSpatial::resolve(inl_ph_world().ObjectSpace().GetStaticModel(),tri_id);\n'+
    '    if(!face.model)return false;\n    const Fvector* verts=face.vertices();\n'+
    '    CalculateInitTriangle(face.triangle(),tri,verts);'],
  [/CDB::TRI\s*\* tri\s*= inl_ph_world\(\)\.ObjectSpace\(\)\.GetStaticTris\( \) \+ R\.element;/,()=>
    'auto face=GammaSpatial::resolve(inl_ph_world().ObjectSpace().GetStaticModel(),R.element);\n'+
    '        if(!face.model)return false;\n        CDB::TRI* tri=face.triangle();']
]);
const r4='../Layers/xrRenderPC_R4/';
patch('../xrGame/Actor_Network.cpp',[
  [/#include "pch_script.h"/,s=>s+'\n#include "../xrCDB/GammaAtlas.h"\n#include "../xrEngine/GammaSave.h"'],
  [/if \(!CInventoryOwner::net_Spawn\(DC\)\)/,s=>String.raw`// Choose the initial road spawn before the actor and capsule are created.
    if(E&&strstr(Core.Params,"-gamma_yanov")&&!GammaSave::loading()&&GammaAtlas::current(Level().ObjectSpace.GetStaticModel())){
        E->o_Position.set(-119.f,19.82f,-348.f);
        E->o_torso.yaw=-2.64f;
        E->o_Angle.y=E->o_torso.yaw;
        Msg("* Gamma pass: new actor on Zaton road");
    }
    `+s]
]);
put(r4+'GammaShadowStream.inl',readFileSync('engine/GammaShadowStream.inl'));
put(r4+'GammaMapStream.inl',readFileSync('engine/GammaMapStream.inl'));
put(r4+'GammaTrailR4.inl',readFileSync('engine/GammaTrailR4.inl'));
put(r4+'GammaViewCache.h',readFileSync('engine/GammaViewCache.h'));
put(r4+'GammaStand.h',readFileSync('engine/GammaStand.h'));
put(r4+'GammaFarGroves.inl',readFileSync('engine/GammaFarGroves.inl'));
put(r4+'GammaDraw.inl',readFileSync('engine/GammaDraw.inl'));
put(r4+'GammaCutR4.inl',readFileSync('engine/GammaCutR4.inl'));
put(r4+'GammaAtlasR4.inl',readFileSync('engine/GammaAtlasR4.inl'));
put(r4+'GammaR4Release.inl',readFileSync('engine/GammaR4Release.inl'));
put('../Layers/xrRender/GammaRainRelease.inl',readFileSync('engine/GammaRainRelease.inl'));
put('../Layers/xrRender/GammaModelAudit.inl',readFileSync('engine/GammaModelAudit.inl'));
patch('../Layers/xrRender/ModelPool.h',[
  [/void\s+dump\s*\(\);/,s=>s+'\n#if RENDER==R_R4\n    void auditMenu() const;\n#endif']
]);
patch('../Layers/xrRender/ModelPool.cpp',[
  [/void CModelPool::dump\(\)/,s=>'#include "GammaModelAudit.inl"\n\n'+s]
]);
patch('../Layers/xrRender/dxRainRender.h',[
  [/virtual ~dxRainRender\(\);/,s=>s+'\n#if RENDER==R_R4\n    static void startLevel();\n    static void finishLevel(bool audit);\n#endif']
]);
patch('../Layers/xrRender/dxRainRender.cpp',[
  [/int current_items;/,s=>s+'\n#include "GammaRainRelease.inl"']
]);
put(r4+'GammaFoliage.inl',readFileSync('engine/GammaFoliage.inl'));
put('../Layers/xrRender/GammaLights.inl',readFileSync('engine/GammaLights.inl'));
patch('../Layers/xrRender/Light_DB.cpp',[
  [/#include "light_db.h"/,s=>s+'\n#include "../../xrCDB/GammaAtlas.h"\n#include "../../xrEngine/IGame_Level.h"'],
  [/R_ASSERT2\(sun_original && sun_adapted,"Where is sun\?"\);/,s=>s+'\n#include "GammaLights.inl"']
]);
patch('../Layers/xrRender/DetailManager.cpp',[
  [/if \(!FS.exist\("\$level\$","level.details"\)\)/,()=>String.raw`float shift=0;LPCSTR gammaLevel=nullptr;
#if RENDER==R_R4
    extern float GammaDetailShift(CDetailManager*,LPCSTR&);
    shift=GammaDetailShift(this,gammaLevel);
#endif
    auto path=shift?"$game_levels$":"$level$";
    string_path gammaDetail;
    if(gammaLevel)sprintf_s(gammaDetail,"%s\\level.details",gammaLevel);
    auto name=gammaLevel?gammaDetail:"level.details";
    if (!FS.exist(path,name))`],
  [/FS.update_path\s*\(fn,"\$level\$","level.details"\);/,()=>'FS.update_path(fn,path,name);'],
  [/dtFS->r_chunk_safe\s*\(0,&dtH,sizeof\(dtH\)\);/,s=>s+'\n    dtH.offs_z-=int(shift/dm_slot_size);']
]);
patch('../Layers/xrRender/FSkinned.cpp',[
  ...['PM','ST'].map(kind=>[new RegExp('void CSkeletonX_'+kind+'::Render\\s*\\(float LOD\\)\\s*\\{'),
    s=>s+'\n#if defined(R_R4) && RENDER == R_R4\n    if(!p_rm_Vertices)_Load_hw(*this,nullptr);\n#endif']),
  [/void CSkeletonX_ext::_Load_hw\s*\(Fvisual& V, void \*\s*_verts_\)\s*\{[\s\S]*?\n\}(?=\s*#else\s*\/\/\s*USE_DX11\s+void CSkeletonX_ext::_Load_hw)/,s=>{
    const backup=/Vertices[1234]W\.create\s*\([^;]+;/g;
    if(s.match(backup)?.length!==4)throw Error('Unexpected skin vertex backup');
    return s.replace(backup,m=>m+'\n                if(!V.p_rm_Indices)return;')
      .replace('{','{\n#if defined(R_R4) && RENDER == R_R4\n'+
        '    const bool restore=_verts_==nullptr;\n'+
        '    if(restore){\n'+
        '        if(GammaFrame12::shareSkin(V,false))return;\n'+
        '        switch(RenderMode){\n'+
        '        case RM_SINGLE:case RM_SKINNING_1B:_verts_=*Vertices1W;break;\n'+
        '        case RM_SKINNING_2B:_verts_=*Vertices2W;break;\n'+
        '        case RM_SKINNING_3B:_verts_=*Vertices3W;break;\n'+
        '        case RM_SKINNING_4B:_verts_=*Vertices4W;break;\n'+
        '        }\n'+
        '        R_ASSERT(_verts_ && *m_Indices && V.iCount==m_Indices.size());\n'+
        '        if(!V.p_rm_Indices){\n'+
        '            R_CHK(dx10BufferUtils::CreateIndexBuffer(&V.p_rm_Indices,*m_Indices,V.iCount*2));\n'+
        '            HW.stats_manager.increment_stats_ib(V.p_rm_Indices);\n'+
        '        }\n'+
        '    }\n#endif')
      .replace(/\n\}$/, '\n#if defined(R_R4) && RENDER == R_R4\n    if(restore)GammaFrame12::shareSkin(V,true);\n#endif\n}');
  }],
  [/#include "SkeletonX.h"/,s=>s+'\n#if defined(R_R4) && RENDER == R_R4\nclass Fvisual; namespace GammaFrame12 {void registerPart(const void*,IReader*,unsigned,unsigned);void clonePart(Fvisual*,Fvisual*);bool shareSkin(Fvisual&,bool);}\n#endif'],
  ...['PM','ST'].map(kind=>[new RegExp('void CSkeletonX_'+kind+'::Load\\([^}]+?_Load_hw\\s*\\(\\*this,_verts_\\);'),
    s=>s+'\n#if defined(R_R4) && RENDER == R_R4\n    '+(kind==='PM'?'if(nSWI.count)GammaFrame12::registerPart(this,data,nSWI.sw[0].offset,nSWI.sw[0].num_tris*3);':'GammaFrame12::registerPart(this,data,0,dwPrimitives*3);')+'\n#endif']),
  ...['PM','ST'].map(kind=>[new RegExp('void CSkeletonX_'+kind+'::Copy\\s*\\([^}]+?_Copy\\s*\\(\\(CSkeletonX\\*\\)X\\);'),
    s=>s+'\n#if defined(R_R4) && RENDER == R_R4\n    GammaFrame12::clonePart(this,X);\n#endif'])
]);
patch('../Layers/xrRender/FBasicVisual.cpp',[
  [/void dxRender_Visual::Load\(const char\* N, IReader\* data, u32\)/,s=>
    '#if defined(R_R4) && RENDER == R_R4\nnamespace GammaFrame12 {bool deferSkinMaterial(dxRender_Visual*,const char*,const char*,int);}\n#endif\n'+s.replace('u32)','u32 flags)')],
  [/shader\.create\(fnS, fnT\);/,s=>
    '#if defined(R_R4) && RENDER == R_R4\n        if((flags&VLOAD_NOVERTICES)&&GammaFrame12::deferSkinMaterial(this,fnS,fnT,RImplementation.m_skinning))return;\n#endif\n        '+s]
]);
patch('../Layers/xrRender/FVisual.cpp',[
  [/dwPrimitives\s*=\s*iCount\/3;\s*#ifdef USE_DX11\s*\/\/BOOL/,s=>s.replace('//BOOL',
    '\n#if defined(R_R4) && RENDER == R_R4\n            if((dwFlags&VLOAD_NOVERTICES)&&GammaFrame12::deferSkin())return;\n#endif\n            //BOOL')],
  [/Fvisual::~Fvisual\(\)\s*\{/,s=>'#if defined(R_R4) && RENDER == R_R4\nnamespace GammaFrame12 {void forgetPart(Fvisual*);bool deferSkin();}\n#endif\n'+s+'\n#if defined(R_R4) && RENDER == R_R4\n    GammaFrame12::forgetPart(this);\n#endif']
]);
patch('../Layers/xrRenderDX10/3DFluid/dx103DFluidManager.h',[
  [/void SetScreenSize\(int width, int height\)/,s=>'bool GammaReady() const { return m_bInited; }\n    '+s]
]);
patch(r4+'r4.cpp',[
  [/CRender RImplementation;/,s=>s+'\n#include "GammaAuxiliaryR4.inl"'],
  [/D3D_QUERY_DESC\s+qdesc;[^{}]*?::PortalTraverser\.initialize\(\);[^{}]*?FluidManager\.SetScreenSize\(Device\.dwWidth, Device\.dwHeight\);/,()=>
    'ZeroMemory(q_sync_point,sizeof(q_sync_point));\n'+
    '    if(Target->GammaReady())GammaLevelResidency::ensureEvents(*this);\n'+
    '    ::PortalTraverser.initialize();\n'+
    '    if(Target->GammaReady())GammaLevelResidency::ensureFluid();\n'+
    '    GammaLevelResidency::reportAux(*this,"boot");'],
  [/(void CRender::reset_end\(\)\s*\{)\s*D3D_QUERY_DESC\s+qdesc;[\s\S]*?(Target\s*=\s*xr_new<CRenderTarget>\s*\(\);)/,
    s=>s.replace(/D3D_QUERY_DESC[\s\S]*?(?=Target\s*=)/,'')+'\n    if(Target->GammaReady())GammaLevelResidency::ensureEvents(*this);'],
  [/FluidManager\.Destroy\(\);/,s=>'GammaLevelResidency::reportAux(*this,"end");\n    '+s],
  [/#include "stdafx.h"/,s=>s+'\nclass CRender; namespace GammaLevelResidency { void openProfile(); void closeProfile(); bool deferred(); void requestMaterial(CRender&,unsigned); }'],
  [/void\s+CRender::create\s*\(\)\s*\{/,s=>s+'\n    GammaLevelResidency::openProfile();'],
  [/void\s+CRender::destroy\s*\(\)\s*\{/,s=>s+'\n    GammaLevelResidency::closeProfile();'],
  [/VERIFY\(id<int\(Shaders.size\(\)\)\);/,s=>s+' GammaLevelResidency::requestMaterial(*this,id);'],
  [/void\s+CRender::reset_begin\s*\(\)[\s\S]+?(?=void\s+CRender::OnFrame)/,s=>{
    const pattern=/if \(b_loaded && \(\(dm_current_size/g;
    if(s.match(pattern)?.length!==2)throw Error('Unexpected details reset');
    return s.replace(pattern,'if (b_loaded && !GammaLevelResidency::deferred() && ((dm_current_size');
  }],
  [/void\s+CRender::add_Visual\s*\(IRenderVisual\* V, bool ignore_opt\)\s*\{/,s=>'namespace GammaFrame12 {bool captureVisual(IRenderVisual*,const Fmatrix*,BOOL,BOOL);}\n'+s+'\n    if(GammaFrame12::captureVisual(V,val_pTransform,val_bHUD,val_bInvisible))return;\n    '],
  [/HRESULT\s+CRender::shader_compile\s*\(/,s=>'#include "GammaScatterR4.inl"\n'+s],
  [/u32 const file_crc = crc32\(pSrcData, SrcDataLen\);/,s=>
    'std::string gammaSource;\n'+
    '    const DWORD* gammaOriginal=pSrcData;const UINT gammaLength=SrcDataLen;\n'+
    '    if(pTarget[0]==\'p\' && (strstr(name,"combine_1")||strstr(name,"water")||strstr(name,"accum_")||strstr(name,"clouds")||strstr(name,"effects_rain")) && strstr(Core.Params,"-gamma_scatter") &&\n'+
    '       GammaScatterR4::prepare(pSrcData,SrcDataLen,gammaSource)){\n'+
    '        pSrcData=reinterpret_cast<const DWORD*>(gammaSource.data());SrcDataLen=UINT(gammaSource.size());\n'+
    '    }\n    '+s.replace("u32 const","u32")],
  [/&pErrorBuf\s*\);\s*(?=if \(SUCCEEDED\(_result\)\))/,s=>s+
    'bool gammaCreated=false;\n'+
    '        if(SUCCEEDED(_result)&&!gammaSource.empty()){\n'+
    '            _result=create_shader(pTarget,reinterpret_cast<DWORD*>(pShaderBuf->GetBufferPointer()),u32(pShaderBuf->GetBufferSize()),file_name,result,o.disasm);\n'+
    '            gammaCreated=SUCCEEDED(_result);\n'+
    '            if(!gammaCreated){SPS* gammaPS=static_cast<SPS*>(result);_RELEASE(gammaPS->ps);}\n'+
    '        }\n'+
    '        if(FAILED(_result)&&!gammaSource.empty()){\n'+
    '            Msg("! Gamma shader incompatible with override, using original");\n'+
    '            _RELEASE(pShaderBuf);_RELEASE(pErrorBuf);\n'+
    '            file_crc=crc32(gammaOriginal,gammaLength);\n'+
    '            _result=D3DCompile(gammaOriginal,gammaLength,"",defines,&Includer,pFunctionName,pTarget,Flags,0,&pShaderBuf,&pErrorBuf);\n'+
    '        }\n        '],
  [/_result = create_shader\(pTarget, reinterpret_cast<DWORD\*>\(file->pointer\(\)\),[^;]+;/,s=>
    '{'+s+'\n                        if(FAILED(_result)&&!gammaSource.empty()){SPS* gammaPS=static_cast<SPS*>(result);_RELEASE(gammaPS->ps);}\n                    }'],
  [/_result = create_shader\(pTarget, reinterpret_cast<DWORD\*>\(pShaderBuf->GetBufferPointer\(\)\),[^;]+;/,
    s=>'if(!gammaCreated) '+s+'\n            if(!gammaSource.empty()){_RELEASE(pShaderBuf);_RELEASE(pErrorBuf);}'],
  [/#include "r4.h"/,s=>s+'\nnamespace GammaAtlasR4 {void mountDetails(CRender&);void selectDetails(CRender&);void unloadDetails(CRender&);}'],
  [/Details->Unload\(\);/,s=>'GammaAtlasR4::unloadDetails(*this);\n        '+s],
  [/Details->Load\(\);/,s=>s+'\n        GammaAtlasR4::mountDetails(*this);'],
  [/if \(ps_r2_ls_flags.test\(R2FLAG_EXP_MT_CALC\) && g_pGameLevel\)/,s=>
    'static const bool gammaAudit=strstr(Core.Params,"-gamma_smoke")&&strstr(Core.Params,"-gamma_cycles ");\n'+
    '    if(gammaAudit){\n'+
    '        static bool hadLevel=false;\n'+
    '        if(g_pGameLevel&&b_loaded)hadLevel=true;\n'+
    '        if(!g_pGameLevel&&hadLevel){hadLevel=false;Models->auditMenu();}\n'+
    '    }\n    GammaAtlasR4::selectDetails(*this);\n    '+s]
]);
patch(r4+'r2_R_sun.cpp',[
  [/#include "stdafx.h"/,s=>s+'\nnamespace GammaAtlasR4 {bool sunRegion(unsigned);}'],
  [/[\s\S]+/,s=>{
    const re=/if \(vol>largest_sector_vol\)/g;
    if(s.match(re)?.length!==3)throw Error('Missing sun sector loops');
    return s.replace(re,'if (vol>largest_sector_vol && GammaAtlasR4::sunRegion(s))');
  }]
]);
// The PS and GS fallback checks already opened the selected shader. Use
// that same reader for compilation so the existing r_close balances it.
patch('../Layers/xrRenderDX10/dx10ResourceManager_Resources.cpp',[
  [/[\s\S]+/,source=>{
    const open=/IReader\*\s+R\s*=\s*FS\.r_open\(cname\);[^{}]*if \(!R\)\s*\{[^{}]*R\s*=\s*FS\.r_open\(cname\);\s*\}\s*IReader\* file\s*=\s*FS\.r_open\(cname\);/g;
    const sites=source.match(open);
    if(sites?.length!==2||!sites[0].includes('stub_default.ps')||!sites[1].includes('stub_default.gs'))
      throw Error('Expected both PS and GS source readers');
    return source.replace(open,block=>block.slice(0,block.lastIndexOf('}')+1).replace(/\bR\b/g,'file'));
  }]
]);
patch('../Layers/xrRenderDX10/dx10Texture.cpp',[
  [/if \(FS.exist\(fn,"\$level\$",\s*fname,\s*".dds"\)\)/,s=>
    'if(strstr(Core.Params,"-gamma_atlas")&&(!strcmp(fname,"terrain\\\\terrain_jupiter")||!strcmp(fname,"terrain\\\\terrain_pripyat"))){string_path scoped;xr_sprintf(scoped,sizeof(scoped),"%s\\\\%s",fname+16,fname);if(FS.exist(fn,"$game_levels$",scoped,".dds"))goto _DDS;}\n    if((strstr(fname,"\\\\level_lods")||!strncmp(fname,"jupiter\\\\lmap#",13)||!strncmp(fname,"pripyat\\\\lmap#",13)||!strncmp(fname,"labx8\\\\lmap#",11)||!strncmp(fname,"jupiter_underground\\\\lmap#",25))&&FS.exist(fn,"$game_levels$",fname,".dds"))goto _DDS;\n    '+s]
]);
put(r4+'GammaPortals.inl',readFileSync('engine/GammaPortals.inl'));
put(r4+'GammaBridge.inc',bridgeShaders());
put(r4+'GammaScatterR4.inc',scatterR4Shaders());
for(const name of ['GammaScattering.h','GammaScatterR4.h','GammaScatterR4.inl'])
  put(r4+name,readFileSync('engine/'+name));
for(const file of ['GammaAirApi.h','GammaAirRuntime.h','GammaAirHost.inl','GammaAirConfig.cpp','GammaLightsR4.h','GammaLightsR4.inl'])
  put(file,readFileSync('engine/'+file));
put(r4+'GammaVolumeR4.inc',volumeR4Shaders());
put(r4+'GammaWaterR4.inc',waterR4Shaders());
put(r4+'GammaSurfaceR4.inc',surfaceR4Shaders());
put(r4+'GammaCloudsR4.inc',cloudsR4Shaders());
for(const file of ['GammaCloudsR4.h','GammaCloudsR4.cpp','GammaClouds.inl','GammaBudget.h','GammaPostR4.h','GammaPostR4.cpp','GammaPostHostR4.inl','GammaDevice12.inl','GammaLighting12.h','GammaLevel12.h','GammaDetail12.h','GammaLightR4.h','GammaLightR4.cpp','GammaFrame12.h','GammaFrame12.inl','GammaSave12.inl','GammaFrameSource.inl','GammaLevelResidency.inl','GammaTargetsR4.inl','GammaAuxiliaryR4.inl','GammaSkinSource.inl'])
  put(r4+file,readFileSync('engine/'+file));
for(const file of ['GammaAirBindR4.inl','GammaVolumeR4.h','GammaVolumeHostR4.inl','GammaAirApi.h'])
  put(r4+file,readFileSync('engine/'+file));
patchAir(patch,r4);
patch(r4+'r4_rendertarget_phase_scene.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "../../xrEngine/IGame_Level.h"\n#include "GammaDraw.inl"'],
  [/void\s+CRenderTarget::phase_scene_end\s*\(\)\s*\{/,s=>s+'\n    GammaDraw::render(RImplementation.o.albedo_wo?rt_Accumulator->pRT:rt_Color->pRT,rt_Position->pRT,RImplementation.o.dx10_msaa?rt_MSAADepth->pZRT:HW.pBaseZB);']
]);
put('../Layers/xrRenderDX10/GammaShaderVm.inl',readFileSync('engine/GammaShaderVm.inl'));
patch('../Layers/xrRenderDX10/dx10ResourceManager_Scripting.cpp',[
  [/void\s+CResourceManager::LS_Unload\s*\(\)/,s=>'#include "GammaShaderVm.inl"\n'+s]
]);
patch(r4+'r4_loader.cpp',[
  [/#include "\.\.\/xrRenderDX10\/3DFluid\/dx103DFluidVolume.h"/,s=>s+'\nnamespace GammaLevelResidency {void ensureFluid();}'],
  [/(if\(version == 3\)\s*\{\s*u32 cnt = F->r_u32\(\);)(?=\s*for[^{]*\{\s*dx103DFluidVolume)/,s=>s+'\n            if(cnt)GammaLevelResidency::ensureFluid();'],
  [/void CRender::level_Load\(IReader\* fs\)/,s=>'#include "../xrRender/dxRainRender.h"\n'+s],
  [/R_ASSERT\s*\(!b_loaded\);/,s=>s+'\n    GammaFrame12::beginLevel();\n    if(GammaPlayActive){\n        GammaPlayActive->horizon=GammaPostR4::GammaHorizonOptionsV1;\n        GammaPlayActive->drawLevel12=GammaFrame12::prepareLevel(fs)?GammaFrame12::drawLevel12:nullptr;\n    }\n    GammaLevelResidency::begin();\n    dxRainRender::startLevel();'],
  [/Shaders\.clear_and_free\s*\(\);/,s=>s+'\n    extern void GammaCollectShaderTemps(); GammaCollectShaderTemps();'],
  [/void CRender::level_Unload\(\)/,s=>'#include "GammaR4Release.inl"\n'+s],
  [/Puddles->Load\(\);/,()=> 'if(Puddles){Puddles->Unload();xr_delete(Puddles);}\n    GammaR4Release::release(*this);'],
  [/Details->Unload\s*\(\);/,s=>'GammaAtlasR4::unloadDetails(*this);\n    if(Details)'+s],
  [/#include "\.\.\/xrRender\/FHierrarhyVisual.h"/,s=>s+'\n#include "GammaPortals.inl"\n#include "GammaCutR4.inl"\n#include "GammaAtlasR4.inl"\n#include "GammaFrameSource.inl"\n#include "GammaSkinSource.inl"\n#include "GammaLevelResidency.inl"'],
  [/LoadSectors\s*\(fs\);/,s=>s+
    '\n    GammaAtlasR4::mount(*this,[this](IReader* second,CStreamReader* geom,CStreamReader* fast,IReader* visuals){'+
    '\n        LoadBuffers(geom,FALSE);LoadSWIs(geom);LoadBuffers(fast,TRUE);LoadVisuals(visuals);LoadSectors(second);\n    });\n    GammaAtlasR4::mountDetails(*this);'],
  [/fs->r\s*\(&P,sizeof\(P\)\);/,s=>s+
    '\n            if(GammaAtlasR4::loading)for(auto& v:P.vertices)v.add(GammaAtlasR4::loading->offset);'],
  [/V->Load\(0,chunk,0\);/,s=>s+'\n        GammaAtlasR4::relocate(V,H.type);'],
  [/Visuals.clear\s*\(\);/,s=>s+'\n    if(GammaPlayActive){GammaPlayActive->drawLevel12=nullptr;GammaPlayActive->horizon=nullptr;}\n    GammaLevelResidency::reset();\n    GammaFrame12::endLevel();\n    GammaFrame12::releaseCover();\n    GammaAtlasR4::release();'],
  [/xr_strcpy\s*\(n_tlist,delim\+1\);/,s=>s+
    '\n            if(!strncmp(n_tlist,"terrain\\\\terrain_zaton,",22) && (GammaLand::shading(g_pGameLevel->ObjectSpace.GetStaticModel(),0)||GammaPass::road(g_pGameLevel->ObjectSpace.GetStaticModel()))) GammaCutR4::shaders.push_back(i);'],
  [/\/\/ Components\s*Wallmarks/,s=>'GammaCutR4::scan(fs);\n    '+s],
  [/V = Models->Instance_Create\s*\(H.type\);/,()=> 'V = std::binary_search(GammaCutR4::fixed.begin(),GammaCutR4::fixed.end(),index) ? (GammaAtlasR4::editingVolumes() ? static_cast<dxRender_Visual*>(xr_new<GammaAtlasR4::Paged<GammaCutR4::Fixed>>()) : xr_new<GammaCutR4::Fixed>()) : GammaAtlasR4::create(*this,H.type);'],
  [/LoadVisuals\s*\(chunk\);/,s=>s+'\n        GammaCutR4::fixed.clear();'],
  [/dx10BufferUtils::CreateVertexBuffer/,s=>'GammaAtlasR4::geometryBlock(!!_alternative,true,fs->tell(),vCount*vSize,vSize,pData);\n            GammaAtlasR4::vertices(!!_alternative,i,pData,vCount,vSize,dcl);\n            GammaCutR4::vertices(!!_alternative,i,pData,vCount,vSize);\n            '+s],
  [/dx10BufferUtils::CreateIndexBuffer/,s=>'GammaAtlasR4::geometryBlock(!!_alternative,false,fs->tell(),iCount*2,2,pData);\n            if(GammaAtlasR4::editingVolumes())GammaAtlasR4::cutVolumes(!!_alternative,i,(u16*)pData,iCount);else GammaCutR4::indices(!!_alternative,i,(u16*)pData,iCount);\n            '+s],
  [/FS.r_close\s*\(geom\);\s*\}\s*\/\/ Visuals/,s=>s+'\n        GammaCutR4::finish();'],
  [/void CRender::LoadSectors\(IReader\* fs\)\s*\{/,s=>s+
    '\n    auto* gammaBase=g_pGameLevel->ObjectSpace.GetStaticModel();'+
    '\n    const bool gammaRoom=GammaSpatial::room(gammaBase)!=nullptr;'],
  [/xr_new<CSector>\s*\(\)/,s=>'gammaRoom ? xr_new<GammaPortals::Sector>() : '+s],
  [/Shaders\[i\]\s*=\s*dxRenderDeviceRender::Instance\(\)\.Resources->Create\(n_sh,n_tlist\);/,s=>
    'if(GammaLevelResidency::deferred())GammaLevelResidency::record(i,n_sh,n_tlist);\n            else '+s],
  [/Details\s*=\s*xr_new<CDetailManager>\s*\(\);[\s\S]+?(?=\s*\/\/ Sectors)/,s=>{
    const titles=/g_pGamePersistent->SetLoadStageTitle\("[^"]+"\);\s*g_pGamePersistent->LoadTitle\s*\(\);/g;
    if(s.match(titles)?.length!==3)throw Error('Unexpected visual load stages');
    return 'Details=nullptr;\n    auto buildVisuals=[this](IReader* fs,bool late){\n        IReader* chunk=nullptr;\n        '+
      s.replace(titles,line=>'if(!late){'+line+'}')+
      '\n        if(late){\n            for(auto* sector:Sectors)static_cast<GammaLevelResidency::Sector*>(sector)->attach(*this);\n            Load3DFluid();\n        }\n    };\n'+
      '    if(GammaLevelResidency::deferred())GammaLevelResidency::build=buildVisuals;\n    else buildVisuals(fs,false);';
  }],
  [/CSector\*\s+__S\s*=[^\n]+;\s*__S->load\s*\(\*P\);\s*Sectors.push_back\s*\(__S\);/,s=>
    'if(GammaLevelResidency::deferred()){\n            auto* node=xr_new<GammaLevelResidency::Sector>();\n            node->topology(*this,*P);\n            Sectors.push_back(node);\n        }else{\n            '+s+'\n        }'],
  [/\/\/ 3D Fluid\s*Load3DFluid\s*\(\);/,s=>'if(GammaLevelResidency::deferred())GammaLevelResidency::report(*this,"native");\n    else '+s],
  [/const bool use_cache = /,s=>s+'!gammaRoom && !GammaAtlasR4::loading && '],
  [/if \(do_rebuild\)\s*\{\s*if \(CL.getTS\(\) < 2\)/,s=>
    'if(gammaRoom) GammaPortals::install(*this, CL, gammaBase);\n\t\t'+s],
  [/void CRender::level_Unload\(\)\s*\{/,s=>s+'\n    GammaCutR4::fragments.clear();GammaCutR4::stairRim.clear();GammaCutR4::gateRim.clear();\n    extern void GammaReleaseBridge(); GammaReleaseBridge();']
]);
patch(r4+'r2_sector_detect.cpp',[
  [/#include "r4.h"/,s=>s+'\n#include "../../xrCDB/GammaSpatial.h"'],
  [/IRender_Sector\* CRender::detectSector\(const Fvector& P\)\s*\{/,s=>s+
    '\n    if(g_pGameLevel){'+
    '\n        auto* room=GammaSpatial::room(g_pGameLevel->ObjectSpace.GetStaticModel());'+
    '\n        if(room && room->inside>=0 && room->contains(P))return getSector(room->inside);'+
    '\n    }'],
  [/CDB::TRI\*\s*pTri\s*= g_pGameLevel->ObjectSpace.GetStaticTris\(\)\+ID;/,()=>
    'auto face=GammaSpatial::resolve(g_pGameLevel->ObjectSpace.GetStaticModel(),ID);\n'+
    '        if(!face.model)return nullptr;\n        auto* pTri=face.triangle();'],
  [/return getSector\(pTri->sector\);/,s=>
    'auto* room=GammaSpatial::room(g_pGameLevel->ObjectSpace.GetStaticModel());'+
    '\n        if(room && int(pTri->sector)==room->inside && !room->contains(P))return getSector(room->outside);\n        '+s]
]);
patch(r4+'r4_rendertarget_accum_spot.cpp',[
  [/#include "stdafx.h"/,s=>s+'\nnamespace GammaAtlasR4 {bool sheltered();}'],
  [/if \(!L->flags\.bVolumetric\) return;/,s=>s+
    '\n    // The near field of an eye-mounted lamp is already integrated in combine.'+
    '\n    // Cube-face slices intersect the near plane when the eye is at the emitter.'+
    '\n    float gammaVolumeWeight=1.f;'+
    '\n    if(L->flags.type==IRender_Light::OMNIPART && GammaAtlasR4::sheltered() && strstr(Core.Params,"-gamma_scatter")){'+
    '\n        const float u=clampr((L->position.distance_to(Device.vCameraPosition)-.35f)/.85f,0.f,1.f);'+
    '\n        if(u<=0.f)return;'+
    '\n        gammaVolumeWeight=u*u*(3.f-2.f*u);'+
    '\n    }'],
  [/L_clr\.mul\(L->m_volumetric_distance\);/,s=>s+'\n    L_clr.mul(gammaVolumeWeight);'],
  [/fQuality\s*=\s*L->m_volumetric_quality;/,s=>s+
    '\n        // A shadowed point contributes six additive cones. Limit the slice count'+
    '\n        // for overlapping indoor cones before native energy normalization.'+
    '\n        if(L->flags.type==IRender_Light::OMNIPART && GammaAtlasR4::sheltered()){'+
    '\n            const float scale=1080.f / float(_max(1u,Device.dwHeight));'+
    '\n            fQuality=_min(fQuality,clampr(.26f*scale,.16f,.32f));'+
    '\n        }']
]);
patch(r4+'r4_R_render.cpp',[
  [/\/\/ Sync point\s*Device\.Statistic->RenderDUMP_Wait_S\.Begin\s*\(\);\s*if \(currentViewPort == MAIN_VIEWPORT\)\s*\{/,s=>s+'\n        GammaLevelResidency::ensureEvents(*this);'],
  [/void CRender::render_menu\s*\(\)\s*\{/,s=>s+'\n    if(!Target->GammaEnsureTargets())return;'],
  [/void CRender::RenderToTarget\(RRT target\)\s*\{/,s=>s+'\n    if(!Target->GammaEnsureTargets())return;'],
  [/void CRender::AfterWorldRender\(\)\s*\{/,s=>s+'\n    if((currentViewPort==SECONDARY_WEAPON_SCOPE||debugSecondVP)&&!Target->GammaEnsureTargets())return;'],
  // The inventory preview can be requested before the first world pass.
  [/void CRender::Render3DStatic\(\)\s*\{/,s=>s+'\n    if(!GammaLevelResidency::ensureTargets(*Target))return;'],
  [/Debug\.fatal\(DEBUG_INFO, "None or wrong Target specified: %i", target\);\s*break;/,s=>s.replace('break;','return;')],
  [/HW\.pContext->CopyResource\(Target->rt_secondVP->pSurface, res\);/,s=>s+'\n        res->Release();'],
  [/HW\.pContext->CopySubresourceRegion\(res2, 0, 0, 0, 0, res, 0, &sourceRegion\);/,s=>s+'\n        res2->Release();'],
  [/HW\.m_pSwapChain->GetBuffer\(0, __uuidof\(ID3D11Texture2D\), \(LPVOID\*\)&pBuffer\);/,()=> 'extern HRESULT GammaBackBuffer(ID3D11Texture2D**);\n    if(FAILED(GammaBackBuffer(&pBuffer)))return;'],
  [/\/\/ Configure\s*\n\s*RImplementation\.o\.distortion/,s=>'if(GammaFrame12::renderWorld()){g_r=0;return;}\n    if(!GammaLevelResidency::ensureTargets(*Target)||!GammaLevelResidency::ensure(*this)){g_r=0;return;}\n    '+s],
  [/#include "stdafx.h"/,s=>s+'\nnamespace GammaFrame12 {bool renderWorld();}\nclass CRender; class CRenderTarget; namespace GammaLevelResidency {void ensureEvents(CRender&);bool ensure(CRender&);bool ensureTargets(CRenderTarget&);}'],
  [/#include "..\/..\/xrEngine\/customhud.h"/,s=>s+'\n#include "GammaPostR4.h"'],
  [/void\s+CRender::Render\s*\(\s*\)[\s\S]+/,s=>{
    let count=0;
    const next=s.replace(/r_dsgraph_render_hud\s*\(\);/g,match=>{
      count++;
      return match+'\n        if(currentViewPort==MAIN_VIEWPORT&&!o.dx10_msaa)GammaPostR4::markWeapon(HW.pContext,HW.pBaseZB,Device.dwFrame);';
    });
    if(count!==2)throw Error('Expected two R4 weapon paths');
    return next;
  }],
  [/#include "stdafx.h"/,s=>s+'\nnamespace GammaPortals {void observe(CRender&);}\nnamespace GammaAtlasR4 {void visible(CRender&);bool sheltered();}'],
  [/if\s*\(o\.sunstatic\)\s*bSUN\s*=\s*FALSE;/,s=>s+'\n    const bool gammaBelow=GammaAtlasR4::sheltered();\n    if(gammaBelow)bSUN=FALSE;'],
  [/if \(ps_r2_ls_flags\.test\(R3FLAG_DYN_WET_SURF\) && !bWinterMode\)/,s=>s.replace('if (','if (!gammaBelow && ')],
  [/\/\/ Traverse frustums/,s=>'if(phase==PHASE_NORMAL)GammaAtlasR4::visible(*this);\n        '+s],
  [/CPortalTraverser::VQ_FADE\s*\);/,s=>s+'\n        if(phase==PHASE_NORMAL)GammaPortals::observe(*this);']
]);
const spatialHeader=[/#include "xrCDB\.h"/,s=>s+'\n#include "GammaSpatial.h"'];
patch('../xrCDB/xr_area.cpp',[
  [/#include "xr_area.h"/,s=>s+'\n#include "GammaAtlas.h"'],
  [/m_BoundingVolume.set\s*\(H.aabb\);/,s=>s+'\n    GammaAtlas::load(&Static,m_BoundingVolume,build_callback);'],
  [/const bool bUseCache =/,s=>'GammaSpatial::prepare(&Static);\n\t'+s+' !strstr(Core.Params,"-gamma_land") && !strstr(Core.Params,"-gamma_yanov") &&']
]);
patch('../xrCDB/xrCDB.cpp',[
  [/#include "xrCDB\.h"/,s=>s+'\n#include "GammaSpatial.inl"'],
  [/\/\/ Release data pointers/,s=>'GammaSpatial::replaceTerrain(this,verts,verts_count,tris,tris_count);\n    '+s],
  [/MODEL::~MODEL\(\)\s*\{/,s=>s+'\n    GammaSpatial::release(this);'],
  [/syncronize\(\);\s*\/\/ maybe model still in building/,s=>s+'\n    GammaPages::detach(this,tree,verts,tris);'],
  [/status = S_READY;\s*\}/,()=> 'status = S_READY;\n    GammaPages::adopt(this,tree,verts,tris);\n    GammaSpatial::attach(this);\n}'],
  [/tree->Load\(rstream\);\s*status = S_READY;/,s=>s+'\n    GammaSpatial::attach(this);']
]);
patchPhysics((name,edits)=>patch(name,name.endsWith('/PHMovementControl.cpp')?[...edits,...motionHooks]:edits));
for(const name of jobNames.keys())if(!namedFiles.has(name))patch(name,[]);
for(const [query,args] of [['ray','r_start,r_dir,r_range'],['box','b_center,b_dim'],['frustum','F']]){
  patch('../xrCDB/xrCDB_'+query+'.cpp',[spatialHeader,
    [/\}\s*$/,()=> '    GammaSpatial::'+query+'(*this,m_def,'+query+'_mode,'+args+');\n}\n']
  ]);
}
put('gamma-ray.ico',readFileSync('branding/gamma-ray.ico'));
put('GammaSplash.inl',readFileSync('engine/GammaSplash.inl'));
put('gamma-splash.png',readFileSync('branding/splash.png'));
// Optional x64 SDKs for the Horizon translation unit only. AXR links the DLL CRT.
const vendor='$(ProjectDir)../../../vendor';
const temporal=[],includes=[],runtime=[];
if(existsSync('.build/vendor/DLSS/include/nvsdk_ngx.h')&&existsSync('.build/vendor/DLSS/lib/Windows_x86_64/x64/nvsdk_ngx_d.lib')&&existsSync('.build/vendor/DLSS/lib/Windows_x86_64/rel/nvngx_dlss.dll')){
  temporal.push('GAMMA_DLSS_SDK');
  includes.push('DLSS/include');
  runtime.push('DLSS/lib/Windows_x86_64/rel/nvngx_dlss.dll');
}
if(existsSync('.build/vendor/FSR/upscalers/include/ffx_upscale.h')&&existsSync('.build/vendor/FSR/signedbin/amd_fidelityfx_upscaler_dx12.dll')&&existsSync('.build/vendor/FSR/signedbin/amd_fidelityfx_loader_dx12.dll')){
  temporal.push('GAMMA_FSR_SDK');
  includes.push('FSR');
  runtime.push('FSR/signedbin/amd_fidelityfx_loader_dx12.dll','FSR/signedbin/amd_fidelityfx_upscaler_dx12.dll');
}
if(existsSync('.build/vendor/XeSS/bin/libxess.dll')){
  runtime.push('XeSS/bin/libxess.dll');
  includes.push('XeSS/inc');
}
const x64='Condition="\'$(Configuration)|$(Platform)\'==\'Release|x64\'"';
const srCompile='<PreprocessorDefinitions '+x64+'>'+temporal.join(';')+';%(PreprocessorDefinitions)</PreprocessorDefinitions>'+
  '<AdditionalIncludeDirectories '+x64+'>'+includes.map(s=>vendor+'/'+s).join(';')+';%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>';
const srLink=temporal.includes('GAMMA_DLSS_SDK')?'<ItemDefinitionGroup '+x64+'><Link><AdditionalDependencies>'+vendor+
  '/DLSS/lib/Windows_x86_64/x64/nvsdk_ngx_d.lib;advapi32.lib;%(AdditionalDependencies)</AdditionalDependencies></Link></ItemDefinitionGroup>':'';
const srCopy=runtime.length?'<Target Name="GammaTemporal" AfterTargets="Build" '+x64+'><Copy SourceFiles="'+runtime.map(s=>vendor+'/'+s).join(';')+
  '" DestinationFolder="$(OutDir)" SkipUnchangedFiles="true" /></Target>':'';
patch('xrEngine.vcxproj',[
  [/<\/Project>\s*$/,s=>srLink+srCopy+'\n'+s],
  [/<ClCompile Include="IGame_Level\.cpp" \/>/,s=>s+'\n    <ClCompile Include="GammaAirConfig.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader><ExceptionHandling>Sync</ExceptionHandling></ClCompile>'],
  [/<Image Include="advanced_xray_splash\.bmp" \/>/,()=>'<ClInclude Include="GammaSplash.inl" />'],
  [/<Image Include="advanced_xray_splash\.png" \/>/,()=>'<Image Include="gamma-splash.png" />'],
  [/<ClCompile Include="device\.cpp" \/>/,s=>s+['GammaDiagnostics','GammaHorizon'].map(name=>
    '\n    <ClCompile Include="'+name+'.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader>'+
    (name==='GammaHorizon'?'<ExceptionHandling>Sync</ExceptionHandling>'+srCompile:'')+'</ClCompile>').join('')],
  [/<Image Include="stalker_cs\.ico" \/>/,()=>'<Image Include="gamma-ray.ico" />']
]);
patch('resource.rc',[
  [/IDB_BITMAP1\s+BITMAP\s+"advanced_xray_splash\.bmp"/,()=>''],
  [/IDB_PNG1 PNG "advanced_xray_splash\.png"/,()=>'IDB_PNG1 PNG "gamma-splash.png"'],
  [/ICON\s+"stalker_cs\.ico"/,()=> 'ICON "gamma-ray.ico"'],
  [/"FileDescription", "Advanced X-Ray"/,()=>'"FileDescription", "Gamma-Ray"'],
  [/"ProductName", "S\.T\.A\.L\.K\.E\.R\.: Advanced X-Ray"/,()=>'"ProductName", "Gamma-Ray (Advanced X-Ray)"'],
  [/"OriginalFilename", "xrEngine.exe"/,()=>'"OriginalFilename", "AdvancedXRay.exe"']
]);
patch('x_ray.cpp',[
  // GRE already owns the presentation queue and Canvas UI. Publish the
  // loader stages at the fiber boundary, without entering the legacy GPU pass.
  [/void CApplication::LoadBegin\s*\(\)\s*\{[\s\S]*?load_stage\s*=\s*0;/,s=>s+
    '\n        if(auto* host=GammaPlayActive){++host->loadCycle;host->loading=1;host->loadStage=host->loadTotal=host->loadDraws=0;}'],
  [/void CApplication::LoadEnd\s*\(\)\s*\{[\s\S]*?g_appLoaded\s*=\s*TRUE;/,s=>s+
    '\n        if(auto* host=GammaPlayActive)host->loading=0;'],
  [/void CApplication::LoadDraw\s*\(\)\s*\{[\s\S]*?Device\.dwFrame\s*\+=\s*1;/,s=>s+
    '\n    if(auto* host=GammaPlayActive){host->loadStage=load_stage;host->loadTotal=max_load_stage;++host->loadDraws;return;}'],
  [/void CApplication::load_draw_internal\s*\(\)\s*\{/,s=>s+'\n    if(GammaPlayActive)return;'],
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaPlay.h"'],
  [/int APIENTRY WinMain\(/,s=>'#include "GammaPlayEngine.inl"\n'+s],
  [/g_pGameLevel->net_Stop\s*\(\);/,s=>'extern void GammaCloseNavigation(IGame_Level*);\n'+
    '            GammaCloseNavigation(g_pGameLevel);\n            '+s],
  [/else if \(E==eDisconnect\)\s*\{/,s=>s+'\n        const bool gammaHadLevel=g_pGameLevel!=nullptr;'],
  [/g_pGamePersistent->Disconnect\(\);/,s=>s+
    '\n        if(gammaHadLevel){'+
    '\n            const bool gammaAudit=strstr(Core.Params,"-gamma_cycles ")&&strstr(Core.Params,"-gamma_smoke");'+
    '\n            Engine.Sheduler.finishLevel(gammaAudit);'+
    '\n            g_SpatialSpace->releaseCachedItems(gammaAudit?"scene":nullptr);'+
    '\n            g_SpatialSpacePhysic->releaseCachedItems(gammaAudit?"physics":nullptr);'+
    '\n            if(strstr(Core.Params,"-gamma_yanov")){\n'+
    '                extern XRCORE_API void GammaLogDisconnect(bool);\n'+
    '                GammaLogDisconnect(gammaAudit);\n            }'+
    '\n        }'],
  [/#define STALKER_PRESENCE_MUTEX "Local\\\\STALKER-COP"/,()=>
    'const char* STALKER_PRESENCE_MUTEX = strstr(lpCmdLine,"-gamma_yanov") ? "Local\\\\GammaRay-Yanov" : "Local\\\\STALKER-COP";'],
  [/HWND CreateSplashWindow\(HINSTANCE hInst\)[\s\S]*?void SetSplashImage\([^)]*\)[\s\S]*?\n\}/,
    ()=>'#include "GammaSplash.inl"\n#include "GammaNature.inl"'],
  [/Core\._initialize\s*\("xray",NULL, TRUE, fsgame\[0\] \? fsgame : NULL\);/,s=>s+
    '\n    if(GammaPlayActive)xr_strcpy(Core.Params,sizeof(Core.Params),lpCmdLine);\n    if(strstr(lpCmdLine,"-gamma_nature")){int code=GammaNature();Core._destroy();return code;}'],
  [/logoWindow = ShowSplash\(hInstance, nCmdShow\);\s*SendMessage\(logoWindow, WM_DESTROY, 0, 0\);/,s=>
    'if (!GammaPlayActive && !strstr(lpCmdLine, "-gamma_smoke")) {\n        bool usedFile = false;\n        logoWindow = GammaShowSplash(hInstance, true, false, usedFile);\n    }'],
  [/ShowWindow\( Device.m_hWnd , SW_SHOWNORMAL \);/,s=>'if (!GammaPlayActive && !strstr(Core.Params, "-gamma_smoke")) '+s],
  [/g_discord\.Initialize\(\);/,s=>'if (!GammaPlayActive && !strstr(Core.Params, "-gamma_smoke")) '+s],
  [/PostQuitMessage\s*\(0\);/,s=>'if(GammaPlayActive)GammaPlayActive->exiting=1;else '+s],
  [/int APIENTRY WinMain\([^)]*\)\s*\{/,s=>s+'\n    extern int GammaProbe();\n'+
    '    extern int GammaHorizonRun(bool,bool=true,bool=false,bool=false);\n'+
    '    if (strncmp(lpCmdLine,"-gamma_horizon_film ",20)==0) return GammaHorizonRun(true,true,false,true);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_horizon_weather") == 0 || strncmp(lpCmdLine,"-gamma_horizon_weather ",23)==0) return GammaHorizonRun(true,true,true);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_horizon_bare") == 0 || strncmp(lpCmdLine,"-gamma_horizon_bare ",20)==0) return GammaHorizonRun(false,false);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_horizon") == 0 || strncmp(lpCmdLine,"-gamma_horizon ",15)==0) return GammaHorizonRun(false);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_horizon_probe") == 0 || strncmp(lpCmdLine,"-gamma_horizon_probe ",21)==0) return GammaHorizonRun(true);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_splash_file") == 0) return GammaSplashProbe(hInstance, false);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_splash_embedded") == 0) return GammaSplashProbe(hInstance, true);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_probe") == 0) return GammaProbe();']
]);
patch('../Layers/xrRender/xr_effgamma.cpp',[
  [/CHK_DX \(HW\.m_pSwapChain->GetContainingOutput/,s=>'if(!HW.m_pSwapChain)return;\n        '+s]
]);
patch('../Layers/xrRender/HW.h',[
  [/void\s+UpdateViews\(\);/,s=>s+'\n    void GammaCreateViews();']
]);
patch('../Layers/xrRenderDX10/dx10R_Backend_Runtime.h',[
  [/if \(dsFlags != 0\)(?=\s*HW.pContext->ClearDepthStencilView)/,()=> 'if (dsFlags != 0 && RCache.get_ZB())']
]);
patch('../Layers/xrRenderDX10/dx10HW.cpp',[
  [/void CHW::UpdateViews\(\)\s*\{[\s\S]*?viewPortsRTZB\.insert\(std::make_pair\(SECONDARY_WEAPON_SCOPE, HWViewPortRTZB\(\)\)\);/,s=>
    s.replace('HRESULT R;','')+
    '\n    storedVP=MAIN_VIEWPORT;\n    pBaseRT=nullptr; pBaseZB=nullptr;\n'+
    '    void* queue=nullptr;\n    auto* host=GammaPlayActive;\n'+
    '    if(host&&host->surface&&host->surface(host->self,&queue,nullptr,nullptr,0,nullptr)&&queue)return;\n'+
    '    GammaCreateViews();\n}\n\nvoid CHW::GammaCreateViews(){\n'+
    '    DXGI_SWAP_CHAIN_DESC &sd=m_ChainDesc;\n    HRESULT R;\n    storedVP=MAIN_VIEWPORT;'],
  // GRE draws its own UI. Legacy scripts still use the ImGui context, but
  // the embedded game has no reason to allocate a second UI renderer.
  [/ImGui_ImplDX11_Init\(pDevice, pContext\);/,s=>'if(!GammaPlayActive)'+s+'\n    else Msg("* GRE UI: renderer backend=%s",io.BackendRendererUserData?"unexpected":"none");'],
  [/ImGui_ImplDX11_Shutdown\(\);/,s=>'if(!GammaPlayActive)'+s+'\n    else Msg("* GRE UI: shutdown backend=%s",ImGui::GetIO().BackendRendererUserData?"unexpected":"none");'],
  ...['InvalidateDeviceObjects','CreateDeviceObjects'].map(name=>[
    new RegExp('ImGui_ImplDX11_'+name+'\\(\\);'),s=>'if(!GammaPlayActive)'+s]),

  [/#include "..\/xrRender\/HW.h"/,s=>s+'\n#include "../../xrEngine/GammaDeviceR4.inl"'],
  [/R =  D3D11CreateDeviceAndSwapChain\([^;]+;/,()=> 'R=GammaRasterDevice(m_DriverType,createDeviceFlags,pFeatureLevels,3,&sd,&m_pSwapChain,&pDevice,&FeatureLevel,&pContext);'],
  [/if \(!m_ChainDesc.Windowed\) m_pSwapChain/,()=> 'if (m_pSwapChain && !m_ChainDesc.Windowed) m_pSwapChain'],
  [/m_pSwapChain->SetFullscreenState\(!bWindowed, NULL\);/,s=>'if(m_pSwapChain){'+s+'}else cd.Windowed=TRUE;'],
  [/CHK_DX\(m_pSwapChain->ResizeTarget\(&desc\)\);/,s=>'if(m_pSwapChain){'+s+'}'],
  [/CHK_DX\(m_pSwapChain->ResizeBuffers\([^;]+;/,s=>'if(m_pSwapChain){'+s+'}'],
  [/R = m_pSwapChain->GetBuffer\(0, __uuidof\(ID3DTexture2D\), reinterpret_cast<void\*\*>\(&temp1\)\);/,s=>'if(!m_pSwapChain)R=GammaOffscreen(pDevice,sd,&temp1);else '+s],
  [/void CHW::updateWindowProps\(HWND m_hWnd\)\s*\{/,s=>s+'\n    if (strstr(Core.Params, "-gamma_gre")||strstr(Core.Params, "-gamma_smoke")) return;']
]);
patch('Xr_input.cpp',[
  [/#include "xr_input.h"/,s=>s+'\n#include "GammaPlay.h"'],
  [/void CInput::iCapture\(IInputReceiver \*p\)\s*\{\s*VERIFY\(p\);\s*if \(pMouse\)\s*MouseUpdate\(\);\s*if \(pKeyboard\)\s*KeyUpdate\(\);/,s=>
    s.slice(0,s.indexOf('VERIFY(p);'))+'VERIFY(p);\n'+
    '    if (GammaPlayActive || !g_loading_events.empty()) {\n'+
    '        // The old menu may already be torn down during IGame_Level::Load.\n'+
    '        DWORD pending = INFINITE;\n'+
    '        if (pMouse) pMouse->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), nullptr, &pending, 0);\n'+
    '        pending = INFINITE;\n'+
    '        if (pKeyboard) pKeyboard->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), nullptr, &pending, 0);\n'+
    '        ZeroMemory(mouseState, sizeof(mouseState));\n'+
    '        ZeroMemory(KBState, sizeof(KBState));\n'+
    '    } else {\n        if (pMouse) MouseUpdate();\n        if (pKeyboard) KeyUpdate();\n    }'],
  [/void CInput::OnFrame\s*\(void\)\s*\{/,s=>s+'\n    #include "GammaPlayInput.inl"\n    if (strstr(Core.Params, "-gamma_smoke")) return;']
]);
// With -nosound, play() leaves the emitter empty. set_position assumes a live emitter.
patch('Rain.cpp',['snd_Wind','snd_Ambient','snd_RainOnMask'].map(sound=>[
  new RegExp(sound+'\\.set_position\\s*\\([^;]+;\\s*'+sound+'\\.set_range\\s*\\([^;]+;'),
  calls=>'if ('+sound+'._feedback()) {\n                '+calls+'\n            }'
]));
put('GammaReplayClock.h',readFileSync('engine/GammaReplayClock.h'));
put('../xrPhysics/GammaPhysicsIsland.inl',readFileSync('engine/GammaPhysicsIsland.inl'));
put('../xrPhysics/GammaPhysicsDetail.inl',readFileSync('engine/GammaPhysicsDetail.inl'));
for(const path of ['../xrPhysics/','../3rd party/ode/ode/src/'])
  put(path+'GammaPhysicsDetail.h',readFileSync('engine/GammaPhysicsDetail.h'));
// QuickStep uses random_device directly, independently of both dRand and XR.
// Keep the original shuffle in play. Seed the replay solver on its own thread.
patch('../3rd party/ode/ode/src/quickstep.cpp',[
  [/#include <algorithm>/,s=>s+'\n'+
    '#include "GammaPhysicsDetail.h"\n'+
    'static thread_local int gammaIslandTier=0;\n'+
    'extern "C" __declspec(dllexport) int dGammaIslandTier(int tier){\n'+
    '    const int old=gammaIslandTier;gammaIslandTier=tier;return old;\n}\n'+
    'static thread_local bool gammaReplayStep=false;\n'+
    'static thread_local std::minstd_rand gammaSolver;\n'+
    'extern "C" __declspec(dllexport) void dGammaReplayStep(unsigned seed){\n'+
    '    gammaSolver.seed(seed); gammaReplayStep=true;\n}'],
  [/SOR_LCP \(m,nb,J,jb,body,invI,lambda,cforce,rhs,lo,hi,cfm,findex,&world->qs\);/,s=>
    'dxQuickStepParameters localSolver=world->qs;\n'+
    '        if(gammaIslandTier&&nb==1&&nj>0) localSolver.num_iterations=GammaPhysicsDetail::iterations(\n'+
    '            localSolver.num_iterations,GammaPhysicsDetail::Tier(gammaIslandTier));\n        '+s.replace('&world->qs','&localSolver')],
  [/std::shuffle\(order, order \+ m, std::random_device\(\)\);/,s=>
    'if(gammaReplayStep)std::shuffle(order,order+m,gammaSolver);\n            else '+s]
]);
patch('../xrPhysics/PHWorld.cpp',[
  [/bool CPHWorld::IsFreezed\(\)/,s=>
    'extern "C" __declspec(dllexport) bool GammaPhysicsCanDetach(){\n'+
    '    return ph_world&&!ph_world->Processing()&&!ph_world->IsFreezed();\n}\n'+s],
  [/#include "stdafx.h"/,s=>s+'\n#include "../xrEngine/GammaReplayClock.h"\n'+
    'extern "C" __declspec(dllimport) void dGammaReplayStep(unsigned seed);'],
  [/void CPHWorld::Step\(\)/,s=>'#include "GammaPhysicsDetail.inl"\n'+s],
  [/obj->IslandStep\(fixed_step\);/,s=>
    'if(GammaPhysicsDetail::enabled()&&!IsFreezed()){\n'+
    '            const auto tier=GammaPhysicsDetail::classify(*obj,Device().vCameraPosition_saved);\n'+
    '            if(tier!=GammaPhysicsDetail::Full){\n'+
    '                GammaPhysicsDetail::Scope budget(tier);\n                '+s+'\n'+
    '            }else '+s+'\n        }else '+s],
  [/\+\+m_steps_num;/,s=>s+'\n    if(GammaReplayClock::active())dGammaReplayStep(GammaReplayClock::mix(45404u^unsigned(m_steps_num)));']
]);
put('GammaSchedulerRelease.inl',readFileSync('engine/GammaSchedulerRelease.inl'));
patch('xrSheduler.h',[
  [/void\s+Destroy\s*\(\);/,s=>s+'\n    void finishLevel(bool audit);']
]);
patch('xrSheduler.cpp',[
  [/void CSheduler::Destroy\(\)/,s=>'#include "GammaSchedulerRelease.inl"\n\n'+s],
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaReplayClock.h"'],
  [/Device\.dwPrecacheFrame == 0 && CPU::QPC\(\) > cycles_limit/,s=>'!GammaReplayClock::active() && '+s]
]);
patch('xr_ioc_cmd.cpp',[
  [/float\s+fps_limit\s*=\s*500\.0f;/,()=> 'float fps_limit = 144.0f;'],
  [/("rs_fps_limit",\s*&fps_limit,\s*10\.f,\s*)900\.f/,s=>s.replace('900.f','144.f')]
]);
patch('device.cpp',[
  [/if \(g_appLoaded\)\s*\{\s*ImGui::Render\(\);/,s=>s.replace('g_appLoaded','g_appLoaded && !GammaPlayActive')],
  [/if\(g_current_renderer == 4\)\s*ImGui_ImplDX11_NewFrame\(\);/,s=>
    'if(GammaPlayActive){\n        if(!io.Fonts->IsBuilt())io.Fonts->Build();\n    }else '+s],
  // Precache advances exactly once per submitted view. Keep the original
  // sound, light and resource cleanup, independent of the swap chain.
  [/void CRenderDevice::End\s*\(void\)\s*\{[\s\S]*?(?=g_bRendering\s*=\s*FALSE;)/,s=>{
    const split=s.indexOf('if (dwPrecacheFrame)');
    if(split<0)throw Error('Missing precache end');
    const advance=s.slice(split).replace(/\b(dwPrecacheFrame|b_is_Active|b_is_Ready|m_hWnd|Pause)\b/g,'device.$1')
      .replace('m_pRender->updateGamma()', 'if(!native)m_pRender->updateGamma()');
    return 'static bool GammaEndPrecache(CRenderDevice& device,IRenderDeviceRender* m_pRender,bool native){\n'+
      '    bool load_finished=false;\n    '+advance+'return load_finished;\n}\n\n'+s.slice(0,split)+
      '\n#ifdef INGAME_EDITOR\n    load_finished =\n#endif\n    GammaEndPrecache(*this,m_pRender,false);\n    ';
  }],
  [/if\s*\(Begin\(\)\)\s*\{\s*\{\s*ZoneScopedN\("Render process"\);/,s=>
    'auto* host=GammaPlayActive;\n'+
    // FrameMove can enqueue level work after the check at the top of on_idle.
    // Let GRE keep the loading surface until the queued work is consumed.
    '            const bool deferLevel=host&&!g_loading_events.empty();\n'+
    '            bool direct=false;\n'+
    '            if(!deferLevel&&host&&host->drawLevel12&&g_pGameLevel&&g_pGameLevel->bReady&&!bMainMenuActive()&&Render->viewPortsThisFrame.size()==1&&Render->currentViewPort==MAIN_VIEWPORT){\n'+
    '                g_bRendering=TRUE;\n'+
    '                direct=host->drawLevel12();\n'+
    '                g_bRendering=FALSE;\n'+
    '            }\n'+
    '            if(direct){\n'+
    '                ++host->directPasses;\n'+
    '                if(dwPrecacheFrame){++host->directPrecache;GammaEndPrecache(*this,m_pRender,true);}\n'+
    '            }\n'+
    '            else if(!deferLevel) '+s+'\n                    if(host){++host->legacyPasses;if(dwPrecacheFrame)++host->legacyPrecache;}'],
  [/void CRenderDevice::message_loop\(\)\s*\{/,s=>s+'\n    #include "GammaPlayStep.inl"'],
  [/const u64 frameEndTime = TimerGlobal.GetElapsed_ms\(\);[\s\S]*?(?=#ifdef MOVE_CURRENT_FRAME_COUNTR)/,()=> ''],
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaFramePacer.h"\n#include "GammaPlay.h"'],
  [/#include "stdafx.h"/,s=>s+'\n#include "GammaReplayClock.h"'],
  [/dwTimeGlobal\s*\+=\s*33;/,s=>s+'\n        if(GammaReplayClock::active())dwTimeContinual=dwTimeGlobal;'],
  [/void CRenderDevice::SecondaryThreadProc\(void\* context\)/,s=>'#include "GammaThreadTrace.inl"\n'+s],
  [/for \(u32 pit = 0; pit < device.seqParallel.size\(\); pit\+\+\)/,()=>
    'if(GammaThreadTrace::enabled())GammaThreadTrace::trace().receive(unsigned(device.seqParallel.size()));\n'+
    '        u32 pit=0;\n        for (; pit < device.seqParallel.size(); pit++)'],
  [/device\.seqParallel\[pit\]\(\);/,s=>'{\n'+
    '            const auto before=GammaThreadTrace::beginCall();\n'+
    '            '+s+'\n            if(before)GammaThreadTrace::trace().job(pit,GammaThreadTrace::stamp()-before);\n        }'],
  [/device.seqParallel.clear\(\);/,s=>
    'if(GammaThreadTrace::enabled()){auto& t=GammaThreadTrace::trace();t.parallelEnd=GammaThreadTrace::stamp();t.executed=pit;}\n        '+s],
  [/device.seqFrameMT.Process\(rp_Frame\);/,s=>s+'\n        if(GammaThreadTrace::enabled())GammaThreadTrace::trace().finish=GammaThreadTrace::stamp();'],
  [/syncProcessFrame\.Set\(\);/,s=>'if(GammaThreadTrace::enabled())GammaThreadTrace::trace().send();\n'+
    '            if(GammaReplayClock::active())GammaReplayClock::phase(dwFrame,2);\n            '+s+
    '\n            if(GammaReplayClock::active()){syncFrameDone.Wait();gammaWaited=true;GammaReplayClock::phase(dwFrame,3);}'],
  [/m_pRender->End\(\);/,s=>'extern void GammaCaptureSeam(); GammaCaptureSeam();\n    '+s],
  [/void CRenderDevice::on_idle\s*\(\)/,s=>'#include "GammaWorld.inl"\n\n'+s],
  [/Device\.seqFrame\.Process\s*\(rp_Frame\);/,()=>
    'if(GammaReplayClock::active())GammaReplayClock::phase(dwFrame,1);\n    Device.seqFrame.Process(GammaThreadTrace::enabled()?GammaThreadTrace::frame:rp_Frame);'],
  [/ImGui_NewFrame\(\);\s*FrameMove\(\);/,s=>s.replace('FrameMove();','if(GammaThreadTrace::enabled())GammaThreadTrace::trace().beginMove();\n    FrameMove();')+
    '\n    if(GammaThreadTrace::enabled())GammaThreadTrace::trace().worldStart=GammaThreadTrace::stamp();'+
    '\n    GammaWorld::onFrame(gammaSmoke);'+
    '\n    if(GammaThreadTrace::enabled())GammaThreadTrace::trace().worldEnd=GammaThreadTrace::stamp();'],
  [/g_pGameLevel->ApplyCamera\(\); \/\/ Apply camera params[^\r\n]*/,s=>s+'\n        if(gammaSmoke)GammaZoneTour::applyView();'],
  [/if \(psDeviceFlags.test\(rsConstantFPS\)\)/,()=> 'if(GammaPlayActive){\n        static double elapsed=0.0;\n        const double delta=Paused()?0.0:GammaPlayActive->seconds;\n        elapsed+=delta;fTimeDelta=float(delta); fTimeGlobal=float(elapsed);\n        const u32 previous=dwTimeGlobal;dwTimeGlobal=u32(u64(elapsed*1000.0+0.5));\n        dwTimeDelta=dwTimeGlobal-previous;dwTimeContinual=dwTimeGlobal;Timer.Start();\n    } else if (psDeviceFlags.test(rsConstantFPS)||(strstr(Core.Params,"-gamma_yanov")&&strstr(Core.Params,"-gamma_smoke")))'],
  [/if\(wi\.dwWindowStatus!=WS_ACTIVECAPTION\)/,()=>
    'if (wi.dwWindowStatus != WS_ACTIVECAPTION && !GammaPlayActive && !strstr(Core.Params, "-gamma_smoke"))'],
  [/const u64 frameStartTime = TimerGlobal.GetElapsed_ms\(\);/,()=>
    'bool gammaWaited=false;'+
    '\n    static const bool gammaSmoke = strstr(Core.Params, "-gamma_smoke") != nullptr;\n'+
    '    static const bool gammaTrace = gammaSmoke || strstr(Core.Params, "-gamma_trace") != nullptr;\n'+
    '    if (GammaPlayActive || gammaSmoke) b_is_Active = TRUE;\n'+
    '    extern void GammaBeginFrame();\n    if (gammaTrace) GammaBeginFrame();\n'+
    '    if (GammaThreadTrace::enabled()) GammaThreadTrace::trace().frameStart=GammaThreadTrace::stamp();\n'+
    '    static GammaFramePacer gammaPacer;\n'+
    '    const bool gammaPaused = Device.Paused() || bMainMenuActive();\n'+
    '    if(!GammaPlayActive)gammaPacer.wait(gammaPaused && fps_limit > 125.f ? 125.f : fps_limit);'],
  [/syncFrameDone\.Wait\(\);\s*\/\/ wait until secondary thread[^\r\n]*/,s=>
    'if(GammaThreadTrace::enabled())GammaThreadTrace::trace().wait=GammaThreadTrace::stamp();\n    if(!gammaWaited)'+s+'\n'+
    '    if(GammaThreadTrace::enabled())GammaThreadTrace::trace().done=GammaThreadTrace::stamp();\n'+
    '    if (gammaTrace) {\n'+
    '        extern void GammaEndFrame(unsigned,const char*,unsigned,int,bool);\n'+
    '        const bool ready = g_pGameLevel && g_pGameLevel->bReady;\n'+
    '        const char* world = ready && pApp && pApp->Level_Current < pApp->Levels.size()\n'+
    '            ? pApp->Levels[pApp->Level_Current].folder : "menu";\n'+
    '        GammaEndFrame(dwFrame, world ? world : "unknown", ready ? g_pGameLevel->Objects.o_count() : 0, g_current_renderer, !!Paused());\n'+
    '        if(GammaThreadTrace::enabled())GammaThreadTrace::trace().end(dwFrame);\n'+
    '        static unsigned samples = 0;\n'+
    '        if (gammaSmoke && ready && !dwPrecacheFrame && !Paused() && g_pGameLevel->Objects.o_count() && GammaWorld::shouldStop(++samples)) {\n'+
    '            Engine.Event.Defer("KERNEL:disconnect");\n'+
    '            if(GammaNavSession::world().again())samples=0;\n'+
    '            else Engine.Event.Defer("KERNEL:quit");\n'+
    '        }\n'+
    '    }']
]);
console.log('Gamma-Ray staged on AXR '+revision);
