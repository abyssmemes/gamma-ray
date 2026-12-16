// Private members of CSoundCollectionStorage. The append-only vector keeps
// ownership and iteration order. Buckets hold index + 1, never references
// into that vector. shared_str compares by interned identity in this AXR.
xr_vector<u32> gammaBuckets;
u32 gammaLookups=0,gammaHits=0,gammaChecks=0,gammaErrors=0;
static size_t gammaHash(const CSoundCollectionParams& p){
    size_t h=reinterpret_cast<size_t>(p.m_sound_prefix._get());
    auto mix=[&](size_t v){h^=v+0x9e3779b97f4a7c15ULL+(h<<6)+(h>>2);};
    mix(reinterpret_cast<size_t>(p.m_sound_player_prefix._get()));
    mix(p.m_max_count);
    mix(size_t(p.m_type));
    h^=h>>30;
    h*=0xbf58476d1ce4e5b9ULL;
    h^=h>>27;
    return h;
}
size_t gammaSlot(const CSoundCollectionParams& params) const {
    const size_t mask=gammaBuckets.size()-1;
    size_t slot=gammaHash(params)&mask;
    while(gammaBuckets[slot]&&!(params==m_objects[gammaBuckets[slot]-1].first))
        slot=(slot+1)&mask;
    return slot;
}
void gammaReserve(){
    if((m_objects.size()+1)*4<=gammaBuckets.size()*3)return;
    const size_t capacity=gammaBuckets.empty()?64:gammaBuckets.size()*2;
    gammaBuckets.assign(capacity,0u);
    for(u32 i=0;i<m_objects.size();++i)gammaBuckets[gammaSlot(m_objects[i].first)]=i+1;
}
public:
void gammaReport()const{
    Msg("* Gamma sound index: lookups %u hits %u checks %u errors %u collections %u slots %u",
        gammaLookups,gammaHits,gammaChecks,gammaErrors,u32(m_objects.size()),u32(gammaBuckets.size()));
}
