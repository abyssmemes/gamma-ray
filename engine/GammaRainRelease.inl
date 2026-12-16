// The environment and its shaders live across maps. Rain positions and
// splash links are tied to the level that produced them.
#if RENDER==R_R4
void dxRainRender::startLevel(){
    auto* rain=g_pGamePersistent->Environment().eff_Rain;
    if(rain&&rain->particle_pool.empty())rain->p_create();
}

void dxRainRender::finishLevel(bool audit){
    auto* rain=g_pGamePersistent->Environment().eff_Rain;
    if(!rain){
        if(audit)Msg("! Gamma R4: missing level rain state");
        return;
    }
    const auto bytes=[rain](){
        return rain->items.capacity()*sizeof(CEffect_Rain::Item)
            +rain->particle_pool.capacity()*sizeof(CEffect_Rain::Particle);
    };
    const auto before=bytes();
    const unsigned slots=rain->particle_pool.size();
    const unsigned drops=rain->items.size();
    current_items=0;
    rain->p_destroy();
    xr_vector<CEffect_Rain::Particle>().swap(rain->particle_pool);
    xr_vector<CEffect_Rain::Item>().swap(rain->items);
    if(audit)Msg("* Gamma R4: rain slots %u drops %u before %zu after %zu active %u",
        slots,drops,before,bytes(),unsigned(rain->particle_active||rain->particle_idle||current_items));
}
#endif
