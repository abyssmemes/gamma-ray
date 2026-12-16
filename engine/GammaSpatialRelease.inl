// Called after persistent effects disconnect. The database and its node pool
// are process-wide. Only relinquish storage from detached, empty nodes and
// an empty root. Never touch a live subtree or destroy the pool's slots.
void ISpatial_DB::releaseCachedItems(const char* label)
{
    unsigned long long before=0,after=0;
    unsigned invalid=0;
    std::unique_lock<xrCriticalSection> lock(cs);
    const unsigned cached=allocator_pool.size();
    const unsigned live=stat_objects;
    const auto release=[&](ISpatial_NODE* node){
        if(!node||!node->_empty()){
            ++invalid;
            return;
        }
        before+=node->items.capacity()*sizeof(ISpatial*);
        if(node->items.capacity())xr_vector<ISpatial*>().swap(node->items);
        after+=node->items.capacity()*sizeof(ISpatial*);
    };
    for(auto* node:allocator_pool)release(node);
    if(m_root&&m_root->_empty())release(m_root);
    lock.unlock();

    if(label)Msg("* Gamma spatial: %s cached %u live %u invalid %u before %llu after %llu",
        label,cached,live,invalid,before,after);
}
