#include "GammaPlay.h"
ENGINE_API GammaPlay::Host* GammaPlayActive=nullptr;
extern "C" __declspec(dllexport) int GammaPlayRun(GammaPlay::Host* host,const char* fs){
    if(!host || host->abi!=GammaPlay::version || !fs || !*fs || strlen(fs)>220 || strchr(fs,' '))return -1;
    if(GammaPlayActive)return -2;
    GammaPlayActive=host;
    char options[480];
    sprintf_s(options,"-fsltx %s -gamma_gre -nosound -noprefetch -i -ltx gamma-gre.ltx -start server(all/single/alife/new) client(localhost)",fs);
    const int result=WinMain_impl(GetModuleHandleW(L"GammaXR.dll"),nullptr,options,SW_HIDE);
    GammaPlayActive=nullptr;
    return result;
}
