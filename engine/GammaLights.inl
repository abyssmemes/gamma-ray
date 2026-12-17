#if RENDER==R_R4
if(g_pGameLevel){
    if(const auto* w=GammaAtlas::current(g_pGameLevel->ObjectSpace.GetStaticModel())){
        for(unsigned i=1;i<w->count;++i){
        const auto& zone=w->zones[i];
        string_path name;sprintf_s(name,"%s\\level",zone.name);
        auto* file=FS.r_open("$game_levels$",name);
        auto* chunk=file?file->open_chunk(fsL_LIGHT_DYNAMIC):nullptr;
        unsigned added=0;
        if(chunk){
            while(chunk->elapsed()>=sizeof(Flight)+4){
                Flight src{};
                chunk->r_u32();
                chunk->r(&src,sizeof src);
                if(src.type==D3DLIGHT_DIRECTIONAL)continue; // One sky for both maps.
                auto* point=Create();
                v_static.push_back(point);
                point->flags.bStatic=true;
                point->set_type(IRender_Light::POINT);
                point->set_shadow(true);
                point->set_position(zone.global(src.position));
                point->set_rotation(Fvector{0,0,-1},Fvector{1,0,0});
                point->set_range(src.range);
                point->set_color(src.diffuse);
                point->set_active(true);
                ++added;
            }
            chunk->close();
        }
        if(file)FS.r_close(file);
        Msg("* Gamma atlas: %s point lights %u",i==1?"Jupiter":zone.name,added);
        }
    }
}
#endif
