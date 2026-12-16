    static const bool audit=strstr(Core.Params,"-gamma_threads")&&strstr(Core.Params,"-gamma_smoke");
    static const bool compare=audit&&strstr(Core.Params,"-gamma_check_sounds");
    static const bool useIndex=compare||(audit&&strstr(Core.Params,"-gamma_index_sounds"));
    if(useIndex){
        gammaReserve();
        const size_t slot=gammaSlot(params);
        const u32 found=gammaBuckets[slot];
        if(audit){
            ++gammaLookups;
            if(found)++gammaHits;
            if(compare){
                auto old=std::find_if(m_objects.begin(),m_objects.end(),collection_predicate(params));
                const u32 expected=old==m_objects.end()?0:u32(old-m_objects.begin())+1;
                ++gammaChecks;
                if(expected!=found)++gammaErrors;
            }
        }
        if(found)return m_objects[found-1];
        m_objects.push_back(std::make_pair(params,xr_new<CSoundCollection>(params)));
        gammaBuckets[slot]=u32(m_objects.size());
        return m_objects.back();
    }
