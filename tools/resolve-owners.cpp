// Post-process local Gamma-Ray PDBs in a separate process, never while the
// game owns DbgHelp. The input contains image-relative return addresses.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <string>
#pragma comment(lib,"dbghelp.lib")

int main(int argc,char** argv){
    if(argc!=3)return 1;
    std::ifstream csv(argv[1]);
    std::ofstream report(argv[2]);
    if(!csv||!report)return 2;
    const auto process=GetCurrentProcess();
    SymSetOptions(SYMOPT_UNDNAME|SYMOPT_EXACT_SYMBOLS|SYMOPT_NO_PROMPTS|SYMOPT_FAIL_CRITICAL_ERRORS|SYMOPT_LOAD_LINES);
    if(!SymInitialize(process,".",FALSE))return 3;
    std::string line;
    std::getline(csv,line);
    // No surviving selected sizes is a valid result. Only accept this
    // specific empty table, which verify-callers cross-checks with owners.
    const bool emptyStacks=line=="group,module,offset,frame,world,bytes,blocks"&&
        csv.peek()==std::char_traits<char>::eof()&&csv.eof()&&!csv.bad();
    std::map<std::string,DWORD64> images;
    std::set<std::pair<std::string,unsigned>> seen;
    unsigned matches=0;
    report<<"module\toffset\tsymbol\tfile\tline\n";
    while(std::getline(csv,line)){
        unsigned world=0,rva=0;
        char name[128]{};
        if(sscanf_s(line.c_str(),"%u,%127[^,],%u",&world,name,unsigned(sizeof name),&rva)!=3)return 4;
        const std::string module=name;
        if(module=="unknown"||module.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")!=std::string::npos)continue;
        if(!seen.emplace(module,rva).second||!rva)continue;
        if(!images.count(module)){
            const DWORD64 base=0x100000000ULL*(1+images.size());
            const auto file=".\\"+module;
            images[module]=SymLoadModuleEx(process,nullptr,file.c_str(),nullptr,base,0,nullptr,0);
        }
        if(!images[module])continue;
        const auto pc=images[module]+rva-1;
        alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO)+MAX_SYM_NAME]{};
        auto* info=reinterpret_cast<SYMBOL_INFO*>(buffer);
        info->SizeOfStruct=sizeof(SYMBOL_INFO);
        info->MaxNameLen=MAX_SYM_NAME;
        DWORD64 displacement=0;
        if(!SymFromAddr(process,pc,&displacement,info))continue;
        IMAGEHLP_LINE64 src{};
        src.SizeOfStruct=sizeof src;
        DWORD delta=0;
        std::string source;
        if(SymGetLineFromAddr64(process,pc,&delta,&src)&&src.FileName){
            source=src.FileName;
            source.erase(0,source.find_last_of("\\/")+1);
        }
        report<<module<<'\t'<<rva<<'\t'<<info->Name<<'\t'<<source<<'\t'<<src.LineNumber<<'\n';
        ++matches;
    }
    SymCleanup(process);
    report.close();
    std::printf("%u of %zu call sites resolved\n",matches,seen.size());
    return (matches||emptyStacks)&&report&&!csv.bad()?0:5;
}
