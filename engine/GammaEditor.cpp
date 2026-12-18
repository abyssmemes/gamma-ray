// Windows portable entry point. Keep the editor runtime and user projects separate.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <stdexcept>
namespace fs=std::filesystem;

static void createProject(const fs::path& source,const fs::path& project){
    if(!fs::is_regular_file(source/L"project.godot"))throw std::runtime_error("Missing GRE template");
    for(auto p=project;p!=p.root_path();p=p.parent_path())
        if(fs::exists(p/L"project.godot"))throw std::runtime_error("Nested projects are not supported");
    fs::create_directories(project);
    if(!fs::is_empty(project))throw std::runtime_error("Project directory is not empty");
    // Copy the project descriptor last. Never overwrite another workspace.
    for(const auto& item:fs::directory_iterator(source)){
        const auto name=item.path().filename();
        if(name==L"project.godot"||name==L".godot")continue;
        fs::copy(item.path(),project/name,fs::copy_options::recursive);
    }
    fs::copy_file(source/L"project.godot",project/L"project.godot");
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){
    fs::path home;
    try{
        wchar_t module[32768];
        const auto len=GetModuleFileNameW(nullptr,module,32768);
        if(!len||len>=32768)return 1;
        home=fs::path(module).parent_path();
        const auto engine=home/L"Engine";
        const auto host=engine/L"Gamma Ray Engine.exe";
        auto project=home/L"Projects"/L"Workspace";
        int count=0;
        auto raw=CommandLineToArgvW(GetCommandLineW(),&count);
        if(!raw)return 1;
        std::vector<std::wstring> args(raw,raw+count);
        LocalFree(raw);
        bool create=false,custom=false,importOnly=false;
        for(int i=1;i<count;++i){
            if(args[i]==L"--import"){importOnly=true;continue;}
            if(!custom&&(args[i]==L"--project"||args[i]==L"--new")&&i+1<count){
                custom=true;
                create=args[i]==L"--new";
                project=fs::weakly_canonical(fs::absolute(args[++i]));
                if(!create&&project.filename()==L"project.godot")project=project.parent_path();
            }else throw std::runtime_error("Invalid arguments");
        }
        if(!fs::is_regular_file(host)||!fs::exists(engine/L"_sc_"))
            throw std::runtime_error("Missing portable runtime");
        if(create||(!custom&&!fs::exists(project/L"project.godot")))
            createProject(engine/L"Template",project);
        if(!fs::is_regular_file(project/L"project.godot")||!fs::exists(project/L"addons"/L"gamma_core"/L"plugin.cfg"))
            throw std::runtime_error("Expected Gamma Ray project");
        std::wstring cmd=L"\""+host.wstring()+L"\" --editor --path \""+project.wstring()+L"\"";
        if(importOnly)cmd+=L" --headless --audio-driver Dummy --import --log-file \""+(home/L"import.log").wstring()+L"\"";
        STARTUPINFOW startup{};
        startup.cb=sizeof(startup);
        PROCESS_INFORMATION process{};
        if(!CreateProcessW(host.c_str(),cmd.data(),nullptr,nullptr,FALSE,0,nullptr,project.c_str(),&startup,&process))
            throw std::runtime_error("Cannot launch editor");
        CloseHandle(process.hThread);
        DWORD code=0;
        if(importOnly){
            WaitForSingleObject(process.hProcess,INFINITE);
            GetExitCodeProcess(process.hProcess,&code);
        }
        CloseHandle(process.hProcess);
        return int(code);
    }catch(const std::exception& e){
        std::ofstream(home/L"gre.log",std::ios::app)<<e.what()<<'\n';
        return 1;
    }
}
