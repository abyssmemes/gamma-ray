// Prepare only the generated AXR tree. Keep legacy source encodings byte-for-byte.
import {execFileSync} from 'node:child_process';
import {existsSync, mkdirSync, readFileSync, writeFileSync, unlinkSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {join} from 'node:path';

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
function patch(name,edits) {
  const source=join(dir,name).replaceAll('\\','/');
  let src=git('show',revision+':'+source).toString('latin1');
  for(const [anchor,value] of edits) {
    const matches=src.match(new RegExp(anchor.source,'g'));
    if(matches?.length!==1) throw Error('Expected exactly one anchor in '+name+' for '+anchor);
    src=src.replace(anchor,()=>value(matches[0]));
  }
  put(name,Buffer.from(src,'latin1'));
}
put('GammaDiagnostics.cpp',readFileSync('engine/GammaDiagnostics.cpp'));
put('GammaWorld.inl',readFileSync('engine/GammaWorld.inl'));
put('GammaSeam.inl',readFileSync('engine/GammaSeam.inl'));
put('GammaRoad.h',readFileSync('engine/GammaRoad.h'));
put('../xrCDB/GammaSpatial.h',readFileSync('engine/GammaSpatial.h'));
put('../xrCDB/GammaSpatial.inl',readFileSync('engine/GammaSpatial.inl'));
const r4='../Layers/xrRenderPC_R4/';
put(r4+'GammaDraw.inl',readFileSync('engine/GammaDraw.inl'));
put(r4+'GammaBridge.inc',Buffer.from('R"gr(\n'+readFileSync('engine/GammaBridge.hlsl','utf8')+'\n)gr"\n'));
patch(r4+'r4_rendertarget_phase_scene.cpp',[
  [/#include "stdafx.h"/,s=>s+'\n#include "../../xrEngine/IGame_Level.h"\n#include "GammaDraw.inl"'],
  [/void\s+CRenderTarget::phase_scene_end\s*\(\)\s*\{/,s=>s+'\n    GammaDraw::render();']
]);
patch(r4+'r4_loader.cpp',[
  [/void CRender::level_Unload\(\)\s*\{/,s=>s+'\n    extern void GammaReleaseBridge(); GammaReleaseBridge();']
]);
const spatialHeader=[/#include "xrCDB\.h"/,s=>s+'\n#include "GammaSpatial.h"'];
patch('../xrCDB/xr_area.cpp',[
  [/#include "xr_area.h"/,s=>s+'\n#include "GammaSpatial.h"'],
  [/const bool bUseCache =/,s=>'GammaSpatial::prepare(&Static);\n\t'+s]
]);
patch('../xrCDB/xrCDB.cpp',[
  [/#include "xrCDB\.h"/,s=>s+'\n#include "GammaSpatial.inl"'],
  [/MODEL::~MODEL\(\)\s*\{/,s=>s+'\n    GammaSpatial::release(this);'],
  [/status = S_READY;\s*\}/,()=> 'status = S_READY;\n    GammaSpatial::attach(this,verts,verts_count,tris,tris_count);\n}'],
  [/tree->Load\(rstream\);\s*status = S_READY;/,s=>s+'\n    GammaSpatial::attach(this,verts,verts_count,tris,tris_count);'],
  [/bool MODEL::serialize\([^\n]+\n\{/,s=>s+'\n    if(GammaSpatial::part(this,0)) return false;']
]);
for(const [query,args] of [['ray','r_start,r_dir,r_range'],['box','b_center,b_dim'],['frustum','F']]){
  patch('../xrCDB/xrCDB_'+query+'.cpp',[spatialHeader,
    [/\}\s*$/,()=> '    GammaSpatial::'+query+'(*this,m_def,'+query+'_mode,'+args+');\n}\n']
  ]);
}
put('gamma-ray.ico',readFileSync('branding/gamma-ray.ico'));
put('GammaSplash.inl',readFileSync('engine/GammaSplash.inl'));
put('gamma-splash.png',readFileSync('branding/splash.png'));
patch('xrEngine.vcxproj',[
  [/<Image Include="advanced_xray_splash\.bmp" \/>/,()=>'<ClInclude Include="GammaSplash.inl" />'],
  [/<Image Include="advanced_xray_splash\.png" \/>/,()=>'<Image Include="gamma-splash.png" />'],
  [/<ClCompile Include="device\.cpp" \/>/,s=>s+'\n    <ClCompile Include="GammaDiagnostics.cpp"><PrecompiledHeader>NotUsing</PrecompiledHeader></ClCompile>'],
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
  [/HWND CreateSplashWindow\(HINSTANCE hInst\)[\s\S]*?void SetSplashImage\([^)]*\)[\s\S]*?\n\}/,
    ()=>'#include "GammaSplash.inl"'],
  [/logoWindow = ShowSplash\(hInstance, nCmdShow\);\s*SendMessage\(logoWindow, WM_DESTROY, 0, 0\);/,s=>
    'if (!strstr(lpCmdLine, "-gamma_smoke")) {\n        bool usedFile = false;\n        logoWindow = GammaShowSplash(hInstance, true, false, usedFile);\n    }'],
  [/ShowWindow\( Device.m_hWnd , SW_SHOWNORMAL \);/,s=>'if (!strstr(Core.Params, "-gamma_smoke")) '+s],
  [/g_discord\.Initialize\(\);/,s=>'if (!strstr(Core.Params, "-gamma_smoke")) '+s],
  [/int APIENTRY WinMain\([^)]*\)\s*\{/,s=>s+'\n    extern int GammaProbe();\n'+
    '    if (strcmp(lpCmdLine, "-gamma_splash_file") == 0) return GammaSplashProbe(hInstance, false);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_splash_embedded") == 0) return GammaSplashProbe(hInstance, true);\n'+
    '    if (strcmp(lpCmdLine, "-gamma_probe") == 0) return GammaProbe();']
]);
patch('../Layers/xrRenderDX10/dx10HW.cpp',[
  [/void CHW::updateWindowProps\(HWND m_hWnd\)\s*\{/,s=>s+'\n    if (strstr(Core.Params, "-gamma_smoke")) return;']
]);
patch('Xr_input.cpp',[
  [/void CInput::iCapture\(IInputReceiver \*p\)\s*\{\s*VERIFY\(p\);\s*if \(pMouse\)\s*MouseUpdate\(\);\s*if \(pKeyboard\)\s*KeyUpdate\(\);/,s=>
    s.slice(0,s.indexOf('VERIFY(p);'))+'VERIFY(p);\n'+
    '    if (!g_loading_events.empty()) {\n'+
    '        // The old menu may already be torn down during IGame_Level::Load.\n'+
    '        DWORD pending = INFINITE;\n'+
    '        if (pMouse) pMouse->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), nullptr, &pending, 0);\n'+
    '        pending = INFINITE;\n'+
    '        if (pKeyboard) pKeyboard->GetDeviceData(sizeof(DIDEVICEOBJECTDATA), nullptr, &pending, 0);\n'+
    '        ZeroMemory(mouseState, sizeof(mouseState));\n'+
    '        ZeroMemory(KBState, sizeof(KBState));\n'+
    '    } else {\n        if (pMouse) MouseUpdate();\n        if (pKeyboard) KeyUpdate();\n    }'],
  [/void CInput::OnFrame\s*\(void\)\s*\{/,s=>s+'\n    if (strstr(Core.Params, "-gamma_smoke")) return;']
]);
// With -nosound, play() leaves the emitter empty. set_position assumes a live emitter.
patch('Rain.cpp',['snd_Wind','snd_Ambient','snd_RainOnMask'].map(sound=>[
  new RegExp(sound+'\\.set_position\\s*\\([^;]+;\\s*'+sound+'\\.set_range\\s*\\([^;]+;'),
  calls=>'if ('+sound+'._feedback()) {\n                '+calls+'\n            }'
]));
patch('device.cpp',[
  [/m_pRender->End\(\);/,s=>'extern void GammaCaptureSeam(); GammaCaptureSeam();\n    '+s],
  [/void CRenderDevice::on_idle\s*\(\)/,s=>'#include "GammaWorld.inl"\n\n'+s],
  [/ImGui_NewFrame\(\);\s*FrameMove\(\);/,s=>s+'\n    GammaWorld::onFrame(gammaSmoke);'],
  [/if\(wi\.dwWindowStatus!=WS_ACTIVECAPTION\)/,()=>
    'if (wi.dwWindowStatus != WS_ACTIVECAPTION && !strstr(Core.Params, "-gamma_smoke"))'],
  [/const u64 frameStartTime = TimerGlobal.GetElapsed_ms\(\);/,s=>s+
    '\n    static const bool gammaSmoke = strstr(Core.Params, "-gamma_smoke") != nullptr;\n'+
    '    static const bool gammaTrace = gammaSmoke || strstr(Core.Params, "-gamma_trace") != nullptr;\n'+
    '    if (gammaSmoke) b_is_Active = TRUE;\n'+
    '    extern void GammaBeginFrame();\n    if (gammaTrace) GammaBeginFrame();'],
  [/syncFrameDone\.Wait\(\);[^\r\n]*/,s=>s+'\n'+
    '    if (gammaTrace) {\n'+
    '        extern void GammaEndFrame(unsigned,const char*,unsigned,int,bool);\n'+
    '        const bool ready = g_pGameLevel && g_pGameLevel->bReady;\n'+
    '        const char* world = ready && pApp && pApp->Level_Current < pApp->Levels.size()\n'+
    '            ? pApp->Levels[pApp->Level_Current].folder : "menu";\n'+
    '        GammaEndFrame(dwFrame, world ? world : "unknown", ready ? g_pGameLevel->Objects.o_count() : 0, g_current_renderer, !!Paused());\n'+
    '        static unsigned samples = 0;\n'+
    '        if (gammaSmoke && ready && !dwPrecacheFrame && !Paused() && g_pGameLevel->Objects.o_count() && GammaWorld::shouldStop(++samples)) {\n'+
    '            Engine.Event.Defer("KERNEL:disconnect");\n'+
    '            Engine.Event.Defer("KERNEL:quit");\n'+
    '        }\n'+
    '    }']
]);
console.log('Gamma-Ray staged on AXR '+revision);
