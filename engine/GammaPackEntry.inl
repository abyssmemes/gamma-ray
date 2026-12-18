if(gammaVisual){
            auto name=xr_string(header.name);
            std::replace(name.begin(),name.end(),'/','\\');
            xr_strlwr(name.data());
            if(name.empty()||name.front()=='\\'||name.find(':')!=xr_string::npos||name.find("..")!=xr_string::npos)continue;
            const auto dot=name.rfind('.');
            if(dot==xr_string::npos)continue;
            auto ext=name.substr(dot);
            const bool model=name.find("meshes\\")==0&&(ext==".ogf"||ext==".omf");
            const bool camera=name.find("anims\\")==0&&(ext==".anm"||ext==".anms");
            const bool image=name.find("textures\\")==0&&(ext==".dds"||ext==".thm"||ext==".seq");
            if(!model&&!camera&&!image)continue;
            if(strstr(A.path.c_str(),"guns_data_hands.db")||name.find("wpn_hand\\")!=xr_string::npos||
                (model&&name.find("_hud")!=xr_string::npos)){
                name.insert(name.find('\\')+1,"gamma_guns\\");
                ++gammaPrivate;
            }else ++gammaShared;
            strconcat(full,fs_entry_point,name.c_str());
        }else strconcat(full, fs_entry_point, header.name);
