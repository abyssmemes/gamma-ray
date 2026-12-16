namespace GammaR4Release {
// A frame clear resets the cursor only. In the lifetime test include the
// nested tables in inactive slots, not just nodes submitted on the last frame.
template<class T> static size_t bytes(T& table){
    using namespace R_dsgraph;
    if constexpr(std::is_same_v<T,mapNormalItems>||std::is_same_v<T,mapMatrixItems>)
        return table.capacity()*sizeof(typename T::value_type);
    else if constexpr(std::is_same_v<T,mapNormalAdvStages>||std::is_same_v<T,mapMatrixAdvStages>)
        return bytes(table.mapCS);
    else{
        size_t total=table.allocated_memory();
        for(size_t i=0;i<table.allocated();++i)total+=bytes(table.at_index(i).second);
        return total;
    }
}
static size_t passes(CRender& r){
    size_t total=0;
    for(auto& priority:r.mapNormalPasses)for(auto& pass:priority)total+=bytes(pass);
    for(auto& priority:r.mapMatrixPasses)for(auto& pass:priority)total+=bytes(pass);
    return total;
}
static void release(CRender& r){
    const bool probe=strstr(Core.Params,"-gamma_cycles ")&&strstr(Core.Params,"-gamma_smoke");
    const auto before=probe?passes(r):0;
    r.nrmGS.clear();
    r.matGS.clear();
    r.lstRenderablesMain.clear();
    r.mapUISorted.destroy();
    r.mapUIEmissive.destroy();
    r.r_dsgraph_destroy();
    if(probe)Msg("* Gamma R4: pass storage before %llu after %llu",
        static_cast<unsigned long long>(before),static_cast<unsigned long long>(passes(r)));
    dxRainRender::finishLevel(probe);
}
}
