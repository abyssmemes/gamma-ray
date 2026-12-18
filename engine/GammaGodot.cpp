// Minimal GDExtension for the official 64-bit Godot 4.8 ABI.
// String and StringName are one opaque pointer each in this build.
#include "gdextension_interface.h"
#include "GammaVideo.h"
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
    free_name(&method);free_name(&parent);free_name(&empty);free_string(&hint);
}
void deinit(void*,GDExtensionInitializationLevel level){
    if(level!=GDEXTENSION_INITIALIZATION_SCENE)return;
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
