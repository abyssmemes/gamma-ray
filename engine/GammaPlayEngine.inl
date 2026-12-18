#include "GammaPlay.h"
ENGINE_API GammaPlay::Host* GammaPlayActive=nullptr;
extern "C" __declspec(dllexport) int GammaPlayRun(GammaPlay::Host* host,const char* fs){
    if(!host || host->abi!=GammaPlay::version || !fs || !*fs || strlen(fs)>220 || strchr(fs,' '))return -1;
    if(GammaPlayActive)return -2;
    GammaPlayActive=host;
    char options[480];
    // Select shader permutations before the first R4 material is compiled.
    const bool basic=wcsstr(GetCommandLineW(),L"--gre-basic-r4")!=nullptr;
    sprintf_s(options,"-fsltx %s -gamma_gre %s %s -nosound -noprefetch -i -ltx gamma-gre.ltx -start server(all/single/alife/new) client(localhost)",fs,basic?"":"-gamma_scatter",host->authoredCount?"-no_cdb_cache":"");
    OutputDebugStringA(basic?"GRE R4 basic\n":"GRE R4 Horizon scatter\n");
    const int result=WinMain_impl(GetModuleHandleW(L"GammaXR.dll"),nullptr,options,SW_HIDE);
    GammaPlayActive=nullptr;
    return result;
}
