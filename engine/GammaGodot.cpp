// Minimal GDExtension for the official 64-bit Godot 4.8 ABI.
// String and StringName are one opaque pointer each in this build.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "GammaViewBridge.h"
#include "gdextension_interface.h"
#include "GammaVideo.h"
#include "GammaPatrolRules.h"
#include <string>
#include <sstream>
#include <locale>
#include <cstdint>
#include <utility>

namespace {
static_assert(sizeof(void*)==8);
std::string describe(){
    std::ostringstream json;
    json.imbue(std::locale::classic());
    json<<"{\"version\":1,\"weather\":[";
    bool comma=false;
#define FIELD(name,lo,hi,a,b,c,d,e) \
    json<<(comma?",":"")<<"[\"" #name "\","<<lo<<","<<hi<<","<<a<<","<<b<<","<<c<<","<<d<<","<<e<<"]";comma=true;
#include "GammaWeather.inc"
#undef FIELD
    json<<"],\"video\":[";
    using namespace GammaVideo;
    Settings base;
    for(int i=0;i<Count;++i){
        json<<(i?",":"")<<"[\"";
        for(auto p=keys[i];*p;++p)json<<char(*p);
        json<<"\","<<maxima[i]<<","<<base.v[i];
        for(int tier=Settings::Low;tier<=Settings::Ultra;++tier){
            Settings s;
            s.preset(tier);
            json<<","<<s.v[i];
        }
        json<<"]";
    }
    json<<"],\"caps\":[";
    comma=false;
    for(auto v:caps){json<<(comma?",":"")<<v;comma=true;}
    json<<"],\"rows\":[";
    comma=false;
    for(auto v:heights){json<<(comma?",":"")<<v;comma=true;}
    json<<"]}";
    return json.str();
}

GDExtensionInterfaceGetProcAddress api;
GDExtensionClassLibraryPtr library;
template<class T> T get(const char* name){return reinterpret_cast<T>(api(name));}
GDExtensionInterfaceStringNewWithUtf8Chars make_string;
GDExtensionInterfaceStringNameNewWithLatin1Chars make_name;
GDExtensionPtrDestructor free_name,free_string;
GDExtensionVariantFromTypeConstructorFunc as_variant;
std::string schema;
void* class_name=nullptr;
void call(void*,void*,const GDExtensionConstVariantPtr*,GDExtensionInt count,GDExtensionVariantPtr out,GDExtensionCallError* err){
    if(count){*err={GDEXTENSION_CALL_ERROR_TOO_MANY_ARGUMENTS,0,0};return;}
    void* result=nullptr;
    make_string(&result,schema.c_str());
    as_variant(out,&result);
    free_string(&result);
    *err={GDEXTENSION_CALL_OK,0,0};
}
void ptrcall(void*,void*,const GDExtensionConstTypePtr*,GDExtensionTypePtr out){
    free_string(out);
    make_string(out,schema.c_str());
}
namespace Preview {
constexpr auto type=GDEXTENSION_VARIANT_TYPE_PACKED_BYTE_ARRAY;
GDExtensionPtrBuiltInMethod size,resize;
GDExtensionPtrConstructor construct;
GDExtensionPtrDestructor destroy;
GDExtensionTypeFromVariantConstructorFunc unpack;
GDExtensionVariantFromTypeConstructorFunc pack;
GDExtensionInterfacePackedByteArrayOperatorIndexConst read;
GDExtensionInterfacePackedByteArrayOperatorIndex write;
GammaView::Channel channel;
DWORD current=0;
void stop(){
    if(channel.data)InterlockedExchange(&channel.data->stop,1);
    channel.close();current=0;
}
void exchange(void* input,void* output){
    int64_t count=0;
    size(input,nullptr,&count,0);
    if(!count){stop();return;}
    if(count!=32)return;
    auto* bytes=read(input,0);
    DWORD id;
    GammaView::Pose pose;
    memcpy(&id,bytes,4);
    memcpy(&pose,bytes+4,sizeof(pose));
    if(!id||!pose.valid())return;
    if(current!=id){
        stop();
        if(!channel.open(GetCurrentProcessId(),id,true))return;
        current=id;
    }
    auto& shared=*channel.data;
    InterlockedExchange(&shared.heartbeat,LONG(GetTickCount()));
    if(shared.lock()){
        shared.pose=pose;
        shared.unlock();
    }
    if(!InterlockedCompareExchange(&shared.ready,0,0))return;
    const int64_t length=GammaView::bytes;
    const void* args[]={&length};
    int64_t error=0;
    resize(output,args,&error,1);
    if(!error)memcpy(write(output,0),shared.pixels,length);
    InterlockedExchange(&shared.ready,0);
}
// Packed [count, x y z ... in Godot metres, GRBP1]. One speed and one
// connected-area ordinal per position. Keep the last validated program per thread.
void patrol(void* input,void* output){
    int64_t length=0;
    size(input,nullptr,&length,0);
    if(length<17||length>4+4096*12+8192)return;
    auto* bytes=read(input,0);
    uint32_t count;
    memcpy(&count,bytes,4);
    if(!count||count>4096)return;
    int64_t header=4+count*12;
    if(length<=header||length-header>8192)return;
    const char* code=reinterpret_cast<const char*>(bytes+header);
    const size_t n=size_t(length-header);
    thread_local std::string cached;
    thread_local GammaRules::Program program;
    if(cached.size()!=n||memcmp(code,cached.data(),n)!=0){
        std::istringstream in(std::string(code,n));
        in.imbue(std::locale::classic());
        if(!program.read(in))return;
        cached.assign(code,n);
    }
    int64_t amount=count*2,error=0;
    const void* args[]={&amount};
    resize(output,args,&error,1);
    if(error)return;
    auto* dst=write(output,0);
    for(unsigned i=0;i<count;++i){
        float p[3];
        memcpy(p,bytes+4+i*12,12);
        auto result=program.sample(p[0],p[1],-p[2]);
        dst[i*2]=uint8_t(result.percent);
        dst[i*2+1]=uint8_t(result.ordinal);
    }
}
void invoke(void* action,void*,const GDExtensionConstVariantPtr* args,GDExtensionInt count,GDExtensionVariantPtr out,GDExtensionCallError* err){
    if(count!=1){*err={count?GDEXTENSION_CALL_ERROR_TOO_MANY_ARGUMENTS:GDEXTENSION_CALL_ERROR_TOO_FEW_ARGUMENTS,0,1};return;}
    if(get<GDExtensionInterfaceVariantGetType>("variant_get_type")(args[0])!=type){
        *err={GDEXTENSION_CALL_ERROR_INVALID_ARGUMENT,0,type};return;
    }
    alignas(8) uint8_t input[16],output[16];
    unpack(input,const_cast<void*>(args[0]));
    construct(output,nullptr);
    (action?patrol:exchange)(input,output);
    pack(out,output);
    destroy(output);destroy(input);
    *err={GDEXTENSION_CALL_OK,0,0};
}
void typed(void* action,void*,const GDExtensionConstTypePtr* args,GDExtensionTypePtr out){
    destroy(out);construct(out,nullptr);
    (action?patrol:exchange)(const_cast<void*>(args[0]),out);
}
void setup(void** empty,void** hint){
    auto lookup=get<GDExtensionInterfaceVariantGetPtrBuiltinMethod>("variant_get_ptr_builtin_method");
    void *name=nullptr,*param=nullptr;
    make_name(&name,"size",false);
    size=lookup(type,&name,3173160232);free_name(&name);
    make_name(&name,"resize",false);
    resize=lookup(type,&name,848867239);free_name(&name);
    if(!size||!resize)return;
    construct=get<GDExtensionInterfaceVariantGetPtrConstructor>("variant_get_ptr_constructor")(type,0);
    destroy=get<GDExtensionInterfaceVariantGetPtrDestructor>("variant_get_ptr_destructor")(type);
    pack=get<GDExtensionInterfaceGetVariantFromTypeConstructor>("get_variant_from_type_constructor")(type);
    unpack=get<GDExtensionInterfaceGetVariantToTypeConstructor>("get_variant_to_type_constructor")(type);
    read=get<GDExtensionInterfacePackedByteArrayOperatorIndexConst>("packed_byte_array_operator_index_const");
    write=get<GDExtensionInterfacePackedByteArrayOperatorIndex>("packed_byte_array_operator_index");
    make_name(&name,"view_exchange",false);
    make_name(&param,"request",false);
    GDExtensionPropertyInfo result{type,empty,empty,0,hint,6},input{type,&param,empty,0,hint,6};
    GDExtensionClassMethodArgumentMetadata meta{};
    GDExtensionClassMethodInfo fn{};
    fn.name=&name;
    fn.method_flags=GDEXTENSION_METHOD_FLAG_NORMAL|GDEXTENSION_METHOD_FLAG_STATIC;
    fn.has_return_value=true;fn.return_value_info=&result;
    fn.argument_count=1;fn.arguments_info=&input;fn.arguments_metadata=&meta;
    fn.call_func=invoke;fn.ptrcall_func=typed;
    get<GDExtensionInterfaceClassdbRegisterExtensionClassMethod>("classdb_register_extension_class_method")(library,&class_name,&fn);
    free_name(&name);
    make_name(&name,"patrol_sample",false);
    static int patrolAction;
    fn.method_userdata=&patrolAction;
    get<GDExtensionInterfaceClassdbRegisterExtensionClassMethod>("classdb_register_extension_class_method")(library,&class_name,&fn);
    free_name(&param);free_name(&name);
}
}
void init(void*,GDExtensionInitializationLevel level){
    if(level!=GDEXTENSION_INITIALIZATION_SCENE)return;
    schema=describe();
    void *parent=nullptr,*method=nullptr,*empty=nullptr,*hint=nullptr;
    make_name(&class_name,"GammaRuntime",false);
    make_name(&parent,"RefCounted",false);
    make_name(&method,"environment_schema",false);
    make_name(&empty,"",false);
    make_string(&hint,"");
    GDExtensionClassCreationInfo6 info{};
    info.is_abstract=true;
    info.is_exposed=true;
    info.free_instance_func=[](void*,void*){};
    get<GDExtensionInterfaceClassdbRegisterExtensionClass6>("classdb_register_extension_class6")(library,&class_name,&parent,&info);
    GDExtensionPropertyInfo result{GDEXTENSION_VARIANT_TYPE_STRING,&empty,&empty,0,&hint,6};
    GDExtensionClassMethodInfo fn{};
    fn.name=&method;
    fn.method_flags=GDEXTENSION_METHOD_FLAG_NORMAL|GDEXTENSION_METHOD_FLAG_STATIC;
    fn.has_return_value=true;
    fn.return_value_info=&result;
    fn.call_func=call;
    fn.ptrcall_func=ptrcall;
    get<GDExtensionInterfaceClassdbRegisterExtensionClassMethod>("classdb_register_extension_class_method")(library,&class_name,&fn);
    Preview::setup(&empty,&hint);
    free_name(&method);free_name(&parent);free_name(&empty);free_string(&hint);
}
void deinit(void*,GDExtensionInitializationLevel level){
    if(level!=GDEXTENSION_INITIALIZATION_SCENE)return;
    Preview::stop();
    get<GDExtensionInterfaceClassdbUnregisterExtensionClass>("classdb_unregister_extension_class")(library,&class_name);
    free_name(&class_name);
}
}
extern "C" __declspec(dllexport) GDExtensionBool gamma_initialize(GDExtensionInterfaceGetProcAddress proc,
    GDExtensionClassLibraryPtr owner,GDExtensionInitialization* init_info){
    api=proc;library=owner;
    if(!api("classdb_register_extension_class6"))return false;
    make_name=get<GDExtensionInterfaceStringNameNewWithLatin1Chars>("string_name_new_with_latin1_chars");
    make_string=get<GDExtensionInterfaceStringNewWithUtf8Chars>("string_new_with_utf8_chars");
    const auto destroy=get<GDExtensionInterfaceVariantGetPtrDestructor>("variant_get_ptr_destructor");
    free_name=destroy(GDEXTENSION_VARIANT_TYPE_STRING_NAME);
    free_string=destroy(GDEXTENSION_VARIANT_TYPE_STRING);
    as_variant=get<GDExtensionInterfaceGetVariantFromTypeConstructor>("get_variant_from_type_constructor")(GDEXTENSION_VARIANT_TYPE_STRING);
    init_info->minimum_initialization_level=GDEXTENSION_INITIALIZATION_SCENE;
    init_info->userdata=nullptr;
    init_info->initialize=init;
    init_info->deinitialize=deinit;
    return true;
}
