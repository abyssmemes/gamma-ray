// Local editor bridge. Read landscape resources and level surveys from the mounted
// installation. Output is framed on the parent process pipe, never a raw dump.
static int GammaNature(){
    HANDLE out=GetStdHandle(STD_OUTPUT_HANDLE);
    if(GetFileType(out)!=FILE_TYPE_PIPE)return 42;
    auto write=[&](const void* bytes,u32 count){
        const u8* p=(const u8*)bytes;
        while(count){
            DWORD n=0;
            if(!WriteFile(out,p,count,&n,nullptr)||!n)return false;
            p+=n;count-=n;
        }
        return true;
    };
    auto emit=[&](const char* label,const void* ptr,u32 length){
        u32 name=u32(strlen(label));
        return write(&name,4)&&write(label,name)&&write(&length,4)&&write(ptr,length);
    };
    char query[4097]={};
    DWORD n=0;
    if(!ReadFile(GetStdHandle(STD_INPUT_HANDLE),query,4096,&n,nullptr)||!n)return 43;
    auto want=[&](const char* name){
        string_path token;strconcat(sizeof(token),token,"|",name,"|");
        return strstr(query,token)!=nullptr;
    };
    if(want("atlas_rects")){
        FS_FileSet configs;
        FS.file_list(configs,"$game_config$",FS_ListFiles,"*.ltx");
        for(const auto& item:configs){
            const char* path=item.name.c_str();
            if(!strstr(path,"map")&&!strstr(path,"level"))continue;
            if(want("catalog")){emit(path,nullptr,0);continue;}
            auto f=FS.r_open("$game_config$",path);
            if(!f)continue;
            xr_string section,line;
            while(!f->eof()){
                f->r_string(line);
                if(line.empty()||line[0]==';')continue;
                if(line[0]=='['){
                    const auto end=line.find(']');
                    if(end!=xr_string::npos)section=line.substr(1,end-1);
                    continue;
                }
                if(section.empty()||line.find("global_rect")==xr_string::npos)continue;
                float rect[4]={};
                if(sscanf(line.c_str()," global_rect = %f , %f , %f , %f",&rect[0],&rect[1],&rect[2],&rect[3])==4)
                    emit(section.c_str(),rect,sizeof(rect));
            }
            FS.r_close(f);
        }
        return 0;
    }
    if(!strncmp(query,"|collision|",11)){
        // One trusted local VFS mount, one read-only region per worker.
        char* id=query+11;
        if(!*id||strlen(id)>63||strspn(id,"abcdefghijklmnopqrstuvwxyz0123456789_")!=strlen(id))return 46;
        string_path path;
        strconcat(sizeof(path),path,id,"\\level.cform");
        if(!FS.exist("$game_levels$",path))return 47;
        auto file=FS.r_open("$game_levels$",path);
        if(!file)return 47;
        const u32 length=file->length();
        bool ok=length>=36 && length<=512u*1024*1024 && write(&length,4) && write(file->pointer(),length);
        FS.r_close(file);
        return ok?0:48;
    }
    // Only a fixed-size CFORM survey and data availability bits cross this pipe.
    // Region IDs come from the SDK inventory, never accept relative paths.
    if(want("atlas")){
        char* ctx=nullptr;
        for(char* id=strtok_s(query,"|",&ctx);id;id=strtok_s(nullptr,"|",&ctx)){
            if(!strcmp(id,"atlas"))continue;
            if(strlen(id)>63||strspn(id,"abcdefghijklmnopqrstuvwxyz0123456789_")!=strlen(id))return 46;
            string_path path;
            strconcat(sizeof(path),path,id,"\\level.cform");
            if(!FS.exist("$game_levels$",path))continue;
            auto file=FS.r_open("$game_levels$",path);
            if(!file)return 47;
            u32 record[11]={};
            record[9]=file->length();
            if(record[9]>=36)file->r(record,36);
            FS.r_close(file);
            const char* names[]={"level","level.geom","level.ai","level.gct","level.details","level.spawn"};
            for(unsigned i=0;i<6;i++){
                strconcat(sizeof(path),path,id,"\\",names[i]);
                if(FS.exist("$game_levels$",path))record[10]|=1u<<i;
            }
            if(!emit(id,record,sizeof(record)))return 48;
        }
        return 0;
    }
    bool list=want("catalog");
    FS_FileSet files;
    FS.file_list(files,"$game_textures$",FS_ListFiles,"*.dds");
    for(const auto& entry:files){
        auto name=entry.name.c_str();
        if(strncmp(name,"trees\\",6)&&strncmp(name,"wood\\",5)&&strncmp(name,"detail\\",7)&&
            strncmp(name,"grnd\\",5)&&strncmp(name,"mtl\\",4))continue;
        if(list){emit(name,nullptr,0);continue;}
        if(!want(name))continue;
        auto image=FS.r_open("$game_textures$",name);
        if(image){emit(name,image->pointer(),image->length());FS.r_close(image);}
    }
    if(!list&&!want("trees"))return 0;
    auto level=FS.r_open("$game_levels$","zaton\\level");
    if(!level)return 44;
    auto shaders=level->open_chunk(2);
    auto objects=level->open_chunk(3);
    if(!shaders||!objects)return 45;
    emit("shaders",shaders->pointer(),shaders->length());
    struct Part {u32 id,shader,vb,vstart,vc,ib,istart,ic,window;};
    xr_vector<Part> parts;
    for(u32 id=0;;++id){
        auto model=objects->open_chunk(id);
        if(!model)break;
        if(model->find_chunk(1)>=4){
            model->r_u8();
            u32 type=model->r_u8(),material=model->r_u16();
            if((type==7||type==11)&&model->find_chunk(21)==24){
                Part p={id,material,0,0,0,0,0,0,0xffffffff};
                model->r(&p.vb,24);
                if(model->find_chunk(20)==4)p.window=model->r_u32();
                char tag[32];sprintf_s(tag,"tree%u",id);
                const bool selected=id==7222||id==7223||id==8249||id==7337||id==7338||
                    id==7393||id==7394||id==7458||id==7459;
                if(selected&&(list||want(tag)))parts.push_back(p);
            }
        }
        model->close();
    }
    emit("trees",parts.data(),u32(parts.size()*sizeof(Part)));
    objects->close();shaders->close();FS.r_close(level);
    if(list||parts.empty())return 0;
    auto geom=FS.r_open("$game_levels$","zaton\\level.geom");
    if(!geom)return 46;
    auto vb=geom->open_chunk(9);
    auto ib=geom->open_chunk(10);
    auto swi=geom->open_chunk(11);
    if(!vb||!ib)return 47;
    if(swi){emit("windows",swi->pointer(),swi->length());swi->close();}
    const u32 widths[]={4,8,12,16,4,4,4,8,4,4,8,4,8,4,4,4,8};
    for(u32 i=0,count=vb->r_u32();i<count;++i){
        u32 stride=0,first=vb->tell();
        for(;;){
            u8 field[8];vb->r(field,8);
            if(field[0]==255)break;
            if(field[4]>=17)return 48;
            u32 end=field[2]+field[3]*256+widths[field[4]];
            if(end>stride)stride=end;
        }
        u32 size=vb->tell()-first,amount=vb->r_u32();
        for(auto& p:parts)if(p.vb==i){
            if(p.vstart>amount||p.vc>amount-p.vstart)return 49;
            char tag[32];sprintf_s(tag,"decl%u",p.id);
            emit(tag,(u8*)vb->pointer()-4-size,size);
            sprintf_s(tag,"vb%u",p.id);emit(tag,(u8*)vb->pointer()+stride*p.vstart,stride*p.vc);
        }
        vb->advance(stride*amount);
    }
    for(u32 i=0,count=ib->r_u32();i<count;++i){
        u32 amount=ib->r_u32();
        for(auto& p:parts)if(p.ib==i){
            if(p.istart>amount||p.ic>amount-p.istart)return 50;
            char tag[32];sprintf_s(tag,"ib%u",p.id);emit(tag,(u8*)ib->pointer()+2*p.istart,2*p.ic);
        }
        ib->advance(2*amount);
    }
    vb->close();ib->close();FS.r_close(geom);
    return 0;
}
