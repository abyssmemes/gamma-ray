// Local editor bridge. Read only landscape resources from the mounted CoP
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
